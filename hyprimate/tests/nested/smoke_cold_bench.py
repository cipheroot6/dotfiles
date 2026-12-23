#!/usr/bin/env python3
"""Measure fresh-compositor Smoke Open setup and bounded draw receipts.

Each observation has a private compositor and cache directory. Cold means no
prior Smoke transition in that compositor, not a cold OS, GPU or driver cache.
Warm observations perform one same-route Open first in their own compositor.
"""
import argparse
import fcntl
import json
import os
import re
import subprocess
from pathlib import Path
import sys
import tempfile
import time

import compute_evidence as evidence
import smoke_package_bench as smoke


class TimedSession:
    def hc(self, *args):
        load = len(args) >= 2 and args[:2] == ('plugin', 'load')
        if load:
            self.load_request_ns = time.monotonic_ns()
        result = super().hc(*args)
        if load:
            self.load_reply_ns = time.monotonic_ns()
        return result


def observe(session, manifest, route, temperature):
    configure_start = time.monotonic_ns()
    smoke.configure_route(session, manifest, 'open', route)
    configure_reply = time.monotonic_ns()
    # Configuration and profiler start are deliberately outside the transition
    # interval; either may itself perform work and is reported separately.
    time.sleep(smoke.SETTLE_SECONDS)
    if temperature == 'warm':
        smoke.prepare_window(session, 'cold-bench-warmup')
        time.sleep(smoke.SETTLE_SECONDS)
        session.close('cold-bench-warmup')
        time.sleep(smoke.SETTLE_SECONDS)
    profile_start = time.monotonic_ns()
    session.hc('hyprimate:profile', 'start')
    profile_reply = time.monotonic_ns()
    expected = 'smoke' if route == 'native' else 'shader'
    baseline = json.loads(session.hc('hyprimate:profile', 'report'))
    if any(row.get('domain') == 'window' and row.get('style') == expected
           and row.get('operation') == 'shared' and row.get('drawn_frames', 0)
           for row in baseline.get('styles', [])):
        raise RuntimeError('route drew before the measured open request')
    log_start = session.instance_log.stat().st_size
    request = time.monotonic_ns()
    session.send('open', 'cold-bench', width=440, height=300, construction='light')
    send_reply = time.monotonic_ns()
    reports = []
    deadline = time.monotonic() + 3
    first_draw = None
    first_positive = None
    last_negative_start = request
    while time.monotonic() < deadline:
        before = time.monotonic_ns()
        report = json.loads(session.hc('hyprimate:profile', 'report'))
        after = time.monotonic_ns()
        reports.append({'request_monotonic_ns': before, 'reply_monotonic_ns': after,
                        'report': report})
        rows = [row for row in report.get('styles', []) if row.get('domain') == 'window'
                and row.get('style') == expected and row.get('operation') == 'shared'
                and row.get('drawn_frames', 0)]
        if rows:
            stamp = rows[0].get('first_draw_monotonic_ns')
            if isinstance(stamp, int) and not isinstance(stamp, bool) and 0 < stamp < request:
                raise RuntimeError('route drew before the measured open request')
            if isinstance(stamp, int) and not isinstance(stamp, bool) and request <= stamp <= after:
                first_draw = stamp
            first_positive = after
            break
        last_negative_start = before
        time.sleep(.01)
    stop_request = time.monotonic_ns()
    final = json.loads(session.hc('hyprimate:profile', 'stop'))
    stop_reply = time.monotonic_ns()
    evidence.save(session.out / 'profile-polls.json', reports)
    evidence.save(session.out / 'profile.json', final)
    with session.instance_log.open(errors='replace') as stream:
        stream.seek(log_start)
        log = stream.read()
    fallback = [line for line in log.splitlines() if 'using native fallback' in line]
    other = 'shader' if route == 'native' else 'smoke'
    wrong = [row for row in final.get('styles', []) if row.get('domain') == 'window'
             and row.get('style') == other and row.get('drawn_frames', 0)]
    if fallback or wrong or final.get('dropped_style_samples', 0):
        raise RuntimeError(('invalid route or incomplete profiler', fallback, wrong))
    client = evidence.until(lambda: session.lookup('cold-bench'), session.scene)
    if smoke.size(client) != smoke.GEOMETRY:
        raise RuntimeError(('Smoke client geometry mismatch', client))
    return {
        'route': route, 'temperature': temperature,
        'plugin_load': {'request_monotonic_ns': session.load_request_ns,
                        'reply_monotonic_ns': session.load_reply_ns,
                        'wall_ms': (session.load_reply_ns - session.load_request_ns) / 1e6},
        'configuration': {'request_monotonic_ns': configure_start,
                          'reply_monotonic_ns': configure_reply,
                          'wall_ms': (configure_reply - configure_start) / 1e6},
        'profiler_start': {'request_monotonic_ns': profile_start, 'reply_monotonic_ns': profile_reply},
        'open': {'request_monotonic_ns': request, 'send_return_monotonic_ns': send_reply},
        'effect_draw_receipt': {
            'first_draw_monotonic_ns': first_draw,
            'request_to_first_draw_ms': ((first_draw - request) / 1e6
                                         if first_draw is not None else None),
            'unavailable': (None if first_draw is not None else
                            'No attributable monotonic draw receipt was reported; polling bounds remain.'),
            'last_negative_report_request_monotonic_ns': last_negative_start,
            'first_positive_report_reply_monotonic_ns': first_positive,
            'request_to_positive_reply_ms': ((first_positive - request) / 1e6 if first_positive else None),
            'meaning': 'The timestamp is the route live draw receipt boundary, not GPU completion or '
                       'presentation. Polling bounds are conservative and include IPC and polling overhead.',
        },
        'profile_stop': {'request_monotonic_ns': stop_request, 'reply_monotonic_ns': stop_reply},
        'profile': str(session.out / 'profile.json'), 'polls': str(session.out / 'profile-polls.json'),
        'setup_costs': 'See raw profile styles[].cpu.setup thread_cpu and wall series; '
                       'scope availability, sample count and quantiles are reported by the profiler. '
                       'These are scope samples, not total startup or GPU completion.',
        'fallback_lines': fallback,
    }


def run_observation(out, plugin, node, manifest, route, temperature, affinity, root, backend):
    out.mkdir(parents=True)
    with tempfile.TemporaryDirectory(prefix='smoke-cold.', dir=root) as runtime:
        base = evidence.DrmSession if backend == 'drm-vkms' else evidence.Session
        session_class = type('TimedEvidenceSession', (TimedSession, base), {})
        session = session_class(Path(runtime), out, plugin, node, 'native',
                                cpu_affinity=affinity, capture_boot=False, es30=backend == 'drm-vkms')
        try:
            session.boot()
            device = session.verify_device(hardware=backend != 'drm-vkms')
            result = observe(session, manifest, route, temperature)
            result['device'] = device
        except BaseException:
            try:
                session.cleanup()
            except Exception as error:
                evidence.save(out / 'cleanup-failure.json', {'error': str(error)})
            raise
        else:
            session.cleanup()
    evidence.check_no_compute_receipts(out)
    return result


def guest_quiet_environment(out):
    processes = subprocess.run(['ps', '-eo', 'pid,ppid,args'], text=True,
                               capture_output=True, check=True).stdout
    (out / 'processes.txt').write_text(processes)
    (out / 'gpu-environment.txt').write_text(
        'Software guest; host GPU and scheduler activity are not observable or controlled.\n')
    competitors = [line for line in processes.splitlines()
                   if re.search(r'\b(?:cc1plus|ninja|clang\+\+)\b', line)]
    if competitors:
        raise RuntimeError(('timing lane occupied by compiler processes', competitors))
    if any(re.search(r'\b(?:compute-bench|glmark2|gpu-burn)\b', line)
           for line in processes.splitlines()):
        raise RuntimeError('timing lane occupied by a GPU benchmark')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--plugin', type=Path, required=True)
    parser.add_argument('--manifest', type=Path, required=True)
    parser.add_argument('--render-node', type=Path,
                        help='override the active compositor GPU DRM render node')
    parser.add_argument('--output', '--out', type=Path, required=True)
    parser.add_argument('--pairs', type=int, default=10)
    parser.add_argument('--cpu-affinity')
    args = parser.parse_args()
    if args.pairs < 1:
        parser.error('--pairs must be positive')
    plugin = args.plugin.resolve(strict=True)
    manifest = args.manifest.resolve(strict=True)
    backend = os.environ.get('HYPRIMATE_EVIDENCE_BACKEND', 'nested-wayland')
    if backend not in ('nested-wayland', 'drm-vkms'):
        parser.error('unknown HYPRIMATE_EVIDENCE_BACKEND')
    root = Path(os.environ.get('HYPRIMATE_EVIDENCE_RUNTIME_ROOT', '/tmp'))
    if backend == 'drm-vkms':
        node = args.render_node.resolve(strict=True) if args.render_node is not None else None
    else:
        node = evidence.resolve_render_node(args.render_node)
    if node is not None and not node.is_char_device():
        parser.error('--render-node must be a DRM character device')
    if not root.is_absolute() or not root.is_dir():
        parser.error('HYPRIMATE_EVIDENCE_RUNTIME_ROOT must be an absolute existing directory')
    out = args.output.resolve()
    out.mkdir(parents=True, exist_ok=False)
    evidence.save(out / 'provenance.json', {
        'command': sys.argv, 'plugin': str(plugin),
        'plugin_sha256': evidence.construction.digest(plugin), 'manifest': str(manifest),
        'package_files_sha256': {str(p): evidence.construction.digest(p)
                                 for p in sorted(manifest.parent.iterdir()) if p.is_file()},
        'render_node': str(node) if node is not None else None,
        'backend': backend, 'clock': 'Python time.monotonic_ns (CLOCK_MONOTONIC on Linux)',
        'schedule': 'native cold, package cold, native warm, package warm; reversed on odd pairs',
        'independence': 'fresh compositor and private HOME/cache per observation; OS and GPU caches are not flushed',
        'warmup': 'one same-route Open and close in the observation compositor',
        'limitations': 'Profiler timestamps the first route live draw receipt boundary when available; '
                       'it does not timestamp GPU completion or presentation. Polling perturbs timing. '
                       'Results are diagnostic, not physical display latency or qualification. '
                       + ('Host scheduler and other-job interference are uncontrolled; '
                          'the guest cannot inspect host GPU activity.' if backend == 'drm-vkms' else '')})
    groups = {(temperature, route): [] for temperature in ('cold', 'warm')
              for route in ('native', 'package')}
    with open('/tmp/hyprimate-compute-timing.lock', 'w') as lane:
        fcntl.flock(lane, fcntl.LOCK_EX | fcntl.LOCK_NB)
        if backend == 'drm-vkms':
            guest_quiet_environment(out)
        else:
            evidence.quiet_environment(out, node=node)
        for pair in range(args.pairs):
            order = list(groups)
            if pair % 2:
                order.reverse()
            for temperature, route in order:
                folder = out / f'{pair:03d}' / temperature / route
                result = run_observation(folder, plugin, node, manifest, route, temperature,
                                         args.cpu_affinity, root, backend)
                result['pair'] = pair
                evidence.save(folder / 'result.json', result)
                groups[temperature, route].append(result)
    comparisons = {}
    for temperature in ('cold', 'warm'):
        native, package = (groups[temperature, route] for route in ('native', 'package'))
        comparisons[temperature] = {
            'plugin_load_wall_ms_paired_native_over_package': evidence.matched_interval(
                [x['plugin_load']['wall_ms'] for x in native],
                [x['plugin_load']['wall_ms'] for x in package]),
            'draw_receipt_ms_pairs': [
                {'native': a['effect_draw_receipt']['request_to_first_draw_ms'],
                 'package': b['effect_draw_receipt']['request_to_first_draw_ms']}
                for a, b in zip(native, package)],
            'receipt_upper_bound_ms_pairs': [
                {'native': a['effect_draw_receipt']['request_to_positive_reply_ms'],
                 'package': b['effect_draw_receipt']['request_to_positive_reply_ms']}
                for a, b in zip(native, package)],
            'note': 'Receipt upper bounds are not exact latencies; do not interpret their ratios as frame comparisons.'}
    evidence.save(out / 'summary.json', {'comparisons': comparisons, 'diagnostic_only': True})
    print(f'Smoke cold setup diagnostics written to {out}.')


if __name__ == '__main__':
    main()

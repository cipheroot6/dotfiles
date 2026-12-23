#!/usr/bin/env python3
"""Run existing Smoke visual and two-client evidence on guest vkms.

These are private software-rendered diagnostics, not hardware qualification or
phase-locked native/package comparison. Each case retains its own failure.
"""
import contextlib
import io
import json
import os
from pathlib import Path
import subprocess
import sys
import traceback
import runpy
from types import SimpleNamespace

sys.path.insert(0, '/mnt/project/tests/nested')
import compute_evidence as evidence
import concurrent_window_evidence as concurrent
import smoke_native_evidence as smoke

OUT = Path('/evidence')
PLUGIN = Path('/mnt/artifacts/hyprimate.so')
PACKAGE = Path('/mnt/artifacts/smoke') / Path('/mnt/smoke-manifest').read_text().strip()
NODE = Path('/dev/dri/card0')
os.environ['HYPRIMATE_EVIDENCE_BACKEND'] = 'drm-vkms'


class GuestDrmSession(evidence.DrmSession):
    def __init__(self, *args, **kwargs):
        super().__init__(*args, **kwargs)
        if Path('/mnt/private-capture-timing').exists():
            self.env.update(LD_LIBRARY_PATH='/mnt/private-lib', HYPRLAND_PRIVATE_CAPTURE_TIMING='1')

    # The VM has private devtmpfs and no host input devices or compositor sockets.
    def wrap_argv(self, argv):
        return argv


evidence.DrmSession = GuestDrmSession


def visual(session, scale, manifest):
    monitor = smoke.scaled_monitor(session, scale)
    return {'monitor': monitor, 'stages': smoke.verify(session, manifest=manifest)}


def dual(session, mode):
    args = SimpleNamespace(style='smoke', mode=mode, scale=1, smoke=PACKAGE,
                           paper_move=None, paper_close=None, swarm=None,
                           strict_smoke=False, worker_receipts=False, overlap_close=False)
    return concurrent.run(session, args)


def paired_smoke(phase, concurrency, output_timing):
    import smoke_package_bench as benchmark
    benchmark.PROFILE_SECONDS = 9.0
    options = json.loads(Path('/mnt/smoke-witnesses').read_text())

    session_run = evidence.session_run
    quiet_environment = evidence.quiet_environment

    def guest_environment(out):
        processes = subprocess.run(['ps', '-eo', 'pid,ppid,args'], text=True,
                                   capture_output=True, check=True).stdout
        (out / 'processes.txt').write_text(processes)
        (out / 'gpu-environment.txt').write_text(
            'Software guest; host GPU and scheduler activity are not observable.\n')

    evidence.quiet_environment = guest_environment

    def guest_session_run(*args, **kwargs):
        # drm-vkms uses the same GLES 3.0 path as other guest Smoke workloads.
        kwargs['es30'] = True
        return session_run(*args, **kwargs)

    evidence.session_run = guest_session_run
    previous_argv = sys.argv
    try:
        sys.argv = ['smoke_package_bench.py', '--plugin', str(PLUGIN),
                    '--manifest', str(PACKAGE), '--render-node', str(NODE),
                    '--output', str(OUT / f'{phase}-pairs'), '--phase', phase,
                    '--pairs', Path('/mnt/smoke-pairs').read_text().strip(),
                    '--warmup', Path('/mnt/smoke-warmup').read_text().strip(),
                    *(['--concurrency', *map(str, concurrency), '--repeated-moves']
                      if concurrency else []),
                    *(['--output-timing'] if output_timing else []),
                    *(['--resume'] if options.get('resume') else []),
                    *(['--max-new-pairs', str(options['max_new_pairs'])]
                      if options.get('max_new_pairs') is not None else []),
                    *(['--phase-duration-ms', str(options['duration_ms'])]
                      if options.get('duration_ms') is not None else [])]
        benchmark.main()
    finally:
        sys.argv = previous_argv
        evidence.session_run = session_run
        evidence.quiet_environment = quiet_environment


def resize_pairs(output_timing):
    paired_smoke('resize', (), output_timing)
def close_pairs(output_timing):
    paired_smoke('close', (), output_timing)


def move_concurrency_pairs(output_timing):
    paired_smoke('move', (1, 2, 4, 8), output_timing)

def cold_pairs():
    import smoke_cold_bench as benchmark
    previous_argv = sys.argv
    try:
        sys.argv = ['smoke_cold_bench.py', '--plugin', str(PLUGIN),
                    '--manifest', str(PACKAGE), '--render-node', str(NODE),
                    '--output', str(OUT / 'cold-pairs'),
                    '--pairs', Path('/mnt/smoke-pairs').read_text().strip()]
        benchmark.main()
    finally:
        sys.argv = previous_argv


def run_paired_smoke():
    options = json.loads(Path('/mnt/smoke-witnesses').read_text())

    output_timing = options.get('output_timing', False)
    private_diagnostics = options.get('private_diagnostics')
    if private_diagnostics:
        os.environ['HYPRIMATE_SMOKE_PRIVATE_DIAGNOSTICS'] = private_diagnostics
    cases = []
    if options['resize_pairs']:
        cases.append(('resize-pairs', lambda: resize_pairs(output_timing)))
    if options['close_pairs']:
        cases.append(('close-pairs', lambda: close_pairs(output_timing)))
    if options['move_concurrency']:
        cases.append(('move-concurrency-pairs', lambda: move_concurrency_pairs(output_timing)))
    if options['cold_pairs']:
        cases.append(('cold-pairs', cold_pairs))
    failed = []
    statuses = {}
    for name, workload in cases:
        try:
            workload()
            if name != 'cold-pairs':
                phase = 'move' if name == 'move-concurrency-pairs' else name.removesuffix('-pairs')
                status = json.loads((OUT / f'{phase}-pairs' / 'status.json').read_text())
                if status.get('status') not in ('INCOMPLETE', 'COMPLETE'):
                    raise ValueError(f'invalid paired benchmark status for {name}')
                statuses[name] = status
        except Exception:
            failed.append(name)
            (OUT / name).mkdir(parents=True, exist_ok=True)
            (OUT / name / 'failure.txt').write_text(traceback.format_exc())
            traceback.print_exc()
    evidence.save(OUT / 'summary.json', {
        'cases': [name for name, _ in cases],
        'failed': failed,
        'benchmark_status': statuses,
        'status': ('FAILED' if failed else
                   'INCOMPLETE' if any(status['status'] == 'INCOMPLETE' for status in statuses.values())
                   else 'COMPLETE'),
        'qualified': False,
        'limitations': ['Private KVM guest with Mesa software GLES 3.0 and vkms; not physical-display '
                        'or hardware performance evidence.',
                        'Paired benchmark retains its own raw observations, provenance, and timing limits.',
                        'Host scheduler and other-job interference remain uncontrolled.']})
    if failed:
        raise SystemExit(1)
    print('HYPR_SMOKE_EVIDENCE_COMPLETE', flush=True)






def main():
    if list(Path('/dev/input').glob('event*')):
        raise RuntimeError('guest unexpectedly has input devices')
    witness_options = json.loads(Path('/mnt/smoke-witnesses').read_text())
    if (witness_options['resize_pairs'] or witness_options['close_pairs']
            or witness_options['move_concurrency'] or witness_options['cold_pairs']):
        run_paired_smoke()
        return
    modes = {p.parent.name: p.read_text() for p in Path('/sys/class/drm').glob('card*-*/modes')}
    evidence.save(OUT / 'available-modes.json', modes)
    cases = []
    for scale in (.75, 1.5):
        for mode in ('native', 'package'):
            manifest = PACKAGE if mode == 'package' else None
            cases.append((f'visual-{mode}-{scale}',
                          lambda s, scale=scale, manifest=manifest: visual(s, scale, manifest)))
    for mode in ('native', 'package'):
        cases.append((f'concurrent-{mode}-2', lambda s, mode=mode: dual(s, mode)))
    failed = []
    for name, workload in cases:
        print('HYPR_SMOKE_EVIDENCE_CASE', name, flush=True)
        output = OUT / name
        try:
            result = evidence.session_run(output, PLUGIN, NODE, 'native', workload, es30=True)
            evidence.save(output / 'observations.json', result)
        except Exception:
            failed.append(name)
            output.mkdir(parents=True, exist_ok=True)
            (output / 'failure.txt').write_text(traceback.format_exc())
            traceback.print_exc()
    witness_options = json.loads(Path('/mnt/smoke-witnesses').read_text())
    witness_commands = []
    if witness_options['four_window']:
        witness_commands.append(('four-window', [
            sys.executable, '/mnt/project/tests/nested/smoke_four_window_evidence.py',
            str(OUT / 'four-window'), '--plugin', str(PLUGIN), '--render-node', str(NODE),
            '--smoke', str(PACKAGE), '--scale', '1', '--es30', '--runtime-root', '/tmp']))
    if witness_options['workspace']:
        for scale in (0.75, 1.5):
            scale_label = '075' if scale == 0.75 else '150'
            witness_commands.append((f'workspace-{scale_label}', [
                sys.executable, '/mnt/project/tests/nested/smoke_workspace_evidence.py',
                '--plugin', str(PLUGIN), '--probe', '/mnt/artifacts/workspace-swipe-probe.so',
                '--package', str(PACKAGE), '--render-node', str(NODE), '--out',
                str(OUT / f'workspace-{scale_label}'), '--es30', '--scale', str(scale)]))
    for name, command in witness_commands:
        print('HYPR_SMOKE_WITNESS', name, flush=True)
        output = io.StringIO()
        previous_argv = sys.argv
        try:
            sys.argv = command[1:]
            with contextlib.redirect_stdout(output), contextlib.redirect_stderr(output):
                try:
                    runpy.run_path(command[1], run_name='__main__')
                except SystemExit as error:
                    if error.code not in (None, 0):
                        raise
        except BaseException:
            failed.append(name)
            traceback.print_exc(file=output)
        finally:
            sys.argv = previous_argv
        text = output.getvalue()
        (OUT / (name + '-runner.log')).write_text(text)
        if name in failed:
            folder = OUT / name
            folder.mkdir(parents=True, exist_ok=True)
            (folder / 'failure.txt').write_text(f'command: {command!r}\n{text}')
            print(text, file=sys.stderr, flush=True)
    evidence.save(OUT / 'summary.json', {
        'cases': [name for name, _ in cases] + [name for name, _ in witness_commands],
        'failed': failed,
        'limitations': ['Software GLES 3.0 and vkms in a private VM, not hardware evidence.',
                        'Visual captures are not phase-locked native/package comparisons.',
                        'Concurrent native/package cases exercise two clients; the optional four-window witness exercises package owners only.',
                        'The optional workspace witness exercises gestures, not paired end-to-end cost.']})
    if failed:
        raise SystemExit(1)
    print('HYPR_SMOKE_EVIDENCE_COMPLETE', flush=True)


if __name__ == '__main__':
    main()

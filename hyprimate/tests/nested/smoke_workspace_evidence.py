#!/usr/bin/env python3
"""Witness Smoke Move during native Rotation workspace gestures in private sessions.

Requires the diagnostics/WASM plugin and matching BUILD_TESTING swipe probe. Four
fresh nested sessions cover native/package and both during_workspace_switch values.
Captures are request-timed, not phase-locked; image differences are diagnostic only.
"""
import argparse
import json
import re
import os
import shutil
import signal
import sys
import tempfile
import time
from pathlib import Path

import compute_evidence as compute
import workspace_swipe_evidence as swipe
from smoke_native_evidence import scaled_monitor, smoke_settings
from smoke_package_bench import sweep


CASES = (('forward', 1, 2, 20, 10), ('reverse', 2, 1, -20, 10),
         ('cancel', 1, 1, 20, 2))


def drawn(report, domain, style):
    return sum(row.get('drawn_frames', 0) for row in report.get('styles', [])
               if row.get('domain') == domain and row.get('style') == style)


def stop_profile(session, label):
    report = json.loads(session.hc('hyprimate:profile', 'stop'))
    swipe.save(session.out / (label + '-profile.json'), report)
    swipe.require(not report.get('dropped_style_samples', 0) and
                  not report.get('dropped_monitor_samples', 0),
                  'Profiler dropped style or monitor observations')
    return report


def settled(session, expected, label):
    swipe.poll(session, lambda: swipe.workspace(session) == expected, f'workspace {expected}')
    previous = swipe.frame(session, label + '-first', session.action_ns)
    deadline = time.monotonic() + 12
    while time.monotonic() < deadline:
        current = swipe.frame(session, label, previous['presentation_ns'])
        if (current['visual_sha256'] == previous['visual_sha256'] and
                swipe.workspace(session) == expected):
            return current
        previous = current
        time.sleep(.025)
    raise RuntimeError(f'Workspace did not settle: {label}')


def focus(session, target, label):
    session.action_ns = time.monotonic_ns()
    session.hc('dispatch', f'hl.dsp.focus({{workspace={target}}})')
    return settled(session, target, label)


def configure(session, manifest, policy):
    settings = smoke_settings(manifest, 0 if manifest else None)
    session.hc('eval', 'hl.config({plugin={hyprimate={'
               'workspace={enabled=true,style="rotation"},'
               'window={enabled=true,style="smoke",during_workspace_switch=' +
               str(policy).lower() + ',' + settings + '}}}})')
    session.hc('eval', 'hl.animation({leaf="windowsMove",enabled=false})')
    for key, expected in (('workspace:enabled', True),
                          ('window:during_workspace_switch', policy)):
        value = json.loads(session.hc('-j', 'getoption', 'plugin:hyprimate:' + key))
        swipe.require(value.get('int', value.get('bool')) == expected,
                      f'Setting not applied: {key} {value}')


def prepare_fixtures(session):
    fixtures = json.loads((session.out / 'fixtures.json').read_text())
    for target in (1, 2):
        focus(session, target, f'fixture-{target}-before')
        session.hc('dispatch', 'hl.dsp.window.float({action="toggle"})')
        client = next((c for c in json.loads(session.hc('-j', 'clients'))
                       if c['address'] == fixtures[target - 1]['address']), None)
        swipe.require(client is not None,
                      f'Fixture {target} disappeared; inspect kitty-{target}.log')
        swipe.require(client.get('floating'), f'Fixture did not float: {client}')
        selector = 'window="address:' + client['address'] + '"'
        session.hc('eval', f'assert(hl.dispatch(hl.dsp.window.resize({{x=440,y=300,'
                   f'relative=false,{selector}}})).ok)')
        session.hc('eval', f'assert(hl.dispatch(hl.dsp.window.move({{x=90,y=100,'
                   f'relative=false,{selector}}})).ok)')
    return fixtures


def run_case(session, name, origin, destination, dx, count, fixture, route, *,
             require_projected_capture=False):
    case = dict(name=name, origin=origin, destination=destination, events=[], screenshots=[],
                milestones=[], passed=False)
    try:
        case['screenshots'].append(focus(session, origin, name + '-origin'))
        client = next((c for c in json.loads(session.hc('-j', 'clients'))
                       if c['address'] == fixture['address']), None)
        swipe.require(client is not None,
                      f'Fixture for workspace {origin} disappeared; inspect kitty-{origin}.log')
        case['source_before_sweep'] = dict(address=client['address'], workspace=client['workspace']['id'],
                                           at=client['at'], size=client['size'])
        start = client['at']
        target = (start[0] + (100 if start[0] < 150 else -100), start[1] + 40)
        case['sweep_target'] = target
        log_path = session.out / 'hyprland.log'
        log_offset = log_path.stat().st_size
        swipe.require(session.hc('hyprimate:profile', 'start') == 'ok', 'Diagnostics profiler unavailable')
        sweep(session, client, target)
        before = stop_profile(session, name + '-before')
        case['active_smoke_draws_before_turn'] = drawn(before, 'window', route)
        swipe.require(case['active_smoke_draws_before_turn'] > 0,
                      'No Smoke Move draws before gesture')
        swipe.require(drawn(before, 'window', 'shader' if route == 'smoke' else 'smoke') == 0,
                      'Unexpected Smoke route before gesture')
        swipe.require(session.hc('hyprimate:profile', 'start') == 'ok', 'Could not start turn profile')
        swipe.event(session, case, 'begin', expected=False)
        # These are input milestones, not measured compositor animation progress.
        selected = {0, count // 2, count - 1}
        for index in range(count):
            time.sleep(.016)
            swipe.event(session, case, 'update', dx, expected=True)
            if index in selected:
                event = case['events'][-1]
                capture_request_ns = time.monotonic_ns()
                image = swipe.frame(session, f'{name}-turn-{index + 1:02d}', event['request_ns'])
                case['screenshots'].append(image)
                case['milestones'].append(dict(
                    update=index + 1, updates_total=count, cumulative_dx=dx * (index + 1),
                    swipe_distance=300, nominal_input_fraction=abs(dx * (index + 1)) / 300,
                    event_request_ns=event['request_ns'], event_return_ns=event['return_ns'],
                    capture_request_ns=capture_request_ns, capture_return_ns=time.monotonic_ns(),
                    presentation_ns=image['presentation_ns'], screenshot=image['path'],
                    probe_active_after=event['active_after'], workspace_after=event['workspace_after']))
        swipe.event(session, case, 'end', expected=False)
        case['screenshots'].append(swipe.frame(session, name + '-after-end', session.action_ns))
        case['screenshots'].append(settled(session, destination, name + '-settled'))
        report = stop_profile(session, name + '-turn')
        case['turn_window_draws'] = drawn(report, 'window', route)
        case['turn_workspace_draws'] = drawn(report, 'workspace', 'rotation')
        case['turn_other_route_draws'] = drawn(report, 'window', 'shader' if route == 'smoke' else 'smoke')
        case['source_after_turn'] = next(
            (dict(address=c['address'], workspace=c['workspace']['id'], at=c['at'], size=c['size'])
             for c in json.loads(session.hc('-j', 'clients')) if c['address'] == fixture['address']), None)
        case['source_effect_draw_state'] = None
        case['source_effect_draw_state_note'] = (
            'Stock probe exposes gesture lifecycle, not source EffectDrawState or capture-local draw. '
            'Aggregate profiler counts cannot establish either at a milestone.')
        case['workspace_capture_setup_samples'] = sum(
            row.get('cpu', {}).get('setup', {}).get('wall', {}).get('samples', 0)
            for row in report.get('styles', [])
            if row.get('domain') == 'workspace' and row.get('style') == 'rotation')
        case['draw_scope_note'] = ('Turn profile spans the gesture and settling; aggregate window draws '
                                   'do not prove a draw occurred inside a workspace capture.')
        swipe.require(case['workspace_capture_setup_samples'] > 0,
                      'No Rotation workspace capture setup observed')
        if name != 'cancel':
            swipe.require(case['turn_workspace_draws'] > 0, 'No Rotation workspace draws observed')
        with log_path.open(errors='replace') as stream:
            stream.seek(log_offset)
            lines = list(stream)
        capture_lines = [line for line in lines
                         if line.startswith('[hyprimate] smoke-evidence workspace-capture ')]
        case['fallback_lines'] = [line.rstrip() for line in lines if 'using native fallback' in line]
        projected_capture_lines = [line for line in capture_lines
                                   if 'result=drawn' in line and 'path=isolated-capture' in line]
        case['isolated_capture_evidence'] = projected_capture_lines
        if require_projected_capture:
            swipe.require(bool(projected_capture_lines),
                          'No isolated projected WorkspaceSource draw evidence')
        swipe.require(not case['fallback_lines'] and not case['turn_other_route_draws'],
                      'Unexpected fallback during gesture')
        swipe.require('workspace transitions unavailable' not in swipe.logs(session),
                      'Workspace integration unavailable')
        case['passed'] = True
        return case
    except Exception as error:
        case['error'] = str(error)
        raise
    finally:
        swipe.save(session.out / (name + '-case.json'), case)

def compare_milestones(results):
    comparisons = []
    for policy in (False, True):
        pair = [r for r in results if r['during_workspace_switch'] == policy]
        if len(pair) != 2 or not all(r['passed'] for r in pair):
            continue
        native, package = pair
        for left, right in zip(native['cases'], package['cases']):
            for a, b in zip(left['milestones'], right['milestones']):
                source_a, source_b = left['source_before_sweep'], right['source_before_sweep']
                same_scene = (left['name'] == right['name'] and
                              all(source_a[k] == source_b[k] for k in ('workspace', 'at', 'size')) and
                              left['sweep_target'] == right['sweep_target'] and
                              all(native['monitor'][k] == package['monitor'][k]
                                  for k in ('width', 'height', 'scale', 'transform')) and
                              a['update'] == b['update'] and a['cumulative_dx'] == b['cumulative_dx'])
                comparison = dict(during_workspace_switch=policy, case=left['name'],
                                  update=a['update'], matched_recorded_scene_and_input=same_scene,
                                  native=a['screenshot'], package=b['screenshot'],
                                  mean_absolute_rgb_difference=None,
                                  note=('Diagnostic only: recorded geometry and input do not prove identical '
                                        'scenes or phase-locked captures.'))
                if same_scene:
                    with swipe.Image.open(a['screenshot']) as image_a, swipe.Image.open(b['screenshot']) as image_b:
                        comparison['mean_absolute_rgb_difference'] = compute.difference(
                            image_a.convert('RGB'), image_b.convert('RGB'))
                comparisons.append(comparison)
    return comparisons


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--plugin', required=True, type=lambda p: Path(p).resolve(strict=True))
    parser.add_argument('--probe', required=True, type=lambda p: Path(p).resolve(strict=True))
    parser.add_argument('--package', required=True, type=lambda p: Path(p).resolve(strict=True))
    parser.add_argument('--render-node', type=lambda p: Path(p).resolve(strict=True))
    parser.add_argument('--out', required=True, type=lambda p: Path(p).resolve())
    parser.add_argument('--es30', action='store_true', help='Force and verify software Mesa GLES 3.0')
    parser.add_argument('--scale', type=float, choices=(0.75, 1.0, 1.5), default=1.0,
                        help='Requested private output scale (default: 1)')
    args = parser.parse_args()
    backend = os.environ.get('HYPRIMATE_EVIDENCE_BACKEND', 'nested-wayland')
    if backend not in ('nested-wayland', 'drm-vkms'):
        parser.error(f'unknown evidence backend: {backend}')
    drm = backend == 'drm-vkms'
    args.render_node = args.render_node if drm else compute.resolve_render_node(args.render_node)
    if args.render_node is not None and not args.render_node.is_char_device():
        parser.error('--render-node must be a DRM character device')
    try:
        metadata = swipe.preflight(args, drm=drm)
    except Exception as error:
        parser.exit(2, f'Preflight failed: {error}\n')
    signal.signal(signal.SIGTERM, lambda *_: sys.exit(143))
    args.out.mkdir(parents=True, exist_ok=True)
    plugin, probe = args.out/'tested-hyprimate.so', args.out/'tested-workspace-swipe-probe.so'
    shutil.copyfile(args.plugin, plugin)
    shutil.copyfile(args.probe, probe)
    swipe.require(swipe.evidence.digest(plugin) == metadata['plugin_sha256'] and
                  swipe.evidence.digest(probe) == metadata['probe_sha256'], 'Plugin changed during copy')
    metadata.update(command=sys.argv, render_node=str(args.render_node) if args.render_node else None, es30=args.es30 or drm,
                    evidence_backend=backend, requested_scale=args.scale,
                    package=str(args.package), package_files_sha256={p.name: swipe.evidence.digest(p)
                    for p in sorted(args.package.parent.iterdir()) if p.is_file()},
                    visual_parity='inconclusive: request-timed captures are not phase-locked',
                    milestone_note=('Input fractions describe injected displacement, not measured native '
                                    'gesture or rendered animation progress.'))
    swipe.save(args.out/'environment.json', metadata)
    results = []
    matched_mode = None
    for route, manifest in (('smoke', None), ('shader', args.package)):
        for policy in (False, True):
            folder = args.out / f'{"native" if not manifest else "package"}-during-{str(policy).lower()}'
            folder.mkdir()
            result = dict(route=route, during_workspace_switch=policy, cases=[], passed=False,
                          visual_parity='inconclusive')
            results.append(result)
            with tempfile.TemporaryDirectory(prefix='ws-') as temporary:
                runtime = Path(temporary)
                runtime.chmod(0o700)
                session = (compute.DrmSession if drm else compute.Session)(
                    runtime, folder, plugin, args.render_node, 'native',
                    es30=args.es30 or drm,
                    child_env={'HYPRIMATE_SMOKE_SYNCHRONOUS_EVIDENCE': '1'})
                session.parent_mode = (None if drm else (1440, 900))
                try:
                    instance = swipe.boot(session, 'rotation', probe, False, drm=drm)
                    session.hypr_pid = instance['pid']
                    result['device'] = session.verify_device(hardware=not (args.es30 or drm))
                    monitor = scaled_monitor(session, args.scale)
                    mode = (monitor['width'], monitor['height'], monitor['refreshRate'])
                    if matched_mode is None:
                        matched_mode = mode
                    swipe.require(mode == matched_mode,
                                  f'Native/package physical modes differ: {matched_mode} vs {mode}')
                    result['physical_mode'] = mode
                    session.logical_size = swipe.logical_size(monitor)
                    session.frame_size = swipe.capture_size(monitor)
                    result['monitor'] = monitor
                    result['logical_geometry'] = session.logical_size
                    result['capture_pixel_geometry'] = session.frame_size
                    fixtures = prepare_fixtures(session)
                    configure(session, manifest, policy)
                    for name, origin, destination, dx, count in CASES:
                        result['cases'].append(run_case(
                            session, name, origin, destination, dx, count, fixtures[origin - 1], route,
                            require_projected_capture=bool(manifest and policy)))
                    result['passed'] = True
                except Exception as error:
                    result['error'] = str(error)
                    print(f'{folder.name}: FAIL: {error}', flush=True)
                finally:
                    session.cleanup()
                    swipe.save(folder/'observations.json', result)
                    swipe.save(args.out/'summary.json', results)
            if result['passed']:
                print(f'{folder.name}: PASS (visual parity inconclusive)', flush=True)
    swipe.save(args.out/'milestone-comparisons.json', compare_milestones(results))
    return 0 if all(result['passed'] for result in results) else 1


if __name__ == '__main__':
    sys.exit(main())

#!/usr/bin/env python3
"""Record native and packaged Burn motion in separate stock nested sessions.

The recordings are observations, not evidence of visual or timing equivalence.
"""
import argparse
import json
import os
from pathlib import Path
import sys
import threading
import time

import compute_evidence as evidence
from burn_package_evidence import DURATION, IDENT, sha256
from burn_capture_exclusion import enter_private_network_namespace, private_session
from construction_evidence import until
from cube_package_evidence import configure


FIXTURE = {'width': 440, 'height': 300, 'construction': 'light'}
OPEN_SECONDS = 3.5
MOVE_SECONDS = 3.5
RESIZE_SECONDS = 3.5
CLOSE_SECONDS = 3.5
AFTER_VISIBLE_SECONDS = 3.0
CLEANUP_SECONDS = 1.0


def record(session, manifest, mode, blur):
    session.hc('eval', 'hl.config({decoration={active_opacity=0.82,inactive_opacity=0.82,'
               'rounding=22,shadow={enabled=false},blur={enabled=' +
               ('true' if blur else 'false') + ',size=3,passes=2}}})')
    session.hc('eval', 'hl.animation({leaf="windowsMove",enabled=false}); '
               'hl.animation({leaf="fade",enabled=false})')
    selection = ('effect=' + json.dumps(str(manifest)) + ',effect_duration=' + str(DURATION)
                 if mode == 'package' else 'effect=""')
    burn_options = ',options={burn={duration=' + str(DURATION) + '}}'
    settings = ('workspace={enabled=false},window={enabled=true,style="burn",'
                'movement={enabled=true},open={enabled=true,' + selection + burn_options + '},'
                'close={enabled=true,' + selection + burn_options + '},move={' + selection + '},'
                'resize={' + selection + '}}')
    configure(session, settings)
    options = ('decoration:blur:enabled', 'decoration:active_opacity',
               'decoration:inactive_opacity', 'plugin:hyprimate:window:style',
               'plugin:hyprimate:window:open:effect', 'plugin:hyprimate:window:close:effect',
               'plugin:hyprimate:window:open:effect_duration',
               'plugin:hyprimate:window:close:effect_duration',
               'plugin:hyprimate:window:open:effect_parameters',
               'plugin:hyprimate:window:close:effect_parameters',
               'plugin:hyprimate:window:open:options:burn:duration',
               'plugin:hyprimate:window:close:options:burn:duration',
               'plugin:hyprimate:window:options:burn:ember_density',
               'plugin:hyprimate:window:options:burn:scorch_lifetime',
               'plugin:hyprimate:window:options:burn:healing_duration',
               'plugin:hyprimate:window:movement:options:burn:smoke_density',
               'plugin:hyprimate:window:close:options:burn:closing_style',
               'plugin:hyprimate:window:close:options:burn:debris_direction')
    readback = {name: json.loads(session.hc('-j', 'getoption', name)) for name in options}
    for phase in ('open', 'close'):
        actual = readback[f'plugin:hyprimate:window:{phase}:effect'].get('str', '')
        if actual != (str(manifest) if mode == 'package' else ''):
            raise RuntimeError(('effect selection not applied', phase, actual))
    for phase in ('open', 'close'):
        option = f'plugin:hyprimate:window:{phase}:options:burn:duration'
        value = readback[option]
        actual = value.get('int', value.get('float'))
        if actual is None or abs(actual - DURATION) > .0001:
            raise RuntimeError(('Burn duration not applied', phase, actual))
    if bool(readback['decoration:blur:enabled'].get('bool',
            readback['decoration:blur:enabled'].get('int'))) != blur:
        raise RuntimeError('blur setting did not stick')
    time.sleep(1.45)
    session.hc('dismissnotify', '-1')
    (session.out / 'construction.lua').write_text(
        (session.runtime / 'construction.lua').read_text(), encoding='utf-8')
    frames_dir = session.out / 'frames'
    frames_dir.mkdir()
    frames = []
    failures = []
    stop = threading.Event()
    ready = threading.Event()
    origin = time.monotonic_ns()

    def capture():
        try:
            while not stop.is_set():
                name = f'{len(frames):06d}.png'
                start = time.monotonic_ns()
                session.outer_snap('frames/' + name.removesuffix('.png'))
                end = time.monotonic_ns()
                frames.append({'image': 'frames/' + name, 'capture_start_ns': start,
                               'capture_end_ns': end})
                ready.set()
        except BaseException as exc:
            failures.append(exc)
            ready.set()

    thread = threading.Thread(target=capture, name='outer-capture')
    thread.start()
    actions = {}
    try:
        if not ready.wait(15) or failures:
            raise RuntimeError('initial capture failed or timed out') from (failures[0] if failures else None)
        actions['open_request_ns'] = time.monotonic_ns()
        session.send('open', IDENT, **FIXTURE)
        actions['open_send_return_ns'] = time.monotonic_ns()
        client = until(lambda: session.lookup(IDENT), session.scene)
        actions['mapped_observed_ns'] = time.monotonic_ns()
        if client['size'] != [FIXTURE['width'], FIXTURE['height']]:
            raise RuntimeError(('unexpected fixture size', client))
        time.sleep(max(0, actions['open_request_ns'] / 1e9 + OPEN_SECONDS - time.monotonic()))
        move_to = [client['at'][0] + 120, client['at'][1] + 80]
        selector = json.dumps('address:' + client['address'])
        actions['move_request_ns'] = time.monotonic_ns()
        session.hc('eval', f'assert(hl.dispatch(hl.dsp.window.move({{x={move_to[0]},y={move_to[1]},'
                   f'relative=false,window={selector}}})).ok)')
        actions['move_dispatch_return_ns'] = time.monotonic_ns()
        moved = until(lambda: (item := session.lookup(IDENT)) and
                      item['address'] == client['address'] and item['at'] == move_to and item, session.scene)
        actions['move_geometry_observed_ns'] = time.monotonic_ns()
        time.sleep(max(0, actions['move_request_ns'] / 1e9 + MOVE_SECONDS - time.monotonic()))
        resize_to = [FIXTURE['width'] + 80, FIXTURE['height'] + 60]
        actions['resize_request_ns'] = time.monotonic_ns()
        session.hc('eval', f'assert(hl.dispatch(hl.dsp.window.resize({{x={resize_to[0]},y={resize_to[1]},'
                   f'relative=false,window={selector}}})).ok)')
        actions['resize_dispatch_return_ns'] = time.monotonic_ns()
        resized = until(lambda: (item := session.lookup(IDENT)) and
                        item['address'] == client['address'] and item['size'] == resize_to and item, session.scene)
        actions['resize_geometry_observed_ns'] = time.monotonic_ns()
        time.sleep(max(0, actions['resize_request_ns'] / 1e9 + RESIZE_SECONDS - time.monotonic()))
        actions['close_request_ns'] = time.monotonic_ns()
        session.send('close', IDENT)
        actions['close_send_return_ns'] = time.monotonic_ns()
        until(lambda: not session.lookup(IDENT), session.scene)
        actions['unmapped_observed_ns'] = time.monotonic_ns()
        time.sleep(max(0, actions['close_request_ns'] / 1e9 + CLOSE_SECONDS - time.monotonic()))
        actions['after_visible_period_start_ns'] = time.monotonic_ns()
        time.sleep(AFTER_VISIBLE_SECONDS)
        actions['cleanup_period_start_ns'] = time.monotonic_ns()
        time.sleep(CLEANUP_SECONDS)
    finally:
        stop.set()
        thread.join()
    if failures:
        raise RuntimeError('frame capture failed') from failures[0]
    end = time.monotonic_ns()
    for index, frame in enumerate(frames):
        start = frame['capture_start_ns']
        frame['recording_offset_seconds'] = (start - origin) / 1e9
        frame['open_offset_seconds'] = (start - actions['open_request_ns']) / 1e9
        frame['move_offset_seconds'] = (start - actions['move_request_ns']) / 1e9
        frame['resize_offset_seconds'] = (start - actions['resize_request_ns']) / 1e9
        frame['close_offset_seconds'] = (start - actions['close_request_ns']) / 1e9
        frame['duration_seconds'] = ((frames[index + 1]['capture_start_ns'] if index + 1 < len(frames)
                                      else end) - start) / 1e9
        frame['period'] = ('before_open' if start < actions['open_request_ns'] else
                           'open' if start < actions['move_request_ns'] else
                           'move' if start < actions['resize_request_ns'] else
                           'resize' if start < actions['close_request_ns'] else
                           'close' if start < actions['after_visible_period_start_ns'] else
                           'after_visible_period' if start < actions['cleanup_period_start_ns'] else
                           'cleanup_period')
    return {'mode': mode, 'blur': blur, 'fixture_id': IDENT, 'fixture': FIXTURE,
            'mapped_client': client, 'moved_client': moved, 'resized_client': resized,
            'monitor': session.monitor(), 'configuration': settings,
            'configuration_readback': readback, 'package_duration_ms': DURATION,
            'actions_monotonic_ns': actions, 'recording_start_monotonic_ns': origin,
            'recording_end_monotonic_ns': end, 'frames': frames,
            'limitations': ['Capture timestamps bracket outer display capture, not compositor presentation.',
                            'The after-visible and cleanup periods are scheduled labels, not proof that visible effects or resources ended.',
                            'Cleanup period precedes session teardown; it does not prove resource retirement.',
                            'Separate sessions and sampled frames do not establish route, visual, or timing equivalence.']}


def write_player(out, result):
    payload = json.dumps(result['frames']).replace('<', '\\u003c')
    (out / 'playback.html').write_text('''<!doctype html><meta charset="utf-8">
<title>Burn motion recording</title><h1>Burn motion recording</h1>
<p>Capture-start timing; screenshots are not presentation timestamps. No equivalence is implied.</p>
<button id="play">Play / restart</button><p id="info"></p><img id="frame" style="max-width:100%">
<script>
const frames = ''' + payload + ''';
let timer;
document.getElementById('play').onclick = () => {
  clearTimeout(timer); let i = 0;
  function next() {
    if (i >= frames.length) return;
    const f = frames[i++]; document.getElementById('frame').src = f.image;
    document.getElementById('info').textContent = `${f.period} | open ${f.open_offset_seconds.toFixed(3)} s | close ${f.close_offset_seconds.toFixed(3)} s | frame ${i}/${frames.length}`;
    timer = setTimeout(next, Math.max(0, f.duration_seconds * 1000));
  } next();
};
</script>''', encoding='utf-8')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('output', type=Path)
    parser.add_argument('--plugin', required=True, type=Path)
    parser.add_argument('--render-node', type=Path,
                        help='override the active compositor GPU DRM render node')
    parser.add_argument('--package', required=True, type=Path, help='Burn package effect.json')
    parser.add_argument('--runtime-root', type=Path)
    parser.add_argument('--blur', choices=('off', 'on', 'both'), default='both')
    parser.add_argument('--private-net-parent', help=argparse.SUPPRESS)
    args = parser.parse_args()
    enter_private_network_namespace(sys.argv, args.private_net_parent)
    plugin, manifest = (path.resolve(strict=True) for path in (args.plugin, args.package))
    node = evidence.resolve_render_node(args.render_node)
    if not plugin.is_file() or not manifest.is_file():
        parser.error('expected a plugin and package manifest')
    declared = json.loads(manifest.read_text()).get('events', [])
    if not {'open', 'close'}.issubset(declared):
        parser.error('package must declare open and close events')
    if os.environ.get('HYPRIMATE_EVIDENCE_BACKEND', 'nested-wayland') != 'nested-wayland':
        parser.error('this recording requires the stock nested-wayland backend')
    root = args.runtime_root.resolve(strict=True) if args.runtime_root else Path('/tmp')
    for blur in [b for b in (False, True) if args.blur == 'both' or (args.blur == 'on') == b]:
        for mode in ('native', 'package'):
            out = args.output.resolve() / ('blur-on' if blur else 'blur-off') / mode
            out.mkdir(parents=True, exist_ok=False)
            with private_session(out, plugin, node, root) as session:
                result = record(session, manifest, mode, blur)
            result.update(invocation=sys.argv, plugin_sha256=sha256(plugin),
                          manifest_path=str(manifest), declared_events=declared,
                          package_artifacts={file.name: sha256(file) for file in sorted(manifest.parent.iterdir())
                                             if file.is_file()})
            fixture_dir = Path(__file__).resolve().parent
            result['scene_provenance'] = {
                name: {'path': str(fixture_dir / name), 'sha256': sha256(fixture_dir / name)}
                for name in ('paper_scene.py', 'burn_evidence.py', 'hyprland.lua')}
            evidence.save(out / 'motion.json', result)
            write_player(out, result)
            print(f'{mode}, blur {"on" if blur else "off"}: recording written to {out}')


if __name__ == '__main__':
    main()

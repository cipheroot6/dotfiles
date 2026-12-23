#!/usr/bin/env python3
"""Measure scalar/optimized Swarm in real private compositor workloads.

Seeds and phases are not matched here. CPU-only deterministic probes are the
numerical oracle; this records route ownership, frame/calling-thread timings,
real output images, and concurrent independently addressed clients.
"""
import argparse
import hashlib
import json
from pathlib import Path
import time

from PIL import Image, ImageChops

import compute_evidence as evidence
from cube_package_evidence import configure
from swarm_close_evidence import configure_events, profile, require
from swarm_open_evidence import (SWARM_OPTIONS, package_artifacts,
                                 require_package_selection, stable_wallpaper)
SIZE = (400, 260)
ORIGINS = ((100, 120), (700, 520))
OFFSETS = ((70, 20), (-45, 40), (50, -25), (-30, -15))


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def disable(session):
    configure(session, 'workspace={enabled=false},window={enabled=false}')


def select(session, package, count, public_builtin=False):
    options = dict(SWARM_OPTIONS, count=count)
    if public_builtin:
        configure_events(session, None, 'fresh', parameters=options, close_enabled=False)
        return options
    parameters = json.dumps(json.dumps(options))
    native = 'sprite="spider",' + ','.join(
        ('agility' if key == 'responsiveness' else key) + '=' + str(value)
        for key, value in options.items())
    configure(session, 'workspace={enabled=false},window={enabled=true,style="swarm",'
              f'options={{swarm={{{native}}}}},movement={{enabled=false}},'
              'open={enabled=false,effect=""},close={enabled=false,effect=""},'
              f'move={{effect={json.dumps(str(package))},effect_duration=12000,'
              f'effect_parameters={parameters}}},resize={{effect=""}}' + '}')
    return options


def lookup(session, ident):
    return session.lookup(ident)


def outside_pixels(image, background, boxes):
    require(image.size == background.size, ('output capture size changed', image.size, background.size))
    delta = ImageChops.difference(image, background).convert('RGB')
    delta.paste((0, 0, 0), (4, 4, 84, 28))
    for x, y, width, height in boxes:
        left, top = max(0, x), max(0, y)
        right, bottom = min(image.width, x + width), min(image.height, y + height)
        if left < right and top < bottom:
            delta.paste((0, 0, 0), (left, top, right, bottom))
    return sum(delta.convert('L').histogram()[18:])


def exact_wallpaper(image, background):
    if image.size != background.size or image.mode != background.mode:
        return False
    delta = ImageChops.difference(image, background)
    delta.paste((0, 0, 0), (4, 4, 84, 28))
    return delta.getbbox() is None


def cleanup(session, identifiers, background, name):
    disable(session)
    for ident in identifiers:
        session.send('close', ident)
    evidence.until(lambda: not any(lookup(session, ident) for ident in identifiers), session.scene)
    evidence.until(lambda: exact_wallpaper(session.snap(name), background), session.hypr)


def move_draw_count(report, route_style):
    return sum(row.get('drawn_frames', 0) for row in report.get('styles', [])
               if row.get('domain') == 'window' and row.get('style') == route_style
               and row.get('operation') in ('move', 'shared'))


def crop_activity(before, after, boxes):
    delta = ImageChops.difference(before, after).convert('RGB')
    active = 0
    for x, y, width, height in boxes:
        left, top = max(0, x), max(0, y)
        right, bottom = min(after.width, x + width), min(after.height, y + height)
        if left < right and top < bottom:
            active += sum(delta.crop((left, top, right, bottom)).convert('L').histogram()[18:])
    return active


def run(session, package, args, public_candidate=False):
    route_style = 'swarm' if public_candidate else 'shader'
    session.hc('eval', 'hl.monitor({output=' + json.dumps(session.output) +
               ',mode="1280x960@60",position="0x0",scale=1});'
               'hl.animation({leaf="windowsIn",enabled=false});'
               'hl.animation({leaf="windowsMove",enabled=false});'
               'hl.animation({leaf="fade",enabled=false});'
               'hl.config({decoration={blur={enabled=false}}})')
    evidence.until(lambda: (m := session.monitor()) and
                   (m['width'], m['height'], m['scale']) == (1280, 960, 1), session.hypr)
    disable(session)
    background = stable_wallpaper(session)
    package_audit = package_artifacts(package)
    description = package_audit['description']
    buffers = description.get('buffers', {})
    old_sp7_layout = ('cut_vertices' in buffers and
                      any(p.get('name') == 'disc_cuts' for p in description.get('passes', [])))
    if public_candidate:
        execution_route = 'public built-in Swarm'
        asset_manifest_role = 'installed-prefix asset audit only; candidate execution uses built-in Swarm'
    elif old_sp7_layout:
        execution_route = 'older expanded SP7 package control'
        asset_manifest_role = 'executed older expanded SP7 package'
    else:
        execution_route = 'explicit package effect'
        asset_manifest_role = 'executed package effect'
    cases = []
    for count in args.counts:
        for concurrent in args.windows:
            for repetition in range(args.repetitions):
                name = f'n{count}-w{concurrent}-r{repetition}'
                identifiers = [f'swarm-math-{name}-{index}' for index in range(concurrent)]
                clients = []
                options = select(session, package, count, public_builtin=public_candidate)
                selection = None
                memory = {'baseline': evidence.snapshot_process(session.hypr.pid)}
                for index, ident in enumerate(identifiers):
                    session.send('open', ident, width=SIZE[0], height=SIZE[1],
                                 construction='light' if index == 0 else 'dark', image=True)
                    client = evidence.until(lambda ident=ident: lookup(session, ident), session.scene)
                    session.move(client, *ORIGINS[index])
                    clients.append(client)
                evidence.until(lambda: all(
                    (client := lookup(session, ident)) and tuple(client['at']) == ORIGINS[index]
                    and tuple(client['size']) == SIZE for index, ident in enumerate(identifiers)), session.hypr)
                require(len({c['address'] for c in clients}) == concurrent, 'client addresses are not independent')
                if public_candidate:
                    configure_events(session, None, 'move', parameters=options, close_enabled=False)
                    selection = require_package_selection(session, package, 'move', options, None, builtin=True)
                else:
                    session.hc('eval', 'hl.config({plugin={hyprimate={window={movement={enabled=true}}}}})')
                    selection = require_package_selection(session, package, 'move', options, 12000)
                log_offset = session.instance_log.stat().st_size
                profile(session, 'start')
                owners = []
                first_visible = None
                for index, client in enumerate(clients):
                    before_frame = session.snap(name + f'-owner-{index}-before')
                    before_draws = move_draw_count(profile(session, 'report'), route_style)
                    request_ns = time.monotonic_ns()
                    target = (ORIGINS[index][0] + OFFSETS[0][0], ORIGINS[index][1] + OFFSETS[0][1])
                    session.move(client, *target)
                    evidence.until(lambda client=client, index=index, target=target:
                                   (c := lookup(session, identifiers[index])) and tuple(c['at']) == target,
                                   session.hypr)
                    box = (round(target[0]), round(target[1]), SIZE[0], SIZE[1])

                    def visible_capture():
                        frame = session.snap(name + f'-owner-{index}-first-visible')
                        captured_ns = time.monotonic_ns()
                        changed = crop_activity(before_frame, frame,
                                                [box, (ORIGINS[index][0], ORIGINS[index][1], SIZE[0], SIZE[1])])
                        return dict(frame=frame, captured_ns=captured_ns, crop_changed_pixels=changed) if changed else None

                    visible = evidence.until(visible_capture, session.hypr)
                    after_draws = move_draw_count(profile(session, 'report'), route_style)
                    require(after_draws > before_draws,
                            (name, 'owner request produced no actual profiler Move draw delta',
                             client['address'], before_draws, after_draws))
                    owner = dict(address=client['address'], pid=client['pid'], target=target,
                                 request_ns=request_ns, profiler_move_draws_before=before_draws,
                                 profiler_move_draws_after=after_draws,
                                 profiler_move_draw_delta=after_draws - before_draws,
                                 profiler_owner_correlation='only this client moved between aggregate profiler snapshots; no stable per-window profiler ID',
                                 visible_crop_changed_pixels=visible['crop_changed_pixels'],
                                 first_visible_capture_completed_ns=visible['captured_ns'])
                    owners.append(owner)
                    if first_visible is None:
                        first_visible = dict(request_ns=request_ns,
                            captured_ns=visible['captured_ns'],
                            latency_ms=(visible['captured_ns'] - request_ns) / 1e6,
                            changed_pixels_in_owner_crop=visible['crop_changed_pixels'],
                            metric='request to first sampled output screenshot with changed owner crop; not presentation/scanout')
                    memory['active_1_owner' if index == 0 else 'active_2_owner'] = (
                        evidence.snapshot_process(session.hypr.pid))
                cadence_ms = []
                started = time.monotonic()
                previous_capture_ns = None
                trace = []
                for step in range(args.steps):
                    dx, dy = OFFSETS[step % len(OFFSETS)]
                    commands = []
                    targets = []
                    for index, client in enumerate(clients):
                        x, y = ORIGINS[index]
                        target = (x + dx, y + dy)
                        targets.append(target)
                        selector = json.dumps('address:' + client['address'])
                        commands.append('assert(hl.dispatch(hl.dsp.window.move({'
                                        f'x={target[0]},y={target[1]},relative=false,window={selector}'
                                        '})).ok)')
                    request_ns = time.monotonic_ns()
                    session.hc('eval', ';'.join(commands))
                    deadline = started + (step + 1) * args.interval
                    time.sleep(max(0, deadline - time.monotonic()))
                    image = session.snap(name + f'-active-{step:03d}')
                    capture_ns = time.monotonic_ns()
                    if previous_capture_ns is not None:
                        cadence_ms.append((capture_ns - previous_capture_ns) / 1e6)
                    previous_capture_ns = capture_ns
                    boxes = [(round(x), round(y), SIZE[0], SIZE[1]) for x, y in targets]
                    changed = outside_pixels(image, background, boxes)
                    trace.append(dict(step=step, targets=targets, request_ns=request_ns,
                                      capture_completed_ns=capture_ns, changed_pixels_outside_windows=changed))
                elapsed = time.monotonic() - started
                report = profile(session, 'stop')
                image = session.snap(name + '-final-active')
                require(outside_pixels(image, background,
                                       [(round(x), round(y), SIZE[0], SIZE[1])
                                        for x, y in [row['target'] for row in owners]]) > 0,
                        (name, 'live output contains no visible package clients'))
                with session.instance_log.open(errors='replace') as stream:
                    stream.seek(log_offset)
                    fallbacks = [line.rstrip() for line in stream if 'using native fallback' in line]
                rows = [row for row in report.get('styles', [])
                        if row['domain'] == 'window' and row.get('drawn_frames', 0)]
                require(rows and all(row['style'] == route_style for row in rows),
                        (name, 'unexpected or absent selected Swarm rendering route', rows, route_style))
                require(not fallbacks, (name, 'unexpected package/native fallback', fallbacks))
                cleanup(session, identifiers, background, name + '-erased')
                memory['settled'] = evidence.snapshot_process(session.hypr.pid)
                case = dict(name=name, count=count, concurrent=concurrent, repetition=repetition,
                            package_selection=selection, clients=[dict(address=c['address'], pid=c['pid']) for c in clients],
                            owners=owners, trace=trace, output_capture_cadence_ms=
                            dict(samples=len(cadence_ms), percentiles=evidence.percentiles(cadence_ms),
                                 metric='interval between completed whole-output screenshots'),
                            request_to_first_visible_output_capture=first_visible,
                            elapsed_seconds=elapsed, profile=report, settled_wallpaper_exact=True,
                            compositor_memory_rss_pss=memory, fallback_lines=fallbacks)
                cases.append(case)
                evidence.save(session.out / (name + '.json'), case)
    result = dict(cases=cases, monitor=session.monitor(), package=package_audit,
                  wasm_sha256=digest(package.parent / 'simulation.wasm'),
                  execution_route=execution_route, asset_manifest_role=asset_manifest_role,
                  scope='Stock private output; independent production seeds.',
                  metrics=['RSS/PSS are process-wide compositor snapshots, not animation-owned allocations.',
                           'Capture cadence and request-to-first-visible are completed whole-output screenshot measurements, not per-window presentation, scanout, or GPU time.',
                           'Per-owner profiler deltas are correlated to sequential real window move requests; screenshot timing is not per-window presentation or scanout.'])
    evidence.save(session.out / 'measurements.json', result)
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('output', type=Path)
    parser.add_argument('--baseline-plugin', type=Path, required=True)
    parser.add_argument('--candidate-plugin', type=Path, required=True)
    parser.add_argument('--baseline-package', type=Path, required=True)
    parser.add_argument('--candidate-package', type=Path, required=True)
    parser.add_argument('--render-node', type=Path,
                        help='override the active compositor GPU DRM render node')
    parser.add_argument('--counts', type=int, nargs='+', default=[1, 17, 250, 400])
    parser.add_argument('--windows', type=int, nargs='+', choices=[1, 2], default=[1, 2])
    parser.add_argument('--repetitions', type=int, default=3)
    parser.add_argument('--steps', type=int, default=12)
    parser.add_argument('--public-candidate', action='store_true',
                        help='run candidate through public built-in Swarm; candidate package remains an asset audit only')
    args = parser.parse_args()
    if (any(count < 1 or count > 400 for count in args.counts) or args.repetitions < 1
            or args.steps < 4 or not 0 < args.interval <= .25):
        parser.error('counts must be 1..400, repetitions positive, steps >=4, interval in (0,.25]')
    args.output = args.output.resolve()
    packages = {}
    plugins = {}
    for label in ('baseline', 'candidate'):
        plugins[label] = getattr(args, label + '_plugin').resolve(strict=True)
        package = getattr(args, label + '_package').resolve(strict=True)
        packages[label] = package_artifacts(package)
    results = {}
    node = evidence.resolve_render_node(args.render_node)
    for label in ('baseline', 'candidate'):
        package = getattr(args, label + '_package').resolve(strict=True)
        results[label] = evidence.session_run(args.output / label, plugins[label],
                                              node, 'auto',
                                              lambda session, package=package, public=(label == 'candidate' and args.public_candidate):
                                                  run(session, package, args, public_candidate=public))
        results[label]['plugin_sha256'] = digest(plugins[label])
        results[label]['package'] = packages[label]
    print(f'Swarm live measurements written to {args.output}')


if __name__ == '__main__':
    main()

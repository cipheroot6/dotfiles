#!/usr/bin/env python3
"""Exercise fresh and interrupted Swarm Close in a private compositor."""
import argparse
import json
from pathlib import Path
import subprocess as sp
import time

from PIL import Image, ImageChops

import compute_evidence as evidence
from cube_package_evidence import configure
from swarm_open_evidence import (SIZE, SWARM_OPTIONS, changed_pixels_outside, fixture_geometry,
                                 open_fixture, package_artifacts, require_package_selection,
                                 stable_wallpaper)


DURATION_MS = 1400
IDENT = 'swarm-close-reference'


def require(condition, detail):
    if not condition:
        raise RuntimeError(detail)


def configure_events(session, manifest, prior, *, parameters=None, close_enabled=True):
    movement = prior in ('move', 'open-move')
    opening = prior in ('open', 'open-move', 'late-protection', 'locked')
    opening_duration = 12000 if prior == 'locked' else DURATION_MS
    active_parameters = SWARM_OPTIONS if parameters is None else parameters

    if manifest is None:
        public_options = {'sprite': 'spider'}
        for name, value in active_parameters.items():
            public_options['agility' if name == 'responsiveness' else name] = value
        option_text = ','.join(f'{name}={json.dumps(value, separators=(",", ":"))}'
                               for name, value in public_options.items())
        settings = ('workspace={enabled=false},window={enabled=true,style="swarm",'
                    f'options={{swarm={{{option_text}}}}},'
                    f'movement={{enabled={str(movement).lower()}}},')

        def native_event(duration, enabled):
            native_duration = duration if enabled else 0
            return (f'enabled={str(enabled).lower()},options={{swarm={{duration={native_duration}}}}},'
                    'effect="",effect_duration=0,effect_parameters="{}"')

        configure(session, settings +
                  'open={' + native_event(opening_duration, opening) + '},' +
                  'close={' + native_event(DURATION_MS, close_enabled) + '},' +
                  'move={effect="",effect_duration=0,effect_parameters="{}"},' +
                  'resize={effect=""}' + '}')
    else:
        params = json.dumps(json.dumps(active_parameters))
        settings = ('workspace={enabled=false},window={enabled=true,style="swarm",'
                    'options={swarm={sprite="spider",count=250,speed=1400,stagger=0.6,cohesion=0.5,'
                    'separation=0.5,agility=0.5,settling=0.5,wander=0.5,variation=0.5}},'
                    f'movement={{enabled={str(movement).lower()}}},')

        def package_event(duration, selected, enabled=None):
            enabled_field = '' if enabled is None else f'enabled={str(enabled).lower()},'
            effect = json.dumps(str(manifest)) if selected else '""'
            return (enabled_field + f'options={{swarm={{duration={duration}}}}},effect={effect},'
                    f'effect_duration={duration},effect_parameters={params}')

        configure(session, settings +
                  'open={' + package_event(opening_duration, opening, opening) + '},' +
                  'close={' + package_event(DURATION_MS, close_enabled, close_enabled) + '},' +
                  'move={' + package_event(12000, movement) + '},resize={effect=""}' + '}')
    session.hc('eval', 'hl.animation({leaf="windowsMove",enabled=false}); '
               'hl.animation({leaf="fade",enabled=false})')


def count_frames(report, operation, route):
    return sum(row['drawn_frames'] for row in report.get('styles', [])
               if row['domain'] == 'window' and row['style'] == route and
               row['operation'] == operation)


def profile(session, command):
    result = session.hc('hyprimate:profile', command)
    return result if command == 'start' else json.loads(result)
def complete_json_rows(path):
    lines = path.read_text(errors='replace').split('\n')[:-1]
    return [json.loads(line) for line in lines if line.startswith('{')]


def wait_capture_rows(log, process, count, detail, timeout=10):
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        rows = complete_json_rows(log)
        if len(rows) >= count or process.poll() is not None:
            return rows
        time.sleep(.05)
    raise RuntimeError((detail, 'timed out waiting for capture protocol result',
                        log.read_text(errors='replace')))


def sentinel_pixels(image, origin, scale, size):
    x, y = origin
    left = round((x + size[0] - 5) * scale)
    top = round((y + size[1] * .27) * scale)
    right = round((x + size[0]) * scale)
    bottom = round((y + size[1] * .46) * scale)
    return sum(1 for r, g, b in image.crop((left, top, right, bottom)).getdata()
               if b >= 220 and r <= 100 and g <= 80)


def verify(session, manifest, scale, size=SIZE, output_size=None, lock_client=None,
           capture_client=None):
    monitor, home = fixture_geometry(session, scale, size, (IDENT, 'protected'), output_size)
    padding = 2
    physical = lambda value: round(value * scale)
    background = stable_wallpaper(session)
    require(background.size == (monitor['width'], monitor['height']),
            ('expected physical screenshot dimensions', background.size, monitor))
    cases = ('fresh', 'open', 'open-move', 'move', 'protected', 'late-protection', 'locked')
    observations = {}
    for case in cases:
        prefix = 'builtin-' + case
        ident = 'protected' if case == 'protected' else IDENT
        configure_events(session, None, case)
        selection = require_package_selection(session, manifest, 'close', SWARM_OPTIONS,
                                              DURATION_MS, builtin=True)
        if case in ('open', 'open-move', 'late-protection', 'locked'):
            selection['open'] = require_package_selection(
                session, manifest, 'open', SWARM_OPTIONS,
                12000 if case == 'locked' else DURATION_MS, builtin=True)
        if case in ('move', 'open-move'):
            selection['move'] = require_package_selection(
                session, manifest, 'move', SWARM_OPTIONS, None, builtin=True)
        log_start = session.instance_log.stat().st_size
        session.hc('hyprimate:profile', 'start')
        started = time.monotonic()
        client = open_fixture(session, ident, size)
        require(tuple(client['at']) == home and tuple(client['size']) == size,
                (prefix, 'unexpected client geometry', client))
        if case == 'protected':
            require(session.hc('getprop', 'address:' + client['address'], 'no_screen_share') == 'true',
                    'protected Close control did not carry native protection')

        open_draws_before_move = 0
        if case in ('move', 'open-move'):
            delay = .30 if case == 'open-move' else .60
            time.sleep(max(0, started + delay - time.monotonic()))
            if case == 'open-move':
                before_move_report = profile(session, 'report')
                open_draws_before_move = sum(count_frames(before_move_report, op, 'swarm')
                                             for op in ('open', 'shared'))
            for index in range(1, 11):
                x, y = home[0] + 24 * index, home[1] + 12 * index
                require(all(value * scale == round(value * scale) for value in
                            (x - padding, y - padding)),
                        (prefix, 'Move step is not device aligned', x, y, scale))
                session.move(client, x, y)
                time.sleep(.022)
            moved = session.lookup(ident)
            require(moved and moved['at'] == [home[0] + 240, home[1] + 120],
                    (prefix, 'translation did not reach fixture target', moved))
            origin = tuple(moved['at'])
        else:
            origin = home
            delay = .95 if case == 'late-protection' else .56 if case == 'open' else .65
            time.sleep(max(0, started + delay - time.monotonic()))

        source_box = tuple(physical(value) for value in
                           (origin[0] - padding, origin[1] - padding,
                            origin[0] + size[0] + padding, origin[1] + size[1] + padding))
        capture_edges = (origin[0] - padding, origin[1] - padding,
                         origin[0] + size[0] + padding, origin[1] + size[1] + padding)
        require(all(value * scale == round(value * scale) for value in capture_edges),
                (prefix, 'source region is not device aligned', origin, size, scale))
        prior_draws = 0
        first_active = None
        if case in ('open', 'open-move', 'move', 'late-protection', 'locked'):
            prior = session.snap(prefix + '-before-close')
            prior.crop(source_box).save(session.out / f'{prefix}-active-source.png')
            outside_before = changed_pixels_outside(prior, background, source_box)
            prior_report = profile(session, 'report')
            operations = (('open', 'shared') if case in ('open', 'late-protection', 'locked')
                          else ('open', 'move', 'shared'))
            prior_draws = sum(count_frames(prior_report, op, 'swarm') for op in operations)
            first_active = dict(source_window_address=client['address'],
                                outside_source_pixels=outside_before, profile_frames=prior_draws,
                                source_crop=list(source_box))
            require(outside_before > 10 and prior_draws > 0,
                    (prefix, 'public Swarm had no visible active owner before interruption',
                     outside_before, prior_draws))
            if case == 'open-move':
                require(prior_draws > open_draws_before_move and
                        count_frames(prior_report, 'move', 'swarm') > 0,
                        (prefix, 'retained Open-to-Move did not reach public Swarm Move',
                         open_draws_before_move, prior_report))
        if case == 'locked':
            before_lock_report = profile(session, 'report')
            before_lock_draws = sum(count_frames(before_lock_report, op, 'swarm')
                                    for op in ('open', 'shared'))
            lock = session.start(session.out / 'session-lock-client.log', [str(lock_client)])
            evidence.until(lambda: 'LOCKED' in
                           (session.out / 'session-lock-client.log').read_text(errors='replace'), lock)
            capture_dir = session.out / f'{prefix}-locked-capture'
            capture_log = session.out / f'{prefix}-locked-capture-client.log'
            lock_capture = session.start(capture_log,
                                         [str(capture_client), session.output, capture_dir],
                                         stdin=sp.PIPE)
            lock_capture.stdin.write(b'{"capture":true}\n')
            lock_capture.stdin.flush()
            lock_rows = wait_capture_rows(capture_log, lock_capture, 2,
                                          'locked output capture', timeout=8)
            if len(lock_rows) == 2 and lock_rows[1] == {'parked': True}:
                require(set(lock_rows[0]) == {'ready', 'width', 'height', 'format'} and
                        lock_rows[0]['format'] == 'ppm-rgb8' and
                        (lock_rows[0]['width'], lock_rows[0]['height']) ==
                        (monitor['width'], monitor['height']),
                        ('unexpected locked capture metadata', lock_rows))
                locked_path = Path(lock_rows[0]['ready']).resolve(strict=True)
                require(locked_path.parent == capture_dir.resolve(strict=True),
                        ('locked capture escaped evidence directory', locked_path))
                with Image.open(locked_path) as locked_image:
                    require(locked_image.mode == 'RGB' and
                            locked_image.size == (monitor['width'], monitor['height']),
                            ('unexpected locked capture pixels', locked_image.mode, locked_image.size))
                    locked = locked_image.copy()
                center = locked.getpixel((240, 220))[:3]
                if any(high - low > 1 for low, high in locked.getextrema()[:3]):
                    raise RuntimeError((prefix, 'normal owner/source pixels reached lock presentation',
                                        locked.getextrema()))
                if (center[0] not in range(63, 73) or center[1] not in range(42, 52) or
                        center[2] not in range(11, 21)):
                    raise RuntimeError((prefix, 'lock surface sentinel missing', center))
                locked_capture = dict(outcome='captured-lock-surface', path=str(locked_path),
                                      center_rgb=list(center), extrema=locked.getextrema())
                lock_capture.stdin.close()
                require(lock_capture.wait(timeout=5) == 0,
                        (prefix, 'locked capture helper did not exit cleanly'))
            else:
                lock_log = capture_log.read_text(errors='replace')
                failure_prefix = 'capture-hold-client: capture failed, reason '
                failure_events = [line.strip() for line in lock_log.splitlines()
                                  if line.startswith(failure_prefix)]
                stopped_prefix = 'capture-hold-client: capture session stopped or denied'
                stopped_events = [line.strip() for line in lock_log.splitlines()
                                  if line == stopped_prefix]
                require(lock_capture.poll() is not None and lock_capture.returncode != 0 and
                        len(failure_events) + len(stopped_events) == 1,
                        (prefix, 'locked screenshot denial lacked explicit capture-protocol stop/failure evidence',
                         lock_log, lock_capture.returncode))
                locked_capture = dict(outcome='explicit-capture-protocol-denial',
                                      protocol_event=(failure_events or stopped_events)[0],
                                      event=('frameFailed' if failure_events else 'sessionStopped'),
                                      log=str(capture_log))
            time.sleep(.25)
            during_lock_report = profile(session, 'report')
            during_lock_draws = sum(count_frames(during_lock_report, op, 'swarm')
                                    for op in ('open', 'shared'))
            require(during_lock_draws == before_lock_draws,
                    (prefix, 'Swarm owner continued painting under session lock',
                     before_lock_draws, during_lock_draws))
            session.hypr.terminate()
            session.hypr.wait(timeout=5)
            require(lock.wait(timeout=5) == 0,
                    (prefix, 'lock client did not exit on private compositor teardown'))
            observations[prefix] = dict(
                package_selection=selection, source_window_address=client['address'],
                source_crop=list(source_box), source_pixels_before_lock=outside_before,
                active_profile_draws=prior_draws, profile_draws_before_lock=before_lock_draws,
                profile_draws_during_lock=during_lock_draws, locked_capture=locked_capture,
                lock_client='SessionLockClient.c', compositor_locked_callback=True,
                no_unlock_request=True,
                teardown='private Hyprland compositor terminated; client exited without unlock')
            return dict(observations=observations, output=monitor,
                        scope='Private compositor session-lock privacy; lock ended by private compositor teardown.')

        if case == 'late-protection':
            before = session.snap(prefix + '-before-protection')
            source_crop = (physical(origin[0]), physical(origin[1]),
                           physical(origin[0] + size[0]), physical(origin[1] + size[1]))
            before.crop(source_crop).save(session.out / f'{prefix}-source-before-revocation.png')
            blue_before = sentinel_pixels(before, origin, scale, size)
            require(blue_before > 0, ('late protection fixture had no visible source sentinel', blue_before))
            capture_dir = session.out / f'{prefix}-real-export'
            capture_log = session.out / f'{prefix}-capture-client.log'
            capture = session.start(capture_log,
                                    [str(capture_client), session.output, capture_dir], stdin=sp.PIPE)
            capture.stdin.write(b'{"capture":true}\n')
            capture.stdin.flush()
            exported_rows = wait_capture_rows(capture_log, capture, 2,
                                               'pre-revocation source export')
            require(len(exported_rows) == 2 and exported_rows[1] == {'parked': True} and
                    set(exported_rows[0]) == {'ready', 'width', 'height', 'format'} and
                    exported_rows[0]['format'] == 'ppm-rgb8',
                    ('pre-revocation capture was not a real parked export', exported_rows,
                     capture_log.read_text(errors='replace')))
            exported_path = Path(exported_rows[0]['ready']).resolve(strict=True)
            require(exported_path.parent == capture_dir.resolve(strict=True) and
                    (exported_rows[0]['width'], exported_rows[0]['height']) ==
                    (monitor['width'], monitor['height']),
                    ('unexpected exported source extent/path', exported_rows[0]))
            with Image.open(exported_path) as exported_image:
                require(exported_image.mode == 'RGB' and
                        exported_image.size == (monitor['width'], monitor['height']),
                        ('unexpected source export image', exported_image.mode, exported_image.size))
                exported_source_pixels = sentinel_pixels(exported_image, origin, scale, size)
            require(exported_source_pixels > 0,
                    ('real pre-revocation export lacked the live window source pixels',
                     exported_source_pixels, exported_path))
            require(capture.poll() is None, 'authorized capture client did not remain parked')
            selector = 'address:' + client['address']
            session.hc('eval', 'assert(hl.dispatch(hl.dsp.window.set_prop({prop="no_screen_share",' +
                       'value="1",window=' + json.dumps(selector) + '})).ok)')
            require(session.hc('getprop', selector, 'no_screen_share') == 'true',
                    'late protection update did not take effect')
            post_request_sent = False
            if capture.poll() is None:
                try:
                    capture.stdin.write(b'{"capture":true}\n')
                    capture.stdin.flush()
                    post_request_sent = True
                except BrokenPipeError:
                    pass
            post_rows = wait_capture_rows(capture_log, capture, 4,
                                          'post-revocation source export', timeout=8)
            post_log = capture_log.read_text(errors='replace')
            require(len(post_rows) < 4,
                    ('no_screen_share still permitted another real source export', post_rows,
                     post_log))
            stopped_event = 'capture session stopped or denied' in post_log
            failed_event = any(line.startswith('capture-hold-client: capture failed, reason ')
                               for line in post_log.splitlines())
            require(capture.poll() is not None and capture.returncode != 0 and
                    (stopped_event or failed_event),
                    ('source revocation lacks explicit capture protocol stop/failure evidence',
                     post_request_sent, post_log, capture.returncode))
            post_attempt_log = capture_log
            if not post_request_sent and (stopped_event or failed_event):
                retry_dir = session.out / f'{prefix}-post-revocation-source'
                retry_log = session.out / f'{prefix}-post-revocation-client.log'
                retry_capture = session.start(retry_log,
                                              [str(capture_client), session.output, retry_dir],
                                              stdin=sp.PIPE)
                try:
                    retry_capture.stdin.write(b'{"capture":true}\n')
                    retry_capture.stdin.flush()
                    post_request_sent = True
                except BrokenPipeError:
                    pass
                retry_rows = wait_capture_rows(retry_log, retry_capture, 2,
                                               'new source request after revocation', timeout=8)
                retry_text = retry_log.read_text(errors='replace')
                require(not retry_rows,
                        ('no_screen_share allowed a new source export', retry_rows, retry_text))
                retry_stopped = 'capture session stopped or denied' in retry_text
                retry_failed = any(line.startswith('capture-hold-client: capture failed, reason ')
                                   for line in retry_text.splitlines())
                require(retry_capture.poll() is not None and retry_capture.returncode != 0 and
                        (retry_stopped or retry_failed),
                        ('new post-revocation source request lacked explicit protocol denial',
                         post_request_sent, retry_text, retry_capture.returncode))
                capture = retry_capture
                post_log = retry_text
                post_attempt_log = retry_log
                stopped_event = retry_stopped
                failed_event = retry_failed
            require(post_request_sent,
                    ('the post-revocation capture request was not delivered', post_log))
            require(capture.poll() is not None and capture.returncode != 0 and
                    (stopped_event or failed_event),
                    ('source revocation lacks explicit capture protocol stop/failure evidence',
                     post_log, capture.returncode))

            def revoked_source():
                frame = session.snap(prefix + '-after-protection')
                count = sentinel_pixels(frame, origin, scale, size)
                return (frame, count) if count == 0 else None

            after, blue_after = evidence.until(revoked_source, session.hypr)
            after.crop(source_crop).save(session.out / f'{prefix}-source-after-revocation.png')
            late_protection = dict(source_window_address=client['address'],
                                   no_screen_share='true', sentinel_pixels_before=blue_before,
                                   sentinel_pixels_after=blue_after, source_erased=True,
                                   source_crop=[list(source_crop[:2]), list(source_crop[2:])],
                                   privacy_observation='source sentinel absent from private compositor screenshot after no_screen_share; no output-pipeline claim',
                                   source_export_before=dict(path=str(exported_path),
                                       width=exported_rows[0]['width'], height=exported_rows[0]['height'],
                                       source_sentinel_pixels=exported_source_pixels),
                                   post_revocation_capture=dict(request_sent=post_request_sent,
                                       stopped_event=stopped_event, failed_frame_event=failed_event,
                                       process_returncode=capture.returncode,
                                       protocol_log=str(post_attempt_log),
                                       evidence='explicit ext-image-copy-capture session stop or frame failure'))

        started_close = time.monotonic()
        session.close(ident)
        require(not session.lookup(ident), (prefix, 'client still mapped after Close'))
        outside = []
        capture_times = []
        for index, offset in enumerate((.12, .30, .55, .81, 1.08), 1):
            time.sleep(max(0, started_close + offset - time.monotonic()))
            frame = session.snap(f'{prefix}-close-{index:02d}')
            capture_times.append(time.monotonic_ns())
            outside.append(changed_pixels_outside(frame, background, source_box))
        time.sleep(max(0, started_close + DURATION_MS / 1000 + .3 - time.monotonic()))

        def clean_output():
            current = session.snap(prefix + '-settled')
            return current if not ImageChops.difference(current, background).getbbox() else None

        evidence.until(clean_output, session.hypr)
        report = profile(session, 'stop')
        drawn = count_frames(report, 'close', 'swarm')
        evidence.save(session.out / f'{prefix}-profile.json', report)
        if case in ('protected', 'late-protection'):
            require(drawn == 0, (prefix, 'protected source received public Swarm Close draws', drawn))
        else:
            require(drawn > 4 and max(outside) > 10,
                    (prefix, 'no visible public Swarm dispersal outside the removed window', drawn, outside))
        other_route = count_frames(report, 'close', 'shader')
        require(other_route == 0, (prefix, 'unexpected external shader Close draws', other_route))
        with session.instance_log.open() as stream:
            stream.seek(log_start)
            case_log = stream.readlines()
        fallback = [line.rstrip() for line in case_log if 'using native fallback' in line]
        require(not fallback, (prefix, 'unexpected public Swarm fallback', fallback))
        if case in ('protected', 'late-protection'):
            require(not any('shader close source copies=' in line for line in case_log),
                    (prefix, 'protected Close acquired a retained source'))
        observations[prefix] = dict(route='swarm', package_selection=selection, prior=first_active,
                                    prior_draws=prior_draws, close_draws=drawn,
                                    close_outside_pixels=outside,
                                    close_capture_completion_monotonic_ns=capture_times,
                                    exact_final_erase=True, late_protection=late_protection,
                                    fallback_lines=fallback, source_box=source_box)
    return dict(observations=observations, output=monitor,
                version=json.loads(session.hc('-j', 'version')),
                scope='Public native Swarm Open/Move/Close ownership and exact private-output erasure; phase timing is unmatched.')
def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--session-lock-client', type=Path, required=True,
                        help='test-only ext-session-lock Wayland client executable')
    parser.add_argument('--capture-client', type=Path, required=True,
                        help='test-only ext-image-copy-capture client executable')
    parser.add_argument('output', type=Path)
    parser.add_argument('--plugin', type=Path, required=True)
    parser.add_argument('--render-node', type=Path,
                        help='override the active compositor GPU DRM render node')
    parser.add_argument('--package', type=Path, required=True,
                        help='installed built-in Swarm effect.json for asset/hash audit only')
    parser.add_argument('--scale', type=float, choices=(.75, 1, 1.25, 1.5), default=1)
    parser.add_argument('--size', type=int, nargs=2, metavar=('W', 'H'), default=SIZE)
    parser.add_argument('--output-size', type=int, nargs=2, metavar=('W', 'H'),
                        help='physical output mode supported by the private backend')
    parser.add_argument('--es30', action='store_true')
    args = parser.parse_args()
    lock_client = args.session_lock_client.resolve(strict=True)
    capture_client = args.capture_client.resolve(strict=True)
    if min(args.size) <= 0:
        parser.error('size must be positive')
    if args.output_size and min(args.output_size) <= 0:
        parser.error('output size must be positive')
    plugin = args.plugin.resolve(strict=True)
    node = evidence.resolve_render_node(args.render_node)
    manifest = args.package.resolve(strict=True)
    require(node.is_char_device(), 'render-node must be an actual DRM character device')
    package = package_artifacts(manifest)
    output = args.output.resolve()
    result = evidence.session_run(output, plugin, node, 'native',
                                  lambda session: verify(session, manifest, args.scale,
                                                         tuple(args.size), args.output_size, lock_client,
                                                         capture_client),
                                  es30=args.es30)
    result['plugin_sha256'] = evidence.construction.digest(plugin)
    result['package'] = package
    evidence.save(output / 'observations.json', result)
    print(f'Swarm Close evidence written to {output}', flush=True)


if __name__ == '__main__':
    main()



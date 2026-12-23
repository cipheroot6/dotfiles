#!/usr/bin/env python3
"""Witness compositor-owned package blur on a private output.

Construction remains the default; Burn, Liquid, Cloth, and Paper exercise
declared mapped Open/Move/Resize events or a fresh Close. Receipts and output
screenshots do not establish exact scene acceptance or capture re-render eligibility.
"""

import argparse
import json
from pathlib import Path
import re
import time

from PIL import ImageChops

import compute_evidence as evidence
from swarm_close_evidence import count_frames, profile, require
from swarm_open_evidence import stable_wallpaper

IDENT = 'mapped-package-blur'
STYLE_OPTIONS = ('construction', 'burn', 'liquid', 'cloth', 'paper')
SIZE = (440, 300)
ORIGIN = (96, 96)
TRANSPORT = {'crew_carry': 1, 'crane': 2, 'piece_by_piece': 3}
NEW_MAPPED_PROFILES = {'liquid', 'cloth', 'paper'}
MAPPED_EVENT_IDS = {'open': 0, 'move': 2, 'resize': 3}
MAPPED_EVENT_NAMES = {value: key for key, value in MAPPED_EVENT_IDS.items()}
SCALES = (.75, 1, 1.25, 1.5)


def logical_extent(mode_size, scale, transform):
    width, height = mode_size
    if transform % 4 in (1, 3):
        width, height = height, width
    exact = (width / scale, height / scale)
    rounded = tuple(round(value) for value in exact)
    require(all(abs(value - result) < 1e-6 for value, result in zip(exact, rounded)),
            ('monitor mode does not produce integral logical dimensions', mode_size,
             scale, transform, exact))
    return tuple(int(value) for value in rounded)


def raster_aligned(value, scale, upper=None):
    center = min(value, upper) if upper is not None else value
    low = max(0, int(center) - 4)
    high = min(int(value) + 4, int(upper)) if upper is not None else int(value) + 4
    candidates = [candidate for candidate in range(low, high + 1)
                  if abs(candidate * scale - round(candidate * scale)) < 1e-8]
    require(candidates, ('no raster-aligned logical coordinate', value, scale, upper))
    return min(candidates, key=lambda candidate: (abs(candidate - value), -candidate))


def configure_monitor(session, scale, transform):
    mode_size = (1284, 960) if scale in (.75, 1.5) else (1280, 960)
    mode = f'{mode_size[0]}x{mode_size[1]}@60'
    session.hc('eval', 'hl.monitor({output=' + json.dumps(session.output) +
               f',mode="{mode}",position="0x0",scale={scale:g},transform={transform}}})')
    monitor = evidence.until(
        lambda: (current := session.monitor()) and
        abs(current['scale'] - scale) < .001 and current['transform'] == transform and current,
        session.hypr)
    return dict(requested=dict(output=session.output, mode=mode, position='0x0',
                               scale=scale, transform=transform),
                readback=monitor, logical_extent=logical_extent(mode_size, scale, transform))


def manifest_phases(manifest, close_only=False):
    events = json.loads(manifest.read_text()).get('events', [])
    require(isinstance(events, list) and all(isinstance(event, str) for event in events),
            ('manifest events must be a string list', events))
    if close_only:
        require('close' in events, ('manifest declares no Close event', events))
        return ()
    phases = tuple(phase for phase in MAPPED_EVENT_IDS if phase in events)
    require(phases, ('manifest declares no mapped Open/Move/Resize phase', events))
    return phases


def paired_receipts(logs, phases, rejected=False):
    expected = set(phases)
    pending = set()
    counts = {phase: 0 for phase in MAPPED_EVENT_IDS if phase in expected}
    pattern = (r"\[hyprimate\] mapped-blur phase=(prepared|matte|fallback) "
               r"handle=(\S+) receipt=(\S+) event=(\d+)\b")
    for match in re.finditer(pattern, logs):
        outcome, handle, receipt, event = match.groups()
        event = int(event)
        phase = MAPPED_EVENT_NAMES.get(event)
        require(phase is not None, ('unexpected mapped blur event receipt', event))
        require(phase in expected, ('receipt for undeclared mapped blur phase', phase))
        key = (handle, receipt, event)
        if outcome == 'prepared':
            require(key not in pending, ('reused pending blur receipt', key))
            pending.add(key)
        else:
            wanted = 'fallback' if rejected else 'matte'
            require(outcome == wanted, ('unexpected blur outcome', outcome, phase))
            require(key in pending, ('matte without matching prepared color', key))
            pending.remove(key)
            counts[phase] += 1
    for phase in MAPPED_EVENT_IDS:
        if phase in expected:
            require(counts[phase] > 0, (phase, 'missing paired mapped blur callbacks'))
    require(not pending, ('prepared mapped blur callbacks without a stock callback', sorted(pending)))
    return counts


def verify(session, manifest, transport, style='construction', mapped_only=False,
           reject_matte=False, phases=None, scale=1, transform=0, close_only=False):
    phases = tuple(manifest_phases(manifest, close_only) if phases is None else phases)
    declaration = json.loads(manifest.read_text())
    declared_events = declaration['events']
    translated_resize = 'resize' in phases and (
        declaration.get('window_lifecycle', {}).get('motion_trigger') == 'translation')
    monitor_config = configure_monitor(session, scale, transform)
    logical_size = monitor_config['logical_extent']
    origin = tuple(raster_aligned(value, scale) for value in ORIGIN)
    resize_size = (500, 340)
    move_size = resize_size if 'resize' in phases else SIZE
    move_target = tuple(raster_aligned(value, scale,
                                       logical_size[index] - move_size[index] - 2)
                        for index, value in enumerate((180, 146)))
    resize_origin = move_target if 'move' in phases else origin
    if translated_resize:
        resize_origin = tuple(raster_aligned(value + 16, scale,
                                             logical_size[index] - SIZE[index] - 2)
                              for index, value in enumerate(resize_origin))
    resize_size = tuple(raster_aligned(min(value, logical_size[index] -
                                           resize_origin[index] - 2), scale)
                        for index, value in enumerate(resize_size))
    require(all(origin[index] + SIZE[index] <= logical_size[index]
                for index in range(2)), ('fixture does not fit logical output', origin, SIZE, logical_size))

    session.hc('eval', 'hl.config({decoration={active_opacity=0.82,inactive_opacity=0.82,'
               'rounding=22,shadow={enabled=false},blur={enabled=true,size=3,passes=2}}})')
    session.hc('eval', 'hl.animation({leaf="windowsMove",enabled=false}); '
               'hl.animation({leaf="fade",enabled=false})')
    session.hc('eval', f'hl.window_rule({{name="{IDENT}",'
               f'match={{title="^PaperEvidence-{IDENT}$"}},'
               f'float=true,move="{origin[0]} {origin[1]}",no_blur=false,no_screen_share=false}})')
    manifest_text = json.dumps(str(manifest))
    if style == 'construction':
        parameters_value = {'transport': TRANSPORT[transport]}
    elif style == 'liquid':
        parameters_value = {'natural_timing': False}
    else:
        parameters_value = {}
    parameters = json.dumps(parameters_value, separators=(',', ':'))
    parameters_option = json.dumps(parameters)
    event_names = set(phases)

    def configure_profile(close_enabled=None):
        if close_enabled is None:
            close_enabled = close_only or (not mapped_only and 'close' in declared_events)
        move_enabled = 'move' in event_names
        motion_enabled = move_enabled or 'resize' in event_names

        def event(effect_enabled, duration, include_enabled):
            fields = []
            if include_enabled:
                fields.append('enabled=' + str(effect_enabled).lower())
            fields.append('effect=' + manifest_text if effect_enabled else 'effect=""')
            fields.extend((f'effect_duration={duration}',
                           'effect_parameters=' + parameters_option))
            return ','.join(fields)

        opening = event('open' in event_names, 1400, True)
        closing = event(close_enabled, 1400, True)
        moving = event(move_enabled, 10000, False)
        resizing = event('resize' in event_names, 10000, False)
        window = ('enabled=true,style=' + json.dumps(style) +
                  ',movement={enabled=' + str(motion_enabled).lower() + '},' +
                  'open={' + opening + '},close={' + closing + '},' +
                  'move={' + moving + '},resize={' + resizing + '}')
        session.hc('eval', 'hl.config({plugin={hyprimate={workspace={enabled=false},window={' +
                   window + '}}}})')
        require(not session.hc('configerrors').strip(), f'{style} blur settings rejected')
        expected_effects = {
            'open': str(manifest) if 'open' in event_names else '',
            'close': str(manifest) if close_enabled else '',
            'move': str(manifest) if move_enabled else '',
            'resize': str(manifest) if 'resize' in event_names else '',
        }
        for event_name, expected in expected_effects.items():
            key = f'plugin:hyprimate:window:{event_name}:effect'
            value = json.loads(session.hc('-j', 'getoption', key))
            require(value.get('str', '') == expected, ('setting not applied', key, value))
            parameter_key = f'plugin:hyprimate:window:{event_name}:effect_parameters'
            parameter_value = session.hc('getoption', parameter_key)
            require(f'str: {parameters}' in parameter_value.splitlines(),
                    ('effect parameters not applied', event_name, parameter_value))
        for event_name, expected in (('open', 'open' in event_names),
                                     ('close', close_enabled)):
            key = f'plugin:hyprimate:window:{event_name}:enabled'
            value = json.loads(session.hc('-j', 'getoption', key))
            actual = value.get('bool', value.get('int'))
            require(actual == expected, ('event enable setting not applied', key, value))
        movement = json.loads(session.hc(
            '-j', 'getoption', 'plugin:hyprimate:window:movement:enabled'))
        require(movement.get('bool', movement.get('int')) == motion_enabled,
                ('movement enable setting not applied', movement))
        for key, expected in [('decoration:blur:enabled', True),
                              ('plugin:hyprimate:window:style', style)]:
            value = json.loads(session.hc('-j', 'getoption', key))
            actual = value.get('str') if isinstance(expected, str) else value.get('bool', value.get('int'))
            require(actual == expected, ('setting not applied', key, value))
        for key in ('decoration:active_opacity', 'decoration:inactive_opacity'):
            value = json.loads(session.hc('-j', 'getoption', key))
            require(abs(value.get('float', -1) - .82) < 1e-5,
                    ('opacity not applied', key, value))

    configure_profile()
    background = stable_wallpaper(session)
    native_reference = None
    if reject_matte or style == 'burn':
        session.hc('eval', 'hl.config({plugin={hyprimate={window={enabled=false}}}})')
        session.open(IDENT, image=True)
        time.sleep(.25)
        native_reference = session.snap('native-reference')
        require(native_reference.size == background.size,
                ('native reference raster changed', native_reference.size, background.size))
        session.close(IDENT)
        evidence.until(lambda: not ImageChops.difference(
            session.snap('reference-closed'), background).getbbox(), session.hypr)
        session.hc('eval', 'hl.config({plugin={hyprimate={window={enabled=true}}}})')

    def erased(label):
        def same():
            frame = session.snap(label)
            return frame if not ImageChops.difference(frame, background).getbbox() else None

        return evidence.until(same, session.hypr)

    def resize_fixture(item, start_origin):
        for index in range(1, 9):
            width = SIZE[0] + (resize_size[0] - SIZE[0]) * index // 8
            height = SIZE[1] + (resize_size[1] - SIZE[1]) * index // 8
            code = (f'assert(hl.dispatch(hl.dsp.window.resize({{x={width},y={height},'
                    f'relative=false,window="address:{item["address"]}"}})).ok)')
            if translated_resize:
                x = start_origin[0] + (resize_origin[0] - start_origin[0]) * index // 8
                y = start_origin[1] + (resize_origin[1] - start_origin[1]) * index // 8
                code += (f'; assert(hl.dispatch(hl.dsp.window.move({{x={x},y={y},'
                         f'relative=false,window="address:{item["address"]}"}})).ok)')
            session.hc('eval', code)
            time.sleep(.045)

    def protected_source_probe():
        configure_profile(close_enabled=close_only)
        session.hc('hyprimate:profile', 'start')
        protected = session.open('protected', image=True)
        selector = 'address:' + protected['address']
        protection = session.hc('getprop', selector, 'no_screen_share')
        require(protection == 'true', ('protected fixture lacks live no_screen_share', protection))
        require(tuple(protected['at']) == origin and tuple(protected['size']) == SIZE,
                ('unexpected protected fixture geometry', protected, origin))
        if 'move' in event_names:
            for index in range(1, 9):
                x = origin[0] + (move_target[0] - origin[0]) * index // 8
                y = origin[1] + (move_target[1] - origin[1]) * index // 8
                session.move(protected, x, y)
                time.sleep(.045)
        if 'resize' in event_names:
            resize_fixture(protected, move_target if 'move' in event_names else origin)
        time.sleep(1.8)
        protected_frame = session.snap('protected-active')
        require(protected_frame.size == background.size,
                ('protected screenshot raster changed', protected_frame.size, background.size))
        require(session.hc('getprop', selector, 'no_screen_share') == 'true',
                'protected source lost live no_screen_share protection')
        session.close('protected')
        report = profile(session, 'stop')
        evidence.save(session.out / 'protected-profile.json', report)
        draws = sum(count_frames(report, operation, 'shader')
                    for operation in ('open', 'move', 'resize', 'shared', 'close'))
        require(draws == 0, ('protected source reached a package shader', draws, report))
        erased('protected-erased')
        configure_profile()
        return dict(no_screen_share_readback=protection, shader_draws=draws,
                    active_screenshot='protected-active.png', profile='protected-profile.json',
                    exact_background_erase=True)

    protected = protected_source_probe()
    start_offset = session.instance_log.stat().st_size
    counts = {}
    observed = {}

    def finish(label):
        report = profile(session, 'stop')
        evidence.save(session.out / (label + '-profile.json'), report)
        operations = ('close',) if label == 'close' else ('shared', label)
        counts[label] = sum(count_frames(report, operation, 'shader') for operation in operations)
        require(counts[label] > 0, (label, 'missing owning package draw', report))
        require(not sum(count_frames(report, operation, style) for operation in operations),
                (label, f'built-in {style} substituted for package', report))

    def require_native_restoration(label):
        # Capture the rejected pair before disabling the plugin for its reference.
        actual = session.snap(label + '-native-restored')
        session.hc('eval', 'hl.config({plugin={hyprimate={window={enabled=false}}}})')
        time.sleep(.25)
        reference = session.snap(label + '-native-reference')
        session.hc('eval', 'hl.config({plugin={hyprimate={window={enabled=true}}}})')
        require(not ImageChops.difference(actual, reference).getbbox(),
                (label, 'rejected pair did not restore native presentation exactly'))
        observed[label]['exact_native_restoration'] = True

    item = None
    if 'open' in event_names:
        session.hc('hyprimate:profile', 'start')
        item = session.open(IDENT, image=True)
        opened_at = time.monotonic()
        if style != 'liquid':
            require(tuple(item['at']) == origin and tuple(item['size']) == SIZE,
                    ('unexpected initial geometry', item, origin))
        evidence.until(lambda: count_frames(profile(session, 'report'), 'shared', 'shader') > 0,
                       session.hypr)
        opening = None
        # Sample within the configured 1400ms Open interval, not at one instant.
        while time.monotonic() - opened_at < 1.4:
            candidate = session.snap('open-active')
            require(candidate.size == background.size,
                    ('Open screenshot raster changed', candidate.size, background.size))
            if ImageChops.difference(candidate, background).getbbox():
                opening = candidate
                break
            time.sleep(.05)
        require(opening is not None,
                'blurred Open has no visible pixels within its configured animation interval')
        if reject_matte:
            evidence.until(lambda: not ImageChops.difference(
                session.snap('native-restored'), native_reference).getbbox(), session.hypr)
        time.sleep(1.8)
        session.snap('open-settled')
        if style == 'liquid':
            item = evidence.until(
                lambda: (current := session.lookup(IDENT)) and
                tuple(current['at']) == origin and tuple(current['size']) == SIZE and current,
                session.hypr)
        finish('open')
    else:
        item = session.open(IDENT, image=True)
        if style == 'liquid':
            item = evidence.until(
                lambda: (current := session.lookup(IDENT)) and
                tuple(current['at']) == origin and tuple(current['size']) == SIZE and current,
                session.hypr)
        else:
            require(tuple(item['at']) == origin and tuple(item['size']) == SIZE,
                    ('unexpected setup geometry', item, origin))
        time.sleep(.65)

    if 'move' in event_names:
        session.hc('hyprimate:profile', 'start')
        for index in range(1, 9):
            x = origin[0] + (move_target[0] - origin[0]) * index // 8
            y = origin[1] + (move_target[1] - origin[1]) * index // 8
            session.move(item, x, y)
            time.sleep(.045)
        item = session.lookup(IDENT)
        require(item and tuple(item['at']) == move_target,
                ('Move did not reach requested logical pose', move_target, item))
        shot = session.snap('move-active')
        require(shot.size == background.size, ('Move screenshot raster changed', shot.size, background.size))
        bounds = ImageChops.difference(shot, background).getbbox()
        require(bounds and 0 <= bounds[0] < bounds[2] <= shot.width and
                0 <= bounds[1] < bounds[3] <= shot.height,
                ('Move missing or invalid output raster bounds', bounds, shot.size))
        observed['move'] = dict(active_bounds=bounds, screenshot_size=shot.size,
                                logical_origin=tuple(item['at']), logical_size=tuple(item['size']),
                                expected_fixture_raster_bounds=tuple(
                                    round(value * scale) for value in
                                    (move_target[0], move_target[1],
                                     move_target[0] + SIZE[0], move_target[1] + SIZE[1])))
        time.sleep(1.4)
        if reject_matte:
            require_native_restoration('move')
        finish('move')

    if 'resize' in event_names:
        if translated_resize:
            # End retained Move before testing a new translation-triggered Resize.
            session.hc('eval', 'hl.config({plugin={hyprimate={window={movement={enabled=false}}}}})')
            session.hc('eval', 'hl.config({plugin={hyprimate={window={movement={enabled=true}}}}})')
        session.hc('hyprimate:profile', 'start')
        resize_fixture(item, tuple(item['at']))
        item = session.lookup(IDENT)
        require(item and tuple(item['size']) == resize_size,
                ('Resize did not reach requested logical extent', resize_size, item))
        require(not translated_resize or tuple(item['at']) == resize_origin,
                ('Resize did not include the required translation', resize_origin, item))
        shot = session.snap('resize-active')
        require(shot.size == background.size,
                ('Resize screenshot raster changed', shot.size, background.size))
        bounds = ImageChops.difference(shot, background).getbbox()
        require(bounds and 0 <= bounds[0] < bounds[2] <= shot.width and
                0 <= bounds[1] < bounds[3] <= shot.height,
                ('Resize missing or invalid output raster bounds', bounds, shot.size))
        observed['resize'] = dict(active_bounds=bounds, screenshot_size=shot.size,
                                  logical_origin=tuple(item['at']), logical_size=tuple(item['size']),
                                  translation_triggered=translated_resize,
                                  expected_fixture_raster_bounds=tuple(
                                      round(value * scale) for value in
                                      (item['at'][0], item['at'][1],
                                       item['at'][0] + resize_size[0],
                                       item['at'][1] + resize_size[1])))
        time.sleep(1.4)
        if reject_matte:
            require_native_restoration('resize')
        finish('resize')

    if mapped_only:
        session.hc('eval', 'hl.config({plugin={hyprimate={window={close={enabled=false,effect=""}}}}})')
    else:
        session.hc('hyprimate:profile', 'start')
    session.close(IDENT)
    close_bounds = None
    if not mapped_only:
        time.sleep(.35)
        close = session.snap('close-active')
        close_bounds = ImageChops.difference(close, background).getbbox()
        require(close_bounds, 'blurred Close has no visible pixels')
    erased('closed')
    if not mapped_only:
        finish('close')
    return dict(manifest=str(manifest), manifest_events=declared_events,
                exercised_mapped_phases=list(phases), disabled_mapped_phases=[
                    phase for phase in MAPPED_EVENT_IDS if phase not in event_names],
                transport=transport, counts=counts, move_resize=observed,
                mapped_only=mapped_only, close_only=close_only, _receipt_offset=start_offset,
                native_reference_captured=native_reference is not None,
                protected_source=protected, close_active_bounds=close_bounds,
                exact_background_erase=True, blur_enabled=True, opacity=.82, rounding=22,
                monitor=monitor_config, scale=scale, transform=transform,
                screenshot_capture='normal full-output screenshots via Session.snap/grim',
                capture_rerender_eligibility='not evaluated; output screenshots are not source re-render evidence',
                version=json.loads(session.hc('-j', 'version')),
                limitations=["Callback pairing and Close submission do not establish exact scene acceptance.",
                             "No phase-matched blur or dynamic pre-blur alpha comparison.",
                             "Capture re-render eligibility was not tested."])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('output', type=Path)
    parser.add_argument('--plugin', type=Path, required=True)
    parser.add_argument('--render-node', type=Path, default=None,
                        help='optional explicit DRM render node; defaults to the compositor GPU')
    parser.add_argument('--manifest', type=Path, required=True)
    parser.add_argument('--transport', choices=tuple(TRANSPORT), default='crew_carry')
    parser.add_argument('--style', choices=STYLE_OPTIONS, default='construction')
    parser.add_argument('--scale', type=float, choices=SCALES, default=1)
    parser.add_argument('--transform', type=int, choices=range(8), default=0)
    parser.add_argument('--mapped-only', action='store_true',
                        help='use ordinary Close for cleanup; default for Burn, Liquid, Cloth, and Paper')
    parser.add_argument('--close-only', action='store_true',
                        help='exercise a fresh package Close after ordinary compositor Open')
    parser.add_argument('--reject-matte', action='store_true',
                        help='inject diagnostic matte rejection and require pixel-exact native restoration')
    args = parser.parse_args()
    require(not args.close_only or not (args.mapped_only or args.reject_matte),
            '--close-only cannot be combined with mapped-only or matte rejection')
    mapped_only = not args.close_only and (
        args.mapped_only or args.style == 'burn' or args.style in NEW_MAPPED_PROFILES)
    require(not args.reject_matte or mapped_only, '--reject-matte requires --mapped-only')
    require(args.render_node is None or args.render_node.is_char_device(), 'expected DRM render node')
    manifest = args.manifest.resolve(strict=True)
    if not manifest.is_file():
        parser.error('expected a package manifest file')
    try:
        phases = manifest_phases(manifest, args.close_only)
    except (OSError, json.JSONDecodeError, RuntimeError) as error:
        parser.error(str(error))
    plugin = args.plugin.resolve(strict=True)
    child_env = {'HYPRIMATE_MAPPED_BLUR_TRACE': '1'}
    if args.reject_matte:
        child_env['HYPRIMATE_MAPPED_BLUR_REJECT_MATTE'] = '1'
    result = evidence.session_run(
        args.output.resolve(), plugin,
        args.render_node.resolve(strict=True) if args.render_node is not None else None, 'native',
        lambda session: verify(session, manifest, args.transport, args.style, mapped_only,
                                args.reject_matte, phases, args.scale, args.transform, args.close_only),
        compute=False, child_env=child_env)
    # Validate complete receipts only after cleanup drains the compositor logger.
    with (args.output / 'private-hyprland.log').open('rb') as stream:
        stream.seek(result.pop('_receipt_offset'))
        logs = stream.read().decode(errors='replace')
    if not args.reject_matte:
        require('using native fallback' not in logs, 'unexpected package fallback')
    pairs = paired_receipts(logs, phases, args.reject_matte) if phases else None
    result['paired_mapped_callbacks'] = None if args.reject_matte else pairs
    result['native_repair_callbacks'] = pairs if args.reject_matte else None
    if not mapped_only:
        policy = json.loads(manifest.read_text()).get('window_lifecycle', {}).get('close_blur', 'posed')
        routes = [line for line in logs.splitlines() if 'shader close blur queued:' in line]
        require(any(f'shader close blur queued: {policy}' in line for line in routes),
                ('missing compositor-owned Close blur receipt', policy, routes))
        result['close_blur_routes'] = routes
    evidence.save(args.output / 'observations.json', result)
    print(f'{args.style.title()} blur evidence written to {args.output}')


if __name__ == '__main__':
    main()

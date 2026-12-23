#!/usr/bin/env python3
"""Exercise isolated window Open/Close ownership and exact native handoff."""
import argparse
import json
import re
from pathlib import Path
import time

from PIL import ImageChops

import compute_evidence as evidence
from cube_package_evidence import configure, difference
from paper_worker_evidence import print_fiducial
from swarm_close_evidence import count_frames, profile, require
from swarm_open_evidence import ORIGIN, SIZE, stable_wallpaper

IDENT = 'window-open-lifecycle'
DURATION_MS = 1400


def verify(session, manifest, style):
    def select(mode):
        package = json.dumps(str(manifest)) if mode == 'package' else '""'
        opening = 'false' if mode == 'flat' else 'true'
        configure(session, f'workspace={{enabled=false}},window={{enabled=true,style="{style}",'
                  f'open={{enabled={opening},effect={package},effect_duration={DURATION_MS},'
                  f'options={{{style}={{duration={DURATION_MS}}}}}}},close={{enabled=false}},'
                  'movement={enabled=false}}')
        session.hc('eval', 'hl.config({decoration={blur={enabled=false}}})')

    def wait_same(name, image):
        def match():
            current = session.snap(name)
            return current if not ImageChops.difference(image, current).getbbox() else None
        return evidence.until(match, session.hypr)

    select('flat')
    session.hc('eval', 'hl.animation({leaf="windowsMove",enabled=false}); '
               'hl.animation({leaf="fade",enabled=false})')
    background = stable_wallpaper(session)
    left, top = ORIGIN
    size = (left, top, left + SIZE[0], top + SIZE[1])
    session.open(IDENT, image=True)
    # A mapped client can still be in the compositor's opening placement.
    # Take the flat reference only after that native placement has settled.
    time.sleep(.65)

    def source_difference(a, b):
        return difference(a.crop(size), b.crop(size))

    def settled_print():
        current = session.snap('native-flat')
        return current if source_difference(current, background) > 10 else None

    flat = evidence.until(settled_print, session.hypr)
    session.close(IDENT)
    wait_same('baseline-after-unmap', background)

    def open_client(ident, route):
        client = session.open(ident, image=True)
        require((tuple(client['at']), tuple(client['size'])) == (ORIGIN, SIZE),
                (route, 'unexpected source geometry', client))
        return client

    for mode in ('native', 'package'):
        select(mode)
        route = 'shader' if mode == 'package' else style
        log_offset = session.instance_log.stat().st_size
        session.hc('hyprimate:profile', 'start')
        start = time.monotonic()
        open_client(IDENT, mode)
        metrics = []
        for index, offset in enumerate((.16, .38, .62, .86, 1.12), 1):
            time.sleep(max(0, start + offset - time.monotonic()))
            shot = session.snap(f'{mode}-open-{index}')
            metrics.append(dict(vs_source=source_difference(shot, flat),
                                vs_wallpaper=source_difference(shot, background)))
        time.sleep(max(0, start + 2.6 - time.monotonic()))
        wait_same(mode + '-settled', flat)
        report = profile(session, 'stop')
        evidence.save(session.out / f'{mode}-profile.json', report)
        owning = sum(count_frames(report, kind, route) for kind in ('open', 'shared'))
        require(owning > 10 and any(row['vs_source'] > 4 and row['vs_wallpaper'] > 4
                                    for row in metrics), (mode, 'missing visual Open ownership', owning, metrics))
        if mode == 'package':
            with session.instance_log.open() as stream:
                stream.seek(log_offset)
                fallback = [line.strip() for line in stream if 'using native fallback' in line]
            require(not fallback, ('unexpected package fallback', fallback))
            require(not sum(count_frames(report, kind, style) for kind in ('open', 'shared')),
                    'native Open substituted under the package')
        session.close(IDENT)
        wait_same(mode + '-erased', background)
        evidence.save(session.out / f'{mode}.json', dict(owning_draws=owning, metrics=metrics,
                                                        exact_settle_and_erase=True))

    session.hc('hyprimate:profile', 'start')
    protected = open_client('protected', 'protected')
    require(session.hc('getprop', 'address:' + protected['address'], 'no_screen_share') == 'true',
            'protected control is not protected')
    time.sleep(.5)
    denied = profile(session, 'stop')
    require(not sum(count_frames(denied, kind, 'shader') for kind in ('open', 'shared')),
            'the package presented a protected window')
    session.close('protected')
    wait_same('protected-erased', background)

    session.hc('hyprimate:profile', 'start')
    open_client(IDENT, 'unload')
    evidence.until(lambda: sum(count_frames(profile(session, 'report'), kind, 'shader')
                               for kind in ('open', 'shared')) > 2, session.hypr)
    interrupted = session.snap('before-unload')
    require(source_difference(interrupted, flat) > 4, 'unload did not interrupt a visibly active Open')
    session.unload_plugin()
    wait_same('unloaded-native', flat)
    session.close(IDENT)
    wait_same('unloaded-erased', background)
    return dict(style=style, manifest=str(manifest), protected_shader_draws=0,
                active_unload_exact_handoff=True, version=json.loads(session.hc('-j', 'version')))


def verify_paper(session, manifest):
    """Witness the worker's transparent preparation and its eventual native handoff."""
    def select(enabled):
        effect = json.dumps(str(manifest)) if enabled else '""'
        configure(session, 'workspace={enabled=false},window={enabled=true,style="paper",'
                  f'open={{enabled={str(enabled).lower()},effect={effect},'
                  f'effect_duration={DURATION_MS}}},close={{enabled=false}},movement={{enabled=false}}}}')

    def animation(fade, opening=True):
        session.hc('eval', 'hl.animation({leaf="windowsMove",enabled=false}); '
                   f'hl.animation({{leaf="fade",enabled={str(fade).lower()},'
                   'speed=20,bezier="liquidLinear"}); '
                   f'hl.animation({{leaf="fadeIn",enabled={str(fade).lower()},'
                   'speed=20,bezier="liquidLinear"}); '
                   f'hl.animation({{leaf="windowsIn",enabled={str(opening).lower()},'
                   'speed=20,bezier="liquidLinear",style="popin 30%"}); '
                   'hl.config({decoration={blur={enabled=false}}})')

    def same(name, reference):
        def match():
            frame = session.snap(name)
            return frame if ImageChops.difference(frame, reference).getbbox() is None else None
        return evidence.until(match, session.hypr)

    def log_since(offset):
        with session.instance_log.open(errors='replace') as stream:
            stream.seek(offset)
            return stream.read()

    pending_pattern = re.compile(r'shader worker open pending tick=\d+ capture=(\d+)x(\d+)')
    pose_pattern = re.compile(r'shader worker open pose serial=(\d+) tick=(\d+) capture=(\d+)x(\d+)')
    first_pending_pattern = re.compile(r'shader worker open pending tick=1 capture=\d+x\d+')
    def open_log_since(offset):
        # The log file can lag the compositor: the previous Open's final
        # receipts may arrive after offset was captured. Scope receipts to the
        # current acquisition's first pending tick, not merely the byte offset.
        text = log_since(offset)
        first = first_pending_pattern.search(text)
        return text[first.start():] if first else ''

    def pending_frame(label, offset):
        # Log reads bracket the screenshot: a pose receipt on either side makes
        # this sample unusable. This does not claim frame/receipt atomicity.
        def sample():
            before = open_log_since(offset)
            require(not pose_pattern.search(before), (label, 'missed transparent preparation', before))
            if not pending_pattern.search(before):
                return None
            shot = session.snap(label + '-pending')
            after = open_log_since(offset)
            require(not pose_pattern.search(after), (label, 'pose raced pending screenshot', after))
            require(ImageChops.difference(shot, background).getbbox() is None,
                    (label, 'client or stale pixels visible during transparent preparation'))
            return pending_pattern.search(after).groups()
        return evidence.until(sample, session.hypr)

    select(False)
    animation(False, opening=False)
    background = stable_wallpaper(session)
    client = session.open(IDENT, image=True)
    require((tuple(client['at']), tuple(client['size'])) == (ORIGIN, SIZE),
            ('unexpected source geometry', client))
    time.sleep(.65)
    flat = session.snap('paper-flat')
    geometry = (*ORIGIN, *SIZE)
    flat_fiducial = print_fiducial(flat, geometry)
    session.close(IDENT)
    same('paper-baseline-erased', background)

    # A native pop-in control proves that this compositor actually presents a
    # smaller current rectangle while the client's reported goal remains SIZE.
    animation(False)
    client = session.open(IDENT, image=True)
    require(tuple(client['size']) == SIZE, ('pop-in goal mismatch', client))
    popin = session.snap('paper-native-popin')
    popin_box = ImageChops.difference(popin, background).getbbox()
    flat_box = ImageChops.difference(flat, background).getbbox()
    require(popin_box and flat_box and
            (popin_box[2] - popin_box[0] < flat_box[2] - flat_box[0] - 10) and
            (popin_box[3] - popin_box[1] < flat_box[3] - flat_box[1] - 10),
            ('native pop-in did not expose current/goal size mismatch', popin_box, flat_box))
    session.close(IDENT)
    same('paper-popin-erased', background)

    observations = {}
    for fade in (False, True):
        label = 'paper-fade-' + ('on' if fade else 'off')
        animation(fade)
        select(True)
        offset = session.instance_log.stat().st_size
        session.hc('hyprimate:profile', 'start')
        # A synchronous clients query can wait behind rendering until the
        # preparation window has passed. Observe it before querying geometry.
        session.send('open', IDENT, width=440, height=300, construction='light', image=True)
        pending_capture = pending_frame(label, offset)
        client = evidence.until(lambda: session.lookup(IDENT), session.scene)
        require(tuple(client['size']) == SIZE, (label, 'unexpected goal dimensions', client))

        # Log delivery can lag rendering by the entire fold. Sample
        # immediately after the pending capture instead of gating screenshots
        # on a receipt; retain early frames even on failure. The brackets are
        # diagnostic, not atomic frame receipts.
        samples = []
        deadline = time.monotonic() + 30
        fiducial = None
        while time.monotonic() < deadline and session.hypr.poll() is None:
            before = list(pose_pattern.finditer(open_log_since(offset)))
            index = len(samples)
            name = label + (f'-sample-{index:02d}' if index < 20 else '-latest')
            start = time.monotonic()
            frame = session.snap(name)
            end = time.monotonic()
            after = list(pose_pattern.finditer(open_log_since(offset)))
            background_delta = difference(frame, background)
            flat_delta = difference(frame, flat)
            try:
                point = print_fiducial(frame, geometry)
            except RuntimeError:
                point = None
            if index < 20:
                samples.append(dict(file=name + '.png', capture_ms=round((end - start) * 1000, 1),
                                    pose_before=list(map(int, before[-1].groups())) if before else None,
                                    pose_after=list(map(int, after[-1].groups())) if after else None,
                                    background_difference=background_delta, flat_difference=flat_delta,
                                    fiducial=point))
                evidence.save(session.out / (label + '-samples.json'), samples)
            if (background_delta >= .05 and flat_delta >= .05 and point is not None and
                    max(abs(a - b) for a, b in zip(point, flat_fiducial)) > 3):
                fiducial = point
                break
        require(fiducial is not None, (label, 'no displaced print observed', samples))
        evidence.until(lambda: pose_pattern.search(open_log_since(offset)), session.hypr)
        same(label + '-settled', flat)
        report = profile(session, 'stop')
        evidence.save(session.out / (label + '-profile.json'), report)
        draws = sum(count_frames(report, kind, 'shader') for kind in ('open', 'shared'))
        log = open_log_since(offset)
        pose = pose_pattern.search(log)
        require(pose and pose.groups()[2:] == pending_capture,
                (label, 'capture dimensions changed across preparation', pending_capture,
                 pose.groups()[2:] if pose else None))
        require(draws > 0 and pose and 'using native fallback' not in log and
                not sum(count_frames(report, kind, 'paper') for kind in ('open', 'shared')),
                (label, 'missing package ownership or native fallback', draws, log))
        session.close(IDENT)
        same(label + '-erased', background)
        observations[label] = dict(pending_capture=list(map(int, pending_capture)),
                                   first_pose_capture=list(map(int, pose.groups()[2:])),
                                   first_observed_print_fiducial=fiducial,
                                   flat_fiducial=flat_fiducial, shader_draws=draws,
                                   exact_handoff=True, exact_erase=True)

    # Prove that native fadeout is actually alive and visible long enough for
    # a property refresh, rather than masking the bug by disabling fade.
    select(False)
    animation(True, opening=False)
    session.hc('eval', 'hl.animation({leaf="fadeIn",enabled=false}); '
               'hl.animation({leaf="fadeOut",enabled=true,speed=40,bezier="liquidLinear"})')
    session.open(IDENT, image=True)
    time.sleep(.65)
    session.close(IDENT)
    control_before = session.snap('paper-native-fade-control')
    require(difference(control_before, background) > .05,
            'native fadeout control was not visible after close')
    select(False)  # The same plugin property refresh exercised below.
    control_after = session.snap('paper-native-fade-control-refresh')
    require(difference(control_after, background) > .05,
            'native fadeout expired before the refresh control')
    same('paper-native-fade-control-erased', background)

    # Close while preparation is still transparent, with that native fadeout
    # enabled and ordinary plugin Close disabled.
    animation(True)
    session.hc('eval', 'hl.animation({leaf="fadeIn",enabled=false}); '
               'hl.animation({leaf="fadeOut",enabled=true,speed=40,bezier="liquidLinear"})')
    select(True)
    offset = session.instance_log.stat().st_size
    session.send('open', IDENT, width=440, height=300, construction='light', image=True)
    pending_capture = pending_frame('paper-close-preparation', offset)
    require(not pose_pattern.search(open_log_since(offset)), 'pose arrived before close request')
    session.close(IDENT)
    require(ImageChops.difference(session.snap('paper-close-preparation-erased'),
                                  background).getbbox() is None,
            'pixels visible immediately after closing during preparation')
    select(True)
    require(ImageChops.difference(session.snap('paper-close-preparation-refreshed'),
                                  background).getbbox() is None,
            'flat snapshot reappeared after plugin property refresh')
    for index in range(4):
        time.sleep(.15)
        require(ImageChops.difference(session.snap(f'paper-close-preparation-{index}'),
                                      background).getbbox() is None,
                'pixels flashed after closing during preparation')
    log = open_log_since(offset)
    require(not pose_pattern.search(log) and 'using native fallback' not in log,
            ('pose or fallback during preparation close', log))
    return dict(style='paper', manifest=str(manifest), observations=observations,
                native_popin_box=popin_box, flat_box=flat_box, goal_size=SIZE,
                close_preparation_capture=list(map(int, pending_capture)),
                close_preparation_exact_erase=True, close_refresh_exact_erase=True,
                native_fade_control_visible_after_refresh=True,
                scope='Log receipts and screenshots corroborate separate observations, not atomic frame timing.',
                version=json.loads(session.hc('-j', 'version')))


def verify_close(session, manifest, style):
    def select(case):
        opened = case == 'retained-open'
        params = {}
        if style == 'burn':
            direction = {'fresh-curl': 0, 'fresh-consume': 2, 'retained-open': 3, 'protected': 0}[case]
            params = {'consume': int(case == 'fresh-consume'), 'debris_direction': direction}
        effect = json.dumps(str(manifest))
        opening_effect = effect if opened else '""'
        configure(session, f'workspace={{enabled=false}},window={{enabled=true,style="{style}",'
                  f'open={{enabled={str(opened).lower()},effect={opening_effect},effect_duration={DURATION_MS}}},'
                  f'close={{enabled=true,effect={effect},effect_parameters={json.dumps(json.dumps(params))},'
                  f'effect_duration={DURATION_MS}}},movement={{enabled=false}}}}')

    session.hc('eval', 'hl.animation({leaf="windowsMove",enabled=false}); '
               'hl.animation({leaf="fade",enabled=false}); '
               'hl.config({decoration={blur={enabled=false}}})')
    background = stable_wallpaper(session)
    observations = {}
    cases = ('fresh-curl', 'fresh-consume', 'retained-open') if style == 'burn' else ('fresh',)
    for case in (*cases, 'protected'):
        ident = 'protected' if case == 'protected' else IDENT
        select(case)
        session.hc('hyprimate:profile', 'start')
        client = session.open(ident, image=True)
        require((tuple(client['at']), tuple(client['size'])) == (ORIGIN, SIZE),
                (case, 'unexpected source geometry', client))
        if case == 'protected':
            require(session.hc('getprop', 'address:' + client['address'], 'no_screen_share') == 'true',
                    'protected Close fixture was not protected')
        time.sleep(.48 if case == 'retained-open' else .65)
        before = session.snap(f'{case}-before')
        prior = profile(session, 'report')
        if case == 'retained-open':
            require(sum(count_frames(prior, op, 'shader') for op in ('open', 'shared')) > 4,
                    'Close did not interrupt an active package Open')
        started = time.monotonic()
        session.close(ident)
        require(session.lookup(ident) is None, (case, 'client remained mapped'))
        moving = []
        for index, offset in enumerate((.16, .34, .62, .96)):
            time.sleep(max(0, started + offset - time.monotonic()))
            shot = session.snap(f'{case}-{index}')
            moving.append((difference(shot, background), difference(shot, before)))
        time.sleep(max(0, started + 2.8 - time.monotonic()))

        def erased():
            shot = session.snap(f'{case}-erased')
            return shot if not ImageChops.difference(shot, background).getbbox() else None

        evidence.until(erased, session.hypr)
        report = profile(session, 'stop')
        evidence.save(session.out / f'{case}-profile.json', report)
        draws = count_frames(report, 'close', 'shader')
        if case == 'protected':
            require(draws == 0, ('protected Close drew a package pose', draws))
        else:
            require(draws > 10 and not count_frames(report, 'close', style) and
                    any(min(pair) > .25 for pair in moving),
                    (case, 'missing visible owning Close', draws, moving))
        observations[case] = dict(draws=draws, differences=moving, exact_final_erase=True)
    return dict(style=style, observations=observations, manifest=str(manifest),
                version=json.loads(session.hc('-j', 'version')))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('output', type=Path)
    parser.add_argument('--plugin', type=Path, required=True)
    parser.add_argument('--render-node', type=Path, default=None)
    parser.add_argument('--manifest', required=True, help='Manifest path or installed bundled selector')
    parser.add_argument('--style', required=True, choices=('burn', 'construction', 'paper'))
    parser.add_argument('--close', action='store_true', help='Exercise isolated fixed Close acquisition')
    args = parser.parse_args()
    if args.style == 'paper' and args.close:
        parser.error('paper is an Open-only package; preparation-close is included without --close')
    if args.render_node is not None and not args.render_node.is_char_device():
        parser.error('expected a DRM render node')
    manifest = args.manifest if args.manifest.startswith('bundled:') else Path(args.manifest).resolve(strict=True)
    check = (lambda session: verify_close(session, manifest, args.style)) if args.close else (
        (lambda session: verify_paper(session, manifest)) if args.style == 'paper' else
        (lambda session: verify(session, manifest, args.style)))
    result = evidence.session_run(args.output.resolve(), args.plugin.resolve(strict=True),
                                  args.render_node.resolve(strict=True) if args.render_node is not None else None, 'native',
                                  check)
    if args.close:
        # Log delivery may lag quiet output; check it after compositor cleanup.
        log = (args.output / 'private-hyprland.log').read_text(errors='replace')
        copies = log.count('shader close source copies=1 ')
        expected = sum(case['draws'] > 0 for case in result['observations'].values())
        require(copies == expected and 'using native fallback' not in log,
                ('expected one isolated crop for every owning Close', copies, expected))
        result['authorized_source_copies'] = copies
    evidence.save(args.output / 'observations.json', result)
    print(f'{args.style} live lifecycle evidence written to {args.output}')


if __name__ == '__main__':
    main()

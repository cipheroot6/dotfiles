#!/usr/bin/env python3
"""Capture private Bubble lifecycle evidence on matched native/package scenes.

Captures are not phase locked and do not establish visual parity, refraction
provenance, protected-pixel isolation, or resource retirement.
"""
import argparse
import json
from pathlib import Path
import time

from PIL import ImageChops

import compute_evidence as evidence
from cube_package_evidence import configure
from swarm_close_evidence import count_frames, profile, require
from swarm_open_evidence import stable_wallpaper

IDENT = 'bubble-package-lifecycle'
DURATION = 1400


def overlapping_lifecycle(session, manifest, background):
    """Record a resize during motion and the post-close scene on both routes."""
    configure(session, 'workspace={enabled=false},window={enabled=false}')
    lower_id = IDENT + '-lower'
    lower = session.open(lower_id, image=True)
    session.move(lower, 160, 140)
    time.sleep(.7)
    underlay = session.snap('overlap-lower-only')
    require(ImageChops.difference(underlay, background).getbbox(), 'overlapping lower client absent')
    observations = {}
    for mode in ('native', 'package'):
        effect = json.dumps(str(manifest)) if mode == 'package' else '""'
        configure(session, 'workspace={enabled=false},window={enabled=true,style="bubble",'
                  f'open={{enabled=true,effect={effect},effect_duration={DURATION}}},'
                  f'close={{enabled=true,effect={effect},effect_duration={DURATION}}},'
                  f'movement={{enabled=true}},move={{effect={effect},effect_duration={DURATION}}}}}')
        before = session.snap(f'{mode}-overlap-before')
        session.hc('hyprimate:profile', 'start')
        client = session.open(IDENT, image=True)
        session.move(client, 210, 180)
        time.sleep(.12)
        session.snap(f'{mode}-overlap-open')
        selector = json.dumps('address:' + client['address'])
        for step in range(1, 9):
            session.move(client, 210 + 12 * step, 180 + 3 * step)
            if step == 4:
                session.hc('eval', 'assert(hl.dispatch(hl.dsp.window.resize({'
                           f'x=520,y=356,relative=false,window={selector}' + '})).ok)')
                evidence.until(lambda: (current := session.lookup(IDENT)) and
                               current['address'] == client['address'] and
                               tuple(current['size']) == (520, 356), session.hypr)
            time.sleep(.025)
        session.snap(f'{mode}-overlap-resized-moving')
        session.close(IDENT)
        session.snap(f'{mode}-overlap-close')
        time.sleep(2)
        after = session.snap(f'{mode}-overlap-post-close-2s')
        time.sleep(3)
        later = session.snap(f'{mode}-overlap-post-close-5s')
        report = profile(session, 'stop')
        evidence.save(session.out / f'{mode}-overlap-profile.json', report)
        route, other = ('bubble', 'shader') if mode == 'native' else ('shader', 'bubble')
        draws = {operation: count_frames(report, operation, route) for operation in ('shared', 'close')}
        substitutions = {operation: count_frames(report, operation, other) for operation in ('shared', 'close')}
        # The native route is a control. Its Close may be refused by the host's one-second stale-bind
        # gate on the software-GL guest, so only the package route must draw Close.
        require(draws['shared'] > 1 and (mode == 'native' or draws['close'] > 1) and
                not any(substitutions.values()), (mode, 'overlap lifecycle route mismatch', draws, substitutions))
        observations[mode] = {
            'drawn_frames': draws,
            'resize_acknowledged': [520, 356],
            'before_matches_lower_only': not bool(ImageChops.difference(before, underlay).getbbox()),
            'post_close_2s_matches_before': not bool(ImageChops.difference(after, before).getbbox()),
            'post_close_5s_matches_before': not bool(ImageChops.difference(later, before).getbbox()),
            'post_close_frames_match': not bool(ImageChops.difference(after, later).getbbox()),
        }
    session.close(lower_id)
    return observations



def stock_wake(session, manifest):
    """Prove package wakes persist, survive their owner and retire on stock Hyprland."""
    import re
    effect = json.dumps(str(manifest))
    configure(session, 'workspace={enabled=false},window={enabled=true,style="bubble",'
              'open={enabled=false},close={enabled=false},movement={enabled=true},'
              f'move={{effect={effect},effect_duration=6000}}}}')
    ident = IDENT + '-wake'
    # Plugin diagnostics go to the compositor's stderr, not the Hyprland debug log.
    stderr_log = session.out / 'hyprland.log'
    start = stderr_log.stat().st_size

    last = ['']

    def log():
        # The file is on a shared mount that is being appended to; a read can
        # transiently fail with ENODATA. Keep the last good text then.
        try:
            with stderr_log.open('rb') as stream:
                stream.seek(start)
                last[0] = stream.read().decode(errors='replace')
        except OSError:
            pass
        return last[0]

    def count(pattern):
        return len(re.findall(pattern, log()))
    owner = session.open(ident, image=True)
    time.sleep(.7)
    x, y = owner['at']
    for step in range(1, 9):
        session.move(owner, x + 14 * step, y + 4 * step)
        time.sleep(.025)
    post = r'\[hyprimate\] continuation draw placement=post_windows'
    under = r'\[hyprimate\] continuation draw placement=under_owner'
    damage = r'\[hyprimate\] stock damage monitor=\d+ area=(\d+) output=(\d+)'
    evidence.until(lambda: count(r'\[hyprimate\] continuation accepted owner=') >= 1, session.hypr)
    # While the owner is rendered its wake lies under it, as native places it.
    evidence.until(lambda: count(under) >= 4, session.hypr)
    under_before_close = count(under)
    before_close = count(post)
    session.close(ident)
    evidence.until(lambda: not session.lookup(ident), session.scene)
    # Once the owner is gone the host detaches it and the wake lies over the windows.
    evidence.until(lambda: count(post) >= before_close + 6, session.hypr)
    after_close = count(post)
    # The wake outlives its owner on its own clock and then retires; afterwards it must stop
    # drawing and stop requesting frames.
    evidence.until(lambda: count(r'\[hyprimate\] continuation terminal ') >= 1, session.hypr)
    settled = count(post)
    frames_settled = count(damage)
    time.sleep(1.0)
    require(count(post) == settled, 'wake kept drawing after it retired')
    require(count(damage) <= frames_settled + 1, 'wake kept requesting frames after it retired')
    text = log()
    with session.instance_log.open(errors='replace') as stream:
        require('using native fallback' not in stream.read(), 'stock wake caused a native fallback')
    areas = [(int(a), int(o)) for a, o in re.findall(damage, text)]
    require(areas, 'no wake damage was recorded')
    partial = [a / o for a, o in areas if a < o]
    require(partial, 'every wake frame damaged the whole output')
    # The first frame of a wake has no footprint and may damage the output once.
    require(len(partial) >= len(areas) - 2, 'wake damaged the whole output more than once')
    require(sum(partial) / len(partial) < .5, 'wake damage is not footprint-limited')
    require(under_before_close >= 4, 'no under-owner draws while the owner was live')
    damage_stats = dict(frames=len(areas), whole_output_frames=len(areas) - len(partial),
                        mean_partial_fraction=round(sum(partial) / len(partial), 4),
                        max_partial_fraction=round(max(partial), 4))
    return dict(kind='stock-wake', accepted=count(r'\[hyprimate\] continuation accepted owner='),
                under_owner_draws_before_close=under_before_close, damage=damage_stats,
                post_windows_draws_before_close=before_close, post_windows_draws_after_close=after_close,
                post_windows_draws_total=settled,
                terminal=count(r'\[hyprimate\] continuation terminal '),
                scope='ordinary-render evidence (issued/executed/presented), not exclusion proof')


def verify(session, manifest):
    def settings(enabled):
        effect = json.dumps(str(manifest)) if enabled else '""'
        active = 'true' if enabled else 'false'
        configure(session, 'workspace={enabled=false},window={enabled=true,style="bubble",'
                  f'open={{enabled={active},effect={effect},effect_duration={DURATION}}},'
                  f'close={{enabled={active},effect={effect},effect_duration={DURATION}}},'
                  f'movement={{enabled={active}}},move={{effect={effect},effect_duration={DURATION}}}}}')
        session.hc('eval', 'hl.config({decoration={blur={enabled=false}}})')

    def same(name, expected):
        def match():
            image = session.snap(name)
            return image if not ImageChops.difference(image, expected).getbbox() else None
        return evidence.until(match, session.hypr)

    def count(report, route, operation):
        return count_frames(report, operation, route)

    settings(False)
    session.hc('eval', 'hl.animation({leaf="windowsMove",enabled=false}); '
               'hl.animation({leaf="fade",enabled=false})')
    background = stable_wallpaper(session)
    source = session.open(IDENT, image=True)
    time.sleep(.7)
    flat = session.snap('flat-reference')
    require(ImageChops.difference(flat, background).getbbox(), 'flat client absent')
    session.close(IDENT)
    same('flat-erased', background)
    settings(True)
    log_start = session.instance_log.stat().st_size
    results = {}

    session.hc('hyprimate:profile', 'start')
    source = session.open(IDENT, image=True)
    evidence.until(lambda: count(profile(session, 'report'), 'shader', 'shared') > 2, session.hypr)
    same('opening-exact-handoff', flat)
    report = profile(session, 'stop')
    require(count(report, 'shader', 'shared') > 2, 'package Open did not draw')
    require(count(report, 'bubble', 'shared') == 0, 'native Open fallback')
    evidence.save(session.out / 'open-profile.json', report)
    results['open'] = {'exact_flat_handoff': True, 'shader_shared': count(report, 'shader', 'shared')}

    session.hc('hyprimate:profile', 'start')
    origin = source['at']
    selector = 'window="address:' + source['address'] + '"'
    for i in range(1, 9):
        x, y = origin[0] + 14 * i, origin[1] + 4 * i
        session.hc('eval', f'assert(hl.dispatch(hl.dsp.window.move({{x={x},y={y},relative=false,{selector}}})).ok)')
        time.sleep(.025)
    evidence.until(lambda: count(profile(session, 'report'), 'shader', 'shared') > 1, session.hypr)
    session.snap('move-before-close')
    session.close(IDENT)
    same('move-close-erased', background)
    report = profile(session, 'stop')
    require(count(report, 'shader', 'shared') > 1 and count(report, 'shader', 'close') > 1,
            'Move to Close did not stay package-owned')
    require(count(report, 'bubble', 'shared') == 0 and count(report, 'bubble', 'close') == 0,
            'native Move/Close fallback')
    evidence.save(session.out / 'move-close-profile.json', report)
    results['move_close'] = {'exact_erase': True, 'shader_shared': count(report, 'shader', 'shared'),
                             'shader_close': count(report, 'shader', 'close')}

    session.hc('hyprimate:profile', 'start')
    session.open(IDENT, image=True)
    evidence.until(lambda: count(profile(session, 'report'), 'shader', 'shared') > 2, session.hypr)
    session.close(IDENT)
    same('open-close-erased', background)
    report = profile(session, 'stop')
    require(count(report, 'shader', 'shared') > 2 and count(report, 'shader', 'close') > 1,
            'interrupted Open to Close did not stay package-owned')
    require(count(report, 'bubble', 'shared') == 0 and count(report, 'bubble', 'close') == 0,
            'native interrupted Open/Close fallback')
    evidence.save(session.out / 'open-close-profile.json', report)
    with session.instance_log.open() as stream:
        stream.seek(log_start)
        failures = [line.strip() for line in stream if 'using native fallback' in line or
                    'window lifecycle' in line.lower() and 'fail' in line.lower()]
    require(not failures, ('package errors or fallback', failures))
    results['open_close'] = {'exact_erase': True, 'shader_close': count(report, 'shader', 'close')}
    results['overlapping_resize'] = overlapping_lifecycle(session, manifest, background)
    results['stock_wake'] = stock_wake(session, manifest)
    results['overlapping_resize_scope'] = (
        'Diagnostic unsynchronized captures, not parity or proof of refraction, '
        'wake attribution, protection, erasure, or resource retirement')
    results['scope'] = 'window-local assertions plus diagnostic overlapping-scene captures'
    results['compositor'] = json.loads(session.hc('-j', 'version'))
    return results


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('output', type=Path)
    parser.add_argument('--plugin', required=True, type=Path)
    parser.add_argument('--render-node', type=Path,
                        help='override the active compositor GPU DRM render node')
    parser.add_argument('--package', required=True, type=Path)
    parser.add_argument('--runtime-root', type=Path, default=Path('/var/tmp'),
                        help='short directory for disposable compositor sockets and runtime state')
    args = parser.parse_args()
    plugin, manifest = (p.resolve(strict=True) for p in (args.plugin, args.package))
    node = args.render_node
    out = args.output.resolve()
    result = evidence.session_run(out, plugin, node, 'native',
                                  lambda session: verify(session, manifest),
                                  runtime_root=args.runtime_root.resolve(strict=True))
    result['plugin_sha256'] = evidence.construction.digest(plugin)
    result['package_artifacts'] = {p.name: evidence.construction.digest(p) for p in manifest.parent.iterdir() if p.is_file()}
    evidence.save(out / 'observations.json', result)
    print(f'Bubble private window-local witness written to {out}')


if __name__ == '__main__':
    main()

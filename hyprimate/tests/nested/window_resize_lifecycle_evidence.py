#!/usr/bin/env python3
"""Exercise changing window extents, reversal and handoff on a private output."""
import argparse
import json
from pathlib import Path
import time

from PIL import ImageChops

import compute_evidence as evidence
from cube_package_evidence import configure
from paper_worker_evidence import print_fiducial
from swarm_close_evidence import count_frames, profile, require
from swarm_open_evidence import ORIGIN, changed_pixels_outside, stable_wallpaper

IDENT = 'window-resize-evidence'
BASE = (440, 300)
LARGE = (520, 356)


def verify(session, manifest, style):
    def select(mode):
        effect = json.dumps(str(manifest)) if mode == 'package' else '""'
        active = 'false' if mode == 'flat' else 'true'
        configure(session, f'workspace={{enabled=false}},window={{enabled=true,style="{style}",'
                  f'movement={{enabled={active}}},open={{enabled=false}},close={{enabled=false}},'
                  f'move={{effect=""}},resize={{effect={effect},effect_duration=10000}}}}')

    def resize(client, dimensions):
        x, y = dimensions
        selector = json.dumps('address:' + client['address'])
        session.hc('eval', f'assert(hl.dispatch(hl.dsp.window.resize({{x={x},y={y},'
                   f'relative=false,window={selector}}})).ok);'
                   f'assert(hl.dispatch(hl.dsp.window.move({{x={ORIGIN[0]},y={ORIGIN[1]},'
                   f'relative=false,window={selector}}})).ok)')

        def applied():
            current = session.lookup(IDENT)
            if current and current['address'] == client['address'] and tuple(current['size']) == dimensions:
                require(tuple(current['at']) == ORIGIN, ('resize changed anchor', current))
                return current
            return None

        evidence.until(applied, session.hypr)

    def wait_same(name, reference):
        def match():
            frame = session.snap(name)
            return frame if not ImageChops.difference(frame, reference).getbbox() else None
        return evidence.until(match, session.hypr)

    select('flat')
    session.hc('eval', 'hl.animation({leaf="windowsIn",enabled=false}); '
               'hl.animation({leaf="windowsMove",enabled=false}); '
               'hl.animation({leaf="fade",enabled=false}); '
               'hl.config({decoration={blur={enabled=false}}})')
    background = stable_wallpaper(session)
    session.send('open', IDENT, width=BASE[0], height=BASE[1], construction='light')
    client = evidence.until(lambda: session.lookup(IDENT), session.scene)
    require(tuple(client['at']) == ORIGIN and tuple(client['size']) == BASE,
            ('unexpected initial fixture placement', client))
    time.sleep(.65)
    flat = {BASE: session.snap('flat-base')}
    resize(client, LARGE)
    time.sleep(.55)
    flat[LARGE] = session.snap('flat-large')
    resize(client, BASE)
    wait_same('before-resize', flat[BASE])
    observations = {}
    for mode in ('native', 'package'):
        select(mode)
        route = style if mode == 'native' else 'shader'
        log_offset = session.instance_log.stat().st_size
        session.hc('hyprimate:profile', 'start')
        legs = []
        for index, (start, end) in enumerate(((BASE, LARGE), (LARGE, BASE))):
            for step in range(1, 9):
                resize(client, tuple(round(a + (b - a) * step / 8) for a, b in zip(start, end)))
                time.sleep(.04)
            frame = session.snap(f'{mode}-active-{index}')
            crop = (*ORIGIN, ORIGIN[0] + end[0], ORIGIN[1] + end[1])
            shape = (*ORIGIN, *end)
            actual = print_fiducial(frame, shape)
            control = print_fiducial(flat[end], shape)
            if style == 'construction':
                x, y, right, bottom = crop
                pixels = changed_pixels_outside(frame, flat[end], (x - 3, y - 3, right + 3, bottom + 3), 24)
                require(pixels > 200 and max(abs(a - b) for a, b in zip(actual, control)) < 6,
                        (mode, index, 'no supporting crew or print left its source', pixels, actual, control))
            else:
                changed = ImageChops.difference(frame, flat[end]).crop(crop).convert('RGB')
                r, g, b = changed.split()
                pixels = sum(ImageChops.lighter(ImageChops.lighter(r, g), b).histogram()[16:])
                # A native Paper fold can shift the marker by dozens of pixels,
                # but it must stay in the lower-right part of the print.
                require(pixels > 200 and actual[0] > end[0] * .58 and actual[1] > end[1] * .60 and
                        max(abs(a - b) / axis for a, b, axis in zip(actual, control, end)) < .20,
                        (mode, index, 'no true upright deformation', pixels, actual, control))
            legs.append(pixels)
        wait_same(mode + '-settled', flat[BASE])
        report = profile(session, 'stop')
        evidence.save(session.out / f'{mode}-profile.json', report)
        draws = sum(count_frames(report, kind, route) for kind in ('resize', 'move', 'shared'))
        with session.instance_log.open() as stream:
            stream.seek(log_offset)
            fallback = [line.strip() for line in stream if 'using native fallback' in line]
        require(draws > 10 and not fallback, (mode, 'Resize failed to retain ownership', draws, fallback))
        other = style if mode == 'package' else 'shader'
        require(not sum(count_frames(report, kind, other) for kind in ('resize', 'move', 'shared')),
                (mode, 'native/package substitution', report))
        observations[mode] = dict(drawn_frames=draws, changed_pixels=legs, exact_settle=True)
    session.close(IDENT)
    wait_same('exact-erase', background)
    return dict(style=style, observations=observations, exact_erase=True,
                version=json.loads(session.hc('-j', 'version')))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('output', type=Path)
    parser.add_argument('--plugin', type=Path, required=True)
    parser.add_argument('--render-node', type=Path,
                        help='override the active compositor GPU DRM render node')
    parser.add_argument('--manifest', required=True, help='Manifest path or installed bundled selector')
    parser.add_argument('--style', choices=('paper', 'construction'), required=True)
    args = parser.parse_args()
    if args.render_node is not None and not args.render_node.is_char_device():
        parser.error('expected a DRM render node')
    manifest = args.manifest if args.manifest.startswith('bundled:') else Path(args.manifest).resolve(strict=True)
    result = evidence.session_run(args.output.resolve(), args.plugin.resolve(strict=True),
                                  args.render_node, 'native',
                                  lambda session: verify(session, manifest, args.style))
    evidence.save(args.output / 'observations.json', result)
    print(f'{args.style} Resize live evidence written to {args.output}')


if __name__ == '__main__':
    main()

#!/usr/bin/env python3
"""Witness native and staged Construction crew-carry on a private compositor runtime.

The staged case requires the separately named effect-crew-carry.json manifest.
Both cases use the printed PaperEvidence specimen, the default crew_carry selector,
and the same real position commands. This is live behavior/ownership evidence,
not a timing benchmark or phase-matched parity claim.
"""
import argparse
import json
from pathlib import Path
import time

from PIL import ImageChops

import compute_evidence as evidence
from paper_worker_evidence import print_fiducial
from swarm_open_evidence import changed_pixels_outside, stable_wallpaper

IDENT = 'construction-carry-evidence'
BASE = (180, 160)
MID = (300, 250)
END = (420, 340)
SIZE = (440, 300)
STEPS = 10


def require(condition, detail):
    if not condition:
        raise RuntimeError(detail)


def configure(session, manifest, enabled):
    effect = json.dumps(str(manifest)) if manifest else '""'
    session.hc('eval', 'hl.config({decoration={blur={enabled=false}},plugin={hyprimate={'
               'workspace={enabled=false},window={enabled=true,style="construction",'
               'movement={enabled=' + str(enabled).lower() +
               ',options={construction={variant="crew_carry"}}},'
               'open={enabled=false,effect=""},close={enabled=false,effect=""},'
               'move={effect=' + effect + ',effect_duration=12000},resize={effect=""}}}}})')
    errors = session.hc('configerrors')
    require(not errors.strip(), ('private Construction config errors', errors))
    expected = {
        'decoration:blur:enabled': False,
        'plugin:hyprimate:window:style': 'construction',
        'plugin:hyprimate:window:movement:enabled': enabled,
        'plugin:hyprimate:window:movement:options:construction:variant': 'crew_carry',
        'plugin:hyprimate:window:move:effect': str(manifest) if manifest else '',
        'plugin:hyprimate:window:open:enabled': False,
        'plugin:hyprimate:window:close:enabled': False,
    }
    observed = {}
    for key, wanted in expected.items():
        raw = json.loads(session.hc('-j', 'getoption', key))
        value = raw.get('str') if isinstance(wanted, str) else raw.get('bool')
        require(value == wanted, ('Construction selection did not apply', key, wanted, raw))
        observed[key] = raw
    return observed


def geometry(session, position):
    session.move(session.lookup(IDENT), *position)
    def matches():
        item = session.lookup(IDENT)
        return item if item and item.get('at') == list(position) and item.get('size') == list(SIZE) else None
    item = evidence.until(matches, session.hypr)
    return item


def move_path(session, start, end, label, frames):
    samples = []
    for index in range(1, STEPS + 1):
        target = tuple(round(a + (b - a) * index / STEPS) for a, b in zip(start, end))
        item = geometry(session, target)
        samples.append({'index': index, 'at': list(item['at']), 'size': list(item['size'])})
        if target == MID:
            frames[label] = session.snap(label + '-mid')
        time.sleep(.035)
    return samples


def count_draws(report, style):
    return sum(row.get('drawn_frames', 0) for row in report.get('styles', [])
               if row.get('domain') == 'window' and row.get('style') == style
               and row.get('operation') in ('move', 'shared'))


def run_mode(session, manifest, background, flat_mid, flat_base):
    name = 'staged' if manifest else 'native'
    owner = 'shader' if manifest else 'construction'
    settings = configure(session, manifest, True)
    start_offset = session.instance_log.stat().st_size
    session.hc('hyprimate:profile', 'start')
    captured = {}
    outward = move_path(session, BASE, END, name + '-outward', captured)
    reverse = move_path(session, END, BASE, name + '-reverse', captured)
    report = json.loads(session.hc('hyprimate:profile', 'stop'))
    evidence.save(session.out / f'{name}-profile.json', report)
    item = session.lookup(IDENT)
    require(item and item.get('at') == list(BASE) and item.get('size') == list(SIZE),
            (name, 'strict final geometry mismatch', item, BASE, SIZE))
    require(len(json.loads(session.hc('-j', 'clients'))) == 1, (name, 'client count changed'))

    # A real Construction transport must own drawn frames and visibly depart
    # from the identical flat printed fixture at the same native geometry.
    active = captured.get(name + '-outward')
    reversed_active = captured.get(name + '-reverse')
    require(active is not None and reversed_active is not None, (name, 'mid-path captures missing'))
    x, y = MID
    width, height = SIZE
    # The sheet stays intact: the strong changes are the small crew sprites
    # below and beside it. Full-output mean error averages them away.
    body = (x - 3, y - 3, x + width + 3, y + height + 3)
    pixels = [changed_pixels_outside(frame, flat_mid, body, threshold=24)
              for frame in (active, reversed_active)]
    require(min(pixels) > 200, (name, 'no visible crew beyond the source on both legs', pixels))
    expected_fiducial = print_fiducial(flat_mid, (*MID, *SIZE))
    fiducials = [print_fiducial(frame, (*MID, *SIZE)) for frame in (active, reversed_active)]
    require(all(max(abs(a - b) for a, b in zip(point, expected_fiducial)) <= 5 for point in fiducials),
            (name, 'intact print moved relative to the native geometry', fiducials, expected_fiducial))
    drawn = count_draws(report, owner)
    wrong = [row for row in report.get('styles', []) if row.get('domain') == 'window'
             and row.get('drawn_frames', 0) > 0 and row.get('operation') in ('move', 'shared')
             and row.get('style') != owner]
    require(drawn > 0 and not wrong, (name, 'missing or substituted move ownership', owner, drawn, wrong))
    with session.instance_log.open() as stream:
        stream.seek(start_offset)
        case_log = stream.readlines()
    fallback = [line.rstrip() for line in case_log if 'using native fallback' in line]
    require(not fallback, (name, 'unexpected native fallback', fallback))

    def wait_same(label, reference):
        def match():
            return not ImageChops.difference(session.snap(label), reference).getbbox()
        evidence.until(match, session.hypr)

    wait_same(name + '-flat-end', flat_base)
    session.close(IDENT)
    wait_same(name + '-background-erase', background)
    return dict(settings=settings, owner=owner, drawn_frames=drawn, fallback_lines=fallback,
                command_count=len(outward) + len(reverse), outward=outward, reverse=reverse,
                strong_off_source_pixels=pixels, print_fiducials=fiducials,
                strict_final_geometry=item['at'] + item['size'], exact_flat_end=True,
                exact_background_erase=True)

def verify(session, manifest):
    monitor = session.monitor()
    require((monitor['width'], monitor['height'], monitor['scale'], monitor['transform']) == (1280, 960, 1, 0),
            ('expected native integral private output', monitor))
    session.hc('eval', 'hl.animation({leaf="windowsMove",enabled=false}); '
               'hl.animation({leaf="windowsIn",enabled=false}); '
               'hl.animation({leaf="fade",enabled=false})')
    session.hc('eval', 'hl.window_rule({name="construction-carry-evidence",'
               'match={title="^PaperEvidence-construction-carry-evidence$"},float=true,move="180 160",'
               'no_screen_share=false,no_blur=true})')
    background = stable_wallpaper(session)
    modes = {}
    for package in (None, manifest):
        configure(session, package, False)
        session.send('open', IDENT, width=SIZE[0], height=SIZE[1], construction='light')
        item = evidence.until(lambda: session.lookup(IDENT), session.scene)
        time.sleep(.8)  # Let the compositor's independent native opening settle before flat captures.
        require(item and item['size'] == list(SIZE), ('printed specimen geometry mismatch', item))
        geometry(session, BASE)
        flat_base = session.snap(('staged' if package else 'native') + '-flat-base')
        geometry(session, MID)
        flat_mid = session.snap(('staged' if package else 'native') + '-flat-mid')
        geometry(session, BASE)
        modes['staged' if package else 'native'] = run_mode(
            session, package, background, flat_mid, flat_base)
    return dict(modes=modes, native_geometry=[*BASE, *SIZE], mid_geometry=[*MID, *SIZE],
                fixture='printed asymmetric PaperEvidence Construction specimen',
                scope='Live transport ownership, reversal and exact native handoff; no timing benchmark.')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('output', type=Path)
    parser.add_argument('--plugin', type=Path, required=True)
    parser.add_argument('--render-node', type=Path,
                        help='override the active compositor GPU DRM render node')
    parser.add_argument('--manifest', type=Path, required=True,
                        help='Staged effect-crew-carry.json; must be the named crew-carry selector')
    args = parser.parse_args()
    plugin = args.plugin.resolve(strict=True)
    node = evidence.resolve_render_node(args.render_node)
    manifest = args.manifest.resolve(strict=True)
    require(manifest.name == 'effect-crew-carry.json',
            ('expected the separate named crew-carry manifest', manifest))
    result = evidence.session_run(args.output.resolve(), plugin, node, 'native',
                                  lambda session: verify(session, manifest), compute=False)
    result['plugin_sha256'] = evidence.construction.digest(plugin)
    result['manifest_sha256'] = evidence.construction.digest(manifest)
    evidence.save(args.output / 'observations.json', result)
    print(json.dumps(result, indent=2), flush=True)


if __name__ == '__main__':
    main()

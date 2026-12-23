#!/usr/bin/env python3
"""Probe stock Bubble lower-scene access in a disposable nested display.

The synthetic package emits an unmistakable marker and displays its lower-scene
input, or blue when unavailable. Outer KWin capture observes Hyprland's displayed
output; an inner screencopy is a separate request and may cause a replay. Neither
is a scene fence or a guarantee that final output capture excludes effects.
"""
import argparse
import json
from pathlib import Path
import shutil
import time

import numpy as np
from PIL import Image, ImageChops

import burn_capture_exclusion as display
import compute_evidence as evidence
from cube_package_evidence import configure
from swarm_close_evidence import count_frames, profile, require

IDENT = 'bubble-backdrop-probe'
DURATION = 12000

class BubbleDisplay(display.PrivateDisplaySession):
    def outer_snap(self, name):
        # The outer KWin raw capture reports RGBX8888; the shared legacy
        # Burn reader decoded it as BGRA. Normalize only this witness.
        b, g, r = super().outer_snap(name).split()
        image = Image.merge('RGB', (r, g, b))
        image.save(self.out / (name + '.png'))
        return image



def counts(image):
    pixels = np.asarray(image.convert('RGB'))
    r, g, b = (pixels[:, :, i] for i in range(3))
    green = (r >= 14) & (r <= 22) & (g >= 240) & (b >= 169) & (b <= 177)
    pink = (r >= 236) & (g >= 21) & (g <= 29) & (b >= 182) & (b <= 190)
    ys, xs = np.nonzero(green)
    yp, xp = np.nonzero(pink)
    return {
        'open_marker': int(((r > 245) & (g < 10) & (b > 245)).sum()),
        'move_marker': int(((r > 245) & (g > 245) & (b < 10)).sum()),
        'unavailable_blue': int(((r < 10) & (g < 10) & (b > 245)).sum()),
        'lower_generation_0': int(green.sum()),
        'lower_generation_0_bbox': [int(xs.min()), int(ys.min()), int(xs.max()), int(ys.max())] if xs.size else None,
        'lower_generation_1': int(pink.sum()),
        'lower_generation_1_bbox': [int(xp.min()), int(yp.min()), int(xp.max()), int(yp.max())] if xp.size else None,
    }


def probe_package(manifest, directory):
    # Keep the actual Bubble lifecycle and WASM, changing only its presentation
    # passes in a disposable copy. The production package is never modified.
    shutil.copytree(manifest.parent, directory)
    target = directory / manifest.name
    data = json.loads(target.read_text())
    membrane = next(p for p in data['passes'] if p['name'] == 'membrane')
    membrane['fragment'] = 'probe.frag'
    membrane.pop('inputs', None)
    data['event_capabilities'] = {'version': 1, 'open': {'optional': ['live_lower_scene']},
                                  'move': {'optional': ['live_lower_scene']}}
    target.write_text(json.dumps(data, indent=2) + '\n')
    shutil.copyfile(Path(__file__).parent / 'fixtures/bubble_backdrop_probe.frag', directory / 'probe.frag')
    return target


def settings(session, effect, *, enabled=True, opening=True):
    choice = json.dumps(str(effect)) if effect else '""'
    active = 'true' if enabled else 'false'
    active_open = 'true' if enabled and opening else 'false'
    configure(session, 'workspace={enabled=false},window={enabled=true,style="bubble",'
              f'open={{enabled={active_open},effect={choice},effect_duration={DURATION}}},'
              f'close={{enabled=false}},movement={{enabled={active}}},'
              f'move={{effect={choice},effect_duration={DURATION}}}}}')
    session.hc('eval', 'hl.config({decoration={blur={enabled=false}}}); '
               'hl.animation({leaf="windowsMove",enabled=false}); hl.animation({leaf="fade",enabled=false})')


def capture_until(session, name, predicate, detail, timeout=8):
    deadline = time.monotonic() + timeout
    last = None
    while time.monotonic() < deadline and session.hypr.poll() is None:
        last = counts(session.outer_snap(name))
        if predicate(last):
            return last
    raise RuntimeError((detail, last))


def run(session, manifest, probe):
    settings(session, None, enabled=False)
    lower_id = IDENT + '-lower'
    session.send('open', lower_id, width=440, height=300, construction='light')
    lower = evidence.until(lambda: session.lookup(lower_id), session.scene)
    session.move(lower, 180, 160)
    time.sleep(.7)
    lower_only = session.outer_snap('lower-only')
    lower_counts = counts(lower_only)
    require(lower_counts['lower_generation_0'] > 30, 'patterned lower window sentinel missing')
    result = {}
    session.hc('eval', 'hl.window_rule({name="bubble-backdrop-owner",'
               'match={title="^PaperEvidence-bubble-backdrop-probe$"},float=true,move="180 160"})')

    # Record native and actual package with identical separate lower client. These
    # are diagnostic, not phase-locked claims of visual parity.
    for mode, effect in (('native', None), ('package', manifest)):
        settings(session, effect)
        session.hc('hyprimate:profile', 'start')
        client = session.open(IDENT, image=True)
        time.sleep(.2)
        opened = session.outer_snap(mode + '-open')
        session.close(IDENT)
        settings(session, effect, opening=False)
        client = session.open(IDENT, image=True)
        time.sleep(.3)
        for i in range(1, 9):
            session.move(client, 180 + i * 8, 160 + i * 3)
            time.sleep(.025)
        moved = session.outer_snap(mode + '-move')
        report = profile(session, 'stop')
        evidence.save(session.out / (mode + '-profile.json'), report)
        route = 'bubble' if mode == 'native' else 'shader'
        require(count_frames(report, 'shared', route) > 1, (mode, 'no effect draws'))
        result[mode] = {'open_differs_from_lower': bool(ImageChops.difference(opened, lower_only).getbbox()),
                        'move_differs_from_lower': bool(ImageChops.difference(moved, lower_only).getbbox()),
                        'shared_draws': count_frames(report, 'shared', route)}
        session.close(IDENT)
        time.sleep(.5)

    settings(session, probe)
    client = session.open(IDENT, image=True)
    public = capture_until(session, 'probe-public-open',
                           lambda c: c['open_marker'] > 50 and c['lower_generation_0'] > 20 and
                           c['lower_generation_0_bbox'][0] < lower_counts['lower_generation_0_bbox'][0] - 10,
                           'Open did not bend the patterned lower client')
    session.close(IDENT)
    settings(session, probe, opening=False)
    client = session.open(IDENT, image=True)
    time.sleep(.3)
    # Move the owner in small steps: only portions of the output are damaged by
    # each movement. The sampled lower-client sentinel must survive the redraw.
    for i in range(1, 7):
        session.move(client, 180 + i * 3, 160)
        time.sleep(.04)
    moved = capture_until(session, 'probe-public-move',
                          lambda c: c['move_marker'] > 50 and c['lower_generation_0'] > 20 and
                          c['lower_generation_0_bbox'][0] < lower_counts['lower_generation_0_bbox'][0] - 10,
                          'Move lost the lower client after incremental movement')
    inner = counts(session.capture_inner_once())
    (session.out / 'inner-capture.png').rename(session.out / 'inner-public.png')
    require(inner['move_marker'] > 50, ('synthetic package marker absent from inner output capture', inner))
    session.send('generation', lower_id, generation=1)
    session.move(client, 201, 160)
    repainted = capture_until(session, 'probe-repainted-lower',
                               lambda c: c['move_marker'] > 50 and c['lower_generation_1'] > 20 and
                               c['lower_generation_1_bbox'][0] < lower_counts['lower_generation_0_bbox'][0] - 10,
                               'the changed underlay was not sampled during the next Move')

    selector = 'address:' + lower['address']
    session.hc('eval', 'assert(hl.dispatch(hl.dsp.window.set_prop({prop="no_screen_share",value="1",window=' +
               json.dumps(selector) + '})).ok)')
    require(session.hc('getprop', selector, 'no_screen_share').strip() == 'true', 'lower protection not applied')
    for i in range(1, 7):
        session.move(client, 198 + i * 3, 160)
        time.sleep(.04)
    protected = capture_until(session, 'probe-protected-move',
                              lambda c: c['move_marker'] > 50 and c['unavailable_blue'] > 1000,
                              'protected lower contributor did not deny the package input')
    protected_inner = counts(session.capture_inner_once())
    (session.out / 'inner-capture.png').rename(session.out / 'inner-protected.png')
    require(protected_inner['lower_generation_1'] == 0,
            ('protected lower sentinel visible in output capture', protected_inner))
    session.close(IDENT)
    session.close(lower_id)
    result['probe'] = {'public_open': public, 'public_move': moved, 'repainted_lower': repainted,
                       'protected_move': protected, 'protected_inner_output_capture': protected_inner,
                       'inner_output_capture': inner,
                       'inner_capture_scope': 'output capture; synthetic effect marker is not capture-excluded',
                       'damage_scope': 'incremental motion plus changed lower window; not an exact damage-area measurement'}
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('output', type=Path)
    parser.add_argument('--plugin', required=True, type=Path)
    parser.add_argument('--package', required=True, type=Path)
    parser.add_argument('--render-node', required=True, type=Path)
    parser.add_argument('--runtime-root', type=Path, default=Path('/tmp'))
    parser.add_argument('--private-net-parent', help=argparse.SUPPRESS)
    args = parser.parse_args()
    display.enter_private_network_namespace(__import__('sys').argv, args.private_net_parent)
    out = args.output.resolve()
    out.mkdir(parents=True, exist_ok=True)
    manifest = args.package.resolve(strict=True)
    probe = probe_package(manifest, out / 'synthetic-probe')
    with display.private_session(out, args.plugin.resolve(strict=True), args.render_node.resolve(strict=True),
                                 args.runtime_root.resolve(strict=True), session_type=BubbleDisplay) as session:
        result = run(session, manifest, probe)
    result['scope'] = 'Private stock nested compositor, synthetic lower-scene probe; no scene-fence or final-capture-exclusion guarantee.'
    evidence.save(out / 'observations.json', result)


if __name__ == '__main__':
    main()

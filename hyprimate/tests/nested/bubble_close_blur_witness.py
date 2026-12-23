#!/usr/bin/env python3
"""Witness stock Bubble interrupted posed Close blur against a no-blur control.

Run only with the matching built plugin and installed Bubble manifest. Captures
are outer-display observations, not scene-acceptance or capture-exclusion proofs.
"""
import argparse
import json
from pathlib import Path
import shutil
import sys
import time

import numpy as np
from PIL import Image, ImageChops

import bubble_backdrop_witness as backdrop
import burn_capture_exclusion as display
import compute_evidence as evidence
from cube_package_evidence import configure
from swarm_close_evidence import count_frames, profile, require

IDENT = 'bubble-close-blur'
LOWER = IDENT + '-lower'
ORIGIN = (180, 160)
DURATION = 6000


class Session(backdrop.BubbleDisplay):
    def __init__(self, *args):
        super().__init__(*args)
        self.env['HYPRIMATE_MAPPED_BLUR_TRACE'] = '1'


def configure_case(session, manifest, predecessor, blur):
    effect = json.dumps(str(manifest))
    opening = str(predecessor == 'open').lower()
    moving = str(predecessor == 'move').lower()
    parameters = json.dumps(json.dumps({'movement_trail': 0, 'movement_microbubbles': 0}, separators=(',', ':')))
    configure(session, 'workspace={enabled=false},window={enabled=true,style="bubble",'
              f'open={{enabled={opening},effect={effect},effect_duration={DURATION},effect_parameters={parameters}}},'
              f'close={{enabled=true,effect={effect},effect_duration={DURATION},effect_parameters={parameters}}},'
              f'movement={{enabled={moving}}},move={{effect={effect},effect_duration={DURATION},effect_parameters={parameters}}}}}')
    session.hc('eval', 'hl.config({decoration={active_opacity=0.82,inactive_opacity=0.82,'
               'rounding=0,shadow={enabled=false},blur={enabled=' + str(blur).lower() +
               ',size=8,passes=3}}}); hl.animation({leaf="windowsMove",enabled=false}); '
               'hl.animation({leaf="fade",enabled=false})')
    for event in ('open', 'close', 'move'):
        value = json.loads(session.hc('-j', 'getoption', f'plugin:hyprimate:window:{event}:effect'))
        require(value.get('str') == str(manifest), ('package selection failed', event, value))
    actual = json.loads(session.hc('-j', 'getoption', 'decoration:blur:enabled'))
    require(actual.get('bool', actual.get('int')) == blur, ('blur setting failed', actual))


def gradient_transfer(frame, background):
    """Projection of output edge gradients onto the independently captured underlay.

    Source content adds noise, but cannot by itself create the registered lower
    print's numerous aligned edges. Compare only the same crop and event timing.
    """
    x, y = ORIGIN
    box = (x + 65, y + 45, x + 355, y + 255)
    base = np.asarray(background.crop(box).convert('L'), dtype=np.float64)
    shot = np.asarray(frame.crop(box).convert('L'), dtype=np.float64)
    reference = np.diff(base, axis=1)
    observed = np.diff(shot, axis=1)
    energy = float(np.sum(reference * reference))
    require(energy > 100000, ('underlay has insufficient registered detail', energy))
    return float(np.sum(reference * observed) / energy)



def covered_transfer(control, blurred, background):
    x, y = ORIGIN
    box = (x + 30, y + 25, x + 410, y + 275)
    base = np.asarray(background.crop(box).convert('L'), dtype=np.float64)
    reference = np.diff(base, axis=1)
    a = np.asarray(control.crop(box).convert('L'), dtype=np.float64)
    b = np.asarray(blurred.crop(box).convert('L'), dtype=np.float64)
    # Select underlay edges covered in both captures, avoiding ordinary sharp
    # background outside the evolving membrane and its eroded portions.
    covered = (np.abs(a[:, :-1] - base[:, :-1]) > 5) & (np.abs(b[:, :-1] - base[:, :-1]) > 5)
    covered &= np.abs(reference) > 12
    energy = float(np.sum(reference[covered] ** 2))
    require(covered.sum() > 50 and energy > 100000, ('insufficient covered pattern edges', int(covered.sum()), energy))
    reduction = float(np.sum(reference[covered] * (np.diff(a, axis=1) - np.diff(b, axis=1))[covered]) / energy)
    return dict(reduction=reduction, covered_edges=int(covered.sum()), edge_energy=energy)


def zero_matte_package(manifest, directory):
    shutil.copytree(manifest.parent, directory)
    path = directory / 'membrane.frag'
    source = path.read_text()
    original = 'colour=membrane(bubbleSurface(0),logical,false)*z_blur_weight;'
    require(source.count(original) == 1, 'expected one authored Bubble blur weight')
    path.write_text(source.replace(original, 'colour=vec4(0.0);'))
    return directory / manifest.name


def delta(frame, background):
    pixels = np.asarray(ImageChops.difference(frame, background), dtype=np.uint8)
    return int(np.count_nonzero(np.max(pixels, axis=2) > 3))


def case(session, manifest, background, predecessor, blur, variant='production'):
    label = f'{predecessor}-{variant}-blur-{int(blur)}'
    configure_case(session, manifest, predecessor, blur)
    session.hc('hyprimate:profile', 'start')
    started = time.monotonic()
    owner = f'{IDENT}-{label}'
    session.send('open', owner, width=440, height=300, image=True)
    client = evidence.until(lambda: session.lookup(owner), session.scene)
    if predecessor == 'open':
        time.sleep(max(0, started + 4.0 - time.monotonic()))
    if predecessor == 'move':
        time.sleep(.7)
        for step in range(1, 7):
            session.move(client, ORIGIN[0] + step * 3, ORIGIN[1])
            time.sleep(.04)
    if predecessor != 'fresh':
        evidence.until(lambda: count_frames(profile(session, 'report'), 'shared', 'shader') > 2,
                       session.hypr)
        elapsed = time.monotonic() - started
        require(predecessor != 'open' or elapsed < DURATION / 1000 - 1,
                ('Open completed before interruption', elapsed))
    else:
        time.sleep(.7)
    before = profile(session, 'report')
    session.close(owner)
    close_time = time.monotonic()
    frames = []
    for index, target in enumerate((.02, .25, .5, 1.5)):
        time.sleep(max(0, close_time + target - time.monotonic()))
        shot = session.outer_snap(f'{label}-{index}')
        frames.append(dict(seconds=round(time.monotonic() - close_time, 3),
                           changed=delta(shot, background),
                           transfer=gradient_transfer(shot, background)))
    # A visually erased Close can keep submitting its posed pair until its
    # lifecycle ends; drain it before attributing receipts to the next arm.
    time.sleep(max(0, close_time + DURATION / 1000 + 3 - time.monotonic()))
    def erased():
        image = session.outer_snap(label + '-erased')
        return image if not ImageChops.difference(image, background).getbbox() else None
    evidence.until(erased, session.hypr)
    report = profile(session, 'stop')
    evidence.save(session.out / (label + '-profile.json'), report)
    shared = count_frames(before, 'shared', 'shader')
    closing = count_frames(report, 'close', 'shader')
    native = sum(count_frames(report, op, 'bubble') for op in ('shared', 'close'))
    require(closing > 2 and not native, (label, 'package route not retained', closing, native))
    require(predecessor == 'fresh' or shared > 2, (label, 'no predecessor shader draws', shared))
    require(frames[0]['changed'] > 100 and frames[-1]['changed'] < frames[0]['changed'],
            (label, 'no visible Close erosion', frames))
    return dict(label=label, predecessor_shader_draws=shared, close_shader_draws=closing,
                native_draws=native, samples=frames,
                exact_background_erase=True)


def run(session, manifest, zero_matte):
    session.hc('eval', 'hl.window_rule({name="bubble-close-blur-owner",'
               'match={title="^PaperEvidence-bubble-close-blur-.*-blur-[01]$"},'
               'float=true,move="180 160",no_blur=false})')
    session.hc('eval', 'hl.window_rule({name="bubble-close-blur-lower",'
               'match={title="^PaperEvidence-bubble-close-blur-lower$"},no_blur=true})')
    configure(session, 'workspace={enabled=false},window={enabled=false}')
    session.hc('eval', 'hl.config({general={border_size=0},decoration={active_opacity=0.82,inactive_opacity=0.82,'
               'rounding=0,shadow={enabled=false},blur={enabled=false}}}); '
               'hl.animation({leaf="windowsMove",enabled=false}); hl.animation({leaf="fade",enabled=false})')
    lower = session.open(LOWER)
    session.move(lower, *ORIGIN)
    time.sleep(.8)
    background = session.outer_snap('patterned-underlay')
    gradient_transfer(background, background)  # Validate underlay edge energy.
    results = {}
    # Keep the scene fixed across the blur-off, zero-matte and production arms.
    for predecessor in ('open', 'move', 'fresh'):
        off = case(session, manifest, background, predecessor, False)
        control = case(session, zero_matte, background, predecessor, True, 'zero-matte')
        on = case(session, manifest, background, predecessor, True)
        results[predecessor] = {'no_blur': off, 'zero_matte': control, 'blur': on}
        if predecessor != 'fresh':
            early = covered_transfer(
                Image.open(session.out / f'{predecessor}-zero-matte-blur-1-0.png'),
                Image.open(session.out / f'{predecessor}-production-blur-1-0.png'), background)
            require(early['reduction'] > .015, (predecessor, 'no measured backdrop softening', early))
            results[predecessor]['early_covered_edge_transfer'] = early
    configure(session, 'window={enabled=false}')
    session.close(LOWER)
    return results


def close_logs(path, ident, labels):
    # Read the flushed compositor log, not its buffered view during the test.
    lines = path.read_text(errors='replace').splitlines()
    starts = []
    for label in labels:
        title = f'title: "PaperEvidence-{ident}-{label}"'
        matches = [i for i, line in enumerate(lines) if '::unmapWindow]' in line and title in line]
        require(len(matches) == 1, (label, 'missing or ambiguous Close unmap', matches))
        starts.append(matches[0])
    require(starts == sorted(starts), ('Close unmaps out of order', starts))
    return ('\n'.join(lines[start:end]) for start, end in zip(starts, starts[1:] + [len(lines)]))


def validate_receipts(path, result):
    arms = [(group[key], key != 'no_blur') for group in result.values()
            for key in ('no_blur', 'zero_matte', 'blur')]
    for (arm, blur), logs in zip(arms, close_logs(path, IDENT, [arm['label'] for arm, _ in arms])):
        label = arm['label']
        require('using native fallback' not in logs, (label, 'native fallback'))
        marker = 'shader close source copies='
        require(logs.count(marker) == 1, (label, 'missing or ambiguous Close source receipt'))
        posed = logs.split(marker, 1)[1].count('shader close blur queued: posed')
        require((posed > 0) == blur, (label, 'unexpected posed Close blur receipts', posed))
        arm['posed_blur_receipts'] = posed


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('output', type=Path)
    parser.add_argument('--plugin', required=True, type=Path)
    parser.add_argument('--package', required=True, type=Path)
    parser.add_argument('--render-node', required=True, type=Path)
    parser.add_argument('--runtime-root', type=Path, default=Path('/tmp'))
    parser.add_argument('--private-net-parent', help=argparse.SUPPRESS)
    args = parser.parse_args()
    display.enter_private_network_namespace(sys.argv, args.private_net_parent)
    out = args.output.resolve()
    out.mkdir(parents=True, exist_ok=True)
    manifest = args.package.resolve(strict=True)
    declaration = json.loads(manifest.read_text())
    require(set(('open', 'move', 'close')) <= set(declaration['events']), 'Bubble events missing')
    zero_matte = zero_matte_package(manifest, out / 'zero-matte-package')
    require(declaration['window_lifecycle']['close_placement'] == 'fixed', 'Close is not fixed')
    with display.private_session(out, args.plugin.resolve(strict=True), args.render_node.resolve(strict=True),
                                 args.runtime_root.resolve(strict=True), session_type=Session) as session:
        result = run(session, manifest, zero_matte)
        version = json.loads(session.hc('-j', 'version'))
    validate_receipts(out / 'private-hyprland.log', result)
    evidence.save(out / 'observations.json', dict(cases=result, compositor=version,
        plugin_sha256=evidence.construction.digest(args.plugin),
        package_artifacts={p.name: evidence.construction.digest(p) for p in manifest.parent.iterdir() if p.is_file()},
        scope='Stock private nested output; timed paired arms are not phase locked. '
              'Receipts and screen pixels are not scene-fence or capture-exclusion evidence.'))
    print('Bubble posed Close witness written to', out)


if __name__ == '__main__':
    main()

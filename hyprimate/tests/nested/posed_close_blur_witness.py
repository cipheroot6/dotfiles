#!/usr/bin/env python3
"""Witness an independent lifecycle package's posed Close blur on stock Hyprland.

Compile the adjacent fixture's simulation.c into simulation.wasm before running.
The output captures and receipt trace do not establish capture exclusion or a
scene-validation fence. Unavailable compositor routes are failures, not passes.
"""
import argparse
import json
from pathlib import Path
import shutil
import sys
import time

import numpy as np
from PIL import Image, ImageChops

import bubble_close_blur_witness as blur_witness
import burn_capture_exclusion as display
import compute_evidence as evidence
from cube_package_evidence import configure
from swarm_close_evidence import count_frames, profile, require

ROOT = Path(__file__).resolve().parents[2]
FIXTURE = ROOT / 'tests/nested/fixtures/posed-close-blur/effect.json'
IDENT = 'posed-close-blur-witness'
LOWER = IDENT + '-lower'
ORIGIN = (180, 160)
DURATION = 6000


def configure_case(session, manifest, blur):
    configure(session, 'workspace={enabled=false},window={enabled=true,style="liquid",'
              'movement={enabled=false},open={enabled=false,effect=""},'
              'close={enabled=true,effect=' + json.dumps(str(manifest)) +
              ',effect_duration=' + str(DURATION) + '},move={effect=""},resize={effect=""}}')
    session.hc('eval', 'hl.config({decoration={active_opacity=0.82,inactive_opacity=0.82,'
               'rounding=0,shadow={enabled=false},blur={enabled=' + str(blur).lower() +
               ',size=8,passes=3}}}); hl.animation({leaf="windowsMove",enabled=false}); '
               'hl.animation({leaf="fadeIn",enabled=false}); '
               'hl.animation({leaf="fadeOut",enabled=true,speed=14,bezier="default"})')
    selected = json.loads(session.hc('-j', 'getoption', 'plugin:hyprimate:window:close:effect'))
    require(selected.get('str') == str(manifest), ('package selection failed', selected))
    actual = json.loads(session.hc('-j', 'getoption', 'decoration:blur:enabled'))
    require(actual.get('bool', actual.get('int')) == blur, ('blur setting failed', actual))


def marker_counts(image):
    x, y = ORIGIN
    pixels = np.asarray(image.convert('RGB'))
    corner = pixels[y + 15:y + 45, x + 15:x + 65]
    center = pixels[y + 100:y + 180, x + 140:x + 260]
    magenta = (corner[:, :, 0] > 220) & (corner[:, :, 1] < 35) & (corner[:, :, 2] > 220)
    red = (center[:, :, 0] > 220) & (center[:, :, 1] < 35) & (center[:, :, 2] < 35)
    return int(magenta.sum()), int(red.sum())


def case(session, manifest, background, label, blur, admitted):
    configure_case(session, manifest, blur)
    owner = f'{IDENT}-{label}'
    session.send('open', owner, width=440, height=300, image=True)
    client = evidence.until(lambda: session.lookup(owner), session.scene)
    require(tuple(client['at']) == ORIGIN and tuple(client['size']) == (440, 300),
            ('unexpected owner geometry', client))
    time.sleep(.7)
    before = session.outer_snap(label + '-ordinary')
    require(ImageChops.difference(before, background).getbbox() is not None,
            (label, 'ordinary owner was not visible'))
    session.hc('hyprimate:profile', 'start')
    session.close(owner)
    started = time.monotonic()
    time.sleep(max(0, started + .25 - time.monotonic()))
    frame = session.outer_snap(label + '-close')
    magenta, red = marker_counts(frame)
    pixels = np.asarray(frame.convert('RGB'))
    leaked = (pixels[:, :, 0] > 230) & (pixels[:, :, 1] > 230) & (pixels[:, :, 2] < 25)
    require(not leaked.any(), (label, 'package painted outside its declared Close footprint'))
    after_native_fade_marker = None
    if blur:
        # The package asks for six seconds, but the required stock grant must
        # expire with the shorter native fadeout, not the retained color crop.
        time.sleep(max(0, started + 2.5 - time.monotonic()))
        after_native_fade_marker, _ = marker_counts(session.outer_snap(label + '-after-native-fade'))
        require(after_native_fade_marker == 0, (label, 'package survived its required blur grant'))
    if not admitted:
        require(ImageChops.difference(frame, background).getbbox() is not None,
                (label, 'the ordinary fadeout was suppressed'))
    time.sleep(max(0, started + DURATION / 1000 + 3 - time.monotonic()))
    def erased():
        shot = session.outer_snap(label + '-erased')
        return shot if not ImageChops.difference(shot, background).getbbox() else None
    evidence.until(erased, session.hypr)
    report = profile(session, 'stop')
    evidence.save(session.out / (label + '-profile.json'), report)
    shader = count_frames(report, 'close', 'shader')
    builtins = sum(row['drawn_frames'] for row in report['styles']
                   if row['domain'] == 'window' and row['operation'] == 'close'
                   and row['style'] != 'shader')
    require(builtins == 0, (label, 'built-in substitution', builtins))
    require((shader > 2 and magenta > 500) if admitted else (shader == 0 and magenta == 0),
            (label, 'unexpected package presentation', shader, magenta))
    require(red == 0, (label, 'Close exposed lower-scene availability', red))
    return dict(shader_draws=shader, builtin_draws=builtins,
                marker_pixels=magenta, lower_scene_failure_pixels=red,
                after_native_fade_marker_pixels=after_native_fade_marker,
                ordinary_owner_visible=True, exact_background_erase=True)


def run(session, required, optional):
    session.hc('eval', 'hl.window_rule({name="posed-close-blur-owner",'
               'match={title="^PaperEvidence-posed-close-blur-witness-(required-off|optional-off|required-on)$"},'
               'float=true,move="180 160",no_blur=false})')
    session.hc('eval', 'hl.window_rule({name="posed-close-blur-lower",'
               'match={title="^PaperEvidence-posed-close-blur-witness-lower$"},no_blur=true})')
    configure(session, 'workspace={enabled=false},window={enabled=false}')
    session.hc('eval', 'hl.config({general={border_size=0},decoration={active_opacity=0.82,inactive_opacity=0.82,'
               'rounding=0,shadow={enabled=false},blur={enabled=false}}}); '
               'hl.animation({leaf="windowsMove",enabled=false}); hl.animation({leaf="fade",enabled=false})')
    monitor = session.monitor()
    require(monitor['scale'] == 1 and monitor['transform'] == 0, ('unexpected output', monitor))
    lower = session.open(LOWER)
    session.move(lower, *ORIGIN)
    time.sleep(.8)
    background = session.outer_snap('patterned-underlay')
    blur_witness.gradient_transfer(background, background)
    results = {
        'required_off': case(session, required, background, 'required-off', False, False),
        'optional_off': case(session, optional, background, 'optional-off', False, True),
        'required_on': case(session, required, background, 'required-on', True, True),
    }
    transfer = blur_witness.covered_transfer(Image.open(session.out / 'optional-off-close.png'),
                                            Image.open(session.out / 'required-on-close.png'), background)
    require(transfer['reduction'] > .015, ('no observed backdrop softening', transfer))
    results['covered_edge_transfer'] = transfer
    configure(session, 'window={enabled=false}')
    session.close(LOWER)
    return results


def validate_receipts(path, results):
    cases = ('required_off', 'optional_off', 'required_on')
    labels = [arm.replace('_', '-') for arm in cases]
    for arm, logs in zip(cases, blur_witness.close_logs(path, IDENT, labels)):
        posed = logs.count('shader close blur queued: posed')
        require('using native fallback' not in logs, (arm, 'fallback diagnostic'))
        require((posed > 0) == (arm == 'required_on'), (arm, 'unexpected posed receipt', posed))
        if arm == 'required_off':
            require('shader close declined: required posed_close_blur is unavailable' in logs,
                    (arm, 'missing required-capability denial'))
        else:
            require(logs.count('shader close source copies=') == 1, (arm, 'missing Close source receipt'))
        results[arm]['posed_receipts'] = posed


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('output', type=Path)
    parser.add_argument('--plugin', required=True, type=Path)
    parser.add_argument('--render-node', required=True, type=Path)
    parser.add_argument('--package', type=Path, default=FIXTURE)
    parser.add_argument('--runtime-root', type=Path, default=Path('/tmp'))
    parser.add_argument('--private-net-parent', help=argparse.SUPPRESS)
    args = parser.parse_args()
    display.enter_private_network_namespace(sys.argv, args.private_net_parent)
    out = args.output.resolve()
    out.mkdir(parents=True, exist_ok=True)
    required = args.package.resolve(strict=True)
    data = json.loads(required.read_text())
    require(data['event_capabilities']['close'] == {'required': ['posed_close_blur']},
            'expected the independent required-capability fixture')
    require((required.parent / 'simulation.wasm').is_file(), 'compile fixture simulation.wasm first')
    optional_dir = out / 'optional-package'
    shutil.copytree(required.parent, optional_dir)
    optional = optional_dir / required.name
    data['event_capabilities']['close'] = {'optional': ['posed_close_blur']}
    optional.write_text(json.dumps(data, indent=2) + '\n')
    with display.private_session(out, args.plugin.resolve(strict=True), args.render_node.resolve(strict=True),
                                 args.runtime_root.resolve(strict=True), session_type=blur_witness.Session) as session:
        result = run(session, required, optional)
        version = json.loads(session.hc('-j', 'version'))
    validate_receipts(out / 'private-hyprland.log', result)
    evidence.save(out / 'observations.json', dict(cases=result, compositor=version,
        plugin_sha256=evidence.construction.digest(args.plugin),
        package_artifacts={p.name: evidence.construction.digest(p) for p in required.parent.iterdir() if p.is_file()},
        scope='Stock scale-one private nested output; timed arms are not phase locked. '
              'The Close shader checks lower-scene availability, not capture exclusion or a scene fence.'))
    print('Posed Close blur witness written to', out)


if __name__ == '__main__':
    main()

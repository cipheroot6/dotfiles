#!/usr/bin/env python3
"""Witness explicit package failure isolation on a private compositor.

Requires Hyprland, hyprctl, grim, clang, wasm-ld and the dependencies of
compute_evidence.py. The compiler builds only a private, independent fixture;
no installed package is modified. Run, for example::

    python3 tests/nested/first_open_fallback_witness.py /tmp/open-witness \
        --plugin build/hyprimate.so --render-node /dev/dri/renderD128

The explicit missing bundled selector never touches the compiled-in package
root. If that root has no Liquid bundle, pass --expect-missing-implicit-bundle
to also verify the legacy automatic fallback without staging anything.
"""
import argparse
import json
import shutil
import subprocess
import time
from pathlib import Path

from PIL import ImageChops

import compute_evidence as evidence
from cube_package_evidence import configure
from swarm_open_evidence import stable_wallpaper

ROOT = Path(__file__).resolve().parents[2]
FIXTURES = ROOT / 'tests/nested/fixtures'
DURATION = 3000


def require(condition, detail):
    if not condition:
        raise RuntimeError(detail)


def counts(report, operation='open'):
    def total(style):
        return sum(int(row.get('drawn_frames', 0))
                   for row in report.get('styles', [])
                   if row.get('domain') == 'window'
                   and row.get('style') == style
                   and row.get('operation') in ('shared', operation))
    return {'builtin': total('liquid'), 'shader': total('shader')}


def make_fixtures(out):
    glsl = out / 'independent-glsl'
    wasm = out / 'independent-wasm'
    shutil.copytree(FIXTURES / 'retained-close-glsl', glsl)
    shutil.copytree(FIXTURES / 'retained-close-lifecycle', wasm)
    glsl_manifest = json.loads((glsl / 'effect.json').read_text())
    glsl_manifest['events'] = ['open']
    glsl_manifest.pop('event_capabilities')
    (glsl / 'effect.json').write_text(json.dumps(glsl_manifest))
    wasm_manifest = json.loads((wasm / 'effect.json').read_text())
    wasm_manifest['events'] = ['open']
    wasm_manifest.pop('event_capabilities')
    (wasm / 'effect.json').write_text(json.dumps(wasm_manifest))
    source = (wasm / 'simulation.c').read_text()
    require('HYPRIMATE_CLOSE' in source and 'observation.body[0] < 64.0' in source,
            'lifecycle fixture no longer supports selective trap adaptation')
    (wasm / 'simulation.c').write_text(source.replace('HYPRIMATE_CLOSE', 'HYPRIMATE_OPEN'))
    subprocess.run(['clang', '--target=wasm32', '-O2', '-ffreestanding',
                    '-I', str(ROOT / 'examples/shaders'), '-c',
                    str(wasm / 'simulation.c'), '-o', str(wasm / 'simulation.o')], check=True)
    subprocess.run(['wasm-ld', '--no-entry', '--export-memory',
                    str(wasm / 'simulation.o'), '-o', str(wasm / 'simulation.wasm')], check=True)
    invalid = out / 'invalid.json'
    invalid.write_text('{ invalid json')
    return glsl / 'effect.json', wasm / 'effect.json', invalid


def configure_open(session, effect, backend='native', duration=DURATION):
    configure(session, 'workspace={enabled=false},window={enabled=true,style="liquid",'
              'movement={enabled=false},open={enabled=true,options={liquid={'
              f'duration={DURATION},backend="{backend}",default_animation_edge="bottom"' +
              '}},effect=' + json.dumps(str(effect)) + f',effect_duration={duration}' +
              '},close={enabled=false,effect=""},move={effect=""},resize={effect=""}}')


def open_case(session, background, label, effect, expected, *, backend='native', duration=DURATION, keep=False):
    configure_open(session, effect, backend, duration)
    session.hc('hyprimate:profile', 'start')
    client = session.open(label)
    require(client is not None, (label, 'window did not map'))
    # Leave enough time for first-frame faults and frame submission, but stay
    # within the configured animation duration for the positive controls.
    time.sleep(.7)
    frame = session.snap(label)
    report = json.loads(session.hc('hyprimate:profile', 'stop'))
    evidence.save(session.out / (label + '-profile.json'), report)
    actual = counts(report)
    require((actual['builtin'] > 0) == (expected == 'native') and
            (actual['shader'] > 0) == (expected == 'shader'),
            (label, 'unexpected renderer', expected, actual))
    if expected == 'ordinary':
        item = session.lookup(label)
        require(item is not None, (label, 'window disappeared'))
        x, y = item['at']
        w, h = item['size']
        # Ordinary compositor presentation must remain visible, not just avoid
        # incrementing plugin counters. Ignore the border and shadows.
        box = (x + 20, y + 20, x + w - 20, y + h - 20)
        require(ImageChops.difference(frame.crop(box), background.crop(box)).getbbox() is not None,
                (label, 'ordinary window not visible'))
    if not keep:
        session.close(label)
        time.sleep(.15)
    return {'effect': str(effect), 'expected': expected, 'counts': actual}


def verify(session, glsl, wasm, invalid, missing_implicit_bundle):
    session.hc('eval', 'hl.config({decoration={blur={enabled=false}}}); '
               'hl.animation({leaf="fade",enabled=false})')
    # Override the default fixture rule with exact-title positions before map.
    session.hc('eval', 'hl.window_rule({name="construction-test",'
               'match={title="^PaperEvidence-.*$"},float=true,move="96 96"}); '
               'hl.window_rule({name="first-open-trap",'
               'match={title="^PaperEvidence-fault-first$"},float=true,move="32 96"})')
    background = stable_wallpaper(session)
    missing = session.out / 'does-not-exist.json'
    require(not missing.exists(), ('missing fixture unexpectedly exists', str(missing)))
    results = {}
    for label, effect, expected in (
        ('native-control', '', 'native'),
        ('glsl-control', glsl, 'shader'),
        ('missing', missing, 'ordinary'),
        ('invalid', invalid, 'ordinary'),
        ('unsupported-event', FIXTURES / 'retained-close-glsl/effect.json', 'ordinary'),
        ('bundled-missing', 'bundled:first-open-witness-missing', 'ordinary'),
        ('fault-first', wasm, 'ordinary'),
        ('healthy-same-path', wasm, 'shader'),
    ):
        results[label] = open_case(session, background, label, effect, expected)
    results['disabled-explicit'] = open_case(session, background, 'disabled-explicit', glsl,
                                             'native', duration=0)
    if missing_implicit_bundle:
        results['implicit-missing'] = open_case(session, background, 'implicit-missing', '',
                                               'native', backend='package')
    # A fault must also leave an already-running instance of the exact same
    # package alive, not just permit a new instance after the fault.
    results['live-sibling'] = open_case(session, background, 'live-sibling',
                                        wasm, 'shader', keep=True)
    session.hc('hyprimate:profile', 'start')
    fault = session.open('fault-first')
    require(fault is not None and fault['at'][0] < 64,
            ('fault specimen did not map at trap position', fault))
    time.sleep(.5)
    session.close('fault-first')
    time.sleep(.3)
    report = json.loads(session.hc('hyprimate:profile', 'stop'))
    evidence.save(session.out / 'live-sibling-after-fault-profile.json', report)
    sibling_counts = counts(report)
    require(sibling_counts['shader'] > 0 and sibling_counts['builtin'] == 0,
            ('live sibling stopped after guest fault', sibling_counts))
    results['live-sibling-after-fault'] = sibling_counts
    session.close('live-sibling')
    return {'cases': results}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('output', type=Path)
    parser.add_argument('--plugin', required=True, type=Path)
    parser.add_argument('--render-node', type=Path)
    parser.add_argument('--runtime-root', type=Path, default=Path('/var/tmp'))
    parser.add_argument('--expect-missing-implicit-bundle', action='store_true')
    args = parser.parse_args()
    out = args.output.resolve()
    out.mkdir(parents=True, exist_ok=False)
    glsl, wasm, invalid = make_fixtures(out)
    result = evidence.session_run(out / 'session', args.plugin.resolve(strict=True),
                                  args.render_node, 'native',
                                  lambda session: verify(session, glsl, wasm, invalid,
                                                         args.expect_missing_implicit_bundle),
                                  runtime_root=args.runtime_root.resolve(strict=True))
    log = (out / 'session/private-hyprland.log').read_text(errors='replace')
    require('wasm trap' in log, 'selective Open fault did not produce a guest trap diagnostic')
    result['plugin_sha256'] = evidence.construction.digest(args.plugin)
    if args.expect_missing_implicit_bundle:
        require('package backend for open:  unavailable, using the native renderer:' in log,
                'automatic missing bundle had no legacy fallback diagnostic')
    evidence.save(out / 'observations.json', result)
    print('Explicit Open failure witness written to', out)


if __name__ == '__main__':
    main()

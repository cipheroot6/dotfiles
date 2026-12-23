#!/usr/bin/env python3
"""Compare visible Cube transitions in private Hyprland, not timing parity.

Both paths use identified asymmetric workspace captures. Rendered frame receipts
must identify the requested path; timing probes taken during screenshot capture
are diagnostic only. Exact-phase parity is covered by cube-package-tests.
"""
import argparse
import json
from pathlib import Path
import time

from PIL import ImageChops, ImageStat

import compute_evidence as evidence


def difference(left, right):
    return sum(ImageStat.Stat(ImageChops.difference(left, right)).mean) / 3


def configure(session, settings):
    session.hc('eval', 'hl.config({plugin={hyprimate={' + settings + '}}})')
    errors = session.hc('configerrors')
    if errors.strip():
        raise RuntimeError(('private configuration errors', errors))
    session.hc('dismissnotify', '-1')


def verify(session, manifest, mode, variant):
    def switch(number):
        session.hc('dispatch', f'hl.dsp.focus({{workspace="{number}"}})')

    configure(session, 'window={enabled=false,movement={enabled=false}},workspace={enabled=false}')
    session.hc('eval', 'hl.animation({leaf="windowsIn",enabled=false}); '
               'hl.animation({leaf="windowsMove",enabled=false})')
    switch(2)
    second = session.open('cube-destination')
    session.move(second, 670, 535)
    time.sleep(.65)
    destination = session.snap('destination-endpoint')
    switch(1)
    first = session.open('cube-source')
    session.move(first, 120, 125)
    time.sleep(.65)
    source = session.snap('source-endpoint')
    if difference(source, destination) < 10:
        raise RuntimeError('unusable endpoint controls: captures are too similar')

    zoom = .25 if variant == 'solid' else .45
    settings = ('workspace={enabled=true,style="cube",options={cube={duration=1900,variant='
                + json.dumps(variant) + ',' + variant + '={cube_tilt=-20,zoom=' + str(zoom) + '}}}')
    if mode == 'package':
        parameters = {'variant': 0 if variant == 'solid' else 1, 'tiltDegrees': -20.0, 'zoom': zoom}
        settings += (',effect=' + json.dumps(str(manifest)) + ',effect_duration=1900,effect_parameters='
                     + json.dumps(json.dumps(parameters)))
    configure(session, settings + '}')
    session.hc('hyprimate:profile', 'start')
    switch(2)
    time.sleep(.24)
    early = session.snap('outward-early')
    time.sleep(.27)
    middle = session.snap('outward-middle')
    switch(1)
    time.sleep(.24)
    returning = session.snap('returning')
    time.sleep(2)
    final = session.snap('returned-endpoint')
    report = json.loads(session.hc('hyprimate:profile', 'stop'))
    evidence.save(session.out / 'profile.json', report)
    key = 'cube' if mode == 'native' else 'shader'
    drawn = sum(row['drawn_frames'] for row in report['styles']
                if row['domain'] == 'workspace' and row['style'] == key)
    distances = [[difference(image, endpoint) for endpoint in (source, destination)]
                 for image in (early, middle, returning)]
    settled = difference(source, final)
    active = json.loads(session.hc('-j', 'activeworkspace'))['id']
    departure = session.lookup('cube-source')['at']
    displacement = max(abs(a - b) for a, b in zip(departure, (120, 125)))
    if (drawn < 8 or min(min(pair) for pair in distances) < 4 or active != 1
            or settled > 2 or displacement > 4):
        raise RuntimeError(('selected path did not visibly transition and return',
                            drawn, distances, settled, active, displacement))
    return {'drawn_frames': drawn, 'mode': mode, 'variant': variant,
            'transitional_distance': distances, 'settled_distance': settled,
            'logical_displacement': displacement}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('output', type=Path)
    parser.add_argument('--plugin', required=True, type=Path)
    parser.add_argument('--render-node', type=Path,
                        help='override the active compositor GPU DRM render node')
    parser.add_argument('--package', required=True, type=Path)
    args = parser.parse_args()
    plugin = args.plugin.resolve(strict=True)
    manifest = args.package.resolve(strict=True)
    node = evidence.resolve_render_node(args.render_node)
    if not manifest.is_file() or not node.is_char_device():
        parser.error('expected a package manifest and DRM render character device')
    for variant in ('solid', 'inside_out'):
        for mode in ('native', 'package'):
            out = args.output.resolve() / f'{variant}-{mode}'
            observations = evidence.session_run(out, plugin, node, 'native',
                lambda session: verify(session, manifest, mode, variant), compute=False)
            observations['plugin_sha256'] = evidence.construction.digest(plugin)
            if mode == 'package':
                observations['package_files'] = {
                    file.name: evidence.construction.digest(file)
                    for file in sorted(manifest.parent.iterdir()) if file.is_file()}
            evidence.save(out / 'observations.json', observations)
            print(f'{variant} {mode}: {observations["drawn_frames"]} frames, '
                  f'endpoint difference {observations["settled_distance"]:.3f}')


if __name__ == '__main__':
    main()

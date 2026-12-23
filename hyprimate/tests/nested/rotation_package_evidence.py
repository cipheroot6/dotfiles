#!/usr/bin/env python3
"""Compare all no-HUD Rotation gap styles in a disposable Hyprland session.

The raw GLES comparator checks phase-locked pixels. This driver checks actual
motion and reversal with asymmetric clients and translucent bottom/top layers.
"""
import argparse
import json
from pathlib import Path
import subprocess as sp
import sys
import time

import compute_evidence as evidence
from cube_package_evidence import configure, difference
import workspace_stack_evidence as stack

MODES = ('morph', 'background', 'wallpaper', 'still')
DURATION = 1400


def verify(session, manifest):
    def switch(number):
        session.hc('dispatch', f'hl.dsp.focus({{workspace="{number}"}})')
        evidence.until(lambda: json.loads(session.hc('-j', 'activeworkspace'))['id'] == number,
                       session.hypr)

    def wait_from(start, offset):
        time.sleep(max(0, start + offset - time.monotonic()))

    layer_log = session.out / 'fixture-layers.log'
    session.layers = session.start(layer_log, [sys.executable, stack.__file__, '--layers'],
                                   stdin=sp.PIPE)
    evidence.until(lambda: '"ready": true' in layer_log.read_text(), session.layers)
    stack.set_layers(session, wallpaper=(.07, .22, .36), bottom=(.96, .61, .12, .65),
                     top=(.24, .85, .62, .42))
    configure(session, 'window={enabled=false,movement={enabled=false}},workspace={enabled=false}')
    session.hc('eval', 'hl.animation({leaf="windowsIn",enabled=false}); '
                        'hl.animation({leaf="windowsMove",enabled=false})')
    switch(2)
    session.move(session.open('rotation-destination'), 690, 510)
    time.sleep(.9)
    destination = session.snap('settled-destination')
    switch(1)
    session.move(session.open('rotation-source'), 108, 117)
    time.sleep(.9)
    source = session.snap('settled-source')
    if difference(source, destination) < 10:
        raise RuntimeError('Rotation fixture needs asymmetric workspaces')

    observations = {}
    for index, mode in enumerate(MODES):
        base = ('workspace={enabled=true,style="rotation",options={rotation={duration=' +
                str(DURATION) + ',curve="linear",gap_fill_style=' + json.dumps(mode) +
                ',gap_fill_blur=14,gap_fill_color="0xff40235c",keep_overlays_static=false}}')
        for route in ('native', 'package'):
            settings = base
            if route == 'package':
                params = {'gap_fill_style': index, 'gap_fill_blur': 14,
                          'gap_fill_color': [64 / 255, 35 / 255, 92 / 255, 1]}
                settings += (',effect=' + json.dumps(str(manifest)) + ',effect_duration=' +
                             str(DURATION) + ',effect_parameters=' + json.dumps(json.dumps(params)))
            else:
                settings += ',effect=""'
            configure(session, settings + '}')
            name = f'{mode}-{route}'
            session.hc('hyprimate:profile', 'start')
            start = time.monotonic()
            switch(2)
            samples = []
            for label, phase in [('early', .23), ('middle', .58), ('late', .87)]:
                wait_from(start, phase)
                receipt = time.monotonic() - start
                frame = session.snap(f'{name}-{label}')
                samples.append({'label': label, 'request_at_s': receipt,
                                'endpoint_distance': [difference(frame, source),
                                                      difference(frame, destination)]})
            start = time.monotonic()
            switch(1)
            wait_from(start, .26)
            receipt = time.monotonic() - start
            returning = session.snap(f'{name}-reversal')
            samples.append({'label': 'reversal', 'request_at_s': receipt,
                            'endpoint_distance': [difference(returning, source),
                                                  difference(returning, destination)]})
            wait_from(start, 1.6)
            final = session.snap(f'{name}-returned')
            report = json.loads(session.hc('hyprimate:profile', 'stop'))
            evidence.save(session.out / f'{name}-profile.json', report)
            draws = {row['style']: row['drawn_frames'] for row in report['styles']
                     if row['domain'] == 'workspace'}
            style = 'shader' if route == 'package' else 'rotation'
            returned = difference(final, source)
            if (draws.get(style, 0) < 30 or returned > 2 or
                    min(min(sample['endpoint_distance']) for sample in samples) < 3):
                raise RuntimeError(('Rotation did not move and return', name, draws, returned, samples))
            observations[name] = {'drawn_frames': draws, 'samples': samples,
                                  'returned_difference': returned}
    return observations


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('output', type=Path)
    parser.add_argument('--plugin', required=True, type=Path)
    parser.add_argument('--render-node', type=Path,
                        help='override the active compositor GPU DRM render node')
    parser.add_argument('--package', required=True, type=Path)
    args = parser.parse_args()
    plugin = args.plugin.resolve(strict=True)
    package = args.package.resolve(strict=True)
    node = evidence.resolve_render_node(args.render_node)
    if not node.is_char_device():
        parser.error('expected a DRM render character device')
    output = args.output.resolve()
    observations = evidence.session_run(output, plugin, node, 'native',
                                        lambda session: verify(session, package), compute=False)
    observations['plugin_sha256'] = evidence.construction.digest(plugin)
    observations['materials_sha256'] = {
        file.name: evidence.construction.digest(file) for file in sorted(package.parent.iterdir())
        if file.is_file()}
    evidence.save(output / 'observations.json', observations)
    print(f'Rotation evidence written to {output}')


if __name__ == '__main__':
    main()

#!/usr/bin/env python3
"""Check explicit workspace package replacement in a disposable stock Hyprland session."""
import argparse
import json
from pathlib import Path
import time

from PIL import ImageStat

import compute_evidence as evidence
from cube_package_evidence import configure, difference


def verify(session):
    fixture = session.out / 'independent-workspace'
    fixture.mkdir()
    good = fixture / 'effect.json'
    good.write_text(json.dumps({
        'version': 2, 'events': ['workspace'],
        'workspace_capture': {'profile': 'composite'},
        'passes': [{'name': 'marker', 'phase': 'render', 'fragment': 'marker.frag',
                    'inputs': {'inputView': 'workspace.source.composite'},
                    'outputs': ['output'], 'clear': False}]}))
    (fixture / 'marker.frag').write_text(
        'layout(location = 0) out vec4 color;\n'
        'void main() { color = mix(vec4(1.0, 0.0, 1.0, 1.0), '
        'texelFetch(inputView, ivec2(0), 0), 0.02); }\n')
    bad = fixture / 'invalid.json'
    bad.write_text('{ invalid json')
    missing = fixture / 'missing.json'

    def switch(number):
        session.hc('dispatch', f'hl.dsp.focus({{workspace="{number}"}})')
        evidence.until(lambda: json.loads(session.hc('-j', 'activeworkspace'))['id'] == number,
                       session.hypr)

    configure(session, 'window={enabled=false,movement={enabled=false}},workspace={enabled=false}')
    session.hc('eval', 'hl.animation({leaf="windowsIn",enabled=false}); '
                       'hl.animation({leaf="windowsMove",enabled=false}); '
                       'hl.animation({leaf="workspacesIn",enabled=true,speed=14,bezier="default"}); '
                       'hl.animation({leaf="workspacesOut",enabled=true,speed=14,bezier="default"})')
    switch(2)
    session.move(session.open('admission-destination'), 690, 510)
    time.sleep(1.7)
    destination = session.snap('destination')
    switch(1)
    session.move(session.open('admission-source'), 108, 117)
    time.sleep(1.7)
    source = session.snap('source')
    if difference(source, destination) < 10:
        raise RuntimeError('workspace endpoints are not distinguishable')

    results = {}
    for label, manifest, valid in [('valid-first', good, True), ('invalid', bad, False),
                                   ('valid-after-invalid', good, True), ('missing', missing, False),
                                   ('valid-after-missing', good, True)]:
        settings = ('workspace={enabled=true,style="rotation",options={rotation={duration=1400,'
                    'curve="linear",keep_overlays_static=false}},effect=' +
                    json.dumps(str(manifest)) + ',effect_duration=1400}')
        configure(session, settings)
        session.hc('hyprimate:profile', 'start')
        switch(2)
        time.sleep(.4)
        image = session.snap(label + '-middle')
        time.sleep(1.3)
        profile = json.loads(session.hc('hyprimate:profile', 'stop'))
        evidence.save(session.out / (label + '-profile.json'), profile)
        draws = {row['style']: row['drawn_frames'] for row in profile['styles']
                 if row['domain'] == 'workspace'}
        mean = ImageStat.Stat(image.convert('RGB')).mean
        marker = mean[0] > 230 and mean[1] < 25 and mean[2] > 230
        distances = [difference(image, endpoint) for endpoint in (source, destination)]
        if valid:
            if not marker or draws.get('shader', 0) == 0:
                raise RuntimeError((label, 'independent shader did not present', mean, draws))
        elif marker or any(draws.values()) or min(distances) < 2:
            raise RuntimeError((label, 'expected ordinary Hyprland motion, not a Hyprimate effect',
                                mean, draws, distances))
        results[label] = {'mean_rgb': mean, 'draws': draws, 'endpoint_distances': distances}
        switch(1)
        time.sleep(1.7)
    return results


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('output', type=Path)
    parser.add_argument('--plugin', required=True, type=Path)
    parser.add_argument('--render-node', type=Path)
    args = parser.parse_args()
    plugin = args.plugin.resolve(strict=True)
    node = evidence.resolve_render_node(args.render_node)
    if not node.is_char_device():
        parser.error('expected a DRM render character device')
    output = args.output.resolve()
    result = evidence.session_run(output, plugin, node, 'native', verify, compute=False)
    evidence.save(output / 'observations.json', result)
    print(f'Workspace admission evidence written to {output}')


if __name__ == '__main__':
    main()

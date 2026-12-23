#!/usr/bin/env python3
"""Render native Lava and both package capture profiles in private Hyprland."""
import argparse
import json
from pathlib import Path
import re
import time

import compute_evidence as evidence
from cube_package_evidence import configure, difference


def shader_frames(report):
    return sum(row['drawn_frames'] for row in report['styles']
               if row['domain'] == 'workspace' and row['style'] == 'shader')


def verify(session, manifest, behavior, native):
    def switch(number):
        session.hc('dispatch', f'hl.dsp.focus({{workspace="{number}"}})')

    def profile():
        return json.loads(session.hc('hyprimate:profile', 'stop'))

    configure(session, 'window={enabled=false,movement={enabled=false}},workspace={enabled=false}')
    session.hc('eval', 'hl.animation({leaf="windowsIn",enabled=false}); '
                        'hl.animation({leaf="windowsMove",enabled=false}); '
                        'hl.animation({leaf="workspacesIn",enabled=true,speed=14,bezier="default"})')
    if not native:
        switch(3)
        session.move(session.open('lava-queued-destination'), 520, 150)
    switch(2)
    session.move(session.open('lava-destination'), 675, 525)
    time.sleep(1.55)
    destination = session.snap('destination-endpoint')
    switch(1)
    session.move(session.open('lava-source'), 125, 120)
    time.sleep(1.55)
    source = session.snap('source-endpoint')
    if difference(source, destination) < 10:
        raise RuntimeError('Lava control workspaces must be asymmetric')

    settings = ('workspace={enabled=true,style="lava",options={lava={variant="crust_plates",'
                'window_behavior=' + json.dumps(behavior) + '}}')
    if not native:
        # A Lava package must not need the Lava style's native preparation.
        settings = 'workspace={enabled=true,style="rotation",effect=' + json.dumps(str(manifest))
    configure(session, settings + '}')
    session.hc('hyprimate:profile', 'start')
    switch(2)
    time.sleep(.18)
    early = session.snap('outward-early')
    time.sleep(.28)
    middle = session.snap('outward-middle')
    switch(1)
    time.sleep(.18)
    returning = session.snap('returning')
    time.sleep(1.65)
    final = session.snap('returned-endpoint')
    report = profile()
    evidence.save(session.out / 'profile.json', report)
    key = 'lava' if native else 'shader'
    drawn = sum(row['drawn_frames'] for row in report['styles']
                if row['domain'] == 'workspace' and row['style'] == key)
    motion = [[difference(image, endpoint) for endpoint in (source, destination)]
              for image in (early, middle, returning)]
    active = json.loads(session.hc('-j', 'activeworkspace'))['id']
    if drawn < 8 or min(min(pair) for pair in motion) < 3 or difference(final, source) > 2 or active != 1:
        raise RuntimeError(('Lava route failed to transition and return', key, drawn, motion, active,
                            difference(final, source)))

    observations = {'drawn_frames': drawn, 'motion_difference': motion,
                    'returned_difference': difference(final, source)}
    if not native:
        session.hc('hyprimate:profile', 'start')
        switch(2)
        time.sleep(.19)
        switch(3)
        time.sleep(3.05)
        queued = profile()
        evidence.save(session.out / 'queued-profile.json', queued)
        if shader_frames(queued) < 100 or json.loads(session.hc('-j', 'activeworkspace'))['id'] != 3:
            raise RuntimeError(('queued third workspace did not display both legs', shader_frames(queued)))
        observations['queued_shader_frames'] = shader_frames(queued)
        switch(1)
        time.sleep(1.6)
        # The driver's private fixture already has a matching no_screen_share rule.
        session.open('protected')
        time.sleep(.30)
        session.hc('hyprimate:profile', 'start')
        switch(2)
        time.sleep(.45)
        session.snap('protection-native-fallback')
        time.sleep(1.15)
        blocked = profile()
        evidence.save(session.out / 'protected-profile.json', blocked)
        if shader_frames(blocked) != 0:
            raise RuntimeError('an authored workspace draw was presented with protected content')
        observations['protected_shader_frames'] = 0
    return observations


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('output', type=Path)
    parser.add_argument('--plugin', required=True, type=Path)
    parser.add_argument('--render-node', type=Path,
                        help='override the active compositor GPU DRM render node')
    parser.add_argument('--packages', required=True, type=Path)
    args = parser.parse_args()
    plugin = args.plugin.resolve(strict=True)
    node = evidence.resolve_render_node(args.render_node)
    if not node.is_char_device():
        parser.error('expected a DRM render character device')
    for basename, behavior in [('melt.json', 'melt_with_workspace'), ('burn-up.json', 'burn_up')]:
        manifest = (args.packages / basename).resolve(strict=True)
        for native, route in ((True, 'native'), (False, 'package')):
            out = args.output.resolve() / f'{behavior}-{route}'
            result = evidence.session_run(out, plugin, node, 'native',
                lambda session: verify(session, manifest, behavior, native), compute=False)
            if not native:
                # Read the finalized log. Its on-disk contents can lag IPC.
                log = (out / 'private-hyprland.log').read_bytes()
                legs = [(int(start), int(end)) for start, end in re.findall(
                    rb'workspace presented .*?source=(\d+) destination=(\d+) style=shader', log)]
                if len(legs) != 4 or legs[0] != legs[1] or legs[1][1] != legs[2][0] or (
                        legs[3] != (legs[2][1], legs[1][0]) or len(set(legs[1] + legs[2])) != 3):
                    raise RuntimeError(('queued third workspace did not reuse the arriving capture', legs))
                result['authorized_queued_legs'] = legs[1:3]
            result['plugin_sha256'] = evidence.construction.digest(plugin)
            result['materials_sha256'] = {
                file.name: evidence.construction.digest(file)
                for file in sorted(manifest.parent.iterdir()) if file.is_file()}
            evidence.save(out / 'observations.json', result)
            print(f'{behavior} {route}: {result["drawn_frames"]} displayed transition frames', flush=True)


if __name__ == '__main__':
    main()

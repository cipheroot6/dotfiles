#!/usr/bin/env python3
"""Exercise native and package Cloth Move on a private output with a held pointer."""
import argparse
import json
from pathlib import Path
import socket
import time

from PIL import ImageChops

import compute_evidence as evidence
from construction_motion_evidence import HeldPointer, peer
from cube_package_evidence import configure, difference
from swarm_open_evidence import SIZE, ORIGIN, changed_pixels_outside, stable_wallpaper

IDENT = 'cloth-move-reference'
EXTENT = (1280, 960)
# Cloth starts its flattening transition after half a second without motion.
HOLD_SECONDS = .20
TARGETS = ((420, 146), (62, 244))
CLOTH_OPTIONS = {'strength': .65, 'flutter': .5, 'shading': .7, 'variation': .5,
                 'shine': 0., 'springiness': 0., 'gravity': 1.}


def require(condition, message):
    if not condition:
        raise RuntimeError(message)


def configure_move(session, manifest=None, enabled=True):
    effect = json.dumps(str(manifest)) if manifest else '""'
    parameters = json.dumps(json.dumps(CLOTH_OPTIONS)) if manifest else '""'
    configure(session, 'workspace={enabled=false},window={enabled=true,style="cloth",'
              'movement={enabled=' + str(enabled).lower() + ',options={cloth={strength=0.65,flutter=0.5,'
              'shading=0.7,variation=0.5,shine=0,springiness=0,gravity=1}}},'
              'open={enabled=false,effect=""},close={enabled=false,effect=""},resize={effect=""},'
              'move={effect=' + effect + ',effect_duration=12000,effect_parameters=' + parameters + '}}')
    session.hc('eval', 'hl.animation({leaf="windowsMove",enabled=false})')


def geometry(session):
    item = session.lookup(IDENT)
    return tuple(item['at']) + tuple(item['size']) if item else None


def active_sample(session, name, background):
    image = session.snap(name)
    current = geometry(session)
    require(current and current[2:] == SIZE, ('Cloth drag changed the capture size', current))
    x, y, w, h = current
    return dict(geometry=current, outside=changed_pixels_outside(
        image, background, (x, y, x + w, y + h)))


def drag(session, manifest, background, mode):
    configure_move(session, manifest)
    time.sleep(.2)
    trace, samples = [], []
    path = session.runtime / session.env['WAYLAND_DISPLAY']
    with socket.socket(socket.AF_UNIX) as sock:
        socket_peer = peer(sock, path, session.hypr_pid)
        pointer = HeldPointer(sock, EXTENT, trace)
        pointer.connect()
        session.hc('hyprimate:profile', 'start')
        try:
            start = ORIGIN[0] + SIZE[0] // 2, ORIGIN[1] + SIZE[1] // 2
            pointer.move(start)
            time.sleep(.05)
            pointer.button(True)
            pointer.segment((start[0] + TARGETS[0][0], start[1] + TARGETS[0][1]), .25)
            samples.append(active_sample(session, mode + '-outward', background))
            time.sleep(HOLD_SECONDS)
            samples.append(active_sample(session, mode + '-held', background))
            pointer.segment((start[0] + TARGETS[1][0], start[1] + TARGETS[1][1]), .25)
            samples.append(active_sample(session, mode + '-reverse', background))
            pointer.button(False)
            samples.append(active_sample(session, mode + '-release', background))
        finally:
            pointer.close()
        time.sleep(2.2)
        settled = session.snap(mode + '-settled')
        time.sleep(.15)
        repeated = session.snap(mode + '-settled-repeat')
        report = json.loads(session.hc('hyprimate:profile', 'stop'))
    rows = [row for row in report.get('styles', []) if row.get('domain') == 'window'
            and row.get('drawn_frames', 0) > 0]
    selected = 'shader' if manifest else 'cloth'
    require(rows and all(row['style'] == selected for row in rows), (mode, 'wrong owner route', rows))
    require(ImageChops.difference(settled, repeated).getbbox() is None,
            (mode, 'settled Cloth image kept changing'))
    expected_outward = (ORIGIN[0] + TARGETS[0][0], ORIGIN[1] + TARGETS[0][1], *SIZE)
    expected_end = (ORIGIN[0] + TARGETS[-1][0], ORIGIN[1] + TARGETS[-1][1], *SIZE)
    require(samples[1]['geometry'] == expected_outward and geometry(session) == expected_end,
            (mode, 'pointer did not produce expected geometry', samples, geometry(session)))
    outside = [sample['outside'] for sample in samples]
    require(outside[1] > 0 and outside[2] > 0,
            (mode, 'held or reversed Cloth did not deform outside the capture', outside))
    evidence.save(session.out / (mode + '-profile.json'), report)
    evidence.save(session.out / (mode + '-pointer.json'), trace)
    return dict(socket_peer=socket_peer, outside_raster_pixels=outside,
                drawn_frames=sum(row['drawn_frames'] for row in rows)), settled


def verify(session, manifest):
    monitor = session.monitor()
    require((monitor['width'], monitor['height'], monitor['scale'], monitor['transform']) == (*EXTENT, 1, 0), monitor)
    configure_move(session, enabled=False)
    session.hc('eval', 'hl.unbind("mouse:272"); hl.bind("mouse:272",hl.dsp.window.drag(),{mouse=true})')
    background = stable_wallpaper(session)
    item = session.open(IDENT, image=True)
    require(geometry(session) == (*ORIGIN, *SIZE), ('initial Cloth geometry', geometry(session)))
    time.sleep(1.0)
    flat = session.snap('flat-origin')
    require(difference(flat, background) > 1, 'mapped Cloth client is not visible')
    results = {}
    routes = [('native', None)] + ([('package', manifest)] if manifest else [])
    for mode, selected in routes:
        results[mode], settled = drag(session, selected, background, mode)
        configure_move(session, enabled=False)
        time.sleep(.2)
        reference = session.snap(mode + '-flat-reference')
        require(ImageChops.difference(reference, settled).getbbox() is None,
                (mode, 'settled image is not the exact flat client'))
        session.move(item, *ORIGIN)
        evidence.until(lambda: geometry(session) == (*ORIGIN, *SIZE), session.hypr)
    fallback = [line for line in session.instance_log.read_text(errors='replace').splitlines()
                if '[hyprimate] shader move using native fallback:' in line]
    require(not fallback, ('package used native fallback', fallback))
    results['scope'] = 'private held translation, reverse, release and exact flat handoff; visual timing not phase-qualified'
    results['hyprland_version'] = json.loads(session.hc('-j', 'version'))
    return results


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('output', type=Path)
    parser.add_argument('--plugin', type=Path, required=True)
    parser.add_argument('--render-node', type=Path,
                        help='override the active compositor GPU DRM render node')
    route = parser.add_mutually_exclusive_group(required=True)
    route.add_argument('--native-only', action='store_true')
    route.add_argument('--manifest', type=Path)
    args = parser.parse_args()
    output = args.output.resolve()
    plugin = args.plugin.resolve(strict=True)
    render_node = args.render_node
    manifest = args.manifest.resolve(strict=True) if args.manifest else None
    # The shared session resolves omitted nodes from the active compositor.
    result = evidence.session_run(output, plugin, render_node, 'auto',
                                  lambda session: verify(session, manifest), compute=False)
    evidence.save(output / 'observations.json', result)
    print(f'Cloth Move evidence written to {output}')


if __name__ == '__main__':
    main()

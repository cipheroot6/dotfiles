#!/usr/bin/env python3
"""Private held top-left Cloth Resize witness; fails closed without outer receipts."""
import argparse
import json
import os
from pathlib import Path
import re
import socket
import time

from PIL import ImageChops
import compute_evidence as evidence
from construction_motion_evidence import HeldPointer, peer
from cube_package_evidence import configure
from swarm_open_evidence import SIZE, ORIGIN, changed_pixels_outside, stable_wallpaper

IDENT = 'cloth-resize-reference'
EXTENT = (1280, 960)
RASTER = re.compile(r'cloth resize raster tick=(\d+) serial=(\d+) receipt=([\d.]+)x([\d.]+) source=([-\d.]+),([-\d.]+),([\d.]+),([\d.]+)')
OUTER = re.compile(r'cloth resize outer handle=(\d+):(\d+) source=([-\d.]+),([-\d.]+),([\d.]+),([\d.]+)')


def require(condition, message):
    if not condition:
        raise RuntimeError(message)


def geometry(session):
    client = session.lookup(IDENT)
    return tuple(client['at'] + client['size']) if client else None


def configure_resize(session, manifest, enabled=True):
    effect = json.dumps(str(manifest)) if enabled else '""'
    configure(session, 'workspace={enabled=false},window={enabled=true,style="cloth",'
              'movement={enabled=' + str(enabled).lower() + '},'
              'open={enabled=false,effect=""},close={enabled=false,effect=""},move={effect=""},'
              'resize={effect=' + effect + ',effect_duration=12000}}')
    session.hc('eval', 'hl.animation({leaf=\"windowsMove\",enabled=false})')


def run(session, manifest):
    monitor = session.monitor()
    require((monitor['width'], monitor['height'], monitor['scale'], monitor['transform']) == (*EXTENT, 1, 0), monitor)
    configure_resize(session, manifest, False)
    session.hc('eval', 'hl.unbind("mouse:272"); hl.bind("mouse:272",hl.dsp.window.resize(),{mouse=true})')
    background = stable_wallpaper(session)
    session.send('open', IDENT, width=SIZE[0], height=SIZE[1], image=True, new_column=SIZE[0])
    evidence.until(lambda: session.lookup(IDENT), session.scene)
    require(geometry(session) == (*ORIGIN, *SIZE), ('initial geometry', geometry(session)))
    configure_resize(session, manifest)
    start_log = len(session.instance_log.read_text(errors='replace').splitlines())
    trace, samples = [], []
    with socket.socket(socket.AF_UNIX) as sock:
        socket_peer = peer(sock, session.runtime / session.env['WAYLAND_DISPLAY'], session.hypr_pid)
        pointer = HeldPointer(sock, EXTENT, trace)
        pointer.connect()
        try:
            start = ORIGIN[0] + 12, ORIGIN[1] + 12
            pointer.move(start); time.sleep(.08); pointer.button(True)
            for name, target in [('outward', (start[0] - 100, start[1] - 65)),
                                 ('reverse', (start[0] - 35, start[1] - 20))]:
                pointer.segment(target, .45)
                image = session.snap(name)
                box = geometry(session)
                require(box is not None, 'client disappeared during resize')
                samples.append(dict(geometry=box, outside=changed_pixels_outside(
                    image, background, (box[0], box[1], box[0] + box[2], box[1] + box[3]))))
                green = sum(1 for r, g, b, *_ in image.convert('RGBA').getdata()
                            if g > 220 and r < 40 and b < 40)
                samples[-1]['fresh_green_pixels'] = green
                samples[-1]['log_lines'] = len(session.instance_log.read_text(errors='replace').splitlines())
            pointer.button(False)
        finally:
            pointer.close()
    time.sleep(2.2)
    settled = session.snap('settled')
    final_geometry = geometry(session)
    configure_resize(session, manifest, False)
    time.sleep(.3)
    flat = session.snap('flat-reference')
    require(ImageChops.difference(settled, flat).getbbox() is None, 'settled client differs from native reference')
    require(samples[0]['geometry'][2:] != SIZE and samples[0]['geometry'] != samples[1]['geometry'],
            ('resize did not change and reverse', samples))
    require(samples[0]['fresh_green_pixels'] > 0, 'newly rendered green source pixels were not visible')
    require((samples[0]['geometry'][0] + samples[0]['geometry'][2],
             samples[0]['geometry'][1] + samples[0]['geometry'][3]) ==
            (ORIGIN[0] + SIZE[0], ORIGIN[1] + SIZE[1]), 'top-left drag moved the opposite corner')
    require(any(sample['outside'] > 0 for sample in samples), ('no deformation outside capture', samples))
    lines = session.instance_log.read_text(errors='replace').splitlines()[start_log:]
    rasters, paired = [], []
    for line_number, line in enumerate(lines, start=start_log):
        if match := RASTER.search(line):
            rasters.append(dict(tick=int(match[1]), serial=int(match[2]),
                receipt=(float(match[3]), float(match[4])), source=tuple(float(match[i]) for i in range(5, 9))))
        elif (match := OUTER.search(line)) and rasters:
            source = tuple(float(match[i]) for i in range(3, 7))
            if rasters[-1]['source'] == source:
                paired.append(dict(**rasters[-1], handle=(int(match[1]), int(match[2])), line=line_number))
    mismatch = [row for row in paired if any(abs(a - b) > 1 for a, b in zip(row['receipt'], row['source'][2:]))]
    evidence.save(session.out / 'resize-pointer.json', trace)
    evidence.save(session.out / 'resize-receipts.json', paired)
    require(mismatch, 'no changed-extent serial reached the outer transformer return')
    require(any(samples[0]['log_lines'] <= row['line'] < samples[1]['log_lines'] for row in paired),
            'read-only screenshot interrupted the live owner')
    # A fresh lower-right grab changes only size, so it must not acquire.
    configure_resize(session, manifest)
    before = len(session.instance_log.read_text(errors='replace').splitlines())
    before_offers = len((session.out / 'hyprland.log').read_text(errors='replace').splitlines())
    size_before = geometry(session)
    with socket.socket(socket.AF_UNIX) as sock:
        peer(sock, session.runtime / session.env['WAYLAND_DISPLAY'], session.hypr_pid)
        pointer = HeldPointer(sock, EXTENT, trace); pointer.connect()
        try:
            box = geometry(session)
            start = box[0] + box[2] - 12, box[1] + box[3] - 12
            pointer.move(start); time.sleep(.08); pointer.button(True)
            pointer.segment((start[0] + 50, start[1] + 30), .4)
            pointer.button(False)
        finally:
            pointer.close()
    time.sleep(.25)
    size_only_lines = session.instance_log.read_text(errors='replace').splitlines()[before:]
    require(not any(RASTER.search(line) for line in size_only_lines), 'size-only grab acquired a worker')
    offer_lines = (session.out / 'hyprland.log').read_text(errors='replace').splitlines()[before_offers:]
    require(not any('cloth resize offer BEGIN' in line for line in offer_lines),
            'size-only grab offered a worker BEGIN')
    size_after = geometry(session)
    require(size_after[:2] == size_before[:2] and size_after[2:] != size_before[2:],
            ('size-only grab did not resize as intended', size_before, size_after))

    # Reacquire by translating the top-left edge, then deny its public source.
    before_active = len(session.instance_log.read_text(errors='replace').splitlines())
    with socket.socket(socket.AF_UNIX) as sock:
        peer(sock, session.runtime / session.env['WAYLAND_DISPLAY'], session.hypr_pid)
        pointer = HeldPointer(sock, EXTENT, trace); pointer.connect()
        try:
            box = geometry(session)
            start = box[0] + 12, box[1] + 12
            pointer.move(start); time.sleep(.08); pointer.button(True)
            pointer.segment((start[0] - 35, start[1] - 25), .35)
            active_lines = session.instance_log.read_text(errors='replace').splitlines()[before_active:]
            require(any(RASTER.search(line) for line in active_lines),
                    'source-denial attempt did not acquire a live worker')
            session.hc('eval', 'hl.window_rule({name=\"cloth-resize-deny\",'
                       'match={title=\"^PaperEvidence-cloth-resize-reference$\"},no_screen_share=true})')
            client = session.lookup(IDENT)
            evidence.until(lambda: session.hc('getprop', 'address:' + client['address'], 'no_screen_share') == 'true',
                           session.hypr)
            # Drain compositor log entries issued before the observed rule.
            time.sleep(.1)
            before_denial = len(session.instance_log.read_text(errors='replace').splitlines())
            pointer.segment((start[0] - 55, start[1] - 40), .25)
            pointer.button(False)
        finally:
            pointer.close()
    time.sleep(.35)
    denied = session.snap('source-denied')
    denied_lines = session.instance_log.read_text(errors='replace').splitlines()[before_denial:]
    require(not any(RASTER.search(line) for line in denied_lines), 'denied source continued to draw')
    box = geometry(session)
    require(changed_pixels_outside(denied, background,
            (box[0], box[1], box[0] + box[2], box[1] + box[3])) == 0,
            'denied source left a stale footprint')
    return dict(socket_peer=socket_peer, samples=samples, final_geometry=final_geometry,
                mismatched_outer_receipts=mismatch, size_only_geometry=size_after,
                hyprland_version=json.loads(session.hc('-j', 'version')))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('output', type=Path)
    parser.add_argument('--plugin', type=Path, required=True)
    parser.add_argument('--manifest', type=Path, required=True)
    parser.add_argument('--render-node', type=Path,
                        help='override the active compositor GPU DRM render node')
    args = parser.parse_args()
    node = evidence.resolve_render_node(args.render_node)
    require(node.is_char_device(), 'render node must be a DRM character device')
    os.environ['HYPRIMATE_CLOTH_RESIZE_TRACE'] = '1'
    result = evidence.session_run(args.output.resolve(), args.plugin.resolve(strict=True), node, 'auto',
                                  lambda session: run(session, args.manifest.resolve(strict=True)), compute=False)
    evidence.save(args.output.resolve() / 'observations.json', result)
    print('Cloth Resize evidence written to', args.output.resolve())


if __name__ == '__main__':
    main()

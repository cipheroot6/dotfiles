#!/usr/bin/env python3
"""Exercise public Swarm package movement and exact flat handoff privately.

Screenshots and profile counters establish ownership; no native-style parity
or presentation/scanout timing is inferred.
"""
import argparse
import json
from pathlib import Path
import socket
import time

from PIL import ImageChops

import compute_evidence as evidence
from construction_motion_evidence import HeldPointer, peer
from cube_package_evidence import configure, difference
from swarm_open_evidence import (SIZE, ORIGIN, SWARM_OPTIONS, changed_pixels_outside,
                                 fixture_geometry, package_artifacts,
                                 require_package_selection, stable_wallpaper)

IDENT = 'swarm-move-reference'
EXTENT = (1280, 960)
HOLD_SECONDS = .55
TARGETS = ((420, 146), (62, 244))


def require(condition, message):
    if not condition:
        raise RuntimeError(message)


def configure_move(session, manifest=None, enabled=True):
    params = json.dumps(json.dumps(SWARM_OPTIONS))
    if manifest is None:
        native = dict(SWARM_OPTIONS)
        native['agility'] = native.pop('responsiveness')
        native_options = ','.join(f'{name}={json.dumps(value)}'
                                  for name, value in native.items())
        settings = ('workspace={enabled=false},window={enabled=true,style="swarm",'
                    'movement={enabled=' + str(enabled).lower() + '},'
                    'open={enabled=false,effect="",effect_duration=0,effect_parameters="{}"},'
                    'close={enabled=false,effect="",effect_duration=0,effect_parameters="{}"},'
                    'resize={effect="",effect_duration=0,effect_parameters="{}"},'
                    'move={effect="",effect_duration=0,effect_parameters="{}"},'
                    'options={swarm={sprite="spider",' + native_options + '}}}')
        configure(session, settings)
    else:
        choose = json.dumps(str(manifest))
        # Explicit manifest paths remain the opt-in Generic ShaderModule control.
        configure(session, 'workspace={enabled=false},window={enabled=true,style="swarm",'
                  'movement={enabled=' + str(enabled).lower() + '},'
                  'open={enabled=false,effect=""},close={enabled=false,effect=""},resize={effect=""},'
                  'move={effect=' + choose + ',effect_duration=12000,effect_parameters=' + params + '}}')
    session.hc('eval', 'hl.animation({leaf="windowsMove",enabled=false})')


def output_geometry(session):
    item = session.lookup(IDENT)
    return tuple(item['at']) + tuple(item['size']) if item else None


def active_sample(session, name, background, home, size, scale):
    image = session.snap(name)
    geometry = output_geometry(session)
    require(geometry and geometry[2:] == size, ('Swarm drag changed source size', geometry))
    x, y, width, height = geometry
    box = tuple(round(value * scale) for value in (x, y, x + width, y + height))
    outside = changed_pixels_outside(image, background, box)
    return dict(image=name + '.png', geometry=geometry, outside_raster_pixels=outside)

def drag(session, manifest, background, home, size, scale, extent):
    configure_move(session, None)
    selection = require_package_selection(
        session, manifest, 'move', SWARM_OPTIONS, None, builtin=True)
    time.sleep(.15)
    trace = []
    samples = []
    path = session.runtime / session.env['WAYLAND_DISPLAY']
    with socket.socket(socket.AF_UNIX) as sock:
        socket_peer = peer(sock, path, session.hypr.pid)
        pointer = HeldPointer(sock, extent, trace)
        pointer.connect()
        session.hc('hyprimate:profile', 'start')
        try:
            start = home[0] + size[0] // 2, home[1] + size[1] // 2
            pointer.move(start)
            time.sleep(.05)
            pointer.button(True)
            pointer.segment((start[0] + TARGETS[0][0], start[1] + TARGETS[0][1]), .25)
            samples.append(active_sample(session, 'package-outward', background, home, size, scale))
            time.sleep(HOLD_SECONDS)
            samples.append(active_sample(session, 'package-held', background, home, size, scale))
            delta = TARGETS[-1]
            pointer.segment((start[0] + delta[0], start[1] + delta[1]), .25)
            samples.append(active_sample(session, 'package-reverse', background, home, size, scale))
            pointer.button(False)
            samples.append(active_sample(session, 'package-release', background, home, size, scale))
        finally:
            pointer.close()
        time.sleep(2.0)
        first_flat = session.snap('package-settled')
        time.sleep(.15)
        repeat_flat = session.snap('package-settled-repeat')
        report = json.loads(session.hc('hyprimate:profile', 'stop'))
    actual_end = output_geometry(session)
    expected_end = (home[0] + TARGETS[-1][0], home[1] + TARGETS[-1][1], *size)
    require(actual_end == expected_end, ('real pointer did not produce expected geometry', actual_end, expected_end))
    require(ImageChops.difference(first_flat, repeat_flat).getbbox() is None,
            'Swarm package did not stop changing the output after release')
    require(samples[0]['geometry'][:2] == (home[0] + TARGETS[0][0], home[1] + TARGETS[0][1])
            and samples[1]['geometry'] == samples[0]['geometry'],
            ('held trace moved the native body during stationary hold', samples))
    require(samples[1]['outside_raster_pixels'] > 0 and samples[2]['outside_raster_pixels'] > 0,
            ('held or reversed package Move did not visibly break outside the window', samples))
    rows = [row for row in report.get('styles', []) if row.get('domain') == 'window'
            and row.get('drawn_frames', 0) > 0]
    require(rows and all(row['style'] == 'swarm' for row in rows),
            ('public builtin Swarm Move route was substituted', rows))
    evidence.save(session.out / 'package-profile.json', report)
    evidence.save(session.out / 'package-pointer.json', trace)
    return dict(package_selection=selection, samples=samples, socket_peer=socket_peer,
                final_geometry=actual_end, drawn_frames=sum(row['drawn_frames'] for row in rows),
                route_rows=rows), first_flat

def verify(session, manifest, scale=1, output_size=None):
    output_size = output_size or ((1284, 960) if scale in (.75, 1.5) else (1280, 960))
    monitor, home = fixture_geometry(session, scale, SIZE, (IDENT,), output_size)
    extent = (round(output_size[0] / scale), round(output_size[1] / scale))
    configure_move(session, enabled=False)
    session.hc('eval', 'hl.unbind("mouse:272"); hl.bind("mouse:272",hl.dsp.window.drag(),{mouse=true})')
    background = stable_wallpaper(session)
    item = session.open(IDENT, image=True)
    require(output_geometry(session) == (*home, *SIZE),
            ('incorrect opening geometry', output_geometry(session), home))
    time.sleep(.6)
    flat = session.snap('flat-origin')
    require(difference(flat, background) > 1, 'missing printed Swarm client')
    log_offset = session.instance_log.stat().st_size
    result, settled = drag(session, manifest, background, home, SIZE, scale, extent)
    configure_move(session, enabled=False)
    time.sleep(.2)
    reference = session.snap('package-flat-reference')
    require(ImageChops.difference(reference, settled).getbbox() is None,
            'settled package output differs from the same flat client')
    session.move(item, *home)
    evidence.until(lambda: output_geometry(session) == (*home, *SIZE), session.hypr)
    with session.instance_log.open(errors='replace') as stream:
        stream.seek(log_offset)
        fallback_lines = [line.rstrip() for line in stream if 'using native fallback' in line]
    require(not fallback_lines, ('Swarm package fell back', fallback_lines))
    result.update(fallback_lines=fallback_lines, monitor=monitor, scale=scale, pointer_extent=extent,
                  hyprland_version=json.loads(session.hc('-j', 'version')),
                  scope='public built-in Swarm Move, held/reversed translation and exact flat handoff; manifest is audited, not selected as the event effect; capture timing is not presentation timing')
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('output', type=Path)
    parser.add_argument('--plugin', type=Path, required=True)
    parser.add_argument('--render-node', type=Path,
                        help='override the active compositor GPU DRM render node')
    parser.add_argument('--manifest', type=Path, required=True, help='ordinary Swarm effect.json')
    parser.add_argument('--scale', type=float, choices=(.75, 1, 1.25, 1.5), default=1)
    parser.add_argument('--output-size', type=int, nargs=2, metavar=('W', 'H'))
    parser.add_argument('--es30', action='store_true')
    args = parser.parse_args()
    output = args.output.resolve()
    plugin = args.plugin.resolve(strict=True)
    manifest = args.manifest.resolve(strict=True)
    render_node = evidence.resolve_render_node(args.render_node)
    require(render_node.is_char_device(), 'render-node must be an actual DRM character device')
    package = package_artifacts(manifest)
    result = evidence.session_run(output, plugin, render_node, 'native',
                                  lambda session: verify(session, manifest, args.scale,
                                                         tuple(args.output_size) if args.output_size else None),
                                  compute=False, es30=args.es30)
    result['plugin_sha256'] = evidence.construction.digest(plugin)
    result['package'] = package
    evidence.save(output / 'observations.json', result)
    print(f'Swarm Move evidence written to {output}')


if __name__ == '__main__':
    main()

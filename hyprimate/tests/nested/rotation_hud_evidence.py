#!/usr/bin/env python3
"""Compare native Rotation HUD and live-layer package in a private session.

The captures are request-timed, not phase-locked. Full-frame differences are
diagnostic; HUD assertions use known-background and compositor-order witnesses.
"""
from collections import Counter
import argparse
import json
from pathlib import Path
import subprocess as sp
import sys
import time

import compute_evidence as evidence
from cube_package_evidence import configure, difference
import workspace_live_layers_evidence as live
import workspace_stack_evidence as stack

ROOT = Path(__file__).resolve().parents[2]
PACKAGE = ROOT / 'examples/shaders/rotation/effect-live-layers.json'
MODES = ('morph', 'background', 'wallpaper', 'still')
DURATION = 5000

PANELS = {'bottom': (live.BOTTOM, live.OLD_BOTTOM), 'top': (live.TOP, live.OLD_TOP)}


def near(pixel, expected, tolerance=6):
    return max(abs(a - b) for a, b in zip(pixel, expected)) <= tolerance


def composite(background, rgba):
    return tuple(255 * rgba[channel] * rgba[3] + background[channel] * (1 - rgba[3])
                 for channel in range(3))


def paper_color(image, box):
    # The light client has a large, solid paper interior. Select its dominant
    # light color from a settled control outside the layer footprints.
    colors = Counter(image.crop(box).getdata())
    candidates = [(count, rgb) for rgb, count in colors.items()
                  if rgb[0] > 160 and rgb[1] > 150 and rgb[2] > 120 and
                  max(rgb) - min(rgb) < 100]
    if not candidates or max(candidates)[0] < 500:
        raise RuntimeError(('no usable settled client paper control', box))
    return max(candidates)[1]


def panel_witness(image, box, rgba, wallpaper, paper):
    pixels = image.load()
    x0, y0, x1, y1 = box
    wall_color = composite(wallpaper, rgba)
    paper_color_out = composite(paper, rgba)
    inside = invalid = on_wall = on_paper = 0
    wall_point = paper_point = None
    for y in range(y0 + 4, y1 - 4, 2):
        for x in range(x0 + 4, x1 - 4, 2):
            pixel = pixels[x, y]
            inside += 1
            # Every opaque backdrop must lie within the alpha-composite gamut.
            # This catches missing layers even where the rotating scene differs.
            if any(pixel[c] < 255 * rgba[c] * rgba[3] - 6 or
                   pixel[c] > 255 * (rgba[c] * rgba[3] + 1 - rgba[3]) + 6
                   for c in range(3)):
                invalid += 1
            if near(pixel, wall_color):
                on_wall += 1
                if wall_point is None:
                    wall_point = (x, y)
            if near(pixel, paper_color_out):
                on_paper += 1
                if paper_point is None:
                    paper_point = (x, y)
    edges = {}
    edge_points = {}
    # Outside/inside pairs on known wallpaper establish the footprint edges
    # without comparing two screenshots at mismatched animation phases.
    for edge, pairs in {
            'left': [((x0 - 3, y), (x0 + 2, y)) for y in range(y0 + 6, y1 - 6, 2)],
            'right': [((x1 + 2, y), (x1 - 3, y)) for y in range(y0 + 6, y1 - 6, 2)] if x1 < image.width - 2 else [],
            'top': [((x, y0 - 3), (x, y0 + 2)) for x in range(x0 + 6, x1 - 6, 2)],
            'bottom': [((x, y1 + 2), (x, y1 - 3)) for x in range(x0 + 6, x1 - 6, 2)] if y1 < image.height - 2 else [],
    }.items():
        if pairs:
            matches = [(outside, inside_pt) for outside, inside_pt in pairs
                       if near(pixels[outside], wallpaper) and near(pixels[inside_pt], wall_color)]
            edges[edge] = len(matches)
            edge_points[edge] = matches[0] if matches else None
    if invalid > inside * .02:
        raise RuntimeError(('HUD footprint violates translucent composite gamut', box, invalid, inside))
    return {'samples': inside, 'invalid': invalid, 'wallpaper_composite': on_wall,
            'wallpaper_point': wall_point, 'paper_composite': on_paper,
            'paper_point': paper_point, 'wallpaper_edges': edges, 'edge_points': edge_points}


def verify(session, manifest):
    def switch(number):
        session.hc('dispatch', f'hl.dsp.focus({{workspace="{number}"}})')
        evidence.until(lambda: json.loads(session.hc('-j', 'activeworkspace'))['id'] == number,
                       session.hypr)

    def wait_from(start, offset):
        time.sleep(max(0, start + offset - time.monotonic()))

    monitor = session.monitor()
    if (monitor['width'], monitor['height']) != (1280, 960):
        raise RuntimeError(('fixture requires 1280x960', monitor))
    log = session.out / 'fixture-layers.log'
    session.layers = session.start(log, [sys.executable, live.__file__, '--layers'], stdin=sp.PIPE)
    evidence.until(lambda: log.exists() and '"ready": true' in log.read_text(), session.layers)
    stack.set_layers(session, bottom=live.OLD_BOTTOM, top=live.OLD_TOP)
    configure(session, 'window={enabled=false,movement={enabled=false}},workspace={enabled=false}')
    session.hc('eval', 'hl.animation({leaf="windowsIn",enabled=false}); '
                       'hl.animation({leaf="windowsMove",enabled=false})')
    switch(2)
    session.move(session.open('rotation-hud-destination'), 830, 650)
    time.sleep(.9)
    destination = session.snap('settled-destination')
    switch(1)
    # Keep the source's right edge at the output edge, with a wider sheet so
    # early outward rotation carries a substantial paper area under Bottom.
    session.send('open', 'rotation-hud-source', width=640, height=400, construction='light')
    source_window = evidence.until(lambda: session.lookup('rotation-hud-source'), session.scene)
    session.move(source_window, 640, 420)
    time.sleep(.9)
    geometry = session.lookup('rotation-hud-source')
    if (geometry['size'][0] < 620 or geometry['size'][1] < 380 or
            max(abs(a - b) for a, b in zip(geometry['at'], (640, 420))) > 4):
        raise RuntimeError(('source sheet geometry cannot witness Bottom overlap', geometry))
    source = session.snap('settled-source')
    if difference(source, destination) < 5:
        raise RuntimeError('HUD fixture needs asymmetric workspaces')
    wallpaper = tuple(round(v) for v in live.patch(source, 600, 300))
    if not near(wallpaper, live.patch(destination, 600, 300)):
        raise RuntimeError('wallpaper controls differ between settled workspaces')
    paper = {'bottom': paper_color(source, (800, 580, 1200, 700)),
             'top': paper_color(destination, (850, 690, 1250, 830))}
    controls = {'wallpaper_rgb': wallpaper, 'paper_rgb': paper,
                'source_at': geometry['at'], 'source_size': geometry['size']}
    evidence.save(session.out / 'hud-controls.json', controls)

    observations = {}
    for index, mode in enumerate(MODES):
        images = {}
        for route in ('native', 'package'):
            settings = ('workspace={enabled=true,style="rotation",options={rotation={duration=' +
                        str(DURATION) + ',curve="linear",gap_fill_style=' + json.dumps(mode) +
                        ',gap_fill_blur=0,gap_fill_color="0xff40235c",keep_overlays_static=' +
                        ('true' if route == 'native' else 'false') + '}}')
            if route == 'package':
                params = {'gap_fill_style': index, 'gap_fill_blur': 0,
                          'gap_fill_color': [64 / 255, 35 / 255, 92 / 255, 1]}
                settings += (',effect=' + json.dumps(str(manifest)) + ',effect_duration=' +
                             str(DURATION) + ',effect_parameters=' + json.dumps(json.dumps(params)))
            else:
                settings += ',effect=""'
            configure(session, settings + '}')
            name = f'{mode}-{route}'
            session.hc('hyprimate:profile', 'start')
            route_images = {}
            samples = {}
            def moving_receipt(after):
                def find():
                    frames = stack.presented(session)
                    if len(frames) <= after:
                        return None
                    frame = frames[-1]
                    if not (.06 < frame['progress'] < .94 and
                            frame['source'] != frame['destination'] and
                            frame['source_receipt'] and frame['destination_receipt']):
                        return None
                    return frame
                return evidence.until(find, session.hypr)


            def sample(label, start, offset):
                wait_from(start, offset)
                before_count = len(stack.presented(session)) if route == 'package' else 0
                before = moving_receipt(before_count) if route == 'package' else None
                requested = time.monotonic() - start
                image = session.snap(f'{name}-{label}')
                after_count = len(stack.presented(session)) if route == 'package' else 0
                after = moving_receipt(after_count) if route == 'package' else None
                if before and (before['generation'] != after['generation'] or
                               before['direction'] != after['direction'] or
                               before['source'] != after['source'] or
                               before['destination'] != after['destination'] or
                               before['progress'] == after['progress']):
                    raise RuntimeError(('capture not bracketed by one moving turn', name, label, before, after))
                route_images[label] = image
                samples[label] = {'request_at_s': requested, 'before': before, 'after': after}

            start = time.monotonic()
            switch(2)
            sample('outward-overlap', start, .6)
            sample('outward-early', start, 1.2)
            sample('outward-late', start, 3.0)
            wait_from(start, 5.6)
            arrived = session.snap(f'{name}-arrived')
            start = time.monotonic()
            switch(1)
            sample('reverse-early', start, 1.2)
            sample('reverse-late', start, 3.0)
            wait_from(start, 5.6)
            returned = session.snap(f'{name}-returned')
            # Interrupt an outward turn, rather than only testing a settled reverse.
            start = time.monotonic()
            switch(2)
            sample('interrupt-before', start, 2.0)
            start = time.monotonic()
            switch(1)
            sample('interrupt-after', start, .6)
            wait_from(start, 5.6)
            interrupted_return = session.snap(f'{name}-interrupt-returned')
            for label, image in route_images.items():
                samples[label]['world_endpoint_distances'] = [
                    live.world_difference(image, endpoint) for endpoint in (source, destination)]
            if route == 'package':
                outward = samples['interrupt-before']['after']
                reversal = samples['interrupt-after']['before']
                if (outward['generation'] != reversal['generation'] or
                        (outward['source'], outward['destination'], outward['direction']) !=
                        (reversal['source'], reversal['destination'], reversal['direction']) or
                        reversal['progress'] >= outward['progress']):
                    raise RuntimeError(('interruption did not reverse the same turn', name,
                                        outward, reversal))
            for leg in ('outward', 'reverse'):
                if live.world_difference(route_images[leg + '-early'],
                                         route_images[leg + '-late']) < 1:
                    raise RuntimeError(('world did not move between samples', name, leg))
            report = json.loads(session.hc('hyprimate:profile', 'stop'))
            evidence.save(session.out / f'{name}-profile.json', report)
            draws = {row['style']: row['drawn_frames'] for row in report['styles']
                     if row['domain'] == 'workspace'}
            style = 'shader' if route == 'package' else 'rotation'
            endpoints = {'arrived': difference(arrived, destination),
                         'returned': difference(returned, source),
                         'interrupt_returned': difference(interrupted_return, source)}
            if (draws.get(style, 0) < 30 or max(endpoints.values()) > 2 or
                    min(min(s['world_endpoint_distances']) for s in samples.values()) < 1 or
                    json.loads(session.hc('-j', 'activeworkspace'))['id'] != 1):
                raise RuntimeError(('HUD route did not move and settle', name, draws, endpoints, samples))
            images[route] = route_images
            observations[name] = {'drawn_frames': draws, 'samples': samples, 'endpoints': endpoints}

        # Raw request-timed differences include moving scene pixels and are
        # retained only as diagnostics. Native and package replay Bottom after
        # scene presentation (WorkspaceAnimation.cpp, replay_hud); the expected
        # composite therefore places Bottom over the rotating client too.
        comparisons = {}
        regions = {'world': (0, 0, 1280, 960), 'bottom': live.BOTTOM, 'top': live.TOP}
        witnesses = {route: {panel: {} for panel in PANELS} for route in images}
        for label in images['native']:
            comparisons[label] = {region: difference(images['native'][label].crop(box),
                                                       images['package'][label].crop(box))
                                  for region, box in regions.items()}
            for route in images:
                for panel, (box, rgba) in PANELS.items():
                    witnesses[route][panel][label] = panel_witness(
                        images[route][label], box, rgba, wallpaper, paper[panel])
        for route in images:
            if witnesses[route]['bottom']['outward-overlap']['paper_composite'] < 50:
                raise RuntimeError(('early turn lacks Bottom over-paper witness', mode, route,
                                    witnesses[route]['bottom']['outward-overlap'], controls))
            for panel in PANELS:
                measurements = witnesses[route][panel].values()
                if (sum(item['wallpaper_composite'] for item in measurements) < 100 or
                        sum(item['paper_composite'] for item in measurements) < 50):
                    raise RuntimeError(('missing known-background or over-client HUD witness',
                                        mode, route, panel, witnesses[route][panel], controls))
                edges = next(iter(witnesses[route][panel].values()))['wallpaper_edges']
                for edge in edges:
                    if sum(item['wallpaper_edges'][edge] for item in measurements) < 8:
                        raise RuntimeError(('missing stationary HUD edge witness',
                                            mode, route, panel, edge, witnesses[route][panel]))
        observations[mode + '-hud-witnesses'] = witnesses
        observations[mode + '-comparison'] = comparisons
    return observations


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('output', type=Path)
    parser.add_argument('--plugin', required=True, type=Path)
    parser.add_argument('--render-node', type=Path,
                        help='override the active compositor GPU DRM render node')
    parser.add_argument('--package', type=Path, default=PACKAGE)
    args = parser.parse_args()
    output = args.output.resolve()
    plugin = args.plugin.resolve(strict=True)
    node = evidence.resolve_render_node(args.render_node)
    manifest = args.package.resolve(strict=True)
    if output.exists():
        parser.error('evidence directory already exists')
    if not node.is_char_device():
        parser.error('render-node must be a DRM character device')
    capture = json.loads(manifest.read_text())['workspace_capture']
    if capture.get('profile') != 'scene_stack' or capture.get('live_layers') is not True:
        parser.error('package must opt in to live scene-stack layers')
    output.parent.mkdir(parents=True, exist_ok=True)
    observations = evidence.session_run(output, plugin, node, 'native',
                                        lambda session: verify(session, manifest), compute=False)
    observations['plugin_sha256'] = evidence.construction.digest(plugin)
    observations['materials_sha256'] = {
        file.name: evidence.construction.digest(file) for file in sorted(manifest.parent.iterdir())
        if file.is_file()}
    evidence.save(output / 'observations.json', observations)
    print(f'Rotation HUD evidence written to {output}')


if __name__ == '__main__':
    main()

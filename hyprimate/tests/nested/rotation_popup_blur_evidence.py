#!/usr/bin/env python3
"""Live Rotation HUD popups + backdrop blur during turns, phase-aligned.

Private nested Hyprland (NVIDIA GLES 3.2 by default). Layer-shell fixture:
wallpaper, a translucent Bottom panel carrying a mapped Gtk.Popover, and a
translucent Top panel with a blur layerrule. For each gap fill, native
(keep_overlays_static) and package (live-layer manifest) outward turns are
recorded with wf-recorder screencopy and aligned by offset search (the
Smoke live phase-lock method), then compared in the popup box, the blurred
Top panel and the world. A mid-turn frame must show the popup and a blurred
panel-edge transition (blur witness). Settled endpoints must return
pixel-exactly. Failures are recorded in observations.json, not hidden.

--scale runs the same fixture at a fractional output scale via
smoke_native_evidence.scaled_monitor (nested 1440x900 pixel modes).
"""
import argparse
import json
import signal
import subprocess as sp
import sys
import time
from pathlib import Path

from PIL import Image, ImageChops, ImageDraw, ImageStat

import compute_evidence as evidence
import construction_evidence as construction
import workspace_stack_evidence as stack
from cube_package_evidence import configure, difference
from smoke_native_evidence import scaled_monitor

ROOT = Path(__file__).resolve().parents[2]
PACKAGE = ROOT / 'examples/shaders/rotation/effect-live-layers.json'
MODES = ('morph', 'background', 'wallpaper', 'still')
DURATION = 5000
BOTTOM_RGBA = (1.0, .04, .04, .65)
TOP_RGBA = (.04, 1.0, .04, .45)
POPUP_RGB = (255, 0, 255)


def paint_layers():
    import gi
    gi.require_version('Gtk', '3.0')
    gi.require_version('GtkLayerShell', '0.1')
    from gi.repository import Gtk, GtkLayerShell as Layer, GLib

    screen = Gtk.Window().get_screen()
    width, height = screen.get_width(), screen.get_height()
    palette = {'wallpaper': (.08, .20, .72, 1), 'bottom': BOTTOM_RGBA, 'top': TOP_RGBA}

    def surface(name, layer, anchors, size=None, margins=(), with_button=False):
        window = Gtk.Window()
        window.set_decorated(False)
        window.set_visual(window.get_screen().get_rgba_visual())
        window.set_app_paintable(True)
        Layer.init_for_window(window)
        Layer.set_namespace(window, 'rotation-popup-' + name)
        Layer.set_layer(window, layer)
        for edge in anchors:
            Layer.set_anchor(window, edge, True)
        for edge, margin in margins:
            Layer.set_margin(window, edge, margin)
        if size:
            window.set_default_size(*size)
            window.set_size_request(*size)
        button = None
        if with_button:
            # A window-level draw handler returning True suppresses GTK
            # child drawing (button/popover would never render); paint via
            # a DrawingArea inside an Overlay instead.
            overlay = Gtk.Overlay()
            area = Gtk.DrawingArea()
            area.connect('draw', lambda widget, ctx: (ctx.set_source_rgba(*palette[name]),
                                                     ctx.paint(), True)[-1])
            overlay.add(area)
            button = Gtk.Button(label='P')
            button.set_halign(Gtk.Align.START)
            button.set_valign(Gtk.Align.START)
            overlay.add_overlay(button)
            window.add(overlay)
        else:
            window.connect('draw', lambda widget, ctx: (ctx.set_source_rgba(*palette[name]),
                                                        ctx.paint(), True)[-1])
        window.show_all()
        return window, button

    surface('wallpaper', Layer.Layer.BACKGROUND,
            (Layer.Edge.TOP, Layer.Edge.RIGHT, Layer.Edge.BOTTOM, Layer.Edge.LEFT))
    bottom, button = surface('bottom', Layer.Layer.BOTTOM, (Layer.Edge.TOP, Layer.Edge.LEFT),
                             (220, 112), ((Layer.Edge.TOP, int(height * .47)),
                                          (Layer.Edge.LEFT, width - 460)), with_button=True)
    surface('top', Layer.Layer.TOP, (Layer.Edge.BOTTOM, Layer.Edge.RIGHT), (224, 112))

    # A mapped popover on a button inside the Bottom layer surface. GTK
    # renders it as an xdg popup child of the layer surface, which the
    # host HUD replay re-draws in its Popups step.
    popover = Gtk.Popover.new(button)
    label = Gtk.Label(label='POPUP')
    label.set_margin_top(24)
    label.set_margin_bottom(24)
    label.set_margin_start(32)
    label.set_margin_end(32)
    popover.add(label)
    provider = Gtk.CssProvider()
    provider.load_from_data(b'popover { background-color: rgb(255,0,255); }')
    Gtk.StyleContext.add_provider_for_screen(
        screen, provider, Gtk.STYLE_PROVIDER_PRIORITY_APPLICATION)
    GLib.timeout_add(1500, lambda: (popover.popup() if not popover.get_visible() else None, True)[1])
    print(json.dumps({'ready': True}), flush=True)
    Gtk.main()


def set_layers(session):
    payload = (json.dumps({'bottom': list(BOTTOM_RGBA), 'top': list(TOP_RGBA)}) + '\n').encode()
    session.layers.stdin.write(payload)
    session.layers.stdin.flush()


def record_turn(session, recorder, folder, action):
    folder.mkdir(parents=True, exist_ok=True)
    log = folder / 'recorder.log'
    rec = session.start(log, [str(recorder), '-y', '-D', '-o', session.output,
                              '-c', 'libx264rgb', '-p', 'crf=0', '-p', 'preset=ultrafast',
                              '-p', 'threads=2', '-f', str(folder / 'turn.mkv')],
                        extra={'WAYLAND_DEBUG': 'client'})
    evidence.until(lambda: construction.READY.search(log.read_text(errors='replace')), rec)
    time.sleep(.16)
    action()
    time.sleep(DURATION / 1000 + .6)
    construction.stop(rec, signal.SIGINT)
    if rec.returncode not in (0, -signal.SIGINT):
        raise RuntimeError(('recorder failed', rec.returncode, folder))
    frames = folder / 'frames'
    frames.mkdir(exist_ok=True)
    sp.run(['ffmpeg', '-v', 'error', '-i', str(folder / 'turn.mkv'),
            '-fps_mode', 'passthrough', str(frames / '%05d.png')], check=True)
    images = sorted(frames.glob('*.png'))
    if len(images) < 30:
        raise RuntimeError(('too few recorded frames', folder, len(images)))
    return [Image.open(p).convert('RGB') for p in images]


def mad(a, b, box=None):
    if box is not None:
        a, b = a.crop(box), b.crop(box)
    return sum(ImageStat.Stat(ImageChops.difference(a, b)).mean[:3]) / 3


def align(native, package, exclude):
    small_n = [im.resize((320, 240)) for im in native]
    small_p = [im.resize((320, 240)) for im in package]
    best = None
    for delta in range(-20, 21):
        pairs = [(small_n[i], small_p[i + delta]) for i in range(len(small_n))
                 if 0 <= i + delta < len(small_p)]
        if len(pairs) < 20:
            continue
        scores = []
        for a, b in pairs[::10]:
            masked_a, masked_b = a.copy(), b.copy()
            draw = ImageDraw.Draw(masked_a)
            draw2 = ImageDraw.Draw(masked_b)
            fx, fy = 320 / native[0].width, 240 / native[0].height
            for bx in exclude:
                scaled = (int(bx[0] * fx), int(bx[1] * fy), int(bx[2] * fx), int(bx[3] * fy))
                draw.rectangle(scaled, fill=(0, 0, 0))
                draw2.rectangle(scaled, fill=(0, 0, 0))
            scores.append(mad(masked_a, masked_b))
        score = sum(scores) / len(scores)
        if best is None or score < best[1]:
            best = (delta, score)
    return best


def magenta_bbox(image):
    pixels = image.load()
    box = None
    for y in range(image.height):
        for x in range(image.width):
            r, g, b = pixels[x, y][:3]
            if r > 200 and g < 80 and b > 200:
                box = (min(box[0], x) if box else x, min(box[1], y) if box else y,
                       max(box[2], x) if box else x, max(box[3], y) if box else y)
    return box


def blur_transition_fraction(image, box, top_rgba, paper_rgb, wallpaper_rgb):
    import numpy as np
    crop = np.asarray(image.crop(box).convert('RGB'), dtype=float)
    alpha = top_rgba[3]
    top = np.array(top_rgba[:3]) * 255
    comp_paper = alpha * top + (1 - alpha) * np.array(paper_rgb, dtype=float)
    comp_wall = alpha * top + (1 - alpha) * np.array(wallpaper_rgb, dtype=float)
    axis = comp_paper - comp_wall
    denom = float(axis @ axis) or 1.0
    rel = crop - comp_wall
    t = (rel @ axis) / denom
    proj = comp_wall + t[..., None] * axis
    dist_seg = np.sqrt(((crop - proj) ** 2).sum(axis=2))
    dist_paper = np.sqrt(((crop - comp_paper) ** 2).sum(axis=2))
    dist_wall = np.sqrt(((crop - comp_wall) ** 2).sum(axis=2))
    interior = (t > .12) & (t < .88) & (dist_seg < 20) & (dist_paper > 25) & (dist_wall > 25)
    return float(interior.mean())


def verify(session, manifest, recorder, scale, modes):
    def switch(number):
        session.hc('dispatch', f'hl.dsp.focus({{workspace="{number}"}})')
        evidence.until(lambda: json.loads(session.hc('-j', 'activeworkspace'))['id'] == number,
                       session.hypr)

    if scale is not None:
        monitor = scaled_monitor(session, scale)
    else:
        monitor = evidence.until(lambda: session.monitor(), session.hypr)
    # Hyprland monitor width/height are pixel dimensions; logical = pixel/scale.
    reported_scale = float(monitor.get('scale', 1))
    logical_w = round(monitor['width'] / reported_scale)
    logical_h = round(monitor['height'] / reported_scale)
    pixel_w = session.snap('probe-size').width
    sf = pixel_w / logical_w
    def box(logical):
        return tuple(round(v * sf) for v in logical)
    bottom_logical = (logical_w - 460, int(logical_h * .47), logical_w - 240, int(logical_h * .47) + 112)
    top_logical = (logical_w - 224, logical_h - 112, logical_w, logical_h)
    bottom_box, top_box = box(bottom_logical), box(top_logical)

    # Enable decoration blur and try the layer-rule forms; record outcomes.
    blur_notes = {}
    for label, lua in (
            ('config', 'hl.config({decoration={blur={enabled=true,size=8,passes=3}}})'),
            ('namespace_field', 'hl.layer_rule({namespace="rotation-popup-top",blur=true})'),
            ('match_table', 'hl.layer_rule({match={namespace="rotation-popup-top"},blur=true})')):
        try:
            blur_notes[label] = session.hc('eval', lua)
        except Exception as error:  # noqa: BLE001 - recorded, then judged by witness
            blur_notes[label] = f'error: {error}'

    log = session.out / 'fixture-layers.log'
    session.layers = session.start(log, [sys.executable, __file__, '--layers'], stdin=sp.PIPE)
    evidence.until(lambda: log.exists() and 'ready' in log.read_text(), session.layers)
    set_layers(session)
    configure(session, 'window={enabled=false,movement={enabled=false}},workspace={enabled=false}')
    session.hc('eval', 'hl.animation({leaf="windowsIn",enabled=false}); '
                       'hl.animation({leaf="windowsMove",enabled=false})')
    switch(2)
    session.move(session.open('rotation-popup-destination'), int(logical_w * .65), int(logical_h * .68))
    time.sleep(.9)
    destination = session.snap('settled-destination')
    switch(1)
    session.send('open', 'rotation-popup-source', width=640, height=400, construction='light')
    source_window = evidence.until(lambda: session.lookup('rotation-popup-source'), session.scene)
    session.move(source_window, logical_w // 2, int(logical_h * .44))
    time.sleep(.9)
    source = session.snap('settled-source')
    if difference(source, destination) < 5:
        raise RuntimeError('popup fixture needs asymmetric workspaces')
    # The popover belongs to the Bottom layer: settled frames hide it behind
    # windows. It is discovered from recorded turn frames instead (the
    # HUD replay draws popups above the scene mid-turn).
    popup_box = magenta_bbox(source)
    # Known backdrop colors for the blur witness (settled, popup excluded).
    from collections import Counter
    def dominant(image, logical_box):
        crop = image.crop(box(logical_box))
        return Counter(crop.getdata()).most_common(1)[0][0][:3]
    wallpaper_rgb = dominant(source, (40, 40, 300, 200))
    paper_rgb = dominant(destination, (int(logical_w * .70), int(logical_h * .75),
                                       int(logical_w * .70) + 150, int(logical_h * .75) + 100))

    observations = {'scale': scale, 'logical': [logical_w, logical_h], 'pixel_width': pixel_w,
                    'sf': sf, 'blur_notes': blur_notes, 'popup_box': popup_box,
                    'bottom_box': bottom_box, 'top_box': top_box, 'modes': {}}
    evidence.save(session.out / 'observations.json', observations)
    failures = []

    for mode in modes:
        index = MODES.index(mode)
        frames_by_route = {}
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
            folder = session.out / f'{mode}-{route}'
            session.hc('hyprimate:profile', 'start')
            frames_by_route[route] = record_turn(session, recorder, folder, lambda: switch(2))
            frames = frames_by_route[route]
            middle = frames[len(frames) // 2]
            for probe_frame in frames[len(frames) // 2 - 5:len(frames) // 2 + 6]:
                found = magenta_bbox(probe_frame)
                if found:
                    popup_box = found if popup_box is None else (
                        min(popup_box[0], found[0]), min(popup_box[1], found[1]),
                        max(popup_box[2], found[2]), max(popup_box[3], found[3]))
            popup_pixels = max(sum(1 for px in frame.getdata()
                               if px[0] > 200 and px[1] < 80 and px[2] > 200)
                               for frame in frames[len(frames) // 5:4 * len(frames) // 5:5])
            blend = max(blur_transition_fraction(frame, top_box, TOP_RGBA, paper_rgb, wallpaper_rgb)
                        for frame in frames[len(frames) // 5:4 * len(frames) // 5:5])
            arrived = session.snap(f'{mode}-{route}-arrived')
            observations['modes'].setdefault(mode, {})[route] = {
                'frames': len(frames), 'middle_popup_pixels': popup_pixels,
                'middle_blur_transition': blend,
                'arrived_diff': difference(arrived, destination)}
            evidence.save(session.out / 'observations.json', observations)
            switch(1)
            time.sleep(DURATION / 1000 + .6)
            returned = session.snap(f'{mode}-{route}-returned')
            observations['modes'][mode][route]['returned_diff'] = difference(returned, source)
            report = json.loads(session.hc('hyprimate:profile', 'stop'))
            draws = {row['style']: row['drawn_frames'] for row in report['styles']
                     if row['domain'] == 'workspace'}
            observations['modes'][mode][route]['draws'] = draws
            evidence.save(session.out / 'observations.json', observations)
            style = 'shader' if route == 'package' else 'rotation'
            if draws.get(style, 0) < 30:
                failures.append(f'{mode}/{route}: only {draws.get(style, 0)} draws')
            if popup_pixels < 300:
                failures.append(f'{mode}/{route}: popup not witnessed mid-turn ({popup_pixels}px)')
            if blend < .01:
                failures.append(f'{mode}/{route}: no blurred Top backdrop transition ({blend:.4f})')
            if max(observations['modes'][mode][route][k] for k in
                   ('arrived_diff', 'returned_diff')) > 2:
                failures.append(f'{mode}/{route}: endpoint not pixel-exact')
        exclude = [bottom_box, top_box] + ([popup_box] if popup_box else [])
        aligned = align(frames_by_route['native'], frames_by_route['package'], exclude)
        result = {'align_delta_best': aligned}
        if aligned:
            delta = aligned[0]
            nat, pkg = frames_by_route['native'], frames_by_route['package']
            mid_n = nat[len(nat) // 2]
            mid_p = pkg[min(len(pkg) - 1, max(0, len(nat) // 2 + delta))]
            result.update({'full_mad': mad(mid_n, mid_p), 'top_mad': mad(mid_n, mid_p, top_box), 'bottom_mad': mad(mid_n, mid_p, bottom_box)})
            if popup_box:
                result['popup_mad'] = mad(mid_n, mid_p, popup_box)
            if result['full_mad'] > 3 or result.get('popup_mad', 0) > 5 or result['top_mad'] > 6:
                failures.append(f"{mode}: aligned MAD too high {result}")
        else:
            failures.append(f'{mode}: no alignment')
        observations['modes'][mode]['aligned'] = result
        evidence.save(session.out / 'observations.json', observations)
    observations['failures'] = failures
    evidence.save(session.out / 'observations.json', observations)
    if failures:
        raise RuntimeError(failures)
    return observations


def main():
    if '--layers' in sys.argv:
        paint_layers()
        return
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('output', type=Path)
    parser.add_argument('--plugin', required=True, type=Path)
    parser.add_argument('--render-node', type=Path)
    parser.add_argument('--package', type=Path, default=PACKAGE)
    parser.add_argument('--scale', type=float)
    parser.add_argument('--modes', default=','.join(MODES))
    parser.add_argument('--recorder', type=Path)
    args = parser.parse_args()
    output = args.output.resolve()
    plugin = args.plugin.resolve(strict=True)
    node = evidence.resolve_render_node(args.render_node)
    manifest = args.package.resolve(strict=True)
    recorder = construction.recorder_path(str(args.recorder) if args.recorder else None)
    modes = tuple(args.modes.split(','))
    if not set(modes) <= set(MODES):
        parser.error(f'unknown modes {modes}')
    if output.exists():
        parser.error('evidence directory already exists')
    if not node.is_char_device():
        parser.error('render-node must be a DRM character device')
    capture = json.loads(manifest.read_text())['workspace_capture']
    if capture.get('profile') != 'scene_stack' or capture.get('live_layers') is not True:
        parser.error('package must opt in to live scene-stack layers')
    output.parent.mkdir(parents=True, exist_ok=True)
    observations = evidence.session_run(
        output, plugin, node, 'native',
        lambda session: verify(session, manifest, recorder, args.scale, modes), compute=False)
    observations['plugin_sha256'] = evidence.construction.digest(plugin)
    evidence.save(output / 'observations.json', observations)
    print(f'Rotation popup/blur evidence written to {output}')


if __name__ == '__main__':
    main()

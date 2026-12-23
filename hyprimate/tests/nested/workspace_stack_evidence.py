#!/usr/bin/env python3
"""Capture real v2 SceneStack draws and their authorized turn receipts privately.

Run after the plugin and v2 runtime are built; this fixture starts only a disposable
nested KWin/Hyprland session. Screenshots and parsed compositor evidence are retained.
"""
import argparse
import json
from pathlib import Path
import re
import subprocess as sp
import sys
import time

from PIL import Image, ImageChops, ImageStat

import compute_evidence as evidence
from cube_package_evidence import configure

ROOT = Path(__file__).resolve().parents[2]
PACKAGE = ROOT / 'examples/shaders/workspace-stack/effect.json'
PRESENTED = re.compile(
    r'workspace scene_stack presented .*?generation=(\d+) progress=(\S+) direction=(\S+) '
    r'source=(\d+) destination=(\d+) source_receipt=(\d+) destination_receipt=(\d+) '
    r'source_previous=(\d+) destination_previous=(\d+) source_mix=(\S+) destination_mix=(\S+)')


def mean(image, box):
    return ImageStat.Stat(image.crop(box)).mean[:3]


def separation(a, b):
    return sum(abs(x-y) for x, y in zip(a, b)) / 3


def presented(session):
    return [dict(generation=int(m[1]), progress=float(m[2]), direction=int(m[3]),
                 source=int(m[4]), destination=int(m[5]), source_receipt=int(m[6]),
                 destination_receipt=int(m[7]), source_previous=int(m[8]),
                 destination_previous=int(m[9]), source_mix=float(m[10]), destination_mix=float(m[11]))
            for m in PRESENTED.finditer(session.instance_log.read_text(errors='replace'))]

def paint_layers():
    import gi
    gi.require_version('Gtk', '3.0')
    gi.require_version('GtkLayerShell', '0.1')
    from gi.repository import Gtk, GtkLayerShell as Layer, GLib

    palette = {'wallpaper': (0.08, 0.20, 0.72, 1.0),
               'bottom': (0.95, 0.16, 0.10, 0.55),
               'top': (0.10, 0.90, 0.26, 0.45)}

    def surface(name, layer, anchors, size=None):
        window = Gtk.Window()
        window.set_decorated(False)
        window.set_visual(window.get_screen().get_rgba_visual())
        window.set_app_paintable(True)
        Layer.init_for_window(window)
        Layer.set_namespace(window, 'workspace-stack-' + name)
        Layer.set_layer(window, layer)
        for edge in anchors:
            Layer.set_anchor(window, edge, True)
        if size:
            window.set_default_size(*size)
            window.set_size_request(*size)
        window.connect('draw', lambda widget, ctx: (ctx.set_source_rgba(*palette[name]),
                                                    ctx.paint(), True)[-1])
        window.show_all()
        return window

    windows = [surface('wallpaper', Layer.Layer.BACKGROUND,
                       (Layer.Edge.TOP, Layer.Edge.RIGHT, Layer.Edge.BOTTOM, Layer.Edge.LEFT)),
               surface('bottom', Layer.Layer.BOTTOM, (Layer.Edge.TOP, Layer.Edge.LEFT), (220, 112)),
               surface('top', Layer.Layer.TOP, (Layer.Edge.BOTTOM, Layer.Edge.RIGHT), (224, 112))]

    def update(data):
        for name, rgba in data.items():
            palette[name] = tuple(rgba)
        for window in windows:
            window.queue_draw()
        return False

    def reader():
        for line in sys.stdin:
            GLib.idle_add(update, json.loads(line))

    import threading
    threading.Thread(target=reader, daemon=True).start()
    print(json.dumps({'ready': True}), flush=True)
    Gtk.main()


def configure_stack(session, manifest, enabled):
    configure(session, 'window={enabled=false,movement={enabled=false}},workspace={enabled=' +
              str(enabled).lower() + ',style="rotation",effect=' + json.dumps(str(manifest)) +
              ',effect_duration=2100}')
    session.hc('eval', 'hl.animation({leaf="windowsIn",enabled=false}); '
               'hl.animation({leaf="windowsMove",enabled=false}); '
               'hl.animation({leaf="workspacesIn",enabled=true,speed=14,bezier="default"})')


def set_layers(session, **colors):
    payload = {name: [*rgb, 1.0] if len(rgb) == 3 else list(rgb) for name, rgb in colors.items()}
    session.layers.stdin.write((json.dumps(payload) + '\n').encode())
    session.layers.stdin.flush()
    time.sleep(.16)


def assert_panel_evidence(path, require_distinct_wallpapers=False, queued=False):
    with Image.open(path) as source:
        image = source.convert('RGB')
    width, height = image.size
    if width < 500 or height < 300:
        raise RuntimeError(('screenshot too small to analyze SceneStack panels', image.size))
    samples = {}
    endpoints = []

    def patch(column, row, x, y):
        sx = int((column + x / 1280) * width / 6)
        sy = int((row + y / 960) * height / 2)
        return mean(image, (sx - 3, sy - 3, sx + 3, sy + 3))

    # At (900, 500) neither specimen nor shell overlaps. The peeled windows
    # panel must reveal the shader's known 0.32 checker square.
    checker_values = ((20, 20, 20), (82, 82, 82), (79, 79, 79), (153, 153, 153))
    point_x, point_y = 900, 500
    for row, label in ((0, 'source'), (1, 'destination')):
        observed = patch(2, row, point_x, point_y)
        if min(max(abs(channel - target) for channel, target in zip(observed, checker))
               for checker in checker_values) > 36:
            raise RuntimeError(('window peel did not preserve transparent non-overlap', label,
                                observed, checker_values, str(path)))
        samples[label, 'transparent_window_patch'] = observed
    # Six equally sized panels: wallpaper, peeled bottom/windows/top, opaque
    # endpoint, and amplified mixed-history versus current-endpoint difference.
    for row, label in ((0, 'source'), (1, 'destination')):
        y0, y1 = int(row * height / 2), int((row + 1) * height / 2)
        for col, name in enumerate(('wallpaper', 'bottom', 'windows', 'top', 'endpoint', 'history')):
            x0, x1 = int(col * width / 6), int((col + 1) * width / 6)
            box = (x0 + 10, y0 + 28, x1 - 10, y1 - 12)
            samples[label, name] = mean(image, box)
            if name == 'endpoint':
                endpoints.append(image.crop(box))
    if require_distinct_wallpapers and separation(
            samples['source', 'wallpaper'], samples['destination', 'wallpaper']) < 16:
        raise RuntimeError(('refreshed source/destination wallpaper panels are not distinct', samples, str(path)))
    endpoint_difference = sum(ImageStat.Stat(ImageChops.difference(*endpoints)).mean) / 3
    if endpoint_difference < 12:
        raise RuntimeError(('opaque endpoint placement is not distinct', endpoint_difference, str(path)))
    # Compare the same region in each peeled stage. Whole-panel means miss
    # same-color shapes at different positions, especially the dark queued client.
    windows = ((890, 750), (718, 520)) if queued else ((350, 245), (890, 750))
    for row, (x, y) in enumerate(windows):
        witnesses = (
            separation(patch(2, row, x, y), patch(1, row, x, y)),
            separation(patch(1, row, 100, 60), patch(2, row, 100, 60)),
            separation(patch(3, row, 1160, 900), patch(2, row, 1160, 900)),
        )
        if min(witnesses) < 10:
            raise RuntimeError(('missing independent window or shell coverage', row, witnesses, str(path)))
    return {'screenshot': str(path), 'size': list(image.size),
            'endpoint_pixel_difference': endpoint_difference,
            'panel_means_rgb': {f'{role}.{name}': list(rgb)
                                for (role, name), rgb in samples.items()}}


def shader_frames(report):
    return sum(row['drawn_frames'] for row in report['styles']
               if row['domain'] == 'workspace' and row['style'] == 'shader')


def verify(session, manifest):
    session.layers = session.start(session.out / 'stack-layers.log',
                                   [sys.executable, __file__, '--layers'], stdin=sp.PIPE)
    deadline = time.monotonic() + 15
    while time.monotonic() < deadline and '"ready": true' not in (session.out / 'stack-layers.log').read_text():
        if session.layers.poll() is not None:
            raise RuntimeError('SceneStack GTK layer fixture exited before ready')
        time.sleep(.05)
    if '"ready": true' not in (session.out / 'stack-layers.log').read_text():
        raise RuntimeError('SceneStack GTK layer fixture did not become ready')

    configure_stack(session, manifest, False)
    def switch(number, verify_active=False):
        session.hc('dispatch', f'hl.dsp.focus({{workspace="{number}"}})')
        if verify_active:
            evidence.until(lambda: json.loads(session.hc('-j', 'activeworkspace'))['id'] == number,
                           session.hypr)

    def open_window(ident, construction):
        session.send('open', ident, width=440, height=300, construction=construction)
        return evidence.until(lambda: session.lookup(ident), session.scene)
    set_layers(session, wallpaper=(.08, .20, .72), bottom=(.95, .16, .10, .55),
               top=(.10, .90, .26, .45))
    switch(2, verify_active=True)
    dest_back = open_window('stack-destination-back', 'dark')
    session.move(dest_back, 780, 640)
    dest = open_window('stack-destination', 'light')
    session.move(dest, 660, 620)
    time.sleep(.55)
    switch(3, verify_active=True)
    queued = open_window('stack-queued-third', 'dark')
    session.move(queued, 420, 320)
    switch(1, verify_active=True)
    src_back = open_window('stack-source-back', 'dark')
    session.move(src_back, 210, 120)
    src = open_window('stack-source', 'light')
    session.move(src, 112, 60)
    time.sleep(1.65)  # Settle the native setup transitions before enabling the package.

    # Change the real layer-shell paints between endpoint setup and switching so
    # capture receipts can be checked against visibly different scene generations.
    set_layers(session, wallpaper=(.12, .68, .26), bottom=(.12, .30, .98, .58),
               top=(.96, .72, .08, .48))
    configure_stack(session, manifest, True)
    session.hc('hyprimate:profile', 'start')
    switch(2)
    time.sleep(.20)
    session.snap('scene-stack-outward')
    session.move(src, 190, 196)
    set_layers(session, wallpaper=(.74, .16, .28), bottom=(.92, .25, .64, .52),
               top=(.12, .84, .86, .42))
    time.sleep(.64)
    session.snap('scene-stack-moving-live-boundary')
    switch(1)
    time.sleep(.23)
    session.snap('scene-stack-reversal')
    time.sleep(2.2)
    switch(2)
    time.sleep(.19)
    switch(3)
    time.sleep(2.30)
    session.snap('scene-stack-third-leg')
    time.sleep(2.05)
    report = json.loads(session.hc('hyprimate:profile', 'stop'))
    evidence.save(session.out / 'profile.json', report)

    screenshot_names = ('scene-stack-outward.png', 'scene-stack-moving-live-boundary.png',
                        'scene-stack-reversal.png', 'scene-stack-third-leg.png')
    screenshots = [assert_panel_evidence(session.out / name,
                    require_distinct_wallpapers=(name == 'scene-stack-moving-live-boundary.png'),
                    queued=(name == 'scene-stack-third-leg.png'))
                   for name in screenshot_names]
    frames = presented(session)
    if shader_frames(report) < 8 or len(frames) < 8:
        raise RuntimeError(('insufficient actual SceneStack package presentation evidence',
                            shader_frames(report), len(frames)))
    if (frames[0]['source_previous'] or frames[0]['destination_previous'] or
            frames[0]['source_mix'] != 1.0 or frames[0]['destination_mix'] != 1.0):
        raise RuntimeError(('first no-history presentation did not use current banks', frames[0]))
    history_frames = [frame for frame in frames if frame['source_previous'] or frame['destination_previous']]
    if not history_frames:
        raise RuntimeError(('no presentation retained previous endpoint history', frames))
    first_history = history_frames[0]
    if ((first_history['source_previous'] and first_history['source_mix'] != 0.0) or
            (first_history['destination_previous'] and first_history['destination_mix'] != 0.0)):
        raise RuntimeError(('first presentation with previous history did not start at mix zero',
                            first_history))
    if not any(0.0 < frame['source_mix'] < 1.0 or 0.0 < frame['destination_mix'] < 1.0
               for frame in frames):
        raise RuntimeError(('no presented frame exercised live history mix', frames))
    legs = list(dict.fromkeys((frame['source'], frame['destination']) for frame in frames))
    if len(legs) != 2 or legs[0][1] != legs[1][0] or legs[0][0] == legs[1][1]:
        raise RuntimeError(('queued third workspace did not start a distinct second leg', legs))
    initial_pair, next_pair = legs
    first_frames = [f for f in frames if (f['source'], f['destination']) == initial_pair]
    if len({f['direction'] for f in first_frames}) != 1 or not any(
            .001 < following['progress'] < prior['progress'] - .025 < .98
            and following['generation'] == prior['generation']
            for prior, following in zip(first_frames, first_frames[1:])):
        raise RuntimeError('no canonical pair with decreasing interior progress during reversal')
    queued_start = next(frame for frame in frames
                        if (frame['source'], frame['destination']) == next_pair)
    if queued_start['source_previous'] or queued_start['destination_previous']:
        raise RuntimeError(('third leg inherited earlier capture history', queued_start))

    # Existing fixture rule is the capture-protection oracle; ensure no shader draw
    # is reported for a turn begun with protected content mapped.
    configure_stack(session, manifest, False)
    switch(1, verify_active=True)
    time.sleep(1.65)
    protected = session.open('protected')
    time.sleep(.3)
    configure_stack(session, manifest, True)
    session.hc('hyprimate:profile', 'start')
    switch(2)
    time.sleep(.45)
    session.snap('scene-stack-protected-native-fallback')
    time.sleep(1.2)
    blocked = json.loads(session.hc('hyprimate:profile', 'stop'))
    evidence.save(session.out / 'protected-profile.json', blocked)
    if shader_frames(blocked) != 0:
        raise RuntimeError('SceneStack authored draw was presented with protected content')

    evidence.save(session.out / 'scene-stack-observations.json', {
        'actual_package_drawn_frames': shader_frames(report), 'presented_receipts': frames,
        'observed_legs': legs, 'screenshot_panels': screenshots,
        'protected_drawn_frames': shader_frames(blocked),
        'protected_address': protected['address']})
    return {'drawn_frames': shader_frames(report), 'presentation_receipts': len(frames),
            'protected_drawn_frames': shader_frames(blocked), 'screenshots': screenshots}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('output', type=Path, nargs='?')
    parser.add_argument('--plugin', type=Path)
    parser.add_argument('--render-node', type=Path)
    parser.add_argument('--package', type=Path, default=PACKAGE)
    parser.add_argument('--layers', action='store_true')
    args = parser.parse_args()
    if args.layers:
        paint_layers()
        return
    if not args.output or not args.plugin:
        parser.error('output and --plugin are required')
    plugin = args.plugin.resolve(strict=True)
    node = evidence.resolve_render_node(args.render_node)
    manifest = args.package.resolve(strict=True)
    if not node.is_char_device():
        parser.error('expected a DRM render character device')
    result = evidence.session_run(args.output.resolve(), plugin, node, 'native',
                                  lambda session: verify(session, manifest), compute=False)
    evidence.save(args.output.resolve() / 'observations.json', result)
    print(f'SceneStack evidence written to {args.output.resolve()}', flush=True)


if __name__ == '__main__':
    main()

#!/usr/bin/env python3
"""Exercise SceneStack live layers and late revocation in a private session."""
import argparse
import json
from pathlib import Path
import subprocess as sp
import sys
import time

from PIL import ImageStat

import compute_evidence as evidence
from cube_package_evidence import configure, difference
import workspace_revocation_evidence as revocation
import workspace_stack_evidence as stack

ROOT = Path(__file__).resolve().parents[2]
ROTATION = ROOT / 'examples/shaders/rotation/effect-live-layers.json'
DURATION = 8000
BOTTOM = (820, 450, 1040, 562)  # Includes all five existing probe samples.
TOP = (1056, 848, 1280, 960)
OLD_BOTTOM = (1.0, .04, .04, .65)
NEW_BOTTOM = (.04, 1.0, .04, .65)
OLD_TOP = (.04, 1.0, .04, .45)
NEW_TOP = (.04, .04, 1.0, .45)


def paint_layers():
    import gi
    gi.require_version('Gtk', '3.0')
    gi.require_version('GtkLayerShell', '0.1')
    from gi.repository import Gtk, GtkLayerShell as Layer, GLib

    palette = {'wallpaper': (.08, .20, .72, 1), 'bottom': OLD_BOTTOM, 'top': OLD_TOP}

    def surface(name, layer, anchors, size=None, margins=()):
        window = Gtk.Window()
        window.set_decorated(False)
        window.set_visual(window.get_screen().get_rgba_visual())
        window.set_app_paintable(True)
        Layer.init_for_window(window)
        Layer.set_namespace(window, 'workspace-live-layers-' + name)
        Layer.set_layer(window, layer)
        for edge in anchors:
            Layer.set_anchor(window, edge, True)
        for edge, margin in margins:
            Layer.set_margin(window, edge, margin)
        if size:
            window.set_default_size(*size)
            window.set_size_request(*size)
        window.connect('draw', lambda widget, ctx: (ctx.set_source_rgba(*palette[name]),
                                                    ctx.paint(), True)[-1])
        window.show_all()
        return window

    windows = [surface('wallpaper', Layer.Layer.BACKGROUND,
                       (Layer.Edge.TOP, Layer.Edge.RIGHT, Layer.Edge.BOTTOM, Layer.Edge.LEFT)),
               surface('bottom', Layer.Layer.BOTTOM, (Layer.Edge.TOP, Layer.Edge.LEFT), (220, 112),
                       ((Layer.Edge.TOP, 450), (Layer.Edge.LEFT, 820))),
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


def patch(image, x, y):
    return tuple(ImageStat.Stat(image.crop((x - 5, y - 5, x + 6, y + 6))).mean[:3])


def in_panel(x, y, box, padding):
    return box[0] - padding <= x < box[2] + padding and box[1] - padding <= y < box[3] + padding

def world_difference(image, settled):
    if image.size != settled.size:
        raise RuntimeError(('workspace screenshot dimensions differ', image.size, settled.size))
    live, endpoint = image.load(), settled.load()
    width, height = image.size
    total = samples = 0
    for y in range(0, height, 2):
        for x in range(0, width, 2):
            if any(in_panel(x, y, panel, 4) for panel in (BOTTOM, TOP)):
                continue
            total += sum(abs(live[x, y][channel] - endpoint[x, y][channel])
                         for channel in range(3))
            samples += 1
    return total / (3 * samples)


def assert_repaint(before, after):
    # A live translucent repaint changes exactly the compositor-layer footprint.
    # Detect the distinctive red->green and green->blue color shifts throughout
    # the frame, not just in a hand-picked pixel that a baked duplicate can miss.
    b = before.load()
    a = after.load()
    width, height = before.size
    def near(pixel, color):
        return max(abs(pixel[i] - color[i]) for i in range(3)) <= 8

    centers = [((box[0] + box[2]) // 2, (box[1] + box[3]) // 2) for box in (BOTTOM, TOP)]
    palette = [(b[center], a[center]) for center in centers]
    counts = [0, 0]
    ghosts = {name: 0 for name in ('old_red_before', 'old_red_after', 'new_green_after',
                                    'old_top_before', 'old_top_after', 'new_top_after')}
    outside = [0, 0]
    for y in range(0, height, 2):
        for x in range(0, width, 2):
            delta = tuple(a[x, y][i] - b[x, y][i] for i in range(3))
            for index, (hit, box) in enumerate((
                    (delta[0] < -35 and delta[1] > 35, BOTTOM),
                    (delta[1] < -25 and delta[2] > 25, TOP))):
                if not hit:
                    continue
                if box[0] + 8 <= x < box[2] - 8 and box[1] + 8 <= y < box[3] - 8:
                    counts[index] += 1
                elif (not any(in_panel(x, y, panel, 4) for panel in (BOTTOM, TOP)) and
                      near(b[x, y], palette[index][0]) and near(a[x, y], palette[index][1])):
                    # The world itself is moving. Count the panel's color pair,
                    # not any generic change from green to blue.
                    outside[index] += 1
            if not any(in_panel(x, y, panel, 4) for panel in (BOTTOM, TOP)):
                for name, pixel in (('old_red_before', b[x, y]), ('old_red_after', a[x, y])):
                    if pixel[0] > pixel[1] + 85 and pixel[0] > pixel[2] + 55:
                        ghosts[name] += 1
                pixel = a[x, y]
                # The .65-opacity green panel limits the two suppressed channels
                # even over white; the moving client has a brighter cyan marker.
                if max(pixel[0], pixel[2]) < 112 and pixel[1] > max(pixel[0], pixel[2]) + 75:
                    ghosts['new_green_after'] += 1
                for name, candidate, color in (
                        ('old_top_before', b[x, y], palette[1][0]),
                        ('old_top_after', a[x, y], palette[1][0]),
                        ('new_top_after', a[x, y], palette[1][1])):
                    if near(candidate, color):
                        ghosts[name] += 1
    if (min(counts) < 1000 or
            any(extra > max(200, count * .08) for count, extra in zip(counts, outside)) or
            any(count > 100 for count in ghosts.values())):
        raise RuntimeError(('live repaint missing or duplicated outside layer footprints',
                            counts, outside, ghosts))
    return {'changed_inside': counts, 'changed_outside': outside, 'color_ghosts': ghosts}


def configure_rotation(session, manifest, enabled):
    params = json.dumps(json.dumps({'gap_fill_style': 3, 'gap_fill_blur': 0}))
    configure(session, 'window={enabled=false,movement={enabled=false}},workspace={enabled=' +
              str(enabled).lower() + ',style="rotation",options={rotation={duration=' + str(DURATION) +
              ',curve="linear",gap_fill_style="still",keep_overlays_static=false}},effect=' +
              json.dumps(str(manifest)) + ',effect_duration=' + str(DURATION) +
              ',effect_parameters=' + params + '}')
    session.hc('eval', 'hl.animation({leaf="windowsIn",enabled=false}); '
               'hl.animation({leaf="windowsMove",enabled=false}); '
               'hl.animation({leaf="workspacesIn",enabled=false})')


def interior(session, after=0):
    def find():
        frames = stack.presented(session)
        if len(frames) <= after:
            return None
        frame = frames[-1]
        if not (.16 < frame['progress'] < .85 and frame['source'] != frame['destination'] and
                frame['source_receipt'] and frame['destination_receipt']):
            return None
        return frame
    return evidence.until(find, session.hypr)


def verify(session, probe, manifest):
    monitor = session.monitor()
    revocation.require((monitor['width'], monitor['height']) == (1280, 960),
                       ('fixture requires 1280x960', monitor))
    log = session.out / 'live-layers.log'
    session.layers = session.start(log, [sys.executable, __file__, '--layers'], stdin=sp.PIPE)
    evidence.until(lambda: log.exists() and '"ready": true' in log.read_text(), session.layers)
    stack.set_layers(session, bottom=OLD_BOTTOM, top=OLD_TOP)
    configure_rotation(session, manifest, False)
    revocation.switch(session, 2)
    target = session.open('workspace-revocation')
    session.move(target, 400, 170)
    time.sleep(.6)
    destination = session.snap('native-destination-before')
    revocation.switch(session, 1)
    source_window = session.open('workspace-live-layers-source')
    session.move(source_window, 90, 110)
    time.sleep(.6)
    source = session.snap('native-source-before')
    revocation.require(difference(source, destination) > 8, 'workspace endpoints are not asymmetric')
    property_address = 'address:' + target['address']
    revocation.require(session.hc('getprop', property_address, 'no_screen_share') == 'false',
                       'probe marker must begin unprotected')
    session.hc('plugin', 'load', str(probe))
    try:
        plugins = json.loads(session.hc('-j', 'plugin', 'list'))
        revocation.require(any(p.get('name') == 'workspace-revocation-probe' for p in plugins),
                           'late-revocation probe did not load')
        configure_rotation(session, manifest, True)
        session.hc('hyprimate:profile', 'start')
        start_count = len(stack.presented(session))
        revocation.switch(session, 2)
        first = interior(session, start_count)
        before_count = len(stack.presented(session))
        before = session.snap('live-before-repaint')
        before_capture = interior(session, before_count)
        before_panel = patch(before, 900, 500)
        repaint_count = len(stack.presented(session))
        stack.set_layers(session, bottom=NEW_BOTTOM, top=NEW_TOP)
        second = interior(session, repaint_count)
        after = session.snap('live-after-repaint')
        after_count = len(stack.presented(session))
        third = interior(session, after_count)
        after_panel = patch(after, 900, 500)
        receipts = (first, before_capture, second, third)
        turn = (first['generation'], first['direction'], first['source'], first['destination'])
        same_turn = all((receipt['generation'], receipt['direction'],
                         receipt['source'], receipt['destination']) == turn
                        for receipt in receipts)
        advancing = all(later['progress'] > earlier['progress']
                        for earlier, later in zip(receipts, receipts[1:]))
        revocation.require(same_turn and advancing,
                           ('screenshots were not bracketed by advancing receipts in one authored turn',
                            receipts))
        revocation.require(before_panel[0] > before_panel[1] + 35 and
                           after_panel[1] > after_panel[0] + 35,
                           ('probe samples were not inside the repainted translucent panel',
                            before_panel, after_panel))
        panel = assert_repaint(before, after)
        world_motion = {'source': world_difference(after, source),
                        'destination': world_difference(after, destination)}
        revocation.require(min(world_motion.values()) > 3,
                           ('post-repaint screenshot lacked moving world pixels outside both panels',
                            world_motion))
        revocation.require(min(difference(before, source), difference(before, destination)) > 3,
                           'interior package image did not show workspace motion')
        time.sleep(DURATION / 1000 + .5)
        baseline = session.snap('native-recovery-baseline')
        baseline_panel = patch(baseline, 900, 500)
        revocation.require(baseline_panel[1] > baseline_panel[0] + 35,
                           ('native recovery baseline lacks the green probe panel', baseline_panel))
        revocation.switch(session, 1)
        time.sleep(DURATION / 1000 + .5)
        prior = len(stack.presented(session))
        revocation.switch(session, 2)
        receipt = interior(session, prior)
        session.hc('eval', 'assert(hl.plugin.workspace_revocation_test.arm())')
        child_log = session.out / 'hyprland.log'
        evidence.until(lambda: 'workspace-revocation-probe recovery ready' in
                       child_log.read_text(errors='replace'), session.hypr)
        revocation.require(session.hc('getprop', property_address, 'no_screen_share') == 'false',
                           'probe did not restore protection')

        def recovered():
            image = session.snap('live-layers-native-recovered')
            rgb = patch(image, 900, 500)
            return rgb if max(abs(a - b) for a, b in zip(rgb, baseline_panel)) <= 12 else None
        recovered_panel = evidence.until(recovered, session.hypr)
        report = json.loads(session.hc('hyprimate:profile', 'stop'))
        revocation.require(stack.shader_frames(report) > 0, 'no physical authored shader draw')
        evidence.save(session.out / 'workspace-live-layers-profile.json', report)
        return {'first_receipt': first, 'repaint_receipt': second,
                'capture_bracketing_receipts': {
                    'before_screenshot_before': first, 'before_screenshot_after': before_capture,
                    'after_screenshot_before': second, 'after_screenshot_after': third},
                'revocation_turn_receipt': receipt, 'repaint': panel,
                'world_motion_after_repaint': world_motion, 'baseline_panel_rgb': baseline_panel,
                'recovered_panel_rgb': recovered_panel, 'shader_frames': stack.shader_frames(report)}
    finally:
        if session.hypr.poll() is None:
            session.hc('plugin', 'unload', str(probe))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('output', nargs='?', type=Path)
    parser.add_argument('--plugin', type=Path)
    parser.add_argument('--probe', type=Path)
    parser.add_argument('--render-node', type=Path)
    parser.add_argument('--package', type=Path, default=ROTATION)
    parser.add_argument('--layers', action='store_true')
    args = parser.parse_args()
    if args.layers:
        paint_layers()
        return
    if not all((args.output, args.plugin, args.probe)):
        parser.error('output, --plugin and --probe are required')
    output = args.output.resolve()
    plugin, probe = args.plugin.resolve(strict=True), args.probe.resolve(strict=True)
    node = evidence.resolve_render_node(args.render_node)
    manifest = args.package.resolve(strict=True)
    if not node.is_char_device():
        parser.error('render-node must be a DRM character device')
    if output.exists():
        parser.error('evidence directory already exists')
    capture = json.loads(manifest.read_text())['workspace_capture']
    if capture.get('profile') != 'scene_stack' or capture.get('live_layers') is not True:
        parser.error('package must opt in to live scene-stack layers')
    output.parent.mkdir(parents=True, exist_ok=True)
    result = evidence.session_run(output, plugin, node, 'native',
                                  lambda session: verify(session, probe, manifest), compute=False)
    result.update(revocation.finalized_trace(output / 'private-hyprland.log'))
    result['probe_sample_footprint'] = BOTTOM
    result['probe_top_sample'] = list(revocation.TOP_SAMPLE)
    result['plugin_sha256'] = evidence.construction.digest(plugin)
    result['manifest_sha256'] = evidence.construction.digest(manifest)
    result['probe_sha256'] = evidence.construction.digest(probe)
    evidence.save(output / 'observations.json', result)
    print(f'Live workspace layer evidence written to {output}', flush=True)


if __name__ == '__main__':
    main()

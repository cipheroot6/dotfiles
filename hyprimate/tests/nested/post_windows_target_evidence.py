#!/usr/bin/env python3
"""Prove the post-windows probe paints only its verified normal draw target."""
import argparse
import json
from pathlib import Path
import re
import sys
import time

from PIL import ImageStat

import compute_evidence as evidence
import workspace_revocation_evidence as revocation

TARGET_ID = 'post-windows-target-marker'
TARGET_TITLE = 'PaperEvidence-' + TARGET_ID
LAYER_NAMESPACE = 'post-windows-target-evidence-top'
PROBE_BOX = (120, 80, 300, 170)
BODY_BOX = (100, 60, 280, 310)
TOP_BOX = (220, 115, 300, 165)
BODY_SAMPLE = (160, 100)
TOP_SAMPLE = (250, 140)
RIGHT_SAMPLE = (290, 100)
PROBE_RGB = (242, 31, 191)
TOP_RGBA = (0.10, 0.90, 0.26, 1.0)
TOP_RGB = tuple(round(channel * 255) for channel in TOP_RGBA[:3])
RECEIPT_RE = re.compile(
    r'post-windows-target-probe event=(\S+) serial=(\d+) reason=(\S+)')
SAMPLES_RE = re.compile(
    r'post-windows-target-probe samples serial=(\d+) pixels='
    r'(\d+,\d+,\d+);(\d+,\d+,\d+);(\d+,\d+,\d+)')
RETAINED_RE = re.compile(
    r'post-windows-target-probe retained serial=(\d+) seed=(\d+) buffer=(0x[0-9a-f]+) '
    r'out=(\d+) main=(\d+) patch=(\d+),(\d+),(\d+),(\d+) matching=(\d+)')
RETAINED_COMMIT_RE = re.compile(
    r'post-windows-target-probe retained-commit serial=(\d+) buffer=(0x[0-9a-f]+) out=(\d+) kind=(\S+)')
RETAINED_DAMAGE_RE = re.compile(
    r'post-windows-target-probe retained-(final-)?damage serial=(\d+) rect=(-?\d+),(-?\d+),(-?\d+),(-?\d+)')
ERASE_DAMAGE_RE = re.compile(
    r'post-windows-target-probe erase-(final-)?damage serial=(\d+) rect=(-?\d+),(-?\d+),(-?\d+),(-?\d+)')
ERASE_RESULT_RE = re.compile(
    r'post-windows-target-probe erase-result serial=(\d+) baseline=(\d+) buffer=(0x[0-9a-f]+) '
    r'out=(\d+) mode=(\S+) pixels=(\d+) retained_equal=(\d+) baseline_equal=(\d+) marker=(\d+) '
    r'before_marker=(\d+) baseline_marker=(\d+) client_marker=(\d+) backdrop_marker=(\d+)')


def require(condition, message):
    if not condition:
        raise RuntimeError(message)


def paint_top_strip():
    """A Top layer-surface using the established GtkLayerShell fixture pattern."""
    import gi
    gi.require_version('Gtk', '3.0')
    gi.require_version('GtkLayerShell', '0.1')
    from gi.repository import Gtk, GtkLayerShell as Layer

    window = Gtk.Window()
    window.set_decorated(False)
    window.set_visual(window.get_screen().get_rgba_visual())
    window.set_app_paintable(True)
    Layer.init_for_window(window)
    Layer.set_namespace(window, LAYER_NAMESPACE)
    Layer.set_layer(window, Layer.Layer.TOP)
    for edge in (Layer.Edge.TOP, Layer.Edge.LEFT):
        Layer.set_anchor(window, edge, True)
    Layer.set_margin(window, Layer.Edge.TOP, TOP_BOX[1])
    Layer.set_margin(window, Layer.Edge.LEFT, TOP_BOX[0])
    size = (TOP_BOX[2] - TOP_BOX[0], TOP_BOX[3] - TOP_BOX[1])
    window.set_default_size(*size)
    window.set_size_request(*size)

    def draw(_widget, context):
        context.set_source_rgba(*TOP_RGBA)
        context.paint()
        return True

    window.connect('draw', draw)
    window.show_all()
    print(json.dumps({'ready': True, 'namespace': LAYER_NAMESPACE,
                      'box': TOP_BOX}), flush=True)
    Gtk.main()


def read_layer_state(session):
    return json.loads(session.hc('-j', 'layers'))


def layer_entries(state):
    for output, record in state.items():
        for level, entries in record.get('levels', {}).items():
            for entry in entries:
                yield output, str(level), entry


def wait_for_top_layout(session):
    expected_box = (TOP_BOX[0], TOP_BOX[1], TOP_BOX[2] - TOP_BOX[0],
                    TOP_BOX[3] - TOP_BOX[1])
    deadline = time.monotonic() + 30
    state = {}
    matches = []
    while time.monotonic() < deadline and session.hypr.poll() is None:
        try:
            state = read_layer_state(session)
        except (json.JSONDecodeError, OSError):
            state = {}
        matches = [(output, level, entry) for output, level, entry in layer_entries(state)
                   if entry.get('namespace') == LAYER_NAMESPACE]
        if len(matches) == 1:
            output, level, entry = matches[0]
            try:
                geometry = tuple(int(entry[key]) for key in ('x', 'y', 'w', 'h'))
                top_level = int(level.split()[0]) == 2
            except (KeyError, TypeError, ValueError):
                geometry, top_level = (), False
            if (output == session.output and top_level and
                    geometry == expected_box):
                return dict(output=output, level=level, namespace=LAYER_NAMESPACE,
                            box=list(geometry))
        time.sleep(.05)
    raise RuntimeError(
        'missing layer layout: expected exactly one Top layer surface '
        f'{LAYER_NAMESPACE!r} on {session.output} at {TOP_BOX} '
        f'(level 2, size {TOP_BOX[2] - TOP_BOX[0]}x{TOP_BOX[3] - TOP_BOX[1]}); '
        f'actual matches={matches!r}, layer tree={state!r}; '
        f'fixture log={session.out / "top-layer.log"}')


def patch_mean(image, point, radius=5):
    x, y = point
    return tuple(round(value) for value in ImageStat.Stat(
        image.crop((x - radius, y - radius, x + radius + 1, y + radius + 1))).mean[:3])


def close_color(actual, expected, tolerance):
    return max(abs(a - b) for a, b in zip(actual, expected)) <= tolerance


def is_probe_color(rgb):
    red, green, blue = rgb
    return red >= 210 and green <= 75 and blue >= 150


def color_count(image, box):
    crop = image.crop(box).convert('RGB')
    colors = crop.getcolors(crop.width * crop.height)
    return sum(count for count, rgb in colors if is_probe_color(rgb))


def receipt_events(session):
    text = (session.out / 'hyprland.log').read_text(errors='replace')
    events = []
    for line in text.splitlines():
        match = RECEIPT_RE.search(line)
        if match:
            events.append(dict(event=match[1], serial=int(match[2]), reason=match[3], line=line))
    return events

def sample_receipts(session):
    text = (session.out / 'hyprland.log').read_text(errors='replace')
    receipts = []
    for line in text.splitlines():
        match = SAMPLES_RE.search(line)
        if match:
            pixels = tuple(tuple(map(int, value.split(','))) for value in match.groups()[1:])
            receipts.append(dict(serial=int(match[1]), pixels=pixels, line=line))
    return receipts


def wait_for_sample_receipt(session, serial):
    def ready():
        rows = [row for row in sample_receipts(session) if row['serial'] == serial]
        return rows if rows else None
    try:
        rows = evidence.until(ready, session.hypr)
    except RuntimeError as error:
        raise RuntimeError(('missing same-frame probe sample receipt', serial,
                            sample_receipts(session))) from error
    require(len(rows) == 1, ('duplicate same-frame probe sample receipts', serial, rows))
    return rows[0]


def wait_for_terminal_receipt(session, expected_event):
    def ready():
        events = receipt_events(session)
        if any(row['event'] in ('draw', 'physical-denied') for row in events):
            return events
        return None
    try:
        return evidence.until(ready, session.hypr)
    except RuntimeError as error:
        raise RuntimeError(('missing probe terminal receipt', expected_event, receipt_events(session))) from error


def require_trace(events, expected_event, expected_reason):
    event_names = [row['event'] for row in events]
    terminal = [row for row in events if row['event'] in ('draw', 'physical-denied')]
    require(len(terminal) == 1 and terminal[0]['event'] == expected_event and
            terminal[0]['reason'] == expected_reason,
            ('probe terminal receipt mismatch', expected_event, expected_reason, events))
    terminal_serial = terminal[0]['serial']
    require(terminal_serial > 0, ('probe did not report a physical serial', terminal[0]))
    for name in ('anchor', 'collection', 'sealed'):
        rows = [row for row in events if row['event'] == name]
        require(len(rows) == 1 and rows[0]['serial'] == terminal_serial,
                ('probe receipt chain did not identify one post-windows frame', name,
                 terminal_serial, rows, events))
    require('armed' in event_names, ('probe arm receipt missing', events))
    forbidden = {'collection-denied', 'anchor-denied'}
    if expected_event == 'draw':
        forbidden.add('physical-denied')
    else:
        forbidden.add('draw')
    require(not any(row['event'] in forbidden for row in events),
            ('unexpected receipt in one-shot probe trace', forbidden, events))
    return terminal_serial


def prepare_scene(session):
    monitor = session.monitor()
    revocation.require((monitor['width'], monitor['height'], monitor['scale']) == (1280, 960, 1),
                       ('post-windows target coordinates require 1280x960 scale 1', monitor))
    session.hc('eval', 'hl.config({plugin={hyprimate={window={enabled=false},workspace={enabled=false}}}})')
    session.hc('eval', 'hl.animation({leaf="windowsIn",enabled=false}); '
               'hl.animation({leaf="windowsMove",enabled=false}); '
               'hl.animation({leaf="workspacesIn",enabled=false}); '
               'hl.animation({leaf="fade",enabled=false})')
    layer_log = session.out / 'top-layer.log'
    session.layers = session.start(layer_log,
                                   [sys.executable, str(Path(__file__).resolve()), '--layers'])
    evidence.until(lambda: layer_log.exists() and '"ready": true' in
                   layer_log.read_text(errors='replace'), session.layers)
    layer_layout = wait_for_top_layout(session)

    session.send('open', TARGET_ID, width=BODY_BOX[2] - BODY_BOX[0],
                 height=BODY_BOX[3] - BODY_BOX[1], construction='light')
    marker = evidence.until(lambda: session.lookup(TARGET_ID), session.scene)
    session.move(marker, BODY_BOX[0], BODY_BOX[1])
    marker = evidence.until(
        lambda: (item := session.lookup(TARGET_ID)) and
        item['at'] == [BODY_BOX[0], BODY_BOX[1]] and
        item['size'] == [BODY_BOX[2] - BODY_BOX[0], BODY_BOX[3] - BODY_BOX[1]] and item,
        session.hypr)
    require(marker['title'] == TARGET_TITLE, ('wrong probe marker title', marker))
    protection = session.hc('getprop', 'address:' + marker['address'], 'no_screen_share')
    require(protection == 'false', ('marker must be an ordinary unprotected body', protection))
    return marker, layer_layout


def stable_baseline(session, name):
    """Wait for the private wallpaper and for the scene footprint to stop changing."""
    evidence.until(lambda: any(
        output == session.output and entry.get('namespace') == 'burn-evidence'
        for output, _, entry in layer_entries(read_layer_state(session))), session.hypr)
    previous = None
    unchanged_since = 0.0

    def stable():
        nonlocal previous, unchanged_since
        current = session.snap(name)
        footprint = current.crop(PROBE_BOX).tobytes()
        now = time.monotonic()
        if footprint != previous:
            previous = footprint
            unchanged_since = now
        return current if now - unchanged_since >= .25 else None

    return evidence.until(stable, session.hypr)


def verify(session, probe, wrong_binding):
    probe_loaded = False
    try:
        session.hc('plugin', 'load', str(probe))
        probe_loaded = True
        marker, layer_layout = prepare_scene(session)
        baseline = stable_baseline(session, 'baseline')
        body_rgb = patch_mean(baseline, BODY_SAMPLE)
        top_rgb = patch_mean(baseline, TOP_SAMPLE)
        outside_rgb = patch_mean(baseline, (330, 100))
        baseline_samples = dict(body=baseline.getpixel(BODY_SAMPLE),
                                top=baseline.getpixel(TOP_SAMPLE),
                                right=baseline.getpixel(RIGHT_SAMPLE))
        require(not color_count(baseline, PROBE_BOX),
                ('one-shot probe color existed before arming',
                 color_count(baseline, PROBE_BOX)))
        require(sum(abs(a - b) for a, b in zip(body_rgb, outside_rgb)) > 30,
                ('ordinary marker body is not visible at the body-only witness',
                 body_rgb, outside_rgb, marker))
        require(close_color(top_rgb, TOP_RGB, 25),
                ('Top layer strip is not visibly covering the body at its witness',
                 top_rgb, TOP_RGB, layer_layout))

        arm_call = ('assert(hl.plugin.post_windows_target_test.arm(' +
                    ('true' if wrong_binding else 'false') + '))')
        session.hc('eval', arm_call)
        expected_event = 'physical-denied' if wrong_binding else 'draw'
        initial_events = wait_for_terminal_receipt(session, expected_event)
        serial = require_trace(initial_events, expected_event,
                               'fixture-wrong-draw-binding' if wrong_binding else
                               'native-rect-dispatched')
        samples = wait_for_sample_receipt(session, serial)

        # The same-normal-frame sentinel proves the one-shot pixels before
        # requesting grim's exported framebuffer, which may be a later frame.
        first_export = session.snap('first-export')
        events = receipt_events(session)
        sample_pixels = dict(zip(('body', 'top', 'right'), samples['pixels']))
        export_probe_pixels = color_count(first_export, PROBE_BOX)
        require(export_probe_pixels == 0,
                ('first requested grim export unexpectedly contains probe color',
                 export_probe_pixels, serial, samples, events))
        receipt_path = session.out / 'probe-receipt.json'
        evidence.save(receipt_path, dict(serial=serial, expected=expected_event,
                                         events=events, initial_events=initial_events,
                                         same_frame_samples=samples,
                                         export_probe_color_pixels=export_probe_pixels))
        if wrong_binding:
            positive_probe = {name: rgb for name, rgb in sample_pixels.items()
                              if is_probe_color(rgb)}
            require(not positive_probe,
                    ('wrong draw binding produced a positive probe-color sample',
                     positive_probe, samples, events))
            require(close_color(sample_pixels['body'], baseline_samples['body'], 12) and
                    close_color(sample_pixels['top'], baseline_samples['top'], 12) and
                    close_color(sample_pixels['right'], baseline_samples['right'], 12),
                    ('wrong draw binding failed to preserve the ordinary body, Top strip, '
                     'or exposed scene sample', baseline_samples, sample_pixels, events))
            visual = dict(same_frame_samples=sample_pixels,
                          baseline_samples=baseline_samples,
                          export_probe_color_pixels=export_probe_pixels)
        else:
            require(close_color(sample_pixels['body'], PROBE_RGB, 24),
                    ('accepted same-frame probe did not paint above the ordinary body',
                     sample_pixels, PROBE_RGB, BODY_SAMPLE, events))
            require(close_color(sample_pixels['right'], PROBE_RGB, 24),
                    ('accepted same-frame probe did not paint the exposed right witness',
                     sample_pixels, PROBE_RGB, RIGHT_SAMPLE, events))
            require(close_color(sample_pixels['top'], baseline_samples['top'], 12) and
                    close_color(sample_pixels['top'], TOP_RGB, 25) and
                    not is_probe_color(sample_pixels['top']),
                    ('accepted same-frame probe violated the Top-layer overlap invariant',
                     sample_pixels, baseline_samples, TOP_RGB, layer_layout, events))
            visual = dict(same_frame_samples=sample_pixels,
                          baseline_samples=baseline_samples,
                          export_probe_color_pixels=export_probe_pixels)
        return dict(marker=marker, monitor=(1280, 960, 1), layer_layout=layer_layout,
                    wrong_binding=wrong_binding, receipt=receipt_path.name,
                    expected_serial=serial, visual=visual,
                    hyprland_version=json.loads(session.hc('-j', 'version')),
                    screenshots=['baseline.png', 'first-export.png'])
    finally:
        if probe_loaded and session.hypr.poll() is None:
            session.hc('plugin', 'unload', str(probe))


def verify_retained(session, probe, erase_mode=None):
    """Observe a re-acquired output, optionally comparing late-disable repair."""
    probe_loaded = False
    try:
        session.hc('plugin', 'load', str(probe))
        probe_loaded = True
        marker, layer_layout = prepare_scene(session)
        baseline = stable_baseline(session, 'retained-baseline')
        require(not color_count(baseline, PROBE_BOX),
                'marker color already exists before the retained seed')

        def commits():
            text = (session.out / 'hyprland.log').read_text(errors='replace')
            return [dict(serial=int(m[1]), buffer=m[2], out=int(m[3]), kind=m[4])
                    for m in RETAINED_COMMIT_RE.finditer(text)]
        if erase_mode:
            session.hc('eval', 'assert(hl.plugin.post_windows_target_test.arm(false,true,true,"baseline"))')
            try:
                baseline_rows = evidence.until(lambda: commits() or None, session.hypr)
            except RuntimeError as error:
                raise RuntimeError(('baseline output read or buffer-matched commit unavailable',
                                    receipt_events(session))) from error
            require(len(baseline_rows) == 1 and baseline_rows[0]['kind'] == 'baseline',
                    ('missing committed pre-seed output baseline', baseline_rows, receipt_events(session)))


        # Wait for a buffer-matched backend commit before each next step.
        # No screenshot/export is requested after seeding.
        for step in range(65):
            before = commits()
            suffix = f',"{erase_mode}"' if erase_mode else ''
            session.hc('eval', 'assert(hl.plugin.post_windows_target_test.arm(false,true,' +
                       ('true' if step == 0 else 'false') + suffix + '))')

            def next_commit():
                current = commits()
                return current if len(current) > len(before) else None

            try:
                rows = evidence.until(next_commit, session.hypr)
            except RuntimeError as error:
                raise RuntimeError(('missing buffer-matched output commit; an async backend may not '
                                    'expose its committed buffer at this event',
                                    step, receipt_events(session))) from error
            require(len(rows) == len(before) + 1,
                    ('unexpected retained commit count', before, rows))
            if step == 0:
                require(rows[-1]['kind'] == 'seed',
                        ('full-damage seed was not drawn, sampled and submitted', rows))
            if rows[-1]['kind'] == 'observed':
                break
        else:
            raise RuntimeError(('no seeded output was re-acquired with small disjoint actual damage',
                                commits(), receipt_events(session)))

        text = (session.out / 'hyprland.log').read_text(errors='replace')
        matches = list(RETAINED_RE.finditer(text))
        require(len(matches) == 1, ('expected one retained observation', len(matches)))
        match = matches[0]
        serial, seed = int(match[1]), int(match[2])
        buffer, out, main = match[3], int(match[4]), int(match[5])
        patch = tuple(map(int, match.groups()[5:9]))
        matching = int(match[10])
        require(serial == rows[-1]['serial'] and buffer == rows[-1]['buffer'] and
                out == rows[-1]['out'] and out != 0 and main != 0 and out != main and
                patch == (288, 98, 5, 5) and matching > 0,
                ('invalid acquired-output witness', match.group(), rows))
        seed_receipts = [row for row in rows if row['serial'] == seed]
        require(len(seed_receipts) == 1 and seed_receipts[0]['kind'] == 'seed' and
                seed_receipts[0]['buffer'] == buffer and seed_receipts[0]['out'] == out and seed < serial,
                ('observed output was not the earlier submitted seed', seed, buffer, rows))
        events = receipt_events(session)
        for event, expected_serial in (('draw', seed), ('sampled', seed),
                                       ('retained-observed', serial)):
            require(any(row['event'] == event and row['serial'] == expected_serial for row in events),
                    ('missing retained receipt', event, expected_serial, events))

        damages = {'damage': [], 'final_damage': []}
        for item in RETAINED_DAMAGE_RE.finditer(text):
            if int(item[2]) == serial:
                damages['final_damage' if item[1] else 'damage'].append(
                    tuple(map(int, item.groups()[2:])))
        px, py, pw, ph = patch
        for name, boxes in damages.items():
            if name == 'damage':
                require(boxes, ('empty actual damage', damages))
            require(all(x2 <= px or x1 >= px + pw or y2 <= py or y1 >= py + ph
                        for x1, y1, x2, y2 in boxes),
                    ('captured damage intersects marker patch', name, boxes, patch))
        boxes = damages['damage']
        require(max(x2 for _, _, x2, _ in boxes) - min(x1 for x1, _, _, _ in boxes) <= 128 and
                max(y2 for _, _, _, y2 in boxes) - min(y1 for _, y1, _, _ in boxes) <= 128,
                ('actual damage is not small', boxes))
        erase = None
        if erase_mode:
            baseline_serial = baseline_rows[0]['serial']
            matches = list(ERASE_RESULT_RE.finditer(text))
            require(len(matches) == 1, ('missing same-submission post-copy result', matches, events))
            item = matches[0]
            values = dict(serial=int(item[1]), baseline_serial=int(item[2]), buffer=item[3],
                          out=int(item[4]), mode=item[5], pixels=int(item[6]),
                          retained_equal=int(item[7]), baseline_equal=int(item[8]), marker=int(item[9]),
                          before_marker=int(item[10]), baseline_marker=int(item[11]),
                          client_marker=int(item[12]), backdrop_marker=int(item[13]))
            require(values['serial'] == serial and values['baseline_serial'] == baseline_serial and
                    baseline_serial < seed < serial and values['buffer'] == buffer and
                    values['out'] == out and values['mode'] == erase_mode and
                    values['pixels'] == 180 * 90,
                    ('post-copy read did not match acquired and committed output', values, rows))
            require(values['before_marker'] > 0 and values['client_marker'] == 100 and
                    values['backdrop_marker'] == 25 and values['baseline_marker'] == 0,
                    ('pre-seed baseline or retained client/backdrop markers invalid', values))
            if erase_mode == 'repair':
                require(values['baseline_equal'] == values['pixels'] and values['marker'] == 0,
                        ('repaired output differs from pre-seed output footprint', values))
            else:
                require(values['retained_equal'] == values['pixels'] and values['marker'] > 0,
                        ('no-repair output did not preserve retained footprint', values))

            def pipeline_damage(for_serial):
                result = {'damage': [], 'final_damage': []}
                for entry in ERASE_DAMAGE_RE.finditer(text):
                    if int(entry[2]) == for_serial:
                        result['final_damage' if entry[1] else 'damage'].append(
                            tuple(map(int, entry.groups()[2:])))
                return result

            def covers(boxes):
                return all(any(x1 <= x < x2 and y1 <= y < y2
                               for x1, y1, x2, y2 in boxes)
                           for y in range(PROBE_BOX[1], PROBE_BOX[3])
                           for x in range(PROBE_BOX[0], PROBE_BOX[2]))

            baseline_damage = pipeline_damage(baseline_serial)
            actual_damage = pipeline_damage(serial)
            require(actual_damage['damage'], ('missing actual pipeline damage', actual_damage))
            require(all(covers(boxes) for boxes in baseline_damage.values()),
                    ('baseline pass did not repaint the whole footprint', baseline_damage))
            for name, boxes in damages.items():
                x, y, x2, y2 = PROBE_BOX
                require(all(bx2 <= x or bx1 >= x2 or by2 <= y or by1 >= y2
                            for bx1, by1, bx2, by2 in boxes),
                        ('pre-disable damage intersects original footprint', name, boxes))
            if erase_mode == 'repair':
                require(all(covers(boxes) for boxes in actual_damage.values()),
                        ('actual pass damage or final damage omitted footprint', actual_damage))
            else:
                x, y, x2, y2 = PROBE_BOX
                require(all(bx2 <= x or bx1 >= x2 or by2 <= y or by1 >= y2
                            for boxes in actual_damage.values()
                            for bx1, by1, bx2, by2 in boxes),
                        ('no-repair pass unexpectedly covered footprint', actual_damage))
            expected = [('erase-pipeline', baseline_serial), ('erase-baseline', baseline_serial),
                        ('retained-commit', baseline_serial), ('draw', seed),
                        ('retained-observed', serial), ('erase-queued', serial),
                        ('erase-pipeline', serial), ('erase-post', serial), ('retained-commit', serial)]
            positions = []
            for name, number in expected:
                found = [index for index, row in enumerate(events)
                         if row['event'] == name and row['serial'] == number]
                require(len(found) == 1, ('missing or duplicate chronological receipt', name, number, events))
                positions.append(found[0])
            require(positions == sorted(positions) and len(set(positions)) == len(positions),
                    ('erase receipts are out of order', expected, positions))
            erase = dict(**values, footprint=PROBE_BOX, baseline_damage=baseline_damage,
                         actual_damage=actual_damage, tolerance_per_rgb_channel=2)
        result = dict(marker=marker, layer_layout=layer_layout,
                      observation=dict(serial=serial, seed_serial=seed, buffer=buffer,
                                       out_framebuffer=out, main_framebuffer=main,
                                       patch=patch, matching_pixels=matching, **damages),
                      commits=rows, events=events,
                      scope='Observation only; no revocation, export, mirror or presentation proof.',
                      hyprland_version=json.loads(session.hc('-j', 'version')),
                      screenshots=['retained-baseline.png'])
        if erase:
            result['erase'] = erase
            result['scope'] = ('Synthetic late disable in one normal acquired output submission; '
                               'not export, mirror, real revocation, or presentation.')
        evidence.save(session.out / 'retained-receipt.json', result)
        return result
    finally:
        if probe_loaded and session.hypr.poll() is None:
            session.hc('plugin', 'unload', str(probe))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('output', nargs='?', type=Path)
    parser.add_argument('--plugin', type=lambda path: Path(path).resolve(strict=True))
    parser.add_argument('--probe', type=lambda path: Path(path).resolve(strict=True))
    parser.add_argument('--render-node', type=lambda path: Path(path).resolve(strict=True))
    parser.add_argument('--retained-footprint', action='store_true',
                        help='also observe a seeded, re-acquired output outside actual damage '
                             '(not a revocation or export test)')
    parser.add_argument('--retained-erase', action='store_true',
                        help='compare late synthetic disable with and without same-submission repair '
                             'in separate private sessions (no export or presentation claim)')
    parser.add_argument('--layers', action='store_true')
    args = parser.parse_args()
    if args.layers:
        paint_top_strip()
        return
    if not all((args.output, args.plugin, args.probe)):
        parser.error('output, --plugin and --probe are required')
    output = args.output.resolve()
    args.render_node = evidence.resolve_render_node(args.render_node)
    if not args.render_node.is_char_device():
        parser.error('render-node must be a DRM character device')
    if output.exists():
        parser.error(f'evidence directory already exists: {output}')
    output.parent.mkdir(parents=True, exist_ok=True)

    accepted = evidence.session_run(
        output / 'accepted', args.plugin, args.render_node, 'native',
        lambda session: verify(session, args.probe, False), compute=False)
    wrong_binding = evidence.session_run(
        output / 'wrong-binding', args.plugin, args.render_node, 'native',
        lambda session: verify(session, args.probe, True), compute=False)
    result = dict(accepted=accepted, wrong_binding=wrong_binding,
                  plugin_sha256=evidence.construction.digest(args.plugin),
                  probe_sha256=evidence.construction.digest(args.probe),
                  expected_probe_box=PROBE_BOX, ordinary_body_box=BODY_BOX,
                  top_layer_box=TOP_BOX)
    if args.retained_footprint:
        result['retained_footprint'] = evidence.session_run(
            output / 'retained-footprint', args.plugin, args.render_node, 'native',
            lambda session: verify_retained(session, args.probe), compute=False)
    if args.retained_erase:
        for mode in ('no-repair', 'repair'):
            result['retained_erase_' + mode.replace('-', '_')] = evidence.session_run(
                output / ('retained-erase-' + mode), args.plugin, args.render_node, 'native',
                lambda session, mode=mode: verify_retained(session, args.probe, mode), compute=False)
    evidence.save(output / 'observations.json', result)
    print(f'Post-windows target evidence written to {output}', flush=True)


if __name__ == '__main__':
    main()

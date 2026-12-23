#!/usr/bin/env python3
"""Collect matched, draw-bounded stock compositor timing diagnostics.

Open, Move, Resize, and Close use one fixture with interleaved native/native
controls and native/package observations. Styles: burn and construction (all
phases) and liquid (Open/Move/Close, current fixed-close manifest). Results are
diagnostic, not qualification. --diagnostic-short lowers sample/cycle gates so
only the profiled inner measurement is <=1000 ms (setup/settle wall time is
unchanged) and is explicitly non-qualification.
Liquid adds measured acquisition/retirement to output spans; neither is full-frame latency.
"""
import argparse
from contextlib import contextmanager, nullcontext
import fcntl
import json
import os
from pathlib import Path
import socket
import sys
import time
import re

import compute_evidence as evidence
from cube_package_evidence import configure
from liquid_package_bench import GEOMETRY, GROUPS, geometry
from smoke_package_bench import monitor_evidence
from workspace_package_bench import MIN_PAIRS, MIN_SAMPLES, compare as compare_timing
from construction_motion_evidence import HeldPointer, peer


DROPS = ('preempted', 'unmatched', 'non_normal', 'context', 'clock', 'removed')
METRICS = ('wall_ns', 'thread_cpu_ns', 'terminal_finish_wall_ns', 'cadence_ns')
MOVE_TARGET = (420, 340)
RESIZED_SIZE = (690, 385)
MOTION_STEPS = 60
LIQUID_PHASES = ('open', 'move', 'close')
SHORT_MIN_SAMPLES = 8
# Liquid Move trajectory (fractions of duration_ms), identical on both routes:
# translate to MOVE_TARGET, hold there, then release back to the start.
LIQUID_MOVE_SEGMENTS = (('translate', .4), ('hold', .2), ('release', .4))


def configure_route(session, style, manifest, route, phase, duration_ms):
    package = route == 'package'
    movement = phase in ('move', 'resize')
    settings = []
    parameters = (',effect_parameters=' + json.dumps(json.dumps({'natural_timing': False}))
                  if style == 'liquid' and package else '')
    # Match the Liquid evidence fixture's edge choices on both routes.
    liquid_suffix = {'open': ',backend="native",default_animation_edge="bottom"',
                     'close': ',backend="native",side="auto",splash=true'} if style == 'liquid' else {}
    for event in ('open', 'close'):
        active = event == phase
        selection = ('effect=' + json.dumps(str(manifest)) + ',effect_duration=' + str(duration_ms) + parameters
                     if package and active else 'effect=""')
        settings.append(event + '={enabled=' + str(active).lower() + ',' + selection +
                        ',options={' + style + '={duration=' + str(duration_ms) +
                        liquid_suffix.get(event, '') + '}}}')
    for event in ('move', 'resize'):
        active = event == phase
        selection = ('effect=' + json.dumps(str(manifest)) + ',effect_duration=' + str(duration_ms) + parameters
                     if package and active else 'effect=""')
        settings.append(event + '={' + selection + '}')
    if movement and style == 'liquid':
        movement_settings = 'movement={enabled=true,options={liquid={backend="native"}}}'
    elif movement:
        movement_settings = 'movement={enabled=true,options={construction={variant="crew_carry"}}}'
    else:
        movement_settings = 'movement={enabled=false}'
    configure(session, 'workspace={enabled=false},window={enabled=true,style=' + json.dumps(style) +
              ',' + movement_settings + ',' + ','.join(settings) + '}')
    session.hc('eval', 'hl.config({decoration={blur={enabled=false},shadow={enabled=false}}})')
    session.hc('eval', 'hl.animation({leaf="windowsMove",enabled=false}); '
               'hl.animation({leaf="fade",enabled=false})')
    style_value = json.loads(session.hc('-j', 'getoption', 'plugin:hyprimate:window:style'))
    if style_value.get('str', '') != style:
        raise RuntimeError(('window style setting did not stick', style, style_value))
    expected_effect = str(manifest) if package else ''
    key = phase + ':effect'
    value = json.loads(session.hc('-j', 'getoption', 'plugin:hyprimate:window:' + key))
    if value.get('str', '') != expected_effect:
        raise RuntimeError(('window effect setting did not stick', key, expected_effect, value))
    for event in ('open', 'close'):
        value = json.loads(session.hc('-j', 'getoption', 'plugin:hyprimate:window:' + event + ':enabled'))
        if value.get('int', value.get('bool')) != (event == phase):
            raise RuntimeError(('phase enable setting did not stick', event, value))
    if movement:
        value = json.loads(session.hc('-j', 'getoption', 'plugin:hyprimate:window:movement:enabled'))
        if value.get('int', value.get('bool')) not in (1, True):
            raise RuntimeError(('movement is not enabled', value))
        if style != 'liquid':
            value = json.loads(session.hc('-j', 'getoption',
                                          'plugin:hyprimate:window:movement:options:construction:variant'))
            if value.get('str') != 'crew_carry':
                raise RuntimeError(('Construction movement variant did not stick', value))
        if package:
            key = phase + ':effect_duration'
            value = json.loads(session.hc('-j', 'getoption', 'plugin:hyprimate:window:' + key))
            if value.get('int', value.get('float')) != duration_ms:
                raise RuntimeError(('movement duration not applied', key, duration_ms, value))
    else:
        key = phase + ':options:' + style + ':duration'
        value = json.loads(session.hc('-j', 'getoption', 'plugin:hyprimate:window:' + key))
        if value.get('int', value.get('float')) != duration_ms:
            raise RuntimeError(('duration not applied', key, duration_ms, value))
        if package:
            key = phase + ':effect_duration'
            value = json.loads(session.hc('-j', 'getoption', 'plugin:hyprimate:window:' + key))
            if value.get('int', value.get('float')) != duration_ms:
                raise RuntimeError(('duration not applied', key, duration_ms, value))
    if style == 'liquid' and package:
        value = session.hc('getoption', 'plugin:hyprimate:window:' + phase + ':effect_parameters')
        encoded = next((line.removeprefix('str: ') for line in value.splitlines()
                        if line.startswith('str: ')), 'null')
        if json.loads(encoded) != {'natural_timing': False}:
            raise RuntimeError(('duration-based Liquid timing not applied', value))
    blur = json.loads(session.hc('-j', 'getoption', 'decoration:blur:enabled'))
    if blur.get('int', blur.get('bool')) not in (0, False):
        raise RuntimeError(('blur is not disabled', blur))


def motion_sweep(session, client, phase, duration_ms, request_ns):
    selector = json.dumps('address:' + client['address'])
    if phase == 'move':
        starts, targets = tuple(client['at']), MOVE_TARGET
    else:
        starts, targets = tuple(client['size']), RESIZED_SIZE
    steps = []
    for index in range(1, MOTION_STEPS + 1):
        scheduled_ns = request_ns + duration_ms * 1_000_000 * index // MOTION_STEPS
        time.sleep(max(0, (scheduled_ns - time.monotonic_ns()) / 1e9))
        values = tuple(round(a + (b - a) * index / MOTION_STEPS) for a, b in zip(starts, targets))
        before_ns = time.monotonic_ns()
        if phase == 'move':
            command = (f'assert(hl.dispatch(hl.dsp.window.move({{x={values[0]},y={values[1]},'
                       f'relative=false,window={selector}}})).ok)')
        else:
            command = (f'assert(hl.dispatch(hl.dsp.window.resize({{x={values[0]},y={values[1]},'
                       f'relative=false,window={selector}}})).ok)')
        session.hc('eval', command)
        steps.append({'index': index, 'scheduled_monotonic_ns': scheduled_ns,
                      'request_monotonic_ns': before_ns, 'reply_monotonic_ns': time.monotonic_ns(),
                      'geometry_value': list(values)})
    return steps


@contextmanager
def liquid_pointer(session, client):
    session.hc('eval', 'hl.unbind("mouse:272"); '
               'hl.bind("mouse:272",hl.dsp.window.drag(),{mouse=true})')
    monitor = monitor_evidence(session)
    extent = tuple(round(monitor[key] / monitor['scale'])
                   for key in ('physical_width', 'physical_height'))
    with socket.socket(socket.AF_UNIX, socket.SOCK_STREAM) as connection:
        peer(connection, Path(session.env['XDG_RUNTIME_DIR']) / session.env['WAYLAND_DISPLAY'],
             session.hypr.pid)
        pointer = HeldPointer(connection, extent, [])
        try:
            pointer.connect()
            pointer.move(tuple(value + 30 for value in client['at']))
            time.sleep(.08)
            yield pointer
        finally:
            pointer.close()


def liquid_motion_trajectory(pointer, client, duration_ms, request_ns):
    """Matched translate/hold/release sweep for Liquid Move on both routes.

    Segment fractions are LIQUID_MOVE_SEGMENTS of duration_ms: the fixture is
    moved by one verified held virtual pointer in MOTION_STEPS increments to
    MOVE_TARGET, held there, then returned before releasing the button. This
    avoids per-step hyprctl launches stretching the workload on software Mesa.
    """
    start, target = tuple(client['at']), MOVE_TARGET
    segments = (('translate', start, target), ('hold', target, target),
                ('release', target, start))
    fractions = dict(LIQUID_MOVE_SEGMENTS)
    steps = []
    cursor_ns = request_ns

    def dispatch(values):
        before_ns = time.monotonic_ns()
        pointer.move(tuple(value + 30 for value in values))
        return before_ns, time.monotonic_ns()

    pointer.button(True)
    for label, seg_start, seg_target in segments:
        end_ns = cursor_ns + int(round(duration_ms * 1_000_000 * fractions[label]))
        if label == 'hold':
            before_ns = time.monotonic_ns()
            time.sleep(max(0, (end_ns - before_ns) / 1e9))
            steps.append({'segment': label, 'index': 0,
                          'scheduled_monotonic_ns': cursor_ns,
                          'request_monotonic_ns': before_ns,
                          'submitted_monotonic_ns': time.monotonic_ns(),
                          'geometry_value': list(seg_target)})
        else:
            for index in range(1, MOTION_STEPS + 1):
                scheduled_ns = cursor_ns + (end_ns - cursor_ns) * index // MOTION_STEPS
                time.sleep(max(0, (scheduled_ns - time.monotonic_ns()) / 1e9))
                values = tuple(round(a + (b - a) * index / MOTION_STEPS)
                               for a, b in zip(seg_start, seg_target))
                before_ns, reply_ns = dispatch(values)
                steps.append({'segment': label, 'index': index,
                              'scheduled_monotonic_ns': scheduled_ns,
                              'request_monotonic_ns': before_ns,
                              'submitted_monotonic_ns': reply_ns,
                              'geometry_value': list(values)})
        cursor_ns = end_ns
    pointer.button(False)
    return steps


def run_motion(session, style, client, phase, duration_ms, request_ns, pointer):
    if style == 'liquid' and phase == 'move':
        return liquid_motion_trajectory(pointer, client, duration_ms, request_ns)
    return motion_sweep(session, client, phase, duration_ms, request_ns)


def centered_candidate(session):
    """Exact integer center of the fixture in the measured logical monitor.

    Derived from monitor evidence measured in this session (not a hardcoded
    monitor center); raises when no exact center exists so Close equivalence
    fails closed instead of being assumed.
    """
    monitor = monitor_evidence(session)
    width, height, scale = (monitor.get('logical_width'), monitor.get('logical_height'),
                            monitor.get('scale'))
    size = GEOMETRY['size']
    if (width is None or height is None or scale != 1
            or not float(width).is_integer() or not float(height).is_integer()
            or int(width) < size[0] or int(height) < size[1]
            or (int(width) - size[0]) % 2 or (int(height) - size[1]) % 2):
        raise RuntimeError(('centered close equivalence unavailable: measured monitor '
                            'has no exact integer center for the fixture', monitor))
    return {'at': [(int(width) - size[0]) // 2, (int(height) - size[1]) // 2],
            'size': list(size)}, monitor


def place_at_centered_candidate(session, ident, candidate):
    client = session.lookup(ident)
    if not client:
        raise RuntimeError(('centered close source client missing before placement', ident))
    session.move(client, candidate['at'][0], candidate['at'][1])
    time.sleep(1.0)
    actual = geometry(session.lookup(ident))
    if actual != candidate:
        raise RuntimeError(('centered close source geometry mismatch', actual, candidate))
    return actual


# Opt-in Liquid timing trace (HYPRIMATE_LIQUID_TIMING_TRACE=1): first successful
# physical guarded QUEUED submission per fadeout. Boxes are comma-separated
# emitted doubles with no spaces; revision is the pose receipt revision
# (native 0), not GPU completion.
LIQUID_CLOSE_RECEIPT = re.compile(
    r'liquid-bench-close route=(native|package) monitor=(\d+) fadeout=(\d+) '
    r'revision=(\d+) scale=(\S+) '
    r'source=([-\d.eE+]+),([-\d.eE+]+),([-\d.eE+]+),([-\d.eE+]+) '
    r'presentation=([-\d.eE+]+),([-\d.eE+]+),([-\d.eE+]+),([-\d.eE+]+) '
    r'native_box=([-\d.eE+]+),([-\d.eE+]+),([-\d.eE+]+),([-\d.eE+]+)')


# Terminal boundary (LiquidTraceCompletion): emitted after full end teardown,
# with the OutsideOutputScope retire interval recorded before teardown.
LIQUID_BENCH_END = re.compile(
    r'liquid-bench-end style=(\d+) monitor=(\d+) handle=(\d+):(\d+) '
    r'phase=(mapped|close) monotonic_ns=(\d+)')


def equivalent_device_boxes(source, presentation):
    # Half a physical pixel is visually equivalent; raw doubles remain evidence.
    return all(abs(a - b) <= 0.5 for a, b in zip(source, presentation, strict=True))


def parse_liquid_bench_end(log_text):
    receipts = []
    for line in log_text.splitlines():
        match = LIQUID_BENCH_END.search(line)
        if not match:
            continue
        receipts.append({'style': int(match.group(1)), 'monitor': int(match.group(2)),
                         'handle_index': int(match.group(3)),
                         'handle_generation': int(match.group(4)),
                         'phase': match.group(5), 'monotonic_ns': int(match.group(6)),
                         'line': line})
    return receipts


def parse_liquid_close_receipts(log_text):
    receipts = []
    for line in log_text.splitlines():
        match = LIQUID_CLOSE_RECEIPT.search(line)
        if not match:
            continue

        def box(first_group):
            return [float(match.group(first_group + offset)) for offset in range(4)]

        receipts.append({'route': match.group(1), 'monitor': int(match.group(2)),
                         'fadeout': int(match.group(3)), 'revision': int(match.group(4)),
                         'scale': float(match.group(5)), 'source': box(6),
                         'presentation': box(10), 'native_box': box(14),
                         'line': line})
    return receipts


def trial(session, style, manifest, route, phase, warmup, duration_ms, out,
          min_samples=MIN_SAMPLES):
    configure_route(session, style, manifest, route, phase, duration_ms)
    settle = max(4.5, duration_ms / 1000 + 3.0)
    open_settle = 1.0 if phase in ('close', 'move', 'resize') else settle
    time.sleep(open_settle)
    session.hc('dismissnotify', '-1')
    ident = 'window-package-bench'
    warmup_geometry = []
    for _ in range(warmup):
        client = session.open(ident)
        time.sleep(open_settle)
        actual = geometry(session.lookup(ident))
        warmup_geometry.append(actual)
        if actual != GEOMETRY:
            raise RuntimeError(('warmup geometry mismatch', actual, GEOMETRY))
        if phase in ('move', 'resize'):
            with (liquid_pointer(session, client) if style == 'liquid' and phase == 'move'
                  else nullcontext(None)) as pointer:
                run_motion(session, style, client, phase, duration_ms, time.monotonic_ns(), pointer)
            time.sleep(settle)
            session.close(ident)
            time.sleep(settle)
        elif phase == 'close':
            session.close(ident)
            time.sleep(settle)
        else:
            time.sleep(settle)
            session.close(ident)
            time.sleep(settle)
    client = None
    close_source_geometry = None
    centered = None
    if phase in ('close', 'move', 'resize'):
        client = session.open(ident)
        time.sleep(open_settle)
        if style == 'liquid' and phase == 'close':
            centered, _measured_monitor = centered_candidate(session)
            close_source_geometry = place_at_centered_candidate(session, ident, centered)
        else:
            actual = geometry(session.lookup(ident))
            if actual != GEOMETRY:
                raise RuntimeError(('source geometry mismatch', phase, actual, GEOMETRY))
            close_source_geometry = actual
    log_start = session.instance_log.stat().st_size
    stderr_log = session.out / 'hyprland.log'
    stderr_start = stderr_log.stat().st_size
    motion_input = (liquid_pointer(session, client)
                    if style == 'liquid' and phase == 'move' else nullcontext(None))
    with motion_input as pointer:
        session.hc('hyprimate:profile', 'start')
        request_ns = time.monotonic_ns()
        motion_steps = []
        if phase == 'open':
            session.send('open', ident, width=440, height=300, construction='light')
        elif phase == 'close':
            session.send('close', ident)
        else:
            motion_steps = run_motion(session, style, client, phase, duration_ms, request_ns, pointer)
        time.sleep(max(0, request_ns / 1e9 + settle - time.monotonic()))
        report = json.loads(session.hc('hyprimate:profile', 'stop'))
        stopped_ns = time.monotonic_ns()
    profile_path = out / 'profile.json'
    evidence.save(profile_path, report)
    client = session.lookup(ident)
    actual = geometry(client)
    if phase == 'open':
        expected = GEOMETRY
    elif phase == 'move':
        # Liquid release returns to the measured start; Construction ends at the target.
        expected = GEOMETRY if style == 'liquid' else {'at': list(MOVE_TARGET),
                                                        'size': GEOMETRY['size']}
    else:
        expected = None
    if phase == 'resize':
        if actual is None or actual.get('size') != list(RESIZED_SIZE):
            raise RuntimeError(('measured resize size mismatch', phase, actual,
                                list(RESIZED_SIZE)))
    elif actual != expected:
        raise RuntimeError(('measured client state mismatch', phase, actual, expected))
    with session.instance_log.open(errors='replace') as stream:
        stream.seek(log_start)
        log = stream.read()
    stderr = ''
    if style == 'liquid' or (phase == 'close' and route == 'package'):
        with stderr_log.open('rb') as stream:
            stream.seek(stderr_start)
            stderr = stream.read().decode(errors='replace')
    fallback_log = log + '\n' + stderr if style == 'liquid' else log
    fallback = [line for line in fallback_log.splitlines() if 'fallback' in line.lower()]
    if fallback:
        raise RuntimeError(('fallback during measured transition', fallback))
    if any(report.get(key, 0) for key in ('dropped_style_samples', 'dropped_monitor_samples',
                                          'dropped_frame_aggregates')):
        raise RuntimeError('profiler dropped observations')
    key = style if route == 'native' else 'shader'
    operation = 'close' if phase == 'close' else 'shared'
    rows = [row for row in report.get('styles', []) if row.get('domain') == 'window'
            and row.get('style') == key and row.get('operation') == operation]
    others = [row for row in report.get('styles', []) if row.get('domain') == 'window'
              and row.get('style') in (style, 'shader') and row.get('style') != key
              and row.get('drawn_frames', 0)]
    if len(rows) != 1 or rows[0].get('drawn_frames', 0) < min_samples or others:
        raise RuntimeError(('incorrect or insufficient transition draws', phase, key, rows, others))
    row = rows[0]
    first, last = row.get('first_draw_monotonic_ns'), row.get('last_draw_monotonic_ns')
    ground = [item for item in report.get('styles', []) if item.get('domain') == 'window'
              and item.get('style') == 'burn' and item.get('operation') == 'ground']
    if not isinstance(first, int) or not isinstance(last, int) or not request_ns <= first < last < stopped_ns:
        raise RuntimeError(('missing or invalid draw boundaries', phase, first, last, request_ns, stopped_ns))
    receipts = {'draw': [], 'promoted': [], 'cost': []}
    if phase == 'close' and route == 'package':
        for line in stderr.splitlines():
            for name, marker in (('draw', 'continuation draw placement=post_windows '),
                                 ('draw', 'continuation draw placement=post_wallpaper '),
                                 ('promoted', 'continuation result promoted ')):
                if marker in line:
                    fields = dict(re.findall(r'(\w+)=(\d+)', line))
                    if 'monotonic_ns' in fields:
                        receipts[name].append({'fields': fields, 'line': line})
            if 'continuation cost ' in line:
                fields = dict(re.findall(r'(\w+)=(\w+)', line))
                if (all(key in fields for key in ('stage', 'submission', 'output', 'monotonic_ns',
                                                   'cpu_ns', 'wall_ns'))
                        and all(fields[key].isdigit() for key in ('submission', 'output', 'monotonic_ns',
                                                                  'cpu_ns', 'wall_ns'))):
                    receipts['cost'].append({'fields': fields, 'line': line})
    close_equivalence = None
    if style == 'liquid' and phase == 'close':
        # Centered-candidate evidence is required, never assumed: the measured
        # source geometry must equal the candidate derived from the measured
        # monitor, on both routes, with a drawn close row and no fallback.
        # Liquid has no L4 screen continuation producer, so the burn/construction
        # continuation draw/promotion receipts are NOT required (or used) here.
        # Final presentation equality awaits the parent-supplied opt-in
        # native/package close geometry receipt (native_box, source_device,
        # presentation, owner tick): when its log schema lands, this gate must
        # additionally require parsed source_device == presentation on both
        # routes before any centered Close number is admitted.
        if close_source_geometry is None or close_source_geometry != centered:
            raise RuntimeError(('centered close equivalence unavailable: measured source '
                                'geometry is not the centered candidate',
                                close_source_geometry, centered))
        close_equivalence = {
            'candidate': centered, 'source_geometry_measured': close_source_geometry,
            'monitor': monitor_evidence(session),
            'presentation_receipt': None,
            'basis': 'candidate placement is a heuristic fixture setup only (exact integer '
                     'center of the measured monitor logical box at scale 1; measured client '
                     'source must equal it on both routes); equivalence proof is the emitted '
                     'liquid-bench-close receipt requiring source/presentation within half a device pixel '
                     'on both routes (source extents include border and are NOT compared to '
                     'the 440x300 client box); both routes also require a drawn close row '
                     '(route-exclusive, >= min_samples) and no fallback lines',
            'limitation': 'candidate center is derived from the measured monitor logical '
                          'box and verified against the measured client source geometry '
                          '(heuristic placement only); presentation proof comes from the '
                          'liquid-bench-close receipt (source/presentation/native_box '
                          'emitted doubles); continuation receipts are irrelevant to '
                          'Liquid and not used; receipt revision is the pose receipt '
                          'revision (native 0), not GPU completion'}
    timing = report.get('output_timing', {})
    if not timing.get('enabled') or any(timing.get('drops', {}).get(name, 0) for name in DROPS):
        raise RuntimeError(('output timing unavailable or dropped', timing))
    monitors = timing.get('monitors', [])
    if len(monitors) != 1 or not isinstance(monitors[0].get('frames'), list):
        raise RuntimeError(('expected one output with raw timestamped frame samples', monitors))
    frames = monitors[0]['frames']
    if not frames or any(not all(isinstance(frame.get(k), int) and frame[k] >= 0
                                 for k in ('end_monotonic_ns', 'wall_ns', 'thread_cpu_ns',
                                           'terminal_finish_wall_ns')) for frame in frames):
        raise RuntimeError('invalid raw output timing samples')
    ends = [frame['end_monotonic_ns'] for frame in frames]
    if ends != sorted(set(ends)):
        raise RuntimeError('output frame timestamps are duplicate or unordered')
    if (timing.get('dropped_frames', 0) or monitors[0].get('dropped_frames', 0)
            or frames[0].get('start_monotonic_ns', ends[0] - frames[0]['wall_ns']) > first
            or ends[-1] < last):
        raise RuntimeError(('raw output samples do not cover draw boundaries', first, last, ends[0], ends[-1]))
    # Complete-path acquisition accounting (parent-owned profiler fields):
    # total_* spans run from before context/initial drain through the exact
    # post-restoration endpoint (end_monotonic_ns == start_monotonic_ns +
    # total_wall_ns, validated below); initial_finish_wall_ns is already
    # inside total_wall_ns and is never added again. Outside intervals are
    # outermost event/retire spans
    # wholly outside output timing, assigned once to the earliest subsequent
    # frame. No attribution beyond these measured intervals is invented.
    new_keys = ('start_monotonic_ns', 'total_wall_ns', 'total_thread_cpu_ns',
                'initial_finish_wall_ns')
    if any(k in frame for frame in frames for k in new_keys):
        if any(not all(isinstance(frame.get(k), int) and frame[k] >= 0 for k in new_keys)
               or frame['end_monotonic_ns'] != frame['start_monotonic_ns'] + frame['total_wall_ns']
               or frame['total_wall_ns'] < frame['wall_ns']
               or frame['total_thread_cpu_ns'] < frame['thread_cpu_ns']
               or frame['initial_finish_wall_ns'] > frame['total_wall_ns']
               for frame in frames):
            raise RuntimeError('invalid total/initial frame fields')
        total_ends = [frame['start_monotonic_ns'] + frame['total_wall_ns'] for frame in frames]
        total_starts = [frame['start_monotonic_ns'] for frame in frames]
        if (total_starts != sorted(total_starts)
                or any(total_ends[i] > total_starts[i + 1] for i in range(len(frames) - 1))):
            raise RuntimeError('total frame spans are unordered or overlapping')
    outside_dropped = timing.get('outside_dropped', 0)
    if outside_dropped:
        raise RuntimeError(('outside interval drops recorded', outside_dropped))
    outside_raw = timing.get('outside_intervals') or []
    if not isinstance(outside_raw, list) or any(
            not isinstance(iv, dict)
            or not isinstance(iv.get('monitor'), int) or iv['monitor'] < 0
            or not isinstance(iv.get('operation'), str) or not iv['operation']
            or not all(isinstance(iv.get(k), int) and iv[k] >= 0 for k in
                       ('start_monotonic_ns', 'end_monotonic_ns', 'wall_ns', 'thread_cpu_ns'))
            or iv['end_monotonic_ns'] < iv['start_monotonic_ns']
            or iv['wall_ns'] != iv['end_monotonic_ns'] - iv['start_monotonic_ns']
            for iv in outside_raw):
        raise RuntimeError(('invalid outside intervals', outside_raw))
    if any(outside_raw[i]['end_monotonic_ns'] > outside_raw[i + 1]['start_monotonic_ns']
           for i in range(len(outside_raw) - 1)):
        raise RuntimeError(('outside intervals are unordered or overlapping', outside_raw))
    frame_starts = [frame.get('start_monotonic_ns',
                               frame['end_monotonic_ns'] - frame['wall_ns']) for frame in frames]
    outside_assignments = []
    assigned_wall = [0] * len(frames)
    assigned_cpu = [0] * len(frames)
    relevant_start = relevant_end = None
    for index, iv in enumerate(outside_raw):
        iv_start, iv_end = iv['start_monotonic_ns'], iv['end_monotonic_ns']
        relevant = iv_end >= request_ns and iv_start <= stopped_ns
        if relevant:
            relevant_start = iv_start if relevant_start is None else min(relevant_start, iv_start)
            relevant_end = iv_end if relevant_end is None else max(relevant_end, iv_end)
        if any(iv_start < frame['end_monotonic_ns'] and iv_end > frame_starts[i]
               for i, frame in enumerate(frames)):
            raise RuntimeError(('outside interval overlaps an output frame span', iv))
        target = next((i for i, fstart in enumerate(frame_starts) if fstart >= iv_end), None)
        if target is None and relevant:
            raise RuntimeError(('relevant outside interval has no subsequent output frame', iv))
        if target is not None:
            assigned_wall[target] += iv['wall_ns']
            assigned_cpu[target] += iv['thread_cpu_ns']
        outside_assignments.append({'interval_index': index, 'frame_index': target,
                                    'relevant': relevant, 'interval': iv})
    enriched_frames = [dict(frame, assigned_outside_wall_ns=assigned_wall[i],
                            assigned_outside_thread_cpu_ns=assigned_cpu[i])
                       for i, frame in enumerate(frames)]
    outside_relevant_span = ({'start_monotonic_ns': relevant_start,
                              'end_monotonic_ns': relevant_end,
                              'count': sum(1 for a in outside_assignments if a['relevant'])}
                             if relevant_start is not None else None)
    liquid_close_receipts = []
    if style == 'liquid' and phase == 'close':
        liquid_close_receipts = parse_liquid_close_receipts(stderr)
        matching = [receipt for receipt in liquid_close_receipts if receipt['route'] == route]
        if not matching:
            raise RuntimeError(('liquid close geometry receipt unavailable: no route-matching '
                                'liquid-bench-close receipt in measured window',
                                route, len(liquid_close_receipts)))
        receipt = matching[0]
        if receipt['monitor'] != monitors[0].get('id'):
            raise RuntimeError(('liquid close geometry receipt monitor is not the current output',
                                receipt, monitors[0].get('id')))
        expected_scale = close_equivalence['monitor'].get('scale') if close_equivalence else None
        if expected_scale is not None and receipt['scale'] != float(expected_scale):
            raise RuntimeError(('liquid close geometry receipt scale differs from measured monitor',
                                receipt, expected_scale))
        if not equivalent_device_boxes(receipt['source'], receipt['presentation']):
            raise RuntimeError(('liquid close source/presentation mismatch in emitted doubles',
                                receipt))
        close_equivalence['presentation_receipt'] = receipt
        close_equivalence['maximum_geometry_delta_device_px'] = max(
            abs(a - b) for a, b in zip(receipt['source'], receipt['presentation'], strict=True))
        close_equivalence['geometry_tolerance_device_px'] = 0.5
        close_equivalence['geometry_receipts_in_window'] = len(liquid_close_receipts)
        close_equivalence['route_matching_receipts'] = len(matching)
    owner_end = None
    liquid_end_receipts = []
    liquid_end_by_handle = {}
    if style == 'liquid':
        liquid_end_receipts = parse_liquid_bench_end(stderr)
        expected_phase = 'close' if phase == 'close' else 'mapped'
        # Actual acquired handle kinds: native Liquid=0, package Shader=8.
        expected_style = 8 if route == 'package' else 0
        matching_end = [receipt for receipt in liquid_end_receipts
                        if receipt['style'] == expected_style and receipt['phase'] == expected_phase
                        and receipt['monitor'] == monitors[0].get('id')
                        and request_ns <= receipt['monotonic_ns'] <= stopped_ns]
        if not matching_end:
            raise RuntimeError(('liquid terminal boundary unavailable: no liquid-bench-end '
                                'receipt for phase', phase, expected_phase,
                                len(liquid_end_receipts)))
        # Mapped marker fires per completed end() teardown of a still-Mapped
        # handle (timeline completion or interrupt), keyed by
        # index:generation; take each handle's last stamp and use the latest
        # as owner_end. A handle going Mapped->Dying emits only close.
        for receipt in matching_end:
            handle = f"{receipt['handle_index']}:{receipt['handle_generation']}"
            liquid_end_by_handle[handle] = max(liquid_end_by_handle.get(handle, 0),
                                               receipt['monotonic_ns'])
        owner_end = max(liquid_end_by_handle.values())
    if session.lookup(ident):
        session.close(ident)
    return {'route': route, 'phase': phase, 'profile': str(profile_path), 'row': row,
            'monitor': monitor_evidence(session), 'output_monitor_id': monitors[0].get('id'),
            'output_frames': enriched_frames, 'output_timing_drops': timing.get('drops', {}),
            'outside_intervals': outside_raw, 'outside_assignments': outside_assignments,
            'outside_dropped': outside_dropped, 'outside_relevant_span': outside_relevant_span,
            'request_monotonic_ns': request_ns, 'profile_stop_reply_monotonic_ns': stopped_ns,
            'first_draw_monotonic_ns': first, 'last_draw_monotonic_ns': last,
            'draw_span_ms': (last - first) / 1e6, 'warmup_geometry': warmup_geometry,
            'geometry_after': actual, 'movement_steps': motion_steps, 'fallback_lines': fallback,
            'close_source_geometry': close_source_geometry, 'centered_candidate': centered,
            'close_equivalence': close_equivalence,
           'liquid_close_receipts': liquid_close_receipts,
           'owner_end_monotonic_ns': owner_end,
           'liquid_end_receipts': liquid_end_receipts,
           'liquid_end_by_handle': liquid_end_by_handle,
            'gpu_status': report.get('gpu_status'),
            'gpu_disjoint_events': report.get('gpu_disjoint_events'),
            'gpu_dropped_samples': report.get('gpu_dropped_samples'),
            'rejected_presentation_events': report.get('rejected_presentation_events'),
            'continuation_receipts': receipts, 'continuation_log': str(stderr_log),
            'continuation_log_start_byte': stderr_start,
            'ground_row': ground[0] if len(ground) == 1 else None}



def run_pair(session, pair, style, manifest, warmup, duration_ms, phases,
             min_samples=MIN_SAMPLES):
    results = {}
    order = GROUPS if pair % 2 == 0 else GROUPS[::-1]
    for phase in phases:
        results[phase] = {}
        for name in order:
            route = 'package' if name == 'package' else 'native'
            out = session.out / phase / name
            out.mkdir(parents=True)
            result = trial(session, style, manifest, route, phase, warmup, duration_ms, out,
                           min_samples=min_samples)
            result.update(pair=pair, group=name, route_order=list(order))
            evidence.save(out / 'result.json', result)
            results[phase][name] = result
    return results


def summarize(values):
    ordered = sorted(values)
    return {'count': len(values), 'raw_ns': values,
            **{f'p{p}_ms': ordered[(len(ordered) - 1) * p // 100] / 1e6
               for p in (50, 95)} } if ordered else {'count': 0, 'raw_ns': []}


def matched_pair(items, duration_ms, min_samples=MIN_SAMPLES, style=None):
    monitors = [item['monitor'] for item in items.values()]
    if (any(not monitor or any(monitor.get(field) is None for field in
                              ('physical_width', 'physical_height', 'scale', 'transform',
                               'refresh_rate', 'evidence_backend')) for monitor in monitors)
            or any(monitor != monitors[0] for monitor in monitors[1:])):
        return {'admitted': False, 'reason': 'output mode or identity differs', 'monitors': monitors}
    if style == 'liquid':
        # Full active output span (Liquid only): every output frame interval
        # intersecting [first_draw, last_draw], including the boundary-
        # containing frames. Output-wide background work is included; this is
        # not whole-frame or presentation timing, and the initial pre-glFinish
        # / external acquisition work stays separate (recorded in raw frames,
        # outside the span). Each route's actual draw span is retained as
        # provenance and phase-matched (>= half the requested duration); the
        # differing actual durations are never silently normalized.
        groups = {}
        spans = {}
        has_complete = bool(items) and all(
            item['output_frames'] and all(
                'total_wall_ns' in frame and 'total_thread_cpu_ns' in frame
                for frame in item['output_frames']) for item in items.values())
        for name, item in items.items():
            start = item['first_draw_monotonic_ns']
            end = item['last_draw_monotonic_ns']
            spans[name] = end - start
            # Extend selection by relevant measured outside intervals (event
            # start/end) and parsed owner_end when present; whole frames
            # intersecting the extended span are included.
            relevant = item.get('outside_relevant_span') or {}
            sel_start = min(start, relevant.get('start_monotonic_ns') or start)
            sel_end = max(end, relevant.get('end_monotonic_ns') or 0,
                          item.get('owner_end_monotonic_ns') or 0)
            # Retirement outside an output is charged to the next frame,
            # which can start AFTER the owner/interval ended. Include it too.
            for assignment in item.get('outside_assignments', []):
                if assignment['relevant']:
                    target = assignment['frame_index']
                    if target is None:
                        raise RuntimeError('relevant outside cost has no output target')
                    sel_end = max(sel_end, item['output_frames'][target]['end_monotonic_ns'])
            frames = [frame for frame in item['output_frames']
                      if frame.get('start_monotonic_ns',
                                   frame['end_monotonic_ns'] - frame['wall_ns']) <= sel_end
                      and frame['end_monotonic_ns'] >= sel_start]
            frame_ends = [frame['end_monotonic_ns'] for frame in frames]
            values = {key: [frame[key] for frame in frames] for key in METRICS[:-1]}
            values['cadence_ns'] = [b - a for a, b in zip(frame_ends, frame_ends[1:])]
            if has_complete:
                # complete cost = total span (initial finish already inside
                # total_wall_ns, never added twice) + assigned outside wall.
                values['complete_effect_path_wall_ns'] = [
                    frame['total_wall_ns'] + frame.get('assigned_outside_wall_ns', 0)
                    for frame in frames]
                values['complete_effect_path_thread_cpu_ns'] = [
                    frame['total_thread_cpu_ns']
                    + frame.get('assigned_outside_thread_cpu_ns', 0) for frame in frames]
            metrics = {key: summarize(value) for key, value in values.items()}
            # full_active_output_span is the per-frame output-active wall span
            # over exactly the intersecting frames above.
            metrics['full_active_output_span'] = metrics['wall_ns']
            groups[name] = {'start_monotonic_ns': start, 'end_monotonic_ns': end,
                            'selection_start_monotonic_ns': sel_start,
                            'selection_end_monotonic_ns': sel_end,
                            'outside_relevant_span': relevant or None,
                            'actual_draw_span_ns': spans[name], 'frames': frames,
                            'metrics': metrics, 'profile': item['profile'],
                            'metric_scope': ('complete_effect_path_wall_ns' if has_complete
                                             else 'full_active_output_span')}
        if any(span < duration_ms * 500_000 for span in spans.values()):
            return {'admitted': False,
                    'reason': 'liquid actual draw span shorter than half requested duration (phase-match)',
                    'full_active_output_span_ns': spans, 'groups': groups}
        full_metrics = METRICS + ('full_active_output_span',) + (
            ('complete_effect_path_wall_ns', 'complete_effect_path_thread_cpu_ns')
            if has_complete else ())
        if any(group['metrics'][metric]['count'] < min_samples
               for group in groups.values() for metric in full_metrics):
            return {'admitted': False, 'reason': 'insufficient full active output samples',
                    'full_active_output_span_ns': spans, 'groups': groups}
        ratios = {}
        for metric in full_metrics:
            ratios[metric] = {}
            for percentile in ('p50_ms', 'p95_ms'):
                native = groups['native']['metrics'][metric][percentile]
                package = groups['package']['metrics'][metric][percentile]
                ratios[metric][percentile] = package / native if native > 0 else None
        return {'admitted': True, 'metric_scope': ('complete_effect_path_wall_ns' if has_complete
                                                  else 'full_active_output_span'),
                'full_active_output_span_ns': spans,
                'actual_draw_span_ratio_package_over_native':
                    spans['package'] / spans['native'] if spans.get('native') else None,
                'groups': groups, 'package_over_native': ratios,
                'note': 'Liquid selection extended by relevant measured outside intervals '
                        '(and parsed owner_end when present) with whole intersecting frames; '
                        'complete_effect_path_wall_ns = total_wall_ns (initial finish already '
                        'inside, never added twice) + assigned outside wall, only when total/'
                        'outside fields are measured; output-wide background included; not '
                        'whole-frame or presentation; actual durations retained, not '
                        'normalized; diagnostic fixed seed matches acquisitions.'}
    # A common elapsed interval after each observed first draw avoids comparing
    # different amounts of the effect when terminal draw times differ.
    span = min(item['last_draw_monotonic_ns'] - item['first_draw_monotonic_ns']
               for item in items.values())
    span = min(span, duration_ms * 800_000)
    if span < duration_ms * 500_000:
        return {'admitted': False, 'reason': 'common draw span shorter than half requested duration',
                'common_span_ns': span}
    groups = {}
    for name, item in items.items():
        start = item['first_draw_monotonic_ns']
        end = start + span
        # Exclude the boundary frame: its callback may have started before the
        # first observed draw. Each retained frame must start after that draw.
        frames = [frame for frame in item['output_frames']
                  if frame['end_monotonic_ns'] - frame['wall_ns'] >= start
                  and frame['end_monotonic_ns'] <= end]
        ends = [frame['end_monotonic_ns'] for frame in frames]
        values = {key: [frame[key] for frame in frames] for key in METRICS[:-1]}
        values['cadence_ns'] = [b - a for a, b in zip(ends, ends[1:])]
        groups[name] = {'start_monotonic_ns': start, 'end_monotonic_ns': end,
                        'frames': frames, 'metrics': {key: summarize(value) for key, value in values.items()},
                        'profile': item['profile']}
    if any(group['metrics'][metric]['count'] < min_samples
           for group in groups.values() for metric in METRICS):
        return {'admitted': False, 'reason': 'insufficient bounded samples',
                'common_span_ns': span, 'groups': groups}
    ratios = {}
    for metric in METRICS:
        ratios[metric] = {}
        for percentile in ('p50_ms', 'p95_ms'):
            native = groups['native']['metrics'][metric][percentile]
            package = groups['package']['metrics'][metric][percentile]
            ratios[metric][percentile] = package / native if native > 0 else None
    return {'admitted': True, 'common_span_ns': span, 'groups': groups,
            'package_over_native': ratios,
            'note': 'Draw-bounded output callback span only; unknown seeds and unmeasured phases prevent qualification.'}


def compare_phase(pairs, phase, metric, percentile):
    groups = {name: [] for name in GROUPS}
    for pair in pairs:
        details = pair['phases'].get(phase, {}).get('groups', {})
        for name in GROUPS:
            series = details.get(name, {}).get('metrics', {}).get(metric, {})
            groups[name].append({'row': {metric: {
                'retained_samples': series.get('count', 0),
                'p50_ms': series.get('p50_ms'), 'p95_ms': series.get('p95_ms')}}})
    return compare_timing(groups['native'], groups['package'], groups['control_a'],
                          groups['control_b'], metric, percentile)


def aftermath_pair(items, min_samples=MIN_SAMPLES):
    keys = ('output', 'incarnation', 'submission', 'generation', 'declaration')
    boundaries = {}
    for name, item in items.items():
        body_end = item['last_draw_monotonic_ns']
        if item['route'] == 'native':
            ground = item.get('ground_row') or {}
            first = ground.get('first_draw_monotonic_ns')
            last = ground.get('last_draw_monotonic_ns')
        else:
            receipts = item['continuation_receipts']
            promoted = {tuple(entry['fields'][key] for key in keys)
                        for entry in receipts['promoted']
                        if all(key in entry['fields'] for key in keys)}
            stamps = sorted(int(entry['fields']['monotonic_ns']) for entry in receipts['draw']
                            if all(key in entry['fields'] for key in keys)
                            and tuple(entry['fields'][key] for key in keys) in promoted
                            and item['request_monotonic_ns'] <= int(entry['fields']['monotonic_ns'])
                            <= item['profile_stop_reply_monotonic_ns'])
            first, last = (stamps[0], stamps[-1]) if stamps else (None, None)
        if not isinstance(first, int) or not isinstance(last, int) or first > last:
            return {'admitted': False, 'reason': 'missing native ground or correlated package draw/promotion receipts',
                    'group': name, 'first': first, 'last': last}
        start = max(body_end, first)
        boundaries[name] = {'body_last_draw_monotonic_ns': body_end,
                            'tail_first_receipt_monotonic_ns': first,
                            'tail_last_receipt_monotonic_ns': last,
                            'start_monotonic_ns': start}
    span = min(boundary['tail_last_receipt_monotonic_ns'] - boundary['start_monotonic_ns']
               for boundary in boundaries.values())
    if span <= 0:
        return {'admitted': False, 'reason': 'no common tail after observed close body',
                'boundaries': boundaries}
    groups = {}
    for name, item in items.items():
        start = boundaries[name]['start_monotonic_ns']
        end = start + span
        all_frames = item['output_frames']
        if all_frames[0]['end_monotonic_ns'] - all_frames[0]['wall_ns'] > start or all_frames[-1]['end_monotonic_ns'] < end:
            return {'admitted': False, 'reason': 'raw output frames do not cover tail boundaries',
                    'group': name, 'boundaries': boundaries}
        frames = [frame for frame in all_frames
                  if frame['end_monotonic_ns'] - frame['wall_ns'] >= start
                  and frame['end_monotonic_ns'] <= end]
        timestamps = [frame['end_monotonic_ns'] for frame in frames]
        values = {metric: [frame[metric] for frame in frames] for metric in METRICS[:-1]}
        values['cadence_ns'] = [b - a for a, b in zip(timestamps, timestamps[1:])]
        groups[name] = {'frames': frames, 'metrics': {key: summarize(value) for key, value in values.items()},
                        'profile': item['profile']}
        if item['route'] == 'native':
            groups[name]['native_cpu_scopes'] = {
                'status': 'not temporally matched',
                'note': 'Profiler distributions cover whole style operations, not the common tail span.',
                'burn_close': item['row'].get('cpu'),
                'burn_ground': (item.get('ground_row') or {}).get('cpu')}
        else:
            receipts = item['continuation_receipts']
            promoted = {tuple(entry['fields'][key] for key in keys)
                        for entry in receipts['promoted'] if all(key in entry['fields'] for key in keys)}
            promoted_updates = {(witness[0], witness[2], witness[1]) for witness in promoted}
            draws = {(entry['fields']['output'], entry['fields']['submission'],
                      entry['fields']['incarnation'])
                     for entry in receipts['draw']
                     if all(key in entry['fields'] for key in keys)
                     and tuple(entry['fields'][key] for key in keys) in promoted
                     and start <= int(entry['fields']['monotonic_ns']) <= end}
            stages = {stage: {'cpu_ns': [], 'wall_ns': []}
                      for stage in ('consumer_update', 'consumer_buffer_update')}
            for entry in receipts['cost']:
                fields = entry['fields']
                witness = (fields['output'], fields['submission'])
                if fields['stage'] in ('consumer_update', 'consumer_buffer_update'):
                    matched = (fields['output'], fields['submission'], fields.get('incarnation')) in promoted_updates
                else:
                    matched = any(draw[:2] == witness and
                                  ('incarnation' not in fields or draw[2] == fields['incarnation'])
                                  for draw in draws)
                if not matched or not start <= int(fields['monotonic_ns']) <= end:
                    continue
                stage = stages.setdefault(fields['stage'], {'cpu_ns': [], 'wall_ns': []})
                for metric in stage:
                    stage[metric].append(int(fields[metric]))
            groups[name]['continuation_cost'] = {
                'stages': {stage: {metric: summarize(values) for metric, values in metrics.items()}
                           for stage, metrics in stages.items()},
                'note': 'Observational samples within the common tail span. Update stages are '
                        'restricted to promoted output/incarnation/submission witnesses, independently '
                        'of draw receipts; other stages require promoted draws in the span. '
                        'An absent stage does not establish which update path ran. '
                        'Instrumentation perturbs callback timing.'}
    if any(group['metrics'][metric]['count'] < min_samples
           for group in groups.values() for metric in METRICS):
        return {'admitted': False, 'reason': 'insufficient bounded tail samples',
                'boundaries': boundaries, 'common_span_ns': span, 'groups': groups}
    ratios = {}
    for metric in METRICS:
        ratios[metric] = {}
        for percentile in ('p50_ms', 'p95_ms'):
            native = groups['native']['metrics'][metric][percentile]
            package = groups['package']['metrics'][metric][percentile]
            ratios[metric][percentile] = package / native if native > 0 else None
    return {'admitted': True, 'boundaries': boundaries, 'common_span_ns': span, 'groups': groups,
            'package_over_native': ratios,
            'note': 'Output callback intervals between source receipts after the last close-body draw; '
                    'receipt endpoints do not establish continuous paint or terminal cleanup.'}


def no_slower_decision(comparisons):
    # Only complete-path cost can satisfy the user gate, and all three phases
    # are required. Missing fields/phases are inconclusive, never a proxy pass.
    # Non-gating diagnostics never veto a lower total cost: 'cadence_ns'
    # (fixed-refresh intervals -- a CI <= 1.0 requirement would be nonsense),
    # 'terminal_finish_wall_ns' (subcomponent wait), and 'thread_cpu_ns'
    # (diagnostic CPU attribution). They are recorded per-cell below with
    # gating=False and excluded from the verdict.
    # A gating cell passes only with passing A/A control and exact paired
    # 95% interval high <= 1.0 (no margin: 1.02 never passes).
    cells = []
    for phase, by_metric in comparisons.items():
        gating_metric = 'complete_effect_path_wall_ns'
        for metric, by_percentile in by_metric.items():
            for percentile in ('p50', 'p95'):
                result = by_percentile.get(percentile, {})
                interval = result.get('package_over_native') or {}
                cells.append({'phase': phase, 'metric': metric, 'percentile': percentile,
                              'gating': metric == gating_metric and phase in LIQUID_PHASES,
                              'control_passed': bool((result.get('control') or {}).get('passed')),
                              'interval_low': interval.get('low'),
                              'interval_high': interval.get('high'),
                              'median': interval.get('median')})
    for phase in LIQUID_PHASES:
        if 'complete_effect_path_wall_ns' not in comparisons.get(phase, {}):
            cells.extend({'phase': phase, 'metric': 'complete_effect_path_wall_ns',
                          'percentile': percentile, 'gating': True,
                          'control_passed': False, 'interval_low': None,
                          'interval_high': None, 'median': None}
                         for percentile in ('p50', 'p95'))
    gating = [cell for cell in cells if cell['gating']]
    if not gating or any(not cell['control_passed'] or cell['interval_high'] is None
                         for cell in gating):
        verdict = 'inconclusive'
        reason = ('A/A control unqualified or exact paired interval unavailable for at '
                  'least one gating phase/percentile')
    elif any(cell['interval_low'] is not None and cell['interval_low'] > 1.0 for cell in gating):
        verdict = 'fail_package_slower_than_native'
        reason = 'exact paired interval lies entirely above 1.0 for a gating cell'
    elif all(cell['interval_high'] <= 1.0 for cell in gating):
        verdict = 'pass_package_no_slower_than_native'
        reason = 'every gating cell has passing A/A control and interval high <= 1.0 at p50 and p95'
    else:
        verdict = 'inconclusive'
        reason = 'gating interval straddles or exceeds 1.0 without proving slower (low <= 1.0 < high)'
    return {'verdict': verdict, 'reason': reason,
            'gate': 'complete-path cost metric ONLY, at BOTH p50 and p95 across Open/Move/Close: '
                    'exact paired 95% interval high <= 1.0 with passing A/A control; no margin '
                    '(1.02 never passes); inherited +/-3% verdicts remain diagnostics only',
            'gate_metric': 'complete_effect_path_wall_ns; no active-output or cadence proxy',
            'non_gating_diagnostics': 'cadence_ns, terminal_finish_wall_ns, thread_cpu_ns '
                                      'recorded per-cell with gating=false; never veto',
            'scope': 'total output spans plus assigned outside intervals, initial finish '
                     'already included; output-wide, not whole-frame/presentation',
            'cells': cells}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--style', choices=('burn', 'construction', 'liquid'), required=True)
    parser.add_argument('--manifest', type=Path, required=True)
    parser.add_argument('--plugin', type=Path, required=True)
    parser.add_argument('--render-node', type=Path,
                        help='override the active compositor GPU DRM render node')
    parser.add_argument('--output', '--out', type=Path, required=True)
    parser.add_argument('--pairs', type=int, default=MIN_PAIRS)
    parser.add_argument('--warmup', type=int, default=1)
    parser.add_argument('--duration-ms', type=int, default=1400)
    parser.add_argument('--phase', choices=('open', 'move', 'resize', 'close', 'all'), default='all')
    parser.add_argument('--cpu-affinity', metavar='CPU_LIST')
    parser.add_argument('--es30', action='store_true', help='use the existing Mesa GLES 3.0 nested environment')
    parser.add_argument('--after-cost', action='store_true',
                        help='collect observational continuation stage cost samples')
    parser.add_argument('--continuation-update', choices=('buffer', 'framebuffer'), default='framebuffer',
                        help='select the continuation update path (default: framebuffer)')
    parser.add_argument('--timing-lock-fd', type=int,
                        help='reuse an inherited descriptor for the shared timing lock')
    parser.add_argument('--diagnostic-short', action='store_true',
                        help='non-qualification profiling only: <=1000 ms profiled phases and low '
                             'sample/cycle counts for inner-loop checks before a gated '
                             '>=100-sample run (setup/settle wall time unchanged)')
    parser.add_argument('--min-samples', type=int, default=MIN_SAMPLES,
                        help='minimum retained bounded samples per observation (default: 100; '
                             'below 100 requires --diagnostic-short)')
    args = parser.parse_args()
    if args.pairs < 1 or not 200 <= args.duration_ms <= 10000:
        parser.error('pairs must be positive; duration must be 200–10000 ms')
    if args.warmup < (0 if args.diagnostic_short else 1) or args.min_samples < 1:
        parser.error('warmup must be positive (0 only with --diagnostic-short); '
                     'min-samples must be positive')
    # --diagnostic-short alone selects the low sample gate; an explicit
    # --min-samples below 100 may refine it.
    min_samples = (SHORT_MIN_SAMPLES if args.diagnostic_short
                   and args.min_samples == MIN_SAMPLES else args.min_samples)
    if args.diagnostic_short and (args.duration_ms > 1000 or min_samples >= MIN_SAMPLES):
        parser.error('--diagnostic-short requires --duration-ms <= 1000 and '
                     '--min-samples below 100')
    if not args.diagnostic_short and min_samples != MIN_SAMPLES:
        parser.error('--min-samples other than 100 requires --diagnostic-short '
                     '(diagnostic short runs are non-qualification)')
    plugin = args.plugin.resolve(strict=True)
    manifest = args.manifest.resolve(strict=True)
    software_drm = os.environ.get('HYPRIMATE_EVIDENCE_BACKEND') == 'drm-vkms'
    node = None if software_drm else evidence.resolve_render_node(args.render_node)
    if node is not None and not node.is_char_device():
        parser.error('--render-node must be a DRM character device')
    manifest_data = json.loads(manifest.read_text())
    available_events = manifest_data.get('events', [])
    event_order = ('open', 'move', 'resize', 'close')
    if args.style == 'liquid':
        lifecycle = manifest_data.get('window_lifecycle') or {}
        if (lifecycle.get('version') != 1 or lifecycle.get('drive_body') is not True
                or lifecycle.get('motion_trigger') != 'translation'
                or lifecycle.get('close_placement') != 'fixed'):
            parser.error('Liquid timing requires the current fixed-close v1 translated lifecycle '
                         'manifest (close_placement="fixed"); recentered copies are not timed '
                         'as package Close')
        if args.phase == 'resize':
            parser.error('Liquid timing supports Open/Move/Close only')
        phases = (tuple(event for event in LIQUID_PHASES if event in available_events)
                  if args.phase == 'all' else (args.phase,))
    else:
        phases = (tuple(event for event in event_order if event in available_events)
                  if args.phase == 'all' else (args.phase,))
    if not phases or not set(phases).issubset(available_events):
        parser.error('--manifest must declare each selected event')
    if args.style == 'burn' and any(phase in ('move', 'resize') for phase in phases):
        parser.error('Move and Resize timing currently require --style construction or liquid')
    out = args.output.resolve()
    out.mkdir(parents=True, exist_ok=False)
    evidence.save(out / 'provenance.json', {
        'command': sys.argv, 'style': args.style, 'plugin': str(plugin),
        'plugin_sha256': evidence.construction.digest(plugin), 'manifest': str(manifest),
        'package_files_sha256': {str(p): evidence.construction.digest(p)
                                 for p in sorted(manifest.parent.iterdir()) if p.is_file()},
        'render_node': str(node), 'duration_ms': args.duration_ms, 'phases': phases,
        'geometry': GEOMETRY,
        'liquid_close': ({'candidate_basis': 'exact integer center of the measured monitor '
                          'logical box at scale 1 for the measured fixture size',
                          'required_evidence': 'measured client source == centered candidate '
                          '(heuristic placement only) on both routes; positive route-exclusive '
                          'close draws; no fallback lines; first route-matching '
                          'liquid-bench-close receipt with current monitor and '
                          'source/presentation within half a device pixel (border-inclusive, not '
                          'the 440x300 client box); revision is pose receipt revision, not '
                          'GPU completion; trial raises an error when evidence is missing',
                          'limitation': 'native_box now comes from the emitted '
                          'liquid-bench-close receipt; candidate placement remains a '
                          'heuristic verified against measured client geometry; '
                          'see per-trial close_equivalence'}
                         if args.style == 'liquid' else None),
        'movement_workloads': {
            'move': ({'from': GEOMETRY['at'], 'to': list(MOVE_TARGET),
                      'segments': [{'name': name, 'fraction': fraction}
                                   for name, fraction in LIQUID_MOVE_SEGMENTS],
                      'steps_per_segment': MOTION_STEPS, 'holds_at': list(MOVE_TARGET),
                      'returns_to': GEOMETRY['at'], 'duration_ms': args.duration_ms,
                      'input': 'verified held virtual-pointer drag; no per-step process launches'}
                     if args.style == 'liquid' else
                     {'from': GEOMETRY['at'], 'to': list(MOVE_TARGET), 'steps': MOTION_STEPS,
                      'duration_ms': args.duration_ms}),
            'resize': {'from': GEOMETRY['size'], 'to': list(RESIZED_SIZE), 'steps': MOTION_STEPS,
                       'duration_ms': args.duration_ms, 'anchor': GEOMETRY['at']},
        },
        'workload': 'one 440x300 light fixture; blur and shadow disabled',
        'liquid_parameters': {'natural_timing': False} if args.style == 'liquid' else None,
        'seed': (4471 if args.style == 'liquid' else
                 'production seed uncontrolled and unobserved; identical seed not established'),
        'pairs': args.pairs, 'warmup_per_phase_and_group': args.warmup,
        'schedule': 'one private compositor per pair; native/native controls and native/package, reversed each pair',
        'cpu_affinity': args.cpu_affinity, 'es30': args.es30, 'after_cost': args.after_cost,
        'continuation_update': args.continuation_update,
        'HYPRIMATE_CONTINUATION_BUFFER_UPDATE': '1' if args.continuation_update == 'buffer' else '0',
        'HYPRIMATE_LIQUID_TIMING_TRACE': '1' if args.style == 'liquid' else '0',
        'minimum_bounded_samples': min_samples, 'qualification_minimum_samples': MIN_SAMPLES,
        'diagnostic_short': args.diagnostic_short,
        'profiling_mode': ('diagnostic_short_nonqualification' if args.diagnostic_short
                           else 'bounded_gates'),
        'timing': ('pre-context/initial-drain output span through post-terminal context restoration, '
                   'plus separately measured outside-output event/retirement intervals'
                   if args.style == 'liquid' else
                   'stock render.pre after initial glFinish through RENDER_POST terminal glFinish'),
        'boundaries': ('first/last observed style draws extended by relevant measured '
                       'outside intervals (and parsed owner_end when present); whole '
                       'intersecting frames; complete_effect_path_wall_ns = total_wall + '
                       'assigned outside wall when measured (initial finish already in total)'
                       if args.style == 'liquid' else
                       'first and last observed style draws, common elapsed span capped at 80% of duration; '
                       'frames crossing either cutoff excluded'),
        'limitations': ('Warm loaded effect; output-wide synchronized cost, not raw GPU execution '
                        'or full-frame/presentation latency; perceptual verification is separate.'
                        if args.style == 'liquid' else
                        'No raw GPU query times or complete CPU/GPU frame times. Seed matching, '
                        'terminal aftermath boundaries, perceptual parity and other cases are unverified.')})
    pairs = []
    lock = '/tmp/hyprimate-compute-timing.lock'
    if args.timing_lock_fd is not None:
        try:
            inherited = os.fstat(args.timing_lock_fd)
            expected = os.stat(lock)
            if (inherited.st_dev, inherited.st_ino) != (expected.st_dev, expected.st_ino):
                parser.error('--timing-lock-fd must refer to the shared timing lock')
        except OSError as error:
            parser.error(f'invalid --timing-lock-fd: {error}')
    lane = open(lock, 'a') if args.timing_lock_fd is None else os.fdopen(os.dup(args.timing_lock_fd), 'r')
    with lane:
        fcntl.flock(lane, fcntl.LOCK_EX | fcntl.LOCK_NB)
        evidence.quiet_environment(out, hardware=not (args.es30 or software_drm), node=node)
        for pair in range(args.pairs):
            path = out / f'{pair:03d}'
            result = evidence.session_run(
                path, plugin, node, 'native',
                lambda session: run_pair(session, pair, args.style, manifest, args.warmup,
                                         args.duration_ms, phases, min_samples=min_samples),
                cpu_affinity=args.cpu_affinity, es30=args.es30,
                child_env={'HYPRIMATE_OUTPUT_TIMING': '1',
                           'HYPRIMATE_CONTINUATION_BUFFER_UPDATE': '1' if args.continuation_update == 'buffer' else '0',
                           **({'HYPRIMATE_BURN_TAIL_COST': '1'} if args.after_cost else {}),
                           **({'HYPRIMATE_LIQUID_TIMING_TRACE': '1',
                               'HYPRIMATE_BENCHMARK_FIXED_SEED': '1'} if args.style == 'liquid' else {})})
            evidence.save(path / 'paired-result.json', result)
            phase_results = {phase: matched_pair(result[phase], args.duration_ms,
                                                 min_samples=min_samples, style=args.style)
                             for phase in phases}
            if 'close' in phases:
                body = phase_results['close']
                # Tail samples are measured in a disjoint span. A short or dropped body
                # sample count does not spoil them, but a mismatched output profile does.
                body['aftermath'] = (aftermath_pair(result['close'], min_samples=min_samples)
                    if 'groups' in body else {'admitted': False, 'reason': body['reason']})
            pairs.append({'pair': pair, 'phases': phase_results})
    comparison_metrics = (METRICS + ('full_active_output_span', 'complete_effect_path_wall_ns',
                                     'complete_effect_path_thread_cpu_ns')
                          if args.style == 'liquid' else METRICS)
    comparisons = {
        phase: {metric: {percentile: compare_phase(pairs, phase, metric, percentile)
                         for percentile in ('p50', 'p95')}
                for metric in comparison_metrics}
        for phase in phases}
    decision = no_slower_decision(comparisons)
    evidence.save(out / 'summary.json', {
        'pairs': pairs, 'comparisons': comparisons, 'qualification': False,
        'no_slower_decision': decision,
        'performance_qualified': (args.style == 'liquid' and not args.diagnostic_short
                                  and decision['verdict'] == 'pass_package_no_slower_than_native'),
        'comparison_policy': {
            'minimum_pairs': MIN_PAIRS, 'minimum_bounded_samples_per_observation': min_samples,
            'native_native_control': 'CV <= 10%, median drift < 3%',
            'package_native_margin': 'exact paired 95% interval within +/- 3% (inherited diagnostic only)',
            'no_slower_gate': 'strict, complete-path cost metric only (interim: '
                              'full_active_output_span/wall_ns active-output wall): interval '
                              'high <= 1.0 at both p50 and p95 with passing A/A control; '
                              'cadence/terminal/CPU diagnostics never veto; '
                              'see no_slower_decision',
        },
        'diagnostic_short': args.diagnostic_short,
        'qualification_note': (('DIAGNOSTIC SHORT (non-qualification): only the profiled inner '
                                'measurement is <=1000 ms at low min-samples/cycles (setup/settle '
                                'wall time unchanged); rerun without --diagnostic-short at '
                                '>=100 samples for gated diagnostics. ' if args.diagnostic_short else '')
                              + ('Fixed acquisition seed 4471; ' if args.style == 'liquid' else 'Unknown seed; ')
                              + 'stock callback span is not complete frame CPU/GPU; '
                                'perceptual and lifecycle verification are separate.'),
        'aftermath': {'status': 'see per-pair admission and bounded observations',
                      'note': 'Native ground draw bounds and correlated package draw/promotion receipts '
                              'bound a common span after the observed close body; not terminal cleanup proof.'},
        'gpu': {'status': 'unmeasured for bounded output frames',
                'note': 'terminal glFinish wall is a synchronization proxy, not GPU execution time; '
                        'uncropped style GPU distributions remain in raw profiles'},
        'cadence': 'output callback completion intervals, not hardware presentation cadence',
    })
    print(f'{args.style} bounded timing diagnostics written to {out}; not qualification.'
          + (' DIAGNOSTIC SHORT non-qualification run.' if args.diagnostic_short else ''))


if __name__ == '__main__':
    main()

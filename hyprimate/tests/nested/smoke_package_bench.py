#!/usr/bin/env python3
"""Collect private paired timing diagnostics for Smoke Open, Move, Resize and Bottom Close.

Each independent pair uses one fresh compositor for interleaved native/native
controls and native/package observations. Results are diagnostic, not a claim
of universal end-to-end performance or qualification.
"""
import argparse
import fcntl
import json
import os
from pathlib import Path
import sys
import tempfile
import time

import compute_evidence as evidence
from cube_package_evidence import configure
from smoke_native_evidence import scaled_monitor, smoke_settings
from workspace_package_bench import MIN_PAIRS, MIN_SAMPLES, compare

from PIL import ImageChops


GROUPS = ('control_a', 'control_b', 'native', 'package')
PHASES = {'open': ('shared', 1400, 'inside', 0),
          'close': ('close', 1600, 'bottom', 2),
          'move': ('shared', 1400, 'inside', 0),
          'resize': ('shared', 1400, 'inside', 0)}
MOVE_TARGET = (135, 305)
GEOMETRY = {'size': [440, 300]}
RESIZED_GEOMETRY = {'size': [690, 385]}
SETTLE_SECONDS = 2.35
PROFILE_SECONDS = 2.35
CADENCE_METRICS = ('draw_intervals', 'presentation_intervals',
                   'presentation_callback_intervals')
OUTPUT_TIMING_METRICS = ('wall', 'thread_cpu', 'terminal_finish_wall')
OUTPUT_TIMING_DROPS = ('preempted', 'unmatched', 'non_normal', 'context', 'clock', 'removed')
CONCURRENT_SIZE = (280, 220)
CONCURRENT_COUNTS = (1, 2, 4, 8)
REPEATED_SWEEPS = 12
REPEATED_SWEEP_PERIOD_SECONDS = 1.0
REPEATED_STEP_SECONDS = .022
REPEATED_PROFILE_SECONDS = 13.0


def repeated_move_sweeps(session, moves, request_ns):
    """Move all owners on the same predeclared, monotonic schedule."""
    steps = []
    for sweep_index in range(REPEATED_SWEEPS):
        for step in range(1, 11):
            offset = sweep_index * REPEATED_SWEEP_PERIOD_SECONDS + (step - 1) * REPEATED_STEP_SECONDS
            deadline_ns = request_ns + round(offset * 1e9)
            time.sleep(max(0, (deadline_ns - time.monotonic_ns()) / 1e9))
            commands = []
            for address, start, target in moves:
                origin, destination = (start, target) if sweep_index % 2 == 0 else (target, start)
                x, y = (round(a + (b - a) * step / 10)
                        for a, b in zip(origin, destination))
                selector = json.dumps('address:' + address)
                commands.append(f'assert(hl.dispatch(hl.dsp.window.move({{x={x},y={y},'
                                f'relative=false,window={selector}}})).ok)')
            before = time.monotonic_ns()
            session.hc('eval', ';'.join(commands))
            steps.append({'sweep': sweep_index + 1, 'step': step,
                          'scheduled_monotonic_ns': deadline_ns,
                          'request_monotonic_ns': before,
                          'reply_monotonic_ns': time.monotonic_ns()})
    return steps


def base_phase(phase):
    return 'move' if phase.startswith('concurrent-') else phase


def concurrent_count(phase):
    return int(phase.split('-', 1)[1]) if phase.startswith('concurrent-') else 0


def route_settings(manifest, phase, route, duration_ms=None):
    base = base_phase(phase)
    direction = PHASES[base][3]
    settings = smoke_settings(None if route == 'native' else manifest,
                              None if route == 'native' else direction)
    if route == 'package':
        # Native trials explicitly clear these durations; restore package values.
        settings = settings.replace('move={effect=', 'move={effect_duration=1400,effect=')
        settings = settings.replace('resize={effect=', 'resize={effect_duration=1400,effect=')
    if duration_ms is not None:
        if route == 'native':
            if base in ('open', 'close'):
                old = f'options={{smoke={{duration={PHASES[base][1]},direction='
                new = f'options={{smoke={{duration={duration_ms},direction='
            else:
                old = 'options={smoke={variation=0}}'
                new = f'options={{smoke={{variation=0,duration={duration_ms}}}}}'
        else:
            old = f'{base}={{enabled=true,effect_duration={PHASES[base][1]},' if base in ('open', 'close') else f'{base}={{effect_duration=1400,'
            new = old.replace(f'effect_duration={PHASES[base][1] if base in ("open", "close") else 1400}', f'effect_duration={duration_ms}')
        settings = settings.replace(old, new, 1)
    return settings


def configure_route(session, manifest, phase, route, duration_ms=None):
    # Keep both routes on equivalent deterministic transition choices.
    settings = route_settings(manifest, phase, route, duration_ms)
    configure(session, 'workspace={enabled=false},window={enabled=true,style="smoke",' + settings + '}')
    session.hc('eval', 'hl.animation({leaf="windowsMove",enabled=false})')


def size(client):
    return {'size': client['size']} if client else None


def monitor_evidence(session):
    monitor = session.monitor()
    width, height = monitor.get('width'), monitor.get('height')
    scale = monitor.get('scale')
    return {
        'name': monitor.get('name'),
        'physical_width': width,
        'physical_height': height,
        'scale': scale,
        'logical_width': width / scale if width is not None and scale else None,
        'logical_height': height / scale if height is not None and scale else None,
        'transform': monitor.get('transform'),
        'refresh_rate': monitor.get('refreshRate'),
        'evidence_backend': ('drm-hardware' if isinstance(session, evidence.HardwareDrmSession)
                             else 'drm-vkms' if isinstance(session, evidence.DrmSession)
                             else 'nested-wayland'),
    }


def monitor_comparison(groups):
    fields = ('physical_width', 'physical_height', 'scale', 'transform', 'refresh_rate',
              'evidence_backend')
    observations = [item.get('monitor') for items in groups.values() for item in items]
    if not observations or any(not monitor or any(monitor.get(field) is None for field in fields)
           for monitor in observations):
        return {'verdict': 'incomparable', 'reason': 'monitor mode evidence incomplete'}
    baseline = {field: observations[0][field] for field in fields}
    if any(any(monitor[field] != baseline[field] for field in fields)
           for monitor in observations[1:]):
        return {'verdict': 'incomparable', 'reason': 'physical monitor mode differs across observations'}
    return {'verdict': 'comparable', 'mode': baseline}


def comparable_compare(groups, metric, percentile):
    monitor_gate = monitor_comparison(groups)
    if monitor_gate['verdict'] != 'comparable':
        return monitor_gate
    if not all(metric in item['row'] for items in groups.values() for item in items):
        return {'verdict': 'inconclusive', 'reason': 'metric unavailable in profiler'}
    return compare(groups['native'], groups['package'], groups['control_a'],
                   groups['control_b'], metric, percentile)


def prepare_window(session, ident):
    client = session.open(ident)
    actual = size(client)
    if actual != GEOMETRY:
        raise RuntimeError(('Smoke client geometry mismatch', actual, GEOMETRY))
    return client


def sweep(session, client, target, count=10):
    # The same programmatic translation as smoke_native_evidence.py: window
    # movement animation is disabled, so each request is one deterministic step.
    selector = 'window="address:' + client['address'] + '"'
    start = client['at']
    for step in range(1, count + 1):
        x, y = (round(a + (b - a) * step / count) for a, b in zip(start, target))
        session.hc('eval', f'assert(hl.dispatch(hl.dsp.window.move({{x={x},y={y},'
                           f'relative=false,{selector}}})).ok)')
        time.sleep(.022)


def resize_sweep(session, client, target, count=10):
    selector = 'window="address:' + client['address'] + '"'
    start = client['size']
    for step in range(1, count + 1):
        width, height = (round(a + (b - a) * step / count) for a, b in zip(start, target))
        # Match the native witness: re-anchor each resize so half-pixel
        # floating-window positions do not accumulate into a larger extent.
        x, y = MOVE_TARGET
        session.hc('eval', f'assert(hl.dispatch(hl.dsp.window.resize({{x={width},y={height},'
                           f'relative=false,{selector}}})).ok);'
                           f'assert(hl.dispatch(hl.dsp.window.move({{x={x},y={y},'
                           f'relative=false,{selector}}})).ok)')
        time.sleep(.022)


def concurrent_transition(session, count, out, repeated_moves, profile_seconds, settle_seconds):
    # One non-overlapping grid on the validated private output. Screenshot
    # controls are outside the timed interval.
    prefix = str(out.relative_to(session.out))
    background = session.snap(prefix + '/background')
    clients = []
    for index in range(count):
        ident = f'smoke-bench-concurrent-{index}'
        session.send('open', ident, width=CONCURRENT_SIZE[0], height=CONCURRENT_SIZE[1],
                     construction='light')
        client = evidence.until(lambda: session.lookup(ident), session.scene)
        x, y = 20 + (index % 4) * 315, 80 + (index // 4) * 350
        session.move(client, x, y)
        clients.append((ident, client['address'], (x, y)))
    time.sleep(settle_seconds)
    flat = session.snap(prefix + '/owners-before')
    owners = []
    live = {client['address']: client for client in json.loads(session.hc('-j', 'clients'))
            if client['mapped']}
    for ident, address, position in clients:
        client = live.get(address)
        box = (*position, position[0] + CONCURRENT_SIZE[0], position[1] + CONCURRENT_SIZE[1])
        if (not client or client['address'] != address or tuple(client['at']) != position
                or tuple(client['size']) != CONCURRENT_SIZE
                or not ImageChops.difference(flat.crop(box), background.crop(box)).getbbox()):
            raise RuntimeError(('concurrent owner not mapped, positioned and visible', ident, client, box))
        owners.append({'id': ident, 'address': address, 'position': position, 'size': CONCURRENT_SIZE})

    session.hc('hyprimate:profile', 'start')
    request_ns = time.monotonic_ns()
    steps = []
    if repeated_moves:
        moves = [(address, position, (position[0] + 30, position[1] + 20))
                 for _, address, position in clients]
        steps = repeated_move_sweeps(session, moves, request_ns)
    else:
        for step in range(1, 11):
            commands = []
            for _, address, (x, y) in clients:
                selector = json.dumps('address:' + address)
                commands.append(f'assert(hl.dispatch(hl.dsp.window.move({{x={x + 3 * step},'
                                f'y={y + 2 * step},relative=false,window={selector}}})).ok)')
            before = time.monotonic_ns()
            session.hc('eval', ';'.join(commands))
            steps.append({'step': step, 'request_monotonic_ns': before,
                          'reply_monotonic_ns': time.monotonic_ns()})
            time.sleep(.022)
    time.sleep(max(0, request_ns / 1e9 + profile_seconds - time.monotonic()))
    report = json.loads(session.hc('hyprimate:profile', 'stop'))
    stopped_ns = time.monotonic_ns()
    live = {client['address']: client for client in json.loads(session.hc('-j', 'clients'))
            if client['mapped']}
    offset_x, offset_y = (0, 0) if repeated_moves else (30, 20)
    for ident, address, (x, y) in clients:
        client = live.get(address)
        if (not client or client['address'] != address
                or client['at'] != [x + offset_x, y + offset_y]
                or tuple(client['size']) != CONCURRENT_SIZE):
            raise RuntimeError(('concurrent owner lost or move incomplete', ident, client))
    after = session.snap(prefix + '/owners-after')
    for ident, _, (x, y) in clients:
        box = (x + offset_x, y + offset_y, x + offset_x + CONCURRENT_SIZE[0],
               y + offset_y + CONCURRENT_SIZE[1])
        if not ImageChops.difference(after.crop(box), background.crop(box)).getbbox():
            raise RuntimeError(('concurrent owner not visible after move', ident, box))
    for ident, _, _ in clients:
        session.close(ident)
    return report, request_ns, stopped_ns, owners, steps

def measured_transition(session, manifest, phase, route, out, repeated_moves, output_timing,
                        profile_seconds, settle_seconds):
    profile_path = out / 'profile.json'
    log_start = session.instance_log.stat().st_size
    count = concurrent_count(phase)
    owners = steps = None
    if count:
        report, request_ns, stopped_ns, owners, steps = concurrent_transition(
            session, count, out, repeated_moves, profile_seconds, settle_seconds)
        ident = None
    elif phase == 'open':
        ident = 'smoke-bench-open'
        if session.lookup(ident):
            session.close(ident)
        session.hc('hyprimate:profile', 'start')
        request_ns = time.monotonic_ns()
        session.send('open', ident, width=440, height=300, construction='light')
    elif phase in ('move', 'resize'):
        ident = 'smoke-bench-' + phase
        client = prepare_window(session, ident)
        if phase == 'resize':
            sweep(session, client, MOVE_TARGET)
        time.sleep(settle_seconds)
        client = session.lookup(ident)
        session.hc('hyprimate:profile', 'start')
        request_ns = time.monotonic_ns()
        if phase == 'move':
            if repeated_moves:
                steps = repeated_move_sweeps(
                    session, [(client['address'], client['at'], MOVE_TARGET)], request_ns)
            else:
                sweep(session, client, MOVE_TARGET)
        else:
            resize_sweep(session, client, RESIZED_GEOMETRY['size'])
    else:
        ident = 'smoke-bench-close'
        prepare_window(session, ident)
        time.sleep(settle_seconds)
        session.hc('hyprimate:profile', 'start')
        request_ns = time.monotonic_ns()
        session.send('close', ident)
    if not count:
        deadline = request_ns / 1e9 + profile_seconds
        time.sleep(max(0, deadline - time.monotonic()))
        report = json.loads(session.hc('hyprimate:profile', 'stop'))
        stopped_ns = time.monotonic_ns()
    if phase == 'move' and repeated_moves:
        moved = session.lookup(ident)
        if not moved or moved['address'] != client['address'] or moved['at'] != client['at']:
            raise RuntimeError(('repeated move did not return to its starting position', moved, client))
    evidence.save(profile_path, report)
    client = session.lookup(ident) if ident else None
    measured_geometry = size(client)
    expected_geometry = RESIZED_GEOMETRY if phase == 'resize' else GEOMETRY
    if not count and phase != 'close' and measured_geometry != expected_geometry:
        raise RuntimeError(('measured geometry mismatch', phase, measured_geometry, expected_geometry))
    if not count and phase == 'close' and measured_geometry is not None:
        raise RuntimeError(('fixed Smoke close did not retire the client', measured_geometry))

    with session.instance_log.open(errors='replace') as stream:
        stream.seek(log_start)
        log_slice = stream.read()
    fallback = [line for line in log_slice.splitlines() if 'using native fallback' in line]
    if fallback:
        raise RuntimeError(('native fallback during measured transition', fallback))
    if report.get('dropped_style_samples', 0) or report.get('dropped_monitor_samples', 0):
        raise RuntimeError('profiler dropped style or monitor observations')
    timing = report.get('output_timing', {})
    timing_monitors = {}
    if output_timing:
        if not timing.get('enabled'):
            raise RuntimeError('output timing was requested but is not enabled in profile')
        for monitor in timing.get('monitors', []):
            monitor_id = monitor.get('id')
            if monitor_id is None or str(monitor_id) in timing_monitors:
                raise RuntimeError(('missing or duplicate output timing monitor id', monitor_id))
            timing_monitors[str(monitor_id)] = {
                metric: monitor.get(metric, {}) for metric in OUTPUT_TIMING_METRICS}
    elif timing.get('enabled'):
        raise RuntimeError('output timing unexpectedly enabled without --output-timing')

    key = 'smoke' if route == 'native' else 'shader'
    operation = PHASES[base_phase(phase)][0]
    rows = [row for row in report.get('styles', []) if row.get('domain') == 'window'
            and row.get('style') == key and row.get('operation') == operation]
    others = [row for row in report.get('styles', []) if row.get('domain') == 'window'
              and row.get('style') in ('smoke', 'shader') and row.get('style') != key
              and row.get('drawn_frames', 0)]
    if len(rows) != 1 or rows[0].get('drawn_frames', 0) < 8 or others:
        raise RuntimeError(('incorrect or absent Smoke transition route', phase, key, rows, others))

    if ident and session.lookup(ident):
        session.close(ident)
    return {'route': route, 'phase': phase, 'row': rows[0],
            'profile': str(profile_path), 'geometry': measured_geometry,
            'close_isolation': next((row for row in report.get('styles', [])
                                     if row.get('domain') == 'window' and row.get('style') == 'shader'
                                     and row.get('operation') == 'close-isolation'), None),
            'owners': owners, 'move_steps': steps,
            'request_monotonic_ns': request_ns,
            'profile_stop_reply_monotonic_ns': stopped_ns,
            'memory': report.get('memory'),
            'gpu_status': report.get('gpu_status'),
            'gpu_disjoint_events': report.get('gpu_disjoint_events'),
            'gpu_dropped_samples': report.get('gpu_dropped_samples'),
            'gpu_timing_valid': (report.get('gpu_status') == 'available'
                                 and report.get('gpu_disjoint_events') == 0
                                 and report.get('gpu_dropped_samples') == 0
                                 and rows[0].get('gpu', {}).get('samples', 0) > 0),
            'output_timing_enabled': timing.get('enabled', False),
            'output_timing_drops': timing.get('drops', {}),
            'output_timing_valid': (timing.get('enabled', False) and not any(
                timing.get('drops', {}).get(name, 0) for name in OUTPUT_TIMING_DROPS)),
            'output_timing_monitors': timing_monitors,
            'estimated_missed_refreshes': (rows[0].get('estimated_missed_refreshes')
                                           if rows[0].get('presentation_intervals', {}).get('samples', 0)
                                           else None),
            'dropped_style_samples': report.get('dropped_style_samples', 0),
            'dropped_monitor_samples': report.get('dropped_monitor_samples', 0),
            'fallback_lines': fallback,
            'sized_workbuffer_allocations': log_slice.count(' sized workbuffer" created')}


def trial(session, manifest, phase, route, warmup, out, repeated_moves, output_timing,
          duration_ms, profile_seconds, settle_seconds):
    configure_route(session, manifest, phase, route, duration_ms)
    time.sleep(settle_seconds)
    ident = 'smoke-bench-warmup'
    for _ in range(warmup):
        prepare_window(session, ident)
        time.sleep(settle_seconds)
        session.close(ident)
        time.sleep(settle_seconds)
    result = measured_transition(session, manifest, phase, route, out, repeated_moves, output_timing,
                                 profile_seconds, settle_seconds)
    result['monitor'] = monitor_evidence(session)
    return result


def run_pair(session, pair, manifest, warmup, phases, repeated_moves, output_timing, duration_ms):
    scaled_monitor(session, 1)
    result = {}
    order = GROUPS if pair % 2 == 0 else GROUPS[::-1]
    for phase in phases:
        result[phase] = {}
        for name in order:
            route = 'package' if name == 'package' else 'native'
            folder = session.out / phase / name
            folder.mkdir(parents=True)
            profile_seconds, settle_seconds = phase_timing(phase, repeated_moves, duration_ms)
            item = trial(session, manifest, phase, route, warmup, folder, repeated_moves, output_timing,
                         duration_ms, profile_seconds, settle_seconds)
            item.update(pair=pair, group=name, route_order=order.index(name),
                        route_order_groups=list(order), owner_count=concurrent_count(phase) or 1)
            evidence.save(folder / 'result.json', item)
            result[phase][name] = item
    return result


def series_summary(series):
    return {'samples': series.get('samples', 0),
            'retained_samples': series.get('retained_samples', 0),
            **{name + '_ms': series.get(name + '_ms') for name in ('p50', 'p95', 'p99')}}


def scope_summaries(observations):
    result = []
    for item in observations:
        row = item['row']
        cpu = {phase: {category: series_summary(series) for category, series in categories.items()}
               for phase, categories in row.get('cpu', {}).items()}
        gpu = series_summary(row.get('gpu', {}))
        frame_cpu = series_summary(row.get('frame_submission_cpu', {}))
        frame_gpu = series_summary(row.get('frame_gpu_query_sum', {}))
        result.append({'profile': item['profile'], 'cpu': cpu, 'gpu': gpu,
                       'frame_submission_cpu': frame_cpu,
                       'frame_gpu_query_sum': frame_gpu,
                       'frame_metrics_complete': (
                           frame_cpu['retained_samples'] >= MIN_SAMPLES
                           and frame_gpu['retained_samples'] >= MIN_SAMPLES)})
    return result


def paired_observation_vectors(groups, metrics):
    vectors = {}
    for metric in metrics:
        vectors[metric] = {}
        for percentile in ('p50', 'p95', 'p99'):
            pairs = []
            for index, native in enumerate(groups['native']):
                pair_id = native['pair']
                observations = {name: next((item for item in items if item['pair'] == pair_id), None)
                                for name, items in groups.items()}
                values = {}
                validity = {}
                for name, item in observations.items():
                    row = item['row'] if item else {}
                    if metric.startswith('output_timing:'):
                        monitor_id, timing_metric = metric[len('output_timing:'):].rsplit(':', 1)
                        series = (item.get('output_timing_monitors', {}).get(
                            monitor_id, {}).get(timing_metric, {}) if item else {})
                        if item and not item.get('output_timing_valid'):
                            series = {**series, 'retained_samples': 0}
                    else:
                        series = row.get(metric, {})
                    value = series.get(percentile + '_ms')
                    valid = (series.get('retained_samples', 0) >= MIN_SAMPLES
                             and value is not None and value > 0)
                    values[name] = value
                    validity[name] = valid
                pairs.append({
                    'pair_id': pair_id,
                    'route_order': (observations['native'].get('route_order_groups')
                                    if observations['native'] else None),
                    'owner_count': (observations['native'].get('owner_count')
                                    if observations['native'] else None),
                    'metric_key': metric,
                    'scope': metric,
                    'percentile': percentile,
                    'units': 'ms',
                    'values': values,
                    'validity': validity,
                })
            vectors[metric][percentile] = pairs
    return vectors
    


def cadence_diagnostics(groups, metric):
    return {name: [{'profile': item['profile'], 'samples': item['row'][metric].get('samples', 0),
                    'retained_samples': item['row'][metric].get('retained_samples', 0),
                    'series': item['row'][metric]} for item in observations]
            for name, observations in groups.items()}

def output_timing_comparisons(groups):
    monitor_ids = sorted({monitor_id for items in groups.values() for item in items
                          for monitor_id in item['output_timing_monitors']})
    monitor_gate = monitor_comparison(groups)
    if not monitor_ids:
        return (monitor_gate if monitor_gate['verdict'] != 'comparable'
                else {'verdict': 'incomparable', 'reason': 'output timing monitors missing'})
    comparisons = {}
    for monitor_id in monitor_ids:
        metric_results = {}
        for metric in OUTPUT_TIMING_METRICS:
            pair_groups = {
                name: [{'monitor': item.get('monitor'), 'row': {metric: (
                    {**item['output_timing_monitors'].get(monitor_id, {}).get(metric, {}),
                     'retained_samples': 0}
                    if not item['output_timing_valid']
                    else item['output_timing_monitors'].get(monitor_id, {}).get(metric, {}))}}
                       for item in items]
                for name, items in groups.items()}
            missing = any(monitor_id not in item['output_timing_monitors']
                          for items in groups.values() for item in items)
            metric_results[metric] = {
                percentile: (monitor_gate if monitor_gate['verdict'] != 'comparable'
                             else {'verdict': 'incomparable', 'reason': 'output timing monitor missing'}
                             if missing else comparable_compare(pair_groups, metric, percentile))
                for percentile in ('p50', 'p95', 'p99')}
        comparisons[monitor_id] = metric_results
    return comparisons


def output_timing_profiles(groups):
    profiles = {}
    for name, items in groups.items():
        profiles[name] = []
        for item in items:
            monitor_series = item['output_timing_monitors']
            profiles[name].append({
                'profile': item['profile'],
                'enabled': item['output_timing_enabled'],
                'valid': item['output_timing_valid'],
                'drops': item['output_timing_drops'],
                'monitors': {monitor_id: {
                    metric: {'samples': series.get('samples', 0),
                             'retained_samples': series.get('retained_samples', 0),
                             **{key + '_ms': series.get(key + '_ms')
                                for key in ('p50', 'p95', 'p99')}}
                    for metric, series in metrics.items()}
                    for monitor_id, metrics in monitor_series.items()},
            })
    return profiles


def atomic_save(path, data):
    """Publish a complete JSON document without exposing a partial write."""
    fd, temporary = tempfile.mkstemp(prefix='.' + path.name + '.', dir=path.parent)
    try:
        with os.fdopen(fd, 'w') as stream:
            json.dump(data, stream, indent=2)
            stream.write('\n')
            stream.flush()
            os.fsync(stream.fileno())
        os.replace(temporary, path)
    finally:
        if os.path.exists(temporary):
            os.unlink(temporary)


def matching_provenance(saved, expected):
    """Compare all recorded experiment settings, except invocation details."""
    return json.loads(json.dumps(
        {key: value for key, value in saved.items() if key != 'command'})) == json.loads(json.dumps(
            {key: value for key, value in expected.items() if key != 'command'}))


def load_pair(path, pair, phases, output_timing):
    """Return a complete, identity-checked pair, or None for a partial slot."""
    try:
        with (path / 'paired-result.json').open() as stream:
            data = json.load(stream)
        if (not isinstance(data, dict)
                or set(data) != set(phases) | {'device', 'evidence_backend'}
                or not isinstance(data['device'], dict)
                or not isinstance(data['evidence_backend'], str)
                or not data['evidence_backend']):
            return None
        order = list(GROUPS if pair % 2 == 0 else GROUPS[::-1])
        required = ('row', 'profile', 'monitor', 'memory', 'gpu_status',
                    'gpu_timing_valid', 'estimated_missed_refreshes', 'close_isolation',
                    'output_timing_enabled', 'output_timing_drops',
                    'output_timing_valid', 'output_timing_monitors')
        for phase in phases:
            groups = data[phase]
            if not isinstance(groups, dict) or set(groups) != set(GROUPS):
                return None
            for name in GROUPS:
                item = groups[name]
                if (not isinstance(item, dict) or any(key not in item for key in required)
                        or not isinstance(item['row'], dict)
                        or not isinstance(item['monitor'], dict)
                        or any(not isinstance(item['row'].get(metric), dict)
                               for metric in CADENCE_METRICS)
                        or not isinstance(item['row'].get('cpu', {}), dict)
                        or any(not isinstance(categories, dict) or
                               any(not isinstance(series, dict) for series in categories.values())
                               for categories in item['row'].get('cpu', {}).values())
                        or any(not isinstance(item['row'].get(metric, {}), dict)
                               for metric in ('gpu', 'frame_submission_cpu', 'frame_gpu_query_sum'))
                        or not isinstance(item['output_timing_drops'], dict)
                        or not isinstance(item['output_timing_monitors'], dict)
                        or type(item.get('pair')) is not int or item['pair'] != pair
                        or item.get('group') != name or item.get('phase') != phase
                        or item.get('route') != ('package' if name == 'package' else 'native')
                        or item.get('route_order') != order.index(name)
                        or item.get('route_order_groups') != order
                        or item.get('owner_count') != (concurrent_count(phase) or 1)
                        or item['output_timing_enabled'] is not output_timing):
                    return None
        return data
    except (OSError, ValueError, TypeError):
        return None


def preserve_partial(path):
    """Move an incomplete slot aside without overwriting earlier attempts."""
    index = 1
    while True:
        destination = path.with_name(f'{path.name}.partial-{index}')
        if not destination.exists():
            path.rename(destination)
            return destination
        index += 1


def phase_timing(phase, repeated_moves, duration_ms):
    profile = REPEATED_PROFILE_SECONDS if repeated_moves and base_phase(phase) == 'move' else PROFILE_SECONDS
    settle = SETTLE_SECONDS
    if duration_ms is not None:
        minimum = duration_ms / 1000.0 + 2.35
        profile = max(profile, PROFILE_SECONDS, minimum)
        settle = max(settle, profile, minimum)
    return profile, settle


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--plugin', type=Path, required=True)
    parser.add_argument('--manifest', type=Path, required=True, help='staged ordinary Smoke package effect.json')
    parser.add_argument('--render-node', type=Path,
                        help='override the active compositor GPU DRM render node')
    parser.add_argument('--output', '--out', type=Path, required=True)
    parser.add_argument('--concurrency', type=int, choices=CONCURRENT_COUNTS, nargs='+',
                        default=[], metavar='N',
                        help='add matched simultaneous-move workloads (N: 1, 2, 4, or 8)')
    parser.add_argument('--repeated-moves', action='store_true',
                        help='profile eight scheduled back-and-forth move sweeps over 9 seconds')
    parser.add_argument('--pairs', type=int, default=MIN_PAIRS)
    parser.add_argument('--warmup', type=int, default=1)
    parser.add_argument('--phase', choices=('all', *PHASES), default='all',
                        help='retime one affected phase without changing its controls')
    parser.add_argument('--phase-duration-ms', type=int, metavar='MS',
                        help='override the selected phase duration (1–60000 ms)')
    parser.add_argument('--output-timing', action='store_true',
                        help='enable callback-interval-through-GPU-completion diagnostics in the private compositor')
    parser.add_argument('--cpu-affinity', metavar='CPU_LIST')
    parser.add_argument('--resume', action='store_true', help='continue a matching existing run')
    parser.add_argument('--max-new-pairs', type=int, metavar='N',
                        help='run at most N missing pairs in this invocation')
    diagnostic_mode = os.environ.get('HYPRIMATE_SMOKE_PRIVATE_DIAGNOSTICS')
    if diagnostic_mode not in (None, '', 'lifecycle', 'timing'):
        parser.error('HYPRIMATE_SMOKE_PRIVATE_DIAGNOSTICS must be lifecycle or timing')
    args = parser.parse_args()
    if args.pairs < MIN_PAIRS or args.warmup < 1:
        parser.error(f'--pairs must be at least {MIN_PAIRS} and --warmup must be positive')
    if args.max_new_pairs is not None and args.max_new_pairs < 1:
        parser.error('--max-new-pairs must be positive')
    if args.phase_duration_ms is not None:
        if not 1 <= args.phase_duration_ms <= 60000:
            parser.error('--phase-duration-ms must be between 1 and 60000')
        if args.phase == 'all':
            parser.error('--phase-duration-ms requires a single --phase')
        if args.concurrency and args.phase != 'move':
            parser.error('--phase-duration-ms with concurrency requires --phase move')
    plugin = args.plugin.resolve(strict=True)
    manifest = args.manifest.resolve(strict=True)
    node = evidence.resolve_render_node(args.render_node)
    if not node.is_char_device():
        parser.error('--render-node must be a DRM character device')
    phases = (tuple(PHASES) if args.phase == 'all' else (args.phase,)) + tuple(
        f'concurrent-{count}' for count in dict.fromkeys(args.concurrency))
    phase_config = {name: {'duration_ms': PHASES[base_phase(name)][1],
                           'direction': PHASES[base_phase(name)][2]}
                    for name in phases}
    if args.phase_duration_ms is not None:
        for name in phases:
            profile, settle = phase_timing(name, args.repeated_moves, args.phase_duration_ms)
            phase_config[name].update(duration_ms=args.phase_duration_ms,
                                      profile_seconds_from_request=profile,
                                      settle_seconds=settle)
    for name in phases:
        if concurrent_count(name):
            phase_config[name].update(owner_count=concurrent_count(name), geometry=CONCURRENT_SIZE,
                                      movement='10 batched steps, 30x20 pixels per owner')
        if args.repeated_moves and base_phase(name) == 'move':
            phase_config[name]['movement'] = {
                'sweeps': REPEATED_SWEEPS, 'steps_per_sweep': 10,
                'sweep_period_seconds': REPEATED_SWEEP_PERIOD_SECONDS,
                'step_period_seconds': REPEATED_STEP_SECONDS,
                'profile_seconds_from_request': phase_timing(name, True, args.phase_duration_ms)[0],
                'pattern': 'alternate between initial position and move target',
                'target': ('30x20 pixel offset per owner' if concurrent_count(name)
                           else list(MOVE_TARGET)),
                'scheduling': 'absolute monotonic deadlines; owners batched per step',
            }
    out = args.output.resolve()
    if 'close' in phase_config:
        phase_config['close']['placement'] = 'fixed'
    if 'resize' in phase_config:
        phase_config['resize']['target_geometry'] = RESIZED_GEOMETRY
    provenance = {
        'command': sys.argv, 'plugin': str(plugin),
        'plugin_sha256': evidence.construction.digest(plugin),
        'manifest': str(manifest),
        'package_files_sha256': {str(path): evidence.construction.digest(path)
                                 for path in sorted(manifest.parent.iterdir()) if path.is_file()},
        'render_node': str(node), 'pairs': args.pairs,
        'output_timing_enabled': args.output_timing,
        'independent_set': 'one fresh private Hyprland compositor per pair',
        'schedule': 'native/native control A/A and native/package A/B; order reversed each pair',
        'phases': phase_config,
        'variation': 0, 'geometry': GEOMETRY,
        'warmup_transitions_per_route_and_phase': args.warmup,
        'settle_seconds': SETTLE_SECONDS, 'profile_seconds_from_request': PROFILE_SECONDS,
        'repeated_move_profile_seconds_from_request': (
            REPEATED_PROFILE_SECONDS if args.repeated_moves else None),
        'cpu_affinity': args.cpu_affinity,
        'quiet_lock': '/tmp/hyprimate-compute-timing.lock (exclusive nonblocking)',
        'minimum_retained_samples_per_observation': MIN_SAMPLES,
        'comparison': 'existing paired exact 95% interval and same-route noise/drift gate; diagnostic only',
        'limitations': 'Private nested compositor, not end-to-end physical display performance; output timing '
                       'is callback-interval wall time through GPU completion at plugin callback end, not a '
                       'complete physical frame. Scope values are per-profile and inclusive only as defined '
                       'by profiler. Package and native scopes may differ. No screenshots are taken during '
                       'measured transitions.'}
    if diagnostic_mode:
        provenance['private_diagnostics'] = diagnostic_mode
    if args.phase_duration_ms is not None:
        provenance['settle_seconds'] = phase_config[args.phase]['settle_seconds']
        provenance['profile_seconds_from_request'] = phase_config[args.phase]['profile_seconds_from_request']
        if args.repeated_moves and args.phase == 'move':
            provenance['repeated_move_profile_seconds_from_request'] = phase_config[args.phase]['profile_seconds_from_request']
    results = {phase: {name: [] for name in GROUPS} for phase in phases}
    with open('/tmp/hyprimate-compute-timing.lock', 'w') as lane:
        fcntl.flock(lane, fcntl.LOCK_EX | fcntl.LOCK_NB)
        if args.resume:
            try:
                with (out / 'provenance.json').open() as stream:
                    saved_provenance = json.load(stream)
            except (OSError, ValueError) as exc:
                parser.error(f'cannot read resume provenance: {exc}')
            if not isinstance(saved_provenance, dict) or not matching_provenance(saved_provenance, provenance):
                parser.error('resume provenance does not match the requested experiment')
        else:
            out.mkdir(parents=True, exist_ok=False)
            atomic_save(out / 'provenance.json', provenance)
        pairs = {pair: load_pair(out / f'{pair:03d}', pair, phases, args.output_timing)
                 for pair in range(args.pairs)} if args.resume else {}
        missing = [pair for pair in range(args.pairs) if pairs.get(pair) is None]
        if missing:
            # An older summary must not be mistaken for a complete current run.
            if (out / 'summary.json').exists():
                preserve_partial(out / 'summary.json')
            atomic_save(out / 'status.json', {
                'status': 'INCOMPLETE', 'completed_pairs': args.pairs - len(missing),
                'required_pairs': args.pairs, 'missing_pairs': missing,
                'qualified': False})
        selected = missing[:args.max_new_pairs]
        if selected:
            evidence.quiet_environment(out, node=node)
        for pair in selected:
            path = out / f'{pair:03d}'
            if path.exists():
                preserve_partial(path)
            paired = evidence.session_run(
                path, plugin, node, 'native',
                lambda session, pair=pair: run_pair(session, pair, manifest, args.warmup, phases,
                                                   args.repeated_moves, args.output_timing,
                                                   args.phase_duration_ms),
                cpu_affinity=args.cpu_affinity,
                child_env={
                    'HYPRIMATE_OUTPUT_TIMING': '1' if args.output_timing else '0',
                    **({'HYPRIMATE_SMOKE_PRIVATE_DIAGNOSTICS': diagnostic_mode}
                       if diagnostic_mode else {})},
                parent_mode=(1440, 900))
            atomic_save(path / 'paired-result.json', paired)
            if load_pair(path, pair, phases, args.output_timing) is None:
                raise RuntimeError(f'new pair {pair} has invalid result metadata')
            pairs[pair] = paired
            missing.remove(pair)
            atomic_save(out / 'status.json', {
                'status': 'INCOMPLETE', 'completed_pairs': args.pairs - len(missing),
                'required_pairs': args.pairs, 'missing_pairs': missing,
                'qualified': False})
        if missing:
            print(f'Paired Smoke diagnostic INCOMPLETE: {args.pairs - len(missing)}/{args.pairs} pairs in {out}.')
            return
        for pair in range(args.pairs):
            paired = pairs[pair]
            for phase in phases:
                for name in GROUPS:
                    results[phase][name].append(paired[phase][name])

        summary = {}
        for phase, groups in results.items():
            comparisons = {metric: {percentile: comparable_compare(
                groups, metric, percentile) for percentile in ('p50', 'p95', 'p99')}
                for metric in CADENCE_METRICS}
            frame_comparisons = {
                metric: {percentile: comparable_compare(groups, metric, percentile)
                    for percentile in ('p50', 'p95', 'p99')}
                for metric in ('frame_submission_cpu', 'frame_gpu_query_sum')}
            frame_profiles = {name: scope_summaries(items) for name, items in groups.items()}
            aggregate_metrics = [*CADENCE_METRICS, 'frame_submission_cpu', 'frame_gpu_query_sum']
            if args.output_timing:
                monitor_ids = sorted({monitor_id for items in groups.values() for item in items
                                      for monitor_id in item['output_timing_monitors']})
                aggregate_metrics.extend(
                    f'output_timing:{monitor_id}:{metric}'
                    for monitor_id in monitor_ids for metric in OUTPUT_TIMING_METRICS)
            aggregate_vectors = paired_observation_vectors(groups, aggregate_metrics)
            frame_completeness = {
                name: {metric: {
                    'missing': sum(profile[metric]['samples'] == 0 for profile in profiles),
                    'incomplete': sum(
                        0 < profile[metric]['samples'] and
                        profile[metric]['retained_samples'] < MIN_SAMPLES for profile in profiles),
                    'complete': sum(
                        profile[metric]['retained_samples'] >= MIN_SAMPLES for profile in profiles)}
                    for metric in ('frame_submission_cpu', 'frame_gpu_query_sum')}
                for name, profiles in frame_profiles.items()}
            timing_profiles = output_timing_profiles(groups)
            output_timing_validity = {
                name: {
                    'profiles': len(profiles),
                    'enabled_profiles': sum(profile['enabled'] for profile in profiles),
                    'profiles_with_drops': sum(any(profile['drops'].get(key, 0)
                                                    for key in OUTPUT_TIMING_DROPS)
                                               for profile in profiles),
                    'monitor_counts': {
                        monitor_id: {
                            metric: {
                                'missing': sum(profile['monitors'].get(monitor_id, {}).get(metric, {}).get(
                                    'samples', 0) == 0 for profile in profiles),
                                'incomplete': sum(0 < profile['monitors'].get(monitor_id, {}).get(
                                    metric, {}).get('samples', 0) and
                                    profile['monitors'].get(monitor_id, {}).get(metric, {}).get(
                                        'retained_samples', 0) < MIN_SAMPLES for profile in profiles),
                                'valid': sum(profile['enabled'] and not any(
                                    profile['drops'].get(key, 0) for key in OUTPUT_TIMING_DROPS) and
                                    profile['monitors'].get(monitor_id, {}).get(metric, {}).get(
                                        'retained_samples', 0) >= MIN_SAMPLES for profile in profiles)}
                            for metric in OUTPUT_TIMING_METRICS}
                        for monitor_id in sorted({monitor for profile in profiles
                                                  for monitor in profile['monitors']})}
                } for name, profiles in timing_profiles.items()}
            summary[phase] = {
                'frame_cost_comparisons': frame_comparisons,
                'frame_costs_per_profile': frame_profiles,
                'frame_cost_sample_completeness': frame_completeness,
                'comparisons': comparisons,
                'paired_aggregate_observation_vectors': aggregate_vectors,
                'individual_scope_samples': {
                    'available': False,
                    'reason': 'saved profile documents contain aggregate quantiles, not raw individual scope samples'},
                'cpu_setup_distributions_per_profile': {
                    name: [{'profile': item['profile'],
                            'setup': scope_summaries([item])[0]['cpu'].get('setup', {}),
                            'warm_draw_and_update': {
                                phase_name: categories for phase_name, categories in
                                scope_summaries([item])[0]['cpu'].items()
                                if phase_name != 'setup'}}
                           for item in items] for name, items in groups.items()},
                **({'package_close_isolation_capture_per_profile': [
                    {'profile': item['profile'], 'cpu_capture': item['close_isolation'].get('cpu', {}).get('capture')
                     if item['close_isolation'] else None}
                    for item in groups['package']]} if phase == 'close' else {}),
                'cpu_gpu_scope_quantiles_per_profile': {
                    name: scope_summaries(items) for name, items in groups.items()},
                'output_timing_comparisons': (output_timing_comparisons(groups)
                                              if args.output_timing else {}),
                'output_timing_per_profile': timing_profiles,
                'output_timing_validity': output_timing_validity,
                'output_timing_note': 'Optional output_timing measures per-monitor callback-interval wall '
                                      'time through GPU completion at the end of the plugin callback; it is '
                                      'not a complete physical-frame or presentation metric. Monitor '
                                      'series are kept separate; no cross-monitor sum or aggregation is '
                                      'performed.',
                'memory_timer_and_refresh_per_profile': {
                    name: [{'profile': item['profile'],
                            'process_memory': item['memory'],
                            'style_memory': item['row'].get('memory'),
                            'gpu_status': item['gpu_status'],
                            'gpu_timing_valid': item['gpu_timing_valid'],
                            'presentation_events': item['row'].get('presentation_events'),
                            'untimestamped_presentation_events': item['row'].get('untimestamped_presentation_events'),
                            'late_presentation_intervals': item['row'].get('late_presentation_intervals'),
                            'estimated_missed_refreshes': item['estimated_missed_refreshes']}
                           for item in items] for name, items in groups.items()},
                'not_measured': ['package configuration IPC and JIT time outside the profile',
                                 'total cold first GPU draw',
                                 'cold-start and transfer metrics',
                                 'total memory allocation and physical VRAM residency'],
                'cadence_series_per_profile': {
                    metric: cadence_diagnostics(groups, metric) for metric in CADENCE_METRICS},
                'sample_counts': {name: [{
                    'profile': item['profile'],
                    'drawn_frames': item['row'].get('drawn_frames', 0),
                    'cpu': {phase_name: {key: value.get('retained_samples', 0)
                                         for key, value in fields.items()}
                            for phase_name, fields in item['row'].get('cpu', {}).items()},
                    'gpu': item['row'].get('gpu', {}).get('retained_samples', 0),
                    **{metric: item['row'].get(metric, {}).get('retained_samples', 0)
                       for metric in CADENCE_METRICS}}
                    for item in items] for name, items in groups.items()},
                'fallback_proof': {name: [item.get('fallback_lines', []) for item in items]
                                   for name, items in groups.items()},
                'cadence_note': 'Timestamped presentation intervals and callback arrival intervals are '
                                'reported separately; missed refreshes are estimates from timestamped '
                                'intervals, not per-image scanout guarantees.',
                'memory_note': 'Process RSS is compositor-wide; known style resource peaks are sampled '
                               'lower bounds, not total allocation or physical VRAM residency.',
                'scope_note': 'frame_submission_cpu is CPU draw/submission work only. '
                              'frame_gpu_query_sum sums GPU queries, which may be non-overlapping '
                              'and is not elapsed full-frame GPU time. Per-profile quantiles and '
                              'missing/incomplete sample counts are reported separately. The '
                              'package-only close isolation capture is reported separately and is '
                              'not paired against native/control observations. Other CPU/GPU scope '
                              'samples are individual invocations, not per-frame sums across '
                              'concurrent owners; frame associations are unavailable for those '
                              'scopes. GPU validity requires available timers, samples, and no '
                              'disjoint events or dropped samples.',
                'concurrency_note': 'Concurrent observations are aggregate N-owner workloads, not per-owner latency or a 4-vs-1 ratio. '
                                    'Visible mapped owners and the aggregate route are checked; saved profiles '
                                    'contain profiler summaries, not raw individual scope samples.',
                'diagnostic_only': True,
                'interpretation': 'Absolute per-profile CPU/GPU quantiles and cadence are evidence for '
                                   'these matched private workloads only; a passed statistical gate is '
                                   'not universal end-to-end performance or retirement qualification.'}
        atomic_save(out / 'summary.json', summary)
        atomic_save(out / 'status.json', {
            'status': 'COMPLETE', 'completed_pairs': args.pairs,
            'required_pairs': args.pairs, 'missing_pairs': [],
            'qualified': False})
    print(f'Paired Smoke diagnostic written to {out}; not universal performance or qualification.')


if __name__ == '__main__':
    main()

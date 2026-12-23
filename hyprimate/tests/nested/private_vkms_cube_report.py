#!/usr/bin/env python3
"""Parse the private vkms Cube serial protocol without inventing missing evidence."""
import json
import re
import statistics

import compute_evidence as evidence
import workspace_package_bench as bench


def report(output, stage, kernel, command, returncode, text):
    registration = json.loads((output / 'preregistration.json').read_text())
    preflight = registration.get('mode') == 'preflight'
    observations = []
    current = None
    errors = []
    in_log = False
    for line in text.splitlines():
        if line in ('CUBE_LOG_BEGIN', 'CUBE_FAILURE_LOG_BEGIN'):
            in_log = True
            continue
        if in_log and (line.endswith('CUBE_LOG_END') or line.endswith('CUBE_FAILURE_LOG_END')):
            marker = 'CUBE_FAILURE_LOG_END' if line.endswith('CUBE_FAILURE_LOG_END') else 'CUBE_LOG_END'
            if current is not None:
                current['log'] += line[:-len(marker)] + '\n'
            in_log = False
            continue
        if in_log:
            if current is not None:
                current['log'] += line + '\n'
            continue
        match = re.match(r'^CUBE_(BEGIN|END|COMMAND|MEMORY|MONITORS|SCENE|PROFILE|PROFILE_TIMING|WARMUP_PROFILE|ACTIVE|FOCUS|CONFIG) (.*)$', line)
        if not match:
            if line.startswith('CUBE_ERROR '):
                errors.append(line)
            continue
        kind, value = match.groups()
        try:
            value = json.loads(value)
        except ValueError:
            errors.append('invalid JSON in ' + line[:200])
            continue
        if kind == 'BEGIN':
            current = {'begin': value, 'commands': [], 'memory': [], 'focus': [], 'config': [], 'log': ''}
            observations.append(current)
        elif current is None:
            errors.append('record before observation: ' + kind)
        elif kind in ('COMMAND', 'MEMORY', 'FOCUS', 'CONFIG'):
            current[kind.lower() + ('s' if kind == 'COMMAND' else '')].append(value)
        else:
            current[kind.lower()] = value
    groups = {name: [] for name in ('control_a', 'control_b', 'native', 'package')}
    scene_reference = None
    monitor_reference = None
    for observation in observations:
        begin = observation['begin']
        name = begin.get('name')
        if name not in groups:
            errors.append(f'unknown observation {begin}')
            continue
        groups[name].append(observation)
        profile = observation.get('profile', {})
        key = 'shader' if name == 'package' else 'cube'
        rows = [r for r in profile.get('styles', []) if r.get('domain') == 'workspace'
                and r.get('style') == key and r.get('operation') == 'transition']
        other = [r for r in profile.get('styles', []) if r.get('domain') == 'workspace'
                 and r.get('style') != key and r.get('drawn_frames', 0)]
        if len(rows) != 1 or other:
            errors.append(f'{begin}: route integrity failed')
        else:
            observation['row'] = rows[0]
            if rows[0].get('drawn_frames', 0) < (1 if preflight else bench.MIN_SAMPLES):
                errors.append(f'{begin}: insufficient drawn frames')
            if rows[0].get('presentation_intervals', {}).get('samples', 0) < 1:
                errors.append(f'{begin}: no timestamped presentation intervals')
            if rows[0].get('untimestamped_presentation_events', 0):
                errors.append(f'{begin}: untimestamped presentations')
        scene = sorted((client.get('workspace', {}).get('id'), tuple(client.get('at', [])),
                        tuple(client.get('size', [])), client.get('class'), client.get('monitor'))
                       for client in observation.get('scene', []) if client.get('mapped'))
        if len(scene) != 2 or [item[0] for item in scene] != [1, 2]:
            errors.append(f'{begin}: scene does not contain one mapped client per workspace')
        elif scene_reference is None:
            scene_reference = scene
        elif scene != scene_reference:
            errors.append(f'{begin}: client topology drifted from first observation')
        monitors = observation.get('monitors', [])
        topology = [(m.get('name'), m.get('width'), m.get('height'), m.get('refreshRate'),
                     m.get('scale'), m.get('vrr')) for m in monitors]
        if monitor_reference is None:
            monitor_reference = topology
        elif topology != monitor_reference:
            errors.append(f'{begin}: output topology or refresh drifted')
        if profile.get('dropped_style_samples', 0) or profile.get('dropped_monitor_samples', 0):
            errors.append(f'{begin}: dropped profile samples')
        phases = [sample.get('phase') for sample in observation['memory']]
        if not all(phase in phases for phase in ('startup', 'before', 'measured', 'after')):
            errors.append(f'{begin}: missing compositor RSS/PSS samples')
        if observation.get('active', {}).get('id') != 1 or 'end' not in observation:
            errors.append(f'{begin}: workload did not return and complete')
        log = observation['log']
        observation['workspace_diagnostics'] = [line for line in log.splitlines()
                                                if '[hyprimate]' in line and 'workspace' in line.lower()]
        if not (re.search(r'Renderer: (?:llvmpipe|softpipe)', log, re.I)
                and 'OpenGL ES 3.0 ' in log and 'DRM driver information: vkms' in log):
            errors.append(f'{begin}: guest renderer or vkms not verified')
        # Logs remain in serial.log; the machine-readable result need not duplicate them.
        del observation['log']
    if returncode or 'HYPR_GUEST_EXIT 0' not in text or 'CUBE_COMPLETE' not in text:
        errors.append(f'guest did not complete (QEMU status {returncode}); see serial.log')
    for name, items in groups.items():
        expected = ([0] if name in ('native', 'package') else []) if preflight else list(range(8))
        if [x['begin'].get('pair') for x in items] != expected:
            errors.append(f'{name}: missing or out-of-order pairs')
    comparisons = {}
    if not errors and not preflight:
        for metric in ('draw_intervals', 'presentation_intervals'):
            comparisons[metric] = {p: bench.compare(groups['native'], groups['package'],
                                                     groups['control_a'], groups['control_b'], metric, p)
                                   for p in ('p50', 'p95', 'p99')}
        for field in ('rss_bytes', 'pss_bytes'):
            values = {name: [max(s[field] for s in row['memory'] if s['phase'] == 'measured')
                             for row in rows] for name, rows in groups.items()}
            control = values['control_a'] + values['control_b']
            cv = statistics.stdev(control) / statistics.mean(control)
            drift = abs(statistics.median(values['control_a']) / statistics.median(values['control_b']) - 1)
            passed = cv <= .10 and drift < .03
            comparisons['sampled_peak_' + field] = {
                'values': values, 'control': {'cv': cv, 'median_drift': drift, 'passed': passed},
                'package_over_native': evidence.matched_interval(values['package'], values['native']) if passed else None,
                'note': 'independent compositor process sampled peak, not style-owned memory'}
    result = {'scope': 'virtual Mesa/vkms; output-wide cadence, not exact-image commits or physical retirement',
              'mode': 'preflight' if preflight else 'pairs',
              'observations': observations, 'comparisons': comparisons, 'errors': errors,
              'retirement_qualified': False}
    (output / 'cube-results.json').write_text(json.dumps(result, indent=2) + '\n')
    if errors:
        raise RuntimeError(f'incomplete Cube evidence; see {output / "cube-results.json"} and serial.log: {errors[0]}')
    print(f'Private Cube {"preflight" if preflight else "paired evidence"}: {output / "cube-results.json"}; not retirement qualification.')

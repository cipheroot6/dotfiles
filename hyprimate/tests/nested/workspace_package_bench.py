#!/usr/bin/env python3
"""Collect serial, paired workspace timing evidence in private sessions.

This is a provisional single-workload comparison, not native retirement proof.
Each observation uses the same plugin, fresh compositor, scene and matched
transition timing. Native/native controls and native/package pairs are interleaved.
"""
import argparse
import fcntl
import json
from pathlib import Path
import statistics
import sys
import time

import compute_evidence as evidence
from cube_package_evidence import configure


PACKAGES = evidence.ROOT / 'examples/shaders'
MATERIALS = {'melt_with_workspace': ('lava', 'melt.json'),
             'burn_up': ('lava', 'burn-up.json'),
             'cube_solid': ('cube', 'effect.json'),
             'cube_inside_out': ('cube', 'effect.json'),
             'rotation_still': ('rotation', 'effect.json'),
             'rotation_morph': ('rotation', 'effect.json'),
             'rotation_background': ('rotation', 'effect.json'),
             'rotation_wallpaper': ('rotation', 'effect.json')}
MIN_PAIRS = 8
MIN_SAMPLES = 100
SETTLE_SECONDS = 1.65


def switch(session, workspace):
    session.hc('dispatch', f'hl.dsp.focus({{workspace="{workspace}"}})')


def workload_configuration(workload, manifest):
    effect = 'effect=' + json.dumps(str(manifest))
    style, _ = MATERIALS[workload]
    if style == 'lava':
        native = ('style="lava",effect="",options={lava={variant="crust_plates",'
                  'window_behavior=' + json.dumps(workload) + '}}')
        # The manifest takes native workspace timing; Rotation verifies that the
        # authored capture does not borrow the selected native style's setup.
        package = 'style="rotation",' + effect
        return style, native, package, 'native workspace animation, speed 14 default bezier'
    if style == 'rotation':
        gap = workload.removeprefix('rotation_')
        index = {'morph': 0, 'background': 1, 'wallpaper': 2, 'still': 3}[gap]
        blur = 14 if gap == 'wallpaper' else 0
        native = ('style="rotation",effect="",options={rotation={duration=1400,curve="linear",'
                  'gap_fill_style=' + json.dumps(gap) + ',gap_fill_color="0xff40235c",gap_fill_blur=' +
                  str(blur) + ',keep_overlays_static=false}}')
        params = {'gap_fill_style': index, 'gap_fill_blur': blur,
                  'gap_fill_color': [64 / 255, 35 / 255, 92 / 255, 1]}
        package = ('style="rotation",effect=' + json.dumps(str(manifest)) +
                   ',effect_duration=1400,effect_parameters=' + json.dumps(json.dumps(params)))
        timing = f'1400 ms linear, {gap} gap fill' + (', blur 14' if blur else '')
        return style, native, package, timing
    variant = workload.removeprefix('cube_')
    zoom = 0.25 if variant == 'solid' else 0.45
    common = ('style="cube",options={cube={duration=1400,curve="linear",variant=' + json.dumps(variant)
              + ',' + variant + '={cube_tilt=-20,zoom=' + str(zoom) + '}}}')
    values = {'variant': int(variant == 'inside_out'), 'tiltDegrees': -20, 'zoom': zoom}
    native = common + ',effect=""'
    package = common + ',' + effect + ',effect_duration=1400,effect_parameters=' + json.dumps(json.dumps(values))
    return style, native, package, f'1400 ms linear, {variant}, tilt -20, zoom {zoom}'


def trial(session, native_key, choice, route, legs, warmup):
    configure(session, 'window={enabled=false,movement={enabled=false}},workspace={enabled=false}')
    session.hc('eval', 'hl.animation({leaf="windowsIn",enabled=false}); '
               'hl.animation({leaf="windowsMove",enabled=false}); '
               'hl.animation({leaf="workspacesIn",enabled=true,speed=14,bezier="default"})')
    switch(session, 2)
    session.move(session.open('workspace-bench-destination'), 675, 525)
    time.sleep(SETTLE_SECONDS)
    switch(session, 1)
    session.move(session.open('workspace-bench-source'), 125, 120)
    time.sleep(SETTLE_SECONDS)

    configure(session, 'workspace={enabled=true,' + choice + '}')

    def turns(count):
        for i in range(count):
            switch(session, 2 if i % 2 == 0 else 1)
            time.sleep(SETTLE_SECONDS)

    turns(warmup)
    session.hc('hyprimate:profile', 'start')
    turns(legs)
    report = json.loads(session.hc('hyprimate:profile', 'stop'))
    evidence.save(session.out / 'profile.json', report)
    active = json.loads(session.hc('-j', 'activeworkspace'))['id']
    if active != 1:
        raise RuntimeError(('workspace did not return to source', active))
    key = native_key if route == 'native' else 'shader'
    rows = [r for r in report['styles'] if r['domain'] == 'workspace'
            and r['style'] == key and r['operation'] == 'transition']
    other = [r for r in report['styles'] if r['domain'] == 'workspace'
             and r['style'] != key and r.get('drawn_frames', 0)]
    if len(rows) != 1 or other or rows[0]['drawn_frames'] < MIN_SAMPLES:
        raise RuntimeError(('incorrect or insufficient workspace route', key, rows, other))
    if report.get('dropped_style_samples', 0) or report.get('dropped_monitor_samples', 0):
        raise RuntimeError('profiler dropped workspace or monitor observations')
    row = rows[0]
    return {'route': route, 'row': row, 'gpu_status': report.get('gpu_status'),
            'gpu_disjoint_events': report.get('gpu_disjoint_events'),
            'rejected_presentation_events': report.get('rejected_presentation_events'),
            'profile': str(session.out / 'profile.json')}


def series(row, name):
    if name == 'submission':
        return row['cpu']['draw']['wall']
    return row[name]


def metric_values(observations, name, percentile):
    values = []
    for observation in observations:
        sample = series(observation['row'], name)
        value = sample.get(percentile + '_ms')
        if sample.get('retained_samples', 0) < MIN_SAMPLES or value is None or value <= 0:
            return None
        values.append(value)
    return values


def summarize(observations, name):
    result = {}
    for percentile in ('p50', 'p95', 'p99'):
        values = metric_values(observations, name, percentile)
        result[percentile + '_ms'] = evidence.percentiles(values) if values else None
    result['minimum_samples_per_observation'] = MIN_SAMPLES
    return result


def controls(a, b, name, percentile):
    left = metric_values(a, name, percentile)
    right = metric_values(b, name, percentile)
    if left is None or right is None or len(left) < MIN_PAIRS or len(right) != len(left):
        return {'passed': False, 'reason': 'insufficient retained samples or independent control pairs'}
    values = left + right
    cv = statistics.stdev(values) / statistics.mean(values)
    drift = abs(statistics.median(left) / statistics.median(right) - 1)
    return {'passed': cv <= .10 and drift < .03, 'cv': cv, 'median_drift': drift,
            'max_cv': .10, 'max_median_drift_exclusive': .03}


def compare(a, b, ca, cb, name, percentile):
    control = controls(ca, cb, name, percentile)
    native = metric_values(a, name, percentile)
    package = metric_values(b, name, percentile)
    result = {'control': control, 'pair_count': len(a), 'unit': 'ms',
              'native': native, 'package': package, 'verdict': 'inconclusive'}
    if native is None or package is None or len(native) < MIN_PAIRS or len(native) != len(package):
        result['reason'] = 'insufficient retained samples or independent matched pairs'
    elif not control['passed']:
        result['reason'] = 'same-route control noise or drift gate failed'
    else:
        interval = evidence.matched_interval(package, native)
        result['package_over_native'] = interval
        if interval is not None:
            result['verdict'] = interval['margin_3_percent']
        else:
            result['reason'] = 'exact paired confidence interval unavailable'
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--plugin', required=True, type=Path)
    parser.add_argument('--render-node', type=Path,
                        help='override the active compositor GPU DRM render node')
    parser.add_argument('--output', '--out', required=True, type=Path)
    parser.add_argument('--packages', type=Path, help='override the selected package directory')
    parser.add_argument('--behavior', choices=MATERIALS,
                        help='select a workload (default: both Lava workloads)')
    parser.add_argument('--pairs', type=int, default=8, help='matched pairs per workload, minimum 8')
    parser.add_argument('--legs', type=int, default=4, help='even measured transitions per observation')
    parser.add_argument('--warmup', type=int, default=2, help='even warm-up transitions per observation')
    parser.add_argument('--cpu-affinity', metavar='CPU_LIST')
    args = parser.parse_args()
    if args.pairs < MIN_PAIRS or args.legs < 2 or args.legs % 2 or args.warmup < 2 or args.warmup % 2:
        parser.error('require at least 8 pairs and positive even --legs and --warmup (at least 2)')
    plugin = args.plugin.resolve(strict=True)
    node = evidence.resolve_render_node(args.render_node)
    if not node.is_char_device():
        parser.error('--render-node must be a DRM character device')
    workloads = (args.behavior,) if args.behavior else ('melt_with_workspace', 'burn_up')
    manifests = {name: ((args.packages or PACKAGES / MATERIALS[name][0]) /
                       MATERIALS[name][1]).resolve(strict=True) for name in workloads}
    configurations = {name: workload_configuration(name, path) for name, path in manifests.items()}
    out = args.output.resolve()
    out.mkdir(parents=True, exist_ok=False)
    evidence.save(out / 'provenance.json', {
        'command': sys.argv, 'plugin': str(plugin),
        'plugin_sha256': evidence.construction.digest(plugin), 'render_node': str(node),
        'package_files_sha256': {str(p): evidence.construction.digest(p)
                                 for folder in {path.parent for path in manifests.values()}
                                 for p in sorted(folder.iterdir()) if p.is_file()},
        'scene': 'two 440x300 clients at (125,120) and (675,525); 1280x960 scale 1 60 Hz',
        'timing': {name: configs[3] for name, configs in configurations.items()},
        'warmup_legs': args.warmup, 'measured_legs': args.legs,
        'settle_seconds_per_leg': SETTLE_SECONDS, 'pairs': args.pairs,
        'control_schedule': 'control and candidate pairs interleaved; alternate A/B order',
        'cpu_affinity': args.cpu_affinity,
        'control_gate': 'same native route: CV <= 0.10 and median drift < 0.03',
        'comparison': 'package/native exact 95% paired sign-order interval, 3% two-sided margin',
    })
    all_results = {}
    with open('/tmp/hyprimate-compute-timing.lock', 'w') as lane:
        fcntl.flock(lane, fcntl.LOCK_EX | fcntl.LOCK_NB)
        evidence.quiet_environment(out, node=node)
        for behavior, (native_key, native, package, _) in configurations.items():
            groups = {name: [] for name in ('control_a', 'control_b', 'native', 'package')}
            for pair in range(args.pairs):
                control = ('control_a', 'control_b')
                candidate = ('native', 'package')
                for names in ((control, candidate) if pair % 2 == 0 else (candidate, control)):
                    order = names if pair % 2 == 0 else names[::-1]
                    for name in order:
                        route = 'package' if name == 'package' else 'native'
                        path = out / behavior / f'{pair:03d}-{name}'
                        result = evidence.session_run(
                            path, plugin, node, 'native',
                            lambda s, r=route: trial(s, native_key, package if r == 'package' else native,
                                                     r, args.legs, args.warmup),
                            cpu_affinity=args.cpu_affinity)
                        evidence.save(path / 'result.json', result)
                        groups[name].append(result)
            comparisons = {}
            for metric in ('draw_intervals', 'presentation_intervals', 'presentation_callback_intervals'):
                comparisons[metric] = {
                    p: compare(groups['native'], groups['package'], groups['control_a'],
                               groups['control_b'], metric, p) for p in ('p50', 'p95', 'p99')}
            # Callback cadence is not presentation timing; both are kept distinct.
            submission = {name: summarize(observations, 'submission')
                          for name, observations in groups.items()}
            draw_intervals = {name: summarize(observations, 'draw_intervals')
                              for name, observations in groups.items()}
            presentation = {name: summarize(observations, 'presentation_intervals')
                            for name, observations in groups.items()}
            callbacks = {name: summarize(observations, 'presentation_callback_intervals')
                         for name, observations in groups.items()}
            presentation_available = all(
                series(item['row'], 'presentation_intervals').get('retained_samples', 0) >= MIN_SAMPLES
                for observations in groups.values() for item in observations)
            counts = {name: [{'drawn_frames': x['row']['drawn_frames'],
                              'late_draw_intervals': x['row']['late_draw_intervals'],
                              'presentation_events': x['row']['presentation_events'],
                              'untimestamped_presentation_events': x['row']['untimestamped_presentation_events'],
                              'late_presentation_intervals': x['row']['late_presentation_intervals'],
                              'estimated_missed_refreshes': (x['row']['estimated_missed_refreshes']
                                  if x['row']['presentation_intervals'].get('samples', 0) else None)}
                             for x in observations] for name, observations in groups.items()}
            all_results[behavior] = {'comparisons': comparisons, 'submission_wall_ms': submission,
                'submission_comparable': False,
                'submission_note': 'Absolute distributions of per-observation p50/p95/p99; native material/final-display and package scopes differ.',
                'draw_intervals': draw_intervals, 'timestamped_presentation_intervals': presentation,
                'presentation_callback_intervals': callbacks, 'counts': counts,
                'timestamped_presentation_sufficient': presentation_available,
                'presentation_note': 'Timestamped display intervals are separate from untimestamped callback-arrival cadence.',
                'retirement_qualified': False,
                'retirement_note': 'Single nested workload; presentation, scope parity, tail/missed-refresh and broader coverage remain unqualified.'}
            evidence.save(out / 'summary.json', all_results)
    print(f'Paired workspace evidence written to {out}; not a retirement qualification.')


if __name__ == '__main__':
    main()

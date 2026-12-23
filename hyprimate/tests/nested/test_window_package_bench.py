#!/usr/bin/env python3
import copy
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parent))
import window_package_bench as bench


class LiquidTimingTests(unittest.TestCase):
    def test_device_pixel_equivalence(self):
        source = [418., 328., 444., 304.]
        self.assertTrue(bench.equivalent_device_boxes(source, source))
        for index in range(4):
            presented = source.copy()
            presented[index] += .000201342269
            self.assertTrue(bench.equivalent_device_boxes(source, presented))
            presented[index] = source[index] + .5
            self.assertTrue(bench.equivalent_device_boxes(source, presented))
            presented[index] = source[index] + .5001
            self.assertFalse(bench.equivalent_device_boxes(source, presented))

    def comparisons(self):
        cell = {'control': {'passed': True},
                'package_over_native': {'low': .95, 'median': .97, 'high': .99}}
        return {phase: {'complete_effect_path_wall_ns':
                        {p: copy.deepcopy(cell) for p in ('p50', 'p95')}}
                for phase in bench.LIQUID_PHASES}

    def test_complete_all_phase_cost_required(self):
        comparisons = self.comparisons()
        self.assertEqual(bench.no_slower_decision(comparisons)['verdict'],
                         'pass_package_no_slower_than_native')
        del comparisons['close']
        self.assertEqual(bench.no_slower_decision(comparisons)['verdict'], 'inconclusive')
        comparisons = {phase: {'wall_ns': metrics['complete_effect_path_wall_ns']}
                       for phase, metrics in self.comparisons().items()}
        self.assertEqual(bench.no_slower_decision(comparisons)['verdict'], 'inconclusive')

    def test_cost_gate_not_component_or_cadence_gate(self):
        comparisons = self.comparisons()
        comparisons['open']['cadence_ns'] = {'p50': {}, 'p95': {}}
        self.assertEqual(bench.no_slower_decision(comparisons)['verdict'],
                         'pass_package_no_slower_than_native')
        cell = comparisons['close']['complete_effect_path_wall_ns']['p95']
        cell['package_over_native'].update(low=1.01, high=1.02)
        self.assertEqual(bench.no_slower_decision(comparisons)['verdict'],
                         'fail_package_slower_than_native')
        cell['control']['passed'] = False
        self.assertEqual(bench.no_slower_decision(comparisons)['verdict'], 'inconclusive')

    def items(self):
        frames = [dict(start_monotonic_ns=1_000_000_000+i*16_000_000,
                       end_monotonic_ns=1_001_000_000+i*16_000_000,
                       total_wall_ns=1_000_000, total_thread_cpu_ns=500_000,
                       initial_finish_wall_ns=50_000, wall_ns=900_000,
                       thread_cpu_ns=450_000, terminal_finish_wall_ns=200_000,
                       assigned_outside_wall_ns=0, assigned_outside_thread_cpu_ns=0)
                  for i in range(120)]
        frames[101]['assigned_outside_wall_ns'] = 1_000_000
        item = dict(monitor=dict(physical_width=1920, physical_height=1440, scale=1,
                                 transform=0, refresh_rate=60, evidence_backend='fixture'),
                    first_draw_monotonic_ns=frames[0]['start_monotonic_ns']+200_000,
                    last_draw_monotonic_ns=frames[100]['start_monotonic_ns']+800_000,
                    owner_end_monotonic_ns=frames[100]['end_monotonic_ns']+1_500_000,
                    output_frames=frames, profile='fixture.json',
                    outside_relevant_span={
                        'start_monotonic_ns': frames[100]['end_monotonic_ns']+1_000_000,
                        'end_monotonic_ns': frames[100]['end_monotonic_ns']+2_000_000},
                    outside_assignments=[{'relevant': True, 'frame_index': 101}])
        return {group: copy.deepcopy(item) for group in bench.GROUPS}

    def test_retirement_cost_in_next_output_is_not_lost(self):
        result = bench.matched_pair(self.items(), 800, min_samples=100, style='liquid')
        self.assertTrue(result['admitted'])
        for group in result['groups'].values():
            self.assertEqual(group['metrics']['complete_effect_path_wall_ns']['raw_ns'][-1],
                             2_000_000)
        self.assertFalse(bench.matched_pair(self.items(), 800, min_samples=200,
                                           style='liquid')['admitted'])
        items = self.items()
        items['package']['outside_assignments'][0]['frame_index'] = None
        with self.assertRaises(RuntimeError):
            bench.matched_pair(items, 800, min_samples=100, style='liquid')


if __name__ == '__main__':
    unittest.main()

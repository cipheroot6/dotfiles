import json
import shutil
import sys
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

import smoke_package_bench as bench


class ResumeTests(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        root = Path(self.tmp.name)
        inputs = root / 'inputs'
        inputs.mkdir()
        self.plugin = inputs / 'plugin.so'
        self.manifest = inputs / 'effect.json'
        self.plugin.write_bytes(b'plugin')
        self.manifest.write_text('{}')
        self.out = root / 'output'
        self.calls = []
        self.child_env = None

    def fake_session(self, path, *args, **kwargs):
        pair = int(path.name)
        self.calls.append(pair)
        path.mkdir()
        order = list(bench.GROUPS if pair % 2 == 0 else bench.GROUPS[::-1])
        groups = {}
        for name in bench.GROUPS:
            groups[name] = {
                'pair': pair, 'group': name, 'phase': 'open',
                'route': 'package' if name == 'package' else 'native',
                'route_order': order.index(name), 'route_order_groups': order,
                'owner_count': 1, 'profile': str(path / name / 'profile.json'),
                'row': {metric: {} for metric in bench.CADENCE_METRICS},
                'monitor': {}, 'memory': None, 'gpu_status': None,
                'gpu_timing_valid': False, 'estimated_missed_refreshes': None,
                'close_isolation': None, 'output_timing_enabled': False,
                'output_timing_drops': {}, 'output_timing_valid': False,
                'output_timing_monitors': {},
            }
        self.child_env = kwargs.get('child_env')
        return {'open': groups, 'device': {}, 'evidence_backend': 'nested-wayland'}

    def run_bench(self, *extra, session=None):
        argv = ['smoke_package_bench.py', '--plugin', str(self.plugin),
                '--manifest', str(self.manifest), '--render-node', '/dev/null',
                '--output', str(self.out), '--phase', 'open', *extra]
        with patch.object(sys, 'argv', argv), \
             patch.object(bench.fcntl, 'flock'), \
             patch.object(bench.evidence, 'quiet_environment'), \
             patch.object(bench.evidence, 'session_run', side_effect=session or self.fake_session):
            bench.main()

    def status(self):
        return json.loads((self.out / 'status.json').read_text())

    def test_unbounded_fresh_and_resume_missing_odds_then_complete_without_gpu(self):
        self.run_bench()
        self.assertEqual(self.calls, list(range(8)))
        self.assertEqual(self.status()['status'], 'COMPLETE')
        for pair in range(1, 8, 2):
            shutil.rmtree(self.out / f'{pair:03d}')
        self.calls.clear()
        self.run_bench('--resume')
        self.assertEqual(self.calls, [1, 3, 5, 7])
        self.assertEqual(self.status()['status'], 'COMPLETE')
        self.calls.clear()
        self.run_bench('--resume', session=AssertionError('unexpected compositor'))
        self.assertEqual(self.calls, [])
        self.assertTrue((self.out / 'summary.json').is_file())

    def test_bounded_incomplete_and_provenance_mismatches(self):
        self.run_bench('--max-new-pairs', '1')
        self.assertEqual(self.calls, [0])
        status = self.status()
        self.assertEqual(status['status'], 'INCOMPLETE')
        self.assertEqual(status['missing_pairs'], list(range(1, 8)))
        self.assertFalse(status['qualified'])
        self.assertFalse((self.out / 'summary.json').exists())
        self.calls.clear()
        with self.assertRaises(SystemExit):
            self.run_bench('--resume', '--warmup', '2')
        self.plugin.write_bytes(b'changed')
        with self.assertRaises(SystemExit):
            self.run_bench('--resume')
        self.assertEqual(self.calls, [])
        self.assertEqual(self.status(), status)

    def test_duration_routes_and_timing(self):
        for phase in ('open', 'close', 'move', 'resize', 'concurrent-2'):
            base = bench.base_phase(phase)
            with self.subTest(phase=phase):
                native = bench.route_settings(self.manifest, phase, 'native', 10000)
                package = bench.route_settings(self.manifest, phase, 'package', 10000)
                if base in ('open', 'close'):
                    self.assertIn(f'options={{smoke={{duration=10000,direction=', native)
                    self.assertIn(f'{base}={{enabled=true,effect_duration=10000,', package)
                else:
                    self.assertIn('options={smoke={variation=0,duration=10000}}', native)
                    self.assertIn(f'{base}={{effect_duration=10000,', package)
        with patch.object(bench, 'configure') as configure, \
             patch.object(bench, 'smoke_settings', wraps=bench.smoke_settings):
            class Session:
                def hc(self, *args):
                    pass
            for route in ('native', 'package'):
                bench.configure_route(Session(), self.manifest, 'close', route, 10000)
                config = configure.call_args.args[1]
                self.assertIn('duration=10000' if route == 'native'
                              else 'close={enabled=true,effect_duration=10000', config)
        with patch.object(bench, 'PROFILE_SECONDS', 9.0):
            self.assertEqual(bench.phase_timing('close', False, 10000), (12.35, 12.35))
            self.assertEqual(bench.phase_timing('move', True, 10000), (13.0, 13.0))
            self.assertEqual(bench.phase_timing('close', False, None), (9.0, 2.35))

    def test_duration_provenance_and_resume(self):
        self.run_bench('--max-new-pairs', '1', '--phase-duration-ms', '10000')
        provenance = json.loads((self.out / 'provenance.json').read_text())
        self.assertEqual(provenance['phases']['open']['duration_ms'], 10000)
        self.assertEqual(provenance['phases']['open']['profile_seconds_from_request'], 12.35)
        self.assertEqual(provenance['phases']['open']['settle_seconds'], 12.35)
        for extra in ((), ('--phase-duration-ms', '9999')):
            with self.subTest(extra=extra), self.assertRaises(SystemExit):
                self.run_bench('--resume', *extra)
        self.calls.clear()
        self.run_bench('--resume', '--phase-duration-ms', '10000', '--max-new-pairs', '1')
        self.assertEqual(self.calls, [1])

    def test_default_provenance_and_duration_range(self):
        for value in ('0', '60001'):
            with self.subTest(value=value), self.assertRaises(SystemExit):
                self.run_bench('--phase-duration-ms', value)
        self.run_bench('--max-new-pairs', '1')
        default_provenance = json.loads((self.out / 'provenance.json').read_text())
        self.assertNotIn('private_diagnostics', default_provenance)
        phase = default_provenance['phases']['open']
        self.assertEqual(phase, {'duration_ms': 1400, 'direction': 'inside'})
        with self.assertRaises(SystemExit):
            self.run_bench('--resume', '--phase-duration-ms', '1')

    def test_upper_duration_bound_is_accepted(self):
        self.run_bench('--phase-duration-ms', '60000', '--max-new-pairs', '1')
        phase = json.loads((self.out / 'provenance.json').read_text())['phases']['open']
        self.assertEqual(phase['duration_ms'], 60000)
        self.assertEqual(phase['profile_seconds_from_request'], 62.35)
        
    def test_private_diagnostic_provenance_resume_and_environment(self):
        with patch.dict('os.environ', {'HYPRIMATE_SMOKE_PRIVATE_DIAGNOSTICS': 'lifecycle'}):
            self.run_bench('--max-new-pairs', '1')
        provenance = json.loads((self.out / 'provenance.json').read_text())
        self.assertEqual(provenance['private_diagnostics'], 'lifecycle')
        with patch.dict('os.environ', {'HYPRIMATE_SMOKE_PRIVATE_DIAGNOSTICS': 'timing'}):
            with self.assertRaises(SystemExit):
                self.run_bench('--resume')
        with patch.dict('os.environ', {'HYPRIMATE_SMOKE_PRIVATE_DIAGNOSTICS': 'bogus'}):
            with self.assertRaises(SystemExit):
                self.run_bench()
        self.calls.clear()
        self.out = self.out.with_name('timing-output')
        with patch.dict('os.environ', {'HYPRIMATE_SMOKE_PRIVATE_DIAGNOSTICS': 'timing'}):
            self.run_bench('--max-new-pairs', '1')
        self.assertEqual(self.child_env['HYPRIMATE_SMOKE_PRIVATE_DIAGNOSTICS'], 'timing')


if __name__ == '__main__':
    unittest.main()

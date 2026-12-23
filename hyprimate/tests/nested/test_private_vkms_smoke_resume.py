import subprocess
import importlib
import json
import os
from pathlib import Path
import sys
import tempfile
from types import SimpleNamespace
import unittest
from unittest.mock import patch

import private_vkms_hypr_evidence as host


class SmokeVmResumeTests(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.root = Path(self.tmp.name)
        self.source = self.root / 'source'
        self.source.mkdir()

    def args(self, **changes):
        values = dict(smoke_close_pairs=True, smoke_resize_pairs=False,
                      smoke_move_concurrency=False, smoke_resume_evidence=self.source,
                      smoke_max_new_pairs=2, smoke_cold_pairs=False,
                      smoke_private_diagnostics=None)
        values.update(changes)
        return SimpleNamespace(**values)

    def provenance(self, phase='close', text='{"pairs": 8}'):
        path = self.source / f'{phase}-pairs' / 'provenance.json'
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(text)
        return path

    def test_validation_modes_and_limits(self):
        for mode, phase in [('smoke_close_pairs', 'close'),
                            ('smoke_resize_pairs', 'resize'),
                            ('smoke_move_concurrency', 'move')]:
            with self.subTest(mode=mode):
                self.provenance(phase)
                args = self.args(smoke_close_pairs=False, **{mode: True}) if mode != 'smoke_close_pairs' else self.args()
                self.assertEqual(host.validate_smoke_resume(args), self.source.resolve())
        for limit in (0, -1):
            with self.subTest(limit=limit), self.assertRaisesRegex(ValueError, 'positive'):
                host.validate_smoke_resume(self.args(smoke_max_new_pairs=limit))
        for source, limit in ((self.source, None), (None, 1)):
            with self.subTest(source=source, limit=limit), self.assertRaisesRegex(ValueError, 'paired Smoke mode'):
                host.validate_smoke_resume(self.args(smoke_close_pairs=False,
                                                     smoke_resume_evidence=source,
                                                     smoke_max_new_pairs=limit))
        self.assertIsNone(host.validate_smoke_resume(self.args(smoke_close_pairs=False,
                                                               smoke_resume_evidence=None,
                                                               smoke_max_new_pairs=None)))

    def test_validation_rejects_missing_malformed_and_symlink(self):
        with self.assertRaisesRegex(ValueError, 'close-pairs/provenance.json'):
            host.validate_smoke_resume(self.args())
        for text in ('{', '[]'):
            self.provenance(text=text)
            with self.subTest(text=text), self.assertRaisesRegex(ValueError, 'invalid resume provenance'):
                host.validate_smoke_resume(self.args())
        self.provenance()
        (self.source / 'link').symlink_to(self.source / 'close-pairs', target_is_directory=True)
        with self.assertRaisesRegex(ValueError, 'symbolic links'):
            host.validate_smoke_resume(self.args())

    def test_copy_keeps_input_and_previous_outer_provenance(self):
        self.provenance()
        (self.source / 'provenance.json').write_text('old outer')
        (self.source / 'provenance.previous-1.json').write_text('older outer')
        raw = self.source / 'close-pairs' / '000' / 'raw.txt'
        raw.parent.mkdir()
        raw.write_text('original observation')
        output = self.root / 'new-vm'
        output.mkdir()
        exported = host.seed_smoke_resume(host.validate_smoke_resume(self.args()), output)
        self.assertEqual((exported / 'provenance.previous-2.json').read_text(), 'old outer')
        self.assertEqual((exported / 'provenance.previous-1.json').read_text(), 'older outer')
        (exported / 'provenance.json').write_text('new outer')
        (exported / 'close-pairs' / '000' / 'raw.txt').write_text('new observation')
        self.assertEqual(raw.read_text(), 'original observation')
        self.assertEqual((self.source / 'provenance.json').read_text(), 'old outer')
        self.assertEqual((output / 'resume-input' / 'provenance.json').read_text(), 'old outer')
        self.assertEqual((output / 'resume-input' / 'close-pairs' / '000' / 'raw.txt').read_text(),
                         'original observation')

    def test_guest_summary_reports_incomplete(self):
        original_read = Path.read_text
        options = {'resize_pairs': False, 'close_pairs': True, 'move_concurrency': False,
                   'cold_pairs': False, 'output_timing': False, 'resume': True, 'max_new_pairs': 2,
                   'duration_ms': 10000}
        def read_text(path, *args, **kwargs):
            if str(path) == '/mnt/smoke-manifest':
                return 'effect.json'
            if str(path) == '/mnt/smoke-witnesses':
                return json.dumps(options)
            if str(path) in ('/mnt/smoke-pairs', '/mnt/smoke-warmup'):
                return '8' if path.name == 'smoke-pairs' else '1'
            return original_read(path, *args, **kwargs)

        with patch.object(Path, 'read_text', read_text), patch.dict(os.environ), \
             patch.object(sys, 'path', sys.path.copy()):
            sys.modules.pop('private_vkms_smoke_guest', None)
            guest = importlib.import_module('private_vkms_smoke_guest')
            self.addCleanup(sys.modules.pop, 'private_vkms_smoke_guest', None)
            import smoke_package_bench as benchmark
            argv = []
            with patch.object(benchmark, 'main', side_effect=lambda: argv.extend(sys.argv)), \
                 patch.object(benchmark, 'PROFILE_SECONDS'):
                guest.paired_smoke('close', (), False)
            self.assertIn('--resume', argv)
            self.assertEqual(argv[argv.index('--max-new-pairs') + 1], '2')
            self.assertEqual(argv[argv.index('--phase-duration-ms') + 1], '10000')
            options['duration_ms'] = None
            argv.clear()
            with patch.object(benchmark, 'main', side_effect=lambda: argv.extend(sys.argv)), \
                 patch.object(benchmark, 'PROFILE_SECONDS'):
                guest.paired_smoke('close', (), False)
            self.assertNotIn('--phase-duration-ms', argv)
            def incomplete(_output_timing):
                path = self.root / 'close-pairs'
                path.mkdir()
                (path / 'status.json').write_text(json.dumps({
                    'status': 'INCOMPLETE', 'completed_pairs': 4, 'required_pairs': 8,
                    'missing_pairs': [1, 3, 5, 7], 'qualified': False}))
            with patch.object(guest, 'OUT', self.root), patch.object(guest, 'close_pairs', incomplete):
                guest.run_paired_smoke()
            summary = json.loads((self.root / 'summary.json').read_text())
            self.assertEqual(summary['status'], 'INCOMPLETE')
            self.assertEqual(summary['benchmark_status']['close-pairs']['missing_pairs'], [1, 3, 5, 7])
            self.assertEqual(summary['failed'], [])
            self.assertFalse(summary['qualified'])

    def test_duration_cli_rejects_unsupported_modes_and_range(self):
        for extra in (('--smoke-cold-pairs', '--smoke-duration-ms', '10000'),
                      ('--smoke-duration-ms', '10000'),
                      ('--smoke-close-pairs', '--smoke-duration-ms', '0'),
                      ('--smoke-resize-pairs', '--smoke-duration-ms', '60001')):
            with self.subTest(extra=extra), patch.object(sys, 'argv',
                    ['private_vkms_hypr_evidence.py', '--plugin', 'unused', *extra]), \
                    self.assertRaises(SystemExit):
                host.main()
    def test_private_diagnostics_cli_only_regular_close(self):
        for extra in (('--smoke-private-diagnostics', 'timing'),
                      ('--smoke-close-pairs', '--smoke-private-diagnostics', 'lifecycle')):
            with self.subTest(extra=extra), patch.object(sys, 'argv',
                    ['private_vkms_hypr_evidence.py', '--plugin', 'unused', *extra]), \
                    self.assertRaises(SystemExit):
                host.main()
    def test_smoke_guest_script_is_valid_bash_for_each_mode(self):
        with tempfile.TemporaryDirectory() as directory:
            for mode, expected in ((None, None), ('lifecycle', 'lifecycle'), ('timing', 'timing')):
                with self.subTest(mode=mode):
                    script = Path(directory) / 'smoke.sh'
                    script.write_text(host.smoke_guest_script(
                        'private_vkms_smoke_guest.py', mode))
                    subprocess.run(['bash', '-n', str(script)], check=True)
                    exports = [line for line in script.read_text().splitlines()
                               if line.startswith('export HYPRIMATE_SMOKE_PRIVATE_DIAGNOSTICS=')]
                    self.assertEqual(exports, [] if expected is None else [
                        f'export HYPRIMATE_SMOKE_PRIVATE_DIAGNOSTICS={expected}'])


if __name__ == '__main__':
    unittest.main()

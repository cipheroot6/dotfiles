import json
import tempfile
import unittest
from pathlib import Path
from types import SimpleNamespace
from unittest.mock import Mock, patch

import compute_evidence as evidence


class GpuRoutingTests(unittest.TestCase):
    def fake_paths(self, root):
        def route(value):
            text = str(value)
            for prefix, directory in (('/dev/dri', root / 'dev' / 'dri'),
                                      ('/sys/class/drm', root / 'sys' / 'class' / 'drm'),
                                      ('/proc/1234', root / 'proc' / '1234')):
                if text == prefix:
                    return Path(value) if prefix == '/dev/dri' else directory
                if text.startswith(prefix + '/'):
                    return directory / text[len(prefix) + 1:]
            return Path(value)
        return route

    def make_gpu(self, root, node_name, pci_name):
        node = root / 'dev' / 'dri' / node_name
        node.parent.mkdir(parents=True, exist_ok=True)
        node.touch()
        pci = root / 'pci' / pci_name
        pci.mkdir(parents=True, exist_ok=True)
        device = root / 'sys' / 'class' / 'drm' / node_name / 'device'
        device.parent.mkdir(parents=True, exist_ok=True)
        device.symlink_to(pci)
        return node

    def test_explicit_node_accepts_other_vendor_attribution(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            node = self.make_gpu(root, 'renderD128', 'gpu-vendor-alpha')
            with patch.object(evidence, 'Path', side_effect=self.fake_paths(root)), \
                 patch.object(Path, 'is_char_device', return_value=True):
                self.assertEqual(evidence.resolve_render_node('/dev/dri/renderD128'), node.resolve())

    def test_current_compositor_uses_owned_render_node_and_rejects_ambiguity(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            runtime = root / 'runtime'
            socket = runtime / 'hypr' / 'active' / '.socket.sock'
            socket.parent.mkdir(parents=True)
            socket.touch()
            proc = root / 'proc' / '1234'
            (proc / 'fd').mkdir(parents=True)
            node = self.make_gpu(root, 'renderD128', 'gpu-vendor-alpha')
            (proc / 'fd' / '7').symlink_to('/dev/dri/renderD128')
            pci = root / 'pci' / 'gpu-vendor-alpha'
            (root / 'sys' / 'class' / 'drm' / 'card0').mkdir(parents=True)
            (root / 'sys' / 'class' / 'drm' / 'card0' / 'device').symlink_to(pci)
            (proc / 'fd' / '9').symlink_to('/dev/dri/card0')
            renderer_log = runtime / 'hypr' / 'active' / 'hyprland.log'
            renderer_log.write_text('[Render::GL::CHyprOpenGLImpl::eglDeviceFromDRMFD] Using device /dev/dri/card0\n[Render::GL::CHyprOpenGLImpl::CHyprOpenGLImpl] Renderer: generic renderer\n')
            with patch.dict(evidence.os.environ, {'HYPRLAND_INSTANCE_SIGNATURE': 'active',
                                                   'XDG_RUNTIME_DIR': str(runtime)}), \
                 patch.object(evidence.sp, 'check_output', return_value=json.dumps([
                     {'instance': 'active', 'pid': 1234}])), \
                 patch.object(evidence, 'Path', side_effect=self.fake_paths(root)), \
                 patch.object(Path, 'is_char_device', return_value=True):
                self.assertEqual(evidence.resolve_render_node(), (root / 'dev/dri/renderD128').resolve())
                self.make_gpu(root, 'renderD129', 'gpu-vendor-beta')
                (proc / 'fd' / '8').symlink_to('/dev/dri/renderD129')
                self.assertEqual(evidence.resolve_render_node(), (root / 'dev/dri/renderD128').resolve())
                renderer_log.unlink()
                with self.assertRaisesRegex(RuntimeError, '2 distinct render nodes'):
                    evidence.resolve_render_node()

    def test_card_only_ownership_maps_unambiguously_to_render_node(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            runtime = root / 'runtime'
            socket = runtime / 'hypr' / 'active' / '.socket.sock'
            socket.parent.mkdir(parents=True); socket.touch()
            proc = root / 'proc' / '1234'
            (proc / 'fd').mkdir(parents=True)
            pci = root / 'pci' / 'gpu-primary'
            pci.mkdir(parents=True)
            for name in ('card0', 'renderD128'):
                device = root / 'sys' / 'class' / 'drm' / name / 'device'
                device.parent.mkdir(parents=True)
                device.symlink_to(pci)
            (root / 'dev' / 'dri').mkdir(parents=True)
            (root / 'dev' / 'dri' / 'renderD128').touch()
            (proc / 'fd' / '7').symlink_to('/dev/dri/card0')
            with patch.dict(evidence.os.environ, {'HYPRLAND_INSTANCE_SIGNATURE': 'active',
                                                   'XDG_RUNTIME_DIR': str(runtime)}), \
                 patch.object(evidence.sp, 'check_output', return_value=json.dumps([
                     {'instance': 'active', 'pid': 1234}])), \
                 patch.object(evidence, 'Path', side_effect=self.fake_paths(root)), \
                 patch.object(Path, 'is_char_device', return_value=True):
                self.assertEqual(evidence.resolve_render_node(), (root / 'dev/dri/renderD128').resolve())

    def test_missing_current_compositor_fails_actionably(self):
        with patch.dict(evidence.os.environ, {}, clear=True):
            with self.assertRaisesRegex(RuntimeError, 'pass --render-node'):
                evidence.resolve_render_node()

    def test_software_session_skips_node_resolution(self):
        with tempfile.TemporaryDirectory() as tmp, \
             patch.object(evidence, 'resolve_render_node', side_effect=AssertionError('unexpected lookup')):
            session = object.__new__(evidence.Session)
            session.__init__(Path(tmp), Path(tmp), None, None, 'auto', es30=True)
            self.assertIsNone(session.node)
            self.assertIsNone(session.node_pci)


    def test_direct_hardware_session_resolves_omitted_node_once(self):
        with tempfile.TemporaryDirectory() as tmp:
            node = Path('/dev/dri/renderD128')
            with patch.object(evidence, 'resolve_render_node', return_value=node) as resolve, \
                 patch.object(evidence, '_node_attribution', return_value=(node, 'gpu-selected')):
                session = object.__new__(evidence.Session)
                session.__init__(Path(tmp), Path(tmp), None, None, 'auto')
                self.assertEqual(session.node, node)
                self.assertEqual(session.node_pci, 'gpu-selected')
                resolve.assert_called_once_with(None)

    def test_explicit_node_is_retained_for_software_parent(self):
        with tempfile.TemporaryDirectory() as tmp, \
             patch.object(evidence, 'resolve_render_node', side_effect=AssertionError('hardware lookup')):
            session = object.__new__(evidence.Session)
            session.__init__(Path(tmp), Path(tmp), None, Path('/parent/renderD143'), 'auto', es30=True)
            self.assertEqual(session.node, Path('/parent/renderD143'))
            self.assertEqual(session.env['KWIN_RENDER_NODES'], '/parent/renderD143')
            self.assertIsNone(session.node_pci)

    def test_software_renderer_fails_hardware_guard_before_attribution(self):
        with tempfile.TemporaryDirectory() as tmp:
            session = object.__new__(evidence.Session)
            session.node = Path('/dev/dri/renderD128')
            session.node_pci = 'gpu-selected'
            session.hypr_pid = 1234
            session.out = Path(tmp)
            session.instance_log = session.out / 'hypr.log'
            session.instance_log.write_text('Got node /dev/dri/renderD128\nRenderer: llvmpipe (LLVM)\n')
            with patch.object(evidence, 'Path') as path:
                with self.assertRaisesRegex(RuntimeError, 'hardware renderer not verified'):
                    session.verify_device()
                path.assert_not_called()

    def test_hardware_guard_failure_prevents_callback(self):
        with tempfile.TemporaryDirectory() as tmp:
            session = Mock()
            session.verify_device.side_effect = RuntimeError('nested hardware renderer not verified')
            callback = Mock()
            with patch.object(evidence, 'Session', return_value=session), \
                 patch.object(evidence, 'resolve_render_node', return_value=Path('/dev/dri/renderD128')), \
                 patch.object(evidence, 'check_no_compute_receipts'), \
                 patch.dict(evidence.os.environ, {'HYPRIMATE_EVIDENCE_BACKEND': 'nested-wayland'}):
                with self.assertRaisesRegex(RuntimeError, 'hardware renderer not verified'):
                    evidence.session_run(Path(tmp) / 'out', None, '/explicit', 'auto', callback)
                callback.assert_not_called()
    def test_primary_renderer_matches_selected_gpu_and_allows_auxiliary_owned_fds(self):
        for primary_card, rejected in (('card0', False), ('card1', True)):
            with self.subTest(primary=primary_card), tempfile.TemporaryDirectory() as tmp:
                root = Path(tmp)
                session = object.__new__(evidence.Session)
                session.node = Path('/dev/dri/renderD128')
                session.node_pci = 'gpu-selected'
                session.hypr_pid = 1234
                session.out = root
                session.instance_log = root / 'hypr.log'
                session.instance_log.write_text(
                    f'[Render::GL::CHyprOpenGLImpl::eglDeviceFromDRMFD] Using device /dev/dri/{primary_card}\n'
                    '[Render::GL::CHyprOpenGLImpl::CHyprOpenGLImpl] Renderer: generic hardware renderer\n'
                    'Got node /dev/dri/renderD128\n')
                proc = root / 'proc' / '1234'
                (proc / 'fd').mkdir(parents=True)
                (proc / 'fdinfo').mkdir()
                for index, (name, pci_name) in enumerate((
                        ('renderD128', 'gpu-selected'), ('renderD129', 'gpu-auxiliary'),
                        ('card0', 'gpu-selected'), ('card1', 'gpu-auxiliary')), start=7):
                    drm_node = root / 'dev' / 'dri' / name
                    drm_node.parent.mkdir(parents=True, exist_ok=True)
                    drm_node.touch(exist_ok=True)
                    (proc / 'fd' / str(index)).symlink_to('/dev/dri/' + name)
                    (proc / 'fdinfo' / str(index)).write_text('drm-driver: generic\n')
                    pci = root / 'pci' / pci_name
                    pci.mkdir(parents=True, exist_ok=True)
                    device = root / 'sys' / 'class' / 'drm' / name / 'device'
                    device.parent.mkdir(parents=True, exist_ok=True)
                    device.symlink_to(pci)

                def routed(value):
                    text = str(value)
                    if text == '/proc/1234':
                        return proc
                    if text.startswith('/proc/1234/'):
                        return proc / text[len('/proc/1234/') :]
                    if text == '/sys/class/drm':
                        return root / 'sys' / 'class' / 'drm'
                    if text.startswith('/dev/dri/'):
                        return root / 'dev' / 'dri' / text[len('/dev/dri/') :]
                    return Path(value)

                with patch.object(evidence, 'Path', side_effect=routed), patch.object(Path, 'is_char_device', return_value=True):
                    if rejected:
                        with self.assertRaisesRegex(RuntimeError, 'primary EGL renderer differs'):
                            session.verify_device()
                    else:
                        result = session.verify_device()
                        self.assertEqual(Path(result['primary_renderer_node']).name, 'renderD128')
                        self.assertEqual(len(result['owned_drm_fds']), 4)
                        self.assertEqual({fd['pci_device'] for fd in result['owned_drm_fds']},
                                         {'gpu-selected', 'gpu-auxiliary'})
                        self.assertEqual(sum(fd['selected_gpu'] for fd in result['owned_drm_fds']), 2)

    def test_nvidia_queries_are_scoped_to_selected_gpu(self):
        with tempfile.TemporaryDirectory() as tmp:
            node = Path('/dev/dri/renderD128')
            driver = Path(tmp) / 'nvidia'
            driver.mkdir()
            fake_driver = Path('/sys/class/drm') / node.name / 'device' / 'driver'
            real_path = evidence.Path
            link = Path(tmp) / 'driver-link'
            link.symlink_to(driver)
            with patch.object(evidence, '_node_attribution', return_value=(node, 'gpu-selected')), \
                 patch.object(evidence, 'Path', side_effect=lambda value: link if str(value) == str(fake_driver) else real_path(value)), \
                 patch.object(evidence.shutil, 'which', return_value='/usr/bin/nvidia-smi'), \
                 patch.object(evidence.sp, 'run', return_value=SimpleNamespace(stdout='', stderr='', returncode=0)) as run:
                evidence.quiet_environment(real_path(tmp), node=node)
                command = run.call_args.args[0]
                self.assertEqual(command[command.index('-i') + 1], 'gpu-selected')

    def test_quiet_checks_reject_compilers_and_gpu_benchmarks(self):
        for process, message in (('clang++', 'compiler'), ('gpu-burn', 'GPU benchmark')):
            with self.subTest(process=process), tempfile.TemporaryDirectory() as tmp, \
                 patch.object(evidence.sp, 'run', return_value=SimpleNamespace(
                     stdout=f'42 1 {process}\n', stderr='', returncode=0)):
                with self.assertRaisesRegex(RuntimeError, message):
                    evidence.quiet_environment(Path(tmp), hardware=False)

    def test_software_quiet_check_skips_gpu_telemetry(self):
        with tempfile.TemporaryDirectory() as tmp, patch.object(
                evidence.sp, 'run', return_value=SimpleNamespace(stdout='', stderr='', returncode=0)) as run:
            evidence.quiet_environment(Path(tmp), hardware=False)
            self.assertEqual([call.args[0][0] for call in run.call_args_list], ['ps'])

    def test_profiler_sampler_is_scoped_and_software_skips_it(self):
        for software in (False, True):
            with self.subTest(software=software), tempfile.TemporaryDirectory() as tmp:
                session = Mock(es30=software, gpu_driver='nvidia', node_pci='gpu-selected',
                               out=Path(tmp), hypr_pid=1234)
                session.hc.return_value = '{"int": 0}'
                sampler = Mock()
                sampler.poll.return_value = 0
                snapshot = {'monotonic_ns': 1, 'cpu_time_ns': 1, 'rss_bytes': 1, 'pss_bytes': 1}
                with patch.object(evidence.time, 'sleep', side_effect=[None, None, RuntimeError('stop')]), \
                     patch.object(evidence, 'snapshot_process', return_value=snapshot), \
                     patch.object(evidence.shutil, 'which', return_value='/usr/bin/nvidia-smi'), \
                     patch.object(evidence.sp, 'Popen', return_value=sampler) as popen:
                    with self.assertRaisesRegex(RuntimeError, 'stop'):
                        evidence.profile_trial(session, 'idle', 1)
                    if software:
                        popen.assert_not_called()
                    else:
                        command = popen.call_args.args[0]
                        self.assertEqual(command[command.index('-i') + 1], 'gpu-selected')
                        self.assertFalse(any('index' in arg for arg in command))


if __name__ == '__main__':
    unittest.main()

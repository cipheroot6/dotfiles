#!/usr/bin/env python3
"""Observe a stock nested Hyprland on a disposable KWin virtual display.

Example (bounded; requires user namespaces, KWin, wayland-info, grim,
dbus-python, PyGObject and an outer DMA-BUF):
  timeout 95s python3 tests/nested/burn_capture_exclusion.py /tmp/burn-display \
    --display-only --plugin /absolute/path/hyprimate.so \
    --package /absolute/path/effect.json [--render-node CURRENT_COMPOSITOR_NODE]

Use --capture-exclusion for one inner screencopy after a visible sealed tail.
The private network namespace contains no configured network; no host Wayland/X11
socket, user D-Bus, physical output or user configuration is selected. KWin must
use the requested hardware render node and its private scripting receipt must
identify the sole mapped normal client as the nested compositor at fullscreen
bounds. Unsupported KWin/driver combinations are reported as unavailable.
"""
import argparse
import contextlib
import json
import os
import stat
from pathlib import Path
import re
import subprocess
import sys
import tempfile
import threading
import time

from PIL import Image, ImageChops

import compute_evidence as evidence
from burn_evidence import until
from cube_package_evidence import configure

SIZE = (1280, 960)
SEAL_KEYS = ('output', 'incarnation', 'generation', 'declaration')


def fields(line):
    return dict(re.findall(r'\b(\w+)=(\d+)', line))


def same_seal(line, seal):
    a, b = fields(line), fields(seal)
    return all(key in b and a.get(key) == b[key] for key in SEAL_KEYS)

def original_wallpaper_sample(log, start, draw, seal):
    if ('placement=post_wallpaper ' not in draw or not same_seal(draw, seal)):
        return None
    expected = fields(draw)
    if expected.get('output') is None or expected.get('submission') is None:
        return None
    with log.open('rb') as stream:
        stream.seek(start)
        lines = stream.read().decode(errors='replace').splitlines()
    for line in lines:
        if '[hyprimate] continuation original wallpaper sampled ' not in line:
            continue
        actual = fields(line)
        if (actual.get('output') == expected['output'] and
                actual.get('submission') == expected['submission']):
            return line
    return None


class PrivateDisplaySession(evidence.Session):
    """Nested session with separately addressed outer and inner Wayland clients."""

    def __init__(self, runtime, out, plugin, node):
        super().__init__(runtime, out, plugin, node, 'native', capture_boot=False,
                         child_env={'HYPRIMATE_SMOKE_SYNCHRONOUS_EVIDENCE': '1',
                                    'HYPRIMATE_SMOKE_PRIVATE_DIAGNOSTICS': 'lifecycle'})
        self.parent_mode = SIZE
        for key in ('SWAYSOCK', 'I3SOCK', 'WLR_BACKENDS', 'WLR_RENDERER',
                    'WLR_RENDER_DRM_DEVICE', 'WLR_LIBINPUT_NO_DEVICES', 'XAUTHORITY',
                    'SSH_AUTH_SOCK', 'PIPEWIRE_REMOTE', 'PULSE_SERVER', 'DBUS_SYSTEM_BUS_ADDRESS'):
            self.env.pop(key, None)

    def start_parent(self):
        outer = self.env | {
            'DRI_PRIME': 'pci-' + self.node_pci.replace(':', '_').replace('.', '_'),
            'LIBSEAT_BACKEND': 'noop',
        }
        outer['DBUS_SESSION_BUS_ADDRESS'] = self.start_private_bus(extra=outer)
        self.parent = self.start(
            self.out / 'kwin.log',
            ['kwin_wayland', '--virtual',
             '--width', '1280', '--height', '960', '--no-lockscreen',
             '--no-global-shortcuts', '--socket', 'burn-outer'], extra=outer)
        wayland = self.runtime / 'burn-outer'
        until(lambda: wayland.is_socket(), self.parent)
        self.outer_env = outer | {'WAYLAND_DISPLAY': str(wayland)}
        self.env.update(WAYLAND_DISPLAY=str(wayland), AQ_BACKENDS='wayland')

        self.receipt = self.start(self.out / 'scene-service.log',
            [sys.executable, str(Path(__file__).with_name('burn_scene_receipt.py')),
             str(self.out / 'outer-scene.json')], extra=self.outer_env)
        script = self.runtime / 'burn-scene.js'
        script.write_text(r'''callDBus("org.hyprimate.BurnEvidence", "/org/hyprimate/BurnEvidence",
    "org.hyprimate.BurnEvidence", "Publish", JSON.stringify(
    workspace.windowList().map(w => ({pid:w.pid, normal:w.normalWindow,
        minimized:w.minimized, hidden:w.hidden, x:w.frameGeometry.x,
        y:w.frameGeometry.y, width:w.frameGeometry.width,
        height:w.frameGeometry.height}))));''')
        self.scene_script_id = None
        self.scene_script = script

        def outer_info():
            result = subprocess.run(['wayland-info'], env=self.outer_env, capture_output=True,
                                    text=True, timeout=8, check=True)
            return result.stdout if 'wl_output' in result.stdout else None

        info = until(outer_info, self.parent)
        (self.out / 'outer-wayland-info.txt').write_text(info)
        stanzas = re.split(r"(?=^interface:\s*')", info, flags=re.MULTILINE)
        outputs = [s for s in stanzas if re.match(r"interface:\s*'wl_output'", s)]
        match = re.search(r'main device:\s*0x[0-9A-Fa-f]+\s*\((?:/dev/dri/card\d+ or )?([^)]+)\)', info)
        if not match or Path(match.group(1)).resolve() != self.node:
            raise RuntimeError(('outer DMA-BUF main device mismatch', match.group(1) if match else None, str(self.node)))
        dma = any(re.match(r"interface:\s*'zwp_linux_dmabuf_v1'", s) for s in stanzas)
        required = {name: any(re.match(rf"interface:\s*'{name}'", s) and
                    re.search(r'version:\s*([6-9]|\d{2,})', s) for s in stanzas)
                    for name in ('wl_compositor', 'xdg_wm_base')}
        modes = re.split(r'^[ \t]*mode:[ \t]*$', outputs[0], flags=re.MULTILINE) if len(outputs) == 1 else []
        current = [m for m in modes[1:] if re.search(r'^[ \t]*flags:[^\n]*\bcurrent\b', m, re.MULTILINE)]
        exact = (len(current) == 1 and
                 re.search(r'\bwidth:\s*1280\s*px,\s*height:\s*960\s*px\b', current[0]))
        if len(outputs) != 1 or not dma or not exact or not all(required.values()):
            raise RuntimeError(('outer display lacks required protocols, sole exact mode or DMA-BUF',
                                dict(output_count=len(outputs), dma=dma, protocols=required,
                                     output=outputs[0][:4096] if len(outputs) == 1 else None)))
        self.verify_outer_device()

    def verify_outer_device(self, *, additional_views=()):
        """Require the KWin process itself to hold the pinned DRM node."""
        if self.parent.poll() is not None:
            raise RuntimeError('private KWin exited')
        pending = [self.parent.pid]
        kwin_pids = []
        while pending:
            pid = pending.pop()
            proc = Path(f'/proc/{pid}')
            try:
                proc_stat = (proc / 'stat').read_text().rsplit(')', 1)[1].split()
                children = (proc / 'task' / str(pid) / 'children').read_text().split()
                executable = (proc / 'exe').resolve(strict=True)
            except OSError as exc:
                raise RuntimeError(('cannot inspect private KWin process tree', pid, str(exc))) from exc
            if len(proc_stat) < 2 or proc_stat[0] == 'Z':
                raise RuntimeError(('private KWin process disappeared during inspection', pid))
            if executable.name == 'kwin_wayland':
                kwin_pids.append(pid)
            for child in children:
                if not child.isdigit():
                    raise RuntimeError(('invalid child PID in private KWin process tree', pid, child))
                pending.append(int(child))
        if not kwin_pids:
            raise RuntimeError('cannot find kwin_wayland executable in private process tree')
        pinned_rdev = self.node.stat().st_rdev
        owners = {}
        for pid in kwin_pids:
            owned_fds = []
            try:
                fds = list(Path(f'/proc/{pid}/fd').iterdir())
                for fd in fds:
                    try:
                        descriptor = fd.stat()
                    except FileNotFoundError:
                        # KWin may close an FD after readdir; only ENOENT is a normal race.
                        continue
                    except OSError as exc:
                        raise RuntimeError(('cannot inspect KWin file descriptor', pid, fd.name, str(exc))) from exc
                    if stat.S_ISCHR(descriptor.st_mode) and descriptor.st_rdev == pinned_rdev:
                        owned_fds.append(fd.name)
            except OSError as exc:
                raise RuntimeError(('cannot inspect KWin file descriptors', pid, str(exc))) from exc
            if owned_fds:
                owners[pid] = owned_fds
        if len(owners) != 1:
            raise RuntimeError(('pinned render node is not uniquely owned by one private kwin_wayland process',
                                str(self.node), owners, kwin_pids))
        kwin_pid, owned_fds = next(iter(owners.items()))
        evidence.save(self.out / 'outer-device.json',
                      dict(node=str(self.node), kwin_pid=kwin_pid, kwin_owned_fds=owned_fds))
        if not hasattr(self, 'hypr'):
            return
        receipt_path = self.out / 'outer-scene.json'
        receipt_path.unlink(missing_ok=True)
        if self.receipt.poll() is None:
            self.receipt.terminate()
            self.receipt.wait(timeout=5)
        self.receipt = self.start(self.out / 'scene-service.log',
            [sys.executable, str(Path(__file__).with_name('burn_scene_receipt.py')),
             str(receipt_path)], extra=self.outer_env)
        until(lambda: subprocess.run(['busctl', '--user', '--quiet', 'status',
            'org.hyprimate.BurnEvidence'], env=self.outer_env, capture_output=True,
            timeout=5).returncode == 0, self.parent)
        try:
            result = subprocess.run(
                ['busctl', '--user', 'call', 'org.kde.KWin', '/Scripting',
                 'org.kde.kwin.Scripting', 'loadScript', 'ss', str(self.scene_script), 'burn-evidence'],
                env=self.outer_env, capture_output=True, text=True, check=True, timeout=8)
            match = re.fullmatch(r'i\s+(\d+)\s*', result.stdout)
            if not match:
                raise RuntimeError(('KWin script load returned no id', result.stdout, result.stderr))
            self.scene_script_id = match.group(1)
            subprocess.run(['busctl', '--user', 'call', 'org.kde.KWin',
                '/Scripting/Script' + self.scene_script_id, 'org.kde.kwin.Script', 'run'],
                env=self.outer_env, capture_output=True, text=True, check=True, timeout=8)
            until(lambda: receipt_path.is_file() and receipt_path.stat().st_size > 0, self.parent)
            receipt = json.loads(receipt_path.read_text())
            if not isinstance(receipt, list) or any(not isinstance(w, dict) for w in receipt):
                raise RuntimeError(('invalid KWin scene receipt', receipt))
            views = [w for w in receipt if w.get('normal') and not w.get('minimized') and not w.get('hidden')]
            expected = {'pid': self.hypr.pid, 'x': 0, 'y': 0, 'width': SIZE[0], 'height': SIZE[1]}
            expected_views = [expected, *additional_views]
            keys = ('pid', 'x', 'y', 'width', 'height')
            actual_views = sorted(tuple(view.get(key) for key in keys) for view in views)
            wanted_views = sorted(tuple(view.get(key) for key in keys) for view in expected_views)
            if actual_views != wanted_views:
                raise RuntimeError(('outer scene does not match expected nested views', views))
            evidence.save(receipt_path.with_name('outer-scene-verified.json'),
                          dict(kwin_pid=kwin_pid, hypr_pid=self.hypr.pid, windows=receipt))
        finally:
            if self.scene_script_id is not None:
                subprocess.run(['busctl', '--user', 'call', 'org.kde.KWin', '/Scripting',
                    'org.kde.kwin.Scripting', 'unloadScript', 's', 'burn-evidence'],
                    env=self.outer_env, capture_output=True, text=True, check=True, timeout=8)
                self.scene_script_id = None



    def verify_outer_surface(self):
        """Verify compositor liveness and independently attribute its sole view."""
        if self.parent.poll() is not None:
            raise RuntimeError('private KWin exited')
        if self.hypr.poll() is not None:
            raise RuntimeError('private Hyprland exited')
        self.verify_outer_device()



    def snap(self, name):
        raise RuntimeError('use the explicitly addressed outer or single inner capture')

    def outer_snap(self, name):
        if self.parent.poll() is not None or self.hypr.poll() is not None:
            raise RuntimeError('private compositor exited before outer capture')
        read_fd, write_fd = os.pipe()
        result = None
        try:
            result = subprocess.run(
                ['busctl', '--user', 'call', 'org.kde.KWin.ScreenShot2',
                 '/org/kde/KWin/ScreenShot2', 'org.kde.KWin.ScreenShot2',
                 'CaptureActiveScreen', 'a{sv}h', '0', str(write_fd)],
                env=self.outer_env, pass_fds=(write_fd,), capture_output=True,
                text=True, check=True, timeout=10)
        except BaseException:
            os.close(read_fd)
            raise
        finally:
            os.close(write_fd)
        try:
            groups = dict(re.findall(r'"(format|height|width|stride|screen|type|scale)"\s+'
                r'(?:u|d|s)\s+("(?:[^"\\]|\\.)*"|\d+(?:\.\d+)?)', result.stdout))
            for key, value in groups.items():
                if value.startswith('"'):
                    groups[key] = json.loads(value)
            expected = {'format': '16', 'height': '960', 'width': '1280', 'stride': '5120',
                        'screen': 'Virtual-0', 'type': 'raw', 'scale': '1'}
            if groups != expected:
                raise RuntimeError(('outer raw capture metadata mismatch', groups, result.stdout))
            with os.fdopen(read_fd, 'rb', closefd=False) as stream:
                raw = stream.read(5120 * 960 + 1)
            if len(raw) != 5120 * 960:
                raise RuntimeError(('outer raw capture size mismatch', len(raw)))
            path = self.out / (name + '.png')
            with Image.frombytes('RGBA', SIZE, raw, 'raw', 'BGRA', 5120) as image:
                image.save(path)
            with Image.open(path) as image:
                return image.convert('RGB')
        finally:
            os.close(read_fd)

    def capture_inner_once(self):
        path = self.out / 'inner-capture.png'
        subprocess.run(['grim', '-l', '1', '-o', self.output, str(path)],
                       env=self.env, check=True, timeout=10)
        with Image.open(path) as image:
            if image.size != SIZE:
                raise RuntimeError(('inner capture has unexpected size', image.size))
            return image.convert('RGB')


@contextlib.contextmanager
def private_session(out, plugin, node, runtime_root, *, session_type=PrivateDisplaySession):
    """Own all compositor processes and their private runtime until cleanup."""
    with tempfile.TemporaryDirectory(prefix='burn-display-', dir=runtime_root) as temp:
        session = session_type(Path(temp), out, plugin, node)
        try:
            session.boot()
            session.verify_outer_surface()
            session.verify_device()
            yield session
            session.verify_outer_surface()
        finally:
            session.cleanup()


def enter_private_network_namespace(argv, parent_net):
    if parent_net is None:
        argv = [sys.executable, str(Path(argv[0]).resolve()), *argv[1:],
                '--private-net-parent', os.readlink('/proc/self/ns/net')]
        os.execvp('unshare', ['unshare', '--user', f'--map-user={os.getuid()}',
                              f'--map-group={os.getgid()}', '--net', '--', *argv])
    if os.readlink('/proc/self/ns/net') == parent_net:
        raise RuntimeError('private network namespace was not established')


def observe(session, manifest, capture_exclusion=False, require_original_wallpaper_sample=False):
    # Outer screenshots always use the saved outer socket, never the inner one.
    duration = 12000 if capture_exclusion else 1800
    wallpaper_settings = ('wallpaper={source_namespace="burn-evidence"},'
                          if require_original_wallpaper_sample else '')
    configure(session, wallpaper_settings + 'workspace={enabled=false},window={enabled=true,style="burn",'
              'movement={enabled=false},open={enabled=true,effect=' + json.dumps(str(manifest)) +
              f',effect_duration={duration}' + '},close={enabled=true,effect=' + json.dumps(str(manifest)) +
              f',effect_duration={duration}' + '}}')
    for phase in ('open', 'close'):
        option = json.loads(session.hc('-j', 'getoption', f'plugin:hyprimate:window:{phase}:effect'))
        if option.get('str') != str(manifest):
            raise RuntimeError(('package selection did not stick', phase, option))
        duration_option = json.loads(session.hc('-j', 'getoption',
                                                f'plugin:hyprimate:window:{phase}:effect_duration'))
        if duration_option.get('int', duration_option.get('float')) != duration:
            raise RuntimeError(('effect duration did not stick', phase, duration_option))
    if require_original_wallpaper_sample:
        value = json.loads(session.hc('-j', 'getoption',
                                      'plugin:hyprimate:wallpaper:source_namespace'))
        if value.get('str', '') != 'burn-evidence':
            raise RuntimeError(('original wallpaper source namespace not applied', value))
    session.hc('dismissnotify', '-1')
    time.sleep(1.5)
    baseline = session.outer_snap('outer-background')
    inner_baseline = session.capture_inner_once() if capture_exclusion else None
    if inner_baseline:
        inner_baseline.save(session.out / 'inner-background.png')
    log = session.out / 'hyprland.log'
    start = log.stat().st_size
    window = session.open(101)
    time.sleep(2.5)
    session.close(101)
    deadline = time.monotonic() + 20
    seal = expiry = draw = promotion = retirement = terminal = None
    captured = None
    pending = None
    worker = None
    promotion_seen_ns = None
    def begin_capture():
        capture_state = {}
        request_started = threading.Event()
        def capture():
            try:
                capture_state['requested_ns'] = time.monotonic_ns()
                capture_state['in_flight'] = True
                request_started.set()
                try:
                    capture_state['image'] = session.outer_snap('outer-promoted')
                finally:
                    capture_state['in_flight'] = False
                capture_state['completed_ns'] = time.monotonic_ns()
            except Exception as error:
                capture_state['error'] = error
                request_started.set()
        capture_thread = threading.Thread(target=capture, name='burn-outer-capture', daemon=True)
        capture_thread.start()
        if not request_started.wait(2):
            raise RuntimeError('outer capture request did not start')
        return capture_state, capture_thread
    while time.monotonic() < deadline and session.hypr.poll() is None:
        with log.open('rb') as stream:
            stream.seek(start)
            lines = stream.read().decode(errors='replace').splitlines()
        address = int(window['address'], 16)
        owners = {m.group(1) for line in lines if '[hyprimate] smoke-evidence mapped' in line
                  if (m := re.search(r'\bwindow=(\d+)\s+address=(0x[0-9a-fA-F]+)\b', line))
                  and int(m.group(2), 16) == address}
        if len(owners) == 1:
            owner = next(iter(owners))
            owner_expiry = next(((i, line) for i, line in enumerate(lines)
                                 if '[hyprimate] native close owner expired ' in line
                                 and fields(line).get('owner') == owner
                                 and (m := re.search(r'\baddress=(0x[0-9a-fA-F]+)\b', line))
                                 and int(m.group(1), 16) == address), None)
            if owner_expiry is None:
                time.sleep(.02)
                continue
            tracked = [line for line in lines if '[hyprimate] native fadeout tracked ' in line
                       and fields(line).get('owner') == owner
                       and (m := re.search(r'\bowner_address=(0x[0-9a-fA-F]+)\b', line))
                       and int(m.group(1), 16) == address]
            for expiry_index, line in enumerate(lines):
                match = re.search(r'\bowner=(\d+)\s+fadeout=(\d+)\s+address=(0x[0-9a-fA-F]+)\b', line)
                if ('[hyprimate] native fadeout expired ' in line and match and
                        match.group(1) == owner and any(
                            fields(item).get('fadeout') == match.group(2) and
                            (a := re.search(r'\baddress=(0x[0-9a-fA-F]+)\b', item)) and
                            int(a.group(1), 16) == int(match.group(3), 16)
                            for item in tracked)):
                    expiry = line
                    break
            if expiry is None:
                time.sleep(.02)
                continue
            for index, line in enumerate(lines):
                if ('[hyprimate] scoped proof sealed reason=owner_detached ' in line and
                        fields(line).get('owner') == owner and all(k in fields(line) for k in SEAL_KEYS)):
                    seal = line
                    for di in range(max(index, expiry_index, owner_expiry[0]) + 1, len(lines)):
                        candidate = lines[di]
                        submission = fields(candidate).get('submission')
                        if (not re.search(r'\[hyprimate\] continuation draw placement=post_(?:windows|wallpaper) ', candidate) or
                                not submission or not same_seal(candidate, seal)):
                            continue
                        for pi in range(di + 1, len(lines)):
                            candidate_promotion = lines[pi]
                            if ('[hyprimate] continuation result promoted ' in candidate_promotion and
                                    fields(candidate_promotion).get('submission') == submission and
                                    same_seal(candidate_promotion, seal)):
                                draw, promotion = candidate, candidate_promotion
                                promotion_seen_ns = time.monotonic_ns()
                                break
                        if promotion:
                            break
                    break
        if promotion and captured is None:
            if worker is None:
                pending, worker = begin_capture()
            while worker.is_alive():
                if session.hypr.poll() is not None:
                    raise RuntimeError('private compositor exited during outer capture')
                worker.join(.01)
            captured = pending.get('image')
            if pending.get('error') is not None:
                raise pending['error']
            if pending['requested_ns'] <= promotion_seen_ns:
                raise RuntimeError('outer capture was not requested after accepted promotion')
            with log.open('rb') as stream:
                stream.seek(start)
                after_capture = stream.read().decode(errors='replace').splitlines()
            retirement_during_capture = [line for line in after_capture[after_capture.index(promotion) + 1:]
                if '[hyprimate] sealed continuation retired ' in line and same_seal(line, seal)]
            if retirement_during_capture:
                raise RuntimeError(('matching continuation retired during outer capture',
                                    retirement_during_capture))
            if capture_exclusion:
                changed = ImageChops.difference(captured, baseline).getbbox()
                if not changed:
                    raise RuntimeError('sealed promoted tail has no visible outer difference')
                # The pre-effect inner baseline above is not this capture probe. A successful
                # sample for this sealed scope must be logged before the single inner request.
                sample_receipt = None
                if require_original_wallpaper_sample:
                    sample_receipt = original_wallpaper_sample(log, start, draw, seal)
                    if sample_receipt is None:
                        raise RuntimeError('original wallpaper source unavailable or no successful sample for sealed scope before inner screencopy')
                request_offset = log.stat().st_size
                inner = session.capture_inner_once()
                inner_difference = ImageChops.difference(inner, inner_baseline)
                roi_difference = inner_difference.crop(changed).getbbox()
                background_difference = inner_difference.getbbox()
                if roi_difference or background_difference:
                    raise RuntimeError(('inner capture differs from background', roi_difference,
                                        background_difference))
                def capture_receipts():
                    with log.open('rb') as stream:
                        stream.seek(request_offset)
                        request_lines = stream.read().decode(errors='replace').splitlines()
                    for ri, line in enumerate(request_lines):
                        if ('[hyprimate] stock continuation capture scope revoked ' in line and
                                same_seal(line, seal)):
                            for repaired in request_lines[ri + 1:]:
                                values = fields(repaired)
                                if ('[hyprimate] stock continuation capture repaired ' in repaired and
                                        values.get('output') == fields(seal)['output'] and
                                        int(values.get('frame', '0')) > 0):
                                    return line, repaired
                    return None
                revoked, repaired = until(capture_receipts, session.hypr)
                time.sleep(.5)
                final = session.outer_snap('outer-terminal')
                remaining = ImageChops.difference(final, baseline).getbbox()
                region_remaining = ImageChops.difference(final, baseline).crop(changed).getbbox()
                if region_remaining:
                    raise RuntimeError(('residual pixels after capture repair', region_remaining))
                with log.open('rb') as stream:
                    stream.seek(request_offset)
                    request_lines = stream.read().decode(errors='replace').splitlines()
                revoked_index = request_lines.index(revoked)
                late = [line for line in request_lines[revoked_index + 1:]
                        if same_seal(line, seal) and
                        ('[hyprimate] continuation draw ' in line or
                         '[hyprimate] continuation result promoted ' in line)]
                if late:
                    raise RuntimeError(('old scope drew or promoted after capture revocation', late))
                return {'seal': seal, 'owner_expiry': owner_expiry[1], 'expiry': expiry, 'draw': draw, 'promotion': promotion,
                        'revocation': revoked, 'repair': repaired,
                        'original_wallpaper_sample': sample_receipt,
                        'capture_requested_ns': pending['requested_ns'],
                        'capture_completed_ns': pending['completed_ns'],
                        'promoted_difference_bbox': changed,
                        'inner_roi_difference_bbox': roi_difference,
                        'inner_background_difference_bbox': background_difference,
                        'inner_capture_baseline': 'pre-effect inner screencopy',
                        'terminal_difference_bbox': remaining,
                        'terminal_region_difference_bbox': region_remaining,
                        'display_observation': 'visible difference',
                        'terminal_outer_cleanup': 'aftermath region restored' if not region_remaining else
                                                  'unavailable: residual pixels in aftermath region',
                        'limitation': 'A frame sampled after promotion is not proof that its pixels came from that submission.',
                        'capture_exclusion': 'observed'}
        if promotion:
            pi = lines.index(promotion)
            for ri in range(pi + 1, len(lines)):
                if ('[hyprimate] sealed continuation retired reason=complete ' in lines[ri] and
                        same_seal(lines[ri], seal)):
                    retirement = lines[ri]
                    terminal = next((line for line in lines[ri + 1:]
                                     if '[hyprimate] continuation terminal ' in line and
                                     fields(line).get('retired') == '1' and same_seal(line, seal)), None)
                    break
        if terminal:
            break
        time.sleep(.02)
    if not terminal or captured is None:
        raise RuntimeError(('matching expiry, sealed, promoted and terminal receipts unavailable',
                            expiry, seal, draw, promotion, retirement, terminal))
    time.sleep(.5)
    final = session.outer_snap('outer-terminal')
    changed = ImageChops.difference(captured, baseline).getbbox()
    if not changed:
        raise RuntimeError('sealed promoted tail has no visible outer difference')
    remaining = ImageChops.difference(final, baseline).getbbox()
    region_remaining = ImageChops.difference(final, baseline).crop(changed).getbbox()
    if region_remaining:
        raise RuntimeError(('residual pixels after terminal retirement', region_remaining))
    return {'seal': seal, 'owner_expiry': owner_expiry[1], 'expiry': expiry, 'draw': draw, 'promotion': promotion, 'retirement': retirement,
            'terminal': terminal, 'capture_requested_ns': pending['requested_ns'],
            'capture_completed_ns': pending['completed_ns'],
            'promoted_difference_bbox': changed,
            'terminal_difference_bbox': remaining,
            'terminal_region_difference_bbox': region_remaining,
            'display_observation': 'visible difference' if changed else 'unavailable: no visible difference',
            'terminal_outer_cleanup': 'aftermath region restored' if not region_remaining else
                                      'unavailable: residual pixels in aftermath region',
            'limitation': 'A frame sampled after promotion is not proof that its pixels came from that submission.',
            'capture_exclusion': 'not tested'}


def observe_second_capture_cycle(session, first):
    """Repeat the sealed-tail capture in the same private session.

    A second window is opened and closed after the first scope was revoked
    and its output repaired. The outer (display) frame must again show the
    detached aftermath, while a later inner screencopy of the same output
    again excludes it. That second inner copy reuses the compositor copy
    path that was repaired after the first capture, so a clean result also
    covers repaired-buffer reuse. Display and inner-capture evidence are
    recorded separately and neither is attributed to one exact submission.
    """
    with Image.open(session.out / 'outer-background.png') as image:
        baseline = image.convert('RGB')
    with Image.open(session.out / 'inner-background.png') as image:
        inner_baseline = image.convert('RGB')
    log = session.out / 'hyprland.log'
    start = log.stat().st_size
    window = session.open(102)
    time.sleep(2.5)
    session.close(102)
    deadline = time.monotonic() + 25
    seal = expiry = draw = promotion = None
    while time.monotonic() < deadline and session.hypr.poll() is None:
        with log.open('rb') as stream:
            stream.seek(start)
            lines = stream.read().decode(errors='replace').splitlines()
        address = int(window['address'], 16)
        owners = {m.group(1) for line in lines if '[hyprimate] smoke-evidence mapped' in line
                  if (m := re.search(r'\bwindow=(\d+)\s+address=(0x[0-9a-fA-F]+)\b', line))
                  and int(m.group(2), 16) == address}
        if len(owners) != 1:
            time.sleep(.02)
            continue
        owner = next(iter(owners))
        expiry = next((line for line in lines
                       if '[hyprimate] native fadeout expired ' in line
                       and fields(line).get('owner') == owner), None)
        seal = next((line for line in lines
                     if '[hyprimate] scoped proof sealed reason=owner_detached ' in line
                     and fields(line).get('owner') == owner
                     and all(k in fields(line) for k in SEAL_KEYS)), None)
        if seal is None or expiry is None:
            time.sleep(.02)
            continue
        seal_index = lines.index(seal)
        for di in range(seal_index + 1, len(lines)):
            candidate = lines[di]
            submission = fields(candidate).get('submission')
            if (not re.search(r'\[hyprimate\] continuation draw placement=post_(?:windows|wallpaper) ', candidate)
                    or not submission or not same_seal(candidate, seal)):
                continue
            promoted = next((line for line in lines[di + 1:]
                             if '[hyprimate] continuation result promoted ' in line
                             and fields(line).get('submission') == submission
                             and same_seal(line, seal)), None)
            if promoted:
                draw, promotion = candidate, promoted
                break
        if promotion:
            break
        time.sleep(.02)
    if not promotion:
        raise RuntimeError(('second cycle expiry, sealed, promoted receipts unavailable',
                            expiry, seal, draw, promotion))
    captured = session.outer_snap('outer-promoted-2')
    changed = ImageChops.difference(captured, baseline).getbbox()
    if not changed:
        raise RuntimeError('second cycle sealed promoted tail has no visible outer difference')
    request_offset = log.stat().st_size
    inner = session.capture_inner_once()
    inner.save(session.out / 'inner-capture-2.png')
    inner_difference = ImageChops.difference(inner, inner_baseline)
    roi_difference = inner_difference.crop(changed).getbbox()
    background_difference = inner_difference.getbbox()
    if roi_difference or background_difference:
        raise RuntimeError(('second inner capture differs from background',
                            roi_difference, background_difference))
    def capture_receipts():
        with log.open('rb') as stream:
            stream.seek(request_offset)
            request_lines = stream.read().decode(errors='replace').splitlines()
        for ri, line in enumerate(request_lines):
            if ('[hyprimate] stock continuation capture scope revoked ' in line
                    and same_seal(line, seal)):
                for repaired in request_lines[ri + 1:]:
                    values = fields(repaired)
                    if ('[hyprimate] stock continuation capture repaired ' in repaired
                            and values.get('output') == fields(seal)['output']
                            and int(values.get('frame', '0')) > 0):
                        return line, repaired
        return None
    revoked, repaired = until(capture_receipts, session.hypr)
    time.sleep(.5)
    final = session.outer_snap('outer-terminal-2')
    region_remaining = ImageChops.difference(final, baseline).crop(changed).getbbox()
    if region_remaining:
        raise RuntimeError(('residual pixels after second capture repair', region_remaining))
    with log.open('rb') as stream:
        stream.seek(request_offset)
        request_lines = stream.read().decode(errors='replace').splitlines()
    revoked_index = request_lines.index(revoked)
    late = [line for line in request_lines[revoked_index + 1:]
            if same_seal(line, seal) and
            ('[hyprimate] continuation draw ' in line or
             '[hyprimate] continuation result promoted ' in line)]
    if late:
        raise RuntimeError(('second scope drew or promoted after capture revocation', late))
    return {'seal': seal, 'expiry': expiry, 'draw': draw, 'promotion': promotion,
            'revocation': revoked, 'repair': repaired,
            'promoted_difference_bbox': changed,
            'inner_roi_difference_bbox': roi_difference,
            'inner_background_difference_bbox': background_difference,
            'terminal_region_difference_bbox': region_remaining,
            'display_observation': 'visible difference after detachment (second cycle)',
            'capture_exclusion': 'observed (second later inner capture in same session)',
            'repaired_buffer_reuse': 'second inner screencopy after first repair excludes second sealed tail',
            'first_seal': first['seal'], 'start_offset': start}


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('output', type=Path)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument('--display-only', action='store_true', help='run only the independent outer-display probe')
    mode.add_argument('--capture-exclusion', action='store_true', help='request one inner screencopy during the sealed tail')
    parser.add_argument('--second-capture-cycle', action='store_true',
                        help='in the same session, open and close a second window after the first repair and request a later inner screencopy during its sealed tail')
    parser.add_argument('--require-original-wallpaper-sample', action='store_true',
                        help='require a successful sample from this package’s detached PostWallpaper draw before the inner screencopy; '
                             'requires a diagnostics plugin built with -DHYPRIMATE_DIAGNOSTICS=ON')
    parser.add_argument('--plugin', required=True, type=Path)
    parser.add_argument('--package', required=True, type=Path)
    parser.add_argument('--render-node', type=Path,
                        help='override the active compositor GPU DRM render node')
    parser.add_argument('--runtime-root', type=Path, default=Path('/tmp'))
    parser.add_argument('--private-net-parent', help=argparse.SUPPRESS)
    args = parser.parse_args()
    if args.require_original_wallpaper_sample and not args.capture_exclusion:
        parser.error('--require-original-wallpaper-sample requires --capture-exclusion')
    if args.second_capture_cycle and not args.capture_exclusion:
        parser.error('--second-capture-cycle requires --capture-exclusion')
    enter_private_network_namespace(sys.argv, args.private_net_parent)
    plugin, manifest = (p.resolve(strict=True) for p in (args.plugin, args.package))
    node = evidence.resolve_render_node(args.render_node)
    if not plugin.is_file() or not manifest.is_file():
        parser.error('expected plugin and manifest files')
    manifest_data = json.loads(manifest.read_text())
    if not {'open', 'close'}.issubset(manifest_data.get('events', [])):
        parser.error('package must declare open and close events')
    if args.require_original_wallpaper_sample:
        environment = manifest_data.get('environment')
        continuations = manifest_data.get('continuations')
        if (not isinstance(environment, dict) or environment.get('original') is not True or
                not isinstance(continuations, list) or
                not any(isinstance(item, dict) and item.get('wallpaper') == 'original'
                        for item in continuations)):
            parser.error('--require-original-wallpaper-sample needs environment.original and a wallpaper: original continuation')
    root = args.runtime_root.resolve(strict=True)
    if not root.is_dir():
        parser.error('runtime root must be an existing directory')
    out = args.output.resolve()
    out.mkdir(parents=True, exist_ok=False)
    result = {'status': 'unavailable', 'capture_exclusion': 'unavailable' if args.capture_exclusion else 'not tested'}
    try:
        evidence.validate_render_node(node)
        with private_session(out, plugin, node, root) as session:
            result = observe(session, manifest, args.capture_exclusion,
                             args.require_original_wallpaper_sample)
            if args.second_capture_cycle:
                result['second_capture_cycle'] = observe_second_capture_cycle(session, result)
                result['capture_exclusion'] = 'observed (two inner screencopies in one session; second after first repair)'
                result['repaired_buffer_reuse'] = result['second_capture_cycle']['repaired_buffer_reuse']
        if args.capture_exclusion:
            lines = (out / 'hyprland.log').read_text(errors='replace').splitlines()
            revoked_index = lines.index(result['revocation'])
            # A second cycle reuses the same output/generation/declaration seal
            # tuple; its draws are not late draws of the first scope.
            if result.get('second_capture_cycle'):
                # Bound by byte offset: draws after the second window opens
                # belong to its producer, even before its seal.
                raw = (out / 'hyprland.log').read_bytes()
                upto = raw[:result['second_capture_cycle']['start_offset']]
                end_index = upto.count(b'\n')
            else:
                end_index = len(lines)
            late = [line for line in lines[revoked_index + 1:end_index]
                    if same_seal(line, result['seal']) and
                    ('[hyprimate] continuation draw ' in line or
                     '[hyprimate] continuation result promoted ' in line)]
            if late:
                raise RuntimeError(('old scope drew or promoted after capture revocation', late))
        result['process_cleanup'] = 'completed'
        result['status'] = ('observed' if result['promoted_difference_bbox'] and
                            not result['terminal_region_difference_bbox'] else 'unavailable')
        if args.second_capture_cycle and result.get('status') == 'observed':
            second = result.get('second_capture_cycle') or {}
            if not second.get('promoted_difference_bbox') or second.get('terminal_region_difference_bbox'):
                result['status'] = 'unavailable'
    except Exception as error:
        result['status'] = 'unavailable'
        if args.capture_exclusion:
            result['capture_exclusion'] = 'unavailable'
        result['error'] = str(error)
        result['note'] = 'Outer DMA-BUF, compositor, or receipt requirements may be unavailable; inspect retained logs.'
    evidence.save(out / 'display-observation.json', result)
    print(json.dumps(result, indent=2))
    if result['status'] != 'observed':
        raise SystemExit(1)


if __name__ == '__main__':
    main()

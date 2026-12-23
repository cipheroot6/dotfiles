#!/usr/bin/env python3
"""Private first ext-copy continuation witness and independent stock refusal.

Run ``--mode stock`` first with a stock compositor, matching witness-enabled
plugin, and staged ordinary package. It makes no capture and requires explicit
fence unavailability. Then ``--mode patched --client <capture-hold-client>
--stock-evidence <stock-output>/stock/observations.json`` additionally needs the
experimental compositor's compile-gated first-export receipts. Both modes require
fresh output, --hyprland, --hyprctl, --plugin, --manifest, --render-node,
--lib-dir, --runtime-lib, --kwin and --driver-libs. Missing receipts are failures, never
screenshot fallbacks.
Optional ``--mirror-after-export`` extends patched mode with a private native
mirror-consumption witness; it is not evidence of production behavior.
``--reconfigure-after-marker`` is a separate no-capture, two-output native
geometry-repair witness; it does not claim that a monitor state-only commit
or physical presentation is a composed repair.
``--body`` runs separate no-BODY, expiry, and owner-loss synthetic scenes,
joining source-free UnderOwner placement to bounded committed output samples.
``--unload-at-composed`` witnesses guarded unload, first observer-free repair,
and ordinary plugin reload before a single independent capture.


All compositor and client processes run inside a new PID/mount/network namespace;
only the selected render node, NVIDIA runtime devices, synthetic scene, and fresh evidence directory are
exposed. This must not be run against the user's compositor or workspace.
"""
import argparse
import contextlib
import json
import os
from pathlib import Path
import re
import signal
import subprocess
import sys
import threading
import time

import compute_evidence as evidence
from first_mirror_evidence import DESTINATION, ParkedCapture, configure_outputs, focus

HERE = Path(__file__).resolve().parent
OWNER = 'first-export-owner'
FIXTURE = ('effect.json', 'witness.wasm', 'foreground.frag', 'marker.vert', 'marker.frag')
CAPTURE_REQUEST = re.compile(
    r'(?:ext_image_copy_capture_frame_v1[@#]\d+\.capture\(|'
    r'zwlr_screencopy_manager_v1[@#]\d+\.capture_|'
    r'zwlr_export_dmabuf_manager_v1[@#]\d+\.capture_)')
FENCE_UNAVAILABLE = '[hyprimate] private continuation fence unavailable'
EVENT = re.compile(r'hyprimate continuation (candidate painted|committed|body publication|body planned|body reserved|body accepted|body placed|body committed|body denied|worker reserve|worker proof|worker claim|worker cancel|test ready|test owner|test mask|test commit|test copy|test mirror|test protection|test reconfigure|test pixels|test body|test reload) ([^\n]+)\n')
MARKER_BOX = (400, 168, 432, 184)
BASE_RGB = (32, 64, 96)


def mask_digest(rgba):
    value = 0xcbf29ce484222325
    for byte in bytes(rgba) * (32 * 16):
        value = ((value ^ byte) * 0x100000001b3) & 0xffffffffffffffff
    return f'{value:016x}'


def require(condition, message):
    if not condition:
        raise RuntimeError(message)


def wallpaper(output_x=None):
    """An opaque, fixed, synthetic backdrop; it is not an exported baseline."""
    import gi
    gi.require_version('Gtk', '3.0')
    gi.require_version('Gdk', '3.0')
    gi.require_version('GtkLayerShell', '0.1')
    from gi.repository import Gdk, GLib, Gtk, GtkLayerShell as Layer
    window = Gtk.Window()
    Layer.init_for_window(window)
    if output_x is not None:
        display = Gdk.Display.get_default()
        matches = [display.get_monitor(i) for i in range(display.get_n_monitors())
                   if display.get_monitor(i).get_geometry().x == output_x]
        require(len(matches) == 1, ('cannot identify targeted wallpaper output', output_x, len(matches)))
        Layer.set_monitor(window, matches[0])
    Layer.set_layer(window, Layer.Layer.BACKGROUND)
    Layer.set_namespace(window, 'burn-evidence')
    for edge in (Layer.Edge.TOP, Layer.Edge.RIGHT, Layer.Edge.BOTTOM, Layer.Edge.LEFT):
        Layer.set_anchor(window, edge, True)

    def paint(_window, context):
        if output_x == 1280:
            width, height = _window.get_allocated_width(), _window.get_allocated_height()
            for x, y, rgb in ((0, 0, (48, 96, 144)), (1, 0, (96, 48, 16)),
                              (0, 1, (16, 128, 64)), (1, 1, (192, 160, 32))):
                context.set_source_rgb(*(value / 255 for value in rgb))
                context.rectangle(width * x / 2, height * y / 2, width / 2, height / 2)
                context.fill()
        else:
            context.set_source_rgb(32 / 255, 64 / 255, 96 / 255)
            context.paint()
        return True

    window.connect('draw', paint)
    if output_x is not None:
        GLib.unix_signal_add(GLib.PRIORITY_DEFAULT, signal.SIGUSR1,
                             lambda: (window.queue_draw(), True)[1])
        if output_x == 1280:
            GLib.timeout_add(250, lambda: (window.queue_draw(), True)[1])
    window.show_all()
    Gtk.main()


def body_scene():
    """Only synthetic RGBA surfaces; no framebuffer or external surface is read."""
    import threading
    import cairo
    import gi
    gi.require_version('Gtk', '3.0')
    gi.require_version('Gdk', '3.0')
    gi.require_version('GtkLayerShell', '0.1')
    from gi.repository import Gdk, GLib, Gtk, GtkLayerShell as Layer

    windows = {}
    def rgba_window(title, width, height, paint):
        window = Gtk.Window(title=title)
        window.set_decorated(False)
        window.set_default_size(width, height)
        visual = window.get_screen().get_rgba_visual()
        require(visual is not None, 'synthetic BODY scene requires an RGBA visual')
        window.set_visual(visual)
        window.set_app_paintable(True)
        def draw(_window, context):
            context.set_operator(cairo.OPERATOR_SOURCE)
            context.set_source_rgba(0, 0, 0, 0)
            context.paint()
            paint(context)
            return True
        window.connect('draw', draw)
        return window

    def paint_owner(context):
        context.set_source_rgba(40 / 255, 180 / 255, 80 / 255, 1)
        context.rectangle(88, 0, 32, 160)
        context.fill()
    def paint_sibling(context):
        context.set_source_rgba(0, 0, 1, .5)
        context.paint()
    def paint_top(context):
        context.set_source_rgba(1, 1, 0, .5)
        context.rectangle(312, 216, 32, 24)
        context.fill()

    top = rgba_window('continuation-body-top', 1280, 960, paint_top)
    Layer.init_for_window(top)
    Layer.set_layer(top, Layer.Layer.TOP)
    Layer.set_namespace(top, 'continuation-body-top')
    for edge in (Layer.Edge.TOP, Layer.Edge.RIGHT, Layer.Edge.BOTTOM, Layer.Edge.LEFT):
        Layer.set_anchor(top, edge, True)
    top.set_accept_focus(False)
    top.show_all()

    def command(spec):
        if spec['op'] == 'open':
            ident = spec['id']
            if ident == OWNER:
                paint = paint_owner
            elif ident == 'body-sibling':
                paint = paint_sibling
            else:
                raise RuntimeError(('unknown BODY scene window', ident))
            window = rgba_window('PaperEvidence-' + ident, spec['width'], spec['height'], paint)
            windows[ident] = window
            window.show_all()
        elif spec['op'] == 'damage':
            window = windows.get(spec['id'])
            if not window:
                raise RuntimeError(('cannot damage missing BODY window', spec['id']))
            window.queue_draw()
        elif spec['op'] == 'close':
            window = windows.pop(spec['id'], None)
            if window:
                window.destroy()
        elif spec['op'] == 'quit':
            Gtk.main_quit()
        return False

    def reader():
        for line in sys.stdin:
            GLib.idle_add(command, json.loads(line))
        GLib.idle_add(Gtk.main_quit)
    threading.Thread(target=reader, daemon=True).start()
    print(json.dumps({'ready': True, 'runtime': os.environ['XDG_RUNTIME_DIR']}), flush=True)
    Gtk.main()

class NoCaptureSession(evidence.Session):
    compositor_library_path = '/opt/lib:/opt/driver-lib:/opt/runtime-lib'
    fixture_manifest = '/opt/fixture/effect.json'
    scene_script = None

    def __init__(self, runtime, out, plugin, node, *, probe=False, mirror_after_export=False,
                 protect_after_marker=False, lock_after_marker=False, reconfigure_after_marker=False,
                 body=False, body_control=False, unload_at_composed=False, worker_witness=False):
        super().__init__(runtime, out, plugin, node, 'native', es30=False, capture_boot=False)
        self.probe = probe
        self.mirror_after_export = mirror_after_export
        self.protect_after_marker = protect_after_marker
        self.lock_after_marker = lock_after_marker
        self.reconfigure_after_marker = reconfigure_after_marker
        self.body = body
        self.body_control = body_control
        self.unload_at_composed = unload_at_composed
        self.worker_witness = worker_witness
        self.env.update(WAYLAND_DEBUG='client', LD_LIBRARY_PATH='/opt/driver-lib:/opt/runtime-lib',
                        __EGL_VENDOR_LIBRARY_FILENAMES='/usr/share/glvnd/egl_vendor.d/10_nvidia.json',
                        GBM_BACKENDS_PATH='/opt/driver-lib/gbm', GSETTINGS_BACKEND='memory')

    def start(self, log, argv, **kwargs):
        if len(argv) >= 3 and str(argv[1]).endswith('/burn_evidence.py') and argv[2] == '--wallpaper':
            argv = [sys.executable, str(self.scene_script or HERE / Path(__file__).name), '--wallpaper']
            if self.reconfigure_after_marker or self.unload_at_composed:
                argv += ['--wallpaper-output', '0']
        if self.body and len(argv) >= 2 and str(argv[1]).endswith('/paper_scene.py'):
            argv = [sys.executable, str(self.scene_script or HERE / Path(__file__).name), '--body-scene']
        if Path(str(argv[0])).name == 'Hyprland':
            extra = dict(kwargs.get('extra') or {}, LD_LIBRARY_PATH=self.compositor_library_path)
            if self.probe:
                extra['HYPRLAND_PRIVATE_CONTINUATION_TEST'] = 'first-export-v1'
            if self.mirror_after_export:
                extra['HYPRLAND_PRIVATE_CONTINUATION_MIRROR_TEST'] = '1'
            if self.protect_after_marker:
                extra['HYPRLAND_PRIVATE_CONTINUATION_PROTECT_TEST'] = '1'
            if self.lock_after_marker:
                extra['HYPRLAND_PRIVATE_CONTINUATION_LOCK_TEST'] = '1'
            if self.reconfigure_after_marker:
                extra['HYPRLAND_PRIVATE_CONTINUATION_RECONFIGURE_TEST'] = '1'
            if self.unload_at_composed:
                extra['HYPRLAND_PRIVATE_CONTINUATION_RELOAD_TEST'] = '1'
            if self.body:
                extra['HYPRLAND_PRIVATE_CONTINUATION_BODY_TEST'] = '1'
                if not self.body_control:
                    extra['HYPRIMATE_CONTINUATION_BODY_WITNESS'] = self.fixture_manifest
                    if self.worker_witness:
                        extra['HYPRIMATE_CONTINUATION_WORKER_WITNESS'] = '1'
                        extra['HYPRIMATE_WORKER_WITNESS_HOLD'] = str(self.out / 'worker')
                        extra['HYPRIMATE_CONTINUATION_WORKER_READY'] = str(self.out / 'worker.ready')
                        extra['HYPRIMATE_WORKER_TIMING_TRACE'] = '1'
            kwargs['extra'] = extra
        process = super().start(log, argv, **kwargs)
        if (self.reconfigure_after_marker or self.unload_at_composed) and Path(log).name == 'wallpaper.log':
            self.wallpaper_process = process
        return process

    def start_hyprland(self, config):
        with config.open('a') as stream:
            stream.write('\nhl.window_rule({name="first-export-owner",'
                         'match={title="^PaperEvidence-first-export-owner$"},'
                         'float=true,move="160 160"})\n')
            if self.unload_at_composed:
                stream.write('hl.monitor({output="",mode="1280x960@60",position="0x0",scale=1})\n')
            if self.body:
                stream.write('hl.window_rule({name="body-sibling",match={title="^PaperEvidence-body-sibling$"},'
                             'float=true,move="280 216"})\n')
        return super().start_hyprland(config)

    def hc(self, *args):
        try:
            return super().hc(*args)
        except subprocess.CalledProcessError as error:
            # The private compositor may still be compiling initial shaders.
            # The existing bounded monitor-discovery loop must not treat an IPC
            # read timeout as a ready monitor; all later IPC failures are fatal.
            if args == ('-j', 'monitors') and not self.plugin_loaded and error.returncode == 6:
                with (self.out / 'startup-ipc.log').open('a') as stream:
                    stream.write(str(error.output) + '\n')
                return '[]'
            raise


def audit_no_capture(out):
    requests = []
    for path in out.glob('*.log'):
        for line in path.read_text(errors='replace').splitlines():
            if CAPTURE_REQUEST.search(line):
                requests.append((path.name, line))
    files = [str(p.relative_to(out)) for p in out.rglob('*') if p.is_file() and
             (p.suffix.lower() in ('.png', '.ppm', '.jpg', '.mkv', '.mp4') or
              p.name.startswith('capture-'))]
    require(not requests and not files, ('unexpected capture in no-export control', requests, files))
    return {'capture_requests': 0, 'capture_files': 0,
            'scope': 'WAYLAND_DEBUG client logs of all harness-launched Wayland processes and output files'}


def fixture_configuration(session, manifest):
    session.effect(manifest, 2000)
    session.hc('eval', 'hl.config({plugin={hyprimate={window={close={enabled=false}}}}})')
    expected = {
        'enabled': True, 'style': 'liquid', 'movement:enabled': False,
        'open:enabled': True, 'open:effect': str(manifest), 'open:effect_duration': 2000,
        'close:enabled': False,
    }
    observed = {}
    for suffix, wanted in expected.items():
        option = 'plugin:hyprimate:window:' + suffix
        value = json.loads(session.hc('getoption', '-j', option))
        actual = value.get('str') if isinstance(wanted, str) else (
            value.get('bool', value.get('int')) if isinstance(wanted, bool) else
            value.get('int', value.get('float')))
        require(actual == wanted, ('fixture setting did not stick', option, wanted, value))
        observed[option] = value
    return observed


def stock_control(out, plugin, node, manifest):
    out.mkdir(mode=0o700)
    symbols = subprocess.run(['/usr/bin/nm', '-D', '--defined-only', '/opt/bin/Hyprland'],
                             capture_output=True, text=True, check=True).stdout
    require(not re.search(r'\bhyprland_continuation_fence(?:@\S+)?$', symbols, re.MULTILINE),
            'stock control host exports the experimental fence')
    runtime = Path('/tmp/first-export-x')
    runtime.mkdir(mode=0o700)
    with contextlib.nullcontext(str(runtime)) as tmp:
        session = NoCaptureSession(Path(tmp), out, plugin, node)
        try:
            instance = session.boot()
            monitor = session.monitor()
            require(monitor['scale'] == 1 and monitor['width'] == 1280 and monitor['height'] == 960 and
                    monitor.get('transform') == 0,
                    ('unexpected private output geometry', monitor))
            session.effect(manifest, 2000)
            session.hc('eval', 'hl.config({plugin={hyprimate={window={close={enabled=false}}}}})')
            session.send('open', OWNER, width=240, height=160, construction='light')
            owner = evidence.until(lambda: session.lookup(OWNER), session.scene)
            require(owner['at'] == [160, 160] and owner['size'] == [240, 160],
                    ('fixture owner geometry changed', owner))
            protection = session.hc('getprop', 'address:' + owner['address'], 'no_screen_share')
            require(protection == 'false', ('owner is not an ordinary public window', protection))
            time.sleep(2.4)
            require(session.lookup(OWNER) and session.hypr.poll() is None, 'private owner or compositor disappeared')
            text = (out / 'hyprland.log').read_text(errors='replace')
            require(text.count(FENCE_UNAVAILABLE) == 1, ('missing explicit stock fence refusal', text))
            require('hyprimate continuation candidate painted' not in text and
                    'hyprimate continuation committed' not in text,
                    'stock host emitted a continuation draw or commit')
            audit = audit_no_capture(out)
            result = dict(kind='stock-no-export-refusal', instance=instance, monitor=monitor,
                          owner=owner, effective_no_screen_share=protection,
                          refusal=FENCE_UNAVAILABLE, no_capture=audit,
                          host_sha256=evidence.construction.digest(Path('/opt/bin/Hyprland')),
                          host_fence_exported=False,
                          manifest_sha256=evidence.construction.digest(manifest),
                          fixture_sha256={name: evidence.construction.digest(manifest.parent / name) for name in FIXTURE},
                          plugin_sha256=evidence.construction.digest(plugin),
                          limitations='Fence unavailability and no continuation receipts only; not a visual marker, first-export, mirror, lock, protected-content, or critical-interval proof.')
        finally:
            session.cleanup()
        result['no_capture_after_cleanup'] = audit_no_capture(out)
    evidence.save(out / 'observations.json', result)
    return result


def rows(out):
    text = (out / 'hyprland.log').read_text(errors='replace')
    result = []
    for match in EVENT.finditer(text):
        fields = dict(word.split('=', 1) for word in match[2].split() if '=' in word)
        result.append(dict(kind=match[1], **fields))
    return result


def unique_event(events, kind, **fields):
    matches = [event for event in events if event['kind'] == kind and
               all(event.get(key) == str(value) for key, value in fields.items())]
    require(len(matches) == 1, ('missing or ambiguous continuation receipt', kind, fields, matches))
    return matches[0]


def matching_marker(out, output):
    events = rows(out)
    candidates = [event for event in events if event['kind'] == 'candidate painted']
    if not candidates:
        return None
    require(len(candidates) == 1, ('ambiguous candidate', candidates))
    candidate = candidates[0]
    key = {name: candidate[name] for name in ('incarnation', 'submission')}
    commits = [event for event in events if event['kind'] == 'committed' and
               all(event.get(name) == candidate[name] for name in
                   ('output', 'incarnation', 'submission', 'generation', 'declaration'))]
    masks = [event for event in events if event['kind'] == 'test mask' and
             event.get('output') == output and all(event.get(k) == v for k, v in key.items())]
    native = [event for event in events if event['kind'] == 'test commit' and
              event.get('output') == output and all(event.get(k) == v for k, v in key.items())]
    if not commits or not masks or not native:
        return None
    require(len(commits) == len(masks) == len(native) == 1,
            ('ambiguous matching marker receipts', candidate, commits, masks, native))
    mask, commit = masks[0], native[0]
    require(mask['marker'] == '1' and mask['digest'] == mask_digest((255, 0, 255, 255)),
            ('same-submission readback was not the complete marker', mask))
    require(all(mask.get(k) == commit.get(k) and mask.get(k) for k in
                ('monitor', 'output', 'incarnation', 'submission', 'epoch', 'buffer')) and
            int(mask['epoch']) > 0 and int(mask['buffer'], 0) != 0,
            ('marker mask was not from the committed buffer', mask, commit))
    owner = unique_event(events, 'test owner', output=output, monitor=mask['monitor'],
                         incarnation=mask['incarnation'], epoch=mask['epoch'])
    require(int(owner['submission']) < int(mask['submission']) and int(owner['buffer'], 0) != 0 and
            events.index(owner) < events.index(candidate), ('marker preceded owner collection', owner, mask))
    require(events.index(candidate) < events.index(mask) < events.index(commit) and
            events.index(mask) < events.index(commits[0]),
            ('marker receipt ordering', events))
    return dict(owner=owner, candidate=candidate, driver_commit=commits[0], mask=mask, native_commit=commit)

SUBMISSION_FIELDS = ('incarnation', 'submission', 'epoch', 'output_id', 'swapchain', 'buffer',
                     'renderbuffer', 'resources', 'scene', 'context', 'backend', 'egl_display',
                     'egl_context', 'pass', 'main_fb', 'main_color', 'out_fb', 'out_color',
                     'workspace', 'special_workspace', 'width', 'height', 'scale', 'transform')

# FNV-1a over the four configured opaque 640x480 quadrants in output order.
SECONDARY_DIGEST = '2f063da76bd02325'


def same_submission(left, right):
    return all(left.get(k) == right.get(k) and left.get(k) is not None for k in SUBMISSION_FIELDS)

def valid_submission(receipt):
    nonzero = ('incarnation', 'submission', 'epoch', 'output_id', 'swapchain', 'buffer', 'renderbuffer',
               'resources', 'scene', 'context', 'backend', 'egl_display', 'egl_context', 'pass',
               'main_fb', 'main_color', 'out_fb', 'workspace')
    # The acquired scanout renderbuffer has no texture. Match its identity
    # and native framebuffer; a zero out_color is expected and still paired.
    return all(int(receipt[field]) > 0 for field in nonzero)


def sampled_commit(events, output, *, after=-1):
    """A readback is evidence only when its own acquired buffer committed."""
    for pixel in reversed(events[after + 1:]):
        if (pixel['kind'] != 'test pixels' or pixel['output'] != output or
                pixel['pattern'] != '1' or pixel['digest'] != SECONDARY_DIGEST):
            continue
        paired = [e for e in events if e['kind'] == 'test reconfigure' and e['output'] == output and
                  same_submission(pixel, e)]
        acquired = [e for e in paired if e['phase'] == 'acquired']
        composed = [e for e in paired if e['phase'] == 'composed']
        result = [e for e in paired if e['phase'] == 'result']
        if len(acquired) != 1 or len(composed) != 1 or len(result) != 1:
            continue
        a, c, r = acquired[0], composed[0], result[0]
        if (valid_submission(a) and a['admitted'] == '1' and a['repair'] == '0' and c['mode'] == r['mode'] == '1' and
                r['result'] == '3' and r['commit_id'] == '0' and
                events.index(a) < events.index(pixel) < events.index(c) < events.index(r) and
                events.index(pixel) > after):
            return dict(acquired=a, pixels=pixel, composed=c, result=r)
    return None

def body_sample(events, output, *, after=-1, owner=True, accept=None):
    for pixel in reversed(events[after + 1:]):
        if (pixel['kind'] != 'test body' or pixel.get('phase') != 'pixels' or
                pixel.get('output') != output or pixel.get('owner_present') != str(owner).lower()):
            continue
        paired = [e for e in events if e['kind'] == 'test body' and same_submission(pixel, e)]
        acquired = [e for e in paired if e.get('phase') == 'acquired']
        composed = [e for e in paired if e.get('phase') == 'composed']
        result = [e for e in paired if e.get('phase') == 'result']
        if len(acquired) != 1 or len(composed) != 1 or len(result) != 1:
            continue
        a, c, r = acquired[0], composed[0], result[0]
        if (valid_submission(a) and a['admitted'] == 'true' and c['mode'] == r['mode'] == '1' and
                r['result'] == '3' and r['commit_id'] == '0' and
                events.index(a) < events.index(pixel) < events.index(c) < events.index(r)):
            sample = dict(acquired=a, pixels=pixel, composed=c, result=r)
            if accept is None or accept(sample):
                return sample
    return None


def body_baseline_matches(sample, *, owner):
    rgba = bytes.fromhex(sample['pixels']['rgba'])
    if len(rgba) != 24:
        return False
    tiles = [tuple(rgba[i:i + 4]) for i in range(0, 24, 4)]
    background = (32, 64, 96, 255)
    return (tiles[0] == tiles[4] == tiles[5] == background and
            tiles[1] == ((40, 180, 80, 255) if owner else background) and
            tiles[2][0] in (15, 16) and tiles[2][1] in (31, 32) and
            tiles[2][2] in (175, 176) and tiles[2][3] == 255 and
            tiles[3][0] in (143, 144) and tiles[3][1] in (159, 160) and
            tiles[3][2] in (47, 48) and tiles[3][3] == 255)


def require_body_baseline(sample, *, owner):
    require(body_baseline_matches(sample, owner=owner),
            ('BODY no-witness composition differs from synthetic colors', sample['pixels']['rgba']))
    # Each pair above is floor/ceil of the exact 50% source-over result.
    return sample


def body_positive(events, output, baseline):
    for placed in (e for e in events if e['kind'] == 'body placed'):
        producer, token = int(placed['producer']), int(placed['token'])
        if not producer or not token or producer == token:
            continue
        key = ('output', 'incarnation', 'submission', 'exclusion', 'owner', 'producer',
               'token', 'revision', 'generation', 'declaration')
        related = lambda kind: [e for e in events if e['kind'] == kind and
                                 all(e.get(k) == placed.get(k) for k in key)]
        planned, reserved, accepted = (related('body ' + kind) for kind in ('planned', 'reserved', 'accepted'))
        committed = [e for e in events if e['kind'] == 'body committed' and
                     all(e.get(k) == placed.get(k) for k in
                         ('output', 'incarnation', 'submission', 'exclusion', 'token', 'revision', 'generation', 'declaration'))]
        publications = [e for e in events if e['kind'] == 'body publication' and
                        all(e.get(k) == placed.get(k) for k in
                            ('output', 'incarnation', 'exclusion', 'owner', 'producer', 'generation', 'declaration')) and
                        int(e['submission']) < int(placed['submission'])]
        if not (len(planned) == len(reserved) == len(accepted) == len(committed) == 1 and publications):
            continue
        native = [e for e in events if e['kind'] == 'test body' and
                  e.get('incarnation') == placed['incarnation'] and e.get('submission') == placed['submission']]
        decisions = [e for e in native if e.get('phase') == 'decision']
        wrong = [e for e in decisions if e.get('accepted') == '0' and e.get('wrong_owner') == '1']
        right = [e for e in decisions if e.get('accepted') == '1' and e.get('wrong_owner') == '0']
        bodies = [e for e in native if e.get('phase') == 'body' and e.get('coverage') == 'true']
        pixels = [e for e in native if e.get('phase') == 'pixels']
        checkpoint = [e for e in native if e.get('phase') == 'pre_owner' and e.get('full') == 'true' and
                      e.get('admitted') == 'true']
        if len(wrong) != 1 or len(right) != 1 or len(pixels) != 1 or len(checkpoint) != 1:
            continue
        if not any(e.get('owner') == right[0]['owner'] and e.get('token') == '0' for e in bodies):
            continue
        if (wrong[0]['owner'] != right[0]['owner'] or wrong[0]['attempted'] == right[0]['owner'] or
                checkpoint[0]['owner'] != right[0]['owner'] or events.index(checkpoint[0]) >= events.index(wrong[0])):
            continue
        sample = body_sample(events, output, after=events.index(reserved[0]) - 1)
        if not sample or not same_submission(sample['pixels'], pixels[0]):
            continue
        actual = bytes.fromhex(pixels[0]['rgba'])
        clean = bytes.fromhex(baseline['pixels']['rgba'])
        if len(actual) != 24 or len(clean) != 24:
            continue
        if actual[:4] != bytes((255, 0, 255, 255)) or actual[4:8] != bytes((40, 180, 80, 255)):
            continue
        if not (actual[8] in (127, 128) and actual[9] == 0 and actual[10] == 255 and actual[11] == 255 and
                actual[12] == 255 and actual[13] in (127, 128) and actual[14] in (127, 128) and actual[15] == 255 and
                actual[16:] == clean[16:]):
            continue
        require(events.index(publications[-1]) < events.index(planned[0]) < events.index(reserved[0]) <
                events.index(wrong[0]) < events.index(right[0]) < events.index(accepted[0]) <
                events.index(placed) < events.index(pixels[0]) < events.index(sample['result']) <
                events.index(committed[0]), 'BODY receipt ordering mismatch')
        require(not any(e.get('phase') == 'draw' for e in native), 'BODY candidate fell back to DRAW')
        require(producer != 0 and token != 0 and producer != token,
                'BODY producer and placement identities must be nonzero and distinct')
        return dict(publication=publications[-1], planned=planned[0], reserved=reserved[0],
                    checkpoint=checkpoint[0], wrong_owner=wrong[0], accepted_native=right[0], accepted=accepted[0],
                    placed=placed, sample=sample, committed=committed[0])
    return None

def worker_positive(events, body, held_token):
    publication = body['publication']
    for proof in (e for e in events if e['kind'] == 'worker proof' and e['token'] == held_token):
        matches = lambda kind: [e for e in events if e['kind'] == 'worker ' + kind and
                               all(e.get(k) == proof.get(k) for k in ('token', 'owner', 'source_frame', 'revision'))]
        reservations, claims = matches('reserve'), matches('claim')
        if len(reservations) != 1 or len(claims) != 1:
            continue
        reservation, claim = reservations[0], claims[0]
        if (proof['owner'] != publication['owner'] or proof['revision'] != publication['owner_revision'] or
            any(proof.get(k) != publication.get(k) for k in ('output', 'incarnation', 'exclusion')) or
            reservation['output'] != proof['output'] or int(claim['frame']) <= int(proof['source_frame']) or
            int(publication['submission']) <= int(proof['submission'])):
            continue
        if not (events.index(reservation) < events.index(proof) < events.index(claim) < events.index(publication)):
            continue
        return dict(reservation=reservation, source_owner_proof=proof, claim=claim, publication=publication)
    return None


def loss_terminal(events, old, cleanup):
    return [e for e in events if e['kind'] == 'test body' and
            e.get('phase') == 'result' and same_submission(e, old) and
            ((e.get('result') in ('1', '2') and e.get('cleanup') == cleanup and
              all(e.get('old_' + k) == old[k] for k in SUBMISSION_FIELDS)) or
             (e.get('result') == '3' and e.get('mode') == '1' and e.get('commit_id') == '0'))]


def body_repair(events, output, after, baseline, *, owner):
    for complete in events[after + 1:]:
        if (complete['kind'] != 'test body' or complete.get('phase') != 'completed' or
                complete.get('output') != output or complete.get('cleanup') in (None, '0')):
            continue
        old = {field: complete.get('old_' + field) for field in SUBMISSION_FIELDS}
        prior = [e for e in events[:events.index(complete)] if e['kind'] == 'test body' and
                 e.get('phase') == 'result' and e.get('result') == '3' and same_submission(e, old)]
        old_pixels = [e for e in events[:events.index(complete)] if e['kind'] == 'test body' and
                      e.get('phase') == 'pixels' and same_submission(e, old)]
        placements = [e for e in events[:events.index(complete)] if e['kind'] == 'body placed' and
                      e.get('incarnation') == old['incarnation'] and e.get('submission') == old['submission']]
        aborted = None
        if len(prior) != 1 or len(old_pixels) != 1 or len(placements) != 1:
            # Invalidation can happen after a dirty commit while the next,
            # clean acquisition is active. The fence identifies that aborted
            # acquisition as old_submission, not the preceding dirty one.
            revoked = [e for e in events[after + 1:events.index(complete)] if e['kind'] == 'test body' and
                       e.get('phase') == 'revoked' and e.get('output') == output and
                       e.get('cleanup') == complete['cleanup'] and same_submission(e, old)]
            terminal = loss_terminal(events[after + 1:events.index(complete)], old, complete['cleanup'])
            if len(revoked) != 1 or len(terminal) != 1 or any(
                    revoked[0].get('old_' + k) != old[k] for k in SUBMISSION_FIELDS):
                continue
            if terminal[0]['result'] != '3' and events.index(revoked[0]) >= events.index(terminal[0]):
                continue
            candidates = [e for e in events[after + 1:events.index(revoked[0])] if e['kind'] == 'body placed' and
                          e.get('incarnation') == old['incarnation'] and e.get('exclusion') == old['epoch'] and
                          int(e['submission']) < int(old['submission'])]
            if not candidates:
                continue
            placement = candidates[-1]
            native = [e for e in events[after + 1:events.index(revoked[0])] if e['kind'] == 'test body' and
                      e.get('output') == output and e.get('incarnation') == placement['incarnation'] and
                      e.get('submission') == placement['submission'] and e.get('epoch') == old['epoch']]
            old_pixels = [e for e in native if e.get('phase') == 'pixels' and
                          e.get('rgba', '').startswith('ff00ffff')]
            prior = [e for e in native if e.get('phase') == 'result' and e.get('result') == '3' and
                     e.get('mode') == '1' and e.get('commit_id') == '0']
            commits = [e for e in events[after + 1:events.index(revoked[0])] if e['kind'] == 'body committed' and
                       all(e.get(k) == placement.get(k) for k in
                           ('output', 'incarnation', 'submission', 'exclusion', 'token', 'revision', 'generation', 'declaration'))]
            if (len(old_pixels) != 1 or len(prior) != 1 or len(commits) != 1 or
                    not same_submission(old_pixels[0], prior[0]) or
                    any(prior[0].get(k) != old.get(k) for k in ('output_id', 'swapchain', 'incarnation', 'epoch')) or
                    not (events.index(placement) < events.index(old_pixels[0]) < events.index(prior[0]) <
                         events.index(commits[0]) < events.index(revoked[0]))):
                continue
            placements = [placement]
            aborted = dict(revoked=revoked[0], result=terminal[0])
        related = [e for e in events if e['kind'] == 'test body' and same_submission(e, complete)]
        by_phase = {phase: [e for e in related if e.get('phase') == phase] for phase in
                    ('acquired', 'transferred', 'scene', 'pixels', 'composed', 'result')}
        if any(len(items) != 1 for items in by_phase.values()):
            continue
        a, transfer, scene, pixels, composed, result = (by_phase[p][0] for p in
            ('acquired', 'transferred', 'scene', 'pixels', 'composed', 'result'))
        if aborted and (events.index(aborted['result']) >= events.index(a) or
                        any(e.get('old_' + k) != old[k] for e in (a, transfer, result) for k in SUBMISSION_FIELDS)):
            continue
        if not (a['cleanup'] == transfer['cleanup'] == complete['cleanup'] and
                a['repair'] == transfer['repair'] == complete['repair'] == 'true' and
                scene['full'] == pixels['full'] == 'true' and
                pixels['owner_present'] == str(owner).lower() and pixels['rgba'] == baseline['pixels']['rgba'] and
                pixels['digest'] == baseline['pixels']['digest'] and
                composed['mode'] == result['mode'] == '1' and result['result'] == '3' and result['commit_id'] == '0' and
                events.index(a) < events.index(transfer) < events.index(scene) < events.index(pixels) <
                events.index(composed) < events.index(result) < events.index(complete)):
            continue
        evidence = dict(old_result=prior[0], old_pixels=old_pixels[0], old_placement=placements[0],
                        acquired=a, transferred=transfer, scene=scene, pixels=pixels,
                        composed=composed, result=result, completed=complete)
        if aborted:
            evidence['aborted_acquisition'] = aborted
        return evidence
    return None


def watch_worker_source(out, process, stacking_ready, done, stopped, result, *, revoke):
    """Follow new receipts while the owner is being mapped and stacked."""
    deadline = time.monotonic() + 30
    reservations, proofs, cancelled = {}, {}, set()
    fields, sequence = None, 0
    try:
        with (out / 'hyprland.log').open() as log:
            while time.monotonic() < deadline and process.poll() is None and not stopped.is_set():
                for _ in range(256):
                    offset = log.tell()
                    line = log.readline()
                    if not line or not line.endswith('\n'):
                        log.seek(offset)
                        break
                    sequence += 1
                    if 'hyprimate continuation worker ' not in line:
                        continue
                    match = EVENT.search(line)
                    if not match or match[1] not in ('worker reserve', 'worker proof', 'worker cancel'):
                        continue
                    event = dict(kind=match[1], **dict(part.split('=', 1) for part in match[2].split() if '=' in part))
                    token = event.get('token')
                    if match[1] == 'worker cancel':
                        cancelled.add(token)
                    else:
                        target = reservations if match[1] == 'worker reserve' else proofs
                        require(token not in target, ('duplicate worker source receipt', event))
                        target[token] = (event, sequence)
                held_path = out / 'worker.held'
                if fields is None and held_path.is_file():
                    text = held_path.read_text()
                    if text.endswith('\n'):
                        fields = dict(part.split('=', 1) for part in text.split())
                        require(all(int(fields.get(k, '0')) > 0 for k in ('source_token', 'serial', 'correlation')),
                                ('invalid held worker packet', fields))
                token = fields['source_token'] if fields else None
                if token in cancelled:
                    raise RuntimeError(('held worker source revoked before release', token))
                if token and token in reservations and token in proofs and stacking_ready.is_set():
                    reservation, reserve_offset = reservations[token]
                    proof, proof_offset = proofs[token]
                    require(reserve_offset < proof_offset and all(
                        reservation.get(k) == proof.get(k) and proof.get(k) for k in
                        ('token', 'owner', 'source_frame', 'revision', 'output')),
                        ('worker source reservation does not match proof', reservation, proof))
                    require(all(int(proof.get(k, '0')) > 0 for k in
                                ('token', 'owner', 'source_frame', 'revision', 'output',
                                 'incarnation', 'submission', 'exclusion')),
                            ('invalid native worker owner proof', proof))
                    result.update(fields=fields, reservation=reservation, proof=proof)
                    if not revoke:
                        (out / 'worker.release').touch()
                    return
                time.sleep(.005)
        if not stopped.is_set():
            raise RuntimeError(('worker source witness timed out', process.poll()))
    except Exception as error:
        result['error'] = error
    finally:
        done.set()


def body_control(out, plugin, node, manifest, *, control, owner_loss=False, worker_witness=False, worker_revoke=False):
    out.mkdir(mode=0o700)
    runtime = Path('/tmp/first-export-x')
    runtime.mkdir(mode=0o700)
    session = NoCaptureSession(runtime, out, plugin, node, probe=True, body=True, body_control=control,
                               worker_witness=worker_witness)
    result = None
    watcher_stop = threading.Event()
    watcher = None
    try:
        instance = session.boot()
        monitors = json.loads(session.hc('-j', 'monitors'))
        require(len(monitors) == 1 and monitors[0]['name'] == session.output and
                (monitors[0]['x'], monitors[0]['y'], monitors[0]['width'], monitors[0]['height'],
                 monitors[0]['scale'], monitors[0].get('transform')) == (0, 0, 1280, 960, 1, 0),
                ('unexpected BODY output', monitors))
        def positioned(ident, position, size):
            last = None
            def ready():
                nonlocal last
                last = session.lookup(ident)
                return last if last and last['at'] == position and last['size'] == size else None
            try:
                return evidence.until(ready, session.scene)
            except RuntimeError as error:
                raise RuntimeError(('BODY window did not reach expected geometry',
                                    ident, position, size, last)) from error

        session.send('open', 'body-sibling', width=32, height=24)
        sibling = positioned('body-sibling', [280, 216], [32, 24])
        # Finish the sibling's own opening before the owner's BODY attempt.
        time.sleep(2.5)
        configuration = fixture_configuration(session, manifest)
        stacking_ready, source_done, source = threading.Event(), threading.Event(), {}
        if worker_witness and not control:
            watcher = threading.Thread(target=watch_worker_source,
                args=(out, session.hypr, stacking_ready, source_done, watcher_stop, source),
                kwargs={'revoke': worker_revoke}, daemon=True)
            watcher.start()
        session.send('open', OWNER, width=240, height=160)
        owner = positioned(OWNER, [160, 160], [240, 160])
        def raise_sibling():
            selector = 'address:' + sibling['address']
            session.hc('eval', 'assert(hl.dispatch(hl.dsp.window.alter_zorder({mode="top",'
                       f'window={json.dumps(selector)}}})).ok)')
        raise_sibling()
        stacking_ready.set()
        if worker_witness and not control:
            (out / 'worker.ready').touch()
            session.send('damage', OWNER)
        held = None
        if worker_witness and not control:
            require(source_done.wait(30), 'worker source watcher did not finish')
            if 'error' in source:
                raise source['error']
            fields, held = source['fields'], source['proof']
            reservations = [source['reservation']]
            if worker_revoke:
                selector = 'address:' + owner['address']
                session.hc('eval', 'assert(hl.dispatch(hl.dsp.window.set_prop({prop="no_screen_share",'
                           f'value="1",window={json.dumps(selector)}}})).ok)')
                require(session.hc('getprop', selector, 'no_screen_share') == 'true',
                        'owner protection did not take effect')
                cancellation = evidence.until(lambda: next((e for e in rows(out) if e['kind'] == 'worker cancel' and
                                                           e['token'] == held['token']), None), session.hypr)
                (out / 'worker.release').touch()
                # A revoked held packet ends with the worker's own `cancelled` receipt; `released`
                # is only emitted for a packet that was never revoked.
                evidence.until(lambda: re.search(r'worker-witness (?:cancelled|released) source_token=' + held['token'] + r'\b',
                                                 (out / 'hyprland.log').read_text(errors='replace')), session.hypr)
                events = rows(out)
                require(not any((e['kind'] == 'worker claim' and e.get('token') == held['token']) or
                                (e['kind'] == 'body publication' and e.get('owner') == held['owner'] and
                                 e.get('owner_revision') == held['revision']) for e in events),
                        ('revoked packet was claimed or published', held))
                result = dict(kind='worker-revoked-before-delivery', held=fields, source_owner_proof=held,
                              reservation=reservations[0], cancellation=cancellation,
                              limitations='Source cancellation was observed before release; no stale claim or publication was observed through the release receipt. This does not prove a later stale claim was attempted.',
                              no_capture=audit_no_capture(out))
                return result
            evidence.until(lambda: re.search(r'worker-witness released source_token=' + held['token'] + r'\b',
                                             (out / 'hyprland.log').read_text(errors='replace')), session.hypr)
        if control:
            time.sleep(2.5)
            baseline = evidence.until(lambda: body_sample(
                rows(out), session.output, accept=lambda sample: body_baseline_matches(sample, owner=True)),
                session.hypr)
            session.send('close', OWNER)
            evidence.until(lambda: not session.lookup(OWNER), session.scene)
            absent = evidence.until(lambda: body_sample(
                rows(out), session.output, owner=False,
                accept=lambda sample: body_baseline_matches(sample, owner=False)), session.hypr)
            require_body_baseline(baseline, owner=True)
            require_body_baseline(absent, owner=False)
            require(not any(e['kind'] in ('body planned', 'body reserved', 'body accepted', 'body placed',
                                          'body committed') for e in rows(out)), 'mode-off BODY unexpectedly executed')
            result = dict(kind='body-disabled-control', instance=instance, monitor=monitors[0],
                          owner=owner, sibling=sibling, configuration=configuration,
                          baseline=baseline, absent=absent)
        else:
            baseline_file = Path('/evidence/body-control/observations.json')
            control_data = json.loads(baseline_file.read_text())
            require(control_data.get('kind') == 'body-disabled-control' and
                    control_data.get('fixture_sha256') ==
                    {name: evidence.construction.digest(manifest.parent / name) for name in FIXTURE} and
                    control_data.get('no_capture_after_cleanup', {}).get('capture_requests') == 0,
                    'BODY control is not independently matched')
            proof = evidence.until(lambda: body_positive(rows(out), session.output, control_data['baseline']), session.hypr)
            worker_proof = None
            if worker_witness:
                worker_proof = evidence.until(lambda: worker_positive(rows(out), proof, held['token']), session.hypr)
            dirty_index = rows(out).index(proof['sample']['result'])
            if owner_loss:
                session.send('close', OWNER)
                evidence.until(lambda: not session.lookup(OWNER), session.scene)
                repair = evidence.until(lambda: body_repair(rows(out), session.output, dirty_index,
                                                            control_data['absent'], owner=False), session.hypr)
                result = dict(kind='body-owner-loss-repair', instance=instance, monitor=monitors[0],
                              owner=owner, sibling=sibling, configuration=configuration,
                              baseline=control_data['absent'], positive=proof, no_owner_repair=repair)
            else:
                repair = evidence.until(lambda: body_repair(rows(out), session.output, dirty_index,
                                                            control_data['baseline'], owner=True), session.hypr)
                session.send('close', OWNER)
                evidence.until(lambda: not session.lookup(OWNER), session.scene)
                absent = evidence.until(lambda: body_sample(rows(out), session.output, owner=False), session.hypr)
                require(absent['pixels']['rgba'] == control_data['absent']['pixels']['rgba'] and
                        absent['pixels']['digest'] == control_data['absent']['pixels']['digest'],
                        'owner removal did not restore matched clean samples')
                result = dict(kind='body-owner-composition', instance=instance, monitor=monitors[0],
                              owner=owner, sibling=sibling, configuration=configuration,
                              baseline=control_data['baseline'], positive=proof, expiry_repair=repair,
                              no_owner=absent)
        result['fixture_sha256'] = {name: evidence.construction.digest(manifest.parent / name) for name in FIXTURE}
        if not control and worker_proof is not None:
            result['worker_proof'] = worker_proof
            result['worker_held'] = fields
        result['no_capture'] = audit_no_capture(out)
    finally:
        watcher_stop.set()
        if watcher:
            watcher.join()
        session.cleanup()
        after = audit_no_capture(out)
        if result is not None:
            result['no_capture_after_cleanup'] = after
            evidence.save(out / 'observations.json', result)
    return result


def reconfigure_evidence(session, out, owner, marker, outputs, b_before):
    # This is intentionally the first IPC after the marker's matching commit.
    session.hc('eval', f'hl.monitor({{output={json.dumps(session.output)},mode="1280x960@60",'
               'position="0x0",scale=2,transform=2})')

    def applied():
        current = {m['name']: m for m in json.loads(session.hc('-j', 'monitors'))}
        if set(current) != {session.output, DESTINATION}:
            return None
        a, b = current[session.output], current[DESTINATION]
        if (a['id'], a['x'], a['y'], a['width'], a['height'], a['scale'], a['transform'], a['mirrorOf']) != (
                outputs[session.output]['id'], 0, 0, 1280, 960, 2, 2, 'none'):
            return None
        if abs(a.get('refreshRate', 0) - 60) > .1:
            return None
        if any(b.get(k) != outputs[DESTINATION].get(k) for k in
               ('id', 'name', 'x', 'y', 'width', 'height', 'refreshRate', 'scale', 'transform', 'mirrorOf', 'activeWorkspace')):
            return None
        return current

    applied_outputs = evidence.until(applied, session.hypr)
    evidence.until(lambda: any(e['kind'] == 'test reconfigure' and e['phase'] == 'completed' and
                               e['output'] == session.output and int(e['cleanup']) > 0 for e in rows(out)),
                   session.hypr)
    events = rows(out)
    completes = [e for e in events if e['kind'] == 'test reconfigure' and e['phase'] == 'completed' and
                 e['output'] == session.output and int(e['cleanup']) > 0]
    require(len(completes) == 1, ('missing or ambiguous geometry repair completion', completes))
    complete = completes[0]
    complete_index = events.index(complete)
    b_after = evidence.until(lambda: sampled_commit(rows(out), DESTINATION, after=complete_index), session.hypr)
    events = rows(out)
    a_events = [e for e in events[:events.index(complete) + 1] if e['kind'] == 'test reconfigure' and
                e['output'] == session.output]
    marker_index = events.index(marker['native_commit'])
    revokes = [e for e in a_events if e['phase'] == 'revoked' and int(e['cleanup']) > 0 and
               events.index(e) > marker_index]
    require(revokes, 'missing geometry revocation')
    revoke = revokes[0]
    old = {k: revoke['old_' + k] for k in SUBMISSION_FIELDS}
    # The layout notification and the following acquisition can each
    # invalidate. Both must carry one unchanged outstanding cleanup debt.
    require(valid_submission(old) and all(
            same_submission(old, e) and e['admitted'] == '0' and e['cleanup'] == revoke['cleanup'] and
            all(e['old_' + k] == old[k] for k in SUBMISSION_FIELDS) for e in revokes),
            ('revocation did not preserve its exact old submission and cleanup debt', revokes))
    old_key = {k: old[k] for k in ('incarnation', 'submission', 'epoch', 'buffer')}
    old_key['output'] = session.output
    old_acquired = unique_event(events[:events.index(revoke)], 'test reconfigure', phase='acquired', **old_key)
    reservation = unique_event(events[:events.index(revoke)], 'test reconfigure', phase='reservation', **old_key)
    old_mask = unique_event(events[:events.index(revoke)], 'test mask', **old_key)
    old_commit = unique_event(events[:events.index(revoke)], 'test commit', **old_key)
    old_composed = unique_event(events[:events.index(revoke)], 'test reconfigure', phase='composed', **old_key)
    old_result = unique_event(events[:events.index(revoke)], 'test reconfigure', phase='result', **old_key)
    require(all(same_submission(e, old) for e in (old_acquired, reservation, old_composed, old_result)) and
            old_acquired['admitted'] == '1' and old_acquired['repair'] == '0' and
            old_mask['monitor'] == old_commit['monitor'] == revoke['monitor'] == reservation['monitor'] ==
            str(outputs[session.output]['id']) and
            old_mask['marker'] == '1' and old_mask['digest'] == mask_digest((255, 0, 255, 255)) and
            old_composed['mode'] == old_result['mode'] == '1' and old_composed['commit_id'] == '0' and
            old_result['result'] == '3' and old_result['commit_id'] == '0' and
            events.index(old_acquired) < events.index(reservation) < events.index(old_mask) < events.index(old_composed) <
            events.index(old_result) < events.index(old_commit) < events.index(revoke) and
            events.index(marker['native_commit']) <= events.index(old_commit),
            ('revoked submission was not the exact committed reserved marker', old, reservation, old_mask, old_result))
    require((old['width'], old['height'], old['scale'], old['transform']) == ('1280', '960', '1', '0') and
            valid_submission(complete) and int(complete['incarnation']) > int(old['incarnation']) and
            int(complete['epoch']) > int(old['epoch']) and int(complete['submission']) > int(old['submission']) and
            complete['output_id'] == old['output_id'] and complete['monitor'] == revoke['monitor'] and
            complete['cleanup'] == revoke['cleanup'] and complete['admitted'] == '0' and complete['repair'] == '1' and
            complete['mode'] == '1' and complete['result'] == '3' and complete['commit_id'] == '0' and
            (complete['width'], complete['height'], complete['scale'], complete['transform']) == ('1280', '960', '2', '2') and
            (complete['x'], complete['y'], complete['logical_w'], complete['logical_h']) == ('0', '0', '640', '480'),
            ('invalid new geometry repair identity', old, complete))
    for field in SUBMISSION_FIELDS:
        require(complete['old_' + field] == old[field], ('cleanup old identity changed', field, revoke, complete))
    held = events[events.index(revoke):events.index(complete) + 1]
    require(not any(e['kind'] == 'test reconfigure' and e['output'] == session.output and
                    (e['phase'] == 'reservation' or (e['phase'] == 'revoked' and e not in revokes) or
                     (e['phase'] == 'acquired' and e['admitted'] != '0')) for e in held[1:]),
            ('new admission, paint or cleanup debt before repair', held))

    def one(phase):
        matches = [e for e in held if e['kind'] == 'test reconfigure' and e['phase'] == phase and
                   e['output'] == session.output and same_submission(e, complete)]
        require(len(matches) == 1, ('missing or ambiguous repair phase', phase, matches))
        return matches[0]

    acquired, transfer, scene, composed, result = (one(p) for p in
                                                    ('acquired', 'transferred', 'scene', 'composed', 'result'))
    pixels = [e for e in held if e['kind'] == 'test pixels' and e['output'] == session.output and
              same_submission(e, complete)]
    require(len(pixels) == 1, ('missing or ambiguous repair pixels', pixels))
    pixels = pixels[0]
    require(acquired['admitted'] == transfer['admitted'] == '0' and acquired['repair'] == transfer['repair'] == '1' and
            acquired['cleanup'] == transfer['cleanup'] == complete['cleanup'] and
            all(e['old_' + k] == old[k] for e in (acquired, transfer) for k in SUBMISSION_FIELDS) and
            scene['full'] == pixels['full'] == '1' and
            pixels['markers'] == '0' and pixels['background'] == '1' and
            composed['mode'] == result['mode'] == '1' and result['result'] == '3' and
            result['commit_id'] == composed['commit_id'] == '0' and
            events.index(revoke) < events.index(acquired) < events.index(transfer) < events.index(scene) <
            events.index(pixels) < events.index(composed) < events.index(result) < events.index(complete),
            ('incomplete acquired-buffer geometry repair', held))
    before, after = b_before['pixels'], b_after['pixels']
    secondary = [e for e in events[events.index(b_before['result']) + 1:events.index(b_after['result']) + 1]
                 if e['kind'] == 'test reconfigure' and e['output'] == DESTINATION]
    # A general layout notification may revoke a clean admission on B.
    # It must not route A's paint debt to B or change B's scene identity.
    require(all(before[k] == after[k] for k in ('monitor', 'output', 'output_id', 'incarnation', 'resources',
                                                  'scene', 'workspace', 'special_workspace',
                                                  'width', 'height', 'scale', 'transform', 'digest')) and
            before['monitor'] == str(outputs[DESTINATION]['id']) and int(after['submission']) > int(before['submission']) and
            int(after['epoch']) >= int(before['epoch']) and
            not any(e['phase'] in ('reservation', 'transferred', 'completed') or e['cleanup'] != '0' or
                    e['repair'] == '1' for e in secondary) and
            (after['epoch'] == before['epoch'] or any(e['phase'] == 'revoked' for e in secondary)),
            ('secondary scene identity, pixels, or cleanup debt changed', b_before, b_after, secondary))
    after_outputs = applied()
    require(after_outputs is not None, 'output geometry or secondary workspace changed after repair')
    live = session.lookup(OWNER)
    require(live and live['address'] == owner['address'] and live['monitor'] == outputs[session.output]['id'] and
            session.hc('getprop', 'address:' + owner['address'], 'no_screen_share') == 'false',
            ('public owner changed during repair', live))
    return dict(before_outputs=outputs, applied_outputs=applied_outputs, after_outputs=after_outputs, marker=marker, old=old,
                reservation=reservation, old_acquired=old_acquired, old_mask=old_mask, old_composed=old_composed,
                old_result=old_result, old_commit=old_commit,
                revocation=revoke, revocations=revokes, acquired=acquired, transfer=transfer, scene=scene, pixels=pixels,
                composed=composed, result=result, completion=complete, secondary_before=b_before, secondary_after=b_after)


def protection_evidence(session, out, owner, marker, *, lock_after_marker=False):
    selector = 'address:' + owner['address']
    def prop(value):
        session.hc('eval', 'assert(hl.dispatch(hl.dsp.window.set_prop({prop="no_screen_share",'
                   f'value="{value}",window={json.dumps(selector)}}})).ok)')
    active_state = '2' if lock_after_marker else '1'
    lock = None

    def receipts():
        return [e for e in rows(out) if e['kind'] == 'test protection' and e['output'] == session.output]

    require(session.hc('getprop', selector, 'no_screen_share') == 'false', 'owner was already protected')
    if lock_after_marker:
        lock = session.start(out / 'session-lock.log',
                             [sys.executable, str(HERE / 'shader_evidence.py'), '--lock-fixture'],
                             stdin=subprocess.PIPE, extra={'LD_PRELOAD': 'libgtk4-layer-shell.so.0'})
        evidence.until(lambda: 'LOCKED' in (out / 'session-lock.log').read_text(errors='replace'), lock)
        require(lock.poll() is None, 'session lock client exited after LOCKED')
        require(session.hc('getprop', selector, 'no_screen_share') == 'false',
                'lock scenario unexpectedly protected the owner')
    else:
        prop('1')
        require(session.hc('getprop', selector, 'no_screen_share') == 'true', 'owner protection did not take effect')
    evidence.until(lambda: any(e['phase'] == 'completed' and e['protected'] == active_state
                               for e in receipts()), session.hypr)
    events = rows(out)
    traces = [e for e in events if e['kind'] == 'test protection' and e['output'] == session.output]
    revokes = [e for e in traces if e['phase'] == 'revoked' and e['protected'] == active_state]
    require(len(revokes) == 1, ('missing or ambiguous protected revocation', revokes))
    revoke = revokes[0]
    before_revoke = events[:events.index(revoke)]
    reservations = [e for e in before_revoke if e['kind'] == 'test protection' and
                    e['phase'] == 'reservation' and e['output'] == session.output]
    require(reservations, 'no paint reservation before protected revocation')
    latest = reservations[-1]
    key = {k: latest[k] for k in ('output', 'incarnation', 'submission', 'epoch', 'buffer')}
    require(latest['protected'] == '0' and int(latest['output_id']) != 0 and int(latest['buffer']) != 0,
            ('invalid last reservation', latest))
    mask = unique_event(before_revoke, 'test mask', **key)
    commit = unique_event(before_revoke, 'test commit', **key)
    require(mask['marker'] == '1' and mask['digest'] == mask_digest((255, 0, 255, 255)) and
            before_revoke.index(latest) < before_revoke.index(mask) < before_revoke.index(commit) and
            before_revoke.index(marker['native_commit']) <= before_revoke.index(commit),
            ('latest reservation did not commit the exact marker', latest, mask, commit))
    marker_results = [e for e in before_revoke if e['kind'] == 'test protection' and e['phase'] == 'result' and
                      all(e.get(k) == v for k, v in key.items())]
    require(len(marker_results) == 1 and marker_results[0]['mode'] == '1' and marker_results[0]['result'] == '3',
            ('reserved marker lacks synchronous native commit', marker_results))
    require(int(revoke['cleanup']) > 0 and revoke['admitted'] == '0' and
            revoke['incarnation'] == latest['incarnation'] and revoke['output_id'] == latest['output_id'],
            ('revocation did not retain output and cleanup debt', revoke, latest))
    protected = events[events.index(revoke):]
    protected_traces = [e for e in protected if e['kind'] == 'test protection' and e['output'] == session.output]
    completions = [e for e in protected_traces if e['phase'] == 'completed' and e['protected'] == active_state]
    require(len(completions) == 1, ('missing or ambiguous protected completion', completions))
    complete = completions[0]
    held = protected_traces[:protected_traces.index(complete) + 1]
    require(all(e['protected'] == active_state for e in held) and
            not any(e['phase'] in ('reservation', 'revoked') for e in held[1:]) and
            not any(e['phase'] == 'acquired' and e['admitted'] != '0' for e in held),
            ('unexpected admission, reservation, policy or revocation while protected', held))
    repair_key = {k: complete[k] for k in ('output', 'incarnation', 'submission', 'epoch', 'output_id', 'buffer', 'cleanup')}
    require(complete['cleanup'] == revoke['cleanup'] and complete['incarnation'] == latest['incarnation'] and
            complete['output_id'] == latest['output_id'] and int(complete['epoch']) > int(latest['epoch']) and
            int(complete['buffer']) != 0 and complete['mode'] == '1' and complete['result'] == '3' and
            complete['admitted'] == '0' and complete['repair'] == '1',
            ('invalid synchronous cleanup completion', revoke, complete))
    def one(phase):
        matches = [e for e in held if e['phase'] == phase and all(e.get(k) == v for k, v in repair_key.items())]
        require(len(matches) == 1, ('missing or ambiguous repair receipt', phase, matches))
        return matches[0]
    acquired, transfer, plan, composed, result = (one(p) for p in
                                                  ('acquired', 'transferred', 'plan', 'composed', 'result'))
    finals = [e for e in held if e['phase'] == 'final' and all(e.get(k) == v for k, v in repair_key.items()
                                                               if k != 'cleanup')]
    require(len(finals) == 1 and plan['full'] == '1' and finals[0]['full'] == '1' and finals[0]['mode'] == '1' and
            acquired['admitted'] == '0' and acquired['repair'] == '1' and
            transfer['admitted'] == '0' and transfer['repair'] == '1' and
            composed['mode'] == '1' and result['mode'] == '1' and result['result'] == '3' and
            held.index(acquired) < held.index(transfer) < held.index(plan) < held.index(finals[0]) <
            held.index(composed) < held.index(result) < held.index(complete),
            ('incomplete protected repair sequence', held))
    if lock_after_marker:
        require(lock.poll() is None, 'session lock client exited before repair completion')
        require(session.hc('getprop', selector, 'no_screen_share') == 'false',
                'lock repair involved no_screen_share')
        lock.stdin.write(b'unlock\n')
        lock.stdin.flush()
        require(lock.wait(timeout=5) == 0, 'private session unlock failed')
    else:
        require(session.hc('getprop', selector, 'no_screen_share') == 'true', 'protection released before completion')
        prop('unset')
        require(session.hc('getprop', selector, 'no_screen_share') == 'false', 'owner protection did not clear')
    # Recovery only: the protected repair above must complete without this repaint.
    session.send('generation', OWNER, generation=1)
    def recovery():
        current = receipts()
        return next((e for e in current[current.index(complete) + 1:] if e['phase'] == 'result' and
                     e['protected'] == '0' and e['result'] == '3'), None)
    recovered = evidence.until(recovery, session.hypr)
    recovery_key = {k: recovered[k] for k in ('output', 'incarnation', 'submission', 'epoch', 'buffer')}
    evidence.until(lambda: any(e['kind'] == 'test commit' and all(e.get(k) == v for k, v in recovery_key.items())
                               for e in rows(out)), session.hypr)
    events = rows(out)
    protected_tail = [e for e in events[events.index(complete) + 1:events.index(recovered)]
                      if e['kind'] == 'test protection' and e['output'] == session.output and e['protected'] == active_state]
    require(not any(e['phase'] in ('reservation', 'revoked') or
                    (e['phase'] == 'acquired' and e['admitted'] != '0') for e in protected_tail),
            ('unexpected protected activity before release', protected_tail))
    release_revokes = [e for e in events[events.index(complete) + 1:events.index(recovered)]
                       if e['kind'] == 'test protection' and e['output'] == session.output and
                       e['phase'] == 'revoked' and e['protected'] == '0']
    require(len(release_revokes) == 1 and release_revokes[0]['cleanup'] == '0',
            ('missing or ambiguous clear-policy transition', release_revokes))
    key = {k: recovered[k] for k in ('output', 'incarnation', 'submission', 'epoch', 'buffer')}
    require(recovered['incarnation'] == complete['incarnation'] and recovered['output_id'] == complete['output_id'] and
            int(recovered['epoch']) > int(complete['epoch']) and
            recovered['admitted'] == '1' and recovered['repair'] == '0' and recovered['mode'] == '1',
            ('first post-release commit was not ordinary synchronous recovery', recovered))
    clean_mask = unique_event(events, 'test mask', **key)
    clean_commit = unique_event(events, 'test commit', **key)
    require(clean_mask['marker'] == '0' and clean_mask['digest'] == mask_digest((*BASE_RGB, 255)) and
            events.index(complete) < events.index(clean_mask) < events.index(recovered) < events.index(clean_commit),
            ('first recovery commit did not contain the exact baseline patch', recovered, clean_mask, clean_commit))
    proof = dict(marker=marker, latest_reservation=latest, reserved_marker_mask=mask, reserved_marker_commit=commit,
                 revocation=revoke, acquired=acquired, transfer=transfer, plan=plan, final=finals[0],
                 composed=composed, result=result, completion=complete, recovery=recovered,
                 recovery_mask=clean_mask, recovery_commit=clean_commit)
    if lock_after_marker:
        proof['session_lock'] = dict(client='shader_evidence.py --lock-fixture', handshake='LOCKED',
                                     unlock='stdin unlock', exit_status=lock.returncode,
                                     native_policy_state=2, owner_no_screen_share=False)
    return proof


def audit_first_capture(out):
    requests = []
    for path in out.glob('*.log'):
        requests.extend((path.name, line) for line in path.read_text(errors='replace').splitlines()
                        if CAPTURE_REQUEST.search(line))
    require(len(requests) == 1 and requests[0][0] == 'parked-capture.log',
            ('expected exactly one capture request from the parked client', requests))
    files = sorted(str(p.relative_to(out)) for p in out.rglob('*') if p.is_file() and
                   (p.suffix.lower() in ('.png', '.ppm', '.jpg', '.mkv', '.mp4') or
                    p.name.startswith('capture-')))
    require(files == ['capture/capture-1.ppm'], ('unexpected capture evidence files', files))
    return requests[0][1]


def mirror_evidence(session, out, copy):
    # The authorized capture remains parked throughout setup and consumption.
    outputs = configure_outputs(session)
    require(not any(event['kind'] == 'test mirror' for event in rows(out)),
            'native mirror receipt preceded mirror configuration')
    session.hc('eval', f'hl.monitor({{output="{DESTINATION}",mode="1280x960@60",'
               f'position="1280x0",scale=1,mirror={json.dumps(session.output)}}})')

    def first_mirror():
        matches = [event for event in rows(out) if event['kind'] == 'test mirror']
        require(len(matches) <= 1, ('ambiguous first native mirror receipt', matches))
        return matches[0] if matches else None

    receipt = evidence.until(first_mirror, session.hypr)
    events = rows(out)
    source_key = dict(monitor=copy['monitor'], output=session.output,
                      **{name: receipt['source_' + name] for name in
                         ('incarnation', 'submission', 'epoch', 'buffer')})
    source_mask = unique_event(events, 'test mask', **source_key)
    source_commit = unique_event(events, 'test commit', **source_key)
    baseline = mask_digest((*BASE_RGB, 255))
    require(receipt['source'] == session.output and receipt['output'] == DESTINATION and
            receipt['source_incarnation'] == copy['incarnation'] and
            receipt['incarnation'] != receipt['source_incarnation'] and
            int(receipt['source_submission']) >= int(copy['submission']) and
            int(receipt['backing'], 0) != 0 and
            int(receipt['backing'], 0) == int(copy['backing'], 0) == int(source_commit['backing'], 0) and
            all(int(receipt[field], 0) > 0 for field in ('incarnation', 'submission', 'epoch', 'buffer')) and
            source_mask['marker'] == receipt['marker'] == '0' and
            source_mask['digest'] == receipt['digest'] == baseline,
            ('native mirror lacks matching clean source and destination pixels', copy, source_mask, source_commit, receipt))
    same_source = receipt['source_submission'] == copy['submission']
    require(events.index(source_mask) < events.index(source_commit) < events.index(receipt) and
            events.index(copy) < events.index(receipt) and
            ((same_source and all(source_key[name] == copy[name] for name in
                                  ('incarnation', 'submission', 'epoch', 'buffer')) and
              events.index(source_commit) < events.index(copy)) or
             (not same_source and events.index(copy) < events.index(source_mask))),
            ('native mirror receipt ordering', copy, source_mask, source_commit, receipt))
    require(not any(event['kind'] == 'test commit' and event.get('output') == session.output
                    for event in events[events.index(source_commit) + 1:events.index(receipt)]),
            ('source changed before destination commit', source_commit, receipt))
    monitors = {row['name']: row for row in json.loads(session.hc('-j', 'monitors', 'all'))}
    require(DESTINATION in monitors and
            (monitors[DESTINATION]['width'], monitors[DESTINATION]['height'],
             monitors[DESTINATION]['scale'], monitors[DESTINATION]['transform']) == (1280, 960, 1, 0) and
            monitors[DESTINATION]['mirrorOf'] == str(outputs[session.output]['id']),
            ('native destination was not configured as a mirror', monitors))
    return dict(outputs_before=outputs, outputs_after=monitors, source_mask=source_mask,
                source_commit=source_commit, destination_commit=receipt,
                scope='Private synthetic first native mirror commit only; not production, critical-interval, '
                      'lock, protected-content, or physical-presentation proof.')


def patched_control(out, plugin, node, manifest, client, stock_file, mirror_after_export=False,
                    protect_after_marker=False, lock_after_marker=False, reconfigure_after_marker=False,
                    unload_at_composed=False):
    stock = json.loads(stock_file.read_text())
    require(stock.get('kind') == 'stock-no-export-refusal' and stock.get('refusal') == FENCE_UNAVAILABLE and
            stock.get('host_fence_exported') is False and
            stock.get('no_capture', {}).get('capture_requests') == 0 and
            stock.get('no_capture', {}).get('capture_files') == 0 and
            stock.get('no_capture_after_cleanup', {}).get('capture_requests') == 0 and
            stock.get('no_capture_after_cleanup', {}).get('capture_files') == 0 and
            stock.get('fixture_sha256') == {name: evidence.construction.digest(manifest.parent / name)
                                            for name in FIXTURE},
            'missing matching independent stock no-export refusal')
    out.mkdir(mode=0o700)
    runtime = Path('/tmp/first-export-x')
    runtime.mkdir(mode=0o700)
    with contextlib.nullcontext(str(runtime)) as tmp:
        session = NoCaptureSession(Path(tmp), out, plugin, node, probe=True,
                                   mirror_after_export=mirror_after_export, protect_after_marker=protect_after_marker,
                                   lock_after_marker=lock_after_marker, reconfigure_after_marker=reconfigure_after_marker,
                                   unload_at_composed=unload_at_composed)
        capture = None
        protected_result = None
        reload_result = None
        try:
            instance = session.boot()
            monitors = json.loads(session.hc('-j', 'monitors'))
            require(len(monitors) == 1, ('expected exactly one private output', monitors))
            monitor = monitors[0]
            require(monitor['name'] == session.output and monitor['scale'] == 1 and
                    (monitor['x'], monitor['y'], monitor['width'], monitor['height']) == (0, 0, 1280, 960) and
                    monitor.get('transform') == 0, ('unexpected private output', monitor))
            outputs = b_before = None
            if reconfigure_after_marker:
                outputs = configure_outputs(session)
                require(all(abs(m.get('refreshRate', 0) - 60) <= .1 for m in outputs.values()),
                        ('private outputs are not at the requested refresh rate', outputs))
                focus(session, session.output)
                background_b = session.start(out / 'wallpaper-b.log',
                                             [sys.executable, str(HERE / Path(__file__).name),
                                              '--wallpaper', '--wallpaper-output', '1280'])
                b_before = evidence.until(lambda: sampled_commit(rows(out), DESTINATION), background_b)
                os.kill(session.wallpaper_process.pid, signal.SIGUSR1)
            require((out / 'hyprland.log').read_text(errors='replace').count(
                '[hyprimate] private continuation fence installed') == 1, 'experimental fence was not installed')
            configuration = fixture_configuration(session, manifest)
            version = json.loads(session.hc('-j', 'version'))
            evidence.save(out / 'fixture-configuration.json', dict(version=version, options=configuration))
            audit_no_capture(out)
            # Wait for an admitted native traversal of just the synthetic wallpaper.
            # Boot completion alone does not establish continuation eligibility.
            evidence.until(lambda: any(e['kind'] == 'test ready' and e['output'] == session.output
                                       for e in rows(out)), session.hypr)
            if unload_at_composed:
                from continuation_reload_evidence import unload_at_composed as witness_reload
                reload_result = witness_reload(sys.modules[__name__], session, out, plugin, client, instance,
                                               monitor, version, configuration, stock, stock_file, manifest)
                return reload_result
            session.send('open', OWNER, width=240, height=160, construction='light')
            owner = evidence.until(lambda: session.lookup(OWNER), session.scene)
            require(owner['at'] == [160, 160] and owner['size'] == [240, 160] and
                    (not reconfigure_after_marker or owner['monitor'] == monitor['id']) and
                    session.hc('getprop', 'address:' + owner['address'], 'no_screen_share') == 'false',
                    ('ordinary fixed owner unavailable', owner))
            clients = json.loads(session.hc('-j', 'clients'))
            require(len([item for item in clients if item.get('mapped')]) == 1,
                    ('unexpected mapped window', clients))
            marker = evidence.until(lambda: matching_marker(out, session.output), session.hypr)
            if reconfigure_after_marker:
                proof = reconfigure_evidence(session, out, owner, marker, outputs, b_before)
                ready = unique_event(rows(out), 'test ready', output=session.output)
                require(int(ready['submission']) < int(marker['owner']['submission']),
                        ('producer ran before native fixture readiness', ready, marker['owner']))
                protected_result = dict(kind='reconfigure-repair-after-ordinary-committed-continuation',
                    instance=instance, monitor=monitor, owner=owner, version=version, configuration=configuration,
                    reconfiguration=proof, no_capture=audit_no_capture(out), expected_baseline_rgb=BASE_RGB,
                    marker_box=MARKER_BOX, host_sha256=evidence.construction.digest(Path('/opt/bin/Hyprland')),
                    plugin_sha256=evidence.construction.digest(plugin), stock_plugin_sha256=stock['plugin_sha256'],
                    stock_observations_sha256=evidence.construction.digest(stock_file),
                    fixture_sha256={name: evidence.construction.digest(manifest.parent / name) for name in FIXTURE},
                    limitations=('Private synthetic two-output composed repair only. The monitor rule may make a '
                                 'state-only backend commit before repair; this is not proof of that commit, '
                                 'every old swapchain buffer, export, mirror, protected content or physical presentation.'))
                return protected_result
            ready = unique_event(rows(out), 'test ready', output=session.output)
            require(int(ready['submission']) < int(marker['owner']['submission']),
                    ('producer ran before native fixture readiness', ready, marker['owner']))
            before = audit_no_capture(out)
            if protect_after_marker or lock_after_marker:
                proof = protection_evidence(session, out, owner, marker, lock_after_marker=lock_after_marker)
                protected_result = dict(kind=('locked-repair-after-ordinary-committed-continuation' if lock_after_marker
                                              else 'protected-repair-after-ordinary-committed-continuation'),
                    instance=instance, monitor=monitor, owner=owner, version=version, configuration=configuration,
                    protection=proof, no_capture_before_protection=before, no_capture=audit_no_capture(out),
                    expected_baseline_rgb=BASE_RGB, marker_box=MARKER_BOX,
                    host_sha256=evidence.construction.digest(Path('/opt/bin/Hyprland')),
                    plugin_sha256=evidence.construction.digest(plugin), stock_plugin_sha256=stock['plugin_sha256'],
                    stock_observations_sha256=evidence.construction.digest(stock_file),
                    limitations=('Private synthetic single-output session-lock repair only; no locked pixels, '
                                 'export, mirror, protected-content, critical-interval, or physical-presentation proof.'
                                 if lock_after_marker else
                                 'Private synthetic single-output protection only; no protected pixels, export, mirror, lock, critical-interval, or physical-presentation proof.'))
                return protected_result
            # Do not even create the ext source/session until the marker's matching commit.
            capture = ParkedCapture(session, client)
            requested_ns = time.monotonic_ns()
            image = capture.capture()
            ready_ns = time.monotonic_ns()
            require(image.crop(MARKER_BOX).tobytes() == bytes(BASE_RGB) * (32 * 16),
                    'first exported marker patch differs from the independently specified opaque background')
            events = rows(out)
            copies = [event for event in events if event['kind'] == 'test copy']
            require(len(copies) == 1, ('missing or duplicate first-copy receipt', copies))
            copy = copies[0]
            key = {name: copy[name] for name in ('monitor', 'output', 'incarnation', 'submission', 'epoch', 'buffer')}
            clean_mask = unique_event(events, 'test mask', **key)
            clean_commit = unique_event(events, 'test commit', **key)
            require(copy['output'] == session.output and copy['monitor'] == marker['mask']['monitor'] and
                    copy['incarnation'] == marker['mask']['incarnation'] and
                    int(copy['epoch']) > int(marker['mask']['epoch']) and
                    int(copy['backing'], 0) != 0 and copy['backing'] == clean_commit['backing'] and
                    clean_mask['marker'] == '0' and clean_mask['digest'] == mask_digest((*BASE_RGB, 255)),
                    ('first-copy source lacks matching independently clean committed mask', copy, clean_mask, clean_commit))
            require(events.index(marker['native_commit']) < events.index(clean_mask) <
                    events.index(clean_commit) < events.index(copy),
                    ('copy did not follow marker and clean source commits', events))
            request = audit_first_capture(out)
            log = (out / 'parked-capture.log').read_text(errors='replace')
            frame_id = re.search(r'ext_image_copy_capture_frame_v1[@#](\d+)\.capture\(', request)
            created = re.search(r'ext_image_copy_capture_session_v1[@#](\d+)\.create_frame\('
                                r'[^\n]*ext_image_copy_capture_frame_v1[@#](\d+)', log)
            require(frame_id and created and created[1] == copy['session'] and
                    frame_id[1] == created[2] == copy['frame'],
                    ('copy receipt does not identify the requested protocol frame', copy, request))
            mirror = None
            if mirror_after_export:
                mirror = mirror_evidence(session, out, copy)
                audit_first_capture(out)
            result = dict(kind='first-ext-copy-after-ordinary-committed-continuation', instance=instance,
                          monitor=monitor, owner=owner, version=version, configuration=configuration,
                          marker=marker, clean_mask=clean_mask,
                          clean_commit=clean_commit, first_copy=copy, protocol_request=request,
                          request_interval_monotonic_ns=[requested_ns, ready_ns], no_capture_before_request=before,
                          expected_baseline_rgb=BASE_RGB, marker_box=MARKER_BOX,
                          host_sha256=evidence.construction.digest(Path('/opt/bin/Hyprland')),
                          plugin_sha256=evidence.construction.digest(plugin),
                          stock_plugin_sha256=stock['plugin_sha256'],
                          capture_sha256=evidence.construction.digest(out / 'capture/capture-1.ppm'),
                          stock_observations_sha256=evidence.construction.digest(stock_file),
                          limitations='Private synthetic single-output ext copy only; not mirror, lock, protected-content, critical-interval, or physical-presentation proof.')
            if mirror is not None:
                result['mirror_after_export'] = mirror
        finally:
            if capture:
                capture.close()
            if unload_at_composed and sys.exc_info()[0] is not None and getattr(session, 'plugin_loaded', False):
                try:
                    if session.hypr.poll() is None and not json.loads(session.hc('-j', 'plugin', 'list')):
                        session.plugin_loaded = False
                except (OSError, ValueError, subprocess.SubprocessError):
                    pass
            session.cleanup()
            if unload_at_composed and reload_result is not None:
                audit_first_capture(out)
                evidence.save(out / 'observations.json', reload_result)
            if protect_after_marker or lock_after_marker or reconfigure_after_marker:
                after = audit_no_capture(out)
                if protected_result is not None:
                    protected_result['no_capture_after_cleanup'] = after
                    evidence.save(out / 'observations.json', protected_result)
        audit_first_capture(out)
    evidence.save(out / 'observations.json', result)
    return result


def existing_file(value):
    path = Path(value).resolve(strict=True)
    if not path.is_file():
        raise argparse.ArgumentTypeError(f'not a file: {path}')
    return path


def nix_roots(paths, library_path):
    """Mount the resolved ELF dependencies and interpreter, not the host store."""
    roots = set()
    for binary in paths:
        result = subprocess.run(['/usr/bin/ldd', str(binary)], capture_output=True, text=True,
                                env=dict(os.environ, LD_LIBRARY_PATH=library_path))
        require(result.returncode == 0 and 'not found' not in result.stdout,
                ('cannot resolve ELF dependencies', str(binary), result.stdout, result.stderr))
        for name in re.findall(r'/nix/store/[^\s()]+', str(binary) + '\n' + result.stdout):
            path = Path(name)
            for item in (path, path.resolve(strict=True)):
                if item.is_relative_to('/nix/store') and len(item.parts) >= 4:
                    roots.add(Path(*item.parts[:4]))
    require(all(root.is_dir() for root in roots), ('missing Nix ELF dependency', sorted(map(str, roots))))
    return roots


def launch(args):
    require(not args.output.exists(), 'output directory must not exist')
    require(args.render_node.is_char_device() and args.render_node.parent == Path('/dev/dri') and
            re.fullmatch(r'renderD\d+', args.render_node.name), 'expected a DRM render character device')
    guest_node = '/dev/dri/' + args.render_node.name
    require(args.manifest.name == 'effect.json', 'expected staged effect.json')
    for name in FIXTURE:
        require((args.manifest.parent / name).is_file(), ('missing staged fixture asset', name))
    require(args.lib_dir.is_dir(), 'library directory does not exist')
    require(args.driver_libs.is_dir() and (args.driver_libs / 'libEGL_nvidia.so.0').is_file() and
            (args.driver_libs / 'gbm').is_dir(), 'matching NVIDIA userspace libraries unavailable')
    require(args.runtime_lib.is_dir() and (args.runtime_lib / 'libwasmtime.so').is_file(),
            'Wasmtime runtime library unavailable')
    require(os.access(args.kwin, os.X_OK) and 'security.capability' not in os.listxattr(args.kwin),
            'KWin must be the uncapped executable copy')
    no_capture_mode = args.protect_after_marker or args.lock_after_marker or args.reconfigure_after_marker or args.body
    require(not (args.mirror_after_export or no_capture_mode or args.unload_at_composed) or args.mode == 'patched',
            'private continuation extensions require patched mode')
    if args.mode == 'patched':
        require((args.body or args.stock_evidence) and (args.client or no_capture_mode),
                'patched mode requires --stock-evidence (except BODY) and, unless no-capture mode, --client')
    require(not no_capture_mode or not args.client, 'no-capture mode cannot include a capture client')
    common_libs = ':'.join(map(str, (args.driver_libs, args.runtime_lib)))
    roots = nix_roots([args.kwin] + ([args.client] if args.client else []), common_libs)
    roots |= nix_roots([args.hyprland, args.hyprctl, args.plugin], str(args.lib_dir) + ':' + common_libs)
    for root in args.nix_store_root:
        require(root.parent == Path('/nix/store') and root.is_dir(), ('invalid Nix store root', root))
        roots.add(root)
    args.output.mkdir(mode=0o700, parents=True)
    command = ['/usr/bin/env', '-i', '/usr/bin/bwrap', '--unshare-all', '--as-pid-1',
               '--new-session', '--die-with-parent', '--ro-bind', '/usr', '/usr',
               '--symlink', 'usr/lib', '/lib', '--symlink', 'usr/lib', '/lib64',
               '--symlink', 'usr/bin', '/bin', '--ro-bind', '/etc', '/etc',
               '--ro-bind', '/sys', '/sys', '--proc', '/proc', '--dev', '/dev',
               '--dir', '/dev/dri', '--dev-bind', str(args.render_node), guest_node,
               '--dev-bind-try', '/dev/nvidiactl', '/dev/nvidiactl',
               '--dev-bind-try', '/dev/nvidia0', '/dev/nvidia0',
               '--dev-bind-try', '/dev/nvidia1', '/dev/nvidia1',
               '--dev-bind-try', '/dev/nvidia-uvm', '/dev/nvidia-uvm',
               '--tmpfs', '/tmp', '--tmpfs', '/run', '--ro-bind-try', '/run/udev/data', '/run/udev/data',
               '--dir', '/opt/bin', '--ro-bind', str(args.hyprland), '/opt/bin/Hyprland',
               '--ro-bind', str(args.hyprctl), '/opt/bin/hyprctl',
               '--ro-bind', str(args.kwin), '/opt/bin/kwin_wayland',
               '--ro-bind', str(args.driver_libs), '/opt/driver-lib',
               '--ro-bind', str(args.lib_dir), '/opt/lib',
               '--ro-bind', str(args.runtime_lib), '/opt/runtime-lib',
               '--ro-bind', str(HERE), '/opt/nested', '--ro-bind', str(args.plugin), '/opt/hyprimate.so',
               '--ro-bind', str(args.manifest.parent), '/opt/fixture',
               '--bind', str(args.output), '/evidence', '--chdir', '/tmp',
               '--setenv', 'PATH', '/opt/bin:/usr/bin', '--setenv', 'LANG', 'C.UTF-8',
               '--setenv', 'LD_LIBRARY_PATH', '/opt/driver-lib:/opt/runtime-lib', '--setenv', 'HOME', '/tmp',
               '--setenv', 'FIRST_EXPORT_RENDER_NODE', guest_node]
    if roots:
        command.extend(('--dir', '/nix', '--dir', '/nix/store'))
        for root in sorted(roots):
            command.extend(('--ro-bind', str(root), str(root)))
    if args.mode == 'patched':
        if args.stock_evidence:
            command.extend(('--ro-bind', str(args.stock_evidence), '/opt/stock.json'))
        if not no_capture_mode:
            command.extend(('--ro-bind', str(args.client), '/opt/bin/capture-hold-client'))
    command.extend(('--', '/usr/bin/python', '-B', '/opt/nested/first_export_continuation_evidence.py',
                    '--inside-' + args.mode))
    if args.mirror_after_export:
        command.append('--mirror-after-export')
    if args.protect_after_marker:
        command.append('--protect-after-marker')
    if args.lock_after_marker:
        command.append('--lock-after-marker')
    if args.reconfigure_after_marker:
        command.append('--reconfigure-after-marker')
    if args.body:
        command.append('--body')
    if args.worker_witness:
        command.append('--worker-witness')
    if args.unload_at_composed:
        command.append('--unload-at-composed')
    evidence.save(args.output / 'launch.json', dict(command=command,
        host_hyprland_sha256=evidence.construction.digest(args.hyprland),
        host_hyprctl_sha256=evidence.construction.digest(args.hyprctl),
        kwin_sha256=evidence.construction.digest(args.kwin),
        driver_egl_sha256=evidence.construction.digest(args.driver_libs / 'libEGL_nvidia.so.0'),
        wasmtime_sha256=evidence.construction.digest(args.runtime_lib / 'libwasmtime.so'),
        nix_store_roots=sorted(map(str, roots)),
        plugin_sha256=evidence.construction.digest(args.plugin),
        fixture_sha256={name: evidence.construction.digest(args.manifest.parent / name) for name in FIXTURE},
        client_sha256=evidence.construction.digest(args.client) if args.client else None,
        stock_observations_sha256=evidence.construction.digest(args.stock_evidence) if args.stock_evidence else None))
    if args.body:
        control_command = command + ['--body-control']
        completed = subprocess.run(control_command, text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        (args.output / 'body-control-launch.log').write_text(completed.stdout)
        require(completed.returncode == 0, ('private BODY control failed', completed.returncode,
                                            str(args.output / 'body-control-launch.log')))
    completed = subprocess.run(command, text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    (args.output / 'launch.log').write_text(completed.stdout)
    require(completed.returncode == 0, ('private ' + args.mode + ' run failed', completed.returncode,
                                       str(args.output / 'launch.log')))
    if args.body:
        loss_command = command + ['--body-owner-loss']
        loss = subprocess.run(loss_command, text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        (args.output / 'body-owner-loss-launch.log').write_text(loss.stdout)
        require(loss.returncode == 0, ('private BODY owner-loss run failed', loss.returncode,
                                       str(args.output / 'body-owner-loss-launch.log')))
    if args.worker_witness:
        revoked = subprocess.run(command + ['--worker-revoke'], text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        (args.output / 'worker-revoke-launch.log').write_text(revoked.stdout)
        require(revoked.returncode == 0, ('private worker revocation failed', revoked.returncode,
                                         str(args.output / 'worker-revoke-launch.log')))
    print(f'{args.mode} evidence: {args.output / ("body" if args.body else args.mode) / "observations.json"}')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('output', nargs='?', type=lambda p: Path(p).absolute())
    for flag in ('hyprland', 'hyprctl', 'plugin', 'manifest', 'render-node', 'kwin'):
        parser.add_argument('--' + flag, type=existing_file if flag != 'render-node' else
                            lambda p: Path(p).resolve(strict=True))
    parser.add_argument('--lib-dir', type=lambda p: Path(p).resolve(strict=True))
    parser.add_argument('--runtime-lib', type=lambda p: Path(p).resolve(strict=True))
    parser.add_argument('--nix-store-root', action='append', default=[],
                        type=lambda p: Path(p).resolve(strict=True))
    parser.add_argument('--driver-libs', type=lambda p: Path(p).resolve(strict=True))
    parser.add_argument('--mode', choices=('stock', 'patched'), default='stock')
    parser.add_argument('--client', type=existing_file)
    parser.add_argument('--stock-evidence', type=existing_file)
    extensions = parser.add_mutually_exclusive_group()
    extensions.add_argument('--mirror-after-export', action='store_true',
                            help='also witness the first private native mirror commit after the first export')
    extensions.add_argument('--protect-after-marker', action='store_true',
                            help='witness protected native repair without any capture client')
    extensions.add_argument('--lock-after-marker', action='store_true',
                            help='witness session-lock native repair without any capture client')
    extensions.add_argument('--reconfigure-after-marker', action='store_true',
                            help='witness private two-output geometry repair without any capture client')
    extensions.add_argument('--body', action='store_true',
                            help='witness source-free owner-relative BODY composition without capture')
    parser.add_argument('--worker-witness', action='store_true',
                        help='require correlated delayed worker reservation and native owner proof (with --body)')
    extensions.add_argument('--unload-at-composed', action='store_true',
                            help='witness guarded unload and first observer-free repair before reload and capture')
    parser.add_argument('--inside-stock', action='store_true', help=argparse.SUPPRESS)
    parser.add_argument('--inside-patched', action='store_true', help=argparse.SUPPRESS)
    parser.add_argument('--wallpaper', action='store_true', help=argparse.SUPPRESS)
    parser.add_argument('--wallpaper-output', type=int, choices=(0, 1280), help=argparse.SUPPRESS)
    parser.add_argument('--body-scene', action='store_true', help=argparse.SUPPRESS)
    parser.add_argument('--body-control', action='store_true', help=argparse.SUPPRESS)
    parser.add_argument('--body-owner-loss', action='store_true', help=argparse.SUPPRESS)
    parser.add_argument('--worker-revoke', action='store_true', help=argparse.SUPPRESS)
    args = parser.parse_args()
    if args.worker_witness and not args.body:
        parser.error('--worker-witness requires --body')
    if (args.mirror_after_export or args.protect_after_marker or args.lock_after_marker or
            args.reconfigure_after_marker or args.body or args.unload_at_composed) and (args.inside_stock or
            (not args.inside_patched and args.mode != 'patched')):
        parser.error('private continuation extensions require patched mode')
    if args.wallpaper:
        require(os.getpid() != 1 and Path('/opt/nested').is_dir(), 'wallpaper only inside private harness')
        wallpaper(args.wallpaper_output)
    elif args.body_scene:
        require(os.getpid() != 1 and Path('/opt/nested').is_dir(), 'BODY scene only inside private harness')
        body_scene()
    elif args.inside_stock:
        require(os.getpid() == 1, 'private PID namespace required')
        stock_control(Path('/evidence/stock'), Path('/opt/hyprimate.so'),
                      Path(os.environ['FIRST_EXPORT_RENDER_NODE']), Path('/opt/fixture/effect.json'))
    elif args.inside_patched:
        require(os.getpid() == 1, 'private PID namespace required')
        if args.body:
            body_control(Path('/evidence/body-control' if args.body_control else
                              '/evidence/worker-revoke' if args.worker_revoke else
                              '/evidence/body-owner-loss' if args.body_owner_loss else '/evidence/body'),
                         Path('/opt/hyprimate.so'), Path(os.environ['FIRST_EXPORT_RENDER_NODE']),
                         Path('/opt/fixture/effect.json'), control=args.body_control, owner_loss=args.body_owner_loss,
                         worker_witness=args.worker_witness, worker_revoke=args.worker_revoke)
        else:
            patched_control(Path('/evidence/patched'), Path('/opt/hyprimate.so'),
                            Path(os.environ['FIRST_EXPORT_RENDER_NODE']), Path('/opt/fixture/effect.json'),
                            None if args.protect_after_marker or args.lock_after_marker or args.reconfigure_after_marker
                            else Path('/opt/bin/capture-hold-client'), Path('/opt/stock.json'), args.mirror_after_export,
                            args.protect_after_marker, args.lock_after_marker, args.reconfigure_after_marker,
                            args.unload_at_composed)
    else:
        if any(getattr(args, name) is None for name in
               ('output', 'hyprland', 'hyprctl', 'plugin', 'manifest', 'render_node', 'lib_dir',
                'runtime_lib', 'kwin', 'driver_libs')):
            parser.error('output, --hyprland, --hyprctl, --plugin, --manifest, --render-node, --lib-dir, '
                         '--runtime-lib, --kwin and --driver-libs are required')
        launch(args)


if __name__ == '__main__':
    main()

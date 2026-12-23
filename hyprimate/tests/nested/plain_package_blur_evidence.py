#!/usr/bin/env python3
"""Witness plain (non-lifecycle) package blur on stock Hyprland in a private nested session.

A plain package that declares blur_mask must draw its own color and posed coverage
for mapped Open on a blurred window, and keep Hyprland blurring under its Close,
without an opt-in flag. No host socket, configuration or installed plugin is touched.
"""
import argparse
import json
from pathlib import Path
import shutil
import signal
import subprocess as sp
import sys
import tempfile
import time

from PIL import Image, ImageChops, ImageStat

import shader_evidence as base
from shader_evidence import (ROOT, SCENE_CONFIG, WIDTH, HEIGHT, client_box, color_bias,
                             evidence, probe_package, selection, settings)

BLUR = ('hl.config({decoration={active_opacity=0.65,inactive_opacity=0.65,'
        'blur={enabled=true,size=6,passes=2}}})')


def run(out, plugin, runtime, processes):
    import os
    home = runtime / 'home'
    home.mkdir()
    env = dict(os.environ, XDG_RUNTIME_DIR=str(runtime), HOME=str(home),
               XDG_CONFIG_HOME=str(home / 'config'), XDG_CACHE_HOME=str(home / 'cache'),
               XDG_DATA_HOME=str(home / 'data'), XDG_STATE_HOME=str(home / 'state'),
               XDG_SESSION_TYPE='wayland', GDK_BACKEND='wayland', QT_QPA_PLATFORM='wayland',
               NO_AT_BRIDGE='1', HYPRLAND_NO_SD_VARS='1', HYPRLAND_NO_SD_NOTIFY='1')
    for name in ('DISPLAY', 'WAYLAND_DISPLAY', 'WAYLAND_SOCKET', 'HYPRLAND_INSTANCE_SIGNATURE',
                 'DBUS_SESSION_BUS_ADDRESS', 'SESSION_MANAGER', 'XDG_SESSION_ID'):
        env.pop(name, None)

    def start(name, command, stdin=None):
        with (out / f'{name}.log').open('w') as log:
            process = sp.Popen(command, env=env, stdin=stdin, stdout=log,
                               stderr=sp.STDOUT, start_new_session=True)
        processes.append(process)
        return process

    parent = start('parent', ['dbus-run-session', '--', 'kwin_wayland', '--virtual', '--width', '1280',
                              '--height', '960', '--no-lockscreen', '--no-global-shortcuts',
                              '--socket', 'shader-parent'])
    evidence.until(lambda: (runtime / 'shader-parent').is_socket(), parent)
    env.update(WAYLAND_DISPLAY='shader-parent', AQ_BACKENDS='wayland')
    evidence.until(lambda: 'wl_output' in sp.run(['wayland-info'], env=env, text=True,
                                                 capture_output=True, timeout=2).stdout, parent)
    config = runtime / 'hyprland.lua'
    base_config = (ROOT / 'tests/nested/hyprland.lua').read_text() + SCENE_CONFIG
    config.write_text(base_config)
    compositor = start('hyprland', ['Hyprland', '-c', config])

    def identify():
        result = sp.run(['hyprctl', 'instances', '-j'], env=env, text=True,
                        capture_output=True, timeout=5).stdout.strip()
        if not result.startswith('['):
            return None
        return next((entry for entry in json.loads(result)
                     if entry['pid'] == compositor.pid and
                     (runtime / 'hypr' / entry['instance'] / '.socket.sock').is_socket()), None)

    instance = evidence.until(identify, compositor)
    env.update(HYPRLAND_INSTANCE_SIGNATURE=instance['instance'], WAYLAND_DISPLAY=instance['wl_socket'])

    def hc(*command):
        result = sp.run(['hyprctl', '-i', instance['instance'], *command], env=env,
                        text=True, capture_output=True, timeout=10)
        reply = result.stdout.strip()
        if result.returncode or (command[0] in ('eval', 'dispatch', 'plugin') and reply != 'ok'):
            raise RuntimeError((command, reply, result.stderr))
        return reply

    monitor = evidence.until(lambda: next((m for m in json.loads(hc('-j', 'monitors'))
                                           if m['name'].startswith('WAYLAND-') and m['width'] > 0), None),
                             compositor)
    output = monitor['name']

    def snap(name):
        path = out / f'{name}.png'
        sp.run(['grim', '-l', '1', '-o', output, path], env=env, check=True, timeout=8)
        with Image.open(path) as image:
            return image.convert('RGB')

    hc('plugin', 'load', str(plugin))
    hc('dismissnotify', '-1')
    background = start('wallpaper', [sys.executable, str(ROOT / 'tests/nested/shader_evidence.py'),
                                     '--wallpaper'])
    evidence.until(lambda: 'burn-evidence' in hc('-j', 'layers'), background)
    scene = start('client', [sys.executable, ROOT / 'tests/nested/paper_scene.py'], sp.PIPE)

    def send(operation, ident, **options):
        scene.stdin.write((json.dumps(dict(op=operation, id=ident, **options)) + '\n').encode())
        scene.stdin.flush()

    def client(ident):
        return next((item for item in json.loads(hc('-j', 'clients'))
                     if item['title'] == f'PaperEvidence-{ident}' and item['mapped']), None)

    def reload_with(open_effect, close_effect, native=''):
        replacement = config.with_suffix('.tmp')
        replacement.write_text(base_config + native + '\n' + settings(open_effect, close_effect) + '\n')
        replacement.replace(config)
        hc('reload')
        errors = hc('configerrors')
        if errors:
            raise RuntimeError(('private Hyprland config reload failed', errors))
        hc('dismissnotify', '-1')

    def open_client(ident):
        send('open', ident, width=WIDTH, height=HEIGHT)
        return evidence.until(lambda: client(ident), scene)

    def close_client(ident):
        send('close', ident)
        evidence.until(lambda: client(ident) is None, scene)

    def difference(left, right, box=None):
        image = ImageChops.difference(left, right)
        return sum(ImageStat.Stat(image.crop(box) if box else image).mean) / 3

    previous = None
    stable = 0

    def settled():
        nonlocal previous, stable
        current = snap('background')
        same = previous is not None and ImageChops.difference(previous, current).getbbox() is None
        stable = stable + 1 if same else 0
        previous = current
        return current if stable >= 3 and max(current.getpixel((200, 200))) > 80 else None

    baseline = evidence.until(settled, compositor)
    open_client('warmup'); time.sleep(.65); close_client('warmup'); time.sleep(.65)
    baseline = evidence.until(settled, compositor)

    green, magenta = [0, 1, 0], [1, 0, 1]
    local = probe_package(runtime, 'plain-blur', 'tint')
    spec = json.loads(local.read_text())
    spec.pop('fragment')
    spec.update(blur_mask=True, bounds=[.25, 0, .25, 0], passes=[dict(
        name='shift', phase='render', vertex='shift.vert', fragment='probe.frag', outputs=['output'])])
    local.write_text(json.dumps(spec))
    (local.parent / 'shift.vert').write_text('''
out vec2 hypr_uv;
void main() {
    vec2 p = vec2(float((gl_VertexID << 1) & 2), float(gl_VertexID & 2));
    hypr_uv = p;
    gl_Position = vec4(p * 2.0 - 1.0 + vec2(.28,0), 0.0, 1.0);
}''')
    (local.parent / 'probe.frag').write_text('''
layout(location=0) out vec4 color;
void main() {
    vec2 uv = hypr_window_uv();
    vec4 native = hypr_sample_source(uv);
    float progress = hypr_event == 0 ? hypr_progress : (1.0 - hypr_progress);
    if (hypr_blur_mask) {
        color = vec4(native.r * progress);
    } else {
        float a = (uv.y > .33 && uv.y < .67) ? 0.0 : native.a * progress;
        color = vec4(tint * a, a);
    }
}
''')
    metrics = {}
    reload_with(selection(local, 4500, green), selection(local, 1600, magenta), BLUR)
    box = client_box(open_client('plain-blur'))
    time.sleep(1.05)
    opening = snap('plain-open-posed')
    metrics['open-green-bias'] = color_bias(opening, box, 'green')
    hc('eval', 'hl.config({plugin={hyprimate={window={open={enabled=false}}}}})')
    time.sleep(.15)
    reference = snap('plain-open-native-reference')
    metrics['open-vs-native'] = difference(opening, reference, box)
    if metrics['open-green-bias'] < 12 or metrics['open-vs-native'] < 8:
        raise RuntimeError(('plain blurred Open did not present the posed package pair', metrics))
    close_client('plain-blur')
    time.sleep(.35)
    closing = snap('plain-close-blur')
    metrics['close-magenta-bias'] = color_bias(closing, box, 'magenta')
    if metrics['close-magenta-bias'] < 12:
        raise RuntimeError(('plain blurred Close did not present the package', metrics))
    time.sleep(1.5)
    metrics['retired-residue'] = difference(snap('plain-retired'), baseline)
    if metrics['retired-residue'] > 1:
        raise RuntimeError(('plain blurred Close left pixels behind', metrics))
    # A package that declares no blur_mask gets coverage from its color alpha.
    unmasked = probe_package(runtime, 'plain-alpha', 'tint')
    spec = json.loads(unmasked.read_text())
    spec.pop('fragment')
    spec.update(bounds=[.25, 0, .25, 0], passes=[dict(
        name='shift', phase='render', vertex='shift.vert', fragment='probe.frag', outputs=['output'])])
    unmasked.write_text(json.dumps(spec))
    (unmasked.parent / 'shift.vert').write_text((local.parent / 'shift.vert').read_text())
    (unmasked.parent / 'probe.frag').write_text('''
layout(location=0) out vec4 color;
void main() {
    vec2 uv = hypr_window_uv();
    vec4 native = hypr_sample_source(uv);
    float progress = hypr_event == 0 ? hypr_progress : (1.0 - hypr_progress);
    float a = (uv.y > .33 && uv.y < .67) ? 0.0 : native.a * progress;
    color = vec4(tint * a, a);
}
''')
    reload_with(selection(unmasked, 4500, green), selection(unmasked, 1600, magenta), BLUR)
    box = client_box(open_client('plain-alpha'))
    time.sleep(1.05)
    opening = snap('alpha-open-posed')
    metrics['alpha-open-green-bias'] = color_bias(opening, box, 'green')
    hc('eval', 'hl.config({plugin={hyprimate={window={open={enabled=false}}}}})')
    time.sleep(.15)
    metrics['alpha-open-vs-native'] = difference(opening, snap('alpha-open-native-reference'), box)
    if metrics['alpha-open-green-bias'] < 12 or metrics['alpha-open-vs-native'] < 8:
        raise RuntimeError(('unmasked blurred Open did not present the alpha-derived pair', metrics))
    close_client('plain-alpha')
    time.sleep(.35)
    metrics['alpha-close-magenta-bias'] = color_bias(snap('alpha-close-blur'), box, 'magenta')
    if metrics['alpha-close-magenta-bias'] < 12:
        raise RuntimeError(('unmasked blurred Close did not present the package', metrics))
    time.sleep(1.5)
    metrics['alpha-retired-residue'] = difference(snap('alpha-retired'), baseline)
    if metrics['alpha-retired-residue'] > 1:
        raise RuntimeError(('unmasked blurred Close left pixels behind', metrics))
    (out / 'metrics.json').write_text(json.dumps(metrics, indent=2) + '\n')
    print(json.dumps(metrics, indent=2))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('output', type=Path)
    parser.add_argument('--plugin', type=Path, default=ROOT / 'build/hyprimate.so')
    args = parser.parse_args()
    out = args.output.resolve()
    out.mkdir(parents=True, exist_ok=False)
    processes = []
    with tempfile.TemporaryDirectory(prefix='hs.', dir='/tmp') as temporary:
        try:
            run(out, args.plugin.resolve(strict=True), Path(temporary), processes)
        finally:
            for process in reversed(processes):
                if process.poll() is None:
                    import os
                    os.killpg(process.pid, signal.SIGTERM)
                    try:
                        process.wait(3)
                    except sp.TimeoutExpired:
                        os.killpg(process.pid, signal.SIGKILL)
                        process.wait()
            for log in Path(temporary).glob('hypr/*/hyprland.log'):
                shutil.copyfile(log, out / 'private-hyprland.log')


if __name__ == '__main__':
    main()

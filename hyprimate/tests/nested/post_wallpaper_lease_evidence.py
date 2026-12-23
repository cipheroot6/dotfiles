#!/usr/bin/env python3
"""Private vkms/Mesa PostWallpaper lease evidence, not production qualification.

Build the standalone fixture against the complete matching private Hyprland SDK
and build the existing capture-hold-client separately. This runner stages only
read-only inputs into five fresh KVM guests; it does not connect to the host
compositor, DRM devices, home, or network. Retain the independent existing
stock-no-provider and ABI2 source-free controls as separate evidence.
"""
import argparse
import base64
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess as sp
import sys

HERE = Path(__file__).resolve().parent
FIXTURE = HERE / 'fixtures/post_wallpaper_lease'
DEST = (140, 76, 104, 72)
BOTTOM = (217, 40, 115)


def require(condition, message):
    if not condition:
        raise RuntimeError(str(message))


def run(args, **kwargs):
    return sp.run([str(x) for x in args], check=True, **kwargs)


def rgb(pattern, x, y):
    if pattern == 'A':
        return ((17 + 3*x + 5*y) % 256, (41 + 7*x + 2*y) % 256, (89 + x + 11*y) % 256)
    return ((93 + 5*x + 9*y) % 256, (11 + 3*x + 7*y) % 256, (203 + 13*x + y) % 256)


def bilinear(pattern, x, y):
    # Input coordinates identify pixel centers by integer index; y increases
    # downward in both the fixture and the native monitor framebuffer mapping.
    import math
    ix, iy = math.floor(x), math.floor(y)
    fx, fy = x - ix, y - iy
    samples = (rgb(pattern, ix, iy), rgb(pattern, ix + 1, iy),
               rgb(pattern, ix, iy + 1), rgb(pattern, ix + 1, iy + 1))
    return tuple((1-fy)*((1-fx)*samples[0][c] + fx*samples[1][c]) +
                 fy*((1-fx)*samples[2][c] + fx*samples[3][c]) for c in range(3))


def expected(pattern, x, y, sampled):
    if 96 <= x < 192:
        return BOTTOM
    if sampled and 144 <= x < 240 and 80 <= y < 144:
        sx, sy = 48 + x - 144, 40 + y - 80
        first = bilinear(pattern, sx + .25, sy - .25)
        second = bilinear(pattern, sx + 1.25, sy + .25)
        mixed = tuple(first[i]*.375 + second[i]*.625 for i in range(3))
        return (mixed[1], mixed[2], mixed[0])
    return rgb(pattern, x, y)


def raw_image(encoded):
    raw = base64.b64decode(encoded, validate=True)
    require(len(raw) == DEST[2]*DEST[3]*4, 'invalid bounded RGBA readback')
    return raw


def check_image(encoded, pattern, sampled):
    raw = raw_image(encoded)
    differences = []
    for dy in range(DEST[3]):
        for dx in range(DEST[2]):
            x, y = DEST[0]+dx, DEST[1]+dy
            i = 4*(dy*DEST[2]+dx)
            actual = raw[i:i+4]
            target = expected(pattern, x, y, sampled)
            if any(abs(actual[c] - target[c]) > (2 if sampled and 192 <= x < 240 and 80 <= y < 144 else 0)
                   for c in range(3)) or actual[3] != 255:
                differences.append((x, y, list(actual), target))
    require(not differences, ('bounded output does not match independent pixel oracle', pattern, sampled, differences[:12], len(differences)))
    return hashlib.sha256(raw).hexdigest()


def ppm(data):
    # Capture hold emits exactly P6 with a simple three-line header.
    head = data.split(b'\n', 3)
    require(len(head) == 4 and head[0] == b'P6' and head[2] == b'255', 'invalid first-copy PPM')
    width, height = map(int, head[1].split())
    require((width, height) == (1024, 768) and len(head[3]) == width*height*3, 'invalid capture extent')
    return head[3]


def check_capture(encoded, baseline):
    capture = ppm(base64.b64decode(encoded, validate=True))
    reference = raw_image(baseline)
    for y in range(DEST[3]):
        for x in range(DEST[2]):
            i = ((DEST[1]+y)*1024+DEST[0]+x)*3
            j = (y*DEST[2]+x)*4
            require(capture[i:i+3] == reference[j:j+3], ('first copy differs from unsampled baseline', x, y))
    for y in range(768):
        for x in range(1024):
            i = (y*1024+x)*3
            target = BOTTOM if 96 <= x < 192 else rgb('B', x, y)
            if tuple(capture[i:i+3]) != target:
                raise RuntimeError(('first copy differs from full unsampled oracle', x, y, list(capture[i:i+3]), target))
    return hashlib.sha256(capture).hexdigest()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--hyprland', type=Path, required=True, help='private patched Hyprland executable')
    parser.add_argument('--hyprctl', type=Path, required=True, help='matching hyprctl executable')
    parser.add_argument('--adapter', type=Path, required=True, help='standalone private plugin')
    parser.add_argument('--layer-client', type=Path, required=True)
    parser.add_argument('--capture-client', type=Path, required=True)
    parser.add_argument('--lib-dir', type=Path, action='append', default=[], help='additional staged runtime library directory (repeatable)')
    parser.add_argument('--modules', type=Path, default=Path('/usr/lib/modules') / os.uname().release)
    parser.add_argument('--output', type=Path, required=True, help='new evidence directory')
    parser.add_argument('--timeout', type=int, default=150, help='seconds per fresh guest')
    args = parser.parse_args()
    require(not args.output.exists() and args.timeout > 0, 'output must be new and timeout positive')
    paths = [args.hyprland, args.hyprctl, args.adapter, args.layer_client, args.capture_client]
    paths = [path.resolve(strict=True) for path in paths]
    lib_dirs = [directory.resolve(strict=True) for directory in args.lib_dir]
    require(all(path.is_file() for path in paths) and all(path.is_dir() for path in lib_dirs), 'invalid input file or library directory')
    modules = args.modules.resolve(strict=True)
    kernel = (modules / 'vmlinuz').resolve(strict=True)
    args.output.mkdir(parents=True, mode=0o700)
    stage, init = args.output / 'runtime', args.output / 'initramfs-root'
    stage.mkdir(mode=0o700); init.mkdir(mode=0o700)
    library_path = ':'.join(map(str, lib_dirs))

    def copy(source, destination=None):
        source = Path(source)
        destination = stage / str(destination or source).lstrip('/')
        destination.parent.mkdir(parents=True, exist_ok=True)
        if not destination.exists():
            shutil.copy2(source.resolve(strict=True), destination)

    def executable(source, destination=None):
        copy(source, destination)
        result = run(['ldd', source], env=os.environ | {'LD_LIBRARY_PATH': library_path}, text=True, capture_output=True)
        require('not found' not in result.stdout, ('missing ELF dependency', source, result.stdout))
        for path in re.findall(r'(?<!\S)(/[^\s]+)\s+\(0x[0-9a-fA-F]+\)', result.stdout):
            copy(path, '/usr/lib/' + Path(path).name if not path.startswith('/usr/') else None)

    for source, destination in zip(paths, ('/usr/bin/Hyprland', '/usr/bin/hyprctl', '/post-wallpaper-probe.so',
                                            '/usr/bin/post-wallpaper-layer-client', '/usr/bin/capture-hold-client')):
        executable(source, destination)
    for name in ('bash', 'python'):
        executable('/usr/bin/' + name)
    # Python's isolated guest has no access to the host filesystem; stage the
    # interpreter's standard library and extension modules with dependencies.
    stdlib = Path(sys.base_prefix) / 'lib' / ('python' + str(sys.version_info.major) + '.' + str(sys.version_info.minor))
    require(stdlib.is_dir() and Path('/usr/bin/python').resolve() == Path(sys.executable).resolve(),
            'run with the system /usr/bin/python interpreter')
    shutil.copytree(stdlib, stage / 'usr/lib' / stdlib.name, ignore=shutil.ignore_patterns('site-packages', '__pycache__', 'test', 'tests'))
    for module in (stdlib / 'lib-dynload').glob('*.so'):
        executable(module, '/usr/lib/' + stdlib.name + '/lib-dynload/' + module.name)
    for library in ('/usr/lib/libEGL_mesa.so.0', '/usr/lib/gbm/dri_gbm.so', '/usr/lib/dri/kms_swrast_dri.so',
                    '/usr/lib/dri/swrast_dri.so', '/usr/lib/dri/vkms_dri.so', *map(str, Path('/usr/lib').glob('libgallium-*.so'))):
        executable(library)
    for directory in lib_dirs:
        for library in directory.glob('*.so*'):
            if library.is_file(): copy(library, '/usr/lib/' + library.name)
    copy('/usr/lib64/ld-linux-x86-64.so.2', '/usr/lib/ld-linux-x86-64.so.2')
    copy('/usr/share/glvnd/egl_vendor.d/50_mesa.json')
    shutil.copytree('/usr/share/xkeyboard-config-2', stage / 'usr/share/X11/xkb')
    for source, target in (('guest.py', 'guest.py'), ('smoke.sh', 'smoke.sh'), ('hyprland.lua', 'hyprland.lua')):
        copy(FIXTURE / source, '/' + target)
    copy(HERE / 'post_wallpaper_lease_evidence.py', '/oracle.py')
    (stage / 'post-wallpaper-lease-v1').write_bytes(b'hyprimate-private-post-wallpaper-v1\n')
    run(['gcc', '-static', '-O2', '-Wall', '-Wextra', HERE / 'private_vkms_hypr_guest.c', '-o', init / 'init'],
        env=os.environ | {'TMPDIR': str(args.output.resolve())})
    for name, relative in {'netfs': 'kernel/fs/netfs/netfs.ko.zst', '9pnet': 'kernel/net/9p/9pnet.ko.zst',
                           '9pnet_virtio': 'kernel/net/9p/9pnet_virtio.ko.zst', '9p': 'kernel/fs/9p/9p.ko.zst',
                           'vkms': 'kernel/drivers/gpu/drm/vkms/vkms.ko.zst'}.items():
        with (init / (name + '.ko')).open('wb') as target:
            run(['zstd', '-q', '-d', '-c', modules / relative], stdout=target)
    image = args.output / 'initramfs.cpio'
    with image.open('wb') as target:
        files = run(['find', '.', '-print0'], cwd=init, stdout=sp.PIPE).stdout
        run(['cpio', '--null', '-o', '--format=newc', '--quiet'], cwd=init, input=files, stdout=target)
    command = ['qemu-system-x86_64', '-no-user-config', '-nodefaults', '-machine', 'q35,accel=kvm',
               '-cpu', 'host', '-m', '2048', '-smp', '4', '-nic', 'none', '-display', 'none', '-monitor', 'none',
               '-serial', 'stdio', '-no-reboot', '-virtfs',
               f'local,path={stage.resolve()},mount_tag=runtime,security_model=none,readonly=on',
               '-kernel', str(kernel), '-initrd', str(image.resolve()),
               '-append', 'console=ttyS0 rdinit=/init quiet panic=1']
    registration = {'scope': 'private virtual vkms llvmpipe only; not physical retirement or Bubble/Burn qualification',
                    'inputs': {str(p): hashlib.sha256(p.read_bytes()).hexdigest() for p in paths + [kernel]},
                    'fixture_sources': {p.name: hashlib.sha256(p.read_bytes()).hexdigest()
                                        for p in sorted(FIXTURE.iterdir()) if p.is_file()},
                    'oracle_sha256': hashlib.sha256(Path(__file__).read_bytes()).hexdigest(),
                    'guest_init_sha256': hashlib.sha256((HERE / 'private_vkms_hypr_guest.c').read_bytes()).hexdigest(),
                    'qemu_argv': command, 'geometry': DEST, 'legs': ['baseline', 'sample', 'protect', 'late', 'capture']}
    (args.output / 'registration.json').write_text(json.dumps(registration, indent=2) + '\n')
    results = {}
    for mode in registration['legs']:
        (stage / 'mode').write_text(mode + '\n')
        try:
            process = sp.run(command, stdin=sp.DEVNULL, stdout=sp.PIPE, stderr=sp.STDOUT, timeout=args.timeout)
            text = process.stdout.decode(errors='replace')
        except sp.TimeoutExpired as error:
            (args.output / (mode + '.log')).write_bytes(error.stdout or b'')
            raise RuntimeError(('guest timed out', mode)) from error
        (args.output / (mode + '.log')).write_text(text)
        require(process.returncode == 0 and 'HYPR_GUEST_EXIT 0' in text and
                re.search(r'Renderer: .*llvmpipe', text, re.I) and 'DRM driver information: vkms' in text,
                ('private guest environment or workload failed', mode, args.output / (mode + '.log')))
        matches = re.findall(r'^POST_WALLPAPER_RESULT (\{[^\r\n]*\})', text, re.M)
        require(len(matches) == 1, ('missing unique guest result', mode))
        results[mode] = json.loads(matches[0])
        for pattern in ('A', 'B'):
            check_image(results[mode][pattern]['rgba'], pattern, mode != 'baseline')
    check_image(results['protect']['clean']['rgba'], 'B', False)
    late_repair_hash = check_image(results['late']['clean_repair']['rgba'], 'A', False)
    capture_hash = check_capture(results['capture']['first_copy'], results['baseline']['B']['rgba'])
    require(raw_image(results['sample']['B']['rgba']) != raw_image(results['baseline']['B']['rgba']),
            'sampled output equals unsampled baseline')
    report = {'status': 'passed', 'first_copy_sha256': capture_hash,
              'baseline_B_sha256': check_image(results['baseline']['B']['rgba'], 'B', False),
              'sampled_B_sha256': check_image(results['sample']['B']['rgba'], 'B', True),
              'late_repair_sha256': late_repair_hash,
              'capture': {key: results['capture'][key] for key in ('copied', 'promoted', 'saved')},
              'late': {key: results['late'][key] for key in ('revoke', 'rejected', 'repair')},
              'protection_repair': results['protect']['repair'], 'scope': registration['scope']}
    (args.output / 'result.json').write_text(json.dumps(report, indent=2) + '\n')
    print('Private PostWallpaper evidence:', args.output / 'result.json')


if __name__ == '__main__':
    main()

#!/usr/bin/env python3
"""Boot a minimal private VM and record guest-kernel vkms page-flip timestamps.

This deliberately shares no host directories, devices, network or sockets with
its guest. Its moving dumb-buffer bar tests the kernel stage only: it is not a
Hyprland effect, benchmark-gate result, physical-display measurement, or GPU
hardware qualification. Output is retained in a new private /var/tmp directory.
Requires QEMU/KVM, a compatible installed kernel and vkms module, gcc, readelf,
libdrm development headers, cpio, and zstd; no privilege or host DRM access is needed.
"""
import argparse
import json
import os
from pathlib import Path
import re
import shutil
import subprocess as sp
import tempfile

HERE = Path(__file__).resolve().parent


def run(argv, **kwargs):
    return sp.run([str(x) for x in argv], check=True, **kwargs)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--kernel', type=Path, default=Path('/usr/lib/modules') / os.uname().release / 'vmlinuz')
    parser.add_argument('--module', type=Path, default=Path('/usr/lib/modules') / os.uname().release / 'kernel/drivers/gpu/drm/vkms/vkms.ko.zst')
    parser.add_argument('--timeout', type=int, default=90)
    args = parser.parse_args()
    if args.timeout <= 0:
        parser.error('--timeout must be positive')
    kernel, module = args.kernel.resolve(strict=True), args.module.resolve(strict=True)
    output = Path(tempfile.mkdtemp(prefix='hyprimate-vkms-vm-', dir='/var/tmp'))
    print(f'Private evidence directory: {output}', flush=True)
    root = output / 'initramfs-root'
    root.mkdir(mode=0o700)
    binary = root / 'init'
    run(['gcc', '-O2', '-Wall', '-Wextra', '-I/usr/include/libdrm', HERE / 'private_vkms_guest.c', '-ldrm', '-o', binary],
        env=os.environ | {'TMPDIR': str(output)})
    # ldd output names the dynamic loader and the exact libraries used by init;
    # copy only those files, not /usr, host configuration, home, or sockets.
    dependencies = run(['ldd', binary], text=True, capture_output=True).stdout
    if 'not found' in dependencies:
        raise RuntimeError(f'missing guest library: {dependencies}')
    paths = re.findall(r'(?<!\S)(/[^\s]+)\s+\(0x[0-9a-fA-F]+\)', dependencies)
    if not paths:
        raise RuntimeError(f'could not identify guest libraries: {dependencies}')
    interpreter = run(['readelf', '-l', binary], text=True, capture_output=True).stdout
    match = re.search(r'Requesting program interpreter: ([^]]+)', interpreter)
    if not match:
        raise RuntimeError('could not identify guest ELF interpreter')
    paths.append(match.group(1))
    for name in paths:
        source = Path(name)
        destination = root / name.lstrip('/')
        destination.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(source.resolve(strict=True), destination)
    with (root / 'vkms.ko').open('wb') as target:
        if module.suffix == '.zst':
            run(['zstd', '-q', '-d', '-c', module], stdout=target)
        else:
            with module.open('rb') as source:
                shutil.copyfileobj(source, target)
    image = output / 'initramfs.cpio'
    with image.open('wb') as target:
        files = run(['find', '.', '-print0'], cwd=root, stdout=sp.PIPE).stdout
        run(['cpio', '--null', '-o', '--format=newc', '--quiet'], cwd=root, input=files, stdout=target)
    command = ['qemu-system-x86_64', '-no-user-config', '-nodefaults', '-machine', 'q35,accel=kvm',
               '-cpu', 'host', '-m', '512', '-smp', '2', '-nic', 'none', '-display', 'none',
               '-monitor', 'none', '-serial', 'stdio', '-no-reboot', '-kernel', kernel,
               '-initrd', image, '-append', 'console=ttyS0 rdinit=/init quiet panic=1']
    log = output / 'serial.log'
    try:
        result = sp.run([str(x) for x in command], stdin=sp.DEVNULL, stdout=sp.PIPE,
                        stderr=sp.STDOUT, timeout=args.timeout)
        text = result.stdout.decode(errors='replace')
    except sp.TimeoutExpired as error:
        text = (error.stdout or b'').decode(errors='replace')
        log.write_text(text)
        raise RuntimeError(f'guest timed out; serial log: {log}') from error
    log.write_text(text)
    records = {}
    for kind, payload in re.findall(r'^VKMS_(DEVICE|FLIP|COMPLETE) (\{[^\r\n]*\})', text, re.MULTILINE):
        records.setdefault(kind.lower(), []).append(json.loads(payload))
    flips = records.get('flip', [])
    complete = records.get('complete', [])
    if result.returncode or 'VKMS_ERROR ' in text or len(flips) != 12 or len(complete) != 1 or complete[0]['flips'] != 12:
        raise RuntimeError(f'incomplete guest vkms proof (QEMU status {result.returncode}); serial log: {log}')
    (output / 'result.json').write_text(json.dumps(records, indent=2) + '\n')
    print(f'Guest vkms produced {len(flips)} timestamped page-flip events; result: {output / "result.json"}')
    print('Kernel-stage evidence only; no compositor effect or hardware qualification.')


if __name__ == '__main__':
    main()

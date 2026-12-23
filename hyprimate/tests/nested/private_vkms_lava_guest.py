#!/usr/bin/env python3
"""Run Lava's remaining cutover checks on guest vkms with Mesa GLES 3.0.

This is the same private KVM/vkms route used by the other live Mesa witnesses,
not the host nested-Wayland route whose GLES 3.0 override aborts Hyprland at
startup. Synthetic gestures pass through native handlers via the swipe probe.
"""
import os
import sys
import traceback
from pathlib import Path

sys.path.insert(0, '/mnt/project/tests/nested')
import compute_evidence as evidence
import lava_cutover_evidence as cutover

OUT = Path('/evidence')
PLUGIN = Path('/mnt/artifacts/hyprimate.so')
PACKAGES = Path('/mnt/artifacts/lava')
PROBE = Path('/mnt/artifacts/workspace-swipe-probe.so')
NODE = Path('/dev/dri/card0')


class GuestDrmSession(evidence.DrmSession):
    # The VM has private devtmpfs and no host input or compositor sockets.
    def wrap_argv(self, argv):
        return argv


evidence.DrmSession = GuestDrmSession


def main():
    if list(Path('/dev/input').glob('event*')):
        raise RuntimeError('guest unexpectedly has input devices')
    os.environ['HYPRIMATE_EVIDENCE_BACKEND'] = 'drm-vkms'
    manifest = PACKAGES / 'burn-up.json'
    results = []
    failed = []
    phases = (
        ('main', lambda s: dict(items=cutover.run_main_items(s, manifest, PROBE)), {}),
        ('larger', lambda s: dict(items=cutover.run_larger(s, manifest)), {}),
    )
    for name, fn, options in phases:
        output = OUT / name
        print(f'HYPR_LAVA_CASE {name}', flush=True)
        try:
            result = evidence.session_run(
                output, PLUGIN, NODE, 'native', fn, es30=True, **options)
            results.extend(result['items'])
            evidence.save(output / 'session.json', result)
        except Exception:
            failed.append(name)
            output.mkdir(parents=True, exist_ok=True)
            (output / 'failure.txt').write_text(traceback.format_exc())
            traceback.print_exc()
    summary = {
        'backend': 'Mesa llvmpipe GLES 3.0 on guest vkms',
        'evidence_backend': 'private KVM guest, drm-vkms',
        'plugin': str(PLUGIN),
        'manifest': str(manifest),
        'items': results,
        'failed_phases': failed,
        'limitations': [
            'Private software/vkms evidence, not physical-display or hardware performance evidence.',
            'Synthetic gesture events pass through native gesture handlers.',
        ],
    }
    evidence.save(OUT / 'observations.json', summary)
    for item in results:
        print(f"HYPR_LAVA_ITEM {item['item']} {item['status']}", flush=True)
    if failed or any(item['status'] == 'blocked' for item in results):
        raise SystemExit(1)
    print('HYPR_LAVA_CUTOVER_COMPLETE', flush=True)


if __name__ == '__main__':
    main()

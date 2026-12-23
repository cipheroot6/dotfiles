#!/usr/bin/env python3
"""Run the existing native BODY and delayed-worker receipts in an isolated VM."""
import os
from pathlib import Path
import re
import shutil
import sys
import traceback

sys.path.insert(0, '/mnt/project/tests/nested')
import compute_evidence as evidence
import first_export_continuation_evidence as continuation

OUT = Path('/evidence')
EXPORT = Path('/evidence-export')
PLUGIN = Path('/mnt/artifacts/hyprimate.so')
MANIFEST = Path('/mnt/artifacts/worker/effect.json')
RUNTIME = Path('/tmp/first-export-x')


class GuestSession(continuation.NoCaptureSession, evidence.DrmSession):
    compositor_library_path = '/mnt/private-lib'
    scene_script = Path('/opt/nested/first_export_continuation_evidence.py')
    fixture_manifest = str(MANIFEST)

    def __init__(self, *args, **kwargs):
        super().__init__(*args, **kwargs)
        self.es30 = True
        self.env.update(LD_LIBRARY_PATH='/mnt/private-lib',
                        __EGL_VENDOR_LIBRARY_FILENAMES='/usr/share/glvnd/egl_vendor.d/50_mesa.json')
        self.env.pop('GBM_BACKENDS_PATH', None)

    def wrap_argv(self, argv):
        return argv

    def boot(self):
        instance = super().boot()
        self.verify_device(hardware=False)
        text = self.instance_log.read_text(errors='replace')
        backend = rf'Starting backend for {re.escape(str(self.node))}, with driver vkms(?:\s|$)'
        if not re.search(backend, text):
            raise RuntimeError('guest compositor did not report the vkms DRM driver')
        return instance


def main():
    if list(Path('/dev/input').glob('event*')):
        raise RuntimeError('guest unexpectedly has input devices')
    node = Path(evidence.vkms_device())
    continuation.NoCaptureSession = GuestSession
    cases = (
        ('body-control', dict(control=True)),
        ('body', dict(control=False, worker_witness=True)),
        ('body-owner-loss', dict(control=False, owner_loss=True, worker_witness=True)),
        ('worker-revoke', dict(control=False, worker_witness=True, worker_revoke=True)),
    )
    for name, options in cases:
        try:
            continuation.body_control(OUT / name, PLUGIN, node, MANIFEST, **options)
        except Exception:
            (OUT / (name + '-failure.txt')).write_text(traceback.format_exc())
            raise
        finally:
            shutil.rmtree(RUNTIME, ignore_errors=True)
            case = OUT / name
            if case.exists():
                shutil.copytree(case, EXPORT / name)
            failure = OUT / (name + '-failure.txt')
            if failure.exists():
                shutil.copy2(failure, EXPORT / failure.name)
    print('HYPR_WORKER_PROOF_COMPLETE', flush=True)


if __name__ == '__main__':
    main()

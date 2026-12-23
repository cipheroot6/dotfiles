#!/usr/bin/env python3
"""Run the independent retained Close fixtures with stock guest VKMS and Mesa."""
import os
from pathlib import Path
import sys

sys.path.insert(0, '/mnt/project/tests/nested')
import compute_evidence as evidence
import retained_close_recenter_witness as retained


class GuestDrmSession(evidence.DrmSession):
    # The VM has its own devices, runtime and input namespace.
    def wrap_argv(self, argv):
        return argv


def main():
    if any(Path('/dev/input').glob('event*')):
        raise RuntimeError('guest unexpectedly has input devices')
    os.environ['HYPRIMATE_EVIDENCE_BACKEND'] = 'drm-vkms'
    evidence.DrmSession = GuestDrmSession
    node = evidence.vkms_device()
    for name, checks in (('glsl', []), ('wasm', ['--fault-first'])):
        sys.argv = ['retained_close_recenter_witness.py', f'/evidence/{name}',
                    '--plugin', '/mnt/artifacts/hyprimate.so',
                    '--package', f'/mnt/artifacts/retained-close/{name}/effect.json',
                    '--render-node', str(node), '--runtime-root', '/tmp', '--mesa-es30', *checks]
        retained.main()
    print('HYPR_RETAINED_CLOSE_COMPLETE', flush=True)


if __name__ == '__main__':
    main()

#!/usr/bin/env python3
"""Run the native Swarm acceptance gate in the isolated vkms guest."""
import json
import os
from pathlib import Path
import sys

sys.path.insert(0, '/mnt/project/tests/nested')
import compute_evidence as evidence
import swarm_acceptance_evidence as acceptance

OUT = Path('/evidence')
os.environ['HYPRIMATE_EVIDENCE_BACKEND'] = 'drm-vkms'
os.environ['LP_NUM_THREADS'] = '2'


class GuestDrmSession(evidence.DrmSession):
    def __init__(self, *args, **kwargs):
        super().__init__(*args, **kwargs)
        # Session deliberately clears host loader paths. This guest-only path
        # resolves the probe's hyprimate.so dependency to the staged plugin.
        self.env['LD_LIBRARY_PATH'] = '/mnt/artifacts'

    def wrap_argv(self, argv):
        # The guest has its own devtmpfs and no input passthrough.
        return argv


def main():
    if list(Path('/dev/input').glob('event*')):
        raise RuntimeError('guest unexpectedly has input devices')
    evidence.DrmSession = GuestDrmSession
    config = {'evidence_backend': 'drm-vkms', 'driver_backend': 'mesa',
              'require_es30': True, 'LP_NUM_THREADS': 2,
              'render_node': '/dev/dri/card0', 'loader_path': '/mnt/artifacts'}
    (OUT / 'swarm-acceptance-config.json').write_text(json.dumps(config, indent=2) + '\n')
    sys.argv = ['swarm_acceptance_evidence.py', str(OUT / 'swarm-acceptance'),
                '--plugin', '/mnt/artifacts/hyprimate.so',
                '--probe', '/mnt/artifacts/swarm-native-pass-probe.so',
                '--package', '/mnt/artifacts/swarm/effect.json',
                '--render-node', '/dev/dri/card0', '--backend', 'mesa',
                '--require-es30', '--runtime-root', '/tmp']
    status = acceptance.main()
    if status:
        raise SystemExit(status)
    print('HYPR_SWARM_ACCEPTANCE_COMPLETE', flush=True)


if __name__ == '__main__':
    main()

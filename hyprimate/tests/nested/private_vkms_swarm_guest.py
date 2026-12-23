#!/usr/bin/env python3
"""Run real Swarm evidence on private VKMS or nested Mesa headless outputs."""
import json
import os
from pathlib import Path
import sys
import traceback

sys.path.insert(0, '/mnt/project/tests/nested')
import compute_evidence as evidence
import swarm_open_evidence as opening
import swarm_close_evidence as closing
import swarm_move_evidence as moving
import swarm_resize_evidence as resizing

OUT = Path('/evidence')
PLUGIN = Path('/mnt/artifacts/hyprimate.so')
PACKAGE = Path('/mnt/artifacts/swarm/effect.json')
NODE = Path('/dev/dri/card0')
BACKEND_FILE = Path('/mnt/swarm-backend')
BACKENDS = ('drm-vkms', 'nested-wayland')

class GuestDrmSession(evidence.DrmSession):
    # The VM has its own devtmpfs and no input device passthrough. Avoid a
    # bubblewrap supervisor so peer credential checks identify Hyprland itself.
    def wrap_argv(self, argv):
        return argv


evidence.DrmSession = GuestDrmSession


def main():
    if list(Path('/dev/input').glob('event*')):
        raise RuntimeError('guest unexpectedly has input devices')
    backend = (BACKEND_FILE.read_text().strip() if BACKEND_FILE.exists() else
               os.environ.get('HYPRIMATE_EVIDENCE_BACKEND', 'drm-vkms'))
    if backend not in BACKENDS:
        raise ValueError(('unknown private Swarm backend', backend, BACKENDS))
    os.environ['HYPRIMATE_EVIDENCE_BACKEND'] = backend
    modes = {p.parent.name: p.read_text() for p in Path('/sys/class/drm').glob('card*-*/modes')}
    (OUT / 'available-modes.json').write_text(json.dumps(modes, indent=2) + '\n')
    backend_record = dict(selected=backend, renderer='Mesa GLES 3.0',
                          required_secondary_output='private Wayland output create/remove and real source crossing')
    (OUT / 'backend.json').write_text(json.dumps(backend_record, indent=2) + '\n')
    print('HYPR_SWARM_BACKEND', json.dumps(backend_record), flush=True)
    output_size = (1920, 1440)
    cases = [
        ('open-075', lambda s: opening.verify(s, PACKAGE, .75, output_size=output_size)),
        ('close-075', lambda s: closing.verify(s, PACKAGE, .75, output_size=output_size)),
        ('open-150', lambda s: opening.verify(s, PACKAGE, 1.5, output_size=output_size)),
        ('close-150', lambda s: closing.verify(s, PACKAGE, 1.5, output_size=output_size)),
        ('move-100', lambda s: moving.verify(s, PACKAGE)),
        ('move-075', lambda s: moving.verify(s, PACKAGE, .75, output_size)),
        ('move-125', lambda s: moving.verify(s, PACKAGE, 1.25, output_size)),
        ('move-150', lambda s: moving.verify(s, PACKAGE, 1.5, output_size)),
        ('resize-100', lambda s: resizing.verify(s, PACKAGE, 1.0, output_size)),
        ('resize-075', lambda s: resizing.verify(s, PACKAGE, .75, output_size)),
        ('resize-125', lambda s: resizing.verify(s, PACKAGE, 1.25, output_size)),
        ('resize-150', lambda s: resizing.verify(s, PACKAGE, 1.5, output_size)),
    ]
    selection = Path('/mnt/swarm-mode').read_text().strip()
    if selection != 'all':
        cases = [case for case in cases if case[0] == selection]
        if not cases:
            raise ValueError('unknown Swarm case: ' + selection)
    failed = []
    for name, workload in cases:
        print('HYPR_SWARM_CASE', name, flush=True)
        output = OUT / name
        try:
            result = evidence.session_run(
                output, PLUGIN, NODE, 'native', workload, es30=True,
                parent_mode=output_size if backend == 'nested-wayland' else None)
            evidence.save(output / 'session.json', result)
        except Exception:
            failed.append(name)
            output.mkdir(exist_ok=True)
            (output / 'failure.txt').write_text(traceback.format_exc())
            traceback.print_exc()
    (OUT / 'summary.json').write_text(json.dumps({'failed': failed, 'cases': [n for n, _ in cases]}, indent=2) + '\n')
    if failed:
        raise SystemExit(1)
    print('HYPR_SWARM_COMPLETE', flush=True)


if __name__ == '__main__':
    main()

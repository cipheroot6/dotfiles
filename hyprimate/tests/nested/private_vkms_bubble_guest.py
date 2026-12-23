#!/usr/bin/env python3
"""Run the Bubble lifecycle witness on the disposable guest's vkms output."""
import os
from pathlib import Path
import sys
import traceback

sys.path.insert(0, '/mnt/project/tests/nested')
import bubble_package_evidence as bubble
import compute_evidence as evidence

OUT = Path('/evidence')
PLUGIN = Path('/mnt/artifacts/hyprimate.so')
PACKAGE = Path('/mnt/artifacts/bubble') / Path('/mnt/bubble-manifest').read_text().strip()
os.environ['HYPRIMATE_EVIDENCE_BACKEND'] = 'drm-vkms'
if Path('/mnt/close-diagnostics').exists():
    os.environ['HYPRIMATE_SMOKE_SYNCHRONOUS_EVIDENCE'] = '1'


class GuestDrmSession(evidence.DrmSession):
    # The guest has private devtmpfs and no input or host compositor sockets.
    def wrap_argv(self, argv):
        return argv


evidence.DrmSession = GuestDrmSession


def main():
    if list(Path('/dev/input').glob('event*')):
        raise RuntimeError('guest unexpectedly has input devices')
    node = Path(evidence.vkms_device())
    modes = {p.parent.name: p.read_text() for p in Path('/sys/class/drm').glob('card*-*/modes')}
    evidence.save(OUT / 'available-modes.json', modes)
    output = OUT / 'bubble-lifecycle'
    try:
        result = evidence.session_run(output, PLUGIN, node, 'native',
                                      lambda session: bubble.verify(session, PACKAGE), es30=True)
        result['plugin_sha256'] = evidence.construction.digest(PLUGIN)
        result['package_artifacts'] = {
            str(p.relative_to(PACKAGE.parent)): evidence.construction.digest(p)
            for p in PACKAGE.parent.rglob('*') if p.is_file()}
        result['limitations'] = [
            'Private KVM guest with Mesa software GLES 3.0 and vkms, not hardware evidence.',
            'Captures are not phase locked and do not establish visual parity, refraction provenance, protected-pixel isolation, or resource retirement.']
        evidence.save(output / 'observations.json', result)
    except Exception:
        output.mkdir(parents=True, exist_ok=True)
        (output / 'failure.txt').write_text(traceback.format_exc())
        raise
    print('HYPRPRIMATE_EVIDENCE_COMPLETE', flush=True)


if __name__ == '__main__':
    main()

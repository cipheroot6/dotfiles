#!/usr/bin/env python3
"""Run Rotation per-style paired timing in the private vkms guest (Mesa GLES 3.0).

Invokes the existing ``workspace_package_bench`` workloads for all four
``rotation_*`` gap fills under the guest ``drm-vkms`` backend: interleaved
native/native controls and native/package pairs, fresh compositors, the same
1400 ms linear protocol as the NVIDIA run. Mesa llvmpipe software rendering
bounds this to diagnostic scope (the Cube guest-pairs precedent): it is not
hardware or physical-display timing, and insufficient retained samples fail
loudly in the bench rather than being reported as a pass.

Staged by ``private_vkms_hypr_evidence.py --rotation-pairs``: the plugin at
``/mnt/artifacts/hyprimate.so``, the rotation package directory at
``/mnt/artifacts/rotation`` and an optional ``/mnt/rotation-pairs`` count.
"""
import json
import os
import subprocess
import sys
import traceback
from pathlib import Path

sys.path.insert(0, '/mnt/project/tests/nested')
import compute_evidence as evidence

OUT = Path('/evidence')
PLUGIN = Path('/mnt/artifacts/hyprimate.so')
PACKAGE = Path('/mnt/artifacts/rotation/effect.json')
NODE = Path('/dev/dri/card0')
BEHAVIORS = ('rotation_still', 'rotation_morph', 'rotation_background', 'rotation_wallpaper')
os.environ['HYPRIMATE_EVIDENCE_BACKEND'] = 'drm-vkms'


class GuestDrmSession(evidence.DrmSession):
    # The VM has private devtmpfs and no host input devices or compositor sockets.
    def wrap_argv(self, argv):
        return argv


evidence.DrmSession = GuestDrmSession

# The guest vkms device is a primary-mode card, not a render node, so the
# host-side render-node attribution cannot apply; the bench records this
# node path in its provenance (the smoke guest bench precedent).
evidence.resolve_render_node = lambda node=None: NODE


def guest_environment(out, node=None):
    processes = subprocess.run(['ps', '-eo', 'pid,ppid,args'], text=True,
                               capture_output=True, check=True).stdout
    (out / 'processes.txt').write_text(processes)
    (out / 'gpu-environment.txt').write_text(
        'Software guest; host GPU and scheduler activity are not observable.\n')


def run_bench(behavior, pairs):
    import workspace_package_bench as bench

    session_run = evidence.session_run
    quiet_environment = evidence.quiet_environment

    def guest_session_run(*args, **kwargs):
        # drm-vkms uses the same GLES 3.0 path as other guest workloads.
        kwargs['es30'] = True
        return session_run(*args, **kwargs)

    evidence.session_run = guest_session_run
    evidence.quiet_environment = guest_environment
    previous_argv = sys.argv
    try:
        sys.argv = ['workspace_package_bench.py', '--plugin', str(PLUGIN),
                    '--render-node', str(NODE), '--packages', str(PACKAGE.parent),
                    '--output', str(OUT / behavior),
                    '--behavior', behavior, '--pairs', str(pairs)]
        bench.main()
    finally:
        sys.argv = previous_argv
        evidence.session_run = session_run
        evidence.quiet_environment = quiet_environment


def main():
    if list(Path('/dev/input').glob('event*')):
        raise RuntimeError('guest unexpectedly has input devices')
    pairs_file = Path('/mnt/rotation-pairs')
    pairs = pairs_file.read_text().strip() if pairs_file.exists() else '8'
    if not pairs.isdigit() or int(pairs) < 8:
        raise RuntimeError(f'rotation pairs must be an integer >= 8, got {pairs!r}')
    failed = []
    for behavior in BEHAVIORS:
        print(f'HYPR_ROTATION_CASE {behavior}', flush=True)
        try:
            run_bench(behavior, pairs)
        except Exception:
            failed.append(behavior)
            folder = OUT / behavior
            folder.mkdir(parents=True, exist_ok=True)
            (folder / 'failure.txt').write_text(traceback.format_exc())
            traceback.print_exc()
    evidence.save(OUT / 'summary.json', {
        'backend': 'Mesa llvmpipe GLES 3.0 on guest vkms',
        'evidence_backend': 'private KVM guest, drm-vkms',
        'behaviors': list(BEHAVIORS),
        'pairs_per_behavior': int(pairs),
        'failed': failed,
        'limitations': [
            'Private software/vkms diagnostic scope only (Cube guest-pairs precedent): '
            'not hardware GPU timing or physical-display presentation evidence.',
            'Draw intervals are llvmpipe draw cadence; timestamped presentation '
            'intervals, if retained, are guest-kernel output-wide flips, not '
            'per-image hardware scanout.',
            'Host scheduler activity is uncontrolled even when the host timing '
            'lock is held; verdicts remain inconclusive unless the bench '
            'control gates pass.']})
    if failed:
        raise SystemExit(1)
    print('HYPR_ROTATION_COMPLETE', flush=True)


if __name__ == '__main__':
    main()

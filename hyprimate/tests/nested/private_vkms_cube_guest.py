#!/usr/bin/env python3
"""Run Cube queued/HDR/gesture coverage in the private vkms guest (Mesa GLES 3.0).

Reuses the host `cube_coverage_evidence` verify functions under the guest
drm-vkms backend. Private software-rendered diagnostics, not hardware or
physical-display qualification; the synthetic gesture events go through the
native gesture handlers via the workspace swipe probe.
"""
import json
import os
import sys
import traceback
from pathlib import Path

sys.path.insert(0, '/mnt/project/tests/nested')
import compute_evidence as evidence
import cube_coverage_evidence as coverage
import workspace_swipe_evidence as swipe

OUT = Path('/evidence')
PLUGIN = Path('/mnt/artifacts/hyprimate.so')
PACKAGE = Path('/mnt/artifacts/cube/effect.json')
PROBE = Path('/mnt/artifacts/workspace-swipe-probe.so')
NODE = Path('/dev/dri/card0')
os.environ['HYPRIMATE_EVIDENCE_BACKEND'] = 'drm-vkms'


class GuestDrmSession(evidence.DrmSession):
    # The VM has private devtmpfs and no host input devices or compositor sockets.
    def wrap_argv(self, argv):
        return argv


evidence.DrmSession = GuestDrmSession


def swipe_gesture_cases(results, failed):
    # Same boot/run_cases the host swipe harness uses, on the guest drm backend
    # (the pattern smoke_workspace_evidence uses for its guest witnesses).
    from types import SimpleNamespace
    import tempfile
    swipe.preflight(SimpleNamespace(plugin=PLUGIN, probe=PROBE,
                                 out=OUT / 'gesture-preflight'), drm=True)
    for mode in swipe.CUBE_CONFIGURATIONS:
        name = f'gesture-{mode}'
        print('HYPR_CUBE_CASE', name, flush=True)
        folder = OUT / name
        folder.mkdir(parents=True, exist_ok=True)
        result = dict(configuration=mode, cases=[], passed=False)
        try:
            with tempfile.TemporaryDirectory(prefix='ws-') as temporary:
                session = GuestDrmSession(Path(temporary), folder, PLUGIN, NODE,
                                          'native', es30=True)
                session.parent_mode = None
                try:
                    swipe.boot(session, mode, PROBE, False, drm=True)
                    swipe.run_cases(session, mode, result)
                    result['passed'] = True
                finally:
                    session.cleanup()
        except Exception:
            failed.append(name)
            (folder / 'failure.txt').write_text(traceback.format_exc())
            traceback.print_exc()
        swipe.save(folder / 'results.json', result)
        results[name] = result


def main():
    failed = []
    results = {}
    for check in coverage.CHECKS:
        for variant in ('solid', 'inside_out'):
            for mode in ('native', 'package'):
                name = f'{check}-{variant}-{mode}'
                output = OUT / name
                print('HYPR_CUBE_CASE', name, flush=True)
                try:
                    observations = evidence.session_run(
                        output, PLUGIN, NODE, 'native',
                        lambda s, m=mode, v=variant, c=check:
                        coverage.run(s, PACKAGE, m, v, c, PROBE),
                        es30=True)
                    evidence.save(output / 'observations.json', observations)
                    results[name] = observations
                except Exception:
                    failed.append(name)
                    output.mkdir(parents=True, exist_ok=True)
                    (output / 'failure.txt').write_text(traceback.format_exc())
                    traceback.print_exc()
    swipe_gesture_cases(results, failed)
    evidence.save(OUT / 'summary.json', {
        'cases': sorted(results), 'failed': failed,
        'limitations': [
            'Private KVM guest, Mesa llvmpipe GLES 3.0 and vkms; not hardware evidence.',
            'Request-timed captures, not phase-locked native/package parity.',
            'Gestures run workspace_swipe_evidence cube configurations via swipe.boot '
            'on the guest drm backend (synthetic probe events through the native handlers).',
            'HDR records the guest monitor preset; vkms has no HDR EDID, so physical '
            'HDR10 scanout is not exercised unless hdr_active is true in a case.']})
    if failed:
        raise SystemExit(1)
    print('HYPR_CUBE_COVERAGE_COMPLETE', flush=True)


if __name__ == '__main__':
    main()

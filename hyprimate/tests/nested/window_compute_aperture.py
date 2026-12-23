#!/usr/bin/env python3
"""Verify a staged Aperture package in a private nested Hyprland session."""
import argparse
import json
from pathlib import Path
import time

from PIL import ImageStat

import compute_evidence as evidence
from cube_package_evidence import configure, difference


def contrast(frame, background, x, y):
    patch = (x - 12, y - 12, x + 13, y + 13)
    actual = ImageStat.Stat(frame.convert('RGB').crop(patch)).mean
    baseline = ImageStat.Stat(background.convert('RGB').crop(patch)).mean
    return sum(abs(a - b) for a, b in zip(actual, baseline))


def observe(session, manifest):
    time.sleep(1.4)
    session.hc('dismissnotify', '-1')
    background = session.snap('background')
    configure(session, 'workspace={enabled=false},window={enabled=true,style="smoke",'
              'movement={enabled=false},open={enabled=true,effect=' + json.dumps(str(manifest)) +
              ',effect_duration=1500},close={enabled=false}}')
    session.hc('hyprimate:profile', 'start')
    requested_at = time.monotonic()
    client = session.open('aperture-package')
    if client['at'] != [96, 96] or client['size'] != [440, 300]:
        raise RuntimeError(('unexpected witness geometry', client['at'], client['size']))
    time.sleep(max(0, requested_at + .54 - time.monotonic()))
    early = session.snap('open-interior')
    profile = json.loads(session.hc('hyprimate:profile', 'stop'))
    time.sleep(max(0, requested_at + 1.85 - time.monotonic()))
    settled = session.snap('open-complete')
    left = [contrast(frame, background, 128, 237) for frame in (early, settled)]
    right = [contrast(frame, background, 464, 237) for frame in (early, settled)]
    # A source-colored left patch and an untouched right patch in the same frame
    # distinguish the authored field from an ordinary fade or a missing source.
    if not (left[1] > 100 and abs(left[0] - left[1]) < 18 and right[1] > 100 and right[0] < 4):
        raise RuntimeError(('expected the field to reveal only the left witness early', left, right))
    styles = [row for row in profile['styles'] if row['domain'] == 'window' and row['drawn_frames']]
    if len(styles) != 1 or styles[0]['style'] != 'shader' or styles[0]['drawn_frames'] < 6:
        raise RuntimeError(('expected ordinary package draws without native fallback', styles))
    session.close('aperture-package')
    time.sleep(.60)
    remainder = difference(session.snap('after-retirement'), background)
    if remainder >= .25:
        raise RuntimeError(('effect remains after retirement', remainder))
    return dict(early_and_settled_contrast=dict(left=left, right=right), drawn_frames=styles[0]['drawn_frames'],
                after_retirement_rgb_mean=remainder)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--plugin', required=True, type=Path)
    parser.add_argument('--manifest', required=True, type=Path)
    parser.add_argument('--render-node', type=Path,
                        help='override the active compositor GPU DRM render node')
    parser.add_argument('--out', required=True, type=Path)
    parser.add_argument('--backend', choices=('auto', 'native', 'slibs'), default='auto')
    parser.add_argument('--require-es30', action='store_true')
    args = parser.parse_args()
    if args.require_es30 and args.backend == 'native':
        parser.error('native compute cannot run on GLES 3.0')
    manifest = args.manifest.resolve(strict=True)
    result = evidence.session_run(args.out.resolve(), args.plugin.resolve(strict=True),
                                  args.render_node, args.backend,
                                  lambda session: observe(session, manifest), compute=True, es30=args.require_es30)
    receipts = result['receipts']
    instances = receipts['instance_retire']
    if len(instances) != 1 or any(int(instances[0][key]) for key in ('upload_bytes', 'copy_bytes', 'readback_bytes')):
        raise RuntimeError(('unexpected field transfer or retirement receipts', instances))
    dispatches = receipts['observed_dispatches']
    prepared = {row['backend'] for row in receipts['prepare']}
    expected = 'slibs' if args.require_es30 else args.backend
    if (len(prepared) != 1 or not prepared <= {'native', 'slibs'} or
            (expected != 'auto' and prepared != {expected}) or
            any((count > 0) != (backend in prepared) for backend, count in dispatches.items())):
        raise RuntimeError(('unexpected compute route', prepared, dispatches))
    if args.require_es30:
        log = (args.out / 'private-hyprland.log').read_text(errors='replace')
        if 'Using: OpenGL ES 3.0 ' not in log:
            raise RuntimeError('private Hyprland did not report an actual GLES 3.0 context')
    evidence.save(args.out / 'observations.json', result)
    print(f"Aperture: {dispatches}, {result['drawn_frames']} authored draws, no field transfers")


if __name__ == '__main__':
    main()

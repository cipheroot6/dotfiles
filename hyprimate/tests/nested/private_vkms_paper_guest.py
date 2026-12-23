#!/usr/bin/env python3
"""Run Paper Move/Resize-to-Close lifecycle evidence on private VKMS with Mesa GLES 3.0.

The guest has no screen recorder, so Close is sampled with periodic physical
snapshots instead of a lossless video. Intermediate flat frames between samples
cannot be excluded; this is weaker than paper_close_package_evidence.py.
"""
import json
import os
from pathlib import Path
import subprocess
import sys
import time
import traceback

sys.path.insert(0, '/mnt/project/tests/nested')
from PIL import Image, ImageChops

import compute_evidence as evidence
import paper_close_package_evidence as paper
from paper_worker_evidence import print_fiducial, printed_pixels
from swarm_close_evidence import count_frames, profile, require
from swarm_open_evidence import ORIGIN, SIZE, stable_wallpaper

OUT = Path('/evidence')
PLUGIN = Path('/mnt/artifacts/hyprimate.so')
PACKAGES = Path('/mnt/artifacts/paper')
NODE = Path('/dev/dri/card0')
OUTPUT = (1920, 1440)
SAMPLE_INTERVAL = .25
SAMPLE_WINDOW = 4.0


class GuestDrmSession(evidence.DrmSession):
    # The VM has its own devtmpfs and no input device passthrough. Avoid a
    # bubblewrap supervisor so peer credential checks identify Hyprland itself.
    def wrap_argv(self, argv):
        return argv


evidence.DrmSession = GuestDrmSession


def set_scale(session, scale):
    width, height = OUTPUT
    session.hc('eval', 'hl.monitor({output=' + json.dumps(session.output) +
               f',mode="{width}x{height}@60",position="0x0",scale={scale}}})')
    monitor = evidence.until(
        lambda: (m := session.monitor()) and m['width'] == width and m['height'] == height and
        abs(m['scale'] - scale) < .001 and m, session.hypr)

    def physical_snap(name):
        path = session.out / (name + '.png')
        subprocess.run(['grim', '-l', '1', '-s', str(scale), '-o', session.output, path],
                       env=session.env, check=True, timeout=30)
        with Image.open(path) as image:
            return image.convert('RGB')
    session.snap = physical_snap
    return monitor


def run_case(session, case, fade, close, move, resize):
    label = f'{case}-fade-{int(fade)}'
    box = paper.device_box
    session.hc('eval', 'hl.animation({leaf="windowsMove",enabled=false}); '
               f'hl.animation({{leaf="fade",enabled={str(fade).lower()},speed=20,bezier="liquidLinear"}}); '
               'hl.config({decoration={blur={enabled=false}}})')
    paper.select(session, '')
    background = stable_wallpaper(session)
    client = session.open(paper.IDENT, image=True)
    require(tuple(client['at']) == ORIGIN and tuple(client['size']) == SIZE,
            (label, 'unexpected initial geometry', client))
    time.sleep(.7)
    final_at = paper.MOVE_END if case == 'move' else ORIGIN
    final_size = paper.RESIZED if case == 'resize' else SIZE
    if case == 'move':
        session.move(client, *paper.MOVE_END)
    else:
        paper.resize_client(session, client, paper.RESIZED)
    time.sleep(.7)
    flat = session.snap(label + '-flat')
    print_fiducial(flat, box((*final_at, *final_size)))
    if case == 'move':
        session.move(client, *ORIGIN)
    else:
        paper.resize_client(session, client, SIZE)
    time.sleep(.65)
    paper.select(session, close, movement=True, move=move if case == 'move' else '',
                 resize=resize if case == 'resize' else '')
    session.hc('hyprimate:profile', 'start')
    markers = len(paper.receipt_serials(session, 'marker', case))
    if case == 'move':
        for step in range(1, 15):
            session.move(client, *(round(a + (b - a) * step / 14)
                                   for a, b in zip(ORIGIN, paper.MOVE_END)))
            time.sleep(.035)
    else:
        for step in range(1, 9):
            paper.resize_client(session, client, tuple(
                round(a + (b - a) * step / 8) for a, b in zip(SIZE, paper.RESIZED)))
            time.sleep(.04)
    evidence.until(lambda: len(paper.receipt_serials(session, 'marker', case)) > markers, session.hypr)
    before = session.snap(label + '-before')
    crop = box((final_at[0] - 32, final_at[1] - 32,
                final_at[0] + final_size[0] + 32, final_at[1] + final_size[1] + 32))
    require(paper.diff(before.crop(crop), flat.crop(crop)) > .5,
            (label, 'preceding event had no visible non-flat pose'))
    handoffs = len(paper.receipt_serials(session, 'handoff', case))
    rasters = len(paper.receipt_serials(session, 'raster', 'close'))
    started = time.monotonic()
    session.close(paper.IDENT)
    paper.require_manifest_loaded(session, close)
    samples = []
    while time.monotonic() - started < SAMPLE_WINDOW:
        shot = session.snap(f'{label}-close-{len(samples):02d}')
        samples.append(dict(
            t=round(time.monotonic() - started, 3),
            background=paper.diff(shot.crop(crop), background.crop(crop)),
            flat=paper.diff(shot.crop(crop), flat.crop(crop)),
            printed=printed_pixels(shot, box((*final_at, *final_size)))))
        time.sleep(SAMPLE_INTERVAL)
    time.sleep(max(0, started + max(3.5, paper.DURATION / 1000 + 1) - time.monotonic()))
    paper.same(session, label + '-wallpaper', background, True)
    report = profile(session, 'stop')
    evidence.save(session.out / (label + '-profile.json'), report)
    motion_handoffs = paper.receipt_serials(session, 'handoff', case)[handoffs:]
    motion_markers = paper.receipt_serials(session, 'marker', case)
    close_rasters = paper.receipt_serials(session, 'raster', 'close')[rasters:]
    require(motion_handoffs and motion_handoffs[0] in motion_markers,
            (label, 'Close did not select a scene-accepted motion serial', motion_handoffs))
    require(close_rasters, (label, 'no Close worker raster after the motion handoff'))
    folded = [s for s in samples if s['background'] > .5 and s['flat'] > .5]
    first = next((i for i, s in enumerate(samples) if s['background'] > .5 and s['flat'] > .5), None)
    require(first is not None, (label, 'no folded Close sample', samples))
    flat_after = [s for s in samples[first:] if s['background'] > .5 and s['flat'] < .1]
    require(not flat_after, (label, 'flat sample after Close began', flat_after))
    require(any(s['printed'] > 1000 for s in samples), (label, 'printed source missing during Close'))
    draws = count_frames(report, 'close', 'shader')
    if report.get('enabled'):
        require(draws > 2 and not count_frames(report, 'close', 'paper'), (label, 'Close not owned', report))
    return dict(case=case, fade=fade, close_draws=draws, samples=samples, folded_samples=len(folded),
                close_selected_motion_serial=motion_handoffs[0], first_close_worker_serial=close_rasters[0],
                close_rasters=len(close_rasters))


def verify(session, scale, fade):
    monitor = set_scale(session, scale)
    time.sleep(.35)
    paper.SCALE = scale
    require(abs(monitor['scale'] - scale) < .001 and monitor['transform'] == 0, monitor)
    close, move, resize = (str(PACKAGES / name / 'effect.json') for name in ('close', 'move', 'resize'))
    observations = [run_case(session, case, fade, close, move, resize) for case in ('move', 'resize')]
    log = (session.out / 'hyprland.log').read_text(errors='replace')
    require('using native fallback' not in log, 'unexpected native fallback')
    return dict(observations=observations, scale=scale, fade=fade, monitor=monitor)


def main():
    if list(Path('/dev/input').glob('event*')):
        raise RuntimeError('guest unexpectedly has input devices')
    os.environ['HYPRIMATE_EVIDENCE_BACKEND'] = 'drm-vkms'
    os.environ['HYPRIMATE_WINDOW_WORKER_RECEIPT_TRACE'] = '1'
    os.environ.pop('HYPRIMATE_WINDOW_WORKER_RECEIPT_DUAL', None)
    selection = Path('/mnt/paper-mode').read_text().strip()
    units = [(s, f) for s in (1.0, .75, 1.25, 1.5) for f in (0, 1)]
    if selection != 'all':
        scale, fade = selection.split(':')
        units = [(float(scale), int(fade))]
    (OUT / 'backend.json').write_text(json.dumps(
        dict(selected='drm-vkms', renderer='Mesa GLES 3.0', output=OUTPUT), indent=2) + '\n')
    failed = []
    for scale, fade in units:
        name = f'scale-{scale:g}-fade-{fade}'
        print('HYPR_PAPER_CASE', name, flush=True)
        output = OUT / name
        try:
            result = evidence.session_run(
                output, PLUGIN, NODE, 'native', lambda s: verify(s, scale, bool(fade)), es30=True)
            evidence.save(output / 'session.json', result)
        except Exception:
            failed.append(name)
            output.mkdir(parents=True, exist_ok=True)
            (output / 'failure.txt').write_text(traceback.format_exc())
            traceback.print_exc()
    (OUT / 'summary.json').write_text(json.dumps(
        {'failed': failed, 'cases': [f'scale-{s:g}-fade-{f}' for s, f in units]}, indent=2) + '\n')
    if failed:
        raise SystemExit(1)
    print('HYPR_PAPER_COMPLETE', flush=True)


if __name__ == '__main__':
    main()

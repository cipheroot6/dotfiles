#!/usr/bin/env python3
"""Record Paper package Close and interrupted handoffs on a private compositor.

The video is lossless, and every decoded frame from the armed recorder through
retirement is checked against the flat control for interrupted cases. Fresh
Close scans the unmap-to-first-pose interval for wallpaper-only frames.
Pixel comparisons are visual/lifecycle evidence, not phase-matched native parity.
"""
import argparse
import json
import os
from pathlib import Path
import shutil
import re
import signal
import subprocess
import time

from PIL import Image, ImageChops, ImageStat

import compute_evidence as evidence
import construction_evidence as construction
from cube_package_evidence import configure
from paper_worker_evidence import print_fiducial, printed_pixels
from swarm_close_evidence import count_frames, profile, require
from swarm_open_evidence import ORIGIN, SIZE, stable_wallpaper

IDENT = 'paper-close-package'
DURATION = 5000
OPEN_INTERRUPT_DELAY = 1.0
CLOSE_PROBE_DELAY = .1
FRESH_CLOSE_PROBE_DELAY = 1.0
RESIZED = (520, 356)
MOVE_END = (360, 290)
# Output scale of the private compositor. Window geometry stays logical; snapshots
# and the recorded video are physical, so image boxes are scaled by this factor.
SCALE = 1.0


# Hyprland only accepts a fractional scale whose logical extent is integral, so each
# scale selects an output mode that divides evenly by it.
OUTPUT_MODES = {0.75: (1200, 960), 1.25: (1280, 960), 1.5: (1440, 960)}


def set_output_scale(session, scale):
    width, height = OUTPUT_MODES[scale]
    session.hc('eval', 'hl.monitor({output=' + json.dumps(session.output) +
               f',mode="{width}x{height}@60",position="0x0",scale={scale}}})')
    return evidence.until(
        lambda: (m := session.monitor()) and m['width'] == width and m['height'] == height and
        abs(m['scale'] - scale) < .001 and m, session.hypr)


def device_box(box):
    return tuple(round(value * SCALE) for value in box)


def diff(a, b):
    return sum(ImageStat.Stat(ImageChops.difference(a, b)).mean) / 3


def receipt_serials(session, record, event):
    log = session.out / 'hyprland.log'
    if not log.is_file():
        return []
    return [int(value) for value in re.findall(
        rf'\[hyprimate\] window worker {record} [^\n]*event={event}[^\n]*serial=(\d+)',
        log.read_text(errors='replace'))]


def receipt_mono_ns(session, record, event):
    log = session.out / 'hyprland.log'
    if not log.is_file():
        return []
    return [int(value) for value in re.findall(
        rf'\[hyprimate\] window worker {record} [^\n]*event={event}[^\n]*mono_ns=(\d+)',
        log.read_text(errors='replace'))]


def video_frame_timestamps(video):
    output = subprocess.run(
        ['ffprobe', '-v', 'error', '-select_streams', 'v:0',
         '-show_entries', 'frame=best_effort_timestamp_time', '-of', 'csv=p=0', str(video)],
        capture_output=True, text=True, check=True, timeout=60).stdout
    return [float(value) for line in output.splitlines()
            if (value := line.split(',', 1)[0].strip()) and value != 'N/A']


def require_manifest_file(path):
    manifest = Path(path)
    package = manifest.parent
    require(manifest.is_file() and not manifest.is_symlink(),
            ('effect manifest is not a regular file', str(manifest)))
    require(package.is_dir() and not package.is_symlink(),
            ('effect package directory must be a real directory', str(package)))
    wasm = package / 'simulation.wasm'
    require(wasm.is_file() and not wasm.is_symlink(),
            ('effect package WASM is not a regular file', str(wasm)))
    return manifest.resolve(strict=True)


def require_manifest_loaded(session, manifest):
    traces = (session.out / 'hyprland.log', session.out / 'private-hyprland.log')
    available = [trace for trace in traces if trace.is_file()]
    require(available, ('compositor log unavailable for manifest preflight', str(manifest)))
    errors = [
        line for trace in available for line in trace.read_text(errors='replace').splitlines()
        if '[hyprimate] external effect ' in line and str(manifest) in line
    ]
    require(not errors, ('effect manifest failed to load', str(manifest), errors))


def select(session, close, opening=False, movement=False, move='', resize=''):
    if close:
        close = str(require_manifest_file(close))
    parameters = json.dumps(json.dumps({'duration_ms': DURATION}))
    configure(session, 'workspace={enabled=false},window={enabled=true,style="paper",'
              f'open={{enabled={str(opening).lower()},effect={json.dumps(str(close) if opening else "")},'
              f'effect_duration={DURATION},effect_parameters={parameters}}},'
              f'close={{enabled={str(bool(close)).lower()},effect={json.dumps(str(close) if close else "")},'
              f'effect_duration={DURATION},effect_parameters={parameters}}},'
              f'movement={{enabled={str(movement).lower()}}},'
              f'move={{effect={json.dumps(str(move))},effect_duration=12000}},'
              f'resize={{effect={json.dumps(str(resize))},effect_duration=12000}}}}')
    if movement:
        enabled = json.loads(session.hc('-j', 'getoption', 'plugin:hyprimate:window:movement:enabled'))
        require(enabled.get('bool') is True, ('movement not enabled', enabled))
    if close:
        require_manifest_loaded(session, close)
    for event, manifest in (('move', move), ('resize', resize)):
        if manifest:
            require_manifest_loaded(session, str(require_manifest_file(manifest)))
            prefix = f'plugin:hyprimate:window:{event}:'
            configured = session.hc('getoption', prefix + 'effect')
            require(str(manifest) in configured, (event, 'effect not applied', configured))
            duration = json.loads(session.hc('-j', 'getoption', prefix + 'effect_duration'))
            require(duration.get('float', duration.get('int')) == 12000,
                    (event, 'effect_duration not applied', duration))
    if close:
        events = ('open', 'close') if opening else ('close',)
        for event in events:
            prefix = f'plugin:hyprimate:window:{event}:'
            duration = json.loads(session.hc('-j', 'getoption', prefix + 'effect_duration'))
            require(duration.get('float', duration.get('int')) == DURATION,
                    (event, 'effect_duration not applied', duration))
            configured = session.hc('getoption', prefix + 'effect_parameters')
            require(f'str: {json.loads(parameters)}' in configured.splitlines(),
                    (event, 'duration_ms not applied', configured))


def resize_client(session, client, size):
    selector = json.dumps('address:' + client['address'])
    session.hc('eval', f'assert(hl.dispatch(hl.dsp.window.resize({{x={size[0]},y={size[1]},'
               f'relative=false,window={selector}}})).ok);'
               f'assert(hl.dispatch(hl.dsp.window.move({{x={ORIGIN[0]},y={ORIGIN[1]},'
               f'relative=false,window={selector}}})).ok)')
    evidence.until(lambda: (current := session.lookup(IDENT)) and
                   tuple(current['size']) == size and tuple(current['at']) == ORIGIN, session.hypr)


def same(session, name, reference, worker_receipts=False):
    def match():
        shot = session.snap(name)
        delta = ImageChops.difference(shot, reference)
        if worker_receipts:
            delta.paste((0, 0, 0), device_box((4, 4, 44, 28)))
        return shot if not delta.getbbox() else None
    return evidence.until(match, session.hypr)


def run_case(session, close, move, resize, case, fade, recorder, worker_receipts=False,
             record_after_drawn=False, allow_disabled_profile=False):
    label = f'{case}-fade-{int(fade)}'
    session.hc('eval', 'hl.animation({leaf="windowsMove",enabled=false}); '
               f'hl.animation({{leaf="fade",enabled={str(fade).lower()},speed=20,bezier="liquidLinear"}}); '
               'hl.config({decoration={blur={enabled=false}}})')
    select(session, '')
    background = stable_wallpaper(session)
    client = session.open(IDENT, image=True)
    require(tuple(client['at']) == ORIGIN and tuple(client['size']) == SIZE,
            (label, 'unexpected initial geometry', client))
    time.sleep(.7)
    final_at = MOVE_END if case == 'move' else ORIGIN
    final_size = RESIZED if case == 'resize' else SIZE
    recording = None
    fresh_pre_close = None
    fresh_unmap_mono_ns = None
    fresh_close_marker_count = 0
    if case == 'move':
        session.move(client, *MOVE_END)
    elif case == 'resize':
        resize_client(session, client, RESIZED)
    time.sleep(.7)
    flat = session.snap(label + '-flat')
    print_fiducial(flat, device_box((*final_at, *final_size)))
    if case == 'open':
        session.close(IDENT)
        same(session, label + '-flat-erased', background, worker_receipts)
        select(session, close, opening=True)
        def start_open_recorder():
            video = session.out / (label + '.mkv')
            process = session.start(session.out / (label + '-recorder.log'),
                                    [recorder, '-y', '-D', '-o', session.output, '-c', 'libx264rgb',
                                     '-p', 'crf=0', '-p', 'preset=ultrafast', '-p', 'threads=2',
                                     '-f', str(video)], extra={'WAYLAND_DEBUG': 'client'})
            evidence.until(lambda: construction.READY.search(
                (session.out / (label + '-recorder.log')).read_text(errors='replace')), process)
            return process
        if not record_after_drawn:
            recording = start_open_recorder()
        session.hc('hyprimate:profile', 'start')
        open_marker_count = len(receipt_serials(session, 'marker', 'open')) if worker_receipts else 0
        client = session.open(IDENT, image=True)
        if worker_receipts and not record_after_drawn:
            def open_worker_started():
                require_manifest_loaded(session, close)
                return len(receipt_serials(session, 'marker', 'open')) > open_marker_count
            evidence.until(open_worker_started, session.hypr)
        if record_after_drawn:
            def open_drawn():
                require_manifest_loaded(session, close)
                return any('paper-close-evidence drawn' in line and 'confirmed=1' in line
                           for line in (session.out / 'hyprland.log').read_text(
                               errors='replace').splitlines())
            evidence.until(open_drawn, session.hypr)
            recording = start_open_recorder()
        crop = device_box((ORIGIN[0]-32, ORIGIN[1]-32, ORIGIN[0]+SIZE[0]+32, ORIGIN[1]+SIZE[1]+32))
        def visible_open():
            require_manifest_loaded(session, close)
            shot = session.snap(label + '-open-probe')
            report = profile(session, 'report')
            profile_frames = sum(count_frames(report, op, 'shader') for op in ('open', 'shared'))
            profile_ok = (allow_disabled_profile and report.get('enabled') is False) or profile_frames > 2
            return shot if (profile_ok and diff(shot.crop(crop), flat.crop(crop)) > .5 and
                            diff(shot.crop(crop), background.crop(crop)) > .5) else None
        before = evidence.until(visible_open, session.hypr)
        # Allow a full second of visible Open before testing its Close reversal.
        time.sleep(OPEN_INTERRUPT_DELAY)
        before = evidence.until(visible_open, session.hypr)
    else:
        if case == 'move':
            session.move(client, *ORIGIN)
        elif case == 'resize':
            resize_client(session, client, SIZE)
        time.sleep(.65)
        select(session, close, movement=case in ('move', 'resize'),
               move=move if case == 'move' else '', resize=resize if case == 'resize' else '')
        session.hc('hyprimate:profile', 'start')
        motion_marker_count = (len(receipt_serials(session, 'marker', case))
                               if worker_receipts and case in ('move', 'resize') else 0)
        if case == 'move':
            for step in range(1, 15):
                session.move(client, *(round(a+(b-a)*step/14) for a, b in zip(ORIGIN, MOVE_END)))
                time.sleep(.035)
        elif case == 'resize':
            for step in range(1, 9):
                resize_client(session, client, tuple(round(a+(b-a)*step/8) for a, b in zip(SIZE, RESIZED)))
                time.sleep(.04)
        if worker_receipts and case in ('move', 'resize'):
            evidence.until(lambda: len(receipt_serials(session, 'marker', case)) > motion_marker_count,
                           session.hypr)
        before = session.snap(label + '-before')
    crop = device_box((final_at[0]-32, final_at[1]-32, final_at[0]+final_size[0]+32, final_at[1]+final_size[1]+32))
    if case != 'fresh':
        require(diff(before.crop(crop), flat.crop(crop)) > .5,
                (label, 'preceding event had no visible non-flat pose'))
    video = session.out / (label + '.mkv')
    with (session.out / (label + '-recorder.log')).open('ab') as log:
        process = recording or subprocess.Popen(
            [recorder, '-y', '-D', '-o', session.output, '-c', 'libx264rgb',
             '-p', 'crf=0', '-p', 'preset=ultrafast', '-p', 'threads=2',
             '-f', str(video)], env=session.env, stdout=log, stderr=subprocess.STDOUT,
            start_new_session=True)
        try:
            if case == 'move':
                for step in range(12):
                    offset = round(12 * (11 - step) / 11)
                    session.move(client, MOVE_END[0] - offset, MOVE_END[1])
                    time.sleep(.05)
            elif case == 'resize':
                for step in range(12):
                    extra = round(12 * (11 - step) / 11)
                    resize_client(session, client, (RESIZED[0] - extra, RESIZED[1]))
                    time.sleep(.05)
            elif case != 'open':
                time.sleep(.6)
            require(process.poll() is None, (label, 'recorder failed to start'))
            if case == 'fresh':
                fresh_pre_close = session.snap(label + '-pre-close')
                fresh_close_marker_count = len(receipt_serials(session, 'marker', 'close'))
            accepted_open_serial = (receipt_serials(session, 'marker', 'open')[-1]
                                    if case == 'open' and worker_receipts else None)
            preceding_event = case if case in ('open', 'move', 'resize') and worker_receipts else None
            handoff_count = len(receipt_serials(session, 'handoff', preceding_event)) if preceding_event else 0
            close_raster_count = len(receipt_serials(session, 'raster', 'close')) if preceding_event else 0
            started = time.monotonic()
            session.close(IDENT)
            if case == 'fresh':
                fresh_unmap_mono_ns = time.monotonic_ns()
            require_manifest_loaded(session, close)
            # A fresh Close can start flat; sample later than its initial pose.
            time.sleep(FRESH_CLOSE_PROBE_DELAY if case == 'fresh' else CLOSE_PROBE_DELAY)
            if case in ('move', 'resize'):
                def visible_close():
                    shot = session.snap(label + '-close')
                    return shot if (diff(shot.crop(crop), background.crop(crop)) > .5 and
                                    diff(shot.crop(crop), flat.crop(crop)) > .5) else None
                during = evidence.until(visible_close, session.hypr)
            else:
                during = session.snap(label + '-close')
            printed_source_seen = printed_pixels(during, device_box((*final_at, *final_size))) > 1000
            if case != 'fresh':
                require(printed_source_seen, (label, 'printed source missing during Close'))
            time.sleep(max(0, started + max(3.5, DURATION / 1000 + 1) - time.monotonic()))
        finally:
            if process.poll() is None:
                os.killpg(process.pid, signal.SIGINT)
            process.wait(timeout=20)
    require(process.returncode == 0, (label, 'recorder failed', process.returncode))
    same(session, label + '-wallpaper', background, worker_receipts)
    report = profile(session, 'stop')
    evidence.save(session.out / (label + '-profile.json'), report)
    if case == 'open' and worker_receipts:
        open_handoffs = receipt_serials(session, 'handoff', 'open')[handoff_count:]
        close_rasters = receipt_serials(session, 'raster', 'close')[close_raster_count:]
        accepted_open_serials = receipt_serials(session, 'marker', 'open')
        require(accepted_open_serial is not None and open_handoffs and
                open_handoffs[0] in accepted_open_serials,
                (label, 'Close did not select a scene-accepted Open serial',
                 accepted_open_serial, open_handoffs, accepted_open_serials))
        require(close_rasters, (label, 'no Close worker raster after the Open continuation handoff'))
    if case in ('move', 'resize') and worker_receipts:
        motion_handoffs = receipt_serials(session, 'handoff', case)[handoff_count:]
        motion_markers = receipt_serials(session, 'marker', case)
        close_rasters = receipt_serials(session, 'raster', 'close')[close_raster_count:]
        require(motion_handoffs and motion_handoffs[0] in motion_markers,
                (label, 'Close did not select a scene-accepted motion serial', motion_handoffs))
        require(close_rasters, (label, 'no Close worker raster after the motion continuation handoff'))
    draws = count_frames(report, 'close', 'shader')
    paper_draws = count_frames(report, 'close', 'paper')
    if report.get('enabled'):
        require(draws > 2 and not paper_draws, (label, 'Close not owned', report))
    visible_folded = (diff(during.crop(crop), background.crop(crop)) > .5 and
                      diff(during.crop(crop), flat.crop(crop)) > .5)
    if case != 'fresh':
        require(visible_folded, (label, 'Close is not visibly folded'))
    frames = session.out / (label + '-frames')
    frames.mkdir()
    width, height = crop[2]-crop[0], crop[3]-crop[1]
    subprocess.run(['ffmpeg', '-v', 'error', '-i', str(video), '-vf',
                    f'crop={width}:{height}:{crop[0]}:{crop[1]}', '-fps_mode', 'passthrough',
                    str(frames / '%05d.png')], check=True, timeout=60)
    paths = sorted(frames.glob('*.png'))
    require(len(paths) > 10, (label, 'too few recorded frames', len(paths)))
    flat_crop, bg_crop = flat.crop(crop), background.crop(crop)
    unmap_to_first_close = None
    if case == 'fresh':
        frame_times = video_frame_timestamps(video)
        require(len(frame_times) == len(paths),
                (label, 'video timestamps do not match decoded frames', len(frame_times), len(paths)))
        pre_close_crop = fresh_pre_close.crop(crop)
        frame_deltas = []
        for path in paths:
            with Image.open(path) as image:
                shot = image.convert('RGB')
            frame_deltas.append((diff(shot, pre_close_crop), diff(shot, bg_crop)))
        window_start = next((i for i, (window_delta, background_delta) in enumerate(frame_deltas)
                             if window_delta < .5 and background_delta > .5), None)
        last_window_frame = None
        if window_start is not None:
            last_window_frame = window_start
            for i in range(window_start + 1, len(paths)):
                window_delta, background_delta = frame_deltas[i]
                if window_delta < .5 and background_delta > .5:
                    last_window_frame = i
                else:
                    break
        gap_start = last_window_frame + 1 if last_window_frame is not None else 0
        close_marker_serials = receipt_serials(session, 'marker', 'close')[fresh_close_marker_count:]
        close_marker_times = receipt_mono_ns(session, 'marker', 'close')[fresh_close_marker_count:]
        if not close_marker_times:
            close_marker_serials = receipt_serials(session, 'raster', 'close')[fresh_close_marker_count:]
            close_marker_times = receipt_mono_ns(session, 'raster', 'close')[fresh_close_marker_count:]
        first_close_worker_serial = close_marker_serials[0] if close_marker_serials else None
        first_close_worker_mono_ns = close_marker_times[0] if close_marker_times else None
        video_epoch_ns = (fresh_unmap_mono_ns - int(frame_times[gap_start] * 1_000_000_000)
                          if fresh_unmap_mono_ns is not None and gap_start < len(frame_times) else None)
        marker_timestamp_s = ((first_close_worker_mono_ns - video_epoch_ns) / 1_000_000_000
                              if first_close_worker_mono_ns is not None and video_epoch_ns is not None else None)
        marker_frame = (next((i for i, timestamp in enumerate(frame_times)
                              if timestamp >= marker_timestamp_s), None)
                        if marker_timestamp_s is not None else None)
        first_close_frame = (max(gap_start, marker_frame) if marker_frame is not None else
                             next((i for i in range(gap_start, len(paths))
                                   if frame_deltas[i][0] > .5 and frame_deltas[i][1] > .5), None))
        gap_end = first_close_frame + 1 if first_close_frame is not None else len(paths)
        wallpaper_frames = [
            dict(frame_index=i, timestamp_s=frame_times[i],
                 background_diff=frame_deltas[i][1], window_diff=frame_deltas[i][0])
            for i in range(gap_start, gap_end)
            if frame_deltas[i][1] < .5 and frame_deltas[i][0] > .5
        ]
        unmap_to_first_close = dict(
            last_window_frame_index=last_window_frame,
            last_window_timestamp_s=(frame_times[last_window_frame]
                                     if last_window_frame is not None else None),
            unmap_frame_index=gap_start,
            unmap_timestamp_s=(frame_times[gap_start] if gap_start < len(frame_times) else None),
            first_close_frame_index=first_close_frame,
            first_close_timestamp_s=(frame_times[first_close_frame]
                                     if first_close_frame is not None else None),
            first_close_worker_serial=first_close_worker_serial,
            first_close_worker_mono_ns=first_close_worker_mono_ns,
            first_close_marker_timestamp_s=marker_timestamp_s,
            scanned_frame_count=max(0, gap_end - gap_start),
            timestamp_origin='lossless video PTS seconds from clip start',
            video_epoch_mono_ns=video_epoch_ns,
            wallpaper_frame_count=len(wallpaper_frames),
            wallpaper_frames=wallpaper_frames,
            unmap_observed_mono_ns=fresh_unmap_mono_ns)
    flat_frames = []
    first_folded_frame = None
    if case != 'fresh':
        for path in paths:
            with Image.open(path) as image:
                shot = image.convert('RGB')
            background_delta = diff(shot, bg_crop)
            flat_delta = diff(shot, flat_crop)
            if first_folded_frame is None and background_delta > .5 and flat_delta > .5:
                first_folded_frame = path.name
            if first_folded_frame is not None and background_delta > .5 and flat_delta < .1:
                flat_frames.append(path.name)
        require(first_folded_frame is not None, (label, 'no folded frame captured'))
        require(not flat_frames, (label, 'flat intermediate recorded', flat_frames))
    sample_indices = sorted({round(i * (len(paths) - 1) / 7) for i in range(8)})
    sheet = Image.new('RGB', (width * 4, height * 2))
    for position, index in enumerate(sample_indices):
        with Image.open(paths[index]) as image:
            sheet.paste(image.convert('RGB'), ((position % 4) * width, (position // 4) * height))
    sheet.save(session.out / (label + '-contact-sheet.png'))
    return dict(case=case, fade=fade, close_draws=draws,
                close_profile_enabled=report.get('enabled'),
                close_ownership_verdict=('shader' if report.get('enabled') else
                                        'unclassified: profile disabled'),
                decoded_frames=len(paths), flat_intermediate_frames=flat_frames,
                first_folded_frame=first_folded_frame,
                contact_sheet_frames=[paths[index].name for index in sample_indices],
                printed_source_seen=printed_source_seen, visible_folded=visible_folded,
                manifest_path=close, manifest_preflight_passed=True,
                recorder_started_before_open=case == 'open' and not record_after_drawn,
                scene_accepted_open_serial=accepted_open_serial if case == 'open' else None,
                close_selected_open_serial=open_handoffs[0] if case == 'open' and worker_receipts else None,
                close_selected_motion_serial=(motion_handoffs[0]
                                              if case in ('move', 'resize') and worker_receipts else None),
                close_selected_motion_provenance=('scene-confirmed; exactness not recorded'
                                                  if case in ('move', 'resize') and worker_receipts else None),
                first_close_worker_serial=(unmap_to_first_close['first_close_worker_serial']
                                           if case == 'fresh' and unmap_to_first_close else
                                           close_rasters[0] if preceding_event else None),
                unmap_to_first_close=unmap_to_first_close)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('output', type=Path)
    parser.add_argument('--plugin', type=Path, required=True)
    parser.add_argument('--hyprland', type=Path,
                        help='private Hyprland executable (must be named Hyprland)')
    parser.add_argument('--render-node', type=Path,
                        help='override the active compositor GPU DRM render node')
    parser.add_argument('--manifest', required=True)
    parser.add_argument('--move-manifest', required=True)
    parser.add_argument('--resize-manifest', required=True)
    parser.add_argument('--cases', nargs='+', choices=('fresh', 'open', 'move', 'resize'),
                        default=('fresh', 'open', 'move', 'resize'))
    parser.add_argument('--fades', nargs='+', type=int, choices=(0, 1), default=(0, 1))
    parser.add_argument('--worker-receipts', action='store_true',
                        help='enable the private worker receipt marker in the child compositor')
    parser.add_argument('--record-after-drawn', action='store_true',
                        help='diagnostic stock Open only: start capture after a confirmed private drawn checkpoint')
    parser.add_argument('--scale', type=float, choices=(0.75, 1, 1.25, 1.5), default=1,
                        help='compositor output scale; window geometry stays logical')
    parser.add_argument('--allow-disabled-profile', action='store_true',
                        help='allow pixel-only Open evidence when runtime profiling is disabled')
    args = parser.parse_args()
    args.manifest = str(require_manifest_file(args.manifest))
    args.move_manifest = str(require_manifest_file(args.move_manifest))
    args.resize_manifest = str(require_manifest_file(args.resize_manifest))
    if args.hyprland:
        host = args.hyprland.resolve(strict=True)
        require(host.name == 'Hyprland' and os.access(host, os.X_OK),
                '--hyprland must name an executable Hyprland')
        os.environ['PATH'] = str(host.parent) + os.pathsep + os.environ.get('PATH', '')
    if args.record_after_drawn:
        require(args.cases == ['open'] and os.environ.get('HYPRIMATE_SMOKE_SYNCHRONOUS_EVIDENCE'),
                '--record-after-drawn requires only --cases open and diagnostic tracing')
        global DURATION
        DURATION = 5000
    args.render_node = evidence.resolve_render_node(args.render_node)
    recorder = shutil.which('wf-recorder') or str(Path(__file__).resolve().parents[2] /
                                                  '.project-manager/tools/usr/bin/wf-recorder')
    require(Path(recorder).is_file(), 'wf-recorder is required')
    if args.worker_receipts:
        os.environ['HYPRIMATE_WINDOW_WORKER_RECEIPT_TRACE'] = '1'
    else:
        os.environ.pop('HYPRIMATE_WINDOW_WORKER_RECEIPT_TRACE', None)
    os.environ.pop('HYPRIMATE_WINDOW_WORKER_RECEIPT_DUAL', None)
    def verify(session):
        global SCALE
        if args.scale != 1:
            set_output_scale(session, args.scale)
            time.sleep(.35)

            # grim upsamples to the logical size below scale 1 unless asked for the
            # physical output, which is what the recorder captures.
            def physical_snap(name):
                path = session.out / (name + '.png')
                subprocess.run(['grim', '-l', '1', '-s', str(args.scale), '-o', session.output, path],
                               env=session.env, check=True, timeout=10)
                with Image.open(path) as image:
                    return image.convert('RGB')
            session.snap = physical_snap
        monitor = session.monitor()
        require(abs(monitor['scale'] - args.scale) < .001 and monitor['transform'] == 0,
                ('unexpected monitor scale or transform', monitor))
        SCALE = args.scale
        observations = [run_case(session, args.manifest, args.move_manifest, args.resize_manifest,
                                 case, bool(fade), recorder, args.worker_receipts, args.record_after_drawn,
                                 args.allow_disabled_profile)
                        for fade in args.fades for case in args.cases]
        return dict(observations=observations, scale=args.scale, monitor=monitor,
                    version=json.loads(session.hc('-j', 'version')),
                    scope='Private compositor; 60 Hz lossless screencopy; not phase-matched parity.')
    try:
        result = evidence.session_run(args.output.resolve(), args.plugin.resolve(strict=True),
                                      args.render_node, 'native', verify)
    finally:
        if args.worker_receipts:
            traces = (args.output / 'private-hyprland.log', args.output / 'hyprland.log')
            pattern = re.compile(
                r'\[hyprimate\] window worker (marker|handoff|raster) ([^\n]+)|'
                r'\[Hyprland\] transform scene receipt (gate|callback fired) ([^\n]+)')
            records = []
            for trace in traces:
                if not trace.is_file():
                    continue
                for match in pattern.finditer(trace.read_text(errors='replace')):
                    kind, fields = (match.group(1), match.group(2)) if match.group(1) else (
                        'scene-' + ('gate' if match.group(3) == 'gate' else 'callback'), match.group(4))
                    records.append(dict(source=trace.name, kind=kind,
                        fields=dict(re.findall(r'(\w+)=([^ ]+)', fields))))
            evidence.save(args.output / 'worker-receipts.json', records)
    log = (args.output / 'private-hyprland.log').read_text(errors='replace')
    evidence.save(args.output / 'observations.json', result)
    for observation in result['observations']:
        if observation['case'] != 'fresh':
            require(observation['printed_source_seen'] and observation['visible_folded'],
                    (observation['case'], 'Close is not visibly folded',
                     observation['printed_source_seen'], observation['visible_folded']))
            continue
        interval = observation['unmap_to_first_close']
        require(interval is not None and interval['last_window_frame_index'] is not None,
                (observation['case'], 'could not bound unmap-to-first-Close start', interval))
        require(not interval['wallpaper_frames'],
                (observation['case'], 'wallpaper-only frames before first Close (or capture end)',
                 interval['wallpaper_frames']))
        require(interval['first_close_frame_index'] is not None,
                (observation['case'], 'could not bound first Close frame', interval))
        require(observation['printed_source_seen'], (observation['case'], 'printed source missing during Close'))
        require(observation['visible_folded'], (observation['case'], 'Close is not visibly folded'))
    require('using native fallback' not in log, 'unexpected native fallback in private compositor')
    print(f'Paper Close package evidence written to {args.output}')


if __name__ == '__main__':
    main()

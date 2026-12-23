#!/usr/bin/env python3
"""Capture private Cloth worker ownership and drawn-pose Close handoffs.

Records lossless VFR video with screencopy-ready monotonic timestamps. It fails
closed when a worker receipt cannot be paired with an unambiguous captured
frame. It never connects to the user's compositor or desktop session.
"""
import argparse
import json
import os
from pathlib import Path
import re
import signal
import subprocess
import time
import socket

from PIL import Image, ImageChops, ImageStat

import compute_evidence as evidence
import construction_evidence as construction
from construction_motion_evidence import HeldPointer, peer
from cube_package_evidence import configure
from paper_worker_evidence import print_fiducial, printed_pixels
from swarm_close_evidence import count_frames, profile, require
from swarm_open_evidence import ORIGIN, SIZE, stable_wallpaper

IDENT = 'cloth-transition-package'
DURATION = 1400
MOVE_END = (360, 290)
RESIZED = (SIZE[0] + 40, SIZE[1] + 28)
RESIZE_AT = (ORIGIN[0] - 40, ORIGIN[1] - 28)
RESIZE_OUTWARD = (ORIGIN[0] - 80, ORIGIN[1] - 56)
RESIZE_OUTWARD_SIZE = (SIZE[0] + 80, SIZE[1] + 56)
POINTER_EXTENT = (1280, 960)
MARKER = re.compile(r'\[hyprimate\] window worker marker id=(\d+) event=(\w+) serial=(\d+) '
                    r'tick=(\d+) monitor=(\d+) handle=(\d+):(\d+) revision=(\d+) mono_ns=(\d+)')
HANDOFF = re.compile(r'\[hyprimate\] window worker handoff event=(\w+) serial=(\d+) mono_ns=(\d+)')
REFUSED = re.compile(r'\[hyprimate\] window worker cross-package refused accepted=(\d+) candidate=(\d+)')
RASTER = re.compile(r'\[hyprimate\] window worker raster event=(\w+) serial=(\d+) tick=(\d+) mono_ns=(\d+)')
PROVENANCE = re.compile(r'\[hyprimate\] window worker continuation provenance=(exact|best-effort) '
                        r'serial=(\d+) monitor=(\d+) frame=(\d+)')
MARKER_BOX = (4, 4, 44, 28)


def distance(a, b):
    return sum(ImageStat.Stat(ImageChops.difference(a, b)).mean) / 3


def select(session, transition='', opening=False, movement=False, move='', resize=''):
    configure(session, 'workspace={enabled=false},window={enabled=true,style="cloth",'
              f'open={{enabled={str(opening).lower()},effect={json.dumps(str(transition) if opening else "")},'
              f'effect_duration={DURATION}}},'
              f'close={{enabled={str(bool(transition)).lower()},effect={json.dumps(str(transition))},'
              f'effect_duration={DURATION}}},'
              f'movement={{enabled={str(movement).lower()}}},'
              f'move={{effect={json.dumps(str(move))},effect_duration=12000}},'
              f'resize={{effect={json.dumps(str(resize))},effect_duration=12000}}}}')


def geometry(session, client, location, size):
    selector = json.dumps('address:' + client['address'])
    session.hc('eval', f'assert(hl.dispatch(hl.dsp.window.resize({{x={size[0]},y={size[1]},'
               f'relative=false,window={selector}}})).ok);'
               f'assert(hl.dispatch(hl.dsp.window.move({{x={location[0]},y={location[1]},'
               f'relative=false,window={selector}}})).ok)')
    evidence.until(lambda: (item := session.lookup(IDENT)) and tuple(item['size']) == size and
                   tuple(item['at']) == location, session.hypr)


def current_geometry(session):
    item = session.lookup(IDENT)
    return tuple(item['at']) + tuple(item['size']) if item else None


def cleanup_pointer(session, pointer, sock):
    if pointer is None:
        return dict(button_released=None, pointer_closed=None, binding_unbound=None)
    if pointer.pressed:
        pointer.button(False)
    cleanup = dict(button_released=not pointer.pressed)
    pointer.close()
    cleanup['pointer_closed'] = True
    if sock is not None:
        sock.close()
    session.hc('eval', 'hl.unbind("mouse:272")')
    cleanup['binding_unbound'] = True
    return cleanup


def picture_difference(a, b):
    delta = ImageChops.difference(a.convert('RGB'), b.convert('RGB'))
    # Only the private-build receipt tag is excluded; all compositor pixels
    # outside this fixed rectangle must match byte-for-byte.
    delta.paste((0, 0, 0), MARKER_BOX)
    return delta.getbbox()


def max_rgb_delta(a, b):
    delta = ImageChops.difference(a.convert('RGB'), b.convert('RGB'))
    # The private-build receipt tag is the sole excluded region.
    delta.paste((0, 0, 0), MARKER_BOX)
    return max(high for _, high in delta.getextrema())


def mean_rgb_delta(a, b):
    delta = ImageChops.difference(a.convert('RGB'), b.convert('RGB'))
    delta.paste((0, 0, 0), MARKER_BOX)
    return sum(ImageStat.Stat(delta).mean) / 3


def changed_pixels(a, b):
    delta = ImageChops.difference(a.convert('RGB'), b.convert('RGB'))
    # The private-build receipt tag is the sole excluded region.
    delta.paste((0, 0, 0), MARKER_BOX)
    red, green, blue = delta.split()
    peak = ImageChops.lighter(ImageChops.lighter(red, green), blue)
    return peak.point(lambda value: 255 if value > 1 else 0).histogram()[255]


def is_black(image):
    return picture_difference(image, Image.new('RGB', image.size, (0, 0, 0))) is None


def is_flat(image, flat):
    return picture_difference(image, flat) is None


def is_wallpaper(image, background):
    return picture_difference(image, background) is None


def load_frame(path):
    with Image.open(path) as image:
        return image.copy()


def frame_evidence(paths, start, stop, reference, flat):
    rows = []
    for index in range(start, stop + 1):
        image = load_frame(paths[index])
        rows.append(dict(index=index, max_rgb_delta=max_rgb_delta(image, reference),
                         mean_rgb_delta=mean_rgb_delta(image, reference),
                         flat_rgb_delta=mean_rgb_delta(image, flat),
                         pixels_over_1=changed_pixels(image, reference)))
    return rows


def same_pose_matches(row, fade):
    if not fade:
        # Identical poses can still flip a few antialiased edge pixels by
        # more than one code between rasterizations. A one-tick pose lag
        # changes thousands of pixels, so bound the count instead of the
        # single worst pixel, and keep the flat-relative mean guard.
        return row['max_rgb_delta'] <= 1 or (
            row.get('pixels_over_1', 1 << 30) <= 8 and
            row['mean_rgb_delta'] * 4 < row['flat_rgb_delta'])
    # Native fade and a different source-texture sampling path can change
    # antialiased edge codes without changing the accepted worker pose. Use
    # pose identity relative to the flat native fallback rather than an
    # absolute brightness threshold; the recorded flat-gap failures are much
    # closer to flat than to the accepted predecessor and still fail.
    return row['mean_rgb_delta'] * 4 < row['flat_rgb_delta']


def same(session, label, reference):
    def match():
        shot = session.snap(label)
        return shot if picture_difference(shot, reference) is None else None
    return evidence.until(match, session.hypr)


def marker_id(image):
    image = image.convert('RGB')
    if max(image.getpixel((5, 5))) > 16:
        return None
    value = 0
    for bit in range(32):
        rgb = image.getpixel((10 + 4 * (bit % 8), 10 + 4 * (bit // 8)))
        if min(rgb) >= 239:
            value |= 1 << bit
        elif max(rgb) > 16:
            return None
    return value or None


def start_recorder(session, folder, recorder):
    process = session.start(folder / 'recorder.log', [recorder, '-y', '-D', '-o', session.output,
        '-c', 'libx264rgb', '-p', 'crf=0', '-p', 'preset=ultrafast', '-p', 'threads=2',
        '-f', folder / 'output.mkv'], extra={'WAYLAND_DEBUG': 'client'})
    evidence.until(lambda: construction.READY.search((folder / 'recorder.log').read_text(errors='replace')),
                   process)
    return process


def run_case(session, transition, move, resize, case, fade, recorder, expect_scene_receipt_unavailable=False):
    label = f'{case}-fade-{int(fade)}'
    trace_path = session.out / 'hyprland.log'
    trace_offset = len(trace_path.read_text(errors='replace')) if trace_path.exists() else 0
    folder = session.out / label
    folder.mkdir()
    session.hc('eval', 'hl.animation({leaf="windowsMove",enabled=false}); '
               f'hl.animation({{leaf="fade",enabled={str(fade).lower()},speed=20,bezier="liquidLinear"}}); '
               'hl.config({decoration={blur={enabled=false}}})')
    select(session)
    background = stable_wallpaper(session)
    client = session.open(IDENT, image=True)
    require(tuple(client['at']) == ORIGIN and tuple(client['size']) == SIZE,
            (label, 'unexpected initial geometry', client))
    time.sleep(.7)
    motion_case = case.removeprefix('held-')
    held = motion_case != case
    recorded_predecessor = case == 'held-move' and not fade and not expect_scene_receipt_unavailable
    final_at = MOVE_END if motion_case == 'move' else RESIZE_AT if motion_case == 'resize' else ORIGIN
    final_size = RESIZED if motion_case == 'resize' else SIZE
    if motion_case in ('move', 'resize'):
        geometry(session, client, final_at, final_size)
    time.sleep(.7)
    flat = session.snap(label + '-flat')
    print_fiducial(flat, (*final_at, *final_size))
    recording = None
    if case == 'open':
        session.close(IDENT)
        same(session, label + '-flat-erased', background)
        select(session, transition, opening=True)
        session.hc('hyprimate:profile', 'start')
        recording = start_recorder(session, folder, recorder)
        open_start_ns = time.monotonic_ns()
        client = session.open(IDENT, image=True)
        crop = (ORIGIN[0] - 32, ORIGIN[1] - 32, ORIGIN[0] + SIZE[0] + 32, ORIGIN[1] + SIZE[1] + 32)
        def visible_open():
            shot = session.snap(label + '-open-probe')
            trace = (session.out / 'hyprland.log').read_text(errors='replace')
            mapped = sum(match[2] == 'open' and int(match[9]) >= open_start_ns for match in MARKER.finditer(trace))
            return shot if (mapped > 2 and
                            distance(shot.crop(crop), flat.crop(crop)) > .5 and
                            distance(shot.crop(crop), background.crop(crop)) > .5) else None
        evidence.until(visible_open, session.hypr)
    else:
        if held:
            # Finish recorder startup before the measured gesture. Opening a
            # screencopy session mid-drag can trip the worker's delta watchdog
            # before the test reaches the handoff it is meant to exercise.
            recording = start_recorder(session, folder, recorder)
        if motion_case in ('move', 'resize'):
            geometry(session, client, ORIGIN, SIZE)
            time.sleep(.65)
        select(session, transition, movement=motion_case in ('move', 'resize'),
               move=move if motion_case == 'move' else '', resize=resize if motion_case == 'resize' else '')
        sock = pointer = None
        pointer_trace = []
        socket_peer = None
        if held:
            binding = 'hl.dsp.window.drag()' if motion_case == 'move' else 'hl.dsp.window.resize()'
            session.hc('eval', f'hl.unbind("mouse:272"); hl.bind("mouse:272",{binding},{{mouse=true}})')
        session.hc('hyprimate:profile', 'start')
        if held:
            sock = socket.socket(socket.AF_UNIX)
            socket_peer = peer(sock, session.runtime / session.env['WAYLAND_DISPLAY'], session.hypr_pid)
            pointer = HeldPointer(sock, POINTER_EXTENT, pointer_trace)
            pointer.connect()
            if motion_case == 'move':
                start = ORIGIN[0] + SIZE[0] // 2, ORIGIN[1] + SIZE[1] // 2
                target = (start[0] + MOVE_END[0] - ORIGIN[0],
                          start[1] + MOVE_END[1] - ORIGIN[1])
                outward = (target[0] + 32, target[1] + 20)
            else:
                start = ORIGIN[0] + 12, ORIGIN[1] + 12
                target = (start[0] + RESIZE_AT[0] - ORIGIN[0],
                          start[1] + RESIZE_AT[1] - ORIGIN[1])
                outward = (start[0] + RESIZE_OUTWARD[0] - ORIGIN[0],
                           start[1] + RESIZE_OUTWARD[1] - ORIGIN[1])
            pointer.move(start)
            time.sleep(.08)
            pointer.button(True)
            pointer.segment(outward, .35)
            outward_geometry = ((MOVE_END[0] + 32, MOVE_END[1] + 20, *SIZE) if motion_case == 'move' else
                                (*RESIZE_OUTWARD, *RESIZE_OUTWARD_SIZE))
            evidence.until(lambda: current_geometry(session) == outward_geometry, session.hypr)
            time.sleep(.18)
            pointer.segment(target, .25)
            expected = (*MOVE_END, *SIZE) if motion_case == 'move' else (*RESIZE_AT, *RESIZED)
            evidence.until(lambda: current_geometry(session) == expected, session.hypr)
        elif motion_case == 'move':
            for step in range(1, 15):
                session.move(client, *(round(a + (b - a) * step / 14) for a, b in zip(ORIGIN, MOVE_END)))
                time.sleep(.035)
        elif motion_case == 'resize':
            for step in range(1, 9):
                location = tuple(round(a + (b - a) * step / 8) for a, b in zip(ORIGIN, RESIZE_AT))
                size = tuple(round(a + (b - a) * step / 8) for a, b in zip(SIZE, RESIZED))
                geometry(session, client, location, size)
                time.sleep(.04)
    before = None if recorded_predecessor else session.snap(label + '-before')
    crop = (final_at[0] - 32, final_at[1] - 32,
            final_at[0] + final_size[0] + 32, final_at[1] + final_size[1] + 32)
    if case != 'fresh' and before is not None:
        require(distance(before.crop(crop), flat.crop(crop)) > .5,
                (label, 'predecessor did not show a deformed pose'))
    if recording is None:
        recording = start_recorder(session, folder, recorder)
    try:
        if not held and motion_case == 'move':
            for step in range(8):
                session.move(client, MOVE_END[0] - 7 + step, MOVE_END[1])
                time.sleep(.035)
        elif not held and motion_case == 'resize':
            for step in range(8):
                offset = 7 - step
                geometry(session, client, (RESIZE_AT[0] + offset, RESIZE_AT[1] + offset),
                         (RESIZED[0] - offset, RESIZED[1] - offset))
                time.sleep(.035)
        if held:
            pointer.segment((target[0] + 1, target[1]), .08)
            pointer.segment(target, .08)
            require(pointer.pressed, (label, 'virtual pointer released before Close'))
            evidence.save(folder / 'pointer.json', dict(peer=socket_peer, events=pointer_trace,
                                                        held_at_close=pointer.pressed))
        request_ns = time.monotonic_ns()
        session.close(IDENT)
        time.sleep(.3)
        if not expect_scene_receipt_unavailable and not recorded_predecessor:
            during = session.snap(label + '-close')
            source_geometry = (*final_at, *final_size)
            if fade:
                # Native fade multiplies the source with the wallpaper, so an
                # absolute cream-pixel threshold rejects a visible source.
                # Positive red excess still rejects erased and dark targets.
                x, y, width, height = source_geometry
                bounds = (x, y, x + width, y + height)
                red_excess = ImageStat.Stat(ImageChops.subtract(
                    during.crop(bounds).getchannel('R'),
                    background.crop(bounds).getchannel('R'))).mean[0]
                require(red_excess > 5,
                        (label, 'source contrast missing during Close', red_excess))
            else:
                require(printed_pixels(during, source_geometry) > 1000,
                        (label, 'source pixels missing during Close'))
        time.sleep(2.5)
    finally:
        if held:
            cleanup_pointer(session, pointer, sock)
        construction.stop(recording, signal.SIGINT)
    # A sandbox wrapper can itself report SIGINT after forwarding it to the
    # recorder. Require the encoder's completed summary in that case; the
    # timestamp and full decode checks below still validate the entire file.
    if recording.returncode == -signal.SIGINT:
        evidence.until(lambda: 'kb/s:' in (folder / 'recorder.log').read_text(errors='replace'), session.hypr)
    recorder_log = (folder / 'recorder.log').read_text(errors='replace')
    require(recording.returncode == 0 or
            (recording.returncode == -signal.SIGINT and '[libx264rgb' in recorder_log and 'kb/s:' in recorder_log),
            (label, 'recorder failed', recording.returncode))
    same(session, label + '-wallpaper', background)
    report = profile(session, 'stop')
    evidence.save(folder / 'profile.json', report)
    draws_count = count_frames(report, 'close', 'shader')
    if expect_scene_receipt_unavailable:
        trace = trace_path.read_text(errors='replace')
        case_trace = trace[trace_offset:]
        event = motion_case
        rasters = [m for m in RASTER.finditer(case_trace)
                   if m[1] == event and int(m[2]) and int(m[4]) < request_ns]
        refusals = list(REFUSED.finditer(case_trace))
        require('window worker scene receipt unavailable: stock transformer ABI' in trace,
                (label, 'stock receipt refusal not reported'))
        require(len(refusals) == 1 and int(refusals[0][1]) == 0 and
                any(int(m[2]) == int(refusals[0][2]) for m in rasters),
                (label, 'no matching predecessor raster or no explicit unaccepted checkpoint refusal',
                 [(m[1], m[2]) for m in refusals]))
        require(not list(HANDOFF.finditer(case_trace)) and not list(MARKER.finditer(case_trace)),
                (label, 'stock claimed a selected handoff or accepted scene marker'))
        require(draws_count == 0, (label, 'stock unexpectedly rendered a shader Close or bridge', report))
        result = dict(case=case, fade=fade, scene_receipt_unavailable=True,
                      unpresented_candidate=int(refusals[0][2]), accepted_serial=0,
                      source_raster_count=len(rasters), selected_handoff=None,
                      bridge_draws=0, final_erase=True)
        evidence.save(folder / 'result.json', result)
        return result
    require(draws_count > 2 and not count_frames(report, 'close', 'cloth'),
            (label, 'Close did not stay shader-owned', report))
    pts, times, _ = construction.timing(folder)
    require(times and len(times) == len(pts), (label, 'screencopy timestamps cannot be aligned'))
    trace = (session.out / 'hyprland.log').read_text(errors='replace')
    draws = [dict(id=int(m[1]), event=m[2], serial=int(m[3]), tick=int(m[4]), monitor=int(m[5]),
                  handle=(int(m[6]), int(m[7])), revision=int(m[8]), mono_ns=int(m[9]))
             for m in MARKER.finditer(trace)]
    handoffs = [dict(event=m[1], serial=int(m[2]), mono_ns=int(m[3])) for m in HANDOFF.finditer(trace)]
    after = sorted((draw for draw in draws if draw['event'] == 'close' and draw['mono_ns'] >= request_ns),
                   key=lambda draw: draw['mono_ns'])
    require(after, (label, 'no confirmed Close monitor marker'))
    close_marker = after[0]
    require(close_marker['revision'] != 0, (label, 'Close marker has no confirmed revision'))
    frames = folder / 'frames'
    frames.mkdir()
    subprocess.run(['ffmpeg', '-v', 'error', '-i', str(folder / 'output.mkv'),
                    '-fps_mode', 'passthrough', str(frames / '%05d.png')], check=True, timeout=60)
    paths = sorted(frames.glob('*.png'))
    require(len(paths) == len(times), (label, 'decoded frame count differs from timestamps'))
    captured = {}
    for index, path in enumerate(paths):
        with Image.open(path) as image:
            marker = marker_id(image)
        if marker is not None:
            captured.setdefault(marker, []).append(index)
    captured_close_candidates = [draw for draw in draws if draw['event'] == 'close' and
                                draw['mono_ns'] >= request_ns and draw['revision'] != 0 and
                                draw['monitor'] == close_marker['monitor'] and
                                draw['handle'] == close_marker['handle'] and draw['id'] in captured]
    require(captured_close_candidates,
            (label, 'no captured confirmed Close marker with first Close monitor/handle in video',
             close_marker))
    captured_close_receipt = min(captured_close_candidates,
                                 key=lambda draw: (captured[draw['id']][0], draw['mono_ns']))
    first_close_captured = close_marker['id'] in captured
    first_close_frame = captured[close_marker['id']][0] if first_close_captured else None
    close_index = captured[captured_close_receipt['id']][0]
    predecessor = None
    logged_predecessor = None
    captured_predecessor = None
    selected = None
    predecessor_provenance = None
    before_index = None
    same_pose_frames = []
    same_pose_continuity_supported = False
    same_pose_continuity_reason = None
    if case != 'fresh':
        expected_event = {'open': 'open', 'move': 'move', 'resize': 'resize',
                          'held-move': 'move', 'held-resize': 'resize'}[case]
        eligible_handoffs = [item for item in handoffs if item['event'] == expected_event and
                             request_ns <= item['mono_ns'] < close_marker['mono_ns']]
        selected = min(eligible_handoffs, key=lambda item: item['mono_ns'], default=None)
        if selected:
            case_trace = trace[trace_offset:]
            selected_log = next((match for match in HANDOFF.finditer(case_trace)
                                if match[1] == selected['event'] and int(match[2]) == selected['serial'] and
                                int(match[3]) == selected['mono_ns']), None)
            if selected_log:
                provenance = [match for match in PROVENANCE.finditer(case_trace[:selected_log.start()])
                              if int(match[2]) == selected['serial'] and
                              int(match[3]) == close_marker['monitor']]
                if provenance:
                    predecessor_provenance = provenance[-1][1]
        require(selected and selected['serial'], (label, 'missing selected predecessor handoff serial'))
        if recorded_predecessor:
            # Admission may confirm the newest drawn serial before its
            # present-event marker is emitted (the marker is dropped once
            # the transformer detaches for Close), and receipt stamps lag
            # frame content by one accept. The raster log is therefore the
            # authority for which draw was newest at handoff; the marker
            # serial may lag it. The pixel continuity check below remains
            # the ground truth for pose identity.
            case_rasters = [int(m[2]) for m in RASTER.finditer(trace[trace_offset:])
                            if m[1] == expected_event and int(m[4]) < selected['mono_ns']]
            newest_raster = case_rasters[-1] if case_rasters else 0
            last_accepted = max(
                (draw for draw in draws if draw['event'] == expected_event and
                 draw['mono_ns'] < close_marker['mono_ns'] and
                 draw['monitor'] == close_marker['monitor'] and draw['handle'] == close_marker['handle']),
                key=lambda draw: draw['mono_ns'], default=None)
            require(last_accepted and (last_accepted['serial'] == selected['serial'] or
                    (selected['serial'] == newest_raster and
                     last_accepted['serial'] < selected['serial'])),
                    (label, 'handoff did not use last scene-accepted pose', last_accepted, selected))
        before_draws = [draw for draw in draws if draw['event'] == expected_event and
                        draw['serial'] <= selected['serial'] and draw['mono_ns'] < close_marker['mono_ns'] and
                        draw['monitor'] == close_marker['monitor'] and draw['handle'] == close_marker['handle']]
        logged_predecessor = max(before_draws, key=lambda draw: draw['mono_ns'], default=None)
        captured_candidates = [draw for draw in before_draws if draw['id'] in captured and
                               any(index < close_index for index in captured[draw['id']])]
        captured_predecessor = max(captured_candidates, key=lambda draw: draw['mono_ns'], default=None)
        if recorded_predecessor:
            require(before_draws, (label, 'no strictly preceding accepted marker for selected handoff handle',
                                   selected, close_marker))
            require(first_close_captured and captured_close_receipt['id'] == close_marker['id'],
                    (label, 'recorded predecessor requires captured first confirmed Close',
                     close_marker, captured_close_receipt))
            require(captured_predecessor is not None and
                    captured_predecessor['id'] == logged_predecessor['id'],
                    (label, 'recorded predecessor marker missing from video', logged_predecessor,
                     captured_predecessor))
            predecessor = logged_predecessor
            require(predecessor['serial'] <= selected['serial'],
                    (label, 'handoff serial differs from selected worker marker', predecessor, selected))
            require(predecessor['monitor'] == close_marker['monitor'] and
                    predecessor['handle'] == close_marker['handle'],
                    (label, 'predecessor and Close receipts differ in monitor/window handle',
                     predecessor, close_marker))
            preceding_frames = [index for index in captured[predecessor['id']] if index < close_index]
            require(preceding_frames, (label, 'selected predecessor has no strictly preceding captured frame',
                                       predecessor, close_index))
            before_index = preceding_frames[-1]
            predecessor_image = load_frame(paths[before_index])
            predecessor_deformation = distance(predecessor_image.crop(crop), flat.crop(crop))
            predecessor_source_pixels = printed_pixels(predecessor_image, (*final_at, *final_size))
            require(predecessor_deformation > .5 and predecessor_source_pixels > 1000,
                    (label, 'last accepted predecessor was not visibly deformed with source pixels',
                     before_index, predecessor_deformation, predecessor_source_pixels))
            unaccepted_rasters = sorted({int(m[2]) for m in RASTER.finditer(trace[trace_offset:])
                                       if m[1] == expected_event and int(m[2]) > selected['serial'] and
                                       int(m[4]) < selected['mono_ns']})
            same_pose_frames = frame_evidence(paths, before_index, close_index, predecessor_image, flat)
            require(all(same_pose_matches(row, fade) for row in same_pose_frames),
                    (label, 'intervening same-pose continuity check failed',
                     same_pose_frames, predecessor, selected, close_marker))
            same_pose_continuity_supported = True
        elif logged_predecessor is None:
            same_pose_continuity_reason = (
                f"no logged predecessor marker at or before serial {selected['serial']} "
                f"monitor={close_marker['monitor']} handle={close_marker['handle']} before handoff")
        elif captured_predecessor is None:
            same_pose_continuity_reason = (
                f"no captured predecessor marker at or before serial {selected['serial']} "
                f"monitor={close_marker['monitor']} handle={close_marker['handle']} before handoff; "
                f"logged latest predecessor id={logged_predecessor['id']} tick={logged_predecessor['tick']} "
                f"absent from decoded frames")
        elif not first_close_captured or captured_close_receipt['id'] != close_marker['id']:
            same_pose_continuity_reason = (
                f"first confirmed Close id={close_marker['id']} tick={close_marker['tick']} "
                f"revision={close_marker['revision']} not captured; earliest captured confirmed Close "
                f"id={captured_close_receipt['id']} tick={captured_close_receipt['tick']} "
                f"revision={captured_close_receipt['revision']} is beyond the initial pose")
        else:
            predecessor = captured_predecessor
            require(predecessor['serial'] <= selected['serial'],
                    (label, 'handoff serial differs from selected worker marker', predecessor, selected))
            require(predecessor['monitor'] == close_marker['monitor'] and
                    predecessor['handle'] == close_marker['handle'],
                    (label, 'predecessor and Close receipts differ in monitor/window handle',
                     predecessor, close_marker))
            preceding_frames = [index for index in captured[predecessor['id']] if index < close_index]
            require(preceding_frames, (label, 'selected predecessor has no strictly preceding captured frame',
                                       predecessor, close_index))
            before_index = preceding_frames[-1]
            predecessor_image = load_frame(paths[before_index])
            same_pose_frames = frame_evidence(paths, before_index, close_index, predecessor_image, flat)
            require(all(same_pose_matches(row, fade) for row in same_pose_frames),
                    (label, 'intervening same-pose continuity check failed',
                     same_pose_frames, predecessor, selected, close_marker))
            same_pose_continuity_supported = True
    if case == 'fresh':
        same_pose_continuity_reason = 'fresh case has no predecessor handoff'
    require(not is_black(load_frame(paths[close_index])),
            (label, 'captured Close frame is a blackout', close_index))
    wallpaper_index = None
    close_progression = []
    first_visible = None
    changed = False
    max_close_source_pixels = 0
    for index in range(close_index + 1, len(paths)):
        image = load_frame(paths[index])
        if is_wallpaper(image, background):
            if wallpaper_index is None:
                wallpaper_index = index
            continue
        require(wallpaper_index is None,
                (label, 'non-wallpaper frame followed completed Close erase', wallpaper_index, index))
        black = is_black(image)
        flat_reference = is_flat(image, flat)
        if recorded_predecessor:
            max_close_source_pixels = max(max_close_source_pixels,
                                          printed_pixels(image, (*final_at, *final_size)))
        flat_flash_forbidden = predecessor is not None or logged_predecessor is not None
        require(not black and (not flat_reference or not flat_flash_forbidden),
                (label, 'blackout or flat-reference flash during Close', index, black, flat_reference))
        close_progression.append(dict(index=index, black=black,
                                      flat_reference=flat_reference,
                                      flat_flash_forbidden=flat_flash_forbidden))
        if first_visible is None:
            first_visible = image
        elif not changed:
            changed = picture_difference(image, first_visible) is not None
    require(wallpaper_index is not None, (label, 'Close did not reach the exact wallpaper in the clip'))
    require(changed, (label, 'Close did not visibly progress through distinct non-wallpaper frames',
                      [item['index'] for item in close_progression]))
    if recorded_predecessor:
        require(max_close_source_pixels > 1000,
                (label, 'source pixels missing from recorded Close progression', max_close_source_pixels))
    result = dict(case=case, fade=fade, request_ns=request_ns, close_draws=draws_count,
                  output=session.output, output_handle=(session.output, close_marker['monitor'],
                                                       close_marker['handle']),
                  predecessor_receipt=predecessor,
                  logged_predecessor_receipt=logged_predecessor,
                  captured_predecessor_receipt=captured_predecessor,
                  selected_handoff=selected,
                  predecessor_provenance=predecessor_provenance,
                  first_close_receipt=close_marker,
                  captured_close_receipt=captured_close_receipt,
                  first_close_captured=first_close_captured,
                  first_close_frame=first_close_frame,
                  captured_close_frame=close_index,
                  predecessor_frame=before_index, same_pose_frame_range=(
                      [before_index, close_index] if before_index is not None else None),
                  same_pose_frames=same_pose_frames,
                  same_pose_max_rgb_delta=max((row['max_rgb_delta'] for row in same_pose_frames), default=None),
                  same_pose_rgb_within_one_code=bool(same_pose_frames) and
                      all(row['max_rgb_delta'] <= 1 for row in same_pose_frames),
                  same_pose_continuity_supported=same_pose_continuity_supported,
                  same_pose_continuity_reason=same_pose_continuity_reason,
                  same_pose_continuity_status=('supported' if same_pose_continuity_supported else
                      'unsupported' if case != 'fresh' else 'not_applicable'),
                  close_progression_frames=close_progression, distinct_progression_verified=changed,
                  first_wallpaper_frame=wallpaper_index, final_erase_outside_marker=True,
                  live_rgb_only=True, live_rgb_proves_alpha=False,
                  live_rgb_proves_checkpoint_payload=False,
                  offscreen_oracle_covers_alpha_checkpoint=True,
                  decoded_frames=len(paths), timestamp_basis='screencopy ready CLOCK_MONOTONIC')
    if recorded_predecessor:
        result.update(predecessor_deformation=predecessor_deformation,
                      predecessor_source_pixels=predecessor_source_pixels,
                      max_close_source_pixels=max_close_source_pixels,
                      newer_unaccepted_raster_serials=unaccepted_rasters)
    evidence.save(folder / 'result.json', result)
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('output', type=Path)
    parser.add_argument('--plugin', type=Path, required=True)
    parser.add_argument('--render-node', type=Path,
                        help='override the active compositor GPU DRM render node')
    parser.add_argument('--manifest', type=Path, required=True)
    parser.add_argument('--move-manifest', type=Path, required=True)
    parser.add_argument('--resize-manifest', type=Path, required=True)
    parser.add_argument('--recorder', help='path to a private wf-recorder executable or wrapper')
    parser.add_argument('--runtime-root', type=Path, default=Path('/var/tmp'),
                        help='existing absolute directory for the disposable compositor runtime')
    parser.add_argument('--cases', nargs='+',
                        choices=('fresh', 'open', 'move', 'resize', 'held-move', 'held-resize'),
                        help='run only selected lifecycle cases')
    parser.add_argument('--fade', choices=('off', 'on', 'both'), default='both',
                        help='select the disposable compositor’s native fade setting')
    parser.add_argument('--expect-scene-receipt-unavailable', action='store_true',
                        help='negative stock control: require refusal of unpresented motion handoff')
    args = parser.parse_args()
    node = evidence.resolve_render_node(args.render_node)
    require(node.is_char_device(), 'render node must be a DRM character device')
    recorder = construction.recorder_path(args.recorder)
    os.environ['HYPRIMATE_WINDOW_WORKER_RECEIPT_TRACE'] = '1'
    cases = args.cases or (('held-move', 'held-resize') if args.expect_scene_receipt_unavailable else
                           ('fresh', 'open', 'move', 'resize', 'held-move', 'held-resize'))
    if args.expect_scene_receipt_unavailable:
        require(all(case in ('move', 'resize', 'held-move', 'held-resize') for case in cases),
                'scene receipt refusal control requires a Move or Resize predecessor')
    def verify(session):
        observations = [run_case(session, args.manifest.resolve(strict=True), args.move_manifest.resolve(strict=True),
                                 args.resize_manifest.resolve(strict=True), case, fade, str(recorder),
                                 args.expect_scene_receipt_unavailable)
                        for fade in {'off': (False,), 'on': (True,), 'both': (False, True)}[args.fade]
                        for case in cases]
        return dict(observations=observations, version=json.loads(session.hc('-j', 'version')),
                    scope='Private compositor; lossless screencopy, not physical scanout timestamps.')
    result = evidence.session_run(args.output.resolve(), args.plugin.resolve(strict=True), node, 'native', verify,
                                  compute=False, runtime_root=args.runtime_root)
    log = '\n'.join((args.output / name).read_text(errors='replace')
                    for name in ('hyprland.log', 'private-hyprland.log'))
    require('using native fallback' not in log, 'unexpected native fallback')
    evidence.save(args.output / 'observations.json', result)
    print(f'Cloth lifecycle evidence written to {args.output}', flush=True)


if __name__ == '__main__':
    main()

#!/usr/bin/env python3
"""Exercise public Swarm package resize, handoff and post-resize Close.

Scale, source-extent and output screenshots are lifecycle evidence, not
phase-matched parity or display-presentation measurements.
"""
from contextlib import contextmanager
import argparse
import json
from pathlib import Path
import socket
import subprocess
import time

from PIL import Image, ImageChops

import compute_evidence as evidence
from construction_motion_evidence import HeldPointer, peer
from swarm_close_evidence import DURATION_MS, configure_events, count_frames, profile, require
from swarm_move_evidence import configure_move
from swarm_open_evidence import (ORIGIN, SIZE, SWARM_OPTIONS, changed_pixels_outside,
                                 fixture_geometry, package_artifacts,
                                 require_package_selection, stable_wallpaper)

IDENT = 'swarm-resize-reference'
RESIZED = (520, 356)
SMALLER = (480, 332)
TARGET = (360, 228)
FRACTIONAL_SIZE = (441, 301)
SCALE_CHOICES = (.75, 1, 1.25, 1.5)
ANCHORED_SIZE = (501, 341)


def geometry(session, client, location, size):
    selector = json.dumps('address:' + client['address'])
    session.hc('eval', f'assert(hl.dispatch(hl.dsp.window.resize({{x={size[0]},y={size[1]},'
               f'relative=false,window={selector}}})).ok);'
               f'assert(hl.dispatch(hl.dsp.window.move({{x={location[0]},y={location[1]},'
               f'relative=false,window={selector}}})).ok)')
    return evidence.until(lambda: (item := session.lookup(IDENT)) and
                          tuple(item['at']) == location and tuple(item['size']) == size and item,
                          session.hypr)


def resize_only(session, client, size, extent):
    current = session.lookup(IDENT)
    require(current and current['address'] == client['address'], 'resize fixture disappeared')
    x, y = current['at']
    width, height = current['size']
    start = (x + width - 12, y + height - 12)
    target = (start[0] + size[0] - width, start[1] + size[1] - height)
    session.hc('eval', 'hl.unbind("mouse:272"); hl.bind("mouse:272",hl.dsp.window.resize(),{mouse=true})')
    trace = []
    try:
        with socket.socket(socket.AF_UNIX) as sock:
            peer(sock, session.runtime / session.env['WAYLAND_DISPLAY'], session.hypr_pid)
            pointer = HeldPointer(sock, extent, trace)
            pointer.connect()
            try:
                pointer.move(start)
                time.sleep(.08)
                pointer.button(True)
                pointer.segment(target, .25)
                pointer.button(False)
            finally:
                pointer.close()
    finally:
        session.hc('eval', 'hl.unbind("mouse:272")')
    return evidence.until(lambda: (item := session.lookup(IDENT)) and
                          item['address'] == client['address'] and tuple(item['at']) == (x, y) and
                          tuple(item['size']) == size and item, session.hypr)

def resize_from_top_left(session, client, size, extent):
    current = session.lookup(IDENT)
    require(current and current['address'] == client['address'], 'resize fixture disappeared')
    x, y = current['at']
    width, height = current['size']
    start = (x + 8, y + 8)
    target = (x + 8 - (size[0] - width), y + 8 - (size[1] - height))
    session.hc('eval', 'hl.unbind("mouse:272"); hl.bind("mouse:272",hl.dsp.window.resize(),{mouse=true})')
    trace = []
    try:
        with socket.socket(socket.AF_UNIX) as sock:
            peer(sock, session.runtime / session.env['WAYLAND_DISPLAY'], session.hypr_pid)
            pointer = HeldPointer(sock, extent, trace)
            pointer.connect()
            try:
                pointer.move(start)
                time.sleep(.08)
                pointer.button(True)
                pointer.segment(target, .25)
                pointer.button(False)
            finally:
                pointer.close()
    finally:
        session.hc('eval', 'hl.unbind("mouse:272")')
    expected = (x - (size[0] - width), y - (size[1] - height))
    return evidence.until(lambda: (item := session.lookup(IDENT)) and
                          item['address'] == client['address'] and tuple(item['at']) == expected and
                          tuple(item['size']) == size and item, session.hypr)


@contextmanager
def held_move(session, name, origin=ORIGIN, extent=(1280, 960), size=SIZE):
    trace = []
    session.hc('eval', 'hl.unbind("mouse:272"); hl.bind("mouse:272",hl.dsp.window.drag(),{mouse=true})')
    try:
        with socket.socket(socket.AF_UNIX) as sock:
            socket_peer = peer(sock, session.runtime / session.env['WAYLAND_DISPLAY'], session.hypr_pid)
            pointer = HeldPointer(sock, extent, trace)
            pointer.connect()
            try:
                start = (origin[0] + size[0] // 2, origin[1] + size[1] // 2)
                pointer.move(start)
                time.sleep(.08)
                pointer.button(True)
                pointer.segment((start[0] + 240, start[1] + 120), .25)
                target = (origin[0] + 240, origin[1] + 120)
                evidence.until(lambda: (item := session.lookup(IDENT)) and
                               tuple(item['at']) == target and item, session.hypr)
                yield pointer, socket_peer, trace
            finally:
                pointer.close()
    finally:
        session.hc('eval', 'hl.unbind("mouse:272")')
        evidence.save(session.out / (name + '-pointer.json'), trace)

def held_geometry(session, client, location, size, trace):
    trace.append(dict(kind='geometry', mono_ns=time.monotonic_ns(), at=location, size=size))
    item = geometry(session, client, location, size)
    trace.append(dict(kind='geometry-observed', mono_ns=time.monotonic_ns(),
                      at=item['at'], size=item['size']))
    return item


def active(session, name, background, route, scale):
    item = session.lookup(IDENT)
    require(item, (name, 'client disappeared'))
    x, y = item['at']
    w, h = item['size']
    image = session.snap(name)
    box = tuple(round(value * scale) for value in (x - 2, y - 2, x + w + 2, y + h + 2))
    outside = changed_pixels_outside(image, background, box)
    report = profile(session, 'report')
    draws = sum(count_frames(report, operation, route) for operation in ('move', 'shared'))
    require(draws > 0 and outside > 0, (name, 'no active Move witness', draws, outside))
    return dict(geometry=dict(at=item['at'], size=item['size']), outside_pixels=outside, move_draws=draws)

def exact(session, label, reference):
    return evidence.until(lambda: (shot := session.snap(label)) and
                          not ImageChops.difference(shot, reference).getbbox() and shot, session.hypr)


def output_snapshot(session, label, output, scale=1):
    path = session.out / (label + '.png')
    subprocess.run(['grim', '-l', '1', '-s', str(scale), '-o', output, path],
                   env=session.env, check=True, timeout=10)
    with Image.open(path) as image:
        return image.convert('RGB')

def set_output_scale(session, scale, output_size):
    width, height = output_size
    session.hc('eval', 'hl.monitor({output=' + json.dumps(session.output) +
               f',mode="{width}x{height}@60",position="0x0",scale={scale}}})')
    monitor = evidence.until(
        lambda: (m := session.monitor()) and m['width'] == width and m['height'] == height and
        abs(m['scale'] - scale) < .001 and m, session.hypr)

    def physical_snap(name):
        path = session.out / (name + '.png')
        subprocess.run(['grim', '-l', '1', '-s', str(scale), '-o', session.output, path],
                       env=session.env, check=True, timeout=10)
        with Image.open(path) as image:
            return image.convert('RGB')

    session.snap = physical_snap
    return monitor

def move_draw_count(report):
    return sum(count_frames(report, operation, 'swarm') for operation in ('move', 'shared'))


def active_scale_cycle(session, pointer, client, start_scale, output_size):
    width, height = output_size
    require(all(width / scale == round(width / scale) and height / scale == round(height / scale)
                for scale in SCALE_CHOICES),
            ('scale-cycle mode must keep one integer logical extent at every scale', output_size))
    rows = []
    current = session.lookup(IDENT)
    require(current and current['address'] == client['address'], 'active Move owner disappeared')
    initial_size = tuple(current['size'])
    current_scale = start_scale
    for scale in SCALE_CHOICES:
        if scale == current_scale:
            continue
        monitor = set_output_scale(session, scale, output_size)
        pointer.extent = (round(width / scale), round(height / scale))
        current = evidence.until(lambda: (item := session.lookup(IDENT)) and
                                 item['address'] == client['address'] and
                                 tuple(item['size']) == initial_size and item, session.hypr)
        scale_reference = session.snap(f'active-scale-{str(scale).replace(".", "-")}-before-move')
        before = move_draw_count(profile(session, 'report'))
        dx, dy = 12, 8
        pointer.segment((pointer.position[0] + dx, pointer.position[1] + dy), .12)
        target = (current['at'][0] + dx, current['at'][1] + dy)
        current = evidence.until(lambda target=target: (item := session.lookup(IDENT)) and
                                 item['address'] == client['address'] and
                                 tuple(item['at']) == target and tuple(item['size']) == initial_size and item,
                                 session.hypr)
        sample = active(session, f'active-scale-{str(scale).replace(".", "-")}',
                        scale_reference, 'swarm', scale)
        after = move_draw_count(profile(session, 'report'))
        require(after > before, ('same-owner Move stopped drawing after output-scale change',
                                scale, before, after, current))
        source_extent = tuple(value * scale for value in current['size'])
        fractional_axes = [axis for axis, value in zip(('width', 'height'), source_extent)
                           if value != round(value)]
        if scale in (.75, 1.25, 1.5):
            require(fractional_axes == ['width', 'height'],
                    ('scale cycle did not exercise a fractional capture extent',
                     scale, current['size'], source_extent))
        rows.append(dict(scale=scale, output_geometry=monitor,
                         owner_address=current['address'], owner_pid=current['pid'],
                         target=current['at'], source_logical_size=current['size'],
                         capture_extent=source_extent, fractional_axes=fractional_axes,
                         profiler_before=before, profiler_after=after,
                         profiler_draw_delta=after - before, sample=sample))
        current_scale = scale
    if current_scale != start_scale:
        set_output_scale(session, start_scale, output_size)
        pointer.extent = (round(width / start_scale), round(height / start_scale))
        current = evidence.until(lambda: (item := session.lookup(IDENT)) and
                                 item['address'] == client['address'] and
                                 tuple(item['size']) == initial_size and item, session.hypr)
    return rows, current

def monitor_crossing(session, manifest, scale, output_size):
    secondary = 'SWARM-SECONDARY'
    primary_left = round(output_size[0] / scale)
    created = False
    try:
        require(session.hc('output', 'create', 'wayland', secondary) == 'ok',
                'REQUIRED capability unavailable: private Wayland secondary-output creation failed')
        created = True
        session.hc('eval', f'hl.monitor({{output={json.dumps(secondary)},mode="640x480@60",'
                   f'position="{primary_left}x0",scale=1}})')
        monitors = evidence.until(
            lambda: (items := json.loads(session.hc('-j', 'monitors'))) and
            next((item for item in items if item['name'] == secondary and
                  item['width'] == 640 and item['height'] == 480), None), session.hypr)
        primary_background = stable_wallpaper(session)
        secondary_first = output_snapshot(session, 'cross-secondary-background-1', secondary)
        secondary_background = evidence.until(
            lambda: (frame := output_snapshot(session, 'cross-secondary-background-stable', secondary))
            if ImageChops.difference(frame, secondary_first).getbbox() is None else None, session.hypr)
        configure_move(session, enabled=False)
        client = session.open(IDENT, image=True)
        session.move(client, *ORIGIN)
        evidence.until(lambda: (item := session.lookup(IDENT)) and
                       tuple(item['at']) == ORIGIN and tuple(item['size']) == SIZE and item, session.hypr)
        time.sleep(.35)
        configure_move(session, None)
        move_selection = require_package_selection(
            session, manifest, 'move', SWARM_OPTIONS, None, builtin=True)
        profile(session, 'start')
        target = (primary_left + 20, 100)
        started = time.monotonic_ns()
        session.move(client, *target)
        moved = evidence.until(lambda: (item := session.lookup(IDENT)) and
                               tuple(item['at']) == target and item, session.hypr)
        require(moved['address'] == client['address'] and moved['pid'] == client['pid'],
                ('cross-output Move replaced its mapped owner', client['address'], client['pid'], moved))
        source_authorized = session.hc('getprop', 'address:' + client['address'], 'no_screen_share') != 'true'
        require(source_authorized, 'destination output did not authorize the same unprotected source')
        new_box = (20, target[1], 20 + SIZE[0], target[1] + SIZE[1])
        old_output = evidence.until(
            lambda: (frame := output_snapshot(session, 'cross-old-output', session.output, scale))
            if ImageChops.difference(frame, primary_background).getbbox() is None else None, session.hypr)
        new_output = output_snapshot(session, 'cross-new-output', secondary)
        new_delta = difference(new_output.crop(new_box), secondary_background.crop(new_box))
        require(new_delta > 1, ('window did not become visible on destination output', new_delta, moved))
        move_report = profile(session, 'stop')
        move_draws = count_frames(move_report, 'move', 'swarm') + count_frames(move_report, 'shared', 'swarm')
        require(move_draws > 0 and
                all(row['style'] == 'swarm' for row in move_report.get('styles', [])
                    if row.get('domain') == 'window' and row.get('drawn_frames', 0)),
                ('cross-output Move was not handled by the public builtin Swarm route', move_report))
        configure_move(session, enabled=False)
        time.sleep(1.2)
        flat_destination = output_snapshot(session, 'cross-flat-destination', secondary)
        require(difference(flat_destination.crop(new_box), new_output.crop(new_box)) == 0,
                'cross-output package Move did not hand off to the exact flat destination client')

        configure_events(session, None, 'move')
        close_selection = require_package_selection(
            session, manifest, 'close', SWARM_OPTIONS, DURATION_MS, builtin=True)
        profile(session, 'start')
        close_started = time.monotonic_ns()
        session.close(IDENT)
        evidence.until(lambda: not session.lookup(IDENT), session.hypr)
        primary_flat = evidence.until(
            lambda: (frame := output_snapshot(session, 'cross-close-primary-erased', session.output, scale))
            if ImageChops.difference(frame, primary_background).getbbox() is None else None, session.hypr)
        secondary_erased = evidence.until(
            lambda: (frame := output_snapshot(session, 'cross-close-secondary-erased', secondary))
            if ImageChops.difference(frame, secondary_background).getbbox() is None else None, session.hypr)
        close_report = profile(session, 'stop')
        close_draws = count_frames(close_report, 'close', 'swarm')
        require(close_draws > 4 and count_frames(close_report, 'close', 'shader') == 0,
                ('cross-output Close did not retain public builtin Swarm ownership', close_report))
        log = session.instance_log.read_text(errors='replace')
        fallback = [line.rstrip() for line in log.splitlines() if 'using native fallback' in line]
        require(not fallback, ('unexpected cross-output package fallback', fallback))
        return dict(output=monitors, move_selection=move_selection, close_selection=close_selection,
                    target=target, move_request_monotonic_ns=started, close_request_monotonic_ns=close_started,
                    owner_address=client['address'], owner_pid=client['pid'],
                    moved_owner_address=moved['address'], destination_source_authorized=source_authorized,
                    move_draws=move_draws, close_draws=close_draws,
                    destination_crop_difference_from_wallpaper=new_delta,
                    old_output_erase_difference=difference(old_output, primary_background),
                    flat_destination_crop_difference=difference(
                        flat_destination.crop(new_box), new_output.crop(new_box)),
                    terminal_primary_erase_difference=difference(primary_flat, primary_background),
                    terminal_secondary_erase_difference=difference(secondary_erased, secondary_background),
                    exact_old_output_erase=True, exact_new_output_erase=True,
                    terminal_primary=primary_flat.size, terminal_secondary=secondary_erased.size,
                    screenshot_timing='capture completion only; not presentation or scanout')
    finally:
        if created:
            session.hc('output', 'remove', secondary)

def verify(session, manifest, scale=1, output_size=None):
    output_size = output_size or (1920, 1440)
    require(all(output_size[0] / choice == round(output_size[0] / choice) and
                output_size[1] / choice == round(output_size[1] / choice) for choice in SCALE_CHOICES),
            ('required same-output scale-cycle dimensions are unavailable', output_size, SCALE_CHOICES))
    monitor, origin = fixture_geometry(session, scale, SIZE, (IDENT,), output_size)
    extent = (round(output_size[0] / scale), round(output_size[1] / scale))
    configure_move(session, enabled=False)
    background = stable_wallpaper(session)
    log_start = session.instance_log.stat().st_size
    observations = {}

    client = session.open(IDENT, image=True)
    require(tuple(client['at']) == origin and tuple(client['size']) == SIZE,
            ('package', 'unexpected initial fixture', client, origin, scale))
    time.sleep(.6)

    # A native resize alone must not start a public Swarm package Move owner.
    configure_move(session, None)
    movement_selection = require_package_selection(
        session, manifest, 'move', SWARM_OPTIONS, None, builtin=True)
    profile(session, 'start')
    resting = resize_only(session, client, RESIZED, extent)
    time.sleep(.3)
    session.snap('package-resting-resize')
    resting_report = profile(session, 'stop')
    evidence.save(session.out / 'package-resting-resize-profile.json', resting_report)
    resting_draws = sum(row.get('drawn_frames', 0) for row in resting_report.get('styles', [])
                        if row.get('domain') == 'window')
    require(resting_draws == 0, ('resize alone started a package Move owner', resting_report))
    resting_geometry = dict(at=resting['at'], size=resting['size'])

    configure_move(session, enabled=False)
    geometry(session, client, origin, SIZE)
    time.sleep(.6)
    configure_move(session, None)
    movement_selection = require_package_selection(
        session, manifest, 'move', SWARM_OPTIONS, None, builtin=True)
    profile(session, 'start')
    anchor_before_draws = move_draw_count(profile(session, 'report'))
    anchor_origin = (origin[0] - (ANCHORED_SIZE[0] - SIZE[0]),
                     origin[1] - (ANCHORED_SIZE[1] - SIZE[1]))
    anchored = resize_from_top_left(session, client, ANCHORED_SIZE, extent)
    anchor_sample = active(session, 'package-left-top-anchored-resize', background, 'swarm', scale)
    anchor_report = profile(session, 'stop')
    anchor_draws = move_draw_count(anchor_report)
    require(anchored['address'] == client['address'] and tuple(anchored['at']) == anchor_origin and
            anchor_draws > anchor_before_draws,
            ('left/top anchored resize did not translate the same owner into Swarm Move',
             anchored, anchor_before_draws, anchor_draws))
    evidence.save(session.out / 'package-left-top-anchored-resize-profile.json', anchor_report)
    time.sleep(1.5)
    configure_move(session, enabled=False)
    geometry(session, client, origin, SIZE)
    time.sleep(.6)
    configure_move(session, None)
    movement_selection = require_package_selection(
        session, manifest, 'move', SWARM_OPTIONS, None, builtin=True)
    profile(session, 'start')
    with held_move(session, 'package-move', origin, extent) as (pointer, move_peer, trace):
        before = active(session, 'package-move-before-resize', background, 'swarm', scale)
        # Begin with a translated device-aligned resize, then keep the same
        # owner through a genuinely fractional source extent and every scale.
        held_geometry(session, client, TARGET, RESIZED, trace)
        after = active(session, 'package-move-after-resize', background, 'swarm', scale)
        current = session.lookup(IDENT)
        require(current and current['address'] == client['address'], 'resize fixture disappeared')
        held_geometry(session, client, tuple(current['at']), FRACTIONAL_SIZE, trace)
        fractional_sample = active(session, 'package-move-fractional-source-extent',
                                   background, 'swarm', scale)
        scaled_extent = tuple(value * scale for value in FRACTIONAL_SIZE)
        fractional_axes = [axis for axis, value in zip(('width', 'height'), scaled_extent)
                           if value != round(value)]
        require(fractional_sample['geometry']['size'] == FRACTIONAL_SIZE,
                ('fractional source extent was not retained', fractional_sample))
        if scale in (.75, 1.25, 1.5):
            require(fractional_axes == ['width', 'height'],
                    ('expected both device capture extents to be fractional', scale, scaled_extent))
        scale_rows, current = active_scale_cycle(
            session, pointer, client, scale, output_size)
        held_geometry(session, client, tuple(current['at']), SMALLER, trace)
        resize_sample = active(session, 'package-move-resize-only', background, 'swarm', scale)
        pointer.button(False)
    time.sleep(2)
    settled = session.snap('package-resized-settled')
    time.sleep(.15)
    repeat = session.snap('package-resized-settled-repeat')
    require(not ImageChops.difference(settled, repeat).getbbox(), 'package Move handoff did not settle')
    move_report = profile(session, 'stop')
    evidence.save(session.out / 'package-move-profile.json', move_report)
    rows = [row for row in move_report.get('styles', []) if row.get('domain') == 'window'
            and row.get('drawn_frames', 0)]
    require(rows and all(row['style'] == 'swarm' for row in rows),
            ('public builtin Swarm Move route was substituted', rows))

    configure_move(session, enabled=False)
    time.sleep(.2)
    reference = session.snap('package-flat-reference')
    require(not ImageChops.difference(settled, reference).getbbox(),
            'settled package frame differs from the same flat resized client')

    # Interrupt another active Move with Close after changing the source extent.
    geometry(session, client, origin, SIZE)
    time.sleep(.6)
    configure_events(session, None, 'move')
    close_selection = require_package_selection(
        session, manifest, 'close', SWARM_OPTIONS, DURATION_MS, builtin=True)
    close_selection['move'] = require_package_selection(
        session, manifest, 'move', SWARM_OPTIONS, None, builtin=True)
    profile(session, 'start')
    with held_move(session, 'package-close', origin, extent) as (pointer, close_peer, trace):
        close_before = active(session, 'package-close-before-resize', background, 'swarm', scale)
        held_geometry(session, client, TARGET, FRACTIONAL_SIZE, trace)
        close_after = active(session, 'package-close-after-resize', background, 'swarm', scale)
        close_device_extent = tuple(value * scale for value in close_after['geometry']['size'])
        if scale == 1.25:
            require(all(value != round(value) for value in close_device_extent),
                    ('Close did not retain fractional device extents', close_device_extent))
        trace.append(dict(kind='close', mono_ns=time.monotonic_ns()))
        session.close(IDENT)
    samples = []
    started = time.monotonic()
    box = tuple(round(value * scale) for value in
                (TARGET[0] - 2, TARGET[1] - 2, TARGET[0] + FRACTIONAL_SIZE[0] + 2, TARGET[1] + FRACTIONAL_SIZE[1] + 2))
    for index, offset in enumerate((.12, .30, .55, .81, 1.08), 1):
        time.sleep(max(0, started + offset - time.monotonic()))
        samples.append(changed_pixels_outside(
            session.snap(f'package-close-{index:02d}'), background, box))
    time.sleep(max(0, started + 1.7 - time.monotonic()))
    exact(session, 'package-close-erased', background)
    close_report = profile(session, 'stop')
    evidence.save(session.out / 'package-close-profile.json', close_report)
    close_draws = count_frames(close_report, 'close', 'swarm')
    require(close_draws > 4 and max(samples) > 10 and
            count_frames(close_report, 'close', 'shader') == 0,
            ('public builtin Swarm Close route or dispersal missing', close_draws, samples, close_report))
    with session.instance_log.open() as stream:
        stream.seek(log_start)
        fallback = [line.rstrip() for line in stream if '[hyprimate]' in line.lower() and
                    ('fallback' in line.lower() or 'denied' in line.lower())]
    require(not fallback, ('unexpected package fallback or denial', fallback))
    observations['package'] = dict(
        scale=scale, output_geometry=monitor, logical_pointer_extent=extent,
        package_move_selection=movement_selection, package_close_selection=close_selection,
        resting_resize=dict(geometry=dict(at=resting_geometry['at'], size=resting_geometry['size']),
                            move_draws=resting_draws, classification='bottom-right pure Resize, no Move spawn'),
        left_top_anchored_resize=dict(owner_address=anchored['address'],
                                      origin=anchor_origin, geometry=dict(at=anchored['at'], size=anchored['size']),
                                      move_draws=anchor_draws - anchor_before_draws, sample=anchor_sample),
        move_peer=move_peer, close_peer=close_peer, move_before_resize=before,
        move_after_resize=after,
        fractional_source_extent=dict(logical_size=FRACTIONAL_SIZE, scale=scale,
                                      device_extent=scaled_extent, fractional_axes=fractional_axes,
                                      sample=fractional_sample),
        active_same_window_scale_changes=scale_rows, move_resize_only=resize_sample,
        close_before_resize=close_before, close_after_resize=close_after,
        close_device_extent=close_device_extent,
        close_draws=close_draws, close_outside_pixels=samples,
        exact_flat_handoff=True, exact_wallpaper_erase=True, fallback_lines=fallback)
    observations['package']['monitor_crossing'] = monitor_crossing(
        session, manifest, scale, output_size)
    return dict(output=monitor, backend=session.route, observations=observations,
                scope='Public built-in Swarm pure Resize classification, anchored Resize-to-Move, fractional active MoveResize, same-window live scale changes, retained Close, and required cross-output erasure; manifest is audited but not selected; screenshots are not presentation timing.')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('output', type=Path)
    parser.add_argument('--plugin', type=Path, required=True)
    parser.add_argument('--render-node', type=Path,
                        help='override the active compositor GPU DRM render node')
    parser.add_argument('--package', type=Path, required=True, help='ordinary Swarm effect.json')
    parser.add_argument('--scale', type=float, choices=(.75, 1, 1.25, 1.5), default=1)
    parser.add_argument('--output-size', type=int, nargs=2, metavar=('W', 'H'))
    parser.add_argument('--es30', action='store_true')
    args = parser.parse_args()
    plugin = args.plugin.resolve(strict=True)
    node = evidence.resolve_render_node(args.render_node)
    manifest = args.package.resolve(strict=True)
    require(node.is_char_device(), 'expected a DRM render character device')
    package = package_artifacts(manifest)
    output = args.output.resolve()
    result = evidence.session_run(
        output, plugin, node, 'native',
        lambda session: verify(session, manifest, args.scale,
                               tuple(args.output_size) if args.output_size else None),
        compute=False, es30=args.es30,
        parent_mode=tuple(args.output_size) if args.output_size else (1920, 1440))
    result['plugin_sha256'] = evidence.construction.digest(plugin)
    result['package'] = package
    evidence.save(output / 'observations.json', result)
    print(f'Swarm resize evidence written to {output}', flush=True)


if __name__ == '__main__':
    main()

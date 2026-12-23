#!/usr/bin/env python3
"""Capture strict public-Swarm package Open evidence in private Hyprland.

Screenshots witness visible ownership and handoff; their timestamps are the
time a capture request completed, not compositor presentation or scanout.
"""
import argparse
import os
import json
from pathlib import Path
import re
import subprocess
import time

from PIL import Image, ImageChops

import compute_evidence as evidence
from cube_package_evidence import configure, difference

IDENT = 'swarm-open-reference'
SIZE = (440, 300)
ORIGIN = (96, 96)
DURATION_MS = 1400
SAMPLE_OFFSETS = (.12, .32, .58, .88, 1.18)
SETTLE_AT = 1.9

# The package manifest receives these as event parameters. The style settings
# remain public Swarm options; the external package is selected per event.
SWARM_OPTIONS = {
    'count': 250,
    'speed': 1400,
    'stagger': 0.6,
    'cohesion': 0.5,
    'separation': 0.5,
    'settling': 0.5,
    'wander': 0.5,
    'variation': 0.5,
    'responsiveness': 0.5,
}


def save(path, value):
    path.write_text(json.dumps(value, indent=2, sort_keys=True) + '\n')


def require(condition, detail):
    if not condition:
        raise RuntimeError(detail)


def package_artifacts(manifest, required_events=('open', 'close', 'move')):
    original = Path(manifest).expanduser().absolute()
    require(not original.is_symlink(), ('Swarm manifest must not be a symlink', str(original)))
    manifest = original.resolve(strict=True)
    root = manifest.parent
    require(manifest.is_file(), ('Swarm manifest must be a regular file', str(manifest)))
    description = json.loads(manifest.read_text())
    require(description.get('version') == 2 and description.get('wasm', {}).get('path') == 'simulation.wasm',
            ('not the ordinary Swarm package manifest', str(manifest), description.get('version'),
             description.get('wasm')))
    require(set(required_events) <= set(description.get('events', ())),
            ('Swarm package is missing requested event(s)', required_events, description.get('events')))
    files = sorted(root.rglob('*'))
    require(not any(path.is_symlink() for path in files),
            ('Swarm package contains a symlink', [str(path) for path in files if path.is_symlink()]))
    assets = {str(path.relative_to(root)): evidence.construction.digest(path)
              for path in files if path.is_file()}
    require({'effect.json', 'simulation.wasm', 'atlas.png'} <= set(assets),
            ('Swarm package omitted a runtime asset', sorted(assets)))
    return dict(manifest=str(manifest), manifest_sha256=assets['effect.json'],
                package_artifacts=assets, description=description)


def option_value(session, name):
    raw = json.loads(session.hc('getoption', '-j', name))
    for key in ('str', 'int', 'float', 'bool'):
        if key in raw:
            return raw[key]
    raise RuntimeError(('Hyprland option has no typed value', name, raw))


def require_package_selection(session, manifest, event, parameters, duration_ms, *, builtin=False):
    manifest = Path(manifest).resolve(strict=True)
    assets = package_artifacts(manifest, (event,))
    style = option_value(session, 'plugin:hyprimate:window:style')
    effect = option_value(session, f'plugin:hyprimate:window:{event}:effect')
    enabled_option = 'movement:enabled' if event == 'move' else f'{event}:enabled'
    enabled = option_value(session, 'plugin:hyprimate:window:' + enabled_option)
    duration = option_value(session, f'plugin:hyprimate:window:{event}:effect_duration')
    encoded = option_value(session, f'plugin:hyprimate:window:{event}:effect_parameters')
    try:
        applied_parameters = json.loads(encoded)
    except (TypeError, json.JSONDecodeError) as error:
        raise RuntimeError((event, 'event parameters are not a JSON object', encoded)) from error
    if builtin:
        require(style == 'swarm' and effect == '' and enabled in (True, 1),
                (event, 'public built-in Swarm selection did not stick', style, effect, enabled))
        require(float(duration) == 0 and applied_parameters == {},
                (event, 'built-in Swarm must leave generic shader duration/parameters at baseline', duration, applied_parameters))
        native_duration = None
        if event == 'move':
            require(duration_ms is None,
                    ('native Swarm Move has no fixed duration; pass None', duration_ms))
            native_duration_semantics = 'indefinite; guest-controlled settling'
        else:
            require(duration_ms is not None,
                    (event, 'native Swarm Open/Close requires an explicit native duration'))
            native_duration = option_value(session, f'plugin:hyprimate:window:{event}:options:swarm:duration')
            require(float(native_duration) == float(duration_ms) and
                    (float(native_duration) in (-1, 0) or float(native_duration) > 0),
                    (event, 'native Swarm duration selection did not stick', native_duration, duration_ms))
            native_duration_semantics = 'disabled' if float(native_duration) == 0 else (
                'natural' if float(native_duration) == -1 else 'fixed')
        native_options = {}
        for name, expected in parameters.items():
            alias = 'agility' if name == 'responsiveness' else name
            actual = option_value(session, 'plugin:hyprimate:window:options:swarm:' + alias)
            require(float(actual) == float(expected),
                    (event, 'native Swarm style option did not stick', alias, actual, expected))
            native_options[alias] = actual
        selection = dict(style=style, event=event, effect=effect, enabled=enabled,
                         effect_duration_ms=duration, effect_parameters=applied_parameters,
                         native_swarm_options=native_options, package=assets, builtin=True)
        if native_duration is not None:
            selection['native_swarm_duration_ms'] = native_duration
        selection['native_swarm_duration_semantics'] = native_duration_semantics
        return selection
    require(style == 'swarm' and effect == str(manifest) and enabled in (True, 1),
            (event, 'public Swarm package selection did not stick', style, effect, enabled))
    require(float(duration) == float(duration_ms),
            (event, 'package event duration did not stick', duration, duration_ms))
    require(applied_parameters == parameters,
            (event, 'package event parameters did not stick', applied_parameters, parameters))
    log = session.instance_log.read_text(errors='replace')
    errors = [line.rstrip() for line in log.splitlines() if str(manifest) in line and
              re.search(r'(?:failed|error|denied|fallback)', line, re.IGNORECASE)]
    require(not errors, (event, 'selected package emitted an error/fallback receipt', errors))
    return dict(style=style, event=event, effect=effect, enabled=enabled,
                effect_duration_ms=duration, effect_parameters=applied_parameters,
                package=assets, builtin=False)


def configure_builtin_open(session, parameters, duration_ms):
    native = dict(parameters)
    if "responsiveness" in native:
        native["agility"] = native.pop("responsiveness")
    encoded = ",".join(key + "=" + json.dumps(value) for key, value in native.items())
    duration = json.dumps(duration_ms)
    configure(session, 'workspace={enabled=false},window={enabled=true,style="swarm",options={swarm={sprite="spider",' + encoded + ' }},'
              'movement={enabled=false},open={enabled=true,effect="",effect_duration=0,effect_parameters="{}",options={swarm={duration=' + duration + '}}},'
              'close={enabled=false,effect=""},move={effect=""},resize={effect=""}}')


def fixture_geometry(session, scale, size, titles, output_size=None):
    # 1280 / .75 and 1280 / 1.5 are nonintegral logical widths,
    # which Hyprland rejects. Keep both axes integral at those scales.
    width, height = output_size or ((1284, 960) if scale in (.75, 1.5) else (1280, 960))
    session.hc('eval', 'hl.monitor({output=' + json.dumps(session.output) +
               f',mode="{width}x{height}@60",position="0x0",scale={scale}}})')
    monitor = evidence.until(lambda: (m := session.monitor()) and abs(m['scale'] - scale) < .001 and m,
                             session.hypr)
    if (monitor['width'], monitor['height'], monitor['transform']) != (width, height, 0):
        raise RuntimeError(('unexpected output', monitor))
    def physical_snap(name):
        path = session.out / (name + '.png')
        subprocess.run(['grim', '-l', '1', '-s', str(scale), '-o', session.output, path],
                       env=session.env, check=True, timeout=10)
        with Image.open(path) as image:
            return image.convert('RGB')

    session.snap = physical_snap
    home = (98, 98) if scale in (.75, 1.25) else ORIGIN
    edges = (home[0] - 2, home[1] - 2, home[0] + size[0] + 2, home[1] + size[1] + 2)
    if any(value * scale != round(value * scale) for value in edges):
        raise ValueError(('full capture must be device aligned', home, size, scale, edges))
    if home != ORIGIN:
        session.hc('eval', 'hl.window_rule({name="swarm-capture-alignment",match={title=' +
                   json.dumps('^PaperEvidence-(' + '|'.join(titles) + ')$') +
                   f'}},move="{home[0]} {home[1]}"}})')
    return monitor, home


def open_fixture(session, ident, size):
    session.send('open', ident, width=size[0], height=size[1], construction='light', image=True)
    return evidence.until(lambda: session.lookup(ident), session.scene)


def configure_mode(session, manifest):
    parameters = json.dumps(json.dumps(SWARM_OPTIONS))
    configure(session, 'workspace={enabled=false},window={enabled=true,style="swarm",'
              'movement={enabled=false},close={enabled=false},'
              'move={effect="",effect_duration=0},resize={effect="",effect_duration=0},'
              'options={swarm={sprite="spider",count=250,speed=1400,stagger=0.6,cohesion=0.5,'
              'separation=0.5,agility=0.5,settling=0.5,wander=0.5,variation=0.5}},'
              'open={enabled=true,effect=' + json.dumps(str(manifest)) +
              ',effect_duration=' + str(DURATION_MS) + ',effect_parameters=' + parameters +
              ',options={swarm={duration=' + str(DURATION_MS) + '}}}}')
    session.hc('eval', 'hl.animation({leaf="windowsMove",enabled=false})')
    return 'shader'

def changed_pixels_outside(image, background, source_box, threshold=18):
    """Count changed physical pixels outside the original client bounds."""
    delta = ImageChops.difference(image, background).convert('RGB')
    red, green, blue = delta.split()
    maximum = ImageChops.lighter(ImageChops.lighter(red, green), blue)
    maximum.paste(0, source_box)
    return sum(maximum.histogram()[threshold:])


def stable_wallpaper(session):
    previous = None

    def settled():
        nonlocal previous
        current = session.snap('swarm-background-probe')
        width, height = current.size
        colorful_corners = all(max(pixel) != min(pixel) for pixel in (
            current.getpixel((0, 0)), current.getpixel((width - 1, 0)),
            current.getpixel((0, height - 1)), current.getpixel((width - 1, height - 1))))
        stable = previous is not None and difference(current, previous) == 0
        previous = current
        return current if colorful_corners and stable else None

    return evidence.until(settled, session.hypr)


def profile_open(session, background, source, home, size, scale):
    source_box = tuple(round(value * scale) for value in
                       (home[0] - 2, home[1] - 2, home[0] + size[0] + 2, home[1] + size[1] + 2))
    session.hc('hyprimate:profile', 'start')
    request_ns = time.monotonic_ns()
    open_fixture(session, IDENT, size)

    samples = []
    for index, offset in enumerate(SAMPLE_OFFSETS, 1):
        time.sleep(max(0, request_ns / 1e9 + offset - time.monotonic()))
        frame = session.snap(f'package-open-phase-{index:02d}')
        captured_ns = time.monotonic_ns()
        outside = changed_pixels_outside(frame, background, source_box)
        samples.append({
            'phase': index,
            'requested_offset_s': offset,
            'capture_completed_monotonic_ns': captured_ns,
            'request_to_capture_completion_ms': (captured_ns - request_ns) / 1e6,
            'changed_pixels_outside_original_source': outside,
        })
    time.sleep(max(0, request_ns / 1e9 + SETTLE_AT - time.monotonic()))
    endpoint = session.snap('package-open-settled')
    client = session.lookup(IDENT)
    actual_geometry = {'at': client['at'], 'size': client['size']} if client else None
    if not client or tuple(client['at']) != home or tuple(client['size']) != size:
        raise RuntimeError(('package', 'client capture/goal placement mismatch', actual_geometry))
    report = json.loads(session.hc('hyprimate:profile', 'stop'))
    evidence.save(session.out / 'package-open-profile.json', report)

    drawn = sum(row.get('drawn_frames', 0) for row in report.get('styles', [])
                if row.get('domain') == 'window' and row.get('style') == 'shader'
                and row.get('operation') in ('open', 'shared'))
    foreign_draws = [row for row in report.get('styles', [])
                     if row.get('domain') == 'window' and row.get('style') != 'shader'
                     and row.get('drawn_frames', 0) > 0]
    settled_difference = difference(endpoint, source)
    first_visible = next((sample for sample in samples
                          if sample['changed_pixels_outside_original_source'] > 0), None)
    result = {
        'mode': 'package',
        'route': 'shader',
        'drawn_open_frames': drawn,
        'foreign_window_draws': foreign_draws,
        'request_to_capture_samples': samples,
        'request_to_first_observed_visible_effect': first_visible,
        'first_visible_metric': 'request-to-first screenshot containing changed pixels outside the source; capture completion timestamp, not display presentation/scanout',
        'settled_endpoint_mean_rgb_difference': settled_difference,
        'exact_settled_endpoint': ImageChops.difference(endpoint, source).getbbox() is None,
        'source_geometry': actual_geometry,
        'profile': 'package-open-profile.json',
        'seed': {'status': 'unmatched and uncontrolled',
                 'reason': 'production seeds initialize from std::random_device; no replay-seed test hook is present.'},
        'backend': session.route,
    }
    save(session.out / 'package-open.json', result)

    require(drawn >= 4 and not foreign_draws,
            ('package Open route evidence missing or substituted', drawn, foreign_draws))
    require(settled_difference == 0 and result['exact_settled_endpoint'] is True,
            ('settled endpoint differs from original flat client', settled_difference))
    require(first_visible is not None and any(sample['changed_pixels_outside_original_source'] > 0
                                               for sample in samples[1:-1]),
            ('no intermediate package pixels observed outside source bounds', samples))
    return result


def builtin_sprite_controls(session, background, flat_source, home, size, scale):
    sprite_root = Path(__file__).resolve().parents[2] / 'src/window/swarm/sprites'
    spider = (sprite_root / 'spider.png').resolve(strict=True)
    sprites = (('default', 'spider'), ('bird', 'bird'), ('cat', 'cat'),
               ('custom', str(spider)))
    source_box = tuple(round(value * scale) for value in
                       (home[0] - 2, home[1] - 2, home[0] + size[0] + 2, home[1] + size[1] + 2))
    observations = {}
    for label, sprite in sprites:
        sprite_asset = Path(sprite) if Path(sprite).is_absolute() else sprite_root / (sprite + '.png')
        sprite_asset = sprite_asset.resolve(strict=True)
        sprite_sha256 = evidence.construction.digest(sprite_asset)
        options = ('sprite=' + json.dumps(sprite) + ',count=250,speed=1400,stagger=0.6,'
                   'cohesion=0.5,separation=0.5,agility=0.5,settling=0.5,wander=0.5,variation=0.5')
        configure(session, 'workspace={enabled=false},window={enabled=true,style="swarm",'
                  'options={swarm={' + options + '}},movement={enabled=false},'
                  'open={enabled=true,effect="",effect_duration=0,effect_parameters="{}",'
                  'options={swarm={duration=-1}}},close={enabled=false,effect=""},'
                  'move={effect=""},resize={effect=""}}')
        require(option_value(session, 'plugin:hyprimate:window:style') == 'swarm',
                (label, 'public built-in Swarm style was not selected'))
        require(option_value(session, 'plugin:hyprimate:window:options:swarm:sprite') == sprite and
                float(option_value(session, 'plugin:hyprimate:window:open:options:swarm:duration')) == -1,
                (label, 'sprite or natural duration option did not inherit', sprite))
        require(option_value(session, 'plugin:hyprimate:window:open:effect') == '' and
                float(option_value(session, 'plugin:hyprimate:window:open:effect_duration')) == 0,
                (label, 'built-in control unexpectedly selected an external effect'))
        log_start = session.instance_log.stat().st_size
        request_ns = time.monotonic_ns()
        session.hc('hyprimate:profile', 'start')
        open_fixture(session, IDENT, size)
        samples = []
        for index, offset in enumerate(SAMPLE_OFFSETS, 1):
            time.sleep(max(0, request_ns / 1e9 + offset - time.monotonic()))
            frame = session.snap(f'builtin-{label}-phase-{index:02d}')
            capture_ns = time.monotonic_ns()
            samples.append(dict(requested_offset_s=offset, capture_completed_monotonic_ns=capture_ns,
                                request_to_capture_completion_ms=(capture_ns - request_ns) / 1e6,
                                changed_pixels_outside_source=changed_pixels_outside(
                                    frame, background, source_box)))
        time.sleep(max(0, request_ns / 1e9 + SETTLE_AT - time.monotonic()))
        endpoint = session.snap(f'builtin-{label}-settled')
        report = json.loads(session.hc('hyprimate:profile', 'stop'))
        builtin_draws = sum(row.get('drawn_frames', 0) for row in report.get('styles', [])
                           if row.get('domain') == 'window' and row.get('style') == 'swarm'
                           and row.get('operation') in ('open', 'shared'))
        external_draws = sum(row.get('drawn_frames', 0) for row in report.get('styles', [])
                             if row.get('domain') == 'window' and row.get('style') == 'shader')
        with session.instance_log.open(errors='replace') as stream:
            stream.seek(log_start)
            fallback = [line.rstrip() for line in stream if 'using native fallback' in line]
        visible_samples = [sample for sample in samples if sample['changed_pixels_outside_source'] > 0]
        require(builtin_draws > 0 and external_draws == 0 and visible_samples,
                (label, 'built-in Swarm route/visibility missing', builtin_draws, external_draws, samples))
        require(ImageChops.difference(endpoint, flat_source).getbbox() is None,
                (label, 'natural-duration built-in endpoint differs from flat client'))
        require(not fallback, (label, 'unexpected fallback in built-in Swarm control', fallback))
        session.close(IDENT)
        evidence.until(lambda: not session.lookup(IDENT), session.hypr)
        evidence.until(lambda: (frame := session.snap(f'builtin-{label}-erased')) and
                       ImageChops.difference(frame, background).getbbox() is None, session.hypr)
        result = dict(sprite=sprite, sprite_mode=label, sprite_asset=str(sprite_asset),
                      sprite_sha256=sprite_sha256, builtin_swarm_draws=builtin_draws,
                      external_effect_draws=external_draws, requested_monotonic_ns=request_ns,
                      request_to_capture_samples=samples,
                      request_to_first_visible_capture=visible_samples[0] if visible_samples else None,
                      first_visible_metric='first sampled output screenshot with changed pixels outside the source; not presentation/scanout',
                      natural_duration_ms=-1, exact_flat_endpoint=True, exact_wallpaper_erase=True,
                      fallback_lines=fallback)
        save(session.out / f'builtin-{label}.json', result)
        observations[label] = result
    configure(session, 'workspace={enabled=false},window={enabled=true,style="swarm",'
              'movement={enabled=false},open={enabled=true,effect="",effect_duration=0,'
              'options={swarm={duration=0}}},close={enabled=false,effect=""},'
              'move={effect=""},resize={effect=""}}')
    session.hc('hyprimate:profile', 'start')
    open_fixture(session, IDENT, size)
    evidence.until(lambda: ImageChops.difference(session.snap('builtin-zero-disabled'),
                                                flat_source).getbbox() is None, session.hypr)
    report = json.loads(session.hc('hyprimate:profile', 'stop'))
    draws = [row for row in report.get('styles', [])
             if row.get('domain') == 'window' and row.get('drawn_frames', 0) > 0]
    require(not draws, ('zero-duration Swarm must not draw an effect', draws))
    session.close(IDENT)
    evidence.until(lambda: not session.lookup(IDENT), session.hypr)
    evidence.until(lambda: ImageChops.difference(session.snap('builtin-zero-erased'),
                                                background).getbbox() is None, session.hypr)
    observations['zero-disabled'] = dict(duration_ms=0, window_effect_draws=draws,
                                        exact_flat_endpoint=True, exact_wallpaper_erase=True)
    save(session.out / 'builtin-zero-disabled.json', observations['zero-disabled'])
    return observations


def reload_fresh_owner(session, manifest, background, flat_source, home, size, scale):
    source_box = tuple(round(value * scale) for value in
                       (home[0] - 2, home[1] - 2, home[0] + size[0] + 2, home[1] + size[1] + 2))
    log_start = session.instance_log.stat().st_size
    configure_builtin_open(session, SWARM_OPTIONS, DURATION_MS)
    first_selection = require_package_selection(session, manifest, 'open', SWARM_OPTIONS, DURATION_MS, builtin=True)
    session.hc('hyprimate:profile', 'start')
    first_request = time.monotonic_ns()
    open_fixture(session, IDENT, size)

    def active_owner():
        report = json.loads(session.hc('hyprimate:profile', 'report'))
        draws = sum(row.get('drawn_frames', 0) for row in report.get('styles', [])
                    if row.get('domain') == 'window' and row.get('style') == 'swarm'
                    and row.get('operation') in ('open', 'shared'))
        shader_draws = sum(row.get('drawn_frames', 0) for row in report.get('styles', [])
                           if row.get('domain') == 'window' and row.get('style') == 'shader')
        frame = session.snap('active-package-before-unload')
        outside = changed_pixels_outside(frame, background, source_box)
        return dict(draws=draws, external_shader_draws=shader_draws,
                    outside_source_pixels=outside) if draws > 2 and outside > 0 and shader_draws == 0 else None

    active = evidence.until(active_owner, session.hypr)
    session.unload_plugin()
    evidence.until(lambda: (frame := session.snap('package-unload-flat-handoff'))
                   if ImageChops.difference(frame, flat_source).getbbox() is None else None, session.hypr)
    session.close(IDENT)
    evidence.until(lambda: not session.lookup(IDENT), session.hypr)
    evidence.until(lambda: (frame := session.snap('package-unload-erased')) and
                   ImageChops.difference(frame, background).getbbox() is None, session.hypr)
    reload_status = session.hc('plugin', 'load', str(session.plugin))
    require(reload_status == 'ok', ('plugin reload did not succeed', reload_status))
    session.plugin_loaded = True
    configure_builtin_open(session, SWARM_OPTIONS, DURATION_MS)
    fresh_selection = require_package_selection(session, manifest, 'open', SWARM_OPTIONS, DURATION_MS, builtin=True)
    session.hc('hyprimate:profile', 'start')
    fresh_request = time.monotonic_ns()
    open_fixture(session, IDENT, size)
    fresh = evidence.until(active_owner, session.hypr)
    time.sleep(max(0, fresh_request / 1e9 + SETTLE_AT - time.monotonic()))
    endpoint = session.snap('fresh-owner-after-reload-settled')
    report = json.loads(session.hc('hyprimate:profile', 'stop'))
    fresh_draws = sum(row.get('drawn_frames', 0) for row in report.get('styles', [])
                      if row.get('domain') == 'window' and row.get('style') == 'swarm'
                      and row.get('operation') in ('open', 'shared'))
    fresh_shader_draws = sum(row.get('drawn_frames', 0) for row in report.get('styles', [])
                             if row.get('domain') == 'window' and row.get('style') == 'shader')
    require(fresh_draws > 0 and fresh_shader_draws == 0 and
            ImageChops.difference(endpoint, flat_source).getbbox() is None,
            ('fresh built-in Swarm owner did not render/settle', fresh_draws, fresh_shader_draws))
    session.close(IDENT)
    evidence.until(lambda: not session.lookup(IDENT), session.hypr)
    evidence.until(lambda: (frame := session.snap('fresh-owner-after-reload-erased')) and
                   ImageChops.difference(frame, background).getbbox() is None, session.hypr)
    with session.instance_log.open(errors='replace') as stream:
        stream.seek(log_start)
        fallback = [line.rstrip() for line in stream if 'using native fallback' in line]
    require(not fallback, ('package reload path fell back', fallback))
    return dict(first_selection=first_selection, fresh_selection=fresh_selection,
                active_owner_before_unload=active, unload_request_monotonic_ns=first_request,
                flat_handoff=True, plugin_reload_status=reload_status,
                fresh_owner_after_reload=dict(draws=fresh_draws,
                    outside_source_pixels=fresh['outside_source_pixels'], request_monotonic_ns=fresh_request),
                exact_flat_endpoint=True, exact_wallpaper_erase=True, fallback_lines=fallback,
                context_recreation='plugin unload/reattach only; no compositor GL context loss was injected')


def trap_observe_module(module: bytes) -> bytes:
    """Replace only the exported observe body with a deterministic Wasm trap."""
    def read_uleb(data, offset):
        value = shift = 0
        while True:
            require(offset < len(data), 'truncated Wasm unsigned LEB128')
            byte = data[offset]
            offset += 1
            value |= (byte & 0x7f) << shift
            if not byte & 0x80:
                return value, offset
            shift += 7
            require(shift < 35, 'unsupported oversized Wasm unsigned LEB128')

    def uleb(value):
        encoded = bytearray()
        while value >= 0x80:
            encoded.append((value & 0x7f) | 0x80)
            value >>= 7
        encoded.append(value)
        return bytes(encoded)

    require(module[:8] == b'\x00asm\x01\x00\x00\x00', 'unsupported Wasm module header')
    sections = []
    offset = 8
    imports = functions = observe_index = None
    while offset < len(module):
        start = offset
        section_id = module[offset]
        offset += 1
        length, payload_start = read_uleb(module, offset)
        end = payload_start + length
        require(end <= len(module), 'truncated Wasm section')
        payload = module[payload_start:end]
        sections.append((section_id, module[start:payload_start], payload))
        if section_id == 2:
            count, pos = read_uleb(payload, 0)
            for _ in range(count):
                name_len, pos = read_uleb(payload, pos)
                require(pos + name_len <= len(payload), 'truncated Wasm import name')
                pos += name_len
                name_len, pos = read_uleb(payload, pos)
                require(pos + name_len < len(payload), 'truncated Wasm import name')
                pos += name_len
                kind = payload[pos]
                pos += 1
                require(kind == 0, 'Swarm trap helper only supports function imports')
                _, pos = read_uleb(payload, pos)
            require(pos == len(payload), 'unsupported trailing Wasm import data')
            imports = count
        elif section_id == 3:
            count, pos = read_uleb(payload, 0)
            for _ in range(count):
                _, pos = read_uleb(payload, pos)
            require(pos == len(payload), 'unsupported Wasm function section data')
            functions = count
        elif section_id == 7:
            count, pos = read_uleb(payload, 0)
            for _ in range(count):
                name_len, pos = read_uleb(payload, pos)
                require(pos + name_len + 1 <= len(payload), 'truncated Wasm export')
                name = payload[pos:pos + name_len]
                pos += name_len
                kind = payload[pos]
                pos += 1
                index, pos = read_uleb(payload, pos)
                if name == b'observe':
                    require(kind == 0 and observe_index is None, 'observe export is not a unique function')
                    observe_index = index
            require(pos == len(payload), 'unsupported trailing Wasm export data')
        offset = end
    require(offset == len(module) and imports is not None and functions is not None and
            observe_index is not None, 'Swarm Wasm is missing required function sections/export')
    function_ordinal = observe_index - imports
    require(0 <= function_ordinal < functions, 'observe export index is outside Swarm functions')
    code_seen = False
    rebuilt = bytearray(module[:8])
    for section_id, header, payload in sections:
        if section_id != 10:
            rebuilt.extend(header)
            rebuilt.extend(payload)
            continue
        require(not code_seen, 'duplicate Wasm code section')
        code_seen = True
        count, pos = read_uleb(payload, 0)
        require(count == functions, 'Wasm function/code section count mismatch')
        bodies = []
        for index in range(count):
            body_len, pos = read_uleb(payload, pos)
            require(pos + body_len <= len(payload), 'truncated Wasm function body')
            body = payload[pos:pos + body_len]
            pos += body_len
            bodies.append(b'\x00\x00\x0b' if index == function_ordinal else body)
        require(pos == len(payload), 'unsupported trailing Wasm code data')
        new_payload = uleb(count) + b''.join(uleb(len(body)) + body for body in bodies)
        rebuilt.extend(bytes((section_id,)) + uleb(len(new_payload)) + new_payload)
    require(code_seen, 'Swarm Wasm has no code section')
    return bytes(rebuilt)


def private_artifact_faults(session, selected_manifest, root, background, source, home, size, scale):
    root = Path(root).resolve(strict=True)
    manifest, wasm = root / 'effect.json', root / 'simulation.wasm'
    selected_manifest = Path(selected_manifest).resolve(strict=True)
    require(selected_manifest == manifest.resolve(strict=True),
            ('fault injection must target the selected private installed package',
             selected_manifest, manifest))
    for path in (manifest, wasm):
        require(not path.is_symlink() and path.resolve(strict=True).parent == root,
                ('unsafe private artifact', str(path)))
    original_manifest, original_wasm = manifest.read_bytes(), wasm.read_bytes()
    original_manifest_sha = evidence.construction.digest(manifest)
    original_wasm_sha = evidence.construction.digest(wasm)
    trap = root / 'simulation-trap.wasm'
    require(not trap.exists() and not trap.is_symlink(),
            'refusing to overwrite private trap artifact')
    box = tuple(round(v * scale) for v in
                (home[0] - 2, home[1] - 2, home[0] + size[0] + 2, home[1] + size[1] + 2))
    source_crop = tuple(round(v * scale) for v in
                        (home[0], home[1], home[0] + size[0], home[1] + size[1]))

    def reload_plugin():
        session.unload_plugin()
        status = session.hc('plugin', 'load', str(session.plugin))
        require(status == 'ok', ('plugin reload failed during artifact fault case', status))
        session.plugin_loaded = True
        return status

    def public_config():
        configure(session, 'workspace={enabled=false},window={enabled=true,style="swarm",'
                  'movement={enabled=false},open={enabled=true,effect="",effect_duration=1400,'
                  'effect_parameters="{}",options={swarm={duration=1400}}},'
                  'close={enabled=false,effect=""},move={effect=""},resize={effect=""}}')
        require(option_value(session, 'plugin:hyprimate:window:style') == 'swarm' and
                option_value(session, 'plugin:hyprimate:window:open:effect') == '' and
                float(option_value(session, 'plugin:hyprimate:window:open:options:swarm:duration')) == 1400,
                'fault case did not use the public built-in Swarm route')

    def run_fault(label, artifact, plugin_reload_status, start):
        artifact_sha = evidence.construction.digest(artifact)
        public_config()
        session.hc('hyprimate:profile', 'start')
        fault_ident = IDENT + '-' + label
        request = time.monotonic_ns()
        client = open_fixture(session, fault_ident, size)
        require(tuple(client['at']) == home and tuple(client['size']) == size,
                (label, 'faulted package changed native client placement', client))
        time.sleep(.4)
        frame = session.snap('private-' + label)
        crop_difference = ImageChops.difference(frame.crop(source_crop), source.crop(source_crop))
        plain_source_visible = difference(frame.crop(source_crop), background.crop(source_crop)) > 1
        report = json.loads(session.hc('hyprimate:profile', 'stop'))
        draws = sum(row.get('drawn_frames', 0) for row in report.get('styles', [])
                    if row.get('domain') == 'window')
        outside = changed_pixels_outside(frame, background, box)
        session.close(fault_ident)
        evidence.until(lambda: not session.lookup(fault_ident), session.hypr)
        def erased_frame():
            current = session.snap('private-' + label + '-erased')
            return current if ImageChops.difference(current, background).getbbox() is None else None

        erased = evidence.until(erased_frame, session.hypr)
        with session.instance_log.open(errors='replace') as stream:
            stream.seek(start)
            lines = [line.rstrip() for line in stream]
        needle = str(artifact.resolve(strict=True))
        diagnostics = [line for line in lines if needle in line and
                       re.search(r'load|failed|error|trap|unreachable|observe|manifest|wasm', line, re.I)]
        require(draws == 0 and outside == 0 and crop_difference.getbbox() is None and
                plain_source_visible and diagnostics,
                (label, 'faulted Open committed/drew or obscured the plain native source',
                 draws, outside, crop_difference.getbbox(), plain_source_visible, diagnostics, lines))
        return dict(artifact=str(artifact), artifact_sha256=artifact_sha,
                    plugin_reload_status=plugin_reload_status, selected_effect=str(manifest),
                    source_window_address=client['address'], request_monotonic_ns=request,
                    window_draws=draws, outside_source_pixels=outside,
                    exact_plain_source_crop=True, plain_source_visible=True,
                    no_owner_commit='zero window draws; source crop exactly matched flat native source',
                    fallback_diagnostics=diagnostics,
                    wallpaper_mean_rgb_difference=difference(erased, background))

    try:
        wasm.write_bytes(b'not a WebAssembly module')
        load_fault_sha = evidence.construction.digest(wasm)
        require(load_fault_sha != original_wasm_sha, 'invalid Wasm fault did not mutate installed artifact')
        load_log_start = session.instance_log.stat().st_size
        load_reload_status = reload_plugin()
        load_fault = run_fault('invalid-wasm', wasm, load_reload_status, load_log_start)

        description = json.loads(original_manifest)
        require(description.get('wasm', {}).get('path') == 'simulation.wasm',
                'unexpected private Wasm resource path')
        trap.write_bytes(trap_observe_module(original_wasm))
        trap_sha = evidence.construction.digest(trap)
        require(trap_sha != original_wasm_sha, 'observe trap did not change installed-package guest bytes')
        description['wasm']['path'] = trap.name
        manifest.write_text(json.dumps(description, indent=2) + '\n')
        runtime_log_start = session.instance_log.stat().st_size
        runtime_reload_status = reload_plugin()
        runtime_fault = run_fault('observe-trap', trap, runtime_reload_status, runtime_log_start)
    finally:
        manifest.write_bytes(original_manifest)
        wasm.write_bytes(original_wasm)
        if trap.exists():
            trap.unlink()
        reload_plugin()
        public_config()
    restored_manifest_sha = evidence.construction.digest(manifest)
    restored_wasm_sha = evidence.construction.digest(wasm)
    require(restored_manifest_sha == original_manifest_sha and restored_wasm_sha == original_wasm_sha,
            ('private Swarm artifacts were not restored byte-for-byte',
             original_manifest_sha, restored_manifest_sha, original_wasm_sha, restored_wasm_sha))
    healthy_log_start = session.instance_log.stat().st_size
    session.hc('hyprimate:profile', 'start')
    request = time.monotonic_ns()
    healthy_client = open_fixture(session, IDENT, size)

    def visible():
        report = json.loads(session.hc('hyprimate:profile', 'report'))
        draws = sum(row.get('drawn_frames', 0) for row in report.get('styles', [])
                    if row.get('domain') == 'window' and row.get('style') == 'swarm')
        frame = session.snap('private-restored-public-swarm')
        outside = changed_pixels_outside(frame, background, box)
        return (draws, outside) if draws > 0 and outside > 0 else None

    healthy = evidence.until(visible, session.hypr)
    time.sleep(max(0, request / 1e9 + SETTLE_AT - time.monotonic()))
    endpoint = session.snap('private-restored-public-swarm-settled')
    report = json.loads(session.hc('hyprimate:profile', 'stop'))
    styles = report.get('styles', [])
    swarm_draws = sum(row.get('drawn_frames', 0) for row in styles
                      if row.get('domain') == 'window' and row.get('style') == 'swarm')
    shader_draws = sum(row.get('drawn_frames', 0) for row in styles
                       if row.get('domain') == 'window' and row.get('style') == 'shader')
    with session.instance_log.open(errors='replace') as stream:
        stream.seek(healthy_log_start)
        fallback = [line.rstrip() for line in stream if 'using native fallback' in line]
    require(swarm_draws > 0 and shader_draws == 0 and not fallback and
            ImageChops.difference(endpoint, source).getbbox() is None,
            ('restored public Swarm did not draw/settle cleanly', swarm_draws, shader_draws, fallback))
    session.close(IDENT)
    evidence.until(lambda: not session.lookup(IDENT), session.hypr)
    evidence.until(lambda: (frame := session.snap('private-restored-public-swarm-erased')) and
                   ImageChops.difference(frame, background).getbbox() is None, session.hypr)
    return dict(load_fault=load_fault, runtime_trap=runtime_fault,
                restored_artifact_sha256=dict(manifest=restored_manifest_sha, wasm=restored_wasm_sha),
                healthy_public_swarm=dict(window_address=healthy_client['address'], draws=swarm_draws,
                    external_shader_draws=shader_draws, visible=healthy,
                    exact_flat_endpoint=True, exact_wallpaper_erase=True))



def verify(session, manifest, scale=1, size=SIZE, output_size=None, private_root=None):
    monitor, home = fixture_geometry(session, scale, size, (IDENT,), output_size)

    session.hc('eval', 'hl.animation({leaf="windowsMove",enabled=false})')
    configure(session, 'workspace={enabled=false},window={enabled=true,style="swarm",'
              'movement={enabled=false},open={enabled=false},close={enabled=false},'
              'move={effect="",effect_duration=0},resize={effect="",effect_duration=0}}')
    background = stable_wallpaper(session)
    source_client = open_fixture(session, IDENT, size)
    geometry = {'at': source_client['at'], 'size': source_client['size']}
    require(tuple(source_client['at']) == home and tuple(source_client['size']) == size,
            ('flat source placement mismatch', geometry))
    time.sleep(.6)
    source = session.snap('flat-source-endpoint')
    require(difference(source, background) > 1, 'flat source client was not visibly captured')
    session.close(IDENT)
    require(not session.lookup(IDENT), 'flat source client did not retire before the opening trial')

    configure_mode(session, manifest)
    selection = require_package_selection(session, manifest, 'open', SWARM_OPTIONS, DURATION_MS)
    inherited_sprite = option_value(session, 'plugin:hyprimate:window:options:swarm:sprite')
    inherited_duration = option_value(session, 'plugin:hyprimate:window:open:options:swarm:duration')
    require(inherited_sprite == 'spider' and float(inherited_duration) == DURATION_MS,
            ('package Open did not inherit its public Swarm sprite/duration options',
             inherited_sprite, inherited_duration))
    selection['inherited_style_options'] = dict(sprite=inherited_sprite, open_duration_ms=inherited_duration)
    opened = profile_open(session, background, source, home, size, scale)
    session.close(IDENT)
    require(not session.lookup(IDENT), 'package fixture remained mapped after evidence capture')

    native_controls = builtin_sprite_controls(session, background, source, home, size, scale)
    reload = reload_fresh_owner(session, manifest, background, source, home, size, scale)
    log = session.instance_log.read_text(errors='replace')
    fallback_lines = [line.rstrip() for line in log.splitlines()
                      if re.search(r'\[hyprimate\].*(?:denied|fallback)', line, re.IGNORECASE)]
    require(not fallback_lines, ('Swarm package Open logged denied/fallback behavior', fallback_lines))
    private_fault = private_artifact_faults(session, manifest, private_root,
                                            background, source, home, size, scale)
    observations = dict(package_selection=selection, open=opened, builtin_sprite_controls=native_controls,
                        plugin_reload=reload, fallback_or_denied_lines=fallback_lines,
                        source_geometry=geometry, output=monitor, backend=session.route,
                        wallpaper_stable_reference='swarm-background-probe.png',
                        private_artifact_recovery=private_fault)
    save(session.out / 'observations.json', observations)
    return observations


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('output', type=Path)
    parser.add_argument('--plugin', required=True, type=Path)
    parser.add_argument('--render-node', type=Path,
                        help='override the active compositor GPU DRM render node')
    parser.add_argument('--package', required=True, type=Path,
                        help='selected private-install Swarm effect manifest (effect.json)')
    parser.add_argument('--private-package-root', type=Path, required=True,
                        help='installed package root inside the disposable private install')
    parser.add_argument('--scale', type=float, choices=(.75, 1, 1.25, 1.5), default=1)
    parser.add_argument('--size', type=int, nargs=2, metavar=('W', 'H'), default=SIZE)
    parser.add_argument('--output-size', type=int, nargs=2, metavar=('W', 'H'),
                        help='physical output mode supported by the private backend')
    parser.add_argument('--es30', action='store_true')
    args = parser.parse_args()
    if min(args.size) <= 0:
        parser.error('size must be positive')
    if args.output_size and min(args.output_size) <= 0:
        parser.error('output size must be positive')
    plugin = args.plugin.resolve(strict=True)
    node = evidence.resolve_render_node(args.render_node)
    manifest = args.package.resolve(strict=True)
    private_root = args.private_package_root.resolve(strict=True)
    if plugin.parent.name != 'build' or len(plugin.parents) < 2:
        parser.error('--plugin must be the owned private-D/build/hyprimate.so')
    private_d = plugin.parents[1]
    if (len(private_root.parents) < 4 or not private_root.is_dir() or
            private_root.name != 'wasm-swarm' or private_root.parent.name != 'shaders' or
            private_root.parent.parent.name != 'hyprimate' or
            os.path.commonpath((str(private_d), str(private_root))) != str(private_d)):
        parser.error('--private-package-root must be D-owned hyprimate/shaders/wasm-swarm')
    raw_root = args.private_package_root.absolute()
    if any(path.is_symlink() for path in (raw_root, *raw_root.parents) if path == private_d or private_d in path.parents):
        parser.error('--private-package-root must not traverse symlinks inside D')
    if manifest != (private_root / 'effect.json').resolve(strict=True):
        parser.error('--package must be the effect.json selected from --private-package-root')
    if os.path.commonpath((str(private_d), str(manifest))) != str(private_d):
        parser.error('--package must resolve inside the private D tree')
    if not node.is_char_device():
        parser.error('expected a DRM render character device')
    package = package_artifacts(manifest)
    out = args.output.resolve()
    result = evidence.session_run(
        out, plugin, node, 'native',
        lambda session: verify(session, manifest, args.scale, tuple(args.size), args.output_size, private_root),
        compute=False, es30=args.es30)
    result['plugin_sha256'] = evidence.construction.digest(plugin)
    result['package'] = package
    evidence.save(out / 'session.json', result)
    fresh_out = out / 'fresh-context'
    fresh_out.mkdir()
    fresh = evidence.session_run(
        fresh_out, plugin, node, 'native',
        lambda session: verify(session, manifest, args.scale, tuple(args.size), args.output_size),
        compute=False, es30=args.es30)
    fresh['plugin_sha256'] = evidence.construction.digest(plugin)
    fresh['package'] = package
    first_instance = json.loads((out / 'private-instance.json').read_text())
    fresh_instance = json.loads((fresh_out / 'private-instance.json').read_text())
    require(first_instance['pid'] != fresh_instance['pid'],
            ('fresh context reused the prior private compositor process',
             first_instance, fresh_instance))
    fresh['context_recreation'] = dict(kind='new private compositor process and its new GL context',
                                       first_compositor_pid=first_instance['pid'],
                                       fresh_compositor_pid=fresh_instance['pid'])
    evidence.save(fresh_out / 'session.json', fresh)
    result['fresh_context_session'] = dict(
        evidence_backend=fresh.get('evidence_backend'),
        context_recreation=fresh['context_recreation'],
        open=fresh['open'], plugin_unload_reload=fresh['plugin_reload'],
        private_artifact_recovery=result['private_artifact_recovery'],
        output=str(fresh_out))
    evidence.save(out / 'session.json', result)
    print(f'Swarm Open scoped evidence written to {out}')


if __name__ == '__main__':
    main()

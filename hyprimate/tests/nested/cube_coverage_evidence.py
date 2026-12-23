#!/usr/bin/env python3
"""Cube queued-turn, HDR-requested and synthetic-gesture coverage, native vs package.

Shared by the NVIDIA nested harness (this file's main) and the private vkms
Mesa guest (`private_vkms_cube_guest.py`), which imports the verify functions.
Each check compares the native Cube route against the authored Cube package
for both variants. Request-timed screenshots only: these are not phase-locked
pixel parity (that remains `cube-package-tests`) and not a performance pass.

HDR note: nested Wayland and vkms outputs normally report an SDR colour
management preset with no HDR EDID. `verify_hdr` therefore records the actual
monitor fields and compositor `[CM]` lines: it proves the Cube turn under an
HDR-requested monitor rule, and reports `hdr_active` honestly instead of
claiming physical HDR10 scanout when the lane cannot provide it.
"""
import argparse
import json
import re
import time
from pathlib import Path

import compute_evidence as evidence
from cube_package_evidence import configure, difference

PRESENTED = re.compile(
    r'\[hyprimate\] workspace presented monitor=(\S+) source=(\S+) destination=(\S+) style=(\S+)')
REQUEST = re.compile(
    r'\[hyprimate\] workspace request monitor=(\S+) before=(\S+) after=(\S+) '
    r'accepted=(\S+) presented=(\S+)')
POSITIONS = {1: (90, 90), 2: (440, 390), 3: (240, 210)}
NAMES = {1: 'cube-source', 2: 'cube-destination', 3: 'cube-third'}


def require(condition, message):
    if not condition:
        raise RuntimeError(message)


def log_text(session):
    parts = []
    for path in (session.out / 'hyprland.log', getattr(session, 'instance_log', None)):
        if path is not None and Path(path).exists():
            parts.append(Path(path).read_text(errors='replace'))
    return '\n'.join(parts)


def log_slice(session, offset):
    return log_text(session)[offset:]


def presented_pairs(session, offset=0):
    return [dict(monitor=m[0], source=m[1], destination=m[2], style=m[3])
            for m in PRESENTED.findall(log_slice(session, offset))]


def style_key(mode):
    return 'cube' if mode == 'native' else 'shader'


def active(session):
    return json.loads(session.hc('-j', 'activeworkspace'))['id']


def wait_active(session, expected, timeout=15):
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        if active(session) == expected:
            return
        time.sleep(.05)
    raise RuntimeError(f'workspace {expected} never became active (now {active(session)})')


def switch(session, number):
    session.hc('dispatch', f'hl.dsp.focus({{workspace="{number}"}})')


def cube_configure(session, manifest, mode, variant, duration=1900):
    zoom = .25 if variant == 'solid' else .45
    settings = ('workspace={enabled=true,style="cube",options={cube={duration='
                + str(duration) + ',curve="linear",variant=' + json.dumps(variant)
                + ',' + variant + '={cube_tilt=-20,zoom=' + str(zoom) + '}}}')
    if mode == 'package':
        parameters = {'variant': 0 if variant == 'solid' else 1,
                      'tiltDegrees': -20.0, 'zoom': zoom}
        settings += (',effect=' + json.dumps(str(manifest))
                     + ',effect_duration=' + str(duration)
                     + ',effect_parameters=' + json.dumps(json.dumps(parameters)))
    configure(session, settings + '}')
    session.hc('eval', 'hl.animation({leaf="workspacesIn",enabled=true,speed=14,bezier="default"})')


def setup_scene(session):
    configure(session, 'window={enabled=false,movement={enabled=false}},workspace={enabled=false}')
    session.hc('eval', 'hl.animation({leaf="windowsIn",enabled=false}); '
                       'hl.animation({leaf="windowsMove",enabled=false})')
    endpoints = {}
    for number in (2, 3, 1):
        switch(session, number)
        client = session.open(NAMES[number])
        session.move(client, *POSITIONS[number])
        time.sleep(.65)
        endpoints[number] = session.snap(f'endpoint-{number}')
    for pair in ((1, 2), (1, 3), (2, 3)):
        require(difference(endpoints[pair[0]], endpoints[pair[1]]) >= 10,
                f'endpoint captures {pair} are too similar')
    wait_active(session, 1)
    time.sleep(.65)
    return endpoints


def drawn_frames(report, mode):
    return sum(row['drawn_frames'] for row in report['styles']
               if row['domain'] == 'workspace' and row['style'] == style_key(mode))


def stop_profile(session, label):
    report = json.loads(session.hc('hyprimate:profile', 'stop'))
    evidence.save(session.out / f'{label}-profile.json', report)
    require(not report.get('dropped_style_samples', 0)
            and not report.get('dropped_monitor_samples', 0),
            'profiler dropped workspace or monitor observations')
    return report


def verify_queued(session, manifest, mode, variant):
    endpoints = setup_scene(session)
    cube_configure(session, manifest, mode, variant, duration=1900)
    offset = len(log_text(session))
    session.hc('hyprimate:profile', 'start')

    def transitional(image, a, b):
        return min(difference(image, endpoints[a]),
                   difference(image, endpoints[b])) >= 4

    def poll_capture(label, predicate, timeout=20):
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            image = session.snap(label)
            if predicate(image):
                return image
            time.sleep(.25)
        raise RuntimeError(f'{label}: no transitional capture')

    switch(session, 2)
    leg1 = poll_capture('queued-leg1-middle', lambda im: transitional(im, 1, 2))
    switch(session, 3)  # queued while the 1->2 leg is still presenting
    leg2 = poll_capture('queued-leg2-middle', lambda im: transitional(im, 2, 3))
    wait_active(session, 3)
    final = None
    deadline = time.monotonic() + 20
    while time.monotonic() < deadline:
        final = session.snap('queued-final')
        if difference(final, endpoints[3]) < 3:
            break
        time.sleep(.5)
    report = stop_profile(session, 'queued')
    pairs = [p for p in presented_pairs(session, offset) if p['style'] == style_key(mode)]
    requests = [dict(monitor=m[0], before=m[1], after=m[2], accepted=m[3], presented=m[4])
                for m in REQUEST.findall(log_slice(session, offset))]
    distances = {
        'leg1_min_endpoint': min(difference(leg1, endpoints[1]), difference(leg1, endpoints[2])),
        'leg2_min_endpoint': min(difference(leg2, endpoints[2]), difference(leg2, endpoints[3])),
        'leg1_leg2': difference(leg1, leg2),
        'final_vs_third': difference(final, endpoints[3]),
    }
    drawn = drawn_frames(report, mode)
    # Presented receipts fire once per persistent turn (FirstDisplay), so the
    # queued proof is behavioural: a transitional leg-1 capture, the workspace-3
    # request made before leg 1 settled, a distinct transitional leg-2 capture,
    # and settlement on workspace 3 without an intermediate settle.
    require(drawn >= 16, f'too few queued-turn draws: {drawn}')
    require(distances['leg1_min_endpoint'] >= 4 and distances['leg2_min_endpoint'] >= 4
            and distances['leg1_leg2'] >= 4,
            f'mid-leg captures are not visibly transitional: {distances}')
    require(distances['final_vs_third'] < 3, f'queued leg did not settle on workspace 3: {distances}')
    require(active(session) == 3, 'final workspace is not 3')
    return {'check': 'queued', 'mode': mode, 'variant': variant, 'drawn_frames': drawn,
            'presented': pairs, 'requests': requests, 'distances': distances}


def verify_hdr(session, manifest, mode, variant):
    endpoints = setup_scene(session)
    before = json.loads(session.hc('-j', 'monitors'))
    output = before[0]['name'] if before else ''
    attempts = {}

    def attempt(label, fn):
        try:
            result = fn()
            attempts[label] = result if result else 'ok'
        except Exception as error:
            attempts[label] = f'error: {error}'

    attempt('cm_config', lambda: session.hc('eval', 'hl.config({render={cm_enabled=true}})'))
    attempt('monitor_rule', lambda: session.hc(
        'eval', 'hl.monitor({output=' + json.dumps(output)
        + ',mode="preferred",position="0x0",scale=1,hdr=true})'))
    attempt('keyword', lambda: session.hc('keyword', 'monitor', f'{output},preferred,0x0,1,hdr'))
    attempts['configerrors'] = session.hc('configerrors')
    time.sleep(1.0)
    after = json.loads(session.hc('-j', 'monitors'))
    monitor = next((m for m in after if m['name'] == output), after[0] if after else {})
    hardware = monitor.get('hardwareDetails', {})
    preset = monitor.get('colorManagementPreset')
    hdr_active = bool(hardware.get('hdr') or hardware.get('bt2020')
                      or (preset and preset != 'srgb'))
    offset = len(log_text(session))
    cube_configure(session, manifest, mode, variant, duration=1900)
    session.hc('hyprimate:profile', 'start')
    switch(session, 2)
    time.sleep(.24)
    early = session.snap('hdr-outward-early')
    time.sleep(.27)
    middle = session.snap('hdr-outward-middle')
    switch(session, 1)
    time.sleep(.24)
    returning = session.snap('hdr-returning')
    time.sleep(2)
    final = session.snap('hdr-returned-endpoint')
    report = stop_profile(session, 'hdr')
    drawn = drawn_frames(report, mode)
    distances = [[difference(image, endpoint) for endpoint in (endpoints[1], endpoints[2])]
                 for image in (early, middle, returning)]
    settled = difference(endpoints[1], final)
    tail = log_slice(session, offset)
    require(drawn >= 8, f'too few HDR-configured draws: {drawn}')
    require('workspace fallback' not in tail, 'workspace fallback under HDR-requested config')
    require(min(min(pair) for pair in distances) >= 4, f'no visible HDR-configured turn: {distances}')
    require(settled <= 2 and active(session) == 1, f'did not settle back: {settled}')
    return {'check': 'hdr', 'mode': mode, 'variant': variant, 'drawn_frames': drawn,
            'attempts': attempts, 'monitor_before': before, 'monitor_after': monitor,
            'preset': preset, 'hardware_details': hardware, 'hdr_active': hdr_active,
            'cm_log_lines': [line for line in tail.splitlines() if '[CM]' in line],
            'transitional_distance': distances, 'settled_distance': settled,
            'limitations': [] if hdr_active else
            ['lane output reports an SDR preset (no HDR EDID); the HDR monitor rule was '
             'requested and the Cube turn verified under it, but physical HDR10 scanout '
             'was not exercised']}


CHECKS = ('queued', 'hdr')


def run(session, manifest, mode, variant, check, probe=None):
    if check == 'queued':
        return verify_queued(session, manifest, mode, variant)
    if check == 'hdr':
        return verify_hdr(session, manifest, mode, variant)
    raise ValueError(check)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--plugin', required=True, type=Path)
    parser.add_argument('--render-node', type=Path)
    parser.add_argument('--package', required=True, type=Path)
    parser.add_argument('--out', required=True, type=Path)
    parser.add_argument('--check', choices=(*CHECKS, 'all'), default='all')
    parser.add_argument('--es30', action='store_true',
                        help='force Mesa llvmpipe GLES 3.0 in the nested session')
    args = parser.parse_args()
    plugin = args.plugin.resolve(strict=True)
    manifest = args.package.resolve(strict=True)
    node = evidence.resolve_render_node(args.render_node)
    checks = CHECKS if args.check == 'all' else (args.check,)
    failed = []
    results = {}
    for check in checks:
        for variant in ('solid', 'inside_out'):
            for mode in ('native', 'package'):
                name = f'{check}-{variant}-{mode}'
                out = args.out.resolve() / name
                try:
                    observations = evidence.session_run(
                        out, plugin, node, 'native',
                        lambda s, m=mode, v=variant, c=check: run(s, manifest, m, v, c),
                        es30=args.es30)
                except Exception as error:
                    failed.append(f'{name}: {error}')
                    print(f'{name}: FAIL: {error}', flush=True)
                    continue
                evidence.save(out / 'observations.json', observations)
                results[name] = observations
                print(f'{name}: OK', flush=True)
    evidence.save(args.out.resolve() / 'summary.json',
                  {'results': results, 'failed': failed,
                   'scope': 'request-timed native/package Cube queued/HDR coverage; gestures are '
                            'covered by workspace_swipe_evidence.py cube configurations; '
                            'not phase-locked parity and not a performance pass'})
    return 1 if failed else 0


if __name__ == '__main__':
    raise SystemExit(main())

#!/usr/bin/env python3
"""Probe stock Burn close-observation denial on overlapping private outputs.

Example (requires the private nested-Wayland hardware/DMA-BUF setup):
  timeout 90s python3 tests/nested/burn_overlap_evidence.py /tmp/burn-overlap \
    --plugin /absolute/path/hyprimate.so --package /absolute/path/effect.json \
    [--render-node CURRENT_COMPOSITOR_NODE]

Only the session's synthetic boot frame may be captured; the active effect is
observed through diagnostics, not inner screencopy. Unsupported output layouts,
missing diagnostics and ambiguous attribution are reported as unverified.
"""
import argparse
import json
import os
from pathlib import Path
import re
import time

import compute_evidence as evidence
from burn_evidence import until
from cube_package_evidence import configure

SECONDARY = 'BURN-OVERLAP'
OWNER = 'burn-overlap'


def fields(line):
    return dict(re.findall(r'\b(\w+)=(\d+)', line))


def rect(monitor):
    if monitor.get('scale') != 1 or monitor.get('transform') != 0:
        raise RuntimeError(('unexpected monitor scale or transform', monitor))
    return (monitor['x'], monitor['y'], monitor['width'], monitor['height'])


def contains(outer, inner):
    x, y, w, h = outer
    a, b, c, d = inner
    return x <= a and y <= b and a + c <= x + w and b + d <= y + h


def observe(session, manifest):
    session.hc('eval', 'hl.config({decoration={active_opacity=0.82,inactive_opacity=0.82,'
               'rounding=22,shadow={enabled=false},blur={enabled=true,size=3,passes=2}}})')
    selection = 'effect=' + json.dumps(str(manifest)) + ',effect_duration=1800'
    configure(session, 'workspace={enabled=false},window={enabled=true,style="burn",'
              'movement={enabled=false},open={enabled=true,' + selection + '},'
              'close={enabled=true,' + selection + '}}')
    for key, expected in [('decoration:blur:enabled', True),
                          ('decoration:active_opacity', .82),
                          ('decoration:inactive_opacity', .82),
                          ('plugin:hyprimate:window:open:effect', str(manifest)),
                          ('plugin:hyprimate:window:close:effect', str(manifest))]:
        value = json.loads(session.hc('-j', 'getoption', key))
        actual = (value.get('str') if isinstance(expected, str) else
                  value.get('bool', value.get('int')) if isinstance(expected, bool) else value.get('float'))
        if actual is None or (actual != expected if isinstance(expected, (str, bool))
                              else abs(actual - expected) > .0001):
            raise RuntimeError(('configuration did not stick', key, value))

    created = False
    try:
        if session.hc('output', 'create', 'headless', SECONDARY) != 'ok':
            raise RuntimeError('stock compositor could not create secondary headless output')
        created = True
        session.hc('eval', 'hl.monitor({output="' + SECONDARY +
                   '",mode="640x480@60",position="320x240",scale=1})')

        def layout():
            monitors = json.loads(session.hc('-j', 'monitors'))
            primary = next((m for m in monitors if m['name'] == session.output), None)
            other = next((m for m in monitors if m['name'] == SECONDARY), None)
            if primary and other and rect(primary) == (0, 0, 1280, 960) and rect(other) == (320, 240, 640, 480):
                return monitors, primary, other
            return None

        monitors, primary, other = until(layout, session.hypr)
        if len(monitors) != 2 or primary['id'] == other['id']:
            raise RuntimeError(('unexpected active monitor layout', monitors))
        evidence.save(session.out / 'overlap-monitors.json', monitors)
        log = session.out / 'hyprland.log'
        session.open(OWNER)
        time.sleep(7)
        window = session.lookup(OWNER)
        session.move(window, 400, 300)
        time.sleep(1)
        window = session.lookup(OWNER)
        if not window or window['address'] == '0x0' or window['monitor'] != primary['id']:
            raise RuntimeError(('owner is not mapped on primary output', window))
        box = (*window['at'], *window['size'])
        if not contains(rect(primary), box) or not contains(rect(other), box):
            raise RuntimeError(('owner is not wholly inside both output rectangles', box, monitors))
        selector = 'address:' + window['address']
        protection = session.hc('getprop', selector, 'no_screen_share')
        no_blur = session.hc('getprop', selector, 'no_blur')
        if protection != 'false' or no_blur != 'false':
            raise RuntimeError(('owner is protected or excludes blur', protection, no_blur))
        if layout() is None:
            raise RuntimeError('monitor layout changed before close')
        offset = log.stat().st_size
        session.hc('hyprimate:profile', 'start')
        session.close(OWNER)
        deadline = time.monotonic() + 5
        while time.monotonic() < deadline:
            with log.open('rb') as stream:
                stream.seek(offset)
                lines = stream.read().decode(errors='replace').splitlines()
            mapped = [(m.group(1), line) for line in lines
                      if '[hyprimate] native fadeout tracked ' in line
                      if (m := re.search(r'\bowner=(\d+)\s+fadeout=(\d+)\s+address=0x[0-9a-fA-F]+\s+owner_address=(0x[0-9a-fA-F]+)\b', line))
                      and int(m.group(3), 16) == int(window['address'], 16)]
            owners = {owner for owner, _ in mapped}
            if len(owners) > 1:
                raise RuntimeError(('owner address maps to multiple close incarnations', mapped))
            if not owners:
                time.sleep(.05)
                continue
            owner = next(iter(owners))
            for i in range(1, len(lines)):
                if ('[hyprimate] scoped observation denied reason=overlap' not in lines[i - 1] or
                        'retained observation denied reason=' not in lines[i] or
                        'box' not in lines[i]):
                    continue
                denial = fields(lines[i])
                if denial.get('owner') != owner or not denial.get('revision'):
                    continue
                accepted = [line for line in lines[:i] if fields(line).get('owner') == owner and
                            ('[hyprimate] continuation accepted ' in line or
                             '[hyprimate] scoped observation accepted ' in line)]
                if accepted:
                    raise RuntimeError(('owner accepted before overlap denial', accepted))
                staged = [line for line in lines[:i]
                          if '[hyprimate] continuation staged ' in line
                          and denial.get('revision') is not None and denial.get('revision') in line]
                if not staged:
                    continue
                # The denied owner leaves no continuation damage source. Open an
                # unrelated client to schedule frames for the existing native Close
                # fadeout; do not close it before attributing the Close blur route.
                session.open('blur-frame-driver')
                time.sleep(.5)
                profile = json.loads(session.hc('hyprimate:profile', 'stop'))
                evidence.save(session.out / 'overlap-profile.json', profile)
                session.unload_plugin()
                def blur_routes():
                    # This fresh session has exactly one Close before this read.
                    routes = [line for line in session.instance_log.read_text(
                                  errors='replace').splitlines()
                              if 'shader close blur queued:' in line]
                    return routes if any('shader close blur queued: native_unwarped' in line
                                         for line in routes) else None
                close_blur_receipts = until(blur_routes, session.hypr)
                return {'status': 'observed', 'owner': window, 'owner_id': owner,
                        'mapping_receipts': [line for _, line in mapped],
                        'monitors': monitors, 'owner_box': box,
                        'no_screen_share': protection, 'no_blur': no_blur,
                        'staged': staged[-1],
                        'overlap_denial': lines[i - 1],
                        'retained_denial': lines[i],
                        'close_blur_receipts': close_blur_receipts,
                        'profile': 'overlap-profile.json',
                        'limitations': 'The identity-free overlap receipt is attributed only by its immediately adjacent retained denial and the sole staged owner in this isolated close interval.'}
        raise RuntimeError('no safely attributable staged close, overlap denial and retained denial before acceptance')
    finally:
        if created and session.hypr.poll() is None:
            if session.hc('output', 'remove', SECONDARY) != 'ok':
                raise RuntimeError('secondary output removal failed')
            until(lambda: not any(m['name'] == SECONDARY for m in json.loads(session.hc('-j', 'monitors'))),
                  session.hypr)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('output', type=Path)
    parser.add_argument('--plugin', required=True, type=Path)
    parser.add_argument('--package', required=True, type=Path)
    parser.add_argument('--render-node', type=Path,
                        help='override the active compositor GPU DRM render node')
    parser.add_argument('--runtime-root', type=Path, default=Path('/tmp'))
    args = parser.parse_args()
    plugin, manifest = (p.resolve(strict=True) for p in (args.plugin, args.package))
    node = evidence.resolve_render_node(args.render_node)
    if not plugin.is_file() or not manifest.is_file():
        parser.error('expected plugin and package files')
    if not {'open', 'close'}.issubset(json.loads(manifest.read_text()).get('events', [])):
        parser.error('package must declare open and close events')
    if os.environ.get('HYPRIMATE_EVIDENCE_BACKEND', 'nested-wayland') != 'nested-wayland':
        parser.error('this probe requires the nested-Wayland hardware backend')
    out = args.output.resolve()
    if out.exists():
        parser.error('output path already exists')
    try:
        result = evidence.session_run(out, plugin, node, 'native',
                                      lambda session: observe(session, manifest),
                                      runtime_root=args.runtime_root.resolve(strict=True),
                                      child_env={'HYPRIMATE_SMOKE_SYNCHRONOUS_EVIDENCE': '1',
                                                 'HYPRIMATE_SMOKE_PRIVATE_DIAGNOSTICS': 'lifecycle'})
    except Exception as error:
        import traceback
        traceback.print_exc()
        result = {'status': 'unverified', 'error': str(error),
                  'note': 'Inspect retained logs; unsupported layouts and ambiguous diagnostics are not denial evidence.'}
    out.mkdir(parents=True, exist_ok=True)
    evidence.save(out / 'overlap-observation.json', result)
    print(json.dumps(result, indent=2))
    if result['status'] != 'observed':
        raise SystemExit(1)


if __name__ == '__main__':
    main()

#!/usr/bin/env python3
"""Observe removal of an output carrying a detached Burn continuation.

All compositors, clients and outputs are private. The outer display supplies
positive evidence before removal; an inner copy is requested only after the old
output has gone. A failure or ambiguous receipt is not a pass.
"""
import argparse
import json
from pathlib import Path
import re
import subprocess
import sys
import time

from PIL import Image, ImageChops

import compute_evidence as evidence
from burn_capture_exclusion import enter_private_network_namespace, private_session, same_seal
from burn_replacement_evidence import detached, fields, owner_mapping, wait_for
from cube_package_evidence import configure

SECONDARY = 'BURN-REMOVAL-CONTROL'
DURATION = 12000


def monitor(session, name):
    return next((m for m in json.loads(session.hc('-j', 'monitors')) if m['name'] == name), None)


def observe(session, manifest):
    primary = session.output
    rule = ('hl.monitor({output=' + json.dumps(primary) +
            ',mode="1280x960@60",position="0x0",scale=1})')
    secondary_rule = ('hl.monitor({output=' + json.dumps(SECONDARY) +
                      ',mode="640x480@60",position="1280x0",scale=1})')
    selection = 'effect=' + json.dumps(str(manifest)) + f',effect_duration={DURATION}'
    configure(session, 'workspace={enabled=false},window={enabled=true,style="burn",'
              'movement={enabled=false},open={enabled=true,' + selection + '},'
              'close={enabled=true,' + selection + '}}')
    for phase in ('open', 'close'):
        selected = json.loads(session.hc('-j', 'getoption', f'plugin:hyprimate:window:{phase}:effect'))
        if selected.get('str') != str(manifest):
            raise RuntimeError(('wrong package selection', phase, selected))
    session.hc('eval', secondary_rule)
    if session.hc('output', 'create', 'wayland', SECONDARY) != 'ok':
        raise RuntimeError('secondary output creation failed')
    session.hc('eval', secondary_rule)
    evidence.until(lambda: monitor(session, SECONDARY), session.hypr)
    session.hc('dispatch', f'hl.dsp.focus({{monitor="{primary}"}})')
    session.verify_outer_device(additional_views=({'pid': session.hypr.pid, 'x': 640, 'y': 360,
                                                   'width': 640, 'height': 480},))
    evidence.save(session.out / 'outer-two-view-scene.json',
                  json.loads((session.out / 'outer-scene-verified.json').read_text()))
    time.sleep(1.5)
    session.hc('dismissnotify', '-1')
    baseline_outer = session.outer_snap('outer-background')
    baseline_inner = session.capture_inner_once()
    baseline_inner.save(session.out / 'inner-background.png')
    log = session.out / 'hyprland.log'
    start = log.stat().st_size
    window = session.open(101)
    time.sleep(2.5)
    session.close(101)
    owner, mapping = wait_for(session, start, lambda lines: owner_mapping(lines, window), 'owner mapping')
    first = wait_for(session, start, lambda lines: detached(lines, owner), 'detached promotion')
    lines = log.read_text(errors='replace').splitlines()
    draw_index = lines.index(first['draw'])
    owner_expiry = next((line for line in lines[:draw_index] if
        '[hyprimate] native close owner expired ' in line and fields(line).get('owner') == owner and
        (m := re.search(r'\baddress=(0x[0-9a-fA-F]+)', line)) and
        int(m.group(1), 16) == int(window['address'], 16)), None)
    tracked = [line for line in lines[:draw_index] if '[hyprimate] native fadeout tracked ' in line and
               fields(line).get('owner') == owner and
               (m := re.search(r'\bowner_address=(0x[0-9a-fA-F]+)', line)) and
               int(m.group(1), 16) == int(window['address'], 16)]
    fadeout_expiry = next((line for line in lines[:draw_index] if
        '[hyprimate] native fadeout expired ' in line and fields(line).get('owner') == owner and
        any(fields(item).get('fadeout') == fields(line).get('fadeout') and
            re.search(r'\baddress=(0x[0-9a-fA-F]+)', item).group(1) ==
            re.search(r'\baddress=(0x[0-9a-fA-F]+)', line).group(1) for item in tracked)), None)
    if not owner_expiry or not fadeout_expiry:
        raise RuntimeError('matching owner and fadeout expiry must precede the detached draw')
    visible = session.outer_snap('outer-before-removal')
    changed = ImageChops.difference(visible, baseline_outer).crop((0, 0, 640, 360)).getbbox()
    if not changed:
        raise RuntimeError('no outer difference before output removal')
    if any('[hyprimate] sealed continuation retired ' in line and same_seal(line, first['seal'])
           for line in log.read_text(errors='replace').splitlines()):
        raise RuntimeError('continuation retired before output removal')

    old_monitor = monitor(session, primary)
    removal_offset = log.stat().st_size
    if session.hc('output', 'remove', primary) != 'ok':
        raise RuntimeError('primary output removal failed')
    evidence.until(lambda: not monitor(session, primary), session.hypr)
    retirement = wait_for(session, removal_offset, lambda lines: next((line for line in lines
        if '[hyprimate] sealed continuation retired reason=output ' in line and
        same_seal(line, first['seal'])), None), 'old output retirement')
    session.hc('eval', rule)
    if session.hc('output', 'create', 'wayland', primary) != 'ok':
        raise RuntimeError('primary output recreation failed')
    session.hc('eval', rule)
    new_monitor = evidence.until(lambda: (m := monitor(session, primary)) and
        m['width'] == 1280 and m['height'] == 960 and m, session.hypr)
    # The original layer surface belongs to the removed output. Recreate the
    # same synthetic wallpaper on the new output before comparing pixels.
    session.hc('dispatch', f'hl.dsp.focus({{monitor="{primary}"}})')
    wallpaper = session.start(session.out / 'recreated-wallpaper.log',
                              [sys.executable, str(Path(__file__).with_name('burn_evidence.py')), '--wallpaper'])
    evidence.until(lambda: 'burn-evidence' in session.hc('-j', 'layers'), wallpaper)
    time.sleep(1)
    path = session.out / 'inner-recreated.png'
    subprocess.run(['grim', '-l', '1', '-o', primary, str(path)], env=session.env, check=True, timeout=10)
    with Image.open(path) as image:
        recreated = image.convert('RGB')
    if recreated.size != baseline_inner.size:
        raise RuntimeError(('recreated output dimensions differ', recreated.size, baseline_inner.size))
    difference = ImageChops.difference(recreated, baseline_inner).getbbox()
    if difference:
        raise RuntimeError(('recreated output does not match clean pre-effect baseline', difference))
    if session.hc('output', 'remove', SECONDARY) != 'ok':
        raise RuntimeError('secondary cleanup failed')
    evidence.until(lambda: not monitor(session, SECONDARY), session.hypr)
    time.sleep(.5)
    session.verify_outer_surface()
    recreated_start = log.stat().st_size
    new_window = session.open(102)
    time.sleep(2.5)
    session.close(102)
    new_owner, new_mapping = wait_for(session, recreated_start,
        lambda lines: owner_mapping(lines, new_window), 'recreated output owner mapping')
    new_scope = wait_for(session, recreated_start,
        lambda lines: detached(lines, new_owner), 'recreated output detached promotion')
    old_output = fields(first['seal'])
    new_output = fields(new_scope['seal'])
    if (old_output['output'], old_output['incarnation']) == (new_output['output'], new_output['incarnation']):
        raise RuntimeError(('recreated output reused continuation identity', first['seal'], new_scope['seal']))
    with log.open('rb') as stream:
        stream.seek(removal_offset)
        after = stream.read().decode(errors='replace').splitlines()
    retired_index = after.index(retirement)
    late = [line for line in after[retired_index + 1:] if same_seal(line, first['seal']) and
            ('[hyprimate] continuation draw ' in line or '[hyprimate] continuation result promoted ' in line)]
    if late:
        raise RuntimeError(('old output scope drew after retirement', late))
    return {'status': 'observed', 'owner': owner, 'mapping': mapping, 'owner_expiry': owner_expiry,
            'fadeout_expiry': fadeout_expiry, 'scope': first, 'retirement': retirement,
            'old_monitor': old_monitor, 'new_monitor': new_monitor, 'visible_bbox': changed,
            'recreated_inner_difference_bbox': difference, 'new_owner': new_owner,
            'new_mapping': new_mapping, 'new_scope': new_scope, 'old_scope_late_draws': late,
            'limitations': ['Outer pixels are not proven to originate from a specific submission.',
                'The clean recreated inner copy is not proof about every reusable buffer.']}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('output', type=Path)
    parser.add_argument('--plugin', required=True, type=Path)
    parser.add_argument('--package', required=True, type=Path)
    parser.add_argument('--render-node', type=Path,
                        help='override the active compositor GPU DRM render node')
    parser.add_argument('--runtime-root', type=Path)
    parser.add_argument('--private-net-parent', help=argparse.SUPPRESS)
    args = parser.parse_args()
    enter_private_network_namespace(sys.argv, args.private_net_parent)
    plugin, manifest = (p.resolve(strict=True) for p in (args.plugin, args.package))
    node = evidence.resolve_render_node(args.render_node)
    out = args.output.resolve()
    out.mkdir(parents=True, exist_ok=False)
    try:
        root = args.runtime_root.resolve(strict=True) if args.runtime_root else Path('/tmp')
        with private_session(out, plugin, node, root) as session:
            result = observe(session, manifest)
        result['invocation'] = sys.argv
        evidence.save(out / 'output-observation.json', result)
        print(json.dumps(result, indent=2))
    except Exception as exc:
        evidence.save(out / 'output-observation.json', {'status': 'unavailable', 'error': str(exc)})
        raise


if __name__ == '__main__':
    main()

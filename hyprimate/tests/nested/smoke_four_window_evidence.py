#!/usr/bin/env python3
"""Witness four synchronous package Smoke owners in a private compositor.

This records per-owner diagnostic receipts and rendered crops, not a pixel-parity
or GPU-resource-allocation proof. Each run requires a diagnostics-enabled plugin.
"""
import argparse
import itertools
import json
import os
from pathlib import Path
import subprocess
import sys

from PIL import ImageChops, ImageStat

import compute_evidence as evidence
import construction_evidence as construction
import concurrent_window_evidence as concurrent
from cube_package_evidence import configure, difference
from swarm_close_evidence import require
from swarm_open_evidence import stable_wallpaper

HERE = Path(__file__).resolve().parent
IDS = tuple('smoke-four-' + str(i) for i in range(4))
START = ((100, 100), (690, 100), (100, 570), (690, 570))
END = ((135, 125), (725, 125), (135, 595), (725, 595))
SIZE = (250, 180)
COLORS = ((255, 0, 0), (0, 255, 0), (0, 0, 255), (255, 255, 0))


def run(session, args):
    session.hc('eval', 'hl.monitor({output=' + json.dumps(session.output) +
               f',mode="1920x1440@60",position="0x0",scale={args.scale}}})')
    monitor = evidence.until(lambda: (m := session.monitor()) and m['width'] == 1920 and
                             m['height'] == 1440 and abs(m['scale'] - args.scale) < .001 and m,
                             session.hypr)
    concurrent.select(session, 'smoke', 'package', None, None, args.smoke, None, False)
    background = stable_wallpaper(session)
    processes = [session.scene]
    for i in range(1, 4):
        log = session.out / f'client-{i}.log'
        process = session.start(log, [sys.executable, HERE / 'paper_scene.py'], stdin=subprocess.PIPE)
        evidence.until(lambda: '"ready": true' in log.read_text(), process)
        processes.append(process)
    clients = []
    for i, (process, ident) in enumerate(zip(processes, IDS)):
        concurrent.send(process, 'open', ident, width=SIZE[0], height=SIZE[1],
                        construction='light', evidence_marks=[[COLORS[i], .35, .35]])
        client = evidence.until(lambda: concurrent.lookup(session, process, ident), process)
        session.move(client, *START[i])
        clients.append(evidence.until(lambda: (c := concurrent.lookup(session, process, ident)) and
                                      tuple(c['at']) == START[i] and tuple(c['size']) == SIZE and c,
                                      session.hypr))
    require(len({c['pid'] for c in clients}) == 4 and len({c['address'] for c in clients}) == 4,
            ('client identity collision', clients))
    require(any(row['kind'] == 'ready' for row in concurrent.smoke_rows(session)),
            'diagnostics-enabled Smoke receipt gate is unavailable')
    manifest = json.dumps(str(args.smoke))
    params = json.dumps(json.dumps({'cfg_variation': 0}))
    configure(session, 'workspace={enabled=false},window={enabled=true,style="smoke",'
              'open={enabled=false},movement={enabled=true},'
              f'move={{effect={manifest},effect_parameters={params},effect_duration=12000}},'
              f'close={{enabled=true,effect={manifest},effect_parameters={params},effect_duration=5000}}}}')
    for event, duration in (('move', 12000), ('close', 5000)):
        for key, expected in (('effect', str(args.smoke)), ('effect_duration', duration)):
            option = f'plugin:hyprimate:window:{event}:{key}'
            actual = json.loads(session.hc('-j', 'getoption', option))
            require((actual.get('str') if key == 'effect' else actual.get('int', actual.get('float'))) == expected,
                    ('configuration mismatch', option, actual))
    offset = len(concurrent.smoke_rows(session))
    for client, target in zip(clients, END):
        session.move(client, *target)
    for i, (process, ident) in enumerate(zip(processes, IDS)):
        evidence.until(lambda: (c := concurrent.lookup(session, process, ident)) and
                       tuple(c['at']) == END[i] and c, session.hypr)

    def mapped(i, rows):
        return [r for r in rows if r['kind'] == 'mapped' and r.get('event') == '2' and
                r.get('address', '').lower() == clients[i]['address'].lower() and
                int(r.get('output', '0')) > 0 and int(r.get('context', '0'), 16) > 0]

    def all_owners():
        rows = concurrent.smoke_rows(session)[offset:]
        found = [mapped(i, rows) for i in range(4)]
        return [r[-1] for r in found] if all(found) else None

    owners = evidence.until(all_owners, session.hypr)
    for field in ('window', 'handle', 'renderer'):
        require(len({r[field] for r in owners}) == 4, ('owner identity collision', field, owners))
    image = session.snap('four-mapped')
    crops = []
    for i, (x, y) in enumerate(END):
        box = tuple(round(v * args.scale) for v in (x, y, x + SIZE[0], y + SIZE[1]))
        crop = image.crop(box)
        require(difference(crop, background.crop(box)) > 1, ('window not visible', IDS[i], box))
        crop.save(session.out / f'owner-{i}.png')
        crops.append(crop)
    crop_differences = {}
    for a, b in itertools.combinations(range(4), 2):
        delta = ImageChops.difference(crops[a], crops[b])
        mean = sum(ImageStat.Stat(delta).mean) / 3
        require(mean > 0, ('rendered owner crops identical', IDS[a], IDS[b]))
        crop_differences[f'{a}-{b}'] = mean

    concurrent.send(processes[0], 'close', IDS[0])
    evidence.until(lambda: not concurrent.lookup(session, processes[0], IDS[0]), processes[0])
    def first_close():
        return next ( (r for r in concurrent.smoke_rows(session)[offset:] if r['kind'] == 'close' and
                       r.get('window') == owners[0]['window'] and r.get('revision') == '1'), None)
    close = evidence.until(first_close, session.hypr)
    require(all(close[k] == owners[0][k] for k in ('window', 'handle', 'renderer', 'acquisition')),
            ('closed owner changed', owners[0], close))

    def survivors():
        rows = concurrent.smoke_rows(session)[offset:]
        index = rows.index(close)
        result = []
        for i in range(1, 4):
            before = [r for r in rows[:index] if r['kind'] == 'mapped' and
                      r.get('window') == owners[i]['window']]
            if not before:
                return None
            after = [r for r in rows[index + 1:] if r['kind'] == 'mapped' and
                     all(r.get(k) == owners[i][k] for k in ('window', 'handle', 'renderer', 'acquisition')) and
                     int(r['tick']) > int(before[-1]['tick']) and int(r['output']) > int(close['output'])]
            if not after:
                return None
            result.append(dict(before=before[-1], after=after[0]))
        return result

    continued = evidence.until(survivors, session.hypr)
    for i in range(1, 4):
        current = concurrent.lookup(session, processes[i], IDS[i])
        require(current and current['address'] == clients[i]['address'] and tuple(current['at']) == END[i],
                ('survivor lost', IDS[i], current))
    after_image = session.snap('survivors-after-close')
    for i, (x, y) in enumerate(END[1:], 1):
        box = tuple(round(v * args.scale) for v in (x, y, x + SIZE[0], y + SIZE[1]))
        require(difference(after_image.crop(box), background.crop(box)) > 1,
                ('survivor not visible', IDS[i]))
    rows = concurrent.smoke_rows(session)[offset:]
    require(not any(r['kind'] in ('fallback', 'denied', 'bypass') for r in rows),
            ('unexpected Smoke fallback, denial or bypass', rows))
    require(not any(r['kind'] == 'end' and r.get('window') in {o['window'] for o in owners[1:]}
                    for r in rows), ('survivor retired', rows))
    logs = (session.out / 'hyprland.log').read_text(errors='replace') + session.instance_log.read_text(errors='replace')
    failures = [line for line in logs.splitlines() if 'using native fallback' in line or
                ('[hyprimate]' in line and 'external effect' in line.lower()) or
                'GL_INVALID_' in line or 'OpenGL error' in line]
    require(not failures, ('effect or GL failure', failures))
    return dict(requested_scale=args.scale, monitor=monitor, clients=clients, owners=owners,
                first_close=close, continued_survivors=continued, receipts=rows,
                crop_mean_rgb_differences=crop_differences,
                qualification='four distinct synchronous owners and surviving output receipts observed',
                limitations=['Output receipt is a compositor output sequence, not a GPU texture identity.',
                             'Distinct visible crops include distinct source marks; this is not pixel parity or complete cross-contamination proof.'])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('output', type=Path)
    parser.add_argument('--plugin', type=Path, required=True)
    parser.add_argument('--render-node', type=Path,
                        help='override the active compositor GPU DRM render node')
    parser.add_argument('--smoke', type=Path, required=True)
    parser.add_argument('--scale', type=float, choices=(.75, 1, 1.25, 1.5), required=True)
    parser.add_argument('--es30', action='store_true')
    parser.add_argument('--runtime-root', type=Path, default=Path('/var/tmp'))
    args = parser.parse_args()
    args.plugin = args.plugin.resolve(strict=True)
    args.render_node = evidence.resolve_render_node(args.render_node)
    args.smoke = args.smoke.resolve(strict=True)
    manifest = json.loads(args.smoke.read_text())
    lifecycle = manifest.get('window_lifecycle', {})
    require(manifest.get('version') == 2 and set(manifest.get('events', ())) ==
            {'open', 'close', 'move', 'resize'} and lifecycle.get('version') == 1 and
            'worker_version' not in lifecycle and lifecycle.get('close_placement') == 'fixed' and
            manifest.get('wasm', {}).get('path') == 'simulation.wasm' and
            any(p.get('fragment') == 'smoke.frag' for p in manifest.get('passes', ())),
            'requires the synchronous Smoke package')
    package = args.smoke.parent
    require(not any(p.is_symlink() for p in package.rglob('*')), 'package contains symlinks')
    hashes = {str(p.relative_to(package)): construction.digest(p)
              for p in sorted(package.rglob('*')) if p.is_file()}
    plugin_hash = construction.digest(args.plugin)
    os.environ['HYPRIMATE_SMOKE_SYNCHRONOUS_EVIDENCE'] = '1'
    os.environ.pop('HYPRIMATE_WINDOW_WORKER_RECEIPT_TRACE', None)
    result = evidence.session_run(args.output.resolve(), args.plugin, args.render_node, 'native',
                                  lambda session: run(session, args), es30=args.es30,
                                  runtime_root=args.runtime_root)
    require(plugin_hash == construction.digest(args.plugin) and hashes == {
        str(p.relative_to(package)): construction.digest(p) for p in sorted(package.rglob('*')) if p.is_file()},
        'plugin or package changed during evidence collection')
    result.update(plugin_sha256=plugin_hash, smoke_package_sha256=hashes)
    evidence.save(args.output / 'observations.json', result)
    print(json.dumps(dict(output=str(args.output), qualification=result['qualification'])), flush=True)


if __name__ == '__main__':
    main()

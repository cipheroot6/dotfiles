#!/usr/bin/env python3
"""Witness source-local retained Close recentering on a private compositor.

Requires the dependencies of compute_evidence.py. The optional --package must
render source.frag's (b,r,g,a) mapping throughout a long Close. Screenshots
and logs are retained; failures and unavailable compositor routes are not passes.
"""
import argparse
import json
import os
import re
from pathlib import Path
import time

from PIL import Image, ImageChops, ImageStat

import compute_evidence as evidence
from cube_package_evidence import configure
from swarm_open_evidence import stable_wallpaper

ROOT = Path(__file__).resolve().parents[2]
DEFAULT_PACKAGE = ROOT / 'tests/nested/fixtures/retained-close-glsl/effect.json'
MARKS = [([245, 20, 30], .24, .27), ([20, 30, 245], .73, .27),
         ([20, 230, 50], .24, .68), ([235, 210, 20], .73, .68)]
DURATION = 6000


def require(condition, detail):
    if not condition:
        raise RuntimeError(detail)


def mean(image, box):
    return ImageStat.Stat(image.crop(box)).mean


def patch(x, y, w, h, u, v):
    left, top = x + round(w * u), y + round(h * v)
    return (left + 2, top + 2, left + 10, top + 7)


def verify(session, package, case, fault_first=False, transform=0):
    configure(session, 'workspace={enabled=false},window={enabled=true,style="liquid",'
              'movement={enabled=false},open={enabled=false,effect=""},'
              'close={enabled=true,effect=' + json.dumps(str(package)) +
              ',effect_duration=' + str(DURATION) + '},move={effect=""},resize={effect=""}}')
    selected = json.loads(session.hc('getoption', '-j', 'plugin:hyprimate:window:close:effect'))
    require(selected.get('str') == str(package), ('package selection failed', selected))
    session.hc('eval', 'hl.animation({leaf="windowsMove",enabled=false}); '
               'hl.animation({leaf="fade",enabled=false})')
    scale = 1.25 if case in ('fractional', 'fractional-edge') else 1
    if scale != 1 or transform:
        session.hc('eval', 'hl.monitor({output=' + json.dumps(session.output) +
                   f',mode="1280x960@60",position="0x0",scale={scale},transform={transform}' + '})')
        evidence.until(lambda: (m := session.monitor()) and abs(m['scale'] - scale) < .001
                       and m['transform'] == transform, session.hypr)
        time.sleep(.35)
    monitor = session.monitor()
    require(abs(monitor['scale'] - scale) < .001 and monitor['transform'] == transform,
            ('expected requested scale and transform', monitor, scale, transform))
    background = stable_wallpaper(session)
    if fault_first:
        faulty = 'retained-recenter-fault'
        client = session.open(faulty, evidence_marks=MARKS)
        session.move(client, 32, 96)
        evidence.until(lambda: (item := session.lookup(faulty)) and
                       tuple(item['at']) == (32, 96), session.hypr)
        time.sleep(.3)
        session.hc('hyprimate:profile', 'start')
        session.close(faulty)
        time.sleep(.4)
        fault_frame = session.snap('after-guest-fault')
        fault_report = json.loads(session.hc('hyprimate:profile', 'stop'))
        evidence.save(session.out / 'fault-profile.json', fault_report)
        require(not any(row['operation'] == 'close' and row['drawn_frames']
                        for row in fault_report['styles'] if row['domain'] == 'window'),
                'faulted Close submitted an animation frame')
        require(ImageChops.difference(fault_frame, background).getbbox() is None,
                'faulted Close left pixels on screen')
    logical_width = (monitor['height'] if transform % 2 else monitor['width']) / scale
    logical_height = (monitor['width'] if transform % 2 else monitor['height']) / scale
    x, y = ((round(logical_width - 440 - 8), round(logical_height - 300 - 8))
            if case in ('edge', 'fractional-edge') else (72, 96))
    client = session.open('retained-recenter', evidence_marks=MARKS)
    session.move(client, x, y)
    evidence.until(lambda: (item := session.lookup('retained-recenter')) and
                   tuple(item['at']) == (x, y), session.hypr)
    time.sleep(.7)
    before = session.snap('before-close')
    w, h = client['size']
    require((w, h) == (440, 300), ('unexpected specimen size', client))
    ow, oh = before.size
    require((ow, oh) == (round(logical_width * scale), round(logical_height * scale)),
            ('capture does not match transformed output extent', before.size, monitor))
    tx, ty = (logical_width - w) / 2, (logical_height - h) / 2
    require(abs(tx - x) > 100 and abs(ty - y) > 50,
            ('specimen not sufficiently off-center', (x, y, tx, ty)))
    # Screenshots are device pixels; client and placement coordinates are logical.
    x, y, w, h, tx, ty = (round(value * scale) for value in (x, y, w, h, tx, ty))
    source_marks = [mean(before, patch(x, y, w, h, u, v)) for _, u, v in MARKS]
    for observed, (rgb, _, _) in zip(source_marks, MARKS):
        require(max(abs(a - b) for a, b in zip(observed, rgb)) < 30,
                ('source fiducial missing', observed, rgb))
    session.hc('hyprimate:profile', 'start')
    session.close('retained-recenter')
    time.sleep(.4)
    close = session.snap('centered-close')
    report = json.loads(session.hc('hyprimate:profile', 'stop'))
    evidence.save(session.out / 'profile.json', report)
    marks = []
    for source, (_, u, v) in zip(source_marks, MARKS):
        actual = mean(close, patch(tx, ty, w, h, u, v))
        expected = [source[2], source[0], source[1]]
        error = max(abs(a - b) for a, b in zip(actual, expected))
        marks.append(dict(expected=expected, actual=actual, max_error=error))
        require(error < 45, ('centered source fiducial missing or incorrectly sampled', marks))
    # Compare all inner source pixels, not just the four marks. This also catches
    # backdrop contamination in transparent/missing portions of the retained crop.
    margin = 12
    source = before.crop((x + margin, y + margin, x + w - margin, y + h - margin))
    r, g, b = source.split()
    expected = Image.merge('RGB', (b, r, g))
    actual = close.crop((tx + margin, ty + margin, tx + w - margin, ty + h - margin))
    inner_error = sum(ImageStat.Stat(ImageChops.difference(expected, actual)).mean) / 3
    require(inner_error < 25, ('centered source content differs', inner_error))
    # The rest of the output must remain the independently captured wallpaper.
    delta = ImageChops.difference(close, background)
    channels = delta.split()
    maximum = ImageChops.lighter(ImageChops.lighter(channels[0], channels[1]), channels[2])
    maximum.paste(0, (tx - 3, ty - 3, tx + w + 3, ty + h + 3))
    outside = sum(maximum.histogram()[1:])
    require(outside == 0, ('pixels changed outside centered presentation', outside))
    time.sleep(DURATION / 1000 + .5)
    erased = session.snap('after-close')
    erase_error = sum(ImageStat.Stat(ImageChops.difference(erased, background)).mean) / 3
    require(ImageChops.difference(erased, background).getbbox() is None,
            ('retired close pixels did not erase exactly', erase_error))
    return dict(monitor=monitor, case=case, source_box_device=[x, y, x+w, y+h],
                centered_box_device=[tx, ty, tx+w, ty+h], source_marks=source_marks,
                centered_marks=marks, inner_mean_error=inner_error,
                outside_changed_pixels=outside, erase_mean_error=erase_error,
                scope='Private compositor display; screenshots do not prove capture authorization.')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('output', type=Path)
    parser.add_argument('--plugin', type=Path, required=True)
    parser.add_argument('--package', type=Path, default=DEFAULT_PACKAGE)
    parser.add_argument('--render-node', type=Path)
    parser.add_argument('--runtime-root', type=Path, default=Path('/var/tmp'))
    parser.add_argument('--fault-first', action='store_true', help='expect a trap at x=32 (lifecycle fixture)')
    parser.add_argument('--case', choices=('baseline', 'fractional', 'edge', 'fractional-edge'),
                        default='baseline')
    parser.add_argument('--transform', type=int, choices=range(8), default=0,
                        help='Wayland output transform (0 normal, 1/2/3 rotations, 4-7 mirrored)')
    parser.add_argument('--mesa-es30', action='store_true', help='use the private Mesa llvmpipe path')
    args = parser.parse_args()
    package = args.package.resolve(strict=True)
    manifest = json.loads(package.read_text())
    capability = manifest.get('event_capabilities', {}).get('close', {})
    require('close' in manifest.get('events', []) and
            'retained_close_recenter' in capability.get('required', []),
            ('package must require Close recenter', str(package)))
    software = args.mesa_es30 or os.environ.get('HYPRIMATE_EVIDENCE_BACKEND') == 'drm-vkms'
    node = args.render_node if software else evidence.resolve_render_node(args.render_node)
    out = args.output.resolve()
    result = evidence.session_run(out, args.plugin.resolve(strict=True), node, 'native',
                                  lambda session: verify(session, package, args.case, args.fault_first, args.transform),
                                  es30=args.mesa_es30, runtime_root=args.runtime_root.resolve(strict=True))
    result['package'] = str(package)
    result['package_sha256'] = evidence.construction.digest(package)
    result['plugin_sha256'] = evidence.construction.digest(args.plugin)
    log = (out / 'private-hyprland.log').read_text(errors='replace')
    copies = re.findall(r'shader close source copies=(\d+) copy_bytes=(\d+)', log)
    require(len(copies) == 1 + args.fault_first and all(n == '1' for n, _ in copies),
            ('expected one isolated source copy per event', copies))
    if args.fault_first:
        require('shader close instance fault:' in log and 'wasm trap' in log,
                'no guest trap diagnostic for the deliberately faulty Close')
    result['crop_copy_bytes'] = [int(size) for _, size in copies]
    evidence.save(out / 'observations.json', result)
    print('Retained Close recenter witness written to', out)


if __name__ == '__main__':
    main()

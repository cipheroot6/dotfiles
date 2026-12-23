#!/usr/bin/env python3
"""Verify live Claw Close rendering in a private compositor."""
import argparse
import json
from pathlib import Path
import time

from PIL import Image, ImageChops

import compute_evidence as evidence
from cube_package_evidence import configure, difference
from swarm_close_evidence import count_frames, profile, require
from swarm_open_evidence import ORIGIN, SIZE, changed_pixels_outside, stable_wallpaper


DURATION_MS = 2200
OFFSETS = (.05, .12, .30, .50, .70, .90, 1.10, 1.35, 1.60, 1.90)
CASES = (('default-a', {}), ('default-b', {}), ('dense', {'swipes': 3, 'talons': 4}))


def changed_in(image, background, box, threshold=18):
    w, h = image.size
    x0, y0, x1, y1 = box
    crop = (max(0, min(x0, w)), max(0, min(y0, h)), max(0, min(x1, w)), max(0, min(y1, h)))
    delta = ImageChops.difference(image.crop(crop), background.crop(crop))
    r, g, b = delta.split()
    return sum(ImageChops.lighter(ImageChops.lighter(r, g), b).histogram()[threshold:])


def contact_sheet(frames, path):
    width, height = (n // 2 for n in frames[0].size)
    sheet = Image.new('RGB', (5 * width, ((len(frames) + 4) // 5) * height))
    for i, frame in enumerate(frames):
        sheet.paste(frame.resize((width, height), Image.Resampling.LANCZOS),
                    (i % 5 * width, i // 5 * height))
    sheet.save(path)


def verify(session, manifest):
    monitor = session.monitor()
    require((monitor['width'], monitor['height'], monitor['scale'], monitor['transform']) == (1280, 960, 1, 0),
            ('expected integral private output', monitor))
    background = stable_wallpaper(session)
    width, height = background.size
    observations, variety = {}, []
    for case, params in CASES:
        configure(session, ('workspace={enabled=false},window={enabled=true,style="liquid",'
                            'movement={enabled=false},open={enabled=false},close={enabled=true,'
                            f'effect={json.dumps(str(manifest))},effect_duration={DURATION_MS},'
                            f'effect_parameters={json.dumps(json.dumps(params))}'
                            '},move={effect=""},resize={effect=""}}'))
        session.hc('eval', 'hl.animation({leaf="windowsMove",enabled=false}); '
                           'hl.animation({leaf="fade",enabled=false})')
        log_start = session.instance_log.stat().st_size
        session.hc('hyprimate:profile', 'start')
        client = session.open('claw', image=True)
        require(tuple(client['at']) == ORIGIN and tuple(client['size']) == SIZE,
                (case, 'unexpected client geometry', client))
        x, y = ORIGIN
        x1, y1 = x + SIZE[0], y + SIZE[1]
        source = (x, y, x1, y1)
        time.sleep(.7)
        started = time.monotonic()
        session.close('claw')
        frames, samples = [], []
        for index, offset in enumerate(OFFSETS):
            time.sleep(max(0, started + offset - time.monotonic()))
            requested = time.monotonic() - started
            frame = session.snap(f'{case}-close-{index:02d}')
            captured = time.monotonic() - started
            frames.append(frame)
            samples.append(dict(offset=offset, requested_at=requested, captured_at=captured,
                                outside=changed_pixels_outside(frame, background, source),
                                below=changed_in(frame, background, (0, y1, width, height)),
                                above=changed_in(frame, background, (0, 0, width, y - 60))))
        contact_sheet(frames, session.out / f'{case}-close-contact.png')
        if case.startswith('default-'):
            variety.append(frames[OFFSETS.index(.70)])

        # A pose can look empty before the lifecycle owner completes.
        time.sleep(max(0, started + DURATION_MS / 1000 + .3 - time.monotonic()))

        def clean_output():
            current = session.snap(f'{case}-settled')
            return current if difference(current, background) == 0 else None

        evidence.until(clean_output, session.hypr)
        report = profile(session, 'stop')
        evidence.save(session.out / f'{case}-profile.json', report)
        with session.instance_log.open('rb') as stream:
            stream.seek(log_start)
            fallback = [line for line in stream.read().decode(errors='replace').splitlines()
                        if 'using native fallback' in line]
        drawn = count_frames(report, 'close', 'shader')
        result = dict(close_draws=drawn, samples=samples, exact_final_erase=True,
                      fallback_lines=fallback, source_box=source)
        evidence.save(session.out / f'{case}-metrics.json', result)
        require(drawn > 4 and not fallback, (case, 'shader close route', drawn, fallback))
        require(max(sample['outside'] for sample in samples[:2]) <= 50,
                (case, 'early cuts escaped the window', samples[:2]))
        require(max(sample['below'] for sample in samples[2:7]) >= 2000,
                (case, 'not enough falling material below the window', samples))
        require(max(sample['above'] for sample in samples) <= .02 * SIZE[0] * SIZE[1],
                (case, 'too much material above the window', samples))
        observations[case] = result

    different = changed_in(*variety, (0, 0, width, height))
    require(different >= 5000, ('two default Close events look alike at 0.70s', different))
    return dict(observations=observations, default_changed_pixels=different,
                version=json.loads(session.hc('-j', 'version')))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('output', type=Path)
    parser.add_argument('--plugin', type=Path, required=True)
    parser.add_argument('--render-node', type=Path,
                        help='override the active compositor GPU DRM render node')
    parser.add_argument('--package', type=Path, required=True)
    args = parser.parse_args()
    plugin = args.plugin.resolve(strict=True)
    node = evidence.resolve_render_node(args.render_node)
    manifest = args.package.resolve(strict=True)
    result = evidence.session_run(args.output.resolve(), plugin, node, 'native',
                                  lambda session: verify(session, manifest))
    result['plugin_sha256'] = evidence.construction.digest(plugin)
    result['package_sha256'] = evidence.construction.digest(manifest)
    evidence.save(args.output / 'observations.json', result)
    print(f'Claw Close evidence written to {args.output}', flush=True)


if __name__ == '__main__':
    main()

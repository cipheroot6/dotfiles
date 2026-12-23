#!/usr/bin/env python3
"""Build labeled and blinded visual comparisons from Burn staged evidence.

Usage: burn_perceptual_compare.py OUTPUT [--input /tmp/bu-final10]
The blind key is written separately; do not open it before inspecting blind.html.
"""
import argparse
import html
import json
import random
import secrets
import shutil
from pathlib import Path

from PIL import Image, ImageDraw, ImageOps


MODES = ('native', 'package')
PHASES = ('open', 'move', 'resize', 'close')
MAX_TIME_GAP = 0.15
THUMB = (480, 270)


def captures(root, phase, kind):
    data = root['data'].get('phases', {}).get(phase, {})
    if kind == 'stage':
        entries = data.get('samples', [])
        time_key = 'at_s'
    else:
        entries = data.get('aftermath_retirement_wait', {}).get('timed_captures', [])
        time_key = 'elapsed_seconds'
    result = []
    for entry in entries:
        image, timestamp = entry.get('image'), entry.get(time_key)
        if isinstance(image, str) and isinstance(timestamp, (int, float)):
            path = root['dir'] / image
            if path.is_file():
                result.append({'path': path, 'time': timestamp, 'name': image})
    return sorted(result, key=lambda item: item['time'])


def pair_samples(left, right):
    """Pair nearest unused samples within the explicit timing tolerance."""
    candidates = sorted((abs(a['time'] - b['time']), i, j)
                        for i, a in enumerate(left) for j, b in enumerate(right)
                        if abs(a['time'] - b['time']) <= MAX_TIME_GAP)
    pairs, used_left, used_right = [], set(), set()
    for _, i, j in candidates:
        if i not in used_left and j not in used_right:
            pairs.append((left[i], right[j]))
            used_left.add(i)
            used_right.add(j)
    pairs.extend((a, None) for i, a in enumerate(left) if i not in used_left)
    pairs.extend((None, b) for j, b in enumerate(right) if j not in used_right)
    return sorted(pairs, key=lambda pair: min(item['time'] for item in pair if item))


def build_rows(roots):
    rows = []
    for blur in ('off', 'on'):
        runs = {mode: roots[blur, mode] for mode in MODES}
        for phase in (*PHASES, 'aftermath'):
            kind = 'aftermath' if phase == 'aftermath' else 'stage'
            actual_phase = 'close' if phase == 'aftermath' else phase
            samples = {mode: captures(runs[mode], actual_phase, kind) for mode in MODES}
            pairs = pair_samples(samples['native'], samples['package'])
            if not pairs:
                pairs = [(None, None)]
            for index, (native, package) in enumerate(pairs, 1):
                rows.append({'blur': blur, 'phase': phase, 'index': index,
                             'basis': 'time since seal' if kind == 'aftermath' else 'time since action start',
                             'images': {'native': native, 'package': package},
                             'routes': {mode: runs[mode]['data'].get('phases', {}).get(actual_phase, {}).get('observed_route', 'unavailable') for mode in MODES}})
        images = {}
        for mode in MODES:
            data = runs[mode]['data'].get('phases', {}).get('close', {})
            name = data.get('final_image')
            path = runs[mode]['dir'] / name if isinstance(name, str) else None
            images[mode] = {'path': path, 'name': name, 'time': None} if path and path.is_file() else None
        rows.append({'blur': blur, 'phase': 'cleanup', 'index': 1,
                     'basis': 'settled close final; no comparable timestamp recorded',
                     'images': images, 'routes': {mode: runs[mode]['data'].get('phases', {}).get('close', {}).get('observed_route', 'unavailable') for mode in MODES}})
    return rows


def describe(item, row, mode, blind):
    if not item:
        return 'Unavailable: no capture matched within the timing limit or no capture was recorded.'
    timing = f"{item['time']:.3f} s" if item['time'] is not None else 'time not recorded'
    if blind:
        return timing
    route = row['routes'][mode]
    status = 'unsupported or unobserved renderer receipt' if route == 'unavailable' else f'observed route: {route}'
    return f"{item['path']} — {timing}; {status}"


def render(output, rows, blind, assignments):
    name = 'blind' if blind else 'labeled'
    image_dir = output / (name + '-images')
    image_dir.mkdir(parents=True, exist_ok=True)
    cards = []
    sheet_rows = []
    for number, row in enumerate(rows, 1):
        modes = assignments[number - 1] if blind else MODES
        cells = []
        sheet_cells = []
        for column, mode in enumerate(modes):
            item = row['images'][mode]
            label = ('A', 'B')[column] if blind else mode.capitalize()
            text = describe(item, row, mode, blind)
            if item:
                target = f'{number:03d}-{column}.png'
                shutil.copyfile(item['path'], image_dir / target)
                with Image.open(item['path']) as source:
                    thumb = ImageOps.contain(source.convert('RGB'), THUMB)
                image_html = f'<img src="{image_dir.name}/{target}" alt="{html.escape(label)} capture">'
            else:
                thumb = Image.new('RGB', THUMB, '#333333')
                image_html = '<div class="missing">No matched capture</div>'
            canvas = Image.new('RGB', THUMB, '#202020')
            canvas.paste(thumb, ((THUMB[0] - thumb.width) // 2, (THUMB[1] - thumb.height) // 2))
            sheet_cells.append((canvas, label, text))
            cells.append(f'<div><strong>{label}</strong><p>{html.escape(text)}</p>{image_html}</div>')
        heading = f"Blur {row['blur']} — {row['phase'].capitalize()} {row['index']}"
        cards.append(f'<section><h2>{html.escape(heading)}</h2><p>{html.escape(row["basis"])}</p><div class="pair">{"".join(cells)}</div></section>')
        sheet_rows.append((heading, row['basis'], sheet_cells))
    page = f'''<!doctype html><html lang="en"><meta charset="utf-8"><title>Burn visual comparison — {name}</title>
<style>body{{font:16px sans-serif;background:#181818;color:#eee;margin:2em}} section{{border-top:1px solid #777;padding:1em 0}} .pair{{display:grid;grid-template-columns:1fr 1fr;gap:1em}} img{{width:100%;height:auto}} .missing{{background:#333;padding:5em 1em}} p{{overflow-wrap:anywhere}}</style>
<h1>Burn visual comparison — {name}</h1><p>Independent runs, not synchronized frames. Stage timestamps are recorded after capture and client lookup, relative to action start; aftermath timestamps are after capture relative to seal. Action duration and capture latency differ. Pairs are nearest unused samples within {MAX_TIME_GAP:.2f} s, not proof of identical animation progress. Move/resize actions may have ended before sampling. Missing samples are not synthesized. Cleanup is a later settled image, not proof of resource retirement. Route describes receipts, not pixel provenance. These images are for human inspection, not a similarity verdict or performance measurement.</p>{''.join(cards)}</html>'''
    (output / f'{name}.html').write_text(page, encoding='utf-8')
    width = THUMB[0] * 2 + 30
    row_height = THUMB[1] + 85
    sheet = Image.new('RGB', (width, row_height * len(sheet_rows)), '#181818')
    draw = ImageDraw.Draw(sheet)
    for index, (heading, basis, cells) in enumerate(sheet_rows):
        y = index * row_height
        draw.text((10, y + 5), heading, fill='white')
        draw.text((10, y + 22), basis, fill='#cccccc')
        for column, (image, label, text) in enumerate(cells):
            x = 10 + column * (THUMB[0] + 10)
            draw.text((x, y + 40), f'{label}: {text[:70]}', fill='white')
            sheet.paste(image, (x, y + 60))
    sheet.save(output / f'{name}-contact.png')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('output', type=Path)
    parser.add_argument('--input', type=Path, default=Path('/tmp/bu-final10'), help='root containing blur-on/off native/package staged evidence')
    args = parser.parse_args()
    roots = {}
    for blur in ('off', 'on'):
        for mode in MODES:
            directory = args.input / f'blur-{blur}' / mode
            data = json.loads((directory / 'staged-results.json').read_text(encoding='utf-8'))
            if data.get('mode') != mode or data.get('blur') is not (blur == 'on'):
                parser.error(f'mismatched evidence metadata in {directory}')
            roots[blur, mode] = {'dir': directory, 'data': data}
    rows = build_rows(roots)
    rng = random.Random(secrets.randbits(128))
    assignments = [rng.sample(MODES, 2) for _ in rows]
    args.output.mkdir(parents=True, exist_ok=True)
    render(args.output, rows, False, assignments)
    render(args.output, rows, True, assignments)
    key = [{'row': i, 'blur': row['blur'], 'phase': row['phase'], 'index': row['index'],
            'A': order[0], 'B': order[1]} for i, (row, order) in enumerate(zip(rows, assignments), 1)]
    (args.output / 'blind-key.json').write_text(json.dumps(key, indent=2) + '\n', encoding='utf-8')


if __name__ == '__main__':
    main()

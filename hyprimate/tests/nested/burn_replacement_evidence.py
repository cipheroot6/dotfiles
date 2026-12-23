#!/usr/bin/env python3
"""Record stock Burn producer replacement on an independent outer display.

The two owners occupy disjoint regions. Outer captures distinguish visible old-
scope repair from continued replacement rendering; compositor receipts correlate
the producer generations. This is not a replay of stale callbacks.
"""
import argparse
import hashlib
import json
from pathlib import Path
import re
import shutil
import sys
import tempfile
import time

from PIL import ImageChops

import compute_evidence as evidence
from burn_capture_exclusion import (PrivateDisplaySession, enter_private_network_namespace,
                                    fields, private_session, same_seal)
from cube_package_evidence import configure


DURATION = 6000
SCOPE_KEYS = ('output', 'incarnation', 'generation', 'declaration')


def lines_from(path, offset):
    with path.open('rb') as stream:
        stream.seek(offset)
        return stream.read().decode(errors='replace').splitlines()


def wait_for(session, offset, find, description, timeout=20):
    deadline = time.monotonic() + timeout
    while True:
        lines = lines_from(session.out / 'hyprland.log', offset)
        value = find(lines)
        if value is not None:
            return value
        if session.hypr.poll() is not None or time.monotonic() >= deadline:
            raise RuntimeError(f'{description} not observed; inspect hyprland.log')
        time.sleep(.02)


def owner_mapping(lines, window):
    address = int(window['address'], 16)
    matches = [(m.group(1), line) for line in lines
               if '[hyprimate] smoke-evidence mapped' in line
               if (m := re.search(r'\bwindow=(\d+)\s+address=(0x[0-9a-fA-F]+)\b', line))
               and int(m.group(2), 16) == address]
    owners = {owner for owner, _ in matches}
    return (next(iter(owners)), [line for _, line in matches]) if len(owners) == 1 else None


def detached(lines, owner, generation=None):
    for si, seal in enumerate(lines):
        v = fields(seal)
        if ('[hyprimate] scoped proof sealed reason=owner_detached ' not in seal or
                v.get('owner') != owner or not all(k in v for k in SCOPE_KEYS) or
                (generation is not None and v['generation'] != generation)):
            continue
        for di in range(si + 1, len(lines)):
            draw = lines[di]
            submission = fields(draw).get('submission')
            if (not re.search(r'\[hyprimate\] continuation draw placement=post_(?:windows|wallpaper) ', draw) or
                    not submission or not same_seal(draw, seal)):
                continue
            for promotion in lines[di + 1:]:
                if ('[hyprimate] continuation result promoted ' in promotion and
                        fields(promotion).get('submission') == submission and same_seal(promotion, seal)):
                    return {'seal': seal, 'draw': draw, 'promotion': promotion}
    return None


def producer_submission(lines, owner, seal):
    """Join an accepted observation to its producer packet and promoted draw."""
    scope = fields(seal)
    for index, packet in enumerate(lines):
        p = fields(packet)
        if ('[hyprimate] continuation packet ' not in packet or p.get('owner') != owner or
                p.get('generation') != scope['generation'] or
                p.get('declaration') != scope['declaration'] or
                not all(p.get(k) for k in ('producer', 'revision', 'submission'))):
            continue
        accepted = next((line for line in lines[:index]
                         if '[hyprimate] scoped observation accepted reason=current_output ' in line
                         and fields(line).get('owner') == owner
                         and fields(line).get('revision') == p['revision']), None)
        if not accepted:
            continue
        for di in range(index + 1, len(lines)):
            draw = lines[di]
            if (not re.search(r'\[hyprimate\] continuation draw placement=post_(?:windows|wallpaper) ', draw) or
                    not same_seal(draw, seal) or fields(draw).get('submission') != p['submission']):
                continue
            promotion = next((line for line in lines[di + 1:]
                              if '[hyprimate] continuation result promoted ' in line
                              and same_seal(line, seal)
                              and fields(line).get('submission') == p['submission']), None)
            if promotion:
                return {'accepted_observation': accepted, 'packet': packet,
                        'draw': draw, 'promotion': promotion, 'producer': p['producer']}
    return None


def select_package(session, manifest):
    selection = 'effect=' + json.dumps(str(manifest)) + f',effect_duration={DURATION}'
    configure(session, 'workspace={enabled=false},window={enabled=true,style="burn",'
              'movement={enabled=false},open={enabled=true,' + selection + '},'
              'close={enabled=true,' + selection + '}}')
    for phase in ('open', 'close'):
        option = json.loads(session.hc('-j', 'getoption', f'plugin:hyprimate:window:{phase}:effect'))
        if option.get('str') != str(manifest):
            raise RuntimeError(('package selection did not stick', phase, option))


def observe(session, original, replacement):
    log = session.out / 'hyprland.log'
    result = {'limitations': [
        'Outer captures independently observe KWin pixels; submission receipts do not by themselves prove pixel provenance.',
        'No inner screencopy is requested; capture exclusion is tested by burn_capture_exclusion.py.',
        'Replacement may serialize normal old-scope completion before the new promotion; explicit producer revocation and replay are covered by unit tests.']}

    def save():
        evidence.save(session.out / 'staged-replacement.json', result)

    def retired(lines, seal):
        return any('[hyprimate] sealed continuation retired ' in line and same_seal(line, seal)
                   for line in lines)

    session.hc('dismissnotify', '-1')
    time.sleep(1.5)
    baseline = session.outer_snap('outer-background')
    select_package(session, original)
    time.sleep(.5)
    start = log.stat().st_size
    first = session.open(101)
    second = session.open(102)
    # Map both owners before either Close so client startup cannot consume the
    # first aftermath's bounded lifetime. Their regions remain disjoint.
    session.move(second, 700, 520)
    time.sleep(2.5)
    placed = session.lookup(102)
    if not placed or placed['at'] != [700, 520]:
        raise RuntimeError(('replacement owner did not reach its disjoint position', placed))
    owner2, mapping2 = wait_for(session, start, lambda lines: owner_mapping(lines, second),
                                'second owner mapping')
    session.close(101)
    owner1, mapping1 = wait_for(session, start, lambda lines: owner_mapping(lines, first), 'first owner mapping')
    replacement_offset = log.stat().st_size
    select_package(session, replacement)
    result['replacement_request_offset'] = replacement_offset
    second_start = log.stat().st_size
    session.close(102)
    if owner1 == owner2:
        raise RuntimeError('the second fixture did not acquire a distinct owner identity')
    first_tail = wait_for(session, start, lambda lines: detached(lines, owner1), 'first sealed promotion')
    first_producer = wait_for(session, start, lambda lines: producer_submission(lines, owner1, first_tail['seal']),
                              'first accepted producer submission')
    first_image = session.outer_snap('outer-first-promoted')
    if retired(lines_from(log, start), first_tail['seal']):
        raise RuntimeError('first scope retired before its independent outer capture completed')
    first_difference = ImageChops.difference(first_image, baseline).getbbox()
    if not first_difference:
        raise RuntimeError('first promoted scope has no visible outer difference')
    result['first'] = {'owner': owner1, 'mapping': mapping1, **first_tail,
                       'producer_submission': first_producer,
                       'promoted_difference_bbox': first_difference}
    save()

    second_tail = wait_for(session, second_start, lambda lines: detached(lines, owner2), 'second sealed promotion')
    if fields(second_tail['seal'])['generation'] == fields(first_tail['seal'])['generation']:
        raise RuntimeError('replacement did not produce a distinct prepared generation')
    second_producer = wait_for(session, second_start,
        lambda lines: producer_submission(lines, owner2, second_tail['seal']), 'second accepted producer submission')
    if first_producer['producer'] == second_producer['producer']:
        raise RuntimeError('replacement did not produce a distinct producer identity')
    second_image = session.outer_snap('outer-replacement-promoted')
    if not ImageChops.difference(second_image, baseline).getbbox():
        raise RuntimeError('replacement promoted scope has no visible outer difference')
    result['second'] = {'owner': owner2, 'mapping': mapping2, **second_tail,
                        'producer_submission': second_producer, 'window': placed}

    retirement = wait_for(session, replacement_offset, lambda lines: next((line for line in lines
        if '[hyprimate] sealed continuation retired reason=' in line
        and same_seal(line, first_tail['seal'])), None), 'old scope retirement after replacement')
    after = lines_from(log, replacement_offset)
    result['old_scope_retirement'] = retirement
    result['replacement_semantics'] = (
        'distinct producer and generation; old scope retired after replacement promotion'
        if after.index(retirement) > after.index(second_tail['promotion']) else
        'distinct producer and generation; old scope completed before serialized replacement promotion')
    save()

    time.sleep(.5)
    repaired = session.outer_snap('outer-old-retired')
    old_region = (0, 0, 600, 500)
    replacement_region = (640, 500, 1280, 960)
    old_remaining = ImageChops.difference(repaired.crop(old_region), baseline.crop(old_region)).getbbox()
    replacement_remaining = ImageChops.difference(
        repaired.crop(replacement_region), baseline.crop(replacement_region)).getbbox()
    if old_remaining:
        raise RuntimeError(('old scope left residual outer pixels after retirement', old_remaining))
    if not replacement_remaining:
        raise RuntimeError('replacement scope was not visible after old-scope repair')

    after = lines_from(log, replacement_offset)
    retired_index = after.index(retirement)
    late = [line for line in after[retired_index + 1:] if same_seal(line, first_tail['seal']) and
            ('[hyprimate] continuation draw ' in line or '[hyprimate] continuation result promoted ' in line)]
    if late:
        raise RuntimeError(('old scope drew or promoted after retirement', late))
    damage = [line for line in after[retired_index + 1:] if '[hyprimate] stock damage ' in line
              and fields(line).get('monitor') == fields(first_tail['seal'])['output']]
    result['old_scope_after_retirement'] = {'late_draws_or_promotions': late,
        'damage_requests': damage, 'old_region': old_region,
        'replacement_region': replacement_region,
        'old_region_difference_bbox': old_remaining,
        'replacement_region_difference_bbox': replacement_remaining,
        'repair': 'observed: old region restored while disjoint replacement remains visible'}
    save()
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('output', type=Path)
    parser.add_argument('--plugin', required=True, type=Path)
    parser.add_argument('--package', required=True, type=Path, help='staged Burn effect.json')
    parser.add_argument('--render-node', type=Path,
                        help='override the active compositor GPU DRM render node')
    parser.add_argument('--runtime-root', type=Path)
    parser.add_argument('--private-net-parent', help=argparse.SUPPRESS)
    args = parser.parse_args()
    enter_private_network_namespace(sys.argv, args.private_net_parent)
    plugin, manifest = (p.resolve(strict=True) for p in (args.plugin, args.package))
    node = evidence.resolve_render_node(args.render_node)
    if not plugin.is_file() or not manifest.is_file():
        parser.error('expected plugin and manifest files')
    spec = json.loads(manifest.read_text())
    if not {'open', 'close'}.issubset(spec.get('events', [])):
        parser.error('package must declare open and close events')
    parameter = spec.get('parameters', {}).get('scorch_opacity', {})
    if parameter.get('type') != 'float' or not (parameter.get('min', 1) <= .25 <= parameter.get('max', 0)):
        parser.error('package must expose a scorch_opacity float with .25 in range')
    old_default = parameter.get('default')
    parameter['default'] = .25 if old_default != .25 else .5
    if not parameter['min'] <= parameter['default'] <= parameter['max']:
        parser.error('package scorch_opacity range cannot accommodate a distinct safe default')
    output = args.output.resolve()
    output.mkdir(parents=True, exist_ok=False)
    root = args.runtime_root.resolve(strict=True) if args.runtime_root else Path('/tmp')
    with tempfile.TemporaryDirectory(prefix='burn-replacement-') as temp:
        package = Path(temp) / 'package'
        shutil.copytree(manifest.parent, package)
        replacement = package / manifest.name
        replacement.write_text(json.dumps(spec, indent=2) + '\n')
        with private_session(output, plugin, node, root,
                             session_type=PrivateDisplaySession) as session:
            result = observe(session, manifest, replacement)
        after = lines_from(output / 'hyprland.log', result['replacement_request_offset'])
        retired_index = after.index(result['old_scope_retirement'])
        late = [line for line in after[retired_index + 1:]
                if same_seal(line, result['first']['seal']) and
                ('[hyprimate] continuation draw ' in line or
                 '[hyprimate] continuation result promoted ' in line)]
        if late:
            raise RuntimeError(('old scope drew or promoted through cleanup', late))
        result['old_scope_after_retirement']['observation_end'] = 'after process cleanup'
        result.update(status='observed', process_cleanup='completed', invocation=sys.argv,
            original_manifest=str(manifest), replacement_manifest=str(replacement),
            replacement_package_cleanup='temporary package removed after evidence was written',
            replacement_default={'parameter': 'scorch_opacity', 'original': old_default,
                                 'replacement': parameter['default']},
            original_sha256=hashlib.sha256(manifest.read_bytes()).hexdigest(),
            replacement_sha256=hashlib.sha256(replacement.read_bytes()).hexdigest())
        evidence.save(output / 'replacement-manifest.json', spec)
        evidence.save(output / 'replacement-observations.json', result)
    print(json.dumps(result, indent=2))


if __name__ == '__main__':
    main()

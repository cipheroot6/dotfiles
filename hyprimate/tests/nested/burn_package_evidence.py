#!/usr/bin/env python3
"""Capture native and packaged Burn lifecycle evidence in private compositors.

The four runs cover blur on/off and native/package selection. Images and profile
receipts are observations, not phase-matched similarity or performance proof.
Move and resize are reported separately when no renderer receipt is available.
"""
import argparse
import hashlib
import json
from pathlib import Path
import re
import sys
import subprocess
import time

from PIL import ImageChops

import compute_evidence as evidence
from burn_capture_exclusion import PrivateDisplaySession, enter_private_network_namespace, private_session
from cube_package_evidence import configure, difference


class LifecycleDisplaySession(PrivateDisplaySession):
    def snap(self, name):
        return self.outer_snap(name)

IDENT = 'burn-package-evidence'
DURATION = 1800


def frames(report, style):
    return sum(row.get('drawn_frames', 0) for row in report.get('styles', [])
               if row.get('domain') == 'window' and row.get('style') == style)


def verify(session, manifest, mode, blur, require_original_wallpaper_sample=False):
    session.hc('eval', 'hl.config({decoration={active_opacity=0.82,inactive_opacity=0.82,'
               'rounding=22,shadow={enabled=false},blur={enabled=' +
               ('true' if blur else 'false') + ',size=3,passes=2}}})')
    session.hc('eval', 'hl.animation({leaf="windowsMove",enabled=false}); '
               'hl.animation({leaf="fade",enabled=false})')
    selection = ('effect=' + json.dumps(str(manifest)) + ',effect_duration=' + str(DURATION)
                 if mode == 'package' else 'effect=""')
    wallpaper_settings = ('wallpaper={source_namespace="burn-evidence"},'
                          if require_original_wallpaper_sample else '')
    configure(session, wallpaper_settings + 'workspace={enabled=false},window={enabled=true,style="burn",'
              'movement={enabled=true},open={enabled=true,' + selection + '},'
              'close={enabled=true,' + selection + '},move={' + selection + '},'
              'resize={' + selection + '}}')
    for option, expected in [('decoration:blur:enabled', blur),
                             ('decoration:active_opacity', .82),
                             ('decoration:inactive_opacity', .82)]:
        value = json.loads(session.hc('-j', 'getoption', option))
        actual = value.get('bool', value.get('int')) if isinstance(expected, bool) else value.get('float')
        if actual is None or abs(actual - expected) > .0001:
            raise RuntimeError(('setting not applied', option, expected, value))
    for phase in ('open', 'close', 'move', 'resize'):
        option = f'plugin:hyprimate:window:{phase}:effect'
        value = json.loads(session.hc('-j', 'getoption', option))
        if value.get('str', '') != (str(manifest) if mode == 'package' else ''):
            raise RuntimeError(('effect selection not applied', option, value))
    if require_original_wallpaper_sample:
        value = json.loads(session.hc('-j', 'getoption',
                                      'plugin:hyprimate:wallpaper:source_namespace'))
        if value.get('str', '') != 'burn-evidence':
            raise RuntimeError(('original wallpaper source namespace not applied', value))

    time.sleep(1.45)
    session.hc('dismissnotify', '-1')
    background = session.snap('background')
    observations = {'mode': mode, 'blur': blur, 'phases': {},
                    'continuation_scope': {
                        'producer_acceptance': 'Current-output acceptance receipts are reported when available; owner-revocation acceptance is matched to the painted owner.',
                        'cross_output_denial': 'See cross-output case; geometry alone is not a denial receipt.',
                        'protection_denial': 'See owner-revocation case; protection readback alone is not a denial receipt.',
                        'independent_paint': 'Post-close paint and commit receipts are recorded separately from sampled images; neither proves pixel provenance.',
                        'cleanup': 'Terminal receipts and settled images are observations, not proof of resource retirement.'},
                    'limitations': ['Frame receipts and sampled images do not establish phase-matched parity or performance.',
                                    'Window style counts cover the whole phase interval, not necessarily only the fixture window.',
                                    'A native fallback diagnostic describes component passthrough, not a built-in Burn draw or proof of compositor paint.',
                                    'No receipt for move or resize is reported as unavailable, not as a successful package draw.']}
    evidence.save(session.out / 'staged-results.json', observations)
    stderr_log = session.out / 'hyprland.log'

    def scoped_receipts(start, end, marker):
        with stderr_log.open('rb') as stream:
            stream.seek(start)
            text = stream.read(end - start).decode(errors='replace')
        return [line for line in text.splitlines()
                if re.search(re.escape(marker) + r'(?=\s|$)', line)]

    def scoped_result(start, end, marker, reason, scope):
        receipts = scoped_receipts(start, end, marker)
        return {'status': 'receipt observed' if receipts else 'unavailable: no matching receipt',
                'reason': reason, 'scope': scope, 'receipts': receipts}

    def fields(line):
        return dict(re.findall(r'(\w+)=(\d+)', line))

    def original_wallpaper_sample_for_draw(lines, draw):
        if 'placement=post_wallpaper ' not in draw:
            return None
        expected = fields(draw)
        if expected.get('output') is None or expected.get('submission') is None:
            return None
        for line in lines:
            if '[hyprimate] continuation original wallpaper sampled ' not in line:
                continue
            actual = fields(line)
            if (actual.get('output') == expected['output'] and
                    actual.get('submission') == expected['submission']):
                return line
        return None

    def fixture_owner(start, end, window):
        lines = scoped_receipts(start, end, '[hyprimate] smoke-evidence mapped')
        address = int(window['address'], 16)
        matches = []
        for line in lines:
            match = re.search(r'\bwindow=(\d+)\s+address=(0x[0-9a-fA-F]+)\b', line)
            if match and int(match.group(2), 16) == address:
                matches.append((match.group(1), line))
        ids = {owner for owner, _ in matches}
        result = {'address': window['address'], 'receipts': [line for _, line in matches]}
        if len(ids) == 1:
            result.update(status='host window identity observed', owner_id=ids.pop(),
                          identity_source='mapped_address')
        else:
            result['status'] = ('unavailable: ambiguous host window identity' if ids else
                                'unavailable: no host mapping for fixture window')
        return result

    def wait_owner_continuation(start, window):
        deadline = time.monotonic() + 2.0
        while True:
            end = stderr_log.stat().st_size
            identity = fixture_owner(start, end, window)
            owner = identity.get('owner_id')
            receipts = scoped_receipts(
                start, end, '[hyprimate] scoped observation accepted reason=current_output')
            receipts = [line for line in receipts if owner is not None and fields(line).get('owner') == owner]
            if receipts:
                return identity, {'status': 'current-output admission observed',
                                  'acceptance_receipts': receipts}
            if time.monotonic() >= deadline or session.hypr.poll() is not None:
                return identity, {'status': 'unavailable: no matching current-output admission',
                                  'acceptance_receipts': receipts}
            time.sleep(.05)

    def interval_lines(start, end=None):
        with stderr_log.open('rb') as stream:
            stream.seek(start)
            return stream.read(None if end is None else end - start).decode(
                errors='replace').splitlines()

    def wait_receipt(start, predicate, timeout=1.0):
        deadline = time.monotonic() + timeout
        while True:
            matches = [line for line in interval_lines(start) if predicate(line)]
            if matches or time.monotonic() >= deadline or session.hypr.poll() is not None:
                return matches
            time.sleep(.02)
    def close_request_identity(identity, start):
        if identity.get('owner_id') is not None:
            return
        requests = wait_receipt(start, lambda line: '[hyprimate] close request ' in line, .5)
        ids = {fields(line)['window'] for line in requests if 'window' in fields(line)}
        if len(ids) == 1:
            identity.update(status='host window identity observed', owner_id=ids.pop(),
                            identity_source='close_request', receipts=requests)
        elif ids:
            identity['status'] = 'unavailable: ambiguous close request identity'



    def wait_owner_seal(start, identity, timeout=8.0):
        owner = identity.get('owner_id')
        seals = wait_receipt(start, lambda line:
            '[hyprimate] scoped proof sealed reason=owner_detached ' in line and
            (owner is None or fields(line).get('owner') == owner), timeout)
        if seals and owner is None:
            owner = fields(seals[0]).get('owner')
            if owner is not None:
                identity.update(status='host window identity observed', owner_id=owner,
                                identity_source='seal_in_interval', receipts=[seals[0]])
        return seals

    def wait_aftermath_terminal(start, seal, seal_time):
        deadline = seal_time + 20
        samples = []
        retirement = None
        retired_at = None
        terminal = None
        while True:
            lines = interval_lines(start)
            if seal in lines:
                lines = lines[lines.index(seal) + 1:]
                for index, line in enumerate(lines):
                    if ('[hyprimate] sealed continuation retired ' in line and
                            same_seal(line, seal)):
                        if retirement is None:
                            retirement = line
                            retired_at = time.monotonic() - seal_time
                        terminal = next((candidate for candidate in lines[index + 1:]
                                         if '[hyprimate] continuation terminal ' in candidate and
                                         fields(candidate).get('retired') == '1' and
                                         same_seal(candidate, seal)), None)
                        break
            now = time.monotonic()
            if terminal or now >= deadline or session.hypr.poll() is not None:
                break
            if retirement is None and len(samples) < 3 and now >= seal_time + (.2, .7, 1.2)[len(samples)]:
                name = f'close-aftermath-{len(samples):02d}'
                image = session.snap(name)
                samples.append({'image': name + '.png', 'elapsed_seconds': time.monotonic() - seal_time,
                                'background_difference': difference(image, background),
                                'difference_bbox': ImageChops.difference(image, background).getbbox()})
            time.sleep(.02)
        return {'retirement': retirement, 'terminal': terminal,
                'seal_to_retirement_seconds': retired_at,
                'timed_captures': samples,
                'status': 'observed' if terminal else
                          'unavailable: matching retirement and terminal not observed within 20 seconds'}

    def same_seal(line, seal):
        keys = ('output', 'incarnation', 'generation', 'declaration')
        values = fields(seal)
        candidate = fields(line)
        return all(key in values and candidate.get(key) == values[key] for key in keys)

    def detached_report(lines, owner, seal, final_difference):
        result = {}
        position = -1

        def step(name, predicate, why):
            nonlocal position
            found = next(((i, line) for i, line in enumerate(lines)
                          if i > position and predicate(line)), None)
            if found:
                position, line = found
                result[name] = {'status': 'observed', 'receipt': line}
            else:
                result[name] = {'status': 'unavailable: ' + why}
            return bool(found)

        def owner_line(line):
            return owner is not None and fields(line).get('owner') == owner

        seal_index = next((i for i, line in enumerate(lines) if seal is not None and line == seal), None)
        before_seal = lines[:seal_index] if seal_index is not None else lines

        def prerequisite(name, predicate, why):
            receipt = next((line for line in before_seal if predicate(line)), None)
            result[name] = ({'status': 'observed', 'receipt': receipt} if receipt else
                            {'status': 'unavailable: ' + why})
            return receipt is not None

        approved = prerequisite('close_approval', lambda line: owner_line(line) and
                                ('[hyprimate] close approval matched ' in line or
                                 '[hyprimate] scoped observation accepted reason=current_output ' in line),
                                'no matching owner approval or acceptance before seal')
        ended = prerequisite('close_record_ended', lambda line: owner is not None and
                             '[hyprimate] smoke-evidence end ' in line and
                             fields(line).get('window') == owner and
                             fields(line).get('life') == '2' and
                             fields(line).get('ownership') == '0' and
                             fields(line).get('why') == '0' and
                             fields(line).get('fadeout', '0') != '0',
                             'no completed owned close record with a fadeout before seal')
        sealed = seal_index is not None
        result['proof_sealed'] = ({'status': 'observed', 'receipt': seal} if sealed else
                                  {'status': 'unavailable: no matching detached seal'})
        position = seal_index if sealed else len(lines)
        start = position
        address = int(close_identity.get('address', '0x0'), 16)
        tracked = []
        for index, line in enumerate(before_seal):
            match = re.search(r'\bowner=(\d+)\s+fadeout=(\d+)\s+address=(0x[0-9a-fA-F]+)\s+owner_address=(0x[0-9a-fA-F]+)', line)
            if ('[hyprimate] native fadeout tracked ' in line and match and
                    owner is not None and match.group(1) == owner and
                    address and int(match.group(4), 16) == address):
                tracked.append((index, match.group(1), match.group(2), int(match.group(3), 16), line))
        owner_expiry = next(((index, line) for index, line in enumerate(before_seal)
            if owner_line(line) and '[hyprimate] native close owner expired ' in line and
            (m := re.search(r'\baddress=(0x[0-9a-fA-F]+)', line)) and
            address and int(m.group(1), 16) == address), None)
        fadeout_expiry = None
        for index, line in enumerate(before_seal):
            match = re.search(r'\bowner=(\d+)\s+fadeout=(\d+)\s+address=(0x[0-9a-fA-F]+)', line)
            if '[hyprimate] native fadeout expired ' not in line or not match:
                continue
            if any(index > tracked_index and match.group(1) == owner_id and
                   match.group(2) == fadeout_id and int(match.group(3), 16) == fadeout_address
                   for tracked_index, owner_id, fadeout_id, fadeout_address, _ in tracked):
                fadeout_expiry = (index, line)
                break
        owner_expired = owner_expiry[1] if owner_expiry else None
        fadeout_expired = fadeout_expiry[1] if fadeout_expiry else None
        expiries_before_seal = (sealed and owner_expiry is not None and fadeout_expiry is not None and
                                owner_expiry[0] < seal_index and fadeout_expiry[0] < seal_index)
        result['owner_destroyed'] = {'status': 'observed' if owner_expired else
            'unavailable: no matching weak owner expiry before seal',
            'receipt': owner_expired}
        result['native_fadeout_destruction'] = {
            'status': 'observed' if owner_expired and fadeout_expired else
            'unavailable: matching weak owner and tracked fadeout expiry not both observed before seal',
            'tracked_receipts': [line for _, _, _, _, line in tracked],
            'owner_expiry': owner_expired, 'fadeout_expiry': fadeout_expired}
        ready = approved and expiries_before_seal and ended and sealed
        draws = [(i, line) for i, line in enumerate(lines) if i > start and ready and
                 re.search(r'\[hyprimate\] continuation draw placement=post_(?:windows|wallpaper) ', line) and
                 same_seal(line, seal)]
        promotions = [(i, line) for i, line in enumerate(lines) if i > start and ready and
                      '[hyprimate] continuation result promoted ' in line and
                      same_seal(line, seal)]
        pair = next(((draw, promoted) for draw in draws for promoted in promotions
                     if promoted[0] > draw[0] and
                     fields(draw[1]).get('submission') is not None and
                     fields(draw[1]).get('submission') == fields(promoted[1]).get('submission')), None)
        wallpaper_sample = original_wallpaper_sample_for_draw(lines, pair[0][1]) if pair else None
        result['original_wallpaper_sample'] = {
            'status': 'observed' if wallpaper_sample else
                      'unavailable: no successful wallpaper sample matched a detached draw',
            'receipt': wallpaper_sample}
        result['draw'] = {'status': 'observed' if draws else
                          'unavailable: no matching post-seal draw (declined or not observed)',
                          'receipts': [line for _, line in draws]}
        result['promoted'] = {'status': 'observed' if pair else
                              'unavailable: no promotion after a matching draw submission',
                              'receipts': [line for _, line in promotions]}
        result['declined_no_draw'] = {
            'status': 'no matching post-seal draw observed' if not draws else 'draw observed',
            'diagnostics': [line for line in lines[start + 1:] if
                            'continuation' in line.lower() and 'denied' in line.lower()]}
        if pair:
            position = pair[1][0]
        retired = step('retired_complete', lambda line: ready and
                       pair is not None and seal is not None and
                       '[hyprimate] sealed continuation retired reason=complete ' in line
                       and same_seal(line, seal), 'no matching complete retirement after seal')
        terminal = step('terminal', lambda line: retired and seal is not None and
                        '[hyprimate] continuation terminal ' in line and
                        fields(line).get('retired') == '1' and same_seal(line, seal),
                        'no matching retired terminal after complete retirement')
        result['final_background'] = {
            'status': ('observed' if terminal and final_difference == 0 else
                       'unavailable: terminal not observed before final snapshot' if not terminal else
                       'unavailable: final snapshot differs from background'),
            'difference': final_difference, 'image': 'close-final.png'}
        return result

    def owner_paints(start, end, owner_id):
        lines = scoped_receipts(start, end, '[hyprimate] continuation draw placement=under_owner')
        if owner_id is None:
            return {'status': 'unavailable: prior owner identity not established', 'receipts': lines}
        lines = [line for line in lines if re.search(r'\bowner=' + re.escape(owner_id) + r'(?=\s|$)', line)]
        return {'status': 'owner paint observed' if lines else 'no owner paint receipt observed',
                'receipts': lines}


    def stage(phase, action):
        log_start = session.instance_log.stat().st_size
        stderr_log = session.out / 'hyprland.log'
        stderr_start = stderr_log.stat().st_size
        if phase == 'close':
            close_interval['start'] = stderr_start
        session.hc('hyprimate:profile', 'start')
        start = time.monotonic()
        action()
        action_end_stderr = stderr_log.stat().st_size
        if phase == 'close':
            close_interval['return'] = action_end_stderr
        samples = []
        for index, offset in enumerate((.15, .4, .8, 1.3)):
            time.sleep(max(0, start + offset - time.monotonic()))
            name = f'{phase}-{index:02d}'
            image = session.snap(name)
            client = session.lookup(IDENT)
            samples.append({'image': name + '.png', 'at_s': time.monotonic() - start,
                            'geometry': {'at': client['at'], 'size': client['size']} if client else None,
                            'background_difference': difference(image, background)})
        time.sleep(max(0, start + 3.5 - time.monotonic()))
        endpoint = session.snap(phase + '-end')
        report = json.loads(session.hc('hyprimate:profile', 'stop'))
        evidence.save(session.out / (phase + '-profile.json'), report)
        with session.instance_log.open(errors='replace') as stream:
            stream.seek(log_start)
            lines = stream.read().splitlines()
        with stderr_log.open(errors='replace') as stream:
            stream.seek(stderr_start)
            continuation_lines = [line for line in stream.read().splitlines()
                                  if 'continuation' in line.lower()]
            stream.seek(action_end_stderr)
            after_action_lines = [line for line in stream.read().splitlines()
                                  if 'continuation' in line.lower()]
        painted = [line for line in continuation_lines
                   if 'hyprimate continuation candidate painted ' in line]
        committed = [line for line in continuation_lines
                     if 'hyprimate continuation committed ' in line]
        draws = [line for line in continuation_lines
                 if '[hyprimate] continuation draw placement=' in line]
        terminal = [line for line in continuation_lines
                    if '[hyprimate] continuation terminal ' in line]
        fallback = [line for line in lines if 'using native fallback' in line.lower()]
        counts = {'burn': frames(report, 'burn'), 'shader': frames(report, 'shader')}
        route = ('mixed' if counts['burn'] and counts['shader'] else
                 'shader' if counts['shader'] else 'native_burn' if counts['burn'] else 'unavailable')
        result = {'counts': counts, 'observed_route': route, 'fallback_lines': fallback,
                  'route_evidence': {
                      'built_in_burn': {'drawn_frames': counts['burn']},
                      'shader': {'drawn_frames': counts['shader']},
                      'compositor_passthrough': {
                          'status': ('component fallback diagnostic observed; compositor paint not independently confirmed'
                                     if fallback else 'unavailable: no component fallback diagnostic'),
                          'diagnostics': fallback},
                      'scope': 'window style profiler records and diagnostics within the phase interval'},
                  'close_blur_routes': [line for line in lines if 'shader close blur queued:' in line],
                  'samples': samples, 'endpoint_image': phase + '-end.png',
                  'endpoint_background_difference': difference(endpoint, background),
                  'profile': phase + '-profile.json',
                  'continuation': {
                      'candidate_painted': painted, 'committed': committed,
                      'draws': draws, 'terminal': terminal,
                      'after_action_receipts': after_action_lines,
                      'denials': [line for line in continuation_lines if 'denied' in line.lower()],
                      'other_receipts': continuation_lines,
                      'paint_status': 'receipt observed' if painted or draws else 'unavailable: no paint receipt',
                      'commit_status': 'receipt observed' if committed else 'unavailable: no commit receipt',
                      'cleanup_status': 'terminal receipt observed' if terminal else 'unavailable: no terminal receipt'}}
        if phase == 'close':
            close_interval['end'] = stderr_log.stat().st_size
        observations['phases'][phase] = result
        evidence.save(session.out / 'staged-results.json', observations)
        return endpoint

    open_start = stderr_log.stat().st_size
    opened = stage('open', lambda: session.open(IDENT, image=True))
    item = session.lookup(IDENT)
    if not item or not ImageChops.difference(opened, background).getbbox():
        raise RuntimeError(('open did not leave a visible client', observations['phases']['open']))

    move_positions = []

    def move():
        origin = session.lookup(IDENT)['at']
        move_positions.append(origin)
        for i in range(1, 9):
            session.move(item, origin[0] + 160 * i // 8, origin[1] + 80 * i // 8)
            time.sleep(.045)
            current = session.lookup(IDENT)
            if current:
                move_positions.append(current['at'])

    def resize():
        size = session.lookup(IDENT)['size']
        for i in range(1, 9):
            x, y = size[0] + 60 * i // 8, size[1] + 40 * i // 8
            session.hc('eval', f'assert(hl.dispatch(hl.dsp.window.resize({{x={x},y={y},'
                       f'relative=false,window="address:{item["address"]}"}})).ok)')
            time.sleep(.045)

    stage('move', move)
    observations['phases']['move']['mapped_motion'] = {
        'sampled_positions': move_positions,
        'status': ('observed' if len({tuple(position) for position in move_positions}) > 1
                   else 'unavailable: sampled mapped positions do not establish motion')}
    stage('resize', resize)
    close_identity = fixture_owner(open_start, stderr_log.stat().st_size, item)
    close_interval = {}
    def close_with_aftermath():
        request_start = stderr_log.stat().st_size
        session.close(IDENT)
        seals = wait_owner_seal(close_interval['start'], close_identity)
        if not seals:
            close_request_identity(close_identity, request_start)
        close_interval['seal'] = seals[0] if seals else None
        if seals:
            seal_time = time.monotonic()
            image = session.snap('close-aftermath')
            delta = difference(image, background)
            close_interval['capture'] = {
                'status': ('observed' if ImageChops.difference(image, background).getbbox() else
                           'unavailable: capture shows no difference from background'),
                'image': 'close-aftermath.png', 'background_difference': delta,
                'difference_bbox': ImageChops.difference(image, background).getbbox(),
                'seal_receipt': seals[0]}
            close_interval['retirement_wait'] = wait_aftermath_terminal(
                close_interval['start'], seals[0], seal_time)
        else:
            close_interval['capture'] = {'status': 'unavailable: no matching seal receipt'}
            close_interval['retirement_wait'] = {
                'status': 'unavailable: no matching seal receipt',
                'retirement': None, 'terminal': None,
                'seal_to_retirement_seconds': None, 'timed_captures': []}
    closed = stage('close', close_with_aftermath)
    observations['phases']['close']['endpoint_difference_bbox'] = ImageChops.difference(
        closed, background).getbbox()
    observations['phases']['close']['client_remaining'] = bool(session.lookup(IDENT))
    final_log_start = (session.out / 'hyprland.log').stat().st_size
    time.sleep(.5)
    final_receipt_end = stderr_log.stat().st_size
    final = session.snap('close-final')
    observations['phases']['close']['final_image'] = 'close-final.png'
    observations['phases']['close']['final_background_difference'] = difference(final, background)
    with (session.out / 'hyprland.log').open(errors='replace') as stream:
        stream.seek(final_log_start)
        observations['phases']['close']['final_continuation_receipts'] = [
            line for line in stream.read().splitlines() if 'continuation' in line.lower()]
    close_phase = observations['phases']['close']
    close_phase['owner_identity'] = close_identity
    close_phase['aftermath_capture'] = close_interval['capture']
    close_phase['aftermath_retirement_wait'] = close_interval['retirement_wait']
    close_phase['detached_aftermath'] = detached_report(
        interval_lines(open_start, final_receipt_end), close_identity.get('owner_id'), close_interval['seal'],
        close_phase['final_background_difference'])

    # A sealed aftermath must survive unrelated window activity on the same output and workspace:
    # another window opening and moving there must not retire or fail the shared scope.
    concurrent_start = stderr_log.stat().st_size
    first = session.open(IDENT, image=True)
    first_identity = fixture_owner(concurrent_start, stderr_log.stat().st_size, first)
    if first_identity.get('owner_id') is None:
        wait_receipt(concurrent_start, lambda line: '[hyprimate] smoke-evidence mapped ' in line, .5)
        first_identity = fixture_owner(concurrent_start, stderr_log.stat().st_size, first)
    first_id = first_identity.get('owner_id')
    wait_receipt(concurrent_start, lambda line: first_id is not None and
                 '[hyprimate] scoped observation accepted reason=current_output ' in line
                 and fields(line).get('owner') == first_id, 1.0)
    time.sleep(.5)
    request_start = stderr_log.stat().st_size
    session.close(IDENT)
    concurrent_seals = wait_owner_seal(request_start, first_identity)
    if not concurrent_seals:
        close_request_identity(first_identity, request_start)
        concurrent_seals = wait_owner_seal(request_start, first_identity)
    concurrent_seal = concurrent_seals[0] if concurrent_seals else None
    activity_start = stderr_log.stat().st_size
    second = None
    if concurrent_seal is not None:
        second = session.open(IDENT, image=True)
        origin = session.lookup(IDENT)['at']
        for i in range(1, 7):
            session.move(second, origin[0] + 20 * i, origin[1] + 10 * i)
            time.sleep(.05)
    # The aftermath shares its output/workspace ground with the second window's own Burn ground, so
    # it cannot settle while that window keeps contributing. Survival means it keeps drawing through
    # the activity with no failure or non-complete retirement; completion is checked after closing it.
    time.sleep(1.5)
    activity_end = stderr_log.stat().st_size
    activity = interval_lines(activity_start, activity_end)
    disruptions = [line for line in activity
                   if 'observation revoked before present' in line or 'consumer begin failed' in line
                   or 'tick refused' in line or (concurrent_seal is not None and
                   '[hyprimate] sealed continuation retired reason=' in line and same_seal(line, concurrent_seal))]
    during = [line for line in activity if concurrent_seal is not None and same_seal(line, concurrent_seal)
              and '[hyprimate] continuation result promoted ' in line]
    releases = [line for line in activity if '[hyprimate] scoped proof released ' in line]
    if second is not None and session.lookup(IDENT):
        session.close(IDENT)
    concurrent_retirement = wait_receipt(activity_end, lambda line: concurrent_seal is not None and
        '[hyprimate] sealed continuation retired reason=' in line and same_seal(line, concurrent_seal), 20.0)
    time.sleep(.5)
    concurrent_final = difference(session.snap('aftermath-concurrent-final'), background)
    retired_reason = (re.search(r'\breason=(\w+)', concurrent_retirement[0]).group(1)
                      if concurrent_retirement else None)
    observations['phases']['aftermath-concurrent'] = {
        'owner_identity': first_identity,
        'seal': {'status': 'observed' if concurrent_seal else 'unavailable: no matching owner seal',
                 'receipt': concurrent_seal},
        'second_window_activity': 'opened and moved 6 steps' if second is not None else 'not run without seal',
        'survived_activity': {'status': 'observed' if during and not disruptions else
                              'unavailable: aftermath did not keep presenting undisturbed during activity',
                              'promoted_during_activity': len(during), 'disruptions': disruptions},
        'retirement_after_second_close': {
            'status': ('observed: reason=' + retired_reason) if retired_reason else
                      'unavailable: no matching sealed retirement within 20 seconds',
            'receipts': concurrent_retirement},
        'final_background_difference': concurrent_final,
        'released_proofs': releases}

    lock_start = stderr_log.stat().st_size
    lock_owner = session.open(IDENT, image=True)
    lock_identity = fixture_owner(lock_start, stderr_log.stat().st_size, lock_owner)
    lock_id = lock_identity.get('owner_id')
    if lock_id is None:
        wait_receipt(lock_start, lambda line: '[hyprimate] smoke-evidence mapped ' in line, .5)
        lock_identity = fixture_owner(lock_start, stderr_log.stat().st_size, lock_owner)
        lock_id = lock_identity.get('owner_id')
    acceptance = wait_receipt(lock_start, lambda line: lock_id is not None and
                              '[hyprimate] scoped observation accepted reason=current_output ' in line
                              and fields(line).get('owner') == lock_id, .5)
    request_start = stderr_log.stat().st_size
    session.close(IDENT)
    seals = wait_owner_seal(request_start, lock_identity)
    if not seals:
        close_request_identity(lock_identity, request_start)
        seals = wait_owner_seal(request_start, lock_identity)
    lock_id = lock_identity.get('owner_id')
    acceptance = [line for line in interval_lines(lock_start)
                  if lock_id is not None and fields(line).get('owner') == lock_id and
                  ('[hyprimate] scoped observation accepted reason=current_output ' in line or
                   '[hyprimate] close approval matched ' in line)]
    seal = seals[0] if seals else None
    lock_log = session.out / 'aftermath-lock-fixture.log'
    lock_request_offset = stderr_log.stat().st_size
    lock = session.start(lock_log, [
        'env', 'LD_PRELOAD=libgtk4-layer-shell.so.0', sys.executable,
        str(Path(__file__).with_name('shader_evidence.py')), '--lock-fixture'],
        stdin=subprocess.PIPE)
    try:
        evidence.until(lambda: 'LOCKED' in lock_log.read_text(errors='replace'), lock)
        locked_offset = stderr_log.stat().st_size
        retirement = wait_receipt(lock_start, lambda line: seal is not None and
                                  '[hyprimate] sealed continuation retired reason=lock ' in line
                                  and same_seal(line, seal), 1.0)
        session.snap('aftermath-lock-locked')
        lock.stdin.write(b'unlock\n')
        lock.stdin.flush()
        if lock.wait(timeout=5):
            raise RuntimeError('private session unlock failed')
        unlock_offset = stderr_log.stat().st_size
    finally:
        if lock.poll() is None:
            lock.terminate()
            lock.wait(timeout=5)
    time.sleep(1)
    unlocked = session.snap('aftermath-lock-unlocked')
    unlocked_difference = difference(unlocked, background)
    seal_lines = interval_lines(lock_start, unlock_offset)
    if seal is not None:
        seal_lines = seal_lines[seal_lines.index(seal):]
    else:
        seal_lines = []
    preseal_retirement = [line for line in interval_lines(lock_start, unlock_offset)
                          if seal is None and lock_id is not None and
                          '[hyprimate] scoped proof retire failure=lock ' in line and
                          fields(line).get('owner') == lock_id and fields(line).get('sealed') == '0']
    after_lock = [line for line in interval_lines(locked_offset, unlock_offset)
                  if seal is not None and same_seal(line, seal) and
                  ('[hyprimate] continuation draw ' in line or
                   '[hyprimate] continuation result promoted ' in line)]
    observations['phases']['aftermath-lock'] = {
        'owner_identity': lock_identity,
        'acceptance': {'status': 'observed' if acceptance else
                       'unavailable: no matching owner acceptance', 'receipts': acceptance},
        'seal': {'status': 'observed' if seal else 'unavailable: no matching owner seal',
                 'receipt': seal},
        'lock_retirement': {'status': 'observed' if retirement else
                            'unavailable: no matching lock retirement', 'receipts': retirement},
        'lock_retirement_before_seal': {
            'status': 'observed' if preseal_retirement else
                      'unavailable: no matching lock retirement before seal',
            'receipts': preseal_retirement},
        'receipts_seal_to_unlock': seal_lines,
        'draw_or_promoted_after_lock_request': [
            line for line in interval_lines(lock_request_offset, unlock_offset)
            if seal is not None and same_seal(line, seal) and
            ('[hyprimate] continuation draw ' in line or
             '[hyprimate] continuation result promoted ' in line)],
        'draw_or_promoted_after_locked': after_lock,
        'locked_image': 'aftermath-lock-locked.png',
        'unlocked_image': 'aftermath-lock-unlocked.png',
        'unlocked_background_difference': unlocked_difference,
        'clean_repair': {'status': 'observed' if unlocked_difference == 0 else
                         'unavailable: unlocked snapshot differs from background'}}

    # Change the effective rule on the actual owner, not on a different window.
    owner_start = stderr_log.stat().st_size
    owner = session.open(IDENT, image=True)
    selector = 'address:' + owner['address']
    before = session.hc('getprop', selector, 'no_screen_share')
    if before != 'false':
        raise RuntimeError(('owner was not public before revocation', before, owner))
    owner_identity, prior_continuation = wait_owner_continuation(owner_start, owner)
    owner_interval = {'prior_end': stderr_log.stat().st_size}
    def revoke_owner():
        # Admission while the owner is live and mapped: an idle window stages no
        # continuation, so drive Move until a current-output acceptance receipt
        # naming this owner appears. Only then toggle protection, still live.
        live_owner = owner_identity.get('owner_id')
        owner_interval['live_drive_start'] = stderr_log.stat().st_size
        deadline = time.monotonic() + 20
        anchors = [owner.get('at') or (96, 96)]
        while time.monotonic() < deadline and session.hypr.poll() is None:
            end = stderr_log.stat().st_size
            receipts = scoped_receipts(owner_start, end,
                '[hyprimate] scoped observation accepted reason=current_output')
            receipts = [line for line in receipts if live_owner is not None
                        and fields(line).get('owner') == live_owner]
            if receipts:
                break
            current = session.lookup(IDENT)
            if not current:
                break
            anchors.append(tuple(current['at']))
            target = (anchors[0][0] + 160, anchors[0][1] + 80) if len(anchors) % 2 else anchors[0]
            session.move(current, target[0], target[1])
            time.sleep(.1)
        owner_interval['live_admission_end'] = stderr_log.stat().st_size
        owner_interval['prior_end'] = owner_interval['live_admission_end']
        live = session.lookup(IDENT)
        owner_interval['live_before_toggle'] = bool(live) and live.get('mapped', True) and session.hc('getprop', selector, 'no_screen_share') == 'false'
        owner_interval['toggle_start'] = stderr_log.stat().st_size
        session.hc('eval', 'assert(hl.dispatch(hl.dsp.window.set_prop({prop="no_screen_share",'
                   'value="1",window=' + json.dumps(selector) + '})).ok)')
        evidence.until(lambda: session.hc('getprop', selector, 'no_screen_share') == 'true',
                       session.hypr)
        owner_interval['start'] = stderr_log.stat().st_size
        time.sleep(.4)
        owner_interval['before_close'] = stderr_log.stat().st_size
        session.close(IDENT)
        owner_interval['close_return'] = stderr_log.stat().st_size
    stage('owner-revocation', revoke_owner)
    revoked = observations['phases']['owner-revocation']
    revoked['owner'] = owner
    revoked['protection_before'] = before
    revoked['protection_after'] = 'true'
    owner_interval['end'] = stderr_log.stat().st_size
    revoked['owner_identity'] = owner_identity
    revoked['prior_continuation'] = prior_continuation
    prior_owner = owner_identity.get('owner_id')
    accepted = scoped_result(owner_start, owner_interval['prior_end'],
        '[hyprimate] scoped observation accepted reason=current_output', 'current_output',
        'live mapped Move admission before protection toggle; toggle_start is after prior_end')
    revocation = scoped_result(owner_interval['toggle_start'], owner_interval['end'],
        '[hyprimate] scoped observation revoked reason=owner_protected', 'owner_protected',
        'protection dispatch through owner-revocation stage')
    for result in (accepted, revocation):
        if prior_owner is None:
            result['status'] = 'unavailable: prior owner identity not established'
        else:
            result['receipts'] = [line for line in result['receipts'] if re.search(
                r'\bowner=' + re.escape(prior_owner) + r'(?=\s|$)', line)]
            result['status'] = ('receipt observed' if result['receipts']
                                else 'unavailable: no matching owner receipt')
    revoked['prior_acceptance'] = accepted
    revoked['privacy_revocation'] = revocation
    revoked['protected_owner_paint'] = owner_paints(
        owner_interval['start'], owner_interval['end'], prior_owner)
    revoked['protected_owner_paint_before_close'] = owner_paints(
        owner_interval['start'], owner_interval['before_close'], prior_owner)
    if revocation['receipts']:
        with stderr_log.open('rb') as stream:
            stream.seek(owner_interval['toggle_start'])
            text = stream.read(owner_interval['end'] - owner_interval['toggle_start']).decode(errors='replace')
        lines = text.splitlines()
        index = next(i for i, line in enumerate(lines) if line == revocation['receipts'][0])
        paints = [line for line in lines[index + 1:]
                  if '[hyprimate] continuation draw placement=under_owner ' in line
                  and re.search(r'\bowner=' + re.escape(prior_owner) + r'(?=\s|$)', line)]
        revoked['paint_after_revocation'] = {
            'status': 'owner paint observed' if paints else 'no owner paint receipt observed',
            'scope': 'after matching revocation receipt through owner-revocation stage',
            'receipts': paints}
    else:
        revoked['paint_after_revocation'] = {
            'status': 'unavailable: no matching owner revocation receipt', 'receipts': []}
    revoked['protected_denial'] = scoped_result(
        owner_interval['start'], owner_interval['end'],
        '[hyprimate] scoped observation denied reason=protected', 'protected',
        'after owner protection readback through owner-revocation stage')
    revoked['protected_denial']['identity_scope'] = (
        'unavailable: denial receipt does not identify its owner')
    protected_window_denials = scoped_receipts(
        owner_interval['toggle_start'], owner_interval['end'], '[hyprimate] smoke-evidence denied')
    protected_window_denials = [line for line in protected_window_denials if prior_owner is not None
        and fields(line).get('window') == prior_owner and 'reason=protected' in line]
    revoked['protected_window_denial'] = {
        'status': ('fixture window protected denial observed' if protected_window_denials else
                   'unavailable: no matching fixture window protected denial'),
        'receipts': protected_window_denials}
    revoked['denial_status'] = revoked['protected_denial']['status']
    revoked['proof_retirement'] = scoped_result(
        owner_interval['close_return'], owner_interval['end'],
        '[hyprimate] scoped proof retired reason=owner_unavailable', 'owner_unavailable',
        'after protected owner close returned through owner-revocation stage')
    revoked['proof_retirement']['identity_scope'] = (
        'unavailable: retirement receipt does not identify its owner')
    revoked['native_fallback_status'] = ('component passthrough diagnostic observed during owner-change case' if revoked['fallback_lines']
                                        else 'unavailable: no component passthrough diagnostic')
    revoked['protected_close_fallback'] = scoped_result(
        owner_interval['before_close'], owner_interval['end'],
        '[hyprimate] smoke close admission result=2', 'close admission result=2',
        'protected fixture close through owner-revocation stage')
    staged_after_toggle = [line for line in scoped_receipts(
        owner_interval['toggle_start'], owner_interval['end'],
        '[hyprimate] continuation staged') if prior_owner is not None
        and fields(line).get('owner') == prior_owner]
    accepted_after_toggle = [line for line in scoped_receipts(
        owner_interval['toggle_start'], owner_interval['end'],
        '[hyprimate] scoped observation accepted reason=current_output')
        if prior_owner is not None and fields(line).get('owner') == prior_owner]
    revoked['live_transition'] = {
        'live_admission_before_toggle': {
            'status': ('observed' if accepted['receipts'] and owner_interval.get('live_before_toggle')
                       else 'unavailable: no live mapped admission before toggle'),
            'window_live_mapped_unprotected_before_toggle': bool(owner_interval.get('live_before_toggle')),
            'receipts': accepted['receipts']},
        'toggle_after_admission': bool(accepted['receipts']) and owner_interval.get('live_admission_end', 0) <= owner_interval['toggle_start'],
        'revocation_after_toggle': revocation,
        'staged_after_toggle': {
            'status': 'no staged continuation for owner after toggle' if not staged_after_toggle
                      else 'staged continuation for owner after toggle',
            'receipts': staged_after_toggle},
        'accepted_after_toggle': {
            'status': 'no acceptance for owner after toggle' if not accepted_after_toggle
                      else 'acceptance for owner after toggle',
            'receipts': accepted_after_toggle},
        'built_in_burn_frames_in_phase': revoked.get('counts', {}).get('burn'),
        'no_built_in_burn_fallback': revoked.get('counts', {}).get('burn') == 0,
        'scope': 'admission receipts precede toggle_start in the same log interval; owner live and unprotected at live_admission_end'}
    if accepted['receipts']:
        revoked['prior_continuation'] = {'status': 'current-output admission observed while live (mapped Move) before toggle',
                                         'acceptance_receipts': accepted['receipts']}


    secondary = 'BURN-SECONDARY'
    def monitors():
        return json.loads(session.hc('-j', 'monitors'))
    def secondary_monitor():
        return next((m for m in monitors() if m['name'] == secondary), None)
    secondary_rule = ('hl.monitor({output="BURN-SECONDARY",mode="640x480@60",'
                      'position="1280x0",scale=1})')
    output_start = stderr_log.stat().st_size
    session.hc('eval', secondary_rule)
    if session.hc('output', 'create', 'wayland', secondary) != 'ok':
        raise RuntimeError('could not create private Burn lifecycle output')
    session.hc('eval', secondary_rule)
    evidence.until(lambda: (m := secondary_monitor()) and m['width'] == 640 and
                   m['height'] == 480 and m['x'] == 1280 and m['y'] == 0 and
                   m['scale'] == 1 and m, session.hypr)
    session.hc('dispatch', f'hl.dsp.focus({{monitor="{session.output}"}})')
    overlap_log_start = stderr_log.stat().st_size
    overlap_interval = {}
    spanning = session.open(IDENT, image=True)
    session.move(spanning, 1100, 100)
    spanning = evidence.until(lambda: (c := session.lookup(IDENT)) and
                              c['at'][0] < 1280 < c['at'][0] + c['size'][0] and c,
                              session.hypr)
    overlap_interval['start'] = stderr_log.stat().st_size
    before_outputs = monitors()
    session.snap('cross-output-before-close')
    subprocess.run(['grim', '-l', '1', '-o', secondary,
                    session.out / 'cross-output-secondary-before-close.png'],
                   env=session.env, check=True, timeout=10)
    lifecycle = {}
    def change_outputs():
        overlap_interval['motion_start'] = stderr_log.stat().st_size
        session.move(spanning, spanning['at'][0] - 10, spanning['at'][1])
        lifecycle['after_motion'] = evidence.until(
            lambda: (c := session.lookup(IDENT)) and c['at'][0] == spanning['at'][0] - 10
            and c['at'][0] < 1280 < c['at'][0] + c['size'][0] and c, session.hypr)
        time.sleep(.4)
        overlap_interval['motion_end'] = stderr_log.stat().st_size
        session.close(IDENT)
        overlap_interval['close_return'] = stderr_log.stat().st_size
        lifecycle['remove_result'] = session.hc('output', 'remove', secondary)
        if lifecycle['remove_result'] != 'ok':
            raise RuntimeError(('private output removal failed', lifecycle))
        evidence.until(lambda: not secondary_monitor(), session.hypr)
        lifecycle['after_remove'] = monitors()
        session.hc('eval', secondary_rule)
        lifecycle['create_result'] = session.hc('output', 'create', 'wayland', secondary)
        if lifecycle['create_result'] != 'ok':
            raise RuntimeError(('private output recreation failed', lifecycle))
        session.hc('eval', secondary_rule)
        evidence.until(lambda: (m := secondary_monitor()) and m['width'] == 640 and
                       m['height'] == 480 and m['x'] == 1280 and m['y'] == 0 and
                       m['scale'] == 1 and m, session.hypr)
        lifecycle['after_recreate'] = monitors()
    stage('cross-output', change_outputs)
    cross = observations['phases']['cross-output']
    overlap_interval['end'] = stderr_log.stat().st_size
    with stderr_log.open(errors='replace') as stream:
        stream.seek(overlap_log_start)
        overlap_receipts = [line for line in stream.read().splitlines()
                            if 'continuation' in line.lower()]
    cross.update(owner=spanning, outputs_before=before_outputs, output_lifecycle=lifecycle,
                 overlap_receipts=overlap_receipts)
    cross['spanning_close_fallback'] = scoped_result(
        overlap_interval['motion_end'], overlap_interval['end'],
        '[hyprimate] smoke close bind rejected crop:', 'close bind rejected',
        'spanning fixture close through cross-output stage')
    zoom_receipts = [line for line in interval_lines(output_start, overlap_interval['end'])
                     if '[hyprimate] stock continuation denied: render_begin not a live route' in line
                     and 'reason=zoom ' in line]
    cross['secondary_output_startup_zoom'] = {
        'status': 'observed' if zoom_receipts else 'unavailable: no zoom denial receipt',
        'monitor_ids': sorted({fields(line)['monitor'] for line in zoom_receipts
                               if 'monitor' in fields(line)}),
        'receipts': zoom_receipts,
        'scope': 'output creation and recreation interval; not overlap evidence'}
    cross['prior_state'] = {
        'geometry': spanning,
        'acceptance': scoped_result(overlap_log_start, overlap_interval['motion_start'],
            '[hyprimate] scoped observation accepted reason=current_output', 'current_output',
            'owner open and placement before new spanning motion'),
        'overlap_denial': scoped_result(overlap_log_start, overlap_interval['motion_start'],
            '[hyprimate] scoped observation denied reason=overlap', 'overlap',
            'owner open and placement before new spanning motion')}
    cross['post_motion'] = {
        'geometry': lifecycle['after_motion'],
        'overlap_denial': scoped_result(overlap_interval['motion_start'], overlap_interval['motion_end'],
            '[hyprimate] scoped observation denied reason=overlap', 'overlap',
            'new motion while geometry spans both outputs, before close'),
        'containment_denial': scoped_result(overlap_interval['motion_start'], overlap_interval['motion_end'],
            '[hyprimate] scoped observation denied reason=containment', 'containment',
            'new motion while geometry spans both outputs, before close'),
        'acceptance': scoped_result(overlap_interval['motion_start'], overlap_interval['motion_end'],
            '[hyprimate] scoped observation accepted reason=current_output', 'current_output',
            'new motion while geometry spans both outputs, before close')}
    cross['overlap_denial'] = scoped_result(
        overlap_interval['start'], overlap_interval['close_return'],
        '[hyprimate] scoped observation denied reason=overlap', 'overlap',
        'after spanning geometry readback through owner close return')
    cross['overlap_denial']['identity_scope'] = (
        'unavailable: denial receipt does not identify its owner')
    cross['output_denial'] = scoped_result(
        overlap_interval['motion_start'], overlap_interval['end'],
        '[hyprimate] scoped observation denied reason=output', 'output',
        'spanning motion through output removal and recreation')
    cross['output_denial']['identity_scope'] = (
        'unavailable: denial receipt does not identify its owner')
    cross['native_fallback_status'] = (
        'component passthrough diagnostic observed during cross-output case' if cross['fallback_lines']
        else 'unavailable: no component passthrough diagnostic')
    cross['denial_status'] = cross['post_motion']['overlap_denial']['status']
    cross['proof_retirement'] = scoped_result(
        overlap_interval['close_return'], overlap_interval['end'],
        '[hyprimate] scoped proof retired reason=owner_unavailable', 'owner_unavailable',
        'after spanning owner close returned through output lifecycle stage')
    cross['proof_retirement']['identity_scope'] = (
        'unavailable: retirement receipt does not identify its owner')
    subprocess.run(['grim', '-l', '1', '-o', secondary,
                    session.out / 'cross-output-secondary-recreated.png'],
                   env=session.env, check=True, timeout=10)
    lifecycle['final_remove_result'] = session.hc('output', 'remove', secondary)
    if lifecycle['final_remove_result'] != 'ok':
        raise RuntimeError(('private output final removal failed', lifecycle))
    evidence.until(lambda: not secondary_monitor(), session.hypr)
    lifecycle['final_outputs_after_remove'] = monitors()
    time.sleep(2)
    final = session.snap('cross-output-final')
    cross['final_image'] = 'cross-output-final.png'
    cross['final_background_difference'] = difference(final, background)
    observations['package_required_contour'] = {
        'scope': ('explicit package selected for open, close, move and resize' if mode == 'package'
                  else 'native selection; not a package-required run'),
        'blur': {
            'enabled': blur,
            'phases': {phase: {'observed_route': observations['phases'][phase]['observed_route'],
                               'route_evidence': observations['phases'][phase]['route_evidence'],
                               'close_blur_routes': observations['phases'][phase]['close_blur_routes']}
                       for phase in ('open', 'close', 'move', 'resize')}},
        'protected': {
            'protection_readback': revoked['protection_after'],
            'window_denial': revoked['protected_window_denial'],
            'close_admission': revoked['protected_close_fallback'],
            'live_transition': revoked.get('live_transition'),
            'observed_route': revoked['observed_route'],
            'route_evidence': revoked['route_evidence']},
        'spanning': {
            'geometry': spanning,
            'overlap_denial': cross['overlap_denial'],
            'close_bind_rejection': cross['spanning_close_fallback'],
            'observed_route': cross['observed_route'],
            'route_evidence': cross['route_evidence']},
        'limitations': 'Denials and fallback diagnostics do not establish compositor paint; phase counts are not fixture-specific.'}
    if mode == 'package':
        invalid_ticks = scoped_receipts(0, stderr_log.stat().st_size,
                                        'invalid or duplicate continuation screen tick')
        if invalid_ticks:
            raise RuntimeError(('invalid or duplicate continuation screen tick in positive package evidence',
                                invalid_ticks))
    evidence.save(session.out / 'staged-results.json', observations)
    return observations


def sha256(path):
    with path.open('rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('output', type=Path)
    parser.add_argument('--plugin', required=True, type=Path)
    parser.add_argument('--render-node', type=Path,
                        help='override the active compositor GPU DRM render node')
    parser.add_argument('--package', required=True, type=Path, help='Burn package manifest (effect.json)')
    parser.add_argument('--runtime-root', type=Path, help='absolute existing directory for private sockets')
    parser.add_argument('--blur', choices=('off', 'on', 'both'), default='both', help='blur configurations to run')
    parser.add_argument('--mode', choices=('native', 'package', 'both'), default='both', help='renderers to run')
    parser.add_argument('--require-original-wallpaper-sample', action='store_true',
                        help='require a sampled Burn wallpaper continuation and visible detached aftermath; '
                             'requires a package with wallpaper: original, environment.original, and a '
                             'diagnostics plugin built with -DHYPRIMATE_DIAGNOSTICS=ON')
    parser.add_argument('--require-detached', action='store_true',
                        help='require complete detached aftermath evidence for package runs')
    parser.add_argument('--private-net-parent', help=argparse.SUPPRESS)
    args = parser.parse_args()
    enter_private_network_namespace(sys.argv, args.private_net_parent)
    require_detached = args.require_detached or args.require_original_wallpaper_sample
    if require_detached and args.mode == 'native':
        parser.error('--require-detached and --require-original-wallpaper-sample require a package run')
    plugin = args.plugin.resolve(strict=True)
    manifest = args.package.resolve(strict=True)
    node = evidence.resolve_render_node(args.render_node)
    if not plugin.is_file() or not manifest.is_file():
        parser.error('expected a plugin and package manifest')
    manifest_data = json.loads(manifest.read_text())
    declared = manifest_data.get('events', [])
    if not {'open', 'close'}.issubset(declared):
        parser.error('package must declare open and close events')
    if args.require_original_wallpaper_sample:
        environment = manifest_data.get('environment')
        continuations = manifest_data.get('continuations')
        if (not isinstance(environment, dict) or environment.get('original') is not True or
                not isinstance(continuations, list) or
                not any(isinstance(item, dict) and item.get('wallpaper') == 'original'
                        for item in continuations)):
            parser.error('--require-original-wallpaper-sample needs environment.original and a wallpaper: original continuation')
    output = args.output.resolve()
    for blur in [b for b in (False, True) if args.blur == 'both' or (args.blur == 'on') == b]:
        for mode in [m for m in ('native', 'package') if args.mode in ('both', m)]:
            out = output / ('blur-on' if blur else 'blur-off') / mode
            out.mkdir(parents=True, exist_ok=False)
            root = args.runtime_root.resolve(strict=True) if args.runtime_root else Path('/tmp')
            with private_session(out, plugin, node, root, session_type=LifecycleDisplaySession) as session:
                result = verify(session, manifest, mode, blur,
                                args.require_original_wallpaper_sample and mode == 'package')
                session.verify_outer_device()
            result.update(invocation=sys.argv, plugin_sha256=sha256(plugin),
                          manifest_path=str(manifest), declared_events=declared,
                          package_artifacts={file.name: sha256(file) for file in sorted(manifest.parent.iterdir())
                                             if file.is_file()},
                          png_sha256={file.name: sha256(file) for file in sorted(out.glob('*.png'))})
            if require_detached:
                if mode == 'native':
                    result['detached_qualification'] = {
                        'status': 'not applicable: native mode does not select the package'}
                else:
                    detached = result['phases']['close']['detached_aftermath']
                    required = ('close_approval', 'owner_destroyed', 'close_record_ended',
                                'proof_sealed', 'draw', 'promoted', 'retired_complete',
                                'terminal', 'final_background', 'native_fadeout_destruction')
                    if args.require_original_wallpaper_sample:
                        required += ('original_wallpaper_sample',)
                    missing = {key: detached[key]['status'] for key in required
                               if detached[key]['status'] != 'observed'}
                    if args.require_original_wallpaper_sample:
                        visible = result['phases']['close']['aftermath_capture']
                        if visible['status'] != 'observed':
                            missing['visible_detached_aftermath'] = visible['status']
                    result['detached_qualification'] = {
                        'status': 'failed' if missing else 'passed', 'missing': missing,
                        'limitation': detached['native_fadeout_destruction']['status']}
            evidence.save(out / 'observations.json', result)
            if require_detached and result['detached_qualification']['status'] == 'failed':
                raise RuntimeError(('detached aftermath qualification failed',
                                    result['detached_qualification']['missing'], str(out)))
            print(f'{mode}, blur {"on" if blur else "off"}: evidence written to {out}')


if __name__ == '__main__':
    main()

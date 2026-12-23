#!/usr/bin/env python3
"""Exercise two private clients through mapped Move and interrupted Close.

Run one style/mode/scale per disposable KWin/Hyprland session. Aggregate
profiles and optional worker markers do not prove synchronous ownership.
The strict Smoke lane uses private, opt-in compositor receipts and a separate
protected-owner denial control. No command targets the user's compositor.
"""
import argparse
import json
import os
from pathlib import Path
import re
import subprocess
import sys
import time

from PIL import ImageChops

import compute_evidence as evidence
import construction_evidence as construction
from cube_package_evidence import configure, difference
from smoke_native_evidence import smoke_settings
from swarm_close_evidence import configure_events, count_frames, profile, require
from swarm_open_evidence import (SWARM_OPTIONS, package_artifacts, require_package_selection,
                                 stable_wallpaper)

HERE = Path(__file__).resolve().parent
MARKER = re.compile(r'window worker marker id=(\d+) event=(\w+) serial=(\d+) '
                    r'tick=(\d+) monitor=(\d+) handle=(\d+):(\d+) revision=(\d+) mono_ns=(\d+)'
                    r'(?: batch=(\d+) slot=(\d+))?')
HANDOFF = re.compile(r'window worker handoff event=(\w+) serial=(\d+) mono_ns=(\d+)')
IDS = ('concurrent-a', 'concurrent-b')
START = ((45, 90), (565, 430))
END = ((125, 130), (625, 460))
SIZE = (320, 220)


def send(process, op, ident, **options):
    process.stdin.write((json.dumps(dict(op=op, id=ident, **options)) + '\n').encode())
    process.stdin.flush()


def lookup(session, process, ident):
    return next((c for c in json.loads(session.hc('-j', 'clients'))
                 if c['mapped'] and c['pid'] == process.pid and c['title'] == 'PaperEvidence-' + ident), None)


def select(session, style, mode, paper_move, paper_close, smoke, swarm, enabled):
    package = mode == 'package'
    if not enabled:
        configure(session, 'workspace={enabled=false},window={enabled=true,style="' + style + '",'
                  'open={enabled=false},close={enabled=false},movement={enabled=false},'
                  'move={effect=""},resize={effect=""}}')
    elif style == 'swarm':
        configure_events(session, None, 'move')
    elif style == 'smoke':
        settings = smoke_settings(smoke if package else None)
        configure(session, 'workspace={enabled=false},window={enabled=true,style="smoke",' + settings + '}')
        session.hc('eval', 'hl.config({plugin={hyprimate={window={open={enabled=false}}}}})')
    else:
        move = json.dumps(str(paper_move) if package else '')
        close = json.dumps(str(paper_close) if package else '')
        params = json.dumps(json.dumps({'duration_ms': 1400}))
        configure(session, 'workspace={enabled=false},window={enabled=true,style="paper",'
                  'open={enabled=false},movement={enabled=true},'
                  f'close={{enabled=true,effect={close},effect_duration=1400,effect_parameters={params},'
                  'options={paper={duration=1400}}},'
                  f'move={{effect={move},effect_duration=12000}},resize={{effect=""}}}}')
    session.hc('eval', 'hl.animation({leaf="windowsIn",enabled=false}); '
               'hl.animation({leaf="windowsMove",enabled=false}); '
               'hl.animation({leaf="fade",enabled=false}); '
               'hl.config({decoration={blur={enabled=false}}})')


def markers(session):
    text = (session.out / 'hyprland.log').read_text(errors='replace')
    return [dict(id=int(m[1]), event=m[2], serial=int(m[3]), tick=int(m[4]),
                 monitor=int(m[5]), handle=[int(m[6]), int(m[7])],
                 revision=int(m[8]), mono_ns=int(m[9]),
                 batch=int(m[10]) if m[10] else None,
                 slot=int(m[11]) if m[11] else None) for m in MARKER.finditer(text)]


def exact(left, right):
    delta = ImageChops.difference(left, right)
    # The optional private receipt tag occupies this output rectangle.
    delta.paste((0, 0, 0), (4, 4, 44, 28))
    return delta.getbbox() is None


def dual_exact(left, right):
    delta = ImageChops.difference(left, right)
    delta.paste((0, 0, 0), (4, 4, 84, 28))
    return delta.getbbox() is None


def paired_receipts(rows, handles, events, after, survivor_after=0):
    batches = {}
    for row in rows:
        if row['batch'] is not None and row['mono_ns'] >= after:
            batches.setdefault((row['monitor'], row['batch']), []).append(row)
    for pair in batches.values():
        if len(pair) != 2 or {m['slot'] for m in pair} != {0, 1}:
            continue
        if pair[0]['id'] == pair[1]['id']:
            continue
        matches = [next((m for m in pair if m['handle'] == handle and m['event'] == event), None)
                   for handle, event in zip(handles, events)]
        if all(matches) and matches[1]['serial'] > survivor_after:
            return matches
    return None


def log_since(session, offset):
    with session.instance_log.open(errors='replace') as stream:
        stream.seek(offset)
        return [line.rstrip() for line in stream if 'using native fallback' in line]


def route_count(report, style, operations):
    return sum(count_frames(report, op, style) for op in operations)


def wait_draw_or_denial(session, route, operations, previous, offset):
    def accepted():
        report = profile(session, 'report')
        count = route_count(report, route, operations)
        denial = log_since(session, offset)
        if count > previous or denial:
            return dict(count=count, fallback=denial, report=report)
        return None
    return evidence.until(accepted, session.hypr)

def wait_route_quiet(session, route, operations, *, stable_seconds=.36, timeout=8):
    """Wait until output-wide counters stop advancing before attributing a request."""
    previous = route_count(profile(session, 'report'), route, operations)
    stable_since = None
    quiet_samples = 0
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        time.sleep(.12)
        report = profile(session, 'report')
        current = route_count(report, route, operations)
        now = time.monotonic()
        if current == previous:
            if stable_since is None:
                stable_since = now
            quiet_samples += 1
            if now - stable_since >= stable_seconds:
                return dict(draw_count=current, quiet_interval_ms=round((now - stable_since) * 1000),
                            quiet_samples=quiet_samples, correlation='aggregate output profiler only')
        else:
            stable_since = None
            quiet_samples = 0
            previous = current
    raise RuntimeError(('Swarm output-wide event counters did not quiesce', route, operations, previous))

def smoke_rows(session):
    rows = []
    for line in (session.out / 'hyprland.log').read_text(errors='replace').splitlines(keepends=True):
        if not line.endswith('\n'):
            continue
        if '[hyprimate] smoke-evidence ' not in line:
            continue
        text = line.split('[hyprimate] smoke-evidence ', 1)[1]
        parts = text.split()
        if not parts:
            continue
        fields = dict(part.split('=', 1) for part in parts[1:] if '=' in part)
        rows.append(dict(kind=parts[0], **fields))
    return rows
def denied_smoke(session, background, processes):
    """Deny one acquired public source without reading its protected pixels."""
    offset = len(smoke_rows(session))
    clients = []
    for index, (process, ident) in enumerate(zip(processes, IDS)):
        send(process, 'open', ident, width=SIZE[0], height=SIZE[1],
             construction='light' if index == 0 else 'dark')
        client = evidence.until(lambda: lookup(session, process, ident), process)
        session.move(client, *START[index])
        client = evidence.until(lambda: (c := lookup(session, process, ident)) and
                                tuple(c['at']) == START[index] and tuple(c['size']) == SIZE and c, session.hypr)
        clients.append(client)
    for client in clients:
        require(session.hc('getprop', 'address:' + client['address'], 'no_screen_share') == 'false',
                ('denial control did not start public', client))
    session.move(clients[0], *END[0])
    size = (SIZE[0] + 80, SIZE[1] + 56)
    selector_b = json.dumps('address:' + clients[1]['address'])
    session.hc('eval', f'assert(hl.dispatch(hl.dsp.window.resize({{x={size[0]},y={size[1]},'
               f'relative=false,window={selector_b}}})).ok)')
    evidence.until(lambda: (c := lookup(session, processes[0], IDS[0])) and tuple(c['at']) == END[0],
                   session.hypr)
    evidence.until(lambda: (c := lookup(session, processes[1], IDS[1])) and tuple(c['size']) == size,
                   session.hypr)

    def mapped(index, event):
        return [row for row in smoke_rows(session)[offset:] if row['kind'] == 'mapped' and
                row.get('address', '').lower() == clients[index]['address'].lower() and
                row.get('event') == str(event) and int(row.get('output', '0')) > 0 and
                int(row.get('context', '0'), 16) > 0]

    a = evidence.until(lambda: mapped(0, 2) and mapped(0, 2)[-1], session.hypr)
    b = evidence.until(lambda: mapped(1, 3) and mapped(1, 3)[-1], session.hypr)
    require(a['window'] != b['window'] and a['handle'] != b['handle'],
            ('denial owners not independent', a, b))
    selector_a = 'address:' + clients[0]['address']
    session.hc('eval', 'assert(hl.dispatch(hl.dsp.window.set_prop({prop="no_screen_share",'
               f'value="1",window={json.dumps(selector_a)}}})).ok)')
    evidence.until(lambda: session.hc('getprop', selector_a, 'no_screen_share') == 'true', session.hypr)

    def denied():
        rows = smoke_rows(session)[offset:]
        denial = next((row for row in rows if row['kind'] == 'denied' and
                       row.get('window') == a['window'] and row.get('handle') == a['handle'] and
                       row.get('reason') == 'protected'), None)
        ended = next((row for row in rows[rows.index(denial) + 1:] if row['kind'] == 'end' and
                      row.get('window') == a['window'] and row.get('handle') == a['handle'] and
                      row.get('life') == '0' and row.get('why') == '1'), None) if denial else None
        return (denial, ended) if denial and ended else None
    denial, ended = evidence.until(denied, session.hypr)
    before_denial = smoke_rows(session)[offset:]
    denial_index = before_denial.index(denial)
    prior_b = [row for row in before_denial[:denial_index] if row['kind'] == 'mapped' and
               row.get('window') == b['window'] and row.get('handle') == b['handle']]
    require(prior_b, ('survivor had no accepted pose before denial', b))
    before_b = prior_b[-1]
    def public_survivor():
        current = lookup(session, processes[1], IDS[1])
        protection = session.hc('getprop', 'address:' + clients[1]['address'], 'no_screen_share')
        require(current and current['pid'] == clients[1]['pid'] and
                current['address'] == clients[1]['address'] and tuple(current['size']) == size and
                protection == 'false', ('survivor is no longer the public resized owner', current, protection))
        return dict(pid=current['pid'], address=current['address'], size=current['size'],
                    no_screen_share=protection)
    public_at_denial = public_survivor()
    send(processes[0], 'close', IDS[0])
    evidence.until(lambda: not lookup(session, processes[0], IDS[0]), processes[0])
    after_close = len(smoke_rows(session))
    survivor = evidence.until(lambda: next((row for row in smoke_rows(session)[after_close:] if
        row['kind'] == 'mapped' and row.get('window') == b['window'] and
        row.get('handle') == b['handle'] and row.get('renderer') == b['renderer'] and
        row.get('acquisition') == b['acquisition'] and row.get('event') == '3' and
        int(row.get('output', '0')) > 0 and int(row['tick']) > int(before_b['tick'])), None), session.hypr)
    public_after_denied_close = public_survivor()
    send(processes[1], 'close', IDS[1])
    evidence.until(lambda: not lookup(session, processes[1], IDS[1]), processes[1])

    def completed():
        rows = smoke_rows(session)[offset:]
        close = next((row for row in rows if row['kind'] == 'close' and
                      row.get('window') == b['window'] and row.get('revision') == '1'), None)
        end = next((row for row in rows if row['kind'] == 'end' and
                    row.get('window') == b['window'] and row.get('handle') == b['handle'] and
                    row.get('life') == '2' and row.get('ownership') == '0' and
                    row.get('why') == '0' and close and row.get('fadeout') == close['fadeout']), None)
        return (rows, close, end) if close and end else None
    rows, close, end = evidence.until(completed, session.hypr)
    denial_index = rows.index(denial)
    require(not any(row['kind'] == 'mapped' and row.get('window') == a['window']
                    for row in rows[denial_index + 1:]),
            ('protected owner continued to receive mapped poses', rows))
    require(not any(row['kind'] in ('entry', 'close') and row.get('window') == a['window']
                    for row in rows), ('protected owner acquired package Close', rows))
    entry_index, entry = next((i, row) for i, row in enumerate(rows) if row['kind'] == 'entry' and
                              row.get('window') == b['window'])
    preceding = [row for row in rows[:entry_index] if row['kind'] == 'mapped' and
                 row.get('window') == b['window']]
    require(preceding, ('survivor has no accepted predecessor', rows))
    last = preceding[-1]
    require(last['handle'] == entry['handle'] == close['handle'] == b['handle'] and
            last['renderer'] == entry['renderer'] == close['renderer'] == b['renderer'] and
            last['acquisition'] == entry['acquisition'] == close['acquisition'] == b['acquisition'] and
            last['monitor'] == entry['monitor'] == close['monitor'] and
            last['event'] == entry['previous'] == '3' and entry['retained'] == '1' and
            entry['tick'] == last['tick'] and int(entry['tick']) > 0 and
            close['tick'] == entry['incoming'] and close['event'] == '1' and
            int(close['tick']) > int(entry['tick']) and int(close['output']) > 0 and
            int(close['context'], 16) > 0 and
            entry['fadeout'] == close['fadeout'] != '0' and last['source'] == close['source'],
            ('denial survivor handoff mismatch', last, entry, close))
    require(not any(row['kind'] == 'fallback' and
                    (row.get('handle') == b['handle'] or row.get('fadeout') == close['fadeout'])
                    for row in rows), ('denial survivor used native Close', rows))
    survivor_interval = rows[rows.index(b):]
    survivor_ends = [row for row in survivor_interval
                     if row['kind'] == 'end' and row.get('window') == b['window']]
    require(survivor_ends == [end] and not any(row['kind'] in ('denied', 'bypass') and
            row.get('window') == b['window'] for row in survivor_interval),
            ('survivor lost ownership during denial control', rows))
    def clean():
        image = session.snap('denial-terminal')
        return image.mode == background.mode and image.size == background.size and \
            image.tobytes() == background.tobytes()
    evidence.until(clean, session.hypr)
    return dict(clients=clients, protected_owner=a, denial=denial, denied_end=ended,
                survivor_before=before_b, survivor_after_denied_close=survivor,
                public_at_denial=public_at_denial, public_after_denied_close=public_after_denied_close,
                last_mapped=last, entry=entry, close=close, end=end, receipts=rows,
                terminal_wallpaper_exact=True)




def strict_smoke(session, args, background, processes, clients, monitor):
    require(any(row['kind'] == 'ready' for row in smoke_rows(session)),
            'strict Smoke requires a diagnostics-enabled plugin and private receipt gate')
    manifest = json.dumps(str(args.smoke))
    params = json.dumps(json.dumps({'cfg_variation': 0}))
    selection = f'effect={manifest},effect_parameters={params}'
    configure(session, 'workspace={enabled=false},window={enabled=true,style="smoke",'
              'open={enabled=false},movement={enabled=true},'
              f'move={{{selection},effect_duration=12000}},'
              f'resize={{{selection},effect_duration=12000}},'
              f'close={{enabled=true,{selection},effect_duration=5000}}}}')
    settings = {}
    for event in ('move', 'resize', 'close'):
        for key in ('effect', 'effect_duration'):
            option = f'plugin:hyprimate:window:{event}:{key}'
            raw = json.loads(session.hc('-j', 'getoption', option))
            value = raw.get('str') if key == 'effect' else raw.get('int', raw.get('float'))
            require(value == (str(args.smoke) if key == 'effect' else
                              5000 if event == 'close' else 12000),
                    ('Smoke selection readback mismatch', option, raw))
            settings[option] = raw
    for option in ('movement:enabled', 'close:enabled'):
        key = 'plugin:hyprimate:window:' + option
        raw = json.loads(session.hc('-j', 'getoption', key))
        require(raw.get('bool') is True, ('Smoke event disabled', key, raw))
        settings[key] = raw
    offset = len(smoke_rows(session))
    session.move(clients[0], *END[0])
    moved = evidence.until(lambda: (c := lookup(session, processes[0], IDS[0])) and
                           tuple(c['at']) == END[0] and c, session.hypr)
    size = (SIZE[0] + 80, SIZE[1] + 56)
    selector = json.dumps('address:' + clients[1]['address'])
    session.hc('eval', f'assert(hl.dispatch(hl.dsp.window.resize({{x={size[0]},y={size[1]},'
               f'relative=false,window={selector}}})).ok)')
    resized = evidence.until(lambda: (c := lookup(session, processes[1], IDS[1])) and
                             tuple(c['size']) == size and c, session.hypr)

    def mapped(index, event):
        return [row for row in smoke_rows(session)[offset:] if row['kind'] == 'mapped' and
                row.get('address', '').lower() == clients[index]['address'].lower() and
                row.get('event') == str(event) and int(row.get('output', '0')) > 0 and
                int(row.get('context', '0'), 16) > 0]

    a = evidence.until(lambda: mapped(0, 2) and mapped(0, 2)[-1], session.hypr)
    b = evidence.until(lambda: mapped(1, 3) and mapped(1, 3)[-1], session.hypr)
    require(a['window'] != b['window'] and a['handle'] != b['handle'] and
            a['renderer'] != b['renderer'], ('owners not distinct', a, b))
    send(processes[0], 'close', IDS[0])
    evidence.until(lambda: not lookup(session, processes[0], IDS[0]), processes[0])

    def close_for(row):
        return next((item for item in smoke_rows(session)[offset:] if item['kind'] == 'close' and
                     item.get('window') == row['window'] and item.get('revision') == '1'), None)

    first = evidence.until(lambda: close_for(a), session.hypr)
    before_first = smoke_rows(session)[offset:]
    first_index = before_first.index(first)
    preceding_b = [row for row in before_first[:first_index] if row['kind'] == 'mapped' and
                   row.get('window') == b['window'] and row.get('handle') == b['handle']]
    require(preceding_b, ('B has no accepted pose before A Close', b))
    before_b = preceding_b[-1]
    survivor = evidence.until(lambda: next((item for item in reversed(mapped(1, 3))
        if item['handle'] == b['handle'] and item['renderer'] == b['renderer'] and
        item['acquisition'] == b['acquisition'] and int(item['tick']) > int(before_b['tick']) and
        int(item['output']) > int(first['output'])), None), session.hypr)
    current = lookup(session, processes[1], IDS[1])
    require(current and current['address'] == clients[1]['address'] and tuple(current['size']) == size,
            ('resized survivor lost', current))
    require(not any(row['kind'] == 'end' and row.get('window') == a['window']
                    for row in smoke_rows(session)[offset:]), 'A retired before B Close')
    send(processes[1], 'close', IDS[1])
    evidence.until(lambda: not lookup(session, processes[1], IDS[1]), processes[1])
    second = evidence.until(lambda: close_for(b), session.hypr)

    def completed():
        rows = smoke_rows(session)[offset:]
        return rows if all(any(row['kind'] == 'end' and row.get('window') == owner['window'] and
                               row.get('fadeout') == close['fadeout'] for row in rows)
                           for owner, close in ((a, first), (b, second))) else None
    rows = evidence.until(completed, session.hypr)
    require(first['fadeout'] != '0' and second['fadeout'] != '0' and
            first['fadeout'] != second['fadeout'], ('fadeout identity collision', first, second))
    comparisons = []
    for owner, close, event in ((a, first, 2), (b, second, 3)):
        entry_index, entry = next((i, row) for i, row in enumerate(rows) if
                                  row['kind'] == 'entry' and row.get('window') == owner['window'])
        close_index = rows.index(close)
        preceding = [row for row in rows[:entry_index] if row['kind'] == 'mapped' and
                     row.get('window') == owner['window']]
        require(preceding, ('missing accepted predecessor', owner))
        last = preceding[-1]
        require(entry_index < close_index and
                last['renderer'] == entry['renderer'] == owner['renderer'] == close['renderer'] and
                last['handle'] == entry['handle'] == owner['handle'] == close['handle'] and
                last['acquisition'] == entry['acquisition'] == owner['acquisition'] == close['acquisition'] and
                last['monitor'] == entry['monitor'] == close['monitor'] and
                last['event'] == str(event) and entry['previous'] == str(event) and
                entry['retained'] == '1' and int(entry['tick']) > 0 and
                entry['tick'] == last['tick'] and close['event'] == '1' and
                close['tick'] == entry['incoming'] and int(close['tick']) > int(entry['tick']) and
                int(close['output']) > 0 and int(last['output']) > 0 and
                int(close['context'], 16) > 0 and int(last['context'], 16) > 0 and
                entry['fadeout'] == close['fadeout'] and last['source'] == close['source'],
                ('invalid retained handoff', owner, last, entry, close))
        ends = [row for row in rows if row['kind'] == 'end' and row.get('window') == owner['window']]
        require(len(ends) == 1 and ends[0]['handle'] == owner['handle'] and
                ends[0]['fadeout'] == close['fadeout'] and ends[0]['life'] == '2' and
                ends[0]['ownership'] == '0' and ends[0]['why'] == '0',
                ('abnormal retirement', owner, ends))
        comparisons.append(dict(last_mapped=last, entry=entry, close=close, end=ends[0]))
    require(rows.index(second) < next(i for i, row in enumerate(rows) if row['kind'] == 'end' and
                                    row.get('window') == a['window']), 'A did not overlap B Close')
    require(not any(row['kind'] == 'bypass' and row.get('window') in (a['window'], b['window'])
                    for row in rows), ('native or workspace bypass', rows))
    require(not any(row['kind'] == 'fallback' for row in rows),
            ('native Close fallback during positive control', rows))
    def terminal_matches():
        image = session.snap('terminal')
        return image.mode == background.mode and image.size == background.size and \
            image.tobytes() == background.tobytes()
    evidence.until(terminal_matches, session.hypr)
    text = ((session.out / 'hyprland.log').read_text(errors='replace') + '\n' +
            session.instance_log.read_text(errors='replace'))
    failures = [line for line in text.splitlines() if 'using native fallback' in line or
                ('[hyprimate]' in line and 'external effect' in line.lower()) or
                'GL_INVALID_' in line or 'OpenGL error' in line]
    require(not failures, ('external effect failure', failures))
    denial_control = denied_smoke(session, background, processes)
    text = ((session.out / 'hyprland.log').read_text(errors='replace') + '\n' +
            session.instance_log.read_text(errors='replace'))
    require(not any(('[hyprimate]' in line and 'external effect' in line.lower()) or
                    'GL_INVALID_' in line or 'OpenGL error' in line for line in text.splitlines()),
            'external effect or GL failure during denial control')
    return dict(style='smoke', mode='package', requested_scale=args.scale, monitor=monitor,
                clients=clients, moved=moved, resized=resized, configuration=settings,
                survivor_before_first_close=before_b, survivor_after_first_close=survivor,
                comparisons=comparisons, receipts=rows, denial_control=denial_control,
                terminal_wallpaper_exact=True, qualification='synchronous-retained-handoff-observed')


def protected_swarm_sibling(session, args, processes, background):
    """Prove privacy blocks one owner while its sibling survives and rearms."""
    configure_events(session, None, 'move')
    clients = []
    for index, (process, ident) in enumerate(zip(processes, IDS)):
        send(process, 'open', ident, width=SIZE[0], height=SIZE[1],
             construction='light' if index == 0 else 'dark')
        client = evidence.until(lambda process=process, ident=ident: lookup(session, process, ident), process)
        session.move(client, *START[index])
        client = evidence.until(lambda process=process, ident=ident, at=START[index]:
                                (c := lookup(session, process, ident)) and tuple(c['at']) == at and c, session.hypr)
        clients.append(client)
    require(len({c['address'] for c in clients}) == 2 and clients[0]['pid'] != clients[1]['pid'],
            ('Swarm clients are not independent', clients))

    protected = clients[0]
    selector = 'address:' + protected['address']
    session.hc('eval', 'assert(hl.dispatch(hl.dsp.window.set_prop({prop="no_screen_share",'
               'value="1",window=' + json.dumps(selector) + '})).ok)')
    require(session.hc('getprop', selector, 'no_screen_share') == 'true',
            'protected sibling property did not take effect')
    move_selection = require_package_selection(
        session, args.swarm, 'move', SWARM_OPTIONS, None, builtin=True)
    close_selection = require_package_selection(
        session, args.swarm, 'close', SWARM_OPTIONS, 1400, builtin=True)
    scale = args.scale
    protected_origin_box = tuple(round(value * scale) for value in
                                 (*START[0], START[0][0] + SIZE[0], START[0][1] + SIZE[1]))
    protected_frame = session.snap('swarm-protected-owner-baseline')
    protected_origin_delta = difference(
        protected_frame.crop(protected_origin_box), background.crop(protected_origin_box))
    require(protected_origin_delta == 0,
            ('privacy-protected source appeared in capture', protected_origin_delta))

    blocked_quiet_before = wait_route_quiet(session, 'swarm', ('move', 'shared'))
    blocked_before = route_count(profile(session, 'report'), 'swarm', ('move', 'shared'))
    blocked_ns = time.monotonic_ns()
    session.move(protected, *END[0])
    blocked_geometry = evidence.until(lambda: (c := lookup(session, processes[0], IDS[0])) and
                                      tuple(c['at']) == END[0] and c, session.hypr)
    protected_box = tuple(round(value * scale) for value in
                          (*END[0], END[0][0] + SIZE[0], END[0][1] + SIZE[1]))
    blocked_after = route_count(profile(session, 'report'), 'swarm', ('move', 'shared'))
    blocked_frame = session.snap('swarm-protected-owner-blocked')
    blocked_crop = difference(blocked_frame.crop(protected_box), background.crop(protected_box))
    require(blocked_after == blocked_before and blocked_crop == 0,
            ('privacy protection failed to block owner work or capture', blocked_before,
             blocked_after, blocked_crop, blocked_geometry))

    # Only B moves between the quiet profiler snapshots; its address and changed
    # output crop provide request correlation, not a fabricated owner ID.
    sibling_quiet_before = wait_route_quiet(session, 'swarm', ('move', 'shared'))
    before = route_count(profile(session, 'report'), 'swarm', ('move', 'shared'))
    log_offset = session.instance_log.stat().st_size
    move_ns = time.monotonic_ns()
    session.move(clients[1], *END[1])
    current = evidence.until(lambda: (c := lookup(session, processes[1], IDS[1])) and
                             tuple(c['at']) == END[1] and c, session.hypr)
    outcome = wait_draw_or_denial(session, 'swarm', ('move', 'shared'), before, log_offset)
    require(not outcome['fallback'] and outcome['count'] > before,
            ('unprotected sibling builtin Swarm Move had no draw delta', outcome))
    frame = session.snap('swarm-unprotected-sibling-move')
    active_box = tuple(round(value * scale) for value in
                       (END[1][0], END[1][1], END[1][0] + SIZE[0], END[1][1] + SIZE[1]))
    protected_during = difference(frame.crop(protected_box), background.crop(protected_box))
    sibling_during = difference(frame.crop(active_box), background.crop(active_box))
    require(protected_during == 0 and sibling_during > 1,
            ('privacy isolation or sibling visibility failed', protected_during, sibling_during, current))
    sibling_quiet_after = wait_route_quiet(session, 'swarm', ('move', 'shared'))

    # A's privacy-protected Close cannot displace B; after it completes, B is
    # retargeted and must produce a fresh sequential draw delta and visible crop.
    protected_close_before = route_count(profile(session, 'report'), 'swarm', ('close',))
    protected_close_ns = time.monotonic_ns()
    send(processes[0], 'close', IDS[0])
    evidence.until(lambda: not lookup(session, processes[0], IDS[0]), processes[0])
    protected_close_after = route_count(profile(session, 'report'), 'swarm', ('close',))
    survivor = lookup(session, processes[1], IDS[1])
    require(survivor and survivor['address'] == clients[1]['address'] and
            protected_close_after == protected_close_before,
            ('protected Close displaced a sibling or submitted package work', survivor,
             protected_close_before, protected_close_after))
    after_protected_close = session.snap('swarm-protected-sibling-close')
    sibling_after_close = difference(after_protected_close.crop(active_box), background.crop(active_box))
    protected_after_close = difference(after_protected_close.crop(protected_box), background.crop(protected_box))
    require(sibling_after_close > 1 and protected_after_close == 0,
            ('protected Close lost the sibling or leaked the protected source',
             sibling_after_close, protected_after_close))
    rearm_quiet_before = wait_route_quiet(session, 'swarm', ('move', 'shared', 'close'))
    rearm_before_frame = session.snap('swarm-sibling-before-rearm')
    rearm_before = route_count(profile(session, 'report'), 'swarm', ('move', 'shared'))
    rearm_ns = time.monotonic_ns()
    rearm_target = (END[1][0] - 35, END[1][1] - 20)
    session.move(survivor, *rearm_target)
    rearmed = evidence.until(lambda: (c := lookup(session, processes[1], IDS[1])) and
                             tuple(c['at']) == rearm_target and c, session.hypr)
    rearm = wait_draw_or_denial(session, 'swarm', ('move', 'shared'), rearm_before, log_offset)
    rearm_frame = session.snap('swarm-sibling-rearmed')
    rearm_box = tuple(round(value * scale) for value in
                      (rearm_target[0], rearm_target[1],
                       rearm_target[0] + SIZE[0], rearm_target[1] + SIZE[1]))
    union = (min(active_box[0], rearm_box[0]), min(active_box[1], rearm_box[1]),
             max(active_box[2], rearm_box[2]), max(active_box[3], rearm_box[3]))
    rearm_change = difference(rearm_before_frame.crop(union), rearm_frame.crop(union))
    rearm_visible = difference(rearm_frame.crop(rearm_box), background.crop(rearm_box))
    require(not rearm['fallback'] and rearm['count'] > rearm_before and
            rearm_change > 0 and rearm_visible > 1,
            ('surviving Swarm owner did not rearm visibly', rearm_before, rearm['count'],
             rearm_change, rearm_visible, rearmed))
    rearm_quiet_after = wait_route_quiet(session, 'swarm', ('move', 'shared'))

    close_before = route_count(profile(session, 'report'), 'swarm', ('close',))
    close_ns = time.monotonic_ns()
    send(processes[1], 'close', IDS[1])
    evidence.until(lambda: not lookup(session, processes[1], IDS[1]), processes[1])
    close_outcome = wait_draw_or_denial(session, 'swarm', ('close',), close_before, log_offset)
    require(not close_outcome['fallback'] and close_outcome['count'] > close_before,
            ('rearmed sibling Close route was not observed', close_outcome))
    close_quiet_after = wait_route_quiet(session, 'swarm', ('move', 'shared', 'close'))
    evidence.until(lambda: dual_exact(session.snap('swarm-sibling-terminal'), background), session.hypr)
    return dict(
        protected_owner=dict(pid=protected['pid'], address=protected['address'], no_screen_share_verified=True),
        sibling_owner=dict(pid=clients[1]['pid'], address=clients[1]['address']),
        move_selection=move_selection, close_selection=close_selection,
        protected_move=dict(request_ns=blocked_ns, geometry=blocked_geometry['at'],
                            profiler_before=blocked_before, profiler_after=blocked_after,
                            origin_crop_difference=protected_origin_delta,
                            protected_crop_difference=blocked_crop, quiet_before=blocked_quiet_before,
                            quiet_after=sibling_quiet_before),
        sibling_move=dict(request_ns=move_ns, geometry=current['at'],
                          profiler_before=before, profiler_after=outcome['count'],
                          profiler_draw_delta=outcome['count'] - before,
                          protected_crop_difference=protected_during,
                          sibling_crop_difference=sibling_during,
                          quiet_before=sibling_quiet_before, quiet_after=sibling_quiet_after),
        protected_close=dict(request_ns=protected_close_ns, profiler_before=protected_close_before,
                             profiler_after=protected_close_after,
                             sibling_crop_difference_after_close=sibling_after_close,
                             protected_crop_difference_after_close=protected_after_close,
                             quiet_before=sibling_quiet_after, quiet_after=rearm_quiet_before),
        sibling_rearm=dict(request_ns=rearm_ns, owner_address=rearmed['address'], target=rearm_target,
                           profiler_before=rearm_before, profiler_after=rearm['count'],
                           profiler_draw_delta=rearm['count'] - rearm_before,
                           visible_crop_changed=rearm_change, visible_crop_difference=rearm_visible,
                           quiet_before=rearm_quiet_before, quiet_after=rearm_quiet_after),
        sibling_close_request_ns=close_ns, terminal_wallpaper_exact=True,
        close_quiet_after=close_quiet_after,
        profiler_correlation='Aggregate output-wide route/operation counters require a 0.36-second quiet interval before sequential owner requests; mapped address/PID and visible crops correlate the sole changing request. There is no per-window profiler ID or post-present receipt.')


def run(session, args):
    session.hc('eval', 'hl.monitor({output=' + json.dumps(session.output) +
               f',mode="1280x960@60",position="0x0",scale={args.scale}}})')
    monitor = evidence.until(lambda: (m := session.monitor()) and abs(m['scale'] - args.scale) < .001 and m,
                             session.hypr)
    select(session, args.style, args.mode, args.paper_move, args.paper_close, args.smoke, args.swarm, False)
    background = stable_wallpaper(session)
    second = session.start(session.out / 'second-client.log', [sys.executable, HERE / 'paper_scene.py'],
                           stdin=subprocess.PIPE)
    evidence.until(lambda: '"ready": true' in (session.out / 'second-client.log').read_text(), second)
    processes = (session.scene, second)
    clients = []
    for index, (process, ident) in enumerate(zip(processes, IDS)):
        send(process, 'open', ident, width=SIZE[0], height=SIZE[1],
             construction='light' if index == 0 else 'dark')
        client = evidence.until(lambda: lookup(session, process, ident), process)
        session.move(client, *START[index])
        client = evidence.until(lambda: (c := lookup(session, process, ident)) and
                                tuple(c['at']) == START[index] and tuple(c['size']) == SIZE and c, session.hypr)
        clients.append(client)
    require(clients[0]['pid'] != clients[1]['pid'] and clients[0]['address'] != clients[1]['address'],
            ('clients are not independent', clients))
    def controls_ready():
        image = session.snap('both-flat')
        for x, y in START:
            box = (round(x * args.scale), round(y * args.scale),
                   round((x + SIZE[0]) * args.scale), round((y + SIZE[1]) * args.scale))
            if difference(image.crop(box), background.crop(box)) < 2:
                return None
        return image
    evidence.until(controls_ready, session.hypr)
    if args.strict_smoke:
        return strict_smoke(session, args, background, processes, clients, monitor)
    select(session, args.style, args.mode, args.paper_move, args.paper_close, args.smoke, args.swarm, True)
    route = 'swarm' if args.style == 'swarm' else 'shader' if args.mode == 'package' else args.style
    other = 'shader' if args.style == 'swarm' else args.style if args.mode == 'package' else 'shader'
    if args.style == 'swarm' and args.mode == 'package':
        require_package_selection(session, args.swarm, 'move', SWARM_OPTIONS, None, builtin=True)
        require_package_selection(session, args.swarm, 'close', SWARM_OPTIONS, 1400, builtin=True)
    log_offset = session.instance_log.stat().st_size
    session.hc('hyprimate:profile', 'start')
    result = dict(style=args.style, mode=args.mode, requested_scale=args.scale, monitor=monitor,
                  route=route, clients=[dict(pid=c['pid'], address=c['address'], at=c['at'], size=c['size'])
                                        for c in clients], moves=[], closes=[],
                  qualification='incomplete', limitations=[
                      'Profile counters are output-wide route/operation aggregates, not per-window receipts.',
                      'Pixel witnesses are not exact committed-pose or phase-locked equivalence proofs.',
                      ('Swarm ownership uses aggregate Swarm Move/Shared deltas only after a 0.36-second quiet interval; one mapped address/PID request and visible crop correlate the delta, never a per-window receipt.'
                       if args.style == 'swarm' else
                       'Owner attribution uses the selected style-specific evidence path; no presentation or scanout claim.')])
    if args.overlap_close:
        result['limitations'][-1] = ('Private dual worker receipts identify accepted owners within one draw-pass batch, ' 
                                     'not presentation or scanout timing.')
    evidence.save(session.out / 'progress.json', result)
    worker_handles = []
    for index, (process, ident, client) in enumerate(zip(processes, IDS, clients)):
        quiet_before = (wait_route_quiet(session, route, ('move', 'shared'))
                        if args.style == 'swarm' else None)
        before = route_count(profile(session, 'report'), route, ('move', 'shared'))
        action_log_offset = session.instance_log.stat().st_size
        sibling_index = 1 - index
        sibling = lookup(session, processes[sibling_index], IDS[sibling_index])
        sibling_box = None
        sibling_before_frame = None
        if args.style == 'swarm':
            require(sibling and sibling['address'] == clients[sibling_index]['address'] and
                    sibling['pid'] == clients[sibling_index]['pid'],
                    ('unmoved Swarm sibling identity changed', sibling_index, sibling))
            sx, sy = sibling['at']
            sibling_box = (round(sx * args.scale), round(sy * args.scale),
                           round((sx + SIZE[0]) * args.scale), round((sy + SIZE[1]) * args.scale))
            sibling_before_frame = session.snap(f'move-{index + 1}-sibling-before')
        started = time.monotonic_ns()
        # Dispatch a real translation to exactly one addressed mapped window.
        session.move(client, *END[index])
        current = evidence.until(lambda: (c := lookup(session, process, ident)) and
                                 tuple(c['at']) == END[index] and c, session.hypr)
        outcome = wait_draw_or_denial(session, route, ('move', 'shared'), before, action_log_offset)
        if args.style == 'swarm':
            require(current['address'] == client['address'] and current['pid'] == client['pid'],
                    (ident, 'Move changed the mapped owner identity', client, current))
            require(not outcome['fallback'] and outcome['count'] > before,
                    (ident, 'Swarm owner request had no package draw delta', outcome))
        image = session.snap(f'move-{index + 1}')
        x, y = END[index]
        box = (round(x * args.scale), round(y * args.scale),
               round((x + SIZE[0]) * args.scale), round((y + SIZE[1]) * args.scale))
        crop_difference = difference(image.crop(box), background.crop(box))
        require(crop_difference > 1, (ident, 'no visible mapped-window crop', crop_difference))
        sibling_change = sibling_visible = None
        if args.style == 'swarm':
            sibling_change = difference(sibling_before_frame.crop(sibling_box), image.crop(sibling_box))
            sibling_visible = difference(image.crop(sibling_box), background.crop(sibling_box))
            require(sibling_change == 0 and sibling_visible > 1,
                    (ident, 'unrequested sibling changed or disappeared', sibling_change, sibling_visible))
        quiet_after = (wait_route_quiet(session, route, ('move', 'shared'))
                       if args.style == 'swarm' else None)
        row = dict(client=ident, pid=current['pid'], address=current['address'],
                   request_ns=started, geometry=current['at'], profile_before=before,
                   profile_after=outcome['count'], profile_draw_delta=outcome['count'] - before,
                   crop_difference_from_wallpaper=crop_difference, fallbacks=outcome['fallback'])
        if args.style == 'swarm':
            row['sibling_owner'] = dict(pid=sibling['pid'], address=sibling['address'])
            row['sibling_unchanged_difference'] = sibling_change
            row['sibling_crop_difference_from_wallpaper'] = sibling_visible
            row['aggregate_quiet_before'] = quiet_before
            row['aggregate_quiet_after'] = quiet_after
        if args.worker_receipts:
            row['worker_receipts'] = [m for m in markers(session)
                                      if m['event'] == 'move' and m['mono_ns'] >= started]
            worker_handles.append(evidence.until(lambda: next((m['handle'] for m in row['worker_receipts']), None), session.hypr))
        result['moves'].append(row)
        evidence.save(session.out / f'move-{index + 1}-profile.json', outcome['report'])
        evidence.save(session.out / 'progress.json', result)
    for index, (process, ident) in enumerate(zip(processes, IDS)):
        quiet_before = (wait_route_quiet(session, route, ('move', 'shared', 'close'))
                        if args.style == 'swarm' else None)
        before = route_count(profile(session, 'report'), route, ('close',))
        action_log_offset = session.instance_log.stat().st_size
        started = time.monotonic_ns()
        send(process, 'close', ident)
        evidence.until(lambda: not lookup(session, process, ident), process)
        survivor = lookup(session, processes[1], IDS[1]) if index == 0 else None
        if index == 0:
            require(survivor and survivor['address'] == clients[1]['address'], 'other client lost after first Close')
        outcome = wait_draw_or_denial(session, route, ('close',), before, action_log_offset)
        if args.style == 'swarm':
            require(not outcome['fallback'] and outcome['count'] > before,
                    ('Swarm Close owner had no package draw delta', outcome))
        image = session.snap(f'close-{index + 1}')
        remaining_delta = None
        if survivor:
            x, y = survivor['at']
            box = (round(x * args.scale), round(y * args.scale),
                   round((x + SIZE[0]) * args.scale), round((y + SIZE[1]) * args.scale))
            remaining_delta = difference(image.crop(box), background.crop(box))
            require(remaining_delta > 1, ('survivor not visible after first Close', remaining_delta))
        quiet_after = (wait_route_quiet(session, route, ('move', 'shared', 'close'))
                       if args.style == 'swarm' else None)
        row = dict(client=ident, pid=clients[index]['pid'], address=clients[index]['address'],
                   request_ns=started, profile_before=before, profile_after=outcome['count'],
                   profile_draw_delta=outcome['count'] - before, fallbacks=outcome['fallback'],
                   survivor_address=survivor['address'] if survivor else None,
                   survivor_crop_difference=remaining_delta)
        if args.style == 'swarm':
            row['aggregate_quiet_before'] = quiet_before
            row['aggregate_quiet_after'] = quiet_after
        if args.worker_receipts:
            row['worker_receipts'] = [m for m in markers(session)
                                      if m['event'] == 'close' and m['mono_ns'] >= started]
        result['closes'].append(row)
        evidence.save(session.out / f'close-{index + 1}-profile.json', outcome['report'])
        evidence.save(session.out / 'progress.json', result)
        if index == 0 and args.overlap_close:
            previous = [m for m in markers(session) if m['handle'] == worker_handles[1] and
                        m['event'] == 'move' and m['mono_ns'] < started]
            require(previous, 'no accepted survivor pose before first Close')
            pair = evidence.until(lambda: paired_receipts(
                markers(session), worker_handles, ('close', 'move'), started, previous[-1]['serial']),
                session.hypr)
            result['first_close_survivor_presentation'] = pair
            result['survivor_after_first_close'] = pair[1]
            evidence.save(session.out / 'progress.json', result)
        if index == 0 and not args.overlap_close:
            # A's source interior is disjoint from B. This is a local erasure
            # witness, not a claim that A's whole effect has vanished.
            x, y = END[0]
            box = (round((x + 30) * args.scale), round((y + 30) * args.scale),
                   round((x + SIZE[0] - 30) * args.scale), round((y + SIZE[1] - 30) * args.scale))
            evidence.until(lambda: not ImageChops.difference(
                session.snap('first-source-erased').crop(box), background.crop(box)).getbbox(), session.hypr)
            require(lookup(session, processes[1], IDS[1]) is not None,
                    'second client disappeared while first source erased')
            result['first_source_interior_exactly_erased'] = True
            # Re-arm B only after A's Close and any prior Move draw have gone
            # quiet; correlate the new request with B's visible crop.
            rearm_quiet_before = (wait_route_quiet(session, route, ('move', 'shared', 'close'))
                                  if args.style == 'swarm' else None)
            before_move = route_count(profile(session, 'report'), route, ('move', 'shared'))
            move_log_offset = session.instance_log.stat().st_size
            rearm_before_frame = session.snap('survivor-before-rearm')
            rearm_ns = time.monotonic_ns()
            rearm_target = (END[1][0] - 35, END[1][1] - 20)
            session.move(clients[1], *rearm_target)
            rearmed = evidence.until(lambda: (c := lookup(session, processes[1], IDS[1])) and
                                     tuple(c['at']) == rearm_target and c, session.hypr)
            rearm = wait_draw_or_denial(session, route, ('move', 'shared'), before_move, move_log_offset)
            rearm_frame = session.snap('survivor-after-rearm')
            old_box = (round(END[1][0] * args.scale), round(END[1][1] * args.scale),
                       round((END[1][0] + SIZE[0]) * args.scale),
                       round((END[1][1] + SIZE[1]) * args.scale))
            new_box = (round(rearm_target[0] * args.scale), round(rearm_target[1] * args.scale),
                       round((rearm_target[0] + SIZE[0]) * args.scale),
                       round((rearm_target[1] + SIZE[1]) * args.scale))
            union = (min(old_box[0], new_box[0]), min(old_box[1], new_box[1]),
                     max(old_box[2], new_box[2]), max(old_box[3], new_box[3]))
            visible_change = difference(rearm_before_frame.crop(union), rearm_frame.crop(union))
            rearm_crop = difference(rearm_frame.crop(new_box), background.crop(new_box))
            if args.style == 'swarm':
                require(not rearm['fallback'] and rearm['count'] > before_move and
                        visible_change > 0 and rearm_crop > 1,
                        ('Swarm survivor did not visibly rearm', before_move, rearm['count'],
                         visible_change, rearm_crop, rearmed))
            rearm_quiet_after = (wait_route_quiet(session, route, ('move', 'shared'))
                                 if args.style == 'swarm' else None)
            rearm_row = dict(request_ns=rearm_ns, target=rearm_target,
                             owner_address=clients[1]['address'], owner_pid=clients[1]['pid'],
                             profile_before=before_move, profile_after=rearm['count'],
                             profile_draw_delta=rearm['count'] - before_move,
                             fallbacks=rearm['fallback'], visible_crop_changed=visible_change,
                             visible_crop_difference=rearm_crop)
            if args.style == 'swarm':
                rearm_row['aggregate_quiet_before'] = rearm_quiet_before
                rearm_row['aggregate_quiet_after'] = rearm_quiet_after
            if args.worker_receipts and not rearm['fallback']:
                rearm_row['worker_receipt'] = evidence.until(
                    lambda: next((m for m in markers(session)
                                  if m['event'] == 'move' and m['mono_ns'] >= rearm_ns), None), session.hypr)
            result['survivor_rearm'] = rearm_row
            evidence.save(session.out / 'survivor-rearm-profile.json', rearm['report'])
            evidence.save(session.out / 'progress.json', result)
        if index == 1 and args.overlap_close:
            result['overlapping_close_presentation'] = evidence.until(
                lambda: paired_receipts(markers(session), worker_handles, ('close', 'close'), started),
                session.hypr)
            evidence.save(session.out / 'progress.json', result)
    if args.style == 'swarm' and args.mode == 'package':
        result['protected_sibling'] = protected_swarm_sibling(
            session, args, processes, background)
    # Close draws must be observed before accepting the final matching wallpaper.
    evidence.until(lambda: (dual_exact if args.overlap_close else exact)(
        session.snap('terminal'), background), session.hypr)
    report = profile(session, 'stop')
    evidence.save(session.out / 'profile.json', report)
    result['terminal_wallpaper_exact_outside_marker'] = True
    result['fallback_lines'] = log_since(session, log_offset)
    result['other_route_draws'] = route_count(report, other, ('move', 'shared', 'close'))
    text = (session.out / 'hyprland.log').read_text(errors='replace')
    result['handoffs'] = [dict(event=m[1], serial=int(m[2]), mono_ns=int(m[3])) for m in HANDOFF.finditer(text)]
    if args.worker_receipts:
        draws = markers(session)
        result['worker_handles_by_client'] = dict(zip(IDS, worker_handles))
        result['worker_receipts'] = draws
        comparisons = []
        for index, close in enumerate(result['closes']):
            next_request = (result['closes'][index + 1]['request_ns']
                            if index + 1 < len(result['closes']) else time.monotonic_ns())
            handoff = next((h for h in result['handoffs'] if h['event'] == 'move' and
                            close['request_ns'] <= h['mono_ns'] < next_request), None)
            expected_handle = (worker_handles[index] if index == 0 or args.overlap_close else
                               (result['survivor_rearm']['worker_receipt'] or {}).get('handle'))
            preceding = [m for m in draws if handoff and m['event'] == 'move' and
                         m['handle'] == expected_handle and m['mono_ns'] <= handoff['mono_ns']]
            last = preceding[-1] if preceding else None
            comparisons.append(dict(client=IDS[index], selected=handoff, last_confirmed_move=last,
                                    serial_matches=bool(handoff and last and handoff['serial'] and
                                                        handoff['serial'] == last['serial'])))
            if args.overlap_close:
                require(comparisons[-1]['serial_matches'],
                        ('wrong owner or selected serial differs from last accepted pose', comparisons[-1]))
        result['worker_handoff_comparisons'] = comparisons
        first_request = result['closes'][0]['request_ns']
        rearm_request = (result['closes'][1]['request_ns'] if args.overlap_close else
                         result['survivor_rearm']['request_ns'])
        result['survivor_receipts_after_first_close_before_rearm'] = [
            m for m in draws if m['event'] == 'move' and m['handle'] == worker_handles[1] and
            first_request <= m['mono_ns'] < rearm_request]
        previous = [m for m in draws if m['event'] == 'move' and m['handle'] == worker_handles[1] and
                    m['mono_ns'] < first_request]
        result['survivor_last_receipt_before_first_close'] = previous[-1] if previous else None
    if args.overlap_close:
        require(not result['fallback_lines'], ('fallback observed', result['fallback_lines']))
        require(not result['other_route_draws'], ('unexpected other route', result['other_route_draws']))
        result['terminal_wallpaper_exact_outside_both_markers'] = True
    result['qualification'] = ('denied-or-fallback-observed' if result['fallback_lines'] else
                               'unexpected-other-route-observed' if result['other_route_draws'] else
                               'route-and-lifecycle-observed-not-exact-pose-proof')
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('output', type=Path)
    parser.add_argument('--plugin', type=Path, required=True)
    parser.add_argument('--render-node', type=Path,
                        help='override the active compositor GPU DRM render node')
    parser.add_argument('--style', choices=('paper', 'smoke', 'swarm'), required=True)
    parser.add_argument('--mode', choices=('native', 'package'), required=True)
    parser.add_argument('--scale', type=float, choices=(1, 1.25), required=True)
    parser.add_argument('--paper-move', type=Path)
    parser.add_argument('--paper-close', type=Path)
    parser.add_argument('--smoke', type=Path)
    parser.add_argument('--swarm', type=Path)
    parser.add_argument('--worker-receipts', action='store_true',
                        help='require private marker-enabled worker receipts (Paper package at scale 1)')
    parser.add_argument('--overlap-close', action='store_true',
                        help='interrupt B while A Close is still active (requires worker receipts)')
    parser.add_argument('--strict-smoke', action='store_true',
                        help='require synchronous Smoke Move/Resize to overlapping Close receipts')
    parser.add_argument('--runtime-root', type=Path, default=Path('/var/tmp'))
    args = parser.parse_args()
    if args.style == 'swarm' and args.mode != 'package':
        parser.error('Swarm lifecycle evidence requires its ordinary package route; native is a separate oracle')
    if args.overlap_close and not args.worker_receipts:
        parser.error('--overlap-close requires --worker-receipts')
    if args.worker_receipts and (args.style != 'paper' or args.mode != 'package' or args.scale != 1):
        parser.error('--worker-receipts requires a Paper package at scale 1')
    if args.strict_smoke and (args.style != 'smoke' or args.mode != 'package' or
                              args.worker_receipts or args.overlap_close):
        parser.error('--strict-smoke requires Smoke package and excludes worker options')
    args.plugin = args.plugin.resolve(strict=True)
    args.render_node = evidence.resolve_render_node(args.render_node)
    swarm_package = None
    if args.mode == 'package':
        required_manifests = {
            'paper': ('paper_move', 'paper_close'),
            'smoke': ('smoke',),
            'swarm': ('swarm',),
        }[args.style]
        for name in required_manifests:
            if getattr(args, name) is None:
                parser.error(f'--{name.replace("_", "-")} is required for {args.style} package mode')
            setattr(args, name, getattr(args, name).resolve(strict=True))
        if args.style == 'swarm':
            swarm_package = package_artifacts(args.swarm)
    if args.strict_smoke:
        os.environ.pop('HYPRIMATE_WINDOW_WORKER_RECEIPT_TRACE', None)
        os.environ['HYPRIMATE_SMOKE_SYNCHRONOUS_EVIDENCE'] = '1'
        package = args.smoke.parent
        manifest = json.loads(args.smoke.read_text())
        lifecycle = manifest.get('window_lifecycle', {})
        require(manifest.get('version') == 2 and
                set(manifest.get('events', ())) == {'open', 'close', 'move', 'resize'} and
                lifecycle.get('version') == 1 and 'worker_version' not in lifecycle and
                lifecycle.get('close_placement') == 'fixed' and
                manifest.get('wasm', {}).get('path') == 'simulation.wasm' and
                any(p.get('fragment') == 'smoke.frag' for p in manifest.get('passes', ())),
                'strict mode requires the ordinary synchronous Smoke package')
        require(not any(path.is_symlink() for path in package.rglob('*')),
                'strict package hashing does not accept symlinks')
        package_before = {str(path.relative_to(package)): construction.digest(path)
                          for path in sorted(package.rglob('*')) if path.is_file()}
        plugin_before = construction.digest(args.plugin)
    else:
        if args.worker_receipts:
            os.environ['HYPRIMATE_WINDOW_WORKER_RECEIPT_TRACE'] = '1'
        else:
            os.environ.pop('HYPRIMATE_WINDOW_WORKER_RECEIPT_TRACE', None)
        if args.overlap_close:
            os.environ['HYPRIMATE_WINDOW_WORKER_RECEIPT_DUAL'] = '1'
        else:
            os.environ.pop('HYPRIMATE_WINDOW_WORKER_RECEIPT_DUAL', None)
    result = evidence.session_run(args.output.resolve(), args.plugin, args.render_node, 'native',
                                  lambda session: run(session, args), runtime_root=args.runtime_root)
    result['plugin_sha256'] = construction.digest(args.plugin)
    if args.strict_smoke:
        package_after = {str(path.relative_to(package)): construction.digest(path)
                         for path in sorted(package.rglob('*')) if path.is_file()}
        require(package_before == package_after and plugin_before == result['plugin_sha256'],
                'plugin or Smoke package changed during evidence collection')
        result['smoke_package_sha256'] = package_before
    manifest_names = {
        'paper': ('paper_move', 'paper_close'),
        'smoke': ('smoke',),
        'swarm': ('swarm',),
    }[args.style] if args.mode == 'package' else ()
    result['manifest_sha256'] = {name: construction.digest(getattr(args, name))
                                 for name in manifest_names}
    if swarm_package:
        result['swarm_package'] = swarm_package
    evidence.save(args.output / 'observations.json', result)
    print(json.dumps(dict(output=str(args.output), qualification=result['qualification'])), flush=True)


if __name__ == '__main__':
    main()

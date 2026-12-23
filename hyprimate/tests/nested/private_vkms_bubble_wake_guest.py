#!/usr/bin/env python3
"""Witness one Bubble move wake across owner detachment on private vkms."""
import json
import os
from pathlib import Path
import re
import tempfile
import time
import traceback
import sys

sys.path.insert(0, '/mnt/project/tests/nested')
import compute_evidence as evidence

OUT = Path('/evidence/bubble-wake')
PLUGIN = Path('/mnt/artifacts/hyprimate.so')
PACKAGE = Path('/mnt/artifacts/bubble') / Path('/mnt/bubble-manifest').read_text().strip()
IDENT = 'bubble-wake-owner'


class GuestSession(evidence.DrmSession):
    def __init__(self, *args, **kwargs):
        super().__init__(*args, **kwargs)
        self.env['LD_LIBRARY_PATH'] = '/mnt/private-lib'

    def wrap_argv(self, argv):
        return argv

    def start(self, log, argv, **kwargs):
        if Path(str(argv[0])).name == 'Hyprland':
            kwargs['extra'] = dict(kwargs.get('extra') or {},
                LD_LIBRARY_PATH='/mnt/private-lib',
                HYPRIMATE_CONTINUATION_BODY_WITNESS=str(PACKAGE),
                HYPRLAND_PRIVATE_CONTINUATION_BODY_TEST='1')
        return super().start(log, argv, **kwargs)

    def boot(self):
        instance = super().boot()
        self.verify_device(hardware=False)
        text = self.instance_log.read_text(errors='replace')
        if not re.search(r'Starting backend for ' + re.escape(str(self.node)) + r', with driver vkms(?:\s|$)', text):
            raise RuntimeError('guest compositor did not report vkms')
        return instance


def rows():
    path = OUT / 'hyprland.log'
    result = []
    for index, line in enumerate(path.read_text(errors='replace').splitlines()):
        match = re.search(r'\[hyprimate\] continuation (staged|accepted|packet|detached|notice|draw|terminal|cleanup) (.*)', line)
        if match:
            fields = dict(part.split('=', 1) for part in match[2].split() if '=' in part)
            result.append(dict(kind=match[1], line=index, raw=line, **fields))
        native = re.search(r'hyprimate continuation body committed (.*)', line)
        if native:
            fields = dict(part.split('=', 1) for part in native[1].split() if '=' in part)
            result.append(dict(kind='committed', line=index, raw=line, **fields))
    return result


def same(a, b, *keys):
    return all(a.get(k) is not None and a.get(k) == b.get(k) for k in keys)


def accepted_wake(after):
    events = [r for r in rows() if r['line'] >= after]
    for accepted in events:
        if accepted['kind'] != 'accepted':
            continue
        for staged in events:
            if (staged['kind'] == 'staged' and staged['line'] < accepted['line'] and
                int(staged.get('records', '0')) > 0 and
                same(staged, accepted, 'owner', 'revision', 'generation', 'declaration')):
                for packet in events:
                    if not (packet['kind'] == 'packet' and packet['line'] > accepted['line'] and
                            int(packet.get('records', '0')) > 0 and
                            same(packet, accepted, 'owner', 'producer', 'revision', 'generation', 'declaration')):
                        continue
                    for draw in events:
                        if (draw['kind'] == 'draw' and draw.get('placement') == 'under_owner' and
                            draw['line'] > packet['line'] and
                            same(draw, packet, 'owner', 'generation', 'declaration', 'submission')):
                            return dict(staged=staged, accepted=accepted, packet=packet, under_owner=draw)
    return None


def later(kind, start, anchor, **wanted):
    for row in rows():
        if (row['line'] > start and row['kind'] == kind and
            same(row, anchor, 'generation', 'declaration') and
            all(row.get(k) == v for k, v in wanted.items())):
            return row
    return None



def committed(draw):
    return next((r for r in rows() if r['kind'] == 'committed' and r['line'] > draw['line'] and
                 same(r, draw, 'output', 'incarnation', 'submission', 'generation', 'declaration')), None)


def main():
    if list(Path('/dev/input').glob('event*')):
        raise RuntimeError('guest unexpectedly has input devices')
    OUT.mkdir(parents=True)
    node = Path(evidence.vkms_device())
    result = None
    try:
        with tempfile.TemporaryDirectory(prefix='bubble-wake-', dir='/tmp') as runtime:
            session = GuestSession(Path(runtime), OUT, PLUGIN, node, 'native', es30=True, capture_boot=False)
            try:
                instance = session.boot()
                effect = json.dumps(str(PACKAGE))
                session.hc('eval', 'hl.config({plugin={hyprimate={workspace={enabled=false},'
                    'window={enabled=true,style="bubble",open={enabled=false},close={enabled=false},'
                    'movement={enabled=true},move={effect=' + effect + ',effect_duration=12000}}}}})')
                errors = session.hc('configerrors')
                if errors.strip():
                    raise RuntimeError(('configuration errors', errors))
                session.hc('dismissnotify', '-1')
                owner = session.open(IDENT, image=True)
                time.sleep(.7)
                start = len((OUT / 'hyprland.log').read_text(errors='replace').splitlines())
                x, y = owner['at']
                for i in range(1, 9):
                    session.move(owner, x + 14 * i, y + 4 * i)
                    time.sleep(.025)
                moved = evidence.until(lambda: session.lookup(IDENT) if session.lookup(IDENT) and
                                       session.lookup(IDENT)['at'] != owner['at'] else None, session.scene)
                wake = evidence.until(lambda: accepted_wake(start), session.hypr)
                under_commit = evidence.until(lambda: committed(wake['under_owner']), session.hypr)
                session.close(IDENT)
                detached = evidence.until(lambda: later('detached', wake['under_owner']['line'], wake['accepted'],
                    owner=wake['accepted']['owner'], producer=wake['accepted']['producer']), session.hypr)
                notice = evidence.until(lambda: later('notice', detached['line'], detached,
                    owner=detached['owner'], producer=detached['producer'], revision=detached['revision']), session.hypr)
                post = evidence.until(lambda: later('draw', notice['line'], detached,
                    placement='post_windows', submission=notice['submission']), session.hypr)
                post_commit = evidence.until(lambda: committed(post), session.hypr)
                terminal = evidence.until(lambda: later('terminal', post['line'], detached, retired='1'), session.hypr)
                def cleaned():
                    return next((r for r in rows() if r['kind'] == 'cleanup' and r['line'] > terminal['line'] and
                        same(r, terminal, 'output', 'incarnation') and r.get('debt_remaining') == '0' and
                        r.get('completed') == '1'), None)
                cleanup = evidence.until(cleaned, session.hypr)
                result = dict(kind='private-bubble-wake', instance=instance, monitor=session.monitor(),
                    owner=owner, moved=moved, wake=wake, under_commit=under_commit, detached=detached, notice=notice,
                    post_windows=post, post_commit=post_commit,
                    terminal=terminal, cleanup=cleanup,
                    plugin_sha256=evidence.construction.digest(PLUGIN),
                    package_artifacts={str(p.relative_to(PACKAGE.parent)): evidence.construction.digest(p)
                        for p in PACKAGE.parent.rglob('*') if p.is_file()},
                    limitations='Private patched host and Mesa software vkms only; receipts show compositor operations, not physical presentation or visual parity. Released layer leases may leave pooled framebuffer storage allocated.')
            finally:
                session.cleanup()
        evidence.save(OUT / 'observations.json', result)
    except Exception:
        (OUT / 'failure.txt').write_text(traceback.format_exc())
        raise
    print('HYPRPRIMATE_WAKE_COMPLETE', flush=True)


if __name__ == '__main__':
    main()

#!/usr/bin/python
"""Run only in the read-only-staged private vkms guest; emit bounded evidence."""
import base64
import json
import os
from pathlib import Path
import re
import select
import subprocess as sp
import sys
from oracle import check_image
import time

MODE = Path('/mnt/mode').read_text().strip()
if MODE not in {'baseline', 'sample', 'protect', 'late', 'capture'}:
    raise RuntimeError('unknown private guest leg')
PREFIX = 'post-wallpaper-probe '
BASE = Path('/tmp')


def require(condition, message):
    if not condition:
        raise RuntimeError(str(message))


def eventually(fn, process=None, timeout=25):
    end = time.monotonic() + timeout
    while time.monotonic() < end:
        if process is not None and process.poll() is not None:
            raise RuntimeError(('process exited', process.args, process.returncode))
        result = fn()
        if result:
            return result
        time.sleep(0.04)
    raise RuntimeError(('timed out', getattr(fn, '__name__', repr(fn))))


def hc(*args):
    result = sp.run(['/usr/bin/hyprctl', *args], capture_output=True, text=True, timeout=8)
    require(result.returncode == 0, ('hyprctl failed', args, result.stdout, result.stderr))
    return result.stdout.strip()


def log_text():
    path = Path('/tmp/hyprland.stdout')
    return path.read_text(errors='replace') if path.exists() else ''


def receipts():
    found = []
    for line in log_text().splitlines():
        if PREFIX not in line:
            continue
        line = line.split(PREFIX, 1)[1]
        fields = line.split()
        if fields:
            row = {'kind': fields[0]}
            row.update(part.split('=', 1) for part in fields[1:] if '=' in part)
            found.append(row)
    return found


def matching(rows, kind, **fields):
    return [row for row in rows if row['kind'] == kind and all(row.get(k) == str(v) for k, v in fields.items())]


def joined_output(after=0, sampled=None, result='committed', newer_seq=None, submission=None):
    rows = receipts()
    for output in rows[after:]:
        if output['kind'] != 'output':
            continue
        key = dict(serial=output.get('serial'), epoch=output.get('epoch'))
        if submission is not None and any(key[name] != submission.get(name) for name in ('serial', 'epoch')):
            continue
        results = matching(rows, 'result', **key, result=result)
        if not results:
            continue
        paints = matching(rows, 'paint', **key)
        checkpoints = matching(rows, 'checkpoint', **key)
        if sampled is not None and bool(paints) != sampled:
            continue
        if sampled and (len(paints) != 1 or len(checkpoints) != 1 or
                        not matching(rows, 'background', **key, seq=checkpoints[0].get('seq'),
                                     buffer=checkpoints[0].get('buffer'))):
            continue
        if newer_seq is not None and (not checkpoints or int(checkpoints[0].get('seq', '0')) <= newer_seq):
            continue
        if len(results) != 1:
            continue
        if submission is None and rows.index(output) >= rows.index(results[0]):
            continue
        if submission is not None and (results[0].get('commit') != submission.get('commit') or
                                       rows.index(results[0]) >= rows.index(output)):
            continue
        if sampled:
            backgrounds = matching(rows, 'background', **key, seq=checkpoints[0]['seq'],
                                   buffer=checkpoints[0]['buffer'])
            if len(backgrounds) != 1 or not (rows.index(backgrounds[0]) < rows.index(checkpoints[0]) <
                                             rows.index(paints[0]) < rows.index(output)):
                continue
            if paints[0].get('seq') != checkpoints[0]['seq']:
                continue
        path = BASE / ('post-wallpaper-probe-' + output['serial'] + '.rgba')
        if path.exists():
            require((output.get('x'), output.get('y'), output.get('width'), output.get('height')) ==
                    ('140', '76', '104', '72'), ('wrong readback extent', output))
            image = path.read_bytes()
            if len(image) != 104 * 72 * 4:
                continue
            return dict(output=output, result=results[0], paint=paints[0] if paints else None,
                        checkpoint=checkpoints[0] if checkpoints else None,
                        rgba=base64.b64encode(image).decode())
    return None


def wait_line(process, target, timeout=25):
    end = time.monotonic() + timeout
    pending = bytearray()
    while time.monotonic() < end:
        ready, _, _ = select.select([process.stdout.fileno()], [], [], max(0, end - time.monotonic()))
        if not ready:
            break
        byte = os.read(process.stdout.fileno(), 1)
        if not byte:
            raise RuntimeError(('client exited', process.args))
        if byte != b'\n':
            pending.extend(byte)
            continue
        line = pending.decode(errors='strict')
        pending.clear()
        print('GUEST_CLIENT ' + line, flush=True)
        if target(line):
            return line
    raise RuntimeError(('client event timed out', process.args))


def send(process, text):
    process.stdin.write(text + '\n')
    process.stdin.flush()


def main():
    compositor = sp.Popen(['/usr/bin/Hyprland', '-c', '/mnt/hyprland.lua'], stdout=open('/tmp/hyprland.stdout', 'w'),
                          stderr=sp.STDOUT, env=os.environ.copy())
    clients = []
    result = {'mode': MODE}
    try:
        def discover():
            response = sp.run(['/usr/bin/hyprctl', 'instances', '-j'], text=True, capture_output=True)
            if response.returncode:
                return None
            try:
                return json.loads(response.stdout) or None
            except json.JSONDecodeError:
                return None
        instance = eventually(discover, compositor)
        require(len(instance) == 1, ('unexpected compositor instances', instance))
        os.environ['HYPRLAND_INSTANCE_SIGNATURE'] = instance[0]['instance']
        os.environ['WAYLAND_DISPLAY'] = instance[0]['wl_socket']
        monitor = eventually(lambda: json.loads(hc('-j', 'monitors')) or None, compositor)
        require(len(monitor) == 1 and monitor[0]['name'] == 'Virtual-1' and
                monitor[0]['width'] == 1024 and monitor[0]['height'] == 768 and
                monitor[0]['scale'] == 1 and monitor[0]['transform'] == 0, ('invalid monitor', monitor))
        require(not hc('configerrors'), 'invalid synthetic compositor config')
        # No capture process, session, or request exists at any point before this scene's sampled result.
        layer = sp.Popen(['/usr/bin/post-wallpaper-layer-client'], stdin=sp.PIPE, stdout=sp.PIPE,
                         stderr=sp.STDOUT, text=True, bufsize=1)
        clients.append(layer)
        wait_line(layer, lambda s: s.startswith('frame A'))
        if MODE != 'baseline':
            require(hc('plugin', 'load', '/mnt/post-wallpaper-probe.so') == 'ok', 'adapter load failed')
            eventually(lambda: 'post-wallpaper-guest invalid-context rejected=1' in Path('/tmp/hyprland.stdout').read_text(), compositor)
            # Loading a subscriber does not itself schedule a scene traversal.
            send(layer, 'A')
            wait_line(layer, lambda s: s.startswith('frame A'))
            result['A'] = eventually(lambda: joined_output(sampled=True), compositor)
        else:
            result['A'] = eventually(lambda: joined_output(sampled=False), compositor)
        previous = len(receipts())
        send(layer, 'B')
        wait_line(layer, lambda s: s.startswith('frame B'))
        result['B'] = eventually(lambda: joined_output(previous, sampled=MODE != 'baseline',
            newer_seq=int(result['A']['checkpoint']['seq']) if MODE != 'baseline' else None), compositor)
        if MODE != 'baseline':
            require(int(result['B']['checkpoint']['seq']) > int(result['A']['checkpoint']['seq']) and
                    result['B']['checkpoint']['buffer'] != result['A']['checkpoint']['buffer'],
                    ('background B was not a newly applied buffer', result['A']['checkpoint'], result['B']['checkpoint']))
        check_image(result['A']['rgba'], 'A', MODE != 'baseline')
        check_image(result['B']['rgba'], 'B', MODE != 'baseline')
        if MODE == 'protect':
            before = len(receipts())
            send(layer, 'protect')
            wait_line(layer, lambda s: s.startswith('frame C'))
            eventually(lambda: matching(receipts()[before:], 'policy', state='protected'), compositor)
            repair = eventually(lambda: matching(receipts()[before:], 'repair-committed'), compositor)[0]
            send(layer, 'unprotect')
            wait_line(layer, lambda s: s == 'unmapped C')
            eventually(lambda: matching(receipts()[before:], 'policy', state='protected-fadeout'), compositor)
            def clear_after_fadeout():
                observed = receipts()[before:]
                last_fade = max((i for i, row in enumerate(observed)
                                 if row['kind'] == 'policy' and row.get('state') == 'protected-fadeout'), default=-1)
                return last_fade >= 0 and any(row['kind'] == 'policy' and row.get('state') == 'clear'
                                              for row in observed[last_fade + 1:])
            eventually(clear_after_fadeout, compositor)
            rows = receipts()[before:]
            protected_start = next(i for i, row in enumerate(rows) if row['kind'] == 'policy' and row.get('state') == 'protected')
            last_fade = max(i for i, row in enumerate(rows) if row['kind'] == 'policy' and row.get('state') == 'protected-fadeout')
            clear_index = next(i for i, row in enumerate(rows) if i > last_fade and row['kind'] == 'policy' and row.get('state') == 'clear')
            repair_result = matching(rows, 'result', serial=repair['serial'], epoch=repair['epoch'],
                                     commit=repair['commit'], result='committed')
            require(len(repair_result) == 1 and protected_start <= rows.index(repair_result[0]) < rows.index(repair) < clear_index,
                    ('protected repair did not commit before protection cleared', repair, repair_result))
            require(not [r for r in rows[protected_start:clear_index] if r['kind'] in ('background', 'checkpoint', 'paint')],
                    ('acquired or sampled while protected/fading', rows[protected_start:clear_index]))
            require(hc('post-wallpaper-lease:disarm') == 'ok', 'cannot disarm after protected fadeout')
            after_clear = len(receipts())
            send(layer, 'B')
            wait_line(layer, lambda s: s.startswith('frame B'))
            result.update(repair=repair, policy=rows, clean=eventually(lambda: joined_output(after_clear, sampled=False), compositor))
            check_image(result['clean']['rgba'], 'B', False)
        elif MODE == 'late':
            before = len(receipts())
            require(hc('post-wallpaper-lease:revoke-before-copy') == 'ok', 'late revoke was not armed')
            send(layer, 'A')
            wait_line(layer, lambda s: s.startswith('frame A'))
            revoke = eventually(lambda: matching(receipts()[before:], 'late-revoke'), compositor)[0]
            rejected = eventually(lambda: matching(receipts()[before:], 'result', serial=revoke['serial'],
                                                    epoch=revoke['epoch'], result='rejected'), compositor)[0]
            repair = eventually(lambda: matching(receipts()[before:], 'repair-committed'), compositor)[0]
            require(int(repair['serial']) > int(revoke['serial']), ('repair did not follow revocation', revoke, repair))
            trace = receipts()[before:]
            same = dict(serial=revoke['serial'], epoch=revoke['epoch'])
            paint = matching(trace, 'paint', **same)
            require(len(paint) == 1 and trace.index(paint[0]) < trace.index(revoke) < trace.index(rejected) < trace.index(repair) and
                    not matching(trace, 'result', **same, result='committed'),
                    ('late control did not revoke after paint before commit', trace))
            clean_repair = eventually(lambda: joined_output(before, sampled=False, submission=repair), compositor)
            check_image(clean_repair['rgba'], 'A', False)
            result.update(revoke=revoke, rejected=rejected, repair=repair, clean_repair=clean_repair, trace=receipts()[before:])
        elif MODE == 'capture':
            capture = sp.Popen(['/usr/bin/capture-hold-client', 'Virtual-1', '/tmp/first-copy'],
                               stdin=sp.PIPE, stdout=sp.PIPE, stderr=sp.STDOUT, text=True, bufsize=1)
            clients.append(capture)
            send(capture, '{"capture":true}')
            ready = wait_line(capture, lambda s: '"ready"' in s)
            frame = json.loads(ready)
            ppm = Path(frame['ready']).read_bytes()
            copied = eventually(lambda: matching(receipts(), 'copied'), compositor)[0]
            promoted = matching(receipts(), 'mirror-promoted', backing=copied['backing'])
            saved = matching(receipts(), 'mirror-saved', backing=copied['backing'])
            require(len(promoted) == 1 and saved and int(promoted[0]['serial']) > int(result['B']['output']['serial']) and
                    promoted[0]['serial'] == saved[-1]['serial'] == copied['serial'] and
                    int(copied['session']) > 0 and int(copied['frame']) > 0,
                    ('first copy lacks matching clean committed backing', saved, promoted, copied))
            rows = receipts()
            committed = matching(rows, 'result', serial=promoted[0]['serial'], epoch=promoted[0]['epoch'],
                                 result='committed', commit=promoted[0]['commit'])
            require(len(committed) == 1 and saved[-1]['epoch'] == promoted[0]['epoch'] == copied['epoch'] and
                    rows.index(saved[-1]) < rows.index(committed[0]) < rows.index(promoted[0]) < rows.index(copied),
                    ('mirror backing was not saved and committed before the first copy', saved, committed, promoted, copied))
            require(len(matching(receipts(), 'copied')) == 1, 'more than one copy observed')
            result.update(first_copy=base64.b64encode(ppm).decode(), copied=copied, promoted=promoted[0], saved=saved[-1])
        result['receipts'] = receipts()
        result['stdout'] = Path('/tmp/hyprland.stdout').read_text(errors='replace')
        print('POST_WALLPAPER_RESULT ' + json.dumps(result, separators=(',', ':')), flush=True)
    finally:
        for client in clients:
            client.terminate()
        compositor.terminate()
        for process in clients + [compositor]:
            try: process.wait(timeout=5)
            except sp.TimeoutExpired:
                process.kill(); process.wait()
        print('HYPR_LOG_BEGIN', flush=True)
        print(log_text(), flush=True)
        print(Path('/tmp/hyprland.stdout').read_text(errors='replace'), flush=True)
        print('HYPR_LOG_END', flush=True)


if __name__ == '__main__':
    try:
        main()
    except Exception as error:
        print('POST_WALLPAPER_ERROR ' + repr(error), flush=True)
        sys.exit(1)

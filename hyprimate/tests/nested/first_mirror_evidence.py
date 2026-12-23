#!/usr/bin/env python3
"""Witness the first native mirror consumption of known retained pixels privately."""
import argparse
import json
from pathlib import Path
import re
import subprocess

from PIL import Image

import post_windows_target_evidence as target


evidence = target.evidence
require = target.require
GLYPH = (234, 240, 269, 273)
SENTINEL = (600, 400, 608, 408)
DESTINATION = 'witness-mirror'
FIXTURE_SIZE = (1280, 960)
PROBE = 'hl.plugin.post_windows_target_test'
RECEIPT = re.compile(r'^post-windows-target-probe mirror-([\w-]+) (.+)$', re.MULTILINE)


def receipts(session):
    text = (session.out / 'hyprland.log').read_text(errors='replace')
    return [dict(kind=kind, **dict(word.split('=', 1) for word in row.split()))
            for kind, row in RECEIPT.findall(text)]


def unique(rows, kind, **fields):
    matches = [row for row in rows if row['kind'] == kind and
               all(row.get(key) == value for key, value in fields.items())]
    require(len(matches) == 1, ('expected exactly one mirror receipt', kind, fields, matches))
    return matches[0]


def matched_commit(rows, receipt, phase):
    commit = unique(rows, 'commit', phase=phase, serial=receipt['serial'])
    require((receipt['output'], receipt['buffer']) == (commit['output'], commit['buffer']) and
            rows.index(receipt) < rows.index(commit), ('invalid mirror commit', receipt, commit))
    return commit


class ParkedCapture:
    def __init__(self, session, client):
        self.session = session
        self.log = session.out / 'parked-capture.log'
        self.folder = session.out / 'capture'
        self.process = session.start(self.log, [client, session.output, self.folder],
                                     stdin=subprocess.PIPE)
        self.count = 0

    def capture(self):
        self.process.stdin.write(b'{"capture":true}\n')
        self.process.stdin.flush()
        self.count += 1

        def parked():
            text = self.log.read_text(errors='replace')
            # Ignore a partial final stdout line until its newline is written.
            rows = [json.loads(row) for row in text.split('\n')[:-1] if row.startswith('{')]
            return rows if len(rows) >= self.count * 2 else None

        try:
            rows = evidence.until(parked, self.process)
        except RuntimeError as error:
            raise RuntimeError(('private capture did not produce a parked authorized frame',
                                self.log.read_text(errors='replace'))) from error
        require(len(rows) == self.count * 2 and rows[-1] == {'parked': True},
                ('capture session did not park after a single frame', rows))
        frame = rows[-2]
        path = Path(frame['ready']).resolve(strict=True)
        require(path.parent == self.folder and frame['format'] == 'ppm-rgb8' and
                (frame['width'], frame['height']) == FIXTURE_SIZE, ('capture frame metadata', frame))
        with Image.open(path) as image:
            require(image.mode == 'RGB' and image.size == FIXTURE_SIZE, ('capture image', path))
            return image.copy()

    def close(self):
        if self.process.poll() is None:
            self.process.stdin.close()  # EOF destroys the parked session.
            self.process.wait(timeout=8)


def wait_snapshot(session, phase):
    def completed():
        rows = receipts(session)
        require(not any(row['kind'] == 'denied' for row in rows), ('probe declined snapshot', rows))
        return rows if any(row['kind'] == 'commit' and row['phase'] == phase for row in rows) else None

    rows = evidence.until(completed, session.hypr)
    snapshot = unique(rows, 'snapshot', phase=phase)
    matched_commit(rows, snapshot, phase)
    return snapshot


def check_glyph(image, seeded):
    pixel = (240, 25, 186) if seeded else (18, 244, 173)
    footprint = image.crop(GLYPH)
    count = sum(target.close_color(actual, pixel, 3) for actual in footprint.get_flattened_data())
    require(count >= 480, ('capture did not contain the expected synthetic glyph', seeded, count))
    return count


def move_code(window, x, y):
    return ('assert(hl.dispatch(hl.dsp.window.move({x=' + str(x) + ',y=' + str(y) +
            ',relative=false,window="address:' + window['address'] + '"})).ok)')


def configure_outputs(session):
    require(session.hc('output', 'create', 'wayland', DESTINATION) == 'ok',
            'could not create an isolated Wayland mirror destination')
    # The first parent configure sets 1280x720, so apply the test mode after it.
    evidence.until(lambda: any(row['name'] == DESTINATION and row['height'] == 720
                               for row in json.loads(session.hc('-j', 'monitors'))), session.hypr)
    session.hc('eval', f'hl.monitor({{output="{session.output}",mode="1280x960@60",position="0x0",scale=1}}); '
               f'hl.monitor({{output="{DESTINATION}",mode="1280x960@60",position="1280x0",scale=1}}); '
               'hl.config({render={new_render_scheduling=false}})')

    def ready():
        outputs = {m['name']: m for m in json.loads(session.hc('-j', 'monitors'))}
        if set(outputs) != {session.output, DESTINATION}:
            return None
        for name, x in ((session.output, 0), (DESTINATION, 1280)):
            m = outputs[name]
            if (m['width'], m['height'], m['x'], m['y'], m['scale'], m['transform'], m['mirrorOf']) != (
                    *FIXTURE_SIZE, x, 0, 1, 0, 'none'):
                return None
        return outputs

    return evidence.until(ready, session.hypr)


def focus(session, output):
    session.hc('eval', f'assert(hl.dispatch(hl.dsp.focus({{monitor={json.dumps(output)}}})).ok)')
    require(json.loads(session.hc('-j', 'activeworkspace'))['monitor'] == output,
            ('could not focus private output', output))


def window_at(session, ident, monitor, x, y, w, h, style):
    session.send('open', ident, width=w, height=h, construction=style)
    item = evidence.until(lambda: session.lookup(ident), session.scene)
    session.hc('eval', move_code(item, x, y))
    return evidence.until(lambda: (item := session.lookup(ident)) and
                          item['monitor'] == monitor and item['at'] == [x, y] and
                          item['size'] == [w, h] and item, session.hypr)


def verify(session, probe, client, repair):
    session.hc('plugin', 'load', str(probe))
    capture = None
    try:
        outputs = configure_outputs(session)
        focus(session, session.output)
        target.prepare_scene(session)
        source = window_at(session, 'mirror-source-sentinel', outputs[session.output]['id'],
                           570, 390, 28, 28, 'dark')
        focus(session, DESTINATION)
        destination = window_at(session, 'mirror-destination-damage', outputs[DESTINATION]['id'],
                                1480, 210, 480, 240, 'light')
        focus(session, session.output)
        target.stable_baseline(session, 'mirror-scene-before-capture')
        capture = ParkedCapture(session, client)
        args = f'{json.dumps(session.output)},{json.dumps(DESTINATION)}'

        def arm(phase):
            session.hc('eval', f'assert({PROBE}.mirror_arm({args},{json.dumps(phase)}))')

        def paint_generation(value):
            log = session.out / 'gtk.log'
            prefix = log.stat().st_size
            session.send('generation', target.TARGET_ID, generation=value)
            evidence.until(lambda: any(row.get('id') == target.TARGET_ID and row.get('generation') == value
                                       for row in map(json.loads, log.read_text()[prefix:].splitlines())),
                           session.scene)

        arm('baseline')
        baseline = capture.capture()
        baseline_count = check_glyph(baseline, False)
        snapshots = [wait_snapshot(session, 'baseline')]
        paint_generation(1)
        arm('seed')
        seeded = capture.capture()
        seed_count = check_glyph(seeded, True)
        require(baseline.crop(SENTINEL).tobytes() == seeded.crop(SENTINEL).tobytes(),
                'source sentinel changed before mirror admission')
        snapshots.append(wait_snapshot(session, 'seed'))
        arm('clean')
        paint_generation(0)
        snapshots.append(wait_snapshot(session, 'clean'))
        require(len({(row['backing'], row['texture'], row['output']) for row in snapshots}) == 1 and
                [int(row['serial']) for row in snapshots] == sorted({int(row['serial']) for row in snapshots}),
                ('native mirror backing did not remain identical across captures and clean source render', snapshots))

        for step in range(32):
            before = len(receipts(session))
            repair_value = 'true' if repair else 'false'
            offset = step % 2
            source_move = move_code(source, 596 + offset, 394 + offset)
            destination_move = move_code(destination, 1481 + offset, 211 + offset)
            session.hc('eval', f'{source_move};{destination_move};'
                       f'local result={PROBE}.mirror_run({repair_value});'
                       'assert(result=="retry" or result=="complete", result)')
            rows = receipts(session)
            new = rows[before:]
            require(not any(row['kind'] == 'denied' for row in new), ('first native mirror declined', new))
            if any(row['kind'] == 'activate' for row in new):
                break
            require(len([row for row in new if row['kind'] == 'retry']) == 1,
                    ('no explicit source admission retry', new))
        else:
            raise RuntimeError(('could not obtain a source frame with disjoint real damage', rows))

        expected_glyph = 'baseline' if repair else 'seed'
        activated = unique(rows, 'activate', mode='repair' if repair else 'control')
        source_frame = unique(rows, 'source', serial=activated['serial'])
        source_commit = matched_commit(rows, source_frame, 'source')
        mirror = unique(rows, 'destination', source=source_frame['serial'])
        destination_commit = matched_commit(rows, mirror, 'destination')
        require(rows.index(activated) < rows.index(source_frame) < rows.index(source_commit) <
                rows.index(mirror) < rows.index(destination_commit), ('wrong first mirror ordering', rows))
        for field in ('backing', 'texture'):
            require(snapshots[-1][field] == activated[field] == source_frame[field] == mirror[field],
                    ('mirror did not consume the seeded backing', field, rows))
        require(source_frame['output'] == snapshots[-1]['output'] and
                mirror['output'] != source_frame['output'] and
                source_frame['glyph'] == mirror['glyph'] == expected_glyph and
                source_frame['sentinel_changed'] == mirror['sentinel_match'] == '1',
                ('first mirror did not match the expected source copy', rows))
        monitors = {row['name']: row for row in json.loads(session.hc('-j', 'monitors', 'all'))}
        require(monitors[DESTINATION]['mirrorOf'] == str(outputs[session.output]['id']),
                ('native destination was not a mirror', monitors))
        return dict(repair=repair, baseline_glyph_pixels=baseline_count, seed_glyph_pixels=seed_count,
                    outputs_before=outputs, outputs_after=monitors, receipts=rows,
                    version=json.loads(session.hc('-j', 'version')),
                    scope='First native mirror consumption after synthetic late setup; not first export, '
                          'protected-content revocation, or display presentation.')
    finally:
        try:
            if capture:
                capture.close()
        finally:
            if session.hypr.poll() is None:
                session.hc('plugin', 'unload', str(probe))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('output', type=Path)
    parser.add_argument('--plugin', required=True, type=lambda p: Path(p).resolve(strict=True))
    parser.add_argument('--probe', required=True, type=lambda p: Path(p).resolve(strict=True))
    parser.add_argument('--client', required=True, type=lambda p: Path(p).resolve(strict=True))
    parser.add_argument('--render-node', type=lambda p: Path(p).resolve(strict=True),
                        help='override the active compositor GPU DRM render node')
    args = parser.parse_args()
    output = args.output.resolve()
    args.render_node = evidence.resolve_render_node(args.render_node)
    if output.exists() or not args.render_node.is_char_device():
        parser.error('need a new output directory and a DRM render character device')
    for mode, repair in (('control', False), ('repair', True)):
        out = output / mode
        result = evidence.session_run(out, args.plugin, args.render_node, 'native',
                                      lambda session: verify(session, args.probe, args.client, repair))
        result['probe_sha256'] = evidence.construction.digest(args.probe)
        result['client_sha256'] = evidence.construction.digest(args.client)
        evidence.save(out / 'observations.json', result)
    print(f'First native mirror evidence written to {output}', flush=True)


if __name__ == '__main__':
    main()

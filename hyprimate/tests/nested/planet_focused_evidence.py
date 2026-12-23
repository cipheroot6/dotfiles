#!/usr/bin/env python3
"""Exercise all focused Planet window/shell variants in a private compositor."""
import argparse
import json
from pathlib import Path
import subprocess
import sys
import time

from PIL import ImageChops

import compute_evidence as evidence
from cube_package_evidence import configure, difference
import workspace_live_layers_evidence as live
import workspace_stack_evidence as stack

DURATION_MS = 2000
PACKAGE = Path(__file__).resolve().parents[2] / 'examples/shaders/planet-hop/effect.json'


def require(condition, detail):
    if not condition:
        raise RuntimeError(detail)


def verify(session, selector, hud=False):
    def switch(workspace):
        session.hc('dispatch', f'hl.dsp.focus({{workspace="{workspace}"}})')
        evidence.until(lambda: json.loads(session.hc('-j', 'activeworkspace'))['id'] == workspace,
                       session.hypr)

    configure(session, 'window={enabled=false},workspace={enabled=false}')
    session.hc('eval', 'hl.animation({leaf="windowsIn",enabled=false}); '
               'hl.animation({leaf="windowsMove",enabled=false}); '
               'hl.animation({leaf="fade",enabled=false})')
    layer_log = session.out / 'planet-layers.log'
    layer_client = live.__file__ if hud else stack.__file__
    session.layers = session.start(layer_log, [sys.executable, layer_client, '--layers'],
                                   stdin=subprocess.PIPE)
    evidence.until(lambda: '"ready": true' in layer_log.read_text(), session.layers)
    if hud:
        stack.set_layers(session, bottom=live.OLD_BOTTOM, top=live.OLD_TOP)
    else:
        stack.set_layers(session, wallpaper=(.08, .20, .72), bottom=(.95, .16, .10, .55),
                         top=(.10, .90, .26, .45))
    endpoints = {}
    for workspace, pos in ((2, (775, 615)), (1, (85, 70))):
        switch(workspace)
        session.move(session.open(f'planet-source-{workspace}', image=True), *pos)
        session.move(session.open(f'planet-overlap-{workspace}'), pos[0] - 30, pos[1] - 25)
        time.sleep(.8)
        endpoints[workspace] = session.snap(f'flat-{workspace}')
    require(difference(endpoints[1], endpoints[2]) > 5, 'expected visually distinct workspace endpoints')
    observations = {}
    for overlay in (('hud',) if hud else ('fade', 'world')):
        for windows in ('surface', 'fade'):
            for route in ('native', 'package'):
                mode = f'{overlay}-{windows}-{route}'
                expected = 'shader' if route == 'package' else 'planet_hop'
                options = (f'curve=\"linear\",duration={DURATION_MS},planet_layout=\"focused\",'
                           f'overlay_mode=\"{overlay}\",window_mode=\"{windows}\"')
                settings = ('workspace={enabled=true,style=\"planet_hop\",'
                            f'options={{planet_hop={{{options}}}}}')
                if route == 'package':
                    params = json.dumps({'overlay_world': overlay == 'world', 'window_fade': windows == 'fade'})
                    settings += (',effect=' + json.dumps(selector) + ',effect_duration=' + str(DURATION_MS) +
                                 ',effect_parameters=' + json.dumps(params))
                else:
                    settings += ',effect=""'
                configure(session, settings + '}')
                turns = []
                for workspace in (2, 1):
                    session.hc('hyprimate:profile', 'start')
                    start_receipt = len(stack.presented(session)) if route == 'package' else 0
                    started = time.monotonic()
                    switch(workspace)
                    time.sleep(.36)
                    early = session.snap(f'{mode}-to-{workspace}-early')
                    if hud:
                        stack.set_layers(session, bottom=live.NEW_BOTTOM, top=live.NEW_TOP)
                    time.sleep(.24)
                    later = session.snap(f'{mode}-to-{workspace}-later')
                    report = json.loads(session.hc('hyprimate:profile', 'stop'))
                    draws = {row['style']: row['drawn_frames'] for row in report['styles']
                             if row['domain'] == 'workspace' and row['drawn_frames']}
                    require(set(draws) == {expected} and draws[expected] > 4,
                            (mode, workspace, 'missing or substituted workspace owner', draws))
                    require(difference(early, later) > 1 and
                            min(difference(early, endpoint) for endpoint in endpoints.values()) > 3,
                            (mode, workspace, 'no distinct intermediate motion'))
                    receipts = stack.presented(session)[start_receipt:] if route == 'package' else []
                    if route == 'package':
                        # The logfile may flush the preceding turn's tail after
                        # its endpoint is already visible. Select the new turn
                        # by its authored phase-zero receipt, not the tail count.
                        starts = [i for i, row in enumerate(receipts) if row['progress'] == 0]
                        require(len(starts) == 1, (mode, workspace, 'expected one new authored turn', starts))
                        receipts = receipts[starts[0]:]
                        require(receipts and len({(r['generation'], r['source'], r['destination'], r['direction'])
                                                  for r in receipts}) == 1 and
                                receipts[-1]['progress'] > receipts[0]['progress'],
                                (mode, workspace, 'missing continuous authored turn', receipts))
                    repaint = live.assert_repaint(early, later) if hud else None
                    if hud:
                        require(min(live.world_difference(later, endpoint) for endpoint in endpoints.values()) > 3,
                                (mode, workspace, 'no motion outside the replayed shells'))
                        stack.set_layers(session, bottom=live.OLD_BOTTOM, top=live.OLD_TOP)
                    # A forward turn can show endpoint pixels before the
                    # compositor gives up ownership; do not retarget that turn.
                    time.sleep(max(0, started + DURATION_MS / 1000 + .2 - time.monotonic()))

                    def settled():
                        frame = session.snap(f'{mode}-to-{workspace}-settled')
                        return frame if not ImageChops.difference(frame, endpoints[workspace]).getbbox() else None

                    evidence.until(settled, session.hypr)
                    turns.append(dict(workspace=workspace, drawn_frames=draws[expected],
                                      exact_endpoint=True, receipts=receipts, repaint=repaint))
                observations[mode] = turns
    return dict(modes=observations, effect=selector, version=json.loads(session.hc('-j', 'version')),
                scope='Private forward and reverse lifecycle and exact endpoints; sampling not phase-matched.')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('output', type=Path)
    parser.add_argument('--plugin', type=Path, required=True)
    parser.add_argument('--render-node', type=Path,
                        help='override the active compositor GPU DRM render node')
    parser.add_argument('--effect', help='Manifest path or installed bundled selector')
    parser.add_argument('--hud', action='store_true', help='Verify stationary, repainting live shells')
    args = parser.parse_args()
    node = evidence.resolve_render_node(args.render_node)
    selector = args.effect or str(PACKAGE.with_name('effect-live-layers.json') if args.hud else PACKAGE)
    result = evidence.session_run(args.output.resolve(), args.plugin.resolve(strict=True), node, 'native',
                                  lambda session: verify(session, selector, args.hud))
    evidence.save(args.output / 'observations.json', result)
    print(f'Focused Planet evidence written to {args.output}', flush=True)


if __name__ == '__main__':
    main()

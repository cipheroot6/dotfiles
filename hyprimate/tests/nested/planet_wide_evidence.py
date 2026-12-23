#!/usr/bin/env python3
"""Exercise wide Planet scene-stack windows and inventory in a private compositor."""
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
PACKAGE = Path(__file__).resolve().parents[2] / 'examples/shaders/planet-hop/effect-wide.json'


def require(condition, detail):
    if not condition:
        raise RuntimeError(detail)


def verify(session, selector, layout, hud=False):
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
    # Keep both a local inactive workspace and a separately owned remote one.
    switch(4)
    session.move(session.open('planet-inactive-preview', image=True), 320, 280)
    require(session.hc('output', 'create', 'wayland', 'PLANET-SECONDARY') == 'ok',
            'could not create private secondary output')
    session.hc('eval', 'hl.monitor({output="PLANET-SECONDARY",mode="640x480@60",position="1280x0",scale=1})')
    evidence.until(lambda: any(m['name'] == 'PLANET-SECONDARY' and m['width'] > 0
                               for m in json.loads(session.hc('-j', 'monitors'))), session.hypr)
    session.hc('dispatch', 'hl.dsp.focus({monitor="PLANET-SECONDARY"})')
    switch(3)
    session.move(session.open('planet-remote-preview', image=True), 1320, 80)
    session.hc('dispatch', 'hl.dsp.focus({monitor=' + json.dumps(session.output) + '})')
    time.sleep(.8)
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
        for windows in ('surface', 'floating', 'fade'):
            for route in ('native', 'package'):
                mode = f'{overlay}-{windows}-{route}'
                expected = 'shader' if route == 'package' else 'planet_hop'
                options = (f'curve=\"linear\",duration={DURATION_MS},planet_layout=\"{layout}\",'
                           f'overlay_mode=\"{overlay}\",window_mode=\"{windows}\"')
                settings = ('workspace={enabled=true,style=\"planet_hop\",'
                            f'options={{planet_hop={{{options}}}}}')
                if route == 'package':
                    settings += ',effect=' + json.dumps(selector) + ',effect_duration=' + str(DURATION_MS)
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
    # Remove an inventory owner during an authored turn. Its retained preview
    # must not keep a dead output alive or prevent native handoff.
    configure(session, 'workspace={enabled=true,style="planet_hop",options={planet_hop={curve="linear",'
              'planet_layout=' + json.dumps(layout) + ',window_mode="floating",overlay_mode=' +
              json.dumps('hud' if hud else 'fade') + '}},effect=' + json.dumps(selector) +
              ',effect_duration=' + str(DURATION_MS) + '}')
    session.hc('hyprimate:profile', 'start')
    before = len(stack.presented(session))
    started = time.monotonic()
    switch(2)
    def new_turn_receipt():
        rows = stack.presented(session)[before:]
        starts = [i for i, row in enumerate(rows) if row['progress'] == 0 and row['direction'] == 1]
        if not starts:
            return None
        return next((r for r in rows[starts[-1]:] if r['direction'] == 1 and .15 < r['progress'] < .9), None)
    receipt = evidence.until(new_turn_receipt, session.hypr)
    require(session.hc('output', 'remove', 'PLANET-SECONDARY') == 'ok',
            'private secondary output could not be revoked')
    evidence.until(lambda: not any(m['name'] == 'PLANET-SECONDARY'
                                  for m in json.loads(session.hc('-j', 'monitors'))), session.hypr)
    time.sleep(max(0, started + DURATION_MS / 1000 + .3 - time.monotonic()))
    # Removing an output can cause the wallpaper layer to migrate; compare
    # the stable destination client region rather than a stale full desktop.
    client_roi = (780, 620, 1160, 880)
    def recovered():
        image = session.snap('revoked-owner-settled')
        return image if not ImageChops.difference(image.crop(client_roi),
                                                  endpoints[2].crop(client_roi)).getbbox() else None
    evidence.until(recovered, session.hypr)
    observations['output_revocation'] = {'receipt_before_removal': receipt,
                                         'client_roi': client_roi, 'client_region_exact': True}
    # A reversal must retrace the presented pair; a third request must create
    # a new leg rather than replacing its retained source/destination banks.
    switch(1)
    time.sleep(DURATION_MS / 1000 + .3)
    history_start = len(stack.presented(session))
    switch(2)
    time.sleep(.60)
    switch(1)
    time.sleep(DURATION_MS / 1000 + .3)
    switch(2)
    time.sleep(.22)
    switch(4)
    time.sleep(2 * DURATION_MS / 1000 + .5)
    lifecycle = stack.presented(session)[history_start:]
    require(any(a['generation'] == b['generation'] and b['progress'] < a['progress'] - .01
                for a, b in zip(lifecycle, lifecycle[1:])),
            ('no presented decreasing progress on reversal', lifecycle))
    legs = list(dict.fromkeys((r['source'], r['destination']) for r in lifecycle))
    require(len(legs) >= 2 and any(legs[i][1] == legs[i+1][0] and
                                  legs[i][0] != legs[i+1][1]
                                  for i in range(len(legs)-1)),
            ('no queued third-destination leg', legs))
    history = [r for r in lifecycle if r['source_previous'] or r['destination_previous']]
    require(history and
            (not history[0]['source_previous'] or history[0]['source_mix'] == 0) and
            (not history[0]['destination_previous'] or history[0]['destination_mix'] == 0) and
            any(0 < r['source_mix'] < 1 or 0 < r['destination_mix'] < 1 for r in history),
            ('endpoint refresh did not publish bounded blended history', history))
    observations['reversal_and_third'] = {'legs': legs, 'presentations': lifecycle}
    report = json.loads(session.hc('hyprimate:profile', 'stop'))
    require(stack.shader_frames(report) > 0, 'no authored frames during safety/lifecycle witness')
    observations['lifecycle_profile'] = report
    return dict(modes=observations, effect=selector, layout=layout, version=json.loads(session.hc('-j', 'version')),
                scope='Private forward and reverse lifecycle, inactive inventory and exact endpoints; sampling not phase-matched.')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('output', type=Path)
    parser.add_argument('--plugin', type=Path, required=True)
    parser.add_argument('--render-node', type=Path,
                        help='override the active compositor GPU DRM render node')
    parser.add_argument('--effect', help='Manifest path or installed bundled selector')
    parser.add_argument('--hud', action='store_true', help='Verify stationary, repainting live shells')
    parser.add_argument('--layout', choices=('monitor', 'all', 'solar_system'), required=True)
    args = parser.parse_args()
    node = evidence.resolve_render_node(args.render_node)
    selector = args.effect or str(PACKAGE.with_name('effect-wide-live-layers.json') if args.hud else PACKAGE)
    result = evidence.session_run(args.output.resolve(), args.plugin.resolve(strict=True), node, 'native',
                                  lambda session: verify(session, selector, args.layout, args.hud),
                                  runtime_root='/var/tmp')
    evidence.save(args.output / 'observations.json', result)
    print(f'Wide Planet evidence written to {args.output}', flush=True)


if __name__ == '__main__':
    main()

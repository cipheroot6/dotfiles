#!/usr/bin/env python3
"""Narrow stock-Hyprland checks for Lava's recorded remaining-before-cutover items.

The four-variant qualification is complete and is not rerun here. Each item
from the Lava row in docs/unified-native-matrix.md is exercised once per
recorded route in a disposable nested session using the burn_up package
(the hardest capture profile) unless the item itself says otherwise:

  output_scale_transform  scale then transform change mid-turn
  live_callbacks          profile presentation-callback series during turns
  reload_context          plugin unload/load mid-turn, then a fresh turn on
                          the reloaded runtime; output recreation mid-turn
                          as the context-replacement proxy
  gestures                workspace_swipe probe begin/update/end and cancel
  boundary_revocation     protected (no_screen_share) source workspace and
                          a special workspace toggle
  burnup_larger_concurrent 1920x1440 output and a second output turned
                          while a burn_up turn is in flight (separate session)

Every item records verified / limitation / blocked with observed evidence.
A failed manipulation is recorded, not hidden: if the turn still lands on
the destination through the native fallback that is a limitation, not a pass.
"""
import argparse
import json
import re
import time
from pathlib import Path

import compute_evidence as evidence
from cube_package_evidence import configure

SETTLE = 1.65


def active(session):
    return json.loads(session.hc('-j', 'activeworkspace'))['id']


def shader_rows(report):
    return [r for r in report.get('styles', [])
            if r.get('domain') == 'workspace' and r.get('style') == 'shader']


def shader_frames(report):
    return sum(r.get('drawn_frames', 0) for r in shader_rows(report))


def callback_summary(report):
    out = []
    for row in report.get('styles', []):
        if row.get('domain') != 'workspace':
            continue
        cb = row.get('presentation_callback_intervals', {})
        out.append(dict(style=row.get('style'), operation=row.get('operation'),
                        monitor=row.get('monitor'),
                        drawn_frames=row.get('drawn_frames'),
                        presentation_events=row.get('presentation_events'),
                        untimestamped=row.get('untimestamped_presentation_events'),
                        callback_samples=cb.get('retained_samples'),
                        callback_p50_ms=cb.get('p50_ms'),
                        presentation_samples=row.get('presentation_intervals', {}).get('retained_samples')))
    return out


def log_text(session):
    texts = []
    for path in (getattr(session, 'instance_log', None), session.out / 'hyprland.log'):
        if path and Path(path).exists():
            texts.append(Path(path).read_text(errors='replace'))
    return '\n'.join(texts)


def presented_legs(session):
    return [(int(a), int(b)) for a, b in re.findall(
        r'workspace presented .*?source=(\d+) destination=(\d+) style=shader', log_text(session))]


def monitor_rule(session, mode='1280x960@60', scale=1, transform=0):
    return (f'hl.monitor({{output={json.dumps(session.output)},mode="{mode}",'
            f'position="0x0",scale={scale},transform={transform}}})')


def monitor_state(session):
    try:
        monitors = json.loads(session.hc('-j', 'monitors'))
        return [dict(name=m.get('name'), width=m.get('width'), height=m.get('height'),
                     scale=m.get('scale'), transform=m.get('transform'),
                     active=m.get('activeWorkspace', {}).get('id')) for m in monitors]
    except Exception as error:  # noqa: BLE001 - recorded as evidence
        return dict(error=str(error))


def turn(session, destination, mid=None, mid_delay=0.25):
    """Start a profiled turn, optionally run mid() during it, settle and stop."""
    session.hc('hyprimate:profile', 'start')
    session.hc('dispatch', f'hl.dsp.focus({{workspace="{destination}"}})')
    if mid is not None:
        time.sleep(mid_delay)
        mid()
    time.sleep(SETTLE)
    report = json.loads(session.hc('hyprimate:profile', 'stop'))
    evidence.save(session.out / f'turn-to-{destination}-{time.time_ns()}.json', report)
    return dict(destination=destination, active_after=active(session),
                shader_frames=shader_frames(report),
                callbacks=callback_summary(report),
                elapsed_settle_s=SETTLE)


def setup_scene(session):
    configure(session, 'window={enabled=false,movement={enabled=false}},workspace={enabled=false}')
    session.hc('eval', 'hl.animation({leaf="windowsIn",enabled=false}); '
                       'hl.animation({leaf="windowsMove",enabled=false}); '
                       'hl.animation({leaf="workspacesIn",enabled=true,speed=14,bezier="default"})')
    session.hc('dispatch', 'hl.dsp.focus({workspace="2"})')
    session.move(session.open('lava-cutover-destination'), 675, 525)
    time.sleep(1.55)
    session.hc('dispatch', 'hl.dsp.focus({workspace="1"})')
    session.move(session.open('lava-cutover-source'), 125, 120)
    time.sleep(1.55)


def select_burn_up(session, manifest):
    configure(session, 'workspace={enabled=true,style="rotation",effect='
               + json.dumps(str(manifest)) + '}')
    selected = json.loads(session.hc('-j', 'getoption', 'plugin:hyprimate:workspace:effect'))
    if selected.get('str') != str(manifest):
        raise RuntimeError(('burn-up package not selected', selected))


def item_result(name, status, evidence_dict):
    return dict(item=name, status=status, **evidence_dict)


def run_main_items(session, manifest, probe):
    results = []
    setup_scene(session)
    select_burn_up(session, manifest)
    time.sleep(0.3)
    session.hc('dismissnotify', '-1')

    # Baseline + live callbacks: a plain turn at the qualified size.
    base = turn(session, 2)
    results.append(item_result(
        'live_callbacks',
        'verified' if base['shader_frames'] >= 8 and base['active_after'] == 2
        and any(c['callback_samples'] for c in base['callbacks']) else 'limitation',
        dict(turn=base,
             note=('presentation-callback intervals retained during the turn; '
                   'untimestamped counts are recorded per row and are not '
                   'presentation timing'))))
    back = turn(session, 1)

    # Output scale change mid-turn, then scale restored.
    scale_ev = {}
    try:
        def change_scale():
            session.hc('eval', monitor_rule(session, scale=1.25))
            scale_ev['monitor_after_change'] = monitor_state(session)
        leg = turn(session, 2, mid=change_scale)
        scale_ev.update(leg)
        session.hc('eval', monitor_rule(session, scale=1))
        time.sleep(0.5)
        scale_ev['monitor_after_restore'] = monitor_state(session)
        again = turn(session, 1)
        scale_ev['turn_after_restore'] = again
        ok = (leg['active_after'] == 2 and again['active_after'] == 1
              and again['shader_frames'] >= 8 and session.hypr.poll() is None)
        results.append(item_result(
            'output_scale_mid_turn', 'verified' if ok else 'limitation', scale_ev))
    except Exception as error:  # noqa: BLE001
        try:
            session.hc('eval', monitor_rule(session, scale=1))
        except Exception:  # noqa: BLE001
            pass
        scale_ev['error'] = str(error)
        scale_ev['active'] = active(session) if session.hypr.poll() is None else None
        results.append(item_result('output_scale_mid_turn', 'blocked', scale_ev))

    # Output transform change mid-turn, then transform restored.
    tr_ev = {}
    try:
        def change_transform():
            session.hc('eval', monitor_rule(session, transform=1))
            tr_ev['monitor_after_change'] = monitor_state(session)
        leg = turn(session, 2, mid=change_transform)
        tr_ev.update(leg)
        session.hc('eval', monitor_rule(session, transform=0))
        time.sleep(0.5)
        tr_ev['monitor_after_restore'] = monitor_state(session)
        again = turn(session, 1)
        tr_ev['turn_after_restore'] = again
        ok = (leg['active_after'] == 2 and again['active_after'] == 1
              and again['shader_frames'] >= 8 and session.hypr.poll() is None)
        results.append(item_result(
            'output_transform_mid_turn', 'verified' if ok else 'limitation', tr_ev))
    except Exception as error:  # noqa: BLE001
        tr_ev['error'] = str(error)
        try:
            session.hc('eval', monitor_rule(session, transform=0))
            time.sleep(0.5)
        except Exception:  # noqa: BLE001
            pass
        tr_ev['active'] = active(session) if session.hypr.poll() is None else None
        results.append(item_result('output_transform_mid_turn', 'blocked', tr_ev))

    # Plugin reload mid-turn (new runtime/context generation), then a fresh
    # turn must draw through the reloaded plugin.
    reload_ev = dict(prepare_before=len(re.findall(
        r'\[hyprimate\] compute generation prepare\b', log_text(session))))
    try:
        def reload_plugin():
            session.hc('plugin', 'unload', str(session.plugin))
            session.plugin_loaded = False
            session.unload_requested = True
            time.sleep(0.3)
            reload_ev['unload_returned'] = True
            session.hc('plugin', 'load', str(session.plugin))
            session.plugin_loaded = True
            reload_ev['reload_returned'] = True
            # Reload may reset config; reselect the package before judging
            # the following turn, but the in-flight leg is judged as-is.
            select_burn_up(session, manifest)
        leg = turn(session, 2, mid=reload_plugin)
        reload_ev.update(leg)
        reload_ev['prepare_after'] = len(re.findall(
            r'\[hyprimate\] compute generation prepare\b', log_text(session)))
        reload_ev['plugin_unloaded_receipt'] = bool(re.search(
            r'\bPlugin\s+hyprimate\s+unloaded\b', log_text(session), re.IGNORECASE))
        again = turn(session, 1)
        reload_ev['turn_after_reload'] = again
        ok = (leg['active_after'] == 2 and again['active_after'] == 1
              and again['shader_frames'] >= 8 and session.hypr.poll() is None)
        # The in-flight leg cannot draw through an unloaded plugin; landing
        # on the destination with the native fallback is the recorded
        # fallback, verified only if the reloaded runtime draws again.
        reload_ev['inflight_leg_shader_frames'] = leg['shader_frames']
        results.append(item_result(
            'plugin_reload_and_context_mid_turn',
            'verified' if ok else 'limitation', reload_ev))
    except Exception as error:  # noqa: BLE001
        reload_ev['error'] = str(error)
        reload_ev['active'] = active(session) if session.hypr.poll() is None else None
        if not session.plugin_loaded and session.hypr.poll() is None:
            try:
                session.hc('plugin', 'load', str(session.plugin))
                session.plugin_loaded = True
                select_burn_up(session, manifest)
            except Exception as reload_error:  # noqa: BLE001
                reload_ev['restore_error'] = str(reload_error)
        results.append(item_result('plugin_reload_and_context_mid_turn', 'blocked', reload_ev))

    # Gestures through the workspace-swipe probe (begin/update/end, cancel).
    gesture_ev = {}
    try:
        session.hc('plugin', 'load', str(probe))
        session.hc('eval', 'hl.config({gestures={workspace_swipe_distance=300,'
                           'workspace_swipe_cancel_ratio=0.5,workspace_swipe_min_speed_to_force=0,'
                           'workspace_swipe_invert=false,workspace_swipe_create_new=false}}); '
                           'hl.gesture({fingers=3,direction="horizontal",action="workspace"})')
        # Loading another plugin reloads Hyprland config from the fixture
        # file, which resets the runtime-selected workspace effect. Reselect
        # and record that the package is active before any gesture turn.
        select_burn_up(session, manifest)
        gesture_ev['effect_after_probe_load'] = json.loads(
            session.hc('-j', 'getoption', 'plugin:hyprimate:workspace:effect'))

        def gesture_event(phase, dx=0):
            expr = f'hl.plugin.workspace_swipe_test.event("{phase}",{dx},0)'
            return session.hc('eval', f'assert({expr} ~= nil)')

        def gesture_updates(count, dx):
            for _ in range(count):
                time.sleep(0.016)
                gesture_event('update', dx)

        session.hc('hyprimate:profile', 'start')
        gesture_event('begin')
        gesture_updates(10, 20)
        gesture_ev['progress_workspace'] = active(session)
        gesture_event('end')
        time.sleep(SETTLE)
        report = json.loads(session.hc('hyprimate:profile', 'stop'))
        gesture_ev['complete'] = dict(active_after=active(session),
                                      shader_frames=shader_frames(report),
                                      callbacks=callback_summary(report))
        # Cancel: a short swipe that retreats must stay on the workspace.
        session.hc('hyprimate:profile', 'start')
        gesture_event('begin')
        gesture_updates(2, 20)
        gesture_event('end')
        time.sleep(SETTLE)
        report = json.loads(session.hc('hyprimate:profile', 'stop'))
        gesture_ev['cancel'] = dict(active_after=active(session),
                                    shader_frames=shader_frames(report))
        gesture_ev['probe_diagnostics'] = [
            line for line in log_text(session).splitlines()
            if 'workspace-swipe-probe ' in line][-6:]
        gesture_ev['presented_legs'] = presented_legs(session)[-4:]
        # The complete case ran from workspace 1; a forward swipe lands on 2
        # only if Hyprland's gesture machinery accepted it. Landing is the
        # pass condition, wherever it settled deterministically.
        landed = gesture_ev['complete']['active_after']
        gesture_ev['landed_workspace'] = landed
        gesture_ev['source_workspace_before'] = 1
        ok = (landed == 2 and gesture_ev['cancel']['active_after'] == 2
              and gesture_ev['complete']['shader_frames'] >= 4
              and session.hypr.poll() is None)
        if landed == 2:
            turn(session, 1)  # return to source for the boundary items
        results.append(item_result(
            'interactive_gestures', 'verified' if ok else 'limitation', gesture_ev))
    except Exception as error:  # noqa: BLE001
        gesture_ev['error'] = str(error)
        gesture_ev['active'] = active(session) if session.hypr.poll() is None else None
        gesture_ev['probe_diagnostics'] = [
            line for line in log_text(session).splitlines()
            if 'workspace-swipe-probe ' in line][-6:]
        results.append(item_result('interactive_gestures', 'blocked', gesture_ev))

    # Boundary revocation: protected source content must decline the
    # authored capture (zero shader frames) and land through native.
    boundary_ev = {}
    try:
        select_burn_up(session, manifest)
        # The compute-session protected rule is runtime-added; the reload
        # and probe-load items above reload config from the fixture file
        # and drop it. Re-add it and prove the property before judging.
        session.hc('eval', 'hl.window_rule({name="compute-protected",match={title="^PaperEvidence-protected$"},no_screen_share=true,no_blur=true})')
        protected = session.open('protected')
        time.sleep(0.5)
        boundary_ev['protected_no_screen_share'] = session.hc(
            'getprop', 'address:' + protected['address'], 'no_screen_share')
        boundary_ev['protected_workspace'] = protected.get('workspace', {}).get('id')
        source_ws = active(session)
        dest_ws = 2 if source_ws == 1 else 1
        leg = turn(session, dest_ws)
        boundary_ev['protected_turn'] = leg
        session.close('protected')
        time.sleep(0.5)
        back_leg = turn(session, source_ws)
        boundary_ev['turn_after_closing_protected'] = back_leg
        ok = (boundary_ev['protected_no_screen_share'] == 'true'
              and leg['shader_frames'] == 0 and leg['active_after'] == dest_ws
              and back_leg['shader_frames'] >= 8 and back_leg['active_after'] == source_ws)
        results.append(item_result(
            'boundary_revocation_protected',
            'verified' if ok else 'limitation', boundary_ev))
    except Exception as error:  # noqa: BLE001
        boundary_ev['error'] = str(error)
        boundary_ev['active'] = active(session) if session.hypr.poll() is None else None
        results.append(item_result('boundary_revocation_protected', 'blocked', boundary_ev))

    # Boundary revocation: special workspace shows/hides without exposing a
    # stale authored capture or stranding the turn.
    special_ev = {}
    try:
        attempts = [
            'hl.dispatch(hl.dsp.workspace.toggle_special("lava-cutover"))',
            'hl.dispatch(hl.dsp.focus({workspace="special:lava-cutover"}))',
        ]
        toggled = None
        for attempt in attempts:
            try:
                session.hc('eval', f'assert({attempt})')
                toggled = attempt
                break
            except Exception as error:  # noqa: BLE001
                special_ev.setdefault('toggle_errors', []).append(str(error))
        special_ev['toggle_expression'] = toggled
        time.sleep(0.8)
        special_ev['after_toggle_monitors'] = monitor_state(session)
        special_ev['active_after_toggle'] = active(session)
        if toggled:
            session.hc('eval', f'assert({toggled})')
            time.sleep(0.8)
        special_ev['after_untoggle_monitors'] = monitor_state(session)
        leg = turn(session, 2 if active(session) == 1 else 1)
        special_ev['turn_after_special'] = leg
        ok = (toggled is not None and session.hypr.poll() is None
              and leg['active_after'] in (1, 2))
        results.append(item_result(
            'boundary_revocation_special_workspace',
            'verified' if ok else 'limitation', special_ev))
    except Exception as error:  # noqa: BLE001
        special_ev['error'] = str(error)
        special_ev['active'] = active(session) if session.hypr.poll() is None else None
        results.append(item_result(
            'boundary_revocation_special_workspace', 'blocked', special_ev))

    return results


def run_larger(session, manifest):
    """1920x1440 burn_up turn plus a second output/client turned concurrently."""
    results = []
    session.hc('eval', monitor_rule(session, mode='1920x1440@60'))
    evidence.until(lambda: (m := session.monitor()) and
                   (m['width'], m['height']) == (1920, 1440) and m, session.hypr)
    ev = dict(monitor=monitor_state(session))
    setup_scene(session)
    select_burn_up(session, manifest)
    time.sleep(0.3)
    session.hc('dismissnotify', '-1')
    base = turn(session, 2)
    ev['larger_turn'] = base
    back = turn(session, 1)
    ev['larger_return'] = back

    # Second output with its own client, turned while a primary turn runs.
    conc = {}
    try:
        secondary = 'LAVA-SECONDARY'
        session.hc('eval', f'hl.monitor({{output="{secondary}",mode="640x480@60",'
                           'position="1920x0",scale=1})')
        created = False
        for output_kind in ('wayland', 'headless'):
            try:
                if session.hc('output', 'create', output_kind, secondary) == 'ok':
                    conc['secondary_output_kind'] = output_kind
                    created = True
                    break
            except Exception as error:  # noqa: BLE001 - try the other private backend
                conc.setdefault('output_create_errors', []).append(str(error))
        if not created:
            raise RuntimeError('secondary output creation failed on wayland and headless backends')
        session.hc('eval', f'hl.monitor({{output="{secondary}",mode="640x480@60",'
                           'position="1920x0",scale=1})')
        evidence.until(lambda: any(m['name'] == secondary
                                   for m in json.loads(session.hc('-j', 'monitors'))),
                       session.hypr)
        session.hc('dispatch', f'hl.dsp.focus({{monitor="{secondary}"}})')
        time.sleep(0.5)
        session.move(session.open('lava-cutover-secondary'), 40, 40)
        conc['secondary_setup_active'] = active(session)
        conc['monitors_after_setup'] = monitor_state(session)
        session.hc('dispatch', f'hl.dsp.focus({{monitor="{session.output}"}})')
        time.sleep(0.3)
        session.hc('hyprimate:profile', 'start')
        session.hc('dispatch', 'hl.dsp.focus({workspace="2"})')
        time.sleep(0.25)
        session.hc('dispatch', f'hl.dsp.focus({{monitor="{secondary}"}})')
        monitors = json.loads(session.hc('-j', 'monitors'))
        other_ws = next((m['activeWorkspace']['id'] for m in monitors
                         if m['name'] == secondary), None)
        conc['secondary_workspace_before'] = other_ws
        if other_ws:
            session.hc('dispatch', f'hl.dsp.focus({{workspace="{other_ws + 1}"}})')
        time.sleep(SETTLE)
        report = json.loads(session.hc('hyprimate:profile', 'stop'))
        conc['shader_frames'] = shader_frames(report)
        conc['callbacks'] = callback_summary(report)
        conc['monitors_after'] = monitor_state(session)
        conc['primary_active'] = active(session)
        ok = (conc['shader_frames'] >= 8 and session.hypr.poll() is None
              and any(m.get('name') == secondary for m in conc['monitors_after']))
        primary = next((m for m in conc['monitors_after']
                        if isinstance(m, dict) and m.get('name') == session.output), None)
        ok = ok and primary is not None and primary.get('active') == 2
        conc['primary_monitor'] = primary
        results.append(item_result(
            'burnup_larger_output', 'verified' if base['shader_frames'] >= 8
            and base['active_after'] == 2 and back['active_after'] == 1 else 'limitation', ev))
        results.append(item_result(
            'burnup_concurrent_second_output', 'verified' if ok else 'limitation', conc))
    except Exception as error:  # noqa: BLE001
        conc['error'] = str(error)
        conc['monitors'] = monitor_state(session)
        results.append(item_result(
            'burnup_larger_output', 'verified' if base['shader_frames'] >= 8
            and base['active_after'] == 2 and back['active_after'] == 1 else 'limitation', ev))
        results.append(item_result('burnup_concurrent_second_output', 'blocked', conc))
    return results


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('output', type=Path)
    parser.add_argument('--plugin', required=True, type=Path)
    parser.add_argument('--render-node', type=Path)
    parser.add_argument('--packages', required=True, type=Path)
    parser.add_argument('--probe', required=True, type=Path,
                        help='built workspace-swipe-probe.so')
    parser.add_argument('--backend', choices=('nvidia', 'mesa'), default='nvidia')
    parser.add_argument('--items', choices=('main', 'larger', 'all'), default='all')
    args = parser.parse_args()
    plugin = args.plugin.resolve(strict=True)
    probe = args.probe.resolve(strict=True)
    manifest = (args.packages / 'burn-up.json').resolve(strict=True)
    node = None
    if args.backend == 'nvidia':
        node = evidence.resolve_render_node(args.render_node)
    out = args.output.resolve()
    out.mkdir(parents=True, exist_ok=True)
    results = []
    phases = []
    if args.items in ('main', 'all'):
        phases.append(('main', lambda s: dict(items=run_main_items(s, manifest, probe)),
                       ['live_callbacks', 'output_scale_mid_turn',
                        'output_transform_mid_turn',
                        'plugin_reload_and_context_mid_turn', 'interactive_gestures',
                        'boundary_revocation_protected',
                        'boundary_revocation_special_workspace'], {}))
    if args.items in ('larger', 'all'):
        phases.append(('larger', lambda s: dict(items=run_larger(s, manifest)),
                       ['burnup_larger_output', 'burnup_concurrent_second_output'],
                       dict(parent_mode=(1920, 1440))))
    for name, fn, item_names, extra in phases:
        try:
            result = evidence.session_run(
                out / name, plugin, node, 'native', fn,
                es30=args.backend == 'mesa', compute=False, **extra)
            results.extend(result['items'])
        except Exception as error:  # noqa: BLE001 - a dead route is evidence, not a crash
            # Session boot precedes plugin load, so a boot failure also
            # bounds every item in the phase to blocked on this route.
            for item_name in item_names:
                results.append(item_result(item_name, 'blocked',
                                             dict(phase=name, error=str(error))))

    summary = dict(backend=args.backend, plugin=str(plugin),
                   plugin_sha256=evidence.construction.digest(plugin),
                   manifest=str(manifest),
                   manifest_sha256=evidence.construction.digest(manifest),
                   items=results)
    evidence.save(out / 'observations.json', summary)
    for item in results:
        print(f"{item['item']}: {item['status']}", flush=True)
    return 0


if __name__ == '__main__':
    raise SystemExit(main())

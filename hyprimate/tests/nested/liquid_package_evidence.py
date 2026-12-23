#!/usr/bin/env python3
"""Witness native and ordinary Liquid package events in a private compositor.

This records visible draws, endpoint images, geometry, and renderer receipts;
frame counts are not timing or phase-locked parity claims. Stock Hyprland
cannot certify exterior pixels for ordinary off-centre recentered closes.

Close expectations by mode:

- Default (explicit manifest, recentered, Liquid base style): the explicit path
  keeps Close without substitution. Neither shader nor built-in Liquid Close
  frames draw, and the finalized log carries exactly one
  "recentered Liquid Close is unsupported" warning.
- ``--expect-fixed-close``: a fixed-placement manifest; the package Close draws.
- ``--backend-default``: the package arm sets no backend, effect or Liquid
  duration and relies on the built-in defaults (bundled manifest staged in a
  private install). A fixed manifest draws package Open/translated Move/Close;
  a recentered manifest draws package Open/Move with built-in Liquid Close
  under the same single-warning denial. The native arm explicitly selects
  ``backend="native"`` for open, close and movement. An independent resize
  must not gain shader ownership.
"""
import argparse
import hashlib
import json
from pathlib import Path
import sys
import time

from PIL import Image, ImageChops

import compute_evidence as evidence
from cube_package_evidence import configure, difference

DURATION = 880
IDENT = 'liquid-authored-proof'
DENIAL_WARNING = 'recentered Liquid Close is unsupported'


def configure_mode(session, manifest, mode):
    if mode == 'default':
        # Package-by-default arm: leave backend, effects and Liquid durations
        # unset so the built-in defaults (staged bundled package) decide.
        # This arm must run before any arm that sets backend="native"
        # explicitly, because omitted keys keep their previous values.
        configure(session, 'workspace={enabled=false},window={enabled=true,style="liquid",'
                           'movement={enabled=true},open={enabled=true},close={enabled=true}}')
        return
    selection = 'effect=""'
    liquid = 'duration=' + str(DURATION)
    movement_backend = ''
    if mode == 'native':
        # After the package-by-default flip the native control must opt out
        # explicitly for every Liquid backend it exercises.
        liquid += ',backend="native"'
        movement_backend = ',options={liquid={backend="native"}}'
    elif mode == 'package':
        parameters = json.dumps(json.dumps({'natural_timing': False}))
        selection = ('effect=' + json.dumps(str(manifest)) +
                     ',effect_duration=' + str(DURATION) +
                     ',effect_parameters=' + parameters)
    settings = (
        'workspace={enabled=false},window={enabled=true,style="liquid",movement={enabled=true' +
        movement_backend + '},'
        'open={enabled=true,options={liquid={' + liquid +
        ',default_animation_edge="bottom"}},' + selection + '},'
        'close={enabled=true,options={liquid={' + liquid +
        ',side="auto",splash=true}},' + selection + '},'
        'move={' + selection + '},resize={' + selection + '}}'
    )
    configure(session, settings)


def _frames(report, style):
    return sum(row.get('drawn_frames', 0) for row in report.get('styles', [])
               if row.get('domain') == 'window' and row.get('style') == style)


def verify(session, manifest, blur, centered_close=False, backend_default=False):
    lifecycle = json.loads(manifest.read_text())['window_lifecycle']
    placement = lifecycle.get('close_placement')
    expect_package_mapped = not blur or lifecycle.get('mapped_blur', False)
    expect_package_close = placement == 'fixed'
    package_key = 'default' if backend_default else 'package'
    if blur:
        session.hc('eval', 'hl.config({decoration={active_opacity=0.82,inactive_opacity=0.82,'
                   'rounding=22,blur={enabled=true,size=3,passes=2}}})')
        for option, expected in (('decoration:blur:enabled', True),
                                 ('decoration:active_opacity', .82),
                                 ('decoration:inactive_opacity', .82)):
            value = json.loads(session.hc('-j', 'getoption', option))
            actual = value.get('bool', value.get('int')) if isinstance(expected, bool) else value.get('float')
            if actual is None or abs(actual - expected) > .0001:
                raise RuntimeError(('blur setting did not stick', option, value))
    time.sleep(1.45)
    session.hc('dismissnotify', '-1')
    background = session.snap('comparison-background')
    observations = {}
    screenshots = {}

    def run_mode(mode):
        configure_mode(session, manifest, mode)
        time.sleep(.35)
        log_start = session.instance_log.stat().st_size
        observations[mode] = {}
        screenshots[mode] = []

        def stage(phase, action, offsets, settle):
            start = time.monotonic()
            session.hc('hyprimate:profile', 'start')
            action()
            samples = []
            for index, offset in enumerate(offsets):
                time.sleep(max(0, start + offset - time.monotonic()))
                image = session.snap(f'{mode}-{phase}-{index:02d}')
                client = session.lookup(IDENT)
                samples.append({
                    'at_s': time.monotonic() - start,
                    'geometry': ({'at': client['at'], 'size': client['size']} if client else None),
                    'background_difference': difference(image, background),
                })
                if index == 1:
                    screenshots[mode].append(image)
            time.sleep(max(0, start + settle - time.monotonic()))
            endpoint = session.snap(f'{mode}-{phase}-end')
            report = json.loads(session.hc('hyprimate:profile', 'stop'))
            evidence.save(session.out / f'{mode}-{phase}-profile.json', report)
            result = {
                'counts': {'liquid': _frames(report, 'liquid'),
                           'shader': _frames(report, 'shader')},
                'samples': samples,
                'settled_background_difference': difference(endpoint, background),
                'profile': f'{mode}-{phase}-profile.json',
            }
            observations[mode][phase] = result
            return endpoint

        opened = stage('open', lambda: session.open(IDENT),
                       (.15, .33, .57, .86), 1.55)
        client = session.lookup(IDENT)
        if not client or difference(opened, background) <= 5:
            raise RuntimeError((mode, 'opening did not reach visible terminal window', observations))
        moved = stage('move', lambda: session.move(session.lookup(IDENT), 480, 330),
                      (.12, .27, .50, .75), 1.5)
        client = session.lookup(IDENT)
        if (difference(opened, moved) <= 6 or not client
                or client['at'] != [480, 330]):
            raise RuntimeError((mode, 'move did not reach requested geometry', observations))
        if backend_default and mode == package_key:
            # Hyprland keeps the floating window centered when resizing it.
            # This moves the top-left without a separate Move request.
            size = [client['size'][0] + 80, client['size'][1] + 60]
            at = [client['at'][0] - 40, client['at'][1] - 30]
            selector = json.dumps('address:' + client['address'])
            def resize():
                session.hc('eval', 'assert(hl.dispatch(hl.dsp.window.resize({x=' +
                           str(size[0]) + ',y=' + str(size[1]) +
                           ',relative=false,window=' + selector + '})).ok)')
            stage('resize', resize, (.15, .30, .50), 1.2)
            client = session.lookup(IDENT)
            if not client or client['at'] != at or client['size'] != size:
                raise RuntimeError((mode, 'independent resize did not reach requested geometry',
                                    observations[mode]['resize']))
            if observations[mode]['resize']['counts']['shader'] != 0:
                raise RuntimeError((mode, 'independent resize gained shader ownership',
                                    observations[mode]['resize']))
        if centered_close:
            from window_package_bench import centered_candidate, place_at_centered_candidate
            centered, _monitor = centered_candidate(session)
            place_at_centered_candidate(session, IDENT, centered)
            time.sleep(1.5)
        closed = stage('close', lambda: session.close(IDENT),
                       (.15, .31, .53, .77), 1.8)
        time.sleep(.2)
        stable = session.snap(f'{mode}-close-erased')
        endpoint_bbox = ImageChops.difference(
            closed.convert('RGB'), background.convert('RGB')).getbbox()
        stable_bbox = ImageChops.difference(
            stable.convert('RGB'), background.convert('RGB')).getbbox()
        observations[mode]['close']['erase'] = {
            'endpoint_difference_bbox': endpoint_bbox,
            'stable_difference_bbox': stable_bbox,
        }
        if session.lookup(IDENT) or endpoint_bbox is not None or stable_bbox is not None:
            raise RuntimeError((mode, 'close did not exactly erase to the background',
                                observations[mode]['close']['erase']))
        with session.instance_log.open() as stream:
            stream.seek(log_start)
            lines = [line.rstrip() for line in stream]
            observations[mode]['fallback_lines'] = [
                line for line in lines if 'using native fallback' in line]
            observations[mode]['close_blur_routes'] = [
                line for line in lines if 'shader close blur queued:' in line]

    # Package arm first: in backend-default mode it must observe pristine
    # built-in defaults before the native arm sets backend="native".
    modes = (package_key, 'native')
    run_mode(package_key)

    # Protected windows must never become package sources in any phase. Run
    # while the package/default configuration is still in effect.
    configure_mode(session, manifest, package_key)
    session.hc('hyprimate:profile', 'start')
    session.open('protected')
    time.sleep(1.2)
    protected = session.lookup('protected')
    if not protected:
        raise RuntimeError('protected fixture did not open')
    protected_rule = session.hc('getprop', 'address:' + protected['address'], 'no_screen_share')
    if protected_rule != 'true':
        raise RuntimeError(('protected fixture did not acquire no_screen_share', protected_rule))
    session.move(protected, 320, 240)
    time.sleep(1.2)
    session.close('protected')
    time.sleep(1.2)
    protected_profile = json.loads(session.hc('hyprimate:profile', 'stop'))
    evidence.save(session.out / 'protected-profile.json', protected_profile)
    if _frames(protected_profile, 'shader'):
        raise RuntimeError(('protected source unexpectedly reached the package', protected_profile))
    observations['protected'] = {'shader_frames': _frames(protected_profile, 'shader'),
                                 'profile': 'protected-profile.json'}

    run_mode('native')

    sheet = Image.new('RGB', (960, 480))
    for row, mode in enumerate(modes):
        for column, image in enumerate(screenshots[mode][:3]):
            sheet.paste(image.resize((320, 240), Image.Resampling.LANCZOS),
                        (320 * column, 240 * row))
    sheet.save(session.out / 'visual-pairs.png')
    evidence.save(session.out / 'staged-results.json', observations)

    for phase in ('open', 'move'):
        native_count = observations['native'][phase]['counts']['liquid']
        package_count = observations[package_key][phase]['counts']['shader']
        # Native Liquid can also decline mapped blur; Close remains the positive control.
        if ((not blur and native_count < 8) or observations['native'][phase]['counts']['shader'] or
                (package_count < 8 or observations[package_key][phase]['counts']['liquid']
                 if expect_package_mapped else package_count != 0)):
            raise RuntimeError(('native control or declared package blur route did not match policy',
                                phase, observations))
    if (observations['native']['close']['counts']['liquid'] < 8 or
            observations['native']['close']['counts']['shader']):
        raise RuntimeError(('native close positive control did not draw', observations['native']['close']))

    package_close = observations[package_key]['close']['counts']['shader']
    native_close = observations[package_key]['close']['counts']['liquid']
    if expect_package_close:
        if package_close < 8 or native_close:
            raise RuntimeError(('authorized package close did not draw', observations[package_key]['close']))
    elif package_close or (native_close < 8 if backend_default else native_close != 0):
        raise RuntimeError(('recenter denial did not match the selection policy',
                            observations[package_key]['close']))
    return observations


def verify_close_receipts(observations, log_path, manifest, blur, backend_default=False):
    # Runs on the finalized log after the private compositor has stopped.
    # The native control never selects a shader and the protected probe must
    # draw zero shader frames, so a denied recentered Close warns exactly once.
    lines = log_path.read_text().splitlines()
    package_key = 'default' if backend_default else 'package'
    package = observations[package_key]
    package['fallback_lines'] = [
        line for line in lines if 'shader close backend faulted; falling back' in line]
    package['close_blur_routes'] = [
        line for line in lines if 'shader close blur queued:' in line]
    lifecycle = json.loads(manifest.read_text())['window_lifecycle']
    admitted = lifecycle.get('close_placement') == 'fixed'
    if not admitted:
        warnings = [line for line in lines if DENIAL_WARNING in line]
        package['close_denial_warnings'] = warnings
        if len(warnings) != 1:
            raise RuntimeError(('expected exactly one recentered Liquid Close denial '
                                'in the finalized log', warnings))
    if blur:
        routes = package['close_blur_routes']
        if not admitted and routes:
            raise RuntimeError(('denied Close queued a blur submission', routes))
        policy = lifecycle.get('close_blur', 'posed')
        if admitted and not any(
                f'shader close blur queued: {policy}' in line for line in routes):
            raise RuntimeError(('declared Close blur route was not submitted', policy, routes))


def _manifest_route(manifest_path, expect_fixed=False):
    manifest = json.loads(manifest_path.read_text())
    lifecycle = manifest.get('window_lifecycle')
    placement = lifecycle.get('close_placement') if isinstance(lifecycle, dict) else None
    if placement not in ('fixed', 'recenter'):
        raise ValueError(f'package close_placement is {placement!r}; expected fixed or recenter')
    if expect_fixed and placement != 'fixed':
        raise ValueError(f'package close_placement is {placement!r}; fixed is required')
    if (lifecycle.get('version') != 1 or lifecycle.get('drive_body') is not True or
            lifecycle.get('motion_trigger') != 'translation'):
        raise ValueError('package must use the v1 driven-body translation Liquid lifecycle')
    if not {'open', 'move', 'close'}.issubset(set(manifest.get('events', []))):
        raise ValueError('package manifest must declare open, move, and close events')
    return manifest_path


def _sha256(path):
    with path.open('rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('output', type=Path)
    parser.add_argument('--plugin', required=True, type=Path)
    parser.add_argument('--render-node', type=Path,
                        help='override the active compositor GPU DRM render node')
    parser.add_argument('--package', required=True, type=Path,
                        help='Liquid package manifest (effect.json)')
    parser.add_argument('--expect-fixed-close', action='store_true',
                        help='expect a separately staged fixed-close diagnostic package')
    parser.add_argument('--backend-default', action='store_true',
                        help='package arm sets no backend, effect or Liquid duration and relies '
                             'on the built-in defaults (bundled manifest in a staged private '
                             'install); native arm explicitly selects backend="native"')
    parser.add_argument('--centered-close', action='store_true',
                        help='match native/package Close geometry and use a fixed acquisition seed')
    parser.add_argument('--blur', action='store_true',
                        help='enable native blur and translucent fixture opacity')
    parser.add_argument('--runtime-root', type=Path,
                        help='absolute existing directory for private compositor sockets '
                             '(default: this run output directory)')
    args = parser.parse_args()
    plugin = args.plugin.resolve(strict=True)
    manifest = args.package.resolve(strict=True)
    node = evidence.resolve_render_node(args.render_node)
    if not manifest.is_file() or not node.is_char_device():
        parser.error('expected a package manifest and DRM render character device')
    try:
        manifest = _manifest_route(manifest, args.expect_fixed_close)
    except (OSError, ValueError) as error:
        parser.error(str(error))
    placement = json.loads(manifest.read_text())['window_lifecycle'].get('close_placement')
    output = args.output.resolve()
    result = evidence.session_run(
        output, plugin, node, 'native',
        lambda session: verify(session, manifest, args.blur, args.centered_close,
                               args.backend_default), compute=False,
        runtime_root=args.runtime_root if args.runtime_root is not None else output,
        child_env={**({'HYPRIMATE_MAPPED_BLUR_TRACE': '1'} if args.blur else {}),
                   **({'HYPRIMATE_BENCHMARK_FIXED_SEED': '1'} if args.centered_close else {})})
    verify_close_receipts(result, output / 'private-hyprland.log', manifest,
                          args.blur, args.backend_default)
    result['invocation'] = sys.argv
    result['plugin_sha256'] = _sha256(plugin)
    result['package_artifacts'] = {
        file.name: _sha256(file) for file in sorted(manifest.parent.iterdir()) if file.is_file()}
    result['manifest_path'] = str(manifest)
    result['requested_close_placement'] = placement
    result['backend_default'] = args.backend_default
    result['blur_enabled'] = args.blur
    result['png_sha256'] = {
        file.name: _sha256(file) for file in sorted(output.glob('*.png'))}
    evidence.save(output / 'observations.json', result)
    print(f'Liquid package evidence written to {output}')


if __name__ == '__main__':
    main()

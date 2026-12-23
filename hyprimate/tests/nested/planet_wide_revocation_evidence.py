#!/usr/bin/env python3
"""Prove late workspace capture revocation in the existing private nested session.

The test loads a test-only render-stage probe into the private compositor started
by compute_evidence.Session. It requires the matching Hyprland ABI, the nested
session dependencies, the selected render node, and Pillow. No host compositor or
configuration is used.
"""
import argparse
import json
from pathlib import Path
import re
import sys

from PIL import ImageStat

import compute_evidence as evidence
import workspace_stack_evidence as stack

ROOT = Path(__file__).resolve().parents[2]
LAYERS = ROOT / 'tests/nested/workspace_stack_evidence.py'
PACKAGE = ROOT / 'examples/shaders/planet-hop/effect-wide.json'
PROBE_PREFIX = 'workspace-revocation-probe '
SAMPLE = (900, 500)
TOP_SAMPLE = (1100, 900)


def require(condition, message):
    if not condition:
        raise RuntimeError(message)


def sample_mean(image):
    x, y = SAMPLE
    return tuple(round(value) for value in ImageStat.Stat(
        image.crop((x - 5, y - 5, x + 6, y + 6))).mean[:3])


def profile(session, action):
    return json.loads(session.hc('hyprimate:profile', action))


def switch(session, workspace):
    session.hc('dispatch', f'hl.dsp.focus({{workspace={workspace}}})')
    evidence.until(lambda: json.loads(session.hc('-j', 'activeworkspace'))['id'] == workspace,
                   session.hypr)


def wait_for_layers(session):
    log = session.out / 'stack-layers.log'
    session.layers = session.start(log, [sys.executable, str(LAYERS), '--layers'], stdin=evidence.sp.PIPE)
    evidence.until(lambda: '"ready": true' in log.read_text(errors='replace') if log.exists() else False,
                   session.layers)


def finalized_trace(log):
    lines = log.read_text(errors='replace').splitlines()

    def indices(name):
        return [index for index, line in enumerate(lines) if PROBE_PREFIX + name + ' ' in line]

    armed, revoked, passes, restored = map(indices, ('armed', 'revoked', 'pass', 'restored'))
    require(len(armed) == len(revoked) == len(passes) == len(restored) == 1,
            ('expected exactly one late revocation probe turn', armed, revoked, passes, restored))
    arm_index, revoked_index, pass_index, restored_index = (
        armed[0], revoked[0], passes[0], restored[0])
    revoked_line, pass_line, restored_line = [lines[i] for i in (revoked_index, pass_index, restored_index)]
    frames = [re.search(r'frame=(\d+)', line) for line in (revoked_line, pass_line, restored_line)]
    require(all(frames) and len({match[1] for match in frames}) == 1,
            ('revocation, readback and POST restoration were not from the same frame',
             revoked_line, pass_line, restored_line))
    require(re.search(r'prior=false protected=true stage=last-moment$', revoked_line) is not None,
            ('probe did not demonstrate a late protection change', revoked_line))
    require(arm_index < revoked_index < pass_index < restored_index and
            'prior=true protected=false stage=post recovery_scheduled=true' in restored_line,
            ('protection was not restored after the same-frame work-buffer readback',
             revoked_line, pass_line, restored_line))
    presentations = [line for line in lines[revoked_index + 1:restored_index]
                     if stack.PRESENTED.search(line)]
    require(not presentations,
            ('SceneStack presented after capture authorization was revoked', presentations))
    readback = re.search(r'damage_full=true work=1280x960 samples=([^ ]+)', pass_line)
    require(readback is not None and 'protected=true' in pass_line,
            ('post-workspace readback did not verify protection, target or full damage', pass_line))
    pixels = [tuple(map(int, pixel.split(','))) for pixel in readback.group(1).split(';')]
    require(len(pixels) == 6 and all(max(pixel) <= 3 for pixel in pixels),
            ('revoked frame did not produce black at the five bottom and one top work pixels', pixels))
    return {'revocation_frame': int(frames[0][1]), 'same_frame_scene_stack_presentations': len(presentations),
            'work_damage_full': True, 'revoked_work_pixels_rgb': pixels,
            'revoked_top_sample_point': TOP_SAMPLE, 'revoked_top_sample_rgb': pixels[-1]}


def verify(session, probe, manifest, layout, windows):
    probe_loaded = False
    try:
        session.hc('plugin', 'load', str(probe))
        probe_loaded = True
        plugins = json.loads(session.hc('-j', 'plugin', 'list'))
        require(any(plugin.get('name') == 'workspace-revocation-probe' for plugin in plugins),
                'late-revocation probe did not load')

        stack.configure_stack(session, manifest, False)
        session.hc('eval', 'hl.animation({leaf="windowsIn",enabled=false}); '
                   'hl.animation({leaf="windowsMove",enabled=false}); '
                   'hl.animation({leaf="workspacesIn",enabled=false})')
        wait_for_layers(session)
        stack.set_layers(session, wallpaper=(.08, .20, .72),
                         bottom=(.95, .16, .10, .55), top=(.10, .90, .26, .45))

        monitor = session.monitor()
        require((monitor['width'], monitor['height']) == (1280, 960),
                ('private work-buffer sample coordinates require 1280x960', monitor))
        switch(session, 2)
        target = session.open('workspace-revocation')
        session.move(target, 420, 320)
        target = session.lookup('workspace-revocation')
        require(target is not None and target['workspace']['id'] == 2,
                ('revocation marker is not mapped on the destination workspace', target))
        property_address = 'address:' + target['address']
        initial_protection = session.hc('getprop', property_address, 'no_screen_share')
        require(initial_protection == 'false',
                ('marker must be unprotected before the transition', initial_protection))

        baseline = session.snap('late-revocation-native-destination')
        baseline_rgb = sample_mean(baseline)
        require(max(baseline_rgb) >= 60 and sum(baseline_rgb) >= 120,
                ('colored wallpaper witness is not visibly nonblack', baseline_rgb))
        switch(session, 1)
        source = session.open('workspace-revocation-source')
        session.move(source, 80, 140)
        switch(session, 3)
        session.move(session.open('workspace-revocation-preview'), 320, 250)
        switch(session, 1)

        stack.configure(session, 'window={enabled=false,movement={enabled=false}},workspace={enabled=true,'
            'style="planet_hop",options={planet_hop={curve="linear",planet_layout=' + json.dumps(layout) +
            ',window_mode=' + json.dumps(windows) + ',overlay_mode="fade"}},effect=' +
            json.dumps(str(manifest)) + ',effect_duration=2100}')
        session.hc('hyprimate:profile', 'start')
        switch(session, 2)

        def running_shader_turn():
            report = profile(session, 'report')
            frames = stack.presented(session)
            if (stack.shader_frames(report) > 0 and frames and
                    0.0 < frames[-1]['progress'] < 1.0):
                return dict(report=report, presentation=frames[-1])
            return None

        running = evidence.until(running_shader_turn, session.hypr)
        require(running['presentation']['progress'] < .98,
                ('workspace effect finished before late revocation could be armed', running))
        session.hc('eval', 'assert(hl.plugin.workspace_revocation_test.arm())')
        child_log = session.out / 'hyprland.log'
        evidence.until(lambda: PROBE_PREFIX + 'recovery ready' in child_log.read_text(errors='replace'),
                       session.hypr)

        restored_protection = session.hc('getprop', property_address, 'no_screen_share')
        require(restored_protection == 'false',
                ('POST did not restore the marker window property', restored_protection))

        def native_recovered():
            image = session.snap('late-revocation-native-recovered')
            rgb = sample_mean(image)
            if max(rgb) >= 60 and max(abs(a - b) for a, b in zip(rgb, baseline_rgb)) <= 12:
                return dict(image=image, rgb=rgb)
            return None

        recovery = evidence.until(native_recovered, session.hypr)
        final_report = profile(session, 'stop')
        shader_drawn_frames = stack.shader_frames(final_report)
        require(shader_drawn_frames >= stack.shader_frames(running['report']),
                ('profile lost successful pre-revocation shader frames', running['report'], final_report))
        evidence.save(session.out / 'workspace-revocation-profile.json', final_report)
        result = {
            'target_address': target['address'],
            'initial_no_screen_share': initial_protection,
            'restored_no_screen_share': restored_protection,
            'pre_revocation_shader_drawn_frames': stack.shader_frames(running['report']),
            'total_shader_drawn_frames': shader_drawn_frames,
            'native_wallpaper_before_rgb': baseline_rgb,
            'native_wallpaper_recovered_rgb': recovery['rgb'],
        }
        return result
    finally:
        if probe_loaded and session.hypr.poll() is None:
            session.hc('plugin', 'unload', str(probe))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('output', type=Path)
    parser.add_argument('--plugin', required=True, type=lambda path: Path(path).resolve(strict=True))
    parser.add_argument('--probe', required=True, type=lambda path: Path(path).resolve(strict=True))
    parser.add_argument('--render-node', type=Path,
                        help='override the active compositor GPU DRM render node')
    parser.add_argument('--package', type=lambda path: Path(path).resolve(strict=True), default=PACKAGE)
    parser.add_argument('--layout', choices=('monitor', 'all', 'solar_system'), required=True)
    parser.add_argument('--windows', choices=('surface', 'floating', 'fade'), default='floating')
    args = parser.parse_args()
    output = args.output.resolve()
    args.render_node = evidence.resolve_render_node(args.render_node)
    if not args.package.is_file():
        parser.error('package must be a SceneStack manifest')
    if output.exists():
        parser.error(f'evidence directory already exists: {output}')
    output.parent.mkdir(parents=True, exist_ok=True)
    result = evidence.session_run(output, args.plugin, args.render_node, 'native',
                                  lambda session: verify(session, args.probe, args.package, args.layout, args.windows),
                                  compute=False, runtime_root='/var/tmp')
    result.update(finalized_trace(output / 'private-hyprland.log'))
    result['plugin_sha256'] = evidence.construction.digest(args.plugin)
    result['probe_sha256'] = evidence.construction.digest(args.probe)
    evidence.save(output / 'observations.json', result)
    print(f'Late workspace revocation evidence written to {output}', flush=True)


if __name__ == '__main__':
    main()

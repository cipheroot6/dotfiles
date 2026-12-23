#!/usr/bin/env python3
"""Exercise a Move-only Paper package in a private compositor session.

This is visual/ownership evidence for worker-backed movement, not native Paper
material or performance parity. Invocation follows compute_evidence.py's
artifact convention:
  python tests/nested/paper_worker_evidence.py OUTPUT --plugin FILE [--render-node NODE] --manifest FILE
"""
import argparse
import json
from pathlib import Path
import time

from PIL import ImageChops, ImageStat

import compute_evidence as evidence


BASE = (120, 130, 540, 380)
END = (520, 430, 540, 380)


def difference(left, right):
    return sum(ImageStat.Stat(ImageChops.difference(left, right)).mean) / 3


def printed_pixels(image, geometry):
    x, y, width, height = geometry
    # This fixed specimen is cream on a teal wallpaper: an empty or
    # darkened shader target must not count as a visible deformation.
    red = image.crop((x, y, x + width, y + height)).getchannel('R')
    return sum(red.histogram()[170:])


def print_fiducial(image, geometry):
    # The saturated green L is asymmetric and lies inside the client; a
    # reversed or mirrored print can otherwise pass the coverage check.
    x, y, width, height = geometry
    mask = image.crop((x, y, x + width, y + height)).convert('HSV')
    hue, saturation, value = mask.split()
    mask = ImageChops.multiply(hue.point(lambda h: 255 if 100 <= h <= 125 else 0),
                              saturation.point(lambda s: 255 if s >= 180 else 0))
    box = ImageChops.multiply(mask, value.point(lambda v: 255 if v >= 190 else 0)).getbbox()
    if box is None:
        raise RuntimeError(('printed L fiducial is missing', geometry))
    return ((box[0] + box[2]) / 2, (box[1] + box[3]) / 2)


def configure(session, manifest=None, move_style='flutter', enabled=True):
    effect = json.dumps(str(manifest)) if manifest else '""'
    params = json.dumps({'move_style': 1}) if move_style == 'glide' and manifest else '{}'
    movement = str(enabled).lower()
    settings = (
        'workspace={enabled=false},window={enabled=true,style="paper",'
        f'options={{paper={{move={{style=\"{move_style}\"}}}}}},'
        'movement={enabled=' + movement + '},open={enabled=false,effect=\"\"},'
        'close={enabled=false,effect=""},'
        'move={effect=' + effect + ',effect_duration=12000,'
        'effect_parameters=' + json.dumps(params) + '},resize={effect=\"\"}}')
    session.hc('eval', 'hl.config({plugin={hyprimate={' + settings + '}}})')
    errors = session.hc('configerrors')
    if errors.strip():
        raise RuntimeError(('private configuration errors', errors))
    session.hc('eval', 'hl.animation({leaf="windowsMove",enabled=false})')
    session.hc('dismissnotify', '-1')
    expected = {
        'plugin:hyprimate:window:move:effect': str(manifest) if manifest else '',
        'plugin:hyprimate:window:options:paper:move:style': move_style,
        'plugin:hyprimate:window:movement:enabled': enabled,
        'plugin:hyprimate:window:open:enabled': False,
        'plugin:hyprimate:window:close:enabled': False,
    }
    actual = {}
    for key, wanted in expected.items():
        value = json.loads(session.hc('-j', 'getoption', key))
        actual[key] = value
        observed = value.get('str') if isinstance(wanted, str) else value.get('bool')
        if not value.get('set') or observed != wanted:
            raise RuntimeError(('move-only configuration did not stick', key, wanted, value))
    # This host's JSON getoption output does not escape quotes in strings.
    parameter_option = 'plugin:hyprimate:window:move:effect_parameters'
    output = session.hc('getoption', parameter_option)
    if f'str: {params}' not in output.splitlines():
        raise RuntimeError(('Paper parameters did not apply', params, output))
    actual[parameter_option] = params
    evidence.save(session.out / ('package-config.json' if manifest else 'native-config.json'), actual)


def verify(session, manifest, move_style='flutter'):
    configure(session, move_style=move_style, enabled=False)
    session.hc('eval', 'hl.window_rule({name="paper-worker-evidence",'
               'match={title="^PaperEvidence-paper-worker-evidence$"},float=true,move="120 130"})')

    # Require two identical wallpaper frames before creating the only client.
    previous = None
    deadline = time.monotonic() + 20
    while time.monotonic() < deadline:
        if json.loads(session.hc('-j', 'clients')):
            raise RuntimeError('expected an empty private compositor before specimen')
        frame = session.snap('wallpaper-probe')
        if previous is not None and difference(previous, frame) == 0:
            background = frame
            break
        previous = frame
        time.sleep(.1)
    else:
        raise TimeoutError('private wallpaper did not settle')
    background.save(session.out / 'wallpaper.png')

    session.send('open', 'paper-worker-evidence', width=BASE[2], height=BASE[3], construction='light')
    item = evidence.until(lambda: session.lookup('paper-worker-evidence'), session.scene)
    if len(json.loads(session.hc('-j', 'clients'))) != 1:
        raise RuntimeError('expected exactly one mapped client')
    session.move(item, BASE[0], BASE[1])
    time.sleep(.8)
    origin_client = session.lookup('paper-worker-evidence')
    if (origin_client is None or origin_client.get('at') != list(BASE[:2])
            or origin_client.get('size') != list(BASE[2:])):
        raise RuntimeError(('source geometry mismatch', origin_client, BASE))
    native_origin = session.snap('native-flat-origin')

    # The package does not run in this control; it establishes the exact native
    # flat endpoint and a complete-frame baseline for stale-damage detection.
    configure(session, move_style=move_style, enabled=False)
    session.move(item, END[0], END[1])
    time.sleep(1.0)
    native_endpoint_client = session.lookup('paper-worker-evidence')
    if (native_endpoint_client is None or native_endpoint_client.get('at') != list(END[:2])
            or native_endpoint_client.get('size') != list(END[2:])):
        raise RuntimeError(('native endpoint geometry mismatch', native_endpoint_client, END))
    native_endpoint = session.snap('native-flat-endpoint')
    if difference(native_origin, native_endpoint) < 1:
        raise RuntimeError('native endpoint control did not visibly move')

    configure(session, manifest, move_style, enabled=False)
    session.move(item, BASE[0], BASE[1])
    time.sleep(.8)
    configure(session, manifest, move_style)
    selected = 'shader' if manifest else 'paper'
    route = 'package' if manifest else 'native'
    session.hc('hyprimate:profile', 'start')
    samples = []
    started = time.monotonic()

    def path(start, end, count, label):
        for index in range(1, count + 1):
            target = tuple(round(a + (b - a) * index / count) for a, b in zip(start, end))
            session.move(item, target[0], target[1])
            observed = session.lookup('paper-worker-evidence')
            if observed is None or observed.get('at') != list(target):
                raise RuntimeError(('move command did not produce requested source geometry',
                                    label, target, observed))
            samples.append({'phase': label, 'at_s': time.monotonic() - started,
                            'requested': list(target), 'geometry': observed.get('at')})
            time.sleep(.035)

    path(BASE[:2], END[:2], 14, 'outward')
    active = session.snap(f'{route}-outward-active')
    path(END[:2], BASE[:2], 14, 'reverse')
    reversed_frame = session.snap(f'{route}-reverse-active')
    report = json.loads(session.hc('hyprimate:profile', 'stop'))
    evidence.save(session.out / 'profile.json', report)
    final = session.lookup('paper-worker-evidence')
    if (final is None or final.get('at') != list(BASE[:2])
            or final.get('size') != list(BASE[2:])):
        raise RuntimeError(('final source geometry did not return unchanged', final, BASE))
    if len(json.loads(session.hc('-j', 'clients'))) != 1:
        raise RuntimeError('move path changed client count')
    time.sleep(2.0)
    settled = session.snap(f'{route}-settled')
    fallback = [line for line in session.instance_log.read_text(errors='replace').splitlines()
                if '[hyprimate] shader move using native fallback:' in line]
    if fallback:
        raise RuntimeError(('worker package fell back after acquisition', fallback))
    rows = [row for row in report.get('styles', []) if row.get('domain') == 'window'
            and row.get('drawn_frames', 0) > 0]
    drawn = sum(row['drawn_frames'] for row in rows if row['style'] == selected
                and row['operation'] in ('move', 'shared'))
    if not drawn or any(row['style'] != selected for row in rows):
        raise RuntimeError(('missing or substituted Paper move draws', selected, rows))
    outward_difference = difference(active, native_endpoint)
    reverse_difference = difference(reversed_frame, native_origin)
    final_difference = difference(settled, native_origin)
    samples_visible = [
        printed_pixels(active, END) / printed_pixels(native_endpoint, END),
        printed_pixels(reversed_frame, BASE) / printed_pixels(native_origin, BASE),
    ]
    if min(samples_visible) < .7:
        raise RuntimeError(('worker output did not retain the visible source specimen', samples_visible))
    fiducials = []
    for candidate, control, box in ((active, native_endpoint, END),
                                    (reversed_frame, native_origin, BASE)):
        actual, expected = print_fiducial(candidate, box), print_fiducial(control, box)
        if max(abs(a - b) for a, b in zip(actual, expected)) > 35:
            raise RuntimeError(('printed L is misplaced or mirrored', actual, expected))
        fiducials.append({'active': actual, 'flat': expected})
    background_difference = difference(settled, background)
    def deformation_pixels(frame, flat):
        red, green, blue = ImageChops.difference(frame, flat).split()
        return sum(ImageChops.lighter(ImageChops.lighter(red, green), blue).histogram()[16:])

    deformation = [deformation_pixels(active, native_endpoint),
                   deformation_pixels(reversed_frame, native_origin)]
    if min(deformation) < 200:
        raise RuntimeError(('outward and reversed captures lack visible local deformation', deformation))
    if ImageChops.difference(settled, native_origin).getbbox() or background_difference < 1:
        raise RuntimeError(('settled movement did not restore the same native image without stale damage',
                            final_difference, background_difference))
    evidence.save(session.out / 'move-commands.json', samples)
    return {
        'selected_manifest': str(manifest) if manifest else None, 'move_style': move_style,
        'actual_source_geometry': final.get('at') + final.get('size', []),
        'profiler_style': rows, 'outward_vs_native_endpoint_mean_rgb': outward_difference,
        'owning_draws': drawn, 'fallback_lines': fallback,
        'reverse_vs_native_origin_mean_rgb': reverse_difference,
        'visible_source_fraction_vs_flat': samples_visible,
        'deformation_pixels_at_least_16_levels': deformation,
        'print_fiducials': fiducials,
        'settled_vs_native_origin_mean_rgb': final_difference,
        'settled_vs_wallpaper_mean_rgb': background_difference,
        'scope': 'Private live motion/reversal and exact handoff, not phase-matched parity or timing.',
        'command_samples': samples,
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('output', type=Path)
    parser.add_argument('--plugin', type=Path, required=True)
    parser.add_argument('--render-node', type=Path,
                        help='override the active compositor GPU DRM render node')
    parser.add_argument('--manifest', type=Path, help='Omit to verify native movement')
    parser.add_argument('--move-style', choices=('flutter', 'glide'), default='flutter')
    parser.add_argument('--route', choices=('auto', 'native', 'slibs'), default='auto')
    args = parser.parse_args()
    plugin = args.plugin.resolve(strict=True)
    manifest = args.manifest.resolve(strict=True) if args.manifest else None
    node = args.render_node
    output = args.output.resolve()
    result = evidence.session_run(output, plugin, node, args.route,
                                  lambda session: verify(session, manifest, args.move_style), compute=False)
    evidence.save(output / 'result.json', result)
    print(json.dumps(result, indent=2))


if __name__ == '__main__':
    main()

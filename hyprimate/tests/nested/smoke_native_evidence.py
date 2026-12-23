#!/usr/bin/env python3
"""Capture window open, travel, resize and interrupted close privately.

The default is native Smoke. An ordinary Smoke manifest can replay the
same input requests; screenshot times are not phase-locked.
"""
import argparse
import json
from pathlib import Path
import time
from PIL import Image, ImageChops

import compute_evidence as evidence
from cube_package_evidence import configure, difference

FIXTURE_GL_ENV = {
    'LIBGL_ALWAYS_SOFTWARE': 'true',
    'GALLIUM_DRIVER': 'llvmpipe',
    '__EGL_VENDOR_LIBRARY_FILENAMES': '/usr/share/glvnd/egl_vendor.d/50_mesa.json',
}


def smoke_settings(manifest=None, direction=None, *, bottom_open=False):
    if not manifest:
        return ('options={smoke={variation=0}},movement={enabled=true},'
                'open={enabled=true,effect="",effect_duration=0,effect_parameters="",'
                'options={smoke={duration=1400,direction="' +
                ('bottom' if bottom_open else 'inside') + '"}}},'
                'close={enabled=true,effect="",effect_duration=0,effect_parameters="",'
                'options={smoke={duration=1600,direction="bottom"}}},'
                'move={effect="",effect_duration=0,effect_parameters=""},'
                'resize={effect="",effect_duration=0,effect_parameters=""}')
    values = {'cfg_variation': 0}
    if direction is not None:
        values['direction'] = direction
    parameters = json.dumps(json.dumps(values))
    selection = 'effect=' + json.dumps(str(manifest)) + ',effect_parameters=' + parameters
    open_selection = selection if not bottom_open else (
        'effect=' + json.dumps(str(manifest)) + ',effect_parameters=' +
        json.dumps(json.dumps(values | {'direction': 2})))
    return ('movement={enabled=true},'
            'open={enabled=true,effect_duration=1400,' + open_selection + '},'
            'close={enabled=true,effect_duration=1600,' + selection + '},'
            'move={' + selection + '},resize={' + selection + '}')


def scaled_monitor(session, scale):
    # The nested KWin fixture supports 1440x900 at every explicit scale.
    # DRM/VKMS retains its native 1280x960 mode at 1x and 1920x1440 otherwise.
    width, height = ((1920, 1440) if isinstance(session, evidence.DrmSession) and scale != 1 else
                     (1280, 960) if isinstance(session, evidence.DrmSession) else
                     (1440, 900))
    session.hc('eval', 'hl.monitor({output=' + json.dumps(session.output) +
               f',mode="{width}x{height}@60",position="0x0",scale={scale}}})')
    return evidence.until(
        lambda: (m := session.monitor()) and m.get('width') == width and
        m.get('height') == height and abs(m.get('scale', 0) - scale) < .001 and
        m.get('transform') == 0 and abs(m.get('refreshRate', 0) - 60) <= .1 and m,
        session.hypr)


def verify(session, style='smoke', manifest=None, *, bottom_open=False, scale=None):
    if scale is not None:
        monitor = scaled_monitor(session, scale)
    else:
        monitor = evidence.until(
            lambda: (m := session.monitor()) and m.get('transform') == 0 and
            abs(m.get('refreshRate', 0) - 60) <= .1 and m, session.hypr)
    backend_gl = [line for line in session.instance_log.read_text(errors='replace').splitlines()
                  if 'Using: OpenGL ES ' in line or 'Renderer:' in line or
                  'GL version:' in line]
    settings = {
        'smoke': smoke_settings(manifest, bottom_open=bottom_open),
        'bubble': 'movement={enabled=true,options={bubble={strength=0.65}}},'
                  'open={enabled=true,options={bubble={duration=1400}}},'
                  'close={enabled=true,options={bubble={duration=1600}}}',
        'swarm': 'options={swarm={count=250,speed=1400,stagger=0.6}},movement={enabled=true},'
                 'open={enabled=true,options={swarm={duration=1400}}},'
                 'close={enabled=true,options={swarm={duration=1600}}}',
        'cloth': 'movement={enabled=true,options={cloth={strength=0.65,variation=0}}},'
                 'open={enabled=true,options={cloth={duration=1400,variation=0}}},'
                 'close={enabled=true,options={cloth={duration=1600,variation=0}}}',
    }
    route = 'shader' if manifest else style
    configure(session, 'workspace={enabled=false},window={enabled=true,style="' + style + '",'
              + settings[style] + '}')
    session.hc('eval', 'hl.animation({leaf="windowsMove",enabled=false})')
    # Output metadata can converge before the fixture's wallpaper has resized.
    # The settled fixture is non-gray at all four corners; the startup matte
    # outside the old wallpaper extent is gray.
    previous = None

    def settled_background():
        nonlocal previous
        current = session.snap('background')
        width, height = current.size
        opaque_fixture = all(max(pixel) != min(pixel) for pixel in (
            current.getpixel((0, 0)), current.getpixel((width - 1, 0)),
            current.getpixel((0, height - 1)), current.getpixel((width - 1, height - 1))))
        stable = previous is not None and difference(current, previous) == 0
        previous = current
        return current if opaque_fixture and stable else None

    background = evidence.until(settled_background, session.hypr)
    stages = {'monitor': {'requested_scale': scale, 'actual': monitor,
                          'logical_geometry': [monitor['width'] / monitor['scale'],
                                               monitor['height'] / monitor['scale']],
                          'physical_geometry': [monitor['width'], monitor['height']]},
              'backend_gl': backend_gl}
    def profile(name, action, offsets, settle, operation='shared', require_animation=True, *, flat=None):
        session.hc('hyprimate:profile', 'start')
        started = time.monotonic()
        action()
        frames, times = [], []
        for index, offset in enumerate(offsets):
            time.sleep(max(0, started + offset - time.monotonic()))
            times.append(time.monotonic() - started)
            frames.append(session.snap(f'{name}-{index + 1:02d}'))
        time.sleep(max(0, started + settle - time.monotonic()))
        terminal = session.snap(f'{name}-settled') if settle > offsets[-1] else frames[-1]
        if flat is not None:
            def flat_handoff():
                current = session.snap(f'{name}-settled')
                return current if not ImageChops.difference(current, flat).getbbox() else None

            terminal = evidence.until(flat_handoff, session.hypr)
        report = json.loads(session.hc('hyprimate:profile', 'stop'))
        evidence.save(session.out / f'{name}-profile.json', report)
        draws = sum(row['drawn_frames'] for row in report['styles']
                    if row['domain'] == 'window' and row['style'] == route
                    and row['operation'] == operation)
        distance = [difference(frame, terminal) for frame in frames]
        if require_animation and (draws < 4 or max(distance) < .5):
            raise RuntimeError((f'{route} did not visibly animate', name, draws, distance))
        if manifest and any(row['domain'] == 'window' and row['style'] != route and
                            row['drawn_frames'] > 0 for row in report['styles']):
            raise RuntimeError(('ordinary Smoke fell through to a native renderer', name, report))
        stages[name] = {'draws': draws, 'request_at_s': times, 'difference_from_last': distance}
        return terminal

    ident = f'{style}-native-reference'
    window = None

    def open_window():
        nonlocal window
        window = session.open(ident)

    if bottom_open:
        # Use the same fixture window with animation disabled as the flat
        # reference. No other event may own a draw in this opening-only case.
        session.hc('eval', 'hl.config({plugin={hyprimate={window={close={enabled=false},'
                   'movement={enabled=false},open={enabled=false}}}}})')
        reference = session.open(ident)
        # Window-in may still be transforming the unanimated reference.
        x, y = reference['at']
        width, height = reference['size']
        ink, paper = (38, 76, 94), (240, 232, 207)

        def flat_reference():
            image = session.snap('flat-reference')
            opposite = (x + width - 1, y + height - 1)
            return image if image.getpixel((x, y)) == ink and image.getpixel(opposite) == paper else None

        flat = evidence.until(flat_reference, session.hypr)
        if difference(flat, background) < 4:
            raise RuntimeError('flat Smoke reference window not visible')
        session.close(ident)
        evidence.until(lambda: not ImageChops.difference(
            background, session.snap('before-bottom-open')).getbbox(), session.hypr)
        session.hc('eval', 'hl.config({plugin={hyprimate={window={open={enabled=true}}}}})')
        offsets = (.15, .28, .48, .69, .92, 1.18)
        profile('open', open_window, offsets, offsets[-1], flat=flat)
        if window['at'] != reference['at'] or window['size'] != reference['size']:
            raise RuntimeError(('Bottom Open did not retain the reference geometry', reference, window))

        # Require smoke in a strip at the bottom screen edge; use a strip
        # above the window as a negative control.
        gap = 16
        strip_width = width // 2
        left = x + (width - strip_width) // 2
        below = (left, max(y + height + gap, flat.height - 128), left + strip_width, flat.height)
        above = (left, 0, left + strip_width, max(0, y - gap))
        if below[1] >= below[3] or above[1] >= above[3]:
            raise RuntimeError(('invalid Bottom Open witness geometry', below, above))

        def changed(image, box):
            delta = ImageChops.difference(image.crop(box), background.crop(box))
            red, green, blue = delta.split()
            maximum = ImageChops.lighter(ImageChops.lighter(red, green), blue)
            return sum(maximum.histogram()[19:])

        counts = []
        for index in range(1, len(offsets) + 1):
            with Image.open(session.out / f'open-{index:02d}.png') as sample:
                frame = sample.convert('RGB')
                counts.append(dict(below=changed(frame, below), above=changed(frame, above)))
        if not any(row['below'] >= 100 and row['below'] > 3 * row['above'] for row in counts):
            raise RuntimeError(('no bottom-edge smoke ingress', counts, below, above))
        stages['open'].update(direction='bottom', exact_flat_handoff=True, samples=counts,
                              below=below, above=above, window_geometry=reference['at'] + reference['size'])
        return stages

    opening_offsets = (.28, .57, .89, 1.18)
    opening_settle = 1.9
    if style == 'cloth':
        # Transition playback waits for its asynchronous recording; retain later
        # samples as well as the early ones without assuming worker startup time.
        opening_offsets = (.28, .57, .89, 1.18, 1.7, 2.4, 3.4, 4.6)
        opening_settle = 6.0
    opened = profile('open', open_window, opening_offsets, opening_settle)
    monitor = session.monitor()
    x, y = window['at']
    width, height = window['size']
    scale = monitor['scale']
    origin_x, origin_y = monitor['x'], monitor['y']
    box = (round((x - origin_x) * scale), round((y - origin_y) * scale),
           round((x + width - origin_x) * scale),
           round((y + height - origin_y) * scale))
    if difference(opened.crop(box), background.crop(box)) < 4:
        raise RuntimeError(('settled window not visible in its device-coordinate bounds',
                            box, window, monitor))
    base = tuple(window['at']) + tuple(window['size'])
    selector = 'window="address:' + window['address'] + '"'

    def sweep(start, end, count=10):
        for i in range(1, count + 1):
            x, y, w, h = (round(a + (b - a) * i / count) for a, b in zip(start, end))
            commands = [f'assert(hl.dispatch(hl.dsp.window.move({{x={x},y={y},relative=false,{selector}}})).ok)']
            if start[2:] != end[2:]:
                commands.insert(0, f'assert(hl.dispatch(hl.dsp.window.resize({{x={w},y={h},{selector}}})).ok)')
            session.hc('eval', ';'.join(commands))
            time.sleep(.022)

    moved = (100, 190, *base[2:])
    resized = (100, 190, 690, 385)
    profile('move', lambda: sweep(base, moved), (.36, .65, 1.02), 2.8)
    if style == 'smoke':
        profile('resize', lambda: sweep(moved, resized), (.37, .68, 1.03), 2.8)
        if tuple(session.lookup(ident)['size']) != resized[2:]:
            raise RuntimeError('reference client did not resize to the requested extent')
    else:
        # A size change is not a documented movement trigger for these styles.
        # Compare two pre-resize frames after the movement's settling interval.
        before_resize = session.snap('resize-before')
        time.sleep(.5)
        stable_resize = session.snap('resize-before-stable')
        if difference(before_resize, stable_resize) > .05:
            raise RuntimeError('movement had not settled before the resize')

        def resize():
            session.hc('eval', f'assert(hl.dispatch(hl.dsp.window.resize({{x={resized[2]},'
                       f'y={resized[3]},relative=false,{selector}}})).ok)')

        profile('resize', resize, (.37, .68, 1.03), 2.8, require_animation=False)
        client = session.lookup(ident)
        actual = tuple(client['size']) if client else None
        stages['resize'].update(kind='geometry acceptance; shared draws are not resize attribution',
                                requested_size=list(resized[2:]), observed_size=actual,
                                pre_resize_difference=difference(before_resize, stable_resize))
        evidence.save(session.out / 'resize-observation.json', stages['resize'])
        if actual != resized[2:]:
            raise RuntimeError(('reference client did not resize to the requested extent', actual))

    def interrupt():
        sweep(resized, (250, 200, *resized[2:]), 6)
        if style != 'smoke':
            # Shared mapped draws prove this close actually interrupts a native
            # translation, not merely a move request or a previous phase.
            session.snap('move-to-close-before-close')
            report = json.loads(session.hc('hyprimate:profile', 'report'))
            evidence.save(session.out / 'move-to-close-before-close-profile.json', report)
            draws = sum(row['drawn_frames'] for row in report['styles']
                        if row['domain'] == 'window' and row['style'] == style
                        and row['operation'] == 'shared')
            if draws < 1:
                raise RuntimeError(('no native movement draw before close', style, draws))
        session.close(ident)

    close_offsets = (.46, .77, 1.12, 1.48)
    close_settle = 3.4
    if style == 'cloth':
        close_offsets = (.46, .77, 1.12, 1.48, 2.0, 2.8, 3.8, 5.0)
        close_settle = 6.5
    final = profile('move-to-close', interrupt, close_offsets, close_settle, 'close')
    if session.lookup(ident) or difference(final, background) > .5:
        raise RuntimeError('retained close did not return to the unchanged background')
    return stages


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('output', type=Path)
    parser.add_argument('--plugin', required=True, type=Path)
    parser.add_argument('--render-node', type=Path,
                        help='override the active compositor GPU DRM render node')
    parser.add_argument('--style', choices=('smoke', 'bubble', 'swarm', 'cloth'), default='smoke')
    parser.add_argument('--scale', type=float, choices=(0.75, 1.0, 1.5), default=1.0,
                        help='Requested private output scale (default: 1)')
    parser.add_argument('--es30', action='store_true',
                        help='Force and verify software Mesa GLES 3.0')
    parser.add_argument('--package', type=Path, help='staged ordinary Smoke manifest')
    parser.add_argument('--bottom-open-only', action='store_true',
                        help='verify configured Bottom Open and exact flat handoff only')
    args = parser.parse_args()
    if args.package and args.style != 'smoke':
        parser.error('--package is supported only for Smoke')
    if args.bottom_open_only and args.style != 'smoke':
        parser.error('--bottom-open-only is supported only for Smoke')
    manifest = args.package.resolve(strict=True) if args.package else None
    plugin = args.plugin.resolve(strict=True)
    node = args.render_node
    if node is not None and not node.is_char_device():
        parser.error('expected a DRM render character device')
    out = args.output.resolve()
    result = evidence.session_run(out, plugin, node, 'native',
        lambda session: verify(session, args.style, manifest, bottom_open=args.bottom_open_only,
                               scale=args.scale),
        compute=False, es30=args.es30, parent_mode=(1440, 900), fixture_env=FIXTURE_GL_ENV)
    result['plugin_sha256'] = evidence.construction.digest(plugin)
    if manifest:
        result['package_artifacts'] = {
            path.name: evidence.construction.digest(path)
            for path in sorted(manifest.parent.iterdir()) if path.is_file()}
    evidence.save(out / 'observations.json', result)
    print(f'{"Ordinary" if manifest else "Native"} {args.style.capitalize()} evidence written to {out}')


if __name__ == '__main__':
    main()

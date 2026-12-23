#!/usr/bin/env python3
"""Compare an installed wallpaper selector with the same ordinary manifest path."""
import argparse
import json
from pathlib import Path

from PIL import ImageChops

import compute_evidence as evidence
from cube_package_evidence import configure, difference
from swarm_open_evidence import stable_wallpaper


def verify(session, shader_dir):
    configure(session, 'window={enabled=false},workspace={enabled=false},wallpaper={effect=""}')
    background = stable_wallpaper(session)
    params = json.dumps(json.dumps({'speed': 0, 'tint': [0, 0, 0]}))

    def select(effect):
        configure(session, 'wallpaper={effect=' + json.dumps(str(effect)) +
                  ',effect_duration=0,effect_parameters=' + params + '}')

    images = {}
    for name, selector in (('path', shader_dir / 'wallpaper/effect.json'),
                           ('bundled', 'bundled:wallpaper')):
        select(selector)
        def drawn():
            current = session.snap(name)
            return current if difference(current, background) > 10 else None

        images[name] = evidence.until(drawn, session.hypr)
        top = images[name].getpixel((600, 100))
        bottom = images[name].getpixel((600, 800))
        if not (30 > top[2] > bottom[2] > 0 and top[2] > top[1] > top[0]):
            raise RuntimeError(('expected seed-independent aurora night gradient', name, top, bottom))
    if ImageChops.difference(images['path'], images['bundled']).getbbox():
        raise RuntimeError('installed path and bundled name produced different wallpaper pixels')
    select('')

    def erased():
        current = session.snap('cleared')
        return current if not ImageChops.difference(current, background).getbbox() else None

    evidence.until(erased, session.hypr)
    return dict(exact_path_alias_output=True, exact_native_wallpaper_after_clear=True,
                hyprland=json.loads(session.hc('-j', 'version')))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('output', type=Path)
    parser.add_argument('--plugin', type=Path, required=True)
    parser.add_argument('--render-node', type=Path,
                        help='override the active compositor GPU DRM render node')
    parser.add_argument('--shader-dir', type=Path, required=True)
    args = parser.parse_args()
    shader_dir = args.shader_dir.resolve(strict=True)
    if not (shader_dir / 'wallpaper/effect.json').is_file():
        parser.error('expected an installed shader data directory')
    result = evidence.session_run(args.output.resolve(), args.plugin.resolve(strict=True),
                                  args.render_node, 'native',
                                  lambda session: verify(session, shader_dir))
    evidence.save(args.output / 'observations.json', result)
    print(f'Installed wallpaper evidence written to {args.output}', flush=True)


if __name__ == '__main__':
    main()

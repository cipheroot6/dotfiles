#!/usr/bin/env python3
"""Render the mixed v2 package and unload/reload in a private compositor.

Uses the private compute harness and defaults to the active compositor GPU;
pass --render-node to override. No configuration, socket or plugin in the user's running compositor is touched.
"""
import argparse
from pathlib import Path

from PIL import ImageStat

from burn_evidence import until
import compute_evidence as evidence


def sample(session, identity, label):
    client = session.lookup(identity)
    if not client:
        return None
    x, y = client['at']
    width, height = client['size']
    center_x, center_y = int(x + width * .55), int(y + height * .5)
    left_x = int(x + width * .06)
    image = session.snap(label)
    if not (8 <= left_x < center_x <= image.width - 8 and 8 <= center_y <= image.height - 8):
        raise RuntimeError(('window is outside the captured output', client))

    def patch(px):
        return ImageStat.Stat(image.crop(
            (px - 8, center_y - 8, px + 8, center_y + 8))).mean

    return {'center': patch(center_x), 'left': patch(left_x)}


def mixed(session, manifest):
    def effect_frame(identity, label):
        session.open(identity)

        def ready():
            pixels = sample(session, identity, label)
            if pixels and pixels['center'][0] > 210 and pixels['center'][2] > 125 and pixels['left'][0] < 140:
                return pixels
            return None

        return until(ready, session.hypr)

    # A large, nonzero duration leaves both state and GPU resources active
    # when we send the unload rather than merely unloading a prepared module.
    session.effect(manifest, 6000)
    before = effect_frame('wasm-first', 'before-active-unload')
    session.unload_plugin()
    mappings = Path(f'/proc/{session.hypr.pid}/maps').read_text()
    if str(session.plugin) in mappings or 'libwasmtime.so' not in mappings:
        raise RuntimeError('expected Hyprimate unmapped and only Wasmtime retained after unload')

    def native_frame():
        pixels = sample(session, 'wasm-first', 'after-active-unload')
        # The authored WASM vertex shift exposes a strip of wallpaper, while
        # normal rendering covers that strip with the original client raster.
        return pixels if pixels and pixels['left'][0] > 190 else None

    restored = until(native_frame, session.hypr)
    session.close('wasm-first')
    session.hc('plugin', 'load', str(session.plugin))
    session.plugin_loaded = True
    session.effect(manifest, 6000)
    reloaded = effect_frame('wasm-reloaded', 'after-plugin-reload')
    return {'before_active_unload': before, 'native_after_unload': restored,
            'after_plugin_reload': reloaded, 'wasmtime_retained_after_unload': True}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('output', type=Path)
    parser.add_argument('--plugin', type=Path, required=True)
    parser.add_argument('--render-node', type=Path,
                        help='override the active compositor GPU DRM render node')
    parser.add_argument('--package', type=Path, required=True)
    parser.add_argument('--backend', choices=('native', 'slibs'), default='native')
    args = parser.parse_args()
    plugin = args.plugin.resolve(strict=True)
    manifest = args.package.resolve(strict=True)
    node = evidence.resolve_render_node(args.render_node)
    if not manifest.is_file() or not node.is_char_device():
        parser.error('expected a package manifest and a DRM render character device')
    out = args.output.resolve()
    result = evidence.session_run(out, plugin, node, args.backend,
                                  lambda session: mixed(session, manifest), compute=True)
    instances = result['receipts']['instance_retire']
    if {row['plugin_epoch'] for row in instances} != {1, 2}:
        raise RuntimeError('both plugin lifetimes must retire a compute instance')
    if any(row['readback_bytes'] != '0' for row in instances):
        raise RuntimeError('the effect issued a GPU field readback during presentation')
    result['plugin_sha256'] = evidence.construction.digest(plugin)
    result['package_sha256'] = evidence.construction.digest(manifest)
    result['module_sha256'] = evidence.construction.digest(manifest.parent / 'simulation.wasm')
    evidence.save(out / 'observations.json', result)


if __name__ == '__main__':
    main()

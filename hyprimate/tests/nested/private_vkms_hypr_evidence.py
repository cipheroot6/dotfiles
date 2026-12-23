#!/usr/bin/env python3
"""Run private guest-vkms Hyprimate presentation evidence.

The guest receives only a purpose-built read-only runtime snapshot over 9p;
no host DRM, home, compositor sockets, input devices or network are exported.
The default is a scripted smoke. For the preregistered Cube solid pairs use:

    flock -n /tmp/hyprimate-compute-timing.lock python tests/nested/private_vkms_hypr_evidence.py \\
        --plugin /path/to/pinned/hyprimate.so --cube-pairs --timeout 1050

Cube pairs use eight interleaved native/native controls and native/package
pairs, fresh compositors, two warmup and four measured workspace turns.
The timestamps are output-wide, not exact-image commits. Mesa software/vkms
is not the NVIDIA or physical-display retirement gate; host interference
is uncontrolled even when the cooperative timing lock is held.

For Rotation per-style Mesa timing (all four gap fills, same bench protocol):

    flock -n /tmp/hyprimate-compute-timing.lock python tests/nested/private_vkms_hypr_evidence.py \
        --plugin /path/to/pinned/hyprimate.so --rotation-pairs --timeout 3600

Worker owner proof (private patched host and plugin built against its complete
matching headers, plus the worker fixture built with build.sh --worker):

    python tests/nested/private_vkms_hypr_evidence.py --worker-proof \\
        --hyprland /path/to/patched/Hyprland --hyprctl /path/to/matching/hyprctl \\
        --private-libs /path/to/matching/libs --plugin /path/to/patched/hyprimate.so \\
        --worker-package /path/to/worker-package/effect.json --timeout 600

The guest runs independent disabled, delayed-worker, owner-loss and revoked
cases. Missing capabilities or receipts fail the run; its software vkms
result is not physical-display, hardware, or production authorization proof.
"""
import ast
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess as sp
import tempfile
import sysconfig

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]


def run(argv, **kwargs):
    return sp.run([str(x) for x in argv], check=True, **kwargs)

def validate_smoke_resume(args):
    resumable = args.smoke_resize_pairs or args.smoke_close_pairs or args.smoke_move_concurrency
    if (args.smoke_resume_evidence is not None or args.smoke_max_new_pairs is not None) and not resumable:
        raise ValueError('--smoke-resume-evidence and --smoke-max-new-pairs require a Close, Resize or Move paired Smoke mode')
    if args.smoke_max_new_pairs is not None and args.smoke_max_new_pairs <= 0:
        raise ValueError('--smoke-max-new-pairs must be positive')
    if args.smoke_resume_evidence is None:
        return None
    source = args.smoke_resume_evidence.resolve()
    phase = 'close' if args.smoke_close_pairs else 'resize' if args.smoke_resize_pairs else 'move'
    provenance_path = source / f'{phase}-pairs' / 'provenance.json'
    if not source.is_dir() or not provenance_path.is_file():
        raise ValueError(f'--smoke-resume-evidence must contain {phase}-pairs/provenance.json')
    if any(path.is_symlink() for path in source.rglob('*')):
        raise ValueError('--smoke-resume-evidence must not contain symbolic links')
    try:
        with provenance_path.open() as stream:
            provenance = json.load(stream)
        if not isinstance(provenance, dict):
            raise ValueError('provenance must be a JSON object')
    except (OSError, ValueError) as exc:
        raise ValueError(f'invalid resume provenance: {exc}') from exc
    return source


def seed_smoke_resume(source, output):
    evidence_output = output / 'evidence'
    if source is None:
        evidence_output.mkdir(mode=0o700)
    else:
        shutil.copytree(source, output / 'resume-input')
        shutil.copytree(output / 'resume-input', evidence_output)
        old_provenance = evidence_output / 'provenance.json'
        if old_provenance.exists():
            index = 1
            while (evidence_output / f'provenance.previous-{index}.json').exists():
                index += 1
            old_provenance.rename(evidence_output / f'provenance.previous-{index}.json')
    return evidence_output



def smoke_guest_script(guest_script, private_diagnostics=None):
    return ('#!/usr/bin/bash\nset -eu\n'
            'export PATH=/usr/bin HOME=/tmp/home XDG_RUNTIME_DIR=/tmp/runtime\n'
            'export PYTHONDONTWRITEBYTECODE=1\n'
            + (f'export HYPRIMATE_SMOKE_PRIVATE_DIAGNOSTICS={private_diagnostics}\n'
               if private_diagnostics else '')
            + f'exec /usr/bin/python /mnt/{guest_script}\n')
def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--plugin', type=Path, required=True, help='prebuilt Hyprimate plugin (read-only)')
    parser.add_argument('--modules', type=Path, default=Path('/usr/lib/modules') / os.uname().release)
    parser.add_argument('--timeout', type=int, default=120)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument('--cube-pairs', action='store_true',
                      help='run the preregistered solid Cube paired workload instead of smoke')
    mode.add_argument('--cube-preflight', action='store_true',
                      help='check one native and one package route without a comparison')
    mode.add_argument('--cube-coverage', action='store_true',
                      help='run Cube queued-turn, HDR-requested and gesture coverage in the guest')
    mode.add_argument('--lava-cutover', action='store_true',
                      help='run Lava scale/reload/gesture/boundary/concurrency checks in the guest')
    mode.add_argument('--rotation-pairs', action='store_true',
                      help='run Rotation per-style paired timing (all four gap fills) in the guest')
    parser.add_argument('--cube-variant', choices=('solid', 'inside_out'), default='solid',
                        help='Cube variant for --cube-pairs/--cube-preflight (default: solid)')
    mode.add_argument('--swarm', action='store_true', help='run the private Swarm capture workload')
    mode.add_argument('--swarm-case', choices=('open-075', 'close-075', 'open-150', 'close-150',
                                                'move-100', 'resize-100'),
                      help='run one Swarm case for staging diagnostics')
    mode.add_argument('--liquid-bench', type=Path, metavar='MANIFEST',
                      help='run matched Liquid native/package timing on stock Mesa GLES 3.0')
    parser.add_argument('--liquid-diagnostic-short', action='store_true')
    parser.add_argument('--liquid-visual-only', action='store_true',
                        help='capture native/package Liquid visuals instead of timing')
    parser.add_argument('--liquid-pairs', type=int, default=8)
    parser.add_argument('--liquid-duration-ms', type=int, default=2400)
    parser.add_argument('--liquid-warmup', type=int, default=1)
    parser.add_argument('--liquid-min-samples', type=int, default=100)
    parser.add_argument('--liquid-phase', choices=('open', 'move', 'close', 'all'), default='all',
                      help='run only the specified Liquid phase (default: all)')
    mode.add_argument('--paper', metavar='SCALE:FADE_OR_all', nargs='?', const='all',
                      help='run Paper Move/Resize-to-Close snapshot evidence (e.g. 1.25:0, or all)')
    mode.add_argument('--swarm-acceptance', action='store_true',
                      help='run the native Swarm acceptance probe on guest vkms')
    mode.add_argument('--smoke-evidence', action='store_true',
                      help='run native and package Smoke captures in the private guest')
    mode.add_argument('--smoke-resize-pairs', action='store_true',
                      help='run the existing paired Smoke Resize benchmark in the private guest')
    mode.add_argument('--smoke-close-pairs', action='store_true',
                      help='run the existing paired Smoke Close benchmark in the private guest')
    mode.add_argument('--smoke-move-concurrency', action='store_true',
                      help='run paired Smoke Move with concurrency 1, 2, 4 and 8 in the private guest')
    mode.add_argument('--smoke-cold-pairs', action='store_true',
                      help='run fresh-compositor cold and warm Smoke Open diagnostics in the private guest')
    mode.add_argument('--bubble', action='store_true',
                      help='run the Bubble package lifecycle witness in the private guest')
    mode.add_argument('--bubble-wake', action='store_true',
                      help='run the Bubble wake and retirement witness on the private patched host')
    mode.add_argument('--worker-proof', action='store_true',
                      help='run private patched delayed-owner worker proof and revocation on guest vkms')
    mode.add_argument('--retained-close', type=Path, metavar='WASM_MANIFEST',
                      help='run independent GLSL and built WASM retained Close fixtures on stock guest Mesa')
    parser.add_argument('--hyprland', type=Path, help='private patched Hyprland executable')
    parser.add_argument('--hyprctl', type=Path, help='matching private hyprctl executable')
    parser.add_argument('--private-libs', type=Path, help='complete matching private runtime library directory')
    parser.add_argument('--worker-package', type=Path, help='built worker witness effect.json')
    parser.add_argument('--private-capture-timing', action='store_true',
                        help='use a private timing-patched host for paired Smoke diagnostics')
    parser.add_argument('--smoke-private-diagnostics', choices=('lifecycle', 'timing'),
                        help='enable lifecycle or timing diagnostics for regular paired Smoke Close only')
    parser.add_argument('--smoke-output-timing', action='store_true',
                        help='enable output timing for paired Smoke benchmark modes')
    parser.add_argument('--close-diagnostics', action='store_true',
                        help='enable existing synchronous close evidence in the Bubble guest')
    parser.add_argument('--smoke-pairs', type=int, default=8,
                        help='independent pairs for paired Smoke benchmarks (minimum 8)')
    parser.add_argument('--smoke-warmup', type=int, default=1,
                        help='warmup transitions per route and phase for paired Smoke')
    parser.add_argument('--smoke-resume-evidence', type=Path, metavar='HOST_EVIDENCE_DIR',
                        help='copy a previous paired Smoke evidence directory into the new guest')
    parser.add_argument('--smoke-max-new-pairs', type=int, metavar='N',
                        help='run at most N missing pairs in a paired Smoke benchmark')
    parser.add_argument('--smoke-duration-ms', type=int, metavar='MS',
                        help='override the regular paired Smoke phase duration (1–60000 ms)')
    parser.add_argument('--four-window-smoke', action='store_true',
                        help='run the four-owner Smoke witness in the private guest')
    parser.add_argument('--workspace-smoke', action='store_true',
                        help='run the Smoke workspace witness in the private guest')
    parser.add_argument('--workspace-probe', type=Path,
                        help='matching BUILD_TESTING workspace swipe probe')
    parser.add_argument('--paper-close', type=Path, help='Paper crumple Close package effect.json')
    parser.add_argument('--paper-move', type=Path, help='Paper Move package effect.json')
    parser.add_argument('--paper-resize', type=Path, help='Paper Resize package effect.json')
    parser.add_argument('--swarm-package', type=Path, help='ordinary Swarm package effect.json')
    parser.add_argument('--swarm-acceptance-probe', type=Path,
                        help='prebuilt native Swarm acceptance probe DSO')
    parser.add_argument('--smoke-package', type=Path, help='ordinary Smoke package effect.json')
    parser.add_argument('--bubble-package', type=Path, help='built Bubble package effect.json')
    args = parser.parse_args()
    if args.liquid_visual_only and not args.liquid_bench:
        parser.error('--liquid-visual-only requires --liquid-bench')
    if args.liquid_bench:
        if args.liquid_bench.name != 'effect.json' or not args.liquid_bench.is_file():
            parser.error('--liquid-bench must name an existing effect.json')
        if args.liquid_diagnostic_short:
            args.liquid_pairs, args.liquid_duration_ms = 1, 800
            args.liquid_warmup, args.liquid_min_samples = 0, 8
    private_host = args.worker_proof or args.bubble_wake or args.private_capture_timing
    host_inputs = (args.hyprland, args.hyprctl, args.private_libs)
    if private_host and not all(host_inputs):
        parser.error('private host requires --hyprland, --hyprctl and --private-libs')
    if args.worker_proof and not args.worker_package:
        parser.error('--worker-proof requires --worker-package')
    if not args.worker_proof and args.worker_package:
        parser.error('--worker-package requires --worker-proof')
    if not private_host and any(host_inputs):
        parser.error('private host inputs require --worker-proof, --bubble-wake or --private-capture-timing')
    if args.smoke_private_diagnostics and not args.smoke_close_pairs:
        parser.error('--smoke-private-diagnostics requires regular paired --smoke-close-pairs')
    if args.smoke_private_diagnostics and args.smoke_cold_pairs:
        parser.error('--smoke-private-diagnostics cannot be combined with cold Smoke pairs')
    if args.smoke_private_diagnostics and (
            args.smoke_resize_pairs or args.smoke_move_concurrency or args.smoke_cold_pairs
            or args.smoke_evidence or args.four_window_smoke or args.workspace_smoke
            or args.cube_pairs or args.cube_preflight or args.cube_coverage or args.swarm or args.swarm_case
            or args.swarm_acceptance or args.bubble or args.bubble_wake or args.worker_proof):
        parser.error('--smoke-private-diagnostics requires regular paired Close only')
    if args.private_capture_timing and not (args.smoke_resize_pairs or args.smoke_close_pairs or args.smoke_move_concurrency or args.smoke_cold_pairs):
        parser.error('--private-capture-timing requires a paired Smoke mode')
    if args.smoke_output_timing and not (args.smoke_resize_pairs or args.smoke_close_pairs
                                         or args.smoke_move_concurrency or args.smoke_cold_pairs):
        parser.error('--smoke-output-timing requires a paired Smoke mode')
    if args.smoke_duration_ms is not None:
        if not (args.smoke_resize_pairs or args.smoke_close_pairs or args.smoke_move_concurrency):
            parser.error('--smoke-duration-ms requires a regular paired Close, Resize or Move Smoke mode')
        if not 1 <= args.smoke_duration_ms <= 60000:
            parser.error('--smoke-duration-ms must be between 1 and 60000')
    if args.worker_proof and (args.four_window_smoke or args.workspace_smoke or args.close_diagnostics):
        parser.error('--worker-proof cannot be combined with other witnesses')
    swarm = args.swarm or bool(args.swarm_case)
    if args.paper:
        if not (args.paper_close and args.paper_move and args.paper_resize):
            parser.error('--paper requires --paper-close, --paper-move and --paper-resize')
        if args.paper != 'all' and not re.fullmatch(r'(0\.75|1|1\.25|1\.5):[01]', args.paper):
            parser.error('--paper must be all or SCALE:FADE with scale 0.75, 1, 1.25 or 1.5')
    cube = args.cube_pairs or args.cube_preflight or args.cube_coverage
    if (args.cube_coverage or args.lava_cutover) and not args.workspace_probe:
        parser.error('--workspace-probe is required for --cube-coverage or --lava-cutover')
    if args.workspace_smoke and not args.workspace_probe:
        parser.error('--workspace-probe is required for --workspace-smoke')
    smoke_pairs = args.smoke_resize_pairs or args.smoke_close_pairs or args.smoke_move_concurrency or args.smoke_cold_pairs
    smoke_guest = args.smoke_evidence or args.four_window_smoke or args.workspace_smoke or smoke_pairs
    guest_evidence = bool(args.retained_close or args.liquid_bench or args.paper or
                          args.swarm_acceptance or smoke_guest or args.bubble or args.bubble_wake or
                          args.worker_proof or args.cube_coverage or args.lava_cutover or args.rotation_pairs)
    try:
        resume_source = validate_smoke_resume(args)
    except ValueError as exc:
        parser.error(str(exc))
    if args.smoke_move_concurrency and args.smoke_pairs != 8:
        parser.error('--smoke-pairs must be 8 for --smoke-move-concurrency')
    if swarm and not args.swarm_package:
        parser.error('--swarm-package is required for Swarm workloads')
    if args.swarm_acceptance:
        if not args.swarm_package or not args.swarm_acceptance_probe:
            parser.error('--swarm-acceptance requires --swarm-package and --swarm-acceptance-probe')
        if args.swarm_package.name != 'effect.json' or not args.swarm_package.is_file():
            parser.error('--swarm-package must name an existing effect.json')
        if not args.swarm_acceptance_probe.is_file():
            parser.error('--swarm-acceptance-probe must name an existing file')
        if not args.plugin.is_file():
            parser.error('--plugin must name an existing file')
        if args.four_window_smoke or args.workspace_smoke or args.close_diagnostics:
            parser.error('--swarm-acceptance cannot be combined with other witnesses')
    elif args.swarm_acceptance_probe:
        parser.error('--swarm-acceptance-probe requires --swarm-acceptance')
    if smoke_guest and not args.smoke_package:
        parser.error('--smoke-package is required for Smoke evidence')
    if (args.bubble or args.bubble_wake) and not args.bubble_package:
        parser.error('--bubble-package is required for Bubble evidence')
    if args.bubble and (args.four_window_smoke or args.workspace_smoke):
        parser.error('--bubble cannot be combined with Smoke witnesses')
    if args.bubble_wake and (args.four_window_smoke or args.workspace_smoke or args.close_diagnostics):
        parser.error('--bubble-wake cannot be combined with other witnesses')
    if args.close_diagnostics and not args.bubble:
        parser.error('--close-diagnostics requires --bubble')
    if args.retained_close and (args.retained_close.name != 'effect.json' or
            not args.retained_close.is_file() or not (args.retained_close.parent / 'simulation.wasm').is_file()):
        parser.error('--retained-close requires the built retained-close-lifecycle effect.json')
    if args.timeout <= 0:
        parser.error('--timeout must be positive')
    modules = args.modules.resolve(strict=True)
    kernel = (modules / 'vmlinuz').resolve(strict=True)
    plugin = args.plugin.resolve(strict=True)
    output = Path(tempfile.mkdtemp(prefix='hyprimate-hypr-vkms-vm-', dir='/var/tmp'))
    print(f'Private evidence directory: {output}', flush=True)
    stage, init = output / 'runtime', output / 'initramfs-root'
    stage.mkdir(mode=0o700)
    init.mkdir(mode=0o700)

    def copy(source, destination=None):
        source = Path(source)
        destination = stage / str(destination or source).lstrip('/')
        destination.parent.mkdir(parents=True, exist_ok=True)
        if not destination.exists():
            shutil.copy2(source.resolve(strict=True), destination)

    def executable(source, destination=None, library_path=None):
        copy(source, destination)
        env = os.environ.copy()
        if private_host:
            env['LD_LIBRARY_PATH'] = str(args.private_libs.resolve(strict=True))
        if library_path:
            env['LD_LIBRARY_PATH'] = str(library_path)
        deps = run(['ldd', source], capture_output=True, text=True, env=env).stdout
        if 'not found' in deps:
            raise RuntimeError(f'missing dependency for {source}: {deps}')
        if library_path:
            match = re.search(r'^\s*hyprimate\.so\s+=>\s+(\S+)', deps, re.MULTILINE)
            if not match or Path(match.group(1)).resolve() != plugin:
                raise RuntimeError('probe must link to the supplied hyprimate.so')
        for path in re.findall(r'(?<!\S)(/[^\s]+)\s+\(0x[0-9a-fA-F]+\)', deps):
            if library_path and Path(path).resolve() == plugin:
                continue
            copy(path, '/usr/lib/' + Path(path).name if not path.startswith('/usr/') else None)
            if private_host and path.startswith('/nix/store/'):
                copy(path)
        if private_host:
            headers = run(['readelf', '-l', source], capture_output=True, text=True).stdout
            interpreter = re.search(r'Requesting program interpreter: ([^]]+)', headers)
            if interpreter and interpreter.group(1).startswith('/nix/store/'):
                copy(interpreter.group(1))

    for binary in ('hyprctl', 'Hyprland', 'weston-simple-shm', 'bash', 'cat', 'sleep', 'jq', 'awk', 'nm'):
        source = (getattr(args, binary.lower()) if private_host and binary in ('Hyprland', 'hyprctl')
                  else Path('/usr/bin') / binary)
        executable(source, '/usr/bin/' + binary)
    if private_host:
        libs = args.private_libs.resolve(strict=True)
        if not libs.is_dir():
            parser.error('--private-libs must be a directory')
        shutil.copytree(libs, stage / 'private-lib', symlinks=False)
        for library in libs.rglob('*.so*'):
            if library.is_file() and not library.is_symlink():
                executable(library, '/private-lib/' + str(library.relative_to(libs)))
    if args.private_capture_timing:
        (stage / 'private-capture-timing').touch()
    if args.worker_proof:
        package = args.worker_package.resolve(strict=True)
        if package.name != 'effect.json':
            parser.error('--worker-package must name effect.json')
        for name in ('effect.json', 'witness.wasm', 'foreground.frag', 'marker.vert', 'marker.frag'):
            if not (package.parent / name).is_file():
                parser.error(f'missing worker fixture asset: {name}')
        shutil.copytree(package.parent, stage / 'artifacts/worker')
        (stage / 'worker-proof').write_text('hyprimate-worker-vkms-v1\n')
        copy(HERE / 'private_vkms_worker_guest.py', '/private_vkms_worker_guest.py')
    if smoke_pairs or args.liquid_bench or args.rotation_pairs:
        executable('/usr/bin/ps')
    executable(plugin, '/artifacts/hyprimate.so')
    if args.swarm_acceptance:
        probe = args.swarm_acceptance_probe.resolve(strict=True)
        executable(probe, '/artifacts/swarm-native-pass-probe.so', plugin.parent)
    for library in ('/usr/lib/libEGL_mesa.so.0', '/usr/lib/gbm/dri_gbm.so',
                    '/usr/lib/dri/kms_swrast_dri.so', '/usr/lib/dri/swrast_dri.so',
                    '/usr/lib/dri/vkms_dri.so', *map(str, Path('/usr/lib').glob('libgallium-*.so'))):
        executable(library)
    copy('/usr/lib64/ld-linux-x86-64.so.2', '/usr/lib/ld-linux-x86-64.so.2')
    copy('/usr/share/glvnd/egl_vendor.d/50_mesa.json')
    shutil.copytree('/usr/share/xkeyboard-config-2', stage / 'usr/share/X11/xkb')
    shutil.copytree(ROOT / 'examples/shaders/diffusion', stage / 'artifacts/diffusion')
    if cube:
        shutil.copytree(ROOT / 'examples/shaders/cube', stage / 'artifacts/cube')
        (stage / 'cube-mode').write_text('preflight\n' if args.cube_preflight else 'pairs\n')
        (stage / 'cube-variant').write_text(args.cube_variant + '\n')
    if args.cube_coverage:
        copy(HERE / 'private_vkms_cube_guest.py', '/private_vkms_cube_guest.py')
        copy(args.workspace_probe, '/artifacts/workspace-swipe-probe.so')
    if args.lava_cutover:
        shutil.copytree(ROOT / 'examples/shaders/lava', stage / 'artifacts/lava')
        (stage / 'lava-mode').write_text('cutover\n')
        copy(HERE / 'private_vkms_lava_guest.py', '/private_vkms_lava_guest.py')
        copy(args.workspace_probe, '/artifacts/workspace-swipe-probe.so')
    if args.rotation_pairs:
        shutil.copytree(ROOT / 'examples/shaders/rotation', stage / 'artifacts/rotation')
        (stage / 'rotation-pairs').write_text('8\n')
        copy(HERE / 'private_vkms_rotation_guest.py', '/private_vkms_rotation_guest.py')
    if swarm:
        package = args.swarm_package.resolve(strict=True)
        shutil.copytree(package.parent, stage / 'artifacts/swarm')
        (stage / 'swarm-mode').write_text((args.swarm_case or 'all') + '\n')
        copy(HERE / 'private_vkms_swarm_guest.py', '/private_vkms_swarm_guest.py')
    if args.liquid_bench:
        shutil.copytree(args.liquid_bench.resolve(strict=True).parent, stage / 'artifacts/liquid')
        (stage / 'liquid-mode').write_text(json.dumps({
            'pairs': args.liquid_pairs, 'duration_ms': args.liquid_duration_ms,
            'warmup': args.liquid_warmup, 'min_samples': args.liquid_min_samples,
            'diagnostic_short': args.liquid_diagnostic_short,
            'visual_only': args.liquid_visual_only,
            'phase': args.liquid_phase}))
        copy(HERE / 'private_vkms_liquid_guest.py', '/private_vkms_liquid_guest.py')
    if args.paper:
        for name, source in (('close', args.paper_close), ('move', args.paper_move),
                             ('resize', args.paper_resize)):
            source = source.resolve(strict=True)
            if source.name != 'effect.json':
                parser.error('Paper packages must name effect.json')
            shutil.copytree(source.parent, stage / 'artifacts/paper' / name)
        (stage / 'paper-mode').write_text(args.paper + '\n')
        copy(HERE / 'private_vkms_paper_guest.py', '/private_vkms_paper_guest.py')
    if args.swarm_acceptance:
        # PID 1 uses the Swarm marker to mount writable evidence and staged fonts.
        (stage / 'swarm-mode').write_text('acceptance\n')
        shutil.copytree(args.swarm_package.resolve(strict=True).parent, stage / 'artifacts/swarm')
        copy(HERE / 'private_vkms_swarm_acceptance_guest.py', '/private_vkms_swarm_acceptance_guest.py')
    if args.bubble:
        package = args.bubble_package.resolve(strict=True)
        shutil.copytree(package.parent, stage / 'artifacts/bubble')
        (stage / 'bubble-manifest').write_text(package.name + '\n')
        if args.close_diagnostics:
            (stage / 'close-diagnostics').touch()
        copy(HERE / 'private_vkms_bubble_guest.py', '/private_vkms_bubble_guest.py')
    if args.bubble_wake:
        package = args.bubble_package.resolve(strict=True)
        if package.name != 'effect.json':
            parser.error('--bubble-package must name effect.json')
        shutil.copytree(package.parent, stage / 'artifacts/bubble')
        (stage / 'bubble-manifest').write_text(package.name + '\n')
        copy(HERE / 'private_vkms_bubble_wake_guest.py', '/private_vkms_bubble_wake_guest.py')
    if args.retained_close:
        directory = stage / 'artifacts/retained-close'
        shutil.copytree(HERE / 'fixtures/retained-close-glsl', directory / 'glsl')
        shutil.copytree(args.retained_close.resolve(strict=True).parent, directory / 'wasm')
        (stage / 'retained-close').touch()
        copy(HERE / 'private_vkms_retained_close_guest.py', '/private_vkms_retained_close_guest.py')
    if smoke_guest:
        package = args.smoke_package.resolve(strict=True)
        shutil.copytree(package.parent, stage / 'artifacts/smoke')
        (stage / 'smoke-manifest').write_text(package.name + '\n')
        copy(HERE / 'private_vkms_smoke_guest.py', '/private_vkms_smoke_guest.py')
        if args.workspace_smoke:
            copy(args.workspace_probe, '/artifacts/workspace-swipe-probe.so')
        (stage / 'smoke-witnesses').write_text(json.dumps({
            'four_window': args.four_window_smoke,
            'workspace': args.workspace_smoke,
            'cold_pairs': args.smoke_cold_pairs,
            'close_pairs': args.smoke_close_pairs,
            'resize_pairs': args.smoke_resize_pairs,
            'move_concurrency': args.smoke_move_concurrency,
            'output_timing': args.smoke_output_timing,
            'private_diagnostics': args.smoke_private_diagnostics,
            'resume': resume_source is not None,
            'max_new_pairs': args.smoke_max_new_pairs,
            'duration_ms': args.smoke_duration_ms}))
        if smoke_pairs:
            (stage / 'smoke-pairs').write_text(str(args.smoke_pairs) + '\n')
            (stage / 'smoke-warmup').write_text(str(args.smoke_warmup) + '\n')
    if guest_evidence or swarm:
        # Include the session's subprocess entry points as well as Python imports;
        # construction_evidence starts both by filename, not through imports.
        pending = (['retained_close_recenter_witness', 'paper_scene', 'burn_evidence'] if args.retained_close else
                   ['lava_cutover_evidence', 'paper_scene', 'burn_evidence'] if args.lava_cutover else
                   ['workspace_package_bench', 'paper_scene', 'burn_evidence'] if args.rotation_pairs else
                   ['window_package_bench', 'paper_scene', 'burn_evidence'] if args.liquid_bench else
                   ['paper_close_package_evidence', 'paper_scene', 'burn_evidence'] if args.paper else
                   ['first_export_continuation_evidence', 'paper_scene', 'burn_evidence'] if args.worker_proof or args.bubble_wake else
                   ['bubble_package_evidence', 'paper_scene', 'burn_evidence'] if args.bubble else
                   ['cube_coverage_evidence', 'workspace_swipe_evidence', 'paper_scene',
                    'burn_evidence'] if args.cube_coverage else
                   ['swarm_acceptance_evidence', 'paper_scene', 'burn_evidence'] if args.swarm_acceptance else
                   ['swarm_open_evidence', 'swarm_close_evidence', 'swarm_move_evidence',
                    'swarm_resize_evidence', 'paper_scene'] if swarm else
                   ['smoke_native_evidence', 'concurrent_window_evidence', 'paper_scene',
                    'smoke_package_bench'] if smoke_pairs else
                   ['smoke_native_evidence', 'concurrent_window_evidence', 'paper_scene'])
        if args.smoke_cold_pairs:
            pending.append('smoke_cold_bench')
        if args.four_window_smoke:
            pending.append('smoke_four_window_evidence')
        if args.workspace_smoke:
            pending.append('smoke_workspace_evidence')
        seen = set()
        while pending:
            name = pending.pop()
            source = HERE / (name + '.py')
            if name in seen or not source.is_file():
                continue
            seen.add(name)
            copy(source, '/project/tests/nested/' + source.name)
            for node in ast.walk(ast.parse(source.read_text())):
                if isinstance(node, ast.Import):
                    pending.extend(alias.name.split('.')[0] for alias in node.names)
                elif isinstance(node, ast.ImportFrom) and node.module:
                    pending.append(node.module.split('.')[0])
        copy(HERE / 'hyprland.lua', '/project/tests/nested/hyprland.lua')
        for binary in ('python', 'grim'):
            executable(Path('/usr/bin') / binary)
        stdlib = Path(sysconfig.get_path('stdlib'))
        target = stage / str(stdlib).lstrip('/')
        shutil.copytree(stdlib, target, ignore=shutil.ignore_patterns(
            'site-packages', '__pycache__', 'test', 'tests', 'idlelib', 'tkinter', 'turtledemo',
            'ensurepip', 'venv'))
        site = stdlib / 'site-packages'
        for name in ('gi', 'cairo', 'PIL', 'numpy', 'numpy.libs'):
            if (site / name).exists():
                shutil.copytree(site / name, target / 'site-packages' / name,
                                ignore=shutil.ignore_patterns('__pycache__', 'tests', 'test'))
        for library in list(stdlib.joinpath('lib-dynload').glob('*.so')) + [
                p for name in ('gi', 'cairo', 'PIL', 'numpy', 'numpy.libs')
                if (site / name).exists() for p in (site / name).rglob('*.so')]:
            deps = sp.run(['ldd', str(library)], capture_output=True, text=True).stdout
            for path in re.findall(r'(?<!\S)(/[^\s]+)\s+\(0x[0-9a-fA-F]+\)', deps):
                if path.startswith('/usr/lib/') and '/site-packages/' not in path:
                    copy(path)
        for library in ('libgtk-3.so.0', 'libgtk-layer-shell.so.0'):
            executable('/usr/lib/' + library)
        for name in ('Atk-1.0', 'GLib-2.0', 'GLibUnix-2.0', 'GObject-2.0', 'Gio-2.0', 'GioUnix-2.0', 'GModule-2.0',
                     'Gdk-3.0', 'GdkPixbuf-2.0', 'Gtk-3.0', 'GtkLayerShell-0.1',
                     'Pango-1.0', 'PangoCairo-1.0', 'PangoFT2-1.0', 'HarfBuzz-0.0',
                     'cairo-1.0', 'fontconfig-2.0', 'freetype2-2.0', 'xlib-2.0'):
            copy('/usr/lib/girepository-1.0/' + name + '.typelib')
        for path in ('/etc/fonts', '/usr/share/fontconfig', '/usr/share/fonts/cantarell',
                     '/usr/share/glib-2.0/schemas', '/usr/lib/gtk-3.0'):
            shutil.copytree(path, stage / path.lstrip('/'), symlinks=True)
        for library in (stage / 'usr/lib/gtk-3.0').rglob('*.so'):
            original = Path('/') / library.relative_to(stage)
            executable(original)
        if args.workspace_smoke or args.cube_coverage:
            for binary in ('kitty', 'kitten', 'objdump'):
                executable(Path('/usr/bin') / binary)
            kitty = Path('/usr/lib/kitty')
            shutil.copytree(kitty, stage / 'usr/lib/kitty',
                            ignore=shutil.ignore_patterns('__pycache__'))
            for library in kitty.rglob('*.so'):
                executable(library)
            fonts = Path('/usr/share/fonts')
            for font_dir in fonts.iterdir():
                destination = stage / str(font_dir).lstrip('/')
                if font_dir.is_dir() and not destination.exists():
                    shutil.copytree(font_dir, destination, symlinks=True)
        evidence_output = seed_smoke_resume(resume_source, output)
    if guest_evidence:
        guest_script = ('private_vkms_retained_close_guest.py' if args.retained_close else
                        'private_vkms_lava_guest.py' if args.lava_cutover else
                        'private_vkms_rotation_guest.py' if args.rotation_pairs else
                        'private_vkms_cube_guest.py' if args.cube_coverage else
                        'private_vkms_liquid_guest.py' if args.liquid_bench else
                        'private_vkms_paper_guest.py' if args.paper else
                        'private_vkms_swarm_acceptance_guest.py' if args.swarm_acceptance else
                        'private_vkms_worker_guest.py' if args.worker_proof else
                        'private_vkms_bubble_wake_guest.py' if args.bubble_wake else
                        'private_vkms_bubble_guest.py' if args.bubble else 'private_vkms_smoke_guest.py')
        (stage / 'smoke.sh').write_text(
            smoke_guest_script(guest_script, args.smoke_private_diagnostics))
    else:
        script = ('private_vkms_swarm_guest.sh' if swarm else
                  'private_vkms_cube_pairs.sh' if cube else 'private_vkms_hypr_smoke.sh')
        copy(HERE / script, '/smoke.sh')
    (stage / 'hyprland.lua').write_text('''hl.monitor({output="",mode="preferred",position="auto",scale=1})
    hl.config({debug={disable_logs=false},cursor={invisible=true},general={border_size=0},
      decoration={rounding=0,shadow={enabled=false},blur={enabled=false}},
      animations={enabled=true},misc={disable_hyprland_logo=true,force_default_wallpaper=0}})
    hl.animation({leaf="windowsIn",enabled=true,speed=4.1,bezier="default"})
''')
    run(['gcc', '-static', '-O2', '-Wall', '-Wextra', HERE / 'private_vkms_hypr_guest.c', '-o', init / 'init'],
        env=os.environ | {'TMPDIR': str(output)})
    for name, relative in {
        'netfs': 'kernel/fs/netfs/netfs.ko.zst', '9pnet': 'kernel/net/9p/9pnet.ko.zst',
        '9pnet_virtio': 'kernel/net/9p/9pnet_virtio.ko.zst', '9p': 'kernel/fs/9p/9p.ko.zst',
        'vkms': 'kernel/drivers/gpu/drm/vkms/vkms.ko.zst',
    }.items():
        with (init / (name + '.ko')).open('wb') as target:
            run(['zstd', '-q', '-d', '-c', modules / relative], stdout=target)
    image = output / 'initramfs.cpio'
    with image.open('wb') as target:
        files = run(['find', '.', '-print0'], cwd=init, stdout=sp.PIPE).stdout
        run(['cpio', '--null', '-o', '--format=newc', '--quiet'], cwd=init, input=files, stdout=target)
    command = ['qemu-system-x86_64', '-no-user-config', '-nodefaults', '-machine', 'q35,accel=kvm',
               '-cpu', 'host', '-m', '2048', '-smp', '4', '-nic', 'none', '-display', 'none',
               '-monitor', 'none', '-serial', 'stdio', '-no-reboot',
               '-virtfs', f'local,path={stage},mount_tag=runtime,security_model=none,readonly=on',
               '-kernel', str(kernel), '-initrd', str(image),
               '-append', 'console=ttyS0 rdinit=/init quiet panic=1']
    if guest_evidence or swarm:
        command[command.index('-kernel'):command.index('-kernel')] = [
            '-virtfs', f'local,path={evidence_output},mount_tag=evidence,security_model=none']
        def sha256(path):
            with path.open('rb') as stream:
                return hashlib.file_digest(stream, 'sha256').hexdigest()
        kind = 'retained-close' if args.retained_close else 'rotation' if args.rotation_pairs else 'lava' if args.lava_cutover else 'cube' if args.cube_coverage else 'liquid' if args.liquid_bench else 'paper' if args.paper else 'worker' if args.worker_proof else 'bubble' if args.bubble or args.bubble_wake else 'swarm' if swarm or args.swarm_acceptance else 'smoke'
        guest_name = ('retained_close' if args.retained_close else 'swarm_acceptance' if args.swarm_acceptance
                      else 'bubble_wake' if args.bubble_wake else kind)
        sources = [stage / 'artifacts/hyprimate.so', stage / f'private_vkms_{guest_name}_guest.py',
                   stage / 'smoke.sh', *sorted((stage / f'artifacts/{kind}').rglob('*')),
                   *sorted((stage / 'project/tests/nested').glob('*.py'))]
        if args.swarm_acceptance:
            sources.append(stage / 'artifacts/swarm-native-pass-probe.so')
        if args.lava_cutover:
            sources.append(stage / 'artifacts/workspace-swipe-probe.so')
        if args.liquid_bench:
            sources.append(stage / 'liquid-mode')
        if args.rotation_pairs:
            sources.append(stage / 'rotation-pairs')
        if smoke_pairs:
            sources.extend(stage / name for name in ('smoke-pairs', 'smoke-warmup', 'smoke-witnesses'))
        if args.private_capture_timing:
            sources.append(stage / 'private-capture-timing')
        if private_host:
            sources.extend([stage / 'usr/bin/Hyprland', stage / 'usr/bin/hyprctl',
                            *sorted((stage / 'private-lib').rglob('*'))])
        paired_smoke = 'private KVM guest paired Smoke diagnostics; verified DRM device/software GLES 3.0 path, not physical-display or hardware performance evidence'
        provenance = {'scope': (paired_smoke if smoke_pairs else
                                'private KVM guest, Mesa software GLES 3.0 and vkms; not hardware evidence'),
                      'private_capture_timing': args.private_capture_timing,
                      'kernel_sha256': sha256(kernel), 'qemu_argv': command,
                      'staged_sha256': {str(p.relative_to(stage)): sha256(p) for p in sources if p.is_file()}}
        (evidence_output / 'provenance.json').write_text(json.dumps(provenance, indent=2) + '\n')
    if cube:
        def digest_file(path):
            with path.open('rb') as stream:
                return hashlib.file_digest(stream, 'sha256').hexdigest()
        registration = {
            'scope': 'private KVM guest, Mesa llvmpipe and vkms; not physical retirement evidence',
            'attribution': 'output-wide timestamped cadence during style draws, not exact-image commits',
            'plugin_source': str(plugin), 'plugin_sha256': digest_file(stage / 'artifacts/hyprimate.so'),
            'kernel_sha256': digest_file(kernel),
            'fixture_sha256': {p.name: digest_file(p) for p in sorted((stage / 'artifacts/cube').iterdir()) if p.is_file()},
            'guest_script_sha256': digest_file(stage / 'smoke.sh'),
            'guest_config_sha256': digest_file(stage / 'hyprland.lua'),
            'qemu_argv': command,
            'mode': 'preflight' if args.cube_preflight else 'coverage' if args.cube_coverage else 'pairs',
            'variant': args.cube_variant,
            'pairs': 1 if args.cube_preflight else 8, 'warmup_legs': 2, 'measured_legs': 4,
            'schedule': ('one native and one package preflight' if args.cube_preflight else
                         'interleaved control A/B and native/package pairs, reversed each pair'),
            'scene': 'two weston-simple-shm clients, one per workspace; 1024x768 scale 1 fixed vkms 60.004 Hz',
            'workload': (f'Cube {args.cube_variant}, linear 1400ms, tilt -20 degrees; deterministic, no seed'
                         if not args.cube_coverage else
                         'Cube queued-turn, HDR-requested and gesture coverage, both variants'),
            'minimum_samples': 100, 'control_gate': 'CV <= 0.10 and median drift < 0.03',
            'comparison': 'exact paired sign-order >=95% interval; two-sided 3% margin',
            'memory': 'guest compositor smaps_rollup RSS/PSS sampled every 0.5 s; peaks are sampled',
            'interference': 'host scheduler and other jobs are uncontrolled; QEMU software rendering',
        }
        (output / 'preregistration.json').write_text(json.dumps(registration, indent=2) + '\n')
    log = output / 'serial.log'
    try:
        if cube:
            print('Starting private vkms Cube measurements; other host workloads may interfere.', flush=True)
        proc = sp.run(command, stdin=sp.DEVNULL, stdout=sp.PIPE, stderr=sp.STDOUT, timeout=args.timeout)
        text = proc.stdout.decode(errors='replace')
    except sp.TimeoutExpired as error:
        text = (error.stdout or b'').decode(errors='replace')
        log.write_text(text)
        if cube and not args.cube_coverage:
            from private_vkms_cube_report import report
            try:
                report(output, stage, kernel, command, -1, text)
            except RuntimeError:
                pass  # The partial result is deliberately inconclusive on timeout.
        raise RuntimeError(f'guest timed out; serial log: {log}') from error
    log.write_text(text)
    if args.liquid_bench:
        marker = ('HYPR_LIQUID_VISUAL_COMPLETE' if args.liquid_visual_only
                  else 'HYPR_LIQUID_BENCH_COMPLETE')
        result = ('liquid-visual/observations.json' if args.liquid_visual_only
                  else 'liquid-bench/summary.json')
        if proc.returncode or 'HYPR_GUEST_EXIT 0' not in text or marker not in text:
            raise RuntimeError(f'Liquid workload failed; evidence: {evidence_output}; serial log: {log}')
        if not (evidence_output / result).is_file():
            raise RuntimeError(f'Liquid result missing: {evidence_output / result}')
        print(f'Private Liquid evidence: {evidence_output / result}')
        return
    if args.worker_proof:
        if proc.returncode or 'HYPR_GUEST_EXIT 0' not in text or 'HYPR_WORKER_PROOF_COMPLETE' not in text:
            raise RuntimeError(f'worker proof failed; evidence: {evidence_output}; serial log: {log}')
        print(f'Private worker proof receipts: {evidence_output}')
        return
    if args.bubble_wake:
        if proc.returncode or 'HYPR_GUEST_EXIT 0' not in text or 'HYPRPRIMATE_WAKE_COMPLETE' not in text:
            raise RuntimeError(f'Bubble wake witness failed; evidence: {evidence_output}; serial log: {log}')
        print(f'Private Bubble wake receipts: {evidence_output}')
        return
    if args.paper:
        if proc.returncode or 'HYPR_GUEST_EXIT 0' not in text or 'HYPR_PAPER_COMPLETE' not in text:
            raise RuntimeError(f'Paper workload failed; evidence: {evidence_output}; serial log: {log}')
        print(f'Private Paper evidence: {evidence_output}')
        return
    if args.swarm_acceptance:
        if proc.returncode or 'HYPR_GUEST_EXIT 0' not in text or 'HYPR_SWARM_ACCEPTANCE_COMPLETE' not in text:
            raise RuntimeError(f'Swarm acceptance failed; evidence: {evidence_output}; serial log: {log}')
        print(f'Private Swarm acceptance evidence: {evidence_output / "swarm-acceptance"}')
        return
    if swarm:
        from PIL import Image, ImageDraw
        for folder in sorted(p for p in evidence_output.iterdir() if p.is_dir()):
            images = sorted(folder.glob('*.png'))
            if not images:
                continue
            width, height = 320, 240
            sheet = Image.new('RGB', (width * 3, (height + 24) * ((len(images) + 2) // 3)), 'white')
            draw = ImageDraw.Draw(sheet)
            for index, path in enumerate(images):
                with Image.open(path) as image:
                    image.thumbnail((width, height))
                    x, y = index % 3 * width, index // 3 * (height + 24)
                    sheet.paste(image.convert('RGB'), (x, y))
                draw.text((x + 2, y + height + 2), path.stem, fill='black')
            sheet.save(folder / 'contact-sheet.png')
    if args.rotation_pairs:
        if proc.returncode or 'HYPR_ROTATION_COMPLETE' not in text or 'HYPR_GUEST_EXIT 0' not in text:
            raise RuntimeError(f'Rotation guest pairs failed; evidence: {evidence_output}; serial log: {log}')
        print(f'Private Rotation guest evidence: {evidence_output / "summary.json"}')
        return
    if args.lava_cutover:
        if (proc.returncode or 'HYPR_LAVA_CUTOVER_COMPLETE' not in text
                or 'HYPR_GUEST_EXIT 0' not in text):
            raise RuntimeError(f'Lava cutover checks failed; evidence: {evidence_output}; serial log: {log}')
        print(f'Private Lava cutover evidence: {evidence_output / "observations.json"}')
        return
    if args.cube_coverage:
        if proc.returncode or 'HYPR_CUBE_COVERAGE_COMPLETE' not in text or 'HYPR_GUEST_EXIT 0' not in text:
            raise RuntimeError(f'Cube coverage failed; evidence: {evidence_output}; serial log: {log}')
        print(f'Private Cube coverage evidence: {evidence_output / "summary.json"}')
        return
    if cube:
        from private_vkms_cube_report import report
        report(output, stage, kernel, command, proc.returncode, text)
        return
    if swarm:
        if proc.returncode or 'HYPR_GUEST_EXIT 0' not in text or 'HYPR_SWARM_COMPLETE' not in text:
            raise RuntimeError(f'Swarm workload failed; evidence: {evidence_output}; serial log: {log}')
        print(f'Private Swarm captures: {evidence_output}')
        return
    if smoke_guest:
        if proc.returncode or 'HYPR_GUEST_EXIT 0' not in text or 'HYPR_SMOKE_EVIDENCE_COMPLETE' not in text:
            raise RuntimeError(f'Smoke workload failed; evidence: {evidence_output}; serial log: {log}')
        print(f'Private Smoke captures: {evidence_output}')
        return
    if args.retained_close:
        if proc.returncode or 'HYPR_GUEST_EXIT 0' not in text or 'HYPR_RETAINED_CLOSE_COMPLETE' not in text:
            raise RuntimeError(f'Retained Close witness failed; evidence: {evidence_output}; serial log: {log}')
        if not all((evidence_output / case / 'observations.json').is_file() for case in ('glsl', 'wasm')):
            raise RuntimeError(f'Retained Close result missing: {evidence_output}')
        print(f'Private retained Close captures: {evidence_output}')
        return
    if args.bubble:
        if proc.returncode or 'HYPR_GUEST_EXIT 0' not in text or 'HYPRPRIMATE_EVIDENCE_COMPLETE' not in text:
            raise RuntimeError(f'Bubble workload failed; evidence: {evidence_output}; serial log: {log}')
        print(f'Private Bubble captures: {evidence_output}')
        return
    match = re.search(r'^HYPR_PROFILE (\{[^\r\n]*\})', text, re.MULTILINE)
    if proc.returncode or 'HYPR_GUEST_EXIT 0' not in text or 'HYPR_SMOKE_COMPLETE' not in text or not match:
        raise RuntimeError(f'virtual compositor smoke failed (QEMU status {proc.returncode}); serial log: {log}')
    profile = json.loads(match.group(1))
    (output / 'profile.json').write_text(json.dumps(profile, indent=2) + '\n')
    rows = [row for row in profile.get('styles', []) if row.get('domain') == 'window'
            and row.get('style') == 'shader' and row.get('operation') == 'shared'
            and row.get('drawn_frames', 0) > 0
            and row.get('presentation_events', 0) > row.get('untimestamped_presentation_events', 0)
            and row.get('presentation_intervals', {}).get('samples', 0) > 0
            and row.get('cpu', {}).get('draw', {}).get('thread_cpu', {}).get('samples', 0) > 0]
    if not rows:
        raise RuntimeError(f'no shader engine row with timestamped presentation intervals; serial log: {log}')
    if not re.search(r'Renderer: (?:llvmpipe|softpipe)', text, re.IGNORECASE) or 'DRM driver information: vkms' not in text:
        raise RuntimeError(f'guest vkms and Mesa software renderer were not verified; serial log: {log}')
    def digest(path):
        with path.open('rb') as stream:
            return hashlib.file_digest(stream, 'sha256').hexdigest()

    result = {'scope': 'private VM, Mesa software renderer and guest vkms; not hardware qualification',
              'attribution': 'output-wide presentation cadence while the shader style was drawn, not per-image scanout',
              'plugin_sha256': digest(stage / 'artifacts/hyprimate.so'),
              'kernel_sha256': digest(kernel),
              'fixture_sha256': {p.name: digest(p) for p in sorted((stage / 'artifacts/diffusion').iterdir()) if p.is_file()},
              'profile': profile, 'qualifying_rows': rows, 'qemu_argv': command}
    (output / 'result.json').write_text(json.dumps(result, indent=2) + '\n')
    print(f'Virtual scripted effect has timestamped presentation intervals: {output / "result.json"}')


if __name__ == '__main__':
    main()

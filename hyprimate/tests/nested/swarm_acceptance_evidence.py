#!/usr/bin/env python3
"""Run the private-pass Swarm acceptance probe without changing the host session."""
import argparse
import json
from pathlib import Path
import re
import subprocess as sp
import sys
import time
from unittest.mock import patch

import compute_evidence as evidence


TIMEOUT_SECONDS = 180


def run_probe(session, probe, package, output, backend):
    version = json.loads(session.hc('-j', 'version'))
    tag = str(version.get('tag', version.get('version', '')))
    if not re.fullmatch(r'v?0\.57\.2', tag) or version.get('dirty', False):
        raise RuntimeError(f'private compositor is not clean Hyprland 0.57.2: {version!r}')
    evidence.save(output / 'hyprland-version.json', version)
    observations = output / 'probe' / 'observations.json'
    observations.parent.mkdir()
    loaded = False
    try:
        session.hc('plugin', 'load', str(probe))
        loaded = True
        session.hc('eval', 'hl.config({plugin={hyprimate={window={enabled=false,'
                   'movement={enabled=false}},workspace={enabled=false}}}});'
                   'hl.animation({leaf="windowsIn",enabled=false});'
                   'hl.animation({leaf="windowsMove",enabled=false})')
        errors = session.hc('configerrors')
        if errors.strip():
            raise RuntimeError(f'private configuration errors: {errors}')
        trigger = session.open('swarm-acceptance-trigger')
        session.move(trigger, 100, 100)
        evidence.until(lambda: (item := session.lookup('swarm-acceptance-trigger')) and
                       tuple(item['at']) == (100, 100), session.hypr)
        arguments = ','.join(json.dumps(str(value), ensure_ascii=False)
                             for value in (package, observations.parent, backend))
        session.hc('eval', f'assert(hl.plugin.swarm_acceptance.run({arguments}));'
                   'assert(hl.dispatch(hl.dsp.window.move({x=1,y=0,relative=true,'
                   'window="address:' + trigger['address'] + '"})).ok)')
        deadline = time.monotonic() + TIMEOUT_SECONDS
        last_error = None
        while time.monotonic() < deadline:
            if session.hypr.poll() is not None:
                raise RuntimeError('private Hyprland exited before probe completion')
            if observations.exists():
                try:
                    result = json.loads(observations.read_text())
                    if not isinstance(result, dict) or type(result.get('pass')) is not bool:
                        raise ValueError('probe output requires a boolean pass field')
                    if result['pass'] and result.get('complete') is not True:
                        raise RuntimeError('probe claimed success without complete qualification')
                    return {'hyprland_version': version, 'probe': result,
                            'probe_observations': str(observations.relative_to(output))}
                except (OSError, json.JSONDecodeError, ValueError) as error:
                    last_error = str(error)
            time.sleep(.1)
        raise RuntimeError(f'probe did not produce complete observations within {TIMEOUT_SECONDS}s: {last_error}')
    finally:
        if loaded and session.hypr.poll() is None:
            session.hc('plugin', 'unload', str(probe))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('output', type=Path, help='new directory for logs, metrics and captures')
    parser.add_argument('--plugin', type=Path, required=True, help='stock-built hyprimate.so')
    parser.add_argument('--probe', type=Path, required=True, help='swarm-native-pass-probe.so')
    parser.add_argument('--package', type=Path, required=True, help='staged Swarm effect.json')
    parser.add_argument('--render-node', type=Path,
                        help='override the active compositor GPU DRM render node')
    parser.add_argument('--backend', choices=('nvidia', 'mesa'), required=True)
    parser.add_argument('--require-es30', action='store_true', help='require Mesa software GLES 3.0')
    parser.add_argument('--runtime-root', type=Path, default=Path('/var/tmp'))
    args = parser.parse_args()
    if args.require_es30 != (args.backend == 'mesa'):
        parser.error('Mesa requires --require-es30; NVIDIA must not use it')
    plugin, probe, package = (path.resolve(strict=True) for path in
                              (args.plugin, args.probe, args.package))
    if args.backend == 'mesa':
        node = args.render_node.resolve(strict=True) if args.render_node is not None else None
    else:
        node = evidence.resolve_render_node(args.render_node)
    if node is not None and not node.is_char_device():
        parser.error('render-node must be a DRM character device')
    output = args.output.resolve()
    if output.exists():
        parser.error(f'evidence directory already exists: {output}')
    output.mkdir(parents=True)
    summary = {'pass': False, 'backend': args.backend, 'plugin': str(plugin),
               'probe': str(probe), 'package': str(package), 'render_node': str(node) if node else None}
    try:
        with patch.dict('os.environ', {'HYPRIMATE_SWARM_ACCEPTANCE_PROBE': '1'}):
            result = evidence.session_run(output / 'session', plugin, node, 'native',
                lambda session: run_probe(session, probe, package, output, args.backend),
                es30=args.require_es30, runtime_root=args.runtime_root.resolve(strict=True))
        summary['result'] = result
        summary['pass'] = result['probe']['pass'] is True
    except Exception as error:
        summary['error'] = f'{type(error).__name__}: {error}'
        if isinstance(error, sp.CalledProcessError):
            summary['command'] = [str(arg) for arg in error.cmd]
            summary['stdout'] = str(error.stdout)
            summary['stderr'] = str(error.stderr)
    evidence.save(output / 'summary.json', summary)
    print(f'Swarm acceptance {"passed" if summary["pass"] else "failed"}: {output}', flush=True)
    return 0 if summary['pass'] else 1


if __name__ == '__main__':
    sys.exit(main())

#!/usr/bin/env python3
"""Stage ordinary package inputs from the native Smoke shaders, without changing their math."""
import argparse
import json
import re
import sys
from pathlib import Path

parser = argparse.ArgumentParser()
parser.add_argument('output')
parser.add_argument('--pressure-iterations', type=int, choices=range(1, 23), default=22)
parser.add_argument('--capture-state', action='store_true')
args = parser.parse_args()
root = Path(__file__).resolve().parents[3]
out = Path(args.output)
out.mkdir(parents=True, exist_ok=True)
shaders = root / 'src/window/smoke/shaders'

# Each entry names a native uniform and its position in the guest's packed Project values.
fields = {
    'u_grid':'p00.xy', 'u_domain':'p00.zw', 'u_shift':'p01.xy', 'u_previous_domain':'p01.zw',
    'u_domain_scale':'p02.xy', 'u_resize_rate':'p02.zw', 'u_half':'p03.xy', 'u_carry':'p03.zw',
    'u_velocity':'p04.xy', 'u_lag':'p04.zw', 'u_position':'p05.xy', 'u_offset':'p05.zw',
    'u_body_half':'p06.xy', 'u_body_offset':'p06.zw', 'u_body_stretch':'p07.xy',
    'u_body_radius':'p07.z', 'u_mass':'p07.w', 'u_drag_motion':'p08.xyz', 'u_contraction':'p08.w',
    'u_settle':'p09.x', 'u_transit':'p09.y', 'u_order':'p09.z', 'u_attract':'p09.w',
    'u_head_velocity':'p10.xy', 'u_origin_uv':'p10.zw', 'u_edge_point':'p11.xy', 'u_edge_dir':'p11.zw',
    'u_dt':'p12.x', 'u_time':'p12.y', 'u_seed':'p12.z', 'u_smoke':'p12.w',
    'u_previous_smoke':'p13.x', 'u_presence':'p13.y', 'u_cohesion':'p13.z', 'u_dispersal':'p13.w',
    'u_turbulence':'p14.x', 'u_trail':'p14.y', 'u_trail_length':'p14.z', 'u_trail_thickness':'p14.w',
    'u_life':'p15.x', 'u_gather':'p15.y', 'u_fade':'p15.z', 'u_wind':'p15.w',
    'u_density':'p16.x', 'u_variation':'p16.y', 'u_tint':'p17', 'u_logical':'p20.zw',
}
common = (shaders / 'common.glsl').read_text()
for name in ('velocity', 'divergence', 'pressure', 'project', 'advect', 'dye', 'smoke'):
    text = (shaders / (name + '.frag')).read_text()
    text = text.replace('#include "common.glsl"', common)
    text = re.sub(r'^#version[^\n]*\n', '', text, flags=re.M)
    # The host declares parameters; preserve native sampler declarations and shader code.
    text = re.sub(r'^uniform\s+(?:float|vec[234])\s+[^;]+;[^\n]*', '', text, flags=re.M)
    # Match the native shader's default lowp sampler2D even in a highp lifecycle preamble.
    text = text.replace('uniform sampler2D ', 'uniform lowp sampler2D ')
    text = re.sub(r'^out vec4 frag;', 'layout(location = 0) out vec4 frag;', text, flags=re.M)
    if name in ('dye', 'smoke'):
        old = ('return texture(u_window, (u_source + clamp(luv, 0.0, 1.0) * u_size - u_tex_origin) / u_tex_size);'
               if name == 'dye' else
               'return texture(u_window, (u_source + luv * u_size - u_tex_origin) / u_tex_size);')
        assert old in text
        window_uv = 'clamp(luv, 0.0, 1.0)' if name == 'dye' else 'luv'
        text = text.replace(old, f'return hypr_sample_source(u_window, {window_uv});')
    if name == 'smoke':
        old = 'vec2 pixel = gl_FragCoord.xy + u_origin;\n    vec2 local = (pixel - u_source) / u_size;'
        assert old in text
        text = text.replace(old, 'vec2 local = hypr_physical_window_uv();')
        # The fully formed opening interior returns the source unchanged below.
        # Resolve it before sampling and shading the fluid that it cannot use.
        old = '''    bool opening = u_order < 0.0;
    vec4 solid = vec4(0.0);'''
        assert old in text
        text = text.replace(old, '''    bool opening = u_order < 0.0;
    if (opening && within && u_smoke <= 0.0) {
        frag = windowAt(local);
        return;
    }
    vec4 solid = vec4(0.0);''')
        old = '''        if (u_smoke <= 0.0) {
            // The interior is already fully formed; only the escaped wisps are still visible.
            frag = windowAt(local);
            return;
        }
'''
        assert old in text
        text = text.replace(old, '')
    mapping = dict(fields)
    if name == 'smoke':
        mapping.update({'u_domain':'p21.xy', 'u_body_half':'p18.xy', 'u_body_offset':'p18.zw',
                        'u_body_stretch':'p19.xy', 'u_body_radius':'p19.z', 'u_offset':'p20.xy',
                        'u_drag_motion':'vec3(p21.zw, p08.z)'})
    for key, value in mapping.items():
        text = re.sub(r'\b' + key + r'\b', value, text)
    (out / (name + '.frag')).write_text(text)

# Byte-for-byte same xorshift32 stream and order as SmokeMaterial::initialize.
state = 0x91e10da5
noise = bytearray()
for _ in range(32**3):
    state ^= (state << 13) & 0xffffffff
    state ^= state >> 17
    state ^= (state << 5) & 0xffffffff
    state &= 0xffffffff
    noise.append(state >> 24)
(out / 'noise.r8').write_bytes(noise)

def fl(default, low, high):
    return {'type':'float', 'default':default, 'min':low, 'max':high}
parameters = {
    'cfg_color': {'type':'vec4','default':[0,0,0,0]},
    'cfg_density':fl(1, .25, 2), 'cfg_drag_follow':fl(0, 0, 1), 'cfg_mass':fl(.45, .15, 1),
    'cfg_reform':fl(.48, .15, 1.5), 'cfg_roundness':fl(.7, 0, 1), 'cfg_settle_speed':fl(1, .1, 2),
    'cfg_strength':fl(.85, 0, 1.5), 'cfg_trail':fl(.65, 0, 1), 'cfg_trail_length':fl(0, 0, 2400),
    'cfg_trail_lifetime':fl(0, 0, 4000), 'cfg_trail_thickness':fl(1, .25, 2.5),
    'cfg_transit_turbulence':fl(.65, 0, 1),
    'cfg_turbulence':fl(.65, 0, 1), 'cfg_variation':fl(.5, 0, 1),
    'direction':{'type':'int','default':-1,'min':-1,'max':4},
    'grid_width':{'type':'int','default':320,'min':16,'max':320},
    'grid_height':{'type':'int','default':320,'min':16,'max':320},
    'advance_fluid':{'type':'bool','default':False},
}
for i in range(22):
    parameters[f'p{i:02}'] = {'type':'vec4','default':[0,0,0,0]}
model_params = [f'capture_model_{i:02}' for i in range(15)] + ['capture_model_color']
history_params = [f'capture_history_{i:02}' for i in range(4)]
if args.capture_state:
    for name in model_params[:-1] + history_params:
        parameters[name] = {'type':'vec4', 'default':[0,0,0,0]}
    parameters['capture_model_color'] = {
        'type':'int', 'default':0, 'min':-2147483648, 'max':2147483647}
project_params = ['advance_fluid', 'grid_height', 'grid_width'] + [f'p{i:02}' for i in range(22)]
def aliases(prefix, names):
    return ''.join(f'constexpr unsigned {prefix}_{name.upper()} = {index};\n'
                   for index, name in enumerate(names))
header = '#pragma once\n' + aliases('PARAM', sorted(parameters))
header += aliases('WRITE_PROJECT', project_params)
if args.capture_state:
    header += aliases('WRITE_OBSERVE', model_params)
    header += aliases('WRITE_CAPTURE', project_params + history_params)
(out / 'parameter_indices.hpp').write_text(header)
textures = {}
for name, fmt, ping in [('velocity','rg16f',True),('pressure','r16f',True),('dye','rgba16f',True),
                        ('age','r16f',True),('divergence','r16f',False),
                        ('predicted','rgba16f',False),('predicted_age','r16f',False)]:
    textures[name] = {'extent':'first_owner', 'format':fmt, 'filter':'linear', 'ping_pong':ping}
textures['noise'] = {'path':'noise.r8','volume':{'width':32,'height':32,'depth':32},
                     'filter':'linear','wrap':'repeat'}

def step(name, inputs, outputs, iterations=1):
    result = {'name':name, 'phase':'update', 'fragment':name+'.frag', 'inputs':inputs,
              'outputs':outputs, 'clear':False}
    if iterations != 1: result['iterations'] = iterations
    return result
noise_binding = {'u_noise':'noise'}
fluid = {'u_velocity_field':'velocity.read','u_dye':'dye.read','u_age':'age.read'}
passes = [
    {'name':'begin','phase':'initialize','cpu':'begin'},
    {'name':'observe','phase':'update','cpu':'observe'},
    {'name':'project_cpu','phase':'update','cpu':'project','parameters':project_params},
    step('velocity', fluid | noise_binding, ['velocity.write']),
    step('divergence', {'u_velocity_field':'velocity.read'}, ['divergence']),
    step('pressure', {'u_pressure':'pressure.read','u_divergence':'divergence'}, ['pressure.write'],
         args.pressure_iterations),
    step('project', {'u_velocity_field':'velocity.read','u_pressure':'pressure.read'}, ['velocity.write']),
    step('advect', fluid | noise_binding, ['predicted','predicted_age']),
    step('dye', fluid | noise_binding | {'u_window':'source','u_predicted':'predicted','u_predicted_age':'predicted_age'}, ['dye.write','age.write']),
    {'name':'composite','phase':'render','fragment':'smoke.frag','inputs':fluid | noise_binding | {'u_window':'source'},
     'outputs':['output']},
]
manifest = {'version':2, 'events':['open','close','move','resize'],
    'wasm':{'path':'simulation.wasm','abi':1},
    'window_lifecycle':{'version':1,'drive_body':True,'settle_open_fade':True,
        'motion_trigger':'selected','close_placement':'fixed',
        'edge_frame':{
            'open':{'bounds':'screen','preferred_parameter':'direction'},
            'close':{'bounds':'screen','fallback':'bottom','preferred_parameter':'direction'}},
        'gpu_update':{'extent_parameters':['grid_width','grid_height'],'run_parameter':'advance_fluid'}},
    'parameters':parameters,'textures':textures,'passes':passes}
if args.capture_state:
    manifest['window_lifecycle']['capture_projection'] = {
        'project':'capture_project', 'model_parameters':model_params,
        'history_parameters':history_params}
    passes[1]['parameters'] = model_params
(out / 'effect.json').write_text(json.dumps(manifest, indent=2) + '\n')

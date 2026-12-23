#!/usr/bin/env python3
"""Stage the native Burn material with the lifecycle source adapter."""
from pathlib import Path
import re
import shutil
import struct
import sys

root = Path(__file__).resolve().parents[3]
package = Path(__file__).resolve().parent
out = Path(sys.argv[1])
out.mkdir(parents=True, exist_ok=True)
text = (root / 'src/window/burn/BurnShaders.hpp').read_text()
common = re.search(r'COMMON = R"GLSL\((.*?)\)GLSL";', text, re.S)
fragment = re.search(r'inline std::string fragment\(\).*?R"GLSL\(\n(void main\(\).*?)\)GLSL";', text, re.S)
sheet = re.search(r'\n(vec3 sheet\(vec2 q\) \{.*?\n\})\nvoid main\(\)', text, re.S)
if not common or not fragment or not sheet:
    raise RuntimeError('native Burn material layout changed')
body = fragment.group(1)
particles = 'if(kind>1.5) {'
if body.count(particles) != 1:
    raise RuntimeError('native Burn particle branch changed')
body = body.replace('void main() {', '''void main() {
    float openBodyCoverage=1.0;
    if(hypr_event==0 && hypr_window_rounding>0.0) {
        vec2 windowUV=hypr_window_uv();
        vec2 bodyUV=(windowUV-body_capture.xy)/body_capture.zw;
        if(any(lessThan(bodyUV,vec2(0.0))) || any(greaterThanEqual(bodyUV,vec2(1.0)))) discard;
        vec2 bodySize=hypr_size*body_capture.zw;
        float radius=hypr_window_rounding;
        vec2 p=abs(bodyUV*bodySize-bodySize*0.5)-(bodySize*0.5-radius)+1.0/bodySize;
        if(p.x+p.y>radius) {
            float power=hypr_window_rounding_power;
            float distance=pow(pow(p.x,power)+pow(p.y,power),1.0/power);
            const float smoothing=3.14159265/5.34665793;
            openBodyCoverage=1.0-smoothstep(0.0,1.0,(distance-radius+smoothing)/(2.0*smoothing));
        }
    }''')
body = body.replace(particles, particles + '\n        if(hypr_blur_mask) discard;')
body = body.replace('        color=vec4(rgb*a,a);\n        return;', '        color=vec4(rgb*a,a)*openBodyCoverage;\n        return;')
source = 'texture(image,clamp(uvTransform.xy+sampleUV*uvTransform.zw,uvBounds.xy,uvBounds.zw))'
if body.count(source) != 1:
    raise RuntimeError('native Burn source sampling changed')
body = body.replace(source, 'hypr_sample_source(clamp(sampleUV, 0.5 / hypr_size, 1.0 - 0.5 / hypr_size))')
material = 'vec3 content=texel.a>0.0001 ? texel.rgb/texel.a : vec3(0.0);'
if body.count(material) != 1:
    raise RuntimeError('native Burn material sampling changed')
body = body.replace(material, 'float sourceWindowCoverage=kind<0.5 ? ((hypr_event==0 && hypr_window_rounding>0.0) ? openBodyCoverage : hypr_window_rounding_coverage(materialUV)) : 1.0;\n    ' + material + '''
    if(hypr_blur_mask) {
        float mask=texel.r*opacity*coverage*((hypr_event==0 && hypr_window_rounding>0.0) ? openBodyCoverage : 1.0);
        if(mask<0.001) discard;
        color=vec4(mask);
        return;
    }''')
alpha = 'float a=texel.a*opacity*coverage;'
if body.count(alpha) != 1:
    raise RuntimeError('native Burn output alpha changed')
body = body.replace(alpha, 'float a=texel.a*opacity*coverage*(kind<0.5 ? sourceWindowCoverage : ((hypr_event==0 && hypr_window_rounding>0.0) ? openBodyCoverage : 1.0));')
# The exposed side can carry a source-free Open rim and an optional soot veil.
# Neither samples the screen or changes the native retained Close material.
discard = 'if(kind<0.5 && (threshold<=0.0 || (threshold<1.0 && distance<0.0))) discard;'
if body.count(discard) != 1:
    raise RuntimeError('native Burn sheet mask changed')
body = body.replace(discard, '''if(kind<0.5 && threshold<=0.0) discard;
    if(kind<0.5 && threshold<1.0 && distance<0.0) {
        if(hypr_blur_mask) discard;
        float fade=4.0*threshold*(1.0-threshold);
        float edge=smoothstep(0.0,0.055,-distance);
        float sootAlpha=0.0;
        if(scorch_opacity*fade*edge>=0.001) {
            float soot=0.45+0.55*burnFbm(materialUV*23.0);
            sootAlpha=scorch_opacity*fade*edge*soot;
        }
        vec4 veil=vec4(vec3(0.025,0.012,0.006)*sootAlpha,sootAlpha);
        if(closing==0 && opening_rim>0.0 && -distance<0.055*2.6) {
            float d=-distance;
            float rim=1.0-smoothstep(0.055*0.25,0.055*2.6,d);
            float mottle=burnGrain(materialUV*vec2(250.0,170.0));
            float glow=exp(-d/(0.055*0.20))*(0.55+0.45*mottle);
            float alpha=opening_rim*rim*(0.55+0.35*mottle);
            vec3 rgb=vec3(0.035,0.017,0.009)+vec3(1.0,0.20,0.015)*glow;
            veil=vec4(rgb*alpha,alpha)+veil*(1.0-alpha);
        }
        if(veil.a<0.001) discard;
        color=veil*((hypr_event==0 && hypr_window_rounding>0.0) ? openBodyCoverage : hypr_window_rounding_coverage(materialUV));
        return;
    }''')
body = re.sub(r'\bseedPhase\b', 'seed_phase', body)
body = re.sub(r'\bfrontWidth\b', '0.055', body)
vertex = (package / 'burn.vert').read_text()
sheet_body = sheet.group(1)
for source_name, replacement in (
    ('source.xy', 'vec2(0.0)'),
    ('source.zw', 'hypr_size'),
    ('source.z', 'hypr_size.x'),
    ('source.w', 'hypr_size.y'),
    ('seedPhase', 'seed_phase'),
    ('frontWidth', '0.055'),
):
    sheet_body = sheet_body.replace(source_name, replacement)
if vertex.count('// NATIVE_COMMON') != 1 or vertex.count('// NATIVE_SHEET') != 1:
    raise RuntimeError('Burn vertex adapter layout changed')
vertex = vertex.replace('// NATIVE_COMMON', common.group(1)).replace('// NATIVE_SHEET', sheet_body)
# The flat quad and the 96x96 sheet grid are immutable GPU data; only debris is staged per frame.
grid = 96
corners = ((0, 0), (1, 0), (1, 1), (0, 0), (1, 1), (0, 1))
def sheet_vertex(u, v):
    return struct.pack('<14f', 0, 0, 0, u, v, u, v, 0, 0, 1, 0, 1, 1, 0)
sheet = b''.join(sheet_vertex(c[0], c[1]) for c in corners)
sheet += b''.join(sheet_vertex(x / grid, y / grid) for y in range(grid + 1) for x in range(grid + 1))
assert len(sheet) == (6 + (grid + 1) * (grid + 1)) * 56
grid_indices = []
for y in range(grid):
    for x in range(grid):
        a = 6 + y * (grid + 1) + x
        b = a + 1
        c = b + grid + 1
        d = a + grid + 1
        grid_indices.extend((a, b, c, a, c, d))
assert len(grid_indices) == grid * grid * 6
debris = 9216
(out / 'sheet-vertices.f32le').write_bytes(sheet)
(out / 'sheet-flat.u32le').write_bytes(struct.pack('<6I', *range(6)))
(out / 'sheet-grid.u32le').write_bytes(struct.pack(f'<{len(grid_indices)}I', *grid_indices))
(out / 'debris-indices.u32le').write_bytes(struct.pack(f'<{debris}I', *range(debris)))
(out / 'burn.vert').write_text(vertex)
(out / 'burn.frag').write_text('in vec2 materialUV, localUV;\nin vec3 surfacePosition, surfaceNormal;\n'
    'in vec4 properties;\nlayout(location=0) out vec4 color;\n' + common.group(1) + body)
shutil.copyfile(package / 'ground.vert', out / 'ground.vert')
shutil.copyfile(package / 'ground.frag', out / 'ground.frag')
shutil.copyfile(package / 'visual.vert', out / 'visual.vert')
visual = (package / 'visual.frag').read_text()
if visual.count('// NATIVE_COMMON') != 1:
    raise RuntimeError('Burn visual adapter layout changed')
(out / 'visual.frag').write_text(visual.replace('// NATIVE_COMMON', common.group(1)))
shutil.copyfile(package / 'effect.json', out / 'effect.json')

// Hyprimate Claw: original procedural claw cuts and canvas shading.

layout(std140) uniform ClawCuts {
    vec4 clawFrame;     // Swipe count, talon count, time in seconds, noise salt.
    vec4 clawView;      // Vanishing point xy, focal length in px, unused.
    vec4 clawSwipe[3];  // Centre xy in capture-local px, unit travel direction zw.
    vec4 clawShape[3];  // Curvature, fan, half length in px, unused.
    vec4 clawTime[3];   // Slash start and duration in seconds, unused zw.
    vec4 clawOffset[3]; // Talon offsets, one component per talon.
    vec4 clawEntry[3];  // Gash entry u in px.
    vec4 clawExit[3];   // Gash exit u in px.
    vec4 clawWidth[3];  // Maximum gash half-width in px.
    vec4 clawRest[32];  // Rest alpha indexed by piece id divided by four and its remainder.
};

uint clawHash(uint v) {
    uint st = v*747796405u + 2891336453u;
    uint w = ((st >> ((st >> 28u) + 4u)) ^ st)*277803737u;
    return (w >> 22u) ^ w;
}

float clawRand(uint stream, uint index) {
    return float(clawHash(stream ^ clawHash(index)) >> 8u) * (1.0/16777216.0);
}

float clawNoise(float x, uint stream) {
    float i = floor(x);
    float f = x - i;
    return mix(clawRand(stream, uint(int(i))), clawRand(stream, uint(int(i)+1)), f*f*(3.0-2.0*f)) - 0.5;
}

vec2 clawLocal(int s, vec2 P) {
    vec2 q = P - clawSwipe[s].xy;
    vec2 travel = clawSwipe[s].zw;
    return vec2(dot(q, travel), dot(q, vec2(-travel.y, travel.x)));
}

float clawCut(int s, int k, vec2 uv) {
    vec4 sh = clawShape[s];
    float o = clawOffset[s][k];
    float curve = sh.x*uv.x*uv.x + o*(1.0 + sh.y*uv.x/sh.z);
    float slope = 2.0*sh.x*uv.x + o*sh.y/sh.z;
    uint stream = uint(clawFrame.w) ^ (uint(s*8 + k + 1)*0x27D4EB2Fu);
    float rough = fray*(3.0*clawNoise(uv.x/27.0, stream) + 1.4*clawNoise(uv.x/6.0, stream ^ 0x165667B1u));
    return (uv.y - curve)*inversesqrt(1.0 + slope*slope) + rough;
}

int clawBand(int id, int s) {
    int B = int(clawFrame.y) + 1;
    for (int i = 0; i < 3; ++i) {
        if (i >= s) break;
        id /= B;
    }
    return id % B;
}

int clawPieceAt(vec2 P) {
    int S = int(clawFrame.x);
    int T = int(clawFrame.y);
    int B = T + 1;
    int id = 0;
    int place = 1;
    for (int s = 0; s < 3; ++s) {
        if (s >= S) break;
        vec2 uv = clawLocal(s, P);
        int band = 0;
        for (int k = 0; k < 4; ++k) {
            if (k >= T) break;
            if (clawCut(s, k, uv) > 0.0) ++band;
        }
        id += band * place;
        place *= B;
    }
    return id;
}

float clawGash(int s, int k, float u) {
    float e = clawEntry[s][k];
    float x = clawExit[s][k];
    float span = x - e;
    float sn = (u - e)/span;
    if (!(sn > 0.0 && sn < 1.0)) return 0.0;
    float pr = clamp((clawFrame.z - clawTime[s].x)/clawTime[s].y, 0.0, 1.0);
    float eased = pr*pr*(3.0-2.0*pr);
    float tip = mix(e - 0.05*span, x + 0.25*span, eased);
    return clawWidth[s][k] * pow(max(sin(3.14159265*sn), 0.0), 0.7) * clamp((tip - u)/(0.22*span), 0.0, 1.0);
}

float clawFiber(int s, int k, int side, float u, float w) {
    uint stream = uint(clawFrame.w) ^ (uint(s*8+k+1)*0x2545F491u) ^ (uint(side+1)*0x68E31DA4u);
    float cell = floor(u/2.6);
    uint ci = uint(int(cell));
    if (clawRand(stream, ci*3u) >= 0.45*fray) return 0.0;
    float cu = (cell + 0.2 + 0.6*clawRand(stream, ci*3u+1u))*2.6;
    return (0.35 + 0.65*clawRand(stream, ci*3u+2u))*w*(1.0 - smoothstep(0.3, 0.8, abs(u - cu)));
}

float clawCoverage(int id, vec2 P, float moving, float aaw, out float rim, out float shadow) {
    int S = int(clawFrame.x);
    int T = int(clawFrame.y);
    float coverage = 1.0;
    rim = 0.0;
    shadow = 0.0;
    for (int s = 0; s < 3; ++s) {
        if (s >= S) break;
        vec2 uv = clawLocal(s, P);
        int b = clawBand(id, s);
        for (int side = 0; side < 2; ++side) {
            int k = b - 1 + side;
            if (k < 0 || k >= T) continue;
            float cut = clawCut(s, k, uv);
            float sd = side == 0 ? cut : -cut;
            float w = clawGash(s, k, uv.x);
            float m = sd - (w - clawFiber(s, k, side, uv.x, w));
            // The stationary sides assign an exact boundary to only one piece.
            float hard = side == 0 ? float(m > 0.0) : float(m >= 0.0);
            float soft = clamp(m/aaw + 0.5, 0.0, 1.0);
            float strength = max(moving, smoothstep(0.0, 0.6, w));
            coverage = min(coverage, mix(hard, soft, strength));
            rim = max(rim, strength*(1.0 - smoothstep(0.0, 2.2, sd - w)));
            shadow = max(shadow, strength*smoothstep(1.0, 3.0, m)*(1.0 - smoothstep(3.0, 7.0, m)));
        }
    }
    return coverage;
}

vec4 clawShadeFront(vec4 src, float rim, float shadow, float shade) {
    vec4 s = hypr_unpremultiply(src);
    vec3 fiber = mix(back_color, vec3(1.0), 0.3);
    vec3 rgb = mix(s.rgb*shade*(1.0-0.16*shadow), fiber*shade, 0.75*rim);
    return vec4(rgb*s.a, s.a);
}

vec4 clawShadeBack(vec4 src, vec2 P, float rim, float shade) {
    vec4 s = hypr_unpremultiply(src);
    vec3 fiber = mix(back_color, vec3(1.0), 0.3);
    float weave = 0.93 + 0.035*sin(P.x*1.9) + 0.035*sin(P.y*1.9);
    float bleed = dot(s.rgb, vec3(0.2126,0.7152,0.0722));
    vec3 rgb = mix(back_color*weave*(0.88+0.12*bleed)*shade, fiber*shade, 0.75*rim);
    return vec4(rgb*s.a, s.a);
}

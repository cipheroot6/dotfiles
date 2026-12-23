
out vec2 hypr_uv;
out vec3 tint;
flat out int face;

const float PI = 3.14159265358979323846;
const float SOLID_FOCAL = 3.4;
const float ROOM_FOCAL = 0.8125;
const int STOPS = 20;
const vec2 SOLID_CORNERS[4] = vec2[4](
    vec2(1.0, 1.0), vec2(1.0, -1.0), vec2(-1.0, -1.0), vec2(-1.0, 1.0));
const vec2 ARC[16] = vec2[16](
    vec2(0.0, 1.0), vec2(0.3826834323650898, 0.9238795325112868),
    vec2(0.7071067811865476, 0.7071067811865476), vec2(0.9238795325112868, 0.3826834323650898),
    vec2(1.0, 0.0), vec2(0.9238795325112868, -0.3826834323650898),
    vec2(0.7071067811865476, -0.7071067811865476), vec2(0.3826834323650898, -0.9238795325112868),
    vec2(0.0, -1.0), vec2(-0.3826834323650898, -0.9238795325112868),
    vec2(-0.7071067811865476, -0.7071067811865476), vec2(-0.9238795325112868, -0.3826834323650898),
    vec2(-1.0, 0.0), vec2(-0.9238795325112868, 0.3826834323650898),
    vec2(-0.7071067811865476, 0.7071067811865476), vec2(-0.3826834323650898, 0.9238795325112868));
const vec2 ROOM_CORNERS[4] = vec2[4](
    vec2(-1.0, -1.0), vec2(1.0, -1.0), vec2(1.0, 1.0), vec2(-1.0, 1.0));
const vec2 FACE_UV[6] = vec2[6](
    vec2(0.0, 0.0), vec2(1.0, 0.0), vec2(1.0, 1.0),
    vec2(0.0, 0.0), vec2(1.0, 1.0), vec2(0.0, 1.0));
const int TRI_CORNER[6] = int[6](0, 1, 2, 0, 2, 3);

vec2 unitAngle(float radians) { return vec2(sin(radians), cos(radians)); }
vec2 quarterTurn(float amount, float progress) {
    vec2 a = unitAngle(amount * PI * 0.5);
    return progress <= 0.5 ? a : a.yx;
}
vec2 solidStop(int index, float radius) {
    vec2 corner = SOLID_CORNERS[index / 5];
    vec2 outward = ARC[(index - index / 5) % 16];
    return corner * (1.0 - radius) + radius * outward;
}
vec3 solidView(vec2 point, float height, vec2 yaw, vec2 pitch, float eye) {
    float across = yaw.y * point.x - yaw.x * point.y;
    float toward = yaw.x * point.x + yaw.y * point.y;
    return vec3(across, pitch.y * height + pitch.x * toward,
        pitch.x * height - pitch.y * toward + eye);
}
vec4 projectPoint(vec3 point, float focal, float halfHeight) {
    return vec4(focal * (hypr_direction < 0.0 ? -1.0 : 1.0) * point.x,
        -focal / halfHeight * point.y, 0.0, point.z);
}
float sideLight(int i, vec2 yaw) {
    if (i == 19) return 1.0 - 0.24 * (1.0 - yaw.y);
    if (i == 4) return 1.0 - 0.29 * (1.0 - yaw.x);
    vec2 edge = ARC[(i - i / 5) % 16];
    vec2 key = unitAngle(hypr_progress * PI * 0.5 - PI / 16.0 - 0.55);
    vec2 glint = unitAngle(hypr_progress * PI * 0.5 - PI / 16.0 - 0.26);
    float k = max(0.0, dot(edge, key));
    float g = max(0.0, dot(edge, glint));
    float g2 = g * g; float g4 = g2 * g2; float g8 = g4 * g4;
    return 0.15 + 0.19 * k + 0.32 * g8 * g4 * g2;
}
void emitDegenerate() {
    gl_Position = vec4(0.0, 0.0, 0.0, 1.0);
    hypr_uv = vec2(0.0);
    tint = vec3(0.0);
    face = -1;
}


void main() {
    int id = gl_VertexID;
    float p = hypr_progress;
    float h = hypr_size.y / hypr_size.x;
    bool backward = hypr_direction < 0.0;
    if (variant == 0) {
        float edge = min(p, 1.0 - p);
        float envelope = sin(PI * edge);
        vec2 yaw = quarterTurn(edge, p);
        float tilt = tiltDegrees * PI / 180.0 * envelope;
        vec2 pitch = unitAngle(tilt);
        float retreat = 1.42 * envelope;
        if (pitch.x != 0.0) {
            for (int i = 0; i < 4; ++i) for (int j = 0; j < 2; ++j) {
                vec2 point = SOLID_CORNERS[i];
                float height = j == 0 ? -h : h;
                vec3 rotated = solidView(point, height, yaw, pitch, 0.0);
                float extent = max(abs(rotated.x), abs(rotated.y) / h);
                retreat = max(retreat, -rotated.z - 1.0 + SOLID_FOCAL * (extent - 1.0));
            }
        }
        float eye = SOLID_FOCAL + 1.0 + retreat + 2.0 * zoom * envelope;
        if (id < 3) {
            if (envelope == 0.0) { emitDegenerate(); return; }
            vec2 pos = id == 0 ? vec2(-1.0, -1.0) : id == 1 ? vec2(3.0, -1.0) : vec2(-1.0, 3.0);
            gl_Position = vec4(pos, 0.0, 1.0); hypr_uv = pos;
            tint = vec3(1.0); face = 2; return;
        }
        if (id < 123) {
            int side = (id - 3) / 6;
            int c = TRI_CORNER[(id - 3) % 6];
            int next = (side + 1) % STOPS;
            vec2 a = solidStop(side, 0.012 * envelope), b = solidStop(next, 0.012 * envelope);
            vec3 eyePlan = vec3(yaw.x * pitch.y * eye, -pitch.x * eye, yaw.y * pitch.y * eye);
            vec2 edgeVector = b - a;
            if (dot(vec2(-edgeVector.y, edgeVector.x), eyePlan.xz - a) <= 0.0) { emitDegenerate(); return; }
            vec2 point = c == 0 || c == 3 ? a : b;
            float height = c < 2 ? h : -h;
            gl_Position = projectPoint(solidView(point, height, yaw, pitch, eye), SOLID_FOCAL, h);
            hypr_uv = FACE_UV[(id - 3) % 6];
            if (backward) hypr_uv.x = 1.0 - hypr_uv.x;
            float light = sideLight(side, yaw);
            tint = side == 19 || side == 4 ? vec3(light) : light * vec3(0.86, 0.95, 1.0);
            face = side == 19 ? 0 : side == 4 ? 1 : -1; return;
        }
        int capIndex = id - 123;
        int cap = capIndex / 3;
        int corner = capIndex % 3;
        float eyeHeight = -pitch.x * eye;
        if (abs(eyeHeight) <= h) { emitDegenerate(); return; }
        bool crown = eyeHeight > 0.0;
        int ringIndex = (cap + 1) % STOPS;
        vec2 stop0 = solidStop(cap, 0.012 * envelope), stop1 = solidStop(ringIndex, 0.012 * envelope);
        vec2 point = corner == 0 ? vec2(0.0) : corner == 1 ? stop0 : stop1;
        float height = crown ? h : -h;
        gl_Position = projectPoint(solidView(point, height, yaw, pitch, eye), SOLID_FOCAL, h);
        hypr_uv = vec2(0.0); tint = crown ? vec3(0.19, 0.23, 0.26) : vec3(0.14, 0.17, 0.20); face = -1; return;
    }

    float edge = min(p, 1.0 - p);
    float turnEdge = edge * edge * edge * (10.0 + edge * (-15.0 + 6.0 * edge));
    vec2 yaw = quarterTurn(turnEdge, p);
    float arcEnvelope = 4.0 * p * (1.0 - p);
    float reveal = arcEnvelope * arcEnvelope;
    float maxRetreat = 0.90 / sqrt(sqrt(yaw.x * yaw.x * yaw.x * yaw.x + yaw.y * yaw.y * yaw.y * yaw.y));
    float rear = mix(0.22, maxRetreat, zoom);
    float radius = mix(1.0 - ROOM_FOCAL, -rear, reveal);
    vec2 eye = vec2(yaw.x * radius, -yaw.y * radius);
    vec2 pitch = unitAngle(tiltDegrees * PI / 180.0 * reveal);
    int surface; int local; int corner;
    if (id < 24) { surface = id / 6; local = id % 6; corner = TRI_CORNER[local]; }
    else if (id < 30) { surface = 4; local = id - 24; corner = TRI_CORNER[local]; }
    else if (id < 36) { surface = 5; local = id - 30; corner = TRI_CORNER[local]; }
    else { emitDegenerate(); return; }
    int a = surface < 4 ? surface : 0;
    int b = surface < 4 ? (surface + 1) % 4 : 3;
    float height = surface == 4 ? -h : surface == 5 ? h : (corner < 2 ? h : -h);
    vec2 point;
    if (surface < 4) {
        point = corner == 0 || corner == 3 ? ROOM_CORNERS[a] : ROOM_CORNERS[b];
    } else if (surface == 4) {
        point = ROOM_CORNERS[corner];
    } else {
        point = ROOM_CORNERS[3 - corner];
    }
    // Independently clipped adjacent faces can round the shared edge in
    // opposite directions. Give each room plane a subpixel guard band in
    // its own tangent directions, without moving the room planes or UV chart.
    // Exact endpoints keep their original full-screen texel mapping.
    float guard = reveal * 0.125 / min(hypr_target_size.x, hypr_target_size.y);
    if (surface < 4) {
        vec2 middle = (ROOM_CORNERS[a] + ROOM_CORNERS[b]) * 0.5;
        point += (point - middle) * guard;
        height += height * guard;
    } else {
        point += point * guard;
    }
    float across = point.x - eye.x, toward = point.y - eye.y;
    float depth = yaw.x * across - yaw.y * toward;
    vec3 camera = vec3(yaw.y * across + yaw.x * toward,
        pitch.y * height - pitch.x * depth, pitch.y * depth + pitch.x * height);
    gl_Position = projectPoint(camera, ROOM_FOCAL, h);
    hypr_uv = FACE_UV[local];
    if (backward) hypr_uv.x = 1.0 - hypr_uv.x;
    hypr_uv += (hypr_uv - 0.5) * guard;
    if (surface == 0) { tint = vec3(1.0); face = 0; }
    else if (surface == 1) { tint = vec3(1.0); face = 1; }
    else if (surface == 2) {
        float shade = corner == 0 || corner == 3 ? 0.92 : 0.77;
        tint = vec3(0.24, 0.26, 0.28) * shade; face = -1;
    } else if (surface == 3) {
        float shade = corner == 0 || corner == 3 ? 0.77 : 0.92;
        tint = vec3(0.28, 0.29, 0.30) * shade; face = -1;
    } else if (surface == 4) {
        float shade = corner == 0 ? 0.92 : corner == 1 ? 0.65 : corner == 2 ? 0.82 : 1.09;
        tint = vec3(0.31, 0.33, 0.35) * shade; face = -1;
    } else {
        float shade = corner == 0 ? 0.96 : corner == 1 ? 0.79 : corner == 2 ? 0.65 : 0.82;
        tint = vec3(0.16, 0.18, 0.20) * shade; face = -1;
    }
}

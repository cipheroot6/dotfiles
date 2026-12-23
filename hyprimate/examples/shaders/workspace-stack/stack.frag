layout(location = 0) out vec4 color;

vec4 peel(vec4 accumulated, vec4 backdrop) {
    return vec4(max(accumulated.rgb - backdrop.rgb * (1.0 - accumulated.a), vec3(0.0)),
                accumulated.a);
}
vec4 over(vec4 foreground, vec4 backdrop) {
    return foreground + backdrop * (1.0 - foreground.a);
}
vec4 sample_layer(highp sampler2D current, highp sampler2D current_backdrop,
                  highp sampler2D previous, highp sampler2D previous_backdrop,
                  vec2 uv, float mix_value) {
    vec4 now = peel(textureLod(current, uv, 0.0),
                    textureLod(current_backdrop, uv, 0.0));
    if (mix_value >= 1.0) return now;
    vec4 before = peel(textureLod(previous, uv, 0.0),
                       textureLod(previous_backdrop, uv, 0.0));
    return mix(before, now, clamp(mix_value, 0.0, 1.0));
}
vec4 sample_wallpaper(highp sampler2D current, highp sampler2D previous, vec2 uv, float mix_value) {
    vec4 now = textureLod(current, uv, 0.0);
    if (mix_value >= 1.0) return now;
    return mix(textureLod(previous, uv, 0.0), now, clamp(mix_value, 0.0, 1.0));
}

void main() {
    if (hypr_progress <= 0.0 || hypr_progress >= 1.0) {
        vec3 endpoint = hypr_progress <= 0.0 ? textureLod(st, hypr_uv, 0.0).rgb
                                             : textureLod(dt, hypr_uv, 0.0).rgb;
        color = vec4(endpoint, 1.0);
        return;
    }
    vec2 uv = hypr_uv;
    vec2 grid = uv * vec2(6.0, 2.0);
    int column = int(floor(grid.x));
    int row = int(floor(grid.y));
    vec2 local_uv = fract(grid);
    bool source = row == 0;
    float live = source ? hypr_workspace_live_mix.x : hypr_workspace_live_mix.y;
    vec4 wallpaper;
    vec4 bottom;
    vec4 windows;
    vec4 shell;
    vec3 current_endpoint;
    if (source) {
        wallpaper = sample_wallpaper(sw, spw, local_uv, live);
        bottom = sample_layer(sb, sw, spb, spw, local_uv, live);
        windows = sample_layer(sc, sb, spc, spb, local_uv, live);
        shell = sample_layer(st, sc, spt, spc, local_uv, live);
        current_endpoint = textureLod(st, local_uv, 0.0).rgb;
    } else {
        wallpaper = sample_wallpaper(dw, dpw, local_uv, live);
        bottom = sample_layer(db, dw, dpb, dpw, local_uv, live);
        windows = sample_layer(dc, db, dpc, dpb, local_uv, live);
        shell = sample_layer(dt, dc, dpt, dpc, local_uv, live);
        current_endpoint = textureLod(dt, local_uv, 0.0).rgb;
    }
    vec4 endpoint = over(shell, over(windows, over(bottom, wallpaper)));
    vec3 rgb = vec3(0.015, 0.02, 0.03);
    float alpha = 1.0;
    if (column == 0) {
        // Raw wallpaper, including its captured alpha.
        rgb = wallpaper.rgb;
        alpha = wallpaper.a;
    } else if (column == 1) {
        rgb = bottom.rgb;
        alpha = bottom.a;
    } else if (column == 2) {
        rgb = windows.rgb;
        alpha = windows.a;
    } else if (column == 3) {
        rgb = shell.rgb;
        alpha = shell.a;
    } else if (column == 4) {
        // The final endpoint is intentionally opaque, independent of captured alpha.
        rgb = endpoint.rgb;
        alpha = 1.0;
    } else {
        // Amplified difference from the unblended current endpoint exposes history.
        rgb = min(abs(endpoint.rgb - current_endpoint) * 4.0, vec3(1.0));
        alpha = 1.0;
    }
    // A visible top-edge swatch reports the host's same-wallpaper comparison bit.
    if (local_uv.y < 0.035 && column == 5) {
        rgb = hypr_workspace_same_wallpaper ? vec3(0.05, 0.9, 0.2) : vec3(0.95, 0.12, 0.04);
        alpha = 1.0;
    }
    // Transparent peel panels retain alpha over a checkerboard so coverage is visible.
    if (column > 0 && column < 4) {
        float checker = mod(floor(local_uv.x * 12.0) + floor(local_uv.y * 10.0), 2.0);
        vec3 background = mix(vec3(0.08), vec3(0.32), checker);
        rgb = rgb + background * (1.0 - alpha);
        alpha = 1.0;
    }
    color = vec4(rgb, alpha);
}

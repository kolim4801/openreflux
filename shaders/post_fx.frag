#version 300 es
precision mediump float;

in vec2 v_uv;
out vec4 frag_color;
uniform sampler2D u_tex;
uniform int u_mode;
uniform float u_time;
uniform vec2 u_res;

float bayer4(vec2 pos) {
    highp ivec2 q = ivec2(floor(pos)) & 3;
    int a = ((q.x & 1) << 1) + ((q.y & 1) * 3);
    int b = ((q.x >> 1) << 1) + ((q.y >> 1) * 3);
    return (float((a & 3) * 4 + (b & 3)) + 0.5) * 0.0625;
}

void main() {
    if (u_mode == 1) {
        vec2 p = v_uv * 2.0 - 1.0;
        vec2 uv = (p * (1.0 + 0.06 * dot(p, p)) + 1.0) * 0.5;
        if (any(lessThan(uv, vec2(0.0))) || any(greaterThan(uv, vec2(1.0)))) {
            frag_color = vec4(0.0, 0.0, 0.0, 1.0);
            return;
        }
        vec4 c = texture(u_tex, uv);
        float scan = 0.94 + 0.06 * sin(uv.y * u_res.y * 3.14159);
        float stripe = mod(floor(uv.x * u_res.x), 3.0);
        vec3 mask = vec3(stripe < 1.0 ? 1.0 : 0.94,
                         stripe >= 1.0 && stripe < 2.0 ? 1.0 : 0.94,
                         stripe >= 2.0 ? 1.0 : 0.94);
        float vignette = 1.0 - 0.12 * clamp(dot(p, p), 0.0, 1.0);
        frag_color = vec4(c.rgb * scan * mask * vignette, c.a);
    } else if (u_mode == 2) {
        vec4 c = texture(u_tex, v_uv);
        float lum = dot(c.rgb, vec3(0.299, 0.587, 0.114));
        vec3 ink = mix(vec3(0.015, 0.01, 0.015), vec3(1.0, 0.96, 0.85), step(bayer4(v_uv * u_res), lum));
        if (c.r - max(c.g, c.b) > 0.22 && c.r > 0.28) ink = c.rgb;
        frag_color = vec4(ink, c.a);
    } else if (u_mode == 3) {
        vec2 size = vec2(384.0, 216.0);
        vec2 cell = floor(v_uv * size);
        vec4 c = texture(u_tex, (cell + 0.5) / size);
        vec3 col = clamp(c.rgb + (bayer4(cell) - 0.5) / 31.0, 0.0, 1.0);
        frag_color = vec4(floor(col * 31.0 + 0.5) / 31.0, c.a);
    } else if (u_mode == 4) {
        vec4 c = texture(u_tex, v_uv);
        vec2 px = 1.0 / max(u_res, vec2(1.0));
        vec3 neighbors = (texture(u_tex, v_uv + vec2(px.x, 0.0)).rgb +
                          texture(u_tex, v_uv - vec2(px.x, 0.0)).rgb +
                          texture(u_tex, v_uv + vec2(0.0, px.y)).rgb +
                          texture(u_tex, v_uv - vec2(0.0, px.y)).rgb) * 0.25;
        float lum = dot(c.rgb, vec3(0.299, 0.587, 0.114));
        float contrast = smoothstep(0.08, 0.92, lum);
        vec3 split = mix(vec3(0.18, 0.01, 0.24), vec3(0.25, 0.95, 1.0), contrast);
        vec3 glow = abs(neighbors - c.rgb) * vec3(0.35, 0.14, 0.38);
        float pulse = 0.97 + 0.03 * sin(v_uv.y * 80.0 - u_time * 2.0);
        frag_color = vec4(clamp((mix(c.rgb, split, 0.55) + glow) * pulse, 0.0, 1.0), c.a);
    } else {
        frag_color = texture(u_tex, v_uv);
    }
}

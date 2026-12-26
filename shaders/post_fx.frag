#version 300 es
precision highp float;

in mediump vec2 v_uv;
out mediump vec4 frag_color;
uniform sampler2D u_tex;
uniform int u_mode;
uniform highp float u_time;
uniform highp vec2 u_res;

mediump float bayer4(highp vec2 pos) {
    highp ivec2 q = ivec2(floor(pos)) & 3;
    int a = ((q.x & 1) << 1) + ((q.y & 1) * 3);
    int b = ((q.x >> 1) << 1) + ((q.y >> 1) * 3);
    return (float((a & 3) * 4 + (b & 3)) + 0.5) * 0.0625;
}

mediump float phosphor_highlight(highp vec2 uv) {
    mediump vec3 rgb = texture(u_tex, uv).rgb;
    return smoothstep(0.60, 0.95, dot(rgb, vec3(0.299, 0.587, 0.114)));
}

void main() {
    if (u_mode == 1) {
        highp vec2 p = v_uv * 2.0 - 1.0;
        highp vec2 uv = (p * (1.0 + 0.06 * dot(p, p)) + 1.0) * 0.5;
        highp vec2 res = max(u_res, vec2(1.0));
        highp vec2 px = 1.0 / res;
        // Measure the rounded bezel in pixels for a consistent corner radius and edge fade.
        highp float radius = 0.045 * min(res.x, res.y);
        highp vec2 q = abs(uv - 0.5) * res - (0.5 * res - radius);
        highp float bezel_dist = length(max(q, vec2(0.0))) + min(max(q.x, q.y), 0.0) - radius;
        mediump float screen = 1.0 - smoothstep(-0.75, 0.75, bezel_dist);

        highp float conv = 0.45 * abs(p.x) * px.x;
        highp vec2 shift = vec2(sign(p.x) * conv, 0.0);
        mediump vec4 c = texture(u_tex, uv);
        mediump vec3 rgb = vec3(texture(u_tex, uv + shift).r, c.g, texture(u_tex, uv - shift).b);
        highp vec2 dx = vec2(1.5 * px.x, 0.0);
        highp vec2 dy = vec2(0.0, 1.5 * px.y);
        mediump float halation = 0.25 * (phosphor_highlight(uv - dx) + phosphor_highlight(uv + dx) +
                                phosphor_highlight(uv - dy) + phosphor_highlight(uv + dy));
        rgb += vec3(1.0, 0.72, 0.48) * (0.14 * halation);

        mediump float scan = 0.94 + 0.06 * sin(gl_FragCoord.y * 3.14159265);
        mediump float stripe = mod(floor(gl_FragCoord.x), 3.0);
        mediump vec3 mask = mix(vec3(0.94), vec3(1.0), vec3(step(stripe, 0.5), step(0.5, stripe) * step(stripe, 1.5), step(1.5, stripe)));
        mediump float vignette = 1.0 - 0.16 * smoothstep(0.15, 1.75, dot(p, p));
        frag_color = vec4(clamp(rgb * scan * mask * vignette, 0.0, 1.0) * screen, mix(1.0, c.a, screen));
    } else if (u_mode == 2) {
        vec4 c = texture(u_tex, v_uv);
        mediump float lum = dot(c.rgb, vec3(0.299, 0.587, 0.114));
        mediump vec3 ink = mix(vec3(0.015, 0.01, 0.015), vec3(1.0, 0.96, 0.85), step(bayer4(v_uv * u_res), lum));
        if (c.r - max(c.g, c.b) > 0.22 && c.r > 0.28) ink = c.rgb;
        frag_color = vec4(ink, c.a);
    } else if (u_mode == 3) {
        vec2 size = vec2(384.0, 216.0);
        highp vec2 cell = floor(v_uv * size);
        vec4 c = texture(u_tex, (cell + 0.5) / size);
        mediump vec3 col = clamp(c.rgb + (bayer4(cell) - 0.5) / 31.0, 0.0, 1.0);
        frag_color = vec4(floor(col * 31.0 + 0.5) / 31.0, c.a);
    } else if (u_mode == 4) {
        vec4 c = texture(u_tex, v_uv);
        vec2 px = 1.0 / max(u_res, vec2(1.0));
        mediump vec3 neighbors = (texture(u_tex, v_uv + vec2(px.x, 0.0)).rgb +
                          texture(u_tex, v_uv - vec2(px.x, 0.0)).rgb +
                          texture(u_tex, v_uv + vec2(0.0, px.y)).rgb +
                          texture(u_tex, v_uv - vec2(0.0, px.y)).rgb) * 0.25;
        mediump float lum = dot(c.rgb, vec3(0.299, 0.587, 0.114));
        mediump float contrast = smoothstep(0.08, 0.92, lum);
        mediump vec3 split = mix(vec3(0.18, 0.01, 0.24), vec3(0.25, 0.95, 1.0), contrast);
        mediump vec3 glow = abs(neighbors - c.rgb) * vec3(0.35, 0.14, 0.38);
        mediump float pulse = 0.97 + 0.03 * sin(v_uv.y * 80.0 - u_time * 2.0);
        frag_color = vec4(clamp((mix(c.rgb, split, 0.55) + glow) * pulse, 0.0, 1.0), c.a);
    } else if (u_mode == 5) {
        vec2 px = 1.0 / max(u_res, vec2(1.0));
        mediump vec4 ce = texture(u_tex, v_uv);
        mediump vec3 e = ce.rgb;
        mediump vec3 b = texture(u_tex, v_uv + vec2(0.0, -px.y)).rgb;
        mediump vec3 d = texture(u_tex, v_uv + vec2(-px.x, 0.0)).rgb;
        mediump vec3 f = texture(u_tex, v_uv + vec2(px.x, 0.0)).rgb;
        mediump vec3 h = texture(u_tex, v_uv + vec2(0.0, px.y)).rgb;
        mediump float b_l = dot(b, vec3(0.299, 0.587, 0.114));
        mediump float d_l = dot(d, vec3(0.299, 0.587, 0.114));
        mediump float e_l = dot(e, vec3(0.299, 0.587, 0.114));
        mediump float f_l = dot(f, vec3(0.299, 0.587, 0.114));
        mediump float h_l = dot(h, vec3(0.299, 0.587, 0.114));
        mediump float min_l = min(min(min(b_l, d_l), min(f_l, h_l)), e_l);
        mediump float max_l = max(max(max(b_l, d_l), max(f_l, h_l)), e_l);
        mediump float amp = clamp(min(min_l, 2.0 - max_l) / max(max_l, 1e-4), 0.0, 1.0);
        mediump float w = clamp(-sqrt(amp) * 0.20, -0.18, 0.0);
        mediump vec3 sharp = clamp((e + w * (b + d + f + h)) / (1.0 + 4.0 * w), 0.0, 1.0);
        frag_color = vec4(sharp, ce.a);
    } else {
        frag_color = texture(u_tex, v_uv);
    }
}

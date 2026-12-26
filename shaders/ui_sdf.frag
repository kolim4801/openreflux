#version 300 es
precision highp float;

in vec2 v_uv;
in vec4 v_color;
flat in vec2 v_size;
flat in vec4 v_params;
uniform sampler2D u_glyph;
uniform sampler2D u_duel_fg;
uniform float u_time;
out vec4 frag_color;

// Modes: 0 filled rounded rectangle, 1 outline/glow, 2 bitmap glyph,
// 3 SDF glyph, 4 RGBA layer, 5 subtitle coverage, 9 color-tinted RGBA,
// 10 proportional glyph coverage. Glyph coverage is read from the texture's red channel.
float ui_hash(vec2 p) {
    return fract(sin(dot(p, vec2(127.1, 311.7))) * 43758.5453);
}
float ui_noise(vec2 p) {
    vec2 i = floor(p);
    vec2 f = fract(p);
    vec2 u = f * f * (3.0 - 2.0 * f);
    return mix(mix(ui_hash(i), ui_hash(i + vec2(1.0, 0.0)), u.x),
               mix(ui_hash(i + vec2(0.0, 1.0)), ui_hash(i + vec2(1.0, 1.0)), u.x), u.y);
}
void main() {
    float mode = v_params.w;
    if (mode == 4.0) {
        frag_color = texture(u_glyph, v_uv);
        return;
    }
    if (mode == 9.0) {
        // Queued duel foregrounds use a separate texture from the rest of the batch.
        frag_color = (v_params.z > 0.5 ? texture(u_duel_fg, v_uv) : texture(u_glyph, v_uv)) * v_color;
        return;
    }
    if (mode == 13.0) {
        frag_color = texture(u_glyph, v_uv) * v_color;
        return;
    }
    if (mode < 1.5) {
        float coverage;
        float radius = clamp(v_params.x, 0.0, 0.5 * min(v_size.x, v_size.y));
        vec2 q = abs((v_uv - 0.5) * v_size) - (0.5 * v_size - radius);
        float dist = length(max(q, vec2(0.0))) + min(max(q.x, q.y), 0.0) - radius;
        float aa = max(fwidth(dist), 0.5);
        if (mode < 0.5) {
            coverage = 1.0 - smoothstep(-aa, aa, dist);
        } else {
            float ring = abs(dist + 0.5 * v_params.y) - 0.5 * v_params.y;
            float sharp = 1.0 - smoothstep(-aa, aa, ring);
            float glow = v_params.z > 0.0
                ? exp(-max(ring, 0.0) / v_params.z) : 0.0;
            coverage = max(sharp, glow * 0.5);
        }
        frag_color = vec4(v_color.rgb, v_color.a * coverage);
        return;
    }
    if (mode == 2.0 || mode == 3.0 || mode == 5.0 || mode == 10.0) {
        float sample_value = texture(u_glyph, v_uv).r;
        float coverage;
        if (mode < 2.5 || mode == 5.0 || mode == 10.0) {
            coverage = sample_value;
        } else {
            float aa = max(fwidth(sample_value), 0.001);
            coverage = smoothstep(0.5 - aa, 0.5 + aa, sample_value);
        }
        frag_color = vec4(v_color.rgb, v_color.a * coverage);
        return;
    }
    if (mode == 8.0) {
        vec2 pixel = v_params.xy * 128.0 + mix(vec2(0.5), vec2(127.5), v_uv);
        vec4 tex = texture(u_glyph, pixel / vec2(textureSize(u_glyph, 0)));
        vec3 col = tex.rgb;
        float lum = dot(tex.rgb, vec3(0.299, 0.587, 0.114));
        float cycle = fract(u_time * 0.21 + v_params.x * 0.17 + v_params.y * 0.09);
        float diag = (v_uv.x * 0.85 + v_uv.y * 0.55) - (cycle * 3.4 - 0.6);
        float glint = exp(-diag * diag * 72.0) * smoothstep(0.16, 0.58, lum) * (1.0 - 0.40 * v_uv.y);
        if (v_params.z > 0.5 && v_params.z < 1.5) {
            col = pow(max(tex.rgb, vec3(0.0)), vec3(0.81)) * vec3(1.02, 0.94, 0.94);
            float top_light = mix(1.0, 0.78, v_uv.y);
            col += vec3(0.24, 0.14, 0.19) * top_light;
            float edge_sheen = pow(clamp(abs(v_uv.x - 0.5) * 2.0, 0.0, 1.0), 3.0) * smoothstep(0.08, 0.45, lum);
            col += vec3(0.26, 0.06, 0.18) * edge_sheen;
            float spec = smoothstep(0.18, 0.65, lum) * (1.0 - 0.30 * v_uv.y);
            col += vec3(0.12, 0.085, 0.095) * spec;
            col += vec3(0.16, 0.13, 0.15) * glint;
            col = col / (vec3(1.0) + max(col - vec3(0.84), vec3(0.0)) * 0.45);
        } else if (v_params.z >= 1.5) {
            float pinkness = clamp(tex.r - tex.g, 0.0, 1.0);
            float rim = smoothstep(0.76, 0.95, lum) * (1.0 - 0.25 * v_uv.y);
            col = pow(max(tex.rgb, vec3(0.0)), vec3(0.84)) * vec3(1.28, 0.95, 1.10);
            col += vec3(0.36, 0.04, 0.18) * pinkness + vec3(0.24, 0.21, 0.23) * rim;
            float meniscus = smoothstep(0.62, 0.88, lum) * (1.0 - smoothstep(0.22, 0.45, v_uv.y));
            col += vec3(0.22, 0.14, 0.18) * meniscus;
            col += vec3(0.20, 0.17, 0.21) * glint;
            col = clamp(col, 0.0, 1.0);
        }
        frag_color = vec4(col, tex.a) * v_color;
        return;
    }
    if (mode == 11.0) {
        vec4 t = texture(u_glyph, v_uv);
        float lum = dot(t.rgb, vec3(0.299, 0.587, 0.114));
        frag_color = vec4(vec3(lum) * v_color.rgb, t.a * v_color.a);
        return;
    }
    if (mode == 12.0) {
        frag_color = texture(u_glyph, vec2(1.0 - v_uv.x, v_uv.y)) * v_color;
        return;
    }
    if (mode == 14.0) {
        if (v_params.z < 0.5) {
            float t = v_params.x;
            vec2 p = v_uv - vec2(0.5, 0.45);
            float r = length(p);
            float ang = atan(p.y, p.x == 0.0 ? 0.00001 : p.x) + r * 3.8 - t * 0.18;
            vec2 suv = vec2(0.5) + vec2(cos(ang), sin(ang)) * (r * 1.15) + vec2(t * 0.015, -t * 0.01);
            float n1 = texture(u_glyph, fract(suv)).r;
            float n2 = texture(u_glyph, fract(v_uv * 1.35 + vec2(-t * 0.018, t * 0.012))).r;
            float swirl = clamp(mix(n1, n2, 0.45) * 1.35, 0.0, 1.0);
            float vig = 1.0 - smoothstep(0.28, 0.96, length((v_uv - vec2(0.5, 0.48)) * vec2(1.15, 1.2)));
            vec3 smoke = mix(vec3(0.03, 0.004, 0.008), v_color.rgb, swirl * (0.28 + 0.72 * vig));
            frag_color = vec4(smoke, v_color.a);
            return;
        } else if (v_params.z < 1.5) {
            // Volumetric downward trapezoid spotlight cone.
            float half_w = mix(v_params.x, v_params.y, v_uv.y); // normalized half-width fractions in [0..0.5]
            float dx = abs(v_uv.x - 0.5);
            float edge = half_w > 0.0 ? 1.0 - smoothstep(half_w * 0.65, half_w, dx) : 0.0;
            float vert = smoothstep(0.0, 0.06, v_uv.y) * (1.0 - smoothstep(0.88, 1.0, v_uv.y));
            float alpha = edge * vert * v_color.a;
            if (v_params.z > 1.15 && edge > 0.001) {
                vec2 gp = v_uv * v_size * 0.065;
                float n1 = ui_noise(gp);
                float n2 = ui_noise(gp * 2.6 + vec2(13.1, 7.4));
                float n3 = ui_noise(gp * 5.7 + vec2(-9.3, 21.7));
                float smoke = 0.55 * n1 + 0.30 * n2 + 0.15 * n3;
                float mote = smoothstep(0.945, 0.992, ui_noise(v_uv * v_size * 0.22 + vec2(3.7, 11.2))) * (1.0 - smoothstep(0.0, 0.9, v_uv.y));
                float lamp_flare = exp(-v_uv.y * 8.0) * (1.0 - smoothstep(0.0, 0.42, dx));
                alpha *= 0.72 + 0.52 * smoke;
                alpha = clamp(alpha + (0.20 * mote + 0.18 * lamp_flare) * edge * v_color.a, 0.0, 1.0);
            }
            frag_color = vec4(v_color.rgb, alpha);
            return;
        } else if (v_params.z < 2.5) {
            vec2 p = (v_uv - 0.5) * 2.0;
            float r = length(p);
            float falloff = exp(-dot(p, p) * max(v_params.x, 0.5)) * (1.0 - smoothstep(0.68, 1.0, r));
            frag_color = vec4(v_color.rgb, clamp(falloff * v_color.a, 0.0, 1.0));
            return;
        } else {
            float g = 1.0 - smoothstep(0.0, 1.0, v_uv.y);
            frag_color = vec4(v_color.rgb, g * g * v_color.a);
            return;
        }
    }
    if (mode == 15.0) {
        vec4 t = texture(u_glyph, v_uv);
        float lum = dot(t.rgb, vec3(0.299, 0.587, 0.114));
        if (v_params.x > 0.0) {
            // Radial edge-masked frost/thorn vignette: completely clear in center, dark frost on borders.
            float dist = length((v_uv - vec2(0.5)) * vec2(1.12, 1.32));
            float edge = smoothstep(v_params.x, max(v_params.y, v_params.x + 0.001), dist);
            float frost = smoothstep(0.08, 0.65, lum);
            frag_color = vec4(v_color.rgb, clamp(frost * edge * v_color.a, 0.0, 1.0));
        } else {
            // Luminance-cutout glow for black-backed additive decals (e.g., rune coaster).
            float a = smoothstep(0.10, 0.45, lum) * v_color.a;
            frag_color = vec4(v_color.rgb * max(lum * 1.25, 0.85), a);
        }
        return;
    }
    float coverage;
    if (mode == 6.0) {
        vec2 sample_value = texture(u_glyph, v_uv).rg;
        coverage = step(sample_value.g, v_params.x + 0.0001) * sample_value.r;
    } else if (mode >= 1.5) {
        float sample_value = texture(u_glyph, v_uv).r;
        if (mode < 2.5 || mode == 5.0 || mode == 10.0) {
            coverage = sample_value;
        } else {
            float aa = max(fwidth(sample_value), 0.001);
            coverage = smoothstep(0.5 - aa, 0.5 + aa, sample_value);
        }
    } else {
        float radius = clamp(v_params.x, 0.0, 0.5 * min(v_size.x, v_size.y));
        vec2 q = abs((v_uv - 0.5) * v_size) - (0.5 * v_size - radius);
        float dist = length(max(q, vec2(0.0))) + min(max(q.x, q.y), 0.0) - radius;
        float aa = max(fwidth(dist), 0.5);
        if (mode < 0.5) {
            coverage = 1.0 - smoothstep(-aa, aa, dist);
        } else {
            float ring = abs(dist + 0.5 * v_params.y) - 0.5 * v_params.y;
            float sharp = 1.0 - smoothstep(-aa, aa, ring);
            float glow = v_params.z > 0.0
                ? exp(-max(ring, 0.0) / v_params.z) : 0.0;
            coverage = max(sharp, glow * 0.5);
        }
    }
    frag_color = vec4(v_color.rgb, v_color.a * coverage);
}

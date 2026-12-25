#version 300 es
precision highp float;

in highp vec2 v_uv;
flat in int v_focused_hint;
flat in mediump vec2 v_focused_hint_range;
flat in highp ivec2 v_hint_mask_size;
flat in mediump vec3 v_hint_hue, v_focus_hue;
out vec4 frag_color;

uniform sampler2D u_source;
uniform sampler2D u_room;
uniform sampler2D u_mask;
uniform int u_pass;
uniform highp vec2 u_radius;
uniform bool u_soul_hints, u_hint_overlay;
uniform vec4 u_hint_motion;
uniform mediump vec4 u_hint_color;
uniform vec4 u_hint_params;
uniform bool u_encoded_hint_mask;
uniform vec4 u_hint_bounds;
uniform int u_visible_hint_slots;
uniform mediump vec4 u_focus_color;
uniform vec4 u_focus_params;

float ign_dither(vec2 p) {
    return fract(52.9829189 * fract(dot(p, vec2(0.06711056, 0.00583715)))) - 0.5;
}

vec3 bright(highp vec2 uv) {
    vec3 color = texture(u_source, uv).rgb;
    float peak = max(color.r, max(color.g, color.b));
    float pink = smoothstep(0.035, 0.14, color.r - color.g) *
                 smoothstep(0.57, 0.82, color.b / max(color.r, 0.001));
    float warm = smoothstep(0.06, 0.22, color.r - color.b) *
                 smoothstep(0.04, 0.18, color.r - color.g * 0.85);
    return color * (smoothstep(0.56, 0.94, peak) * pink + smoothstep(0.78, 0.98, peak) * warm * 0.34);
}

float hint_mask(vec2 uv, bool focused) {
    if (!u_encoded_hint_mask) return 1.0 - texture(u_room, uv).a;
    ivec2 texel = clamp(ivec2(uv * vec2(v_hint_mask_size)), ivec2(0), v_hint_mask_size - 1);
    float id = texelFetch(u_mask, texel, 0).a;
    bool matches = id >= v_focused_hint_range.x && id < v_focused_hint_range.y;
    return id < 0.6875 && matches == focused ? 1.0 : 0.0;
}

vec3 soul_hint(vec2 uv, bool focused, vec3 hue, float core_white, vec4 params) {
    float center = hint_mask(uv, focused);
    vec2 pixel = vec2(1.0 / 1280.0, 1.0 / 720.0);
    vec2 edge = pixel * params.x;
    float a = hint_mask(uv + vec2(edge.x, 0.0), focused);
    float b = hint_mask(uv - vec2(edge.x, 0.0), focused);
    float c = hint_mask(uv + vec2(0.0, edge.y), focused);
    float d = hint_mask(uv - vec2(0.0, edge.y), focused);
    float core = smoothstep(0.12, 0.80, max(max(a, b), max(c, d)) - min(min(a, b), min(c, d)));
    vec2 offset = pixel * (params.y * 0.6);
    float spread = hint_mask(uv + vec2(offset.x, 0.0), focused) + hint_mask(uv - vec2(offset.x, 0.0), focused) +
                hint_mask(uv + vec2(0.0, offset.y), focused) + hint_mask(uv - vec2(0.0, offset.y), focused);
    vec2 band = pixel * (params.y * 0.30);
    float near_a = hint_mask(uv + vec2(band.x, 0.0), focused);
    float near_b = hint_mask(uv - vec2(band.x, 0.0), focused);
    float near_c = hint_mask(uv + vec2(0.0, band.y), focused);
    float near_d = hint_mask(uv - vec2(0.0, band.y), focused);
    float outer_band = max(0.0, max(max(near_a, near_b), max(near_c, near_d)) - center);
    float inner_band = max(0.0, center - min(min(near_a, near_b), min(near_c, near_d)));
    float halo = spread * (params.z * 0.25) * (1.0 - center)
               + params.w * (outer_band + 0.55 * inner_band);
    if (!u_hint_overlay)
        return mix(hue, vec3(1.0), core_white) * (core * 0.65) + hue * halo;
    float gain = focused ? u_hint_motion.y : u_hint_motion.x;
    float interior = focused ? u_hint_motion.w : u_hint_motion.z;
    return gain * (mix(hue, vec3(1.0), core_white) * (core * 0.65) + hue * (halo + interior * center));
}

void main() {
    highp vec2 uv = vec2(v_uv.x, 1.0 - v_uv.y);
    if (u_pass == 0) {
        vec3 light = vec3(0.0);
        if (!u_hint_overlay) {
            vec4 room = texture(u_room, uv);
            float peak = max(room.r, max(room.g, room.b));
            float spill = 1.0 - smoothstep(0.55, 0.90, peak);
            // Keep the installed window colors while applying bloom to the surrounding room.
            light = texture(u_source, uv).rgb * (0.44 * spill + 0.02);
        }
        if (u_soul_hints && (!u_encoded_hint_mask ||
            (all(greaterThanEqual(uv, u_hint_bounds.xy)) && all(lessThanEqual(uv, u_hint_bounds.zw))))) {
            if (v_focused_hint < 0 || u_visible_hint_slots != (1 << v_focused_hint))
                light += soul_hint(uv, false, v_hint_hue, u_hint_color.a, u_hint_params);
            if (v_focused_hint >= 0)
                light += soul_hint(uv, true, v_focus_hue, u_focus_color.a, u_focus_params);
        }
        if (!u_hint_overlay)
            light = max(vec3(0.0), light + ign_dither(gl_FragCoord.xy) / 255.0);
        frag_color = vec4(light, 0.0);
        return;
    }
    highp vec2 dx = vec2(u_radius.x, 0.0);
    highp vec2 dy = vec2(0.0, u_radius.y);
    if (u_pass == 1) {
        vec3 glow = bright(uv) * 0.5
                  + (bright(uv + dx) + bright(uv - dx) +
                     bright(uv + dy) + bright(uv - dy)) * 0.125;
        frag_color = vec4(glow, 1.0);
        return;
    }

    vec4 center = texture(u_source, uv);
    vec4 diagonals = texture(u_source, uv + dx + dy) + texture(u_source, uv + dx - dy) +
                     texture(u_source, uv - dx + dy) + texture(u_source, uv - dx - dy);
    if (u_pass == 2) {
        frag_color = center * 0.5 + diagonals * 0.125;
    } else if (u_pass == 3) {
        vec4 cross_taps = texture(u_source, uv + dx) + texture(u_source, uv - dx) +
                          texture(u_source, uv + dy) + texture(u_source, uv - dy);
        frag_color = (center * 0.25 + cross_taps * 0.125 + diagonals * 0.0625) * 0.55;
    } else {
        vec4 cross_taps = texture(u_source, uv + dx) + texture(u_source, uv - dx) +
                          texture(u_source, uv + dy) + texture(u_source, uv - dy);
        frag_color = center * 0.24 + cross_taps * 0.12 + diagonals * 0.07;
    }
}

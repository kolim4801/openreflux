#version 300 es
precision mediump float;

in vec2 v_uv;
flat in int v_focused_hint;
flat in vec2 v_focused_hint_range;
flat in highp ivec2 v_hint_mask_size;
flat in vec3 v_hint_hue, v_focus_hue;
out vec4 frag_color;

uniform sampler2D u_source;
uniform sampler2D u_room;
uniform sampler2D u_mask;
uniform bool u_filter;
uniform vec2 u_radius;
uniform bool u_soul_hints, u_hint_overlay;
uniform vec4 u_hint_motion;
uniform vec4 u_hint_color;
uniform vec4 u_hint_params;
uniform bool u_encoded_hint_mask;
uniform vec4 u_hint_bounds;
uniform int u_visible_hint_slots;
uniform vec4 u_focus_color;
uniform vec4 u_focus_params;

vec3 bright(vec2 uv) {
    vec3 color = texture(u_source, uv).rgb;
    float peak = max(color.r, max(color.g, color.b));
    // Backlights carry red and blue together. Reject white reflections and warm candle hues.
    float pink = smoothstep(0.035, 0.14, color.r - color.g) *
                 smoothstep(0.57, 0.82, color.b / max(color.r, 0.001));
    return color * (smoothstep(0.65, 0.96, peak) * pink);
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
    vec2 uv = vec2(v_uv.x, 1.0 - v_uv.y);
    if (!u_filter) {
        vec3 light = vec3(0.0);
        if (!u_hint_overlay) {
            vec4 room = texture(u_room, uv);
            float peak = max(room.r, max(room.g, room.b));
            float spill = 1.0 - smoothstep(0.55, 0.90, peak);
            // Keep the installed window colors while applying bloom to the surrounding room.
            light = texture(u_source, uv).rgb * (0.48 * spill);
        }
        if (u_soul_hints && (!u_encoded_hint_mask ||
            (all(greaterThanEqual(uv, u_hint_bounds.xy)) && all(lessThanEqual(uv, u_hint_bounds.zw))))) {
            if (v_focused_hint < 0 || u_visible_hint_slots != (1 << v_focused_hint))
                light += soul_hint(uv, false, v_hint_hue, u_hint_color.a, u_hint_params);
            if (v_focused_hint >= 0)
                light += soul_hint(uv, true, v_focus_hue, u_focus_color.a, u_focus_params);
        }
        frag_color = vec4(light, 0.0);
        return;
    }
    vec2 dx = vec2(u_radius.x, 0.0);
    vec2 dy = vec2(0.0, u_radius.y);
    vec3 glow = bright(uv) * 0.25
              + (bright(uv + dx) + bright(uv - dx) +
                 bright(uv + dy) + bright(uv - dy)) * 0.125
              + (bright(uv + dx + dy) + bright(uv + dx - dy) +
                 bright(uv - dx + dy) + bright(uv - dx - dy)) * 0.0625;
    frag_color = vec4(glow, 1.0);
}

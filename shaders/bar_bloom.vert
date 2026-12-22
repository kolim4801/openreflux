#version 300 es
precision mediump float;
precision mediump int;

in highp vec2 a_pos, a_uv;
out highp vec2 v_uv;
flat out int v_focused_hint;
flat out vec2 v_focused_hint_range;
flat out highp ivec2 v_hint_mask_size;
flat out vec3 v_hint_hue, v_focus_hue;

uniform sampler2D u_mask;
uniform bool u_filter, u_encoded_hint_mask;
uniform int u_reference_focus_slot, u_visible_hint_slots;
uniform vec2 u_focus_aperture;
uniform vec4 u_hint_color, u_focus_color;

int nearby_hint(vec2 uv) {
    ivec2 size = v_hint_mask_size;
    ivec2 texel = clamp(ivec2(uv * vec2(size)), ivec2(0), size - 1);
    int code = int(texelFetch(u_mask, texel, 0).a * 8.0 + 0.5);
    return code < 6 && (code & 1) == 0 ? code >> 1 : -1;
}

int focused_hint() {
    if (u_reference_focus_slot >= -1) {
        int slot = u_reference_focus_slot;
        return slot >= 0 && (u_visible_hint_slots & (1 << slot)) != 0 ? slot : -1;
    }
    // Search only the visible geometry near the camera ray, in order of screen distance.
    vec2 center = vec2(0.5);
    int slot = nearby_hint(center);
    if (slot >= 0) return slot;
    vec2 radius = u_focus_aperture * 0.75;
    for (int i = 0; i < 4; ++i) {
        vec2 direction = i < 2 ? vec2(1.0, 0.0) : vec2(0.0, 1.0);
        slot = nearby_hint(center + (i % 2 == 0 ? 1.0 : -1.0) * radius * direction);
        if (slot >= 0) return slot;
    }
    return -1;
}

vec3 hint_hue(vec3 color) {
    float peak = max(max(color.r, max(color.g, color.b)), 0.01);
    return pow(color / peak, vec3(1.0 / 2.2));
}

void main() {
    v_uv = a_uv;
    gl_Position = vec4(a_pos, 0.0, 1.0);
    // These are constant over the quad. Resolve the focus without a per-pixel search or a CPU readback.
    bool use_mask = !u_filter && u_encoded_hint_mask;
    v_hint_mask_size = use_mask ? textureSize(u_mask, 0) : ivec2(1);
    v_focused_hint = use_mask ? focused_hint() : -1;
    float first = float(v_focused_hint) * 0.25 - 0.0625;
    v_focused_hint_range = vec2(first, first + 0.25);
    v_hint_hue = hint_hue(u_hint_color.rgb);
    v_focus_hue = hint_hue(u_focus_color.rgb);
}

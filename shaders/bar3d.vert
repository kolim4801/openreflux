#version 300 es
precision highp float;

in vec3 a_pos;
in vec3 a_norm;
in vec2 a_uv;
in vec2 a_lm_uv;
in vec3 a_material_tint;
in uvec2 a_material;
in vec4 a_prologue_entry;
in vec4 a_prologue_table;
in vec4 a_entry_normal;
in vec4 a_entry_light;
uniform mat4 u_mvp;
uniform int u_prologue_light;
out vec2 v_uv;
out vec2 v_lm_uv;
out vec3 v_norm;
out vec3 v_pos;
out mediump vec3 v_entry_normal;
out mediump vec4 v_entry_light;
flat out mediump int v_surface_layer;
flat out vec3 v_material_tint;
flat out vec3 v_material_tint_srgb;
flat out uvec2 v_material;
#if defined(RFX_FREE_MOBILE_BAR) || defined(RFX_VERTEX_ROOM_FOG)
#include "room_fog.glsl"
out float v_mobile_fog_transmittance;
#endif
#ifndef RFX_FREE_MOBILE_BAR
uniform bool u_use_model;
uniform mat4 u_model;
#endif

void main() {
    vec4 position = vec4(a_pos, 1.0);
    vec3 normal = a_norm;
#ifndef RFX_FREE_MOBILE_BAR
    if (u_use_model) {
        position = u_model * position;
        normal = mat3(u_model) * normal;
    }
#endif
    gl_Position = u_mvp * position;
    v_uv = a_uv;
    v_lm_uv = a_lm_uv;
    v_norm = u_prologue_light == 1 ? a_prologue_entry.rgb : u_prologue_light == 2 ? a_prologue_table.rgb : normal;
    v_pos = position.xyz;
#if defined(RFX_FREE_MOBILE_BAR) || defined(RFX_VERTEX_ROOM_FOG)
    v_mobile_fog_transmittance = room_transmittance(position.xyz);
#endif
    v_entry_normal = a_entry_normal.xyz;
    v_surface_layer = int(round(127.0 * a_entry_normal.w)) - 1;
    v_entry_light = a_entry_light;
    v_material_tint = a_material_tint;
    v_material_tint_srgb = pow(max(a_material_tint, vec3(0.0)), vec3(1.0 / 2.2));
    v_material = a_material;
}

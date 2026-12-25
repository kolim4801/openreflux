#version 300 es
precision highp float;

#if defined(RFX_FREE_MOBILE_BAR) || defined(RFX_VERTEX_ROOM_FOG)
uniform bool u_has_room_fog;
uniform vec3 u_room_fog_color;
in float v_mobile_fog_transmittance;
float room_transmittance(vec3 point) { return v_mobile_fog_transmittance; }
vec3 room_atmosphere(vec3 base, vec3 point) {
    return mix(u_room_fog_color, base, v_mobile_fog_transmittance);
}
#elif defined(RFX_RESTROOM_ONLY)
const bool u_has_room_fog = false;
vec3 room_atmosphere(vec3 base, vec3 point) { return base; }
#else
#include "room_fog.glsl"
#endif

// The mobile bar has baked geometry and no prologue or duel passes in this program.
#ifdef RFX_FREE_MOBILE_BAR
const bool u_mobile_layout = true;
const bool u_bar_lighting = true;
const bool u_hide_entry_overlap = false;
const int u_entry_detail = 0;
const int u_bar_look = 1;
const int u_shaft_part = 0;
const bool u_is_prop = true;
const int u_room_id = 0;
const bool u_has_restroom_tex = false;
const bool u_use_prologue_spot = false;
const int u_duel_spot_count = 0;
const float u_duel_fg_z = -1000.0;
#elif defined(RFX_FREE_BAR_LIT)
const bool u_mobile_layout = false;
const bool u_bar_lighting = true;
const bool u_hide_entry_overlap = false;
const int u_entry_detail = 0;
const int u_bar_look = 1;
const int u_shaft_part = 0;
const bool u_is_prop = true;
const int u_room_id = 0;
const bool u_has_restroom_tex = false;
const bool u_use_prologue_spot = false;
const int u_duel_spot_count = 0;
const float u_duel_fg_z = -1000.0;
#elif defined(RFX_RESTROOM_ONLY)
const bool u_mobile_layout = false;
const bool u_bar_lighting = false;
const bool u_hide_entry_overlap = false;
const int u_entry_detail = 0;
const int u_bar_look = 0;
const int u_shaft_part = 0;
const int u_room_id = 1;
const bool u_use_prologue_spot = false;
const int u_duel_spot_count = 0;
const float u_duel_fg_z = -1000.0;
uniform bool u_is_prop;
uniform bool u_has_restroom_tex;
uniform int u_restroom_candles;
uniform sampler2D u_restroom_tiles;
#else
uniform bool u_mobile_layout;
uniform bool u_bar_lighting;
uniform bool u_hide_entry_overlap;
uniform int u_entry_detail;
uniform int u_bar_look;
uniform int u_shaft_part;
uniform bool u_is_prop;
uniform int u_room_id;
uniform bool u_has_restroom_tex;
uniform int u_restroom_candles;
uniform sampler2D u_restroom_tiles;
uniform bool u_use_prologue_spot;
uniform int u_duel_spot_count;
uniform float u_duel_fg_z;
#endif

in vec2 v_uv;
in vec2 v_lm_uv;
in vec3 v_norm;
in vec3 v_pos;
in mediump vec3 v_entry_normal;
in mediump vec4 v_entry_light;
flat in mediump int v_surface_layer;
flat in vec3 v_material_tint;
flat in vec3 v_material_tint_srgb;
flat in highp uvec2 v_material;
uniform sampler2D u_tex_diff;
uniform mediump sampler2DArray u_tex_array;
uniform mediump sampler2DArray u_entry_normals;
uniform int u_normal_layer;
uniform vec3 u_view_eye;
uniform bool u_bar_shadows;
uniform int u_soul_hint_slots;
uniform float u_soul_focus_reach;
uniform mediump sampler3D u_shadow_volume;
uniform vec3 u_shadow_origin, u_shadow_inv_size;
uniform vec4 u_bar_viewport;
uniform sampler2D u_tex_lm;
uniform bool u_has_gallery_light;
uniform mediump sampler2D u_gallery_light;
uniform vec2 u_gallery_origin, u_gallery_inv_size;
uniform float u_time;
uniform int u_material_flags;
uniform vec3 u_material_tint;
// Fog start/end are window-space depth values in [0, 1].
uniform vec2 u_fog_range;
uniform vec4 u_duel_sun_color, u_duel_sun_direction;
uniform vec4 u_duel_spots[36];
uniform vec3 u_spot_position;
uniform vec3 u_spot_color, u_spot_cone;
uniform vec3 u_shaft_eye, u_shaft_lamp;
uniform vec4 u_shaft_profile;
uniform vec2 u_shaft_fades;
out vec4 frag_color;

float ign_dither(vec2 p) {
    return fract(52.9829189 * fract(dot(p, vec2(0.06711056, 0.00583715)))) - 0.5;
}

vec3 spotlight(vec3 base, vec3 albedo) {
    vec3 surface = cross(dFdx(v_pos), dFdy(v_pos));
    vec3 ray = u_spot_position - v_pos;
    if (ray.y <= 0.0) return base;
    float height_squared = ray.y * ray.y;
    float radial = dot(ray.xz, ray.xz);
    if (radial >= u_spot_cone.y * height_squared) return base;
    float cone = 1.0 - smoothstep(u_spot_cone.x * height_squared, u_spot_cone.y * height_squared, radial);
    float distance_squared = height_squared + radial;
    float incidence = abs(dot(surface, ray)) * inversesqrt(max(1e-14, dot(surface, surface)) * distance_squared);
    float intensity = u_spot_cone.z * 0.001 * incidence / max(0.1, distance_squared);
    vec3 tint = mix(u_spot_color, vec3(1.0, 0.94, 0.86), 0.72);
    vec3 exposed = albedo * (1.0 + 1.95 * intensity);
    float reflection = 0.50 * smoothstep(1.25, 1.85, intensity);
    vec3 highlight = mix(clamp(exposed, 0.0, 1.0), vec3(1.0), reflection) * tint;
    return mix(base, max(base, highlight), min(1.0, intensity) * cone);
}

vec3 aces_filmic(vec3 x) {
    return clamp((x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14), 0.0, 1.0);
}

vec3 duel_light() {
    vec3 surface = cross(dFdx(v_pos),dFdy(v_pos));
    vec3 normal = surface * inversesqrt(max(1e-14,dot(surface,surface)));
    vec3 sum = vec3(0.036, 0.011, 0.022);
    sum += u_duel_sun_color.rgb * abs(dot(normal,u_duel_sun_direction.xyz));
    for (int i = 0; i < u_duel_spot_count; ++i) {
        vec4 spot = u_duel_spots[3*i];
        vec4 direction = u_duel_spots[3*i+1];
        vec4 power = u_duel_spots[3*i+2];
        vec3 ray = spot.xyz - v_pos;
        float d2 = dot(ray,ray);
        float radius2 = abs(spot.w);
        if (d2 >= radius2 || d2 < .0001) continue;
        ray *= inversesqrt(d2);
        float cone = clamp((dot(-ray,direction.xyz) - power.w) / (direction.w - power.w),0.0,1.0);
        float edge = 1.0 - d2 / radius2;
        float amount = abs(dot(normal,ray)) * cone * cone * edge * edge;
        if (spot.w > 0.0) amount /= max(.25,d2);
        sum += power.rgb * amount;
    }
    return pow(aces_filmic(sum * 1.16), vec3(1.0 / 2.2));
}

vec3 entry_surface(vec3 lit, vec3 albedo) {
    vec3 dx = dFdx(v_pos), dy = dFdy(v_pos);
    vec2 ux = dFdx(v_uv), uy = dFdy(v_uv);
    bool relief_only = u_entry_detail == 2;
    if (relief_only && v_surface_layer < 0) return lit * (1.0 - 0.72 * v_entry_light.w);
    vec3 n = normalize(v_entry_normal);
    vec3 lamp = normalize(v_entry_light.xyz);
    float determinant = ux.x * uy.y - uy.x * ux.y;
    vec3 t = (dx * uy.y - dy * ux.y) * sign(determinant);
    t -= n * dot(t,n);
    vec3 mapped = n;
    if (dot(t,t) > 1e-14 && abs(determinant) > 1e-12) {
        t = normalize(t);
        vec3 raw_b = (dy * ux.x - dx * uy.x) * sign(determinant);
        vec3 b = cross(n,t);
        b *= dot(b,raw_b) < 0.0 ? -1.0 : 1.0;
        float slot = float(relief_only ? v_surface_layer : u_mobile_layout ? int(v_material.x) : u_normal_layer);
        vec2 shift = 2.0 * (textureLod(u_entry_normals,vec3(v_uv,slot),0.0).rg - vec2(128.0 / 255.0));
        float z = sqrt(max(0.01,1.0 - dot(shift,shift)));
        mapped = normalize(t * shift.x + b * shift.y + n * z);
    }
    float normal_light = max(dot(mapped,lamp),0.0);
    float base_light = max(dot(n,lamp),0.0);
    float relief = 1.0 + 0.56 * (normal_light - base_light);
    if (relief_only) return lit * relief * (1.0 - 0.72 * v_entry_light.w);
    vec3 view = normalize(u_view_eye - v_pos);
    float fresnel = 1.0 - clamp(dot(mapped,view),0.0,1.0);
    float rim = smoothstep(0.62,0.96,fresnel) * (0.25 + 0.75 * normal_light);
    vec3 half_vector = lamp + view;
    half_vector *= inversesqrt(max(1e-10,dot(half_vector,half_vector)));
    float gloss = smoothstep(0.88,0.99,dot(mapped,half_vector)) * (0.25 + 0.75 * normal_light);
    vec3 reflection = mix(vec3(0.94,0.89,0.93),albedo,0.28);
    return lit * relief + reflection * (0.045 * rim + 0.077 * gloss);
}

// The broad reflection approximates bounced room light on the installed mirror.
float mirror_reflection() {
    // A mirror on this wall flips the view ray in Z. The probe varies in X and Y.
    vec2 ray = normalize(v_pos - u_view_eye).xy;
    float height = 1.0 - smoothstep(0.08, 0.60, ray.y);
    float sides = 1.0 - 0.55 * smoothstep(0.04, 0.52, abs(ray.x + 0.03));
    vec2 screen = 2.0 * (gl_FragCoord.xy - u_bar_viewport.xy) * u_bar_viewport.zw - 1.0;
    float edge = 0.25 * screen.x * screen.x;
    float upper = 0.54 * smoothstep(0.43, 0.93, screen.y) * (0.13 + 0.82 * abs(screen.x));
    return height * sides * (1.0 - edge - upper);
}

vec3 bar_finish(vec3 rgb, bool emissive) {
    if (u_bar_look == 0) return rgb;
    vec2 centered = 2.0 * (gl_FragCoord.xy - u_bar_viewport.xy) * u_bar_viewport.zw - 1.0;
    bool entry = u_bar_look == 2;
    vec3 tint = entry ? (emissive ? vec3(0.76, 0.28, 0.66) : vec3(1.20, 0.98, 1.06))
                      : (emissive ? vec3(1.06, 0.86, 1.04) : vec3(1.16, 0.84, 1.02));
    float falloff = entry ? 1.0 - 0.46 * smoothstep(0.32, 1.60, dot(centered, centered))
                          : 1.0 - 0.22 * smoothstep(0.35, 1.65, dot(centered, centered));
    vec3 graded = clamp(rgb * tint * falloff, 0.0, 1.0);
    if (entry && !emissive) {
        graded = pow(max(graded, vec3(0.0)), vec3(1.12));
    } else if (!entry && !emissive) {
        // Keep the darkest occlusion and highlights while restoring the warm fill on dim surfaces.
        float peak = max(graded.r, max(graded.g, graded.b));
        float fill = clamp(min((peak - 0.01) * 25.0, (0.25 - peak) * 8.333333), 0.0, 1.0);
        graded += vec3(0.014, 0.008, 0.012) * fill;
        graded = mix(graded, graded * graded * (3.0 - 2.0 * graded), 0.18);
    }
    return graded;
}

#if !defined(RFX_FREE_MOBILE_BAR) && !defined(RFX_FREE_BAR_LIT)
float branch_distance(vec2 p, vec2 a, vec2 b, vec2 widths) {
    vec2 axis = b - a;
    float t = clamp(dot(p - a, axis) / dot(axis, axis), 0.0, 1.0);
    return length(p - mix(a, b, t)) - mix(widths.x, widths.y, t);
}

float restroom_branches(vec2 p, float softness) {
    p += 0.018 * sin(p.yx * vec2(17.0, 13.0) + vec2(0.4, 1.3));
    float d = branch_distance(p, vec2(-1.10, -0.79), vec2(-0.55, -0.36), vec2(0.085, 0.061));
    d = min(d, branch_distance(p, vec2(-0.55, -0.36), vec2(-0.22, 0.23), vec2(0.061, 0.040)));
    d = min(d, branch_distance(p, vec2(-0.22, 0.23), vec2(0.47, 0.47), vec2(0.040, 0.023)));
    d = min(d, branch_distance(p, vec2(0.47, 0.47), vec2(0.87, 0.80), vec2(0.023, 0.004)));
    d = min(d, branch_distance(p, vec2(-0.22, 0.23), vec2(-0.35, 0.68), vec2(0.034, 0.020)));
    d = min(d, branch_distance(p, vec2(-0.35, 0.68), vec2(-0.18, 1.04), vec2(0.020, 0.004)));
    d = min(d, branch_distance(p, vec2(-0.55, -0.36), vec2(0.14, -0.25), vec2(0.038, 0.023)));
    d = min(d, branch_distance(p, vec2(0.14, -0.25), vec2(0.56, 0.05), vec2(0.023, 0.004)));
    d = min(d, branch_distance(p, vec2(0.14, -0.25), vec2(0.59, -0.39), vec2(0.016, 0.003)));
    d = min(d, branch_distance(p, vec2(0.47, 0.47), vec2(0.51, 0.83), vec2(0.018, 0.004)));
    return 1.0 - smoothstep(-softness, softness, d);
}
#endif

void main() {
#if !defined(RFX_FREE_MOBILE_BAR) && !defined(RFX_FREE_BAR_LIT) && !defined(RFX_RESTROOM_ONLY)
    if (u_duel_fg_z > -100.0 && (v_pos.z < u_duel_fg_z || v_pos.y > 1.68 || abs(v_pos.x) > 2.35)) discard;
#endif
#ifndef RFX_RESTROOM_ONLY
    if (u_shaft_part != 0) {
        if (u_shaft_part == 1) {
            float height = clamp((v_pos.y - u_shaft_profile.x) / (u_shaft_profile.y - u_shaft_profile.x), 0.0, 1.0);
            float fade = clamp(height * u_shaft_fades.x, 0.0, 1.0) *
                         clamp((1.0 - height) * u_shaft_fades.y, 0.0, 1.0);
            float edge = pow(clamp(abs(dot(normalize(v_norm), normalize(u_shaft_eye - v_pos))), 0.0, 1.0),
                             u_shaft_profile.w);
            frag_color = vec4(u_spot_color * (0.26 * u_shaft_profile.z * fade * edge) * room_transmittance(v_pos), 1.0);
        } else {
            frag_color = vec4(u_shaft_lamp / (1.0 + u_shaft_lamp) * 0.6 * room_transmittance(v_pos), 1.0);
        }
        return;
    }
#endif
    float dither = ign_dither(gl_FragCoord.xy) / 255.0;
    if (u_hide_entry_overlap && u_mobile_layout && (v_material.y & 8u) != 0u) discard;
    vec4 diffuse = vec4(1.0);
    if (u_is_prop || u_room_id != 1 || !u_has_restroom_tex)
        diffuse = u_mobile_layout ? texture(u_tex_array, vec3(v_uv, float(v_material.x)))
                                  : texture(u_tex_diff, v_uv);
    float fog = smoothstep(u_fog_range.x, max(u_fog_range.y, u_fog_range.x + 0.0001),
                           gl_FragCoord.z);
    vec3 fog_color = u_room_id == 0 ? vec3(0.038, 0.063, 0.073) : vec3(0.16, 0.015, 0.035);
    if (u_is_prop) {
        int flags = u_mobile_layout ? int(v_material.y) : u_material_flags;
#ifndef RFX_BAR_OPAQUE
        if ((flags & 1) != 0 && diffuse.a < 0.5) discard;
#endif
        if ((flags & 4) != 0) {
            vec3 base_tint = u_mobile_layout ? v_material_tint : u_material_tint;
            vec3 radiance = base_tint * diffuse.rgb * (u_duel_spot_count > 0 ? 0.20 : 0.30);
            vec3 compression = radiance;
            if (u_bar_look == 1) {
                // A shared highlight limit preserves the tint of the installed light planes.
                float peak = max(radiance.r, max(radiance.g, radiance.b));
                compression = mix(radiance, vec3(peak), 0.085);
            }
            vec3 glow = pow(radiance / (1.0 + compression), vec3(1.0 / 2.2));
            vec3 out_glow = room_atmosphere(glow, v_pos);
            frag_color = vec4(clamp(bar_finish(out_glow, true) + dither, 0.0, 1.0), 1.0);
            return;
        }
#ifdef RFX_FREE_BAR_LIT
        vec3 tint = u_material_tint;
#else
        vec3 tint = u_mobile_layout ? v_material_tint_srgb : pow(max(u_material_tint, vec3(0.0)), vec3(1.0 / 2.2));
#endif
        vec3 albedo = diffuse.rgb * tint;
        if (u_bar_look == 1 && (flags & 48) != 0) {
            float reflection = mirror_reflection();
            vec3 reflected;
            if ((flags & 16) != 0) {
                reflected = vec3(0.024, 0.022, 0.030) + vec3(0.47, 0.50, 0.52) * reflection;
            } else {
                vec3 baked = albedo * v_norm;
                // Keep the frame's texture and a broad metallized highlight in the reflection.
                float shape = min(1.0, 0.58 + dot(v_norm, vec3(0.50, 1.05, 0.15)));
                reflected = baked * 0.72 + reflection * shape *
                            (albedo * vec3(1.40, 1.19, 1.10) + vec3(0.15, 0.27, 0.24));
            }
            vec3 ambient = u_has_room_fog ? room_atmosphere(reflected, v_pos) : mix(reflected, fog_color, fog);
            frag_color = vec4(clamp(bar_finish(ambient, false) + dither, 0.0, 1.0), 1.0);
            return;
        }
        vec3 illumination = vec3(1.0);
        if ((flags & 2) == 0) {
            if (u_duel_spot_count > 0) {
                illumination = duel_light();
            } else if (u_has_gallery_light && (flags & 64) != 0) {
                illumination = texture(u_gallery_light, (v_pos.xy - u_gallery_origin) * u_gallery_inv_size).rgb;
            } else if (u_bar_lighting) {
                illumination = v_norm;
                if (u_bar_shadows)
                    illumination *= texture(u_shadow_volume, (v_pos - u_shadow_origin) * u_shadow_inv_size).r;
            } else {
#if !defined(RFX_FREE_MOBILE_BAR) && !defined(RFX_FREE_BAR_LIT)
                if (u_room_id == 1) {
                    vec3 n = v_norm * inversesqrt(max(1e-10, dot(v_norm, v_norm)));
                    vec3 moon = normalize(vec3(-0.82, 0.44, 0.36));
                    float ndl = max(0.0, dot(n, moon));
                    float rim = pow(clamp(1.0 - abs(n.z), 0.0, 1.0), 2.2) * (0.35 + 0.65 * max(0.0, -n.x));
                    illumination = vec3(0.09, 0.08, 0.18) + vec3(0.28, 0.30, 0.46) * (0.22 + 0.78 * ndl)
                                 + vec3(0.09, 0.11, 0.20) * rim;
                    for (int i = 0; i < u_restroom_candles; ++i) {
                        vec3 off = v_pos - vec3((float(i) - 1.0) * 0.27, i == 1 ? 2.68 : 2.56, -2.50);
                        illumination += exp(-2.8 * dot(off, off)) * vec3(0.14, 0.08, 0.04)
                                      * (0.78 + 0.15 * sin(u_time * 7.3 + float(i) * 2.4)
                                              + 0.09 * sin(u_time * 13.1 + float(i) * 4.1));
                    }
                } else
#endif
                {
                    vec3 lamp = normalize(vec3(0.3, 0.8, 0.6));
                    illumination = vec3(0.52 + 0.48 * max(0.0, dot(normalize(v_norm), lamp)));
                }
            }
        }
        vec3 lit = albedo * illumination;
        if (u_entry_detail != 0 && (flags & 2) == 0)
            lit = entry_surface(lit, albedo);
        if (u_use_prologue_spot) lit = spotlight(lit, albedo);
        vec3 ambient = u_has_room_fog ? room_atmosphere(lit, v_pos) : mix(lit, fog_color, fog);
#if !defined(RFX_FREE_MOBILE_BAR) && !defined(RFX_FREE_BAR_LIT)
        if (u_room_id == 1) {
            vec3 view = u_view_eye - v_pos;
            float view_length2 = dot(view, view);
            float normal_length2 = dot(v_norm, v_norm);
            if (dot(u_view_eye, u_view_eye) > 1e-10 && view_length2 > 1e-10 && normal_length2 > 1e-10) {
                vec3 n = v_norm * inversesqrt(normal_length2);
                float ink = 1.0 - 0.72 * smoothstep(0.55, 0.92, 1.0 - abs(dot(n, view * inversesqrt(view_length2))));
                ambient *= ink;
            }
        }
#endif
        float coverage = 1.0;
        int hint_slot = (flags >> 8) & 3;
        if ((u_soul_hint_slots & (1 << hint_slot)) != 0 && (flags & 128) != 0) {
            coverage = 0.0;
            if (u_soul_focus_reach > 0.0) {
                // Keep one reach bit beneath the slot bits, with 1.0 reserved for the room.
                float slot = float(hint_slot) * 0.25;
                float far_bit = distance(u_view_eye, v_pos) > u_soul_focus_reach ? 0.125 : 0.0;
                coverage = slot + far_bit;
            }
        }
        if ((u_bar_look != 0 || u_duel_spot_count > 0) && (flags & 48) == 0) {
            vec3 gsurf = cross(dFdx(v_pos), dFdy(v_pos));
            float edge_c = smoothstep(0.18, 0.42, length(fwidth(albedo)));
            float glen2 = dot(gsurf, gsurf);
            float sil = 0.0;
            if (dot(u_view_eye, u_view_eye) > 1e-10) {
                vec3 vd = u_view_eye - v_pos;
                float vd2 = dot(vd, vd);
                float denom = glen2 * vd2;
                if (denom > 1e-24) {
                    float ndv = abs(dot(gsurf, vd)) * inversesqrt(denom);
                    sil = 1.0 - smoothstep(0.08, 0.24, ndv);
                }
            }
            float a_peak = max(albedo.r, max(albedo.g, albedo.b));
            float vis = smoothstep(0.04, 0.16, a_peak) * (1.0 - fog);
            float outline = max(sil * 0.72, edge_c * 0.55) * vis;
            ambient *= (1.0 - 0.58 * outline);
        }
        frag_color = vec4(clamp(bar_finish(ambient, false) + dither, 0.0, 1.0), coverage);
        return;
    }
    vec3 lightmap = texture(u_tex_lm, v_lm_uv).rgb;
#if !defined(RFX_FREE_MOBILE_BAR) && !defined(RFX_FREE_BAR_LIT)
    if (u_room_id == 1 && u_has_restroom_tex) {
        bool side_wall = abs(v_norm.x) > abs(v_norm.z);
        float along = side_wall ? v_pos.z : v_pos.x;
        bool horizontal = abs(v_norm.y) > 0.5;
        vec2 uv = horizontal ? v_pos.xz * 0.75 : vec2(along, v_pos.y) * 0.65;
        diffuse = horizontal ? texture(u_restroom_tiles, fract(uv)) : texture(u_tex_diff, fract(uv));
        float candle = 0.0;
        for (int i = 0; i < u_restroom_candles; ++i) {
            vec3 offset = v_pos - vec3((float(i) - 1.0) * 0.27, i == 1 ? 2.68 : 2.56, -2.50);
            candle += exp(-1.9 * dot(offset, offset)) *
                      (0.78 + 0.15 * sin(u_time * 7.3 + float(i) * 2.4)
                            + 0.09 * sin(u_time * 13.1 + float(i) * 4.1));
        }
        vec3 lighting = vec3(0.085, 0.080, 0.185) + vec3(0.16, 0.09, 0.04) * candle;
        bool left_wall = !horizontal && side_wall && v_pos.x < -1.85;
        bool right_wall = !horizontal && side_wall && v_pos.x > 1.85;
        bool back_wall = !horizontal && !side_wall && v_pos.z < -2.45;
        bool moonlit_floor = horizontal && v_pos.y < 0.05;
        if (right_wall) {
            vec2 rpane = vec2((v_pos.z + 1.85) / 0.78, (v_pos.y - 1.28 + (v_pos.z + 1.85) * 0.48) / 0.86);
            float rbox = max(abs(rpane.x), abs(rpane.y));
            float rmull = smoothstep(0.04, 0.075, min(abs(rpane.x), abs(rpane.y + 0.06)));
            float rglass = (1.0 - smoothstep(0.84, 1.0, rbox)) * rmull;
            if (rglass > 0.0) {
                float branches = restroom_branches(rpane, 0.075);
                float noise = 0.5 + 0.5 * sin(v_pos.z * 57.0 + sin(v_pos.y * 39.0)) *
                                          sin(v_pos.y * 69.0 - v_pos.z * 23.0);
                rglass *= (1.0 - 0.72 * branches) * (0.88 + 0.22 * noise);
                lighting += vec3(0.16, 0.18, 0.36) * rglass;
            }
        }
        if (back_wall) lighting += vec3(0.03, 0.035, 0.08) * (1.0 - smoothstep(-2.0, 2.0, v_pos.x));
        if (moonlit_floor) lighting += vec3(0.06, 0.08, 0.16) * (1.0 - smoothstep(-1.8, 1.6, v_pos.x));
        if (moonlit_floor) lighting *= 0.55;
        vec3 lit = diffuse.rgb * lighting * mix(vec3(1.0), lightmap, 0.16);
        if (!horizontal && v_pos.y < 0.80) {
            float panels = smoothstep(0.42, 0.48, abs(fract(along * 1.45) - 0.5));
            vec3 wood = mix(vec3(0.045, 0.025, 0.045), vec3(0.024, 0.012, 0.025), panels);
            wood *= 1.0 - 0.45 * smoothstep(0.66, 0.71, v_pos.y);
            wood = mix(wood, vec3(0.11, 0.06, 0.09), smoothstep(0.71, 0.72, v_pos.y));
            lit = mix(lit, wood, 1.0 - smoothstep(0.75, 0.79, v_pos.y));
        }
        if (!horizontal) lit *= 1.0 - 0.82 * smoothstep(2.25, 3.15, v_pos.y);
        if (horizontal && v_pos.y > 2.5) lit = vec3(0.015, 0.015, 0.040);
        if (left_wall) {
            vec2 pane = (v_pos.zy - vec2(-1.42, 1.44)) / vec2(0.58, 0.96);
            float arch = pane.y > 0.35 ? length(vec2(pane.x, (pane.y - 0.35) / 0.65)) : abs(pane.x);
            float edge_d = max(arch, max(0.0, -pane.y));
            float outline = 1.0 - smoothstep(0.96, 1.0, edge_d);
            float glass = (1.0 - smoothstep(0.84, 0.90, edge_d)) * smoothstep(0.045, 0.08, min(abs(pane.x), abs(pane.y + 0.06)));
            vec3 pane_color = mix(vec3(0.56, 0.72, 0.94), vec3(0.84, 0.92, 1.0), 0.5 + 0.5 * smoothstep(-0.7, 0.7, pane.y));
            float branches = restroom_branches(pane, max(0.006, 0.5 * length(fwidth(pane))));
            pane_color = mix(pane_color, vec3(0.013, 0.012, 0.026), branches);
            lit = mix(lit, mix(vec3(0.012, 0.013, 0.030), pane_color, glass), outline);
            float sill = (1.0 - smoothstep(0.075, 0.105, abs(pane.y + 0.94))) *
                         (1.0 - smoothstep(1.04, 1.10, abs(pane.x)));
            lit = mix(lit, vec3(0.008, 0.008, 0.018), sill);
        }
        vec3 color = mix(lit, vec3(0.04, 0.04, 0.09), fog * 0.18);
        frag_color = vec4(clamp(color + dither, 0.0, 1.0), 1.0);
        return;
    }
#endif
    vec3 detail;
    if (abs(v_norm.y) > 0.5) {
#if !defined(RFX_FREE_MOBILE_BAR) && !defined(RFX_FREE_BAR_LIT)
        if (u_room_id == 1) {
            vec2 tile = floor(v_pos.xz * 2.0);
            float checker = mod(tile.x + tile.y, 2.0);
            vec2 seam = abs(fract(v_pos.xz * 2.0) - 0.5);
            float grout = smoothstep(0.46, 0.5, max(seam.x, seam.y));
            detail = mix(mix(vec3(0.23, 0.20, 0.18), vec3(0.07, 0.045, 0.045), checker),
                         vec3(0.035, 0.025, 0.025), grout);
        } else
#endif
        if (u_room_id == 2) {
            float pile = 0.9 + 0.1 * sin(v_pos.x * 35.0) * sin(v_pos.z * 31.0);
            detail = vec3(0.20, 0.018, 0.038) * pile;
        } else {
            float plank = fract(v_pos.x * 2.0);
            float seam = smoothstep(0.94, 1.0, plank);
            float grain = 0.9 + 0.1 * sin(v_pos.z * 18.0 + sin(v_pos.x * 32.0));
            detail = vec3(0.16, 0.065, 0.035) * grain * (1.0 - 0.5 * seam);
        }
    } else {
        float along = abs(v_norm.x) > abs(v_norm.z) ? v_pos.z : v_pos.x;
        if (v_pos.y < 1.0) {
            float panels = smoothstep(0.43, 0.49, abs(fract(along * 1.5) - 0.5));
            float trim = smoothstep(0.88, 0.92, v_pos.y);
            detail = mix(vec3(0.12, 0.035, 0.024), vec3(0.06, 0.014, 0.013), panels);
            detail += vec3(0.045, 0.018, 0.008) * trim;
#if !defined(RFX_FREE_MOBILE_BAR) && !defined(RFX_FREE_BAR_LIT)
        } else if (u_room_id == 1) {
            vec2 tile = abs(fract(vec2(along, v_pos.y) * 2.0) - 0.5);
            float grout = smoothstep(0.46, 0.5, max(tile.x, tile.y));
            detail = mix(vec3(0.26, 0.20, 0.18), vec3(0.07, 0.045, 0.04), grout);
#endif
        } else if (u_room_id == 0) {
            vec2 tile = fract(vec2(along * 1.15, v_pos.y * 1.75));
            float border = smoothstep(0.43, 0.49, max(abs(tile.x - 0.5), abs(tile.y - 0.5)));
            float sheen = sin(along * 4.0 + v_pos.y * 5.0) * 0.018;
            detail = mix(vec3(0.035, 0.105, 0.11) + sheen,
                         vec3(0.10, 0.073, 0.044), border);
            if (v_pos.z < -3.5 && abs(v_norm.z) > 0.5 && abs(along) < 3.8) {
                float shelf_y = v_pos.y - 1.1;
                float row = floor(shelf_y / 0.59);
                float y = mod(shelf_y, 0.59);
                float slot = floor(along / 0.38);
                float x = abs(mod(along, 0.38) - 0.19);
                float variant = fract(sin(slot * 6.12 + row * 4.81) * 193.41);
                if (row >= 0.0 && row < 3.0) {
                    if (y < 0.045) detail = vec3(0.45, 0.25, 0.09);
                    else if ((x < 0.09 && y < 0.28 + variant * 0.10) ||
                             (x < 0.035 && y < 0.40 + variant * 0.10)) {
                        vec3 glass = mix(vec3(0.23, 0.49, 0.39), vec3(0.71, 0.37, 0.11), variant);
                        detail = glass * (0.32 + 0.68 * smoothstep(0.05, 0.088, x));
                        if (y > 0.12 && y < 0.20 && x < 0.063) detail = vec3(0.51, 0.40, 0.24);
                    }
                }
            }
        } else {
            float stripe = 0.5 + 0.5 * cos(along * 20.0);
            detail = mix(vec3(0.10, 0.009, 0.025), vec3(0.23, 0.025, 0.045), stripe);
        }
        float sconce_x = abs(fract(along * 0.25) - 0.5) * 4.0;
        float pool = exp(-2.0 * (sconce_x * sconce_x + (v_pos.y - 1.8) * (v_pos.y - 1.8)));
        detail += vec3(0.16, 0.075, 0.025) * pool * (0.88 + 0.12 * sin(u_time * 2.7));
    }
    vec3 color = detail * mix(vec3(0.65), diffuse.rgb * lightmap, 0.55);
    color = mix(color, fog_color, fog);
    frag_color = vec4(clamp(color + dither, 0.0, 1.0), diffuse.a);
}

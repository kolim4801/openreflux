#version 300 es
#ifdef USE_EXTERNAL_OES
#extension GL_OES_EGL_image_external_essl3 : require
#endif
precision highp float;

#if defined(RFX_VIDEO_BACKDROP_ONLY)
const bool u_backdrop_only = true;
const bool u_use_duel_backdrop = true;
#elif defined(RFX_VIDEO_KEYED_OVERLAY)
const bool u_backdrop_only = false;
const bool u_keyed_overlay = true;
const bool u_place_in_room = false;
const bool u_plain_video = false;
const float u_sprite_alpha_clip = -1.0;
#else
#include "room_fog.glsl"
uniform bool u_backdrop_only;
uniform bool u_use_duel_backdrop;
uniform bool u_place_in_room;
uniform bool u_plain_video;
uniform bool u_keyed_overlay;
uniform float u_sprite_alpha_clip;
uniform vec3 u_sprite_tint;
uniform bool u_sprite_flame;
in vec3 v_room_pos;
#endif

#ifndef RFX_VIDEO_BACKDROP_ONLY
#ifdef USE_EXTERNAL_OES
uniform samplerExternalOES u_video;
#elif defined(USE_NV12_VIDEO)
uniform sampler2D u_video;
uniform sampler2D u_video_uv;
uniform sampler2D u_video_v;
uniform bool u_video_planar;
#else
uniform sampler2D u_video;
#endif
uniform float u_foreground_scale;
uniform vec2 u_foreground_offset;
uniform vec4 u_video_uv_rect;
uniform bool u_mosaic_off;
#endif

#ifndef RFX_VIDEO_KEYED_OVERLAY
uniform float u_drunk_pct;
uniform float u_rim_glow;
uniform bool u_use_backdrop_profile;
uniform bool u_has_stage_tex;
uniform sampler2D u_stage_tex;
uniform bool u_has_stage_screen_tex;
uniform sampler2D u_stage_screen_tex;
uniform float u_backdrop_baseline_wave;
uniform sampler2D u_duel_backdrop;
uniform vec4 u_backdrop_wave;
uniform vec4 u_backdrop_vignette;
#endif
uniform float u_time;
uniform int u_story_stage;
in vec2 v_uv;
out vec4 frag_color;

#ifndef RFX_VIDEO_KEYED_OVERLAY
float ign_dither(vec2 p) {
    return fract(52.9829189 * fract(dot(p, vec2(0.06711056, 0.00583715)))) - 0.5;
}

vec3 pandemonium_backdrop(vec2 uv, float t) {
    float folds = 0.5 + 0.5 * cos(uv.x * 50.0);
    float arches = pow(max(0.0, cos(uv.x * 18.0)), 12.0);
    vec3 wall = vec3(0.055, 0.006, 0.014) +
                vec3(0.038, 0.004, 0.009) * folds +
                vec3(0.018, 0.008, 0.006) * arches;
    float flicker = 0.88 + 0.12 * sin(t * 2.7);
    float left = exp(-dot((uv - vec2(0.18, 0.46)) * vec2(3.2, 2.8),
                          (uv - vec2(0.18, 0.46)) * vec2(3.2, 2.8)));
    float right = exp(-dot((uv - vec2(0.82, 0.46)) * vec2(3.2, 2.8),
                           (uv - vec2(0.82, 0.46)) * vec2(3.2, 2.8)));
    wall += vec3(0.14, 0.052, 0.014) * (left + right) * flicker;
    float counter = smoothstep(0.68, 0.69, uv.y);
    vec3 wood = vec3(0.065, 0.018, 0.012) * (0.9 + 0.1 * sin(uv.y * 190.0));
    wall = mix(wall, wood, counter);
    wall += vec3(0.22, 0.085, 0.025) *
            (smoothstep(0.675, 0.68, uv.y) - smoothstep(0.69, 0.70, uv.y)) * flicker;
    return wall;
}

vec3 backdrop_sample(vec2 uv, float t) {
    if (u_use_duel_backdrop)
        return texture(u_duel_backdrop,vec2(uv.x,1.0 - uv.y)).rgb;
    return pandemonium_backdrop(uv,t);
}
#endif

float film_grain(vec2 uv, float t) {
    return fract(sin(dot(uv * vec2(1280.0, 720.0) + vec2(fract(t) * 113.0, fract(t * 1.7) * 71.0),
                         vec2(12.9898, 78.233))) * 43758.5453);
}
#ifndef RFX_VIDEO_KEYED_OVERLAY
vec3 grade_level_bg(vec3 c, int stage) {
    c = clamp(c, 0.0, 1.0);
    if (stage == 2) {
        vec3 sc = smoothstep(0.0, 1.0, c);
        return clamp(mix(c, sc, 0.78) * vec3(1.04, 0.96, 1.00), 0.0, 1.0);
    } else if (stage == 3) {
        vec3 sc = smoothstep(0.0, 1.0, c) * 0.90;
        return clamp(mix(pow(max(c, vec3(0.0)), vec3(1.24)), sc, 0.35), 0.0, 1.0);
    } else if (stage >= 4) {
        float lift = 1.0 - smoothstep(0.0, 0.55, dot(c, vec3(0.333333)));
        return clamp(mix(c, smoothstep(0.0, 1.0, c), 0.35) + vec3(0.06, 0.015, 0.015) * lift, 0.0, 1.0);
    }
    return c;
}
#endif
#ifndef RFX_VIDEO_BACKDROP_ONLY
vec3 grade_level_fam(vec3 c, int stage, vec2 uv, float t) {
    c = clamp(c, 0.0, 1.0);
    float eye_keep = smoothstep(0.28, 0.52, c.r - c.g) * smoothstep(0.45, 0.85, c.r);
    if (stage == 2) {
        vec3 g = mix(c, smoothstep(0.0, 1.0, c), 0.38);
        g += (film_grain(uv, t) - 0.5) * 0.018;
        return clamp(g, 0.0, 1.0);
    } else if (stage == 3) {
        vec3 graded = pow(clamp((c * 1.05 - 0.14) / 0.86, 0.0, 1.0), vec3(1.18)) * vec3(0.57, 0.60, 0.66);
        return clamp(mix(graded, c, eye_keep * 0.85), 0.0, 1.0);
    } else if (stage >= 4) {
        float lum = (c.r + c.g + c.b) * 0.333333;
        vec3 mono = vec3(pow(clamp(lum, 0.0, 1.0), 1.15) * 0.89);
        vec3 g = mix(mono, c, eye_keep * 0.90);
        g += (film_grain(uv, t) - 0.5) * 0.020;
        return clamp(g, 0.0, 1.0);
    }
    return c;
}
#endif

#ifndef RFX_VIDEO_KEYED_OVERLAY
vec3 compute_backdrop(vec2 uv, vec2 p, float radius2, float vignette, float strength) {
    vec3 backdrop;
    if (u_use_backdrop_profile) {
        vec2 phase = u_time * u_backdrop_wave.yz * 16.0;
        vec2 ripple = vec2(sin(uv.y * 17.0 + phase.x), sin(uv.x * 13.0 + phase.y));
        // Keep the installed sober view still. The textured room has sharper landmarks
        // than the fallback backdrop, so its UV offset uses a smaller scale.
        float amplitude = u_use_duel_backdrop
            ? 0.08 * max(0.0, u_backdrop_wave.x - u_backdrop_baseline_wave)
            : 0.32 * u_backdrop_wave.x;
        vec2 warped = uv + ripple * amplitude;
        backdrop = backdrop_sample(warped, u_time) * u_backdrop_wave.w;
        if (u_backdrop_vignette.a >= 0.0)
            backdrop = mix(backdrop, u_backdrop_vignette.rgb, vignette * u_backdrop_vignette.a);
    } else {
        float scale = u_use_duel_backdrop ? 0.022 : 0.18;
        vec2 warped = 0.5 + 0.5 * p * (1.0 + scale * strength * radius2);
        backdrop = backdrop_sample(warped, u_time);
        float pulse = 0.7 + 0.3 * sin(u_time * 2.0);
        backdrop = mix(backdrop, vec3(0.42, 0.025, 0.035),
                       vignette * strength * pulse * 0.45);
    }
    backdrop *= (1.0 - 0.24 * smoothstep(0.35, 1.38, radius2));
    backdrop += (film_grain(uv, u_time) - 0.5) * 0.028;
    if (u_story_stage > 0) {
        backdrop = grade_level_bg(backdrop, u_story_stage);
        if (u_story_stage == 1) {
            float edge_vig = smoothstep(0.45, 1.35, radius2);
            if (u_use_backdrop_profile || u_use_duel_backdrop) backdrop *= (1.0 - 0.52 * edge_vig);
        } else if (u_story_stage == 2) {
            vec2 d = uv - vec2(0.5, 0.42);
            float r = length(d);
            float ang = atan(d.y, d.x == 0.0 ? 0.000001 : d.x) + r * 4.5 - u_time * 0.25;
            vec2 suv = vec2(0.5 + cos(ang) * r * 1.4, 0.5 + sin(ang) * r * 1.4);
            float n = u_has_stage_tex ? texture(u_stage_tex, fract(suv)).r :
                      (0.5 + 0.5 * sin(ang * 5.0 + sin(r * 14.0 - u_time * 0.6)));
            float vortex = clamp(n * (1.2 - 0.65 * smoothstep(0.05, 0.95, r)), 0.0, 1.0);
            vec3 l2 = mix(vec3(0.032, 0.004, 0.010), vec3(0.62, 0.032, 0.088), vortex);
            backdrop = mix(backdrop * 0.24, l2, 0.78) * (1.0 - 0.45 * vignette);
            backdrop += 0.018 * (film_grain(uv, u_time) - 0.5);
        } else if (u_story_stage == 3) {
            float lum = dot(backdrop, vec3(0.299, 0.587, 0.114));
            vec3 dark = mix(vec3(lum), backdrop, 0.22) * vec3(0.28, 0.20, 0.36);
            vec2 drift = uv * vec2(1.12, 0.85) + vec2(u_time * 0.034, -u_time * 0.021);
            float smoke = u_has_stage_tex ? texture(u_stage_tex, fract(drift)).r :
                          0.26 + 0.18 * sin(drift.x * 8.0 + sin(drift.y * 11.0));
            dark += smoothstep(0.1, 0.85, smoke) * vec3(0.16, 0.12, 0.31);
            backdrop = dark * 0.45;
            if (u_has_stage_screen_tex)
                backdrop += texture(u_stage_screen_tex, uv).r * vec3(0.953, 0.141, 0.326) * 0.318;
            backdrop += mix(vec3(0.839, 0.500, 0.837), vec3(0.862, 0.105, 0.573),
                            0.5 + 0.5 * sin(uv.x * 12.0 + u_time)) * 0.16 * smoothstep(0.72, 1.38, radius2);
            backdrop *= (1.0 - 0.55 * vignette);
        } else if (u_story_stage >= 4) {
            vec2 drift = uv + vec2(sin(u_time * 0.31), cos(u_time * 0.24)) * 0.09;
            float blobs = u_has_stage_tex ? texture(u_stage_tex, fract(drift)).r :
                          0.5 + 0.5 * sin(drift.x * 17.0 + sin(drift.y * 12.0)) * cos(drift.y * 10.0);
            float pulse = 0.68 + 0.32 * sin(u_time * 3.2);
            vec3 abyss = mix(vec3(0.014, 0.002, 0.009), vec3(0.27, 0.012, 0.042),
                            smoothstep(0.22, 0.86, blobs) * pulse);
            backdrop = (backdrop * 0.16 + abyss) * (1.0 - 0.55 * vignette);
        }
    }
    backdrop = clamp(backdrop, 0.0, 1.0);
    return backdrop;
}
#endif

#ifndef RFX_VIDEO_BACKDROP_ONLY
vec4 sample_video_rgb(vec2 sample_uv) {
#if defined(USE_NV12_VIDEO) && !defined(USE_EXTERNAL_OES)
    float y_val = (texture(u_video, sample_uv).r - (16.0 / 255.0)) * (298.0 / 256.0);
    vec2 uv_val = (u_video_planar
        ? vec2(texture(u_video_uv, sample_uv).r, texture(u_video_v, sample_uv).r)
        : texture(u_video_uv, sample_uv).rg) - (128.0 / 255.0);
    return vec4(
        clamp(y_val + (459.0 / 256.0) * uv_val.y, 0.0, 1.0),
        clamp(y_val - (55.0 / 256.0) * uv_val.x - (136.0 / 256.0) * uv_val.y, 0.0, 1.0),
        clamp(y_val + (541.0 / 256.0) * uv_val.x, 0.0, 1.0),
        1.0);
#else
    return texture(u_video, sample_uv);
#endif
}
#endif

void main() {
#ifndef RFX_VIDEO_KEYED_OVERLAY
    vec2 p = v_uv * 2.0 - 1.0;
    float radius2 = dot(p, p);
    float vignette = smoothstep(0.25, 1.25, radius2);
    float strength = clamp(u_drunk_pct * 0.01, 0.0, 1.0);
    if (u_backdrop_only) {
        vec3 backdrop = compute_backdrop(v_uv, p, radius2, vignette, strength);
        if (u_rim_glow > 0.0) {
            float danger = smoothstep(0.55, 1.38, radius2) * (0.26 + 0.12 * sin(u_time * 5.0)) * clamp(u_rim_glow, 0.0, 1.0);
            backdrop = mix(backdrop, vec3(0.36, 0.015, 0.045), danger);
        }
        frag_color = vec4(clamp(backdrop + ign_dither(gl_FragCoord.xy) / 255.0, 0.0, 1.0), 1.0);
        return;
    }
#endif
#ifndef RFX_VIDEO_BACKDROP_ONLY
    // Frame the performer independently of the backdrop effects.
    vec2 foreground_uv = (v_uv - 0.5 - u_foreground_offset) / u_foreground_scale + 0.5;
    vec2 sample_uv = foreground_uv * u_video_uv_rect.xy + u_video_uv_rect.zw;
    float m_w = 0.0;
    if (u_story_stage >= 4 && !u_mosaic_off && !u_place_in_room && !u_plain_video) {
        vec2 d_m = (v_uv - vec2(0.5156, 0.5111)) / vec2(0.3229, 0.4444);
        m_w = 1.0 - smoothstep(0.55, 1.0, length(d_m));
    }
    vec4 texel = m_w < 0.999 ? sample_video_rgb(sample_uv) : vec4(0.0);
    if (m_w > 0.001) {
        vec2 m_grid = vec2(20.0 * 1.777778, 20.0);
        vec2 m_uv = (floor(foreground_uv * m_grid) + 0.5) / m_grid;
        m_uv = clamp(m_uv, 0.0, 1.0);
        vec4 mosaic = sample_video_rgb(m_uv * u_video_uv_rect.xy + u_video_uv_rect.zw);
        texel = m_w < 0.999 ? mix(texel, mosaic, m_w) : mosaic;
    }
    vec3 foreground = texel.rgb;
    float rb = max(foreground.r, foreground.b);
    float green_diff = foreground.g - rb;
    float key = smoothstep(0.12, 0.32, green_diff) * smoothstep(0.26, 0.48, foreground.g);
    // Evaluate the derivative before the foreground bounds and key discards.
    float k_aa = max(fwidth(key), 0.02);
    if (u_keyed_overlay &&
        (foreground_uv.x < 0.0 || foreground_uv.x > 1.0 || foreground_uv.y < 0.0 || foreground_uv.y > 1.0))
        discard;
    if (u_plain_video) {
        frag_color = vec4(texel.rgb, 1.0);
        return;
    }
#ifndef RFX_VIDEO_KEYED_OVERLAY
    if (u_sprite_alpha_clip >= 0.0) {
        if (texel.a < u_sprite_alpha_clip) discard;
        if (u_sprite_flame) {
            vec2 p = (v_uv - vec2(0.5, 0.58)) * vec2(2.0, 2.4);
            float halo = 1.0 - smoothstep(0.04, 0.90, length(p));
            p.x += 0.18 * p.y;
            float core = 1.0 - smoothstep(0.04, 0.33, length(p * vec2(1.7, 0.7)));
            frag_color = vec4(u_sprite_tint * mix(vec3(1.0, 0.40, 0.10), vec3(1.0, 0.93, 0.67), core),
                              0.30 * halo + 0.68 * core);
            return;
        }
        vec3 color = room_atmosphere(texel.rgb * u_sprite_tint, v_room_pos);
        frag_color = vec4(color, u_sprite_alpha_clip == 0.0 ? texel.a : 1.0);
        return;
    }
#endif
    float spill = smoothstep(0.02, 0.20, green_diff);
    float new_g = min(foreground.g, mix(foreground.g, rb, spill));
    float g_drop = foreground.g - new_g;
    foreground.g = new_g;
    foreground.rb += vec2(0.06, 0.05) * spill * (1.0 - key) + vec2(0.22, 0.18) * g_drop * (1.0 - key);
    float edge = key * (1.0 - key) * 4.0;
    float lum = dot(foreground, vec3(0.299, 0.587, 0.114));
    float hair_rim = smoothstep(0.72, 0.96, lum);
    vec3 wrap = vec3(1.0, 0.62, 0.84) * (0.28 * edge + 0.06 * hair_rim);
    foreground = clamp(foreground + wrap * (1.0 - key), 0.0, 1.0);
    if (u_place_in_room || u_keyed_overlay) {
        if (key >= 0.999) discard;
        if (u_keyed_overlay && !u_place_in_room)
            foreground = grade_level_fam(foreground, u_story_stage, v_uv, u_time);
        float alpha = 1.0 - smoothstep(0.0, 1.0, clamp((key - 0.5) / max(1.0 - 0.5 * k_aa, 0.5) + 0.5, 0.0, 1.0));
        frag_color = vec4(foreground, alpha);
        return;
    }

#ifndef RFX_VIDEO_KEYED_OVERLAY
    foreground = grade_level_fam(foreground, u_story_stage, v_uv, u_time);
    vec3 color = key <= 0.001 ? foreground :
        mix(foreground, compute_backdrop(v_uv, p, radius2, vignette, strength), key);
    if (u_rim_glow > 0.0) {
        float danger = smoothstep(0.55, 1.38, radius2) * (0.26 + 0.12 * sin(u_time * 5.0)) * clamp(u_rim_glow, 0.0, 1.0);
        color = mix(color, vec3(0.36, 0.015, 0.045), danger);
    }
    frag_color = vec4(clamp(color + ign_dither(gl_FragCoord.xy) / 255.0, 0.0, 1.0), 1.0);
#endif
#endif
}

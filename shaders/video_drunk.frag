#version 300 es
#ifdef USE_EXTERNAL_OES
#extension GL_OES_EGL_image_external_essl3 : require
#endif
precision highp float;

#include "room_fog.glsl"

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
uniform float u_drunk_pct;
uniform float u_time;
uniform float u_rim_glow;
uniform float u_foreground_scale;
uniform vec2 u_foreground_offset;
uniform vec4 u_video_uv_rect;
uniform bool u_place_in_room;
uniform bool u_plain_video;
uniform bool u_keyed_overlay;
uniform float u_sprite_alpha_clip;
uniform vec3 u_sprite_tint;
uniform bool u_sprite_flame;
uniform bool u_use_backdrop_profile;
uniform bool u_use_duel_backdrop;
uniform int u_story_stage;
uniform bool u_has_stage_tex;
uniform sampler2D u_stage_tex;
uniform float u_backdrop_baseline_wave;
uniform sampler2D u_duel_backdrop;
uniform vec4 u_backdrop_wave;
uniform vec4 u_backdrop_vignette;
in vec2 v_uv;
in vec3 v_room_pos;
out vec4 frag_color;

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

void main() {
    // Frame the performer independently of the backdrop effects.
    vec2 foreground_uv = (v_uv - 0.5 - u_foreground_offset) / u_foreground_scale + 0.5;
    if (u_keyed_overlay &&
        (foreground_uv.x < 0.0 || foreground_uv.x > 1.0 || foreground_uv.y < 0.0 || foreground_uv.y > 1.0))
        discard;
    vec2 sample_uv = foreground_uv * u_video_uv_rect.xy + u_video_uv_rect.zw;
#if defined(USE_NV12_VIDEO) && !defined(USE_EXTERNAL_OES)
    float y_val = (texture(u_video, sample_uv).r * 255.0 - 16.0) * (298.0 / 256.0);
    vec2 uv_val = u_video_planar ? vec2(texture(u_video_uv, sample_uv).r, texture(u_video_v, sample_uv).r) * 255.0 - 128.0 : texture(u_video_uv, sample_uv).rg * 255.0 - 128.0;
    vec4 texel = vec4(
        clamp((y_val + (459.0 / 256.0) * uv_val.y) / 255.0, 0.0, 1.0),
        clamp((y_val - (55.0 / 256.0) * uv_val.x - (136.0 / 256.0) * uv_val.y) / 255.0, 0.0, 1.0),
        clamp((y_val + (541.0 / 256.0) * uv_val.x) / 255.0, 0.0, 1.0),
        1.0);
#else
    vec4 texel = texture(u_video, sample_uv);
#endif
    if (u_plain_video) {
        frag_color = vec4(texel.rgb, 1.0);
        return;
    }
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
    vec3 foreground = texel.rgb;
    float rb = max(foreground.r, foreground.b);
    float green_diff = foreground.g - rb;
    float key = smoothstep(0.16, 0.34, green_diff) * smoothstep(0.32, 0.52, foreground.g);
    foreground.g = mix(foreground.g, rb + 0.08, smoothstep(0.08, 0.24, green_diff));
    if (u_place_in_room || u_keyed_overlay) {
        if (key >= 0.999) discard;
        frag_color = vec4(foreground, 1.0 - key);
        return;
    }

    float strength = clamp(u_drunk_pct * 0.01, 0.0, 1.0);
    vec2 p = v_uv * 2.0 - 1.0;
    float radius2 = dot(p, p);
    float vignette = smoothstep(0.25, 1.25, radius2);
    vec3 backdrop;
    if (u_use_backdrop_profile) {
        vec2 phase = u_time * u_backdrop_wave.yz * 16.0;
        vec2 ripple = vec2(sin(v_uv.y * 17.0 + phase.x), sin(v_uv.x * 13.0 + phase.y));
        // Keep the installed sober view still. The textured room has sharper landmarks
        // than the fallback backdrop, so its UV offset uses a smaller scale.
        float amplitude = u_use_duel_backdrop
            ? 0.08 * max(0.0, u_backdrop_wave.x - u_backdrop_baseline_wave)
            : 0.32 * u_backdrop_wave.x;
        vec2 warped = v_uv + ripple * amplitude;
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
    if (u_use_backdrop_profile || u_use_duel_backdrop || u_story_stage > 0) {
        if (u_story_stage == 1) {
            float edge_vig = smoothstep(0.45, 1.35, radius2);
            backdrop *= (1.0 - 0.62 * edge_vig);
        } else if (u_story_stage == 2) {
            vec2 d = v_uv - vec2(0.5, 0.42);
            float r = length(d);
            float ang = atan(d.y, d.x == 0.0 ? 0.000001 : d.x) + r * 4.5 - u_time * 0.25;
            vec2 suv = vec2(0.5 + cos(ang) * r * 1.4, 0.5 + sin(ang) * r * 1.4);
            float n = u_has_stage_tex ? texture(u_stage_tex, fract(suv)).r :
                      (0.5 + 0.5 * sin(ang * 5.0 + sin(r * 14.0 - u_time * 0.6)));
            float vortex = clamp(n * (1.2 - 0.65 * smoothstep(0.05, 0.95, r)), 0.0, 1.0);
            vec3 l2 = mix(vec3(0.035, 0.004, 0.010), vec3(0.56, 0.035, 0.075), vortex);
            backdrop = mix(backdrop * 0.35, l2, 0.72) * (1.0 - 0.45 * vignette);
        } else if (u_story_stage == 3) {
            float lum = dot(backdrop, vec3(0.299, 0.587, 0.114));
            vec3 dark = mix(vec3(lum), backdrop, 0.22) * vec3(0.28, 0.20, 0.36);
            vec2 drift = v_uv * vec2(1.12, 0.85) + vec2(u_time * 0.034, -u_time * 0.021);
            float smoke = u_has_stage_tex ? texture(u_stage_tex, fract(drift)).r :
                          0.26 + 0.18 * sin(drift.x * 8.0 + sin(drift.y * 11.0));
            dark += smoothstep(0.1, 0.85, smoke) * vec3(0.16, 0.12, 0.31);
            backdrop = dark * 0.45 * (1.0 - 0.74 * vignette);
        } else if (u_story_stage >= 4) {
            vec2 drift = v_uv + vec2(sin(u_time * 0.31), cos(u_time * 0.24)) * 0.09;
            float blobs = u_has_stage_tex ? texture(u_stage_tex, fract(drift)).r :
                          0.5 + 0.5 * sin(drift.x * 17.0 + sin(drift.y * 12.0)) * cos(drift.y * 10.0);
            float pulse = 0.68 + 0.32 * sin(u_time * 3.2);
            vec3 abyss = mix(vec3(0.014, 0.002, 0.009), vec3(0.27, 0.012, 0.042),
                            smoothstep(0.22, 0.86, blobs) * pulse);
            backdrop = (backdrop * 0.16 + abyss) * (1.0 - 0.55 * vignette);
        }
    }
    vec3 color = mix(foreground, backdrop, key);
    if (u_rim_glow > 0.0) {
        float danger = smoothstep(0.55, 1.38, radius2) * (0.26 + 0.12 * sin(u_time * 5.0)) * clamp(u_rim_glow, 0.0, 1.0);
        color = mix(color, vec3(0.36, 0.015, 0.045), danger);
    }
    frag_color = vec4(color, 1.0);
}

#include "rfx_platform.h"
#define RFX_GL_IMPL
#include "rfx_gl.h"
#if defined(__linux__)
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES2/gl2ext.h>
#endif
#include "etc2_decode.h"
#include <ctype.h>
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "rfx_video_drunk_vert.h"
#include "rfx_video_drunk_frag.h"
#include "rfx_ui_sdf_vert.h"
#include "rfx_ui_sdf_frag.h"
#include "rfx_bar3d_vert.h"
#include "rfx_bar3d_frag.h"
#include "rfx_bar_bloom_vert.h"
#include "rfx_bar_bloom_frag.h"
#include "rfx_post_fx_frag.h"
#define SHADER_LEN(name) name##_len

static inline void rfx_invalidate_fbo(GLenum target, GLsizei n, const GLenum *att)
{
#if defined(__linux__)
    glInvalidateFramebuffer(target, n, att);
#else
    if (rfx_p_glInvalidateFramebuffer) glInvalidateFramebuffer(target, n, att);
#endif
}

static bool begin_viewport_scissor(const GLint viewport[4], const float bounds[4], GLint pad)
{
    GLint lo[2], hi[2];
    for (unsigned i = 0; i < 2; ++i) {
        const float min = fmaxf(0.f, bounds[i]), max = fminf(1.f, bounds[i + 2]);
        const GLint size = viewport[i + 2];
        if (!(min < max) || size <= 0) return false;
        const GLint start = (GLint)floorf(min * size) - pad;
        const GLint end = (GLint)ceilf(max * size) + pad;
        lo[i] = viewport[i] + (start < 0 ? 0 : start);
        hi[i] = viewport[i] + (end > size ? size : end);
    }
    if (lo[0] >= hi[0] || lo[1] >= hi[1]) return false;
    glScissor(lo[0], lo[1], hi[0] - lo[0], hi[1] - lo[1]);
    glEnable(GL_SCISSOR_TEST);
    return true;
}

enum {
    BAR_PROP_MESH = 8,
    BAR_PROP_TEXTURE = 16,
    BAR_PROP_COUNT = 3,
    BAR_LAYOUT_BATCHES = 256,
    BAR_LAYOUT_LAYER_SIZE = 256,
    BAR_LAYOUT_MAX_BYTES = 96 * 1024 * 1024,
    MESH_SLOTS = 20,
    PLAYER_HAND_FIRST_TEXTURE = 20,
    PLAYER_TOAST_FIRST_TEXTURE = 32,
    PLAYER_HAND_LAST_TEXTURE = 39,
    TRICK_CARD_COUNT = 10,
    TRICK_RANK_COUNT = 4,
    TRICK_BACK_TEXTURE = 48,
    TRICK_FIRST_TEXTURE = 49,
    TRICK_PREVIEW_TEXTURE = 96,
    KEY_REVEAL_TEXTURE = TRICK_PREVIEW_TEXTURE + TRICK_CARD_COUNT,
    TEXTURE_SLOTS = KEY_REVEAL_TEXTURE + 2,
    DRUNK_PROFILE_LIMIT = 8,
    DRUNK_PROFILE_BYTES = 40,
    BAR_TEXT_WIDTH = 896,
    BAR_TEXT_HEIGHT = 112,
    UI_FONT_SLOTS = 2,
    UI_FONT_FIRST_CP = 32,
    UI_FONT_GLYPHS = 224,
    UI_CHROME_SLOTS = 104,
    UI_GHOST_COUNT = 12,
    UI_GHOST_FRAMES = 4,
    UI_GHOST_SIZE = 96,
    ENDING_THUMB_SLOTS = 11
};
struct drunk_profile {
    double threshold;
    float wave[4];
    float vignette[4];
};
struct mesh { GLuint vao, vbo, ibo; GLsizei count; };
enum { DUEL_SPOT_LIMIT = 12 };

struct duel_view {
    float eye[3], yaw, pitch, fov;
    float sun_color[4], sun_direction[4];
    float spots[DUEL_SPOT_LIMIT][3][4];
    unsigned spot_count;
};

enum { TRAY_START, TRAY_LOOP, TRAY_SELECTED, TRAY_PICK, TRAY_CLIPS };
enum { TRAY_TILE = 128, TRAY_COLS = 8, TRAY_BOTTLES = 12, TRAY_MAX_TILES = 128 };
struct tray_clip { unsigned first, count; float fps; };
struct tray_motion {
    float start, focus_start, picked_at[RFX_MAX_TRAY_SLOTS], last_time;
    unsigned phase, focus;
    uint8_t consumed;
    bool active;
};

enum { BAR_DRAW_RUNS = 8 };

struct bar_draw_run {
    unsigned first, count;
    bool masked;
};

struct bar_batch {
    struct mesh mesh;
    GLuint intro_light_vbo, entry_surface_vbo;
    unsigned vertex_count;
    unsigned draw_run_count;
    struct bar_draw_run draw_runs[BAR_DRAW_RUNS];
    unsigned texture_slot;
    float tint[3], bounds_min[3], bounds_max[3];
    float bounds_center[3], bounds_extent[3];
    float tint_srgb[3];
    unsigned flags;
};
enum { FOG_OPENING, FOG_TABLE, FOG_SEARCH_WIN, FOG_SEARCH_LOSS, BAR_FOG_COUNT };
struct bar_fog {
    float center[3], extent[3], radiance[3];
    float height, half_density, distance;
};

enum { BAR_HINT_COUNT = 3 };
struct bar_hint_bounds { float min[3], max[3]; };

struct bar_geometry {
    struct bar_batch batches[BAR_LAYOUT_BATCHES];
    struct bar_hint_bounds hint_bounds[BAR_HINT_COUNT];
    unsigned hint_slots;
    GLuint textures[BAR_LAYOUT_BATCHES], texture_array, surface_normals;
    unsigned uploaded_batches, uploaded_textures, batch_count, texture_count;
    bool mobile, lighting;
};

struct standing_actor {
    GLuint texture;
    float center[3], half_width, half_height, alpha_clip;
    bool present;
};
enum { PROLOGUE_SPOT_PARAMS = 18 };
struct prologue_spotlight {
    float params[PROLOGUE_SPOT_PARAMS];
    struct mesh cone, source;
    bool present;
};
static const uint8_t trick_order[TRICK_CARD_COUNT] = {
    RFX_CARD_CHECK, RFX_CARD_DOUBLE_FIST, RFX_CARD_COOL_OFF, RFX_CARD_DEMONS_BLESSING,
    RFX_CARD_BELL_OF_CONFUSION, RFX_CARD_BREAKTHROUGH, RFX_CARD_DOPING, RFX_CARD_HEAVEN_OR_HELL,
    RFX_CARD_PUKEY_KISS, RFX_CARD_RESETTING_SHOT
};
static const char *const card_names[] = {
    "EMPTY", "CHECK", "COOL OFF", "DEMON'S BLESSING", "HEAVEN OR HELL", "DOPING",
    "RESETTING SHOT", "DEMON'S LIVER", "BAD BUZZ", "DOUBLE FIST", "BELL OF CONFUSION",
    "BREAKTHROUGH", "PUKEY KISS"
};
struct bloom_target {
    GLuint fbo, texture;
    GLint width, height;
};

struct bar_bloom {
    GLint soul_hints;
    GLint hint_overlay;
    GLint encoded_hint_mask;
    GLint mask_loc;
    GLint hint_bounds_loc;
    GLint visible_hint_slots;
    GLint reference_focus_slot;
    GLint focus_color;
    GLint focus_params;
    GLint focus_aperture;
    GLint hint_color;
    GLint hint_params;
    GLint hint_motion;
    GLuint program;
    GLint source, room, pass, radius;
    GLint width, height;
    bool capture_failed, mips_failed, mask_failed;
    unsigned hint_slots;
    float hint_bounds[4];
    struct bloom_target capture, mips[4], mask, dof_scratch;
};

struct bar_framebuffer {
    GLuint fbo, color, depth;
    GLuint color_tex;
    GLint width, height, samples;
    GLenum color_fmt, depth_fmt;
    GLuint blit_draw_fbo;
    bool blit_checked, depth_blit_checked, depth_blit_ready;
};

struct bar_view_cache {
    struct bar_framebuffer target;
    float camera[5];
    GLint viewport[4];
    bool has_view, valid, failed, after_loss, soul_hints, bloom_enabled, blit_checked;
    uint8_t soul_slots;
};

struct menu_region {
    float x, y, width, height;
    rfx_menu_hit_t hit;
};

struct ui_font_glyph {
    uint16_t x, y, w, h;
    int16_t xoff, yoff, xadvance;
};

struct ui_font {
    GLuint tex;
    uint16_t width, height, line_height, ascent;
    struct ui_font_glyph glyphs[UI_FONT_GLYPHS];
    bool ready;
};

struct flipbook_desc {
    uint16_t frames, w, h, fps;
    uint32_t offset, frame_bytes;
};
struct flipbook_bank {
    const uint8_t *base;
    uint64_t size;
    uint16_t count;
    struct flipbook_desc items[12];
    GLuint tex;
    uint16_t tex_w, tex_h;
    uint8_t uploaded_kind, uploaded_frame;
};

struct fog_uniforms {
    GLint has_room_fog;
    GLint room_fog_color;
    GLint room_fog_eye;
    GLint room_fog_far;
    GLint room_fog_near;
    GLint room_fog_profile;
};

struct video_uniforms {
    GLint backdrop_only, has_stage_screen_tex, stage_screen_tex, mosaic_off;
    GLint backdrop_baseline_wave;
    GLint backdrop_vignette;
    GLint backdrop_wave;
    GLint drunk_pct;
    GLint duel_backdrop;
    GLint foreground_offset;
    GLint foreground_scale;
    GLint has_room_fog;
    GLint has_stage_tex;
    GLint keyed_overlay;
    GLint place_in_room;
    GLint plain_video;
    GLint rim_glow;
    GLint sprite_alpha_clip;
    GLint sprite_flame;
    GLint sprite_tint;
    GLint sprite_world;
    GLint stage_tex;
    GLint story_stage;
    GLint time;
    GLint use_backdrop_profile;
    GLint use_duel_backdrop;
    GLint video;
    GLint video_uv;
    GLint video_v, video_planar;
    GLint video_uv_rect;
    GLint world_quad;
    struct fog_uniforms fog;
};

struct bar_uniforms {
    GLint bar_lighting;
    GLint bar_look;
    GLint bar_shadows;
    GLint bar_viewport;
    GLint duel_fg_z;
    GLint duel_spot_count;
    GLint entry_detail;
    GLint entry_normals;
    GLint fog_range;
    GLint gallery_inv_size;
    GLint gallery_light;
    GLint gallery_origin;
    GLint has_gallery_light;
    GLint has_restroom_tex;
    GLint hide_entry_overlap;
    GLint is_prop;
    GLint material_flags;
    GLint material_tint;
    GLint mobile_layout;
    GLint model;
    GLint mvp;
    GLint normal_layer;
    GLint prologue_light;
    GLint restroom_candles;
    GLint restroom_tiles;
    GLint room_id;
    GLint shadow_inv_size;
    GLint shadow_origin;
    GLint shadow_volume;
    GLint shaft_eye;
    GLint shaft_fades;
    GLint shaft_lamp;
    GLint shaft_part;
    GLint shaft_profile;
    GLint soul_focus_reach;
    GLint soul_hint_slots;
    GLint spot_color;
    GLint spot_cone;
    GLint spot_position;
    GLint tex_array;
    GLint tex_diff;
    GLint tex_lm;
    GLint time;
    GLint use_model;
    GLint use_prologue_spot;
    GLint view_eye;
    struct fog_uniforms fog;
};

struct ui_uniforms {
    GLint glyph;
    GLint resolution;
    GLint time;
};

#if defined(__linux__)
enum { OES_IMAGE_CACHE_SLOTS = 8 };
struct oes_image {
    int fd;
    uint64_t dmabuf_epoch;
    uint32_t width, height, stride_y, stride_uv, offset_uv;
    EGLImageKHR image;
};
#endif

enum { UI_VBO_CAP = 16384u };
enum { UI_STR_CACHE_SLOTS = 16 };

struct ui_str_slot {
    GLuint tex;
    uint16_t line_id;
    uint64_t last_use;
    uint32_t w, h;
};

struct rfx_render_ctx {
    size_t ui_vbo_cursor;
    float ui_time, focus_step;
    float menu_cursor_smooth;
    unsigned menu_cursor_target, menu_cursor_screen;
    struct menu_region menu_regions[32];
    unsigned menu_region_count;
    bool menu_captures_pointer;
    uint8_t prep_prev_phase, prep_prev_cursor, prep_prev_hand_count;
    uint8_t duel_last_phase, duel_last_tray_count, duel_last_consumed_mask;
    bool duel_last_styled;
    bool duel_controls_hidden;
    int8_t lineup_hover_hand;
    int8_t prep_hover_card; /* -1 focuses Pick a Shot without a card popup. */
    uint8_t prep_card_count;
    float prep_hover[RFX_MAX_HAND_CARDS];
    float glass_focus_smooth[RFX_MAX_TRAY_SLOTS];
    bool glass_focus_active;
    struct prep_card_box { float cx, cy, w, h, angle; } prep_card_boxes[RFX_MAX_HAND_CARDS];
    rfx_display_ctx_t *display;
    bool gl_ready, is_gles, has_etc2;
    int default_depth_bits, default_alpha_bits;
    GLint default_samples;
    float max_aniso;
    GLint max_msaa_samples;
    GLuint cur_draw_fbo, cur_read_fbo;
    GLint cur_viewport[4];
    bool draw_fbo_valid, read_fbo_valid, viewport_valid;
    bool bloom_enabled, show_fps, duel_tex_bloom;
    float bar_turn_yaw_vis;
    bool bar_turn_yaw_valid;
    uint8_t bar_turn_scene;
    float fps_ema, frame_ms_ema;
    float smooth_drunk_pct, smooth_drunk_time;
    bool smooth_drunk_valid, duel_video_hold;
    uint8_t smooth_drunk_scene;
    char video_backend[16];
    int duel_tex_w, duel_tex_h;
    double music_time_sec;
    uint32_t video_w, video_h;
    bool has_sw_video;
    bool dmabuf_import_failed;
    GLuint video_nv12, video_uv_tex;
    GLuint video_backdrop, video_keyed_nv12;
    GLuint video_v_tex, video_pbo[2];
    size_t video_pbo_bytes[2];
    unsigned video_pbo_idx;
    bool video_planar;
    uint64_t uploaded_video_serial;
    struct video_uniforms video_u, video_nv12_u;
    struct video_uniforms video_backdrop_u, video_keyed_nv12_u;
    struct ui_uniforms ui_u;
    GLuint ui_duel_fg;
    GLuint ui_bound_prog, ui_bound_vao, ui_bound_tex;
    float ui_bound_w, ui_bound_h, ui_bound_time;
    bool ui_state_valid;
    struct bar_uniforms bar_u, free_mobile_bar_u, free_mobile_opaque_u;
    struct bar_uniforms bar_lit_opaque_u, bar_lit_masked_u;
    struct bar_uniforms bar_restroom_u;
#if defined(__linux__)
    EGLImageKHR held_vaapi_image;
    uint64_t held_vaapi_serial;
    int held_vaapi_fd;
    EGLImageKHR oes_bound_image;
    uint64_t oes_bound_serial;
    struct video_uniforms external_u;
    struct video_uniforms external_keyed_u;
    struct oes_image oes_cache[OES_IMAGE_CACHE_SLOTS];
    unsigned oes_cache_next;
    GLuint external, oes_tex;
    GLuint external_keyed;
#endif
    GLuint ui, bar, free_mobile_bar, free_mobile_opaque, video, quad, vao, instances, font, video_tex, screen_vao, screen_vbo, white;
    GLuint bar_lit_opaque, bar_lit_masked;
    GLuint bar_restroom;
    GLuint textures[TEXTURE_SLOTS];
    struct ui_font ui_fonts[UI_FONT_SLOTS];
    GLuint ui_chrome[UI_CHROME_SLOTS];
    uint16_t ui_chrome_w[UI_CHROME_SLOTS], ui_chrome_h[UI_CHROME_SLOTS];
    GLuint ending_thumbs[ENDING_THUMB_SLOTS];
    uint16_t ending_thumb_w[ENDING_THUMB_SLOTS], ending_thumb_h[ENDING_THUMB_SLOTS];
    rfx_ending_scene_t ending_scene;
    const uint8_t *ending_panels_base;
    uint64_t ending_panels_size;
    unsigned ending_panel_count;
    GLuint ending_panel_tex;
    uint16_t uploaded_ending_panel, ending_panel_w, ending_panel_h;
    const uint8_t *ending_text;
    uint64_t ending_text_size;
    uint16_t ending_text_lines;
    GLuint ending_line_tex;
    uint16_t uploaded_ending_line;
    rfx_ui_extra_state_t ui_extra;
    struct flipbook_bank vfx_bank, cutin_bank;
    uint32_t ui_frame, credits_start_frame;
    bool credits_active;
    uint8_t boot_notice_alpha;
    const uint8_t *ui_strings_base, *ui_strings;
    uint64_t ui_strings_size;
    uint16_t ui_strings_lines;
    struct ui_str_slot ui_str_cache[UI_STR_CACHE_SLOTS];
    uint64_t ui_str_clock;
    GLuint ghost_tex[UI_GHOST_COUNT][UI_GHOST_FRAMES];
    const uint8_t *credits_data;
    uint64_t credits_size;
    uint16_t credits_count;
    const uint8_t *subtitle_rows;
    GLuint subtitle_texture;
    GLsizei subtitle_width, subtitle_height;
    uint8_t uploaded_subtitle;
    const uint8_t *banter_text;
    uint64_t banter_text_size;
    uint16_t banter_text_lines, banter_line, uploaded_banter_line;
    GLuint banter_texture;
    const uint8_t *bar_text, *prologue_text, *painting_text, *trick_text, *trick_catalog;
    const uint8_t *painting_positions;
    GLuint trick_captions[TRICK_RANK_COUNT];
    uint8_t uploaded_trick;
    bool trick_german, painting_german, bar_german, menu_german;
    GLuint bar_text_texture, first_win_texture;
    const uint8_t *first_win_text;
    uint8_t uploaded_first_win;
    uint8_t bar_text_lines, prologue_text_lines, painting_text_lines, uploaded_bar_text;
    uint8_t painting_position_count, uploaded_text_bank;
    uint16_t comic_caption_bottom, room_caption_top;
    float caption_center, caption_top, caption_bottom;
    struct drunk_profile drunk_profiles[DRUNK_PROFILE_LIMIT];
    struct {
        unsigned clip;
        uint32_t start_us, blend_us;
        float scale;
    } reaction_framing;
    bool idle_c01_active;
    float idle_c01_start_sec;
    unsigned drunk_profile_count;
    struct mesh meshes[MESH_SLOTS];
    struct bar_geometry bar_layout, bar_entry, bar_search_passage;
    struct bar_fog fog[BAR_FOG_COUNT];
    bool search_after_loss;
    struct duel_view duel;
    GLuint duel_backdrop, tray_texture;
    GLuint duel_table_backdrop, duel_lineup_backdrop;
    GLuint duel_pick_backdrop, duel_fg_table, duel_pick_fg, duel_table_fg;
    float duel_fg_scissor[3][4];
    bool duel_fg_pass;
    struct bar_framebuffer scene_target, msaa_target;
    struct bar_bloom bloom;
    float soul_hint_profile[8], soul_focus_profile[8];
    float soul_hint_motion[7], soul_focus_motion[7];
    float soul_focus_reach, soul_focus_radius;
    bool soul_hints_active;
    rfx_search_offer_ui_t search_offer;
    rfx_bar_soul_ui_t bar_soul;
    rfx_v2_state_t v2;
    GLuint post_fx_prog;
    GLint post_fx_tex, post_fx_mode, post_fx_time, post_fx_res;
    GLuint post_fx_fbo, post_fx_color, post_fx_depth;
    GLint post_fx_w, post_fx_h;
    GLint scene_failed_width, scene_failed_height;
    GLint last_viewport_w, last_viewport_h;
    struct bar_view_cache bar_cache;
    struct tray_clip tray_clips[TRAY_CLIPS];
    struct tray_motion tray_motion;
    unsigned duel_cache_failed;
    GLuint bar_shadow_volume, bar_gallery_light;
    float gallery_origin[2], gallery_inv_size[2];
    float bar_shadow_origin[3], bar_shadow_inv_size[3];
    bool bar_navigation, prologue_light;
    uint32_t bar_layout_crc, bar_entry_crc;
    struct standing_actor standing;
    struct {
        GLuint texture;
        unsigned mask;
        float sprite[2][6];
        struct { float center[3], tint[3]; } item[8];
    } rabbits;
    struct {
        GLuint texture;
        unsigned height, frames, ticks, count;
        float fps;
        struct { float bounds[4]; unsigned end; } frame[64];
        struct { float origin[3], right[3], up[3], phase; } item[32];
    } flames;
    struct prologue_spotlight spotlight;
    struct {
        GLuint texture;
        unsigned width, height, columns, rows, frames;
        float center[3], right[3], up[3], alpha_clip;
    } wave;
    float bar_markers[6][2], bar_eye_height, bar_field_of_view;
#if defined(__linux__)
    EGLDisplay egl;
    PFNEGLCREATEIMAGEKHRPROC create_image;
    PFNEGLDESTROYIMAGEKHRPROC destroy_image;
    PFNGLEGLIMAGETARGETTEXTURE2DOESPROC image_target;
#endif
};

static inline void rfx_bind_framebuffer(rfx_render_ctx_t *c, GLenum target, GLuint fbo)
{
    if (target == GL_FRAMEBUFFER && (!c->draw_fbo_valid || !c->read_fbo_valid ||
        (c->cur_draw_fbo != fbo || c->cur_read_fbo != fbo))) {
        glBindFramebuffer(target, fbo);
        if (target == GL_FRAMEBUFFER) c->cur_draw_fbo = c->cur_read_fbo = fbo;
        c->draw_fbo_valid = c->read_fbo_valid = true;
    } else if (target == GL_DRAW_FRAMEBUFFER && (!c->draw_fbo_valid || c->cur_draw_fbo != fbo)) {
        glBindFramebuffer(target, fbo);
        c->cur_draw_fbo = fbo;
        c->draw_fbo_valid = true;
    } else if (target == GL_READ_FRAMEBUFFER && (!c->read_fbo_valid || c->cur_read_fbo != fbo)) {
        glBindFramebuffer(target, fbo);
        c->cur_read_fbo = fbo;
        c->read_fbo_valid = true;
    }
}

static inline void rfx_forget_framebuffer(rfx_render_ctx_t *c, GLuint fbo)
{
    if (!fbo) return;
    if (c->cur_draw_fbo == fbo) { c->cur_draw_fbo = 0; c->draw_fbo_valid = false; }
    if (c->cur_read_fbo == fbo) { c->cur_read_fbo = 0; c->read_fbo_valid = false; }
}

static inline void rfx_viewport(rfx_render_ctx_t *c, GLint x, GLint y, GLsizei w, GLsizei h)
{
    if (!c->viewport_valid || c->cur_viewport[0] != x || c->cur_viewport[1] != y ||
        c->cur_viewport[2] != w || c->cur_viewport[3] != h) {
        glViewport(x, y, w, h);
        c->cur_viewport[0] = x; c->cur_viewport[1] = y;
        c->cur_viewport[2] = w; c->cur_viewport[3] = h;
    }
    c->viewport_valid = true;
}
static struct rfx_render_ctx g_render_ctx;
static float ui_verts[4096 * 12];
static uint8_t bar_text_pixels[BAR_TEXT_WIDTH * BAR_TEXT_HEIGHT];
static size_t ui_count;

rfx_render_ctx_t *rfx_render_static_ctx(void) { return &g_render_ctx; }

void rfx_render_set_host_options(rfx_render_ctx_t *ctx, bool bloom_enabled, bool show_fps,
                                 float fps, float frame_ms, const char *video_backend)
{
    if (!ctx) return;
#if defined(RFX_BACKEND_KMSDRM)
    if (ctx->bloom_enabled != bloom_enabled) ctx->bar_cache.valid = false;
#endif
    ctx->bloom_enabled = bloom_enabled;
    ctx->show_fps = show_fps;
    ctx->fps_ema = fps;
    ctx->frame_ms_ema = frame_ms;
    if (video_backend && *video_backend)
        snprintf(ctx->video_backend, sizeof ctx->video_backend, "%s", video_backend);
}
#if defined(__linux__)
static bool extension(const char *list, const char *name)
{
    if (!list) return false;
    size_t n = strlen(name);
    for (const char *p = list; (p = strstr(p, name)) != NULL; p += n)
        if ((p == list || p[-1] == ' ') && (p[n] == ' ' || !p[n])) return true;
    return false;
}
#endif
static GLuint shader(const rfx_render_ctx_t *c, GLenum type, const unsigned char *src, size_t len, const char *define)
{
    enum { VERSION_LINE_BYTES = sizeof("#version 300 es\n") - 1 };
    if (len > INT_MAX || (define && len < VERSION_LINE_BYTES)) return 0;
    GLuint s = glCreateShader(type);
    bool desktop = !c->is_gles && len >= VERSION_LINE_BYTES &&
                   memcmp(src, "#version 300 es\n", VERSION_LINE_BYTES) == 0;
    if (define || desktop) {
        const GLchar *parts[] = {desktop ? "#version 330 core\n" : (const GLchar *)src,
                                 define ? define : "", (const GLchar *)src + VERSION_LINE_BYTES};
        GLint lengths[] = {desktop ? (GLint)(sizeof("#version 330 core\n") - 1) : VERSION_LINE_BYTES,
                           -1, (GLint)(len - VERSION_LINE_BYTES)};
        glShaderSource(s, 3, parts, lengths);
    } else {
        GLint n = (GLint)len;
        const GLchar *p = (const GLchar *)src;
        glShaderSource(s, 1, &p, &n);
    }
    glCompileShader(s);
    GLint ok = 0; glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        GLchar log[4096] = {0};
        glGetShaderInfoLog(s, sizeof log, NULL, log);
        fprintf(stderr, "render: shader compile failed: %s\n", log);
        glDeleteShader(s); return 0;
    }
    return s;
}
static GLuint program(const rfx_render_ctx_t *c, const unsigned char *v, size_t vl, const unsigned char *f, size_t fl,
                      const char *vertex_define, const char *fragment_define, GLuint attribute_source)
{
    GLuint vs = shader(c, GL_VERTEX_SHADER, v, vl, vertex_define);
    GLuint fs = shader(c, GL_FRAGMENT_SHADER, f, fl, fragment_define);
    if (!vs || !fs) { if (vs) glDeleteShader(vs); if (fs) glDeleteShader(fs); return 0; }
    GLuint p = glCreateProgram(); glAttachShader(p, vs); glAttachShader(p, fs);
    glBindAttribLocation(p, 0, "a_pos"); glBindAttribLocation(p, 1, "a_uv");
    glBindAttribLocation(p, 2, "a_rect"); glBindAttribLocation(p, 3, "a_color");
    glBindAttribLocation(p, 4, "a_params");
    if (attribute_source) {
        // The mobile program reads the same VAOs as the regular bar program.
        static const char *const inputs[] = {
            "a_pos", "a_uv", "a_norm", "a_lm_uv", "a_material_tint", "a_material",
            "a_prologue_entry", "a_prologue_table", "a_entry_normal", "a_entry_light"
        };
        for (size_t i = 0; i < sizeof inputs / sizeof *inputs; ++i) {
            GLint location = glGetAttribLocation(attribute_source, inputs[i]);
            if (location >= 0) glBindAttribLocation(p, (GLuint)location, inputs[i]);
        }
    }
    glLinkProgram(p); glDeleteShader(vs); glDeleteShader(fs);
    GLint ok = 0; glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) {
        GLchar log[4096] = {0};
        glGetProgramInfoLog(p, sizeof log, NULL, log);
        fprintf(stderr, "render: program link failed: %s\n", log);
        glDeleteProgram(p); return 0;
    } return p;
}
#define PROGRAM(v,f,e) program(c,v,SHADER_LEN(v),f,SHADER_LEN(f), NULL, (e) ? "\n#define USE_EXTERNAL_OES 1\n" : NULL, 0)
// ASCII 32..127, columns with the top pixel in bit zero.
static const uint8_t font5x7[96][5] = {
    {0},{0,0,95,0,0},{0,7,0,7,0},{20,127,20,127,20},
    {36,42,127,42,18},{35,19,8,100,98},{54,73,85,34,80},{0,5,3,0,0},
    {0,28,34,65,0},{0,65,34,28,0},{20,8,62,8,20},{8,8,62,8,8},
    {0,80,48,0,0},{8,8,8,8,8},{0,96,96,0,0},{32,16,8,4,2},
    {62,81,73,69,62},{0,66,127,64,0},{66,97,81,73,70},{33,65,69,75,49},
    {24,20,18,127,16},{39,69,69,69,57},{60,74,73,73,48},{1,113,9,5,3},
    {54,73,73,73,54},{6,73,73,41,30},{0,54,54,0,0},{0,86,54,0,0},
    {8,20,34,65,0},{20,20,20,20,20},{0,65,34,20,8},{2,1,81,9,6},
    {50,73,121,65,62},{126,17,17,17,126},{127,73,73,73,54},{62,65,65,65,34},
    {127,65,65,34,28},{127,73,73,73,65},{127,9,9,9,1},{62,65,73,73,122},
    {127,8,8,8,127},{0,65,127,65,0},{32,64,65,63,1},{127,8,20,34,65},
    {127,64,64,64,64},{127,2,12,2,127},{127,4,8,16,127},{62,65,65,65,62},
    {127,9,9,9,6},{62,65,81,33,94},{127,9,25,41,70},{70,73,73,73,49},
    {1,1,127,1,1},{63,64,64,64,63},{31,32,64,32,31},{63,64,56,64,63},
    {99,20,8,20,99},{7,8,112,8,7},{97,81,73,69,67},{0,127,65,65,0},
    {2,4,8,16,32},{0,65,65,127,0},{4,2,1,2,4},{64,64,64,64,64},
    {0,1,2,4,0},{32,84,84,84,120},{127,72,68,68,56},{56,68,68,68,32},
    {56,68,68,72,127},{56,84,84,84,24},{8,126,9,1,2},{12,82,82,82,62},
    {127,8,4,4,120},{0,68,125,64,0},{32,64,68,61,0},{127,16,40,68,0},
    {0,65,127,64,0},{124,4,24,4,120},{124,8,4,4,120},{56,68,68,68,56},
    {124,20,20,20,8},{8,20,20,24,124},{124,8,4,4,8},{72,84,84,84,32},
    {4,63,68,64,32},{60,64,64,32,124},{28,32,64,32,28},{60,64,48,64,60},
    {68,40,16,40,68},{12,80,80,80,60},{68,100,84,76,68},{0,8,54,65,0},
    {0,0,127,0,0},{0,65,54,8,0},{8,4,8,16,8},{0}
};

static void texture_setup(GLenum target, GLuint tex, GLint sampling)
{
    glBindTexture(target,tex);
    glTexParameteri(target,GL_TEXTURE_MIN_FILTER,sampling);
    glTexParameteri(target,GL_TEXTURE_MAG_FILTER,sampling);
    glTexParameteri(target,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
    glTexParameteri(target,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
}

static void init_quads(rfx_render_ctx_t *c)
{
    uint8_t atlas[42][80];
    for (unsigned i=0;i<96;i++)
        for (unsigned y=0;y<7;y++)
            for (unsigned x=0;x<5;x++)
                atlas[i/16*7+y][i%16*5+x]=(font5x7[i][x]>>y & 1)*255;
    glGenTextures(1,&c->font);
    texture_setup(GL_TEXTURE_2D,c->font,GL_NEAREST);
    glTexImage2D(GL_TEXTURE_2D,0,GL_R8,80,42,0,GL_RED,GL_UNSIGNED_BYTE,atlas);
    glGenTextures(1,&c->video_tex);
    texture_setup(GL_TEXTURE_2D,c->video_tex,GL_LINEAR);
    glGenTextures(1,&c->video_uv_tex);
    texture_setup(GL_TEXTURE_2D,c->video_uv_tex,GL_LINEAR);
#if defined(__linux__)
    if (c->external) {
        glGenTextures(1,&c->oes_tex);
        texture_setup(GL_TEXTURE_EXTERNAL_OES,c->oes_tex,GL_LINEAR);
    }
#endif
    static const float screen[]={-1,1,0,0, 1,1,1,0, -1,-1,0,1, 1,-1,1,1};
    glGenVertexArrays(1,&c->screen_vao);
    glBindVertexArray(c->screen_vao);
    glGenBuffers(1,&c->screen_vbo);
    glBindBuffer(GL_ARRAY_BUFFER,c->screen_vbo);
    glBufferData(GL_ARRAY_BUFFER,sizeof screen,screen,GL_STATIC_DRAW);
    for (GLuint i=0;i<2;i++) {
        glEnableVertexAttribArray(i);
        glVertexAttribPointer(i,2,GL_FLOAT,GL_FALSE,4*sizeof(float),(void *)(i*2*sizeof(float)));
    }
}

static struct fog_uniforms cache_fog_uniforms(GLuint program)
{
    return (struct fog_uniforms){
        .has_room_fog = glGetUniformLocation(program, "u_has_room_fog"),
        .room_fog_color = glGetUniformLocation(program, "u_room_fog_color"),
        .room_fog_eye = glGetUniformLocation(program, "u_room_fog_eye"),
        .room_fog_far = glGetUniformLocation(program, "u_room_fog_far"),
        .room_fog_near = glGetUniformLocation(program, "u_room_fog_near"),
        .room_fog_profile = glGetUniformLocation(program, "u_room_fog_profile"),
    };
}

static struct bar_uniforms cache_bar_uniforms(GLuint program)
{
    return (struct bar_uniforms){
        .bar_lighting = glGetUniformLocation(program, "u_bar_lighting"),
        .bar_look = glGetUniformLocation(program, "u_bar_look"),
        .bar_shadows = glGetUniformLocation(program, "u_bar_shadows"),
        .bar_viewport = glGetUniformLocation(program, "u_bar_viewport"),
        .duel_fg_z = glGetUniformLocation(program, "u_duel_fg_z"),
        .duel_spot_count = glGetUniformLocation(program, "u_duel_spot_count"),
        .entry_detail = glGetUniformLocation(program, "u_entry_detail"),
        .entry_normals = glGetUniformLocation(program, "u_entry_normals"),
        .fog_range = glGetUniformLocation(program, "u_fog_range"),
        .gallery_inv_size = glGetUniformLocation(program, "u_gallery_inv_size"),
        .gallery_light = glGetUniformLocation(program, "u_gallery_light"),
        .gallery_origin = glGetUniformLocation(program, "u_gallery_origin"),
        .has_gallery_light = glGetUniformLocation(program, "u_has_gallery_light"),
        .has_restroom_tex = glGetUniformLocation(program, "u_has_restroom_tex"),
        .hide_entry_overlap = glGetUniformLocation(program, "u_hide_entry_overlap"),
        .is_prop = glGetUniformLocation(program, "u_is_prop"),
        .material_flags = glGetUniformLocation(program, "u_material_flags"),
        .material_tint = glGetUniformLocation(program, "u_material_tint"),
        .mobile_layout = glGetUniformLocation(program, "u_mobile_layout"),
        .model = glGetUniformLocation(program, "u_model"),
        .mvp = glGetUniformLocation(program, "u_mvp"),
        .normal_layer = glGetUniformLocation(program, "u_normal_layer"),
        .prologue_light = glGetUniformLocation(program, "u_prologue_light"),
        .restroom_candles = glGetUniformLocation(program, "u_restroom_candles"),
        .restroom_tiles = glGetUniformLocation(program, "u_restroom_tiles"),
        .room_id = glGetUniformLocation(program, "u_room_id"),
        .shadow_inv_size = glGetUniformLocation(program, "u_shadow_inv_size"),
        .shadow_origin = glGetUniformLocation(program, "u_shadow_origin"),
        .shadow_volume = glGetUniformLocation(program, "u_shadow_volume"),
        .shaft_eye = glGetUniformLocation(program, "u_shaft_eye"),
        .shaft_fades = glGetUniformLocation(program, "u_shaft_fades"),
        .shaft_lamp = glGetUniformLocation(program, "u_shaft_lamp"),
        .shaft_part = glGetUniformLocation(program, "u_shaft_part"),
        .shaft_profile = glGetUniformLocation(program, "u_shaft_profile"),
        .soul_focus_reach = glGetUniformLocation(program, "u_soul_focus_reach"),
        .soul_hint_slots = glGetUniformLocation(program, "u_soul_hint_slots"),
        .spot_color = glGetUniformLocation(program, "u_spot_color"),
        .spot_cone = glGetUniformLocation(program, "u_spot_cone"),
        .spot_position = glGetUniformLocation(program, "u_spot_position"),
        .tex_array = glGetUniformLocation(program, "u_tex_array"),
        .tex_diff = glGetUniformLocation(program, "u_tex_diff"),
        .tex_lm = glGetUniformLocation(program, "u_tex_lm"),
        .time = glGetUniformLocation(program, "u_time"),
        .use_model = glGetUniformLocation(program, "u_use_model"),
        .use_prologue_spot = glGetUniformLocation(program, "u_use_prologue_spot"),
        .view_eye = glGetUniformLocation(program, "u_view_eye"),
        .fog = cache_fog_uniforms(program),
    };
}

static struct video_uniforms cache_video_uniforms(GLuint program)
{
    return (struct video_uniforms){
        .backdrop_only = glGetUniformLocation(program, "u_backdrop_only"),
        .has_stage_screen_tex = glGetUniformLocation(program, "u_has_stage_screen_tex"),
        .stage_screen_tex = glGetUniformLocation(program, "u_stage_screen_tex"),
        .mosaic_off = glGetUniformLocation(program, "u_mosaic_off"),
        .backdrop_baseline_wave = glGetUniformLocation(program, "u_backdrop_baseline_wave"),
        .backdrop_vignette = glGetUniformLocation(program, "u_backdrop_vignette"),
        .backdrop_wave = glGetUniformLocation(program, "u_backdrop_wave"),
        .drunk_pct = glGetUniformLocation(program, "u_drunk_pct"),
        .duel_backdrop = glGetUniformLocation(program, "u_duel_backdrop"),
        .foreground_offset = glGetUniformLocation(program, "u_foreground_offset"),
        .foreground_scale = glGetUniformLocation(program, "u_foreground_scale"),
        .has_room_fog = glGetUniformLocation(program, "u_has_room_fog"),
        .has_stage_tex = glGetUniformLocation(program, "u_has_stage_tex"),
        .keyed_overlay = glGetUniformLocation(program, "u_keyed_overlay"),
        .place_in_room = glGetUniformLocation(program, "u_place_in_room"),
        .plain_video = glGetUniformLocation(program, "u_plain_video"),
        .rim_glow = glGetUniformLocation(program, "u_rim_glow"),
        .sprite_alpha_clip = glGetUniformLocation(program, "u_sprite_alpha_clip"),
        .sprite_flame = glGetUniformLocation(program, "u_sprite_flame"),
        .sprite_tint = glGetUniformLocation(program, "u_sprite_tint"),
        .sprite_world = glGetUniformLocation(program, "u_sprite_world"),
        .stage_tex = glGetUniformLocation(program, "u_stage_tex"),
        .story_stage = glGetUniformLocation(program, "u_story_stage"),
        .time = glGetUniformLocation(program, "u_time"),
        .use_backdrop_profile = glGetUniformLocation(program, "u_use_backdrop_profile"),
        .use_duel_backdrop = glGetUniformLocation(program, "u_use_duel_backdrop"),
        .video = glGetUniformLocation(program, "u_video"),
        .video_uv = glGetUniformLocation(program, "u_video_uv"),
        .video_v = glGetUniformLocation(program, "u_video_v"),
        .video_planar = glGetUniformLocation(program, "u_video_planar"),
        .video_uv_rect = glGetUniformLocation(program, "u_video_uv_rect"),
        .world_quad = glGetUniformLocation(program, "u_world_quad"),
        .fog = cache_fog_uniforms(program),
    };
}

bool rfx_render_supports_dmabuf(const rfx_render_ctx_t *ctx)
{
#if defined(__linux__)
    return ctx && ctx->gl_ready && ctx->external && ctx->create_image && ctx->destroy_image && ctx->image_target && !ctx->dmabuf_import_failed;
#else
    (void)ctx; return false;
#endif
}

bool rfx_render_init(rfx_render_ctx_t *c, rfx_display_ctx_t *display)
{
    if (!c || !display) return false;
    memset(c, 0, sizeof(*c)); c->display = display;
    c->prep_hover_card = -1;
    c->lineup_hover_hand = -1;
    c->prep_prev_phase = RFX_PHASE_LINEUP_AND_CHANGE;
#if defined(__linux__)
    c->held_vaapi_image = EGL_NO_IMAGE_KHR;
    c->held_vaapi_fd = -1;
#endif
    c->bloom_enabled = true;
    strcpy(c->video_backend, "SW");
    c->music_time_sec = -1.0;
    if (rfx_display_is_headless(display)) {
#if defined(__linux__)
        void *dpy = NULL, *surface = NULL, *context = NULL;
        rfx_display_get_egl(display, &dpy, &surface, &context); (void)surface;
        if (!context || context == EGL_NO_CONTEXT) return true;
#else
        return true;
#endif
    }
    if (!rfx_display_make_current(display)) return false;
#if defined(__linux__)
    void *dpy = NULL, *surface = NULL, *context = NULL;
    rfx_display_get_egl(display, &dpy, &surface, &context); (void)surface;
    c->egl = (EGLDisplay)dpy;
#endif
    if (!rfx_gl_load()) return false;
    c->gl_ready = true;
    rfx_display_get_fb_bits(display, &c->default_depth_bits, &c->default_alpha_bits);
    c->default_samples = 0;
    glGetIntegerv(GL_SAMPLES, &c->default_samples);
    while (glGetError() != GL_NO_ERROR) {}
    glGetFloatv(GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT, &c->max_aniso);
    if (glGetError() != GL_NO_ERROR || c->max_aniso < 2.0f) c->max_aniso = 0.0f;
    else c->max_aniso = fminf(c->max_aniso, 8.0f);
    const char *gl_renderer = (const char *)glGetString(GL_RENDERER);
#if defined(RFX_BACKEND_KMSDRM)
    c->max_msaa_samples = 0;
#else
    glGetIntegerv(GL_MAX_SAMPLES, &c->max_msaa_samples);
    c->max_msaa_samples = (glGetError() == GL_NO_ERROR && c->max_msaa_samples >= 4) ? 4 : 0;
    if (gl_renderer && (strstr(gl_renderer, "llvmpipe") || strstr(gl_renderer, "SwiftShader") ||
                        strstr(gl_renderer, "softpipe")))
        c->max_msaa_samples = 0;
#endif
    const char *ver = (const char *)glGetString(GL_VERSION);
    c->is_gles = ver && strncmp(ver, "OpenGL ES", 9) == 0;
    c->has_etc2 = c->is_gles;
    if (!c->is_gles) {
        GLint nfmt = 0;
        glGetIntegerv(GL_NUM_COMPRESSED_TEXTURE_FORMATS, &nfmt);
        /* GL writes the full list; do not query into a capped buffer. */
        if (nfmt > 0 && nfmt <= 128) {
            GLint fmts[128] = {0};
            glGetIntegerv(GL_COMPRESSED_TEXTURE_FORMATS, fmts);
            for (GLint i = 0; i < nfmt; ++i)
                if (fmts[i] == GL_COMPRESSED_RGBA8_ETC2_EAC) c->has_etc2 = true;
        }
    }
    c->ui = PROGRAM(rfx_ui_sdf_vert, rfx_ui_sdf_frag, false);
    c->bar = PROGRAM(rfx_bar3d_vert, rfx_bar3d_frag, false);
    c->video = PROGRAM(rfx_video_drunk_vert, rfx_video_drunk_frag, false);
    c->video_nv12 = program(c, rfx_video_drunk_vert, SHADER_LEN(rfx_video_drunk_vert),
                           rfx_video_drunk_frag, SHADER_LEN(rfx_video_drunk_frag),
                           NULL, "\n#define USE_NV12_VIDEO 1\n", 0);
    if (!c->ui || !c->bar || !c->video || !c->video_nv12) {
        rfx_render_shutdown(c);
        return false;
    }
    c->ui_u = (struct ui_uniforms){
        .glyph = glGetUniformLocation(c->ui, "u_glyph"),
        .resolution = glGetUniformLocation(c->ui, "u_resolution"),
        .time = glGetUniformLocation(c->ui, "u_time"),
    };
    glUseProgram(c->ui);
    glUniform1i(glGetUniformLocation(c->ui, "u_duel_fg"), 1);
    c->bar_u = cache_bar_uniforms(c->bar);
    glUseProgram(c->bar);
    glUniform1f(c->bar_u.duel_fg_z, -1000.0f);
    c->video_u = cache_video_uniforms(c->video);
    c->video_nv12_u = cache_video_uniforms(c->video_nv12);
    c->bar_restroom = program(c, rfx_bar3d_vert, SHADER_LEN(rfx_bar3d_vert),
                              rfx_bar3d_frag, SHADER_LEN(rfx_bar3d_frag),
                              NULL, "\n#define RFX_RESTROOM_ONLY 1\n", c->bar);
    if (c->bar_restroom) c->bar_restroom_u = cache_bar_uniforms(c->bar_restroom);
    c->video_backdrop = program(c, rfx_video_drunk_vert, SHADER_LEN(rfx_video_drunk_vert),
                                rfx_video_drunk_frag, SHADER_LEN(rfx_video_drunk_frag),
                                NULL, "\n#define RFX_VIDEO_BACKDROP_ONLY 1\n", 0);
    if (c->video_backdrop) c->video_backdrop_u = cache_video_uniforms(c->video_backdrop);
    c->video_keyed_nv12 = program(c, rfx_video_drunk_vert, SHADER_LEN(rfx_video_drunk_vert),
                                   rfx_video_drunk_frag, SHADER_LEN(rfx_video_drunk_frag),
                                   NULL, "\n#define USE_NV12_VIDEO 1\n#define RFX_VIDEO_KEYED_OVERLAY 1\n", 0);
    if (c->video_keyed_nv12) c->video_keyed_nv12_u = cache_video_uniforms(c->video_keyed_nv12);
    c->bloom.program = PROGRAM(rfx_bar_bloom_vert, rfx_bar_bloom_frag, false);
    if (c->bloom.program) {
        c->bloom.source = glGetUniformLocation(c->bloom.program, "u_source");
        c->bloom.room = glGetUniformLocation(c->bloom.program, "u_room");
        c->bloom.pass = glGetUniformLocation(c->bloom.program, "u_pass");
        c->bloom.radius = glGetUniformLocation(c->bloom.program, "u_radius");
        c->bloom.soul_hints = glGetUniformLocation(c->bloom.program, "u_soul_hints");
        c->bloom.hint_overlay = glGetUniformLocation(c->bloom.program, "u_hint_overlay");
        c->bloom.encoded_hint_mask = glGetUniformLocation(c->bloom.program, "u_encoded_hint_mask");
        c->bloom.mask_loc = glGetUniformLocation(c->bloom.program, "u_mask");
        c->bloom.hint_bounds_loc = glGetUniformLocation(c->bloom.program, "u_hint_bounds");
        c->bloom.visible_hint_slots = glGetUniformLocation(c->bloom.program, "u_visible_hint_slots");
        c->bloom.reference_focus_slot = glGetUniformLocation(c->bloom.program, "u_reference_focus_slot");
        c->bloom.focus_color = glGetUniformLocation(c->bloom.program, "u_focus_color");
        c->bloom.focus_params = glGetUniformLocation(c->bloom.program, "u_focus_params");
        c->bloom.focus_aperture = glGetUniformLocation(c->bloom.program, "u_focus_aperture");
        c->bloom.hint_color = glGetUniformLocation(c->bloom.program, "u_hint_color");
        c->bloom.hint_params = glGetUniformLocation(c->bloom.program, "u_hint_params");
        c->bloom.hint_motion = glGetUniformLocation(c->bloom.program, "u_hint_motion");
    }
#if defined(RFX_BACKEND_KMSDRM)
    static const char mobile_bar_define[] = "\n#define RFX_FREE_MOBILE_BAR 1\n";
    c->free_mobile_bar = program(c, rfx_bar3d_vert, SHADER_LEN(rfx_bar3d_vert),
                                rfx_bar3d_frag, SHADER_LEN(rfx_bar3d_frag),
                                mobile_bar_define, mobile_bar_define, c->bar);
    if (c->free_mobile_bar) {
        static const char opaque_bar_define[] = "\n#define RFX_FREE_MOBILE_BAR 1\n#define RFX_BAR_OPAQUE 1\n";
        c->free_mobile_opaque = program(c, rfx_bar3d_vert, SHADER_LEN(rfx_bar3d_vert),
                                        rfx_bar3d_frag, SHADER_LEN(rfx_bar3d_frag),
                                        mobile_bar_define, opaque_bar_define, c->bar);
    }
#endif
#if defined(__linux__)
    if (c->is_gles && c->egl && c->egl != EGL_NO_DISPLAY &&
        extension(eglQueryString(c->egl, EGL_EXTENSIONS), "EGL_EXT_image_dma_buf_import") &&
        extension((const char *)glGetString(GL_EXTENSIONS), "GL_OES_EGL_image_external_essl3")) {
        c->create_image = (PFNEGLCREATEIMAGEKHRPROC)eglGetProcAddress("eglCreateImageKHR");
        c->destroy_image = (PFNEGLDESTROYIMAGEKHRPROC)eglGetProcAddress("eglDestroyImageKHR");
        c->image_target = (PFNGLEGLIMAGETARGETTEXTURE2DOESPROC)eglGetProcAddress("glEGLImageTargetTexture2DOES");
        if (c->create_image && c->destroy_image && c->image_target)
            c->external = PROGRAM(rfx_video_drunk_vert, rfx_video_drunk_frag, true);
    }
#endif
    if (c->free_mobile_bar) c->free_mobile_bar_u = cache_bar_uniforms(c->free_mobile_bar);
    if (c->free_mobile_opaque) c->free_mobile_opaque_u = cache_bar_uniforms(c->free_mobile_opaque);
#if defined(RFX_BACKEND_KMSDRM)
#define RFX_BAR_FOG_DEFINE "\n#define RFX_VERTEX_ROOM_FOG 1\n"
    const char *vertex_fog = RFX_BAR_FOG_DEFINE;
#else
#define RFX_BAR_FOG_DEFINE ""
    const char *vertex_fog = NULL;
#endif
    c->bar_lit_masked = program(c, rfx_bar3d_vert, SHADER_LEN(rfx_bar3d_vert),
                               rfx_bar3d_frag, SHADER_LEN(rfx_bar3d_frag),
                               vertex_fog, "\n#define RFX_FREE_BAR_LIT 1\n" RFX_BAR_FOG_DEFINE, c->bar);
    c->bar_lit_opaque = program(c, rfx_bar3d_vert, SHADER_LEN(rfx_bar3d_vert),
                               rfx_bar3d_frag, SHADER_LEN(rfx_bar3d_frag),
                               vertex_fog, "\n#define RFX_FREE_BAR_LIT 1\n#define RFX_BAR_OPAQUE 1\n"
                               RFX_BAR_FOG_DEFINE, c->bar);
#undef RFX_BAR_FOG_DEFINE
    if (c->bar_lit_opaque) c->bar_lit_opaque_u = cache_bar_uniforms(c->bar_lit_opaque);
    if (c->bar_lit_masked) c->bar_lit_masked_u = cache_bar_uniforms(c->bar_lit_masked);
#if defined(__linux__)
    if (c->external) {
        c->external_u = cache_video_uniforms(c->external);
        c->external_keyed = program(c, rfx_video_drunk_vert, SHADER_LEN(rfx_video_drunk_vert),
                                    rfx_video_drunk_frag, SHADER_LEN(rfx_video_drunk_frag),
                                    NULL, "\n#define USE_EXTERNAL_OES 1\n#define RFX_VIDEO_KEYED_OVERLAY 1\n", 0);
        if (c->external_keyed) c->external_keyed_u = cache_video_uniforms(c->external_keyed);
    }
    for (unsigned i = 0; i < OES_IMAGE_CACHE_SLOTS; ++i)
        c->oes_cache[i] = (struct oes_image){.fd = -1, .image = EGL_NO_IMAGE_KHR};
#endif
    static const float quad[] = {0,0,0,0, 1,0,1,0, 0,1,0,1, 1,1,1,1};
    glGenVertexArrays(1, &c->vao); glBindVertexArray(c->vao);
    glGenBuffers(1, &c->quad); glBindBuffer(GL_ARRAY_BUFFER, c->quad);
    glBufferData(GL_ARRAY_BUFFER, sizeof(quad), quad, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0); glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 4*sizeof(float), (void *)0);
    glEnableVertexAttribArray(1); glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 4*sizeof(float), (void *)(2*sizeof(float)));
    glGenBuffers(1, &c->instances); glBindBuffer(GL_ARRAY_BUFFER, c->instances);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(UI_VBO_CAP * 12u * sizeof(float)), NULL, GL_STREAM_DRAW);
    for (GLuint i = 0; i < 3; ++i) { glEnableVertexAttribArray(i+2); glVertexAttribPointer(i+2, 4, GL_FLOAT, GL_FALSE, 12*sizeof(float), (void *)(size_t)(i*4*sizeof(float))); glVertexAttribDivisor(i+2, 1); }
    init_quads(c);
    glGenTextures(1,&c->white);
    texture_setup(GL_TEXTURE_2D,c->white,GL_NEAREST);
    const uint32_t white=UINT32_MAX;
    glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,1,1,0,GL_RGBA,GL_UNSIGNED_BYTE,&white);
    if (glGetError()!=GL_NO_ERROR) { rfx_render_shutdown(c); return false; }
    // The screen VAO has top-origin UVs; framebuffer textures have a bottom origin.
    static const unsigned char post_fx_vert[] =
        "#version 300 es\n"
        "layout(location=0) in vec2 a_pos; layout(location=1) in vec2 a_uv;"
        "out mediump vec2 v_uv;"
        "void main(){ v_uv=vec2(a_uv.x,1.0-a_uv.y); gl_Position=vec4(a_pos,0.0,1.0); }";
    c->post_fx_prog = program(c, post_fx_vert, sizeof post_fx_vert - 1,
                              rfx_post_fx_frag, SHADER_LEN(rfx_post_fx_frag), NULL, NULL, 0);
    if (c->post_fx_prog) {
        c->post_fx_tex = glGetUniformLocation(c->post_fx_prog, "u_tex");
        c->post_fx_mode = glGetUniformLocation(c->post_fx_prog, "u_mode");
        c->post_fx_time = glGetUniformLocation(c->post_fx_prog, "u_time");
        c->post_fx_res = glGetUniformLocation(c->post_fx_prog, "u_res");
    }
    if (glGetError() != GL_NO_ERROR) {
        if (c->post_fx_prog) glDeleteProgram(c->post_fx_prog);
        c->post_fx_prog = 0;
        while (glGetError() != GL_NO_ERROR) {}
    }
    const char *version = (const char *)glGetString(GL_VERSION);
    fprintf(stderr, "render: gl_ready=1 renderer=%s version=%s\n",
            gl_renderer ? gl_renderer : "unknown", version ? version : "unknown");
    return true;
}
static uint64_t read_le(const uint8_t *p, unsigned n)
{ uint64_t v = 0; for (unsigned i = 0; i < n; ++i) v |= (uint64_t)p[i] << (8*i); return v; }
static bool range(uint64_t off, uint64_t len, size_t size)
{ return off <= size && len <= size - off; }
static const char *subtitle_language(char tag[32], bool interactive)
{
    const char *setting = getenv("OPENREFLUX_SUBTITLE_LANGUAGE");
    if (interactive && setting && !strcmp(setting, "off")) setting = NULL;
    if (!setting || !*setting) setting = getenv("LC_ALL");
    if (!setting || !*setting) setting = getenv("LC_MESSAGES");
    if (!setting || !*setting) setting = getenv("LANG");
    size_t n = 0;
    while (setting && *setting && *setting != '.' && *setting != '@' && n < 31) {
        unsigned char ch = (unsigned char)*setting++;
        tag[n++] = ch == '_' ? '-' : (char)tolower(ch);
    }
    tag[n] = '\0';
    if (strcmp(tag, "off") == 0) return interactive ? "en" : NULL;
    if (!strcmp(tag, "zh") || !strncmp(tag, "zh-", 3)) {
        if (!strncmp(tag, "zh-hant", 7) || !strncmp(tag, "zh-tw", 5) ||
            !strncmp(tag, "zh-hk", 5) || !strncmp(tag, "zh-mo", 5))
            return "zh-hant";
        return "zh-hans";
    }
    if (!strcmp(tag, "pt") || !strncmp(tag, "pt-", 3)) return "pt-br";
    if (!strncmp(tag, "es-", 3) && strcmp(tag, "es-es")) return "es-419";
    char *region = strchr(tag, '-');
    if (region) *region = '\0';
    return tag;
}

static bool mount_subtitles(rfx_render_ctx_t *c, const uint8_t *rows,
                            uint64_t size, uint64_t width, uint64_t height)
{
    if (!width || width > 2048 || !height || height > 256 || size <= RFX_REACTION_VOICE_COUNT)
        return false;
    size -= RFX_REACTION_VOICE_COUNT;
    uint64_t row_size = width * height, count = size / row_size;
    if (size % row_size || count > RFX_REACTION_VOICE_COUNT) return false;
    bool seen[RFX_REACTION_VOICE_COUNT + 1] = {false};
    uint64_t matched = 0;
    for (unsigned i = 0; i < RFX_REACTION_VOICE_COUNT; ++i) {
        uint8_t row = rows[i];
        if (row > count || (row && seen[row])) return false;
        if (row) { seen[row] = true; ++matched; }
    }
    if (matched != count) return false;
    c->subtitle_rows = rows;
    c->subtitle_width = (GLsizei)width;
    c->subtitle_height = (GLsizei)height;
    return true;
}

static float pack_float(const uint8_t *p)
{
    uint32_t bits = (uint32_t)read_le(p, 4);
    float value;
    memcpy(&value, &bits, sizeof value);
    return value;
}

static bool mount_reaction_framing(rfx_render_ctx_t *c, const uint8_t *data, uint64_t size)
{
    if (size != 20 || memcmp(data, "RFT1", 4)) return false;
    unsigned clip = (unsigned)read_le(data + 4, 4);
    uint32_t start = (uint32_t)read_le(data + 8, 4);
    uint32_t blend = (uint32_t)read_le(data + 12, 4);
    float scale = pack_float(data + 16);
    if (!clip || clip > UINT16_MAX || start > 60000000 || blend > 60000000 ||
        !(scale >= 1.0f && scale <= 2.0f)) return false;
    c->reaction_framing.clip = clip;
    c->reaction_framing.start_us = start;
    c->reaction_framing.blend_us = blend;
    c->reaction_framing.scale = scale;
    return true;
}

static bool mount_drunk_profiles(rfx_render_ctx_t *c, const uint8_t *p, uint64_t size)
{
    if (size < 8 || memcmp(p, "RDP1", 4)) return false;
    unsigned count = (unsigned)read_le(p + 4, 4);
    if (count < 2 || count > DRUNK_PROFILE_LIMIT || size != 8 + count * DRUNK_PROFILE_BYTES)
        return false;
    double previous = -1;
    for (unsigned i = 0; i < count; ++i) {
        const uint8_t *row = p + 8 + i * DRUNK_PROFILE_BYTES;
        struct drunk_profile *profile = &c->drunk_profiles[i];
        uint64_t bits = read_le(row, 8);
        memcpy(&profile->threshold, &bits, sizeof profile->threshold);
        for (unsigned k = 0; k < 4; ++k) {
            profile->wave[k] = pack_float(row + 8 + k * 4);
            profile->vignette[k] = pack_float(row + 24 + k * 4);
        }
        const float *wave = profile->wave, *color = profile->vignette;
        if (!(profile->threshold > previous && profile->threshold >= 0 && profile->threshold < 1 &&
              wave[0] >= 0 && wave[0] <= 1 && fabsf(wave[1]) <= 4 && fabsf(wave[2]) <= 4 &&
              wave[3] > 0 && wave[3] <= 4 && color[0] >= 0 && color[0] <= 1 &&
              color[1] >= 0 && color[1] <= 1 && color[2] >= 0 && color[2] <= 1 &&
              (color[3] == -1 || (color[3] >= 0 && color[3] <= 1))))
            return false;
        previous = profile->threshold;
    }
    if (c->drunk_profiles[0].threshold != 0) return false;
    c->drunk_profile_count = count;
    fprintf(stderr, "render: drunk_profiles=%u\n", count);
    return true;
}

static const struct drunk_profile *active_drunk_profile(const rfx_render_ctx_t *c, float ratio)
{
    if (!c->drunk_profile_count) return NULL;
    unsigned i = c->drunk_profile_count - 1;
    while (i && !((double)ratio > c->drunk_profiles[i].threshold)) --i;
    return &c->drunk_profiles[i];
}

static uint16_t dialogue_line_count(const uint8_t *text, uint64_t size)
{
    if (size < 16 || memcmp(text, "BDT1", 4)) return 0;
    uint64_t count = read_le(text + 4, 2), header = 8 + 4 * (count + 1);
    if (count == 0 || read_le(text + 6, 2) || header >= size || read_le(text + 8, 4))
        return 0;
    uint64_t previous = 0;
    for (uint64_t i = 1; i <= count; ++i) {
        uint64_t end = read_le(text + 8 + i * 4, 4);
        if (end <= previous || end > size - header) return 0;
        previous = end;
    }
    return previous == size - header ? (uint16_t)count : 0;
}

static bool mount_first_win_text(rfx_render_ctx_t *c, const uint8_t *bank, uint64_t size,
                                 const char *language)
{
    if (size < 24 || memcmp(bank,"FVT1",4) || read_le(bank + 6,2)) return false;
    unsigned count = (unsigned)read_le(bank + 4,2);
    uint64_t expected = 8 + 16u * count;
    if (!count || count > 32 || expected >= size) return false;
    const uint8_t *fallback = NULL;
    const uint8_t *selected = NULL;
    for (unsigned i = 0; i < count; ++i) {
        const uint8_t *row = bank + 8 + 16u * i;
        char locale[9] = {0};
        memcpy(locale,row,8);
        uint64_t offset = read_le(row + 8,4), length = read_le(row + 12,4);
        if (offset != expected || !range(offset,length,size) || dialogue_line_count(bank + offset,length) != 8)
            return false;
        if (!strcmp(locale,"en")) fallback = bank + offset;
        if (language && !strcmp(locale,language)) selected = bank + offset;
        expected += length;
    }
    if (!fallback || expected != size) return false;
    c->first_win_text = selected ? selected : fallback;
    fprintf(stderr,"render: first_win=%s lines=8\n",selected ? language : "en");
    return true;
}

static bool mount_bar_text(rfx_render_ctx_t *c, const uint8_t *entry,
                           const rfx_mapped_file_t *pak, uint64_t kind)
{
    uint64_t pos = read_le(entry + 8, 8), size = read_le(entry + 16, 8);
    if (!range(pos,size,pak->size) || read_le(entry + 24,4) != BAR_TEXT_WIDTH ||
        read_le(entry + 28,4) != BAR_TEXT_HEIGHT)
        return false;
    const uint8_t *text = pak->data + pos;
    uint16_t lines = dialogue_line_count(text,size);
    if (!lines || lines > UINT8_MAX) return false;
    uint8_t count = (uint8_t)lines;
    if (kind == 28) {
        if (count != TRICK_CARD_COUNT * TRICK_RANK_COUNT) return false;
        c->trick_text = text;
        c->trick_german = !strcmp((const char *)(entry + 36), "de");
    } else if (kind == 21) {
        c->prologue_text = text;
        c->prologue_text_lines = (uint8_t)count;
    } else if (kind == 47) {
        if (count != c->painting_position_count) return false;
        c->painting_text = text;
        c->painting_text_lines = count;
        c->painting_german = !strcmp((const char *)(entry + 36), "de");
    } else {
        c->bar_text = text;
        c->bar_text_lines = count;
        c->bar_german = !strcmp((const char *)(entry + 36), "de");
    }
    const char *bank = kind == 28 ? "trick_catalog" : kind == 21 ? "prologue" : kind == 47 ? "painting" : "bar_dialogue";
    fprintf(stderr, "render: %s=%s lines=%u\n", bank,
            (const char *)(entry + 36), (unsigned)count);
    return true;
}

static int language_rank(const uint8_t *entry, const char *language)
{
    const char *name = (const char *)(entry + 36);
    if (!language || !memchr(name, '\0', 28)) return 0;
    return !strcmp(name, language) ? 2 : !strcmp(name, "en") ? 1 : 0;
}

static void release_mesh(struct mesh *m)
{
    if (!m->vao) return;
    glDeleteVertexArrays(1, &m->vao);
    glDeleteBuffers(1, &m->vbo);
    glDeleteBuffers(1, &m->ibo);
    *m = (struct mesh){0};
}

static void upload_mesh(GLuint program, struct mesh *m, const uint8_t *vertices, unsigned vcount,
                        const uint8_t *indices, unsigned icount, unsigned stride)
{
    release_mesh(m);
    glGenVertexArrays(1, &m->vao);
    glBindVertexArray(m->vao);
    glGenBuffers(1, &m->vbo);
    glBindBuffer(GL_ARRAY_BUFFER, m->vbo);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)vcount * stride, vertices, GL_STATIC_DRAW);
    glGenBuffers(1, &m->ibo);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, m->ibo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, (GLsizeiptr)icount * 2, indices, GL_STATIC_DRAW);
    const char *names[] = {"a_pos", "a_norm", "a_uv", "a_lm_uv"};
    const GLint sizes[] = {3, 3, 2, 2};
    const size_t offsets[] = {0, 12, 24, 32};
    for (unsigned i = 0; i < (stride == 40 ? 4u : 3u); ++i) {
        GLint loc = glGetAttribLocation(program, names[i]);
        if (loc < 0) continue;
        glEnableVertexAttribArray((GLuint)loc);
        glVertexAttribPointer((GLuint)loc, sizes[i], GL_FLOAT, GL_FALSE, (GLsizei)stride, (void *)offsets[i]);
    }
    if (stride == 48) {
        GLint tint = glGetAttribLocation(program, "a_material_tint");
        GLint material = glGetAttribLocation(program, "a_material");
        if (tint >= 0) {
            glEnableVertexAttribArray((GLuint)tint);
            glVertexAttribPointer((GLuint)tint, 3, GL_FLOAT, GL_FALSE, 48, (void *)32);
        }
        if (material >= 0) {
            glEnableVertexAttribArray((GLuint)material);
            glVertexAttribIPointer((GLuint)material, 2, GL_UNSIGNED_SHORT, 48, (void *)44);
        }
    }
    m->count = (GLsizei)icount;
}

static uint8_t *decode_etc2(GLsizei width, GLsizei height, GLsizei size, const uint8_t *data)
{
    if (width <= 0 || height <= 0 || size < 0 || (size_t)width > SIZE_MAX / 4 / (size_t)height) return NULL;
    uint8_t *rgba = malloc((size_t)width * (size_t)height * 4);
    if (rgba && !rfx_decode_etc2_rgba8_eac(data, (size_t)size, (unsigned)width, (unsigned)height, rgba)) {
        free(rgba);
        return NULL;
    }
    return rgba;
}

#if !defined(RFX_BACKEND_KMSDRM)
static void apply_mipmaps_and_aniso(const rfx_render_ctx_t *c, GLenum target)
{
    if (c->max_aniso >= 2.0f) {
        glTexParameterf(target, GL_TEXTURE_MAX_ANISOTROPY_EXT, c->max_aniso);
        (void)glGetError();
    }
    PFNGLGENERATEMIPMAPPROC generate_mipmap = glGenerateMipmap;
    if (generate_mipmap) {
        generate_mipmap(target);
        glTexParameteri(target, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    }
}
#endif

static bool upload_etc2(const rfx_render_ctx_t *c, GLuint *texture, GLsizei width, GLsizei height,
                        GLsizei size, const uint8_t *data, bool mipmaps)
{
#if defined(RFX_BACKEND_KMSDRM)
    mipmaps = false;
#endif
    const bool compressed = c->has_etc2 && !mipmaps;
    uint8_t *rgba = compressed ? NULL : decode_etc2(width, height, size, data);
    if (!compressed && !rgba) return false;
    if (*texture) glDeleteTextures(1, texture);
    glGenTextures(1, texture);
    glBindTexture(GL_TEXTURE_2D, *texture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    if (compressed)
        glCompressedTexImage2D(GL_TEXTURE_2D, 0, GL_COMPRESSED_RGBA8_ETC2_EAC, width, height, 0, size, data);
    else
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    free(rgba);
#if !defined(RFX_BACKEND_KMSDRM)
    if (mipmaps) {
        if (glGetError() != GL_NO_ERROR) return false;
        apply_mipmaps_and_aniso(c, GL_TEXTURE_2D);
    }
#endif
    return *texture != 0;
}

static bool upload_flipbook_frame(rfx_render_ctx_t *c, struct flipbook_bank *bank,
                                                          uint8_t kind, uint8_t frame_idx)
{
    if (!bank->base || kind < 1 || kind > bank->count) return false;
    const struct flipbook_desc *item = &bank->items[kind - 1];
    uint8_t f = (uint8_t)(frame_idx % item->frames);
    if (bank->tex && bank->uploaded_kind == kind && bank->uploaded_frame == f) return true;
    const uint8_t *src = bank->base + item->offset + (uint64_t)f * item->frame_bytes;
    c->ui_bound_tex = 0;
    glActiveTexture(GL_TEXTURE0);
    if (bank->tex && bank->tex_w == item->w && bank->tex_h == item->h) {
        glBindTexture(GL_TEXTURE_2D, bank->tex);
        if (c->has_etc2)
            glCompressedTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, item->w, item->h,
                                      GL_COMPRESSED_RGBA8_ETC2_EAC, (GLsizei)item->frame_bytes, src);
        else {
            uint8_t *rgba = decode_etc2(item->w, item->h, (GLsizei)item->frame_bytes, src);
            if (!rgba) return false;
            glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, item->w, item->h, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
            free(rgba);
        }
    } else {
        if (!upload_etc2(c, &bank->tex, item->w, item->h, (GLsizei)item->frame_bytes, src, false)) return false;
        bank->tex_w = item->w;
        bank->tex_h = item->h;
    }
    bank->uploaded_kind = kind;
    bank->uploaded_frame = f;
    return bank->tex != 0;
}

static bool mount_tray_art(rfx_render_ctx_t *c, const uint8_t *data, uint64_t size,
                           uint64_t width, uint64_t height)
{
    const unsigned header = 8 + 8 * TRAY_CLIPS;
    if (size < header || memcmp(data,"DPA1",4) ||
        data[6] != TRAY_BOTTLES || data[7] != TRAY_CLIPS)
        return false;
    unsigned tiles = (unsigned)read_le(data + 4,2);
    if (tiles <= TRAY_BOTTLES || tiles > TRAY_MAX_TILES || width != TRAY_COLS * TRAY_TILE ||
        height != TRAY_TILE * ((tiles + TRAY_COLS - 1) / TRAY_COLS) || size != header + width * height)
        return false;
    struct tray_clip clips[TRAY_CLIPS];
    unsigned next = TRAY_BOTTLES;
    for (unsigned i = 0; i < TRAY_CLIPS; ++i) {
        const uint8_t *row = data + 8 + 8 * i;
        clips[i] = (struct tray_clip){(unsigned)read_le(row,2), (unsigned)read_le(row + 2,2), pack_float(row + 4)};
        if (clips[i].first != next || !clips[i].count || !(clips[i].fps >= 1 && clips[i].fps <= 60))
            return false;
        next += clips[i].count;
    }
    if (next != tiles) return false;
    memcpy(c->tray_clips,clips,sizeof clips);
    if (c->gl_ready &&
        !upload_etc2(c, &c->tray_texture,(GLsizei)width,(GLsizei)height,(GLsizei)(size - header),data + header,true)) return false;
    fprintf(stderr,"render: tray_bottles=%u tray_glass_frames=%u\n",TRAY_BOTTLES,tiles - TRAY_BOTTLES);
    return true;
}

static void release_bar_geometry(struct bar_geometry *geometry, bool gl_ready)
{
    if (gl_ready) {
        for (unsigned i = 0; i < geometry->uploaded_batches; ++i)
            release_mesh(&geometry->batches[i].mesh);
        if (geometry->uploaded_textures)
            glDeleteTextures((GLsizei)geometry->uploaded_textures, geometry->textures);
        if (geometry->texture_array)
            glDeleteTextures(1, &geometry->texture_array);
        if (geometry->surface_normals)
            glDeleteTextures(1, &geometry->surface_normals);
        for (unsigned i = 0; i < geometry->batch_count; ++i) {
            glDeleteBuffers(1, &geometry->batches[i].intro_light_vbo);
            glDeleteBuffers(1, &geometry->batches[i].entry_surface_vbo);
        }
    }
    memset(geometry,0,sizeof *geometry);
}

static void release_bar_framebuffer(rfx_render_ctx_t *c, struct bar_framebuffer *target)
{
    if (target->fbo) { rfx_forget_framebuffer(c, target->fbo); glDeleteFramebuffers(1, &target->fbo); }
    if (target->color) glDeleteRenderbuffers(1, &target->color);
    if (target->color_tex) glDeleteTextures(1, &target->color_tex);
    if (target->depth) glDeleteRenderbuffers(1, &target->depth);
    *target = (struct bar_framebuffer){0};
}

static void release_bar_bloom_targets(rfx_render_ctx_t *c, struct bar_bloom *bloom);

static void release_bar_layout(rfx_render_ctx_t *c)
{
    if (c->gl_ready) {
        release_bar_framebuffer(c, &c->bar_cache.target);
        release_bar_framebuffer(c, &c->msaa_target);
        release_bar_bloom_targets(c, &c->bloom);
    }
    c->bar_cache = (struct bar_view_cache){0};
    release_bar_geometry(&c->bar_layout, c->gl_ready);
    release_bar_geometry(&c->bar_entry, c->gl_ready);
    release_bar_geometry(&c->bar_search_passage, c->gl_ready);
    c->bar_layout_crc = c->bar_entry_crc = 0;
    memset(c->fog,0,sizeof c->fog);
    c->prologue_light = false;
    if (c->gl_ready && c->bar_shadow_volume) glDeleteTextures(1, &c->bar_shadow_volume);
    c->bar_shadow_volume = 0;
    if (c->gl_ready && c->bar_gallery_light) glDeleteTextures(1, &c->bar_gallery_light);
    c->bar_gallery_light = 0;
    const GLuint duel_textures[] = {
        c->duel_backdrop, c->duel_pick_backdrop, c->duel_table_backdrop,
        c->duel_fg_table, c->duel_pick_fg, c->duel_table_fg,
    };
    if (c->gl_ready) glDeleteTextures(6, duel_textures);
    c->duel_backdrop = c->duel_pick_backdrop = c->duel_table_backdrop = c->duel_lineup_backdrop = 0;
    c->duel_fg_table = c->duel_pick_fg = c->duel_table_fg = 0;
    c->duel_cache_failed = false;
    c->duel = (struct duel_view){0};
}

static bool mount_duel_view(rfx_render_ctx_t *c, const uint8_t *data, uint64_t size)
{
    if (size < 64 || memcmp(data,"DTV1",4)) return false;
    unsigned count = (unsigned)read_le(data + 4,4);
    if (!count || count > DUEL_SPOT_LIMIT || size != 64u + 48u * count) return false;
    for (uint64_t off = 8; off < size; off += 4)
        if (!isfinite(pack_float(data + off))) return false;
    struct duel_view *duel = &c->duel;
    for (unsigned i = 0; i < 3; ++i) {
        duel->eye[i] = pack_float(data + 8 + 4 * i);
        if (fabsf(duel->eye[i]) > 50) return false;
    }
    duel->yaw = pack_float(data + 20);
    duel->pitch = pack_float(data + 24);
    duel->fov = pack_float(data + 28);
    if (fabsf(duel->yaw) > 4 || fabsf(duel->pitch) > 1.6f || duel->fov < 35 || duel->fov > 120)
        return false;
    for (unsigned i = 0; i < 4; ++i) {
        duel->sun_color[i] = pack_float(data + 32 + 4 * i);
        duel->sun_direction[i] = pack_float(data + 48 + 4 * i);
    }
    for (unsigned i = 0; i < count; ++i) {
        for (unsigned k = 0; k < 3; ++k)
            for (unsigned j = 0; j < 4; ++j)
                duel->spots[i][k][j] = pack_float(data + 64 + 48 * i + 16 * k + 4 * j);
        if (fabsf(duel->spots[i][0][3]) < .0025f || duel->spots[i][1][3] <= duel->spots[i][2][3])
            return false;
    }
    duel->spot_count = count;
    fprintf(stderr,"render: duel_view=%.1f deg spots=%u\n",duel->fov,count);
    return true;
}

enum {
    BAR_MASKED = 1,
    BAR_HIDE_DURING_ENTRY = 8,
    BAR_SOUL_HINT = 128,
    BAR_SOUL_HINT_SHIFT = 8,
    BAR_MATERIAL_FLAGS = 1023
};

static bool read_soul_hint_material(const uint8_t *data, float values[8])
{
    for (unsigned i = 0; i < 8; ++i) {
        values[i] = pack_float(data + 4 * i);
        if (!isfinite(values[i])) return false;
    }
    return values[0] >= 0 && values[0] <= 16 && values[1] >= 0 && values[1] <= 16 &&
           values[2] > 0 && values[2] <= 16 && values[3] >= .5f && values[3] <= 6 &&
           values[4] >= values[3] && values[4] <= 24 &&
           values[5] >= 0 && values[5] <= 1 && values[6] >= 0 && values[6] <= 1 &&
           values[7] >= 0 && values[7] <= 1;
}

static bool read_soul_hint_motion(const uint8_t *data, float values[7])
{
    for (unsigned i = 0; i < 7; ++i) {
        values[i] = pack_float(data + 4 * i);
        if (!isfinite(values[i])) return false;
    }
    return values[0] >= 0 && values[0] <= 1 && values[1] >= .1f && values[1] <= 20 &&
           values[2] >= 0 && values[2] <= 2 && values[3] >= values[2] && values[3] <= 4 &&
           values[4] >= .01f && values[4] <= .95f && values[5] >= 1 && values[5] <= 16 &&
           values[6] >= 0 && values[6] <= .25f;
}

static bool mount_bar_soul_hints(rfx_render_ctx_t *c, const uint8_t *data, size_t size)
{
    const bool animated = size == 132 && memcmp(data, "SHN3", 4) == 0;
    const bool with_focus = animated || (size == 76 && memcmp(data, "SHN2", 4) == 0);
    if (!with_focus && (size != 36 || memcmp(data, "SHN1", 4))) return false;
    if (!read_soul_hint_material(data + 4, c->soul_hint_profile)) return false;
    c->soul_focus_reach = 0;
    if (with_focus) {
        const float reach = pack_float(data + 68), radius = pack_float(data + 72);
        if (!(reach >= .25f && reach <= 3.f && radius >= .005f && radius <= .15f) ||
            !read_soul_hint_material(data + 36, c->soul_focus_profile)) return false;
        c->soul_focus_reach = reach;
        c->soul_focus_radius = radius;
    }
    return !animated || (read_soul_hint_motion(data + 76, c->soul_hint_motion) &&
                         read_soul_hint_motion(data + 104, c->soul_focus_motion));
}

static void bar_draw_runs(struct bar_batch *batch, const uint8_t *vertices,
                          const uint8_t *indices, unsigned count, unsigned stride)
{
    // Keep the index order, including coplanar details that share depth.
    for (unsigned i = 0; i < count; i += 3) {
        bool masked = false;
        for (unsigned j = 0; j < 3; ++j) {
            unsigned index = (unsigned)read_le(indices + (i + j) * 2, 2);
            masked |= (vertices[index * stride + 46] & BAR_MASKED) != 0;
        }
        unsigned run = batch->draw_run_count;
        if (run && batch->draw_runs[run - 1].masked == masked) {
            batch->draw_runs[run - 1].count += 3;
        } else if (run < BAR_DRAW_RUNS) {
            batch->draw_runs[run] = (struct bar_draw_run){i, 3, masked};
            ++batch->draw_run_count;
        } else {
            // Unusually interleaved materials use one draw with the general mobile shader.
            batch->draw_run_count = 0;
            return;
        }
    }
}

static bool mount_bar_geometry(rfx_render_ctx_t *c, struct bar_geometry *geometry,
                               const uint8_t *data, size_t size, uint64_t count)
{
    if (size < 12 || size > BAR_LAYOUT_MAX_BYTES || !count || count > BAR_LAYOUT_BATCHES ||
        read_le(data + 4, 4) != count)
        return false;
    bool desktop_lit = !memcmp(data, "B3D3", 4);
    bool mobile_lit = !memcmp(data, "B3M2", 4);
    bool mobile = mobile_lit || !memcmp(data, "B3M1", 4);
    if (!mobile && !desktop_lit && memcmp(data, "B3D2", 4)) return false;
    uint64_t texture_count = read_le(data + 8, 4);
    if (!texture_count || texture_count > BAR_LAYOUT_BATCHES) return false;

    const bool compressed_array =
#if defined(RFX_BACKEND_KMSDRM)
        c->has_etc2;
#else
        false;
#endif
    if (c->gl_ready && mobile) {
        glGenTextures(1, &geometry->texture_array);
        glBindTexture(GL_TEXTURE_2D_ARRAY, geometry->texture_array);
        glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        if (compressed_array)
            glTexStorage3D(GL_TEXTURE_2D_ARRAY, 1, GL_COMPRESSED_RGBA8_ETC2_EAC,
                           BAR_LAYOUT_LAYER_SIZE, BAR_LAYOUT_LAYER_SIZE, (GLsizei)texture_count);
        else
            glTexImage3D(GL_TEXTURE_2D_ARRAY, 0, GL_RGBA8, BAR_LAYOUT_LAYER_SIZE,
                         BAR_LAYOUT_LAYER_SIZE, (GLsizei)texture_count, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
        if (glGetError() != GL_NO_ERROR) goto invalid;
    }

    size_t off = 12;
    for (unsigned i = 0; i < texture_count; ++i) {
        if (!range(off, 8, size)) goto invalid;
        uint64_t w = read_le(data + off, 4), h = read_le(data + off + 4, 4);
        off += 8;
        if (!w || w > 512 || !h || h > 512 ||
            (mobile && (w != BAR_LAYOUT_LAYER_SIZE || h != BAR_LAYOUT_LAYER_SIZE)))
            goto invalid;
        uint64_t bytes = ((w + 3) / 4) * ((h + 3) / 4) * 16;
        if (!range(off, bytes, size)) goto invalid;
        if (c->gl_ready) {
            if (mobile) {
                if (compressed_array) glCompressedTexSubImage3D(GL_TEXTURE_2D_ARRAY, 0, 0, 0, (GLint)i,
                                          (GLsizei)w, (GLsizei)h, 1, GL_COMPRESSED_RGBA8_ETC2_EAC,
                                          (GLsizei)bytes, data + off);
                else {
                    uint8_t *rgba = decode_etc2((GLsizei)w, (GLsizei)h, (GLsizei)bytes, data + off);
                    if (!rgba) goto invalid;
                    glTexSubImage3D(GL_TEXTURE_2D_ARRAY, 0, 0, 0, (GLint)i,
                                    (GLsizei)w, (GLsizei)h, 1, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
                    free(rgba);
                }
            } else {
                if (!upload_etc2(c, &geometry->textures[i], (GLsizei)w, (GLsizei)h, (GLsizei)bytes, data + off, true)) goto invalid;
                ++geometry->uploaded_textures;
            }
            if (glGetError() != GL_NO_ERROR) goto invalid;
        }
        off += (size_t)bytes;
    }
#if !defined(RFX_BACKEND_KMSDRM)
    if (c->gl_ready && mobile) {
        apply_mipmaps_and_aniso(c, GL_TEXTURE_2D_ARRAY);
        if (glGetError() != GL_NO_ERROR) goto invalid;
    }
#endif

    for (unsigned i = 0; i < BAR_HINT_COUNT; ++i)
        for (unsigned k = 0; k < 3; ++k) {
            geometry->hint_bounds[i].min[k] = INFINITY;
            geometry->hint_bounds[i].max[k] = -INFINITY;
        }
    unsigned header_size = mobile ? 8 : 28;
    unsigned stride = mobile ? 48 : 32;
    for (unsigned i = 0; i < count; ++i) {
        if (!range(off, header_size, size)) goto invalid;
        const uint8_t *header = data + off;
        uint64_t nv = read_le(header, 4), ni = read_le(header + 4, 4);
        unsigned texture = mobile ? 0 : (unsigned)read_le(header + 8, 4);
        unsigned flags = mobile ? 0 : (unsigned)read_le(header + 12, 4);
        if (!nv || nv > 65536 || !ni || ni > 600000 || ni % 3 || texture >= texture_count || (flags & ~BAR_MATERIAL_FLAGS))
            goto invalid;
        struct bar_batch *batch = &geometry->batches[i];
        batch->vertex_count = (unsigned)nv;
        for (unsigned j = 0; j < 3; ++j) {
            batch->tint[j] = mobile ? 1.0f : pack_float(header + 16 + 4 * j);
            if (!isfinite(batch->tint[j]) || batch->tint[j] < 0.0f || batch->tint[j] > 128.0f)
                goto invalid;
            batch->tint_srgb[j] = powf(fmaxf(batch->tint[j], 0.0f), 1.0f / 2.2f);
            batch->bounds_min[j] = INFINITY;
            batch->bounds_max[j] = -INFINITY;
        }
        uint64_t payload_bytes = nv * stride + ni * 2;
        off += header_size;
        if (!range(off, payload_bytes, size)) goto invalid;
        const uint8_t *vertices = data + off;
        const uint8_t *indices = vertices + nv * stride;
        for (uint64_t j = 0; j < nv; ++j) {
            const uint8_t *vertex = vertices + j * stride;
            unsigned vertex_flags = mobile ? (unsigned)read_le(vertex + 46, 2) : flags;
            if (mobile && (read_le(vertex + 44, 2) >= texture_count || (vertex_flags & ~BAR_MATERIAL_FLAGS)))
                goto invalid;
            const bool hint_bound = (vertex_flags & BAR_SOUL_HINT) != 0;
            const unsigned hint_slot = vertex_flags >> BAR_SOUL_HINT_SHIFT;
            if (hint_bound && hint_slot >= BAR_HINT_COUNT) goto invalid;
            if (hint_bound) geometry->hint_slots |= 1u << hint_slot;
            bool baked = (desktop_lit || mobile_lit) && !(vertex_flags & 6);
            for (unsigned k = 0; k < (mobile ? 11u : 8u); ++k) {
                float value = pack_float(vertex + k * 4);
                if (!isfinite(value) || (baked && k >= 3 && k <= 5 && (value < 0.0f || value > 1.0f)) ||
                    (k >= 8 && (value < 0.0f || value > 128.0f)))
                    goto invalid;
                if (k >= 3) continue;
                batch->bounds_min[k] = fminf(batch->bounds_min[k], value);
                batch->bounds_max[k] = fmaxf(batch->bounds_max[k], value);
                if (hint_bound) {
                    struct bar_hint_bounds *hint = &geometry->hint_bounds[hint_slot];
                    hint->min[k] = fminf(hint->min[k], value);
                    hint->max[k] = fmaxf(hint->max[k], value);
                }
            }
        }
        for (uint64_t j = 0; j < ni; ++j)
            if (read_le(indices + j * 2, 2) >= nv) goto invalid;
        for (unsigned k = 0; k < 3; ++k) {
            batch->bounds_center[k] = 0.5f * (batch->bounds_min[k] + batch->bounds_max[k]);
            batch->bounds_extent[k] = 0.5f * (batch->bounds_max[k] - batch->bounds_min[k]);
        }
        if (c->gl_ready) {
            if (mobile_lit && c->free_mobile_opaque)
                bar_draw_runs(batch, vertices, indices, (unsigned)ni, stride);
            upload_mesh(c->bar, &batch->mesh, vertices, (unsigned)nv, indices, (unsigned)ni, stride);
            batch->flags = flags;
            batch->texture_slot = texture;
            ++geometry->uploaded_batches;
            if (glGetError() != GL_NO_ERROR) goto invalid;
        }
        off += (size_t)payload_bytes;
    }
    if (off == size) {
        geometry->mobile = mobile;
        geometry->lighting = desktop_lit || mobile_lit;
        geometry->batch_count = (unsigned)count;
        geometry->texture_count = (unsigned)texture_count;
        return true;
    }
invalid:
    release_bar_geometry(geometry, c->gl_ready);
    return false;
}

static bool mount_bar_surface(rfx_render_ctx_t *c, const uint8_t *data, uint64_t size, bool sparse)
{
    enum { HEADER = 20, VERTEX_BYTES = 8 };
    struct bar_geometry *geometry = sparse ? &c->bar_layout : &c->bar_entry;
    uint32_t crc = sparse ? c->bar_layout_crc : c->bar_entry_crc;
    uint64_t limit = (sparse ? 8u : 2u) * 1024u * 1024u;
    if (size < HEADER || size > limit || memcmp(data,sparse ? "BNS2" : "BNS1",4) ||
        read_le(data + 4,4) != crc || read_le(data + 8,4) != geometry->batch_count)
        return false;
    unsigned side = (unsigned)read_le(data + 16,4);
    if (side != 128 && side != 256) return false;

    const uint8_t *rows[BAR_LAYOUT_BATCHES] = {0};
    unsigned count = geometry->batch_count, layers = (unsigned)read_le(data + 12,4);
    if (!count || count > (sparse ? BAR_LAYOUT_BATCHES : 32) || !layers || layers > 32 ||
        (!sparse && layers != geometry->texture_count))
        return false;
    uint64_t off = HEADER;
    for (unsigned i = 0; i < count; ++i) {
        if (!range(off,4,size)) return false;
        unsigned vertices = (unsigned)read_le(data + off,4);
        off += 4;
        if (sparse && !vertices) continue;
        uint64_t bytes = (uint64_t)vertices * VERTEX_BYTES;
        if (vertices != geometry->batches[i].vertex_count || !range(off,bytes,size))
            return false;
        rows[i] = data + off;
        if (sparse)
            for (unsigned v = 0; v < vertices; ++v)
                if (rows[i][v * VERTEX_BYTES + 3] > layers || rows[i][v * VERTEX_BYTES + 7] > 127)
                    return false;
        off += bytes;
    }
    if (size != off + (uint64_t)side * side * layers * 2) return false;
    if (!c->gl_ready) return true;

    GLint normal = glGetAttribLocation(c->bar,"a_entry_normal");
    GLint light = glGetAttribLocation(c->bar,"a_entry_light");
    if (normal < 0 || light < 0) return false;
    for (unsigned i = 0; i < count; ++i) {
        if (!rows[i]) continue;
        struct bar_batch *batch = &geometry->batches[i];
        glBindVertexArray(batch->mesh.vao);
        glGenBuffers(1,&batch->entry_surface_vbo);
        glBindBuffer(GL_ARRAY_BUFFER,batch->entry_surface_vbo);
        glBufferData(GL_ARRAY_BUFFER,(GLsizeiptr)batch->vertex_count * VERTEX_BYTES,rows[i],GL_STATIC_DRAW);
        glEnableVertexAttribArray((GLuint)normal);
        glVertexAttribPointer((GLuint)normal,sparse ? 4 : 3,GL_BYTE,GL_TRUE,VERTEX_BYTES,(void *)0);
        glEnableVertexAttribArray((GLuint)light);
        glVertexAttribPointer((GLuint)light,sparse ? 4 : 3,GL_BYTE,GL_TRUE,VERTEX_BYTES,(void *)4);
    }
    glGenTextures(1,&geometry->surface_normals);
    glBindTexture(GL_TEXTURE_2D_ARRAY,geometry->surface_normals);
    glTexParameteri(GL_TEXTURE_2D_ARRAY,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D_ARRAY,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
    glTexImage3D(GL_TEXTURE_2D_ARRAY,0,GL_RG8,(GLsizei)side,(GLsizei)side,(GLsizei)layers,
                 0,GL_RG,GL_UNSIGNED_BYTE,data + off);
    return glGetError() == GL_NO_ERROR;
}

static bool mount_bar_fog(rfx_render_ctx_t *c, const uint8_t *data, uint64_t size)
{
    enum { ROW = 48 };
    if (size < 4) return false;
    unsigned count = !memcmp(data,"BFG1",4) ? 2 : !memcmp(data,"BFG2",4) ? BAR_FOG_COUNT : 0;
    if (!count || size != 4 + count * ROW) return false;
    struct bar_fog fog[BAR_FOG_COUNT] = {0};
    for (unsigned i = 0; i < count; ++i) {
        const uint8_t *row = data + 4 + i * ROW;
        for (unsigned axis = 0; axis < 3; ++axis) {
            fog[i].center[axis] = pack_float(row + 4 * axis);
            fog[i].extent[axis] = pack_float(row + 12 + 4 * axis);
            fog[i].radiance[axis] = pack_float(row + 24 + 4 * axis);
            if (!(fabsf(fog[i].center[axis]) <= 1000 && fog[i].extent[axis] >= .001f && fog[i].extent[axis] <= 1000 &&
                  fog[i].radiance[axis] >= 0 && fog[i].radiance[axis] <= 128))
                return false;
        }
        fog[i].height = pack_float(row + 36);
        fog[i].half_density = pack_float(row + 40);
        fog[i].distance = pack_float(row + 44);
        if (!(fabsf(fog[i].height) <= 1000 && fog[i].half_density >= .001f && fog[i].half_density <= 1000 &&
              fog[i].distance >= .001f && fog[i].distance <= 1000))
            return false;
    }
    memcpy(c->fog,fog,sizeof fog);
    return true;
}

static bool mount_bar_shadows(rfx_render_ctx_t *c, const uint8_t *data, size_t size,
                              uint64_t width, uint64_t height)
{
    enum { HEADER = 36, DEPTH = 64 };
    if (width != 112 || height != 28 || size != HEADER + width * height * DEPTH ||
        memcmp(data,"BSH1",4) || read_le(data + 4,4) != c->bar_layout_crc ||
        read_le(data + 8,4) != DEPTH || !c->bar_layout.lighting)
        return false;
    for (unsigned i = 0; i < 3; ++i) {
        float origin = pack_float(data + 12 + 4 * i);
        float extent = pack_float(data + 24 + 4 * i);
        if (!isfinite(origin) || fabsf(origin) > 40 || !(extent >= 1 && extent <= 40))
            return false;
        c->bar_shadow_origin[i] = origin;
        c->bar_shadow_inv_size[i] = 1.0f / extent;
    }
    if (!c->gl_ready) return true;
    glGenTextures(1,&c->bar_shadow_volume);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_3D,c->bar_shadow_volume);
    glTexParameteri(GL_TEXTURE_3D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
    glTexParameteri(GL_TEXTURE_3D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
    glTexParameteri(GL_TEXTURE_3D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_3D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_3D,GL_TEXTURE_WRAP_R,GL_CLAMP_TO_EDGE);
    glTexImage3D(GL_TEXTURE_3D,0,GL_R8,(GLsizei)width,(GLsizei)height,DEPTH,0,
                 GL_RED,GL_UNSIGNED_BYTE,data + HEADER);
    if (glGetError() == GL_NO_ERROR) return true;
    if (c->bar_shadow_volume) glDeleteTextures(1, &c->bar_shadow_volume);
    c->bar_shadow_volume = 0;
    return false;
}

static bool mount_gallery_light(rfx_render_ctx_t *c, const uint8_t *data, size_t size,
                                uint64_t width, uint64_t height)
{
    enum { HEADER = 24, WIDTH = 512, HEIGHT = 128 };
    if (width != WIDTH || height != HEIGHT || size != HEADER + WIDTH * HEIGHT * 3 ||
        memcmp(data,"BGL1",4) || read_le(data + 4,4) != c->bar_layout_crc || !c->bar_layout.lighting)
        return false;
    for (unsigned i = 0; i < 2; ++i) {
        float origin = pack_float(data + 8 + 4 * i);
        float extent = pack_float(data + 16 + 4 * i);
        if (!(fabsf(origin) <= 40) || !(extent >= .1f && extent <= 40))
            return false;
        c->gallery_origin[i] = origin;
        c->gallery_inv_size[i] = 1.0f / extent;
    }
    if (!c->gl_ready) return true;
    glGenTextures(1, &c->bar_gallery_light);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, c->bar_gallery_light);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB8, WIDTH, HEIGHT, 0, GL_RGB, GL_UNSIGNED_BYTE, data + HEADER);
    if (glGetError() == GL_NO_ERROR) return true;
    glDeleteTextures(1, &c->bar_gallery_light);
    c->bar_gallery_light = 0;
    return false;
}

static bool mount_prologue_light(rfx_render_ctx_t *c, const uint8_t *data, uint64_t size)
{
    if (size < 12 || memcmp(data, "BSL1", 4) || read_le(data + 4, 4) != c->bar_layout_crc ||
        !c->bar_layout.lighting || read_le(data + 8, 4) != c->bar_layout.batch_count)
        return false;
    uint64_t off = 12;
    for (unsigned i = 0; i < c->bar_layout.batch_count; ++i) {
        struct bar_batch *batch = &c->bar_layout.batches[i];
        uint64_t bytes = (uint64_t)batch->vertex_count * 8;
        if (!range(off, 4 + bytes, size) || read_le(data + off, 4) != batch->vertex_count)
            return false;
        if (c->gl_ready) {
            glBindVertexArray(batch->mesh.vao);
            glGenBuffers(1, &batch->intro_light_vbo);
            glBindBuffer(GL_ARRAY_BUFFER, batch->intro_light_vbo);
            glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)bytes, data + off + 4, GL_STATIC_DRAW);
            GLint entry = glGetAttribLocation(c->bar, "a_prologue_entry");
            GLint table = glGetAttribLocation(c->bar, "a_prologue_table");
            if (entry < 0 || table < 0) return false;
            glEnableVertexAttribArray((GLuint)entry);
            glVertexAttribPointer((GLuint)entry, 4, GL_UNSIGNED_BYTE, GL_TRUE, 8, (void *)0);
            glEnableVertexAttribArray((GLuint)table);
            glVertexAttribPointer((GLuint)table, 4, GL_UNSIGNED_BYTE, GL_TRUE, 8, (void *)4);
            if (glGetError() != GL_NO_ERROR) return false;
        }
        off += 4 + bytes;
    }
    c->prologue_light = off == size;
    return c->prologue_light;
}

static bool mount_bar_navigation(rfx_render_ctx_t *c, const uint8_t *data, size_t size,
                                 uint64_t width, uint64_t height)
{
    if (size < 72 || !width || width > 192 || !height || height > 112 ||
        read_le(data + 4, 4) != width || read_le(data + 8, 4) != height)
        return false;
    bool camera = !memcmp(data, "BNV2", 4);
    if ((!camera && memcmp(data, "BNV1", 4)) || size != (camera ? 84u : 72u) + width * height)
        return false;
    c->bar_eye_height = 1.45f;
    c->bar_field_of_view = 0.0f;
    if (camera) {
        float speed = pack_float(data + 72);
        float eye = pack_float(data + 76);
        float fov = pack_float(data + 80);
        if (!(speed >= 0.2f && speed <= 6.0f && eye >= 0.9f && eye <= 2.5f && fov >= 35 && fov <= 120))
            return false;
        c->bar_eye_height = eye;
        c->bar_field_of_view = fov;
    }
    for (unsigned i = 0; i < 15; ++i) {
        float value = pack_float(data + 12 + i * 4);
        if (!isfinite(value) || fabsf(value) > 16.0f || (i == 2 && (value < 0.05f || value > 0.25f)))
            return false;
        if (i >= 3)
            c->bar_markers[(i - 3) / 2][(i - 3) % 2] = value;
    }
    c->bar_navigation = true;
    return true;
}

static void release_prologue_spotlight(struct prologue_spotlight *spotlight)
{
    release_mesh(&spotlight->cone);
    release_mesh(&spotlight->source);
    spotlight->present = false;
}

static bool mount_prologue_spotlight(rfx_render_ctx_t *c, const uint8_t *data, size_t size)
{
    struct prologue_spotlight *spot = &c->spotlight;
    if (size < 296 || memcmp(data, "BSP1", 4)) return false;
    float *p = spot->params;
    for (unsigned i = 0; i < PROLOGUE_SPOT_PARAMS; ++i) {
        p[i] = pack_float(data + 4 + 4 * i);
        if (!isfinite(p[i])) return false;
    }
    for (unsigned i = 0; i < 3; ++i)
        if (fabsf(p[i]) > 20 || p[3 + i] < 0 || p[3 + i] > 1) return false;
    if (p[6] <= 0 || p[7] <= p[6] || p[7] >= 1 || p[8] <= 0 || p[8] > 1000000 ||
        p[10] <= p[9] || p[11] <= 0 || p[11] > 1) return false;
    for (unsigned i = 12; i < PROLOGUE_SPOT_PARAMS; ++i)
        if (p[i] <= 0 || p[i] > 128) return false;

    size_t off = 4 + PROLOGUE_SPOT_PARAMS * 4;
    struct mesh *meshes[] = {&spot->cone, &spot->source};
    for (unsigned i = 0; i < 2; ++i) {
        if (!range(off, 8, size)) goto invalid;
        unsigned nv = (unsigned)read_le(data + off, 4), ni = (unsigned)read_le(data + off + 4, 4);
        off += 8;
        if (nv < 3 || nv > 4096 || ni < 3 || ni > 12288 || ni % 3 ||
            !range(off, (size_t)nv * 32 + (size_t)ni * 2, size)) goto invalid;
        const uint8_t *vertices = data + off;
        for (unsigned j = 0; j < nv * 8; ++j)
            if (!isfinite(pack_float(vertices + j * 4))) goto invalid;
        const uint8_t *indices = vertices + nv * 32;
        for (unsigned j = 0; j < ni; ++j)
            if (read_le(indices + j * 2, 2) >= nv) goto invalid;
        if (c->gl_ready) {
            upload_mesh(c->bar, meshes[i], vertices, nv, indices, ni, 32);
            if (glGetError() != GL_NO_ERROR) goto invalid;
        }
        off += (size_t)nv * 32 + (size_t)ni * 2;
    }
    if (off != size) goto invalid;
    spot->present = true;
    return true;
invalid:
    release_prologue_spotlight(spot);
    return false;
}

static bool mount_bar_rabbits(rfx_render_ctx_t *c,const uint8_t *data,uint64_t size,
                               uint64_t width,uint64_t height)
{
    const unsigned header = 248;
    if (width != 256 || height != 512 || size != header + width * height ||
        memcmp(data,"BRC1",4) || read_le(data + 4,4) != 0x9f)
        return false;
    for (unsigned i = 0; i < 2; ++i) {
        float *sprite = c->rabbits.sprite[i];
        for (unsigned j = 0; j < 6; ++j) {
            sprite[j] = pack_float(data + 8 + 24 * i + 4 * j);
            if (!(sprite[j] >= 0 && sprite[j] <= 1)) return false;
        }
        if (!sprite[0] || !sprite[1] || !sprite[4] || !sprite[5] ||
            sprite[2] + sprite[4] > 1 || sprite[3] + sprite[5] > 1)
            return false;
    }
    for (unsigned i = 0; i < 8; ++i) {
        for (unsigned j = 0; j < 3; ++j) {
            float center = pack_float(data + 56 + 24 * i + 4 * j);
            float tint = pack_float(data + 68 + 24 * i + 4 * j);
            if (!(fabsf(center) <= 16) || !(tint >= 0 && tint <= 1)) return false;
            c->rabbits.item[i].center[j] = center;
            c->rabbits.item[i].tint[j] = tint;
        }
    }
    c->rabbits.mask = 0x9f;
    if (c->gl_ready &&
        !upload_etc2(c, &c->rabbits.texture,(GLsizei)width,(GLsizei)height,(GLsizei)(size - header),data + header,true)) return false;
    return true;
}

enum { FLAME_COLUMNS = 8, FLAME_TILE_W = 64, FLAME_TILE_H = 128 };

static bool mount_bar_flames(rfx_render_ctx_t *c, const uint8_t *data, uint64_t size,
                             uint64_t width, uint64_t height)
{
    enum { HEADER = 20, FRAME_BYTES = 20, PLACEMENT_BYTES = 40 };
    if (size < HEADER || memcmp(data,"BFL1",4) || width != FLAME_COLUMNS * FLAME_TILE_W)
        return false;
    float fps = pack_float(data + 4);
    unsigned frames = (unsigned)read_le(data + 8,4);
    unsigned ticks = (unsigned)read_le(data + 12,4), count = (unsigned)read_le(data + 16,4);
    if (!(fps > 0 && fps <= 120) || !frames || frames > 64 || ticks < frames || ticks > 4096 ||
        !count || count > 32 || height != FLAME_TILE_H * ((frames + FLAME_COLUMNS - 1) / FLAME_COLUMNS))
        return false;
    unsigned off = HEADER + FRAME_BYTES * frames + PLACEMENT_BYTES * count;
    if (size != off + width * height) return false;
    unsigned previous = 0;
    const uint8_t *row = data + HEADER;
    for (unsigned i = 0; i < frames; ++i, row += FRAME_BYTES) {
        float *b = c->flames.frame[i].bounds;
        for (unsigned j = 0; j < 4; ++j) b[j] = pack_float(row + 4 * j);
        unsigned end = (unsigned)read_le(row + 16,4);
        if (!(b[0] >= -16 && b[1] >= -16 && b[2] <= 16 && b[3] <= 16 && b[0] < b[2] && b[1] < b[3]) ||
            end <= previous || end > ticks)
            return false;
        c->flames.frame[i].end = previous = end;
    }
    if (previous != ticks) return false;
    for (unsigned i = 0; i < count; ++i, row += PLACEMENT_BYTES) {
        for (unsigned j = 0; j < 3; ++j) {
            float origin = pack_float(row + 4 * j), right = pack_float(row + 12 + 4 * j);
            float up = pack_float(row + 24 + 4 * j);
            if (!(fabsf(origin) <= 30 && fabsf(right) <= 30 && fabsf(up) <= 30))
                return false;
            c->flames.item[i].origin[j] = origin;
            c->flames.item[i].right[j] = right;
            c->flames.item[i].up[j] = up;
        }
        float phase = pack_float(row + 36);
        if (!(phase >= 0 && phase < (float)ticks)) return false;
        c->flames.item[i].phase = phase;
    }
    if (c->gl_ready) {
        if (!upload_etc2(c, &c->flames.texture,(GLsizei)width,(GLsizei)height,(GLsizei)(width * height),data + off,false)) return false;
        if (glGetError() != GL_NO_ERROR) return false;
    }
    c->flames.height = (unsigned)height;
    c->flames.frames = frames;
    c->flames.ticks = ticks;
    c->flames.count = count;
    c->flames.fps = fps;
    return true;
}

static bool mount_standing_actor(rfx_render_ctx_t *c, const uint8_t *data, size_t size,
                                 uint64_t width, uint64_t height)
{
    if (size < 28 || !width || width > 2048 || !height || height > 2048 || memcmp(data, "BST1", 4))
        return false;
    uint64_t bytes = ((width + 3) / 4) * ((height + 3) / 4) * 16;
    if (size != 28 + bytes) return false;

    struct standing_actor *actor = &c->standing;
    for (unsigned i = 0; i < 3; ++i) {
        actor->center[i] = pack_float(data + 4 + 4 * i);
        if (!isfinite(actor->center[i]) || fabsf(actor->center[i]) > 16.0f)
            return false;
    }
    actor->half_width = pack_float(data + 16);
    actor->half_height = pack_float(data + 20);
    actor->alpha_clip = pack_float(data + 24);
    if (!(actor->half_width > 0 && actor->half_width <= 3.0f &&
          actor->half_height > 0 && actor->half_height <= 5.0f &&
          actor->alpha_clip > 0 && actor->alpha_clip < 1.0f))
        return false;
    if (c->gl_ready) {
        if (!upload_etc2(c, &actor->texture, (GLsizei)width, (GLsizei)height, (GLsizei)bytes, data + 28, true)) return false;
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        if (glGetError() != GL_NO_ERROR) return false;
    }
    actor->present = true;
    return true;
}

static bool mount_prologue_wave(rfx_render_ctx_t *c, const uint8_t *data, uint64_t size,
                                uint64_t width, uint64_t height)
{
    if (size < 104 || !width || width > 3584 || !height || height > 2048 || memcmp(data, "PWL1", 4))
        return false;
    uint64_t bytes = ((width + 3) / 4) * ((height + 3) / 4) * 16;
    unsigned columns = data[92], rows = data[93], frames = data[94];
    float alpha = pack_float(data + 100);
    if (size != 104 + bytes || !columns || !rows || !frames || frames > columns * rows ||
        width % columns || height % rows || !(alpha > 0 && alpha < 1))
        return false;
    for (unsigned i = 0; i < 3; ++i) {
        float center = pack_float(data + 56 + 4 * i);
        float right = pack_float(data + 68 + 4 * i);
        float up = pack_float(data + 80 + 4 * i);
        if (!isfinite(center) || fabsf(center) > 16 || !isfinite(right) || fabsf(right) > 3 ||
            !isfinite(up) || fabsf(up) > 3)
            return false;
        c->wave.center[i] = center;
        c->wave.right[i] = right;
        c->wave.up[i] = up;
    }
    if (c->gl_ready) {
        if (!upload_etc2(c, &c->wave.texture, (GLsizei)width, (GLsizei)height, (GLsizei)bytes, data + 104, true)) return false;
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        if (glGetError() != GL_NO_ERROR) return false;
    }
    c->wave.width = (unsigned)width;
    c->wave.height = (unsigned)height;
    c->wave.columns = columns;
    c->wave.rows = rows;
    c->wave.frames = frames;
    c->wave.alpha_clip = alpha;
    return true;
}

static void upload_coverage(GLuint *texture, GLsizei width, GLsizei height, const uint8_t *coverage);

static bool mount_ui_font(rfx_render_ctx_t *c, unsigned id, const uint8_t *data,
                          size_t size, uint32_t w, uint32_t h)
{
    const size_t header = 16 + UI_FONT_GLYPHS * 16;
    if (id >= UI_FONT_SLOTS || size < header || memcmp(data, "UIF1", 4) ||
        read_le(data + 4, 2) != w || read_le(data + 6, 2) != h || w != h || w < 64 || w > 1024 ||
        read_le(data + 12, 2) != UI_FONT_FIRST_CP || read_le(data + 14, 2) != UI_FONT_GLYPHS ||
        size != header + (size_t)w * h)
        return false;

    struct ui_font font = {
        .tex = c->ui_fonts[id].tex, .width = (uint16_t)w, .height = (uint16_t)h,
        .line_height = (uint16_t)read_le(data + 8, 2), .ascent = (uint16_t)read_le(data + 10, 2),
    };
    if (!font.line_height) return false;
    for (unsigned i = 0; i < UI_FONT_GLYPHS; ++i) {
        const uint8_t *d = data + 16 + i * 16;
        struct ui_font_glyph *glyph = &font.glyphs[i];
        *glyph = (struct ui_font_glyph){
            .x = (uint16_t)read_le(d, 2), .y = (uint16_t)read_le(d + 2, 2),
            .w = (uint16_t)read_le(d + 4, 2), .h = (uint16_t)read_le(d + 6, 2),
            .xoff = (int16_t)read_le(d + 8, 2), .yoff = (int16_t)read_le(d + 10, 2),
            .xadvance = (int16_t)read_le(d + 12, 2),
        };
        if (glyph->w && glyph->h && (glyph->w >= 1024 ||
            (uint32_t)glyph->x + glyph->w > w || (uint32_t)glyph->y + glyph->h > h))
            return false;
    }
    if (c->gl_ready) {
        c->ui_bound_tex = 0;
        upload_coverage(&font.tex, (GLsizei)w, (GLsizei)h, data + header);
        font.ready = true;
    }
    c->ui_fonts[id] = font;
    return true;
}

static bool mount_etc2_table(rfx_render_ctx_t *c, const char magic[4], const uint8_t *data,
                             size_t size, GLuint *tex_out, uint16_t *w_out, uint16_t *h_out,
                             unsigned max_slots, bool mipmaps)
{
    if (size < 8 || memcmp(data, magic, 4)) return false;
    unsigned count = (unsigned)read_le(data + 4, 4);
    if (!count || count > max_slots) return false;
    size_t header = 8 + (size_t)count * 16;
    if (size < header) return false;

    for (unsigned i = 0; i < count; ++i) {
        const uint8_t *d = data + 8 + i * 16;
        unsigned slot = (unsigned)read_le(d, 2);
        uint16_t tw = (uint16_t)read_le(d + 2, 2), th = (uint16_t)read_le(d + 4, 2);
        uint64_t off = read_le(d + 8, 4), tsize = read_le(d + 12, 4);
        if (!tsize) continue;
        if (slot >= max_slots || !tw || !th || off < header || !range(off, tsize, size) ||
            tsize > INT_MAX || tsize != ((tw + 3u) / 4u) * (uint64_t)((th + 3u) / 4u) * 16u)
            return false;
        w_out[slot] = tw;
        h_out[slot] = th;
        if (c->gl_ready && !upload_etc2(c, &tex_out[slot], tw, th, (GLsizei)tsize, data + off, mipmaps)) return false;
    }
    return true;
}

static bool mount_ending_panels(rfx_render_ctx_t *c, const uint8_t *data, uint64_t size)
{
    if (size < 8 || memcmp(data, "ENP1", 4)) return false;
    unsigned count = (unsigned)read_le(data + 4, 4);
    if (!count || count > 64 || size < 8 + count * 16u) return false;
    c->ending_panels_base = data;
    c->ending_panels_size = size;
    c->ending_panel_count = count;
    return true;
}

static bool mount_ending_text(rfx_render_ctx_t *c, const uint8_t *data, uint64_t size,
                              const char *language)
{
    if (size < 8 || memcmp(data, "ENT1", 4)) return false;
    unsigned locales = (unsigned)read_le(data + 4, 2);
    uint16_t lines = (uint16_t)read_le(data + 6, 2);
    uint64_t header = 8 + locales * 16u;
    if (!locales || !lines || size < header) return false;

    const uint8_t *selected = NULL;
    for (unsigned i = 0; i < locales; ++i) {
        const uint8_t *row = data + 8 + i * 16u;
        char locale[9] = {0};
        memcpy(locale, row, 8);
        if (!strcmp(locale, language)) {
            selected = row;
            break;
        }
        if (!strcmp(locale, "en")) selected = row;
    }
    if (!selected) return false;
    uint64_t off = read_le(selected + 8, 4), len = read_le(selected + 12, 4);
    if (off < header || !range(off, len, size) || dialogue_line_count(data + off, len) != lines)
        return false;
    c->ending_text = data + off;
    c->ending_text_size = len;
    c->ending_text_lines = lines;
    return true;
}

static bool mount_banter_text(rfx_render_ctx_t *c, const uint8_t *data, uint64_t size,
                              const char *language)
{
    if (!language) return true;
    if (size < 12 || memcmp(data, "BTL1", 4) || read_le(data + 8, 4)) return false;
    uint64_t count = read_le(data + 4, 4), header = 12 + count * 16;
    if (!count || header > size) return false;
    const uint8_t *selected = NULL;
    int best = 0;
    for (uint64_t i = 0; i < count; ++i) {
        const uint8_t *row = data + 12 + i * 16;
        uint64_t offset = read_le(row + 8, 4), length = read_le(row + 12, 4);
        if (offset < header || !range(offset, length, size)) return false;
        char lang[9] = {0};
        memcpy(lang, row, 8);
        int rank = !strcmp(lang, language) ? 2 : !strcmp(lang, "en") ? 1 : 0;
        if (rank > best) {
            best = rank;
            selected = row;
        }
    }
    if (!selected) return true;
    const uint8_t *block = data + read_le(selected + 8, 4);
    uint64_t length = read_le(selected + 12, 4);
    uint16_t lines = dialogue_line_count(block, length);
    if (!lines) return false;
    c->banter_text = block;
    c->banter_text_size = length;
    c->banter_text_lines = lines;
    fprintf(stderr, "render: battle_banter=%s lines=%u\n", best == 2 ? language : "en", (unsigned)lines);
    return true;
}

static bool mount_ui_strings(rfx_render_ctx_t *c, const uint8_t *data, uint64_t size,
                             const char *language)
{
    if (!range(0, 8, size) || memcmp(data, "UIS1", 4)) return false;
    unsigned locales = (unsigned)read_le(data + 4, 2);
    uint16_t lines = (uint16_t)read_le(data + 6, 2);
    uint64_t next = 8 + locales * 16u;
    if (!locales || lines != 44 || !range(0, next, size)) return false;

    const uint8_t *fallback = NULL, *selected = NULL;
    for (unsigned i = 0; i < locales; ++i) {
        const uint8_t *row = data + 8 + i * 16u;
        uint64_t off = read_le(row + 8, 4), len = read_le(row + 12, 4);
        if (off != next || !range(off, len, size) || dialogue_line_count(data + off, len) != lines)
            return false;
        if (!strncmp((const char *)row, "en", 8)) fallback = data + off;
        if (language && !strncmp((const char *)row, language, 8)) selected = data + off;
        next += len;
    }
    if (!fallback || next != size) return false;
    c->ui_strings_base = data;
    c->ui_strings_size = size;
    const uint8_t *strings = selected ? selected : fallback;
    if (strings != c->ui_strings) {
        for (unsigned i = 0; i < UI_STR_CACHE_SLOTS; ++i) {
            c->ui_str_cache[i].line_id = 0;
            c->ui_str_cache[i].last_use = 0;
        }
        c->ui_str_clock = 0;
    }
    c->ui_strings = strings;
    c->ui_strings_lines = lines;
    return true;
}

static bool mount_soul_ghosts(rfx_render_ctx_t *c, const uint8_t *data, uint64_t size)
{
    enum { frame_bytes = UI_GHOST_SIZE * UI_GHOST_SIZE };
    if (size != 12 + UI_GHOST_COUNT * UI_GHOST_FRAMES * frame_bytes || memcmp(data, "GHO1", 4) ||
        read_le(data + 4, 2) != UI_GHOST_COUNT || read_le(data + 6, 2) != UI_GHOST_FRAMES ||
        read_le(data + 8, 2) != UI_GHOST_SIZE || read_le(data + 10, 2) != UI_GHOST_SIZE)
        return false;
    if (!c->gl_ready) return true;
    c->ui_bound_tex = 0;
    glActiveTexture(GL_TEXTURE0);
    const uint8_t *frame = data + 12;
    for (unsigned i = 0; i < UI_GHOST_COUNT; ++i)
        for (unsigned j = 0; j < UI_GHOST_FRAMES; ++j, frame += frame_bytes)
            if (!upload_etc2(c, &c->ghost_tex[i][j], UI_GHOST_SIZE, UI_GHOST_SIZE, frame_bytes, frame, false)) return false;
    return true;
}

static bool mount_credits_data(rfx_render_ctx_t *c, const uint8_t *data, uint64_t size)
{
    if (!range(0, 8, size) || memcmp(data, "CRD1", 4) || read_le(data + 6, 2))
        return false;
    uint16_t count = (uint16_t)read_le(data + 4, 2);
    uint64_t off = 8;
    for (unsigned i = 0; i < count; ++i) {
        if (!range(off, 3, size)) return false;
        const uint8_t *row = data + off;
        unsigned kind = row[0], left = row[1], right = row[2];
        off += 3;
        if (kind > 4 || left > 120 || right > 120 || !range(off, left + right, size))
            return false;
        off += left + right;
    }
    if (off != size) return false;
    c->credits_data = data;
    c->credits_size = size;
    c->credits_count = count;
    return true;
}

static bool mount_flipbook_bank(struct flipbook_bank *bank, const char magic[4],
                                const uint8_t *data, uint64_t size, unsigned expected_count)
{
    if (size < 8 || memcmp(data, magic, 4) || read_le(data + 6, 2)) return false;
    unsigned count = (unsigned)read_le(data + 4, 2);
    uint64_t header = 8u + (uint64_t)count * 16u;
    if (count != expected_count || count > 12 || size < header) return false;
    struct flipbook_desc items[12] = {0};
    uint64_t expected_off = header;
    for (unsigned i = 0; i < count; ++i) {
        const uint8_t *d = data + 8u + i * 16u;
        struct flipbook_desc *item = &items[i];
        item->frames = (uint16_t)read_le(d, 2);
        item->w = (uint16_t)read_le(d + 2, 2);
        item->h = (uint16_t)read_le(d + 4, 2);
        item->fps = (uint16_t)read_le(d + 6, 2);
        item->offset = (uint32_t)read_le(d + 8, 4);
        item->frame_bytes = (uint32_t)read_le(d + 12, 4);
        uint64_t bytes = (uint64_t)item->frames * item->frame_bytes;
        if (!item->frames || item->frames > 64 || !item->w || !item->h ||
            item->w > 1024 || item->h > 1024 ||
            item->frame_bytes != ((item->w + 3u) / 4u) * (uint64_t)((item->h + 3u) / 4u) * 16u ||
            item->offset != expected_off || !range(item->offset, bytes, size)) return false;
        expected_off += bytes;
    }
    if (expected_off != size) return false;
    bank->base = data;
    bank->size = size;
    bank->count = (uint16_t)count;
    memcpy(bank->items, items, sizeof items);
    bank->uploaded_kind = bank->uploaded_frame = 0;
    return true;
}

static void release_original_ui(rfx_render_ctx_t *c)
{
    if (c->gl_ready) {
        for (unsigned i = 0; i < UI_FONT_SLOTS; ++i)
            glDeleteTextures(1, &c->ui_fonts[i].tex);
        glDeleteTextures(UI_CHROME_SLOTS, c->ui_chrome);
        glDeleteTextures(ENDING_THUMB_SLOTS, c->ending_thumbs);
        glDeleteTextures(1, &c->ending_panel_tex);
        glDeleteTextures(1, &c->ending_line_tex);
        for (unsigned i = 0; i < UI_STR_CACHE_SLOTS; ++i)
            if (c->ui_str_cache[i].tex) glDeleteTextures(1, &c->ui_str_cache[i].tex);
        c->ui_state_valid = false;
        c->ui_bound_tex = 0;
        glDeleteTextures(1, &c->vfx_bank.tex);
        glDeleteTextures(1, &c->cutin_bank.tex);
        for (unsigned i = 0; i < UI_GHOST_COUNT; ++i)
            glDeleteTextures(UI_GHOST_FRAMES, c->ghost_tex[i]);
    }
    memset(c->ui_fonts, 0, sizeof c->ui_fonts);
    memset(c->ui_chrome, 0, sizeof c->ui_chrome);
    memset(c->ui_chrome_w, 0, sizeof c->ui_chrome_w);
    memset(c->ui_chrome_h, 0, sizeof c->ui_chrome_h);
    memset(c->ending_thumbs, 0, sizeof c->ending_thumbs);
    memset(c->ending_thumb_w, 0, sizeof c->ending_thumb_w);
    memset(c->ending_thumb_h, 0, sizeof c->ending_thumb_h);
    c->ending_panels_base = c->ending_text = NULL;
    c->ending_panels_size = c->ending_text_size = 0;
    c->ending_panel_count = c->ending_text_lines = 0;
    c->ending_panel_tex = c->ending_line_tex = 0;
    c->uploaded_ending_panel = c->ending_panel_w = c->ending_panel_h = 0;
    c->uploaded_ending_line = 0;
    c->ui_strings_base = c->ui_strings = c->credits_data = NULL;
    c->ui_strings_size = c->credits_size = 0;
    c->ui_strings_lines = c->credits_count = 0;
    memset(c->ui_str_cache, 0, sizeof c->ui_str_cache);
    c->ui_str_clock = 0;
    memset(c->ghost_tex, 0, sizeof c->ghost_tex);
    memset(&c->vfx_bank, 0, sizeof c->vfx_bank);
    memset(&c->cutin_bank, 0, sizeof c->cutin_bank);
    c->credits_active = false;
    c->credits_start_frame = 0;
}

bool rfx_render_mount_pak(rfx_render_ctx_t *c, const rfx_mapped_file_t *pak)
{
    if (!c || !pak || !pak->data || pak->size < 64 || memcmp(pak->data, "RPK1", 4) || read_le(pak->data+4,4) != 1) return false;
    uint64_t count = read_le(pak->data+12,4), off = read_le(pak->data+16,8), bytes = read_le(pak->data+24,8);
    if (bytes != count*64 || !range(off,bytes,pak->size)) return false;
    char tag[32], text_tag[32];
    const char *language = subtitle_language(tag, false);
    const char *bar_language = subtitle_language(text_tag, true);
    c->menu_german = !strcmp(bar_language, "de");
    c->bar_german = false;
    const uint8_t *captions = NULL, *bar_text = NULL, *prologue_text = NULL, *prologue_light = NULL;
    const uint8_t *trick_text = NULL, *bar_shadows = NULL, *entry_surface = NULL, *bar_surface = NULL;
    const uint8_t *gallery_light = NULL, *painting_text = NULL;
    uint64_t prologue_light_size = 0;
    int caption_rank = 0, bar_rank = 0, prologue_rank = 0, trick_rank = 0, painting_rank = 0;
    c->subtitle_rows = NULL;
    c->uploaded_subtitle = 0;
    c->banter_text = NULL;
    c->banter_text_size = 0;
    c->banter_text_lines = c->banter_line = c->uploaded_banter_line = 0;
    c->bar_text = c->prologue_text = c->trick_text = c->trick_catalog = c->first_win_text = NULL;
    c->uploaded_first_win = 0;
    c->trick_german = false;
    c->uploaded_trick = 0;
    c->comic_caption_bottom = c->room_caption_top = 0;
    c->bar_text_lines = c->prologue_text_lines = c->painting_text_lines = c->uploaded_bar_text = 0;
    c->painting_text = c->painting_positions = NULL;
    c->painting_position_count = 0;
    c->painting_german = false;
    c->drunk_profile_count = 0;
    c->reaction_framing.clip = 0;
    c->idle_c01_active = false;
    if (c->gl_ready && c->tray_texture) glDeleteTextures(1,&c->tray_texture);
    c->tray_texture = 0;
    c->tray_clips[0].count = 0;
    c->tray_motion.active = false;
    release_original_ui(c);
    release_bar_layout(c);
    if (c->gl_ready) {
        if (c->standing.texture) glDeleteTextures(1, &c->standing.texture);
        if (c->wave.texture) glDeleteTextures(1, &c->wave.texture);
        if (c->rabbits.texture) glDeleteTextures(1, &c->rabbits.texture);
        if (c->flames.texture) glDeleteTextures(1,&c->flames.texture);
    }
    memset(&c->flames,0,sizeof c->flames);
    memset(&c->rabbits,0,sizeof c->rabbits);
    c->standing = (struct standing_actor){0};
    memset(&c->wave, 0, sizeof c->wave);
    if (c->gl_ready) release_prologue_spotlight(&c->spotlight);
    else c->spotlight = (struct prologue_spotlight){0};
    bool layout_seen = false, ghosts_seen = false;
    memset(c->soul_hint_profile, 0, sizeof c->soul_hint_profile);
    memset(c->soul_hint_motion, 0, sizeof c->soul_hint_motion);
    memset(c->soul_focus_motion, 0, sizeof c->soul_focus_motion);
    c->bloom.hint_slots = 0;
    c->soul_focus_reach = 0;
    c->bar_navigation = false;
    for (uint64_t i=0; i<count; ++i) {
        const uint8_t *e = pak->data+off+i*64;
        uint64_t kind=read_le(e,4), id=read_le(e+4,4), pos=read_le(e+8,8), size=read_le(e+16,8);
        uint64_t a=read_le(e+24,4), b=read_le(e+28,4);
        if (kind == 51) {
            if (!range(pos, size, pak->size) || !mount_ui_font(c, id, pak->data + pos, size, a, b))
                return false;
            continue;
        }
        if (kind == 52) {
            if (!range(pos, size, pak->size) || !mount_etc2_table(c, "UIC1", pak->data + pos, size,
                c->ui_chrome, c->ui_chrome_w, c->ui_chrome_h, UI_CHROME_SLOTS, true))
                return false;
            continue;
        }
        if (kind == 53) {
            if (!range(pos, size, pak->size) || !mount_etc2_table(c, "END1", pak->data + pos, size,
                c->ending_thumbs, c->ending_thumb_w, c->ending_thumb_h, ENDING_THUMB_SLOTS, false))
                return false;
            continue;
        }
        if (kind == 54) {
            if (!range(pos, size, pak->size) || !mount_ending_panels(c, pak->data + pos, size))
                return false;
            continue;
        }
        if (kind == 56) {
            if (!range(pos, size, pak->size) || !mount_ending_text(c, pak->data + pos, size, bar_language))
                return false;
            continue;
        }
        if (kind == 65) {
            if (language && (id || c->banter_text || !range(pos, size, pak->size) ||
                !mount_banter_text(c, pak->data + pos, size, language))) return false;
            continue;
        }
        if (kind == 59) {
            if (c->ui_strings_base || !range(pos, size, pak->size) ||
                !mount_ui_strings(c, pak->data + pos, size, bar_language))
                return false;
            continue;
        }
        if (kind == 60) {
            if (ghosts_seen || !range(pos, size, pak->size) || !mount_soul_ghosts(c, pak->data + pos, size))
                return false;
            ghosts_seen = true;
            continue;
        }
        if (kind == 61) {
            if (c->credits_data || !range(pos, size, pak->size) || !mount_credits_data(c, pak->data + pos, size))
                return false;
            continue;
        }
        if (kind == 62 || kind == 63) {
            struct flipbook_bank *bank = kind == 62 ? &c->vfx_bank : &c->cutin_bank;
            if (bank->base || !range(pos, size, pak->size) ||
                !mount_flipbook_bank(bank, kind == 62 ? "VFX1" : "FCI1", pak->data + pos, size,
                                     kind == 62 ? 6u : 9u)) return false;
            continue;
        }
        if (kind == 28) {
            if (!range(pos, size, pak->size)) return false;
            int rank = language_rank(e, bar_language);
            if (rank > trick_rank) { trick_text = e; trick_rank = rank; }
            continue;
        }
        if (kind == 27) {
            if (id || a || b || c->trick_catalog || !range(pos, size, pak->size) ||
                size != 8 + TRICK_CARD_COUNT * (1 + TRICK_RANK_COUNT)) return false;
            const uint8_t *catalog = pak->data + pos;
            if (memcmp(catalog, "TRK1", 4) || catalog[4] != TRICK_CARD_COUNT ||
                catalog[5] != TRICK_RANK_COUNT || read_le(catalog + 6, 2)) return false;
            for (unsigned j = 0; j < TRICK_CARD_COUNT; ++j) {
                const uint8_t *row = catalog + 8 + j * (1 + TRICK_RANK_COUNT);
                if (row[0] != trick_order[j]) return false;
                for (unsigned rank = 1; rank <= TRICK_RANK_COUNT; ++rank)
                    if ((int8_t)row[rank] < -8 || (int8_t)row[rank] > 99) return false;
            }
            c->trick_catalog = catalog;
            continue;
        }
        if (kind == 26) {
            if (id || a || b || c->comic_caption_bottom || !range(pos, size, pak->size) || size < 16)
                return false;
            const uint8_t *layout = pak->data + pos;
            unsigned rows = layout[4];
            unsigned bottom = (unsigned)read_le(layout + 6, 2), top = (unsigned)read_le(layout + 8, 2);
            if (memcmp(layout, "PCP1", 4) || layout[5] || read_le(layout + 10, 2) ||
                rows < 2 || rows > 120 || size != 12 + rows * 2u || bottom < 21 || bottom > 359 ||
                top < 8 || top > 120) return false;
            for (unsigned j = 0; j < rows; ++j)
                if (layout[12 + 2 * j] > 1 || layout[13 + 2 * j] > 180) return false;
            c->comic_caption_bottom = (uint16_t)bottom;
            c->room_caption_top = (uint16_t)top;
            continue;
        }
        if (kind == 25) {
            if (id || a || b || c->spotlight.present || !range(pos, size, pak->size) ||
                !mount_prologue_spotlight(c, pak->data + pos, size)) return false;
            continue;
        }
        if (kind == 23) {
            if (id || c->wave.frames || !range(pos, size, pak->size) ||
                !mount_prologue_wave(c, pak->data + pos, size, a, b)) return false;
            continue;
        }
        if (kind == 22) {
            if (id || a || b || prologue_light || !range(pos, size, pak->size)) return false;
            prologue_light = pak->data + pos;
            prologue_light_size = size;
            continue;
        }
        if (kind == 18) {
            if (id || a || b || c->reaction_framing.clip || !range(pos, size, pak->size) ||
                !mount_reaction_framing(c, pak->data + pos, size))
                return false;
            continue;
        }
        if (kind == 17) {
            if (id || c->standing.present || !range(pos, size, pak->size) ||
                !mount_standing_actor(c, pak->data + pos, size, a, b))
                return false;
            continue;
        }
        if (kind == 16) {
            if (id || c->bar_navigation || !range(pos, size, pak->size) ||
                !mount_bar_navigation(c, pak->data + pos, size, a, b))
                return false;
            continue;
        }
        if (kind == 15) {
            if (id || b || layout_seen || !range(pos, size, pak->size) ||
                !mount_bar_geometry(c, &c->bar_layout, pak->data + pos, size, a))
                return false;
            layout_seen = true;
            c->bar_layout_crc = (uint32_t)read_le(e + 32, 4);
            continue;
        }
        if (kind == 9) {
            if (id || a || b || c->drunk_profile_count || !range(pos, size, pak->size) ||
                !mount_drunk_profiles(c, pak->data + pos, size))
                return false;
            continue;
        }
        if (kind == 8) {
            int rank = language_rank(e, language);
            if (rank > caption_rank) { captions = e; caption_rank = rank; }
        }
        if (kind == 21) {
            int rank = language_rank(e, bar_language);
            if (rank > prologue_rank) { prologue_text = e; prologue_rank = rank; }
        }
        if (kind == 24) {
            if (id || a || b || c->fog[0].distance || !range(pos,size,pak->size) ||
                !mount_bar_fog(c,pak->data + pos,size))
                return false;
            continue;
        }
        if (kind == 39 || kind == 40) {
            const uint8_t **surface = kind == 40 ? &bar_surface : &entry_surface;
            if (id || a || b || *surface || !range(pos,size,pak->size)) return false;
            *surface = e;
            continue;
        }
        if (kind == 38 || kind == 41) {
            struct bar_geometry *geometry = kind == 38 ? &c->bar_entry : &c->bar_search_passage;
            if (id || b || geometry->batch_count || a > 32 || size > 16u * 1024u * 1024u ||
                !range(pos,size,pak->size) || size < 12 ||
                (memcmp(pak->data + pos,"B3D3",4) && memcmp(pak->data + pos,"B3M2",4)) ||
                read_le(pak->data + pos + 8,4) > 32 ||
                !mount_bar_geometry(c,geometry,pak->data + pos,size,a))
                return false;
            if (kind == 38) c->bar_entry_crc = (uint32_t)read_le(e + 32,4);
            continue;
        }
        if (kind == 37) {
            if (id || c->flames.count || !range(pos,size,pak->size) ||
                !mount_bar_flames(c,pak->data + pos,size,a,b))
                return false;
            continue;
        }
        if (kind == 46) {
            if (id || a || b || c->painting_positions || size < 8 || !range(pos,size,pak->size)) return false;
            const uint8_t *data = pak->data + pos;
            unsigned lines = (unsigned)data[4] + data[5] + data[6];
            if (memcmp(data,"PNT1",4) || lines > 48 || size != 8 + 2u * lines) return false;
            for (unsigned i = 0; i < lines; ++i) {
                unsigned y = (unsigned)read_le(data + 8 + 2u * i,2);
                if (y < 200 || y > 800) return false;
            }
            c->painting_positions = data + 8;
            c->painting_position_count = (uint8_t)lines;
            continue;
        }
        if (kind == 47) {
            int rank = language_rank(e, bar_language);
            if (rank > painting_rank) { painting_text = e; painting_rank = rank; }
            continue;
        }
        if (kind == 43) {
            if (id || a || b || c->soul_hint_profile[2] > 0 || !range(pos,size,pak->size) ||
                !mount_bar_soul_hints(c, pak->data + pos, size))
                return false;
            continue;
        }
        if (kind == 42) {
            if (id || gallery_light || !range(pos,size,pak->size)) return false;
            gallery_light = e;
            continue;
        }
        if (kind == 36) {
            if (id || bar_shadows || !range(pos,size,pak->size)) return false;
            bar_shadows = e;
            continue;
        }
        if (kind == 35) {
            if (id || c->rabbits.mask || !range(pos,size,pak->size) ||
                !mount_bar_rabbits(c,pak->data + pos,size,a,b))
                return false;
            continue;
        }
        if (kind == 34) {
            if (id || c->tray_clips[0].count || !range(pos,size,pak->size) ||
                !mount_tray_art(c,pak->data + pos,size,a,b))
                return false;
            continue;
        }
        if (kind == 33) {
            if (id || a || b || c->duel.spot_count || !range(pos,size,pak->size) ||
                !mount_duel_view(c,pak->data + pos,size))
                return false;
            continue;
        }
        if (kind == 32) {
            if (id || a != BAR_TEXT_WIDTH || b != BAR_TEXT_HEIGHT || c->first_win_text ||
                !range(pos,size,pak->size) || !mount_first_win_text(c,pak->data + pos,size,bar_language))
                return false;
            continue;
        }
        if (kind == 12) {
            int rank = language_rank(e, bar_language);
            if (rank > bar_rank) { bar_text = e; bar_rank = rank; }
        }
        if (kind != 2 && kind != 3) continue;
        if (!range(pos,size,pak->size)) return false;
        if (kind == 2) {
            if (id >= TEXTURE_SLOTS) continue;
            if (!a || !b || a > INT_MAX || b > INT_MAX || size > INT_MAX || size != ((a+3)/4)*((b+3)/4)*16) return false;
            if (!c->gl_ready) continue;
            bool card_mips = (id >= TRICK_BACK_TEXTURE && id < KEY_REVEAL_TEXTURE);
            if (!upload_etc2(c, &c->textures[id], (GLsizei)a, (GLsizei)b, (GLsizei)size, pak->data + pos, card_mips)) return false;
        } else {
            if (id >= MESH_SLOTS) continue;
            if (size < 8 || !a || !b || a > 65536 || b > INT_MAX || read_le(pak->data+pos,4)!=a || read_le(pak->data+pos+4,4)!=b || size != 8+a*40+b*2) return false;
            const uint8_t *indices=pak->data+pos+8+a*40;
            for (uint64_t j=0;j<b;++j) if (read_le(indices+j*2,2)>=a) return false;
            if (!c->gl_ready) continue;
            upload_mesh(c->bar, &c->meshes[id], pak->data + pos + 8, (unsigned)a, indices, (unsigned)b, 40);
        }
    }
    if (captions) {
        uint64_t pos = read_le(captions + 8, 8), size = read_le(captions + 16, 8);
        if (!range(pos, size, pak->size) ||
            !mount_subtitles(c, pak->data + pos, size, read_le(captions + 24, 4), read_le(captions + 28, 4)))
            return false;
        fprintf(stderr, "render: reaction_subtitles=%s\n", (const char *)(captions + 36));
    }
    if (gallery_light && (!layout_seen ||
        !mount_gallery_light(c, pak->data + read_le(gallery_light + 8,8), read_le(gallery_light + 16,8),
                             read_le(gallery_light + 24,4), read_le(gallery_light + 28,4))))
        return false;
    if (bar_shadows && (!layout_seen ||
        !mount_bar_shadows(c, pak->data + read_le(bar_shadows + 8,8), read_le(bar_shadows + 16,8),
                           read_le(bar_shadows + 24,4), read_le(bar_shadows + 28,4))))
        return false;
    if (entry_surface && (!c->bar_entry.batch_count || !mount_bar_surface(c,pak->data + read_le(entry_surface + 8,8),
                                                            read_le(entry_surface + 16,8),false)))
        return false;
    if (bar_surface && (!layout_seen || !mount_bar_surface(c,pak->data + read_le(bar_surface + 8,8),
                                                           read_le(bar_surface + 16,8),true)))
        return false;
    unsigned ui_fonts = 0, ui_chrome = 0, ending_thumbs = 0;
    for (unsigned i = 0; i < UI_FONT_SLOTS; ++i) ui_fonts += c->ui_fonts[i].width != 0;
    for (unsigned i = 0; i < UI_CHROME_SLOTS; ++i) ui_chrome += c->ui_chrome_w[i] != 0;
    for (unsigned i = 0; i < ENDING_THUMB_SLOTS; ++i) ending_thumbs += c->ending_thumb_w[i] != 0;
    fprintf(stderr, "render: ui_fonts=%u ui_chrome=%u ending_thumbs=%u ui_strings=%u ghosts=%u credits=%u vfx=%u cutins=%u\n",
            ui_fonts, ui_chrome, ending_thumbs, (unsigned)c->ui_strings_lines,
            ghosts_seen ? (unsigned)UI_GHOST_COUNT : 0u, (unsigned)c->credits_count,
            (unsigned)c->vfx_bank.count, (unsigned)c->cutin_bank.count);
    return (!(c->bar_navigation || c->standing.present || c->duel.spot_count || c->flames.count ||
              c->bar_entry.batch_count || c->bar_search_passage.batch_count) || layout_seen) &&
           (!bar_text || mount_bar_text(c, bar_text, pak, 12)) &&
           (!prologue_text || mount_bar_text(c, prologue_text, pak, 21)) &&
           (!painting_text || mount_bar_text(c, painting_text, pak, 47)) &&
           (!trick_text || mount_bar_text(c, trick_text, pak, 28)) &&
           (!prologue_light || mount_prologue_light(c, prologue_light, prologue_light_size));
}

void rfx_render_set_ui_extra(rfx_render_ctx_t *c, rfx_ui_extra_state_t extra)
{
    if (c) c->ui_extra = extra;
}

void rfx_render_set_boot_notice(rfx_render_ctx_t *c, uint8_t alpha)
{
    if (c) c->boot_notice_alpha = alpha;
}

bool rfx_render_has_ui_extras(const rfx_render_ctx_t *c)
{
    return c && c->ui_strings != NULL;
}

void rfx_render_set_language(rfx_render_ctx_t *c, const rfx_mapped_file_t *pak, uint8_t lang_index)
{
    static const char *const langs[16] = {
        "", "en", "ja", "zh-hans", "zh-hant", "ko", "fr", "de",
        "pl", "ru", "pt-br", "es", "es-419", "it", "tr", "th"
    };
    if (!c || !pak || !pak->data || lang_index >= 16 || !range(0, 64, pak->size) ||
        memcmp(pak->data, "RPK1", 4) || read_le(pak->data + 4, 4) != 1)
        return;
    uint64_t count = read_le(pak->data + 12, 4), off = read_le(pak->data + 16, 8);
    uint64_t bytes = read_le(pak->data + 24, 8);
    if (bytes != count * 64 || !range(off, bytes, pak->size)) return;

    char tag[32], text_tag[32];
    const char *language = subtitle_language(tag, false);
    if (language && lang_index) language = langs[lang_index];
    const char *text_language = lang_index ? langs[lang_index] : subtitle_language(text_tag, true);
    struct {
        const uint8_t *entry;
        int rank;
    } best[66] = {0};
    for (uint64_t i = 0; i < count; ++i) {
        const uint8_t *e = pak->data + off + i * 64;
        unsigned kind = (unsigned)read_le(e, 4);
        int rank;
        switch (kind) {
        case 8:
            rank = language_rank(e, language);
            break;
        case 12: case 21: case 28: case 47:
            rank = language_rank(e, text_language);
            break;
        case 32: case 56: case 59:
            // These banks select the locale internally.
            rank = 1 + language_rank(e, text_language);
            break;
        case 65:
            rank = language && !read_le(e + 4, 4);
            break;
        default:
            continue;
        }
        if (rank > best[kind].rank && range(read_le(e + 8, 8), read_le(e + 16, 8), pak->size)) {
            best[kind].entry = e;
            best[kind].rank = rank;
        }
    }

    c->menu_german = !strcmp(text_language, "de");
    c->uploaded_subtitle = c->uploaded_bar_text = c->uploaded_text_bank = 0;
    c->uploaded_trick = c->uploaded_first_win = 0;
    c->uploaded_ending_line = 0;
    c->subtitle_rows = NULL;
    c->subtitle_width = c->subtitle_height = 0;
    c->banter_text = NULL;
    c->banter_text_size = 0;
    c->banter_text_lines = c->uploaded_banter_line = 0;
    for (unsigned kind = 8; kind <= 65; ++kind) {
        const uint8_t *e = best[kind].entry;
        if (!e) continue;
        const uint8_t *data = pak->data + read_le(e + 8, 8);
        uint64_t size = read_le(e + 16, 8);
        switch (kind) {
        case 8:
            mount_subtitles(c, data, size, read_le(e + 24, 4), read_le(e + 28, 4));
            break;
        case 12: case 21: case 28: case 47:
            mount_bar_text(c, e, pak, kind);
            break;
        case 32:
            mount_first_win_text(c, data, size, text_language);
            break;
        case 56:
            mount_ending_text(c, data, size, text_language);
            break;
        case 59:
            mount_ui_strings(c, data, size, text_language);
            break;
        case 65:
            mount_banter_text(c, data, size, language);
            break;
        }
    }
}

static void rect(float x,float y,float w,float h,float r,float g,float b,float a)
{
    if (ui_count >= 4096) return;
    float *p=ui_verts+ui_count++*12;
    p[0]=x; p[1]=y; p[2]=w; p[3]=h; p[4]=r; p[5]=g; p[6]=b; p[7]=a;
    p[8]=2; p[9]=0; p[10]=0; p[11]=0;
}
static void ui_shape(float x,float y,float w,float h,float r,float g,float b,float a,
                     float radius,float border,float glow);

static void flush_ui(rfx_render_ctx_t *c, float w, float h, GLuint texture)
{
    if (!ui_count) return;
    if (!c->ui_state_valid) {
        glDisable(GL_DEPTH_TEST);
        glEnable(GL_BLEND);
        glBlendFuncSeparate(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA,GL_ONE,GL_ONE_MINUS_SRC_ALPHA);
    }
    if (!c->ui_state_valid || c->ui_bound_prog != c->ui) glUseProgram(c->ui);
    if (!c->ui_state_valid || c->ui_bound_w != w || c->ui_bound_h != h)
        glUniform2f(c->ui_u.resolution,w,h);
    if (c->ui_u.time >= 0 && (!c->ui_state_valid || c->ui_bound_time != c->ui_time))
        glUniform1f(c->ui_u.time, c->ui_time);
    if (c->ui_duel_fg) {
        glActiveTexture(GL_TEXTURE1);
        glBindTexture(GL_TEXTURE_2D, c->ui_duel_fg);
        c->ui_duel_fg = 0;
    }
    glActiveTexture(GL_TEXTURE0);
    if (!c->ui_state_valid || c->ui_bound_tex != texture) glBindTexture(GL_TEXTURE_2D,texture);
    if (!c->ui_state_valid || c->ui_bound_prog != c->ui) glUniform1i(c->ui_u.glyph,0);
    if (!c->ui_state_valid || c->ui_bound_vao != c->vao) glBindVertexArray(c->vao);
    glBindBuffer(GL_ARRAY_BUFFER,c->instances);
    if (c->ui_vbo_cursor + ui_count > UI_VBO_CAP) {
        glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(UI_VBO_CAP * 12u * sizeof(float)), NULL, GL_STREAM_DRAW);
        c->ui_vbo_cursor = 0;
    }
    size_t offset = c->ui_vbo_cursor * 12u * sizeof(float);
    glBufferSubData(GL_ARRAY_BUFFER, (GLsizeiptr)offset, (GLsizeiptr)(ui_count * 12u * sizeof(float)), ui_verts);
    for (GLuint i = 0; i < 3; ++i)
        glVertexAttribPointer(i + 2, 4, GL_FLOAT, GL_FALSE, 12 * sizeof(float), (void *)(offset + (size_t)i * 4u * sizeof(float)));
    glDrawArraysInstanced(GL_TRIANGLE_STRIP,0,4,(GLsizei)ui_count);
    c->ui_vbo_cursor += ui_count; ui_count = 0;
    c->ui_bound_prog = c->ui;
    c->ui_bound_vao = c->vao;
    c->ui_bound_tex = texture;
    c->ui_bound_w = w;
    c->ui_bound_h = h;
    c->ui_bound_time = c->ui_time;
    c->ui_state_valid = true;
}
static void upload_coverage(GLuint *texture, GLsizei width, GLsizei height, const uint8_t *coverage)
{
    if (!*texture) glGenTextures(1, texture);
    glActiveTexture(GL_TEXTURE0);
    texture_setup(GL_TEXTURE_2D, *texture, GL_LINEAR);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, width, height, 0, GL_RED, GL_UNSIGNED_BYTE, coverage);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
}

static void upload_ui_coverage(rfx_render_ctx_t *c, GLuint *texture, GLsizei width, GLsizei height,
                               const uint8_t *coverage)
{
    c->ui_bound_tex = 0;
    upload_coverage(texture, width, height, coverage);
}

void rfx_render_set_banter_line(rfx_render_ctx_t *c, uint16_t line_id)
{
    if (c) c->banter_line = line_id;
}

void rfx_render_set_music_time(rfx_render_ctx_t *c, double sec)
{
    if (c) c->music_time_sec = sec;
}

static bool decode_dialogue_text(const uint8_t *restrict text, uint16_t count, uint16_t row,
                                 uint8_t *restrict coverage, size_t coverage_size)
{
    const uint8_t *table = text + 8;
    const uint8_t *data = table + 4 * ((unsigned)count + 1);
    const uint8_t *restrict pos = data + read_le(table + 4 * (row - 1u), 4);
    const uint8_t *restrict end = data + read_le(table + 4 * row, 4);
    size_t written = 0;
    while (pos < end) {
        uint8_t code = *pos++;
        size_t count = (code & 127u) + 1u;
        if (count > coverage_size - written) return false;
        if (code & 128u) {
            memset(coverage + written, 0, count);
        } else {
            if ((size_t)(end - pos) < count) return false;
            memcpy(coverage + written, pos, count);
            pos += count;
        }
        written += count;
    }
    return written == coverage_size;
}

static bool decode_bar_text(const uint8_t *text, uint16_t count, uint16_t row)
{
    return decode_dialogue_text(text, count, row, bar_text_pixels, sizeof bar_text_pixels);
}

static bool upload_ending_panel(rfx_render_ctx_t *c, uint16_t panel_id)
{
    if (!panel_id || panel_id > c->ending_panel_count) return false;
    if (c->ending_panel_tex && panel_id == c->uploaded_ending_panel) return true;

    const uint8_t *row = c->ending_panels_base + 8 + (panel_id - 1u) * 16u;
    uint16_t w = (uint16_t)read_le(row + 2, 2), h = (uint16_t)read_le(row + 4, 2);
    uint64_t off = read_le(row + 8, 4), size = read_le(row + 12, 4);
    if (!w || !h || off < 8 + c->ending_panel_count * 16u ||
        !range(off, size, c->ending_panels_size) || size > INT_MAX ||
        size != ((w + 3u) / 4u) * (uint64_t)((h + 3u) / 4u) * 16u)
        return false;

    c->ui_bound_tex = 0;
    glActiveTexture(GL_TEXTURE0);
    if (!upload_etc2(c, &c->ending_panel_tex, w, h, (GLsizei)size, c->ending_panels_base + off, false)) return false;
    c->uploaded_ending_panel = panel_id;
    c->ending_panel_w = w;
    c->ending_panel_h = h;
    return c->ending_panel_tex != 0;
}

static bool upload_ending_line(rfx_render_ctx_t *c, uint16_t line_id)
{
    if (!line_id || line_id > c->ending_text_lines) return false;
    if (c->ending_line_tex && line_id == c->uploaded_ending_line) return true;
    if (!decode_bar_text(c->ending_text, c->ending_text_lines, line_id)) return false;
    upload_ui_coverage(c, &c->ending_line_tex, BAR_TEXT_WIDTH, BAR_TEXT_HEIGHT, bar_text_pixels);
    c->uploaded_ending_line = line_id;
    return c->ending_line_tex != 0;
}

static GLuint upload_ui_str(rfx_render_ctx_t *c, uint16_t line_id)
{
    if (!c->gl_ready || !c->ui_strings || !line_id || line_id > c->ui_strings_lines)
        return 0;
    struct ui_str_slot *slot = &c->ui_str_cache[0];
    for (unsigned i = 0; i < UI_STR_CACHE_SLOTS; ++i) {
        struct ui_str_slot *entry = &c->ui_str_cache[i];
        if (entry->line_id == line_id) {
            entry->last_use = ++c->ui_str_clock;
            return entry->tex;
        }
        if (entry->last_use < slot->last_use) slot = entry;
    }
    if (!decode_bar_text(c->ui_strings, c->ui_strings_lines, line_id)) return 0;
    c->ui_bound_tex = 0;
    glActiveTexture(GL_TEXTURE0);
    if (!slot->tex) {
        glGenTextures(1, &slot->tex);
        if (!slot->tex) return 0;
        texture_setup(GL_TEXTURE_2D, slot->tex, GL_LINEAR);
        slot->w = BAR_TEXT_WIDTH;
        slot->h = BAR_TEXT_HEIGHT;
        if (c->is_gles) glTexStorage2D(GL_TEXTURE_2D, 1, GL_R8, slot->w, slot->h);
        else glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, slot->w, slot->h, 0, GL_RED, GL_UNSIGNED_BYTE, NULL);
    } else glBindTexture(GL_TEXTURE_2D, slot->tex);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, slot->w, slot->h, GL_RED, GL_UNSIGNED_BYTE, bar_text_pixels);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    slot->line_id = line_id;
    slot->last_use = ++c->ui_str_clock;
    return slot->tex;
}

static void upload_prologue_caption(rfx_render_ctx_t *c)
{
    static uint8_t pixels[BAR_TEXT_WIDTH * BAR_TEXT_HEIGHT * 2];
    bool occupied[BAR_TEXT_HEIGHT] = {0};
    unsigned left = BAR_TEXT_WIDTH, right = 0, top = BAR_TEXT_HEIGHT, bottom = 0;
    for (unsigned y = 0; y < BAR_TEXT_HEIGHT; ++y) {
        for (unsigned x = 0; x < BAR_TEXT_WIDTH; ++x) {
            unsigned pixel = y * BAR_TEXT_WIDTH + x;
            pixels[2 * pixel] = bar_text_pixels[pixel];
            pixels[2 * pixel + 1] = 0;
            if (!bar_text_pixels[pixel]) continue;
            occupied[y] = true;
            if (x < left) left = x;
            if (x + 1 > right) right = x + 1;
            if (y < top) top = y;
            bottom = y + 1;
        }
    }

    // Treat consecutive ink columns as a glyph cluster. Reveal each line in reading order.
    unsigned clusters = 0;
    for (unsigned y = top; y < bottom;) {
        if (!occupied[y]) { ++y; continue; }
        unsigned end = y;
        while (end < bottom && occupied[end]) ++end;
        bool ink_before = false;
        for (unsigned x = left; x < right; ++x) {
            bool ink = false;
            for (unsigned row = y; row < end; ++row)
                ink |= bar_text_pixels[row * BAR_TEXT_WIDTH + x] != 0;
            if (ink && !ink_before && clusters < 255) ++clusters;
            for (unsigned row = y; row < end; ++row)
                pixels[2 * (row * BAR_TEXT_WIDTH + x) + 1] = (uint8_t)clusters;
            ink_before = ink;
        }
        y = end;
    }
    if (clusters) {
        for (size_t i = 0; i < sizeof pixels; i += 2)
            pixels[i + 1] = (uint8_t)((255u * pixels[i + 1] + clusters - 1) / clusters);
    }

    c->caption_center = (left + right) * 0.5f;
    c->caption_top = (float)top;
    c->caption_bottom = (float)bottom;
    c->ui_bound_tex = 0;
    if (!c->bar_text_texture) glGenTextures(1, &c->bar_text_texture);
    glActiveTexture(GL_TEXTURE0);
    texture_setup(GL_TEXTURE_2D, c->bar_text_texture, GL_NEAREST);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RG8, BAR_TEXT_WIDTH, BAR_TEXT_HEIGHT, 0, GL_RG, GL_UNSIGNED_BYTE, pixels);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
}

enum dialogue_bank { DIALOGUE_BAR, DIALOGUE_PROLOGUE, DIALOGUE_PAINTING };

static void draw_dialogue_line(rfx_render_ctx_t *c, const rfx_hud_state_t *hud, enum dialogue_bank bank,
                               uint8_t row, float position)
{
    const bool prologue = bank == DIALOGUE_PROLOGUE, painting = bank == DIALOGUE_PAINTING;
    uint8_t count = prologue ? c->prologue_text_lines : painting ? c->painting_text_lines : c->bar_text_lines;
    const bool authored = prologue && c->comic_caption_bottom;
    if (!row || row > count) return;
    if (row != c->uploaded_bar_text || bank != c->uploaded_text_bank) {
        const uint8_t *text = prologue ? c->prologue_text : painting ? c->painting_text : c->bar_text;
        if (!decode_bar_text(text, count, row)) return;
        if (authored) upload_prologue_caption(c);
        else upload_ui_coverage(c, &c->bar_text_texture, BAR_TEXT_WIDTH, BAR_TEXT_HEIGHT, bar_text_pixels);
        c->uploaded_bar_text = row;
        c->uploaded_text_bank = bank;
    }
    const float x = authored ? 640.0f - c->caption_center : 192.0f;
    float y = authored ? (hud->prologue_comic ? c->comic_caption_bottom - c->caption_bottom
                                             : c->room_caption_top - c->caption_top) : (prologue ? 568 : 521);
    if (position >= 0) y = position;
    if (painting) y = .72f * (float)read_le(c->painting_positions + 2u * (row - 1),2) - BAR_TEXT_HEIGHT / 2.0f;
    const float progress = authored ? hud->prologue_text_progress / 255.0f : 1.0f;
    const float instance[] = {x, y, BAR_TEXT_WIDTH, BAR_TEXT_HEIGHT, 1.f, authored ? 1.f : .94f, authored ? 1.f : .88f,
                              1.f, progress, 0, 0, authored ? 6.f : 5.f};
    memcpy(ui_verts + ui_count++ * 12, instance, sizeof instance);
    flush_ui(c, 1280, 720, c->bar_text_texture);
}

static void draw_first_win_text(rfx_render_ctx_t *c, uint8_t line, bool at_table)
{
    if (!c->first_win_text || !line || line > 8) return;
    if (line != c->uploaded_first_win) {
        if (!decode_bar_text(c->first_win_text,8,line)) return;
        upload_ui_coverage(c, &c->first_win_texture,BAR_TEXT_WIDTH,BAR_TEXT_HEIGHT,bar_text_pixels);
        c->uploaded_first_win = line;
    }
    const float y = at_table ? 28.f : 6.f;
    const float shadow[] = {193.f, y + 2.f, BAR_TEXT_WIDTH, BAR_TEXT_HEIGHT,
                            0.f, 0.f, 0.f, .95f, 1.f, 0, 0, 5.f};
    const float instance[] = {192.f, y, BAR_TEXT_WIDTH, BAR_TEXT_HEIGHT,
                              1.f, .96f, .93f, 1.f, 1.f, 0, 0, 5.f};
    memcpy(ui_verts + ui_count++ * 12,shadow,sizeof shadow);
    memcpy(ui_verts + ui_count++ * 12,instance,sizeof instance);
    flush_ui(c,1280,720,c->first_win_texture);
}

static void draw_duel_subtitle(rfx_render_ctx_t *c, GLuint texture, float w, float h, float y)
{
    const float x = (1280.f - w) / 2.f;
    const float offsets[][2] = {{-1.6f, -1.6f}, {1.6f, -1.6f}, {-1.6f, 1.6f}, {1.6f, 1.6f},
                                {1.5f, 2.2f}, {0, 0}};
    for (unsigned i = 0; i < 6; ++i) {
        const float tone = i == 5 ? 1.f : 0.f;
        const float instance[] = {x + offsets[i][0], y + offsets[i][1], w, h,
                                  tone, tone, tone, i == 4 ? .55f : 1.f, 0, 0, 0, 5};
        memcpy(ui_verts + ui_count++ * 12, instance, sizeof instance);
    }
    flush_ui(c, 1280, 720, texture);
}

static void reaction_subtitle(rfx_render_ctx_t *c, uint8_t track)
{
    if (!c->subtitle_rows || !track || track > RFX_REACTION_VOICE_COUNT) return;
    uint8_t row = c->subtitle_rows[track - 1];
    if (!row) return;

    if (row != c->uploaded_subtitle) {
        size_t frame_size = (size_t)c->subtitle_width * c->subtitle_height;
        const uint8_t *coverage = c->subtitle_rows + RFX_REACTION_VOICE_COUNT + (row - 1u) * frame_size;
        upload_ui_coverage(c, &c->subtitle_texture, c->subtitle_width, c->subtitle_height, coverage);
        c->uploaded_subtitle = row;
    }
    draw_duel_subtitle(c, c->subtitle_texture, c->subtitle_width, c->subtitle_height, 16.f);
}

static void banter_subtitle(rfx_render_ctx_t *c, float y)
{
    static uint8_t banter_cov[800u * 68u];
    if (!c->banter_text_size || !c->banter_line || c->banter_line > c->banter_text_lines) return;
    if (c->banter_line != c->uploaded_banter_line) {
        if (!decode_dialogue_text(c->banter_text, c->banter_text_lines, c->banter_line,
                                  banter_cov, sizeof banter_cov)) return;
        upload_ui_coverage(c, &c->banter_texture, 800, 68, banter_cov);
        c->uploaded_banter_line = c->banter_line;
    }
    draw_duel_subtitle(c, c->banter_texture, 800, 68, y);
}

static void matrix_mul(float *out,const float *a,const float *b)
{
    for (int c=0;c<4;++c) for (int r=0;r<4;++r) {
        float x=0; for (int k=0;k<4;++k) x+=a[k*4+r]*b[c*4+k]; out[c*4+r]=x;
    }
}
static void view_projection(float *mvp, const float eye[3], float yaw, float pitch,
                            float x_scale, float aspect)
{
    float cy=cosf(yaw), sy=sinf(yaw), cp=cosf(pitch), sp=sinf(pitch);
    float right[3]={cy,0,-sy}, up[3]={sy*sp,cp,cy*sp}, back[3]={sy*cp,-sp,cy*cp};
    float view[16]={right[0],up[0],back[0],0,right[1],up[1],back[1],0,right[2],up[2],back[2],0,0,0,0,1};
    for (int i=0;i<3;++i) { view[12]-=right[i]*eye[i]; view[13]-=up[i]*eye[i]; view[14]-=back[i]*eye[i]; }
    float proj[16] = {0};
    proj[0] = x_scale; proj[5] = x_scale * aspect; proj[10] = -1.002f; proj[11] = -1; proj[14] = -0.2002f;
    matrix_mul(mvp,proj,view);
}

static void room_projection(const rfx_render_ctx_t *c, float *mvp, const rfx_render_state_t *s, float aspect)
{
    bool imported_bar = s->scene_mode == RFX_SCENE_BAR3D && c->bar_navigation;
    float eye_height = imported_bar ? c->bar_eye_height : 1.45f;
    float eye[3] = {s->cam_pos[0],s->cam_pos[1] + eye_height,s->cam_pos[2]};
    float x_scale = imported_bar && c->bar_field_of_view > 0
        ? 1.0f / tanf(c->bar_field_of_view * 0.00872664626f) : 1.7f / aspect;
    float yaw = s->cam_yaw_rad;
    if (c->bar_turn_yaw_valid && c->bar_turn_scene == s->scene_mode) yaw = c->bar_turn_yaw_vis;
    view_projection(mvp,eye,yaw,s->cam_pitch_rad,x_scale,aspect);
}

static bool bar_batch_visible(const struct bar_batch *batch, float planes[6][4])
{
    for (unsigned i = 0; i < 6; ++i) {
        const float *plane = planes[i];
        const float *c = batch->bounds_center, *e = batch->bounds_extent;
        float d = plane[0]*c[0] + plane[1]*c[1] + plane[2]*c[2] + plane[3];
        float r = fabsf(plane[0])*e[0] + fabsf(plane[1])*e[1] + fabsf(plane[2])*e[2];
        if (d + r < 0.0f) return false;
    }
    return true;
}

enum bar_surface_mode { SURFACE_NONE, SURFACE_ENTRY, SURFACE_SPARSE };

static void draw_bar_geometry(const struct bar_uniforms *u, const struct bar_geometry *geometry,
                              unsigned light, bool hide_entry_overlap, enum bar_surface_mode surface,
                              float planes[6][4])
{
    if (!geometry->uploaded_batches) return;
    glUniform1i(u->mobile_layout,geometry->mobile);
    glUniform1i(u->bar_lighting,geometry->lighting);
    glUniform1i(u->prologue_light,(GLint)light);
    glUniform1i(u->hide_entry_overlap,hide_entry_overlap);
    GLint surface_uniform = u->entry_detail;
    enum bar_surface_mode last_surface = surface == SURFACE_ENTRY ? SURFACE_ENTRY : SURFACE_NONE;
    glUniform1i(surface_uniform,last_surface);
    if (surface != SURFACE_NONE) {
        glActiveTexture(GL_TEXTURE4);
        glBindTexture(GL_TEXTURE_2D_ARRAY,geometry->surface_normals);
    }
    if (geometry->mobile) {
        glActiveTexture(GL_TEXTURE2);
        glBindTexture(GL_TEXTURE_2D_ARRAY, geometry->texture_array);
    }
    glActiveTexture(GL_TEXTURE0);
    GLint tint = u->material_tint;
    GLint material_flags = u->material_flags;
    GLint normal_layer = surface == SURFACE_ENTRY && !geometry->mobile ?
        u->normal_layer : -1;
    for (unsigned i = 0; i < geometry->uploaded_batches; ++i) {
        const struct bar_batch *batch = &geometry->batches[i];
        if (!bar_batch_visible(batch,planes) ||
            (hide_entry_overlap && !geometry->mobile && (batch->flags & BAR_HIDE_DURING_ENTRY)))
            continue;
        if (!geometry->mobile) {
            glUniform1i(material_flags,(GLint)batch->flags);
            glUniform3fv(tint,1,batch->tint);
            glBindTexture(GL_TEXTURE_2D,geometry->textures[batch->texture_slot]);
            if (normal_layer >= 0) glUniform1i(normal_layer,(GLint)batch->texture_slot);
        }
        if (surface == SURFACE_SPARSE) {
            enum bar_surface_mode mode = batch->entry_surface_vbo ? SURFACE_SPARSE : SURFACE_NONE;
            if (mode != last_surface) {
                glUniform1i(surface_uniform,mode);
                last_surface = mode;
            }
        }
        glBindVertexArray(batch->mesh.vao);
        glDrawElements(GL_TRIANGLES,batch->mesh.count,GL_UNSIGNED_SHORT,0);
    }
}

static void set_room_fog(rfx_render_ctx_t *c, const rfx_render_state_t *s,
                         const struct fog_uniforms *u, bool layout)
{
    unsigned profile = BAR_FOG_COUNT;
    if (s->prologue_light == 1) profile = FOG_OPENING;
    else if (s->prologue_light == 2) profile = FOG_TABLE;
    else if (s->scene_mode == RFX_SCENE_BAR3D)
        profile = c->search_after_loss ? FOG_SEARCH_LOSS : FOG_SEARCH_WIN;
    const struct bar_fog *fog = profile < BAR_FOG_COUNT ? &c->fog[profile] : NULL;
    bool active = layout && fog && fog->distance > 0;
    glUniform1i(u->has_room_fog,active);
    if (!active) return;

    const float eye[3] = {s->cam_pos[0], s->cam_pos[1] + (c->bar_navigation ? c->bar_eye_height : 1.45f), s->cam_pos[2]};
    float fog_near[3], fog_far[3], color[3];
    static const float exposure[BAR_FOG_COUNT] = {.40f, .22f, .90f, .90f};
    const float display_exposure = exposure[profile];
    for (unsigned axis = 0; axis < 3; ++axis) {
        fog_near[axis] = fog->center[axis] - fog->extent[axis] - eye[axis];
        fog_far[axis] = fog->center[axis] + fog->extent[axis] - eye[axis];
        const float radiance = fog->radiance[axis];
        color[axis] = display_exposure * radiance / (1.0f + radiance);
    }
    glUniform3fv(u->room_fog_eye,1,eye);
    glUniform3fv(u->room_fog_near,1,fog_near);
    glUniform3fv(u->room_fog_far,1,fog_far);
    glUniform3fv(u->room_fog_color,1,color);
    glUniform3f(u->room_fog_profile,fog->height,
                1.0f / fog->half_density, 1.0f / fog->distance);
}

static unsigned soul_hint_slots(const rfx_render_ctx_t *c)
{
    const unsigned available = c->search_offer.enabled ? c->search_offer.available : 0u;
    return available & c->bar_layout.hint_slots;
}

void rfx_render_set_search_offer(rfx_render_ctx_t *c, rfx_search_offer_ui_t offer)
{
    c->search_offer = offer;
}

void rfx_render_set_bar_soul(rfx_render_ctx_t *c, rfx_bar_soul_ui_t soul)
{
    if (c) c->bar_soul = soul;
}

void rfx_render_set_v2(rfx_render_ctx_t *c, rfx_v2_state_t v2)
{
    if (c) c->v2 = v2;
}

void rfx_render_set_ending_scene(rfx_render_ctx_t *c, rfx_ending_scene_t scene)
{
    if (c) c->ending_scene = scene;
}

static void set_bar_lighting(const rfx_render_ctx_t *c, const rfx_render_state_t *s,
                             const struct bar_uniforms *u, int bar_look, bool shadows, bool duel)
{
    glUniform1i(u->tex_array, 2);
    glUniform1i(u->shadow_volume, 3);
    glUniform1i(u->entry_normals, 4);
    glUniform1i(u->bar_shadows, shadows);
    if (shadows && c->soul_hints_active)
        glUniform1f(u->soul_focus_reach, c->soul_focus_reach);
    glUniform1i(u->soul_hint_slots,
                shadows && c->soul_hints_active ? (GLint)soul_hint_slots(c) : 0);
    bool gallery_light = shadows && c->bar_gallery_light;
    glUniform1i(u->has_gallery_light, gallery_light);
    glUniform1i(u->gallery_light, 5);
    if (gallery_light) {
        glActiveTexture(GL_TEXTURE5);
        glBindTexture(GL_TEXTURE_2D, c->bar_gallery_light);
        glUniform2fv(u->gallery_origin, 1, c->gallery_origin);
        glUniform2fv(u->gallery_inv_size, 1, c->gallery_inv_size);
    }
    glUniform1i(u->bar_look,bar_look);
    if (bar_look) {
        const GLint *viewport = c->cur_viewport;
        {
            GLint eye_field = u->view_eye;
            if (duel) {
                glUniform3fv(eye_field, 1, c->duel.eye);
            } else {
                float eye_height = c->bar_navigation ? c->bar_eye_height : 1.45f;
                glUniform3f(eye_field, s->cam_pos[0], s->cam_pos[1] + eye_height, s->cam_pos[2]);
            }
        }
        glUniform4f(u->bar_viewport,
                    (float)viewport[0],(float)viewport[1],1.0f / viewport[2],1.0f / viewport[3]);
    }
    if (shadows) {
        glActiveTexture(GL_TEXTURE3);
        glBindTexture(GL_TEXTURE_3D,c->bar_shadow_volume);
        glUniform3fv(u->shadow_origin, 1,c->bar_shadow_origin);
        glUniform3fv(u->shadow_inv_size, 1,c->bar_shadow_inv_size);
    }
}

static void bar_view_planes(float planes[6][4], const float mvp[16])
{
    for (unsigned i = 0; i < 6; ++i) {
        float sign = i % 2 == 0 ? 1.0f : -1.0f;
        for (unsigned j = 0; j < 4; ++j)
            planes[i][j] = mvp[4 * j + 3] + sign * mvp[4 * j + i / 2];
    }
}

static void draw_free_lit_geometry(rfx_render_ctx_t *c, const rfx_render_state_t *s,
                                  const float mvp[16], bool shadows, bool show_passage)
{
    c->ui_state_valid = false;
    struct lit_item {
        const struct bar_geometry *g;
        const struct bar_batch *b;
        float depth;
        uint8_t slot;
    };
    struct lit_item items[2 * BAR_LAYOUT_BATCHES];
    unsigned item_count = 0;
    const GLuint programs[] = {c->bar_lit_opaque, c->bar_lit_masked};
    const struct bar_uniforms *uniforms[] = {&c->bar_lit_opaque_u, &c->bar_lit_masked_u};
    const struct bar_geometry *geometries[] = {&c->bar_layout, &c->bar_search_passage};
    const struct bar_batch *last_batch[2] = {NULL, NULL};
    const float *last_tint[2] = {NULL, NULL};
    const struct bar_geometry *last_geometry[2] = {NULL, NULL};
    GLuint textures[2] = {0, 0}, bound_texture = 0, active = 0;
    bool texture_bound = false;
    float planes[6][4];
    bar_view_planes(planes, mvp);
    for (unsigned g = 0; g < (show_passage ? 2u : 1u); ++g) {
        const struct bar_geometry *geometry = geometries[g];
        for (unsigned i = 0; i < geometry->uploaded_batches; ++i) {
            const struct bar_batch *batch = &geometry->batches[i];
            if (!bar_batch_visible(batch, planes)) continue;
            const unsigned slot = (batch->flags & BAR_MASKED) != 0;
            items[item_count++] = (struct lit_item){geometry, batch,
                mvp[3]*batch->bounds_center[0] + mvp[7]*batch->bounds_center[1] +
                mvp[11]*batch->bounds_center[2] + mvp[15], (uint8_t)slot};
        }
    }
    for (unsigned i = 1; i < item_count; ++i) {
        struct lit_item item = items[i];
        unsigned j = i;
        while (j > 0) {
            const struct lit_item *prev = &items[j - 1];
            bool before = item.slot < prev->slot;
            if (item.slot == prev->slot) {
                float delta = item.depth - prev->depth;
                if (item.slot == 0 && fabsf(delta) >= 0.25f)
                    before = delta < 0.0f;
                else if (item.g != prev->g)
                    before = (uintptr_t)item.g < (uintptr_t)prev->g;
                else if (item.b->texture_slot != prev->b->texture_slot)
                    before = item.b->texture_slot < prev->b->texture_slot;
                else
                    before = false;
            }
            if (!before) break;
            items[j] = items[j - 1];
            --j;
        }
        items[j] = item;
    }
    for (unsigned i = 0; i < item_count; ++i) {
            const struct bar_geometry *geometry = items[i].g;
            const struct bar_batch *batch = items[i].b;
            const unsigned slot = items[i].slot;
            const struct bar_uniforms *u = uniforms[slot];
            const struct bar_batch *prev = last_batch[slot];
            if (active != programs[slot]) {
                active = programs[slot];
                glUseProgram(active);
            }
            if (!prev) {
                glUniform1i(u->use_model, 0);
                glUniform1i(u->tex_diff, 0);
                glUniformMatrix4fv(u->mvp, 1, GL_FALSE, mvp);
                glUniform2f(u->fog_range, .985f, 1.0f);
                set_room_fog(c, s, &u->fog, true);
                set_bar_lighting(c, s, u, 1, shadows, false);
                glActiveTexture(GL_TEXTURE0);
            }
            if (!prev || prev->flags != batch->flags)
                glUniform1i(u->material_flags, (GLint)batch->flags);
            const float *tint = (batch->flags & 4) ? batch->tint : batch->tint_srgb;
            if (!last_tint[slot] || memcmp(last_tint[slot], tint, sizeof batch->tint) != 0) {
                glUniform3fv(u->material_tint, 1, tint);
                last_tint[slot] = tint;
            }
            if (last_geometry[slot] != geometry || prev->texture_slot != batch->texture_slot)
                textures[slot] = geometry->textures[batch->texture_slot];
            // The diffuse binding on unit zero is shared by both programs.
            if (!texture_bound || bound_texture != textures[slot]) {
                bound_texture = textures[slot];
                glBindTexture(GL_TEXTURE_2D, bound_texture);
                texture_bound = true;
            }
            last_geometry[slot] = geometry;
            last_batch[slot] = batch;
            glBindVertexArray(batch->mesh.vao);
            glDrawElements(GL_TRIANGLES, batch->mesh.count, GL_UNSIGNED_SHORT, 0);
    }
}

static void draw_free_mobile_geometry(const rfx_render_ctx_t *c,
                                      const struct bar_geometry *const geometries[2], unsigned geometry_count,
                                      const float mvp[16], float planes[6][4], GLuint *active)
{
    struct mobile_item {
        const struct bar_geometry *geometry;
        const struct bar_batch *batch;
        unsigned first, count;
        float depth;
        uint8_t masked;
    } items[2 * BAR_LAYOUT_BATCHES * BAR_DRAW_RUNS];
    unsigned item_count = 0;
    glActiveTexture(GL_TEXTURE2);
    for (unsigned g = 0; g < geometry_count; ++g) {
        const struct bar_geometry *geometry = geometries[g];
        if (!geometry->uploaded_batches) continue;
        for (unsigned i = 0; i < geometry->uploaded_batches; ++i) {
            const struct bar_batch *batch = &geometry->batches[i];
            if (!bar_batch_visible(batch,planes)) continue;
            const struct bar_draw_run all = {0, (unsigned)batch->mesh.count, true};
            const struct bar_draw_run *runs = batch->draw_run_count ? batch->draw_runs : &all;
            unsigned count_runs = batch->draw_run_count ? batch->draw_run_count : 1;
            for (unsigned j = 0; j < count_runs; ++j) {
                const struct bar_draw_run *run = &runs[j];
                items[item_count++] = (struct mobile_item){geometry, batch, run->first, run->count,
                    mvp[3]*batch->bounds_center[0] + mvp[7]*batch->bounds_center[1] +
                    mvp[11]*batch->bounds_center[2] + mvp[15], (uint8_t)run->masked};
            }
        }
    }
    for (unsigned pass = 0; pass < 2; ++pass) {
        for (unsigned i = 1; i < item_count; ++i) {
            struct mobile_item item = items[i];
            unsigned j = i;
            while (j > 0) {
                const struct mobile_item *prev = &items[j - 1];
                bool before = item.masked < prev->masked;
                if (item.masked == prev->masked) {
                    float delta = item.depth - prev->depth;
                    if (!item.masked && fabsf(delta) >= 0.25f)
                        before = delta < 0.0f;
                    else if (item.geometry != prev->geometry)
                        before = (uintptr_t)item.geometry < (uintptr_t)prev->geometry;
                    else
                        before = false;
                }
                if (!before) break;
                items[j] = items[j - 1];
                --j;
            }
            items[j] = item;
        }
        GLuint program = pass ? c->free_mobile_bar : c->free_mobile_opaque;
        bool have_active_pass = false;
        if (program != *active) {
            glUseProgram(program);
            *active = program;
        }
        const struct bar_geometry *last_geometry = NULL;
        for (unsigned i = 0; i < item_count; ++i) {
            const struct mobile_item *item = &items[i];
            if (item->masked != pass) continue;
            if (item->geometry != last_geometry) {
                glBindTexture(GL_TEXTURE_2D_ARRAY, item->geometry->texture_array);
                last_geometry = item->geometry;
            }
            glBindVertexArray(item->batch->mesh.vao);
            glDrawElements(GL_TRIANGLES, (GLsizei)item->count, GL_UNSIGNED_SHORT,
                           (const void *)(uintptr_t)(item->first * sizeof(uint16_t)));
            have_active_pass = true;
        }
        if (!have_active_pass) continue;
    }
}

static void build_model_matrix(float out[16], float tx, float ty, float tz, float yaw,
                               float sx, float sy, float sz)
{
    const float cs = cosf(yaw), sn = sinf(yaw);
    const float model[16] = {
        cs*sx,0,-sn*sx,0, 0,sy,0,0, sn*sz,0,cs*sz,0, tx,ty,tz,1
    };
    memcpy(out,model,sizeof model);
}

static void draw_restroom_props(rfx_render_ctx_t *c, const struct bar_uniforms *u,
                                unsigned active_candles)
{
    static const struct {
        unsigned mesh, texture;
        float x, y, z, yaw, sx, sy, sz;
        float tint[3];
    } props[] = {
        {12,64, 0,-0.26f,-1.70f,3.14159f, 1.62f,1.62f,1.62f, {.26f,.22f,.54f}},
        {13,67,-.27f,2.35f,-2.50f,0,       1.45f,3.10f,1.45f, {.64f,.80f,.96f}},
        {13,67, 0,   2.47f,-2.50f,0,       1.45f,3.10f,1.45f, {.64f,.80f,.96f}},
        {13,67, .27f,2.35f,-2.50f,0,       1.45f,3.10f,1.45f, {.64f,.80f,.96f}},
        {15,69,1.98f,0,    -.60f,-1.5708f, 1.0f,1.0f,1.0f, {.42f,.44f,.62f}},
        {16,68,1.98f,2.08f,-1.35f,-1.5708f,1.45f,1.45f,1.45f, {.32f,.14f,.14f}},
        {17,100,-.27f,2.02f,-2.52f,3.14159f,1.24f,1.24f,1.24f,{.28f,.28f,.22f}},
        {17,100,0,   2.14f,-2.52f,3.14159f,1.24f,1.24f,1.24f,{.28f,.28f,.22f}},
        {17,100,.27f,2.02f,-2.52f,3.14159f,1.24f,1.24f,1.24f,{.28f,.28f,.22f}},
    };
    GLint use_model = u->use_model;
    GLint model_field = u->model;
    GLint tint = u->material_tint;
    GLint flags = u->material_flags;
    const float unlit_candle[3] = {.56f,.74f,.94f};
    glUniform1i(use_model,1);
    glUniform1i(u->is_prop,1);
    for (unsigned i = 0; i < sizeof props / sizeof props[0]; ++i) {
        const struct mesh *mesh = &c->meshes[props[i].mesh];
        if (!mesh->vao) continue;
        float model[16];
        build_model_matrix(model,props[i].x,props[i].y,props[i].z,props[i].yaw,props[i].sx,props[i].sy,props[i].sz);
        glUniformMatrix4fv(model_field,1,GL_FALSE,model);
        glUniform3fv(tint,1,i >= 1 && i <= 3 && i > active_candles ? unlit_candle : props[i].tint);
        glUniform1i(flags,0);
        GLuint texture = props[i].texture ? c->ui_chrome[props[i].texture] : 0;
        glBindTexture(GL_TEXTURE_2D,texture ? texture : c->white);
        glBindVertexArray(mesh->vao);
        glDrawElements(GL_TRIANGLES,mesh->count,GL_UNSIGNED_SHORT,0);
    }
    glUniform1i(use_model,0);
}

static void scene3d(rfx_render_ctx_t *c,const rfx_render_state_t *s,float aspect,float time_sec,bool duel,
                    uint8_t active_candles)
{
    c->ui_state_valid = false;
    unsigned id=(unsigned)s->scene_mode-(unsigned)RFX_SCENE_BAR3D;
    struct mesh *m=&c->meshes[id];
    const bool layout = id == 0 && c->bar_layout.uploaded_batches > 0;
    if (!layout && !m->vao) return;
    const bool shadows = layout && c->bar_shadow_volume &&
        (duel ? c->bar_layout.lighting : !s->prologue_light);
    const bool show_passage = layout && !duel && !s->prologue_light &&
        c->bar_search_passage.uploaded_batches;
    const bool mobile_passage = !show_passage || c->bar_search_passage.mobile;
    GLuint bar = !duel && shadows && c->bar_layout.mobile && c->bar_layout.lighting &&
        mobile_passage && c->free_mobile_bar ? c->free_mobile_bar : c->bar;
    const struct bar_uniforms *u = bar == c->bar ? &c->bar_u : &c->free_mobile_bar_u;
    if (!duel && id == 1 && c->bar_restroom) {
        bar = c->bar_restroom;
        u = &c->bar_restroom_u;
    }
    float mvp[16];
    if (duel) {
        const struct duel_view *view = &c->duel;
        view_projection(mvp, view->eye, view->yaw, view->pitch,
                        1.0f / tanf(view->fov * 0.00872664626f), aspect);
    } else {
        room_projection(c,mvp,s,aspect);
    }
    glEnable(GL_DEPTH_TEST); glDisable(GL_BLEND);
    if (!duel && shadows && !c->bar_layout.mobile && c->bar_layout.lighting && !s->prologue_light &&
        c->bar_lit_opaque && c->bar_lit_masked &&
        (!show_passage || (!c->bar_search_passage.mobile && c->bar_search_passage.lighting))) {
        draw_free_lit_geometry(c, s, mvp, shadows, show_passage);
        return;
    }
    if (bar == c->free_mobile_bar && c->free_mobile_opaque && (!show_passage || c->bar_search_passage.lighting)) {
        const GLuint programs[] = {c->free_mobile_opaque, c->free_mobile_bar};
        for (unsigned i = 0; i < 2; ++i) {
            GLuint program = programs[i];
            const struct bar_uniforms *u = i == 0 ? &c->free_mobile_opaque_u : &c->free_mobile_bar_u;
            glUseProgram(program);
            glUniformMatrix4fv(u->mvp, 1, GL_FALSE, mvp);
            glUniform2f(u->fog_range, .985f, 1.0f);
            set_room_fog(c, s, &u->fog, true);
            set_bar_lighting(c, s, u, 1, shadows, false);
        }
        float planes[6][4];
        bar_view_planes(planes, mvp);
        GLuint active = c->free_mobile_bar;
        const struct bar_geometry *geometries[] = {&c->bar_layout, &c->bar_search_passage};
        draw_free_mobile_geometry(c, geometries, show_passage ? 2u : 1u, mvp, planes, &active);
        return;
    }
    glUseProgram(bar);
    GLint duel_fg_z = u->duel_fg_z;
    if (duel_fg_z >= 0)
        glUniform1f(duel_fg_z, duel && c->duel_fg_pass ? -2.05f : -1000.0f);
    glUniform1i(u->duel_spot_count,0);
    glUniformMatrix4fv(u->mvp,1,GL_FALSE,mvp);
    glUniform1f(u->time,time_sec);
    glUniform1i(u->room_id,(GLint)id);
    const bool restroom = id == 1;
    GLuint walls = restroom ? c->ui_chrome[65] : 0;
    GLuint tiles = restroom ? c->ui_chrome[66] : 0;
    glUniform1i(u->use_model,0);
    glUniform1i(u->has_restroom_tex,walls || tiles);
    if (restroom) {
        glUniform3f(u->view_eye, s->cam_pos[0],
                    s->cam_pos[1] + (c->bar_navigation ? c->bar_eye_height : 1.45f), s->cam_pos[2]);
        glUniform1i(u->restroom_candles,active_candles < 3 ? active_candles : 3);
        glUniform1i(u->restroom_tiles,6);
        glActiveTexture(GL_TEXTURE6);
        glBindTexture(GL_TEXTURE_2D,tiles ? tiles : walls ? walls : c->white);
    }
    glUniform2f(u->fog_range,layout ? 0.985f : 0.97f,1.0f);
    set_room_fog(c,s,&u->fog,layout && !duel);
    glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D,walls ? walls : tiles ? tiles : c->white);
    glUniform1i(u->tex_diff,0);
    glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D,c->textures[0] ? c->textures[0] : c->white); glUniform1i(u->tex_lm,1);
    glUniform1i(u->material_flags,0);
    glUniform1i(u->shaft_part, 0);
    const bool prologue_spot = layout && s->prologue_light == 1 && c->spotlight.present;
    glUniform1i(u->use_prologue_spot, prologue_spot);
    if (prologue_spot) {
        const float *p = c->spotlight.params;
        glUniform3fv(u->spot_position, 1, p);
        glUniform3fv(u->spot_color, 1, p + 3);
        glUniform3fv(u->spot_cone, 1, p + 6);
    }
    const int bar_look = duel ? (c->bar_layout.lighting ? 1 : 0) :
        shadows ? 1 : layout && c->prologue_light && s->prologue_light == 1 ? 2 : 0;
    set_bar_lighting(c, s, u, bar_look, shadows, duel);
    GLint is_prop = u->is_prop;
    if (layout) {
        glUniform1i(is_prop, 1);
        float planes[6][4];
        bar_view_planes(planes, mvp);
        bool show_entry = !duel && s->prologue_light == 1 && c->bar_entry.uploaded_batches;
        enum bar_surface_mode surface = !duel && s->prologue_light == 1 && c->bar_layout.surface_normals ?
            SURFACE_SPARSE : SURFACE_NONE;
        draw_bar_geometry(u,&c->bar_layout,c->prologue_light ? s->prologue_light : 0,show_entry,surface,planes);
        if (show_passage)
            draw_bar_geometry(u,&c->bar_search_passage,0,false,SURFACE_NONE,planes);
        if (show_entry) {
            if (c->bar_entry.surface_normals)
                glUniform3f(u->view_eye,s->cam_pos[0],
                            s->cam_pos[1] + (c->bar_navigation ? c->bar_eye_height : 1.45f),s->cam_pos[2]);
            draw_bar_geometry(u,&c->bar_entry,0,false,
                              c->bar_entry.surface_normals ? SURFACE_ENTRY : SURFACE_NONE,planes);
        }
        if (duel && c->duel_fg_pass && duel_fg_z >= 0) glUniform1f(duel_fg_z, -1000.0f);
        return;
    }
    glUniform1i(u->mobile_layout,0);
    glUniform1i(u->bar_lighting,0);
    glUniform1i(u->prologue_light,0);
    glUniform1i(u->hide_entry_overlap,0);
    glUniform1i(u->entry_detail,0);
    glUniform3f(u->material_tint, 1.0f, 1.0f, 1.0f);
    glUniform1i(is_prop, 0);
    if (restroom) {
        float room_model[16];
        build_model_matrix(room_model, 0, 0, 0, 0, 0.50f, 1.18f, 0.66f);
        glUniform1i(u->use_model, 1);
        glUniformMatrix4fv(u->model, 1, GL_FALSE, room_model);
    }
    glBindVertexArray(m->vao); glDrawElements(GL_TRIANGLES,m->count,GL_UNSIGNED_SHORT,0);
    glActiveTexture(GL_TEXTURE0);
    if (restroom) draw_restroom_props(c,u,active_candles);
    if (id != 0) return;

    glUniform1i(is_prop, 1);
    for (unsigned i = 0; i < BAR_PROP_COUNT; ++i) {
        const struct mesh *prop = &c->meshes[BAR_PROP_MESH + i];
        GLuint texture = c->textures[BAR_PROP_TEXTURE + i];
        if (!prop->vao || !texture) continue;
        glBindTexture(GL_TEXTURE_2D, texture);
        glBindVertexArray(prop->vao);
        glDrawElements(GL_TRIANGLES, prop->count, GL_UNSIGNED_SHORT, 0);
    }
}
static void draw_bar_bloom(rfx_render_ctx_t *c, const rfx_render_state_t *s, float aspect,
                          const GLint viewport[4]);
static void draw_bar_flames_mvp(rfx_render_ctx_t *c, const rfx_render_state_t *s,
                               const float room[16], float time);
static bool bind_bar_framebuffer(rfx_render_ctx_t *c, struct bar_framebuffer *target, GLint width, GLint height,
                                 GLenum color_fmt, GLenum depth_fmt, GLint samples, bool use_tex_color);
#if !defined(RFX_BACKEND_KMSDRM)
static void soften_duel_backdrop(rfx_render_ctx_t *c, GLuint texture);
#endif

static void draw_scene3d(rfx_render_ctx_t *c, const rfx_render_state_t *s, float aspect, float time_sec,
                         bool duel, uint8_t active_candles, struct bar_framebuffer *msaa)
{
#if !defined(RFX_BACKEND_KMSDRM)
    const GLuint draw = c->cur_draw_fbo, read = c->cur_read_fbo;
    if (msaa && msaa->samples >= 0 && c->max_msaa_samples >= 4 &&
        (draw || !c->default_samples)) {
        const GLint *vp = c->cur_viewport;
        const GLint right = vp[0] + vp[2], top = vp[1] + vp[3];
        // GLES MSAA resolves require the same rectangle coordinates on both FBOs.
        const GLenum color_fmt = !draw && c->is_gles && !c->default_alpha_bits ? GL_RGB8 : GL_RGBA8;
        const GLenum depth_fmt = duel || (draw && draw == c->post_fx_fbo) ? GL_DEPTH_COMPONENT24 :
            draw == c->scene_target.fbo && draw ? c->scene_target.depth_fmt :
            draw == c->bar_cache.target.fbo && draw ? c->bar_cache.target.depth_fmt :
            c->default_depth_bits == 16 ? GL_DEPTH_COMPONENT16 : GL_DEPTH_COMPONENT24;
        const bool resolve_depth = !duel || c->duel_fg_pass;
        const bool write_hint_ids = c->soul_hints_active && !duel;
        bool ready = bind_bar_framebuffer(c, msaa, right, top, color_fmt, depth_fmt, c->max_msaa_samples, false);
        bool depth_ready = false;
        if (ready) {
            c->cur_draw_fbo = c->cur_read_fbo = msaa->fbo;
            glDepthMask(GL_TRUE);
            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
            // Leave uncovered pixels at the clear alpha after the single-sample ID pass.
            if (write_hint_ids) glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_FALSE);
            scene3d(c, s, aspect, time_sec, duel, active_candles);
            if (write_hint_ids) glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
            rfx_bind_framebuffer(c, GL_DRAW_FRAMEBUFFER, draw);
            if (msaa->blit_draw_fbo != draw) {
                msaa->blit_draw_fbo = draw;
                msaa->blit_checked = msaa->depth_blit_checked = false;
            }
            const bool blit_depth = resolve_depth && (!msaa->depth_blit_checked || msaa->depth_blit_ready);
            const GLbitfield mask = GL_COLOR_BUFFER_BIT | (blit_depth ? GL_DEPTH_BUFFER_BIT : 0);
            glBlitFramebuffer(vp[0], vp[1], right, top, vp[0], vp[1], right, top, mask, GL_NEAREST);
            if (!msaa->blit_checked || (blit_depth && !msaa->depth_blit_checked)) {
                ready = glGetError() == GL_NO_ERROR;
                if (blit_depth) {
                    msaa->depth_blit_checked = true;
                    msaa->depth_blit_ready = ready;
                    if (!ready) {
                        // Keep the color resolve when the destination rejects the depth resolve.
                        glBlitFramebuffer(vp[0], vp[1], right, top, vp[0], vp[1], right, top,
                                          GL_COLOR_BUFFER_BIT, GL_NEAREST);
                        ready = glGetError() == GL_NO_ERROR;
                    }
                }
                msaa->blit_checked = ready;
            } else {
                ready = true;
            }
            depth_ready = blit_depth && msaa->depth_blit_ready;
            rfx_invalidate_fbo(GL_READ_FRAMEBUFFER, resolve_depth ? 2 : 1,
                               resolve_depth ? (const GLenum[]){GL_COLOR_ATTACHMENT0, GL_DEPTH_ATTACHMENT} :
                                               (const GLenum[]){GL_COLOR_ATTACHMENT0});
        } else {
            rfx_bind_framebuffer(c, GL_DRAW_FRAMEBUFFER, draw);
        }
        rfx_bind_framebuffer(c, GL_READ_FRAMEBUFFER, read);
        if (ready) {
            if (resolve_depth && !depth_ready) {
                // Sprites still need scene depth when the destination depth format differs.
                glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
                scene3d(c, s, aspect, time_sec, duel, active_candles);
                glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
            }
            if (write_hint_ids) {
                glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_TRUE);
                glDepthFunc(GL_LEQUAL);
                glDepthMask(GL_FALSE);
                scene3d(c, s, aspect, time_sec, duel, active_candles);
                glDepthFunc(GL_LESS);
                glDepthMask(GL_TRUE);
                glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
            }
            return;
        }
        release_bar_framebuffer(c, msaa);
        msaa->samples = -1;
    }
#else
    (void)msaa;
#endif
    scene3d(c, s, aspect, time_sec, duel, active_candles);
}

static const struct {
    unsigned width;
    const char *label;
} render_resolutions[] = {
    [RFX_RES_NATIVE] = {0, "NATIVE"},
    [RFX_RES_720P] = {1280, "1280 x 720"},
    [RFX_RES_540P] = {960, "960 x 540"},
    [RFX_RES_360P] = {640, "640 x 360"},
    [RFX_RES_216P] = {384, "384 x 216"},
};

static enum rfx_render_resolution selected_resolution(const rfx_game_menu_state_t *menu)
{
    return menu && menu->render_resolution <= RFX_RES_216P ? menu->render_resolution : RFX_RES_NATIVE;
}


static void render_duel_tex(rfx_render_ctx_t *c, const struct duel_view *dv, bool fg_only,
                            int width, int height, GLuint *out_tex, struct bar_framebuffer *msaa)
{
    GLuint texture = 0;
    glGenTextures(1,&texture);
    glActiveTexture(GL_TEXTURE0);
    texture_setup(GL_TEXTURE_2D,texture,GL_LINEAR);
    glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,width,height,0,GL_RGBA,GL_UNSIGNED_BYTE,NULL);
    glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,texture,0);
    if (glGetError() == GL_NO_ERROR && texture &&
        glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE) {
        const rfx_render_state_t view = {.scene_mode = RFX_SCENE_BAR3D};
        const struct duel_view orig = c->duel;
        const float aspect = (float)width / height;
        const bool soul_hints = c->soul_hints_active;
        c->duel = *dv;
        c->soul_hints_active = false;
        c->duel_fg_pass = fg_only;
        if (fg_only) glClearColor(0,0,0,0);
        else glClearColor(.01f,.005f,.01f,1);
        glColorMask(GL_TRUE,GL_TRUE,GL_TRUE,GL_TRUE);
        glDepthMask(GL_TRUE);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        draw_scene3d(c, &view, aspect, 0, true, 0, msaa);
        c->duel_fg_pass = false;
        const bool scene_ok = glGetError() == GL_NO_ERROR;
        if (fg_only) {
            float mvp[16];
            view_projection(mvp,dv->eye,dv->yaw,dv->pitch,1.0f / tanf(dv->fov * 0.00872664626f),aspect);
            draw_bar_flames_mvp(c,&view,mvp,.4f);
        } else if (scene_ok && c->bloom.program && c->bloom_enabled) {
            draw_bar_bloom(c,&view,aspect,(const GLint[4]){0,0,width,height});
        }
#if !defined(RFX_BACKEND_KMSDRM)
        if (!fg_only && scene_ok && c->bloom.program) soften_duel_backdrop(c, texture);
#endif
        glColorMask(GL_TRUE,GL_TRUE,GL_TRUE,GL_TRUE);
        glDisable(GL_BLEND);
        c->soul_hints_active = soul_hints;
        c->duel = orig;
        if (glGetError() == GL_NO_ERROR && scene_ok) *out_tex = texture;
    }
    if (!*out_tex) glDeleteTextures(1,&texture);
}

static bool project_duel_fg_box(const float mvp[16], const float min[3], const float max[3],
                                float bounds[4])
{
    for (unsigned i = 0; i < 8; ++i) {
        const float x = i & 1u ? max[0] : min[0];
        const float y = i & 2u ? max[1] : min[1];
        const float z = i & 4u ? max[2] : min[2];
        const float w = mvp[3] * x + mvp[7] * y + mvp[11] * z + mvp[15];
        if (w <= 0.1f) return false;
        for (unsigned axis = 0; axis < 2; ++axis) {
            const float uv = 0.5f + 0.5f * ((mvp[axis] * x + mvp[axis + 4] * y +
                                            mvp[axis + 8] * z + mvp[axis + 12]) / w);
            bounds[axis] = fminf(bounds[axis], uv);
            bounds[axis + 2] = fmaxf(bounds[axis + 2], uv);
        }
    }
    return true;
}

static void project_duel_fg(const rfx_render_ctx_t *c, const struct duel_view *view,
                            int width, int height, float out[4])
{
    float mvp[16];
    view_projection(mvp, view->eye, view->yaw, view->pitch,
                    1.0f / tanf(view->fov * 0.00872664626f), (float)width / height);
    float bounds[4] = {INFINITY, INFINITY, -INFINITY, -INFINITY};
    memcpy(out, (const float[4]){0.0f, 0.0f, 1.0f, 1.0f}, sizeof bounds);
    for (unsigned i = 0; i < c->bar_layout.uploaded_batches; ++i) {
        const struct bar_batch *batch = &c->bar_layout.batches[i];
        const float min[3] = {fmaxf(batch->bounds_min[0], -2.35f), batch->bounds_min[1],
                              fmaxf(batch->bounds_min[2], -2.05f)};
        const float max[3] = {fminf(batch->bounds_max[0], 2.35f), fminf(batch->bounds_max[1], 1.68f),
                              batch->bounds_max[2]};
        if (min[0] > max[0] || min[1] > max[1] || min[2] > max[2]) continue;
        if (!project_duel_fg_box(mvp, min, max, bounds)) return;
    }
    for (unsigned i = 0; i < c->flames.count; ++i) {
        const float *origin = c->flames.item[i].origin;
        if (origin[2] < -2.05f) continue;
        const float min[3] = {origin[0] - 0.25f, origin[1] - 0.25f, origin[2] - 0.25f};
        const float max[3] = {origin[0] + 0.25f, origin[1] + 0.25f, origin[2] + 0.25f};
        if (!project_duel_fg_box(mvp, min, max, bounds)) return;
    }
    if (bounds[0] > bounds[2]) return;
    const float pad[2] = {4.0f / width, 4.0f / height};
    for (unsigned axis = 0; axis < 2; ++axis) {
        out[axis] = fminf(1.0f, fmaxf(0.0f, bounds[axis] - pad[axis]));
        out[axis + 2] = fminf(1.0f, fmaxf(0.0f, bounds[axis + 2] + pad[axis]));
    }
}

static bool bake_duel_pair(rfx_render_ctx_t *c, const struct duel_view *view,
                           int width, int height, GLuint *bg, GLuint *fg, unsigned slot)
{
    GLuint draw = c->cur_draw_fbo, read = c->cur_read_fbo;
    GLint renderbuffer, viewport[4];
    memcpy(viewport, c->cur_viewport, sizeof viewport);
    glGetIntegerv(GL_RENDERBUFFER_BINDING,&renderbuffer);
    GLuint fbo = 0, depth = 0;
    glGenFramebuffers(1,&fbo);
    glGenRenderbuffers(1,&depth);
    if (fbo && depth) {
        rfx_bind_framebuffer(c, GL_FRAMEBUFFER, fbo);
        rfx_viewport(c, 0, 0, width, height);
        glBindRenderbuffer(GL_RENDERBUFFER,depth);
        const GLenum depth_fmt = c->max_msaa_samples >= 4 ? GL_DEPTH_COMPONENT24 : GL_DEPTH_COMPONENT16;
        glRenderbufferStorage(GL_RENDERBUFFER,depth_fmt,width,height);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER,GL_DEPTH_ATTACHMENT,GL_RENDERBUFFER,depth);
        struct bar_framebuffer msaa = {0};
        render_duel_tex(c,view,false,width,height,bg,&msaa);
        if (*bg) render_duel_tex(c,view,true,width,height,fg,&msaa);
        release_bar_framebuffer(c, &msaa);
    }
    rfx_bind_framebuffer(c, GL_DRAW_FRAMEBUFFER, (GLuint)draw);
    rfx_bind_framebuffer(c, GL_READ_FRAMEBUFFER, (GLuint)read);
    glBindRenderbuffer(GL_RENDERBUFFER,(GLuint)renderbuffer);
    rfx_viewport(c, viewport[0], viewport[1], viewport[2], viewport[3]);
    rfx_forget_framebuffer(c, fbo);
    glDeleteFramebuffers(1,&fbo);
    glDeleteRenderbuffers(1,&depth);
    if (*bg && *fg) {
        project_duel_fg(c, view, width, height, c->duel_fg_scissor[slot]);
        return true;
    }
    glDeleteTextures(1,bg);
    glDeleteTextures(1,fg);
    *bg = *fg = 0;
    fprintf(stderr,"render: duel backdrop cache incomplete\n");
    return false;
}

static void cache_duel_backdrop(rfx_render_ctx_t *c, uint8_t match_phase, const rfx_game_menu_state_t *menu, bool prewarm_one)
{
    enum { EYE_FAILED = 1, TABLE_FAILED = 2, PICK_FAILED = 4 };
#if defined(RFX_BACKEND_KMSDRM)
    (void)menu;
    const int w = 1280;
#else
    const enum rfx_render_resolution resolution = selected_resolution(menu);
    int w = (int)render_resolutions[resolution].width;
    if (resolution == RFX_RES_NATIVE && c->cur_viewport[2] > 0)
        w = c->cur_viewport[2] > 2560 ? 2560 : c->cur_viewport[2];
    else if (w < 1280)
        w = 1280;
#endif
    const int h = w * 9 / 16;
    if (h <= 0) return;
    if (c->duel_tex_w != w || c->duel_tex_h != h || c->duel_tex_bloom != c->bloom_enabled) {
        GLuint *textures[] = {&c->duel_backdrop, &c->duel_table_backdrop, &c->duel_pick_backdrop,
                              &c->duel_fg_table, &c->duel_table_fg, &c->duel_pick_fg};
        for (unsigned i = 0; i < sizeof textures / sizeof textures[0]; ++i) {
            if (*textures[i]) glDeleteTextures(1, textures[i]);
            *textures[i] = 0;
        }
        for (unsigned i = 0; i < 3; ++i)
            memcpy(c->duel_fg_scissor[i], (const float[4]){0.0f, 0.0f, 1.0f, 1.0f},
                   sizeof c->duel_fg_scissor[i]);
        c->duel_lineup_backdrop = 0;
        c->duel_cache_failed = 0;
        c->duel_tex_w = w; c->duel_tex_h = h; c->duel_tex_bloom = c->bloom_enabled;
    }
    if (c->duel.fov < 35.0f || !c->bar_layout.uploaded_batches) return;
    if (!c->duel_backdrop && !(c->duel_cache_failed & EYE_FAILED)) {
        struct duel_view eye_level = c->duel;
        eye_level.pitch -= 0.055f;
        eye_level.fov = 68.0f;
        if (!bake_duel_pair(c,&eye_level,w,h,&c->duel_backdrop,&c->duel_fg_table,0))
            c->duel_cache_failed |= EYE_FAILED;
        c->duel_lineup_backdrop = c->duel_backdrop;
        if (prewarm_one) return;
    }
    if ((prewarm_one || match_phase == RFX_PHASE_PREP_CARDS) && !c->duel_table_backdrop &&
        !(c->duel_cache_failed & TABLE_FAILED)) {
        struct duel_view table = c->duel;
        table.eye[1] += 0.04f;
        table.eye[2] -= 0.14f;
        table.pitch -= 0.373f;
        table.fov = 56.0f;
        if (!bake_duel_pair(c,&table,w,h,&c->duel_table_backdrop,&c->duel_table_fg,1))
            c->duel_cache_failed |= TABLE_FAILED;
        if (prewarm_one) return;
    }
    if ((prewarm_one || match_phase == RFX_PHASE_GLASS_PICK) && !c->duel_pick_backdrop &&
        !(c->duel_cache_failed & PICK_FAILED)) {
        struct duel_view pick = c->duel;
        pick.eye[1] += 0.02f;
        pick.eye[2] -= 0.06f;
        pick.pitch -= 0.180f;
        pick.fov = 66.0f;
        if (!bake_duel_pair(c,&pick,w,h,&c->duel_pick_backdrop,&c->duel_pick_fg,2))
            c->duel_cache_failed |= PICK_FAILED;
    }
}

void rfx_render_release_video(rfx_render_ctx_t *c)
{
    if (c) c->duel_video_hold = false;
#if defined(__linux__)
    if (!c) return;
    c->oes_bound_image = EGL_NO_IMAGE_KHR;
    c->oes_bound_serial = 0;
    if (c->held_vaapi_image != EGL_NO_IMAGE_KHR && c->destroy_image) {
        c->destroy_image(c->egl, c->held_vaapi_image);
        c->held_vaapi_image = EGL_NO_IMAGE_KHR;
        c->held_vaapi_serial = 0;
        c->held_vaapi_fd = -1;
    }
#else
    (void)c;
#endif
}

#if defined(__linux__)
static EGLImageKHR video_image(rfx_render_ctx_t *c, const rfx_video_frame_t *f, bool *created)
{
    *created = false;
    for (unsigned i = 0; i < OES_IMAGE_CACHE_SLOTS; ++i) {
        const struct oes_image *slot = &c->oes_cache[i];
        if (f->dmabuf_epoch != 0 && slot->dmabuf_epoch == f->dmabuf_epoch &&
            slot->fd == f->dmabuf_fd && slot->image != EGL_NO_IMAGE_KHR &&
            slot->width == f->width && slot->height == f->height &&
            slot->stride_y == f->stride_y && slot->stride_uv == f->stride_uv &&
            slot->offset_uv == f->offset_uv)
            return slot->image;
    }
    const EGLint attrs[] = {
        EGL_WIDTH,(EGLint)f->width,EGL_HEIGHT,(EGLint)f->height,
        EGL_LINUX_DRM_FOURCC_EXT,0x3231564E, // DRM_FORMAT_NV12
        EGL_DMA_BUF_PLANE0_FD_EXT,f->dmabuf_fd,
        EGL_DMA_BUF_PLANE0_OFFSET_EXT,0,
        EGL_DMA_BUF_PLANE0_PITCH_EXT,(EGLint)f->stride_y,
        EGL_DMA_BUF_PLANE1_FD_EXT,f->dmabuf_fd,
        EGL_DMA_BUF_PLANE1_OFFSET_EXT,(EGLint)f->offset_uv,
        EGL_DMA_BUF_PLANE1_PITCH_EXT,(EGLint)f->stride_uv,
        EGL_YUV_COLOR_SPACE_HINT_EXT,EGL_ITU_REC709_EXT,EGL_NONE
    };
    EGLImageKHR image = c->create_image(c->egl,EGL_NO_CONTEXT,EGL_LINUX_DMA_BUF_EXT,NULL,attrs);
    *created = image != EGL_NO_IMAGE_KHR;
    if (!f->dmabuf_epoch) return image;
    struct oes_image *slot = &c->oes_cache[c->oes_cache_next];
    c->oes_cache_next = (c->oes_cache_next + 1) % OES_IMAGE_CACHE_SLOTS;
    if (slot->image != EGL_NO_IMAGE_KHR) c->destroy_image(c->egl,slot->image);
    c->oes_bound_image = EGL_NO_IMAGE_KHR;
    c->oes_bound_serial = 0;
    *slot = (struct oes_image){.fd = image != EGL_NO_IMAGE_KHR ? f->dmabuf_fd : -1,
        .dmabuf_epoch = f->dmabuf_epoch,
        .width = f->width, .height = f->height, .stride_y = f->stride_y, .stride_uv = f->stride_uv,
        .offset_uv = f->offset_uv, .image = image};
    return image;
}
#endif

static void upload_video_plane(GLenum internal, GLenum format, uint32_t width, uint32_t height,
                               uint32_t row_length, const uint8_t *data, bool resize)
{
    glPixelStorei(GL_UNPACK_ROW_LENGTH, width != row_length ? (GLint)row_length : 0);
    if (resize)
        glTexImage2D(GL_TEXTURE_2D,0,(GLint)internal,(GLsizei)width,(GLsizei)height,0,format,GL_UNSIGNED_BYTE,data);
    else
        glTexSubImage2D(GL_TEXTURE_2D,0,0,0,(GLsizei)width,(GLsizei)height,format,GL_UNSIGNED_BYTE,data);
}

static void video_pass(rfx_render_ctx_t *c,const rfx_render_state_t *s,
                       const rfx_video_frame_t *f, float time_sec, bool use_drunk_profiles,
                       const float *placement, float foreground_scale, float off_x, float off_y,
                       bool plain, bool keyed_overlay, int story_stage,
                       GLuint custom_backdrop, bool backdrop_only, bool mosaic_off)
{
    c->ui_state_valid = false;
    const bool scissor = keyed_overlay && !placement && !backdrop_only && foreground_scale > 0.0f;
    GLuint p = backdrop_only ? c->video : c->video_nv12;
    const struct video_uniforms *u = backdrop_only ? &c->video_u : &c->video_nv12_u;
    if (backdrop_only) goto video_setup;
    const bool valid = f && f->valid;
#if defined(__linux__)
    const bool dmabuf = valid && f->is_dmabuf;
    EGLImageKHR image = EGL_NO_IMAGE_KHR;
#else
    const bool dmabuf = false;
#endif
    const bool duel_hold = !valid && s->scene_mode == RFX_SCENE_TABLETOP &&
                           s->active_video.reel_id != 0 && c->duel_video_hold;
    if (!valid && (!c->has_sw_video || duel_hold)) {
#if defined(__linux__)
        if (c->held_vaapi_image != EGL_NO_IMAGE_KHR && c->external) {
            p = c->external;
            u = &c->external_u;
            glActiveTexture(GL_TEXTURE0);
            glBindTexture(GL_TEXTURE_EXTERNAL_OES, c->oes_tex);
            goto video_setup;
        }
#endif
        if (!c->has_sw_video) return;
    }
    if (valid && (!f->width || !f->height ||
        f->width > INT_MAX || f->height > INT_MAX || f->stride_y < f->width ||
        f->stride_uv < ((f->width + 1u) / 2u) * (f->is_yuv420p && !dmabuf ? 1u : 2u) ||
        f->stride_y > INT_MAX || f->stride_uv > INT_MAX))
        return;

    glActiveTexture(GL_TEXTURE0);
#if defined(__linux__)
    if (dmabuf) {
        p = c->external;
        u = &c->external_u;
        if (!p || f->dmabuf_fd < 0 || f->offset_uv > INT_MAX) return;
        bool created = false;
        bool held = f->serial && c->held_vaapi_image != EGL_NO_IMAGE_KHR &&
                    c->held_vaapi_serial == f->serial && c->held_vaapi_fd == f->dmabuf_fd;
        bool same_bound = f->serial && c->oes_bound_image != EGL_NO_IMAGE_KHR &&
                          c->oes_bound_serial == f->serial;
        bool same_vaapi = !f->dmabuf_epoch && c->held_vaapi_image != EGL_NO_IMAGE_KHR &&
                    f->serial && c->held_vaapi_serial == f->serial && c->held_vaapi_fd == f->dmabuf_fd;
        if (held) image = c->held_vaapi_image;
        else if (same_bound) image = c->oes_bound_image;
        else {
            if (!f->dmabuf_epoch || c->held_vaapi_image != EGL_NO_IMAGE_KHR)
                rfx_render_release_video(c);
            image = video_image(c,f,&created);
        }
        if (image == EGL_NO_IMAGE_KHR) { c->dmabuf_import_failed = true; return; }
        glBindTexture(GL_TEXTURE_EXTERNAL_OES,c->oes_tex);
        if (!same_bound && (c->oes_bound_image != image || !f->serial || c->oes_bound_serial != f->serial)) {
            c->image_target(GL_TEXTURE_EXTERNAL_OES,image);
            c->oes_bound_image = image;
            c->oes_bound_serial = f->serial;
        }
        if (created && glGetError() != GL_NO_ERROR) {
            c->oes_bound_image = EGL_NO_IMAGE_KHR;
            c->oes_bound_serial = 0;
            c->dmabuf_import_failed = true;
            if (!f->dmabuf_epoch) c->destroy_image(c->egl,image);
            return;
        }
        if (!f->dmabuf_epoch && !same_vaapi) {
            c->held_vaapi_image = image;
            c->held_vaapi_serial = f->serial;
            c->held_vaapi_fd = f->dmabuf_fd;
        }
    } else
#endif
    {
        const bool planar = valid && f->is_yuv420p;
        const bool resize = valid && (c->video_w != f->width || c->video_h != f->height || c->video_planar != planar);
        const bool upload = valid && (!c->has_sw_video || resize || !f->serial ||
                                      c->video_w != f->width || c->video_h != f->height || c->video_planar != planar ||
                                      c->uploaded_video_serial != f->serial);
        const uint32_t uv_w = valid ? (f->width + 1u) / 2u : 0;
        const uint32_t uv_h = valid ? (f->height + 1u) / 2u : 0;
        if (upload && (!f->sw_y || !f->sw_uv || (!planar && (f->stride_uv & 1u)) ||
                       f->height > SIZE_MAX / f->stride_y || uv_h > SIZE_MAX / f->stride_uv ||
                       (planar && (!f->sw_v || f->stride_v < uv_w || f->stride_v > INT_MAX ||
                                   uv_h > SIZE_MAX / f->stride_v))))
            return;
        if (planar && !c->video_v_tex) {
            glGenTextures(1, &c->video_v_tex);
            texture_setup(GL_TEXTURE_2D, c->video_v_tex, GL_LINEAR);
        }
        bool pbo_uploaded = false;
        if (upload) {
            glPixelStorei(GL_UNPACK_ALIGNMENT,1);
#if defined(__linux__)
            const bool can_map = true;
#else
            const bool can_map = rfx_p_glMapBufferRange && rfx_p_glUnmapBuffer;
#endif
            size_t y_bytes = (size_t)f->width * f->height;
            size_t uv_row = (size_t)uv_w * (planar ? 1u : 2u);
            size_t uv_bytes = uv_row * uv_h;
            if (!resize && can_map && uv_bytes <= (SIZE_MAX - y_bytes) / (planar ? 2u : 1u)) {
                size_t total_bytes = y_bytes + uv_bytes * (planar ? 2u : 1u);
                if (total_bytes <= PTRDIFF_MAX) {
                    if (!c->video_pbo[0]) glGenBuffers(2, c->video_pbo);
                    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, c->video_pbo[c->video_pbo_idx]);
                    if (c->video_pbo_bytes[c->video_pbo_idx] != total_bytes) {
                        c->video_pbo_bytes[c->video_pbo_idx] = 0;
                        glBufferData(GL_PIXEL_UNPACK_BUFFER, (GLsizeiptr)total_bytes, NULL, GL_STREAM_DRAW);
                    }
                    uint8_t *dst = glMapBufferRange(GL_PIXEL_UNPACK_BUFFER, 0, (GLsizeiptr)total_bytes,
                                                    GL_MAP_WRITE_BIT | GL_MAP_INVALIDATE_BUFFER_BIT);
                    if (dst) {
                        c->video_pbo_bytes[c->video_pbo_idx] = total_bytes;
                        if (f->stride_y == f->width && f->stride_uv == uv_row &&
                            f->sw_uv == f->sw_y + y_bytes &&
                            (!planar || (f->stride_v == uv_row && f->sw_v == f->sw_uv + uv_bytes))) {
                            memcpy(dst, f->sw_y, total_bytes);
                        } else {
                            for (uint32_t y = 0; y < f->height; ++y)
                                memcpy(dst + (size_t)y * f->width, f->sw_y + (size_t)y * f->stride_y, f->width);
                            for (uint32_t y = 0; y < uv_h; ++y) {
                                memcpy(dst + y_bytes + (size_t)y * uv_row, f->sw_uv + (size_t)y * f->stride_uv, uv_row);
                                if (planar) memcpy(dst + y_bytes + uv_bytes + (size_t)y * uv_row,
                                                   f->sw_v + (size_t)y * f->stride_v, uv_row);
                            }
                        }
                        if (glUnmapBuffer(GL_PIXEL_UNPACK_BUFFER)) {
                            glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
                            glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, c->video_tex);
                            glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, f->width, f->height, GL_RED, GL_UNSIGNED_BYTE, (const void *)0);
                            glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D, c->video_uv_tex);
                            glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, uv_w, uv_h, planar ? GL_RED : GL_RG, GL_UNSIGNED_BYTE, (const void *)y_bytes);
                            if (planar) {
                                glActiveTexture(GL_TEXTURE4); glBindTexture(GL_TEXTURE_2D, c->video_v_tex);
                                glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, uv_w, uv_h, GL_RED, GL_UNSIGNED_BYTE, (const void *)(y_bytes + uv_bytes));
                            }
                            pbo_uploaded = true;
                        }
                    }
                    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
                    c->video_pbo_idx ^= 1u;
                }
            }
            if (!pbo_uploaded) {
                glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D,c->video_tex);
                upload_video_plane(GL_R8,GL_RED,f->width,f->height,f->stride_y,f->sw_y,resize);
                glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D,c->video_uv_tex);
                upload_video_plane(planar ? GL_R8 : GL_RG8, planar ? GL_RED : GL_RG,
                                   uv_w,uv_h,planar ? f->stride_uv : f->stride_uv / 2u,f->sw_uv,resize);
                if (planar) {
                    glActiveTexture(GL_TEXTURE4); glBindTexture(GL_TEXTURE_2D,c->video_v_tex);
                    upload_video_plane(GL_R8,GL_RED,uv_w,uv_h,f->stride_v,f->sw_v,resize);
                }
                c->uploaded_video_serial = f->serial;
            }
            c->video_w = f->width;
            c->video_h = f->height;
            c->video_planar = planar;
            c->uploaded_video_serial = f->serial;
            c->has_sw_video = true;
        }
        glPixelStorei(GL_UNPACK_ROW_LENGTH,0);
        glPixelStorei(GL_UNPACK_ALIGNMENT,4);
        glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D,c->video_tex);
        glActiveTexture(GL_TEXTURE1);
        glBindTexture(GL_TEXTURE_2D,c->video_uv_tex);
        glActiveTexture(GL_TEXTURE4);
        glBindTexture(GL_TEXTURE_2D,c->video_v_tex ? c->video_v_tex : c->white);
    }
    if (valid && s->scene_mode == RFX_SCENE_TABLETOP && s->active_video.reel_id != 0)
        c->duel_video_hold = true;
video_setup:
    if (backdrop_only && custom_backdrop && c->video_backdrop) {
        p = c->video_backdrop;
        u = &c->video_backdrop_u;
    }
    if (!backdrop_only && keyed_overlay && !placement && !plain) {
        if (p == c->video_nv12 && c->video_keyed_nv12) {
            p = c->video_keyed_nv12;
            u = &c->video_keyed_nv12_u;
        }
#if defined(__linux__)
        if (p == c->external && c->external_keyed) {
            p = c->external_keyed;
            u = &c->external_keyed_u;
        }
#endif
    }
    glUseProgram(p);
    glUniform1i(u->backdrop_only, backdrop_only);
    glUniform1i(u->mosaic_off, backdrop_only ? 0 : mosaic_off);
    glActiveTexture(GL_TEXTURE5);
    glBindTexture(GL_TEXTURE_2D, story_stage == 3 && c->ui_chrome[72] ? c->ui_chrome[72] : c->white);
    glUniform1i(u->has_stage_screen_tex, story_stage == 3 && c->ui_chrome[72] != 0);
    glUniform1i(u->stage_screen_tex, 5);
    glActiveTexture(GL_TEXTURE0);
    glUniform1f(u->sprite_alpha_clip, -1.0f);
    glUniform1i(u->fog.has_room_fog,0);
    glUniform1f(u->foreground_scale, foreground_scale);
    glUniform2f(u->foreground_offset,
                (!plain && !placement) ? off_x : 0.0f, (!plain && !placement) ? off_y : 0.0f);
    glUniform4f(u->video_uv_rect, 1, 1, 0, 0);
    glUniform1i(u->plain_video, plain);
    glUniform1i(u->keyed_overlay, keyed_overlay);
    glUniform1i(u->place_in_room, placement != NULL);
    if (placement) {
        glUniformMatrix4fv(u->world_quad, 1, GL_FALSE, placement);
        glEnable(GL_BLEND);
        glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
        glEnable(GL_DEPTH_TEST);
        glDepthMask(GL_FALSE);
    } else {
        if (keyed_overlay) {
            glEnable(GL_BLEND);
            glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
        } else {
            glDisable(GL_BLEND);
        }
        glDisable(GL_DEPTH_TEST);
    }
    glUniform1i(u->video,0);
    if ((p != c->video_nv12 && p != c->video_keyed_nv12) || backdrop_only) {
        glUniform1i(u->video_planar,0);
    } else {
        glUniform1i(u->video_uv,1);
        glUniform1i(u->video_v,4);
        glUniform1i(u->video_planar,c->video_planar ? 1 : 0);
    }
    GLuint bd = custom_backdrop ? custom_backdrop : c->duel_backdrop;
    const bool duel_backdrop = backdrop_only ? custom_backdrop != 0 : use_drunk_profiles && bd;
    glUniform1i(u->use_duel_backdrop,duel_backdrop);
    glUniform1i(u->duel_backdrop,2);
    if (duel_backdrop || backdrop_only) {
        glActiveTexture(GL_TEXTURE2);
        glBindTexture(GL_TEXTURE_2D,bd);
    }
    GLuint stage_tex = story_stage == 2 ? c->ui_chrome[70] : story_stage == 3 ? c->ui_chrome[71] :
                       story_stage >= 4 ? c->ui_chrome[73] : 0;
    glUniform1i(u->story_stage,story_stage);
    glUniform1i(u->has_stage_tex,stage_tex != 0);
    glUniform1i(u->stage_tex,3);
    glActiveTexture(GL_TEXTURE3);
    glBindTexture(GL_TEXTURE_2D,stage_tex ? stage_tex : c->white);
    glActiveTexture(GL_TEXTURE0);
    glUniform1f(u->drunk_pct,fminf(fmaxf(c->smooth_drunk_pct*100.0f,0.0f),100.0f));
    const struct drunk_profile *drunk = use_drunk_profiles ? active_drunk_profile(c, c->smooth_drunk_pct) : NULL;
    glUniform1i(u->use_backdrop_profile, drunk != NULL);
    if (drunk) {
        glUniform1f(u->backdrop_baseline_wave,c->drunk_profiles[0].wave[0]);
        glUniform4fv(u->backdrop_wave, 1, drunk->wave);
        glUniform4fv(u->backdrop_vignette, 1, drunk->vignette);
    }
    glUniform1f(u->rim_glow,s->rim_glow_warn);
    glUniform1f(u->time,time_sec);
    glBindVertexArray(c->screen_vao);
    if (scissor) {
        const float half = 0.5f * foreground_scale;
        const float x = 0.5f + off_x;
        const float v = 0.5f + off_y;
        const float bounds[4] = {x - half, 1.0f - (v + half), x + half, 1.0f - (v - half)};
        if (!begin_viewport_scissor(c->cur_viewport, bounds, 2)) return;
    }
    glDrawArrays(GL_TRIANGLE_STRIP,0,4);
    if (scissor) glDisable(GL_SCISSOR_TEST);
    if (placement) glDepthMask(GL_TRUE);
}

static void bar_actor(rfx_render_ctx_t *c, const rfx_render_state_t *s,
                      const rfx_video_frame_t *frame, float aspect, float time_sec)
{
    if (!frame || !frame->valid) return;
    // The movie plane stands behind the counter in the bar's local layout.
    const float world[16] = {1.42f, 0, 0, 0, 0, .8f, 0, 0, 0, 0, 1, 0, c->bar_navigation ? 0.0f : 1.9f, 1.58f, -3.30f, 1};
    float room[16], placement[16];
    room_projection(c, room, s, aspect);
    matrix_mul(placement, room, world);
    video_pass(c, s, frame, time_sec, false, placement, 1.0f, 0, 0, false, false, 0, 0, false, false);
}

static void draw_prologue_spotlight(rfx_render_ctx_t *c, const rfx_render_state_t *view)
{
    const struct prologue_spotlight *spot = &c->spotlight;
    if (!spot->present || view->prologue_light != 1) return;
    const float *p = spot->params;
    c->ui_state_valid = false;
    glUseProgram(c->bar);
    glEnable(GL_DEPTH_TEST);
    glEnable(GL_BLEND);
    glBlendFuncSeparate(GL_ONE, GL_ONE, GL_ZERO, GL_ONE);
    glDepthMask(GL_FALSE);
    glUniform1i(c->bar_u.prologue_light, 0);
    glUniform3f(c->bar_u.shaft_eye, view->cam_pos[0],
                view->cam_pos[1] + (c->bar_navigation ? c->bar_eye_height : 1.45f), view->cam_pos[2]);
    glUniform3fv(c->bar_u.shaft_lamp, 1, p + 15);
    glUniform4fv(c->bar_u.shaft_profile, 1, p + 9);
    glUniform2fv(c->bar_u.shaft_fades, 1, p + 13);
    const struct mesh *meshes[] = {&spot->cone, &spot->source};
    GLint part = c->bar_u.shaft_part;
    for (unsigned i = 0; i < 2; ++i) {
        glUniform1i(part, (GLint)i + 1);
        glBindVertexArray(meshes[i]->vao);
        glDrawElements(GL_TRIANGLES, meshes[i]->count, GL_UNSIGNED_SHORT, 0);
    }
    glDepthMask(GL_TRUE);
}

static void begin_room_sprites(rfx_render_ctx_t *c, const rfx_render_state_t *s,
                               GLuint texture, float alpha, const float *tint)
{
    c->ui_state_valid = false;
    const struct video_uniforms *u = &c->video_u;
    glUseProgram(c->video);
    glUniform1i(u->backdrop_only, 0);
    glUniform1i(u->story_stage, 0);
    glUniform1i(u->mosaic_off, 1);
    glUniform1i(u->has_stage_screen_tex, 0);
    glUniform1i(u->use_duel_backdrop, 0);
    glUniform1i(u->use_backdrop_profile, 0);
    glUniform1f(u->rim_glow, 0.0f);
    glUniform1i(u->place_in_room, GL_TRUE);
    glUniform1f(u->sprite_alpha_clip, alpha);
    glUniform1i(u->sprite_flame,0);
    set_room_fog(c,s,&u->fog,c->bar_layout.uploaded_batches > 0);
    const float white[3] = {1,1,1};
    glUniform3fv(u->sprite_tint, 1, tint ? tint : white);
    glUniform1f(u->foreground_scale, 1.0f);
    glUniform2f(u->foreground_offset, 0.0f, 0.0f);
    glUniform1i(u->plain_video, false);
    glUniform1i(u->keyed_overlay, false);
    glUniform1i(u->video, 0);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, texture);
    glEnable(GL_DEPTH_TEST);
    if (alpha == 0) {
        glEnable(GL_BLEND);
        glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ZERO, GL_ONE);
        glDepthMask(GL_FALSE);
    } else {
        glDisable(GL_BLEND);
    }
    glBindVertexArray(c->screen_vao);
}

static void room_sprite_quad(GLint placement_field, GLint world_field, GLint uv_field, const float room[16],
                             const float world[16], const float uv[4])
{
    float placement[16];
    matrix_mul(placement, room, world);
    glUniformMatrix4fv(placement_field, 1, GL_FALSE, placement);
    glUniformMatrix4fv(world_field, 1, GL_FALSE, world);
    glUniform4fv(uv_field, 1, uv);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
}

static void draw_sprite_actor(rfx_render_ctx_t *c, const rfx_render_state_t *s, float aspect,
                              const float world[16], GLuint texture, float alpha, const float uv[4],
                              const float *tint)
{
    float room[16];
    room_projection(c, room, s, aspect);
    begin_room_sprites(c,s,texture,alpha,tint);
    room_sprite_quad(c->video_u.world_quad,
                     c->video_u.sprite_world,
                     c->video_u.video_uv_rect, room, world, uv);
}

static void draw_bar_flames_mvp(rfx_render_ctx_t *c, const rfx_render_state_t *s,
                               const float room[16], float time)
{
    if (!c->flames.texture) return;
    float fps = c->flames.fps, ticks = (float)c->flames.ticks;
    float elapsed = fmodf(fmaxf(time,0), ticks / fps) * fps;
    unsigned order[32];
    float distance[32];
    for (unsigned i = 0; i < c->flames.count; ++i) {
        const float *center = c->flames.item[i].origin;
        distance[i] = room[3] * center[0] + room[7] * center[1] + room[11] * center[2] + room[15];
        unsigned j = i;
        while (j > 0 && distance[order[j-1]] < distance[i]) {
            order[j] = order[j-1];
            --j;
        }
        order[j] = i;
    }
    begin_room_sprites(c,s,c->flames.texture,0,NULL);
    GLint placement_field = c->video_u.world_quad;
    GLint world_field = c->video_u.sprite_world;
    GLint uv_field = c->video_u.video_uv_rect;
    const float tw = FLAME_COLUMNS * FLAME_TILE_W, th = (float)c->flames.height;
    const float halo_uv[4] = {1,1,0,0};
    glBindTexture(GL_TEXTURE_2D, c->white);
    glUniform1i(c->video_u.sprite_flame, 1);
    glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE, GL_ZERO, GL_ONE);
    for (unsigned i = 0; i < c->flames.count; ++i) {
        unsigned index = order[i];
        if (distance[index] < -.5f) continue;
        const float *origin = c->flames.item[index].origin;
        const float *right = c->flames.item[index].right, *up = c->flames.item[index].up;
        float tick = fmodf(elapsed + c->flames.item[index].phase,ticks);
        unsigned frame = 0;
        while (frame + 1 < c->flames.frames && tick >= c->flames.frame[frame].end) ++frame;
        const float *b = c->flames.frame[frame].bounds;
        const float hw = .5f * (b[2] - b[0]), hh = .5f * (b[3] - b[1]);
        const float halo_hw = hw * 2.6f, halo_hh = hh * 2.2f;
        const float halo[16] = {
            right[0]*halo_hw,right[1]*halo_hw,right[2]*halo_hw,0,
            up[0]*halo_hh,up[1]*halo_hh,up[2]*halo_hh,0, 0,0,1,0,
            origin[0],origin[1],origin[2],1,
        };
        const float flicker = 0.84f + 0.16f *
            (0.65f * sinf(time * 7.1f + (float)index * 2.3f) +
             0.35f * sinf(time * 13.7f + (float)index * 1.1f));
        const float glow = 0.16f * flicker;
        glUniform3f(c->video_u.sprite_tint, 0.95f * glow, 0.56f * glow, 0.24f * glow);
        room_sprite_quad(placement_field,world_field,uv_field,room,halo,halo_uv);
    }
    glBindTexture(GL_TEXTURE_2D, c->flames.texture);
    glUniform1i(c->video_u.sprite_flame, 0);
    glUniform3f(c->video_u.sprite_tint, 1.0f, 1.0f, 1.0f);
    glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ZERO, GL_ONE);
    for (unsigned i = 0; i < c->flames.count; ++i) {
        unsigned index = order[i];
        if (distance[index] < -.5f) continue;
        const float *origin = c->flames.item[index].origin;
        const float *right = c->flames.item[index].right, *up = c->flames.item[index].up;
        float tick = fmodf(elapsed + c->flames.item[index].phase,ticks);
        unsigned frame = 0;
        while (frame + 1 < c->flames.frames && tick >= c->flames.frame[frame].end) ++frame;
        const float *b = c->flames.frame[frame].bounds;
        const float cx = .5f * (b[0] + b[2]), cy = .5f * (b[1] + b[3]);
        const float hw = .5f * (b[2] - b[0]), hh = .5f * (b[3] - b[1]);
        const float world[16] = {
            right[0]*hw,right[1]*hw,right[2]*hw,0, up[0]*hh,up[1]*hh,up[2]*hh,0, 0,0,1,0,
            origin[0]+right[0]*cx+up[0]*cy, origin[1]+right[1]*cx+up[1]*cy, origin[2]+right[2]*cx+up[2]*cy,1,
        };
        const float uv[4] = {(FLAME_TILE_W - 5) / tw, (FLAME_TILE_H - 5) / th,
            (frame % FLAME_COLUMNS * FLAME_TILE_W + 2.5f) / tw,
            (frame / FLAME_COLUMNS * FLAME_TILE_H + 2.5f) / th};
        room_sprite_quad(placement_field,world_field,uv_field,room,world,uv);
    }
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
}

static void draw_bar_flames(rfx_render_ctx_t *c, const rfx_render_state_t *s, float aspect, float time)
{
    float room[16];
    room_projection(c, room, s, aspect);
    draw_bar_flames_mvp(c, s, room, time);
}

static void draw_restroom_flames(rfx_render_ctx_t *c, const rfx_render_state_t *s,
                                  float aspect, float time_sec, unsigned active_candles)
{
    float room[16];
    room_projection(c,room,s,aspect);
    const float crimson[] = {.66f,.035f,.19f};
    const float uv[] = {1,1,0,0};
    begin_room_sprites(c,s,c->white,0,crimson);
    GLint placement = c->video_u.world_quad;
    GLint world_field = c->video_u.sprite_world;
    GLint uv_field = c->video_u.video_uv_rect;
    GLint flame = c->video_u.sprite_flame;

    // The local right vector points along +Z, so the frame faces into the room.
    static const float frame[][5] = {
        { .54f,.98f,0,0,.15f},
        { .035f,.98f,-.54f,0,.55f},
        { .035f,.98f, .54f,0,.55f},
        { .54f,.035f,0,.94f,.55f},
        { .54f,.035f,0,-.94f,.55f},
    };
    glBlendFuncSeparate(GL_CONSTANT_ALPHA,GL_ONE_MINUS_CONSTANT_ALPHA,GL_ZERO,GL_ONE);
    for (unsigned i = 0; i < sizeof frame / sizeof frame[0]; ++i) {
        const float *f = frame[i];
        const float world[16] = {
            0,0,f[0],0, 0,f[1],0,0, -1,0,0,0, 1.98f,1.0f+f[3],1.0f+f[2],1,
        };
        glBlendColor(0,0,0,f[4]);
        room_sprite_quad(placement,world_field,uv_field,room,world,uv);
    }
    glBlendColor(0,0,0,0);
    glUniform1i(flame,1);
    GLint tint = c->video_u.sprite_tint;
    for (unsigned i = 0; i < active_candles && i < 3; ++i) {
        float phase = time_sec*13.f + i*2.7f;
        float flicker = sinf(phase)*.7f + sinf(phase*1.83f)*.3f;
        float x = ((int)i - 1)*.27f, y = i == 1 ? 2.68f : 2.56f, z = -2.50f;
        float yaw = atan2f(s->cam_pos[0]-x,s->cam_pos[2]-z);
        float hw = .085f + .009f*flicker, hh = .14f + .020f*flicker;
        const float right_x = cosf(yaw) * hw, right_z = -sinf(yaw) * hw;
        const float halo[16] = {
            right_x*2.8f,0,right_z*2.8f,0, 0,hh*2.4f,0,0, 0,0,1,0, x,y,z,1,
        };
        glBlendFunc(GL_SRC_ALPHA, GL_ONE);
        glUniform3f(tint,.98f,.62f,.28f);
        room_sprite_quad(placement,world_field,uv_field,room,halo,uv);

        const float world[16] = {
            right_x,0,right_z,0, 0,hh,0,0, 0,0,1,0, x,y,z,1,
        };
        glBlendFuncSeparate(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA,GL_ZERO,GL_ONE);
        glUniform3f(tint,.94f + .06f*flicker,.86f,.73f);
        room_sprite_quad(placement,world_field,uv_field,room,world,uv);
    }
    glUniform1i(flame,0);
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
}

static void draw_standing_actor(rfx_render_ctx_t *c, const rfx_render_state_t *s, float aspect, float beat_t)
{
    const struct standing_actor *actor = &c->standing;
    if (!actor->texture) return;

    // Keep the installed plane upright while it faces the player's camera.
    float dx = s->cam_pos[0] - actor->center[0], dz = s->cam_pos[2] - actor->center[2];
    float distance = hypotf(dx, dz);
    float ratio = distance > 0.0001f ? actor->half_width / distance : 0.0f;
    float right_x = ratio != 0.0f ? dz * ratio : actor->half_width;
    float bob = 0.022f * powf(fabsf(sinf(3.14159265f * beat_t * 2.0f)), 1.6f);
    const float world[16] = {
        right_x, 0, -dx * ratio, 0, 0, actor->half_height, 0, 0, 0, 0, 1, 0,
        actor->center[0], actor->center[1] + bob, actor->center[2], 1,
    };
    const float uv[] = {1, 1, 0, 0};
    draw_sprite_actor(c, s, aspect, world, actor->texture, actor->alpha_clip, uv, NULL);
}

static void draw_bar_rabbits(rfx_render_ctx_t *c,const rfx_render_state_t *s,
                             const rfx_hud_state_t *h,float aspect)
{
    if (!c->rabbits.texture || !h || !c->rabbits.mask) return;
    float room[16];
    room_projection(c, room, s, aspect);
    begin_room_sprites(c, s, c->rabbits.texture, 1.f / 3.f, NULL);
    const float white[3] = {1, 1, 1};
    for (unsigned i = 0; i < 8; ++i) {
        if (!(c->rabbits.mask & (1u << i))) continue;
        bool seen = (h->bunny_spots_mask & (1u << i)) != 0;
        const float *sprite = c->rabbits.sprite[seen];
        const float *center = c->rabbits.item[i].center;
        const float *tint = c->rabbits.item[i].tint;
        float dx = s->cam_pos[0] - center[0], dz = s->cam_pos[2] - center[2];
        float distance = hypotf(dx,dz);
        float right_x = distance > .001f ? sprite[0] * dz / distance : sprite[0];
        float right_z = distance > .001f ? -sprite[0] * dx / distance : 0;
        const float world[16] = {
            right_x,0,right_z,0, 0,sprite[1],0,0, 0,0,1,0,
            center[0],center[1],center[2],1,
        };
        const float uv[4] = {sprite[4],sprite[5],sprite[2],sprite[3]};
        glUniform3fv(c->video_u.sprite_tint, 1, seen ? white : tint);
        room_sprite_quad(c->video_u.world_quad, c->video_u.sprite_world,
                         c->video_u.video_uv_rect, room, world, uv);
    }
}

static GLuint soul_texture(const rfx_render_ctx_t *c, unsigned icon)
{
    return c->ghost_tex[icon][(c->ui_frame / 8u) % UI_GHOST_FRAMES];
}

static const float cursed_soul_tint[] = {.60f,.84f,1.f};

static void draw_soul_sprite(rfx_render_ctx_t *c, const rfx_render_state_t *s, float aspect,
                             unsigned icon, float x, float y, float z, const float *tint)
{
    GLuint texture = soul_texture(c, icon);
    if (!texture) return;

    const float half_size = .22f;
    float dx = s->cam_pos[0] - x, dz = s->cam_pos[2] - z;
    float distance = hypotf(dx,dz);
    float right_x = distance > .001f ? half_size * dz / distance : half_size;
    float right_z = distance > .001f ? -half_size * dx / distance : 0;
    const float world[16] = {
        right_x,0,right_z,0, 0,half_size,0,0, 0,0,1,0, x,y,z,1,
    };
    const float uv[] = {1,1,0,0};
    draw_sprite_actor(c,s,aspect,world,texture,0,uv,tint);
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
}

static void draw_bar_souls(rfx_render_ctx_t *c, const rfx_render_state_t *s,
                           float aspect, float time_sec)
{
    const unsigned spots = c->bar_soul.stat_spot_mask;
    if (s->scene_mode == RFX_SCENE_BAR3D) {
        const float gold[] = {1.f,.78f,.36f};
        if (spots & 1u)
            draw_soul_sprite(c,s,aspect,10,1.35f,1.55f + .08f*sinf(time_sec*2.2f),.85f,NULL);
        if (spots & 2u)
            draw_soul_sprite(c,s,aspect,3,-1.55f,1.55f + .08f*sinf(time_sec*2.6f + 1.f),-.25f,NULL);
        if (spots & 4u)
            draw_soul_sprite(c,s,aspect,11,3.95f,1.45f + .06f*sinf(time_sec*1.8f),.65f,gold);
        const unsigned key = c->search_offer.key;
        if (key >= 1 && key <= 2)
            draw_soul_sprite(c,s,aspect,key - 1,-.08f,1.90f,1.20f,NULL);
    } else if (spots & 8u) {
        draw_soul_sprite(c,s,aspect,11,-2.5f,1.55f + .08f*sinf(time_sec*2.f),0,cursed_soul_tint);
    }
}

static void draw_wave(rfx_render_ctx_t *c, const rfx_render_state_t *s, float aspect)
{
    unsigned frame = s->prologue_wave_frame;
    if (!c->wave.texture || frame == 0 || frame > c->wave.frames) return;
    --frame;
    const float world[16] = {
        c->wave.right[0], c->wave.right[1], c->wave.right[2], 0,
        c->wave.up[0], c->wave.up[1], c->wave.up[2], 0, 0, 0, 1, 0,
        c->wave.center[0], c->wave.center[1], c->wave.center[2], 1,
    };
    float u = 1.f / c->wave.columns, v = 1.f / c->wave.rows;
    float dx = .5f / c->wave.width, dy = .5f / c->wave.height;
    const float uv[] = {u - 2*dx, v - 2*dy,
        (frame % c->wave.columns) * u + dx, (frame / c->wave.columns) * v + dy};
    draw_sprite_actor(c, s, aspect, world, c->wave.texture, c->wave.alpha_clip, uv, NULL);
}

static void emit_ui_quad(float x, float y, float w, float h, float r, float g, float b, float a,
                         float p0, float p1, float p2, float mode)
{
    size_t index = ui_count;
    rect(x, y, w, h, r, g, b, a);
    if (ui_count == index) return;
    float *params = ui_verts + index * 12 + 8;
    params[0] = p0;
    params[1] = p1;
    params[2] = p2;
    params[3] = mode;
}

static void draw_tex_mode(rfx_render_ctx_t *c, GLuint tex, float x, float y, float w, float h,
                          float r, float g, float b, float a, float p0, float p1, float p2, float mode)
{
    if (!tex) return;
    if (ui_count) flush_ui(c, 1280, 720, c->font);
    emit_ui_quad(x, y, w, h, r, g, b, a, p0, p1, p2, mode);
    flush_ui(c, 1280, 720, tex);
}

static void draw_tex_tinted(rfx_render_ctx_t *c, GLuint tex, float x, float y, float w, float h,
                            float r, float g, float b, float a)
{
    draw_tex_mode(c, tex, x, y, w, h, r, g, b, a, 0, 0, 0, 9.0f);
}

static void draw_rotated_rect_tinted(rfx_render_ctx_t *c, GLuint tex, float cx, float cy,
                                    float w, float h, float angle, float r, float g, float b, float a)
{
    draw_tex_mode(c, tex, cx - w / 2, cy - h / 2, w, h, r, g, b, a, angle, 0, 0, 13.0f);
}

static void draw_chrome(rfx_render_ctx_t *c, unsigned slot, float x, float y, float w, float h,
                                        float r, float g, float b, float a)
{
    if (slot < UI_CHROME_SLOTS)
        draw_tex_tinted(c, c->ui_chrome[slot], x, y, w, h, r, g, b, a);
}

static void draw_chrome_fit(rfx_render_ctx_t *c, unsigned slot, float cx, float cy, float max_w, float max_h,
                            float r, float g, float b, float a)
{
    if (slot >= UI_CHROME_SLOTS || !c->ui_chrome_w[slot] || !c->ui_chrome_h[slot]) return;
    float scale = fminf(max_w / c->ui_chrome_w[slot], max_h / c->ui_chrome_h[slot]);
    float w = c->ui_chrome_w[slot] * scale, h = c->ui_chrome_h[slot] * scale;
    draw_chrome(c,slot,cx-w/2,cy-h/2,w,h,r,g,b,a);
}

static float focus_mix(float base, float selected, float focus)
{
    return focus >= 1.0f ? selected : base + (selected - base) * focus;
}

static float damp_focus(float current, float target, float step)
{
    float value = focus_mix(current, target, step);
    return fabsf(value - target) < .001f ? target : value;
}

static void draw_stylized_int(rfx_render_ctx_t *c, int value, float cx, float cy, float h, float focus)
{
    char digits[16];
    snprintf(digits,sizeof digits,"%d",value);
    unsigned base = focus >= .5f && c->ui_chrome[32] ? 32 : 21;
    float width = 0;
    for (const char *p = digits; *p; ++p) {
        unsigned slot = *p == '-' ? 31 : base + (unsigned)(*p - '0');
        if (c->ui_chrome_h[slot]) width += h * c->ui_chrome_w[slot] / c->ui_chrome_h[slot];
    }
    float halo_w = fmaxf(width + 64.f, h * 1.45f), halo_h = h * 1.85f;
    draw_tex_mode(c,c->white,cx-halo_w*0.5f,cy-halo_h*0.5f,halo_w,halo_h,
                  focus_mix(.96f,.98f,focus),focus_mix(.98f,.10f,focus),focus_mix(.58f,.46f,focus),
                  focus_mix(.18f,.26f,focus),2.1f,0,2.0f,14.0f);
    float x = cx - width / 2;
    for (const char *p = digits; *p; ++p) {
        unsigned slot = *p == '-' ? 31 : base + (unsigned)(*p - '0');
        if (!c->ui_chrome_h[slot]) continue;
        float w = h * c->ui_chrome_w[slot] / c->ui_chrome_h[slot];
        draw_chrome(c,slot,x,cy-h/2,w,h,focus_mix(1.0f,1.12f,focus),
                    focus_mix(.99f,.96f,focus),focus_mix(.78f,1.04f,focus),1.0f);
        x += w;
    }
}

static void draw_ending_thumb(rfx_render_ctx_t *c, unsigned idx, float x, float y, float w, float h,
                                              float r, float g, float b, float a)
{
    if (idx < ENDING_THUMB_SLOTS)
        draw_tex_tinted(c, c->ending_thumbs[idx], x, y, w, h, r, g, b, a);
}

static uint32_t next_utf8_cp(const char **p)
{
    uint32_t cp = (unsigned char)**p;
    if (!cp) return 0;
    ++*p;
    if (cp < 0x80) return cp >= UI_FONT_FIRST_CP ? cp : '?';

    unsigned extra;
    uint32_t min_cp;
    if (cp >= 0xc2 && cp <= 0xdf) {
        extra = 1;
        min_cp = 0x80;
        cp &= 0x1f;
    } else if (cp >= 0xe0 && cp <= 0xef) {
        extra = 2;
        min_cp = 0x800;
        cp &= 0x0f;
    } else if (cp >= 0xf0 && cp <= 0xf4) {
        extra = 3;
        min_cp = 0x10000;
        cp &= 0x07;
    } else {
        return '?';
    }
    for (unsigned i = 0; i < extra; ++i) {
        unsigned char ch = (unsigned char)**p;
        if ((ch & 0xc0) != 0x80) return '?';
        ++*p;
        cp = (cp << 6) | (ch & 0x3f);
    }
    return cp >= min_cp && cp < UI_FONT_FIRST_CP + UI_FONT_GLYPHS ? cp : '?';
}

static float measure_prop_text(const rfx_render_ctx_t *c, unsigned font_idx, float px_height, const char *str)
{
    if (font_idx >= UI_FONT_SLOTS || !c->ui_fonts[font_idx].line_height) return 0;
    const struct ui_font *font = &c->ui_fonts[font_idx];
    float width = 0;
    for (uint32_t cp; (cp = next_utf8_cp(&str)) != 0;)
        width += font->glyphs[cp - UI_FONT_FIRST_CP].xadvance;
    return width * (px_height / font->line_height);
}

static void draw_prop_text(rfx_render_ctx_t *c, unsigned font_idx, float x, float y, float px_height,
                           float r, float g, float b, float a, const char *str)
{
    if (font_idx >= UI_FONT_SLOTS) return;
    const struct ui_font *font = &c->ui_fonts[font_idx];
    if (!font->ready || !font->tex || !font->line_height) return;
    // y is the line origin; glyph offsets are measured from that origin.
    float scale = px_height / font->line_height;
    if (ui_count) flush_ui(c, 1280, 720, c->font);
    for (uint32_t cp; (cp = next_utf8_cp(&str)) != 0;) {
        const struct ui_font_glyph *glyph = &font->glyphs[cp - UI_FONT_FIRST_CP];
        if (glyph->w && glyph->h) {
            if (ui_count >= 4096) flush_ui(c, 1280, 720, font->tex);
            rect(x + glyph->xoff * scale, y + glyph->yoff * scale,
                 glyph->w * scale, glyph->h * scale, r, g, b, a);
            float *params = ui_verts + (ui_count - 1) * 12 + 8;
            params[0] = glyph->x + 1024u * glyph->y;
            params[1] = glyph->w + 1024u * glyph->h;
            params[2] = font->width;
            params[3] = 10.0f;
        }
        x += glyph->xadvance * scale;
    }
    if (ui_count) flush_ui(c, 1280, 720, font->tex);
}

static float prop_text_center_y(const struct ui_font *font, float cy, float px_height, const char *str)
{
    int top = INT_MAX, bottom = INT_MIN;
    for (uint32_t cp; (cp = next_utf8_cp(&str)) != 0;) {
        const struct ui_font_glyph *glyph = &font->glyphs[cp - UI_FONT_FIRST_CP];
        if (!glyph->w || !glyph->h) continue;
        if (glyph->yoff < top) top = glyph->yoff;
        if (glyph->yoff + glyph->h > bottom) bottom = glyph->yoff + glyph->h;
    }
    return top <= bottom ? cy - (top + bottom) * 0.5f * px_height / font->line_height
                         : cy - px_height / 2;
}

static void draw_text(rfx_render_ctx_t *c,float x,float y,float scale,
                      float r,float g,float b,float a,const char *str)
{
    if (c->ui_fonts[0].ready && c->ui_fonts[0].tex) {
        draw_prop_text(c, 0, x, y, 7.0f * scale * 1.45f, r, g, b, a, str);
        return;
    }
    if (!c->font) return;
    for (uint32_t cp; ui_count < 4096 && (cp = next_utf8_cp(&str)) != 0; x += 6 * scale) {
        if (cp == ' ') continue;
        unsigned i=cp-32u;
        if (i>=96) i='?'-32;
        rect(x,y,5*scale,7*scale,r,g,b,a);
        float *params=ui_verts+(ui_count-1)*12+8;
        params[0]=i%16;
        params[1]=i/16;
        params[3]=2;
    }
}

static float ui_text_width(const rfx_render_ctx_t *c, float px, const char *label);

static void draw_centered_text(rfx_render_ctx_t *c, unsigned font, float cx, float cy, float px,
                               float r, float g, float b, const char *label)
{
    if (c->ui_fonts[font].ready && c->ui_fonts[font].tex) {
        float x = cx - measure_prop_text(c, font, px, label) / 2;
        float y = prop_text_center_y(&c->ui_fonts[font], cy, px, label);
        draw_prop_text(c, font, x, y, px, r, g, b, 1, label);
    } else {
        float scale = px / 10.15f;
        draw_text(c, cx - ui_text_width(c, px, label) / 2, cy - 3.5f * scale,
                  scale, r, g, b, 1, label);
    }
}

static void draw_outlined_pill(rfx_render_ctx_t *c, float x, float y, float w, float h,
                               bool selected, const char *label, float px)
{
    if (c->ui_chrome[91]) draw_chrome(c,91,x,y,w,h,.06f,.05f,.07f,.92f);
    else ui_shape(x,y,w,h,.06f,.05f,.07f,.92f,h/2,0,0);
    unsigned outline = selected && c->ui_chrome[6] ? 6 : 5;
    float g = selected ? .12f : 1, b = selected ? .40f : 1;
    if (c->ui_chrome[outline]) draw_chrome(c,outline,x,y,w,h,1,g,b,1);
    else ui_shape(x,y,w,h,1,g,b,1,h/2,1.5f,0);
    float width = ui_text_width(c,px,label);
    if (width > w - 16) px *= (w - 16) / width;
    draw_centered_text(c,0,x+w/2,y+h/2,px,1,1,1,label);
}

static void draw_keycap(rfx_render_ctx_t *c, float x, float y, float w, float h, const char *key)
{
    ui_shape(x,y,w,h,1,1,1,1,5,0,0);
    draw_centered_text(c,0,x+w/2,y+h/2,h*.64f,.06f,.05f,.07f,key);
}

static void draw_skip_box(rfx_render_ctx_t *c, float x, float y, float w, float h, const char *label)
{
    rect(x,y,w,h,1,1,1,1);
    rect(x+2,y+2,w-4,h-4,.06f,.05f,.07f,1);
    draw_centered_text(c,0,x+w/2,y+h/2,22,1,1,1,label);
}

static void draw_choice_hand(rfx_render_ctx_t *c, bool left, float base_x, float base_y,
                             bool selected, const char *label, int coin_cost)
{
    draw_tex_mode(c,c->ui_chrome[97],base_x,base_y,360,440,1,1,1,1,0,0,0,left ? 12.0f : 9.0f);
    float cx = base_x + 180, cy = base_y + 212;
    GLuint ribbon = c->ui_chrome[7];
    draw_rotated_rect_tinted(c,ribbon ? ribbon : c->white,cx,cy,344,76,left ? .07f : -.08f,
                            selected ? (ribbon ? 1.38f : .98f) : .10f,selected ? (ribbon ? .06f : .04f) : .09f,
                            selected ? (ribbon ? .56f : .42f) : .11f,selected ? 1 : .96f);
    draw_centered_text(c,0,cx,cy-(coin_cost >= 0 ? 15 : 0),27,1,1,1,label);
    if (coin_cost >= 0) {
        char cost[16];
        snprintf(cost,sizeof cost,"%d",coin_cost);
        float width = ui_text_width(c,25,cost);
        draw_chrome(c,12,cx-(40+width)/2,cy-1,34,34,1,1,1,1);
        draw_centered_text(c,0,cx+20,cy+16,25,selected ? 1 : .98f,
                           selected ? 1 : .06f,selected ? 1 : .44f,cost);
    }
}

#define LABEL(x,y,z,...) do { \
    char label[96]; \
    snprintf(label,sizeof label,__VA_ARGS__); \
    draw_text(c,x,y,z,1,.94f,.84f,1,label); \
} while (0)

static void panel(float x,float y,float w,float h)
{
    rect(x,y,w,h,.10f,.045f,.095f,.94f);
}

static void meter(float x,float y,float w,int value,int max)
{
    float ratio=max>0 ? fminf(1,fmaxf(0,(float)value/max)) : 0;
    rect(x,y,w,12,.28f,.14f,.18f,1);
    rect(x,y,w*ratio,12,.96f,.35f,.2f,1);
    rect(x+w*ratio-2,y-3,4,18,1,.86f,.57f,1);
}

static void choice(float x,float y,float w,float h,float focus)
{
    if (focus < 1.f) panel(x,y,w,h);
    if (focus <= 0.f) return;
    rect(x,y,w,3,1,.76f,.28f,focus);
    rect(x,y+h-3,w,3,1,.76f,.28f,focus);
    rect(x,y+3,3,h-6,1,.76f,.28f,focus);
    rect(x+w-3,y+3,3,h-6,1,.76f,.28f,focus);
    rect(x+3,y+3,w-6,h-6,.31f,.035f,.09f,focus);
}

static void centered(rfx_render_ctx_t *c,float y,float scale,const char *str)
{
    float width;
    if (c->ui_fonts[0].ready && c->ui_fonts[0].tex) {
        width = measure_prop_text(c, 0, 7.0f * scale * 1.45f, str);
    } else {
        const char *p = str;
        unsigned count = 0;
        while (next_utf8_cp(&p)) ++count;
        width = 6 * scale * count;
    }
    draw_text(c,640-width/2,y,scale,1,.94f,.84f,1,str);
}

static void begin_pointer_menu(rfx_render_ctx_t *c)
{
    c->menu_region_count = 0;
    c->menu_captures_pointer = true;
}

static void menu_region(rfx_render_ctx_t *c, float x, float y, float width, float height,
                        uint8_t row, enum rfx_pointer_action action)
{
    if (c->menu_region_count >= sizeof c->menu_regions / sizeof c->menu_regions[0]) return;
    c->menu_regions[c->menu_region_count++] = (struct menu_region){x, y, width, height, {row, action}};
}

bool rfx_render_menu_pointer(const rfx_render_ctx_t *c, float x, float y, rfx_menu_hit_t *hit)
{
    if (!hit) return false;
    *hit = (rfx_menu_hit_t){RFX_POINTER_NO_ROW, RFX_POINTER_FOCUS};
    if (!c) return false;
    // The arrows sit inside settings rows and take priority over the full row.
    for (unsigned i = c->menu_region_count; i > 0; --i) {
        const struct menu_region *region = &c->menu_regions[i - 1];
        if (x >= region->x && x < region->x + region->width &&
            y >= region->y && y < region->y + region->height) {
            *hit = region->hit;
            return true;
        }
    }
    return c->menu_captures_pointer;
}

void rfx_render_prep_clear_focus(rfx_render_ctx_t *c)
{
    if (c) c->prep_hover_card = -1;
}

void rfx_render_prep_focus_card(rfx_render_ctx_t *c, uint8_t card_index)
{
    if (c && c->prep_prev_phase == RFX_PHASE_PREP_CARDS && card_index < c->prep_card_count) {
        c->prep_hover_card = (int8_t)card_index;
    }
}

static bool prep_card_hit(struct prep_card_box b, float x, float y)
{
    const float dx = x - b.cx, dy = y - b.cy;
    const float ca = cosf(-b.angle), sa = sinf(-b.angle);
    const float lx = dx * ca - dy * sa;
    const float ly = dx * sa + dy * ca;
    return fabsf(lx) <= b.w * 0.5f && fabsf(ly) <= b.h * 0.5f;
}

static float tray_slot_x(unsigned phase, unsigned count, unsigned slot);

bool rfx_render_prep_pointer(rfx_render_ctx_t *c, float x, float y, bool activate, uint32_t *out_buttons)
{
    if (!c || c->prep_prev_phase != RFX_PHASE_PREP_CARDS) return false;

    if (c->prep_hover_card >= 0 && c->prep_hover_card < c->prep_card_count &&
        x >= 312.0f && x < 968.0f && y >= 572.0f && y < 710.0f)
        return true;

    /* The focused card is drawn last, above the rest of the fan. */
    const int focused = c->prep_hover_card;
    for (int i = c->prep_card_count; i >= 0; --i) {
        const int idx = i == c->prep_card_count ? focused : i;
        if (idx < 0 || idx >= c->prep_card_count || (i != c->prep_card_count && idx == focused))
            continue;
        if (prep_card_hit(c->prep_card_boxes[idx], x, y)) {
            c->prep_hover_card = (int8_t)idx;
            if (activate && out_buttons) *out_buttons |= RFX_BTN_CARD(idx);
            return true;
        }
    }

    rfx_render_prep_clear_focus(c);
    if (activate && out_buttons && x >= 944.f && y >= 402.f) {
        *out_buttons |= RFX_BTN_CONFIRM;
        return true;
    }
    return false;
}

bool rfx_render_duel_pointer(rfx_render_ctx_t *c, float x, float y, bool activate,
                             uint8_t *io_cursor_slot, uint32_t *out_buttons)
{
    if (!c || c->duel_controls_hidden) return false;
    if (c->duel_last_phase == RFX_PHASE_LINEUP_AND_CHANGE) {
        if (x >= 0.f && x < 336.f && y >= 380.f && y < 720.f) {
            c->lineup_hover_hand = 0;
            if (activate && out_buttons) *out_buttons |= RFX_BTN_CHANGE;
            return true;
        }
        if (x >= 944.f && x < 1280.f && y >= 380.f && y < 720.f) {
            c->lineup_hover_hand = 1;
            if (activate && out_buttons) *out_buttons |= RFX_BTN_CONFIRM;
            return true;
        }
        c->lineup_hover_hand = -1;
        return false;
    }
    if (c->duel_last_phase == RFX_PHASE_GLASS_PICK) {
        for (unsigned i = 0; i < c->duel_last_tray_count; ++i) {
            if (c->duel_last_consumed_mask & (1u << i)) continue;
            const float cx = tray_slot_x(RFX_PHASE_GLASS_PICK, c->duel_last_tray_count, i);
            const float box_x = 640.f - 110.f * (float)c->duel_last_tray_count + 220.f * (float)i + 10.f;
            const bool hit = c->duel_last_styled
                ? fabsf(x - cx) <= 92.f && y >= 290.f && y <= 590.f
                : x >= box_x && x < box_x + 200.f && y >= 388.f && y < 524.f;
            if (hit) {
                if (io_cursor_slot) *io_cursor_slot = (uint8_t)i;
                if (activate && out_buttons) *out_buttons |= RFX_BTN_CONFIRM;
                return true;
            }
        }
        if (x >= 416.f && x < 864.f && y >= 608.f && y < 668.f) {
            if (activate && out_buttons) *out_buttons |= RFX_BTN_CONFIRM;
            return true;
        }
    }
    return false;
}

static void title_menu(rfx_render_ctx_t *c,const rfx_hud_state_t *h)
{
    const bool extras = rfx_render_has_ui_extras(c);
    const bool german = extras ? c->menu_german : c->trick_german;
    const char *rows[10] = {"Enter the bar"};
    unsigned row_count = 1;
    if (extras) {
        rows[row_count++] = "Difficulty";
        rows[row_count++] = "99 Showdowns in Hell";
    } else {
        rows[row_count++] = h && h->ruleset_mode == RFX_RULESET_CLASSIC_101 ? "Rules: Classic" : "Rules: Extended";
    }
    rows[row_count++] = "Story routes";
    if (h && (h->ui_flags & RFX_UI_OPENING_AVAILABLE)) rows[row_count++] = "Play opening film";
    if (c->prologue_text_lines) rows[row_count++] = "Story prologue";
    const unsigned settings_row = row_count;
    rows[row_count++] = german ? "Einstellungen" : "Settings";
    if (extras) {
        rows[row_count++] = german ? "Mitwirkende" : "Credits";
        rows[row_count++] = german ? "Extras & Modi" : "Extras & Modes";
    }
    rows[row_count++] = extras && german ? "Beenden" : "Quit";
    if (h && (h->ui_flags & RFX_UI_OPENING_PLAYING)) {
        rect(976,644,274,46,.055f,.035f,.055f,.90f);
        LABEL(994,660,1.8f,"A / B / Enter   Skip");
        return;
    }
    begin_pointer_menu(c);
    const unsigned selected = h ? h->ui_cursor : 0;
    if (c->ui_chrome[0] && extras) {
        rect(0,0,1280,720,0,0,0,1);
        draw_chrome(c,3,0,0,1280,720,1,1,1,1);
        draw_chrome_fit(c,0,640,240,560,310,1,1,1,1);
        unsigned primary_pos = 0, utility_pos = 0;
        for (unsigned i = 0; i < row_count; ++i) {
            const bool primary = i <= 1 || i == settings_row || i == row_count - 1;
            const bool focus = i == selected;
            const float x = primary ? 522 : 92, w = primary ? 236 : 178;
            const float y = primary ? 414 + primary_pos++ * 48 : 330 + utility_pos++ * 48;
            if (primary) {
                const char *label = !german && i == 0 ? "New Game" :
                    !german && i == row_count - 1 ? "Quit Game" : rows[i];
                if (focus || i == 1) {
                    float r = focus ? .98f : .14f, g = focus ? .04f : .13f, b = focus ? .42f : .15f;
                    if (c->ui_chrome[7]) draw_chrome(c,7,x,y,w,42,focus ? 1.38f : r,focus ? .06f : g,focus ? .56f : b,1);
                    else ui_shape(x,y,w,42,r,g,b,1,19,0,0);
                }
                draw_centered_text(c,0,640,y+21,25,focus ? 1 : i == 1 ? .42f : .85f,
                                   focus ? 1 : i == 1 ? .22f : .06f,
                                   focus ? 1 : i == 1 ? .30f : .32f,label);
            } else draw_outlined_pill(c,x,y,w,38,focus,rows[i],19);
            menu_region(c,x,y,w,primary ? 42 : 38,i,RFX_POINTER_ACTIVATE);
        }
        const char *copy = c->ui_fonts[0].ready && c->ui_fonts[0].tex ? "\xc2\xa9" "Alliance Arts Inc." : "(c)Alliance Arts Inc.";
        draw_text(c,96,102,19.f/10.15f,1,1,1,1,"Ver.1.0.2");
        draw_text(c,1012,594,19.f/10.15f,1,1,1,1,copy);
        return;
    }
    if (c->ui_chrome[0]) {
        rect(0,0,1280,720,0,0,0,.25f);
        draw_chrome_fit(c,0,640,165,620,220,1,1,1,1);
        const float spacing = row_count > 7 ? 42 : row_count > 6 ? 50 : 56;
        const float bh = row_count > 7 ? 36 : spacing - 8;
        const float row_top = row_count > 7 ? 286 : 300;
        for (unsigned i = 0; i < row_count; ++i) {
            float y = row_top + i * spacing;
            bool focus = i == selected;
            if (c->ui_chrome[5]) {
                unsigned slot = focus && c->ui_chrome[6] ? 6 : 5;
                draw_chrome(c,slot,460,y,360,bh,focus ? 1 : .80f,focus ? .16f : .74f,
                            focus ? .36f : .78f,focus ? 1 : .88f);
            } else choice(460,y,360,bh,focus);
            float px = 20, scale = px / (7.f * 1.45f);
            float width = c->ui_fonts[0].ready ? measure_prop_text(c,0,px,rows[i]) : 6 * scale * strlen(rows[i]);
            draw_text(c,640-width/2+1.5f,y+(bh-px)/2+1.5f,scale,0,0,0,.95f,rows[i]);
            draw_text(c,640-width/2,y+(bh-px)/2,scale,1,.96f,.94f,1,rows[i]);
            menu_region(c,460,y,360,bh,i,RFX_POINTER_ACTIVATE);
        }
        rect(410,686,460,24,0,0,0,.45f);
        centered(c,690,15.f/(7.f*1.45f),"D-pad / W S  Move   ·   A / Enter  Select");
        return;
    }
    const float row_spacing = row_count == 10 ? 38 : row_count > 7 ? 41 : row_count > 6 ? 49 :
        row_count > 5 ? 54 : 68;
    const float row_top = row_count == 10 ? 240 : row_count > 7 ? 248 : row_count > 5 ? 251 : 264;
    rect(0,0,500,720,.055f,.035f,.055f,.96f);
    rect(500,0,2,720,.75f,.49f,.25f,.85f);
    rect(48,151,108,3,.94f,.65f,.34f,1);
    LABEL(48,174,6,"OpenReflux");

    for (unsigned i = 0; i < row_count; ++i) {
        const float y = row_top + row_spacing * i;
        if (extras && i == settings_row + 2) {
            draw_outlined_pill(c,48,y,404,row_spacing - 10,i == selected,rows[i],19);
        } else {
            if (i == selected) {
                rect(48,y,404,row_spacing - 10,.21f,.13f,.16f,1);
                rect(48,y,4,row_spacing - 10,.98f,.7f,.36f,1);
            }
            LABEL(70,y+(row_count == 10 ? 6 : 16),20.f/(7.f*1.45f),"%s",rows[i]);
        }
        menu_region(c,48,y,404,row_spacing - 10,i,RFX_POINTER_ACTIVATE);
    }
    rect(48,624,404,1,.62f,.42f,.29f,1);
    LABEL(48,649,15.f/(7.f*1.45f),"D-pad / W S   Move");
    LABEL(262,649,15.f/(7.f*1.45f),"A / Enter   Select");
}

static void phase_banner(rfx_render_ctx_t *c,const rfx_hud_state_t *h,uint8_t player_hand,bool femme_reaction,bool is_draw)
{
    static const char *const outcomes[]={"MATCH OVER","VICTORY","OVERKILL WIN!",
        "DEFEAT","OVERKILL LOSS!","SELF POLLUTION"};
    const bool german = c->menu_german;
    char message[112],cost[12];
    snprintf(cost,sizeof cost,"%s",german ? "GRATIS" : "FREE");
    const char *prompt;
    if (player_hand != 0) {
        prompt = player_hand >= PLAYER_TOAST_FIRST_TEXTURE ? (german ? "ANSTOSSEN" : "CHEERS") : (german ? "TRINKEN" : "DRINKING");
    } else if (femme_reaction) {
        prompt = german ? "FEMME IST DRAN" : "FEMME TURN";
    } else switch (h->match_phase) {
    case RFX_PHASE_LINEUP_AND_CHANGE:
        if (!h->free_changes_left) snprintf(cost,sizeof cost,"%uC",h->change_cost);
        snprintf(message,sizeof message,german ? "Y / C WECHSELN (%s)   A / ENTER MISCHEN"
                                              : "Y / C CHANGE (%s)   A / ENTER SHUFFLE",cost);
        prompt=message;
        break;
    case RFX_PHASE_PREP_CARDS:
        prompt = german ? "HOCH/RUNTER KARTE   X/E SPIELEN   A/ENTER WEITER"
                        : "UP/DOWN CARD   X/E PLAY   A/ENTER NEXT";
        break;
    case RFX_PHASE_GLASS_PICK:
        prompt = german ? "GLAS WAEHLEN   A / ENTER TRINKEN   F2 / VIEW CHANCEN"
                        : "PICK GLASS   A / ENTER DRINK   F2 / VIEW ODDS";
        break;
    case RFX_PHASE_RESOLUTION_AND_RULES:
        prompt = german ? "FEMME IST DRAN" : "FEMME TURN";
        break;
    case RFX_PHASE_MATCH_OVER:
        if (is_draw) {
            prompt = german ? "UNENTSCHIEDEN - RUNDE NEU" : "DRAW - REPLAY ROUND";
            break;
        }
        snprintf(message,sizeof message,"%s - [ENTER] CONTINUE",outcomes[h->match_outcome<=5 ? h->match_outcome : 0]);
        prompt=message;
        break;
    default: prompt="SHUFFLE AND CHEMISTRY"; break;
    }
    rect(320,14,640,34,.04f,.025f,.04f,.84f);
    rect(320,14,640,1,.54f,.43f,.50f,.55f);
    rect(320,47,640,1,.54f,.43f,.50f,.55f);
    centered(c,22.5f,17.f/(7.f*1.45f),prompt);
}

static void odds_hud(rfx_render_ctx_t *c,const rfx_render_state_t *s,const rfx_hud_state_t *h,unsigned n, float y)
{
    int ko=s->player_max_intox-s->player_intox;
    unsigned remaining=0,safe=0,danger=0;
    for (unsigned i=0;i<n;i++) {
        if (h->tray_consumed_mask & (1u<<i)) continue;
        remaining++;
        if (!(h->tray_revealed_mask & (1u<<i))) continue;
        if (h->tray_intox_delta[i]>=ko) danger++;
        else safe++;
    }
    panel(20,y,320,164);
    LABEL(38,y+16,2,"TO KO: %d",ko);
    LABEL(38,y+45,2,"TO OVERKILL: %d",ko+10);
    LABEL(38,y+74,2,"REMAINING: %u",remaining);
    LABEL(38,y+103,2,"SAFE KNOWN: %u",safe);
    LABEL(38,y+132,2,"DANGER KNOWN: %u",danger);
}

static void update_tray_motion(struct tray_motion *motion, unsigned phase, unsigned focus,
                               uint8_t consumed, float now)
{
    const unsigned lineup = RFX_PHASE_LINEUP_AND_CHANGE;
    bool restart = !motion->active || now < motion->last_time ||
        (phase == lineup && motion->phase != lineup);
    if (restart || motion->phase == lineup) motion->start = now;
    if (restart || phase != motion->phase || focus != motion->focus) motion->focus_start = now;
    for (unsigned i = 0; i < RFX_MAX_TRAY_SLOTS; ++i) {
        unsigned bit = 1u << i;
        if (!(consumed & bit) || restart) motion->picked_at[i] = -1;
        else if (!(motion->consumed & bit)) motion->picked_at[i] = now;
    }
    motion->phase = phase;
    motion->focus = focus;
    motion->consumed = consumed;
    motion->last_time = now;
    motion->active = true;
}

static int tray_frame(const struct tray_clip *clip, float age, bool repeat)
{
    float frame = fmaxf(age,0) * clip->fps;
    if (repeat) frame = fmodf(frame,(float)clip->count);
    else if (frame >= clip->count) return -1;
    return (int)clip->first + (int)frame;
}

static int tray_slot_tile(const rfx_render_ctx_t *c,const rfx_hud_state_t *h,
                          unsigned slot,float now)
{
    const struct tray_motion *motion = &c->tray_motion;
    const struct tray_clip *clips = c->tray_clips;
    if (motion->consumed & (1u << slot))
        return motion->picked_at[slot] < 0 ? -1 : tray_frame(&clips[TRAY_PICK],now - motion->picked_at[slot],false);
    if (h->match_phase == RFX_PHASE_LINEUP_AND_CHANGE) {
        unsigned id = h->tray_drink_ids[slot];
        if ((h->tray_revealed_mask & (1u << slot)) && id && id <= TRAY_BOTTLES) return (int)id - 1;
    }
    if (h->match_phase == RFX_PHASE_GLASS_PICK && slot == (unsigned)motion->focus && clips[TRAY_SELECTED].count)
        return tray_frame(&clips[TRAY_SELECTED],now - motion->focus_start,true);
    int tile = tray_frame(&clips[TRAY_START],now - motion->start,false);
    if (tile >= 0 && h->match_phase != RFX_PHASE_LINEUP_AND_CHANGE) return tile;
    float start_length = (float)clips[TRAY_START].count / clips[TRAY_START].fps;
    return tray_frame(&clips[TRAY_LOOP],now - motion->start - start_length,true);
}

static void tray_tile(int tile, float x, float y, float w, float h, float light_mode)
{
    rect(x,y,w,h,1,1,1,1);
    float *instance = ui_verts + (ui_count - 1) * 12;
    instance[8] = (float)(tile % TRAY_COLS);
    instance[9] = (float)(tile / TRAY_COLS);
    instance[10] = light_mode;
    instance[11] = 8.0f;
}

static void ui_shape(float x,float y,float w,float h,float r,float g,float b,float a,
                     float radius,float border,float glow)
{
    unsigned index = ui_count;
    rect(x,y,w,h,r,g,b,a);
    if (ui_count == index) return;
    float *params = ui_verts + index * 12 + 8;
    params[0] = radius;
    params[1] = border;
    params[2] = glow;
    params[3] = border > 0 ? 1.f : 0.f;
}

static void restroom_wake_vignette(rfx_render_ctx_t *c)
{
    if (c->ui_chrome[96]) {
        draw_tex_mode(c, c->ui_chrome[96], 0, 0, 1280, 720, .008f, .008f, .016f, .99f, .20f, .74f, 0, 15.0f);
        ui_shape(0, 0, 1280, 720, 0, 0, .015f, .44f, 0, 2, 42);
        return;
    }
    ui_shape(0,0,1280,720,.44f,.24f,.72f,.55f,0,2,47);
    ui_shape(0,0,1280,720,.68f,.49f,.93f,.42f,0,1,25);
    ui_shape(0,0,1280,720,.91f,.82f,1,.28f,0,1,10);
}

static void draw_rune_coaster(float cx, float cy)
{
    ui_shape(cx-56,cy-20,112,40,.75f,.69f,1,.24f,20,.8f,10);
    ui_shape(cx-48,cy-17,96,34,1,1,1,.91f,17,1.6f,4);
    ui_shape(cx-37,cy-13,74,26,1,1,1,.67f,13,1.2f,3);
    rect(cx-21,cy-.5f,42,1,1,1,1,.78f);
    rect(cx-.5f,cy-8,1,16,1,1,1,.78f);
    for (int dy = -16; dy <= 16; ++dy) {
        float dx = 16 - abs(dy);
        float y = cy+.38f*dy-.5f;
        rect(cx-dx-1,y,2,1,1,1,1,.78f);
        if (dx > 0) rect(cx+dx-1,y,2,1,1,1,1,.78f);
    }
}

static float tray_slot_x(unsigned phase, unsigned count, unsigned slot)
{
    float spacing = phase == RFX_PHASE_LINEUP_AND_CHANGE ? (count <= 3 ? 96.f : count == 4 ? 84.f : 74.f) :
        phase == RFX_PHASE_GLASS_PICK ? 195.f : phase == RFX_PHASE_PREP_CARDS ? 172.f : 185.f;
    return 640 + (slot - ((float)count - 1) / 2) * spacing;
}

static void draw_tray_art(rfx_render_ctx_t *c,const rfx_hud_state_t *h,unsigned count,
                          unsigned cursor,float now,bool toast_mode)
{
    bool lineup = h->match_phase == RFX_PHASE_LINEUP_AND_CHANGE;
    bool glass_pick = h->match_phase == RFX_PHASE_GLASS_PICK;
    bool prep = h->match_phase == RFX_PHASE_PREP_CARDS;
    if (lineup) {
        float shelf_w = count <= 3 ? 352.f : 420.f;
        float sx = 640.f - shelf_w * 0.5f;
        for (unsigned i = 0; i < 2; ++i) {
            float x = i == 0 ? sx + 10 : sx + shelf_w - 20;
            for (unsigned y = 0; y < 426; y += 18) {
                if ((y / 18) % 2 == 0) {
                    ui_shape(x,y,12,22,.11f,.10f,.13f,1,6,3.0f,0);
                    rect(x+2,y+4,1.5f,10,.46f,.42f,.48f,.55f);
                } else {
                    rect(x+4.5f,y+2,3,18,.08f,.07f,.10f,1);
                    rect(x+5.5f,y+4,1,14,.42f,.38f,.44f,.5f);
                }
            }
        }
        if (c->ui_chrome[62]) draw_chrome(c,62,sx,422,shelf_w,16,.88f,.82f,.86f,1);
        else rect(sx,424,shelf_w,12,.12f,.075f,.08f,.98f);
        rect(sx+16,422,shelf_w-32,3.0f,.98f,.90f,.94f,.95f);
    }
    if (glass_pick || prep || toast_mode) {
        GLuint table = toast_mode ? c->duel_fg_table : glass_pick ? c->duel_pick_backdrop : c->duel_table_backdrop;
        if (!table) draw_chrome(c,63,240,500,800,76,.55f,.49f,.57f,1);
        float base_y = toast_mode ? 634.f : glass_pick ? 546.f : 372.f;
        for (unsigned i = 0; i < count; ++i) {
            if (h->tray_consumed_mask & (1u << i)) continue;
            float cx = tray_slot_x(h->match_phase,count,i);
            draw_tex_mode(c,c->white,cx-63,base_y-14,126,34,1.0f,.52f,.78f,.26f,2.4f,0,2.0f,14.0f);
            draw_tex_mode(c,c->white,cx-38,base_y-6,76,18,1.0f,.78f,.92f,.34f,2.8f,0,2.0f,14.0f);
            float focus = glass_pick && !toast_mode ? c->glass_focus_smooth[i] : 0.f;
            if (focus > 0.f)
                draw_tex_mode(c,c->white,cx-65,base_y-30,130,38,1.f,.24f,.52f,.30f*focus,2.4f,0,2.0f,14.0f);
            if (h->tray_revealed_mask & (1u << i)) {
                float cy = base_y + 2.f;
                if (c->ui_chrome[95]) {
                    float rune_w = toast_mode || glass_pick ? 148.f : 118.f;
                    float rune_h = toast_mode || glass_pick ? 44.f : 36.f;
                    draw_tex_mode(c,c->white,cx-rune_w/2-20,cy-rune_h/2-8,rune_w+40,rune_h+16,
                                  .86f,.90f,1.0f,.34f,2.2f,0,2.0f,14.0f);
                    draw_tex_mode(c,c->ui_chrome[95],cx-rune_w/2,cy-rune_h/2,rune_w,rune_h,
                                  1.15f,1.15f,1.22f,1.0f,0,0,0,15.0f);
                }
                else draw_rune_coaster(cx,cy);
            }
            ui_shape(cx-29,base_y-4,58,10,0,0,0,.52f,5,0,0);
        }
    }
    if (!c->tray_texture) return;
    update_tray_motion(&c->tray_motion,h->match_phase,cursor,h->tray_consumed_mask,now);
    if (ui_count) flush_ui(c,1280,720,c->font);
    for (unsigned i = 0; i < count; ++i) {
        int tile = tray_slot_tile(c,h,i,now);
        if (tile < 0) continue;
        float cx = tray_slot_x(h->match_phase,count,i);
        float size = lineup ? 256.f : toast_mode ? 138.f : glass_pick ? 152.f : prep ? 128.f : 200.f;
        float y = lineup ? 176.f : toast_mode ? 514.f : glass_pick ? 418.f : prep ? 266.f : 340.f;
        if (glass_pick && !toast_mode && !(h->tray_consumed_mask & (1u << i)))
            y -= 8.f * c->glass_focus_smooth[i];
        float light_mode = lineup ? 1.0f : 2.0f;
        tray_tile(tile,cx-size/2,y,size,size,light_mode);
    }
    if (ui_count) flush_ui(c,1280,720,c->tray_texture);
    if (lineup) draw_tex_mode(c, c->white, 420, 0, 440, 448, .98f, .84f, .88f, .15f, .16f, .33f, 1.35f, 14.0f);
}

static void draw_trick_texture(rfx_render_ctx_t *c, unsigned id,
                               float x, float y, float width, float height);

static void tabletop_text(rfx_render_ctx_t *c, unsigned font, float cx, float y, float size,
                          float r, float g, float b, const char *text)
{
    if (c->ui_fonts[font].ready && c->ui_fonts[font].tex) {
        float w = measure_prop_text(c,font,size,text);
        draw_prop_text(c,font,cx-w/2+1,y+1,size,0,0,0,.9f,text);
        draw_prop_text(c,font,cx-w/2,y,size,r,g,b,1,text);
    } else {
        float scale = size / 10.15f;
        float w = c->ui_fonts[0].ready ? measure_prop_text(c,0,size,text) : strlen(text)*6*scale;
        draw_text(c,cx-w/2,y,scale,r,g,b,1,text);
    }
}

static void menu_badge_at(rfx_render_ctx_t *c, float x, float y)
{
    rect(x,y,60,32,1,1,1,1);
    rect(x+1.5f,y+1.5f,57,29,0,0,0,1);
    for (unsigned i = 0; i < 3; ++i) rect(x+8,y+9+6*i,30,2.5f,1,1,1,1);
    draw_keycap(c,x+44,y+8,32,22,"ESC");
}
static void menu_badge(rfx_render_ctx_t *c) { menu_badge_at(c, 38.f, 28.f); }

static int rule_icon_slot(uint8_t rule_id)
{
    switch (rule_id) {
    case RFX_RULE_DOUBLE:       return 77;
    case RFX_RULE_TRIPLE:       return 78;
    case RFX_RULE_WATER_CHASER: return 79;
    case RFX_RULE_ASTAQUILA:    return 80;
    case RFX_RULE_CHAOS_TRICK:  return 81;
    case RFX_RULE_BRAIN_FOG:    return 82;
    case RFX_RULE_ARMAGEDDON:   return 83;
    case RFX_RULE_LIMIT:        return 84;
    default:                   return 0;
    }
}

static void duel_help_badge(rfx_render_ctx_t *c, float cx, float cy)
{
    if (c->ui_chrome[85]) draw_chrome_fit(c,85,cx,cy,24,24,1,1,1,1);
    else {
        ui_shape(cx-12,cy-12,24,24,.12f,.06f,.13f,.94f,12,0,0);
        tabletop_text(c,0,cx,cy-8,16,1,.94f,.84f,"?");
    }
}

static void draw_rule_crest(unsigned gauge)
{
    ui_shape(1082,92,68,26,0,0,0,.44f,10,0,0);
    for (unsigned i = 0; i < 2; ++i) {
        static const float segments[8][4] = {
            {1091,59,15,13}, {1082,55,14,13}, {1073,55,13,13},
            {1067,59,12,13}, {1064,66,11,13}, {1065,74,10,12},
            {1069,81,9,10}, {1075,85,7,8}
        };
        for (unsigned j = 0; j < 8; ++j) {
            float x = i == 0 ? segments[j][0] : 2232 - segments[j][0] - segments[j][2];
            float y = segments[j][1], w = segments[j][2], h = segments[j][3];
            ui_shape(x,y,w,h,.11f,.085f,.12f,1,h/2,0,0);
            ui_shape(x+1.5f,y+2,w-3,2.5f,.24f,.19f,.24f,.80f,1,0,0);
        }
    }
    ui_shape(1097,62,38,27,.18f,.14f,.18f,1,11,0,0);
    ui_shape(1101,64,30,14,.26f,.21f,.26f,1,7,0,0);
    ui_shape(1098,77,36,9,.22f,.17f,.22f,1,4,0,0);
    ui_shape(1100,84,12,13,.16f,.12f,.17f,1,5,0,0);
    ui_shape(1120,84,12,13,.16f,.12f,.17f,1,5,0,0);
    ui_shape(1105,89,22,18,.20f,.15f,.20f,1,7,0,0);
    ui_shape(1109,102,14,10,.14f,.10f,.15f,1,4,0,0);
    rect(1112,95,8,3,.035f,.025f,.035f,1);
    rect(1113,98,6,3,.035f,.025f,.035f,1);
    rect(1115,101,2,3,.035f,.025f,.035f,1);
    for (unsigned i = 0; i < 2; ++i) {
        float ex = 1107 + 18*i, ey = 84;
        ui_shape(ex-5,ey-4,10,8,.02f,.01f,.03f,1,4,0,0);
        ui_shape(ex-5,ey-5,10,10,.22f,1.0f,.16f,.42f,5,1,4);
        ui_shape(ex-2.5f,ey-2.5f,5,5,.50f,1.0f,.28f,1.0f,2.5f,0,0);
    }
    for (unsigned i = 0; i < 3; ++i) {
        float cx = 1108.f + 8.f * i, cy = i == 1 ? 69.f : 73.f;
        bool lit = i < gauge;
        bool full = gauge >= 3;
        if (lit)
            ui_shape(cx-5,cy-5,10,10,full ? .22f : .98f,full ? 1.f : .16f,
                     full ? .16f : .84f,.45f,5,1,4);
        ui_shape(cx-2.5f,cy-2.5f,5,5,lit ? (full ? .50f : 1.f) : .21f,
                 lit ? (full ? 1.f : .37f) : .18f,lit ? (full ? .28f : .74f) : .22f,
                 1,2.5f,0,0);
    }
}

static const char *const rules[16]={"NONE","DOUBLE","TRIPLE","WATER CHASER","HELLSPIRYTUS",
    "ASTAQUILA","CHAOS TRICK","SUDDEN DEATH","BRAIN FOG","ARMAGEDDON","LIMIT",
    "DEMON'S DECREE","HANGOVER","TRICK TAX","FEMME'S BLESSING","LAST CALL"};

static void tabletop_scores(rfx_render_ctx_t *c, const rfx_render_state_t *s, const rfx_hud_state_t *h, bool show_turn_banner)
{
    char text[32];
    float ox = 0, oy = 0;
    const bool prep_table_view = show_turn_banner && h->match_phase == RFX_PHASE_PREP_CARDS;
    if (h->match_phase == RFX_PHASE_LINEUP_AND_CHANGE) {
        ox = -148;
        oy = 152;
    } else if (prep_table_view) {
        /* PREP_CARDS uses the pitched-down tablecloth camera inside the ornate gothic
         * picture frame (ui_chrome[3]); as in the original game, the upper scoreboard
         * sits above the top border while the max-intox row, no-puke sticker and lower
         * side gauges remain visible in the top-right corner. The full scoreboard and
         * rule crest remain visible in LINEUP, GLASS_PICK, TOAST, DRINK, REACTION and
         * View Status. */
        ox = -146;
        oy = -114;
    } else {
        ox = -72;
        oy = 76;
    }
    /* Match the original clean Prep/Pick layout by default while keeping round/turn info
     * accessible whenever the optional odds HUD toggle is active. */
    if (show_turn_banner &&
        (h->match_phase == RFX_PHASE_LINEUP_AND_CHANGE || (h->ui_flags & RFX_UI_ODDS_HUD))) {
        if (c->ui_chrome[45]) draw_chrome(c,45,980,30,276,34,1,1,1,1);
        else rect(980,30,276,34,.92f,.90f,.92f,1);
        unsigned round = h->story_level <= 4 && h->round_index >= 3 ? 3 : h->round_index + 1;
        snprintf(text,sizeof text,"Level %u  Round %u",h->story_level,round);
        tabletop_text(c,0,1102,38,19,.06f,.03f,.05f,text);
        duel_help_badge(c,1236,47);
        snprintf(text,sizeof text,"TURN %u",c->ui_extra.turn_number);
        tabletop_text(c,0,1118,63,19,1,1,1,text);
    }

    ui_shape(ox+980,oy+80,272,248,0,0,0,.52f,10,0,0);
    rect(ox+986,oy+82,260,236,.08f,.035f,.030f,1);
    rect(ox+990,oy+86,252,228,.23f,.10f,.08f,1);
    rect(ox+994,oy+90,244,220,.14f,.06f,.05f,1);
    rect(ox+998,oy+92,236,216,.20f,.085f,.07f,1);
    rect(ox+991,oy+87,250,2,.36f,.18f,.14f,.48f);
    rect(ox+991,oy+87,2,226,.32f,.15f,.12f,.42f);
    rect(ox+1022,oy+96,188,178,.08f,.035f,.032f,1);
    rect(ox+1024,oy+98,184,174,.030f,.025f,.032f,1);
    rect(ox+1024,oy+98,184,14,0,0,0,.28f);
    if (c->ui_chrome[46]) draw_chrome(c,46,ox+1112,oy+103,4,162,1,1,1,1);
    else rect(ox+1113,oy+103,2,162,.52f,.35f,.31f,.70f);
    for (unsigned i=0;i<2;i++) {
        int value = i == 0 ? s->femme_intox : s->player_intox;
        int max = i == 0 ? s->femme_max_intox : s->player_max_intox;
        float x = ox+1002+214*i, cx = ox+1070+92*i;
        float fill = max > 0 ? 176*fminf(1,fmaxf(0,(float)value/max)) : 0;
        rect(x,oy+106,14,180,.34f,.23f,.24f,1);
        rect(x+2,oy+108,10,176,.035f,.018f,.024f,1);
        if (fill > 0) {
            ui_shape(x-3,oy+284-fill-3,16,fill+6,i==0 ? .98f : .24f,i==0 ? .16f : 1.0f,i==0 ? .84f : .28f,.52f,4,0,0);
            rect(x+2,oy+284-fill,10,fill,i == 0 ? .96f : .18f,i == 0 ? .12f : .94f,i == 0 ? .82f : .24f,1);
        }
        rect(x+3,oy+111,1,170,1,.9f,.93f,.22f);
        tabletop_text(c,0,cx,oy+111,20,1,.9f,.85f,i == 0 ? "FEMME" : (c->trick_german ? "DU" : "YOU"));
        snprintf(text,sizeof text,"%d",value);
        tabletop_text(c,1,cx,oy+131,60,1,.94f,.84f,text);
        if (c->ui_chrome[16]) draw_chrome(c,16,cx-33,oy+197,66,4,1,1,1,1);
        else rect(cx-33,oy+198,66,1,.90f,.70f,.55f,.80f);
        snprintf(text,sizeof text,"%d",max);
        tabletop_text(c,1,cx,oy+204,34,1,.94f,.84f,text);
    }
    if (!prep_table_view) {
        size_t crest_start = ui_count;
        draw_rule_crest(h->rule_gauge);
        for (size_t i = crest_start; i < ui_count; ++i) {
            ui_verts[i*12] += ox;
            ui_verts[i*12+1] += oy;
        }
    }
    ui_shape(ox+1056,oy+272,52,52,0,0,0,.38f,6,0,0);
    draw_rotated_rect_tinted(c,c->ui_chrome[47],ox+1054,oy+270,52,52,-.14f,1,1,1,1);
    int icon = rule_icon_slot(h->active_rule_id);
    if (h->active_rule_id != RFX_RULE_NONE) {
        bool has_icon = icon && c->ui_chrome[icon];
        if (has_icon) draw_chrome_fit(c,(unsigned)icon,ox+1116,oy+292,34,34,1,1,1,1);
        const char *name = h->active_rule_id <= RFX_RULE_LAST_CALL ? rules[h->active_rule_id] : "?";
        if (h->active_rule_swap_cost > 0)
            snprintf(text,sizeof text,"%s (%u)",name,h->active_rule_swap_cost);
        else snprintf(text,sizeof text,"%s",name);
        tabletop_text(c,0,ox+1116,oy+(has_icon ? 322 : 296),12,1,.94f,.84f,text);
    }
}

static void draw_active_rule_ribbon(rfx_render_ctx_t *c, const rfx_hud_state_t *h, float x, float y)
{
    if (!h) return;
    unsigned id = h->active_rule_id == RFX_RULE_NONE ? c->v2.active_rule2_id : h->active_rule_id;
    if (id == RFX_RULE_NONE) return;
    const bool german = rfx_render_has_ui_extras(c) ? c->menu_german : c->trick_german;
    tabletop_text(c, 0, x + 124.f, y, 13.f, 1.f, 1.f, 1.f,
                  german ? "Femmes Täuschung" : "Femme's Deception");
    if (c->ui_chrome[45]) draw_chrome(c, 45, x, y + 16.f, 260.f, 30.f, .98f, .04f, .44f, 1.f);
    else rect(x, y + 16.f, 260.f, 30.f, .98f, .04f, .44f, 1.f);
    const char *name = id <= RFX_RULE_LAST_CALL ? rules[id] : "?";
    draw_centered_text(c, 0, x + 122.f, y + 31.f, 19.f, .05f, .02f, .04f, name);
    duel_help_badge(c, x + 242.f, y + 31.f);
}

static void tray_slot_label(rfx_render_ctx_t *c, const rfx_hud_state_t *h, unsigned i,
                            unsigned count, const char *drink, bool art, bool toast_mode)
{
    if (h->tray_consumed_mask & (1u<<i)) return;

    char text[32];
    float cx = tray_slot_x(h->match_phase,count,i);
    bool seen = (h->tray_revealed_mask & (1u<<i)) != 0;
    bool lineup = h->match_phase == RFX_PHASE_LINEUP_AND_CHANGE;
    bool glass_pick = h->match_phase == RFX_PHASE_GLASS_PICK;
    bool prep = h->match_phase == RFX_PHASE_PREP_CARDS;
    float focus = !toast_mode && glass_pick ? c->glass_focus_smooth[i] : 0.f;
    unsigned ferment = h->coaster_fermentation_turns[i];
    float cy = lineup ? 200.f : toast_mode ? 478.f : glass_pick ? 376.f : prep ? 222.f : 348.f;
    float height = lineup ? 66.f : toast_mode ? 74.f : glass_pick ? 78.f : prep ? 66.f : 40.f;
    if (seen && c->ui_chrome[21]) {
        draw_stylized_int(c,h->tray_intox_delta[i],cx,cy,height,focus);
    } else if (!seen && (lineup || glass_pick || prep || toast_mode) && c->ui_chrome[98]) {
        if (!c->ui_chrome[99]) focus = 0.f;
        if (focus < 1.f) {
            float w = height * 1.65f, h = height * 1.95f;
            draw_tex_mode(c,c->white,cx-w*.5f,cy-h*.5f,w,h,.98f,.98f,.58f,.26f*(1.f-focus),2.1f,0,2.0f,14.0f);
            draw_chrome_fit(c,98,cx,cy,1280,height,1.0f,.99f,.78f,1.f-focus);
        }
        if (focus > 0.f) {
            float qy = cy - 10.f * focus, qh = height * (1.f + .16f * focus);
            float w = qh * 2.1f, h = qh * 2.3f;
            draw_tex_mode(c,c->white,cx-w*.5f,qy-h*.5f,w,h,.98f,.06f,.38f,.30f*focus,2.1f,0,2.0f,14.0f);
            w = qh * 1.35f; h = qh * 1.6f;
            draw_tex_mode(c,c->white,cx-w*.5f,qy-h*.5f,w,h,1.0f,.24f,.52f,.48f*focus,2.1f,0,2.0f,14.0f);
            draw_chrome_fit(c,99,cx,qy,1280,qh,1.18f,.96f,1.06f,focus);
        }
    } else {
        if (seen) snprintf(text,sizeof text,"%d",h->tray_intox_delta[i]);
        else snprintf(text,sizeof text,"?");
        float size = lineup ? 56 : glass_pick || prep || toast_mode ? 62 : seen ? 42 : 52;
        float y = c->ui_fonts[1].ready && c->ui_fonts[1].tex ?
            prop_text_center_y(&c->ui_fonts[1],cy,size,text) : cy-3.5f*size/10.15f;
        tabletop_text(c,1,cx,y,size,focus_mix(1.f,.95f,focus),focus_mix(.94f,.09f,focus),
                      focus_mix(.68f,.28f,focus),text);
    }
    float label_y = lineup ? 104.f : toast_mode ? 664.f : glass_pick ? 576.f : 464.f;
    if (lineup && ferment) {
        float fy = label_y - 22.f * (float)(i & 1u);
        snprintf(text,sizeof text,"FERMENT %u",ferment);
        ui_shape(cx-56,fy,112,19,.06f,.03f,.05f,.83f,9,0,0);
        tabletop_text(c,0,cx,fy+2,13,1,.94f,.84f,text);
    } else if (!lineup && (seen || ferment || !art)) {
        const char *label;
        if (seen && ferment) {
            snprintf(text,sizeof text,"%s · FERMENT %u",drink,ferment);
            label = text;
        } else if (seen) label = drink;
        else if (ferment) {
            snprintf(text,sizeof text,"FERMENT %u",ferment);
            label = text;
        } else label = "UNKNOWN";
        bool compact = glass_pick || toast_mode;
        if (ferment || !art || !(glass_pick || prep || toast_mode))
            ui_shape(cx-82,label_y,164,compact ? 20 : 24,.06f,.03f,.05f,.86f,9,0,0);
        tabletop_text(c,0,cx,label_y+(compact ? 2 : 4),compact ? 14 : 15,1,.94f,.84f,label);
    }
    if ((lineup || seen) && i+1<count && (h->volatile_adjacency_mask & (1u<<i)))
        tabletop_text(c,1,(cx+tray_slot_x(h->match_phase,count,i+1))/2,lineup ? 296 : label_y+2,22,1,.80f,.14f,"*");
}

static void draw_duel_lineup_ui(rfx_render_ctx_t *c)
{
    char text[128];
    const bool german = rfx_render_has_ui_extras(c) ? c->menu_german : c->trick_german;
    if (c->ui_chrome[19]) draw_chrome(c,19,312,458,656,156,1,1,1,1);
    else rect(312,458,656,156,.06f,.03f,.05f,.85f);
    if (c->ui_chrome[54] || c->ui_chrome[45])
        draw_chrome(c,c->ui_chrome[45] ? 45 : 54,434,440,412,38,.98f,.04f,.42f,1);
    else rect(434,440,412,38,.98f,.04f,.42f,1);
    draw_centered_text(c,1,640,459,24,.05f,.02f,.04f,german ? "Challenge-Bonus" : "Challenge Bonus");
    snprintf(text,sizeof text,german ? "Basiswert : %u" : "Base Score : %u",c->ui_extra.challenge_base);
    draw_text(c,356,496,24.f/10.15f,1,1,1,1,text);
    snprintf(text,sizeof text,german ? "Gleiche Sorte : x %.1f" : "Type Bonus : x %.1f",c->ui_extra.challenge_mult_x10 / 10.0f);
    draw_text(c,600,496,24.f/10.15f,1,1,1,1,text);
    snprintf(text,sizeof text,german ? "Spezialschnaps : %u" : "House Special : %u",c->ui_extra.challenge_specials);
    draw_text(c,356,534,24.f/10.15f,1,1,1,1,text);
    draw_chrome_fit(c,12,816,540,54,54,1,1,1,1);
    snprintf(text,sizeof text,"+ %u",c->ui_extra.challenge_bonus);
    if (c->ui_fonts[1].ready && c->ui_fonts[1].tex)
        draw_prop_text(c,1,854,524,38,1,1,1,1,text);
    else draw_text(c,854,524,38.f/10.15f,1,1,1,1,text);
    duel_help_badge(c,938,480);
}

static void draw_duel_vfx(rfx_render_ctx_t *c, const rfx_hud_state_t *h, unsigned n)
{
    (void)h;
    unsigned kind = c->ui_extra.active_vfx_kind;
    if (kind >= 1 && kind <= 5 && c->vfx_bank.base && kind <= c->vfx_bank.count) {
        struct flipbook_desc *d = &c->vfx_bank.items[kind - 1];
        uint8_t frame = (uint8_t)(((unsigned)c->ui_extra.active_vfx_frame * d->frames) / 36u);
        upload_flipbook_frame(c,&c->vfx_bank,kind,frame);
        unsigned slot = (n && c->ui_extra.active_vfx_slot < n) ? c->ui_extra.active_vfx_slot : (n ? n / 2 : 0);
        float cx = n ? 640.f - 110.f * (float)n + 220.f * (float)slot + 110.f : 640.f;
        float w = kind == 1 ? 280.f : 320.f, hpx = kind == 1 ? 280.f : 240.f;
        draw_tex_tinted(c,c->vfx_bank.tex,cx-w*.5f,315.f-hpx*.5f,w,hpx,1,1,1,1);
    } else if (kind >= 6 && kind <= 7) {
        const bool german = rfx_render_has_ui_extras(c) ? c->menu_german : c->trick_german;
        rect(0,0,1280,720,0,0,0,.35f);
        draw_chrome_fit(c,55,640,320,260,260,1,1,1,1);
        if (c->ui_extra.active_vfx_frame < 28 && c->vfx_bank.base && c->vfx_bank.count >= 6) {
            uint8_t spin = (uint8_t)((c->ui_extra.active_vfx_frame / 2u) % c->vfx_bank.items[5].frames);
            upload_flipbook_frame(c,&c->vfx_bank,6,spin);
            draw_tex_tinted(c,c->vfx_bank.tex,530,210,220,220,1,1,1,1);
        } else {
            draw_chrome_fit(c,kind == 6 ? 58 : 59,640,320,220,220,1,1,1,1);
            draw_chrome(c,45,420,486,440,46,1,1,1,1);
            tabletop_text(c,0,640,498,20,.06f,.03f,.05f,kind == 6 ?
                (german ? "HIMMEL - WASSER (-3)" : "HEAVEN - WATER (-3)") :
                (german ? "H\xc3\x96LLE - H\xc3\x96LLENSPIRITUS (+9)" : "HELL - HELLSPIRYTUS (+9)"));
        }
    }
}

static void draw_duel_cutin(rfx_render_ctx_t *c)
{
    unsigned cutin = c->ui_extra.active_cutin_kind & 0x0fu;
    if (cutin >= 1 && cutin <= 9 && c->cutin_bank.base && cutin <= c->cutin_bank.count) {
        rect(0,0,1280,720,0,0,0,.48f);
        draw_chrome(c,54,140,104,1000,44,1,1,1,1);
        draw_chrome(c,54,140,572,1000,44,1,1,1,1);
        uint8_t raw_f = (uint8_t)((c->ui_extra.active_cutin_kind >> 4) & 0x0fu);
        uint8_t frames = c->cutin_bank.items[cutin - 1].frames;
        uint8_t f = frames ? (raw_f >= frames ? (uint8_t)(frames - 1u) : raw_f) : 0;
        upload_flipbook_frame(c,&c->cutin_bank,cutin,f);
        draw_tex_tinted(c,c->cutin_bank.tex,0,0,1280,720,1,1,1,1);
    }
}

#if !defined(RFX_BACKEND_KMSDRM)
#if defined(RFX_BACKEND_SDL3)
#include <SDL3/SDL.h>
#else
#include <SDL2/SDL.h>
#endif
#endif

static void draw_duel_phase_controls(rfx_render_ctx_t *c, const rfx_hud_state_t *h, unsigned n)
{
    c->duel_controls_hidden = false;
    c->duel_last_phase = h->match_phase;
    c->duel_last_tray_count = (uint8_t)n;
    c->duel_last_consumed_mask = h->tray_consumed_mask;
    if (h->match_phase != RFX_PHASE_LINEUP_AND_CHANGE) c->lineup_hover_hand = -1;
    const bool german = rfx_render_has_ui_extras(c) ? c->menu_german : c->trick_german;
    if (h->match_phase == RFX_PHASE_LINEUP_AND_CHANGE) {
        if (c->ui_extra.active_vfx_kind >= 6 && c->ui_extra.active_vfx_kind <= 7) {
            c->duel_controls_hidden = true;
            c->lineup_hover_hand = -1;
            return;
        }
        draw_duel_lineup_ui(c);
        draw_outlined_pill(c,1070,326,196,48,false,german ? "Hand" : "View Hand",21);
        menu_region(c, 1070, 326, 196, 48, RFX_POINTER_NO_ROW, RFX_POINTER_BACK);
        draw_choice_hand(c,true,-40,392,c->lineup_hover_hand == 0,german ? "Wechseln" : "Change",
                         h->free_changes_left ? 0 : (int)h->change_cost);
        draw_choice_hand(c,false,960,382,c->lineup_hover_hand != 0,german ? "Bestaetigen" : "Lock In",-1);
    } else if (h->match_phase == RFX_PHASE_PREP_CARDS) {
        draw_outlined_pill(c,964,304,224,48,false,german ? "Status" : "View Status",21);
        menu_region(c, 964, 304, 224, 48, RFX_POINTER_NO_ROW, RFX_POINTER_BACK);
        draw_choice_hand(c,false,944,402,c->prep_hover_card < 0,german ? "Waehlen" : "Pick a Shot",-1);
    } else if (h->match_phase == RFX_PHASE_GLASS_PICK) {
        draw_outlined_pill(c,1036,432,244,54,false,german ? "Status" : "View Status",22);
        menu_region(c, 1036, 432, 244, 54, RFX_POINTER_NO_ROW, RFX_POINTER_BACK);
        if (c->ui_chrome[14]) draw_chrome(c,14,416,608,448,60,1,1,1,.90f);
        else ui_shape(416,608,448,60,.06f,.03f,.05f,.90f,22,0,0);
        draw_centered_text(c,0,640,638,28,1,1,1,german ? "Waehlen" : "Choose");
    }
}

static bool is_femme_idle_clip(const rfx_hud_state_t *h)
{
    return h && h->active_reel_id == 0 &&
        (h->active_clip_id <= 3 || h->active_clip_id == 15 || h->active_clip_id == 16 ||
         (h->active_clip_id == 14 && h->active_bluff_emote != RFX_BLUFF_FLUSTERED));
}

static void draw_torn_panel(rfx_render_ctx_t *c, float x, float y, float w, float h, bool selected);
static void draw_wrapped_hint(rfx_render_ctx_t *c, float cx, float start_y, float max_w,
                              float px, const char *text);

static void draw_dialogue_banner(rfx_render_ctx_t *c, float x, float y, float w, float h)
{
    if (c->ui_chrome[14]) draw_chrome(c,14,x,y,w,h,1,1,1,.94f);
    else panel(x,y,w,h);
}

static void draw_crimson_ribbon(rfx_render_ctx_t *c, float x, float y, float w, float h, float b)
{
    if (c->ui_chrome[45]) draw_chrome(c,45,x,y,w,h,.98f,.04f,b,1);
    else rect(x,y,w,h,.34f,.035f,.12f,.96f);
}

static void draw_v2_tabletop_hud(rfx_render_ctx_t *c, const rfx_hud_state_t *h)
{
    const rfx_v2_state_t *v2 = &c->v2;
    const bool prep = h->match_phase == RFX_PHASE_PREP_CARDS;
    char text[96];
    if (v2->active_rule2_id && h->active_rule_id != RFX_RULE_NONE) {
        const unsigned id = v2->active_rule2_id;
        if (id < 16) {
            const float x = prep ? 76.f : 24.f;
            const float y = prep ? 178.f : 122.f;
            const float w = prep ? 260.f : 276.f;
            const float max_width = w - 28.f;
            draw_crimson_ribbon(c,x,y,w,34,.44f);
            snprintf(text,sizeof text,"2ND RULE: %s",rules[id]);
            const float width = ui_text_width(c,16,text);
            draw_centered_text(c,0,x+w*.5f,y+17,width > max_width ? 16*max_width/width : 16,1,.94f,.84f,text);
        }
    }
    if (v2->speed_clock_sec > 0) {
        const float ratio = fmaxf(0.0f,fminf(1.0f,v2->turn_clock_ms / (v2->speed_clock_sec * 1000.0f)));
        const bool urgent = v2->turn_clock_ms < 3000;
        const unsigned bar = urgent ? 18 : 17;
        const float cy_off = prep ? 50.f : 0.f;
        draw_dialogue_banner(c,452,6+cy_off,376,30);
        if (ratio > 0) {
            if (c->ui_chrome[bar]) draw_chrome(c,bar,464,12+cy_off,352*ratio,18,1,1,1,1);
            else rect(464,12+cy_off,352*ratio,18,.95f,urgent ? .12f : .72f,urgent ? .18f : .24f,.95f);
        }
        snprintf(text,sizeof text,"%.1fs",v2->turn_clock_ms / 1000.0f);
        ui_shape(608,10+cy_off,64,22,.04f,.02f,.05f,.72f,8,0,0);
        draw_centered_text(c,0,641,22+cy_off,16,.06f,.025f,.05f,text);
        draw_centered_text(c,0,640,21+cy_off,16,1,1,1,text);
    }
    if (v2->ai_tell_emote >= 1 && v2->ai_tell_emote <= 4 && h->match_phase == RFX_PHASE_GLASS_PICK) {
        static const char *const tells[] = {"TELL: SMIRK", "TELL: BORED", "TELL: EXCITED", "TELL: FLUSTERED"};
        draw_outlined_pill(c,28,164,214,32,false,tells[v2->ai_tell_emote - 1],15);
    }
    if (v2->reverse_boss_active) {
        draw_dialogue_banner(c,24,612,456,40);
        draw_centered_text(c,0,252,632,16,1,.94f,.84f,"YOU ARE FEMME (BOSS)  [1-4] BLUFF  [A/D] GLASS");
        if (h->match_phase == RFX_PHASE_RESOLUTION_AND_RULES) {
            draw_dialogue_banner(c,24,544,456,62);
            snprintf(text, sizeof text, "[W/S] RULE OPTION %u/3   [ENTER] CONFIRM",
                     (unsigned)(h->ui_cursor % 3u) + 1u);
            draw_centered_text(c,0,252,575,20,1,.94f,.84f,text);
        }
    }
    if (v2->crowd_vote_active && !prep) {
        const uint8_t *votes = v2->crowd_vote_counts;
        const unsigned total = (unsigned)votes[0] + votes[1] + votes[2];
        draw_dialogue_banner(c,974,608,284,48);
        snprintf(text,sizeof text,"CROWD VOTE  V1:%u  V2:%u  V3:%u",
                 (unsigned)votes[0],(unsigned)votes[1],(unsigned)votes[2]);
        draw_centered_text(c,0,1116,625,14,1,.94f,.84f,text);
        for (unsigned i = 0; i < 3; ++i) {
            const float x = 996 + i * 82;
            rect(x,639,74,5,.28f,.14f,.18f,1);
            if (total) rect(x,639,74.0f*votes[i]/total,5,.94f,.72f,.24f,1);
        }
    }
    if (v2->run_kind == 1) {
        static const struct { const char *title, *hint; } puzzles[24] = {
            {"Water Chaser", "Take water and leave Hellquila for Femme."},
            {"Leave the Nine", "Leave Hellspirytus on the tray."},
            {"Splash Between Two", "Drink the center glass to splash both ways."},
            {"Double Measure", "The weak glass is safe even when doubled."},
            {"Read the Middle", "Check the covered glass to find safe water."},
            {"Bless and Pass", "Bless Hellquila and leave it for Femme."},
            {"Skip the Sip", "Use Breakthrough to pass the turn without drinking."},
            {"Cool Enough to Splash", "Cool Off, then take the glass with two volatile edges."},
            {"Liver Insurance", "Doping makes one Hellquila survivable."},
            {"Two Sips, Two Splashes", "Double Fist lets you splash from both ends."},
            {"Triple Pour", "Stay on water while Femme takes the triple pour."},
            {"Return to Sender", "Reflect the nine-point pour with Pukey Kiss."},
            {"Twenty Coin Toll", "Budget 20 coins to bless the doubled Hellquila."},
            {"Break Through the Fog", "Pass the turn and let Ember Stopper cut the splash."},
            {"Half Her Intox", "Leave Astaquila for Femme once it is worth fourteen."},
            {"One Last Save", "Use Iron Stomach to survive your own Hellquila."},
            {"Exactly Last Call", "The doubled nine clears the overkill threshold exactly."},
            {"Chalice Against the Decree", "Kiss the Hellquila and let the chalice add the last point."},
            {"Last Call Kiss", "Reflect the center pour with both Buzz stacks and splash."},
            {"Cold Cash", "Cool Off for a refund, then spend it to bless the nine."},
            {"Ninety-Nine Proof", "Stack Double, Triple and a blessing on Astaquila."},
            {"Stopper and Liver", "Doping cuts your sip; the stopper cuts Femme's splash."},
            {"Last Call Through the Fog", "Bless the second nine, then discard the first and pass."},
            {"Tax to the Threshold", "An unpaid Check tax unlocks Pukey Kiss on Astaquila."},
        };
        const unsigned index = v2->puzzle_index;
        if (index < 1 || index > 24) return;
        const char *title = puzzles[index - 1].title;
        const float strip_x = prep ? 166.f : 276.f;
        const float strip_w = prep ? 654.f : 728.f;
        const float strip_y = v2->speed_clock_sec > 0 ? (prep ? 90.f : 38.f) : (prep ? 54.f : 10.f);
        draw_dialogue_banner(c,strip_x,strip_y,strip_w,34);
        snprintf(text,sizeof text,"PUZZLE #%02u/24 - %s   [R] RESET  [F2] HINT",index,title);
        const float max_tw = strip_w - 36.f;
        const float tw = ui_text_width(c,18,text);
        const float tpx = tw > max_tw ? 18.f * max_tw / tw : 18.f;
        draw_centered_text(c,0,strip_x+strip_w*.5f,strip_y+17,tpx,1,.94f,.84f,text);
        if (v2->puzzle_hint_open) {
            draw_torn_panel(c,24,212,310,104,false);
            draw_centered_text(c,0,179,232,18,1,.84f,.58f,"HINT");
            draw_wrapped_hint(c,179,256,266,16,puzzles[index - 1].hint);
        }
        if (v2->puzzle_status == 1 || v2->puzzle_status == 2) {
            const bool solved = v2->puzzle_status == 1;
            rect(0,0,1280,720,0,0,0,.72f);
            draw_torn_panel(c,340,236,600,220,false);
            draw_centered_text(c,1,640,290,38,solved ? .06f : .95f,solved ? .96f : .22f,
                               solved ? .56f : .28f,solved ? "PUZZLE SOLVED!" : "PUZZLE FAILED");
            centered(c,336,2.4f,title);
            centered(c,398,1.8f,solved ? "[ENTER] NEXT PUZZLE   [ESC] PUZZLE LIST"
                                       : "[ENTER] RETRY   [ESC] PUZZLE LIST");
        }
    }
}

static void tabletop(rfx_render_ctx_t *c,const rfx_render_state_t *s,const rfx_hud_state_t *h,
                     uint8_t player_hand,float time_sec,bool rule_modal)
{
    const bool prep = h->match_phase == RFX_PHASE_PREP_CARDS;
    c->prep_card_count = 0;
    if (!prep || rule_modal) {
        c->prep_prev_phase = rule_modal ? RFX_PHASE_LINEUP_AND_CHANGE : h->match_phase;
        rfx_render_prep_clear_focus(c);
    }
    if (rule_modal) return;

    static const char *const drinks[]={"EMPTY","HELLMOUTH","HELLQUILA","WATER","HELLSPIRYTUS",
        "LUCIFABSINTHE","BELPHEMEAD","ASMORETTO","SATAVODKA","MAMMOTREAU","LEVIAVIT",
        "BEELZEBOURBON","ASTAQUILA"};
    static const char *const emotes[]={"","SMIRK","BORED (LOW ABV)","EXCITED (HIGH ABV)","FLUSTERED"};
    if (h->active_reel_id == RFX_VICTORY_REEL) {
        c->tray_motion.active = false;
        panel(932,29,318,76);
        LABEL(952,44,2,"FEMME %d/%d",s->femme_intox,s->femme_max_intox);
        LABEL(952,77,2,c->trick_german ? "DU %d/%d" : "YOU %d/%d",s->player_intox,s->player_max_intox);
        if (!h->victory_wait) {
            panel(422,625,436,45);
            centered(c,640,2,c->trick_german ? "A / ENTER  WEITER" : "A / ENTER  CONTINUE");
        }
        return;
    }
    const bool femme_reaction = h->active_reel_id == 0 &&
        (h->active_clip_id == 7 || (h->active_clip_id >= 256 && h->active_clip_id <= 260));
    const bool femme_idle = is_femme_idle_clip(h);
    const bool duel_cutscene = femme_reaction || h->active_reel_id == 7 ||
        (h->active_reel_id == 0 && !femme_idle && h->active_clip_id >= 4 && h->active_clip_id <= 33);
    const bool is_draw = rfx_match_is_draw(s,h);
    const bool result_pose = h->match_phase == RFX_PHASE_MATCH_OVER && !player_hand &&
        !femme_reaction && h->active_reel_id == 7 &&
        (is_draw ? h->active_clip_id == 525 : (h->active_clip_id == 512 || h->active_clip_id == 524));
    if (!h->pvp_connected_mask && (player_hand || (duel_cutscene && !result_pose))) {
        unsigned n = h->tray_count ? h->tray_count : s->tray_count;
        if (n > RFX_MAX_TRAY_SLOTS) n = RFX_MAX_TRAY_SLOTS;
        unsigned cursor = n && h->cursor_slot >= n ? n - 1 : h->cursor_slot;
        const bool styled = c->ui_chrome[11] || c->ui_chrome[15] || c->ui_fonts[1].ready;
        if (styled) tabletop_scores(c, s, h, false);
        draw_active_rule_ribbon(c, h, 32.f, 74.f);
        /* Keep remaining glasses on the tablecloth during toast/drink (matching original); clear them during Femme reactions. */
        if (player_hand != 0) {
            if (c->tray_texture) draw_tray_art(c, h, n, cursor, time_sec, true);
            for (unsigned i = 0; i < n; ++i)
                tray_slot_label(c, h, i, n,
                                h->tray_drink_ids[i] <= RFX_DRINK_ASTAQUILA ? drinks[h->tray_drink_ids[i]] : "?",
                                c->tray_texture != 0, true);
        } else {
            c->tray_motion.active = false;
        }
        draw_duel_vfx(c, h, n);
        return;
    }
    const bool lineup = h->match_phase == RFX_PHASE_LINEUP_AND_CHANGE;
    const bool match_over = h->match_phase == RFX_PHASE_MATCH_OVER;
    const bool show_banner = match_over || h->pvp_connected_mask != 0;
    const bool styled = c->ui_chrome[11] || c->ui_chrome[15] || c->ui_fonts[1].ready;
    c->duel_last_styled = styled || c->tray_texture != 0;
    unsigned n = h->tray_count ? h->tray_count : s->tray_count;
    if (n > RFX_MAX_TRAY_SLOTS) n = RFX_MAX_TRAY_SLOTS;
    unsigned cursor = n && h->cursor_slot >= n ? n-1 : h->cursor_slot;
    if (styled) tabletop_scores(c,s,h,true);
    if (!match_over) {
        if (c->tray_texture) draw_tray_art(c,h,n,cursor,time_sec,false);
        if (styled || c->tray_texture) {
            for (unsigned i=0;i<n;++i) {
                float cx = tray_slot_x(h->match_phase, n, i);
                bool seen = (h->tray_revealed_mask & (1u<<i)) != 0;
                float focus = h->match_phase == RFX_PHASE_GLASS_PICK ? c->glass_focus_smooth[i] : 0.f;
                float y = lineup ? 250 : h->match_phase == RFX_PHASE_GLASS_PICK ? 426 : prep ? 316 : 340;
                if (!c->tray_texture && !(h->tray_consumed_mask & (1u<<i))) {
                    float bw = lineup ? 68.f : 130.f;
                    choice(cx-bw*0.5f,y,bw,116,focus);
                    rect(cx-20,y+27-8.f*focus,40,72,seen ? .72f : .38f,seen ? .15f : .31f,.3f,1);
                }
                tray_slot_label(c,h,i,n,
                                h->tray_drink_ids[i] <= RFX_DRINK_ASTAQUILA ? drinks[h->tray_drink_ids[i]] : "?",
                                c->tray_texture != 0,false);
            }
        } else for (unsigned i=0;i<n;i++) {
            float x=640-110*(int)n+220*i+10;
            bool seen=h->tray_revealed_mask & (1u<<i);
            int abv=h->tray_intox_delta[i];
            unsigned id=h->tray_drink_ids[i];
            float focus = h->match_phase == RFX_PHASE_GLASS_PICK ? c->glass_focus_smooth[i] : cursor == i;
            choice(x,388,200,136,focus);
            if (h->tray_consumed_mask & (1u<<i)) {
                rect(x+3,391,194,130,0,0,0,.62f);
                draw_text(c,x+70,448,2,.65f,.59f,.61f,1,"EMPTY");
                continue;
            }
            LABEL(x+10,404,2,"%u %s",i+1,seen && id<=RFX_DRINK_ASTAQUILA ? drinks[id] : "UNKNOWN");
            float cup_y = 445.f - (h->match_phase == RFX_PHASE_GLASS_PICK ? 8.f * focus : 0.f);
            if (!seen) rect(x+15,cup_y,38,44,.38f,.31f,.44f,1);
            else if (abv<0) rect(x+15,cup_y,38,44,.14f,.58f,1,1);
            else if (abv>=9) rect(x+15,cup_y,38,44,1,.075f,.025f,1);
            else if (abv>=5) rect(x+15,cup_y,38,44,.72f,.015f,.14f,1);
            else rect(x+15,cup_y,38,44,1,.58f,.08f,1);
            rect(x+11,cup_y-7.f,46,6,1,1,1,seen && abv>5 ? 1 : .24f);
            if (seen) LABEL(x+68,454,2,"%+d ABV",abv);
            else LABEL(x+68,454,2,"? ABV");
            if (h->coaster_fermentation_turns[i]) {
                rect(x+8,495,184,24,.52f,.25f,.03f,1);
                LABEL(x+14,500,2,"FERMENT %u",h->coaster_fermentation_turns[i]);
            }
            if ((lineup || seen) && i+1<n &&
                (h->volatile_adjacency_mask & (1u<<i))) {
                rect(x+209,414,3,88,1,.52f,.03f,1);
                draw_text(c,x+203,448,3,1,.8f,.14f,1,"*");
            }
        }
    }
    if (prep && c->ui_chrome[3]) {
        if (ui_count) flush_ui(c,1280,720,c->font);
        draw_chrome(c,3,0,0,1280,720,1,1,1,1);
    }
    if (!styled) {
        panel(20,14,1240,84);
        LABEL(110,32,2,"PLAYER %d/%d",s->player_intox,s->player_max_intox);
        LABEL(900,32,2,"FEMME %d/%d",s->femme_intox,s->femme_max_intox);
        meter(40,68,300,s->player_intox,s->player_max_intox);
        meter(900,68,340,s->femme_intox,s->femme_max_intox);
        LABEL(380,66,1.5f,"RULE %s  GAUGE %u/3  [R] SWAP %u",h->active_rule_id<=RFX_RULE_LAST_CALL ?
              rules[h->active_rule_id] : "?",h->rule_gauge,h->active_rule_swap_cost);
    }
    menu_badge_at(c, prep ? 76.f : 38.f, prep ? 82.f : 28.f);
    menu_region(c, prep ? 76.f : 38.f, prep ? 82.f : 28.f, 76, 32, RFX_POINTER_NO_ROW, RFX_POINTER_BACK);
    draw_active_rule_ribbon(c, h, prep ? 76.f : 32.f, prep ? 126.f : 74.f);
    if (h->key_flags & 3) {
        unsigned key = (h->key_flags & 2) && c->ui_chrome[75] ? 75 : 74;
        if (key == 75 || (h->key_flags & 1))
            draw_chrome(c,key,36,310+sinf(time_sec*2.4f)*6.f,68,110,1,1,1,1);
    }
    /* Match the original clean tabletop HUD in Prep/Pick by default, while keeping coins visible
     * in Lineup, whenever Trick Tax applies in Prep, or when the optional odds HUD is toggled on. */
    if (lineup || (h->ui_flags & RFX_UI_ODDS_HUD) || (prep && (h->active_rule_id == RFX_RULE_TRICK_TAX || c->v2.active_rule2_id == RFX_RULE_TRICK_TAX))) {
        char text[16];
        const float coin_y = prep ? 184.f : 154.f;
        if (c->ui_chrome[11]) draw_chrome(c,11,0,coin_y,256,64,1,1,1,1);
        else {
            rect(0,coin_y,256,64,.06f,.03f,.05f,.85f);
            draw_chrome_fit(c,12,198,coin_y + 32.f,72,72,1,1,1,1);
        }
        snprintf(text,sizeof text,"%u",s->coins);
        draw_centered_text(c,1,112,coin_y + 32.f,34,1,.94f,.75f,text);
        duel_help_badge(c,224,coin_y - 2.f);
    }
    if (show_banner) phase_banner(c,h,player_hand,femme_reaction,is_draw);
    if (h->active_bluff_emote!=RFX_BLUFF_NONE && h->active_bluff_emote<=RFX_BLUFF_FLUSTERED) {
        if (styled) {
            panel(992,326,248,40);
            tabletop_text(c,0,1116,334,20,1,.94f,.84f,emotes[h->active_bluff_emote]);
        } else {
            panel(1000,146,260,40);
            LABEL(1020,158,2,"%s",emotes[h->active_bluff_emote]);
        }
    }
    if (!styled && (h->ui_flags & RFX_UI_ODDS_HUD)) odds_hud(c,s,h,n,146);
    if (!match_over) {
        if (prep) {
            static const char *const card_display_names[] = {
                [RFX_CARD_CHECK] = "Check", [RFX_CARD_COOL_OFF] = "Cool Off",
                [RFX_CARD_DEMONS_BLESSING] = "Demon's Blessing", [RFX_CARD_HEAVEN_OR_HELL] = "Heaven or Hell",
                [RFX_CARD_DOPING] = "Doping", [RFX_CARD_RESETTING_SHOT] = "Resetting Shot",
                [RFX_CARD_DOUBLE_FIST] = "Double Fist", [RFX_CARD_BELL_OF_CONFUSION] = "Bell of Confusion",
                [RFX_CARD_BREAKTHROUGH] = "Breakthrough", [RFX_CARD_PUKEY_KISS] = "Pukey Kiss",
            };
            static const char *const descriptions[] = {
                [RFX_CARD_CHECK] = "Light a fire to check the contents of a glass.",
                [RFX_CARD_COOL_OFF] = "Cool down your intoxication.",
                [RFX_CARD_DEMONS_BLESSING] = "Swap a drink in the tray.",
                [RFX_CARD_HEAVEN_OR_HELL] = "Flip fate between Water and Hellspirytus.",
                [RFX_CARD_DOPING] = "Boost your next drink's power.",
                [RFX_CARD_RESETTING_SHOT] = "Shuffle the remaining glasses.",
                [RFX_CARD_DOUBLE_FIST] = "Double the next shot's effect.",
                [RFX_CARD_BELL_OF_CONFUSION] = "Confuse your opponent's pick.",
                [RFX_CARD_BREAKTHROUGH] = "Pierce through the turn limit.",
                [RFX_CARD_PUKEY_KISS] = "Share the intoxication burden.",
            };
            const unsigned cards = h->hand_count < RFX_MAX_HAND_CARDS ? h->hand_count : RFX_MAX_HAND_CARDS;
            /* 1:1 UE5 parity: turn start and card play default to "Pick a Shot" with the
             * bottom popup hidden until mouse hover or navigation calls rfx_render_prep_focus_card. */
            bool reset_hover = c->prep_prev_phase != RFX_PHASE_PREP_CARDS || cards != c->prep_prev_hand_count;
            if (reset_hover)
                rfx_render_prep_clear_focus(c);
            else if (h->ui_cursor != c->prep_prev_cursor)
                c->prep_hover_card = h->ui_cursor < cards ? (int8_t)h->ui_cursor : -1;
            if (c->prep_hover_card >= (int8_t)cards) rfx_render_prep_clear_focus(c);
            c->prep_prev_phase = RFX_PHASE_PREP_CARDS;
            c->prep_prev_cursor = h->ui_cursor;
            c->prep_prev_hand_count = (uint8_t)cards;
            c->prep_card_count = (uint8_t)cards;
            float hand_hover = 0.f;
            for (unsigned i = 0; i < cards; ++i) {
                c->prep_hover[i] = damp_focus(c->prep_hover[i], (int)i == c->prep_hover_card,
                                             reset_hover ? 1.f : c->focus_step);
                hand_hover += c->prep_hover[i];
            }
            hand_hover = fminf(1.f, hand_hover);

            if (cards > 0) {
                const bool card_focused = c->prep_hover_card >= 0 && (unsigned)c->prep_hover_card < cards;
                const unsigned sel = card_focused ? (unsigned)c->prep_hover_card : cards;
                for (unsigned pass=0; pass<2; ++pass) for (unsigned i=0; i<cards; ++i) {
                    if ((i == sel) != (pass == 1)) continue;
                    unsigned cid = h->hand_card_ids[i];
                    float t = (float)i - (float)(cards - 1) * 0.5f;
                    float step_x = cards <= 1 ? 0.f : fminf(152.f, 592.f / (float)(cards - 1));
                    float cx = 518.f + t * step_x;
                    float hover = c->prep_hover[i];
                    float scale = focus_mix(1.f, 1.06f, hover);
                    if (!c->trick_catalog) {
                        float w = 88.f * scale, hpx = 99.f;
                        float x = cx - w * 0.5f;
                        float y = 424.f - 8.f * hover;
                        c->prep_card_boxes[i] = (struct prep_card_box){cx, y + hpx * 0.5f, w, hpx, 0.f};
                        choice(x, y, w, hpx, hover);
                        tabletop_text(c, 0, cx, y+44, 13, 1, .94f, .84f, cid <= RFX_CARD_PUKEY_KISS ? card_names[cid] : "?");
                        char idx_str[8];
                        snprintf(idx_str,sizeof idx_str,"%u",(i+1)%10);
                        rect(x+4,y+4,22,22,.03f,.02f,.03f,.90f);
                        tabletop_text(c,0,x+15,y+5,16,1,.94f,.84f,idx_str);
                        continue;
                    }

                    unsigned ccat = 0;
                    while (ccat < TRICK_CARD_COUNT && trick_order[ccat] != cid) ++ccat;
                    unsigned crank = cid && cid <= RFX_CARD_PUKEY_KISS ? h->earned_card_levels[cid-1] : 0;
                    if (crank > TRICK_RANK_COUNT) crank = TRICK_RANK_COUNT;
                    unsigned ctex = crank && ccat < TRICK_CARD_COUNT ?
                        TRICK_FIRST_TEXTURE + ccat * TRICK_RANK_COUNT + crank - 1 : TRICK_BACK_TEXTURE;
                    float angle = cards == 1 ? -0.025f : t * fminf(0.115f, 0.54f / (float)(cards - 1)) - 0.02f;
                    float cy = 562.f;
                    if (cards >= 3) {
                        float norm_t = t / ((float)(cards - 1) * 0.5f);
                        cy += 12.f + norm_t * norm_t * 16.f;
                    }
                    cy -= 28.f * hover;
                    float w = 148.f * scale, hpx = 262.f * scale;
                    c->prep_card_boxes[i] = (struct prep_card_box){cx, cy, w, hpx, angle};
                    if (c->textures[ctex]) {
                        draw_rotated_rect_tinted(c,c->white,cx+5.f,cy+7.f,w+2.f,hpx+2.f,angle,0.f,0.f,0.f,.45f);
                        if (hover > 0.f)
                            draw_rotated_rect_tinted(c,c->white,cx,cy,w+4.f,hpx+4.f,angle,.95f,.90f,.76f,.38f*hover);
                        float r = focus_mix(focus_mix(1.02f,.94f,hand_hover),1.08f,hover);
                        float g = focus_mix(focus_mix(1.01f,.93f,hand_hover),1.05f,hover);
                        float b = focus_mix(focus_mix(1.02f,.95f,hand_hover),1.05f,hover);
                        draw_rotated_rect_tinted(c,c->textures[ctex],cx,cy,w,hpx,angle,r,g,b,1.f);
                    } else {
                        choice(cx-w*.5f,cy-hpx*.5f,w,hpx,hover);
                    }
                }

                if (card_focused) {
                    unsigned id = h->hand_card_ids[sel];
                    unsigned cat = 0;
                    while (cat < TRICK_CARD_COUNT && trick_order[cat] != id) ++cat;
                    unsigned rank = id && id <= RFX_CARD_PUKEY_KISS ? h->earned_card_levels[id-1] : 0;
                    if (rank > TRICK_RANK_COUNT) rank = TRICK_RANK_COUNT;
                    unsigned level = rank ? rank : 1;
                    const bool german = rfx_render_has_ui_extras(c) ? c->menu_german : c->trick_german;
                    if (c->ui_chrome[19]) draw_chrome(c,19,312,572,656,138,1,1,1,.96f);
                    else panel(312,572,656,138);
                    draw_centered_text(c,0,640,585,15,1,1,1,german ? "Rauschtricks" : "Drunken Deception");
                    unsigned ribbon = c->ui_chrome[20] ? 20 : 45;
                    if (c->ui_chrome[ribbon]) draw_chrome(c,ribbon,446,598,388,26,.04f,.96f,.52f,1);
                    else rect(446,598,388,26,.04f,.96f,.52f,1);
                    char text[64];
                    snprintf(text,sizeof text,"%s Lv. %u",id <= RFX_CARD_PUKEY_KISS && card_display_names[id] ? card_display_names[id] : "?",level);
                    draw_centered_text(c,0,640,611,22,.04f,.02f,.04f,text);
                    const char *description = id <= RFX_CARD_PUKEY_KISS ? descriptions[id] : NULL;
                    const char *desc_text = description ? description : "Use a Drunken Deception card.";
                    if (c->ui_fonts[0].ready && c->ui_fonts[0].tex)
                        draw_prop_text(c,0,336,638,21,.04f,.96f,.52f,1,desc_text);
                    else
                        draw_centered_text(c,0,640,648,21,.04f,.96f,.52f,desc_text);
                    int required = c->trick_catalog && cat < TRICK_CARD_COUNT ?
                        (int8_t)c->trick_catalog[8 + cat * (1 + TRICK_RANK_COUNT) + level] : 1;
                    if (required < 0) required = s->player_max_intox + required;
                    if (h->active_rule_id == RFX_RULE_BRAIN_FOG || c->v2.active_rule2_id == RFX_RULE_BRAIN_FOG) required += 20;
                    if (c->bar_soul.next_round_buff_mask & 1u) required -= 3;
                    if (required < 0) required = 0;
                    if (h->active_rule_id == RFX_RULE_TRICK_TAX || c->v2.active_rule2_id == RFX_RULE_TRICK_TAX) {
                        unsigned mult = (h->active_rule_id == RFX_RULE_TRIPLE || c->v2.active_rule2_id == RFX_RULE_TRIPLE) ? 3u :
                            (h->active_rule_id == RFX_RULE_DOUBLE || c->v2.active_rule2_id == RFX_RULE_DOUBLE) ? 2u : 1u;
                        unsigned tax = (c->v2.run_kind == 1 ? 10u : 100u) * mult;
                        snprintf(text,sizeof text,german ? "Erforderliche Trunkenheit : %d   Steuer : %u Muenzen" : "Required Intoxication : %d   Tax : %u coins",required,tax);
                    } else snprintf(text,sizeof text,german ? "Erforderliche Trunkenheit : %d" : "Required Intoxication : %d",required);
                    draw_centered_text(c,0,640,690,16,1,1,1,text);
                    duel_help_badge(c,930,606);
                }
            }
        }
        draw_duel_phase_controls(c,h,n);
    }
    if (styled && (h->ui_flags & RFX_UI_ODDS_HUD)) odds_hud(c,s,h,n,310);
    if (h->pvp_connected_mask || (h->ui_flags & RFX_UI_ODDS_HUD)) {
        if (styled) {
            panel(20,662,350,42);
            LABEL(28,676,1.3f,"SEED %.8s  PIN %04u  PVP 0X%02X",h->seed_code,h->pvp_pin,h->pvp_connected_mask);
        } else {
            panel(20,662,712,42);
            LABEL(40,676,2,"SEED %.8s",h->seed_code);
            LABEL(300,676,2,"PIN %04u",h->pvp_pin);
            LABEL(548,676,2,"PVP 0X%02X",h->pvp_connected_mask);
        }
    }
    draw_duel_vfx(c,h,n);
    draw_v2_tabletop_hud(c,h);
}

static void minimap(rfx_render_ctx_t *c,const rfx_render_state_t *s)
{
    // World X/Z positions from Bar3D.Step_Movement.
    static const struct { float x,z; const char *name; } marks[3][6]={
        {{0,0,"STOOL"},{-4.5f,0,"MIRROR"},{-4,3.5f,"ART"},{2,0,"BARFLIES"},
         {4.5f,-2,"WC"},{4.5f,2,"ROOM"}},
        {{-2.5f,0,"MIRROR"},{0,2.5f,"ART"},{2.5f,1,"STAIRS"},{0,-2.5f,"BAR"}},
        {{-2.5f,0,"ART"},{2.5f,0,"BED"}}
    };
    unsigned room=s->scene_mode-RFX_SCENE_BAR3D;
    bool imported = room == 0 && c->bar_navigation;
    float sx = 96 / (room ? 3.0f : imported ? 7.0f : 5.0f);
    float sz = 76 / (room ? 3.0f : imported ? 3.0f : 4.0f);
    float z_offset = imported ? 1.6f : 0.0f;
    panel(1044,80,216,176);
    rect(1056,168,192,1,.42f,.19f,.24f,1);
    rect(1152,92,1,152,.42f,.19f,.24f,1);
    for (unsigned i=0;i<6 && marks[room][i].name;i++) {
        const char *name=marks[room][i].name;
        float mark_x = imported ? c->bar_markers[i][0] : marks[room][i].x;
        float mark_z = imported ? c->bar_markers[i][1] : marks[room][i].z;
        float x = 1152 + sx * mark_x, y = 168 + sz * (mark_z + z_offset);
        float width=7.5f*strlen(name);
        float left=fminf(1252-width,fmaxf(1052,x-width/2));
        rect(x-3,y-3,6,6,.96f,.28f,.36f,1);
        draw_text(c,left,y+(i==3 && !room ? -19 : 8),1.25f,1,.9f,.83f,1,name);
    }
    float x=1152+fminf(96,fmaxf(-96,sx*s->cam_pos[0]));
    float y=168+fminf(76,fmaxf(-76,sz*(s->cam_pos[2] + z_offset)));
    rect(x-7,y-7,14,14,.08f,.02f,.03f,1);
    rect(x-5,y-5,10,10,1,.83f,.09f,1);
}

static void zones(rfx_render_ctx_t *c,const rfx_render_state_t *s,const rfx_hud_state_t *h)
{
    static const char *const locations[]={"PANDEMONIUM","RESTROOM","ROOM"};
    static const char *const prompts[]={"","Sit","Wall Mirror","Armor Triptych","Talk",
        "Restroom Door","Room Door","Restroom Mirror","Restroom Triptych","Crimson Stairs",
        "Return to Bar","Room Triptych","Bed Exit","Black Bunny",
        "Inspect Stat Soul","Inspect Buff Soul","Bar Tab Relic Shop"};
    static const char *const prompts_de[]={"","Hinsetzen","Wandspiegel","Ruestungstriptychon","Reden",
        "Toilettentuer","Zimmertuer","Toilettenspiegel","Toilettentryptychon","Purpurtreppe",
        "Zurueck zur Bar","Zimmertriptychon","Bett verlassen","Schwarzer Hase",
        "Status-Seele ansehen","Staerke-Seele ansehen","Reliquien-Laden"};
    if (s->scene_mode == RFX_SCENE_BAR3D && c->bar_soul.next_round_buff_mask) {
        static const char *const buffs[][4] = {
            {"Blessed","Drunkard","Miser","Intolerant"},
            {"Gesegnet","Trunkenbold","Geizhals","Intolerant"},
        };
        float x = 38;
        for (unsigned i = 0; i < 4; ++i) {
            if (!(c->bar_soul.next_round_buff_mask & (1u << i))) continue;
            const char *name = buffs[c->trick_german][i];
            float width = ui_text_width(c,16,name) + 22;
            draw_outlined_pill(c,x,68,width+6,26,false,name,15);
            x += width + 12;
        }
    }
    const unsigned modal_flags = RFX_UI_BAR_DIALOGUE | RFX_UI_STOOL_MODAL | RFX_UI_FINAL_GLASSES;
    if (!(h->ui_flags & modal_flags) && !h->mirror_down_tuning) {
        menu_badge(c);
        menu_region(c,38,28,76,32,RFX_POINTER_NO_ROW,RFX_POINTER_BACK);
        if (s->scene_mode == RFX_SCENE_BAR3D || s->scene_mode == RFX_SCENE_RESTROOM3D || s->scene_mode == RFX_SCENE_ROOM3D) {
            const bool show_souls = c->bar_soul.search_capacity > 0;
            const float x = show_souls ? 964.f : 1120.f, w = show_souls ? 296.f : 140.f;
            if (c->ui_chrome[14]) draw_chrome(c,14,x,24,w,show_souls ? 46 : 44,1,1,1,.92f);
            else rect(x,24,w,show_souls ? 46 : 44,.033f,.02f,.028f,.92f);
            if (c->ui_chrome[12]) draw_chrome_fit(c,12,x+20,46,22,22,1,1,1,1);
            char status[64];
            snprintf(status,sizeof status,"%u",(unsigned)s->coins);
            draw_text(c,x+36,39,18.f/10.15f,1,.94f,.75f,1,status);
            if (show_souls) {
                const bool remaining = c->bar_soul.search_remaining > 0;
                const bool german = rfx_render_has_ui_extras(c) ? c->menu_german : c->trick_german;
                snprintf(status,sizeof status,german ? "SEELEN %u/%u" : "SOULS %u/%u",
                         (unsigned)c->bar_soul.search_remaining,(unsigned)c->bar_soul.search_capacity);
                draw_text(c,1080,39,16.f/10.15f,remaining ? 1.f : .95f,remaining ? .94f : .42f,remaining ? .75f : .42f,1,status);
            }
        }
        const char *label = NULL;
        if (s->scene_mode == RFX_SCENE_BAR3D && c->search_offer.focus)
            label = c->trick_german ? "Seele ansehen" : "Inspect Soul";
        else if (s->scene_mode == RFX_SCENE_BAR3D && c->search_offer.key)
            label = c->trick_german ? "Seele am Spiegel" : "Soul at Mirror";
        else if (h->prompt_enabled && h->prompt_id && h->prompt_id < sizeof prompts / sizeof prompts[0]) {
            if (s->scene_mode == RFX_SCENE_RESTROOM3D && h->prompt_id == 7 &&
                (c->bar_soul.stat_spot_mask & 8u))
                label = c->trick_german ? "Verfluchte Seele (10)" : "Cursed Soul (10c)";
            else
                label = c->trick_german ? prompts_de[h->prompt_id] : prompts[h->prompt_id];
        }
        if (label) {
            float lw = ui_text_width(c, 22, label);
            float bw = fmaxf(252.f, lw + 128.f);
            float bx = 640.f - bw * 0.5f;
            float kx = 640.f - (38.f + lw) * 0.5f;
            if (c->ui_chrome[14]) draw_chrome(c, 14, bx, 566, bw, 42, 1, 1, 1, .92f);
            else rect(bx, 566, bw, 42, .033f, .02f, .028f, .92f);
            draw_keycap(c, kx, 574, 24, 26, "E");
            draw_text(c, kx + 38.f, 576, 22.f / 10.15f, 1, 1, 1, 1, label);
        } else if (s->scene_mode == RFX_SCENE_BAR3D) {
            if (c->ui_chrome[14]) draw_chrome(c,14,24,646,260,42,1,1,1,.92f);
            else rect(24,646,260,42,.033f,.02f,.028f,.92f);
            static const char *const keys[]={"W","A","S","D"};
            for (unsigned k=0;k<4;k++) draw_keycap(c,42+31*k,654,26,26,keys[k]);
            draw_text(c,174,658,20.f/10.15f,1,1,1,1,"Move");
        }
        if (h->ui_flags & RFX_UI_ODDS_HUD) {
            minimap(c,s);
            panel(1044,260,216,83);
            unsigned rabbit_mask = c->rabbits.mask ? c->rabbits.mask : 0xffu;
            LABEL(1058,272,1.4f,"%s",locations[s->scene_mode-RFX_SCENE_BAR3D]);
            LABEL(1058,295,1.4f,"TRIPTYCH %u/3",h->triptych_progress);
            LABEL(1058,318,1.4f,"BLACK BUNNY %u/%u",
                  (unsigned)__builtin_popcount(h->bunny_spots_mask & rabbit_mask),
                  (unsigned)__builtin_popcount(rabbit_mask));
        }
    }
    if (h->ui_flags & RFX_UI_BAR_DIALOGUE) {
        rect(174,507,932,173,.055f,.035f,.055f,.97f);
        rect(174,507,932,3,.94f,.65f,.34f,1);
        if (!h->ui_cursor || h->ui_cursor > c->bar_text_lines) {
            LABEL(208,532,3,"A regular at the counter");
            LABEL(208,574,2,"I listen to the glasses. The one nobody reaches for");
            LABEL(208,599,2,"usually has the best story. Here, try my tip next round.");
        }
        rfx_key_dialogue_choice_t choices;
        if (openreflux_ada_query_key_choice(&choices) != RFX_OK || !choices.first)
            LABEL(793,645,2,c->bar_german ? "A / Enter   Weiter" : "A / Enter   Continue");
        return;
    }
    if (h->ui_flags & (RFX_UI_STOOL_MODAL | RFX_UI_FINAL_GLASSES)) {
        begin_pointer_menu(c);
        const bool stage5_skip = (h->ui_flags & (RFX_UI_STOOL_MODAL | RFX_UI_FINAL_GLASSES)) == (RFX_UI_STOOL_MODAL | RFX_UI_FINAL_GLASSES);
        if (stage5_skip) {
            const bool german = rfx_render_has_ui_extras(c) ? c->menu_german : c->trick_german;
            const bool can_adv10 = h->round_index <= 88 && s->coins >= 800;
            const unsigned count = can_adv10 ? 4u : 3u;
            const char *labels[4] = {
                german ? "Naechste Runde herausfordern" : "Challenge the Next Round",
                german ? "5 Runden vorspringen (400 Muenzen)" : "Challenge 5 Rounds Ahead (400 coins)",
                can_adv10 ? (german ? "10 Runden vorspringen (800 Muenzen)" : "Challenge 10 Rounds Ahead (800 coins)") : (german ? "Weiter erkunden" : "Continue Exploring"),
                german ? "Weiter erkunden" : "Continue Exploring"
            };
            rect(308,148,664,444,.055f,.035f,.055f,.96f);
            rect(308,148,664,3,.94f,.65f,.34f,1);
            centered(c,176,2.4f,german ? "99 Duelle in der Hoelle" : "99 Showdowns in Hell");
            char status[64];
            snprintf(status,sizeof status,german ? "Runde %u/99   Muenzen %u" : "Round %u/99   Coins %u",(unsigned)h->round_index + 1u,(unsigned)s->coins);
            centered(c,218,1.8f,status);
            for (unsigned i = 0; i < count; ++i) {
                float y = 256 + i * 62;
                choice(344,y,592,50,h->ui_cursor == i);
                centered(c,y+17,1.7f,labels[i]);
                menu_region(c,344,y,592,50,(uint8_t)i,RFX_POINTER_ACTIVATE);
            }
            centered(c,556,1.5f,german ? "W S   Waehlen    Enter   Bestaetigen    Esc   Zurueck" : "W S   Move    Enter   Select    Esc   Back");
            return;
        }
        static const char *const door_choices[] = {
            "Open the door", "Close the door", "Stay and drink"
        };
        static const char *const glass_choices[] = {
            "Choose the left glass", "Choose the right glass"
        };
        const bool door = (h->ui_flags & RFX_UI_STOOL_MODAL) != 0;
        const char *const *labels = door ? door_choices : glass_choices;
        const unsigned count = door ? 3 : 2;
        rect(308,172,664,404,.055f,.035f,.055f,.96f);
        rect(308,172,664,3,.94f,.65f,.34f,1);
        centered(c,214,3,door ? "At the threshold" : "The last two glasses");
        for (unsigned i = 0; i < count; ++i) {
            float y = 282 + i * 70;
            choice(344,y,592,54,h->ui_cursor == i);
            centered(c,y+19,2,labels[i]);
            menu_region(c,344,y,592,54,(uint8_t)i,RFX_POINTER_ACTIVATE);
        }
        centered(c,529,1.8f,"D-pad / W S   Move    A / Enter   Select    B / Esc   Back");
        return;
    }
    if (!h->mirror_down_tuning) return;
    static const char *const names[]={"CURSED","LOST","CANDLES","VIRTUE"};
    unsigned active[]={h->active_cursed_count,h->active_lost_tier,h->active_candles,h->active_virtue_count};
    unsigned earned[]={h->earned_cursed_count,h->earned_lost_tier,h->earned_candles,h->earned_virtue_count};
    panel(304,142,672,430);
    LABEL(350,180,3,"MIRROR DOWN-TUNING");
    LABEL(740,224,2,"ACTIVE/EARNED");
    for (unsigned i=0;i<4;i++) {
        float y=264+i*72;
        choice(328,y-16,624,48,h->ui_cursor==i);
        LABEL(350,y,2,"%s",names[i]);
        meter(486,y,302,active[i],earned[i]);
        LABEL(830,y,2,"%u/%u",active[i],earned[i]);
    }
    centered(c,536,2,"[W/S] AXIS  [A/D] TUNE  [M/ESC] CLOSE");
}

static const char *const endings[]={"PERDITION","SELF POLLUTION","DARLING DIED",
        "PANDORA'S BOX","LUSSURIA","COCYTUS","BEHOLD HELL WITHIN","RIVEDER LE STELLE",
        "GODDESS REGAINED","PARADISE LOST","A TOAST TO HELL"};

static const uint8_t ending_thumb_map[11] = {0, 5, 4, 6, 1, 3, 7, 2, 8, 9, 10};

static void draw_gothic_frame(rfx_render_ctx_t *c, const char *heading)
{
    rect(0,0,1280,720,0,0,0,.78f);
    rect(54,52,1172,616,0,0,0,1);
    if (c->ui_chrome[3] && c->ui_chrome_w[3] >= 256) draw_chrome(c,3,0,0,1280,720,1,1,1,1);
    else {
        for (int i=0;i<2;i++) {
            float x=42+i*4, y=40+i*4, w=1196-i*8, h=640-i*8;
            rect(x,y,w,1,.70f,.70f,.73f,1); rect(x,y+h-1,w,1,.70f,.70f,.73f,1);
            rect(x,y,1,h,.70f,.70f,.73f,1); rect(x+w-1,y,1,h,.70f,.70f,.73f,1);
        }
    }
    if (!heading || !heading[0]) return;
    unsigned plaque = c->ui_chrome[86] ? 86 : 4;
    if (c->ui_chrome[plaque]) draw_chrome(c,plaque,328,1,624,160,1,1,1,1);
    if (c->ui_fonts[1].ready && c->ui_fonts[1].tex) {
        float x = 640 - measure_prop_text(c,1,38,heading)/2;
        float y = prop_text_center_y(&c->ui_fonts[1],45,38,heading);
        draw_prop_text(c,1,x+1.5f,y+1.5f,38,0,0,0,.9f,heading);
        draw_prop_text(c,1,x,y,38,.06f,.96f,.56f,1,heading);
    } else centered(c,25,2.4f,heading);
}

static void draw_torn_button(rfx_render_ctx_t *c, float x, float y, float w, float h,
                             bool selected, const char *label, float px_height)
{
    if (c->ui_chrome[7]) {
        if (selected) draw_chrome(c,7,x,y,w,h,.98f,.04f,.42f,1);
        else draw_chrome(c,7,x,y,w,h,.76f,.74f,.77f,.95f);
    } else choice(x,y,w,h,selected);
    float scale = px_height / (7.f * 1.45f);
    float tw = c->ui_fonts[0].ready && c->ui_fonts[0].tex ?
        measure_prop_text(c,0,px_height,label) : 6*scale*strlen(label);
    float tx = x+(w-tw)/2, ty = y+(h-px_height)/2;
    if (selected) draw_text(c,tx+1.5f,ty+1.5f,scale,0,0,0,.9f,label);
    if (selected || !c->ui_chrome[7]) draw_text(c,tx,ty,scale,1,.97f,.96f,1,label);
    else draw_text(c,tx,ty,scale,.08f,.05f,.08f,1,label);
}

static void ending_banner(rfx_render_ctx_t *c,unsigned id)
{
    char msg[96];
    snprintf(msg,sizeof msg,"ENDING #%02u UNLOCKED: %s",id,id && id<=RFX_ENDING_COUNT ? endings[id-1] : "?");
    rect(0,560,1280,160,.065f,.01f,.04f,.9f);
    rect(0,560,1280,5,.9f,.035f,.12f,1);
    if (id >= 1 && id <= 11) {
        unsigned slot = ending_thumb_map[id - 1];
        if (c->ending_thumbs[slot])
            draw_ending_thumb(c,slot,44,594,160,90,1,1,1,1);
    }
    centered(c,595,4,msg);
    centered(c,662,2,"[ESC] CONTINUE  [F1] FLOWCHART");
}

static void draw_ending_line(rfx_render_ctx_t *c, float y)
{
    if (ui_count) flush_ui(c, 1280, 720, c->font);
    const float instance[] = {192.f, y, BAR_TEXT_WIDTH, BAR_TEXT_HEIGHT,
                              1.f, .94f, .88f, 1.f, 1.f, 0, 0, 5.f};
    memcpy(ui_verts + ui_count++ * 12, instance, sizeof instance);
    flush_ui(c, 1280, 720, c->ending_line_tex);
}

static void draw_coverage_styled(rfx_render_ctx_t *c, GLuint tex, float x, float y, float w, float h,
                                 float r, float g, float b, float a, bool shadow)
{
    if (ui_count) flush_ui(c, 1280, 720, c->font);
    if (shadow) {
        const float drop[] = {x + 1.5f, y + 1.5f, w, h, 0, 0, 0, .9f * a, 1.f, 0, 0, 5.f};
        memcpy(ui_verts + ui_count++ * 12, drop, sizeof drop);
    }
    const float instance[] = {x, y, w, h, r, g, b, a, 1.f, 0, 0, 5.f};
    memcpy(ui_verts + ui_count++ * 12, instance, sizeof instance);
    flush_ui(c, 1280, 720, tex);
}

static void draw_ending_line_styled(rfx_render_ctx_t *c, float cy, float scale,
                                    float r, float g, float b, float a, bool shadow)
{
    float w = BAR_TEXT_WIDTH * scale, h = BAR_TEXT_HEIGHT * scale;
    draw_coverage_styled(c, c->ending_line_tex, 640 - w / 2, cy - h / 2, w, h, r, g, b, a, shadow);
}

static float ui_text_width(const rfx_render_ctx_t *c, float px, const char *label)
{
    if (c->ui_fonts[0].ready && c->ui_fonts[0].tex) return measure_prop_text(c, 0, px, label);
    unsigned count = 0;
    while (next_utf8_cp(&label)) ++count;
    return count * 6 * px / 10.15f;
}

static void ui_line_tinted(rfx_render_ctx_t *c, unsigned id, float x, float y,
                           float max_w, float max_h, float r, float g, float b, float a,
                           const char *fallback)
{
    float scale = fminf(max_w / BAR_TEXT_WIDTH, max_h / BAR_TEXT_HEIGHT);
    float dw = BAR_TEXT_WIDTH * scale, dh = BAR_TEXT_HEIGHT * scale;
    float dx = x + (max_w - dw) * .5f, dy = y + (max_h - dh) * .5f;
    GLuint tex = upload_ui_str(c, (uint16_t)id);
    if (tex)
        draw_coverage_styled(c, tex, dx, dy, dw, dh, r, g, b, a, false);
    else if (fallback) {
        float px = 20, tw = ui_text_width(c, px, fallback);
        draw_text(c, x + (max_w - tw) / 2, y + (max_h - px) / 2,
                  px / (7.f * 1.45f), r, g, b, a, fallback);
    }
}

static void ui_line_scaled(rfx_render_ctx_t *c, unsigned id, float cx, float cy, float scale,
                           float r, float g, float b, float a, const char *fallback)
{
    float w = BAR_TEXT_WIDTH * scale, h = BAR_TEXT_HEIGHT * scale;
    GLuint tex = upload_ui_str(c, (uint16_t)id);
    if (tex)
        draw_coverage_styled(c, tex, cx - w / 2, cy - h / 2, w, h, r, g, b, a, false);
    else if (fallback) {
        float px = 20, tw = ui_text_width(c, px, fallback);
        draw_text(c, cx - tw / 2, cy - px / 2, px / (7.f * 1.45f), r, g, b, a, fallback);
    }
}

static void draw_boot_notice(rfx_render_ctx_t *c)
{
    const float alpha = c->boot_notice_alpha / 255.0f;
    if ((!c->menu_german && c->ui_extra.language_index <= 1) || !c->ui_strings) {
        static const char *const lines[]={"A Request from Hell's Bar",
            "This game contains depictions of alcohol and drinking.",
            "When it comes to Hell's liquor, drink as much as you like.",
            "With real alcohol, however, please follow the law and enjoy it in moderation, at your own",
            "pace and within your limits.",
            "In your match against the demon, wager your soul if you must, but never your life.",
            "And now, cheers to Hell."};
        static const float ys[]={138,218,298,338,376,464,544};
        for (unsigned i=0;i<7;i++) {
            float px = i ? 27.f : 42.f;
            float r = i ? 1.f : .88f, g = i ? 1.f : .06f, b = i ? 1.f : .32f;
            if (c->ui_fonts[0].ready && c->ui_fonts[0].tex)
                draw_prop_text(c,0,184,ys[i],px,r,g,b,alpha,lines[i]);
            else draw_text(c,184,ys[i],px/10.15f,r,g,b,alpha,lines[i]);
        }
    } else {
        for (unsigned i=0;i<5;i++)
            ui_line_tinted(c,i+1,208, i ? 185+(i-1)*122 : 63,920,
                           920.f*BAR_TEXT_HEIGHT/BAR_TEXT_WIDTH,
                           i ? 1.f : .88f,i ? 1.f : .06f,i ? 1.f : .32f,alpha,NULL);
    }
}

static void draw_ending_scene(rfx_render_ctx_t *c, const rfx_ending_scene_t *es)
{
    static const char *const headings[4] = {"BAD END", "TRUE END?", "TRUE END", "HAPPY END"};
    bool show_card = (es->flags & 4u) != 0;
    bool show_death = (es->flags & 16u) != 0;
    bool full_mode = (es->flags & 1u) != 0;
    bool black_bg = (es->flags & 8u) != 0;
    const char *title = es->ending_id >= 1 && es->ending_id <= RFX_ENDING_COUNT
        ? endings[es->ending_id - 1] : NULL;

    if (show_card) {
        bool has_heading = upload_ending_line(c, es->heading_line_id);
        rect(54,52,1172,616,0,0,0,1);
        draw_gothic_frame(c, has_heading ? "" : headings[es->heading_kind < 4 ? es->heading_kind : 0]);
        if (has_heading) draw_ending_line_styled(c, 44.f, 1.25f, .06f, .96f, .56f, 1.f, true);
        if (upload_ending_line(c, es->call_line_id))
            draw_ending_line_styled(c, 108.f, 1.f, 1.f, .94f, .88f, 1.f, false);
        else if (es->ending_id == 1)
            draw_centered_text(c,0,640,122,23,1,.96f,.92f,"Now we're together forever, aren't we?");
        unsigned slot = (es->ending_id >= 1 && es->ending_id <= 11)
            ? ending_thumb_map[es->ending_id - 1]
            : es->ue_ending_idx;
        if (slot < ENDING_THUMB_SLOTS && c->ending_thumbs[slot])
            draw_tex_mode(c,c->ending_thumbs[slot],368,208,544,306,1,1,1,1,0,0,0,11.0f);
        if (upload_ending_line(c, es->title_line_id))
            draw_ending_line_styled(c, 566.f, 1.55f, .06f, .96f, .56f, 1.f, true);
        else if (title)
            tabletop_text(c, 1, 640, 548, 52, .06f, .96f, .56f, title);
    } else if (show_death) {
        rect(0,0,1280,720,0,0,0,1);
        if (upload_ending_line(c, es->title_line_id))
            draw_ending_line_styled(c, 344.f, 1.85f, .96f, .16f, .22f, 1.f, false);
        else if (title)
            tabletop_text(c, 1, 640, 320, 48, .96f, .16f, .22f, title);
        centered(c, 420, 1.5f, "[A / ENTER] CONTINUE");
    } else {
        if (upload_ending_panel(c, es->panel_id)) {
            rect(0,0,1280,720,0,0,0,1);
            bool inset = !full_mode && c->ui_chrome[3];
            float max_w = inset ? 1088.f : 1280.f, max_h = inset ? 576.f : 720.f;
            float scale = fminf(max_w / c->ending_panel_w, max_h / c->ending_panel_h);
            float w = c->ending_panel_w * scale, h = c->ending_panel_h * scale;
            draw_tex_tinted(c, c->ending_panel_tex, 640 - w / 2, 360 - h / 2, w, h, 1, 1, 1, 1);
            if (inset) draw_chrome(c, 3, 0, 0, 1280, 720, 1, 1, 1, 1);
        } else if (black_bg) {
            rect(0,0,1280,720,0,0,0,1);
        }
        if (upload_ending_line(c, es->line_id)) {
            if (es->caption_y_pct >= 20 && es->caption_y_pct <= 80) {
                draw_ending_line(c, 720.0f * es->caption_y_pct / 100.0f - 56.0f);
            } else {
                if (c->ui_chrome[14]) draw_chrome(c,14,128,546,1024,136,1,1,1,.94f);
                else rect(128,546,1024,136,.04f,.03f,.05f,.86f);
                draw_ending_line(c, 558);
            }
        }
        LABEL(1010,690,1.25f,"[A/ENTER] NEXT  [B/ESC] SKIP");
    }
    if (es->fade_alpha > 0) rect(0,0,1280,720,0,0,0,es->fade_alpha / 255.0f);
}

static void flowchart(rfx_render_ctx_t *c,const rfx_hud_state_t *h)
{
    begin_pointer_menu(c);
    static const char *const slots[]={"LV1","LV2","LV3","LV3 OK","KEYS","LV4","FINAL","STAIRS"};
    static const char hint[] = "[ARROWS] SELECT  [ENTER] LOAD / REPLAY  [ESC/F1] BACK";
    if (c->ending_thumbs[0] || c->ui_chrome[3]) {
        if (c->ui_chrome[3]) draw_gothic_frame(c,"11 ENDINGS");
        else { rect(0,0,1280,720,0,0,0,.9f); centered(c,45,2.5f,"11 ENDINGS"); }
        for (unsigned i=0;i<11;i++) {
            float x=110+(i%4)*270, y=92+(i/4)*142;
            unsigned slot = ending_thumb_map[i];
            bool open=(h->ending_unlocked_mask & (1u<<i)) != 0;
            bool focused = h->ui_cursor == 8 + i;
            bool selected = focused || h->selected_ending_id == i + 1;
            menu_region(c,x,y,248,130,8 + i,RFX_POINTER_ACTIVATE);
            rect(x,y,248,130,selected ? 1 : (open ? .12f : .25f),
                 selected ? .76f : (open ? .65f : .25f),selected ? .2f : (open ? .42f : .27f),1);
            rect(x+4,y+4,240,122,.08f,.07f,.09f,1);
            if (c->ending_thumbs[slot])
                draw_ending_thumb(c,slot,x+4,y+4,240,102,open ? 1 : .30f,open ? 1 : .25f,open ? 1 : .30f,open ? 1 : .90f);
            else { LABEL(x+12,y+42,1.5f,"#%02u",i+1); }
            rect(x+4,y+106,240,22,.03f,.025f,.03f,.95f);
            LABEL(x+9,y+109,1.35f,"#%02u %s",i+1,endings[i]);
            rect(x+161,y+8,78,19,0,0,0,.8f);
            LABEL(x+165,y+10,1.1f,"%s",open ? (focused ? "REPLAY" : "UNLOCKED") : "LOCKED");
        }
        for (unsigned i=0;i<RFX_SNAPSHOT_SLOTS;i++) {
            float x=110+i*134;
            choice(x,538,124,62,h->ui_cursor==i);
            menu_region(c,x,538,124,62,i,RFX_POINTER_ACTIVATE);
            LABEL(x+10,548,1.5f,"%s",slots[i]);
            LABEL(x+10,573,1.4f,"%s",h->snapshot_occupied_mask & (1u<<i) ? "SAVED" : "EMPTY");
        }
        centered(c,616,1.5f,hint);
        menu_region(c,754,612,162,36,RFX_POINTER_NO_ROW,RFX_POINTER_BACK);
        return;
    }
    // Branches follow Evaluate_* and Apply_Bar_Ending in openreflux-save.adb.
    static const char *const routes[]={"MATCH","BAR","STOOL","FINAL GLASSES","STAGE 5"};
    static const unsigned first[]={0,2,5,8,10,11};
    LABEL(24,24,2,"11 ENDINGS");
    LABEL(494,28,2,"STORY");
    rect(186,102,4,386,.74f,.44f,.24f,1);
    rect(458,36,26,3,.74f,.44f,.24f,1);
    rect(186,36,274,3,.74f,.44f,.24f,1);
    rect(186,36,4,68,.74f,.44f,.24f,1);
    for (unsigned row=0;row<5;row++) {
        float y=70+96*row;
        LABEL(18,y+25,2,"%s",routes[row]);
        rect(186,y+32,176+342*(first[row+1]-first[row]-1),3,.74f,.44f,.24f,1);
        for (unsigned i=first[row];i<first[row+1];i++) {
            float x=220+342*(i-first[row]);
            bool open=h->ending_unlocked_mask & (1u<<i);
            bool focused = h->ui_cursor == 8 + i;
            menu_region(c,x,y,316,68,8 + i,RFX_POINTER_ACTIVATE);
            if (focused || h->selected_ending_id == i + 1) rect(x-3,y-3,322,74,1,.76f,.3f,1);
            rect(x,y,316,68,open?.12f:.22f,open?.39f:.14f,open?.31f:.21f,1);
            LABEL(x+14,y+13,2,"#%02u %s",i+1,endings[i]);
            LABEL(x+14,y+40,2,"%s",open ? (focused ? "REPLAY" : "UNLOCKED") : "LOCKED");
        }
    }
    // Seen_Riveder also opens the no-fragment path to #07.
    rect(718,330,3,15,.95f,.6f,.2f,1);
    rect(718,343,346,3,.95f,.6f,.2f,1);
    rect(1062,330,3,15,.95f,.6f,.2f,1);
    LABEL(880,337,2,"<");
    LABEL(36,568,2,"BRANCH SNAPSHOTS");
    for (unsigned i=0;i<RFX_SNAPSHOT_SLOTS;i++) {
        float x=32+153*i;
        bool used=h->snapshot_occupied_mask & (1u<<i);
        choice(x,598,141,74,h->ui_cursor==i);
        menu_region(c,x,598,141,74,i,RFX_POINTER_ACTIVATE);
        LABEL(x+16,612,2,"%s",slots[i]);
        LABEL(x+16,642,2,"%s",used ? "SAVED" : "EMPTY");
    }
    centered(c,688,2,hint);
    menu_region(c,754,679,162,36,RFX_POINTER_NO_ROW,RFX_POINTER_BACK);
}

static void draw_trick_texture(rfx_render_ctx_t *c, unsigned id,
                               float x, float y, float width, float height)
{
    if (c->trick_catalog)
        draw_tex_tinted(c, c->textures[id], x, y, width, height, 1, 1, 1, 1);
}

static void trick_library(rfx_render_ctx_t *c, const rfx_hud_state_t *hud, const rfx_game_menu_state_t *menu)
{
    if (c->ui_chrome[3]) {
        draw_gothic_frame(c,c->trick_german ? "RAUSCHTRICKS" : "DRUNKEN DECEPTION");
        unsigned focus=menu->menu_cursor < TRICK_CARD_COUNT ? menu->menu_cursor : 0;
        for (unsigned i=0;i<TRICK_CARD_COUNT;i++) {
            float x=188+(i%5)*192, y=128+(i/5)*220;
            unsigned rank=hud->earned_card_levels[trick_order[i]-1];
            if (rank>TRICK_RANK_COUNT) rank=TRICK_RANK_COUNT;
            unsigned id=rank ? TRICK_FIRST_TEXTURE+i*TRICK_RANK_COUNT+rank-1 : TRICK_BACK_TEXTURE;
            if (i==focus) rect(x-4,y-4,120,206,.74f,.86f,.80f,.52f);
            rect(x,y,112,198,.08f,.05f,.08f,1);
            if (c->trick_catalog && c->textures[id]) draw_trick_texture(c,id,x,y,112,198);
            else LABEL(x+9,y+91,1.35f,"%s",rank ? card_names[trick_order[i]] : "???");
            menu_region(c,x,y,112,198,i,RFX_POINTER_ACTIVATE);
        }
        draw_torn_button(c,930,588,196,48,false,c->trick_german ? "ZURUECK" : "BACK",22);
        menu_region(c,930,588,196,48,RFX_POINTER_NO_ROW,RFX_POINTER_BACK);
        return;
    }
    rect(0,0,1280,720,0,0,0,.76f);
    panel(120,54,1040,609);
    LABEL(158,84,3,c->trick_german ? "RAUSCHTRICKS" : "DRUNKEN DECEPTION");
    unsigned focus = menu->menu_cursor < TRICK_CARD_COUNT ? menu->menu_cursor : 0;
    for (unsigned i = 0; i < TRICK_CARD_COUNT; ++i) {
        float x = 186 + (i % 5) * 186, y = 137 + (i / 5) * 225;
        choice(x,y,154,199,i == focus);
        menu_region(c,x,y,154,199,i,RFX_POINTER_ACTIVATE);
    }
    flush_ui(c,1280,720,c->font);
    for (unsigned i = 0; i < TRICK_CARD_COUNT; ++i) {
        float x = 186 + (i % 5) * 186, y = 137 + (i / 5) * 225;
        unsigned rank = hud->earned_card_levels[trick_order[i] - 1];
        if (rank > TRICK_RANK_COUNT) rank = TRICK_RANK_COUNT;
        unsigned id = rank ? TRICK_FIRST_TEXTURE + i * TRICK_RANK_COUNT + rank - 1 : TRICK_BACK_TEXTURE;
        if (c->trick_catalog && c->textures[id]) draw_trick_texture(c,id,x+27,y+8,100,180);
        else LABEL(x+9,y+91,1.35f,"%s",rank ? card_names[trick_order[i]] : "???");
    }
    centered(c,617,1.7f,c->trick_german ? "A / ENTER DETAILS   B / ESC ZURUECK" :
                                         "A / ENTER DETAILS   B / ESC BACK");
    menu_region(c,655,606,167,42,RFX_POINTER_NO_ROW,RFX_POINTER_BACK);
}

static void load_trick_captions(rfx_render_ctx_t *c, unsigned card)
{
    if (c->uploaded_trick == card + 1 || !c->trick_text) return;
    for (unsigned i = 0; i < TRICK_RANK_COUNT; ++i) {
        unsigned row = card * TRICK_RANK_COUNT + i + 1;
        if (!decode_bar_text(c->trick_text, TRICK_CARD_COUNT * TRICK_RANK_COUNT, (uint8_t)row)) return;
        upload_ui_coverage(c, &c->trick_captions[i], BAR_TEXT_WIDTH, BAR_TEXT_HEIGHT, bar_text_pixels);
    }
    c->uploaded_trick = (uint8_t)(card + 1);
}

static void trick_details(rfx_render_ctx_t *c, const rfx_hud_state_t *hud, const rfx_game_menu_state_t *menu)
{
    unsigned card = menu->menu_cursor < TRICK_CARD_COUNT ? menu->menu_cursor : 0;
    unsigned known = hud->earned_card_levels[trick_order[card] - 1];
    if (known > TRICK_RANK_COUNT) known = TRICK_RANK_COUNT;
    const bool german = c->trick_german;
    if (c->ui_chrome[3]) draw_gothic_frame(c,german ? "RAUSCHTRICKS" : "DRUNKEN DECEPTION");
    else {
        rect(0,0,1280,720,0,0,0,.76f);
        panel(63,47,1154,625);
        LABEL(98,81,3,german ? "RAUSCHTRICKS" : "DRUNKEN DECEPTION");
    }
    if (known) {
        unsigned preview = TRICK_PREVIEW_TEXTURE + card;
        if (c->trick_catalog && c->textures[preview]) draw_trick_texture(c,preview,118,256,160,160);
        else draw_trick_texture(c,TRICK_FIRST_TEXTURE + card * TRICK_RANK_COUNT + known - 1,116,198,160,283);
    }
    load_trick_captions(c, card);
    for (unsigned i = 0; i < TRICK_RANK_COUNT; ++i) {
        float y = 135 + i * 117;
        if (c->ui_chrome[19]) {
            draw_chrome(c,19,318,y,856,105,1,1,1,1);
            draw_chrome(c,45,327,y+6,111,36,.12f,.72f,.45f,1);
        } else panel(318,y,856,105);
        LABEL(336,y+15,1.4f,german ? "RANG %u" : "RANK %u",i+1);
        if (i >= known) {
            LABEL(447,y+27,2,"???");
            continue;
        }
        if (c->uploaded_trick == card + 1) {
            flush_ui(c,1280,720,c->font);
            const float instance[] = {444,y+2,725,89,1.f,.94f,.88f,1.f,0,0,0,5};
            memcpy(ui_verts + ui_count++ * 12, instance, sizeof instance);
            flush_ui(c,1280,720,c->trick_captions[i]);
        } else {
            LABEL(447,y+27,2,"%s",card_names[trick_order[card]]);
        }
        if (c->trick_catalog) {
            int required = (int8_t)c->trick_catalog[8 + card * (1 + TRICK_RANK_COUNT) + i + 1];
            if (required < 0)
                LABEL(335,y+78,1.2f,"LIMIT %d",required);
            else
                LABEL(335,y+78,1.2f,german ? "ALKOHOL %d" : "INTOX. %d",required);
        }
    }
    if (c->ui_chrome[3]) {
        draw_torn_button(c,950,594,180,46,false,german ? "ZURUECK" : "BACK",22);
        menu_region(c,950,594,180,46,RFX_POINTER_NO_ROW,RFX_POINTER_BACK);
    } else {
        centered(c,629,1.7f,german ? "A / ENTER  B / ESC ZURUECK" : "A / ENTER  B / ESC BACK");
        menu_region(c,641,617,140,43,RFX_POINTER_NO_ROW,RFX_POINTER_BACK);
    }
}

static void player_progress(rfx_render_ctx_t *c, const rfx_hud_state_t *h, float x, float y, float width)
{
    if (c->ui_fonts[1].ready && c->ui_fonts[1].tex) {
        char level[16];
        snprintf(level,sizeof level,"%u",h->player_level);
        draw_text(c,x,y+14,24.f/(7.f*1.45f),1,1,1,1,"LEVEL ");
        float off=c->ui_fonts[0].ready && c->ui_fonts[0].tex ? measure_prop_text(c,0,24,"LEVEL ") : 6*(24.f/(7.f*1.45f))*6;
        draw_prop_text(c,1,x+off,y,58,.06f,.96f,.56f,1,level);
        off+=measure_prop_text(c,1,58,level)+5;
        draw_text(c,x+off,y+14,24.f/(7.f*1.45f),1,1,1,1,"/20");
    } else LABEL(x,y,2.2f,"LEVEL %u / 20",h->player_level);
    if (h->next_level_xp) {
        float ratio=fminf(1.f,(float)h->player_xp/h->next_level_xp);
        if (c->ui_chrome[18]) draw_chrome(c,18,x,y+46,width,22,1,1,1,1);
        else rect(x,y+46,width,22,.28f,.22f,.28f,1);
        if (ratio>0) {
            if (c->ui_chrome[17]) draw_chrome(c,17,x,y+46,width*ratio,22,1,1,1,1);
            else rect(x,y+46,width*ratio,22,.19f,.73f,.60f,1);
        }
        char xp[48];
        snprintf(xp,sizeof xp,"%u / %u",h->player_xp,h->next_level_xp);
        const float scale = 16.f / (7.f * 1.45f);
        const float tx = x + (width - ui_text_width(c, 16, xp)) / 2;
        const float ty = c->ui_fonts[0].ready && c->ui_fonts[0].tex
            ? prop_text_center_y(&c->ui_fonts[0], y + 57, 16, xp)
            : y + 57 - 7 * scale / 2;
        draw_text(c, tx + 1, ty + 1, scale, .06f, .04f, .06f, .9f, xp);
        draw_text(c, tx, ty, scale, 1, 1, 1, 1, xp);
    }
}

struct soul_offer_details {
    const char *name, *effect;
    unsigned icon;
};

static struct soul_offer_details bar_soul_details(rfx_bar_soul_ui_t soul, bool german)
{
    static const char *const virtue[][7] = {
        {"BENEVOLENT","HOPEFUL","FAITHFUL","JUST","PRUDENT","COURAGEOUS","DISCIPLINED"},
        {"WOHLWOLLEND","HOFFNUNGSVOLL","GLAEUBIG","GERECHT","KLUG","MUTIG","DISZIPLINIERT"},
    };
    static const char *const lost[][3] = {
        {"LOST SOUL I","LOST SOUL II","LOST SOUL III"},
        {"VERLORENE SEELE I","VERLORENE SEELE II","VERLORENE SEELE III"},
    };
    static const char *const cursed[][3] = {
        {"CURSED SOUL I","CURSED SOUL II","CURSED SOUL III"},
        {"VERFLUCHTE SEELE I","VERFLUCHTE SEELE II","VERFLUCHTE SEELE III"},
    };
    static const char *const cursed_effect[][3] = {
        {"+5 Max Intox & +1 Free Change","+8 Max Intox & +1 Free Change","+12 Max Intox & +1 Free Change"},
        {"+5 Max. Rausch & +1 freier Tausch","+8 Max. Rausch & +1 freier Tausch",
         "+12 Max. Rausch & +1 freier Tausch"},
    };
    static const char *const buff[][4] = {
        {"BLESSED SOUL","DRUNKARD'S SOUL","MISER'S SOUL","INTOLERANT SOUL"},
        {"GESEGNETE SEELE","SEELE DES TRUNKENBOLDS","SEELE DES GEIZHALSES","INTOLERANTE SEELE"},
    };
    static const char *const buff_effect[][4] = {
        {"Next Round: +1 Card & -3 Req","Next Round: +6 Max Intox",
         "Next Round: Coins x2","Next Round: +1 Free Change"},
        {"Naechste Runde: +1 Karte & -3 Anforderung","Naechste Runde: +6 Max. Rausch",
         "Naechste Runde: Muenzen x2","Naechste Runde: +1 freier Tausch"},
    };
    if (!soul.soul_id) return (struct soul_offer_details){0};
    const unsigned i = soul.soul_id - 1;
    switch (soul.active_kind) {
    case 1:
        if (i < 7)
            return (struct soul_offer_details){virtue[german][i], german ?
                "+5 Max. Rausch (dauerhaft)" : "+5 Max Intoxication (Permanent)", 10};
        break;
    case 2:
        if (i < 3)
            return (struct soul_offer_details){lost[german][i], german ?
                "Wertet Check / Double-Fist / Cool Off auf" : "Upgrades Check / Double-Fist / Cool Off", 2};
        break;
    case 3:
        if (i < 3) return (struct soul_offer_details){cursed[german][i],cursed_effect[german][i],11};
        break;
    case 4:
        if (i < 4) return (struct soul_offer_details){buff[german][i],buff_effect[german][i],3};
        break;
    }
    return (struct soul_offer_details){0};
}

static void soul_offer_name(char *text, size_t size, bool german, const rfx_search_offer_ui_t *offer,
                            const char *bar_name)
{
    static const char *const english[] = {"PRIDEFUL SOUL", "SLOTHFUL SOUL", "LUSTFUL SOUL", "WRATHFUL SOUL", "GREEDY SOUL", "ENVIOUS SOUL", "GLUTTONOUS SOUL"};
    static const char *const deutsch[] = {"STOLZE SEELE", "TRAEGE SEELE", "WOLLUESTIGE SEELE", "ZORNIGE SEELE", "GIERIGE SEELE", "NEIDISCHE SEELE", "VOELLEREI-SEELE"};
    static const char *const ranks[] = {"I", "II", "III", "IV", "V"};
    if (bar_name) {
        snprintf(text,size,"%s",bar_name);
    } else if (offer->key == 1) {
        snprintf(text,size,"%s",german ? "SILBERSCHLUESSEL" : "SILVER KEY");
    } else if (offer->key == 2) {
        snprintf(text,size,"%s",german ? "GOLDSCHLUESSEL" : "GOLD KEY");
    } else {
        const unsigned drink = offer->drink < 7 ? offer->drink : 0;
        const unsigned index = offer->rank >= 1 && offer->rank <= 5 ? offer->rank - 1 : 0;
        snprintf(text,size,"%s %s",german ? deutsch[drink] : english[drink],ranks[index]);
    }
}

static void sin_soul_effect(char *buf, size_t size, bool german, unsigned drink, unsigned rank)
{
    static const char *const drinks[] = {"Lucifabsinthe (1 ABV)", "Belphemead (1 ABV)", "Asmoretto (1 ABV)", "Satavodka (5 ABV)", "Mammotreau (5 ABV)", "Leviavit (5 ABV)", "Beelzebourbon (5 ABV)"};
    static const char *const cards[] = {"Heaven or Hell", "Bell of Confusion", "Pukey Kiss", "Breakthrough", "Demon's Blessing", "Resetting Shot", "Doping"};
    if (drink >= 7) drink = 0;
    if (rank == 5) snprintf(buf,size,german ? "Naechste Runde: %s Gewicht x2" : "Next Round: %s weight x2",drinks[drink]);
    else if (rank >= 2 && rank <= 4) snprintf(buf,size,german ? "Wertet %s auf Lv. %u auf" : "Upgrades %s to Lv. %u",cards[drink],rank);
    else snprintf(buf,size,german ? "Schaltet %s + %s frei" : "Unlocks %s + %s",drinks[drink],cards[drink]);
}

static void draw_soul_offer_icon(rfx_render_ctx_t *c, unsigned icon, float y, float size)
{
    const float white[] = {1,1,1};
    const float *tint = icon == 11 ? cursed_soul_tint : white;
    draw_tex_tinted(c,soul_texture(c,icon),640 - size/2,y,size,size,tint[0],tint[1],tint[2],1);
}

static void soul_sequence_ui(rfx_render_ctx_t *c)
{
    const rfx_search_offer_ui_t offer = c->search_offer;
    const bool german = c->menu_german;
    if (offer.acquisition == RFX_SOUL_READY) {
        centered(c,645,1.65f,german ? "A / ENTER   TRINKEN" : "A / ENTER   DRINK");
    } else if (offer.acquisition == RFX_SOUL_KEY_REVEAL) {
        if (offer.price == 255)
            centered(c,645,1.45f,german ? "A / ENTER   WEITER" : "A / ENTER   CONTINUE");
    } else if (offer.acquisition == RFX_SOUL_RESULT) {
        char title[48];
        const struct soul_offer_details soul = bar_soul_details(c->bar_soul,german);
        soul_offer_name(title,sizeof title,german,&offer,soul.name);
        if (soul.name) {
            if (c->ui_chrome[19]) draw_chrome(c,19,396,386,488,216,1,1,1,1);
            else panel(396,386,488,216);
            draw_soul_offer_icon(c,soul.icon,400,68);
            centered(c,478,2.1f,title);
            centered(c,511,1.45f,soul.effect);
            char price[32];
            snprintf(price,sizeof price,german ? "PREIS %u" : "PRICE %u",(unsigned)c->bar_soul.active_price);
            centered(c,536,1.45f,price);
            centered(c,565,1.45f,german ? "A / ENTER   WEITER" : "A / ENTER   CONTINUE");
            return;
        }
        if (offer.key == 1 || offer.key == 2) {
            if (c->ui_chrome[19]) draw_chrome(c,19,432,386,416,216,1,1,1,1);
            else panel(432,386,416,216);
            draw_chrome_fit(c,73 + offer.key,640,434,68,68,1,1,1,1);
        } else panel(432,455,416,147);
        centered(c,478,2.1f,title);
        if (offer.key) {
            centered(c,516,1.45f,german ? "SCHLUESSEL ERHALTEN" : "KEY ACQUIRED");
        } else if (offer.rank == 5) {
            centered(c,511,1.35f,german ? "SPEZIALGETRAENK GEWICHT X2" : "SPECIAL DRINK WEIGHT X2");
            centered(c,535,1.35f,german ? "IM NAECHSTEN DUELL" : "NEXT DUEL");
        } else {
            centered(c,516,1.5f,offer.rank > 1 ? (german ? "TRICK AUFGEWERTET" : "TRICK UPGRADED") :
                     (german ? "GETRAENK FREIGESCHALTET" : "DRINK UNLOCKED"));
        }
        centered(c,565,1.45f,german ? "A / ENTER   WEITER" : "A / ENTER   CONTINUE");
    }
}

static const char *const lang_names[16] = {"AUTO","ENGLISH","JAPANESE","SIMPL. CHINESE","TRAD. CHINESE","KOREAN","FRANCAIS","DEUTSCH","POLSKI","RUSSIAN","PORTUGUESE","ESPANOL","LATAM SPANISH","ITALIANO","TURKCE","THAI"};

static void gold_frame(float x, float y, float w, float h)
{
    rect(x,y,w,3,1,.76f,.28f,1); rect(x,y+h-3,w,3,1,.76f,.28f,1);
    rect(x,y,3,h,1,.76f,.28f,1); rect(x+w-3,y,3,h,1,.76f,.28f,1);
}

static void menu_coins(rfx_render_ctx_t *c, unsigned coins, float x, float y)
{
    char value[32];
    snprintf(value, sizeof value, "%u", coins);
    if (c->ui_chrome[11]) draw_chrome(c, 11, x, y, 230, 54, 1, 1, 1, 1);
    else panel(x, y, 230, 54);
    float width = ui_text_width(c, 32, value);
    draw_text(c, x + 92 - width * .5f, y + 10, 32.f / (7.f * 1.45f), 1, 1, 1, 1, value);
}

static void menu_stats(rfx_render_ctx_t *c, const rfx_render_state_t *s,
                       const rfx_hud_state_t *h, bool german, float x, float y, float step,
                       bool compact)
{
    const char *const labels[] = {
        german ? "Max. Trunkenheitsgrad" : "Max Intoxication",
        german ? "Leben (Kerzen)" : "Lives (number of candles)",
        german ? "Startkarten" : "Starting Hand Size",
        german ? "Handkartenlimit" : "Max Hand Size"
    };
    const int max_intox = s->scene_mode == RFX_SCENE_TABLETOP ? s->player_max_intox
        : (h->active_player_max_intox ? h->active_player_max_intox : h->earned_player_max_intox);
    const int values[] = {max_intox, s->candles, c->ui_extra.starting_cards, h->active_hand_capacity};
    for (unsigned i = 0; i < 4; ++i) {
        float ry = y + i * step;
        char value[32];
        snprintf(value, sizeof value, "%d", values[i]);
        draw_text(c, x, ry, 22.f / (7.f * 1.45f), 1, 1, 1, 1, labels[i]);
        float value_px = compact ? 22.f : 18.f;
        draw_text(c, x + 424 - ui_text_width(c, value_px, value), ry,
                  value_px / (7.f * 1.45f), 1, 1, 1, 1, value);
        draw_chrome(c, 49, x, ry + (compact ? 27 : 30), 424, compact ? 2 : 3, 1, 1, 1, 1);
    }
}

static void difficulty_menu(rfx_render_ctx_t *c, const rfx_render_state_t *s,
                            const rfx_hud_state_t *h, const rfx_game_menu_state_t *menu)
{
    const bool german = rfx_render_has_ui_extras(c) ? c->menu_german : c->trick_german;
    draw_gothic_frame(c, german ? "SCHWIERIGKEITSGRAD" : "DIFFICULTY");
    menu_coins(c, s->coins, 96, 108);
    if (c->tray_texture && c->tray_clips[TRAY_LOOP].count) {
        if (ui_count) flush_ui(c, 1280, 720, c->font);
        tray_tile(c->tray_clips[TRAY_LOOP].first, 96, 194, 72, 72,0.0f);
        flush_ui(c, 1280, 720, c->tray_texture);
    }
    player_progress(c, h, 174, 198, 340);
    menu_stats(c, s, h, german, 96, 292, 44, false);
    for (unsigned i = 0; i < 2; ++i) {
        float x = 590, y = 124 + i * 206;
        bool chosen = c->ui_extra.difficulty == i;
        float dim = chosen ? 1.f : .55f;
        if (c->ui_chrome[19]) draw_chrome(c, 19, x, y, 576, 190, dim, dim, dim, 1);
        else panel(x, y, 576, 190);
        if (menu->menu_cursor == i) gold_frame(x, y, 576, 190);
        draw_chrome(c, 52, x + 22, y + 22, 34, 34, 1, 1, 1, 1);
        if (chosen) draw_chrome(c, 51, x + 22, y + 22, 38, 34, 1, 1, 1, 1);
        draw_chrome(c, 45, x + 96, y + 18, 444, 42, dim, dim, dim, 1);
        ui_line_scaled(c, 7 + i * 2, x + 318, y + 39, 1.f, .06f, .04f, .06f, 1, i ? "STRONG" : "STRAIGHT");
        ui_line_scaled(c, 8 + i * 2, x + 288, y + 124, .92f, dim, dim, dim, 1, NULL);
        menu_region(c, x, y, 576, 190, i, RFX_POINTER_ACTIVATE);
    }
    draw_torn_button(c, 460, 544, 300, 52, menu->menu_cursor == 2, german ? "BESTAETIGEN" : "CONFIRM", 22);
    menu_region(c, 460, 544, 300, 52, 2, RFX_POINTER_ACTIVATE);
    draw_torn_button(c, 880, 566, 290, 50, menu->menu_cursor == 3, german ? "ZURUECK" : "BACK", 22);
    menu_region(c, 880, 566, 290, 50, 3, RFX_POINTER_ACTIVATE);
}

static void tips_menu(rfx_render_ctx_t *c, const rfx_game_menu_state_t *menu)
{
    const bool de = rfx_render_has_ui_extras(c) ? c->menu_german : c->trick_german;
    draw_gothic_frame(c,de ? "Notizen" : "Notes");
    if (c->ui_chrome[71]) draw_tex_mode(c,c->ui_chrome[71],54,52,1172,616,.24f,.21f,.24f,.40f,0,0,0,11.0f);
    if (menu->menu_cursor>=128) {
        unsigned idx=(menu->menu_cursor & 127u)%17u;
        if (c->ui_chrome[53]) draw_chrome(c,53,100,110,1080,480,1,1,1,1);
        else panel(100,110,1080,480);
        ui_line_scaled(c,11+idx,640,170,1.35f,1,.91f,.73f,1,"?????");
        ui_line_scaled(c,28+idx,640,358,1.05f,1,1,1,1,NULL);
    } else {
        for (unsigned i = 0; i < 17; ++i) {
            unsigned col = i / 6, row = i % 6;
            float x = 112 + col * 356, y = 148 + row * 70, w = 330, h = 50;
            bool focus = menu->menu_cursor == i;
            if (c->ui_chrome[7]) {
                if (focus) draw_chrome(c,7,x,y,w,h,.62f,.02f,.20f,1);
                else draw_chrome(c,7,x,y,w,h,.46f,.44f,.48f,.95f);
            } else choice(x,y,w,h,focus);
            unsigned id = c->ui_extra.tips_unlocked_mask & (1u << i) ? 11 + i : 0;
            float r = focus ? 1 : .08f, g = focus ? .96f : .05f, b = focus ? .94f : .08f;
            if (id) ui_line_scaled(c,id,x+w/2,y+h/2,.72f,r,g,b,1,"?????");
            else tabletop_text(c,1,x+w/2,y+(h-26)/2,26,r,g,b,
                c->ui_fonts[1].ready && c->ui_fonts[1].tex ? "? ? ? ? ?" : "?????");
            menu_region(c,x,y,w,h,i,RFX_POINTER_ACTIVATE);
        }
    }
    draw_torn_button(c,962,574,198,44,false,de ? "Zurück" : "Back",22);
    menu_region(c,962,574,198,44,RFX_POINTER_NO_ROW,RFX_POINTER_BACK);
}

static void credits_menu(rfx_render_ctx_t *c)
{
    const bool german = rfx_render_has_ui_extras(c) ? c->menu_german : c->trick_german;
    if (!c->credits_active) { c->credits_active=true; c->credits_start_frame=c->ui_frame; }
    rect(0,0,1280,720,0,0,0,1);
    float y=660.f-1.15f*(float)(c->ui_frame-c->credits_start_frame);
    const uint8_t *row=c->credits_data ? c->credits_data+8 : NULL;
    for (unsigned i=0;row && i<c->credits_count;++i) {
        unsigned kind=row[0], ll=row[1], rl=row[2]; row+=3;
        char left[124], right[124];
        memcpy(left,row,ll); left[ll]='\0'; row+=ll;
        memcpy(right,row,rl); right[rl]='\0'; row+=rl;
        if (y>=-120 && y<=760) {
            float scale=18.f/(7.f*1.45f);
            if (kind==1) draw_text(c,640-ui_text_width(c,18,left)/2,y,scale,1,1,1,1,left);
            else if (kind==2) {
                draw_text(c,620-ui_text_width(c,18,left),y,scale,1,1,1,1,left);
                draw_text(c,660,y,scale,1,1,1,1,right);
            } else if (kind==3) draw_chrome_fit(c,48,640,y+55,320,100,1,1,1,1);
            else if (kind==4) {
                if (c->ui_fonts[1].ready && c->ui_fonts[1].tex)
                    draw_prop_text(c,1,640-measure_prop_text(c,1,30,left)/2,y,30,1,.76f,.28f,1,left);
                else draw_text(c,640-ui_text_width(c,30,left)/2,y,30.f/(7.f*1.45f),1,.76f,.28f,1,left);
            }
        }
        static const float heights[]={22,30,28,120,50};
        y+=heights[kind];
    }
    if (ui_count) flush_ui(c,1280,720,c->font);
    draw_torn_button(c,1040,646,190,46,false,german ? "ZURUECK" : "BACK",22);
    menu_region(c,1040,646,190,46,RFX_POINTER_NO_ROW,RFX_POINTER_BACK);
}

static void language_menu(rfx_render_ctx_t *c, const rfx_game_menu_state_t *menu)
{
    const bool german = rfx_render_has_ui_extras(c) ? c->menu_german : c->trick_german;
    draw_gothic_frame(c,german ? "SPRACHE" : "LANGUAGE");
    for (unsigned i=0;i<16;++i) {
        float x=112+(i%3)*360, y=126+(i/3)*74;
        if (c->ui_chrome[19]) draw_chrome(c,19,x,y,336,56,1,1,1,1);
        else panel(x,y,336,56);
        if (menu->menu_cursor==i) gold_frame(x,y,336,56);
        if (i==c->ui_extra.language_index) draw_chrome(c,51,x+8,y+12,32,32,1,1,1,1);
        float tw=ui_text_width(c,20,lang_names[i]);
        draw_text(c,x+(336-tw)/2,y+18,20.f/(7.f*1.45f),1,1,1,1,lang_names[i]);
        menu_region(c,x,y,336,56,i,RFX_POINTER_ACTIVATE);
    }
    draw_torn_button(c,832,570,336,48,false,german ? "ZURUECK" : "BACK",22);
    menu_region(c,832,570,336,48,RFX_POINTER_NO_ROW,RFX_POINTER_BACK);
}

static void draw_progress_panel(rfx_render_ctx_t *c, const rfx_render_state_t *s,
                                const rfx_hud_state_t *h, bool german, bool show_ok_and_toast)
{
    (void)s;
    rect(54,52,1172,616,0,0,0,1);
    draw_gothic_frame(c,NULL);
    if (c->tray_texture && c->tray_clips[TRAY_LOOP].count) {
        if (ui_count) flush_ui(c,1280,720,c->font);
        tray_tile(c->tray_clips[TRAY_LOOP].first,368,160,68,68,0.0f);
        flush_ui(c,1280,720,c->tray_texture);
    }
    char level[16];
    snprintf(level,sizeof level,"%u",h->player_level);
    const float x = 448, y = 160;
    const float level_off = ui_text_width(c,26,"LEVEL ");
    draw_text(c,x,y+18,26.f/(7.f*1.45f),1,1,1,1,"LEVEL ");
    float digit_width;
    if (c->ui_fonts[1].ready && c->ui_fonts[1].tex) {
        draw_prop_text(c,1,x+level_off,y,62,.06f,.96f,.56f,1,level);
        digit_width = measure_prop_text(c,1,62,level);
    } else {
        draw_text(c,x+level_off,y,62.f/(7.f*1.45f),.06f,.96f,.56f,1,level);
        digit_width = ui_text_width(c,62,level);
    }
    draw_text(c,x+level_off+digit_width+5,y+18,28.f/(7.f*1.45f),1,1,1,1,"/20");
    float ratio = h->next_level_xp ? fminf(1.f,(float)h->player_xp/h->next_level_xp) : 0;
    if (c->ui_chrome[18]) draw_chrome(c,18,448,226,404,24,1,1,1,1);
    else rect(448,226,404,24,.28f,.22f,.28f,1);
    if (ratio > 0) {
        if (c->ui_chrome[17]) draw_chrome(c,17,448,226,404*ratio,24,1,1,1,1);
        else rect(448,226,404*ratio,24,.19f,.73f,.60f,1);
    }
    char xp[48];
    snprintf(xp,sizeof xp,"%u / %u",h->player_xp,h->next_level_xp);
    draw_centered_text(c,0,650,238,18,1,1,1,xp);
    const char *const labels[] = {
        german ? "Max. Trunkenheitsgrad" : "Max Intoxication",
        german ? "Startkarten" : "Starting Hand Size",
        german ? "Handkartenlimit" : "Max Hand Size",
        german ? "Leben (Kerzen)" : "Lives (number of candles)"
    };
    const unsigned prev_level = c->ui_extra.prev_player_level;
    const int prev[] = {c->ui_extra.prev_max_intox, prev_level >= 15 ? 2 : prev_level >= 6 ? 1 : 0,
                        c->ui_extra.prev_hand_limit, c->ui_extra.prev_candles};
    const int curr[] = {h->earned_player_max_intox,c->ui_extra.starting_cards,
                        h->earned_hand_capacity,h->earned_candles};
    for (unsigned i=0;i<4;++i) {
        float ry = 274 + i*42;
        char value[16];
        if (i == 0) snprintf(value,sizeof value,"%d",curr[i]);
        else snprintf(value,sizeof value,"%02u",(unsigned)(curr[i] < 0 ? 0 : curr[i]));
        float vx = 852-ui_text_width(c,23,value);
        bool increased = rfx_render_has_ui_extras(c) && prev_level > 0 && curr[i] > prev[i];
        draw_text(c,448,ry,23.f/(7.f*1.45f),1,1,1,1,labels[i]);
        draw_text(c,vx,ry,23.f/(7.f*1.45f),increased ? .06f : 1,increased ? .96f : 1,increased ? .56f : 1,1,value);
        if (increased) {
            char previous[16];
            if (i == 0) snprintf(previous,sizeof previous,"%d",prev[i]);
            else snprintf(previous,sizeof previous,"%02u",(unsigned)(prev[i] < 0 ? 0 : prev[i]));
            draw_text(c, vx - 34.f - ui_text_width(c, 23, previous), ry, 23.f / (7.f * 1.45f), .85f, .85f, .88f, 1, previous);
            if (c->ui_chrome[50]) draw_chrome(c,50,vx-26,ry+5,13,13,.06f,.96f,.56f,1);
            else draw_text(c,vx-26,ry,23.f/(7.f*1.45f),.06f,.96f,.56f,1,">");
        }
        draw_chrome(c,49,448,ry+30,404,3,1,1,1,1);
    }
    if (show_ok_and_toast) {
        draw_skip_box(c, 968, 566, 146, 38, german ? "Weiter" : "Skip");
        menu_region(c,968,566,146,38,0,RFX_POINTER_ACTIVATE);
        if (c->ui_chrome[45]) draw_chrome(c,45,0,640,320,46,1,1,1,1);
        else rect(0,640,320,46,1,1,1,1);
        draw_centered_text(c,0,160,663,25,.06f,.04f,.06f,german ? "Automatisch gespeichert" : "Autosave Complete");
    } else duel_help_badge(c,848,184);
}

static void draw_torn_panel(rfx_render_ctx_t *c, float x, float y, float w, float h, bool selected)
{
    if (c->ui_chrome[19]) {
        draw_chrome(c,19,x,y,w,h,selected ? 1.22f : 1.0f,selected ? .42f : 1.0f,
                    selected ? .60f : 1.0f,selected ? 1.0f : .97f);
    } else choice(x,y,w,h,selected);
}

static void draw_zabuton_row(rfx_render_ctx_t *c, float x, float y, float w, float h, bool selected)
{
    unsigned slot = selected ? 94 : 43;
    if (!c->ui_chrome[slot]) slot = selected ? 43 : 94;
    if (c->ui_chrome[slot]) {
        draw_chrome(c,slot,x,y,w,h,selected ? 1.12f : .92f,selected ? .24f : .90f,
                    selected ? .52f : .95f,selected ? 1.0f : .96f);
    } else choice(x,y,w,h,selected);
}

static void draw_emerald_check(rfx_render_ctx_t *c, float cx, float cy, float size)
{
    for (unsigned shadow = 1; ; --shadow) {
        const float offset = shadow ? 1.f : 0.f;
        const float r = shadow ? .02f : .08f, g = shadow ? .02f : .98f, b = shadow ? .03f : .58f;
        draw_rotated_rect_tinted(c,c->white,cx-size*.19f+offset,cy+size*.12f+offset,
                                 size*.38f,size*.15f,.75f,r,g,b,1);
        draw_rotated_rect_tinted(c,c->white,cx+size*.11f+offset,cy-size*.03f+offset,
                                 size*.68f,size*.15f,-.78f,r,g,b,1);
        if (!shadow) break;
    }
}

static void draw_gothic_checkbox(rfx_render_ctx_t *c, float x, float y, float size, bool checked)
{
    if (c->ui_chrome[52]) {
        draw_chrome(c,52,x,y,size,size,1,1,1,1);
    } else {
        draw_centered_text(c,0,x+size/2,y+size/2,size*.54f,.58f,.54f,.60f,"[ ]");
    }
    if (checked) draw_emerald_check(c,x+size/2,y+size/2,size);
}

static void draw_gothic_divider(rfx_render_ctx_t *c, float x, float y, float w)
{
    if (c->ui_chrome[49]) draw_chrome(c,49,x,y,w,6,.95f,.85f,.90f,.85f);
    else rect(x,y+2,w,1,.62f,.42f,.29f,1);
}

static void draw_wrapped_hint(rfx_render_ctx_t *c, float cx, float start_y, float max_w,
                              float px, const char *text)
{
    for (unsigned i = 0; i < 3; ++i) {
        while (*text == ' ') ++text;
        if (!*text) break;
        char line[96];
        const char *end = text;
        const char *last_space = NULL;
        while (*end) {
            const char *next = end;
            next_utf8_cp(&next);
            const size_t len = (size_t)(next - text);
            if (*end == ' ') last_space = end;
            if (len >= sizeof line) break;
            memcpy(line+(end-text),end,(size_t)(next-end));
            line[len] = '\0';
            if (ui_text_width(c,px,line) > max_w) break;
            end = next;
        }
        if (*end && last_space) end = last_space;
        if (end == text) break;
        line[end-text] = '\0';
        draw_centered_text(c,0,cx,start_y+i*px*1.28f,px,1,.94f,.84f,line);
        text = end;
    }
}

static void draw_coin_price(rfx_render_ctx_t *c, float cx, float cy, float px, float icon_size,
                            const char *label)
{
    if (c->ui_chrome[12]) {
        const float gap = 6;
        const float width = ui_text_width(c,px,label);
        draw_chrome_fit(c,12,cx-(width+gap)/2,cy,icon_size,icon_size,1,1,1,1);
        cx += (icon_size+gap)/2;
    }
    draw_centered_text(c,0,cx,cy,px,1,.84f,.58f,label);
}

static void v2_menu_button(rfx_render_ctx_t *c, float x, float y, float w,
                           unsigned row, unsigned cur, const char *name)
{
    draw_torn_button(c,x,y,w,48,row == cur,name,22);
    menu_region(c,x,y,w,48,row,RFX_POINTER_ACTIVATE);
}

static void v2_menu_slider(rfx_render_ctx_t *c, float y, unsigned row, unsigned cur,
                           const char *name, const char *value)
{
    draw_zabuton_row(c,280,y,720,44,row == cur);
    LABEL(304,y+10,2,"%s",name);
    draw_centered_text(c,0,810,y+22,22,1,.94f,.84f,value);
    if (c->ui_chrome[50]) {
        // The progress panel uses the unrotated triangle as a right arrow.
        draw_rotated_rect_tinted(c,c->ui_chrome[50],648,y+22,16,16,3.14159265f,1,.94f,.84f,1);
        draw_chrome_fit(c,50,972,y+22,16,16,1,.94f,.84f,1);
    } else {
        draw_centered_text(c,0,648,y+22,24,1,.94f,.84f,"<");
        draw_centered_text(c,0,972,y+22,24,1,.94f,.84f,">");
    }
    menu_region(c,280,y,720,44,row,RFX_POINTER_ACTIVATE);
    menu_region(c,620,y,56,44,row,RFX_POINTER_LEFT);
    menu_region(c,944,y,56,44,row,RFX_POINTER_RIGHT);
}

static bool v2_menu_overlay(rfx_render_ctx_t *c, const rfx_render_state_t *s,
                            const rfx_hud_state_t *h, const rfx_game_menu_state_t *menu)
{
    const bool de = c->menu_german;
    const rfx_v2_state_t *v2 = &c->v2;
    const unsigned cur = menu->menu_cursor;
    unsigned back_row;
    char clock[8];

    if (v2->speed_clock_sec)
        snprintf(clock,sizeof clock,"%us",(unsigned)v2->speed_clock_sec);
    else snprintf(clock,sizeof clock,"%s",de ? "Aus" : "Off");

    begin_pointer_menu(c);
    switch (menu->menu_page) {
    case RFX_MENU_EXTRAS_HUB: {
        static const char *const modes[] = {
            "Bar Tab Relic Shop", "1-Turn Lethal Puzzles", "Daily Challenge & HOF",
            "Custom Run & Ascension", "Endless Last Call", "Party & Reverse Boss",
            "Trophies & Shaders"
        };
        draw_gothic_frame(c,"EXTRAS & MODES");
        for (unsigned i = 0; i < sizeof modes / sizeof modes[0]; ++i) {
            const float bx = i == 6 ? 425.0f : 200.0f+(i%2)*450.0f;
            v2_menu_button(c,bx,164+(i/2)*94,430,i,cur,modes[i]);
        }
        back_row = 7;
        break;
    }
    case RFX_MENU_RELIC_SHOP: {
        static const struct { const char *name, *effect; } relics[] = {
            {"Empty", ""},
            {"Alchemist's Coaster", "+3 Kiss ABV per Bad Buzz"},
            {"Stygian Ice Pick", "Cool Off pays 20c per max lost"},
            {"Broken Hourglass", "Demon's Liver lasts 3 turns"},
            {"Gilded Measure", "+5 coins per overkill"},
            {"Echoing Chalice", "+1 reflected ABV"},
            {"Ember Stopper", "-1 splashback"},
            {"Iron Stomach", "+6 max and one KO save"},
            {"Bartender's Ear", "Extra peek after shuffle"}
        };
        draw_gothic_frame(c,"BAR TAB RELIC SHOP");
        const bool coin_banner = c->ui_chrome[11] != 0;
        if (coin_banner) draw_chrome(c,11,512,148,256,52,1,1,1,1);
        else panel(512,148,256,52);
        if (!coin_banner) draw_chrome(c,12,730,158,32,32,1,1,1,1);
        char coins[32];
        const char *coin_format = coin_banner || c->ui_chrome[12] ? "%u" : (de ? "Muenzen: %u" : "Coins: %u");
        snprintf(coins,sizeof coins,coin_format,(unsigned)s->coins);
        draw_centered_text(c,1,coin_banner ? 620 : 640,174,28,1,.94f,.84f,coins);
        for (unsigned i = 0; i < 3; ++i) {
            const float x = 130+i*346;
            const unsigned id = v2->shop_relics[i] <= 8 ? v2->shop_relics[i] : 0;
            const unsigned equipped = v2->equipped_relics[i] <= 8 ? v2->equipped_relics[i] : 0;
            draw_torn_panel(c,x,212,328,166,i == cur);
            menu_region(c,x,212,328,166,i,RFX_POINTER_ACTIVATE);
            if (id) {
                if (i == cur && c->ui_chrome[95])
                    draw_chrome_fit(c,95,x+164,250,62,62,1,.35f,.58f,.55f);
                draw_chrome_fit(c,76+id,x+164,250,44,44,1,1,1,1);
                draw_centered_text(c,0,x+164,288,22,1,.94f,.84f,relics[id].name);
                const float width = ui_text_width(c,18,relics[id].effect);
                draw_centered_text(c,0,x+164,316,width > 292 ? 18*292/width : 18,1,.94f,.84f,relics[id].effect);
            }
            if (v2->shop_prices[i]) {
                char price[12];
                snprintf(price,sizeof price,"%uc",(unsigned)v2->shop_prices[i]);
                draw_coin_price(c,x+164,349,20,22,price);
            } else {
                draw_crimson_ribbon(c,x+114,336,100,26,.42f);
                draw_centered_text(c,0,x+164,349,18,1,.94f,.84f,"SOLD");
            }
            if (c->ui_chrome[53]) draw_chrome(c,53,x,512,328,46,1,1,1,.94f);
            else draw_dialogue_banner(c,x,512,328,46);
            if (equipped) draw_chrome_fit(c,76+equipped,x+28,535,26,26,1,1,1,1);
            LABEL(x+50,526,1.8f,"%u. %s",i+1,relics[equipped].name);
        }
        v2_menu_button(c,476,396,328,3,cur,"Reroll (25c)");
        centered(c,478,1.9f,de ? "AUSGERUESTETE RELIKTE" : "EQUIPPED RELICS");
        back_row = 4;
        break;
    }
    case RFX_MENU_PUZZLE_SELECT: {
        static const char *const tiers[] = {"WARMUP", "TACTICIAN", "HIGH-PROOF", "GRANDMASTER"};
        draw_gothic_frame(c,"1-TURN LETHAL PUZZLES");
        for (unsigned i = 0; i < 24; ++i) {
            const float x = 300+(i%6)*136, y = 164+(i/6)*92;
            if (i%6 == 0) LABEL(120,y+23,1.9f,"%s",tiers[i/6]);
            const bool solved = (v2->puzzle_solved_mask & (1u << i)) != 0;
            if (c->ui_chrome[53]) {
                if (i == cur) draw_chrome(c,53,x,y,120,68,1.18f,.18f,.46f,1);
                else if (solved) draw_chrome(c,53,x,y,120,68,.52f,.84f,.69f,1);
                else draw_chrome(c,53,x,y,120,68,.82f,.83f,.94f,.96f);
            } else draw_torn_panel(c,x,y,120,68,i == cur);
            menu_region(c,x,y,120,68,i,RFX_POINTER_ACTIVATE);
            char number[16];
            snprintf(number,sizeof number,"#%02u",i+1);
            draw_centered_text(c,0,x+60,y+(solved ? 22 : 34),23,1,.94f,.84f,number);
            if (solved) draw_emerald_check(c,x+60,y+49,24);
        }
        back_row = 24;
        break;
    }
    case RFX_MENU_DAILY_CHALLENGE: {
        static const char grades[] = "-CBAS";
        const unsigned ymd = v2->daily_ymd;
        draw_gothic_frame(c,"DAILY CHALLENGE");
        draw_torn_panel(c,124,160,504,332,false);
        draw_torn_panel(c,642,160,514,332,false);
        draw_crimson_ribbon(c,148,172,320,38,.42f);
        draw_crimson_ribbon(c,664,170,300,34,.42f);
        LABEL(158,180,2.3f,"%04u-%02u-%02u",ymd/10000,ymd/100%100,ymd%100);
        LABEL(158,240,2,"Daily Best   %u",(unsigned)v2->daily_best_score);
        if (v2->receipt_code[0])
            LABEL(158,292,2,"Last Receipt   %.11s",v2->receipt_code);
        LABEL(158,352,2,"Run Score / Grade   %u / %c",(unsigned)v2->run_score,
              grades[v2->run_grade <= 4 ? v2->run_grade : 0]);
        LABEL(680,176,2.2f,"HALL OF FAME");
        LABEL(672,208,1.8f,"Rank");
        LABEL(820,208,1.8f,"Score");
        LABEL(996,208,1.8f,"Rounds");
        draw_gothic_divider(c,672,229,452);
        for (unsigned i = 0; i < 8; ++i) {
            const float y = 240+i*30;
            LABEL(672,y,1.8f,"#%u",i+1);
            LABEL(820,y,1.8f,"%u",(unsigned)v2->hof_scores[i]);
            LABEL(996,y,1.8f,"%u",(unsigned)v2->hof_rounds[i]);
        }
        v2_menu_button(c,440,508,400,0,cur,"Start Daily Run");
        back_row = 1;
        break;
    }
    case RFX_MENU_CUSTOM_RUN: {
        static const char *const personalities[] = {"Classic", "Calculating", "Chaotic", "Mind-Gamer"};
        static const char *const mutators[] = {
            "Dual Rules", "All Strong", "Glass Cannon", "No Peeks",
            "High Roller", "Volatile Tray", "Chaos Deck", "Sudden Overkill"
        };
        draw_gothic_frame(c,"CUSTOM RUN & ASCENSION");
        char ascension[24];
        snprintf(ascension,sizeof ascension,"%u / %u",(unsigned)v2->ascension_level,
                 (unsigned)v2->ascension_unlocked);
        v2_menu_slider(c,164,0,cur,"Ascension",ascension);
        v2_menu_slider(c,212,1,cur,"Femme AI",personalities[v2->ai_personality & 3u]);
        v2_menu_slider(c,260,2,cur,"Speed Clock",clock);
        for (unsigned i = 0; i < 8; ++i) {
            const float x = 280+(i%2)*368, y = 316+(i/2)*46;
            const unsigned row = i+3;
            draw_zabuton_row(c,x,y,352,42,row == cur);
            draw_gothic_checkbox(c,x+18,y+9,24,(v2->mutator_mask & (1u << i)) != 0);
            LABEL(x+52,y+10,2,"%s",mutators[i]);
            menu_region(c,x,y,352,42,row,RFX_POINTER_ACTIVATE);
        }
        v2_menu_button(c,440,508,400,11,cur,"Start Custom Run");
        back_row = 12;
        break;
    }
    case RFX_MENU_ENDLESS_SETUP: {
        draw_gothic_frame(c,"ENDLESS LAST CALL");
        draw_torn_panel(c,310,164,660,152,false);
        char best[32];
        snprintf(best,sizeof best,"Best Round: %u",(unsigned)v2->endless_best_round);
        centered(c,188,2.4f,best);
        centered(c,247,2,c->ui_fonts[0].ready && c->ui_fonts[0].tex
                 ? "Dual Rules from Round 4 · Restroom Pit-Stops"
                 : "Dual Rules from Round 4 - Restroom Pit-Stops");
        v2_menu_slider(c,352,0,cur,"Speed Clock",clock);
        v2_menu_button(c,440,466,400,1,cur,"Start Endless");
        back_row = 2;
        break;
    }
    case RFX_MENU_PARTY_SETUP: {
        draw_gothic_frame(c,"PARTY & REVERSE BOSS");
        draw_torn_panel(c,312,160,656,154,false);
        LABEL(352,186,2.2f,"LAN PIN   %04u",(unsigned)h->pvp_pin);
        LABEL(640,186,2.2f,"Connected Mask   0x%02X",(unsigned)h->pvp_connected_mask);
        draw_gothic_divider(c,348,232,584);
        centered(c,245,2,"LAN Crowd Vote enabled on :8666");
        v2_menu_button(c,410,364,460,0,cur,"Play as Femme (vs AI)");
        v2_menu_button(c,410,440,460,1,cur,"Couch Pass-and-Play (2P)");
        back_row = 2;
        break;
    }
    case RFX_MENU_TROPHIES: {
        static const char *const trophies[] = {
            "First Win", "Overkill", "Black Bunny", "Bar Soul", "Key Bearer", "Relic Hunter",
            "Shop Spender", "Puzzle Apprentice", "Puzzle Master", "Daily Finisher", "Ascended",
            "Endless Ten", "Boss Femme", "Mind Reader", "True Goddess", "Collector"
        };
        static const char *const shaders[] = {
            "Default", "CRT Scanlines", "1-Bit Noir", "Retro 216p", "Neon Overdrive"
        };
        draw_gothic_frame(c,"TROPHIES & SHADERS");
        draw_torn_panel(c,114,160,612,400,false);
        draw_torn_panel(c,740,160,426,400,false);
        draw_crimson_ribbon(c,136,169,220,34,.42f);
        draw_crimson_ribbon(c,760,169,220,34,.42f);
        LABEL(144,176,2.1f,"TROPHIES");
        LABEL(768,176,2.1f,"SHADERS");
        for (unsigned i = 0; i < 16; ++i) {
            const float x = 144+(i%2)*288, y = 218+(i/2)*42;
            const bool unlocked = (v2->trophies_mask & (1u << i)) != 0;
            draw_gothic_checkbox(c,x,y+1,20,unlocked);
            draw_text(c,x+28,y,1.8f,unlocked ? 1 : .58f,unlocked ? .87f : .54f,
                      unlocked ? .66f : .60f,1,trophies[i]);
        }
        for (unsigned i = 0; i < 5; ++i) {
            const float y = 210+i*66;
            const bool active = v2->visual_shader_mode == i;
            const bool unlocked = (v2->unlocked_shader_mask & (1u << i)) != 0;
            const char *status = active ? "ACTIVE" : unlocked ? "SELECT" : "LOCKED";
            draw_zabuton_row(c,764,y,376,54,i == cur);
            LABEL(782,y+16,1.9f,"%s",shaders[i]);
            draw_centered_text(c,0,1120-ui_text_width(c,17,status)/2,y+27,17,
                               active ? .08f : unlocked ? 1 : .60f,active ? .96f : unlocked ? .76f : .56f,
                               active ? .56f : unlocked ? .28f : .62f,status);
            menu_region(c,764,y,376,54,i,RFX_POINTER_ACTIVATE);
        }
        back_row = 5;
        break;
    }
    default:
        return false;
    }
    v2_menu_button(c,510,576,260,back_row,cur,de ? "Zurueck" : "Back");
    return true;
}

static void draw_v2_pass_play_curtain(rfx_render_ctx_t *c)
{
    if (ui_count) flush_ui(c,1280,720,c->font);
    rect(0,0,1280,720,.03f,.01f,.025f,1);
    draw_gothic_frame(c,"PASS THE CONTROLLER");
    centered(c,320,2.6f,c->v2.pass_play_turn == 1 ? "HAND CONTROLS TO FEMME (PLAYER 2)"
                                                 : "HAND CONTROLS TO CHALLENGER (PLAYER 1)");
    centered(c,392,2,"[ENTER / A] READY");
    flush_ui(c,1280,720,c->font);
}

static void draw_v2_pitstop_modal(rfx_render_ctx_t *c, const rfx_hud_state_t *h)
{
    static const char *const choices[] = {
        "1. Recover +1 Candle", "2. Take +60 Coins", "3. Open Bar Tab Relic Shop"
    };
    const unsigned round = c->v2.endless_best_round ? c->v2.endless_best_round : h->round_index;
    char subtitle[48];
    snprintf(subtitle,sizeof subtitle,"ROUND %u CLEARED - CHOOSE ONE",round);
    begin_pointer_menu(c);
    rect(0,0,1280,720,0,0,0,.55f);
    draw_torn_panel(c,296,144,688,436,false);
    draw_crimson_ribbon(c,416,166,448,46,.42f);
    draw_centered_text(c,1,640,189,30,1,.94f,.84f,"ENDLESS PIT-STOP");
    centered(c,224,1.8f,subtitle);
    static const unsigned icons[3] = {76, 12, 77};
    for (unsigned i = 0; i < 3; ++i) {
        const float y = 266 + i * 70;
        draw_torn_button(c,356,y,568,54,h->ui_cursor == i,choices[i],22);
        menu_region(c,356,y,568,54,i,RFX_POINTER_ACTIVATE);
        if (c->ui_chrome[icons[i]]) draw_chrome_fit(c,icons[i],394,y+27,i == 0 ? 36 : 28,i == 0 ? 36 : 28,1,1,1,1);
    }
    centered(c,520,1.8f,"[W/S] MOVE   [ENTER] SELECT");
    flush_ui(c,1280,720,c->font);
}

static void pause_overlay(rfx_render_ctx_t *c, const rfx_render_state_t *s,
                          const rfx_hud_state_t *h, const rfx_game_menu_state_t *menu)
{
    if (menu->menu_page >= RFX_MENU_EXTRAS_HUB && menu->menu_page <= RFX_MENU_TROPHIES &&
        v2_menu_overlay(c,s,h,menu)) return;
    begin_pointer_menu(c);
    if (menu->menu_page == RFX_MENU_TRICKS) { trick_library(c, h, menu); return; }
    if (menu->menu_page == RFX_MENU_TRICK_DETAIL) { trick_details(c, h, menu); return; }
    const bool german = rfx_render_has_ui_extras(c) ? c->menu_german : c->trick_german;
    const bool extras = rfx_render_has_ui_extras(c);
    if (menu->menu_page == RFX_MENU_DIFFICULTY) { difficulty_menu(c,s,h,menu); return; }
    if (menu->menu_page == RFX_MENU_TIPS) { tips_menu(c,menu); return; }
    if (menu->menu_page == RFX_MENU_CREDITS) { credits_menu(c); return; }
    if (menu->menu_page == RFX_MENU_LANGUAGE) { language_menu(c,menu); return; }
    if (menu->menu_page == RFX_MENU_SEARCH_OFFER) {
        const rfx_search_offer_ui_t offer = c->search_offer;
        const struct soul_offer_details soul = bar_soul_details(c->bar_soul,german);
        const bool key = !soul.name && (offer.key == 1 || offer.key == 2);
        const unsigned price = soul.name ? c->bar_soul.active_price : offer.price;
        const bool affordable = (!soul.name && offer.key) || s->coins >= price;
        const bool bar_search_item = !key && c->bar_soul.active_kind != 3;
        const bool exhausted = bar_search_item && c->bar_soul.search_capacity > 0 && c->bar_soul.search_remaining == 0;
        const bool can_buy = affordable && !exhausted;
        const float top = 158;
        const unsigned box = c->ui_chrome[19] ? 19 : 14;
        rect(0,0,1280,720,0,0,0,.42f);
        if (c->ui_chrome[box]) draw_chrome(c,box,396,top,488,504-top,1,1,1,1);
        else panel(396,top,488,504-top);
        char title[48];
        soul_offer_name(title,sizeof title,german,&offer,soul.name);
        if (key) draw_chrome_fit(c,73 + offer.key,640,211,64,64,1,1,1,1);
        else if (soul.name) draw_soul_offer_icon(c,soul.icon,179,64);
        else draw_soul_offer_icon(c,3u + (offer.drink < 7 ? offer.drink : 0u),179,64);
        centered(c,249,2.4f,title);
        if (soul.name) {
            centered(c,288,1.55f,soul.effect);
            char value[64];
            snprintf(value,sizeof value,german ? "PREIS %u    GUTHABEN %u" : "PRICE %u    BALANCE %u",
                     price,(unsigned)s->coins);
            centered(c,314,1.55f,value);
            if (c->ui_chrome[12]) draw_chrome_fit(c,12,640-ui_text_width(c,7.f*1.55f*1.45f,value)/2-14,322,20,20,1,1,1,1);
        } else if (key)
            centered(c,298,1.6f,offer.key == 1 ? "Increases Max Hand Size by 1. Opens Level 2."
                                              : "Increases Max Hand Size by 1. Opens Level 3.");
        else if (!offer.key) {
            char value[128];
            sin_soul_effect(value,sizeof value,german,offer.drink,offer.rank);
            draw_wrapped_hint(c,640,286,460,16,value);
            snprintf(value,sizeof value,german ? "PREIS %u    GUTHABEN %u" : "PRICE %u    BALANCE %u",offer.price,s->coins);
            centered(c,312,1.55f,value);
            if (c->ui_chrome[12]) draw_chrome_fit(c,12,640-ui_text_width(c,7.f*1.55f*1.45f,value)/2-14,320,20,20,1,1,1,1);
        }
        const char *accept = !soul.name && offer.key ? (german ? "ANNEHMEN" : "ACCEPT") : (german ? "KAUFEN" : "BUY");
        const char *buy_label = exhausted ? (german ? "SUCHEN ERSCHOEPFT" : "SEARCHES EXHAUSTED") : (affordable ? accept : (german ? "ZU WENIG MUENZEN" : "NOT ENOUGH COINS"));
        draw_torn_button(c,434,342,412,48,menu->menu_cursor == 0 && can_buy,buy_label,20);
        draw_torn_button(c,434,398,412,48,menu->menu_cursor == 1,german ? "ABBRECHEN" : "CANCEL",20);
        menu_region(c,434,342,412,48,0,RFX_POINTER_ACTIVATE);
        menu_region(c,434,398,412,48,1,RFX_POINTER_ACTIVATE);
        if (bar_search_item && c->bar_soul.search_capacity > 0) {
            char count[64];
            snprintf(count,sizeof count,german ? "SEELEN UEBRIG %u/%u" : "SOULS LEFT %u/%u",(unsigned)c->bar_soul.search_remaining,(unsigned)c->bar_soul.search_capacity);
            centered(c,466,1.5f,count);
        }
        return;
    }
    if (menu->menu_page == RFX_MENU_PROGRESS) {
        draw_progress_panel(c,s,h,german,true);
        return;
    }
    if (menu->menu_page == RFX_MENU_BAD_END_CHOICE) {
        draw_progress_panel(c,s,h,german,false);
        draw_choice_hand(c,true,-24,400,menu->menu_cursor == 1,german ? "Titelbildschirm" : "Title Screen",-1);
        menu_region(c,0,400,336,320,1,RFX_POINTER_ACTIVATE);
        draw_choice_hand(c,false,944,400,menu->menu_cursor == 0,german ? "Neues Spiel" : "New Game",-1);
        menu_region(c,944,400,336,320,0,RFX_POINTER_ACTIVATE);
        return;
    }
    if (menu->menu_page == RFX_MENU_PROLOGUE_SKIP) {
        rect(0,0,1280,720,0,0,0,.72f);
        if (c->ui_chrome[19]) draw_chrome(c,19,340,220,600,280,1,1,1,1);
        else panel(340,220,600,280);
        centered(c,278,2.4f,german ? "Prolog ueberspringen?" : "Skip the prologue?");
        draw_torn_button(c,400,360,200,52,menu->menu_cursor == 0,german ? "JA" : "YES",22);
        draw_torn_button(c,680,360,200,52,menu->menu_cursor == 1,german ? "NEIN" : "NO",22);
        menu_region(c,400,360,200,52,0,RFX_POINTER_ACTIVATE);
        menu_region(c,680,360,200,52,1,RFX_POINTER_ACTIVATE);
        return;
    }
    if (menu->menu_page == RFX_MENU_RULE_SUGGEST) {
        static const struct { const char *name, *description; } rules[] = {
            [RFX_RULE_NONE] = {"NONE", "No active rule."},
            [RFX_RULE_DOUBLE] = {"Double", "ABV, coins, and Femme's Deception gauge progress x2."},
            [RFX_RULE_TRIPLE] = {"Triple", "ABV and coins x3. Femme's Deception triggers next turn."},
            [RFX_RULE_WATER_CHASER] = {"Water Chaser", "Water (-3 ABV) is added to the bottle options."},
            [RFX_RULE_HELLSPIRYTUS] = {"Hellspirytus", "Hellspirytus (9 ABV) is added to the bottle options."},
            [RFX_RULE_ASTAQUILA] = {"Astaquila", "Halves Femme's intox; adds Astaquila (ABV = Femme's intox)."},
            [RFX_RULE_CHAOS_TRICK] = {"Chaos Trick", "Turns every card in hand into a random Drunken Deception."},
            [RFX_RULE_SUDDEN_DEATH] = {"Sudden Death", "Bottle options are limited to ABV 5 or higher."},
            [RFX_RULE_BRAIN_FOG] = {"Brain Fog", "Required Intoxication for Drunken Deception cards +20."},
            [RFX_RULE_ARMAGEDDON] = {"Armageddon", "Bottles are limited to Water (-3) and Hellspirytus (9)."},
            [RFX_RULE_LIMIT] = {"Limit", "Only one random type of Drunken Deception usable this turn."},
            [RFX_RULE_DEMONS_DECREE] = {"Demon's Decree", "Femme's intoxication decreases by the ABV she drinks."},
            [RFX_RULE_HANGOVER] = {"Hangover", "Turns a random card in your hand into Bad Buzz."},
            [RFX_RULE_TRICK_TAX] = {"Trick Tax", "Drunken Deception cards cost 100 coins (x2/x3 with Double/Triple)."},
            [RFX_RULE_FEMMES_BLESSING] = {"Femme's Blessing", "Unless you drink stronger than Femme, Max Intox -10."},
            [RFX_RULE_LAST_CALL] = {"Last Call", "Overkill (+10) required to defeat Femme; else resets to Max -6."},
        };
        unsigned id1 = h->active_rule_id <= RFX_RULE_LAST_CALL ? h->active_rule_id : RFX_RULE_NONE;
        unsigned id2 = c->v2.active_rule2_id <= RFX_RULE_LAST_CALL ? c->v2.active_rule2_id : RFX_RULE_NONE;
        if (id1 == RFX_RULE_NONE && id2 != RFX_RULE_NONE) { id1 = id2; id2 = RFX_RULE_NONE; }
        menu_badge(c);
        if (c->ui_chrome[11]) draw_chrome(c,11,0,154,256,64,1,1,1,1);
        else panel(0,154,256,64);
        char coins[32];
        snprintf(coins,sizeof coins,"%u",s->coins);
        draw_centered_text(c,1,110,186,34,1,1,1,coins);
        duel_help_badge(c,224,152);
        tabletop_scores(c,s,h,false);
        draw_outlined_pill(c,1036,356,244,52,false,german ? "Hand" : "View Hand",21);
        const bool dual = id2 != RFX_RULE_NONE;
        const float top = dual ? 408.f : 462.f, height = dual ? 236.f : 156.f;
        if (c->ui_chrome[19]) draw_chrome(c,19,312,top,656,height,1,1,1,1);
        else panel(312,top,656,height);
        draw_centered_text(c,0,640,top+8,18,1,1,1,dual ? (german ? "Regelaenderung (Kombo)" : "Rule Change (Combo)") : (german ? "Regelaenderung" : "Rule Change"));
        unsigned ribbon = c->ui_chrome[45] ? 45 : 54;
        for (unsigned i = 0; i < (dual ? 2u : 1u); ++i) {
            const unsigned id = i ? id2 : id1;
            const float y = top + 26.f + i * 96.f;
            if (c->ui_chrome[ribbon]) draw_chrome(c,ribbon,434,y,412,38,.98f,.04f,.42f,1);
            else rect(434,y,412,38,.98f,.04f,.42f,1);
            draw_centered_text(c,0,640,y+19,24,.05f,.02f,.04f,rules[id].name);
            draw_wrapped_hint(c,640,y+61,600,dual ? 17 : 18,rules[id].description);
        }
        duel_help_badge(c,938,top+26);
        draw_choice_hand(c,true,-24,400,menu->menu_cursor == 0 && s->coins >= h->active_rule_swap_cost,german ? "Wechseln" : "Change",(int)h->active_rule_swap_cost);
        menu_region(c,0,400,336,320,0,RFX_POINTER_ACTIVATE);
        draw_choice_hand(c,false,944,400,menu->menu_cursor == 1,german ? "Annehmen" : "Accept",-1);
        menu_region(c,944,400,336,320,1,RFX_POINTER_ACTIVATE);
        return;
    }
    const char *const main_actions[] = {
        german ? "Rauschtricks" : "Drunken Deception",
        german ? "Einstellungen" : "Settings",
        german ? "Titelbildschirm" : "Title Screen",
        german ? "Spiel beenden" : "Quit Game"
    };
    const char *const settings[] = {
        german ? "KAMERATEMPO" : "LOOK SPEED",
        german ? "GEHTEMPO" : "WALK SPEED",
        german ? "VERTIKALEN BLICK UMKEHREN" : "INVERT VERTICAL LOOK",
        german ? "RENDERAUFLOESUNG" : "RENDER RESOLUTION",
        "AUDIO & VIDEO >",
        german ? "ZURUECK" : "BACK"
    };
    const char *const speed[] = {german ? "LANGSAM" : "LOW", "NORMAL", german ? "SCHNELL" : "HIGH"};
    const unsigned cursor = menu->menu_cursor;
    const bool settings_page = menu->menu_page == RFX_MENU_SETTINGS;
    const bool selecting = menu->menu_page == RFX_MENU_PAUSE || settings_page;

    if (extras && menu->menu_page == RFX_MENU_PAUSE) {
        const char *const actions[] = {german ? "Rauschtricks" : "Drunken Deception",
            german ? "Einstellungen" : "Settings", german ? "Titelbildschirm" : "Title Screen",
            german ? "Spiel beenden" : "Quit Game"};
        draw_gothic_frame(c,german ? "MENÜ" : "MENU");
        if (c->ui_chrome[71]) draw_tex_mode(c,c->ui_chrome[71],54,52,1172,616,.24f,.21f,.24f,.40f,0,0,0,11.0f);
        menu_coins(c, s->coins, 92, 108);
        if (c->ui_chrome[45]) draw_chrome(c, 45, 820, 108, 368, 42, 1, 1, 1, 1);
        else panel(820, 108, 368, 42);
        char info[64];
        unsigned rnd = h->story_level <= 4 && h->round_index >= 3 ? 3 : h->round_index + 1;
        snprintf(info, sizeof info, german ? "Level %u  Runde %u" : "Level %u  Round %u", h->story_level, rnd);
        draw_text(c, 1004 - ui_text_width(c, 20, info) / 2, 119, 20.f / (7.f * 1.45f), .06f, .04f, .06f, 1, info);
        snprintf(info, sizeof info, german ? "ZUG %u" : "TURN %u", c->ui_extra.turn_number);
        draw_text(c, 1004 - ui_text_width(c, 20, info) / 2, 158, 20.f / (7.f * 1.45f), 1, 1, 1, 1, info);
        if (c->ui_chrome[19]) draw_chrome(c, 19, 92, 200, 1096, 360, 1, 1, 1, 1);
        else panel(92, 200, 1096, 360);
        if (c->tray_texture && c->tray_clips[TRAY_LOOP].count) {
            if (ui_count) flush_ui(c, 1280, 720, c->font);
            tray_tile(c->tray_clips[TRAY_LOOP].first, 118, 214, 78, 78,0.0f);
            flush_ui(c, 1280, 720, c->tray_texture);
        }
        player_progress(c, h, 200, 222, 340);
        menu_stats(c, s, h, german, 122, 302, 32, true);
        draw_text(c, 122, 432, 18.f / (7.f * 1.45f), 1, 1, 1, 1, german ? "Seelen" : "Souls");
        for (unsigned g = 0; g < 12; ++g) {
            bool on = (c->ui_extra.ghost_icons_mask & (1u << g)) != 0;
            draw_tex_tinted(c, c->ghost_tex[g][(c->ui_frame / 8u) % 4u], 136 + (g % 6) * 58, 456 + (g / 6) * 48, 44, 44,
                            on ? 1.f : .45f, on ? 1.f : .42f, on ? 1.f : .48f, on ? 1.f : .82f);
        }
        for (unsigned i = 0; i < 4; ++i) {
            unsigned row = i == 0 ? 0 : i + 1;
            float y = 232 + i * 74;
            draw_torn_button(c, 710, y, 326, 48, cursor == row, actions[i], 24);
            menu_region(c, 710, y, 326, 48, row, RFX_POINTER_ACTIVATE);
        }
        draw_torn_button(c, 122, 566, 180, 38, cursor == 1, german ? "Notizen" : "Notes", 20);
        menu_region(c, 122, 566, 180, 38, 1, RFX_POINTER_ACTIVATE);
        draw_torn_button(c, 962, 574, 198, 44, cursor == 5, german ? "Zurück" : "Back", 24);
        menu_region(c, 962, 574, 198, 44, 5, RFX_POINTER_ACTIVATE);
        return;
    }
    if (extras && settings_page) {
        const char *const labels[]={german ? "KAMERATEMPO" : "LOOK SPEED",german ? "GEHTEMPO" : "WALK SPEED",
            german ? "VERTIKAL UMKEHREN" : "INVERT Y",german ? "RENDERAUFLOESUNG" : "RENDER RESOLUTION",
            german ? "REGELN" : "RULESET",german ? "SPRACHE" : "LANGUAGE"};
        draw_gothic_frame(c,german ? "EINSTELLUNGEN" : "SETTINGS");
        rect(150,126,980,480,.10f,.075f,.09f,.95f);
        for (unsigned i=0;i<6;++i) {
            float y=i<3 ? 148+i*48 : (i==3 ? 294 : (i==4 ? 378 : 428));
            float height=i==3 ? 74 : 42;
            choice(312,y,656,height,cursor==i);
            LABEL(330,y+12,1.7f,"%s",labels[i]);
            if (i==3) {
                enum rfx_render_resolution selected=selected_resolution(menu);
                for (int preset=RFX_RES_216P;preset>=RFX_RES_NATIVE;--preset) {
                    float x=326+(RFX_RES_216P-preset)*127;
                    const char *name=german && preset==RFX_RES_NATIVE ? "NATIV" : render_resolutions[preset].label;
                    choice(x,y+31,120,38,selected==preset);
                    float tw=ui_text_width(c,15,name);
                    draw_text(c,x+(120-tw)/2,y+43,15.f/(7.f*1.45f),1,1,1,1,name);
                    menu_region(c,x,y+31,120,38,i,RFX_POINTER_RESOLUTION_BASE+preset);
                }
                continue;
            }
            menu_region(c,312,y,656,height,i,RFX_POINTER_ACTIVATE);
            const bool ruleset_locked=i==4 && s->scene_mode!=RFX_SCENE_TITLE;
            const char *value=i==0 ? speed[menu->camera_speed<=2 ? menu->camera_speed : 1] :
                i==1 ? speed[menu->walking_speed<=2 ? menu->walking_speed : 1] :
                i==2 ? (menu->invert_camera_y ? "ON" : "OFF") :
                i==4 ? (h->ruleset_mode==RFX_RULESET_CLASSIC_101 ?
                    (ruleset_locked ? (german ? "CLASSIC (TITEL)" : "CLASSIC (TITLE)") : "CLASSIC") :
                    (ruleset_locked ? (german ? "EXTENDED (TITEL)" : "EXTENDED (TITLE)") : "EXTENDED")) :
                lang_names[c->ui_extra.language_index & 15u];
            if (ruleset_locked) draw_text(c,720,y+13,1.5f,.7f,.66f,.59f,1,value);
            else LABEL(720,y+13,1.5f,"%s",value);
            if (i!=2 && !ruleset_locked) {
                LABEL(690,y+13,1.7f,"<"); LABEL(936,y+13,1.7f,">");
                menu_region(c,680,y,35,42,i,RFX_POINTER_LEFT);
                menu_region(c,928,y,40,42,i,RFX_POINTER_RIGHT);
            }
        }
        draw_torn_button(c,312,476,656,38,cursor==6,"AUDIO & VIDEO >",22);
        menu_region(c,312,476,656,38,6,RFX_POINTER_ACTIVATE);
        draw_torn_button(c,312,522,656,42,cursor==7,german ? "ZURUECK" : "BACK",22);
        menu_region(c,312,522,656,42,7,RFX_POINTER_ACTIVATE);
        centered(c,572,1.4f,german ? "HOCH/RUNTER   LINKS/RECHTS AENDERN   B / ESC ZURUECK" : "UP/DOWN   LEFT/RIGHT ADJUST   B / ESC BACK");
        return;
    }

    if (menu->menu_page == RFX_MENU_AUDIO_VIDEO) {
        rfx_host_settings_t hs = {100,100,100,100,0,1,1,0,0,0,0,0};
        (void)openreflux_ada_query_host_settings(&hs);
        const char *const labels[] = {german ? "GESAMT" : "MASTER", german ? "MUSIK" : "MUSIC",
            german ? "EFFEKTE" : "SFX", german ? "STIMME" : "VOICE",
            german ? "VOLLBILD" : "FULLSCREEN", "BLOOM", german ? "VIBRATION" : "RUMBLE",
            german ? "FPS-ANZEIGE" : "FPS HUD", german ? "RAUMKLANG" : "ROOM AUDIO"};
        const unsigned values[] = {hs.master_volume, hs.bgm_volume, hs.sfx_volume, hs.voice_volume,
                                   hs.fullscreen, hs.bloom_enabled, hs.rumble_enabled, hs.show_fps,
                                   hs.room_reverb};
        if (c->ui_chrome[3]) draw_gothic_frame(c,"AUDIO & VIDEO");
        else { rect(0,0,1280,720,0,0,0,.68f); panel(260,104,760,512); centered(c,112,2,"AUDIO & VIDEO"); }
        for (unsigned i = 0; i < 9; ++i) {
            float y = 138 + i * 40;
            choice(312,y,656,34,cursor == i);
            menu_region(c,312,y,656,34,i,RFX_POINTER_ACTIVATE);
            menu_region(c,680,y,35,34,i,RFX_POINTER_LEFT);
            menu_region(c,928,y,40,34,i,RFX_POINTER_RIGHT);
            LABEL(330,y+12,1.7f,"%s",labels[i]);
            LABEL(690,y+12,1.7f,"<"); LABEL(936,y+12,1.7f,">");
            if (i < 4) { LABEL(754,y+12,1.7f,"%u%%",values[i]); }
            else { LABEL(754,y+12,1.7f,"%s",values[i] ? (german ? "AN" : "ON") : (german ? "AUS" : "OFF")); }
        }
        draw_torn_button(c,312,508,656,44,cursor==9,german ? "ZURUECK" : "BACK",22);
        menu_region(c,312,508,656,44,9,RFX_POINTER_ACTIVATE);
        centered(c,568,1.4f,german ? "HOCH/RUNTER   LINKS/RECHTS AENDERN   B / ESC ZURUECK" : "UP/DOWN   LEFT/RIGHT ADJUST   B / ESC BACK");
        return;
    }

    if (c->ui_chrome[3] && menu->menu_page == RFX_MENU_PAUSE) {
        draw_gothic_frame(c,german ? "MENÜ" : "MENU");
        if (c->ui_chrome[11]) draw_chrome(c,11,100,128,220,56,1,1,1,1);
        else panel(100,128,220,56);
        if (!c->ui_chrome[11] && c->ui_chrome[12]) draw_chrome_fit(c,12,312,156,56,56,1,1,1,1);
        char coins[32];
        snprintf(coins,sizeof coins,"%u",s->coins);
        if (c->ui_fonts[1].ready && c->ui_fonts[1].tex)
            draw_prop_text(c,1,224-measure_prop_text(c,1,30,coins),138,30,1,1,1,1,coins);
        else draw_text(c,224-strlen(coins)*12,138,2,1,1,1,1,coins);
        if (c->tray_texture && c->tray_clips[TRAY_LOOP].count) {
            if (ui_count) flush_ui(c,1280,720,c->font);
            tray_tile(c->tray_clips[TRAY_LOOP].first,98,194,72,72,0.0f);
            flush_ui(c,1280,720,c->tray_texture);
        }
        player_progress(c,h,174,200,290);
        LABEL(124,304,2,german ? "ALKOHOLLIMIT %d" : "ALCOHOL LIMIT %d",s->player_max_intox);
        LABEL(124,346,2,german ? "KERZEN %u" : "CANDLES %u",s->candles);
        LABEL(124,388,2,german ? "HANDLIMIT %u" : "HAND LIMIT %u",h->active_hand_capacity);
        draw_torn_button(c,124,578,196,50,cursor==4,german ? "ZURUECK" : "BACK",24);
        menu_region(c,124,578,196,50,4,RFX_POINTER_ACTIVATE);
        for (unsigned i=0;i<4;i++) {
            float y=200+i*86;
            draw_torn_button(c,690,y,420,58,cursor==i,main_actions[i],25);
            menu_region(c,690,y,420,58,i,RFX_POINTER_ACTIVATE);
        }
        centered(c,624,1.4f,"D-PAD / W S MOVE   A / ENTER SELECT   B / ESC BACK");
        return;
    }
    if (c->ui_chrome[3]) {
        const char *heading = settings_page ? (german ? "EINSTELLUNGEN" : "SETTINGS") :
            (menu->menu_page == RFX_MENU_RESTORE_ERROR ? (german ? "Fehler" : "Error") :
             (menu->menu_page == RFX_MENU_QUIT ? (german ? "Spiel beenden" : "Quit Game") :
              (german ? "Titelbildschirm" : "Title Screen")));
        draw_gothic_frame(c,heading);
        if (settings_page) rect(150,126,980,488,.10f,.075f,.09f,.95f);
    } else {
        rect(0,0,1280,720,0,0,0,.68f);
        if (selecting) {
            panel(260,104,760,512);
            rect(260,104,760,3,.94f,.65f,.34f,1);
        }
    }
    if (menu->menu_page == RFX_MENU_RESTORE_ERROR) {
        draw_torn_panel(c,336,152,608,344,false);
        draw_centered_text(c,0,640,184,28,1,.94f,.86f,"Could not return to Title");
        draw_torn_button(c,434,302,412,48,true,"Back",22);
        menu_region(c,434,302,412,48,0,RFX_POINTER_ACTIVATE);
    } else if (!selecting) {
        const bool quit = menu->menu_page == RFX_MENU_QUIT;
        draw_torn_panel(c,336,152,608,344,false);
        draw_centered_text(c,0,640,184,28,1,.94f,.86f,quit ? "Quit OpenReflux?" : "Return to Title?");
        if (s->scene_mode == RFX_SCENE_TABLETOP)
            draw_centered_text(c,0,640,240,18,.88f,.82f,.76f,"The current round will end.");
        for (unsigned i = 0; i < 2; ++i) {
            float y = 302 + i * 64;
            draw_torn_button(c,434,y,412,48,cursor == i,i == 0 ? "Cancel" : (quit ? "Quit Game" : "Title Screen"),22);
            menu_region(c,434,y,412,48,i,RFX_POINTER_ACTIVATE);
        }
    } else {
        const char *const *labels = settings_page ? settings : main_actions;
        if (!c->ui_chrome[3] && !settings_page) LABEL(314,156,3,"%s",german ? "PAUSE" : "GAME PAUSED");
        if (!settings_page) {
            player_progress(c,h,314,230,202);
            LABEL(314,306,1.8f,german ? "MUENZEN %u" : "COINS %u",s->coins);
            LABEL(314,341,1.8f,german ? "ALKOHOLLIMIT %d" : "ALCOHOL LIMIT %d",s->player_max_intox);
            LABEL(314,376,1.8f,german ? "HANDLIMIT %u" : "HAND LIMIT %u",h->active_hand_capacity);
            LABEL(314,411,1.8f,german ? "KERZEN %u" : "CANDLES %u",s->candles);
        }
        const float left = settings_page ? 312 : 570;
        const float width = settings_page ? 656 : 398;
        const unsigned rows = settings_page ? 6 : 4;
        for (unsigned i = 0; i < rows; ++i) {
            float y = settings_page ? (i < 4 ? 150 + 54 * i : (i == 4 ? 398 : 452)) : 222 + 66 * i;
            if (settings_page && i == 3) {
                choice(left, y, width, 76, cursor == i);
                LABEL(left+22, y+10, 2, "%s", labels[i]);
                const enum rfx_render_resolution selected = selected_resolution(menu);
                for (int preset = RFX_RES_216P; preset >= RFX_RES_NATIVE; --preset) {
                    const float x = left + 14 + (RFX_RES_216P - preset) * 127;
                    const char *preset_label = german && preset == RFX_RES_NATIVE ? "NATIV" : render_resolutions[preset].label;
                    choice(x, y+31, 120, 38, selected == preset);
                    LABEL(x+60-5.4f*strlen(preset_label), y+43, 1.8f, "%s", preset_label);
                    menu_region(c, x, y+31, 120, 38, i, RFX_POINTER_RESOLUTION_BASE + preset);
                }
                continue;
            }
            float height = settings_page ? (i == 4 ? 44 : 46) : 50;
            choice(left,y,width,height,cursor == i);
            menu_region(c,left,y,width,height,i,RFX_POINTER_ACTIVATE);
            if (settings_page && (i == 0 || i == 1)) {
                choice(696,y+2,42,42,false);
                choice(909,y+2,42,42,false);
                LABEL(711,y+17,2,"<");
                LABEL(924,y+17,2,">");
                menu_region(c,696,y+2,42,42,i,RFX_POINTER_LEFT);
                menu_region(c,909,y+2,42,42,i,RFX_POINTER_RIGHT);
            }
            LABEL(left+22,y+17,2,"%s",labels[i]);
        }
        if (!settings_page) {
            choice(325,465,196,40,cursor == 4);
            menu_region(c,325,465,196,40,4,RFX_POINTER_ACTIVATE);
            LABEL(345,479,1.6f,c->trick_german ? "ZURUECK" : "BACK");
        }
        if (settings_page) {
            LABEL(754,167,2,"%s",speed[menu->camera_speed <= 2 ? menu->camera_speed : 1]);
            LABEL(754,221,2,"%s",speed[menu->walking_speed <= 2 ? menu->walking_speed : 1]);
            LABEL(754,275,2,"%s",menu->invert_camera_y ? (german ? "AN" : "ON") : (german ? "AUS" : "OFF"));
        }
    }
    centered(c,settings_page ? 578 : 552,1.6f,
             settings_page ? (german ? "HOCH/RUNTER   LINKS/RECHTS AENDERN   B / ESC ZURUECK"
                                     : "UP/DOWN   LEFT/RIGHT ADJUST   B / ESC BACK")
                           : "D-PAD / W S MOVE   A / ENTER SELECT   B / ESC BACK");
}

static void player_hand_layer(rfx_render_ctx_t *c, uint8_t texture_id)
{
    if (texture_id < PLAYER_HAND_FIRST_TEXTURE || texture_id > PLAYER_HAND_LAST_TEXTURE) return;
    GLuint texture = c->textures[texture_id];
    if (!texture) return;

    rect(0,0,1280,720,1,1,1,1);
    ui_verts[11] = 4;
    flush_ui(c,1280,720,texture);
}

static void release_bloom_target(rfx_render_ctx_t *c, struct bloom_target *target)
{
    rfx_forget_framebuffer(c, target->fbo);
    glDeleteFramebuffers(1, &target->fbo);
    glDeleteTextures(1, &target->texture);
    *target = (struct bloom_target){0};
}

static void release_bar_bloom_targets(rfx_render_ctx_t *c, struct bar_bloom *bloom)
{
    release_bloom_target(c, &bloom->capture);
    for (unsigned i = 0; i < sizeof bloom->mips / sizeof bloom->mips[0]; ++i)
        release_bloom_target(c, &bloom->mips[i]);
    release_bloom_target(c, &bloom->mask);
    release_bloom_target(c, &bloom->dof_scratch);
    bloom->width = bloom->height = 0;
    bloom->capture_failed = bloom->mips_failed = bloom->mask_failed = false;
    bloom->hint_slots = 0;
}

static bool allocate_bloom_target(rfx_render_ctx_t *c, struct bloom_target *target, GLint width, GLint height, GLenum sampling)
{
    glGenTextures(1, &target->texture);
    texture_setup(GL_TEXTURE_2D, target->texture, sampling);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    glGenFramebuffers(1, &target->fbo);
    rfx_bind_framebuffer(c, GL_DRAW_FRAMEBUFFER, target->fbo);
    glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, target->texture, 0);
    const GLenum status = glCheckFramebufferStatus(GL_DRAW_FRAMEBUFFER);
    if (glGetError() != GL_NO_ERROR || !target->texture || !target->fbo ||
        status != GL_FRAMEBUFFER_COMPLETE) {
        release_bloom_target(c, target);
        return false;
    }
    target->width = width;
    target->height = height;
    return true;
}

static void begin_bloom_passes(rfx_render_ctx_t *c)
{
    c->ui_state_valid = false;
    const struct bar_bloom *bloom = &c->bloom;
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);
    glUseProgram(bloom->program);
    glUniform1i(bloom->source, 0);
    glUniform1i(bloom->encoded_hint_mask, false);
    glActiveTexture(GL_TEXTURE0);
    glBindVertexArray(c->screen_vao);
}

static void draw_bloom_pass(rfx_render_ctx_t *c, const struct bloom_target *target,
                            GLuint source, GLint pass, float radius_x, float radius_y)
{
    rfx_bind_framebuffer(c, GL_DRAW_FRAMEBUFFER, target->fbo);
    rfx_viewport(c, 0, 0, target->width, target->height);
    glUniform1i(c->bloom.pass, pass);
    glUniform2f(c->bloom.radius, radius_x, radius_y);
    glBindTexture(GL_TEXTURE_2D, source);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
}

#if !defined(RFX_BACKEND_KMSDRM)
static void soften_duel_backdrop(rfx_render_ctx_t *c, GLuint texture)
{
    struct bloom_target *scratch = &c->bloom.dof_scratch;
    const GLuint draw = c->cur_draw_fbo, read = c->cur_read_fbo;
    GLint viewport[4];
    memcpy(viewport, c->cur_viewport, sizeof viewport);
    const GLint width = viewport[2], height = viewport[3];
    if (scratch->width != width || scratch->height != height) {
        glActiveTexture(GL_TEXTURE0);
        release_bloom_target(c, scratch);
        if (!allocate_bloom_target(c, scratch, width, height, GL_LINEAR)) {
            rfx_bind_framebuffer(c, GL_DRAW_FRAMEBUFFER, draw);
            rfx_bind_framebuffer(c, GL_READ_FRAMEBUFFER, read);
            rfx_viewport(c, viewport[0], viewport[1], width, height);
            return;
        }
    }
    begin_bloom_passes(c);
    draw_bloom_pass(c, scratch, texture, 4, 1.6f / width, 1.6f / height);
    rfx_bind_framebuffer(c, GL_DRAW_FRAMEBUFFER, draw);
    rfx_viewport(c, viewport[0], viewport[1], width, height);
    glUniform1i(c->bloom.pass, 4);
    glUniform2f(c->bloom.radius, 2.6f / width, 2.6f / height);
    glBindTexture(GL_TEXTURE_2D, scratch->texture);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    rfx_bind_framebuffer(c, GL_READ_FRAMEBUFFER, read);
    glEnable(GL_DEPTH_TEST);
}
#endif

static unsigned project_bar_hints(const rfx_render_ctx_t *c, const rfx_render_state_t *s, float aspect,
                              const GLint viewport[4], float bounds[4])
{
    float mvp[16];
    room_projection(c, mvp, s, aspect);
    // Include the outer halo and a full scene texel for sampling and rounding at reduced resolutions.
    float offset = fmaxf(fmaxf(c->soul_hint_profile[3], c->soul_focus_profile[3]),
                         .6f * fmaxf(c->soul_hint_profile[4], c->soul_focus_profile[4]));
    const float pad[] = {offset / 1280.f + 1.f / viewport[2], offset / 720.f + 1.f / viewport[3]};
    bounds[0] = bounds[1] = 1.f;
    bounds[2] = bounds[3] = 0.f;
    unsigned visible = 0;
    const unsigned active = soul_hint_slots(c);
    for (unsigned i = 0; i < BAR_HINT_COUNT; ++i) {
        if (!(active & (1u << i))) continue;
        const struct bar_hint_bounds *box = &c->bar_layout.hint_bounds[i];
        if (box->min[0] > box->max[0]) continue;
        float min[2] = {INFINITY, INFINITY}, max[2] = {-INFINITY, -INFINITY};
        unsigned front = 0;
        for (unsigned j = 0; j < 8; ++j) {
            float x = j & 1 ? box->max[0] : box->min[0];
            float y = j & 2 ? box->max[1] : box->min[1];
            float z = j & 4 ? box->max[2] : box->min[2];
            float w = mvp[3] * x + mvp[7] * y + mvp[11] * z + mvp[15];
            if (w < .1f) continue;
            ++front;
            for (unsigned k = 0; k < 2; ++k) {
                float uv = .5f + .5f * ((mvp[k] * x + mvp[4+k] * y + mvp[8+k] * z + mvp[12+k]) / w);
                min[k] = fminf(min[k], uv);
                max[k] = fmaxf(max[k], uv);
            }
        }
        if (!front) continue;
        if (front < 8) {
            // A clipping plane crosses the box, so use the full screen for this view.
            bounds[0] = bounds[1] = 0.f;
            bounds[2] = bounds[3] = 1.f;
            return active;
        }
        if (max[0] + pad[0] < 0.f || min[0] - pad[0] > 1.f ||
            max[1] + pad[1] < 0.f || min[1] - pad[1] > 1.f) continue;
        visible |= 1u << i;
        for (unsigned k = 0; k < 2; ++k) {
            bounds[k] = fmaxf(0.f, fminf(bounds[k], min[k] - pad[k]));
            bounds[k+2] = fminf(1.f, fmaxf(bounds[k+2], max[k] + pad[k]));
        }
    }
    return visible;
}

static float soul_hint_pulse(const float motion[7], float time_sec)
{
    const float phase = fmodf(fmaxf(0.f, time_sec), motion[1]) / motion[1];
    float envelope;
    if (phase < motion[4]) {
        const float rise = phase / motion[4];
        envelope = rise * rise * (3.f - 2.f * rise);
    } else {
        envelope = powf((1.f - phase) / (1.f - motion[4]), motion[5]);
    }
    const float strength = motion[2] + (motion[3] - motion[2]) * envelope;
    return 1.f + motion[0] * (strength - 1.f);
}

static void composite_bar_bloom(rfx_render_ctx_t *c, const GLint viewport[4], bool hints, bool overlay, float time_sec)
{
    c->ui_state_valid = false;
    const struct bar_bloom *bloom = &c->bloom;
    const bool skip_bloom = overlay || !c->bloom_enabled;
    glUseProgram(bloom->program);
    glBindVertexArray(c->screen_vao);
    glDisable(GL_DEPTH_TEST);
    glEnable(GL_BLEND);
    glBlendFuncSeparate(GL_ONE, GL_ONE, GL_ZERO, GL_ONE);
    glUniform1i(bloom->pass, 0);
    glUniform1i(bloom->source, 0);
    glUniform1i(bloom->room, 1);
    glUniform1i(bloom->soul_hints, hints);
    glUniform1i(bloom->hint_overlay, skip_bloom);
    glUniform1i(bloom->encoded_hint_mask, hints && bloom->hint_slots);
    if (hints && bloom->hint_slots) {
        glUniform1i(bloom->mask_loc, 2);
        glUniform4fv(bloom->hint_bounds_loc, 1, bloom->hint_bounds);
        glUniform1i(bloom->visible_hint_slots, (GLint)bloom->hint_slots);
        const int focus = c->search_offer.enabled ? (int)c->search_offer.focus - 1 : -2;
        glUniform1i(bloom->reference_focus_slot, focus);
        glActiveTexture(GL_TEXTURE2);
        glBindTexture(GL_TEXTURE_2D, bloom->mask.texture);
        const float *p = c->soul_focus_profile;
        glUniform4f(bloom->focus_color, p[0], p[1], p[2], p[5]);
        glUniform4f(bloom->focus_params, p[3], p[4], p[6], p[7]);
        const float aspect = (float)viewport[2] / viewport[3];
        const float x_scale = c->bar_navigation && c->bar_field_of_view > 0
            ? 1.0f / tanf(c->bar_field_of_view * 0.00872664626f) : 1.7f / aspect;
        const float u = .5f * x_scale * c->soul_focus_radius / c->soul_focus_reach;
        glUniform2f(bloom->focus_aperture, u, u * aspect);
    }
    if (hints) {
        const float *p = c->soul_hint_profile;
        glUniform4f(bloom->hint_color, p[0], p[1], p[2], p[5]);
        glUniform4f(bloom->hint_params, p[3], p[4], p[6], p[7]);
        if (overlay)
            glUniform4f(bloom->hint_motion,
                        soul_hint_pulse(c->soul_hint_motion, time_sec),
                        soul_hint_pulse(c->soul_focus_motion, time_sec),
                        c->soul_hint_motion[6], c->soul_focus_motion[6]);
        else if (skip_bloom)
            glUniform4f(bloom->hint_motion, 1.0f, 1.0f, 0.0f, 0.0f);
    }
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, bloom->capture.texture ? bloom->capture.texture : c->white);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, bloom->mips[0].texture ? bloom->mips[0].texture : c->white);
    const bool scissor = skip_bloom && hints && bloom->hint_slots;
    if (!scissor || begin_viewport_scissor(viewport, bloom->hint_bounds, 2)) {
        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
        if (scissor) glDisable(GL_SCISSOR_TEST);
    }
    glDisable(GL_BLEND);
    glEnable(GL_DEPTH_TEST);
}

static void draw_bar_bloom(rfx_render_ctx_t *c, const rfx_render_state_t *s, float aspect,
                          const GLint viewport[4])
{
    struct bar_bloom *bloom = &c->bloom;
    bloom->hint_slots = 0;
    if (!bloom->program || !c->bar_layout.lighting || viewport[2] < 16 || viewport[3] < 16)
        return;
    if (!c->bloom_enabled && !c->soul_hints_active) return;

    const GLuint draw = c->cur_draw_fbo, read = c->cur_read_fbo;
    if (!draw && c->default_samples > 0) return;

    const int levels =
#if defined(RFX_BACKEND_KMSDRM)
        3;
#else
        4;
#endif
    const GLint half_width = viewport[2] / 2, half_height = viewport[3] / 2;
    if (bloom->width != viewport[2] || bloom->height != viewport[3]) {
        release_bar_bloom_targets(c, bloom);
        bloom->width = viewport[2];
        bloom->height = viewport[3];
    }
    const bool focus = c->soul_hints_active && c->soul_focus_reach > 0;
    const bool capture = (c->bloom_enabled || !focus) && !bloom->capture_failed;
    const unsigned visible = focus && !bloom->mask_failed
        ? project_bar_hints(c, s, aspect, viewport, bloom->hint_bounds) : 0;
    if (!capture && !visible) return;
    rfx_bind_framebuffer(c, GL_READ_FRAMEBUFFER, draw);
    if (capture) {
        const bool new_capture = !bloom->capture.fbo;
        if (new_capture) {
            glActiveTexture(GL_TEXTURE0);
            bloom->capture_failed = !allocate_bloom_target(c, &bloom->capture, half_width, half_height, GL_LINEAR);
        }
        if (!bloom->capture_failed) {
            rfx_bind_framebuffer(c, GL_DRAW_FRAMEBUFFER, bloom->capture.fbo);
            glBlitFramebuffer(viewport[0], viewport[1], viewport[0] + viewport[2], viewport[1] + viewport[3],
                              0, 0, half_width, half_height, GL_COLOR_BUFFER_BIT, GL_LINEAR);
            if (new_capture && glGetError() != GL_NO_ERROR) {
                bloom->capture_failed = true;
                release_bloom_target(c, &bloom->capture);
            }
        }
    }

    bool mask_ready = false;
    if (visible) {
        glActiveTexture(GL_TEXTURE0);
        const bool new_mask = !bloom->mask.fbo;
        const bool allocated = !new_mask ||
            allocate_bloom_target(c, &bloom->mask, viewport[2], viewport[3], GL_NEAREST);
        if (allocated) {
            // Preserve the discrete IDs independently from the linearly downsampled window bloom.
            rfx_bind_framebuffer(c, GL_DRAW_FRAMEBUFFER, bloom->mask.fbo);
            glBlitFramebuffer(viewport[0], viewport[1], viewport[0] + viewport[2], viewport[1] + viewport[3],
                              0, 0, viewport[2], viewport[3], GL_COLOR_BUFFER_BIT, GL_NEAREST);
        }
        mask_ready = allocated && (!new_mask || glGetError() == GL_NO_ERROR);
        if (mask_ready) bloom->hint_slots = visible;
        if (!mask_ready) {
            bloom->mask_failed = true;
            release_bloom_target(c, &bloom->mask);
        }
    }
    rfx_bind_framebuffer(c, GL_READ_FRAMEBUFFER, read);
    const struct bloom_target *mips = bloom->mips;
    if (c->bloom_enabled && bloom->capture.fbo && !bloom->mips_failed && !mips[0].fbo) {
        glActiveTexture(GL_TEXTURE0);
        for (int i = 0; i < levels && !bloom->mips_failed; ++i) {
            const GLint width = half_width >> i, height = half_height >> i;
            bloom->mips_failed = !allocate_bloom_target(c, &bloom->mips[i], width < 2 ? 2 : width,
                                                        height < 2 ? 2 : height, GL_LINEAR);
        }
        if (bloom->mips_failed) {
            for (int i = 0; i < levels; ++i) release_bloom_target(c, &bloom->mips[i]);
        }
    }
    const bool blur = c->bloom_enabled && bloom->capture.fbo && mips[0].fbo;
    if (blur) {
        begin_bloom_passes(c);
        draw_bloom_pass(c, &mips[0], bloom->capture.texture, 1, 1.0f / mips[0].width, 1.0f / mips[0].height);
        for (int i = 1; i < levels; ++i)
            draw_bloom_pass(c, &mips[i], mips[i - 1].texture, 2, 1.0f / mips[i].width, 1.0f / mips[i].height);
        glEnable(GL_BLEND);
        glBlendFuncSeparate(GL_ONE, GL_ONE, GL_ZERO, GL_ONE);
        for (int i = levels - 1; i > 0; --i)
            draw_bloom_pass(c, &mips[i - 1], mips[i].texture, 3, 1.35f / mips[i].width, 1.35f / mips[i].height);
        glDisable(GL_BLEND);
    }

    rfx_bind_framebuffer(c, GL_DRAW_FRAMEBUFFER, draw);
    rfx_viewport(c, viewport[0], viewport[1], viewport[2], viewport[3]);
    const bool hints = c->soul_hints_active && c->soul_hint_motion[1] == 0 &&
        (focus ? mask_ready : bloom->capture.fbo != 0);
    if (blur || (!c->bloom_enabled && hints)) composite_bar_bloom(c, viewport, hints, false, 0.f);
}

static void finish_static_bar(rfx_render_ctx_t *c, const rfx_render_state_t *s, float aspect,
                              const GLint viewport[4])
{
    draw_bar_bloom(c, s, aspect, viewport);
    if (c->soul_hints_active) {
        // Alpha is only a temporary object mask. Return the room to opaque before drawing sprites.
        glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_TRUE);
        glClearBufferfv(GL_COLOR, 0, (const GLfloat[4]){0, 0, 0, 1});
        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    }
}

static bool bind_bar_framebuffer(rfx_render_ctx_t *c, struct bar_framebuffer *target, GLint width, GLint height,
                                 GLenum color_fmt, GLenum depth_fmt, GLint samples, bool use_tex_color)
{
#if !defined(__linux__)
    if (samples > 0 && !glRenderbufferStorageMultisample) return false;
#endif
    const bool color_is_texture = use_tex_color && samples == 0;
    if (target->fbo && target->width == width && target->height == height &&
        target->color_fmt == color_fmt && target->depth_fmt == depth_fmt && target->samples == samples &&
        (target->color_tex != 0) == color_is_texture) {
        rfx_bind_framebuffer(c, GL_FRAMEBUFFER, target->fbo);
        return true;
    }
    release_bar_framebuffer(c, target);
    glGenFramebuffers(1, &target->fbo);
    rfx_bind_framebuffer(c, GL_FRAMEBUFFER, target->fbo);
    if (color_is_texture) {
        glGenTextures(1, &target->color_tex);
        texture_setup(GL_TEXTURE_2D, target->color_tex, GL_LINEAR);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, target->color_tex, 0);
    } else {
        glGenRenderbuffers(1, &target->color);
        glBindRenderbuffer(GL_RENDERBUFFER, target->color);
        if (samples > 0)
            glRenderbufferStorageMultisample(GL_RENDERBUFFER, samples, color_fmt, width, height);
        else
            glRenderbufferStorage(GL_RENDERBUFFER, color_fmt, width, height);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, target->color);
    }
    glGenRenderbuffers(1, &target->depth);
    glBindRenderbuffer(GL_RENDERBUFFER, target->depth);
    if (samples > 0)
        glRenderbufferStorageMultisample(GL_RENDERBUFFER, samples, depth_fmt, width, height);
    else
        glRenderbufferStorage(GL_RENDERBUFFER, depth_fmt, width, height);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, target->depth);
    const GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
    if (glGetError() == GL_NO_ERROR && target->fbo && status == GL_FRAMEBUFFER_COMPLETE) {
        target->width = width;
        target->height = height;
        target->color_fmt = color_fmt;
        target->depth_fmt = depth_fmt;
        target->samples = samples;
        return true;
    }
    release_bar_framebuffer(c, target);
    return false;
}

static bool begin_scene_resolution(rfx_render_ctx_t *c, const GLint viewport[4],
                                   const rfx_game_menu_state_t *menu, bool walking, bool needs_alpha,
                                   GLint previous[2], GLint scene[4])
{
    memcpy(scene, viewport, 4 * sizeof *scene);
    if (c->last_viewport_w != viewport[2] || c->last_viewport_h != viewport[3]) {
        release_bar_framebuffer(c, &c->scene_target);
        c->scene_failed_width = c->scene_failed_height = 0;
        c->last_viewport_w = viewport[2];
        c->last_viewport_h = viewport[3];
    }
    unsigned width = render_resolutions[selected_resolution(menu)].width;
#if defined(RFX_BACKEND_KMSDRM)
    if (walking) {
        enum rfx_render_resolution selected = selected_resolution(menu);
        if (selected == RFX_RES_NATIVE || selected == RFX_RES_720P || selected == RFX_RES_540P)
            width = render_resolutions[RFX_RES_360P].width;
        else if (selected == RFX_RES_360P)
            width = render_resolutions[RFX_RES_216P].width;
    }
#else
    (void)walking;
#endif
    if (!width || width == (unsigned)viewport[2]) {
        if (!needs_alpha) return false;
        GLint alpha_bits = 8;
        if (c->is_gles) alpha_bits = c->default_alpha_bits;
        if (alpha_bits) return false;
        width = (unsigned)viewport[2];
    }
    GLint height = (GLint)((uint64_t)(unsigned)viewport[3] * width / (unsigned)viewport[2]);
    if (height <= 0 ||
        (c->scene_failed_width == (GLint)width && c->scene_failed_height == height)) return false;
    previous[0] = (GLint)c->cur_draw_fbo;
    previous[1] = (GLint)c->cur_read_fbo;
    if (!bind_bar_framebuffer(c, &c->scene_target, (GLint)width, height, GL_RGBA8, GL_DEPTH_COMPONENT16, 0, true)) {
        rfx_bind_framebuffer(c, GL_DRAW_FRAMEBUFFER, (GLuint)previous[0]);
        rfx_bind_framebuffer(c, GL_READ_FRAMEBUFFER, (GLuint)previous[1]);
        c->scene_failed_width = (GLint)width;
        c->scene_failed_height = height;
        return false;
    }
    scene[0] = scene[1] = 0;
    scene[2] = (GLint)width;
    scene[3] = height;
    rfx_viewport(c, 0, 0, scene[2], scene[3]);
    c->cur_draw_fbo = c->cur_read_fbo = c->scene_target.fbo;
    c->draw_fbo_valid = c->read_fbo_valid = true;
    memcpy(c->cur_viewport, scene, sizeof c->cur_viewport);
    glDepthMask(GL_TRUE);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    return true;
}

static void end_scene_resolution(rfx_render_ctx_t *c, const GLint viewport[4], const GLint scene[4], const GLint previous[2])
{
    rfx_bind_framebuffer(c, GL_DRAW_FRAMEBUFFER, (GLuint)previous[0]);
    rfx_bind_framebuffer(c, GL_READ_FRAMEBUFFER, c->scene_target.fbo);
    rfx_viewport(c, viewport[0], viewport[1], viewport[2], viewport[3]);
    if (c->scene_target.color_tex && c->post_fx_prog && scene[2] < viewport[2]) {
        c->ui_state_valid = false;
        glDisable(GL_DEPTH_TEST);
        glDisable(GL_BLEND);
        glUseProgram(c->post_fx_prog);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, c->scene_target.color_tex);
        glUniform1i(c->post_fx_tex, 0);
        glUniform1i(c->post_fx_mode, 5);
        glUniform2f(c->post_fx_res, (float)scene[2], (float)scene[3]);
        glBindVertexArray(c->screen_vao);
        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
        glEnable(GL_DEPTH_TEST);
    } else {
        glBlitFramebuffer(0, 0, scene[2], scene[3], viewport[0], viewport[1],
            viewport[0] + viewport[2], viewport[1] + viewport[3], GL_COLOR_BUFFER_BIT, GL_LINEAR);
    }
    rfx_invalidate_fbo(GL_READ_FRAMEBUFFER, 2, (const GLenum[]){GL_COLOR_ATTACHMENT0, GL_DEPTH_ATTACHMENT});
    rfx_bind_framebuffer(c, GL_READ_FRAMEBUFFER, (GLuint)previous[1]);
    c->cur_draw_fbo = (GLuint)previous[0]; c->cur_read_fbo = (GLuint)previous[1];
    memcpy(c->cur_viewport, viewport, sizeof c->cur_viewport);
}

static bool draw_cached_bar(rfx_render_ctx_t *c, const rfx_render_state_t *s, const GLint viewport[4],
                            struct bar_framebuffer *msaa)
{
    struct bar_view_cache *cache = &c->bar_cache;
    if (!c->bar_layout.uploaded_batches ||
        s->scene_mode != RFX_SCENE_BAR3D || s->prologue_light)
        return false;

    const float eff_yaw = (c->bar_turn_yaw_valid && c->bar_turn_scene == s->scene_mode) ? c->bar_turn_yaw_vis : s->cam_yaw_rad;
    const float camera[5] = {s->cam_pos[0], s->cam_pos[1], s->cam_pos[2], eff_yaw, s->cam_pitch_rad};
    if (memcmp(viewport, cache->viewport, sizeof cache->viewport) != 0) {
        release_bar_framebuffer(c, &cache->target);
        memcpy(cache->viewport, viewport, sizeof cache->viewport);
        cache->has_view = cache->valid = cache->failed = false;
        cache->blit_checked = false;
        c->scene_failed_width = c->scene_failed_height = 0;
    }

    // Render moving views directly. A repeated view can share both the color
    // and depth of the static room while the actors, flames and UI still animate.
    if (!cache->has_view || c->search_after_loss != cache->after_loss ||
        c->soul_hints_active != cache->soul_hints || c->bloom_enabled != cache->bloom_enabled ||
        soul_hint_slots(c) != cache->soul_slots ||
        (fabsf(camera[0] - cache->camera[0]) > 1e-6f ||
         fabsf(camera[1] - cache->camera[1]) > 1e-6f ||
         fabsf(camera[2] - cache->camera[2]) > 1e-6f ||
         fabsf(camera[3] - cache->camera[3]) > 1e-6f ||
         fabsf(camera[4] - cache->camera[4]) > 1e-6f)) {
        memcpy(cache->camera, camera, sizeof camera);
        cache->after_loss = c->search_after_loss;
        cache->soul_hints = c->soul_hints_active;
        cache->bloom_enabled = c->bloom_enabled;
        cache->soul_slots = (uint8_t)soul_hint_slots(c);
        cache->has_view = true;
        cache->valid = false;
        return false;
    }
    if (cache->failed) return false;

    GLuint draw = c->cur_draw_fbo, read = c->cur_read_fbo;
    GLenum depth_fmt = draw && draw == c->post_fx_fbo ? GL_DEPTH_COMPONENT24 :
        draw != 0 ? c->scene_target.depth_fmt :
        (c->default_depth_bits >= 24 ? GL_DEPTH_COMPONENT24 : GL_DEPTH_COMPONENT16);
    if (!depth_fmt) depth_fmt = GL_DEPTH_COMPONENT16;
    GLint samples = draw == 0 ? c->default_samples : 0;
    if (samples != 0) return false;
    if (cache->target.fbo && cache->target.depth_fmt != depth_fmt) cache->valid = false;

    if (!cache->valid) {
        GLint saved_viewport[4];
        memcpy(saved_viewport, c->cur_viewport, sizeof saved_viewport);
        cache->blit_checked = false;
        bool ready = bind_bar_framebuffer(c, &cache->target, viewport[2], viewport[3], GL_RGBA8, depth_fmt, 0, false);
        if (ready) {
            rfx_viewport(c, 0, 0, viewport[2], viewport[3]);
            c->cur_draw_fbo = c->cur_read_fbo = cache->target.fbo;
            c->draw_fbo_valid = c->read_fbo_valid = true;
            memcpy(c->cur_viewport, (GLint[4]){0, 0, viewport[2], viewport[3]}, sizeof c->cur_viewport);
            glDepthMask(GL_TRUE);
            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
            const float aspect = (float)viewport[2] / viewport[3];
            draw_scene3d(c, s, aspect, 0, false, 0, msaa);
            finish_static_bar(c, s, aspect, (GLint[4]){0, 0, viewport[2], viewport[3]});
            ready = glGetError() == GL_NO_ERROR;
        }
        rfx_bind_framebuffer(c, GL_DRAW_FRAMEBUFFER, draw);
        rfx_bind_framebuffer(c, GL_READ_FRAMEBUFFER, read);
        rfx_viewport(c, saved_viewport[0], saved_viewport[1], saved_viewport[2], saved_viewport[3]);
        c->cur_draw_fbo = draw; c->cur_read_fbo = read;
        memcpy(c->cur_viewport, saved_viewport, sizeof c->cur_viewport);
        if (!ready) {
            release_bar_framebuffer(c, &cache->target);
            cache->failed = true;
            return false;
        }
    }

    rfx_bind_framebuffer(c, GL_READ_FRAMEBUFFER, cache->target.fbo);
    glBlitFramebuffer(0, 0, viewport[2], viewport[3], viewport[0], viewport[1],
        viewport[0] + viewport[2], viewport[1] + viewport[3],
        GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT, GL_NEAREST);
    rfx_bind_framebuffer(c, GL_READ_FRAMEBUFFER, read);
    bool blit_failed = !cache->blit_checked && glGetError() != GL_NO_ERROR;
    cache->blit_checked = true;
    if (blit_failed) {
        release_bar_framebuffer(c, &cache->target);
        cache->failed = true;
        cache->valid = false;
        glDepthMask(GL_TRUE);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        return false;
    }
    cache->valid = true;
    glEnable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);
    return true;
}

static bool begin_post_fx(rfx_render_ctx_t *c, const GLint viewport[4], GLuint *prev_fbo)
{
    *prev_fbo = c->cur_draw_fbo;
    if (!c->post_fx_fbo || c->post_fx_w != viewport[2] || c->post_fx_h != viewport[3]) {
        if (c->post_fx_fbo) { rfx_forget_framebuffer(c, c->post_fx_fbo); glDeleteFramebuffers(1, &c->post_fx_fbo); }
        if (c->post_fx_color) glDeleteTextures(1, &c->post_fx_color);
        if (c->post_fx_depth) glDeleteRenderbuffers(1, &c->post_fx_depth);
        c->post_fx_fbo = c->post_fx_color = c->post_fx_depth = 0;
        c->post_fx_w = c->post_fx_h = 0;
        glGenFramebuffers(1, &c->post_fx_fbo);
        rfx_bind_framebuffer(c, GL_FRAMEBUFFER, c->post_fx_fbo);
        glGenTextures(1, &c->post_fx_color);
        glBindTexture(GL_TEXTURE_2D, c->post_fx_color);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, viewport[2], viewport[3], 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, c->post_fx_color, 0);
        glGenRenderbuffers(1, &c->post_fx_depth);
        glBindRenderbuffer(GL_RENDERBUFFER, c->post_fx_depth);
        glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, viewport[2], viewport[3]);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, c->post_fx_depth);
        if (!c->post_fx_fbo || !c->post_fx_color || !c->post_fx_depth ||
            glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
            rfx_bind_framebuffer(c, GL_FRAMEBUFFER, *prev_fbo);
            if (c->post_fx_fbo) { rfx_forget_framebuffer(c, c->post_fx_fbo); glDeleteFramebuffers(1, &c->post_fx_fbo); }
            if (c->post_fx_color) glDeleteTextures(1, &c->post_fx_color);
            if (c->post_fx_depth) glDeleteRenderbuffers(1, &c->post_fx_depth);
            c->post_fx_fbo = c->post_fx_color = c->post_fx_depth = 0;
            return false;
        }
        c->post_fx_w = viewport[2];
        c->post_fx_h = viewport[3];
    } else {
        rfx_bind_framebuffer(c, GL_FRAMEBUFFER, c->post_fx_fbo);
    }
    c->cur_draw_fbo = c->cur_read_fbo = c->post_fx_fbo;
    rfx_viewport(c, 0, 0, viewport[2], viewport[3]);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    return true;
}

static void end_post_fx(rfx_render_ctx_t *c, const GLint viewport[4], GLuint prev_fbo, float time_sec)
{
    if (ui_count) flush_ui(c, 1280, 720, c->font);
    rfx_invalidate_fbo(GL_FRAMEBUFFER, 1, (const GLenum[]){GL_DEPTH_ATTACHMENT});
    rfx_bind_framebuffer(c, GL_FRAMEBUFFER, prev_fbo);
    rfx_viewport(c, viewport[0], viewport[1], viewport[2], viewport[3]);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);
    c->ui_state_valid = false;
    glUseProgram(c->post_fx_prog);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, c->post_fx_color);
    glUniform1i(c->post_fx_tex, 0);
    glUniform1i(c->post_fx_mode, (GLint)c->v2.visual_shader_mode);
    glUniform1f(c->post_fx_time, time_sec);
    glUniform2f(c->post_fx_res, (float)viewport[2], (float)viewport[3]);
    glBindVertexArray(c->screen_vao);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    glEnable(GL_DEPTH_TEST);
}

static void draw_duel_fg(rfx_render_ctx_t *c, GLuint fg_tex, unsigned slot, const GLint viewport[4])
{
    const float *s = c->duel_fg_scissor[slot];
    if (s[0] > 0.0f || s[1] > 0.0f || s[2] < 1.0f || s[3] < 1.0f) {
        if (ui_count) flush_ui(c, 1280, 720, c->font);
        if (!begin_viewport_scissor(viewport, s, 0)) return;
        draw_tex_mode(c, fg_tex, 0, 720, 1280, -720, 1, 1, 1, 1, 0, 0, 0, 9.0f);
        glDisable(GL_SCISSOR_TEST);
    } else {
        emit_ui_quad(0, 720, 1280, -720, 1, 1, 1, 1, 0, 0, 1.0f, 9.0f);
        c->ui_duel_fg = fg_tex;
    }
}

void rfx_render_frame(rfx_render_ctx_t *c,const rfx_render_state_t *s,
                      const rfx_hud_state_t *h, const rfx_game_menu_state_t *menu,
                      uint8_t player_hand, uint8_t subtitle, const rfx_video_frame_t *frame, float time_sec)
{
    if (!c || !c->gl_ready || !s) return;
    c->ui_time = time_sec;
    const float dt = time_sec - c->smooth_drunk_time;
    c->focus_step = dt > 0.0f ? fminf(1.0f, fmaxf(0.0f, 1.0f - expf(-22.0f * dt))) : 1.0f;
    if (s->scene_mode == RFX_SCENE_TABLETOP && h && h->match_phase == RFX_PHASE_GLASS_PICK) {
        bool entering = !c->glass_focus_active;
        c->glass_focus_active = true;
        for (unsigned i = 0; i < RFX_MAX_TRAY_SLOTS; ++i)
            c->glass_focus_smooth[i] = damp_focus(c->glass_focus_smooth[i], i == h->cursor_slot,
                                                   entering ? 1.0f : c->focus_step);
    } else {
        c->glass_focus_active = false;
        memset(c->glass_focus_smooth, 0, sizeof c->glass_focus_smooth);
    }
    if (dt <= 0.0f || !c->smooth_drunk_valid || s->scene_mode != c->smooth_drunk_scene) {
        c->smooth_drunk_pct = s->drunk_shader_pct;
        c->smooth_drunk_valid = true;
        c->smooth_drunk_scene = s->scene_mode;
    } else {
        const float k = 1.0f - expf(-10.0f * dt);
        c->smooth_drunk_pct += (s->drunk_shader_pct - c->smooth_drunk_pct) * k;
    }
    c->smooth_drunk_time = time_sec;
    if (s->scene_mode != RFX_SCENE_TABLETOP || !h) {
        c->prep_prev_phase = RFX_PHASE_LINEUP_AND_CHANGE;
        c->prep_card_count = 0;
        rfx_render_prep_clear_focus(c);
    }
    if (s->scene_mode == RFX_SCENE_BAR3D || s->scene_mode == RFX_SCENE_RESTROOM3D ||
        s->scene_mode == RFX_SCENE_ROOM3D) {
        if (!c->bar_turn_yaw_valid || c->bar_turn_scene != s->scene_mode) {
            c->bar_turn_yaw_vis = s->cam_yaw_rad;
            c->bar_turn_yaw_valid = true;
            c->bar_turn_scene = s->scene_mode;
        } else {
            float delta = remainderf(s->cam_yaw_rad - c->bar_turn_yaw_vis, 6.28318530718f);
            float abs_delta = fabsf(delta);
            if (abs_delta < 0.0005f || abs_delta > 0.6f || dt <= 0.0f)
                c->bar_turn_yaw_vis = s->cam_yaw_rad;
            else
                c->bar_turn_yaw_vis += delta * (1.0f - expf(-30.0f * dt));
        }
    } else {
        c->bar_turn_yaw_valid = false;
    }
    if (!menu || menu->menu_page != RFX_MENU_CREDITS) c->credits_active = false;
    c->menu_region_count = 0;
    if (c->boot_notice_alpha > 0) {
        c->menu_captures_pointer = false;
        glClearColor(0,0,0,1);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        ui_count=0;
        draw_boot_notice(c);
        if (ui_count) flush_ui(c,1280,720,c->font);
        return;
    }
    c->menu_captures_pointer = false;
    c->ui_frame = (uint32_t)(time_sec >= 0.0f ? time_sec * 60.0f : 0.0f);
    c->search_after_loss = h && h->search_after_loss != 0;
    c->soul_hints_active = false;
    GLint viewport[4];
    if (!rfx_display_get_viewport(c->display, viewport)) glGetIntegerv(GL_VIEWPORT,viewport);
    c->draw_fbo_valid = c->read_fbo_valid = c->viewport_valid = false;
    c->ui_state_valid = false;
    c->cur_draw_fbo = c->cur_read_fbo = 0;
    memcpy(c->cur_viewport, viewport, sizeof c->cur_viewport);
    if (viewport[2]<=0 || viewport[3]<=0) return;
    GLint output_viewport[4];
    memcpy(output_viewport, viewport, sizeof output_viewport);
    GLuint prev_fbo = 0;
    bool post_fx = c->v2.visual_shader_mode >= 1 && c->v2.visual_shader_mode <= 4 &&
        c->post_fx_prog && begin_post_fx(c, viewport, &prev_fbo);
    if (post_fx) {
        viewport[0] = viewport[1] = 0;
        memcpy(c->cur_viewport, viewport, sizeof c->cur_viewport);
    }
    if (s->scene_mode != RFX_SCENE_TABLETOP || !h) c->tray_motion.active = false;
    bool ending=h && (h->ui_flags & RFX_UI_ENDING_OVERLAY) && h->selected_ending_id!=0;
    const bool rule_modal = !ending && h && menu && menu->menu_page == RFX_MENU_RULE_SUGGEST;
    const bool femme_idle = is_femme_idle_clip(h);
    const bool duel_video_active = h && (
        h->active_reel_id == RFX_VICTORY_REEL ||
        h->active_reel_id == 7 ||
        (h->active_reel_id == 0 && !femme_idle));
    const bool duel_static_bg = !ending && s->scene_mode == RFX_SCENE_TABLETOP && !player_hand &&
        !duel_video_active && !rule_modal && h &&
        (h->match_phase == RFX_PHASE_LINEUP_AND_CHANGE || h->match_phase == RFX_PHASE_PREP_CARDS ||
         h->match_phase == RFX_PHASE_GLASS_PICK);
    if (s->scene_mode != RFX_SCENE_TABLETOP || s->active_video.reel_id == 0)
        c->duel_video_hold = false;
    const bool walking = s->scene_mode == RFX_SCENE_PROLOGUE_WALK;
    const bool prologue = s->scene_mode == RFX_SCENE_PROLOGUE, painting = s->scene_mode == RFX_SCENE_PAINTING;
    const bool prologue_video = prologue && s->active_video.end_pts > s->active_video.start_idr_pts;
    const bool authored_comic = prologue && c->comic_caption_bottom && h && h->prologue_comic;
    bool video=ending || s->scene_mode==RFX_SCENE_TITLE || s->scene_mode==RFX_SCENE_TABLETOP || prologue_video || painting;
    bool underlay=video && !duel_static_bg && s->drunk_shader_pct<=0 &&
                  rfx_display_is_underlay_active(c->display);
    if (underlay) glClearColor(0,0,0,0);
    else if (authored_comic || painting) glClearColor(0,0,0,1);
    else if (s->scene_mode == RFX_SCENE_RESTROOM3D) glClearColor(.015f,.015f,.040f,1.0f);
    else glClearColor(.06f,.01f,.025f,1);
    glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
    ui_count=0;
    const float beat_t = c->music_time_sec >= 0.0 ? (float)c->music_time_sec : time_sec;
    if (!video) c->idle_c01_active = false;
    if (video) {
        const bool tabletop = !ending && s->scene_mode == RFX_SCENE_TABLETOP;
        float scale = 1.0f;
        if (tabletop && h && h->active_reel_id == 0 && c->reaction_framing.clip &&
            h->active_clip_id == c->reaction_framing.clip && frame && frame->valid &&
            frame->pts >= s->active_video.start_idr_pts && frame->pts < s->active_video.end_pts) {
            uint64_t elapsed = frame->pts - s->active_video.start_idr_pts;
            if (elapsed >= c->reaction_framing.start_us) {
                uint64_t blend_elapsed = elapsed - c->reaction_framing.start_us;
                float mix = blend_elapsed < c->reaction_framing.blend_us
                    ? (float)blend_elapsed / c->reaction_framing.blend_us : 1.0f;
                scale += (c->reaction_framing.scale - 1.0f) * mix;
            }
        }
        if (tabletop) cache_duel_backdrop(c, h ? h->match_phase : 0, menu, false);
        const bool is_idle_c01 = h && h->active_reel_id == 0 && h->active_clip_id == 3;
        float c01_glide_x = 0.0f;
        if (is_idle_c01) {
            if (!c->idle_c01_active) {
                c->idle_c01_active = true;
                c->idle_c01_start_sec = time_sec;
            }
            float elapsed = time_sec - c->idle_c01_start_sec;
            if (elapsed < 0.0f) {
                c->idle_c01_start_sec = time_sec;
                elapsed = 0.0f;
            }
            float phase = fmodf(elapsed, 20.0f) / 20.0f;
            c01_glide_x = 0.34f - 0.68f * phase; /* linear +200 -> -200 sweep over 20.0 s */
        } else {
            c->idle_c01_active = false;
        }
        const bool mosaic_off = (player_hand != 0) || (h && h->match_phase == RFX_PHASE_MATCH_OVER) ||
                                (menu && (menu->menu_page == RFX_MENU_PAUSE || menu->menu_page == RFX_MENU_TRICKS || menu->menu_page == RFX_MENU_TRICK_DETAIL || menu->menu_page == RFX_MENU_PROGRESS));
        if (duel_static_bg) {
            const bool lineup = h->match_phase == RFX_PHASE_LINEUP_AND_CHANGE;
            const bool prep = h->match_phase == RFX_PHASE_PREP_CARDS;
            const bool glass_pick = h->match_phase == RFX_PHASE_GLASS_PICK;
            unsigned fg_slot = lineup ? 0u : prep ? 1u : 2u;
            GLuint backdrop = lineup ? c->duel_backdrop : prep ? c->duel_table_backdrop : c->duel_pick_backdrop;
            GLuint fg_tex = lineup ? c->duel_fg_table : prep ? c->duel_table_fg : c->duel_pick_fg;
            if (!backdrop) {
                backdrop = c->duel_backdrop;
                fg_tex = c->duel_fg_table;
                fg_slot = 0;
            }
            if (backdrop) {
                glDisable(GL_CULL_FACE);
                video_pass(c, s, NULL, time_sec, true, NULL, 1.0f, 0.0f, 0.0f,
                           false, false, (int)h->story_level, backdrop, true, false);
                if (prep)
                    draw_tex_mode(c, c->white, 300, 320, 680, 84, .98f, .82f, .88f, .24f, 1.8f, 0, 2.0f, 14.0f);
                else if (glass_pick)
                    draw_tex_mode(c, c->white, 210, 506, 860, 84, .98f, .82f, .88f, .28f, 1.8f, 0, 2.0f, 14.0f);
                if (s->rim_glow_warn > 0.0f) {
                    float warn = fminf(1.0f, s->rim_glow_warn) * (.75f + .25f * sinf(time_sec * 5.0f));
                    ui_shape(0, 0, 1280, 720, .58f, .03f, .09f, .34f * warn, 0, 2, 42);
                }
                if (ui_count) flush_ui(c, 1280, 720, c->font);

                float fg_scale = scale, off_x = is_idle_c01 ? (c01_glide_x * scale) : 0.0f, off_y = 0.0f;
                if (femme_idle) {
                    fg_scale = lineup ? 0.805f : prep ? 0.840f : 0.860f;
                    off_y = lineup ? -0.017f : prep ? -0.324f : -0.050f;
                    off_x = is_idle_c01 ? (c01_glide_x * fg_scale) : 0.0f;
                }
                video_pass(c, s, frame, time_sec, tabletop, NULL, fg_scale, off_x, off_y,
                           false, true, (int)h->story_level, 0, false, mosaic_off);
                if (fg_tex) draw_duel_fg(c, fg_tex, fg_slot, viewport);
                if (lineup && c->white) {
                    float pr = .98f, pg = h->story_level == 3 ? .45f : h->story_level == 2 ? .58f : .78f,
                          pb = h->story_level == 3 ? .62f : h->story_level == 2 ? .72f : .84f;
                    emit_ui_quad(410, 0, 460, 488, pr, pg, pb, .46f, .15f, .38f, 1.35f, 14.0f);
                }
            } else {
                video_pass(c, s, frame, time_sec, tabletop, NULL, scale, is_idle_c01 ? (c01_glide_x * scale) : 0.0f, 0,
                           false, false, (int)h->story_level, 0, false, mosaic_off);
            }
        } else {
            video_pass(c, s, frame, time_sec, tabletop, NULL, scale, is_idle_c01 ? (c01_glide_x * scale) : 0.0f, 0,
                       prologue_video || painting, false,
                       tabletop && h ? (int)h->story_level : 0, 0, false, mosaic_off);
            if (tabletop && c->duel_fg_table) draw_duel_fg(c, c->duel_fg_table, 0, viewport);
        }
    }
    if (ending) {
        if (c->ending_scene.active) draw_ending_scene(c, &c->ending_scene);
        else ending_banner(c,h->selected_ending_id);
    } else switch (s->scene_mode) {
    case RFX_SCENE_TITLE:
        if (c->bar_layout.uploaded_batches && c->duel.fov >= 35.0f)
            cache_duel_backdrop(c, 0, menu, true);
        title_menu(c,h);
        break;
    case RFX_SCENE_BAR3D:
    case RFX_SCENE_RESTROOM3D:
    case RFX_SCENE_ROOM3D: {
        c->has_sw_video=false;
        if (s->scene_mode == RFX_SCENE_BAR3D && s->scene_blackout == 255) {
            glClearColor(0,0,0,1);
            glClear(GL_COLOR_BUFFER_BIT);
            break;
        }
        const bool search_view = c->search_offer.enabled;
        const bool soul_hints = s->scene_mode == RFX_SCENE_BAR3D && !s->prologue_light && !c->search_after_loss &&
            c->bloom.program && c->soul_hint_profile[2] > 0 && soul_hint_slots(c) && search_view;
        GLint previous[2], scene[4];
        bool scaled = begin_scene_resolution(c, viewport, menu, false, soul_hints, previous, scene);
        float aspect = (float)viewport[2] / viewport[3];
        uint8_t active_candles = h ? h->active_candles : s->candles;
        if (soul_hints) {
            GLint alpha_bits = 8;
            if (c->is_gles && !scaled) alpha_bits = c->default_alpha_bits;
            c->soul_hints_active = alpha_bits > 0;
        }
        struct bar_framebuffer *msaa = NULL;
#if !defined(RFX_BACKEND_KMSDRM)
        if (s->scene_mode == RFX_SCENE_BAR3D || s->scene_mode == RFX_SCENE_RESTROOM3D) msaa = &c->msaa_target;
#endif
        if (!draw_cached_bar(c, s, scene, msaa))
        {
            c->bar_cache.valid = false;
            draw_scene3d(c, s, aspect, time_sec, false, active_candles, msaa);
            if (s->scene_mode == RFX_SCENE_BAR3D && !s->prologue_light)
                finish_static_bar(c, s, aspect, scene);
        }
        if (s->scene_mode == RFX_SCENE_BAR3D) {
            // Animate the hint after the static room has been drawn or restored from cache.
            if (c->soul_hints_active && c->soul_hint_motion[1] > 0 && c->bloom.hint_slots)
                composite_bar_bloom(c, scene, true, true, time_sec);
            if (s->active_video.reel_id == RFX_BAR_MOTION_REEL && h && (h->ui_flags & RFX_UI_BAR_DIALOGUE) &&
                frame && frame->valid)
                bar_actor(c, s, frame, aspect, time_sec);
            else
                draw_standing_actor(c, s, aspect, beat_t);
            draw_bar_rabbits(c,s,h,aspect);
            draw_bar_souls(c,s,aspect,time_sec);
            draw_bar_flames(c,s,aspect,time_sec);
        } else if (s->scene_mode == RFX_SCENE_RESTROOM3D) {
            draw_restroom_flames(c,s,aspect,time_sec,active_candles);
            draw_bar_souls(c,s,aspect,time_sec);
        }
        if (scaled) end_scene_resolution(c, viewport, scene, previous);
        if (s->scene_mode == RFX_SCENE_RESTROOM3D) restroom_wake_vignette(c);
        if (h && c->search_offer.acquisition == RFX_SOUL_INACTIVE && !s->scene_blackout &&
            (!menu || menu->menu_page != RFX_MENU_SEARCH_OFFER)) zones(c,s,h);
        if (s->scene_mode == RFX_SCENE_BAR3D && s->scene_blackout)
            rect(0,0,1280,720,0,0,0,s->scene_blackout / 255.0f);
        break;
    }
    case RFX_SCENE_PROLOGUE:
    case RFX_SCENE_PROLOGUE_WALK:
        if (!prologue_video && !authored_comic) {
            c->has_sw_video = false;
            rfx_render_state_t view = *s;
            view.scene_mode = RFX_SCENE_BAR3D;
            float aspect = (float)viewport[2] / viewport[3];
            GLint previous[2], scene[4];
            bool scaled = begin_scene_resolution(c, viewport, menu, walking, false, previous, scene);
            scene3d(c, &view, aspect, time_sec, false, 0);
            draw_standing_actor(c, &view, aspect, 0.0f);
            draw_wave(c, &view, aspect);
            draw_prologue_spotlight(c, &view);
            draw_bar_flames(c,&view,aspect,time_sec);
            if (scaled) end_scene_resolution(c, viewport, scene, previous);
        }
        if (s->prologue_blackout)
            rect(0,0,1280,720,0,0,0,(float)s->prologue_blackout / 255.0f);
        if (!walking && !c->comic_caption_bottom && h && h->ui_cursor)
            rect(144,560,992,126,.055f,.025f,.045f,.91f);
        if (walking) {
            menu_badge(c);
            menu_region(c, 38, 28, 76, 32, RFX_POINTER_NO_ROW, RFX_POINTER_BACK);
            if (s->prologue_walk_hint) {
                if (c->ui_chrome[14]) draw_chrome(c,14,488,566,304,40,1,1,1,.92f);
                else rect(488,566,304,40,.06f,.03f,.05f,.92f);
                static const char *const keys[] = {"W","A","S","D"};
                for (unsigned k=0;k<4;++k) draw_keycap(c,536+30*k,573,25,25,keys[k]);
                draw_text(c,670,575,22.f/10.15f,1,1,1,1,"Move");
            }
        } else {
            if (prologue_video || authored_comic)
                draw_tex_mode(c,c->white,56,86,1168,128,.66f,.68f,.74f,.14f,0,0,3.0f,14.0f);
            if ((prologue_video || authored_comic) && c->ui_chrome[3])
                draw_chrome(c,3,0,0,1280,720,1,1,1,1);
            draw_skip_box(c,1006,566,146,38,"Skip");
            menu_region(c, 1006, 566, 146, 38, RFX_POINTER_NO_ROW, RFX_POINTER_BACK);
        }
        break;
    case RFX_SCENE_PAINTING:
        LABEL(951,687,1.3f,c->painting_german ? "A / Enter   Weiter" : "A / Enter   Continue");
        LABEL(1162,687,1.3f,c->painting_german ? "B   Schliessen" : "B   Close");
        break;
    case RFX_SCENE_FLOWCHART:
        c->has_sw_video=false;
        if (h) flowchart(c,h);
        break;
    case RFX_SCENE_TABLETOP:
        if (h) tabletop(c,s,h,player_hand,time_sec,rule_modal);
        break;
    default: break;
    }
    if (ui_count) flush_ui(c,1280,720,c->font);
    if (s->active_video.reel_id == RFX_SOUL_REEL && frame && frame->valid &&
        frame->pts >= s->active_video.start_idr_pts && frame->pts < s->active_video.end_pts)
        video_pass(c,s,frame,time_sec,false,NULL,1.0f,0,0,false,true,0,0,false,false);
    player_hand_layer(c,player_hand);
    if (c->search_offer.acquisition == RFX_SOUL_KEY_REVEAL && c->search_offer.key >= 1 &&
        c->search_offer.key <= 2 && c->search_offer.price) {
        GLuint image = c->textures[KEY_REVEAL_TEXTURE + c->search_offer.key - 1];
        if (image) {
            rect(0,0,1280,720,1,1,1,fminf(1.0f,c->search_offer.price / 255.0f));
            ui_verts[11] = 4;
            flush_ui(c,1280,720,image);
        }
    }
    if (c->search_offer.acquisition != RFX_SOUL_INACTIVE && (!menu || menu->menu_page == RFX_MENU_CLOSED)) {
        soul_sequence_ui(c);
        if (ui_count) flush_ui(c,1280,720,c->font);
    }
    draw_duel_cutin(c);
    if (!ending && h && s->scene_mode == RFX_SCENE_TABLETOP &&
        (c->v2.pass_play_turn == 1 || c->v2.pass_play_turn == 3) &&
        (!menu || menu->menu_page == RFX_MENU_CLOSED)) {
        draw_v2_pass_play_curtain(c);
    } else if (!ending && h && c->v2.restroom_pitstop_open &&
               (!menu || menu->menu_page == RFX_MENU_CLOSED)) {
        draw_v2_pitstop_modal(c,h);
    } else if (!ending && h && menu && menu->menu_page != RFX_MENU_CLOSED) {
        pause_overlay(c,s,h,menu);
        flush_ui(c,1280,720,c->font);
        if (c->banter_line) banter_subtitle(c, 642.f);
    } else if (!ending && h && h->first_win_line) {
        draw_first_win_text(c,h->first_win_line,s->scene_mode == RFX_SCENE_TABLETOP);
    } else if (!ending && s->scene_mode == RFX_SCENE_TABLETOP) {
        if (subtitle) reaction_subtitle(c, subtitle);
        else if (c->banter_line) banter_subtitle(c, 16.f);
    } else if (!ending && h && s->scene_mode == RFX_SCENE_BAR3D && !s->scene_blackout &&
               (h->ui_flags & RFX_UI_BAR_DIALOGUE)) {
        draw_dialogue_line(c, h, DIALOGUE_BAR, h->ui_cursor, -1.0f);
        rfx_key_dialogue_choice_t choices;
        if (openreflux_ada_query_key_choice(&choices) == RFX_OK && choices.first && choices.second) {
            static const float baseline[] = {410.f, 466.f};
            const uint8_t captions[] = {choices.first, choices.second};
            begin_pointer_menu(c);
            for (unsigned i = 0; i < 2; ++i) {
                const float y = baseline[i];
                const bool focus = i == choices.selected;
                const unsigned slot = focus && c->ui_chrome[8] ? 8 : 7;
                menu_region(c,316,y,648,44,i,RFX_POINTER_ACTIVATE);
                if (c->ui_chrome[slot])
                    draw_chrome(c,slot,316,y,648,44,focus ? .48f : .25f,focus ? .35f : .21f,.17f,.94f);
                else rect(316,y,648,44,.05f,.036f,.027f,focus ? .92f : .65f);
                if (focus) rect(332,y+41,616,1.5f,.86f,.69f,.42f,.74f);
                if (ui_count) flush_ui(c,1280,720,c->font);
                draw_dialogue_line(c,h,DIALOGUE_BAR,captions[i],y+(44-BAR_TEXT_HEIGHT)/2.f);
            }
        }
    } else if (prologue && h) {
        draw_dialogue_line(c, h, DIALOGUE_PROLOGUE, h->ui_cursor, -1.0f);
    } else if (painting && h) {
        draw_dialogue_line(c, h, DIALOGUE_PAINTING, h->ui_cursor, -1.0f);
    } else if (!ending && c->banter_line &&
               ((s->scene_mode == RFX_SCENE_TITLE && (!menu || menu->menu_page == RFX_MENU_CLOSED)) ||
                (s->scene_mode == RFX_SCENE_BAR3D && !s->scene_blackout &&
                 !(h && (h->ui_flags & RFX_UI_BAR_DIALOGUE))))) {
        banter_subtitle(c, 16.f);
    }
    if (c->show_fps) {
        char fps_buf[64];
        snprintf(fps_buf, sizeof fps_buf, "%.1f FPS  %.1fms [%s]",
                 c->fps_ema, c->frame_ms_ema, c->video_backend[0] ? c->video_backend : "SW");
        if (ui_count) flush_ui(c,1280,720,c->font);
        rect(1000,10,270,28,.04f,.02f,.04f,.78f);
        draw_text(c,1012,17,1.35f,.92f,.96f,.86f,1.f,fps_buf);
        if (ui_count) flush_ui(c,1280,720,c->font);
    }
    if (post_fx) end_post_fx(c, output_viewport, prev_fbo, time_sec);
}

void rfx_render_shutdown(rfx_render_ctx_t *c)
{
    if (!c) return;
    rfx_render_release_video(c);
    if (!c->gl_ready) { memset(c,0,sizeof *c); return; }
    /* Pbuffer swaps may leave GLES commands queued when the host exits. */
    glFinish();
    if (c->post_fx_prog) glDeleteProgram(c->post_fx_prog);
    if (c->post_fx_fbo) { rfx_forget_framebuffer(c, c->post_fx_fbo); glDeleteFramebuffers(1, &c->post_fx_fbo); }
    if (c->post_fx_color) glDeleteTextures(1, &c->post_fx_color);
    if (c->post_fx_depth) glDeleteRenderbuffers(1, &c->post_fx_depth);
#if defined(__linux__)
    glDeleteTextures(1,&c->oes_tex);
    if (c->destroy_image) {
        for (unsigned i = 0; i < OES_IMAGE_CACHE_SLOTS; ++i)
            if (c->oes_cache[i].image != EGL_NO_IMAGE_KHR)
                c->destroy_image(c->egl,c->oes_cache[i].image);
    }
#endif
    glDeleteTextures(1,&c->video_uv_tex);
    glDeleteTextures(1,&c->video_v_tex);
    if (c->video_pbo[0] || c->video_pbo[1]) glDeleteBuffers(2,c->video_pbo);
    glDeleteTextures(1,&c->white);
    glDeleteTextures(1,&c->subtitle_texture);
    glDeleteTextures(1,&c->banter_texture);
    glDeleteTextures(1,&c->bar_text_texture);
    glDeleteTextures(1,&c->first_win_texture);
    glDeleteTextures(1,&c->tray_texture);
    release_original_ui(c);
    release_bar_framebuffer(c, &c->scene_target);
    glDeleteProgram(c->bloom.program);
    glDeleteTextures(TRICK_RANK_COUNT,c->trick_captions);
    glDeleteTextures(1,&c->wave.texture);
    glDeleteTextures(1,&c->rabbits.texture);
    glDeleteTextures(1,&c->flames.texture);
    release_prologue_spotlight(&c->spotlight);
    glDeleteBuffers(1,&c->screen_vbo);
    glDeleteVertexArrays(1,&c->screen_vao);
    release_bar_layout(c);
    for (unsigned i = 0; i < MESH_SLOTS; ++i) release_mesh(&c->meshes[i]);
    if (c->standing.texture) glDeleteTextures(1, &c->standing.texture);
    glDeleteTextures(TEXTURE_SLOTS,c->textures); if (c->font) glDeleteTextures(1,&c->font); if (c->video_tex) glDeleteTextures(1,&c->video_tex);
    if (c->quad) glDeleteBuffers(1,&c->quad);
    if (c->instances) glDeleteBuffers(1,&c->instances);
    if (c->vao) glDeleteVertexArrays(1,&c->vao);
    if (c->ui) glDeleteProgram(c->ui);
    if (c->bar) glDeleteProgram(c->bar);
    if (c->free_mobile_bar) glDeleteProgram(c->free_mobile_bar);
    if (c->free_mobile_opaque) glDeleteProgram(c->free_mobile_opaque);
    if (c->bar_lit_opaque) glDeleteProgram(c->bar_lit_opaque);
    if (c->bar_lit_masked) glDeleteProgram(c->bar_lit_masked);
    if (c->bar_restroom) glDeleteProgram(c->bar_restroom);
    if (c->video) glDeleteProgram(c->video);
    if (c->video_nv12) glDeleteProgram(c->video_nv12);
    if (c->video_backdrop) glDeleteProgram(c->video_backdrop);
    if (c->video_keyed_nv12) glDeleteProgram(c->video_keyed_nv12);
#if defined(__linux__)
    if (c->external) glDeleteProgram(c->external);
    if (c->external_keyed) glDeleteProgram(c->external_keyed);
#endif
    memset(c,0,sizeof(*c));
}

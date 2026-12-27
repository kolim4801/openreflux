#ifndef RFX_PLATFORM_H
#define RFX_PLATFORM_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "openreflux_bridge.h"

#define RFX_BAR_MOTION_REEL 3u
#define RFX_VICTORY_REEL 4u
#define RFX_SOUL_REEL 5u
#define RFX_PAINTING_REEL 6u
#define RFX_EXTRAS_REEL 7u

typedef struct {
    const uint8_t *data;
    size_t size;
    int fd;
#ifdef _WIN32
    void *win_file;
    void *win_map;
#endif
} rfx_mapped_file_t;
bool rfx_mmap_open_ro(const char *path, rfx_mapped_file_t *out);
void rfx_mmap_close(rfx_mapped_file_t *f);
void rfx_mmap_release_cold_pages(const rfx_mapped_file_t *f);
void rfx_mmap_prefetch(const void *addr, size_t len);
void rfx_mmap_hint(const void *ptr, size_t len, bool need);
bool rfx_atomic_write_file(const char *path, const uint8_t *buf, size_t len);
bool rfx_atomic_write_save(const char *path, const uint8_t *buf, size_t len);
bool rfx_atomic_create_save(const char *path, const uint8_t *buf, size_t len);
bool rfx_load_save_blob(const char *path, uint8_t *out_buf, size_t cap, size_t *out_len);

#define RFX_INPUT_DEVICES 16
#define RFX_HOTKEY_FULLSCREEN (1u << 0)
#define RFX_HOTKEY_FPS        (1u << 1)
#define RFX_HOTKEY_MUTE       (1u << 2)
typedef struct {
    int fds[RFX_INPUT_DEVICES];
    void *gamepads[RFX_INPUT_DEVICES];
    int stdin_flags;
    bool stdin_active, headless, sdl_initialized;
    uint8_t cursor_slot;
    uint32_t pending_hotkeys;
    bool keys[4], turbo_key;
    bool turbo_device[RFX_INPUT_DEVICES];
#if !defined(RFX_BACKEND_SDL3)
    bool keyboard_device[RFX_INPUT_DEVICES];
#endif
    uint64_t touch_id, finger_id;
    bool touch_active, touch_dragged;
    float touch_start_x, touch_start_y;
    float axes[RFX_INPUT_DEVICES][4];
    int32_t axis_min[RFX_INPUT_DEVICES][4], axis_max[RFX_INPUT_DEVICES][4];
} rfx_input_ctx_t;
typedef struct {
    float x, y;
    bool present, activate;
} rfx_pointer_event_t;

bool rfx_input_init(rfx_input_ctx_t *ctx, bool headless);
void rfx_input_poll(rfx_input_ctx_t *ctx, rfx_input_frame_t *out_frame,
                    rfx_pointer_event_t *pointer, bool *out_quit);
uint32_t rfx_input_take_hotkeys(rfx_input_ctx_t *ctx);
void rfx_input_rumble(rfx_input_ctx_t *ctx, uint16_t low_freq, uint16_t high_freq, uint32_t duration_ms);
void rfx_input_shutdown(rfx_input_ctx_t *ctx);

#define RFX_REACTION_VOICE_COUNT 128u
#define RFX_VOICE_TRACK_COUNT 159u

typedef struct rfx_audio_ctx rfx_audio_ctx_t;
rfx_audio_ctx_t *rfx_audio_static_ctx(void);
bool rfx_audio_init(rfx_audio_ctx_t *ctx, bool headless);
double rfx_audio_music_time_sec(const rfx_audio_ctx_t *ctx);
bool rfx_audio_mount_pak(rfx_audio_ctx_t *ctx, const rfx_mapped_file_t *pak);
void rfx_audio_set_paused(rfx_audio_ctx_t *ctx, bool paused, uint32_t next_stem);
void rfx_audio_set_volumes(rfx_audio_ctx_t *ctx, uint8_t master, uint8_t bgm, uint8_t sfx, uint8_t voice);
void rfx_audio_set_enhanced(rfx_audio_ctx_t *ctx, bool enabled);
void rfx_audio_set_pan_slot(rfx_audio_ctx_t *ctx, uint8_t slot);
void rfx_audio_soul_events(rfx_audio_ctx_t *ctx, uint8_t events);
void rfx_audio_update(rfx_audio_ctx_t *ctx, const rfx_render_state_t *state,
                      uint32_t stem_id, uint16_t sfx_event_mask,
                      uint8_t reaction_voice_id, uint8_t bar_dialogue_line, uint8_t turbo_hold);
void rfx_audio_ending_scene(rfx_audio_ctx_t *ctx, const rfx_ending_scene_t *scene);
void rfx_audio_ui_extra(rfx_audio_ctx_t *ctx, const rfx_ui_extra_state_t *extra);
void rfx_audio_battle_banter(rfx_audio_ctx_t *ctx, const rfx_render_state_t *state,
                             const rfx_hud_state_t *hud, const rfx_game_menu_state_t *menu,
                             const rfx_ui_extra_state_t *ux, bool paused, double dt_sec);
uint16_t rfx_audio_banter_active(const rfx_audio_ctx_t *ctx);
uint8_t rfx_audio_reaction_active(const rfx_audio_ctx_t *ctx, uint8_t pending);
void rfx_audio_shutdown(rfx_audio_ctx_t *ctx);

typedef struct {
    int dmabuf_fd;
    uint32_t width, height, stride_y, stride_uv, stride_v, offset_uv;
    const uint8_t *sw_y, *sw_uv, *sw_v;
    uint64_t pts;
    uint64_t serial;
    uint64_t dmabuf_epoch;
    bool is_dmabuf, is_yuv420p, valid;
} rfx_video_frame_t;
typedef struct rfx_video_ctx rfx_video_ctx_t;
rfx_video_ctx_t *rfx_video_static_ctx(void);
bool rfx_video_init(rfx_video_ctx_t *ctx, const rfx_mapped_file_t *pak, bool headless);
void rfx_video_set_dmabuf_enabled(rfx_video_ctx_t *ctx, bool enabled);
bool rfx_video_apply_cue(rfx_video_ctx_t *ctx, const rfx_video_cue_t *cue, uint8_t turbo_hold, double *out_switch_ms);
void rfx_video_set_paused(rfx_video_ctx_t *ctx, bool paused);
void rfx_video_set_rate(rfx_video_ctx_t *ctx, bool turbo);
bool rfx_video_acquire_frame(rfx_video_ctx_t *ctx, rfx_video_frame_t *out_frame);
bool rfx_video_acquire_frame_ex(rfx_video_ctx_t *ctx, rfx_video_frame_t *out_frame, bool wait_first);
void rfx_video_release_frame(rfx_video_ctx_t *ctx, const rfx_video_frame_t *frame);
bool rfx_video_is_hw_active(const rfx_video_ctx_t *ctx);
const char *rfx_video_backend_name(const rfx_video_ctx_t *ctx);
void rfx_video_get_stats(const rfx_video_ctx_t *ctx, uint64_t *frames_decoded,
                         double *last_switch_ms, double *max_switch_ms);
void rfx_video_shutdown(rfx_video_ctx_t *ctx);

typedef struct rfx_display_ctx rfx_display_ctx_t;
rfx_display_ctx_t *rfx_display_static_ctx(void);
bool rfx_display_init(rfx_display_ctx_t *ctx, int width, int height, bool headless);
bool rfx_display_is_headless(const rfx_display_ctx_t *ctx);
bool rfx_display_make_current(rfx_display_ctx_t *ctx);
void rfx_display_set_fullscreen(rfx_display_ctx_t *ctx, bool fullscreen);
bool rfx_display_present(rfx_display_ctx_t *ctx, const rfx_video_frame_t *underlay_frame);
void rfx_content_viewport(int width, int height, int box[4]);
bool rfx_display_get_viewport(const rfx_display_ctx_t *c, int box[4]);
void rfx_display_get_fb_bits(const rfx_display_ctx_t *c, int *depth_bits, int *alpha_bits);
void rfx_display_get_egl(const rfx_display_ctx_t *ctx, void **dpy, void **surf, void **ctx_out);
bool rfx_display_is_underlay_active(const rfx_display_ctx_t *ctx);
bool rfx_display_is_video_fd_busy(const rfx_display_ctx_t *c, int dmabuf_fd);
bool rfx_display_is_vsync_paced(const rfx_display_ctx_t *ctx);
float rfx_display_refresh_hz(const rfx_display_ctx_t *ctx);
void rfx_display_shutdown(rfx_display_ctx_t *ctx);

typedef struct { uint8_t row; enum rfx_pointer_action action; } rfx_menu_hit_t;
typedef struct rfx_render_ctx rfx_render_ctx_t;
rfx_render_ctx_t *rfx_render_static_ctx(void);
bool rfx_render_init(rfx_render_ctx_t *ctx, rfx_display_ctx_t *display);
bool rfx_render_supports_dmabuf(const rfx_render_ctx_t *ctx);
void rfx_render_release_video(rfx_render_ctx_t *ctx);
bool rfx_render_mount_pak(rfx_render_ctx_t *ctx, const rfx_mapped_file_t *pak);
void rfx_render_set_search_offer(rfx_render_ctx_t *ctx, rfx_search_offer_ui_t offer);
void rfx_render_set_bar_soul(rfx_render_ctx_t *ctx, rfx_bar_soul_ui_t soul);
void rfx_render_set_v2(rfx_render_ctx_t *ctx, rfx_v2_state_t v2);
void rfx_render_set_ending_scene(rfx_render_ctx_t *ctx, rfx_ending_scene_t scene);
void rfx_render_set_ui_extra(rfx_render_ctx_t *ctx, rfx_ui_extra_state_t extra);
void rfx_render_set_language(rfx_render_ctx_t *ctx, const rfx_mapped_file_t *pak, uint8_t lang_index);
void rfx_render_set_banter_line(rfx_render_ctx_t *ctx, uint16_t line_id);
void rfx_render_set_music_time(rfx_render_ctx_t *ctx, double sec);
void rfx_render_set_boot_notice(rfx_render_ctx_t *ctx, uint8_t alpha);
void rfx_render_set_host_options(rfx_render_ctx_t *ctx, bool bloom_enabled, bool show_fps, float fps, float frame_ms, const char *video_backend);
bool rfx_render_has_ui_extras(const rfx_render_ctx_t *ctx);
void rfx_render_frame(rfx_render_ctx_t *ctx, const rfx_render_state_t *state,
                      const rfx_hud_state_t *hud, const rfx_game_menu_state_t *menu,
                      uint8_t player_hand, uint8_t subtitle, const rfx_video_frame_t *video_frame, float time_sec);
/* The most recently rendered choices own pointer input even in the gaps. */
bool rfx_render_menu_pointer(const rfx_render_ctx_t *ctx, float x, float y, rfx_menu_hit_t *hit);
void rfx_render_prep_clear_focus(rfx_render_ctx_t *ctx);
void rfx_render_prep_focus_card(rfx_render_ctx_t *ctx, uint8_t card_index);
bool rfx_render_prep_pointer(rfx_render_ctx_t *ctx, float x, float y, bool activate, uint32_t *out_buttons);
bool rfx_render_duel_pointer(rfx_render_ctx_t *ctx, float x, float y, bool activate,
                             uint8_t *io_cursor_slot, uint32_t *out_buttons);
void rfx_render_shutdown(rfx_render_ctx_t *ctx);

typedef struct rfx_pvp_net_ctx rfx_pvp_net_ctx_t;
rfx_pvp_net_ctx_t *rfx_pvp_net_static_ctx(void);
bool rfx_pvp_net_init(rfx_pvp_net_ctx_t *ctx, uint16_t port, bool headless);
bool rfx_pvp_net_poll(rfx_pvp_net_ctx_t *ctx, rfx_pvp_cmd_t *out_cmd);
void rfx_pvp_net_broadcast_state(rfx_pvp_net_ctx_t *ctx, uint8_t connected_mask);
uint32_t rfx_pvp_net_active_clients(const rfx_pvp_net_ctx_t *ctx);
void rfx_pvp_net_shutdown(rfx_pvp_net_ctx_t *ctx);
#endif

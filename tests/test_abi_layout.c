#define _POSIX_C_SOURCE 200809L
#include "../include/openreflux_bridge.h"

#include <assert.h>
#include <fcntl.h>
#include <stdalign.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#define CHECK(cond) do { \
    if (!(cond)) { \
        fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #cond); \
        abort(); \
    } \
} while (0)

#define OFF(type, member, value) static_assert(offsetof(type, member) == (value), #type "." #member)
#define SIZE(type, value) static_assert(sizeof(type) == (value), #type " size")
SIZE(rfx_mmap_view_t, 16); OFF(rfx_mmap_view_t, base_ptr, 0); OFF(rfx_mmap_view_t, byte_length, 8);
SIZE(rfx_input_frame_t, 24); OFF(rfx_input_frame_t, move_x, 0); OFF(rfx_input_frame_t, move_y, 4); OFF(rfx_input_frame_t, look_yaw_delta, 8); OFF(rfx_input_frame_t, look_pitch_delta, 12); OFF(rfx_input_frame_t, buttons_pressed, 16); OFF(rfx_input_frame_t, cursor_slot, 20); OFF(rfx_input_frame_t, turbo_hold, 21);
SIZE(rfx_video_cue_t, 40); OFF(rfx_video_cue_t, reel_id, 0); OFF(rfx_video_cue_t, start_idr_pts, 8); OFF(rfx_video_cue_t, end_pts, 16); OFF(rfx_video_cue_t, outcome_idr_pts, 24); OFF(rfx_video_cue_t, loop_clip, 32); OFF(rfx_video_cue_t, playback_rate_q4, 33);
SIZE(rfx_pvp_cmd_t, 8); OFF(rfx_pvp_cmd_t, msg_type, 0); OFF(rfx_pvp_cmd_t, seat_id, 1); OFF(rfx_pvp_cmd_t, arg_primary, 2); OFF(rfx_pvp_cmd_t, arg_secondary, 3); OFF(rfx_pvp_cmd_t, session_token, 4);
SIZE(rfx_render_state_t, 88); OFF(rfx_render_state_t, scene_mode, 0); OFF(rfx_render_state_t, player_intox, 2); OFF(rfx_render_state_t, player_max_intox, 4); OFF(rfx_render_state_t, femme_intox, 6); OFF(rfx_render_state_t, femme_max_intox, 8); OFF(rfx_render_state_t, coins, 10); OFF(rfx_render_state_t, candles, 12); OFF(rfx_render_state_t, tray_count, 13); OFF(rfx_render_state_t, rim_glow_warn, 14); OFF(rfx_render_state_t, prologue_walk_hint, 15); OFF(rfx_render_state_t, drunk_shader_pct, 16); OFF(rfx_render_state_t, audio_muffle_pct, 20); OFF(rfx_render_state_t, cam_pos, 24); OFF(rfx_render_state_t, cam_yaw_rad, 36); OFF(rfx_render_state_t, cam_pitch_rad, 40); OFF(rfx_render_state_t, prologue_light, 1); OFF(rfx_render_state_t, prologue_sounds, 44); OFF(rfx_render_state_t, prologue_blackout, 46); OFF(rfx_render_state_t, prologue_wave_frame, 47); OFF(rfx_render_state_t, active_video, 48);
SIZE(rfx_hud_state_t, 160);
OFF(rfx_hud_state_t, player_level, 152); OFF(rfx_hud_state_t, victory_wait, 153); OFF(rfx_hud_state_t, player_xp, 154); OFF(rfx_hud_state_t, next_level_xp, 156); OFF(rfx_hud_state_t, first_win_line, 158); OFF(rfx_hud_state_t, search_after_loss, 159);
OFF(rfx_hud_state_t, ruleset_mode, 0); OFF(rfx_hud_state_t, match_phase, 1); OFF(rfx_hud_state_t, story_level, 2); OFF(rfx_hud_state_t, round_index, 3); OFF(rfx_hud_state_t, cursor_slot, 4); OFF(rfx_hud_state_t, tray_count, 5); OFF(rfx_hud_state_t, hand_count, 6); OFF(rfx_hud_state_t, active_rule_id, 7); OFF(rfx_hud_state_t, active_rule_swap_cost, 8); OFF(rfx_hud_state_t, tray_drink_ids, 10); OFF(rfx_hud_state_t, tray_intox_delta, 16); OFF(rfx_hud_state_t, tray_revealed_mask, 26); OFF(rfx_hud_state_t, volatile_adjacency_mask, 27); OFF(rfx_hud_state_t, coaster_fermentation_turns, 28); OFF(rfx_hud_state_t, hand_card_ids, 33); OFF(rfx_hud_state_t, prompt_id, 44); OFF(rfx_hud_state_t, prompt_enabled, 46); OFF(rfx_hud_state_t, mirror_down_tuning, 47); OFF(rfx_hud_state_t, earned_player_max_intox, 48); OFF(rfx_hud_state_t, active_player_max_intox, 50); OFF(rfx_hud_state_t, earned_hand_capacity, 52); OFF(rfx_hud_state_t, active_hand_capacity, 53); OFF(rfx_hud_state_t, earned_card_levels, 54); OFF(rfx_hud_state_t, active_card_levels, 66); OFF(rfx_hud_state_t, ending_unlocked_mask, 78); OFF(rfx_hud_state_t, selected_ending_id, 80); OFF(rfx_hud_state_t, snapshot_occupied_mask, 81); OFF(rfx_hud_state_t, pvp_pin, 84); OFF(rfx_hud_state_t, pvp_connected_mask, 88); OFF(rfx_hud_state_t, active_bluff_emote, 89); OFF(rfx_hud_state_t, earned_seal_mask, 90); OFF(rfx_hud_state_t, active_seal_mask, 91); OFF(rfx_hud_state_t, prologue_text_progress, 92); OFF(rfx_hud_state_t, prologue_comic, 93); OFF(rfx_hud_state_t, earned_relic_mask, 96); OFF(rfx_hud_state_t, active_relic_mask, 104); OFF(rfx_hud_state_t, seed_code, 112); OFF(rfx_hud_state_t, audio_stem_id, 120); OFF(rfx_hud_state_t, earned_cursed_count, 124); OFF(rfx_hud_state_t, active_cursed_count, 125); OFF(rfx_hud_state_t, earned_lost_tier, 126); OFF(rfx_hud_state_t, active_lost_tier, 127); OFF(rfx_hud_state_t, earned_candles, 128); OFF(rfx_hud_state_t, active_candles, 129); OFF(rfx_hud_state_t, earned_virtue_count, 130); OFF(rfx_hud_state_t, active_virtue_count, 131); OFF(rfx_hud_state_t, location_state, 132); OFF(rfx_hud_state_t, triptych_progress, 133); OFF(rfx_hud_state_t, bunny_spots_mask, 134); OFF(rfx_hud_state_t, one_night_room_visits, 135); OFF(rfx_hud_state_t, one_drink_chat_buff, 136); OFF(rfx_hud_state_t, key_flags, 137);
OFF(rfx_hud_state_t, tray_consumed_mask, 138); OFF(rfx_hud_state_t, match_outcome, 139); OFF(rfx_hud_state_t, rule_gauge, 140); OFF(rfx_hud_state_t, free_changes_left, 141); OFF(rfx_hud_state_t, ui_cursor, 142); OFF(rfx_hud_state_t, ui_flags, 143); OFF(rfx_hud_state_t, change_cost, 144); OFF(rfx_hud_state_t, sfx_event_mask, 146); OFF(rfx_hud_state_t, active_clip_id, 148); OFF(rfx_hud_state_t, active_reel_id, 150); OFF(rfx_hud_state_t, reaction_voice_id, 151);
SIZE(rfx_game_menu_state_t, 6);
OFF(rfx_game_menu_state_t, menu_page, 0); OFF(rfx_game_menu_state_t, menu_cursor, 1);
OFF(rfx_game_menu_state_t, camera_speed, 2); OFF(rfx_game_menu_state_t, walking_speed, 3);
OFF(rfx_game_menu_state_t, invert_camera_y, 4); OFF(rfx_game_menu_state_t, render_resolution, 5);
SIZE(rfx_host_settings_t, 12);
OFF(rfx_host_settings_t, master_volume, 0); OFF(rfx_host_settings_t, bgm_volume, 1);
OFF(rfx_host_settings_t, sfx_volume, 2); OFF(rfx_host_settings_t, voice_volume, 3);
OFF(rfx_host_settings_t, fullscreen, 4); OFF(rfx_host_settings_t, bloom_enabled, 5);
OFF(rfx_host_settings_t, rumble_enabled, 6); OFF(rfx_host_settings_t, show_fps, 7);
OFF(rfx_host_settings_t, language_index, 8);

static size_t g_post_boot_allocs;
static int g_armed;
#if defined(__linux__)
void *__real_malloc(size_t);
void *__real_calloc(size_t, size_t);
void *__real_realloc(void *, size_t);
void __real_free(void *);
void *__wrap_malloc(size_t n) { if (g_armed) ++g_post_boot_allocs; return __real_malloc(n); }
void *__wrap_calloc(size_t n, size_t s) { if (g_armed) ++g_post_boot_allocs; return __real_calloc(n, s); }
void *__wrap_realloc(void *p, size_t n) { if (g_armed) ++g_post_boot_allocs; return __real_realloc(p, n); }
void __wrap_free(void *p) { if (g_armed) ++g_post_boot_allocs; __real_free(p); }
#endif

/* The standalone GNAT library uses binder prefix openreflux_. */
extern void openreflux_init(void);
static alignas(max_align_t) uint8_t arena[RFX_ARENA_BYTES];
static uint8_t save_blob[RFX_SAVE_BYTES + 1];

static uint64_t le(const uint8_t *p, unsigned n)
{
    uint64_t v = 0;
    for (unsigned i = 0; i < n; ++i) v |= (uint64_t)p[i] << (8 * i);
    return v;
}

/* Minimal recursive JSON grammar checker, with no allocation. */
static void ws(const char **p) { while (**p == ' ' || **p == '\n' || **p == '\r' || **p == '\t') ++*p; }
static int json_value(const char **p, unsigned depth);
static int json_string(const char **p)
{
    if (*(*p)++ != '"') return 0;
    while (**p && **p != '"') {
        unsigned char c = (unsigned char)*(*p)++;
        if (c < 32) return 0;
        if (c == '\\') {
            c = (unsigned char)*(*p)++;
            if (!c) return 0;
            if (c == 'u') {
                for (int i = 0; i < 4; ++i) {
                    c = (unsigned char)*(*p)++;
                    if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'))) return 0;
                }
            } else if (!strchr("\"\\/bfnrt", c)) return 0;
        }
    }
    if (**p != '"') return 0;
    ++*p;
    return 1;
}
static int json_value(const char **p, unsigned depth)
{
    ws(p);
    if (depth > 32) return 0;
    if (**p == '"') return json_string(p);
    if (**p == '{' || **p == '[') {
        char close = *(*p)++ == '{' ? '}' : ']';
        ws(p);
        if (**p == close) { ++*p; return 1; }
        for (;;) {
            if (close == '}') {
                if (**p != '"' || !json_string(p)) return 0;
                ws(p); if (**p != ':') return 0; ++*p;
            }
            if (!json_value(p, depth + 1)) return 0;
            ws(p);
            if (**p == close) { ++*p; return 1; }
            if (**p != ',') return 0;
            ++*p; ws(p);
        }
    }
    const char *s = *p;
    if (*s == '-') ++s;
    if (*s == '0') ++s;
    else if (*s >= '1' && *s <= '9') { do { ++s; } while (*s >= '0' && *s <= '9'); }
    else {
        for (unsigned i = 0; i < 3; ++i) {
            const char *word = i == 0 ? "true" : i == 1 ? "false" : "null";
            size_t n = strlen(word);
            if (strncmp(*p, word, n) == 0) { *p += n; return 1; }
        }
        return 0;
    }
    if (*s == '.') { ++s; if (*s < '0' || *s > '9') return 0; do { ++s; } while (*s >= '0' && *s <= '9'); }
    if (*s == 'e' || *s == 'E') { ++s; if (*s == '+' || *s == '-') ++s; if (*s < '0' || *s > '9') return 0; do { ++s; } while (*s >= '0' && *s <= '9'); }
    *p = s; return 1;
}

int main(int argc, char **argv)
{
    rfx_mmap_view_t pak = {0};
    rfx_render_state_t render = {0};
    rfx_hud_state_t hud = {0};
    rfx_input_frame_t input = {0};
    uint32_t previous = 0;
    uint32_t hand_textures = 0, hand_seen = 0;
    bool title_music = false, bar_music = false;
    bool chapter_search = false, chapter_battle = false, first_battle_variant = false;
    unsigned transition_ticks = 0;
    bool saw_chapter_battle = false, saw_battle_variant = false;
    uint8_t prior_hand = 0;
    const uint8_t *hand_timing = NULL;
    unsigned drink_age = 0, toast_age = 0;
    int pre_drink_alcohol = 0;
    bool saw_timed_sound = false, saw_timed_alcohol = false;
    bool toast_cue = false, paused_hand = false;
    bool alternate_drink = false, saw_alternate_drink = false;
    unsigned reaction_ticks = 0;
    unsigned reaction_voice_tick = 0;
    bool saw_reaction_voice = false;
    bool expect_strong_result = false, saw_strong_result = false, cleared_strong_result = false;
    uint64_t stage_one_weak_result = 0, stage_one_strong_result = 0;
    bool saw_weak_result = false;
    bool has_focus_sound = false, has_put_sound = false;
    bool saw_focus_sound = false, saw_put_sound = false;
    bool has_prologue = false, saw_prologue_before_bar = false, saw_prologue_before_match = false;
    bool has_prologue_walk = false, saw_prologue_walk = false;
    uint64_t reaction_time = 0;
    unsigned seen_title = 0, seen_bar = 0, seen_table = 0, seen_lineup = 0;
    unsigned seen_prep = 0, seen_pick = 0, changed = 0, played = 0, picked = 0;
    char json[16384];
    size_t needed = 0, written = 0;
    CHECK(argc <= 2);
    if (argc == 2) {
        int fd = open(argv[1], O_RDONLY);
        struct stat st;
        CHECK(fd >= 0 && fstat(fd, &st) == 0 && st.st_size > 0);
        CHECK((uintmax_t)st.st_size <= SIZE_MAX);
        pak.byte_length = (size_t)st.st_size;
        void *mapping = mmap(NULL, pak.byte_length, PROT_READ, MAP_PRIVATE, fd, 0);
        CHECK(mapping != MAP_FAILED);
        pak.base_ptr = mapping;
        CHECK(close(fd) == 0);
    }
    openreflux_init();
    g_armed = 1;
    CHECK(openreflux_ada_init(arena, sizeof arena, RFX_RULESET_CLASSIC_101, 1234, NULL, 0) == RFX_OK);
    uint32_t rev = 0;
    size_t allocs_before_revision = g_post_boot_allocs;
    CHECK(openreflux_ada_save_revision(&rev) == RFX_OK && rev != 0);
    CHECK(openreflux_ada_save_revision(NULL) == RFX_INVALID_ARGUMENT);
    CHECK(g_post_boot_allocs == allocs_before_revision);
    if (pak.base_ptr) {
        CHECK(openreflux_ada_mount_pak(&pak) == RFX_OK);
        uint64_t toc_off = le(pak.base_ptr + 16, 8), toc_count = le(pak.base_ptr + 12, 4);
        CHECK(toc_off <= pak.byte_length && toc_count <= (pak.byte_length - (size_t)toc_off) / 64);
        for (uint64_t i = 0; i < toc_count; ++i) {
            const uint8_t *entry = pak.base_ptr + (size_t)toc_off + (size_t)i * 64;
            uint64_t id = le(entry + 4, 4);
            uint64_t kind = le(entry, 4);
            if (kind == 2 && id >= 20 && id <= 39)
                hand_textures |= UINT32_C(1) << (id - 20);
            if (kind == 4 && id == 33) title_music = true;
            if (kind == 4 && id == 34) bar_music = true;
            if (kind == 4 && id == 52) has_focus_sound = true;
            if (kind == 4 && id == 53) has_put_sound = true;
            if (kind == 20 && id == 0) has_prologue = true;
            if (kind == 23 && id == 0) has_prologue_walk = true;
            if (kind == 31 && id == 0) {
                uint64_t start = le(entry + 8, 8), bytes = le(entry + 16, 8);
                CHECK(bytes >= 8 && start <= pak.byte_length && bytes <= pak.byte_length - start);
                const uint8_t *timeline = pak.base_ptr + (size_t)start;
                transition_ticks = 150;
                if (memcmp(timeline, "FVS2", 4) == 0 && bytes >= 11)
                    transition_ticks = (unsigned)timeline[bytes - 3] + timeline[bytes - 2] + timeline[bytes - 1];
            }
            if (kind == 4 && id == 0x20001) chapter_search = true;
            if (kind == 4 && id == 0x10100) chapter_battle = true;
            if (kind == 4 && id == 0x10107) first_battle_variant = true;
            if (kind == 10 && id == 0) {
                uint64_t start = le(entry + 8, 8), bytes = le(entry + 16, 8);
                CHECK(bytes >= 12 && start <= pak.byte_length && bytes <= pak.byte_length - start);
                hand_timing = pak.base_ptr + (size_t)start;
                CHECK(memcmp(hand_timing, "PHP1", 4) == 0);
                CHECK(bytes == (uint64_t)(12 + hand_timing[8] + hand_timing[9]));
            }
            if (kind == 19 && id == 0) {
                uint64_t start = le(entry + 8, 8), bytes = le(entry + 16, 8);
                CHECK(bytes >= 8 && start <= pak.byte_length && bytes <= pak.byte_length - start);
                const uint8_t *table = pak.base_ptr + (size_t)start;
                CHECK(memcmp(table, "RRS1", 4) == 0);
                CHECK(bytes == (8 + 12 * le(table + 4, 4)));
                for (uint64_t row = 8; row < bytes; row += 12) {
                    const uint8_t *cue = table + (size_t)row;
                    if (cue[1] != 1) continue;
                    if (cue[0] == 0) stage_one_weak_result = le(cue + 8, 4);
                    if (cue[0] == 1) stage_one_strong_result = le(cue + 8, 4);
                }
                CHECK(stage_one_weak_result != 0 && stage_one_strong_result != 0);
            }
            if (kind == 7 && id == 0) {
                uint64_t start = le(entry + 8, 8), bytes = le(entry + 16, 8);
                CHECK(bytes >= 8 && start <= pak.byte_length && bytes <= pak.byte_length - start);
                const uint8_t *table = pak.base_ptr + (size_t)start;
                CHECK(memcmp(table, "RVC1", 4) == 0);
                CHECK(bytes == (8 + 8 * le(table + 4, 2)));
                for (uint64_t row = 8; row < bytes; row += 8) {
                    const uint8_t *cue = table + (size_t)row;
                    if (le(cue, 2) != 256 || cue[4] != 1) continue;
                    unsigned delay = (unsigned)le(cue + 2, 2);
                    if (reaction_voice_tick) CHECK(delay == reaction_voice_tick);
                    reaction_voice_tick = delay;
                }
            }
        }
        uint64_t off = le(pak.base_ptr + 32, 8), count = le(pak.base_ptr + 40, 4);
        CHECK(off <= pak.byte_length && count <= (pak.byte_length - (size_t)off) / 64);
        int found = 0;
        for (uint64_t i = 0; i < count; ++i) {
            const uint8_t *entry = pak.base_ptr + (size_t)off + (size_t)i * 64;
            if (le(entry, 4) != 0) continue;
            if (le(entry + 4, 4) == 6) toast_cue = true;
            if (le(entry + 4, 4) == 256) alternate_drink = true;
            if (!found) {
                rfx_video_cue_t cue = { .reel_id = 0, .start_idr_pts = le(entry + 8, 8) };
                rfx_mmap_view_t slice = {0};
                CHECK(openreflux_ada_resolve_video_slice(&cue, &slice) == RFX_OK);
                CHECK(slice.base_ptr && slice.byte_length > 0);
                uintptr_t base = (uintptr_t)pak.base_ptr, ptr = (uintptr_t)slice.base_ptr;
                CHECK(ptr >= base && ptr - base < pak.byte_length);
                CHECK(slice.byte_length <= pak.byte_length - (size_t)(ptr - base));
                found = 1;
            }
        }
        CHECK(found);
    }
    const unsigned ticks = (first_battle_variant ? 1450 : (alternate_drink ? 720 : 600)) + transition_ticks;
    for (unsigned tick = 0; tick < ticks; ++tick) {
        CHECK(openreflux_ada_query_hud(&hud, sizeof hud) == RFX_OK);
        rfx_game_menu_state_t menu = {0};
        CHECK(openreflux_ada_query_menu(&menu) == RFX_OK);
        uint32_t button = 0;
        if (menu.menu_page == RFX_MENU_PROGRESS) button = RFX_BTN_CONFIRM;
        else if (menu.menu_page == RFX_MENU_PROLOGUE_SKIP) button = RFX_BTN_CONFIRM;
        else if (tick == 0) seen_title = 1;
        else if (render.scene_mode == RFX_SCENE_TITLE) {
            if (title_music && !(hud.ui_flags & RFX_UI_OPENING_PLAYING))
                CHECK(hud.audio_stem_id == 33);
            button = RFX_BTN_CONFIRM;
        } else if (render.scene_mode == RFX_SCENE_PROLOGUE_WALK) {
            CHECK(has_prologue_walk && saw_prologue_before_bar);
            CHECK(render.active_video.end_pts == 0);
            saw_prologue_walk = true;
            seen_bar = 1;
            button = RFX_BTN_CANCEL;
        } else if (render.scene_mode == RFX_SCENE_PROLOGUE) {
            CHECK(has_prologue);
            if (seen_bar) saw_prologue_before_match = true;
            else saw_prologue_before_bar = true;
            button = RFX_BTN_CANCEL;
        } else if (render.scene_mode == RFX_SCENE_BAR3D) {
            if (!hud.selected_ending_id && render.scene_blackout != 255) {
                if (chapter_search && hud.story_level == 1) CHECK(hud.audio_stem_id == 0x20001);
                else if (bar_music && hud.story_level == 1) CHECK(hud.audio_stem_id == 34);
            }
            seen_bar = 1;
            bool need_music_switch = first_battle_variant && !saw_battle_variant && hud.story_level == 1;
            if ((!seen_table || need_music_switch) && hud.prompt_enabled) button = RFX_BTN_INTERACT;
        } else if (render.scene_mode == RFX_SCENE_TABLETOP) {
            seen_table = 1;
            const bool first_win_music = hud.active_reel_id == 4 &&
                (hud.audio_stem_id == 0 || hud.audio_stem_id == 0x50000);
            if (!first_win_music && chapter_battle && hud.story_level == 1 && render.femme_intox < 7) {
                CHECK(hud.audio_stem_id == 0x10100);
                saw_chapter_battle = true;
            } else if (!first_win_music && first_battle_variant && hud.story_level == 1 &&
                       render.femme_intox >= 7 && render.femme_intox < 14) {
                CHECK(hud.audio_stem_id == 0x10107);
                saw_battle_variant = true;
            }
            switch (hud.match_phase) {
            case RFX_PHASE_LINEUP_AND_CHANGE:
                seen_lineup = 1;
                CHECK(hud.tray_count <= RFX_MAX_TRAY_SLOTS);
                CHECK((hud.tray_revealed_mask & ((1u << hud.tray_count) - 1u)) == ((1u << hud.tray_count) - 1u));
                CHECK(hud.tray_drink_ids[0] != RFX_DRINK_NONE);
                if (!changed) { button = RFX_BTN_CHANGE; changed = 1; }
                else button = RFX_BTN_CONFIRM;
                break;
            case RFX_PHASE_PREP_CARDS:
                seen_prep = 1;
                if (!played && hud.hand_count) { button = RFX_BTN_CARD(0); played = 1; }
                else button = RFX_BTN_CONFIRM;
                break;
            case RFX_PHASE_GLASS_PICK:
                seen_pick = 1; button = RFX_BTN_CONFIRM; picked = 1; break;
            case RFX_PHASE_MATCH_OVER: button = RFX_BTN_CONFIRM; break;
            default: break;
            }
        }
        /* Buttons are edge-triggered; release between identical presses. */
        if (button & previous) button = 0;
        input.buttons_pressed = button;
        bool expect_focus = false;
        if (hud.match_phase == RFX_PHASE_GLASS_PICK) {
            uint8_t previous_slot = input.cursor_slot;
            bool have_glass = false;
            for (unsigned i = 0; i < hud.tray_count; ++i) {
                if (hud.tray_drink_ids[i] == RFX_DRINK_NONE) continue;
                bool pick_lighter = (alternate_drink && !saw_alternate_drink) ||
                                    (first_battle_variant && !saw_battle_variant);
                if (!have_glass || (pick_lighter && hud.tray_intox_delta[i] < hud.tray_intox_delta[input.cursor_slot])) {
                    input.cursor_slot = (uint8_t)i;
                    have_glass = true;
                }
            }
            if (has_focus_sound && !saw_focus_sound && !prior_hand) {
                for (unsigned i = 0; i < hud.tray_count; ++i) {
                    if (i == previous_slot || hud.tray_drink_ids[i] == RFX_DRINK_NONE ||
                        (hud.tray_consumed_mask & (1u << i))) continue;
                    input.cursor_slot = (uint8_t)i;
                    input.buttons_pressed = button = 0;
                    expect_focus = true;
                    break;
                }
            }
        }
        if (prior_hand == 0) pre_drink_alcohol = render.player_intox;
        CHECK(openreflux_ada_tick_60hz(&input, &render) == RFX_OK);
        if (expect_focus || (has_put_sound && hud.match_phase == RFX_PHASE_LINEUP_AND_CHANGE &&
                            (button & RFX_BTN_CONFIRM))) {
            rfx_hud_state_t sound_hud = {0};
            CHECK(openreflux_ada_query_hud(&sound_hud, sizeof sound_hud) == RFX_OK);
            if (expect_focus) {
                CHECK((sound_hud.sfx_event_mask & RFX_SFX_FOCUS_GLASS) != 0);
                CHECK((sound_hud.sfx_event_mask & RFX_SFX_PLAYER_GLASS) == 0);
                saw_focus_sound = true;
            }
            if (sound_hud.match_phase == RFX_PHASE_PREP_CARDS) {
                CHECK((sound_hud.sfx_event_mask & RFX_SFX_PUT_GLASS) != 0);
                saw_put_sound = true;
            }
        }
        uint8_t hand_texture = 0;
        CHECK(openreflux_ada_query_player_hand(&hand_texture) == RFX_OK);
        if (hand_texture) {
            CHECK(render.scene_mode == RFX_SCENE_TABLETOP);
            CHECK(hand_texture >= 20 && hand_texture <= 39);
            uint32_t hand_bit = UINT32_C(1) << (hand_texture - 20);
            CHECK((hand_textures & hand_bit) != 0);
            hand_seen |= hand_bit;
            if (hand_texture != prior_hand) {
                if (prior_hand != 0)
                    CHECK(hand_texture == prior_hand + 1 || (prior_hand == 39 && hand_texture == 20));
                if (prior_hand == 0 || hand_texture == 33 || hand_texture == 20) {
                    rfx_hud_state_t action_hud = {0};
                    CHECK(openreflux_ada_query_hud(&action_hud, sizeof action_hud) == RFX_OK);
                    if (prior_hand == 0) CHECK(action_hud.sfx_event_mask & RFX_SFX_PLAYER_GLASS);
                    if (hand_texture == 33)
                        CHECK(!!(action_hud.sfx_event_mask & RFX_SFX_CHEERS) == !stage_one_strong_result);
                    if (hand_texture == 20 && !hand_timing) CHECK(action_hud.sfx_event_mask & RFX_SFX_DRINK);
                }
            }
            if (hand_timing) {
                const unsigned fps = hand_timing[4];
                rfx_hud_state_t action_hud = {0};
                CHECK(openreflux_ada_query_hud(&action_hud, sizeof action_hud) == RFX_OK);
                if (hand_texture >= 33) {
                    unsigned frame = toast_age++ * fps / 60;
                    CHECK(frame < hand_timing[8] && hand_texture == 33 + hand_timing[12 + frame]);
                    CHECK(!(action_hud.sfx_event_mask & RFX_SFX_DRINK));
                } else if (hand_texture < 32) {
                    unsigned frame = drink_age * fps / 60;
                    CHECK(frame < hand_timing[9] && hand_texture == 20 + hand_timing[12 + hand_timing[8] + frame]);
                    CHECK(!!(action_hud.sfx_event_mask & RFX_SFX_DRINK) == (drink_age == hand_timing[6]));
                    if (drink_age == hand_timing[6]) saw_timed_sound = true;
                    if (drink_age < hand_timing[7]) CHECK(render.player_intox == pre_drink_alcohol);
                    if (drink_age == hand_timing[7] && render.player_intox != pre_drink_alcohol) saw_timed_alcohol = true;
                    ++drink_age;
                }
            }
            if (hand_texture == 32 && !paused_hand) {
                rfx_game_menu_state_t menu = {0};
                input.buttons_pressed = RFX_BTN_CANCEL;
                CHECK(openreflux_ada_tick_60hz(&input, &render) == RFX_OK);
                CHECK(openreflux_ada_query_menu(&menu) == RFX_OK && menu.menu_page == RFX_MENU_PAUSE);
                input.buttons_pressed = 0;
                for (unsigned i = 0; i < 36; ++i)
                    CHECK(openreflux_ada_tick_60hz(&input, &render) == RFX_OK);
                CHECK(openreflux_ada_query_player_hand(&hand_texture) == RFX_OK && hand_texture == 32);
                input.buttons_pressed = RFX_BTN_CANCEL;
                CHECK(openreflux_ada_tick_60hz(&input, &render) == RFX_OK);
                CHECK(openreflux_ada_query_menu(&menu) == RFX_OK && menu.menu_page == RFX_MENU_CLOSED);
                button = RFX_BTN_CANCEL;
                paused_hand = true;
            }
        }
        if (!hand_texture) {
            if (hand_timing && drink_age)
                CHECK(drink_age == (unsigned)(hand_timing[9] * 60 + hand_timing[4] - 1) / hand_timing[4]);
            if (hand_timing && toast_age)
                CHECK(toast_age == (unsigned)(hand_timing[8] * 60 + hand_timing[4] - 1) / hand_timing[4]);
            drink_age = toast_age = 0;
        }
        if (alternate_drink) {
            rfx_hud_state_t action_hud = {0};
            CHECK(openreflux_ada_query_hud(&action_hud, sizeof action_hud) == RFX_OK);
            if (stage_one_strong_result) {
                const bool new_result = action_hud.active_clip_id >= 261 && action_hud.active_clip_id <= 324 &&
                    action_hud.active_clip_id != hud.active_clip_id;
                CHECK(!!(action_hud.sfx_event_mask & RFX_SFX_CHEERS) == new_result);
                if (action_hud.active_clip_id == 7 || action_hud.active_clip_id == 256)
                    CHECK(!(action_hud.sfx_event_mask & RFX_SFX_DRINK));
            }
            if (action_hud.active_clip_id == 256) {
                CHECK(!render.active_video.loop_clip && !hand_texture);
                reaction_time = render.active_video.end_pts - render.active_video.start_idr_pts;
                if (action_hud.reaction_voice_id) {
                    CHECK(reaction_voice_tick && reaction_ticks == reaction_voice_tick);
                    CHECK(action_hud.reaction_voice_id >= 65 && action_hud.reaction_voice_id < 97);
                    saw_reaction_voice = true;
                }
                ++reaction_ticks;
            } else if (reaction_ticks) {
                CHECK(reaction_time > 3000000);
                CHECK(reaction_ticks == reaction_time / 16667 + 1);
                saw_alternate_drink = true;
                if (action_hud.story_level == 1 && action_hud.match_phase == RFX_PHASE_LINEUP_AND_CHANGE)
                    expect_strong_result = stage_one_strong_result != 0;
                reaction_ticks = 0;
            }
            if (stage_one_weak_result && action_hud.story_level == 1 &&
                action_hud.active_clip_id == stage_one_weak_result) {
                CHECK(action_hud.active_reel_id == 0 && render.active_video.loop_clip && !hand_texture);
                CHECK(action_hud.match_phase == RFX_PHASE_LINEUP_AND_CHANGE);
                saw_weak_result = true;
            }
            if (expect_strong_result && action_hud.active_clip_id == stage_one_strong_result) {
                CHECK(action_hud.active_reel_id == 0 && render.active_video.loop_clip && !hand_texture);
                CHECK(action_hud.match_phase == RFX_PHASE_LINEUP_AND_CHANGE);
                saw_strong_result = true;
                expect_strong_result = false;
            }
            if (saw_strong_result && action_hud.active_clip_id == 5 &&
                action_hud.match_phase == RFX_PHASE_PREP_CARDS)
                cleared_strong_result = true;
        }
        prior_hand = hand_texture;
        previous = button;
    }
    if ((hand_textures & UINT32_C(0xfff)) == UINT32_C(0xfff))
        CHECK((hand_seen & UINT32_C(0xfff)) == UINT32_C(0xfff));
    if (toast_cue && hand_textures == UINT32_C(0xfffff))
        CHECK(hand_seen == hand_textures && paused_hand);
    if (alternate_drink && hand_textures == UINT32_C(0xfffff)) {
        CHECK(saw_alternate_drink);
        if (reaction_voice_tick) CHECK(saw_reaction_voice);
        if (stage_one_strong_result) CHECK(saw_weak_result && saw_strong_result && cleared_strong_result);
    }
    if (hand_timing) CHECK(saw_timed_sound && saw_timed_alcohol);
    if (has_focus_sound) CHECK(saw_focus_sound);
    if (has_put_sound) CHECK(saw_put_sound);
    if (has_prologue) CHECK(saw_prologue_before_bar && saw_prologue_before_match);
    if (has_prologue_walk) CHECK(saw_prologue_walk);
    if (chapter_battle) CHECK(saw_chapter_battle);
    if (first_battle_variant && alternate_drink && hand_textures == UINT32_C(0xfffff))
        CHECK(saw_battle_variant);
    CHECK(seen_title && seen_bar && seen_table && seen_lineup && changed && seen_prep && played && seen_pick && picked);
    CHECK(openreflux_ada_query_hud(&hud, sizeof hud) == RFX_OK);
    CHECK(hud.pvp_pin <= 9999 && hud.seed_code[0] != '\0' && hud.seed_code[7] == '\0');
    CHECK(openreflux_ada_set_mirror_loadout(0, 0, 0, 0) == RFX_OK);
    rfx_pvp_cmd_t cmd = { .msg_type = 1, .seat_id = 1, .session_token = hud.pvp_pin };
    CHECK(openreflux_ada_apply_pvp_cmd(&cmd) == RFX_OK);
    CHECK(openreflux_ada_build_pvp_json(1, NULL, 0, &needed) == RFX_BUFFER_TOO_SMALL);
    CHECK(needed > 0 && needed < sizeof json);
    CHECK(openreflux_ada_build_pvp_json(1, json, needed, &written) == RFX_BUFFER_TOO_SMALL);
    CHECK(written == needed);
    CHECK(openreflux_ada_build_pvp_json(1, json, sizeof json, &written) == RFX_OK);
    CHECK(written == needed && strlen(json) == needed);
    const char *p = json;
    CHECK(json_value(&p, 0)); ws(&p); CHECK(*p == '\0');
    CHECK(strstr(json, "\"STATE\"") && strstr(json, "\"lineup\""));
    memset(save_blob, 0xa5, sizeof save_blob);
    CHECK(openreflux_ada_export_save(save_blob, RFX_SAVE_BYTES) == RFX_OK);
    CHECK(memcmp(save_blob, "ORFX", 4) == 0 && save_blob[RFX_SAVE_BYTES] == 0xa5);
    CHECK(openreflux_ada_init(arena, sizeof arena, RFX_RULESET_CLASSIC_101, 1234, save_blob, RFX_SAVE_BYTES) == RFX_OK);
    CHECK(openreflux_ada_query_hud(&hud, sizeof hud) == RFX_OK);
    rfx_host_settings_t settings = {0}, defaults;
    CHECK(openreflux_ada_query_host_settings(&settings) == RFX_OK);
    CHECK(settings.master_volume == 100 && settings.bgm_volume == 100 &&
          settings.sfx_volume == 100 && settings.voice_volume == 100);
    CHECK(settings.fullscreen == 0 && settings.bloom_enabled == 1 &&
          settings.rumble_enabled == 1 && settings.show_fps == 0);
    defaults = settings;
    settings.master_volume = 150; settings.bgm_volume = 40;
    settings.sfx_volume = 30; settings.voice_volume = 20;
    settings.fullscreen = 1; settings.bloom_enabled = 0;
    settings.rumble_enabled = 0; settings.show_fps = 1; settings.language_index = 7;
    CHECK(openreflux_ada_set_host_settings(&settings) == RFX_OK);
    CHECK(openreflux_ada_query_host_settings(&settings) == RFX_OK);
    CHECK(settings.master_volume == 100 && settings.bgm_volume == 40 &&
          settings.sfx_volume == 30 && settings.voice_volume == 20);
    CHECK(settings.fullscreen == 1 && settings.bloom_enabled == 0 &&
          settings.rumble_enabled == 0 && settings.show_fps == 1 && settings.language_index == 7);
    settings.language_index = 16;
    CHECK(openreflux_ada_set_host_settings(&settings) == RFX_OK);
    CHECK(openreflux_ada_query_host_settings(&settings) == RFX_OK);
    CHECK(settings.language_index == 7);
    CHECK(openreflux_ada_set_host_settings(&defaults) == RFX_OK);
    save_blob[RFX_SAVE_BYTES - 1] ^= 1;
    CHECK(openreflux_ada_init(arena, sizeof arena, RFX_RULESET_CLASSIC_101, 1234, save_blob, RFX_SAVE_BYTES) == RFX_INVALID_DATA);
    CHECK(g_post_boot_allocs == 0);
    g_armed = 0;
    if (pak.base_ptr) CHECK(munmap((void *)pak.base_ptr, pak.byte_length) == 0);
    printf("PASS: ABI layouts, %u ticks, HUD, PvP JSON, save round trip, zero post-boot allocations\n", ticks);
    if (saw_alternate_drink) puts("PASS: strong drink reaction played for the full source cue");
    if (saw_reaction_voice) puts("PASS: strong reaction voice scheduled at the installed animation delay");
    if (saw_weak_result && saw_strong_result) puts("PASS: weak and strong poses trigger the original result sound once before the next shuffle");
    if (saw_focus_sound && saw_put_sound) puts("PASS: original glass hover and placement sounds follow the corresponding actions");
    if (saw_battle_variant) puts("PASS: installed chapter music switches at the packed alcohol threshold");
    puts(pak.base_ptr ? "PASS: pak mount and Reel 0 video slice" : "SKIP: pak mount and video slice (no pak supplied)");
    return 0;
}

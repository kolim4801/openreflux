#if defined(__APPLE__)
#define _DARWIN_C_SOURCE 1
#elif !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif

#if __has_include("rfx_platform.h")
#include "rfx_platform.h"
#else
/* The existing CTest target builds just this translation unit. */
#include "../src_c/platform_mmap.c"
#endif

#include <errno.h>
#include <limits.h>
#include <math.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#if defined(__APPLE__)
#include <mach-o/dyld.h>
#endif

extern void openreflux_init(void);

enum {
    LOC_BAR = 0,
    OUTCOME_WIN = 1, OUTCOME_OVERKILL_WIN = 2,
    LOC_RESTROOM = 1,
    LOC_RESTROOM_PENDING = 2,
    LOC_ROOM = 3,
    LV1_SLOT = 0,
    STAIRS_SLOT = 7,
    TRIALS = 10000,
    /* Save v1 offsets from OpenReflux.Save.Encode_Save and Put_Core. */
    SAVE_CRC = 12,
    SAVE_CRC_START = 16,
    SAVE_VERSION = 4,
    SAVE_LUST_TIP = 0x2c,
    SAVE_EARNED_CANDLES = 0x45,
    SAVE_COINS = 0x46,
    SAVE_PLAYER_LEVEL = 0x44,
    SAVE_SOULS = 0x52,
    SAVE_ACTIVE = 0xc0,
    CORE_STORY_STAGE = 56,
    CORE_ROUND_INDEX = 57,
    CORE_KEY_FLAGS = 66,
    CORE_HAS_LOST = 82,
    CORE_SEARCH_AFTER_LOSS = 85,
    SAVE_STAIRS = 0x200 + STAIRS_SLOT * 256,
    GOLDEN_KEY = 1U << 1,
};

static const uint64_t seed = UINT64_C(42);
static alignas(max_align_t) uint8_t arena[RFX_ARENA_BYTES];
static uint8_t save_blob[RFX_SAVE_BYTES];
static uint8_t unlocked_blob[RFX_SAVE_BYTES];
static rfx_render_state_t render;

#define STR_IMPL(value) #value
#define STR(value) STR_IMPL(value)
#define CHECK(condition)                                                        \
    do {                                                                        \
        if (!(condition)) {                                                     \
            static const char message[] = __FILE__ ":" STR(__LINE__)              \
                                          ": " #condition "\n";                 \
            (void)write(STDERR_FILENO, message, sizeof message - 1);              \
            _Exit(EXIT_FAILURE);                                                \
        }                                                                       \
    } while (0)

static void init(const uint8_t *blob, uint64_t run_seed)
{
    CHECK(openreflux_ada_init(arena, sizeof arena, RFX_RULESET_EXTENDED,
                             run_seed, blob, blob ? RFX_SAVE_BYTES : 0) == RFX_OK);
}

static rfx_hud_state_t query_hud(void)
{
    rfx_hud_state_t hud = {0};
    CHECK(openreflux_ada_query_hud(&hud, sizeof hud) == RFX_OK);
    return hud;
}

static void tick(rfx_input_frame_t input)
{
    CHECK(openreflux_ada_tick_60hz(&input, &render) == RFX_OK);
}

static void press(uint32_t button, uint8_t cursor)
{
    tick((rfx_input_frame_t){0});
    tick((rfx_input_frame_t){.buttons_pressed = button, .cursor_slot = cursor});
}

static bool ending_unlocked(rfx_hud_state_t hud, enum rfx_ending_id ending)
{
    return (hud.ending_unlocked_mask & (1U << (ending - 1))) != 0;
}

static void check_location(uint8_t location, enum rfx_scene_mode scene)
{
    CHECK(query_hud().location_state == location);
    CHECK(render.scene_mode == scene);
}

static void check_pending(void)
{
    check_location(LOC_RESTROOM_PENDING, RFX_SCENE_RESTROOM3D);
    CHECK((query_hud().snapshot_occupied_mask & (1U << STAIRS_SLOT)) != 0);
}

/* Bar3D prompt IDs are Zone_Id'Pos + 1 and use a one-unit radius. */
enum {
    PROMPT_STOOL = 1,
    PROMPT_WALL_MIRROR = 2,
    PROMPT_PAINTING_3 = 3,
    PROMPT_BARFLIES = 4,
    PROMPT_RESTROOM_DOOR = 5,
    PROMPT_ROOM_DOOR = 6,
    PROMPT_PAINTING_2 = 8,
    PROMPT_STAIRS = 9,
    PROMPT_BAR_RETURN = 10,
    PROMPT_PAINTING_1 = 11,
    PROMPT_ROOM_EXIT = 12,
};

static void walk_at(float x, float z)
{
    for (unsigned frame = 0; frame < 600; ++frame) {
        float dx = x - render.cam_pos[0];
        float dz = z - render.cam_pos[2];
        if (dx > -0.02f && dx < 0.02f && dz > -0.02f && dz < 0.02f) {
            break;
        }
        /* Movement clamps each axis to [-1, 1] and advances at 60 Hz. */
        tick((rfx_input_frame_t){.move_x = dx * 20.0f, .move_y = dz * 20.0f});
    }
}

static void interact_at(float x, float z, uint16_t prompt, uint8_t cursor)
{
    walk_at(x, z);
    rfx_hud_state_t hud = query_hud();
    if (!hud.prompt_enabled || hud.prompt_id != prompt)
        fprintf(stderr, "Prompt %u at (%.2f, %.2f), expected %u at (%.2f, %.2f)\n",
                hud.prompt_id, render.cam_pos[0], render.cam_pos[2], prompt, x, z);
    CHECK(hud.prompt_enabled && hud.prompt_id == prompt);
    press(RFX_BTN_INTERACT, cursor);
}

static void refresh_save_crc(uint8_t *blob)
{
    uint32_t crc = UINT32_MAX;
    for (size_t i = SAVE_CRC_START; i < RFX_SAVE_BYTES; ++i) {
        crc ^= blob[i];
        for (unsigned bit = 0; bit < 8; ++bit) {
            crc = (crc >> 1) ^ ((crc & 1U) ? UINT32_C(0x82f63b78) : 0);
        }
    }
    crc = ~crc;
    for (unsigned i = 0; i < 4; ++i) {
        blob[SAVE_CRC + i] = (uint8_t)(crc >> (8 * i));
    }
}

static void prepare_fixture_seeded(uint64_t run_seed)
{
    init(NULL, run_seed);
    CHECK(openreflux_ada_export_save(save_blob, sizeof save_blob) == RFX_OK);

    /* Seed earned candles and the Lv3 room prerequisite through save v1.
       Slot 0 remains the real fresh start captured by init. */
    save_blob[SAVE_EARNED_CANDLES] = 2;
    save_blob[SAVE_ACTIVE + CORE_STORY_STAGE] = 3;
    save_blob[SAVE_ACTIVE + CORE_KEY_FLAGS] = GOLDEN_KEY;
    refresh_save_crc(save_blob);
}

static void prepare_fixture(void) { prepare_fixture_seeded(seed); }

static void check_mirror(void)
{
    press(RFX_BTN_MIRROR, 0);
    rfx_hud_state_t hud = query_hud();
    CHECK(hud.mirror_down_tuning && hud.earned_candles == 2);
    CHECK(openreflux_ada_set_mirror_loadout(0, 0, hud.earned_candles, 0) == RFX_OK);
    CHECK(query_hud().active_candles == hud.earned_candles);
    CHECK(openreflux_ada_set_mirror_loadout(0, 0, 1, 0) == RFX_OK);

    CHECK(openreflux_ada_set_mirror_loadout(hud.earned_cursed_count + 1, 0, 1, 0)
          == RFX_INVALID_ARGUMENT);
    CHECK(openreflux_ada_set_mirror_loadout(0, hud.earned_lost_tier + 1, 1, 0)
          == RFX_INVALID_ARGUMENT);
    CHECK(openreflux_ada_set_mirror_loadout(0, 0, hud.earned_candles + 1, 0)
          == RFX_INVALID_ARGUMENT);
    CHECK(openreflux_ada_set_mirror_loadout(0, 0, 1, hud.earned_virtue_count + 1)
          == RFX_INVALID_ARGUMENT);

    hud = query_hud();
    CHECK(hud.active_cursed_count <= hud.earned_cursed_count);
    CHECK(hud.active_lost_tier <= hud.earned_lost_tier);
    CHECK(hud.active_candles <= hud.earned_candles);
    CHECK(hud.active_virtue_count <= hud.earned_virtue_count);
    CHECK(hud.active_candles == 1);
}

static uint8_t pick_glass(rfx_hud_state_t hud)
{
    uint8_t best = 0;
    int best_rank = -1;
    CHECK(hud.tray_count > 0 && hud.tray_count <= RFX_MAX_TRAY_SLOTS);
    for (uint8_t i = 0; i < hud.tray_count; ++i) {
        int abv = hud.tray_intox_delta[i];
        int total = render.player_intox + abv;
        /* Prefer an immediate overkill, then fill up below the ordinary KO. */
        int rank = abv + 3;
        if (total >= render.player_max_intox + 10) {
            rank += 200;
        } else if (total < render.player_max_intox) {
            rank += 100;
        }
        if (rank > best_rank) {
            best = i;
            best_rank = rank;
        }
    }
    return best;
}

static void play_to_match_end(bool favor_loss)
{
    interact_at(0.0f, 0.0f, PROMPT_STOOL, 0);
    CHECK(render.scene_mode == RFX_SCENE_TABLETOP);
    for (unsigned step = 0; step < 4000; ++step) {
        rfx_hud_state_t hud = query_hud();
        switch (hud.match_phase) {
        case RFX_PHASE_MATCH_OVER:
            return;
        case RFX_PHASE_LINEUP_AND_CHANGE:
        case RFX_PHASE_PREP_CARDS:
            press(RFX_BTN_CONFIRM, 0);
            break;
        case RFX_PHASE_GLASS_PICK: {
            uint8_t slot = 0;
            if (favor_loss) {
                slot = pick_glass(hud);
            } else {
                for (uint8_t i = 1; i < hud.tray_count; ++i)
                    if (hud.tray_intox_delta[i] < hud.tray_intox_delta[slot]) slot = i;
            }
            press(RFX_BTN_CONFIRM, slot);
            break;
        }
        case RFX_PHASE_RESOLUTION_AND_RULES:
            tick((rfx_input_frame_t){0});
            break;
        default:
            CHECK(false);
        }
    }
    CHECK(false);
}

static rfx_game_menu_state_t query_menu(void)
{
    rfx_game_menu_state_t menu = {0};
    CHECK(openreflux_ada_query_menu(&menu) == RFX_OK);
    return menu;
}

static void check_controller_card(void)
{
    init(NULL, seed);
    press(RFX_BTN_CONFIRM, 0);
    tick((rfx_input_frame_t){0});
    interact_at(0.0f, 0.0f, PROMPT_STOOL, 0);
    for (unsigned i = 0; i < 1500; ++i) {
        if (query_menu().menu_page == RFX_MENU_RULE_SUGGEST) {
            press(RFX_BTN_CANCEL, 0);
            continue;
        }
        if (query_menu().menu_page == RFX_MENU_PROGRESS) {
            press(RFX_BTN_CONFIRM, 0);
            continue;
        }
        if (render.scene_mode == RFX_SCENE_BAR3D) {
            if (query_hud().prompt_enabled)
                interact_at(0.0f, 0.0f, PROMPT_STOOL, 0);
            else
                tick((rfx_input_frame_t){0});
            continue;
        }
        const rfx_hud_state_t hud = query_hud();
        if (hud.match_phase == RFX_PHASE_PREP_CARDS && render.player_intox >= 1 && hud.hand_count > 1) {
            unsigned check_card = 0;
            while (check_card < hud.hand_count && hud.hand_card_ids[check_card] != RFX_CARD_CHECK) ++check_card;
            if (check_card == hud.hand_count) break;
            CHECK(hud.ui_cursor == 0);
            tick((rfx_input_frame_t){.move_y = -1.f});
            CHECK(query_hud().ui_cursor == hud.hand_count - 1);
            tick((rfx_input_frame_t){0});
            tick((rfx_input_frame_t){.move_y = 1.f});
            CHECK(query_hud().ui_cursor == 0);
            for (unsigned slot = 0; slot < check_card; ++slot) {
                tick((rfx_input_frame_t){0});
                tick((rfx_input_frame_t){.move_y = 1.f});
                CHECK(query_hud().ui_cursor == slot + 1);
            }
            const uint8_t target = hud.tray_count - 1;
            press(RFX_BTN_INTERACT, target);
            const rfx_hud_state_t result = query_hud();
            CHECK(result.hand_count + 1 == hud.hand_count);
            CHECK(result.match_phase == RFX_PHASE_PREP_CARDS);
            CHECK(result.tray_revealed_mask & (1u << target));
            CHECK(result.ui_cursor < result.hand_count);
            press(RFX_BTN_CONFIRM, target);
            CHECK(query_hud().match_phase == RFX_PHASE_GLASS_PICK);
            return;
        }
        if (hud.match_phase == RFX_PHASE_MATCH_OVER || hud.match_phase == RFX_PHASE_LINEUP_AND_CHANGE || hud.match_phase == RFX_PHASE_PREP_CARDS) {
            press(RFX_BTN_CONFIRM, 0);
        } else if (hud.match_phase == RFX_PHASE_GLASS_PICK) {
            uint8_t glass = 0;
            for (uint8_t slot = 0; slot < hud.tray_count; ++slot) {
                int value = hud.tray_intox_delta[slot];
                if (value >= 1 && (hud.tray_intox_delta[glass] < 1 || value < hud.tray_intox_delta[glass])) {
                    glass = slot;
                }
            }
            press(RFX_BTN_CONFIRM, glass);
        } else {
            tick((rfx_input_frame_t){0});
        }
    }
    CHECK(false);
}

static void check_pause_menu(void)
{
    init(NULL, seed);
    CHECK(query_menu().render_resolution == RFX_RES_NATIVE);
    CHECK(openreflux_ada_set_render_resolution(RFX_RES_360P) == RFX_OK);
    CHECK(openreflux_ada_set_render_resolution(255) == RFX_INVALID_ARGUMENT);
    CHECK(query_menu().render_resolution == RFX_RES_360P);
    tick((rfx_input_frame_t){.move_y = -1.0f});
    tick((rfx_input_frame_t){0});
    tick((rfx_input_frame_t){.move_y = -1.0f});
    press(RFX_BTN_CONFIRM, 0);
    CHECK(query_menu().menu_page == RFX_MENU_SETTINGS && query_menu().menu_cursor == 3);
    press(RFX_BTN_CONFIRM, 0);
    CHECK(query_menu().render_resolution == RFX_RES_216P);
    press(RFX_BTN_CANCEL, 0);
    CHECK(query_menu().menu_page == RFX_MENU_CLOSED && render.scene_mode == RFX_SCENE_TITLE);

    CHECK(openreflux_ada_menu_pointer(6, RFX_POINTER_ACTIVATE) == RFX_INVALID_ARGUMENT);
    CHECK(openreflux_ada_menu_pointer(3, RFX_POINTER_RESOLUTION_BASE + RFX_RES_NATIVE) == RFX_INVALID_ARGUMENT);
    CHECK(openreflux_ada_menu_pointer(3, RFX_POINTER_FOCUS) == RFX_OK);
    tick((rfx_input_frame_t){0});
    CHECK(query_hud().ui_cursor == 3 && query_menu().menu_page == RFX_MENU_CLOSED);
    CHECK(openreflux_ada_menu_pointer(3, RFX_POINTER_ACTIVATE) == RFX_OK);
    tick((rfx_input_frame_t){0});
    CHECK(query_menu().menu_page == RFX_MENU_SETTINGS);
    CHECK(openreflux_ada_menu_pointer(4, RFX_POINTER_RIGHT) == RFX_INVALID_ARGUMENT);
    CHECK(openreflux_ada_menu_pointer(3, RFX_POINTER_RIGHT) == RFX_OK);
    tick((rfx_input_frame_t){0});
    CHECK(query_menu().render_resolution == RFX_RES_360P);
    CHECK(openreflux_ada_menu_pointer(3, RFX_POINTER_RIGHT) == RFX_OK);
    tick((rfx_input_frame_t){0});
    CHECK(query_menu().render_resolution == RFX_RES_540P);
    CHECK(openreflux_ada_menu_pointer(3, RFX_POINTER_LEFT) == RFX_OK);
    tick((rfx_input_frame_t){0});
    CHECK(query_menu().render_resolution == RFX_RES_360P);
    CHECK(openreflux_ada_menu_pointer(4, RFX_POINTER_RESOLUTION_BASE + RFX_RES_NATIVE) == RFX_INVALID_ARGUMENT);
    CHECK(openreflux_ada_menu_pointer(3, RFX_POINTER_RESOLUTION_BASE + RFX_RES_216P + 1) == RFX_INVALID_ARGUMENT);
    const uint8_t direct_presets[] = {RFX_RES_NATIVE, RFX_RES_360P, RFX_RES_720P, RFX_RES_216P, RFX_RES_540P};
    for (unsigned i = 0; i < sizeof direct_presets; ++i) {
        CHECK(openreflux_ada_menu_pointer(3, RFX_POINTER_RESOLUTION_BASE + direct_presets[i]) == RFX_OK);
        tick((rfx_input_frame_t){0});
        CHECK(query_menu().render_resolution == direct_presets[i]);
    }
    CHECK(openreflux_ada_menu_pointer(4, RFX_POINTER_ACTIVATE) == RFX_OK);
    tick((rfx_input_frame_t){0});
    CHECK(query_menu().menu_page == RFX_MENU_AUDIO_VIDEO && query_menu().menu_cursor == 0);
    CHECK(openreflux_ada_menu_pointer(8, RFX_POINTER_ACTIVATE) == RFX_OK);
    tick((rfx_input_frame_t){0});
    rfx_host_settings_t hs = {0};
    CHECK(openreflux_ada_query_host_settings(&hs) == RFX_OK);
    CHECK(hs.room_reverb == 1);
    CHECK(openreflux_ada_menu_pointer(8, RFX_POINTER_ACTIVATE) == RFX_OK);
    tick((rfx_input_frame_t){0});
    CHECK(openreflux_ada_query_host_settings(&hs) == RFX_OK);
    CHECK(hs.room_reverb == 0);
    CHECK(openreflux_ada_menu_pointer(9, RFX_POINTER_ACTIVATE) == RFX_OK);
    tick((rfx_input_frame_t){0});
    CHECK(query_menu().menu_page == RFX_MENU_SETTINGS && query_menu().menu_cursor == 4);
    CHECK(openreflux_ada_menu_pointer(5, RFX_POINTER_ACTIVATE) == RFX_OK);
    tick((rfx_input_frame_t){0});
    CHECK(query_menu().menu_page == RFX_MENU_CLOSED && render.scene_mode == RFX_SCENE_TITLE);

    init(NULL, seed);
    press(RFX_BTN_CONFIRM, 0);
    check_location(LOC_BAR, RFX_SCENE_BAR3D);
    CHECK(query_hud().search_after_loss == 0);
    CHECK(openreflux_ada_menu_pointer(RFX_POINTER_NO_ROW, RFX_POINTER_BACK) == RFX_OK);
    tick((rfx_input_frame_t){0});
    CHECK(query_menu().menu_page == RFX_MENU_PAUSE);
    tick((rfx_input_frame_t){.move_x = 1.0f, .look_yaw_delta = 1.0f});
    CHECK(render.cam_pos[0] == 0 && render.cam_yaw_rad == 0);

    tick((rfx_input_frame_t){.move_y = 1.0f});
    press(RFX_BTN_CONFIRM, 0);
    CHECK(query_menu().menu_page == RFX_MENU_SETTINGS);
    tick((rfx_input_frame_t){.move_x = 1.0f});
    CHECK(query_menu().camera_speed == 2);
    tick((rfx_input_frame_t){.move_y = 1.0f});
    tick((rfx_input_frame_t){.move_x = 1.0f});
    CHECK(query_menu().walking_speed == 2);
    tick((rfx_input_frame_t){.move_y = 1.0f});
    press(RFX_BTN_CONFIRM, 0);
    CHECK(query_menu().invert_camera_y == 1);

    press(RFX_BTN_CANCEL, 0);
    CHECK(query_menu().menu_page == RFX_MENU_PAUSE);
    press(RFX_BTN_CANCEL, 0);
    CHECK(query_menu().menu_page == RFX_MENU_CLOSED);
    for (unsigned i = 0; i < 12; ++i)
        tick((rfx_input_frame_t){.move_x = 1.0f, .look_pitch_delta = 1.0f});
    CHECK(render.cam_pos[0] > 0.24f && render.cam_pitch_rad > 0.27f);

    interact_at(0.0f, 0.0f, PROMPT_STOOL, 0);
    CHECK(render.scene_mode == RFX_SCENE_TABLETOP);
    press(RFX_BTN_CANCEL, 0);
    const uint8_t phase = query_hud().match_phase;
    CHECK(query_menu().menu_page == RFX_MENU_PAUSE);
    for (unsigned i = 0; i < 90; ++i) tick((rfx_input_frame_t){0});
    CHECK(query_hud().match_phase == phase);
    press(RFX_BTN_CONFIRM, 0);
    CHECK(query_menu().menu_page == RFX_MENU_TRICKS);
    press(RFX_BTN_CONFIRM, 0);
    CHECK(query_menu().menu_page == RFX_MENU_TRICK_DETAIL);
    press(RFX_BTN_CANCEL, 0);
    CHECK(query_menu().menu_page == RFX_MENU_TRICKS && query_menu().menu_cursor == 0);
    tick((rfx_input_frame_t){.move_y = 1.0f});
    CHECK(query_menu().menu_cursor == 5);
    press(RFX_BTN_CONFIRM, 0);
    CHECK(query_menu().menu_page == RFX_MENU_TRICKS);
    press(RFX_BTN_CANCEL, 0);
    CHECK(query_menu().menu_page == RFX_MENU_PAUSE && query_hud().match_phase == phase);
    tick((rfx_input_frame_t){.move_y = -1.0f});
    tick((rfx_input_frame_t){0});
    tick((rfx_input_frame_t){.move_y = -1.0f});
    press(RFX_BTN_CONFIRM, 0);
    CHECK(query_menu().menu_page == RFX_MENU_QUIT);
    press(RFX_BTN_CONFIRM, 0);
    CHECK(query_menu().menu_page == RFX_MENU_PAUSE);
    CHECK(!(query_hud().ui_flags & RFX_UI_QUIT_REQUESTED));
    tick((rfx_input_frame_t){.move_y = 1.0f});
    tick((rfx_input_frame_t){0});
    tick((rfx_input_frame_t){.move_y = 1.0f});
    press(RFX_BTN_CONFIRM, 0);
    CHECK(query_menu().menu_page == RFX_MENU_RETURN_TO_TITLE);
    tick((rfx_input_frame_t){.move_y = 1.0f});
    press(RFX_BTN_CONFIRM, 0);
    CHECK(render.scene_mode == RFX_SCENE_TITLE);
    CHECK(query_hud().active_reel_id == 1 && query_hud().active_clip_id == 100);
    CHECK(query_menu().menu_page == RFX_MENU_CLOSED);
}

static void phase1(const char *path)
{
    for (unsigned trial = 0; trial < 256; ++trial) {
        prepare_fixture_seeded(seed + trial);
        init(save_blob, seed + trial);
        press(RFX_BTN_CONFIRM, 0);
        check_location(LOC_BAR, RFX_SCENE_BAR3D);
        check_mirror();
        play_to_match_end(true);
        if (render.player_intox >= render.player_max_intox + 10) {
            break;
        }
    }
    CHECK(query_hud().active_candles >= 1);
    CHECK(render.player_intox >= render.player_max_intox + 10);
    press(RFX_BTN_CONFIRM, 0);
    check_pending();
    CHECK(query_hud().active_candles == 0);
    CHECK(openreflux_ada_export_save(save_blob, sizeof save_blob) == RFX_OK);
    CHECK(query_hud().search_after_loss == 1);
    CHECK(save_blob[SAVE_ACTIVE + CORE_SEARCH_AFTER_LOSS] == 1);
    CHECK(save_blob[SAVE_STAIRS + CORE_SEARCH_AFTER_LOSS] == 1);
    CHECK(rfx_atomic_write_save(path, save_blob, sizeof save_blob));
}

static bool climb_stairs(bool already_unlocked)
{
    tick((rfx_input_frame_t){0});
    check_pending();
    rfx_hud_state_t hud = query_hud();
    CHECK(ending_unlocked(hud, RFX_ENDING_DARLING_DIED) == already_unlocked);
    CHECK(hud.selected_ending_id == 0);

    interact_at(2.5f, 1.0f, PROMPT_STAIRS, 0);
    check_location(LOC_RESTROOM, RFX_SCENE_RESTROOM3D);
    hud = query_hud();
    bool died = hud.selected_ending_id == RFX_ENDING_DARLING_DIED;
    CHECK(hud.selected_ending_id == 0 || died);
    CHECK(ending_unlocked(hud, RFX_ENDING_DARLING_DIED) == (already_unlocked || died));
    return died;
}

static void test_stairs(void)
{
    unsigned deaths = 0;
    for (unsigned trial = 0; trial < TRIALS; ++trial) {
        /* Slot 7 preserves unlocks. Reinitialize from the original locked
           save with a distinct Femme AI seed for each pre-unlock roll. */
        init(save_blob, seed + trial);
        if (climb_stairs(false) && ++deaths == 1) {
            CHECK(openreflux_ada_load_snapshot(LV1_SLOT) == RFX_OK);
            tick((rfx_input_frame_t){0});
            check_location(LOC_BAR, RFX_SCENE_BAR3D);
            rfx_hud_state_t hud = query_hud();
            CHECK(hud.story_level == 1 && hud.round_index == 0);
            CHECK(ending_unlocked(hud, RFX_ENDING_DARLING_DIED));
            CHECK(openreflux_ada_load_snapshot(STAIRS_SLOT) == RFX_OK);
            CHECK(openreflux_ada_export_save(unlocked_blob, sizeof unlocked_blob) == RFX_OK);
        }
    }
    CHECK(deaths >= 4600 && deaths <= 5400);

    init(unlocked_blob, seed + TRIALS);
    deaths = 0;
    for (unsigned trial = 0; trial < TRIALS; ++trial) {
        /* Restoring Slot 7 rewinds Bottles but leaves Femme AI advancing. */
        CHECK(openreflux_ada_load_snapshot(STAIRS_SLOT) == RFX_OK);
        deaths += climb_stairs(true);
    }
    CHECK(deaths >= 350 && deaths <= 650);
}

static void enter_room(void)
{
    interact_at(4.5f, 2.0f, PROMPT_ROOM_DOOR, 0);
    check_location(LOC_ROOM, RFX_SCENE_ROOM3D);
}

static void leave_room(void)
{
    interact_at(2.5f, 0.0f, PROMPT_ROOM_EXIT, 0);
    check_location(LOC_BAR, RFX_SCENE_BAR3D);
}

static void enter_restroom(void)
{
    interact_at(4.5f, -2.0f, PROMPT_RESTROOM_DOOR, 0);
    check_location(LOC_RESTROOM, RFX_SCENE_RESTROOM3D);
}

static void leave_restroom(void)
{
    interact_at(0.0f, -2.5f, PROMPT_BAR_RETURN, 0);
    check_location(LOC_BAR, RFX_SCENE_BAR3D);
}

static void check_triptych(uint8_t progress)
{
    rfx_hud_state_t hud = query_hud();
    CHECK(hud.triptych_progress == progress);
    CHECK(ending_unlocked(hud, RFX_ENDING_PANDORAS_BOX) == (progress == 3));
}

static void test_triptych(void)
{
    leave_restroom();
    check_triptych(0);
    enter_room();
    interact_at(-2.5f, 0.0f, PROMPT_PAINTING_1, 0);
    check_triptych(1);
    leave_room();
    interact_at(-4.0f, 3.5f, PROMPT_PAINTING_3, 0);
    check_triptych(0);
    enter_restroom();
    interact_at(0.0f, 2.5f, PROMPT_PAINTING_2, 0);
    check_triptych(0);

    leave_restroom();
    enter_room();
    interact_at(-2.5f, 0.0f, PROMPT_PAINTING_1, 0);
    check_triptych(1);
    leave_room();
    enter_restroom();
    interact_at(0.0f, 2.5f, PROMPT_PAINTING_2, 0);
    check_triptych(2);
    leave_restroom();
    interact_at(-4.0f, 3.5f, PROMPT_PAINTING_3, 0);
    check_triptych(3);
    CHECK(query_hud().selected_ending_id == RFX_ENDING_PANDORAS_BOX);
    press(RFX_BTN_CANCEL, 0);
    CHECK(query_hud().selected_ending_id == 0);
}

static void test_bunny_spots(void)
{
    CHECK(query_hud().bunny_spots_mask == 0);
    for (uint8_t spot = 0; spot < 8; ++spot) {
        interact_at(2.0f, 0.0f, PROMPT_BARFLIES, spot);
        unsigned expected = (1U << (spot + 1)) - 1;
        CHECK(query_hud().bunny_spots_mask == expected);
        if (spot == 2) {
            enter_restroom();
            CHECK(query_hud().bunny_spots_mask == expected);
            leave_restroom();
        }
        if (spot == 5) {
            enter_room();
            CHECK(query_hud().selected_ending_id == RFX_ENDING_LUSSURIA);
            press(RFX_BTN_CANCEL, 0);
            CHECK(query_hud().selected_ending_id == 0);
            CHECK(query_hud().bunny_spots_mask == expected);
            leave_room();
        }
        CHECK(query_hud().bunny_spots_mask == expected);
    }
    CHECK(query_hud().bunny_spots_mask == 0xff);
}

static void phase2(const char *path)
{
    size_t length = 0;
    CHECK(rfx_load_save_blob(path, save_blob, sizeof save_blob, &length));
    CHECK(length == 2560);
    init(save_blob, seed);
    tick((rfx_input_frame_t){0});
    check_pending();

    test_stairs();
    test_triptych();
    test_bunny_spots();

    CHECK(openreflux_ada_export_save(save_blob, sizeof save_blob) == RFX_OK);
    init(save_blob, seed);
    check_triptych(3);
    CHECK(ending_unlocked(query_hud(), RFX_ENDING_DARLING_DIED));
    CHECK(openreflux_ada_load_snapshot(STAIRS_SLOT) == RFX_OK);
    tick((rfx_input_frame_t){0});
    check_pending();
}

static bool run_child(char *phase, char *path)
{
#if defined(__APPLE__)
    char exe[PATH_MAX];
    uint32_t sz = sizeof exe;
    if (_NSGetExecutablePath(exe, &sz) != 0) return false;
    char *args[] = {exe, phase, path, NULL};
#else
    char *args[] = {"/proc/self/exe", phase, path, NULL};
#endif
    pid_t pid = fork();
    if (pid == 0) {
        execv(args[0], args);
        _Exit(127);
    }
    if (pid < 0) {
        return false;
    }

    int status;
    pid_t waited;
    do {
        waited = waitpid(pid, &status, 0);
    } while (waited < 0 && errno == EINTR);
    return waited == pid && WIFEXITED(status) && WEXITSTATUS(status) == 0;
}

static void run_both_phases(void)
{
    const char *tmpdir = getenv("TMPDIR");
    if (!tmpdir || !tmpdir[0])
        tmpdir = "/tmp";
    char directory[PATH_MAX];
    int n = snprintf(directory, sizeof directory, "%s/openreflux_gate4_XXXXXX", tmpdir);
    CHECK(n > 0 && (size_t)n < sizeof directory);
    CHECK((size_t)n <= PATH_MAX - sizeof "/save");
    CHECK(mkdtemp(directory) != NULL);

    char path[PATH_MAX];
    n = snprintf(path, sizeof path, "%s/save", directory);
    CHECK(n > 0 && (size_t)n < sizeof path);

    struct stat st;
    bool first_ok = run_child("--phase1", path);
    bool size_ok = stat(path, &st) == 0 && st.st_size == RFX_SAVE_BYTES;
    bool second_ok = first_ok && size_ok && run_child("--phase2", path);
    bool removed = unlink(path) == 0 || errno == ENOENT;
    bool dir_removed = rmdir(directory) == 0;

    CHECK(first_ok);
    CHECK(size_ok);
    CHECK(second_ok);
    CHECK(removed && dir_removed);
}

static void start_imported_bar(const rfx_mapped_file_t *pak)
{
    rfx_mmap_view_t view = {pak->data, pak->size};
    prepare_fixture();
    init(save_blob, seed);
    CHECK(openreflux_ada_mount_pak(&view) == RFX_OK);
    press(RFX_BTN_CANCEL, 0);
    press(RFX_BTN_CONFIRM, 0);
    check_location(LOC_BAR, RFX_SCENE_BAR3D);
}

static void test_imported_bar(const char *path)
{
    rfx_mapped_file_t pak;
    CHECK(rfx_mmap_open_ro(path, &pak));
    start_imported_bar(&pak);

    walk_at(2.0f, 0.0f);
    walk_at(2.0f, -3.0f);
    CHECK(render.cam_pos[2] > -1.1f && render.cam_pos[2] < -0.5f);
    walk_at(2.0f, 0.0f);
    interact_at(1.95f, -0.05f, PROMPT_BARFLIES, 0);
    CHECK(query_hud().ui_flags & RFX_UI_BAR_DIALOGUE);
    CHECK(render.active_video.reel_id == RFX_BAR_MOTION_REEL);
    press(RFX_BTN_CONFIRM, 0);
    CHECK(query_hud().ui_flags & RFX_UI_BAR_DIALOGUE);
    press(RFX_BTN_CANCEL, 0);
    CHECK(!(query_hud().ui_flags & RFX_UI_BAR_DIALOGUE));

    interact_at(-4.05f, 0.15f, PROMPT_RESTROOM_DOOR, 0);
    check_location(LOC_RESTROOM, RFX_SCENE_RESTROOM3D);
    leave_restroom();
    walk_at(5.55f, -0.05f);
    interact_at(5.55f, -1.05f, PROMPT_ROOM_DOOR, 0);
    check_location(LOC_ROOM, RFX_SCENE_ROOM3D);
    leave_room();

    rfx_mmap_close(&pak);
}

static void watch_painting(unsigned clip, unsigned first, unsigned last)
{
    CHECK(render.scene_mode == RFX_SCENE_PAINTING);
    CHECK(render.active_video.reel_id == RFX_PAINTING_REEL && query_hud().active_clip_id == clip);
    CHECK(query_hud().audio_stem_id == 0x50010u && render.drunk_shader_pct == 0.0f);
    const float x = render.cam_pos[0], z = render.cam_pos[2];
    for (unsigned i = 0; i < 30; ++i) tick((rfx_input_frame_t){.move_x = 1.0f, .move_y = 1.0f});
    CHECK(render.cam_pos[0] == x && render.cam_pos[2] == z);
    for (unsigned line = first; line <= last; ++line) {
        CHECK(render.scene_mode == RFX_SCENE_PAINTING && query_hud().ui_cursor == line);
        CHECK(query_hud().active_clip_id == clip);
        press(RFX_BTN_CONFIRM, 0);
    }
    CHECK(render.scene_mode != RFX_SCENE_PAINTING);
}

static void test_painting_scenes(const char *path, const char *checkpoint)
{
    rfx_mapped_file_t pak;
    CHECK(rfx_mmap_open_ro(path, &pak));
    const rfx_mmap_view_t view = {pak.data, pak.size};
    prepare_fixture();
    save_blob[SAVE_ACTIVE + CORE_HAS_LOST] = 1;
    save_blob[SAVE_ACTIVE + CORE_SEARCH_AFTER_LOSS] = 1;
    refresh_save_crc(save_blob);
    init(save_blob, seed);
    CHECK(openreflux_ada_mount_pak(&view) == RFX_OK);
    press(RFX_BTN_CANCEL, 0);
    press(RFX_BTN_CONFIRM, 0);
    check_location(LOC_BAR, RFX_SCENE_BAR3D);

    walk_at(5.55f, -.05f);
    interact_at(5.55f, -1.05f, PROMPT_ROOM_DOOR, 0);
    check_location(LOC_ROOM, RFX_SCENE_ROOM3D);
    interact_at(-2.5f, 0.f, PROMPT_PAINTING_1, 0);
    watch_painting(1,1,9);
    check_triptych(1);
    check_location(LOC_ROOM, RFX_SCENE_ROOM3D);

    leave_room();
    interact_at(-4.05f, .15f, PROMPT_RESTROOM_DOOR, 0);
    check_location(LOC_RESTROOM, RFX_SCENE_RESTROOM3D);
    interact_at(0.f, 2.5f, PROMPT_PAINTING_2, 0);
    watch_painting(2,10,19);
    check_triptych(2);
    check_location(LOC_RESTROOM, RFX_SCENE_RESTROOM3D);

    leave_restroom();
    if (checkpoint) {
        CHECK(openreflux_ada_export_save(save_blob, sizeof save_blob) == RFX_OK);
        CHECK(rfx_atomic_create_save(checkpoint, save_blob, sizeof save_blob));
    }
    interact_at(2.55f, -.65f, PROMPT_PAINTING_3, 0);
    watch_painting(3,20,26);
    check_triptych(3);
    check_location(LOC_BAR, RFX_SCENE_BAR3D);
    CHECK(query_hud().selected_ending_id == RFX_ENDING_PANDORAS_BOX);
    rfx_mmap_close(&pak);
    puts("All three painting stories played their local movies, captions and music before the triptych ending.");
}

static void test_bar_walk_clock(const char *path)
{
    rfx_mapped_file_t pak;
    CHECK(rfx_mmap_open_ro(path, &pak));
    const rfx_input_frame_t walk = {.move_x = 1.0f};
    const rfx_input_frame_t forward = {.move_y = -1.0f};
    float reference;
    start_imported_bar(&pak);
    CHECK(openreflux_ada_tick_frame(&walk, &render, NAN) == RFX_INVALID_ARGUMENT);
    CHECK(openreflux_ada_tick_frame(&walk, &render, 0.11f) == RFX_INVALID_ARGUMENT);
    CHECK(openreflux_ada_tick_frame(&walk, &render, 0.0f) == RFX_OK);
    CHECK(render.cam_pos[0] == 0.0f);
    for (unsigned i = 0; i < 60; ++i)
        tick(walk);
    reference = render.cam_pos[0];
    CHECK(fabsf(reference - 2.80f) < 0.02f);

    start_imported_bar(&pak);
    for (unsigned i = 0; i < 15; ++i)
        CHECK(openreflux_ada_tick_frame(&walk, &render, 1.0f / 15.0f) == RFX_OK);
    CHECK(fabsf(render.cam_pos[0] - reference) < 0.02f);

    walk_at(2.0f, 0.0f);
    for (unsigned i = 0; i < 12; ++i)
        CHECK(openreflux_ada_tick_frame(&forward, &render, 0.1f) == RFX_OK);
    CHECK(render.cam_pos[2] > -1.1f && render.cam_pos[2] < -0.5f);
    printf("Imported bar: %.2f m in one second at 60 and 15 rendered frames, counter collision passed\n", reference);
    rfx_mmap_close(&pak);
}

enum {
    SAVED_DRAW = SAVE_ACTIVE + 86,
    SAVED_DRAW_BYTES = 170,
    SAVED_DRAW_COUNT = 3,
    SAVED_DRAW_BOOSTS = 4,
    SAVED_DRAW_MARKER = 5,
    SAVED_DRAW_FIRST = 14,
    SAVED_DRAW_ROW_BYTES = 52
};

static void check_first_win_offers(void)
{
    rfx_search_offer_ui_t offer;
    CHECK(openreflux_ada_query_search_offer(&offer) == RFX_OK);
    CHECK(offer.enabled && offer.available == 7);
    CHECK(save_blob[SAVED_DRAW + SAVED_DRAW_COUNT] == 3);
    unsigned seen = 0;
    for (unsigned spot = 0; spot < 3; ++spot) {
        const uint8_t *row = save_blob + SAVED_DRAW + SAVED_DRAW_FIRST + spot * SAVED_DRAW_ROW_BYTES;
        unsigned drink = row[1];
        CHECK(row[0] == spot + 1 && row[2] == 50 && row[3] == 0);
        // The installed first-win pool gates Lust and Envy behind later conditions.
        CHECK(drink <= 6 && drink != 2 && drink != 5 && !(seen & (1u << drink)));
        seen |= 1u << drink;
    }
}

static void test_first_win_transition(const char *path, bool draw, const char *checkpoint)
{
    rfx_mapped_file_t pak;
    CHECK(rfx_mmap_open_ro(path, &pak));
    const rfx_mmap_view_t view = {pak.data, pak.size};
    init(NULL, seed);
    if (draw) CHECK(openreflux_ada_mount_pak(&view) == RFX_OK);
    CHECK(openreflux_ada_export_save(save_blob, sizeof save_blob) == RFX_OK);

    for (unsigned trial = 0; trial < 32; ++trial) {
        init(save_blob, seed + trial);
        CHECK(openreflux_ada_mount_pak(&view) == RFX_OK);
        press(RFX_BTN_CANCEL, 0);
        press(RFX_BTN_CONFIRM, 0);
        check_location(LOC_BAR, RFX_SCENE_BAR3D);
        tick((rfx_input_frame_t){0});
        play_to_match_end(false);
        rfx_hud_state_t hud = query_hud();
        if (hud.match_outcome == OUTCOME_WIN || hud.match_outcome == OUTCOME_OVERKILL_WIN)
            break;
    }

    rfx_hud_state_t hud = query_hud();
    CHECK(hud.match_outcome == OUTCOME_WIN || hud.match_outcome == OUTCOME_OVERKILL_WIN);
    for (unsigned step = 0; step < 3000 && query_hud().first_win_line != 7; ++step) {
        hud = query_hud();
        if (!hud.victory_wait && (step % 2 == 0)) tick((rfx_input_frame_t){.buttons_pressed = RFX_BTN_CONFIRM});
        else tick((rfx_input_frame_t){0});
    }
    CHECK(query_hud().first_win_line == 7 && render.scene_mode == RFX_SCENE_TABLETOP);
    CHECK(!query_hud().victory_wait);
    press(RFX_BTN_CONFIRM, 0);
    CHECK(render.scene_mode == RFX_SCENE_TABLETOP && query_hud().victory_wait);
    for (unsigned i = 0; i < 59; ++i) {
        tick((rfx_input_frame_t){0});
        CHECK(render.scene_mode == RFX_SCENE_TABLETOP && query_hud().first_win_line == 7);
    }

    tick((rfx_input_frame_t){0});
    CHECK(render.scene_mode == RFX_SCENE_BAR3D && render.scene_blackout == 255);
    CHECK(query_menu().menu_page == RFX_MENU_PROGRESS);
    for (unsigned i = 0; i < 90; ++i) {
        tick((rfx_input_frame_t){.move_x = 1.0f});
        CHECK(render.scene_blackout == 255 && query_hud().first_win_line == 0);
    }
    press(RFX_BTN_CONFIRM, 0);
    CHECK(query_menu().menu_page == RFX_MENU_CLOSED && render.scene_blackout == 255);

    const float start = render.cam_pos[0];
    const rfx_input_frame_t walk = {.move_x = 1.0f};
    CHECK(query_hud().audio_stem_id == 0);
    for (unsigned i = 0; i < 60; ++i) {
        tick(walk);
        CHECK(render.cam_pos[0] == start && render.scene_blackout == 255 &&
              query_hud().first_win_line == 0 && query_hud().reaction_voice_id != 152);
    }
    for (unsigned i = 1; i <= 30; ++i) {
        tick(walk);
        CHECK(render.cam_pos[0] > start && render.scene_blackout == 255u * (30u - i) / 30u);
        CHECK(query_hud().first_win_line == 0);
    }
    tick((rfx_input_frame_t){0});
    CHECK(query_hud().first_win_line == 8 && query_hud().reaction_voice_id == 152);
    press(RFX_BTN_CANCEL, 0);
    CHECK(query_menu().menu_page == RFX_MENU_PAUSE);
    for (unsigned i = 0; i < 150; ++i) tick((rfx_input_frame_t){0});
    CHECK(query_hud().first_win_line == 8);
    press(RFX_BTN_CANCEL, 0);
    unsigned voices = 0;
    for (unsigned i = 0; i < 900 && query_hud().first_win_line; ++i) {
        tick((rfx_input_frame_t){0});
        voices += query_hud().reaction_voice_id == 152;
    }
    CHECK(query_hud().first_win_line == 0 && voices == 0);

    CHECK(openreflux_ada_export_save(save_blob, sizeof save_blob) == RFX_OK);
    uint8_t saved_draw[SAVED_DRAW_BYTES];
    if (draw) {
        check_first_win_offers();
        memcpy(saved_draw, save_blob + SAVED_DRAW, sizeof saved_draw);
        if (checkpoint) CHECK(rfx_atomic_create_save(checkpoint, save_blob, sizeof save_blob));
    }
    init(save_blob, seed + 1000);
    CHECK(openreflux_ada_mount_pak(&view) == RFX_OK);
    press(RFX_BTN_CANCEL, 0);
    press(RFX_BTN_CONFIRM, 0);
    CHECK(render.scene_mode == RFX_SCENE_BAR3D && render.scene_blackout == 0);
    CHECK(query_menu().menu_page == RFX_MENU_CLOSED && query_hud().first_win_line == 0);
    if (draw) {
        CHECK(openreflux_ada_export_save(save_blob, sizeof save_blob) == RFX_OK);
        check_first_win_offers();
        CHECK(memcmp(saved_draw, save_blob + SAVED_DRAW, sizeof saved_draw) == 0);
        puts("Native first-win search drew three distinct eligible drinks and preserved them on reload.");
    }
    rfx_mmap_close(&pak);
    puts("First-victory waits, dark summary, movement unlock, outro voice, pause and reload passed.");
}

static void check_ranked_offers(const uint8_t *saved_draw, unsigned rank, bool room_tip)
{
    const unsigned cards[] = {4, 10, 0, 11, 3, 6, 5};
    rfx_search_offer_ui_t offer;
    CHECK(openreflux_ada_query_search_offer(&offer) == RFX_OK);
    CHECK(offer.enabled && offer.available == 7);
    CHECK(saved_draw[SAVED_DRAW_COUNT] == 3 && saved_draw[SAVED_DRAW_MARKER] == (rank == 5 ? 3 : 2));
    unsigned seen = 0;
    for (unsigned spot = 0; spot < 3; ++spot) {
        const uint8_t *row = saved_draw + SAVED_DRAW_FIRST + spot * SAVED_DRAW_ROW_BYTES;
        unsigned drink = row[1] % 8;
        unsigned price_and_card = row[2] + 256u * row[3];
        const unsigned expected_rank = room_tip && spot == 0 ? 1 : rank;
        CHECK(row[0] == spot + 1 && row[1] / 8u + 1u == expected_rank);
        CHECK(drink < sizeof cards / sizeof cards[0] && !(seen & (1u << drink)));
        CHECK((drink == 2) == (expected_rank == 1));
        CHECK(price_and_card % 1024 == 50 &&
              price_and_card / 1024 == (expected_rank == 2 ? cards[drink] : 0));
        seen |= 1u << drink;
    }
}

static void finish_after_match(void)
{
    for (unsigned step = 0; step < 3000 && (render.scene_mode == RFX_SCENE_TABLETOP ||
                                            query_menu().menu_page != RFX_MENU_CLOSED); ++step) {
        tick((rfx_input_frame_t){.buttons_pressed = step % 2 == 0 ? RFX_BTN_CONFIRM : 0});
    }
    CHECK(render.scene_mode != RFX_SCENE_TABLETOP && query_menu().menu_page == RFX_MENU_CLOSED);
}

static void resume_key_fixture(const rfx_mmap_view_t *view, uint64_t trial_seed)
{
    init(save_blob, trial_seed);
    CHECK(openreflux_ada_mount_pak(view) == RFX_OK);
    press(RFX_BTN_CANCEL, 0);
    press(RFX_BTN_CONFIRM, 0);
    check_location(LOC_BAR, RFX_SCENE_BAR3D);
    tick((rfx_input_frame_t){0});
}

static void watch_key_prayer(unsigned key, rfx_search_offer_ui_t *offer, bool reveal)
{
    unsigned prayer = 0, sound = 0;
    while (offer->acquisition == RFX_SOUL_PRAYING && prayer++ < 620) {
        CHECK(render.active_video.reel_id == RFX_SOUL_REEL && query_hud().active_clip_id == key + 1);
        CHECK(render.active_video.playback_rate_q4 == 16 && offer->key == key);
        if (offer->sound_events & (1u << (key + 1))) {
            CHECK(prayer == 16);
            ++sound;
        }
        tick((rfx_input_frame_t){0});
        CHECK(openreflux_ada_query_search_offer(offer) == RFX_OK);
    }
    CHECK(offer->acquisition == RFX_SOUL_READY && prayer > 350 && sound == 1);
    press(RFX_BTN_CONFIRM, 0);
    CHECK(openreflux_ada_query_search_offer(offer) == RFX_OK);
    unsigned drink = 0, sip = 0;
    while (offer->acquisition == RFX_SOUL_DRINKING && drink++ < 240) {
        if (query_hud().sfx_event_mask & RFX_SFX_DRINK) ++sip;
        tick((rfx_input_frame_t){0});
        CHECK(openreflux_ada_query_search_offer(offer) == RFX_OK);
    }
    CHECK(drink == 104 && sip == 1);
    if (reveal) {
        unsigned wait = 0, lead = 0;
        while (offer->acquisition == RFX_SOUL_KEY_GAP && wait++ < 160) {
            if (offer->sound_events & 32) ++lead;
            tick((rfx_input_frame_t){0});
            CHECK(openreflux_ada_query_search_offer(offer) == RFX_OK);
        }
        CHECK(wait == 75 && lead == 1 && offer->acquisition == RFX_SOUL_KEY_REVEAL);
        unsigned picture = 0, start_sound = 0;
        while (offer->price < 255 && picture++ < 250) {
            CHECK(offer->acquisition == RFX_SOUL_KEY_REVEAL && offer->key == key);
            CHECK(render.active_video.reel_id == RFX_SOUL_REEL && query_hud().active_clip_id == 4);
            if (offer->sound_events & 64) ++start_sound;
            tick((rfx_input_frame_t){0});
            CHECK(openreflux_ada_query_search_offer(offer) == RFX_OK);
        }
        CHECK(picture == 198 && start_sound == 1 && offer->price == 255);
        press(RFX_BTN_CONFIRM, 0);
        CHECK(openreflux_ada_query_search_offer(offer) == RFX_OK);
    }
    CHECK((offer->sound_events & 16) != 0);
}

static unsigned watch_key_fade(unsigned expected_black)
{
    unsigned elapsed = 0, full_black = 0;
    while (render.scene_blackout && elapsed < 180) {
        full_black += render.scene_blackout == 255;
        CHECK(query_hud().ui_cursor == 0);
        tick((rfx_input_frame_t){0});
        ++elapsed;
    }
    CHECK(!elapsed || full_black == expected_black);
    return elapsed;
}

static uint8_t watch_key_dialogue(unsigned chapter, unsigned selection, bool expect_entry)
{
    rfx_key_dialogue_choice_t choices;
    uint8_t lines[8] = {0};
    unsigned shown = 0;
    bool chosen = false;
    press(RFX_BTN_CONFIRM, 0);
    const unsigned entry = watch_key_fade(31);
    if (expect_entry) {
        CHECK(entry == 89);
        CHECK(fabsf(render.cam_pos[0]) < .001f && fabsf(render.cam_pos[2]) < .001f);
        CHECK(fabsf(render.cam_yaw_rad) < .001f && fabsf(render.cam_pitch_rad) < .001f);
    }
    bool revealed = false, closed = false;
    for (unsigned step = 0; step < 15; ++step) {
        const rfx_hud_state_t hud = query_hud();
        if (!(hud.ui_flags & RFX_UI_BAR_DIALOGUE)) break;
        CHECK(openreflux_ada_query_key_choice(&choices) == RFX_OK);
        if (choices.first) {
            CHECK(!chosen && choices.first != choices.second && choices.selected == 0);
            CHECK(shown == (chapter == 1 ? 5 : 2));
            if (selection) {
                tick((rfx_input_frame_t){.move_y = 1.f});
                CHECK(openreflux_ada_query_key_choice(&choices) == RFX_OK && choices.selected == 1);
            }
            chosen = true;
        } else {
            CHECK(hud.ui_cursor && shown < sizeof lines);
            lines[shown++] = hud.ui_cursor;
        }
        press(RFX_BTN_CONFIRM, 0);
        if (render.scene_blackout) {
            if (shown == 1) {
                CHECK(watch_key_fade(31) == 89);
                revealed = true;
            } else {
                CHECK(watch_key_fade(1) == 59);
                closed = true;
            }
        }
    }
    CHECK(chosen && shown == (chapter == 1 ? 6 : 4));
    if (expect_entry) CHECK(revealed && closed);
    CHECK(!(query_hud().ui_flags & RFX_UI_BAR_DIALOGUE));
    return lines[shown - 1];
}

static void test_wall_keys(const char *pack_path, const char *first_win_path, const char *checkpoint,
                           bool prayers, bool reveal, bool expect_entry, unsigned dialogue_choice, uint8_t replies[2])
{
    rfx_mapped_file_t pak;
    size_t bytes = 0;
    CHECK(rfx_mmap_open_ro(pack_path, &pak));
    const rfx_mmap_view_t view = {pak.data, pak.size};
    CHECK(rfx_load_save_blob(first_win_path, save_blob, sizeof save_blob, &bytes));
    CHECK(bytes == sizeof save_blob);
    memset(save_blob + SAVED_DRAW, 0, SAVED_DRAW_BYTES);

    for (unsigned chapter = 1; chapter <= 2; ++chapter) {
        save_blob[SAVE_ACTIVE + CORE_STORY_STAGE] = (uint8_t)chapter;
        save_blob[SAVE_ACTIVE + CORE_ROUND_INDEX] = 2;
        if (chapter == 2) save_blob[SAVE_PLAYER_LEVEL] = 15;
        refresh_save_crc(save_blob);
        for (unsigned trial = 0; trial < 64; ++trial) {
            resume_key_fixture(&view, seed + trial);
            play_to_match_end(false);
            rfx_hud_state_t hud = query_hud();
            if (hud.match_outcome == OUTCOME_WIN || hud.match_outcome == OUTCOME_OVERKILL_WIN) break;
        }
        const unsigned chapter_mask = 1u << (chapter - 1);
        rfx_hud_state_t hud = query_hud();
        CHECK(hud.match_outcome == OUTCOME_WIN || hud.match_outcome == OUTCOME_OVERKILL_WIN);
        finish_after_match();
        check_location(LOC_BAR, RFX_SCENE_BAR3D);
        hud = query_hud();
        CHECK(hud.story_level == chapter && hud.round_index == 3 && (hud.key_flags & chapter_mask) == 0);
        const int coins = render.coins;
        const unsigned hand = hud.active_hand_capacity;
        if (checkpoint && chapter == 1) {
            CHECK(openreflux_ada_export_save(unlocked_blob, sizeof unlocked_blob) == RFX_OK);
            CHECK(rfx_atomic_create_save(checkpoint, unlocked_blob, sizeof unlocked_blob));
        }

        interact_at(-.05f, .65f, PROMPT_WALL_MIRROR, 0);
        CHECK(query_menu().menu_page == RFX_MENU_SEARCH_OFFER);
        rfx_search_offer_ui_t offer;
        CHECK(openreflux_ada_query_search_offer(&offer) == RFX_OK);
        CHECK(offer.key == chapter && offer.price == 0);
        press(RFX_BTN_CANCEL, 0);
        CHECK(query_menu().menu_page == RFX_MENU_CLOSED && (query_hud().key_flags & chapter_mask) == 0);
        interact_at(-.05f, .65f, PROMPT_WALL_MIRROR, 0);
        CHECK(query_menu().menu_page == RFX_MENU_SEARCH_OFFER);
        CHECK(openreflux_ada_menu_pointer(0, RFX_POINTER_ACTIVATE) == RFX_OK);
        tick((rfx_input_frame_t){0});
        CHECK(openreflux_ada_query_search_offer(&offer) == RFX_OK);
        if (prayers) watch_key_prayer(chapter, &offer, reveal);
        CHECK(offer.acquisition == RFX_SOUL_RESULT && offer.key == chapter && render.coins == coins);
        CHECK(query_hud().active_hand_capacity == (hand < RFX_MAX_HAND_CARDS ? hand + 1 : hand));
        if (replies) replies[chapter - 1] = watch_key_dialogue(chapter, dialogue_choice, expect_entry);
        CHECK(openreflux_ada_export_save(save_blob, sizeof save_blob) == RFX_OK);

        resume_key_fixture(&view, seed + 100);
        CHECK(query_hud().key_flags == (chapter == 1 ? 1 : 3) && render.coins == coins);
        interact_at(0.f, 0.f, PROMPT_STOOL, 0);
        CHECK(render.scene_mode == RFX_SCENE_TABLETOP && query_hud().story_level == chapter + 1);
        CHECK(query_hud().round_index == 0 && query_hud().key_flags == (chapter == 1 ? 1 : 0));
        CHECK(openreflux_ada_export_save(save_blob, sizeof save_blob) == RFX_OK);
    }
    rfx_mmap_close(&pak);
    puts("Silver and Gold appeared at the wall mirror after three wins, persisted, and unlocked the next chapters.");
    if (prayers) puts("Both authored prayer clips and sound delays played before the drinking sequence.");
    if (reveal) puts("Both key presentations reached their authored reveal frame and sound before claiming.");
}

enum { BOOST_LINEUPS = 26 };

static void read_boost_lineups(const rfx_mmap_view_t *view, const uint8_t *fixture,
                               uint8_t draws[BOOST_LINEUPS][RFX_MAX_TRAY_SLOTS])
{
    init(fixture, seed + 1001);
    CHECK(openreflux_ada_mount_pak(view) == RFX_OK);
    press(RFX_BTN_CANCEL, 0);
    press(RFX_BTN_CONFIRM, 0);
    tick((rfx_input_frame_t){0});
    interact_at(0.0f, 0.0f, PROMPT_STOOL, 0);
    for (unsigned i = 0; i < BOOST_LINEUPS; ++i) {
        const rfx_hud_state_t hud = query_hud();
        CHECK(hud.match_phase == RFX_PHASE_LINEUP_AND_CHANGE);
        memcpy(draws[i], hud.tray_drink_ids, sizeof draws[i]);
        press(RFX_BTN_CHANGE, 0);
    }
}

static void test_rank_five_purchase(const rfx_mmap_view_t *view, const uint8_t *saved_draw)
{
    const unsigned drink = saved_draw[SAVED_DRAW_FIRST + 1] % 8;
    const unsigned boost = 1u << drink, soul_bit = 5 * drink + 4;
    const int initial_coins = render.coins;
    rfx_search_offer_ui_t offer = {0};

    walk_at(-2.85f, -.15f);
    const float dx = -2.8325f - render.cam_pos[0], dz = -1.00069f - render.cam_pos[2];
    const float yaw = atan2f(-dx, -dz), pitch = atan2f(.2f, hypotf(dx, dz));
    for (unsigned step = 0; step < 60 && offer.focus != 1; ++step) {
        tick((rfx_input_frame_t){.look_yaw_delta = remainderf(render.cam_yaw_rad - yaw, 6.283185307f) * 60.f,
                                 .look_pitch_delta = (render.cam_pitch_rad - pitch) * 60.f});
        CHECK(openreflux_ada_query_search_offer(&offer) == RFX_OK);
    }
    CHECK(offer.focus == 1 && offer.rank == 5 && offer.drink == drink && offer.price == 50);
    press(RFX_BTN_INTERACT, 0);
    CHECK(query_menu().menu_page == RFX_MENU_SEARCH_OFFER);
    CHECK(openreflux_ada_menu_pointer(0, RFX_POINTER_ACTIVATE) == RFX_OK);
    tick((rfx_input_frame_t){0});
    CHECK(query_menu().menu_page == RFX_MENU_CLOSED && render.coins == initial_coins - 50);
    CHECK(openreflux_ada_query_search_offer(&offer) == RFX_OK);
    CHECK(offer.available == 6);
    CHECK(openreflux_ada_export_save(save_blob, sizeof save_blob) == RFX_OK);
    CHECK(save_blob[SAVED_DRAW + SAVED_DRAW_BOOSTS] == boost);
    CHECK((save_blob[SAVE_SOULS + soul_bit / 8] & (1u << (soul_bit % 8))) == 0);

    uint8_t boosted[BOOST_LINEUPS][RFX_MAX_TRAY_SLOTS], control[BOOST_LINEUPS][RFX_MAX_TRAY_SLOTS];
    memcpy(unlocked_blob, save_blob, sizeof unlocked_blob);
    unlocked_blob[SAVED_DRAW + SAVED_DRAW_BOOSTS] = 0;
    refresh_save_crc(unlocked_blob);
    read_boost_lineups(view, save_blob, boosted);
    read_boost_lineups(view, unlocked_blob, control);
    CHECK(memcmp(boosted, control, sizeof boosted) != 0);

    init(save_blob, seed + 1001);
    CHECK(openreflux_ada_mount_pak(view) == RFX_OK);
    press(RFX_BTN_CANCEL, 0);
    press(RFX_BTN_CONFIRM, 0);
    check_location(LOC_BAR, RFX_SCENE_BAR3D);
    CHECK(openreflux_ada_query_search_offer(&offer) == RFX_OK);
    CHECK(offer.available == 6 && render.coins == initial_coins - 50);
    tick((rfx_input_frame_t){0});
    play_to_match_end(false);
    finish_after_match();
    CHECK(openreflux_ada_export_save(save_blob, sizeof save_blob) == RFX_OK);
    CHECK(save_blob[SAVED_DRAW + SAVED_DRAW_BOOSTS] == 0);
    CHECK((save_blob[SAVE_SOULS + soul_bit / 8] & (1u << (soul_bit % 8))) == 0);
    puts("A rank V purchase changed bottle draws at the same seed and expired after the next duel.");
}

static void earn_room_tip(void)
{
    prepare_fixture();
    init(save_blob, seed);
    press(RFX_BTN_CONFIRM, 0);
    check_location(LOC_BAR, RFX_SCENE_BAR3D);
    enter_room();
    CHECK(openreflux_ada_export_save(save_blob, sizeof save_blob) == RFX_OK);
    CHECK(save_blob[SAVE_VERSION] == 4 && save_blob[SAVE_LUST_TIP] == 1);

    /* A save from before the tip flag can already record the room visit. */
    save_blob[SAVE_VERSION] = 3;
    save_blob[SAVE_LUST_TIP] = 0;
    refresh_save_crc(save_blob);
    init(save_blob, seed + 100);
    press(RFX_BTN_CONFIRM, 0);
    check_location(LOC_ROOM, RFX_SCENE_ROOM3D);
    CHECK(openreflux_ada_load_snapshot(LV1_SLOT) == RFX_OK);
    tick((rfx_input_frame_t){0});
    check_location(LOC_BAR, RFX_SCENE_BAR3D);
    CHECK(openreflux_ada_export_save(save_blob, sizeof save_blob) == RFX_OK);
    CHECK(save_blob[SAVE_VERSION] == 4 && save_blob[SAVE_LUST_TIP] == 1);
}

static void test_ranked_offers(const char *pack_path, const char *first_win_path, const char *checkpoint,
                              unsigned rank, bool room_tip)
{
    rfx_mapped_file_t pak;
    size_t bytes = 0;
    CHECK(rfx_mmap_open_ro(pack_path, &pak));
    const rfx_mmap_view_t view = {pak.data, pak.size};
    CHECK(rfx_load_save_blob(first_win_path, unlocked_blob, sizeof unlocked_blob, &bytes));
    CHECK(bytes == sizeof unlocked_blob && unlocked_blob[SAVE_VERSION] == 1);
    if (room_tip) {
        earn_room_tip();
        unlocked_blob[SAVE_VERSION] = save_blob[SAVE_VERSION];
        unlocked_blob[SAVE_LUST_TIP] = save_blob[SAVE_LUST_TIP];
    }
    /* Start from an actual first victory with the offer prerequisites seeded. */
    for (unsigned drink = 0; drink < 7; ++drink) {
        if (drink == 2) continue;
        for (unsigned tier = 1; tier < rank; ++tier) {
            const unsigned bit = 5 * drink + tier - 1;
            unlocked_blob[SAVE_SOULS + bit / 8] |= 1u << (bit % 8);
            unlocked_blob[SAVE_ACTIVE + 70 + bit / 8] |= 1u << (bit % 8);
        }
    }
    unlocked_blob[SAVE_COINS] = 450 % 256;
    unlocked_blob[SAVE_COINS + 1] = 450 / 256;
    memset(unlocked_blob + SAVED_DRAW, 0, SAVED_DRAW_BYTES);
    memcpy(save_blob, unlocked_blob, sizeof save_blob);
    refresh_save_crc(save_blob);

    for (unsigned trial = 0; trial < 32; ++trial) {
        init(save_blob, seed + trial);
        CHECK(openreflux_ada_mount_pak(&view) == RFX_OK);
        press(RFX_BTN_CANCEL, 0);
        press(RFX_BTN_CONFIRM, 0);
        check_location(LOC_BAR, RFX_SCENE_BAR3D);
        CHECK(query_hud().round_index == 1);
        tick((rfx_input_frame_t){0});
        play_to_match_end(false);
        rfx_hud_state_t hud = query_hud();
        if (hud.match_outcome == OUTCOME_WIN || hud.match_outcome == OUTCOME_OVERKILL_WIN)
            break;
    }
    rfx_hud_state_t hud = query_hud();
    CHECK(hud.match_outcome == OUTCOME_WIN || hud.match_outcome == OUTCOME_OVERKILL_WIN);
    finish_after_match();
    check_location(LOC_BAR, RFX_SCENE_BAR3D);
    CHECK(query_hud().round_index == 2 && query_menu().menu_page == RFX_MENU_CLOSED);
    CHECK(openreflux_ada_export_save(save_blob, sizeof save_blob) == RFX_OK);
    CHECK(save_blob[SAVE_VERSION] == (room_tip ? 4 : rank == 5 ? 3 : 2) && save_blob[SAVE_VERSION + 1] == 0);
    uint8_t saved_draw[SAVED_DRAW_BYTES];
    memcpy(saved_draw, save_blob + SAVED_DRAW, sizeof saved_draw);
    check_ranked_offers(saved_draw, rank, room_tip);
    CHECK(rfx_atomic_create_save(checkpoint, save_blob, sizeof save_blob));

    init(save_blob, seed + 1000);
    CHECK(openreflux_ada_mount_pak(&view) == RFX_OK);
    press(RFX_BTN_CANCEL, 0);
    press(RFX_BTN_CONFIRM, 0);
    check_location(LOC_BAR, RFX_SCENE_BAR3D);
    CHECK(openreflux_ada_export_save(save_blob, sizeof save_blob) == RFX_OK);
    check_ranked_offers(save_blob + SAVED_DRAW, rank, room_tip);
    CHECK(memcmp(saved_draw, save_blob + SAVED_DRAW, sizeof saved_draw) == 0);
    if (room_tip) {
        CHECK(save_blob[SAVE_LUST_TIP] == 1);
        puts("The persisted room tip unlocked Lust I in the normal victory draw.");
    } else {
        printf("A second victory drew three distinct rank %u offers and preserved them on reload.\n", rank);
        if (rank == 5) test_rank_five_purchase(&view, saved_draw);
    }
    rfx_mmap_close(&pak);
}

int main(int argc, char **argv)
{
    if (argc == 1) {
        openreflux_init();
        check_pause_menu();
        check_controller_card();
        run_both_phases();
    } else {
        const bool room_tip = strcmp(argv[1], "--room-tip-offers") == 0;
        const bool rank_five = strcmp(argv[1], "--rank-five-offers") == 0;
        const bool ranked_offers = strcmp(argv[1], "--ranked-offers") == 0;
        const bool entry = strcmp(argv[1], "--key-entry") == 0;
        const bool dialogue = entry || strcmp(argv[1], "--key-dialogue") == 0;
        const bool reveal = dialogue || strcmp(argv[1], "--key-reveals") == 0;
        const bool prayers = reveal || strcmp(argv[1], "--key-prayers") == 0;
        const bool wall_keys = prayers || strcmp(argv[1], "--wall-keys") == 0;
        CHECK(argc == 3 || (argc == 4 && (strcmp(argv[1], "--first-win-offers") == 0 ||
                                        strcmp(argv[1], "--painting-scenes") == 0)) ||
              (argc == 4 && wall_keys) || (argc == 5 && (room_tip || rank_five || ranked_offers || wall_keys)));
        openreflux_init();
        if (strcmp(argv[1], "--bar-layout") == 0) {
            test_imported_bar(argv[2]);
        } else if (strcmp(argv[1], "--painting-scenes") == 0) {
            test_painting_scenes(argv[2], argc == 4 ? argv[3] : NULL);
        } else if (strcmp(argv[1], "--bar-walk-clock") == 0) {
            test_bar_walk_clock(argv[2]);
        } else if (strcmp(argv[1], "--first-win-transition") == 0) {
            test_first_win_transition(argv[2], false, NULL);
        } else if (strcmp(argv[1], "--first-win-offers") == 0) {
            test_first_win_transition(argv[2], true, argc == 4 ? argv[3] : NULL);
        } else if (wall_keys) {
            CHECK(argc >= 4);
            uint8_t first[2], second[2];
            test_wall_keys(argv[2], argv[3], argc == 5 ? argv[4] : NULL, prayers, reveal, entry, 0,
                           dialogue ? first : NULL);
            if (dialogue) {
                test_wall_keys(argv[2], argv[3], NULL, prayers, reveal, entry, 1, second);
                CHECK(first[0] != second[0] && first[1] == second[1]);
                puts("Both key conversations completed with both responses and the expected chapter progression.");
                if (entry) puts("Both key conversations used the timed bar entrance, speaker reveal and exit fades.");
            }
        } else if (room_tip || rank_five || ranked_offers) {
            CHECK(argc == 5);
            test_ranked_offers(argv[2], argv[3], argv[4], ranked_offers ? 2 : 5, room_tip);
        } else if (strcmp(argv[1], "--phase1") == 0) {
            phase1(argv[2]);
        } else {
            CHECK(strcmp(argv[1], "--phase2") == 0);
            phase2(argv[2]);
        }
    }
    return EXIT_SUCCESS;
}

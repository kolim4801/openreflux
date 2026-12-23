#include "rfx_platform.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern void openreflux_init(void);

enum {
    SAVE_CRC = 12, SAVE_PAYLOAD = 16, SAVE_ACTIVE = 0xc0,
    CORE_STORY_STAGE = 56, CORE_ROUND_INDEX = 57,
    PAK_PAGE = 4096, PAK_ROW = 64, PAK_TOC = PAK_PAGE, PAK_CUES = 2 * PAK_PAGE,
    PAK_DATA = 3 * PAK_PAGE, PAK_BYTES = 25 * PAK_PAGE,
    HAND_DRINK_FIRST = 20, HAND_HOLD = 32, HAND_TOAST_FIRST = 33, HAND_TOAST_LAST = 39,
};

static alignas(max_align_t) uint8_t arena[RFX_ARENA_BYTES];
static alignas(PAK_PAGE) uint8_t synthetic_pak[PAK_BYTES];
static uint8_t save_blob[RFX_SAVE_BYTES];
static rfx_render_state_t render;

#define CHECK(condition)                                                    \
    do {                                                                    \
        if (!(condition)) {                                                 \
            fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition);    \
            exit(EXIT_FAILURE);                                             \
        }                                                                   \
    } while (0)

static uint32_t crc32c(const uint8_t *bytes, size_t count, uint32_t initial)
{
    uint32_t crc = ~initial;
    for (size_t i = 0; i < count; ++i) {
        crc ^= bytes[i];
        for (unsigned bit = 0; bit < 8; ++bit)
            crc = (crc >> 1) ^ ((crc & 1U) ? UINT32_C(0x82f63b78) : 0);
    }
    return ~crc;
}

static void put_le(uint8_t *bytes, uint64_t value, size_t count)
{
    for (size_t i = 0; i < count; ++i) {
        bytes[i] = (uint8_t)value;
        value >>= 8;
    }
}

static void pak_entry(size_t index, uint32_t kind, uint32_t id, size_t offset,
                      size_t size, uint32_t dimension, const char *name)
{
    uint8_t *row = synthetic_pak + PAK_TOC + index * PAK_ROW;
    put_le(row, kind, 4);
    put_le(row + 4, id, 4);
    put_le(row + 8, offset, 8);
    put_le(row + 16, size, 8);
    put_le(row + 24, dimension, 4);
    put_le(row + 28, dimension, 4);
    put_le(row + 32, crc32c(synthetic_pak + offset, size, 0), 4);
    memcpy(row + 36, name, strlen(name));
}

static rfx_mmap_view_t make_synthetic_pak(void)
{
    static const struct { uint32_t reel, clip, loop; } cues[] = {
        {0, 1, 1}, {0, 2, 1}, {0, 3, 1}, {0, 4, 0}, {0, 6, 0},
        {0, 14, 1}, {0, 15, 1}, {0, 16, 1}, {7, 514, 0},
    };
    const size_t cue_count = sizeof cues / sizeof cues[0];
    const size_t entry_count = 2 + HAND_TOAST_LAST - HAND_DRINK_FIRST + 1;
    const size_t toc_size = entry_count * PAK_ROW;
    const size_t cue_size = cue_count * PAK_ROW;

    memcpy(synthetic_pak, "RPK1", 4);
    put_le(synthetic_pak + 4, 1, 4);
    put_le(synthetic_pak + 12, entry_count, 4);
    put_le(synthetic_pak + 16, PAK_TOC, 8);
    put_le(synthetic_pak + 24, toc_size, 8);
    put_le(synthetic_pak + 32, PAK_CUES, 8);
    put_le(synthetic_pak + 40, cue_count, 4);
    put_le(synthetic_pak + 48, PAK_BYTES, 8);
    pak_entry(0, 1, 0, PAK_DATA, 3, 0, "tabletop");
    pak_entry(1, 1, 7, PAK_DATA + PAK_PAGE, 3, 0, "extras");
    /* Pak.Mount requires separate aligned regions. The FFI only needs cue
       metadata and texture presence here. Extend the image for each texture. */
    for (size_t i = 0; i < cue_count; ++i) {
        uint8_t *row = synthetic_pak + PAK_CUES + i * PAK_ROW;
        const uint64_t start = (i + 1) * UINT64_C(100000);
        put_le(row, cues[i].reel, 4);
        put_le(row + 4, cues[i].clip, 4);
        put_le(row + 8, start, 8);
        put_le(row + 16, start, 8);
        put_le(row + 24, start + 50000, 8);
        put_le(row + 40, 1, 8);
        put_le(row + 48, 3, 8);
        put_le(row + 56, cues[i].loop, 4);
    }
    for (uint32_t id = HAND_DRINK_FIRST; id <= HAND_TOAST_LAST; ++id) {
        size_t index = 2 + id - HAND_DRINK_FIRST;
        CHECK(index < entry_count);
        CHECK(PAK_DATA + (index + 1) * PAK_PAGE <= PAK_BYTES);
        pak_entry(index, 2, id, PAK_DATA + index * PAK_PAGE, 1, 1, "hand");
    }
    uint32_t crc = crc32c(synthetic_pak + PAK_TOC, toc_size, 0);
    put_le(synthetic_pak + 44, crc32c(synthetic_pak + PAK_CUES, cue_size, crc), 4);
    return (rfx_mmap_view_t){synthetic_pak, sizeof synthetic_pak};
}

static void init(const uint8_t *blob)
{
    CHECK(openreflux_ada_init(arena, sizeof arena, RFX_RULESET_EXTENDED,
                             UINT64_C(42), blob, blob ? RFX_SAVE_BYTES : 0) == RFX_OK);
}

static void tick(uint32_t button, uint8_t slot)
{
    rfx_input_frame_t input = {.buttons_pressed = button, .cursor_slot = slot};
    CHECK(openreflux_ada_tick_60hz(&input, &render) == RFX_OK);
}

static void press(uint32_t button, uint8_t slot)
{
    tick(0, slot);
    tick(button, slot);
}

static rfx_hud_state_t hud(void)
{
    rfx_hud_state_t state = {0};
    CHECK(openreflux_ada_query_hud(&state, sizeof state) == RFX_OK);
    return state;
}

static uint8_t hand_texture(void)
{
    uint8_t id = 0;
    CHECK(openreflux_ada_query_player_hand(&id) == RFX_OK);
    return id;
}

static void check_cue(uint8_t reel, uint16_t clip)
{
    rfx_hud_state_t state = hud();
    if (state.active_reel_id != reel || state.active_clip_id != clip)
        fprintf(stderr, "Stage %u round %u got %u:%u, expected %u:%u\n",
                (unsigned)state.story_level, (unsigned)state.round_index + 1,
                (unsigned)state.active_reel_id, (unsigned)state.active_clip_id,
                (unsigned)reel, (unsigned)clip);
    CHECK(state.active_reel_id == reel && state.active_clip_id == clip);
    CHECK(render.active_video.reel_id == reel);
    CHECK(render.active_video.end_pts > render.active_video.start_idr_pts);
}

static void check_round(const rfx_mmap_view_t *view, uint8_t stage, uint8_t round,
                        uint16_t idle, uint8_t cheers_reel, uint16_t cheers)
{
    /* Export supplies a valid v1 save with the bottle RNG and card bag. */
    save_blob[SAVE_ACTIVE + CORE_STORY_STAGE] = stage;
    save_blob[SAVE_ACTIVE + CORE_ROUND_INDEX] = round;
    put_le(save_blob + SAVE_CRC,
           crc32c(save_blob + SAVE_PAYLOAD, sizeof save_blob - SAVE_PAYLOAD, 0), 4);
    init(save_blob);
    CHECK(openreflux_ada_mount_pak(view) == RFX_OK);
    press(RFX_BTN_CANCEL, 0);
    press(RFX_BTN_CONFIRM, 0);
    CHECK(render.scene_mode == RFX_SCENE_BAR3D);
    press(RFX_BTN_INTERACT, 0);
    CHECK(render.scene_mode == RFX_SCENE_TABLETOP);
    CHECK(hud().story_level == stage && hud().round_index == round);
    CHECK(render.femme_intox == 0);

    /* Let the opening lineup animation finish before checking the first idle. */
    for (unsigned i = 0; i < 120 && hud().active_clip_id == 4; ++i)
        tick(0, 0);
    check_cue(0, idle);
    CHECK(render.active_video.loop_clip == 1);

    CHECK(hud().match_phase == RFX_PHASE_LINEUP_AND_CHANGE);
    press(RFX_BTN_CONFIRM, 0);
    CHECK(hud().match_phase == RFX_PHASE_PREP_CARDS);
    press(RFX_BTN_CONFIRM, 0);
    rfx_hud_state_t state = hud();
    CHECK(state.match_phase == RFX_PHASE_GLASS_PICK);
    CHECK(state.tray_count > 0 && state.tray_count <= RFX_MAX_TRAY_SLOTS);
    uint8_t slot = 0;
    for (uint8_t i = 1; i < state.tray_count; ++i)
        if (state.tray_intox_delta[i] < state.tray_intox_delta[slot])
            slot = i;
    press(RFX_BTN_CONFIRM, slot);
    CHECK(hud().match_phase == RFX_PHASE_RESOLUTION_AND_RULES);
    CHECK(hand_texture() == HAND_HOLD);
    for (unsigned i = 0; i < 180 && hand_texture() == HAND_HOLD; ++i)
        tick(0, slot);
    uint8_t texture = hand_texture();
    CHECK(texture >= HAND_TOAST_FIRST && texture <= HAND_TOAST_LAST);
    check_cue(cheers_reel, cheers);
    CHECK(render.active_video.loop_clip == 0);
    for (unsigned i = 0; i < 180; ++i) {
        texture = hand_texture();
        if (texture < HAND_TOAST_FIRST || texture > HAND_TOAST_LAST)
            break;
        tick(0, slot);
    }
    CHECK(texture >= HAND_DRINK_FIRST && texture < HAND_HOLD);
}

int main(void)
{
    openreflux_init();
    init(NULL);
    CHECK(openreflux_ada_export_save(save_blob, sizeof save_blob) == RFX_OK);

    const char *path = getenv("OPENREFLUX_TEST_PAK");
    rfx_mapped_file_t mapped = {.fd = -1};
    rfx_mmap_view_t view;
    if (path != NULL) {
        if (!rfx_mmap_open_ro(path, &mapped)) {
            fprintf(stderr, "Cannot map OPENREFLUX_TEST_PAK: %s\n", path);
            return EXIT_FAILURE;
        }
        view = (rfx_mmap_view_t){mapped.data, mapped.size};
    } else {
        view = make_synthetic_pak();
    }

    check_round(&view, 5, 0, 1, 0, 6);
    check_round(&view, 5, 9, 14, 7, 514);
    check_round(&view, 4, 0, 14, 7, 514);
    rfx_mmap_close(&mapped);
    puts("FEMME_ANIM_PARITY_PASS");
    return EXIT_SUCCESS;
}

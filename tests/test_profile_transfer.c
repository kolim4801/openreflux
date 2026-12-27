#include "../include/openreflux_bridge.h"
#include "rfx_platform.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
extern void openreflux_init(void);

alignas(max_align_t) static uint8_t arena[RFX_ARENA_BYTES];
static uint8_t blob[RFX_SAVE_BYTES];
#if defined(__linux__)
static bool g_armed;
static size_t g_post_boot_allocs;

void *__real_malloc(size_t size);
void *__real_calloc(size_t count, size_t size);
void *__real_realloc(void *ptr, size_t size);
void __real_free(void *ptr);

void *__wrap_malloc(size_t size)
{
    if (g_armed) ++g_post_boot_allocs;
    return __real_malloc(size);
}

void *__wrap_calloc(size_t count, size_t size)
{
    if (g_armed) ++g_post_boot_allocs;
    return __real_calloc(count, size);
}

void *__wrap_realloc(void *ptr, size_t size)
{
    if (g_armed) ++g_post_boot_allocs;
    return __real_realloc(ptr, size);
}

void __wrap_free(void *ptr)
{
    if (g_armed) ++g_post_boot_allocs;
    __real_free(ptr);
}
#endif

#define CHECK(condition)                                                        \
    do {                                                                        \
        if (!(condition)) {                                                     \
            fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition);       \
            exit(EXIT_FAILURE);                                                 \
        }                                                                       \
    } while (0)

enum { HEADER = 128, ACTIVE = 0xc0, SWALLOWED = ACTIVE + 70, SEARCH = ACTIVE + 86 };
static uint8_t p[305], before[RFX_ARENA_BYTES];
static rfx_render_state_t render;
static rfx_mapped_file_t pak;

static void put(unsigned offset, uint64_t value, unsigned n)
{
    for (unsigned i = 0; i < n; ++i) p[offset+i] = (uint8_t)(value >> (8*i));
}

static uint64_t get(unsigned offset, unsigned n)
{
    uint64_t value = 0;
    for (unsigned i = 0; i < n; ++i) value |= (uint64_t)blob[offset+i] << (8*i);
    return value;
}

static void profile(unsigned stage)
{
    memset(p, 0, sizeof p);
    memcpy(p, "OPF1", 4);
    put(8, 420, 2);
    p[20] = 1;
    p[23] = stage;
}

static void init(unsigned mode, uint64_t seed, bool reload, bool mount)
{
    CHECK(openreflux_ada_init(arena, sizeof arena, mode, seed, reload ? blob : NULL,
                              reload ? sizeof blob : 0) == RFX_OK);
    if (mount) {
        const rfx_mmap_view_t view = {pak.data, pak.size};
        CHECK(openreflux_ada_mount_pak(&view) == RFX_OK);
    }
}

static void save(void) { CHECK(openreflux_ada_export_save(blob, sizeof blob) == RFX_OK); }

static rfx_hud_state_t hud(void)
{
    rfx_hud_state_t h = {0};
    CHECK(openreflux_ada_query_hud(&h, sizeof h) == RFX_OK);
    return h;
}

static rfx_bar_soul_ui_t bar(void)
{
    rfx_bar_soul_ui_t b = {0};
    CHECK(openreflux_ada_query_bar_soul(&b) == RFX_OK);
    return b;
}

static void frame(float x, float y, uint32_t buttons, uint8_t slot)
{
    const rfx_input_frame_t input = {.move_x=x, .move_y=y, .buttons_pressed=buttons, .cursor_slot=slot};
    CHECK(openreflux_ada_tick_60hz(&input, &render) == RFX_OK);
}

static void idle(void) { frame(0, 0, 0, 0); }
static void press(uint32_t button) { idle(); frame(0, 0, button, 0); }

static void start(unsigned mode, unsigned seed)
{
    init(mode, seed, false, false);
    const rfx_mmap_view_t view = {p, HEADER};
    CHECK(openreflux_ada_import_profile(&view) == RFX_OK);
    idle();
}

static void resume(unsigned scene)
{
    init(RFX_RULESET_EXTENDED, 42, true, false);
    idle();
    CHECK(render.scene_mode == RFX_SCENE_TITLE);
    press(RFX_BTN_CONFIRM);
    CHECK(render.scene_mode == scene);
    idle();
}

static void interact(float x, float z, unsigned prompt)
{
    idle();
    for (unsigned i = 0; i < 600 && hud().prompt_id != prompt; ++i)
        frame((x-render.cam_pos[0])*20, (z-render.cam_pos[2])*20, 0, 0);
    CHECK(hud().prompt_enabled && hud().prompt_id == prompt);
    press(RFX_BTN_INTERACT);
}

static void duel(bool lose)
{
    interact(0, 0, 1);
    CHECK(render.scene_mode == RFX_SCENE_TABLETOP);
    bool over = false;
    for (unsigned i = 0; i < 6000; ++i) {
        rfx_hud_state_t h = hud();
        if (h.match_phase == RFX_PHASE_MATCH_OVER) over = true;
        if (h.match_phase == RFX_PHASE_RESOLUTION_AND_RULES) { idle(); continue; }
        uint8_t slot = 0;
        if (h.match_phase == RFX_PHASE_GLASS_PICK) {
            for (uint8_t j = 1; j < h.tray_count; ++j)
                if (lose ? h.tray_intox_delta[j] > h.tray_intox_delta[slot]
                         : h.tray_intox_delta[j] < h.tray_intox_delta[slot]) slot = j;
        }
        uint32_t button = RFX_BTN_CONFIRM;
        if (!lose && h.match_phase == RFX_PHASE_LINEUP_AND_CHANGE) {
            rfx_v2_state_t v2 = {0};
            (void)openreflux_ada_query_v2(&v2);
            bool sudden_death = h.active_rule_id == RFX_RULE_SUDDEN_DEATH ||
                                v2.active_rule2_id == RFX_RULE_SUDDEN_DEATH;
            if (sudden_death && h.active_rule_swap_cost > 0 &&
                render.coins >= 420u + h.active_rule_swap_cost) {
                button = RFX_BTN_VIEW_HAND;
            } else if (!sudden_death && h.free_changes_left > 0) {
                bool all_high = true;
                for (uint8_t j = 0; j < h.tray_count; ++j)
                    if (h.tray_intox_delta[j] < 5) all_high = false;
                if (all_high) button = RFX_BTN_CHANGE;
            }
        }
        frame(0, 0, 0, slot);
        frame(0, 0, button, slot);
        if (render.scene_mode != RFX_SCENE_TABLETOP) { CHECK(over); return; }
    }
    CHECK(false);
}

static const uint64_t rich = UINT64_C(0x6f) | (UINT64_C(1)<<35) | (UINT64_C(3)<<38) |
                             (UINT64_C(3)<<41) | (UINT64_C(3)<<52);

static void check_classic(void)
{
    rfx_hud_state_t h = hud();
    CHECK(h.ruleset_mode == RFX_RULESET_CLASSIC_101 && h.story_level == 2 && h.round_index == 2);
    CHECK(render.coins == 420 && h.player_level == 8 && h.earned_candles == 2 && h.active_candles == 1);
    CHECK(h.earned_cursed_count == 1 && h.earned_lost_tier == 2 && h.earned_virtue_count == 2);
    CHECK(h.key_flags == 1 && h.one_night_room_visits == 1 && h.one_drink_chat_buff == 1);
    CHECK(h.ending_unlocked_mask == 0xa5 && !h.snapshot_occupied_mask);
    CHECK(h.earned_card_levels[RFX_CARD_HEAVEN_OR_HELL-1] == 4);
    CHECK(h.earned_card_levels[RFX_CARD_BELL_OF_CONFUSION-1] == 2);
    CHECK(bar().next_round_buff_mask == 5);
}

static void classic(void)
{
    profile(2);
    p[4] = 0xbc;
    put(10, 0xa5, 2); put(12, 1234, 4); put(16, 5, 4);
    p[20]=8; p[21]=2; p[22]=1; p[24]=2; p[25]=1; p[26]=1; p[27]=1;
    p[28]=2; p[29]=2; p[30]=3; p[31]=5; p[72]=1;
    put(32, rich, 8); put(40, 0x6f, 8);
    p[48]=3; p[51]=2; p[63]=4; p[69]=2;
    start(RFX_RULESET_CLASSIC_101, 42);
    check_classic();
    save();
    CHECK(blob[4] == 5 && (blob[6]&3) == 2 && blob[0x2c] == 1 && get(0x46,2) == 420);
    CHECK(get(0x40,4) == 1234 && blob[ACTIVE+59] == 1 && blob[0x5a] == 1);
    CHECK(get(SWALLOWED,8) == 0x7f && get(0x52,8) == rich && blob[0x69] == 3);
    resume(RFX_SCENE_BAR3D);
    check_classic();
    duel(false);
    CHECK(render.scene_mode == RFX_SCENE_BAR3D);
    save();
    CHECK(!blob[0x2d] && get(SWALLOWED,8) == 0x6f && get(0x52,8) == rich);
    CHECK(get(0x46,2) == render.coins && render.coins >= 420 && get(0x61,4) == 6 && get(0x48,2) == 0xa5);
}

static void offers(void)
{
    rfx_bar_soul_ui_t b = bar();
    CHECK(b.stat_soul_id == 3 && b.buff_soul_id == 2 && b.search_capacity == 3 && b.search_remaining == 2);
}

static void extended(void)
{
    profile(1);
    p[73]=3; p[74]=2; p[75]=0x31;
    put(76, 100, 2);
    start(RFX_RULESET_EXTENDED, 42);
    offers();
    save();
    resume(RFX_SCENE_BAR3D);
    offers();
    duel(false);
    CHECK(render.scene_mode == RFX_SCENE_BAR3D);
    profile(1);
    p[4]=66; p[78]=1; p[21]=p[22]=1;
    start(RFX_RULESET_EXTENDED, 42);
    CHECK(hud().location_state == 1 && hud().search_after_loss && (bar().stat_spot_mask & 8));
    save();
    resume(RFX_SCENE_RESTROOM3D);
    CHECK(hud().location_state == 1 && hud().search_after_loss && (bar().stat_spot_mask & 8));
}

static void ending(unsigned id)
{
    unsigned mask = 1u << (id-1);
    CHECK(hud().selected_ending_id == id && hud().ending_unlocked_mask == mask);
    save();
    CHECK(get(0x48,2) == mask);
    init(RFX_RULESET_CLASSIC_101, 42, true, false);
    CHECK(hud().ending_unlocked_mask == mask);
}

static void endings(void)
{
    profile(1);
    put(10, 0x7ff, 2);
    start(RFX_RULESET_CLASSIC_101, 42);
    CHECK(hud().ending_unlocked_mask == 0x7ff);
    save();
    CHECK(blob[0x5c] && blob[0x5d]);
    resume(RFX_SCENE_BAR3D);
    CHECK(hud().ending_unlocked_mask == 0x7ff);
    for (unsigned id = 6; id <= 10; ++id) {
        profile(id < 9 ? 3 : 4);
        p[24]=3; p[25]=id < 9 ? 3 : 0;
        if (id == 7 || id >= 9) { p[4]=8; p[25]|=8; }
        if (id == 6) { p[27]=3; put(32, UINT64_C(7)<<35, 8); }
        start(RFX_RULESET_CLASSIC_101, 42);
        interact(0,0,1);
        if (id == 7 || id == 10) frame(0,1,0,0);
        press(RFX_BTN_CONFIRM);
        ending(id);
    }
    profile(3);
    p[4]=64; p[25]=2;
    start(RFX_RULESET_CLASSIC_101, 42);
    interact(4.5f,2,6);
    interact(-2.5f,0,11);
    CHECK(hud().triptych_progress == 1);
    interact(2.5f,0,12);
    interact(4.5f,-2,5);
    interact(0,2.5f,8);
    CHECK(hud().triptych_progress == 2);
    interact(0,-2.5f,10);
    interact(-4,3.5f,3);
    ending(4);
    start(RFX_RULESET_CLASSIC_101, 42);
    for (unsigned visit = 1; visit <= 3; ++visit) {
        interact(4.5f,2,6);
        CHECK(hud().one_night_room_visits == visit);
        if (visit < 3) interact(2.5f,0,12);
    }
    ending(5);
    profile(1);
    p[78]=2; p[4]=66;
    for (unsigned seed = 1; seed <= 32; ++seed) {
        start(RFX_RULESET_CLASSIC_101, seed);
        interact(2.5f,1,9);
        if (hud().selected_ending_id) break;
    }
    ending(3);
    profile(1);
    put(76, (uint16_t)-9, 2);
    start(RFX_RULESET_CLASSIC_101, 42);
    duel(true);
    ending(1);
    put(76, (uint16_t)-10, 2);
    start(RFX_RULESET_CLASSIC_101, 42);
    duel(true);
    ending(2);
    profile(5);
    p[24]=98;
    put(76, 400, 2);
    start(RFX_RULESET_CLASSIC_101, 42);
    duel(false);
    ending(11);
}

static void reject(const uint8_t *data, size_t size)
{
    const rfx_mmap_view_t view = {data, size};
    memcpy(before, arena, sizeof arena);
    enum rfx_status status = openreflux_ada_import_profile(&view);
    CHECK(status == RFX_INVALID_DATA || status == RFX_INVALID_ARGUMENT);
    CHECK(memcmp(before, arena, sizeof arena) == 0);
}

/* One target directly ahead, tall enough for all supported camera heights. */
static void search(unsigned rank)
{
    profile(2);
    p[4]=1; p[6]=72;
    put(76, 100, 2);
    put(32, rank == 5 ? 15 : 1, 8);
    put(40, rank == 5 ? 15 : 1, 8);
    uint8_t *s = p + HEADER;
    memcpy(s, "SRO1", 4);
    s[3] = rank == 5 ? '3' : rank == 1 ? '1' : '2';
    put(HEADER+4, 420, 2);
    s[8]=1; s[9]=1; s[20]=1; s[21]=rank == 1 ? 1 : 8*(rank-1);
    put(HEADER+22, 50 + (rank == 2 ? 1024*RFX_CARD_HEAVEN_OR_HELL : 0), 2);
    const float box[] = {0,1.5f,-1, 0.3f,0,0, 0,1.4f,0, 0,0,0.3f};
    const float aim[] = {2,0.05f};
    memcpy(s+12, aim, sizeof aim);
    memcpy(s+24, box, sizeof box);
}

static void malformed(void)
{
    static const struct { unsigned pos, value; } bad[] = {
        {0,0},{5,1},{80,1},{20,0},{20,21},{22,1},{23,0},{23,6},{24,4},{11,8},
        {38,64},{32,16},{29,1},{36,16},{48+RFX_CARD_DEMONS_LIVER-1,1},{48,5},
        {72,1},{40,1},{75,0x12},{25,8},{78,4},{79,4},{74,5},{67,1},{30,128}
    };
    init(RFX_RULESET_CLASSIC_101, 42, false, false);
    profile(1);
    reject(p,127); reject(p,305);
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; ++i) {
        profile(1);
        p[bad[i].pos] = bad[i].value;
        reject(p,HEADER);
    }
    profile(1); put(8,1000,2); reject(p,HEADER);
    profile(1); p[32]=1; p[40]=0x11; reject(p, HEADER); /* Rank I earned, no pending Rank V. */
    profile(5); p[24]=99; reject(p,HEADER);
    profile(1); p[4]=66; p[73]=1; reject(p,HEADER);
    search(2);
    reject(p, HEADER+72);
    search(1);
    reject(p+HEADER, 72);
    init(RFX_RULESET_CLASSIC_101, 42, false, false);
    idle();
    profile(1);
    reject(p,HEADER);
}

static rfx_search_offer_ui_t offer(void)
{
    rfx_search_offer_ui_t o = {0};
    CHECK(openreflux_ada_query_search_offer(&o) == RFX_OK);
    return o;
}

static void purchase(unsigned mode, unsigned rank)
{
    init(mode, 42, false, true);
    search(rank);
    /* A zero cap ends the duel without rolling replacement offers on a win. */
    put(76, (uint16_t)-500, 2);
    const rfx_mmap_view_t view = {p, HEADER+72};
    CHECK(openreflux_ada_import_profile(&view) == RFX_OK);
    idle();
    rfx_search_offer_ui_t o = offer();
    CHECK(o.enabled == 1 && o.available == 1 && o.focus == 1 && o.rank == rank);
    CHECK(o.price == 50 && render.coins == 420);
    press(RFX_BTN_INTERACT);
    rfx_game_menu_state_t menu = {0};
    CHECK(openreflux_ada_query_menu(&menu) == RFX_OK && menu.menu_page == RFX_MENU_SEARCH_OFFER);
    frame(0, -1, 0, 0);
    press(RFX_BTN_CONFIRM);
    CHECK(render.coins == 370 && !offer().available);
    save();
    CHECK(get(0x46, 2) == 370 && get(0x52, 8) == (rank == 2 ? 3u : 15u));
    CHECK(blob[SEARCH+4] == (rank == 5 ? 1 : 0));
    init(mode, 42, true, true);
    press(RFX_BTN_CONFIRM);
    if (render.scene_mode == RFX_SCENE_TITLE) press(RFX_BTN_CONFIRM);
    idle();
    CHECK(render.scene_mode == RFX_SCENE_BAR3D && hud().ruleset_mode == mode);
    CHECK(render.coins == 370 && offer().enabled && !offer().available);
    if (rank == 2) CHECK(hud().earned_card_levels[RFX_CARD_HEAVEN_OR_HELL-1] == 2);
    duel(false);
    CHECK(!offer().enabled && !offer().available);
    save();
    CHECK(!blob[SEARCH+4] && !blob[SEARCH+5] && !(get(SWALLOWED, 8) & 16));
    CHECK(get(0x52, 8) == (rank == 2 ? 3u : 15u));
}

static void pak_checks(const char *path)
{
    CHECK(rfx_mmap_open_ro(path, &pak));
    for (unsigned mode = RFX_RULESET_CLASSIC_101; mode <= RFX_RULESET_EXTENDED; ++mode) {
        init(mode, 42, false, true);
        search(2);
        put(HEADER+4, 419, 2);
        reject(p, HEADER+72);
        search(2);
        put(32, 3, 8);
        reject(p, HEADER+72);
        purchase(mode, 2);
        purchase(mode, 5);
    }

    profile(1);
    put(10, 0x7ff, 2);
    init(RFX_RULESET_EXTENDED, 42, false, true);
    const rfx_mmap_view_t view = {p, HEADER};
    CHECK(openreflux_ada_import_profile(&view) == RFX_OK);
    idle();
    CHECK(render.scene_mode == RFX_SCENE_BAR3D);
    press(RFX_BTN_FLOWCHART);
    CHECK(render.scene_mode == RFX_SCENE_FLOWCHART);
    frame(0, 1, 0, 0);
    for (unsigned e = 1; e <= 11; ++e) {
        if (e > 1) frame(1, 0, 0, 0);
        press(RFX_BTN_CONFIRM);
        rfx_ending_scene_t es = {0};
        CHECK(openreflux_ada_query_ending_scene(&es) == RFX_OK);
        CHECK(es.active == 1 && es.ending_id == e && es.page_count > 0);
        const unsigned pages = es.page_count;
        for (unsigned i = 0; i < pages && es.active; ++i) {
            press(RFX_BTN_CONFIRM);
            CHECK(openreflux_ada_query_ending_scene(&es) == RFX_OK);
        }
        CHECK(!es.active && render.scene_mode == RFX_SCENE_FLOWCHART);
    }
    rfx_mmap_close(&pak);
}

int main(int argc, char **argv)
{
    const bool with_pak = argc == 3 && !strcmp(argv[1], "--pak");
    if (argc != 1 && !with_pak) {
        fprintf(stderr, "Usage: %s [--pak path]\n", argv[0]);
        return EXIT_FAILURE;
    }
    openreflux_init();
#if defined(__linux__)
    g_armed = true;
#endif
    classic();
    extended();
    endings();
    malformed();
#if defined(__linux__)
    g_armed = false;
    CHECK(g_post_boot_allocs == 0);
#endif
    if (with_pak) pak_checks(argv[2]);
    puts(with_pak ? "PASS: profile transfer, pak purchases and 11 ending scenes"
                  : "PASS: profile transfer, persistence, endings and rejection checks");
    return 0;
}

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

enum { HEADER = 128 };
static uint8_t p[305];
static rfx_render_state_t render;
static rfx_mapped_file_t pak;
static void put(unsigned offset, uint64_t value, unsigned n)
{
    for (unsigned i = 0; i < n; ++i) p[offset+i] = (uint8_t)(value >> (8*i));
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

static rfx_hud_state_t hud(void)
{
    rfx_hud_state_t h = {0};
    CHECK(openreflux_ada_query_hud(&h, sizeof h) == RFX_OK);
    return h;
}

static rfx_v2_state_t v2_state(void)
{
    rfx_v2_state_t v2 = {0};
    CHECK(openreflux_ada_query_v2(&v2) == RFX_OK);
    return v2;
}

static rfx_game_menu_state_t menu_state(void)
{
    rfx_game_menu_state_t menu = {0};
    CHECK(openreflux_ada_query_menu(&menu) == RFX_OK);
    return menu;
}

static rfx_ui_extra_state_t ui_extra(void)
{
    rfx_ui_extra_state_t extra = {0};
    CHECK(openreflux_ada_query_ui_extra(&extra) == RFX_OK);
    return extra;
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

static void import_profile(size_t size)
{
    const rfx_mmap_view_t view = {p, size};
    CHECK(openreflux_ada_import_profile(&view) == RFX_OK);
    idle();
}

static void start(unsigned mode, unsigned seed)
{
    init(mode, seed, false, false);
    import_profile(HEADER);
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

static void test_bar_search_capacity(void)
{
    profile(1);
    put(8, 200, 2);
    p[73] = 1; p[74] = 1; p[75] = 0x20;
    start(RFX_RULESET_EXTENDED, 42);
    CHECK(bar().search_capacity == 2 && bar().search_remaining == 2);
    CHECK((bar().stat_spot_mask & 3) == 3);
    interact(1.35f, 0.85f, 14);
    press(RFX_BTN_CONFIRM);
    CHECK(render.coins == 150 && hud().earned_virtue_count == 1);
    CHECK(bar().search_remaining == 1);
    press(RFX_BTN_CONFIRM);
    interact(-1.55f, -0.25f, 15);
    press(RFX_BTN_CONFIRM);
    CHECK(render.coins == 100 && (bar().next_round_buff_mask & 1));
    CHECK(bar().search_remaining == 0 && (bar().stat_spot_mask & 3) == 0);

    profile(1);
    p[4] = 66; p[78] = 1; p[21] = p[22] = 1;
    put(8, 50, 2);
    start(RFX_RULESET_EXTENDED, 42);
    interact(-2.5f, 0, 7);
    press(RFX_BTN_CONFIRM);
    CHECK(render.coins == 40 && hud().earned_cursed_count == 1);

    profile(1);
    start(RFX_RULESET_EXTENDED, 42);
    duel(false);
    CHECK(render.scene_mode == RFX_SCENE_BAR3D);
    int capacity = 1 + render.player_intox / 5;
    if (capacity < 1) capacity = 1;
    if (capacity > 4) capacity = 4;
    CHECK(bar().search_capacity == capacity && bar().search_remaining == capacity);
}

static void test_blessed_and_rank_v(void)
{
    bool check = false, double_fist = false, cool_off = false;
    for (unsigned seed = 1; seed <= 60; ++seed) {
        profile(1); p[31] = 1;
        start(RFX_RULESET_CLASSIC_101, seed);
        interact(0, 0, 1);
        const uint8_t card = hud().hand_card_ids[0];
        check |= card == RFX_CARD_CHECK;
        double_fist |= card == RFX_CARD_DOUBLE_FIST;
        cool_off |= card == RFX_CARD_COOL_OFF;
    }
    CHECK(check && double_fist && cool_off);

    unsigned lucif = 0, hellmouth = 0;
    for (unsigned seed = 1; seed <= 120; ++seed) {
        profile(1); put(32, 0x0f, 8); put(40, 0x01, 8); p[72] = 1;
        start(RFX_RULESET_CLASSIC_101, seed);
        interact(0, 0, 1);
        const rfx_hud_state_t h = hud();
        for (unsigned j = 0; j < h.tray_count; ++j) {
            lucif += h.tray_drink_ids[j] == RFX_DRINK_LUCIFABSINTHE;
            hellmouth += h.tray_drink_ids[j] == RFX_DRINK_HELLMOUTH;
        }
    }
    CHECK(lucif > hellmouth * 13 / 10);
}

static void test_stage5_skip_bribes(void)
{
    profile(5); put(8, 100, 2);
    start(RFX_RULESET_EXTENDED, 42);
    interact(0, 0, 1);
    CHECK(render.scene_mode == RFX_SCENE_TABLETOP);
    static const struct { unsigned round, row, coins, result; } cases[] = {
        {0, 1, 500, 5}, {10, 2, 100, 20}, {90, 2, 900, 90}
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; ++i) {
        profile(5); p[24] = cases[i].round; put(8, 900, 2);
        start(RFX_RULESET_EXTENDED, 42);
        interact(0, 0, 1);
        CHECK(render.scene_mode == RFX_SCENE_BAR3D);
        CHECK((hud().ui_flags & (RFX_UI_STOOL_MODAL | RFX_UI_FINAL_GLASSES)) ==
              (RFX_UI_STOOL_MODAL | RFX_UI_FINAL_GLASSES));
        if (cases[i].round == 90)
            CHECK(openreflux_ada_menu_pointer(3, RFX_POINTER_ACTIVATE) == RFX_INVALID_ARGUMENT);
        CHECK(openreflux_ada_menu_pointer(cases[i].row, RFX_POINTER_ACTIVATE) == RFX_OK);
        idle();
        CHECK(render.coins == cases[i].coins && hud().round_index == cases[i].result);
        CHECK(render.scene_mode == (cases[i].round == 90 ? RFX_SCENE_BAR3D : RFX_SCENE_TABLETOP));
        if (cases[i].round == 90) CHECK(!(hud().ui_flags & RFX_UI_STOOL_MODAL));
    }
}

static unsigned base_rule_swap_cost(uint8_t rule)
{
    switch (rule) {
    case RFX_RULE_NONE: return 0;
    case RFX_RULE_WATER_CHASER: return 50;
    case RFX_RULE_DOUBLE:
    case RFX_RULE_TRIPLE:
    case RFX_RULE_HELLSPIRYTUS:
    case RFX_RULE_SUDDEN_DEATH:
    case RFX_RULE_CHAOS_TRICK: return 100;
    case RFX_RULE_ASTAQUILA:
    case RFX_RULE_BRAIN_FOG:
    case RFX_RULE_ARMAGEDDON:
    case RFX_RULE_LIMIT:
    case RFX_RULE_DEMONS_DECREE:
    case RFX_RULE_HANGOVER:
    case RFX_RULE_TRICK_TAX: return 200;
    case RFX_RULE_FEMMES_BLESSING:
    case RFX_RULE_LAST_CALL: return 300;
    }
    CHECK(false);
    return 0;
}

static unsigned expected_rule_swap_cost(uint8_t r1, uint8_t r2)
{
    if (r1 && r2) {
        if ((r1 == RFX_RULE_SUDDEN_DEATH && r2 == RFX_RULE_CHAOS_TRICK) ||
            (r2 == RFX_RULE_SUDDEN_DEATH && r1 == RFX_RULE_CHAOS_TRICK))
            return 210;
        return (base_rule_swap_cost(r1) + base_rule_swap_cost(r2)) * 7 / 10;
    }
    return base_rule_swap_cost(r1 ? r1 : r2);
}

static bool has_rule(rfx_hud_state_t h, rfx_v2_state_t v2, uint8_t rule)
{
    return h.active_rule_id == rule || v2.active_rule2_id == rule;
}

static void start_femme_duel(unsigned seed)
{
    start(RFX_RULESET_CLASSIC_101, seed);
    interact(0, 0, 1);
    CHECK(render.scene_mode == RFX_SCENE_TABLETOP);
    CHECK(hud().match_phase == RFX_PHASE_LINEUP_AND_CHANGE);
}

static void advance_femme_duel(rfx_hud_state_t h)
{
    uint8_t slot = 0;
    switch (h.match_phase) {
    case RFX_PHASE_GLASS_PICK:
        for (uint8_t j = 1; j < h.tray_count; ++j)
            if (h.tray_intox_delta[j] < h.tray_intox_delta[slot]) slot = j;
        frame(0, 0, 0, slot);
        frame(0, 0, RFX_BTN_CONFIRM, slot);
        break;
    case RFX_PHASE_LINEUP_AND_CHANGE:
    case RFX_PHASE_PREP_CARDS:
        press(RFX_BTN_CONFIRM);
        break;
    default:
        idle();
        break;
    }
}

/* Advance to a phase boundary or stop at match over. */
static bool advance_to_phase(uint8_t phase)
{
    for (unsigned i = 0; i < 6000; ++i) {
        const rfx_hud_state_t h = hud();
        if (h.match_phase == phase) return true;
        if (h.match_phase == RFX_PHASE_MATCH_OVER) return false;
        advance_femme_duel(h);
    }
    CHECK(false);
    return false;
}

static bool next_lineup(void)
{
    if (hud().match_phase == RFX_PHASE_LINEUP_AND_CHANGE) press(RFX_BTN_CONFIRM);
    return advance_to_phase(RFX_PHASE_LINEUP_AND_CHANGE);
}

static void stage1_profile(void)
{
    profile(1);
    p[24] = 2;
    p[20] = 15;
    put(8, 900, 2);
}

static void test_femme_skills_parity(void)
{
    bool expired_ok = false, swapped_ok = false;
    profile(2);
    p[24] = 2;
    p[20] = 20;
    put(8, 900, 2);
    start_femme_duel(42);
    for (bool lineup = true; lineup;) {
        const rfx_hud_state_t h = hud();
        const rfx_v2_state_t v2 = v2_state();
        if (h.active_rule_id)
            CHECK(h.active_rule_swap_cost == expected_rule_swap_cost(h.active_rule_id, v2.active_rule2_id));
        const unsigned add = has_rule(h, v2, RFX_RULE_DOUBLE) ? 2u : 1u;
        const bool expires = (h.active_rule_id || v2.active_rule2_id) && !has_rule(h, v2, RFX_RULE_TRIPLE) && (h.rule_gauge + add < 3u);
        lineup = next_lineup();
        if (lineup && expires) {
            CHECK(hud().active_rule_id == 0 && v2_state().active_rule2_id == 0);
            expired_ok = true;
        }
    }

    stage1_profile();
    start_femme_duel(42);
    do {
        const rfx_hud_state_t h = hud();
        if (!h.active_rule_id) continue;
        const unsigned c0 = render.coins, cost = h.active_rule_swap_cost;
        const uint8_t r1 = h.active_rule_id, r2 = v2_state().active_rule2_id;
        CHECK(cost == expected_rule_swap_cost(r1, r2) && c0 >= cost);
        press(RFX_BTN_VIEW_HAND);
        CHECK(render.coins == c0 - cost);
        CHECK(hud().active_rule_id != r1 || v2_state().active_rule2_id != r2);
        swapped_ok = true;
        break;
    } while (next_lineup());

    bool sd_ok = false, sd_hellspirytus_ok = false;
    bool tax_block_ok = false, tax_pay_ok = false;
    unsigned tax_seed = 0, tax_turn = 0;
    uint8_t tax_card = 0;
    profile(2);
    p[24] = 2;
    p[20] = 20;
    p[31] = 1;
    put(8, 0, 2);
    for (unsigned seed = 1; seed <= 80; ++seed) {
        start_femme_duel(seed);
        do {
            const rfx_hud_state_t h = hud();
            const rfx_v2_state_t v2 = v2_state();
            if (h.active_rule_id || v2.active_rule2_id)
                CHECK(h.active_rule_swap_cost == expected_rule_swap_cost(h.active_rule_id, v2.active_rule2_id));
            if (has_rule(h, v2, RFX_RULE_SUDDEN_DEATH)) {
                CHECK(h.tray_count > 0);
                for (uint8_t j = 0; j < h.tray_count; ++j) {
                    CHECK(h.tray_intox_delta[j] >= 5);
                    if (h.tray_drink_ids[j] == RFX_DRINK_HELLSPIRYTUS) sd_hellspirytus_ok = true;
                }
                sd_ok = true;
            }
            if (!tax_seed && has_rule(h, v2, RFX_RULE_TRICK_TAX) &&
                !has_rule(h, v2, RFX_RULE_BRAIN_FOG)) {
                const unsigned mult = has_rule(h, v2, RFX_RULE_DOUBLE) ? 2u : 1u;
                CHECK(advance_to_phase(RFX_PHASE_PREP_CARDS));
                const rfx_hud_state_t prep = hud();
                for (uint8_t j = 0; render.coins < 100u * mult && render.player_intox >= 5 && j < prep.hand_count; ++j) {
                    const uint8_t card = prep.hand_card_ids[j];
                    if (card == RFX_CARD_CHECK || card == RFX_CARD_DOUBLE_FIST || card == RFX_CARD_COOL_OFF) {
                        tax_seed = seed;
                        tax_turn = ui_extra().turn_number;
                        tax_card = j;
                        break;
                    }
                }
            }
        } while (next_lineup());
    }

    CHECK(tax_seed && tax_turn);
    for (unsigned coins = 0; coins <= 500; coins += 500) {
        put(8, coins, 2);
        start_femme_duel(tax_seed);
        while (ui_extra().turn_number < tax_turn) CHECK(next_lineup());
        CHECK(ui_extra().turn_number == tax_turn && advance_to_phase(RFX_PHASE_PREP_CARDS));
        const rfx_hud_state_t prep = hud();
        const rfx_v2_state_t v2 = v2_state();
        CHECK(has_rule(prep, v2, RFX_RULE_TRICK_TAX) && render.player_intox >= 5);
        const unsigned coins_before = render.coins, hand_before = prep.hand_count;
        CHECK(tax_card < hand_before);
        const bool double_active = has_rule(prep, v2, RFX_RULE_DOUBLE);
        const unsigned mult = double_active ? 2u : 1u;
        press(RFX_BTN_CARD(tax_card));
        if (coins == 0) {
            CHECK(coins_before < 100u * mult);
            CHECK(hud().hand_count == hand_before && render.coins == coins_before);
            tax_block_ok = true;
        } else {
            CHECK(coins_before >= 100u * mult);
            CHECK(hud().hand_count < hand_before && render.coins == coins_before - 100u * mult);
            tax_pay_ok = true;
        }
    }

    bool puzzle_legacy_ok = false;
    init(RFX_RULESET_EXTENDED, 42, false, false);
    CHECK(openreflux_ada_v2_action(RFX_V2_START_PUZZLE, 13, 0, 0) == RFX_OK);
    idle();
    CHECK(advance_to_phase(RFX_PHASE_PREP_CARDS));
    const rfx_hud_state_t puzzle_prep = hud();
    CHECK(has_rule(puzzle_prep, v2_state(), RFX_RULE_TRICK_TAX) && render.coins < 100);
    frame(0, 0, RFX_BTN_CARD(0), 1);
    CHECK(hud().hand_count < puzzle_prep.hand_count);
    puzzle_legacy_ok = true;

    bool armageddon_ok = false, triple_ok = false, astaquila_ok = false;
    profile(3);
    p[24] = 2;
    p[4] = 8; /* Fragment seen. */
    p[20] = 20;
    put(8, 900, 2);
    for (unsigned seed = 1; seed <= 60 && !(armageddon_ok && triple_ok && astaquila_ok); ++seed) {
        start_femme_duel(seed);
        for (bool lineup = true; lineup && !(armageddon_ok && triple_ok && astaquila_ok);) {
            const rfx_hud_state_t h = hud();
            const rfx_v2_state_t v2 = v2_state();
            const bool astaquila = has_rule(h, v2, RFX_RULE_ASTAQUILA);
            const bool triple = has_rule(h, v2, RFX_RULE_TRIPLE);
            if (has_rule(h, v2, RFX_RULE_ARMAGEDDON) && !astaquila) {
                CHECK(h.tray_count > 0);
                for (uint8_t j = 0; j < h.tray_count; ++j)
                    CHECK(h.tray_drink_ids[j] == RFX_DRINK_WATER ||
                          h.tray_drink_ids[j] == RFX_DRINK_HELLSPIRYTUS);
                armageddon_ok = true;
            }
            if (!astaquila_ok && astaquila && render.femme_intox >= 1) {
                const int halved = render.femme_intox;
                bool saw_astaquila = false;
                for (uint8_t j = 0; j < h.tray_count; ++j) {
                    if (h.tray_drink_ids[j] != RFX_DRINK_ASTAQUILA) continue;
                    CHECK(h.tray_intox_delta[j] == halved);
                    saw_astaquila = true;
                }
                if (saw_astaquila && !triple && render.coins >= h.active_rule_swap_cost) {
                    press(RFX_BTN_VIEW_HAND);
                    if (!has_rule(hud(), v2_state(), RFX_RULE_ASTAQUILA)) {
                        CHECK(render.femme_intox >= halved * 2 && render.femme_intox <= halved * 2 + 1);
                        astaquila_ok = true;
                    }
                }
            }
            lineup = next_lineup();
            if (lineup && triple) {
                CHECK(hud().active_rule_id || v2_state().active_rule2_id);
                triple_ok = true;
            }
        }
    }

    for (unsigned round = 9; round <= 20; round += 11) {
        profile(5);
        p[24] = round;
        p[20] = 20;
        put(8, 50, 2);
        start_femme_duel(42);
        while (!hud().active_rule_id) CHECK(next_lineup());
        CHECK((v2_state().active_rule2_id != 0) == (round == 9));
    }

    CHECK(expired_ok);
    CHECK(swapped_ok);
    CHECK(sd_ok);
    CHECK(sd_hellspirytus_ok);
    CHECK(tax_block_ok);
    CHECK(tax_pay_ok);
    CHECK(puzzle_legacy_ok);
    CHECK(armageddon_ok);
    CHECK(triple_ok);
    CHECK(astaquila_ok);
}

static rfx_search_offer_ui_t offer_state(void)
{
    rfx_search_offer_ui_t offer = {0};
    CHECK(openreflux_ada_query_search_offer(&offer) == RFX_OK);
    return offer;
}

static void test_pak_parity(void)
{
    enum { SEARCH_HEADER = 20, OFFER_BYTES = 52, SEARCH_BYTES = SEARCH_HEADER + 2 * OFFER_BYTES };
    profile(2);
    p[4] = 1;
    put(6, SEARCH_BYTES, 2);
    p[75] = 0x10;
    put(8, 200, 2);
    memcpy(p + HEADER, "SRO2", 4);
    put(HEADER + 4, 200, 2);
    p[HEADER + 9] = 2;
    const float aim[] = {2, 0.05f};
    memcpy(p + HEADER + 12, aim, sizeof aim);
    for (unsigned spot = 0; spot < 2; ++spot) {
        const unsigned row = HEADER + SEARCH_HEADER + spot * OFFER_BYTES;
        const float box[] = {(float)spot, 1.5f, -1, 0.3f, 0, 0, 0, 1.4f, 0, 0, 0, 0.3f};
        p[row] = spot + 1;
        p[row + 1] = spot + 1; /* Distinct Rank-I souls. */
        put(row + 2, 50, 2);
        memcpy(p + row + 4, box, sizeof box);
    }

    init(RFX_RULESET_CLASSIC_101, 42, false, true);
    import_profile(HEADER + SEARCH_BYTES);
    const rfx_search_offer_ui_t offer = offer_state();
    CHECK(offer.enabled == 1 && offer.available == 3 && offer.focus == 1);
    CHECK(bar().search_capacity == 1 && bar().search_remaining == 1);
    press(RFX_BTN_INTERACT);
    CHECK(menu_state().menu_page == RFX_MENU_SEARCH_OFFER);
    frame(0, -1, 0, 0);
    press(RFX_BTN_CONFIRM);
    CHECK(render.coins == 150 && bar().search_remaining == 0 && offer_state().available == 0);

    stage1_profile();
    init(RFX_RULESET_CLASSIC_101, 42, false, true);
    import_profile(HEADER);
    interact(0, 0, 1);
    CHECK(render.scene_mode == RFX_SCENE_TABLETOP);
    for (unsigned i = 0; i < 6000 && menu_state().menu_page != RFX_MENU_RULE_SUGGEST; ++i) {
        const rfx_hud_state_t h = hud();
        CHECK(h.match_phase != RFX_PHASE_MATCH_OVER);
        advance_femme_duel(h);
    }
    CHECK(menu_state().menu_page == RFX_MENU_RULE_SUGGEST);
    CHECK((ui_extra().active_cutin_kind & 0x0fu) == 0);
    const rfx_hud_state_t h = hud();
    const uint8_t r1 = h.active_rule_id;
    const unsigned cost = h.active_rule_swap_cost, c0 = render.coins;
    CHECK(r1 && cost && c0 >= cost);
    CHECK(openreflux_ada_menu_pointer(0, RFX_POINTER_ACTIVATE) == RFX_OK);
    idle();
    CHECK(menu_state().menu_page == RFX_MENU_RULE_SUGGEST);
    CHECK(render.coins == c0 - cost && hud().active_rule_id != r1);
    CHECK(openreflux_ada_menu_pointer(1, RFX_POINTER_ACTIVATE) == RFX_OK);
    idle();
    CHECK(menu_state().menu_page == RFX_MENU_CLOSED);
    CHECK((ui_extra().active_cutin_kind & 0x0fu) != 0);
}

int main(int argc, char **argv)
{
    const bool with_pak = argc == 3 && !strcmp(argv[1], "--pak");
    if (argc != 1 && !with_pak) {
        fprintf(stderr, "Usage: %s [--pak path]\n", argv[0]);
        return EXIT_FAILURE;
    }
    openreflux_init();
    if (with_pak) CHECK(rfx_mmap_open_ro(argv[2], &pak));
#if defined(__linux__)
    g_armed = true;
#endif
    test_stage5_skip_bribes();
    test_bar_search_capacity();
    test_blessed_and_rank_v();
    test_femme_skills_parity();
    if (with_pak) test_pak_parity();
#if defined(__linux__)
    CHECK(g_post_boot_allocs == 0);
    g_armed = false;
#endif
    if (with_pak) rfx_mmap_close(&pak);
    puts("PASS: full UE5 parity suite");
    return 0;
}

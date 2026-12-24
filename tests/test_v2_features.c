#include "../include/openreflux_bridge.h"
#include "rfx_platform.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static_assert(sizeof(rfx_bar_soul_ui_t) == 16, "bar soul UI ABI");
static_assert(sizeof(rfx_v2_state_t) == 128, "v2 state ABI");
static_assert(sizeof(rfx_host_settings_t) == 12, "host settings ABI");
static_assert(offsetof(rfx_host_settings_t, visual_shader_mode) == 9, "shader mode ABI");
static_assert(RFX_SAVE_BYTES == 2560, "save size ABI");

extern void openreflux_init(void);

alignas(max_align_t) static uint8_t arena[RFX_ARENA_BYTES];
static uint8_t blob[RFX_SAVE_BYTES];
static const uint64_t seed = 42;
static const uint32_t daily_date = 20261224;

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

/* Offsets from OpenReflux.Save.Encode_Save and Put_Core. */
enum {
    SAVE_VERSION = 4,
    SAVE_CRC = 12,
    SAVE_PAYLOAD = 0x10,
    SAVE_STAT_OFFER = 0x2e,
    SAVE_BUFF_OFFER = 0x2f,
    SAVE_CURSED_OFFER_CLAIMED = 0x30,
    SAVE_COINS = 0x46,
    SAVE_EARNED_CURSED = 0x5e,
    SAVE_EARNED_VIRTUE = 0x60,
    SAVE_TROPHIES = 0xb8,
    SAVE_ACTIVE_CURSED = 0xc0 + 62,
    SAVE_ACTIVE_VIRTUE = 0xc0 + 65,
    SAVE_SEARCH_AFTER_LOSS = 0xc0 + 85,
    PUZZLE_COUNT = 24,
    MIN_SOLVED_PUZZLES = 6,
};

static void init(const uint8_t *save, uint64_t run_seed)
{
    CHECK(openreflux_ada_init(arena, sizeof arena, RFX_RULESET_EXTENDED,
                             run_seed, save, save ? RFX_SAVE_BYTES : 0) == RFX_OK);
}

static void action(enum rfx_v2_cmd cmd, uint8_t arg)
{
    CHECK(openreflux_ada_v2_action(cmd, arg, 0, 0) == RFX_OK);
}

static void set_date(uint32_t date)
{
    CHECK(openreflux_ada_v2_action(RFX_V2_SET_DATE, 0, 0, date) == RFX_OK);
}

static rfx_v2_state_t query_v2(void)
{
    rfx_v2_state_t state = {0};
    CHECK(openreflux_ada_query_v2(&state) == RFX_OK);
    return state;
}

static rfx_hud_state_t query_hud(void)
{
    rfx_hud_state_t hud = {0};
    CHECK(openreflux_ada_query_hud(&hud, sizeof hud) == RFX_OK);
    return hud;
}

static rfx_bar_soul_ui_t query_bar_soul(void)
{
    rfx_bar_soul_ui_t soul = {0};
    CHECK(openreflux_ada_query_bar_soul(&soul) == RFX_OK);
    return soul;
}

static rfx_render_state_t tick(uint32_t buttons, uint8_t slot)
{
    const rfx_input_frame_t input = {.buttons_pressed = buttons, .cursor_slot = slot};
    rfx_render_state_t render = {0};
    CHECK(openreflux_ada_tick_60hz(&input, &render) == RFX_OK);
    return render;
}

static void press(uint32_t button, uint8_t slot)
{
    tick(0, slot);
    tick(button, slot);
}

static void write_le(uint8_t *dest, uint32_t value, size_t length)
{
    for (size_t i = 0; i < length; ++i) {
        dest[i] = (uint8_t)value;
        value >>= 8;
    }
}

static void export_save(void)
{
    CHECK(openreflux_ada_export_save(blob, sizeof blob) == RFX_OK);
}

static void load_patched_save(void)
{
    uint32_t crc = UINT32_MAX;
    for (size_t i = SAVE_PAYLOAD; i < sizeof blob; ++i) {
        crc ^= blob[i];
        for (unsigned bit = 0; bit < 8; ++bit) {
            crc = (crc >> 1) ^ ((crc & 1u) ? UINT32_C(0x82f63b78) : 0);
        }
    }
    write_le(blob + SAVE_CRC, ~crc, 4);
    init(blob, seed);
}

static void check_save_versions(void)
{
    set_date(daily_date);
    action(RFX_V2_SET_AI, 2);
    action(RFX_V2_SET_CLOCK, 12);
    action(RFX_V2_TOGGLE_MUTATOR, 0);
    action(RFX_V2_TOGGLE_MUTATOR, 5);
    export_save();
    CHECK(blob[SAVE_VERSION] == 5);

    init(blob, seed);
    const rfx_v2_state_t v2 = query_v2();
    CHECK(v2.ai_personality == 2);
    CHECK(v2.speed_clock_sec == 12);
    CHECK(v2.mutator_mask == (1u | 32u));
    CHECK(v2.daily_ymd == daily_date);

    init(NULL, seed);
    export_save();
    CHECK(blob[SAVE_VERSION] < 5);
    write_le(blob + SAVE_VERSION, 4, 2);
    load_patched_save();
    puts("PASS: save v5 round trip and v4 backward compatibility");
}

static void check_bar_scene(void)
{
    init(NULL, seed);
    rfx_game_menu_state_t menu = {0};
    for (uint8_t page = RFX_MENU_EXTRAS_HUB; page <= RFX_MENU_TROPHIES; ++page) {
        action(RFX_V2_OPEN_MENU, page);
        CHECK(openreflux_ada_query_menu(&menu) == RFX_OK);
        CHECK(menu.menu_page == page);
        action(RFX_V2_OPEN_MENU, 0);
        CHECK(openreflux_ada_query_menu(&menu) == RFX_OK);
        CHECK(menu.menu_page == RFX_MENU_CLOSED);
    }

    const rfx_hud_state_t baseline = query_hud();
    const rfx_bar_soul_ui_t base_soul = query_bar_soul();
    CHECK(base_soul.virtue_max_bonus == 0 && base_soul.cursed_max_bonus == 0);
    export_save();

    blob[SAVE_EARNED_VIRTUE] = 2;
    blob[SAVE_ACTIVE_VIRTUE] = 2;
    load_patched_save();
    const rfx_hud_state_t virtue = query_hud();
    CHECK(virtue.earned_hand_capacity == baseline.earned_hand_capacity);
    CHECK(virtue.earned_player_max_intox == baseline.earned_player_max_intox + 10);
    CHECK(query_bar_soul().virtue_max_bonus == 10);

    blob[SAVE_EARNED_VIRTUE] = 0;
    blob[SAVE_ACTIVE_VIRTUE] = 0;
    const int cursed_bonus[] = {0, 5, 13, 25};
    for (uint8_t count = 1; count <= 3; ++count) {
        blob[SAVE_EARNED_CURSED] = count;
        blob[SAVE_ACTIVE_CURSED] = count;
        load_patched_save();
        const rfx_hud_state_t cursed = query_hud();
        CHECK(cursed.earned_hand_capacity == baseline.earned_hand_capacity);
        CHECK(cursed.earned_player_max_intox ==
              baseline.earned_player_max_intox + cursed_bonus[count]);
        CHECK(query_bar_soul().cursed_max_bonus == cursed_bonus[count]);
    }

    blob[SAVE_EARNED_CURSED] = 0;
    blob[SAVE_ACTIVE_CURSED] = 0;
    write_le(blob + SAVE_VERSION, 5, 2);
    write_le(blob + SAVE_COINS, 500, 2);
    blob[SAVE_STAT_OFFER] = 1;
    blob[SAVE_BUFF_OFFER] = 2;
    blob[SAVE_CURSED_OFFER_CLAIMED] = 0;
    load_patched_save();
    const rfx_bar_soul_ui_t offers = query_bar_soul();
    CHECK(offers.stat_soul_id == 1 && offers.buff_soul_id == 2);
    CHECK(offers.stat_spot_mask == (1u | 2u | 4u));

    blob[SAVE_SEARCH_AFTER_LOSS] = 1;
    load_patched_save();
    const rfx_bar_soul_ui_t after_loss = query_bar_soul();
    CHECK(after_loss.stat_spot_mask == 8u);
    CHECK(after_loss.cursed_soul_tier == 1);
    puts("PASS: v2 menus, Bar Scene stat parity, and soul offers");
}

static void check_relic_shop(void)
{
    init(NULL, seed);
    export_save();
    write_le(blob + SAVE_COINS, 500, 2);
    load_patched_save();

    action(RFX_V2_REROLL_SHOP, 0);
    const uint8_t relic = query_v2().shop_relics[0];
    CHECK(relic != 0);
    action(RFX_V2_BUY_RELIC, 0);
    const rfx_v2_state_t v2 = query_v2();
    CHECK(v2.equipped_relics[0] == relic ||
          v2.equipped_relics[1] == relic ||
          v2.equipped_relics[2] == relic);
    const unsigned shop_trophies = (1u << 5) | (1u << 6);
    CHECK((v2.trophies_mask & shop_trophies) == shop_trophies);
    puts("PASS: relic shop reroll, purchase, equip, and trophies");
}

static bool try_puzzle_move(uint32_t card_button, uint8_t target, uint8_t glass)
{
    action(RFX_V2_RESET_PUZZLE, 0);
    if (card_button != 0) {
        press(card_button, target);
    }
    if (query_hud().match_phase == RFX_PHASE_PREP_CARDS) {
        press(RFX_BTN_CONFIRM, glass);
    }
    const rfx_hud_state_t hud = query_hud();
    if (hud.match_phase == RFX_PHASE_GLASS_PICK && glass < hud.tray_count &&
        (hud.tray_consumed_mask & (1u << glass)) == 0) {
        press(RFX_BTN_CONFIRM, glass);
    }

    for (unsigned frame = 0; frame < 240; ++frame) {
        const uint8_t status = query_v2().puzzle_status;
        if (status != 0 || query_hud().match_outcome != 0) {
            return status == 1;
        }
        tick(0, glass);
    }
    return query_v2().puzzle_status == 1;
}

static bool solve_puzzle(void)
{
    const rfx_hud_state_t start = query_hud();
    for (uint8_t glass = 0; glass < start.tray_count; ++glass) {
        if (try_puzzle_move(0, 0, glass)) return true;
    }
    for (uint8_t card = 0; card < start.hand_count; ++card) {
        for (uint8_t target = 0; target < start.tray_count; ++target) {
            for (uint8_t glass = 0; glass < start.tray_count; ++glass) {
                if (try_puzzle_move(RFX_BTN_CARD(card), target, glass)) return true;
            }
        }
    }
    return false;
}

static void check_puzzles(void)
{
    init(NULL, seed);
    for (uint8_t index = 1; index <= PUZZLE_COUNT; ++index) {
        action(RFX_V2_START_PUZZLE, index);
        const rfx_v2_state_t v2 = query_v2();
        CHECK(v2.run_kind == 1);
        CHECK(v2.puzzle_index == index && v2.puzzle_total == PUZZLE_COUNT);
        CHECK(query_hud().match_phase == RFX_PHASE_PREP_CARDS);
        CHECK(v2.puzzle_hint_open == 0);
        action(RFX_V2_TOGGLE_HINT, 0);
        CHECK(query_v2().puzzle_hint_open == 1);
        action(RFX_V2_TOGGLE_HINT, 0);
        CHECK(query_v2().puzzle_hint_open == 0);
        action(RFX_V2_TOGGLE_HINT, 0);
        action(RFX_V2_RESET_PUZZLE, 0);
        const rfx_v2_state_t reset = query_v2();
        CHECK(reset.puzzle_index == index);
        CHECK(reset.puzzle_status == 0 && reset.puzzle_hint_open == 0);
        CHECK(query_hud().match_phase == RFX_PHASE_PREP_CARDS);
    }
    puts("PASS: all 24 puzzle starts, hints, and resets");

    uint32_t solved_mask = 0;
    unsigned solved_count = 0;
    for (uint8_t index = 1; index <= PUZZLE_COUNT && solved_count < MIN_SOLVED_PUZZLES;
         ++index) {
        action(RFX_V2_START_PUZZLE, index);
        if (solve_puzzle()) {
            solved_mask |= UINT32_C(1) << (index - 1);
            ++solved_count;
            CHECK((query_v2().puzzle_solved_mask & solved_mask) == solved_mask);
        }
    }
    CHECK(solved_count >= MIN_SOLVED_PUZZLES);
    export_save();
    init(blob, seed);
    CHECK((query_v2().puzzle_solved_mask & solved_mask) == solved_mask);
    printf("PASS: %u puzzles solved and persisted in the save\n", solved_count);
}

static void check_daily_seed(void)
{
    init(NULL, seed);
    set_date(daily_date);
    action(RFX_V2_START_DAILY, 0);
    const rfx_render_state_t first = tick(0, 0);
    const rfx_hud_state_t first_hud = query_hud();
    const uint16_t first_coins = first.coins;
    CHECK(query_v2().daily_ymd == daily_date);
    CHECK(first_hud.match_phase == RFX_PHASE_LINEUP_AND_CHANGE);
    CHECK(first_hud.tray_count > 0);

    init(NULL, seed + 1);
    set_date(daily_date);
    action(RFX_V2_START_DAILY, 0);
    const rfx_render_state_t second = tick(0, 0);
    const rfx_hud_state_t second_hud = query_hud();
    CHECK(second_hud.match_phase == RFX_PHASE_LINEUP_AND_CHANGE);
    CHECK(second_hud.tray_count == first_hud.tray_count);
    CHECK(memcmp(first_hud.tray_drink_ids, second_hud.tray_drink_ids,
                 sizeof first_hud.tray_drink_ids) == 0);
    CHECK(second.player_max_intox == first.player_max_intox);
    CHECK(second.femme_max_intox == first.femme_max_intox);

    init(NULL, seed);
    export_save();
    write_le(blob + SAVE_VERSION, 5, 2);
    write_le(blob + SAVE_COINS, 500, 2);
    load_patched_save();
    action(RFX_V2_REROLL_SHOP, 0);
    CHECK(query_v2().shop_relics[0] != 0);
    action(RFX_V2_BUY_RELIC, 0);
    const rfx_v2_state_t boosted_before = query_v2();
    const rfx_hud_state_t story_before = query_hud();
    const uint8_t original_ruleset = story_before.ruleset_mode;
    const uint16_t original_coins = tick(0, 0).coins;
    const uint8_t original_relic = boosted_before.equipped_relics[0];
    set_date(daily_date);
    action(RFX_V2_START_DAILY, 0);
    const rfx_render_state_t boosted = tick(0, 0);
    const rfx_hud_state_t boosted_hud = query_hud();
    CHECK(boosted.player_max_intox == first.player_max_intox);
    CHECK(boosted.femme_max_intox == first.femme_max_intox);
    CHECK(memcmp(boosted_hud.tray_drink_ids, first_hud.tray_drink_ids,
                 sizeof first_hud.tray_drink_ids) == 0);
    CHECK(boosted.coins == first_coins && boosted.coins == 100);
    export_save();
    init(blob, seed);
    const rfx_hud_state_t reloaded_story = query_hud();
    CHECK(reloaded_story.ruleset_mode == original_ruleset);
    CHECK(tick(0, 0).coins == original_coins);
    CHECK(query_v2().equipped_relics[0] == original_relic);

    init(NULL, seed);
    set_date(20261225);
    action(RFX_V2_START_DAILY, 0);
    CHECK(query_v2().daily_ymd == 20261225);
    puts("PASS: daily lineup and intoxication caps repeat for the same date");
}

static void check_custom_clock(void)
{
    init(NULL, seed);
    action(RFX_V2_TOGGLE_MUTATOR, 0);
    action(RFX_V2_TOGGLE_MUTATOR, 5);
    action(RFX_V2_SET_AI, 1);
    action(RFX_V2_SET_CLOCK, 8);
    action(RFX_V2_START_CUSTOM, 0);
    const rfx_v2_state_t start = query_v2();
    const uint8_t start_phase = query_hud().match_phase;
    CHECK(start.run_kind == 3 && start.ai_personality == 1);
    CHECK(start.mutator_mask == (1u | 32u));
    CHECK(start.speed_clock_sec == 8 && start.turn_clock_ms == 8000);

    for (unsigned frame = 0; frame < 60; ++frame) tick(0, 0);
    const uint16_t remaining = query_v2().turn_clock_ms;
    for (unsigned frame = 60; frame < 520; ++frame) tick(0, 0);
    CHECK(remaining > 0 && remaining < start.turn_clock_ms);
    CHECK(query_hud().match_phase != start_phase);
    puts("PASS: custom run speed clock counts down and advances the phase");
}

static void check_endless_and_party_modes(void)
{
    init(NULL, seed);
    action(RFX_V2_START_ENDLESS, 0);
    const rfx_render_state_t render = tick(0, 0);
    CHECK(query_v2().run_kind == 4 && render.femme_max_intox > 0);
    bool pitstop_won = false;
    for (uint64_t attempt = 0; attempt < 16 && !pitstop_won; ++attempt) {
        init(NULL, seed + attempt);
        action(RFX_V2_START_ENDLESS, 0);
        rfx_render_state_t tick_state = tick(0, 0);
        for (unsigned frame = 0; frame < 600 && !pitstop_won; ++frame) {
            rfx_hud_state_t endless_hud = query_hud();
            if (query_v2().restroom_pitstop_open == 1) {
                pitstop_won = true;
                break;
            }
            if (tick_state.scene_mode == RFX_SCENE_TITLE) break;
            if (endless_hud.match_phase == RFX_PHASE_LINEUP_AND_CHANGE ||
                endless_hud.match_phase == RFX_PHASE_PREP_CARDS ||
                endless_hud.match_phase == RFX_PHASE_MATCH_OVER) {
                tick_state = tick((frame & 1u) ? RFX_BTN_CONFIRM : 0, 0);
            } else if (endless_hud.match_phase == RFX_PHASE_GLASS_PICK) {
                uint8_t best_slot = UINT8_MAX;
                for (uint8_t i = 0; i < endless_hud.tray_count; ++i) {
                    if ((endless_hud.tray_consumed_mask & (1u << i)) != 0) continue;
                    if (best_slot == UINT8_MAX ||
                        ((endless_hud.tray_revealed_mask & (1u << i)) != 0 &&
                         (endless_hud.tray_revealed_mask & (1u << best_slot)) == 0) ||
                        (((endless_hud.tray_revealed_mask & (1u << i)) != 0) ==
                         ((endless_hud.tray_revealed_mask & (1u << best_slot)) != 0) &&
                         endless_hud.tray_intox_delta[i] < endless_hud.tray_intox_delta[best_slot])) {
                        best_slot = i;
                    }
                }
                if (best_slot != UINT8_MAX)
                    tick_state = tick((frame & 1u) ? RFX_BTN_CONFIRM : 0, best_slot);
                else
                    tick_state = tick(0, 0);
            } else {
                tick_state = tick(0, 0);
            }
        }
    }
    CHECK(pitstop_won);
    action(RFX_V2_PITSTOP_CHOICE, 3);
    rfx_game_menu_state_t menu = {0};
    CHECK(openreflux_ada_query_menu(&menu) == RFX_OK);
    CHECK(menu.menu_page == RFX_MENU_RELIC_SHOP);
    action(RFX_V2_OPEN_MENU, 0);
    CHECK(openreflux_ada_query_menu(&menu) == RFX_OK);
    CHECK(menu.menu_page == RFX_MENU_CLOSED);
    CHECK(tick(0, 0).scene_mode == RFX_SCENE_TABLETOP);
    CHECK(query_hud().match_phase == RFX_PHASE_LINEUP_AND_CHANGE);
    puts("PASS: Endless Last Call");

    init(NULL, seed);
    action(RFX_V2_START_REVERSE_BOSS, 0);
    CHECK(query_v2().reverse_boss_active == 1);
    action(RFX_V2_REVERSE_BLUFF, 2);
    rfx_hud_state_t hud = query_hud();
    for (unsigned frame = 0; frame < 240 &&
         hud.match_phase != RFX_PHASE_RESOLUTION_AND_RULES; ++frame) {
        tick(0, 0);
        hud = query_hud();
    }
    CHECK(hud.match_phase == RFX_PHASE_RESOLUTION_AND_RULES);
    uint8_t slot = 0;
    while (slot < hud.tray_count && (hud.tray_consumed_mask & (1u << slot)) != 0) {
        ++slot;
    }
    CHECK(slot < hud.tray_count);
    /* Reverse glass commands number tray slots from one. */
    action(RFX_V2_REVERSE_GLASS_PICK, slot + 1);
    puts("PASS: Play-as-Femme Reverse Boss bluff and glass pick");

    init(NULL, seed);
    action(RFX_V2_START_PASS_PLAY, 0);
    CHECK(query_v2().pass_play_turn == 3);
    action(RFX_V2_PASS_PLAY_READY, 0);
    CHECK(query_v2().pass_play_turn == 0);
    puts("PASS: Pass-and-Play ready handoff");
}

static void check_crowd_vote(void)
{
    init(NULL, seed);
    const rfx_pvp_cmd_t join = {
        .msg_type = 1,
        .seat_id = 1,
        .session_token = query_hud().pvp_pin,
    };
    CHECK(openreflux_ada_apply_pvp_cmd(&join) == RFX_OK);

    char json[4096];
    size_t length = 0;
    CHECK(openreflux_ada_build_pvp_json(join.seat_id, json, sizeof json, &length) == RFX_OK);
    CHECK(length > 0 && length < sizeof json && json[length] == '\0');
    CHECK(strstr(json, "\"crowd_votes\"") != NULL);
    puts("PASS: Crowd Vote field in PvP session JSON");
}

static void check_shader_lock(void)
{
    init(NULL, seed);
    set_date(daily_date);
    CHECK(query_v2().trophies_mask == 0);
    CHECK(openreflux_ada_v2_action(RFX_V2_SET_SHADER, 2, 0, 0) == RFX_NOT_READY);
    action(RFX_V2_SET_SHADER, 0);
    CHECK(openreflux_ada_v2_action(RFX_V2_SET_SHADER, 1, 0, 0) == RFX_NOT_READY);

    export_save();
    write_le(blob + SAVE_VERSION, 5, 2);
    write_le(blob + SAVE_TROPHIES, 1, 2);
    load_patched_save();
    action(RFX_V2_SET_SHADER, 1);
    CHECK(query_v2().visual_shader_mode == 1);
    puts("PASS: shader lock and trophy unlock");
}

static void check_pak(const char *path)
{
    rfx_mapped_file_t pak = {0};
    CHECK(rfx_mmap_open_ro(path, &pak));
    const rfx_mmap_view_t view = {.base_ptr = pak.data, .byte_length = pak.size};
    CHECK(openreflux_ada_mount_pak(&view) == RFX_OK);
    query_bar_soul();
    rfx_mmap_close(&pak);
    puts("PASS: pak mount and Bar Scene soul query");
}

int main(int argc, char **argv)
{
    openreflux_init();
    init(NULL, seed);
#if defined(__linux__)
    g_armed = true;
#endif
    puts("PASS: v2 ABI layouts");

    check_save_versions();
    check_bar_scene();
    check_relic_shop();
    check_puzzles();
    check_daily_seed();
    check_custom_clock();
    check_endless_and_party_modes();
    check_crowd_vote();
    check_shader_lock();
    if (argc >= 2) check_pak(argv[1]);

#if defined(__linux__)
    CHECK(g_post_boot_allocs == 0);
    puts("PASS: zero post-boot allocator calls");
#endif
    return 0;
}

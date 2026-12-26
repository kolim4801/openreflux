#ifndef OPENREFLUX_BRIDGE_H
#define OPENREFLUX_BRIDGE_H

#include <limits.h>
#include <stddef.h>
#include <stdint.h>

#define RFX_MAX_TRAY_SLOTS 5
#define RFX_MAX_HAND_CARDS 10
#define RFX_SAVE_BYTES 2560
#define RFX_SAVE_LUST_TIP_OFFSET 0x2cu
#define RFX_SAVE_ACTIVE_KEYS_OFFSET 0x102u
#define RFX_SAVE_TRICK_RANKS_OFFSET 0x69u
#define RFX_SNAPSHOT_SLOTS 8
#define RFX_ENDING_COUNT 11
#define RFX_ARENA_BYTES (4u * 1024u * 1024u)

#define RFX_SFX_UI_MOVE (1u << 0)
#define RFX_SFX_UI_CONFIRM (1u << 1)
#define RFX_SFX_UI_CANCEL (1u << 2)
#define RFX_SFX_CARD (1u << 3)
#define RFX_SFX_GLASS (1u << 4)
#define RFX_SFX_DRINK (1u << 5)
#define RFX_SFX_RULE (1u << 6)
#define RFX_SFX_WIN (1u << 7)
#define RFX_SFX_LOSS (1u << 8)
#define RFX_SFX_ENDING (1u << 9)
#define RFX_SFX_CHEERS (1u << 10)
#define RFX_SFX_PLAYER_GLASS (1u << 11)
#define RFX_SFX_FOCUS_GLASS (1u << 12)
#define RFX_SFX_PUT_GLASS (1u << 13)
#define RFX_SFX_FIRST_WIN (1u << 14)
#define RFX_SFX_COUNT 15
#define RFX_SFX_PCM_BASE 40u

#define RFX_UI_ODDS_HUD (1u << 0)
#define RFX_UI_STOOL_MODAL (1u << 1)
#define RFX_UI_FINAL_GLASSES (1u << 2)
#define RFX_UI_ENDING_OVERLAY (1u << 3)
#define RFX_UI_BAR_DIALOGUE (1u << 4)
#define RFX_UI_OPENING_AVAILABLE (1u << 5)
#define RFX_UI_OPENING_PLAYING (1u << 6)
#define RFX_UI_QUIT_REQUESTED (1u << 7)

enum rfx_ruleset_mode : uint8_t {
    RFX_RULESET_CLASSIC_101 = 0,
    RFX_RULESET_EXTENDED = 1,
};

enum rfx_menu_page : uint8_t {
    RFX_MENU_CLOSED,
    RFX_MENU_PAUSE,
    RFX_MENU_SETTINGS,
    RFX_MENU_RETURN_TO_TITLE,
    RFX_MENU_QUIT,
    RFX_MENU_RESTORE_ERROR,
    RFX_MENU_TRICKS,
    RFX_MENU_TRICK_DETAIL,
    RFX_MENU_PROGRESS,
    RFX_MENU_SEARCH_OFFER,
    RFX_MENU_DIFFICULTY = 10,
    RFX_MENU_TIPS = 11,
    RFX_MENU_CREDITS = 12,
    RFX_MENU_LANGUAGE = 13,
    RFX_MENU_BAD_END_CHOICE = 14,
    RFX_MENU_RULE_SUGGEST = 15,
    RFX_MENU_PROLOGUE_SKIP = 16,
    RFX_MENU_AUDIO_VIDEO = 17,
    RFX_MENU_EXTRAS_HUB = 18,
    RFX_MENU_RELIC_SHOP = 19,
    RFX_MENU_PUZZLE_SELECT = 20,
    RFX_MENU_DAILY_CHALLENGE = 21,
    RFX_MENU_CUSTOM_RUN = 22,
    RFX_MENU_ENDLESS_SETUP = 23,
    RFX_MENU_PARTY_SETUP = 24,
    RFX_MENU_TROPHIES = 25
};

enum rfx_v2_cmd : uint8_t {
    RFX_V2_OPEN_MENU = 1,
    RFX_V2_SET_DATE = 2,
    RFX_V2_START_PUZZLE = 3,
    RFX_V2_RESET_PUZZLE = 4,
    RFX_V2_TOGGLE_HINT = 5,
    RFX_V2_START_DAILY = 6,
    RFX_V2_START_CUSTOM = 7,
    RFX_V2_START_ENDLESS = 8,
    RFX_V2_START_REVERSE_BOSS = 9,
    RFX_V2_START_PASS_PLAY = 10,
    RFX_V2_BUY_RELIC = 11,
    RFX_V2_REROLL_SHOP = 12,
    RFX_V2_SET_SHADER = 13,
    RFX_V2_SET_AI = 14,
    RFX_V2_SET_ASCENSION = 15,
    RFX_V2_TOGGLE_MUTATOR = 16,
    RFX_V2_SET_CLOCK = 17,
    RFX_V2_PITSTOP_CHOICE = 18,
    RFX_V2_PASS_PLAY_READY = 19,
    RFX_V2_REVERSE_RULE_PICK = 20,
    RFX_V2_REVERSE_GLASS_PICK = 21,
    RFX_V2_REVERSE_BLUFF = 22
};

enum rfx_render_resolution : uint8_t {
    RFX_RES_NATIVE,
    RFX_RES_720P,
    RFX_RES_540P,
    RFX_RES_360P,
    RFX_RES_216P
};

enum rfx_pointer_action : uint8_t {
    RFX_POINTER_FOCUS,
    RFX_POINTER_ACTIVATE,
    RFX_POINTER_LEFT,
    RFX_POINTER_RIGHT,
    RFX_POINTER_BACK,
    RFX_POINTER_RESOLUTION_BASE /* Add a value from enum rfx_render_resolution. */
};
#define RFX_POINTER_NO_ROW UINT8_MAX

enum rfx_scene_mode : uint8_t {
    RFX_SCENE_TITLE = 0,
    RFX_SCENE_TABLETOP = 1,
    RFX_SCENE_BAR3D = 2,
    RFX_SCENE_RESTROOM3D = 3,
    RFX_SCENE_ROOM3D = 4,
    RFX_SCENE_FLOWCHART = 5,
    RFX_SCENE_PROLOGUE = 6,
    RFX_SCENE_PROLOGUE_WALK = 7,
    RFX_SCENE_PAINTING = 8,
};

enum rfx_drink_id : uint8_t {
    RFX_DRINK_NONE = 0,
    RFX_DRINK_HELLMOUTH = 1,
    RFX_DRINK_HELLQUILA = 2,
    RFX_DRINK_WATER = 3,
    RFX_DRINK_HELLSPIRYTUS = 4,
    RFX_DRINK_LUCIFABSINTHE = 5,
    RFX_DRINK_BELPHEMEAD = 6,
    RFX_DRINK_ASMORETTO = 7,
    RFX_DRINK_SATAVODKA = 8,
    RFX_DRINK_MAMMOTREAU = 9,
    RFX_DRINK_LEVIAVIT = 10,
    RFX_DRINK_BEELZEBOURBON = 11,
    RFX_DRINK_ASTAQUILA = 12,
};

enum rfx_card_id : uint8_t {
    RFX_CARD_NONE = 0,
    RFX_CARD_CHECK = 1,
    RFX_CARD_COOL_OFF = 2,
    RFX_CARD_DEMONS_BLESSING = 3,
    RFX_CARD_HEAVEN_OR_HELL = 4,
    RFX_CARD_DOPING = 5,
    RFX_CARD_RESETTING_SHOT = 6,
    RFX_CARD_DEMONS_LIVER = 7,
    RFX_CARD_BAD_BUZZ = 8,
    RFX_CARD_DOUBLE_FIST = 9,
    RFX_CARD_BELL_OF_CONFUSION = 10,
    RFX_CARD_BREAKTHROUGH = 11,
    RFX_CARD_PUKEY_KISS = 12,
};

enum rfx_rule_id : uint8_t {
    RFX_RULE_NONE = 0,
    RFX_RULE_DOUBLE = 1,
    RFX_RULE_TRIPLE = 2,
    RFX_RULE_WATER_CHASER = 3,
    RFX_RULE_HELLSPIRYTUS = 4,
    RFX_RULE_ASTAQUILA = 5,
    RFX_RULE_CHAOS_TRICK = 6,
    RFX_RULE_SUDDEN_DEATH = 7,
    RFX_RULE_BRAIN_FOG = 8,
    RFX_RULE_ARMAGEDDON = 9,
    RFX_RULE_LIMIT = 10,
    RFX_RULE_DEMONS_DECREE = 11,
    RFX_RULE_HANGOVER = 12,
    RFX_RULE_TRICK_TAX = 13,
    RFX_RULE_FEMMES_BLESSING = 14,
    RFX_RULE_LAST_CALL = 15,
};

enum rfx_ending_id : uint8_t {
    RFX_ENDING_PERDITION = 1,
    RFX_ENDING_SELF_POLLUTION = 2,
    RFX_ENDING_DARLING_DIED = 3,
    RFX_ENDING_PANDORAS_BOX = 4,
    RFX_ENDING_LUSSURIA = 5,
    RFX_ENDING_COCYTUS = 6,
    RFX_ENDING_BEHOLD_HELL_WITHIN = 7,
    RFX_ENDING_RIVEDER_LE_STELLE = 8,
    RFX_ENDING_GODDESS_REGAINED = 9,
    RFX_ENDING_PARADISE_LOST = 10,
    RFX_ENDING_TOAST_TO_HELL = 11,
};

enum rfx_match_phase : uint8_t {
    RFX_PHASE_LINEUP_AND_CHANGE = 0,
    RFX_PHASE_SHUFFLE_AND_CHEMISTRY = 1,
    RFX_PHASE_PREP_CARDS = 2,
    RFX_PHASE_GLASS_PICK = 3,
    RFX_PHASE_RESOLUTION_AND_RULES = 4,
    RFX_PHASE_MATCH_OVER = 5,
};

enum rfx_bluff_emote : uint8_t {
    RFX_BLUFF_NONE = 0,
    RFX_BLUFF_SMIRK = 1,
    RFX_BLUFF_BORED_LOW_ABV = 2,
    RFX_BLUFF_EXCITED_HIGH_ABV = 3,
    RFX_BLUFF_FLUSTERED = 4,
};

enum rfx_status : uint8_t {
    RFX_OK = 0,
    RFX_INVALID_ARGUMENT = 1,
    RFX_INVALID_DATA = 2,
    RFX_NOT_READY = 3,
    RFX_NOT_FOUND = 4,
    RFX_BUFFER_TOO_SMALL = 5,
};

#define RFX_BTN_CONFIRM   (UINT32_C(1) << 0)
#define RFX_BTN_CANCEL    (UINT32_C(1) << 1)
#define RFX_BTN_VIEW_HAND (UINT32_C(1) << 2)
#define RFX_BTN_ODDS_HUD  (UINT32_C(1) << 3)
#define RFX_BTN_CHANGE    (UINT32_C(1) << 4)
#define RFX_BTN_INTERACT  (UINT32_C(1) << 5)
#define RFX_BTN_FLOWCHART (UINT32_C(1) << 6)
#define RFX_BTN_MIRROR    (UINT32_C(1) << 7)

/* Pass a zero-based hand index in [0, RFX_MAX_HAND_CARDS) to RFX_BTN_CARD. */
#define RFX_BTN_CARD_BASE (UINT32_C(1) << 8)
#define RFX_BTN_CARD(slot) (RFX_BTN_CARD_BASE << (slot))

typedef struct {
    const uint8_t *base_ptr;
    size_t byte_length;
} rfx_mmap_view_t;

typedef struct {
    float move_x, move_y, look_yaw_delta, look_pitch_delta;
    uint32_t buttons_pressed;
    uint8_t cursor_slot;
    uint8_t turbo_hold;
} rfx_input_frame_t;

typedef struct {
    uint32_t reel_id;
    uint64_t start_idr_pts, end_pts, outcome_idr_pts;
    uint8_t loop_clip, playback_rate_q4;
} rfx_video_cue_t;

typedef struct {
    uint8_t msg_type, seat_id, arg_primary, arg_secondary;
    uint32_t session_token;
} rfx_pvp_cmd_t;

typedef struct {
    uint8_t scene_mode, prologue_light;
    int16_t player_intox, player_max_intox, femme_intox, femme_max_intox;
    uint16_t coins;
    uint8_t candles, tray_count, rim_glow_warn, prologue_walk_hint;
    float drunk_shader_pct, audio_muffle_pct, cam_pos[3], cam_yaw_rad, cam_pitch_rad;
    uint16_t prologue_sounds;
    union { uint8_t scene_blackout; uint8_t prologue_blackout; };
    uint8_t prologue_wave_frame;
    rfx_video_cue_t active_video;
} rfx_render_state_t;

/* Append new fields at the end. IDs of zero designate absent entries. */
typedef struct {
    uint8_t ruleset_mode, match_phase, story_level, round_index;
    uint8_t cursor_slot, tray_count, hand_count, active_rule_id;
    uint16_t active_rule_swap_cost;
    uint8_t tray_drink_ids[RFX_MAX_TRAY_SLOTS];
    int16_t tray_intox_delta[RFX_MAX_TRAY_SLOTS];
    uint8_t tray_revealed_mask, volatile_adjacency_mask;
    uint8_t coaster_fermentation_turns[RFX_MAX_TRAY_SLOTS];
    uint8_t hand_card_ids[RFX_MAX_HAND_CARDS];
    uint16_t prompt_id;
    uint8_t prompt_enabled, mirror_down_tuning;
    int16_t earned_player_max_intox, active_player_max_intox;
    uint8_t earned_hand_capacity, active_hand_capacity;
    uint8_t earned_card_levels[RFX_CARD_PUKEY_KISS];
    uint8_t active_card_levels[RFX_CARD_PUKEY_KISS];
    uint16_t ending_unlocked_mask;
    uint8_t selected_ending_id, snapshot_occupied_mask;
    uint32_t pvp_pin;
    uint8_t pvp_connected_mask, active_bluff_emote;
    uint8_t earned_seal_mask, active_seal_mask;
    uint8_t prologue_text_progress, prologue_comic;
    uint64_t earned_relic_mask, active_relic_mask;
    char seed_code[8];
    uint32_t audio_stem_id;
    uint8_t earned_cursed_count, active_cursed_count; /* 0..3 */
    uint8_t earned_lost_tier, active_lost_tier; /* 0..3 */
    uint8_t earned_candles, active_candles; /* 0..3 */
    uint8_t earned_virtue_count, active_virtue_count; /* 0..7 */
    uint8_t location_state; /* 0=Bar, 1=Restroom, 2=Restroom_Overkill_Pending, 3=Room */
    uint8_t triptych_progress; /* 0..3 */
    uint8_t bunny_spots_mask; /* 8 bits */
    uint8_t one_night_room_visits; /* 0..3 */
    uint8_t one_drink_chat_buff; /* 0/1 */
    uint8_t key_flags; /* bit0=Silver, bit1=Golden, bit2=Swallowed, bit3=Fragment */
    uint8_t tray_consumed_mask;
    uint8_t match_outcome; /* 0=ongoing, 1=win, 2=overkill_win, 3=loss, 4=overkill_loss, 5=self_pollution, 6=draw */
    uint8_t rule_gauge;
    uint8_t free_changes_left;
    uint8_t ui_cursor;
    uint8_t ui_flags; /* bit0=odds_hud_open, bit1=stool_choice_open, bit2=final_glasses_open, bit3=ending_overlay_open */
    uint16_t change_cost;
    uint16_t sfx_event_mask;
    uint16_t active_clip_id;
    uint8_t active_reel_id;
    uint8_t reaction_voice_id; /* One-shot voice event, zero when inactive. */
    uint8_t player_level, victory_wait;
    uint16_t player_xp, next_level_xp; /* Progress within this level. */
    uint8_t first_win_line;
    uint8_t search_after_loss; /* Selects the free-bar atmosphere after a loss. */
} rfx_hud_state_t;

static inline bool rfx_match_is_draw(const rfx_render_state_t *state, const rfx_hud_state_t *hud)
{
    /* The drink animation can delay the displayed player intoxication. */
    return hud->match_phase == RFX_PHASE_MATCH_OVER &&
           (hud->match_outcome == 6 || (state->player_intox >= state->player_max_intox &&
                                        state->femme_intox >= state->femme_max_intox));
}

typedef struct {
    enum rfx_menu_page menu_page;
    uint8_t menu_cursor, camera_speed, walking_speed, invert_camera_y;
    enum rfx_render_resolution render_resolution;
} rfx_game_menu_state_t;

typedef struct {
    uint8_t master_volume, bgm_volume, sfx_volume, voice_volume;
    uint8_t fullscreen, bloom_enabled, rumble_enabled, show_fps;
    uint8_t language_index, visual_shader_mode, room_reverb, pad2;
} rfx_host_settings_t;
static_assert(sizeof(rfx_host_settings_t) == 12, "rfx_host_settings_t size");
static_assert(offsetof(rfx_host_settings_t, visual_shader_mode) == 9, "shader mode ABI");

#define RFX_EXTRAS_REEL 7u
typedef struct {
    uint8_t active, ending_id, ue_ending_idx, heading_kind;
    uint8_t flags, fade_alpha, caption_y_pct, sfx_id;
    uint16_t panel_id, line_id, voice_id, title_line_id;
    uint16_t call_line_id, call_voice_id, page_index, page_count;
    uint8_t trick_sfx_card, pad0;
    uint16_t heading_line_id;
} rfx_ending_scene_t;
static_assert(sizeof(rfx_ending_scene_t) == 28, "rfx_ending_scene_t size");

typedef struct {
    uint8_t difficulty, turn_number, starting_cards, prev_player_level;
    uint8_t prev_max_intox, prev_hand_limit, prev_candles, language_index;
    uint8_t active_vfx_kind, active_vfx_slot, active_vfx_frame, active_cutin_kind;
    uint8_t cutin_sfx_pulse, challenge_base, challenge_specials, challenge_mult_x10;
    uint16_t challenge_bonus, ghost_icons_mask;
    uint32_t tips_unlocked_mask;
} rfx_ui_extra_state_t;
static_assert(sizeof(rfx_ui_extra_state_t) == 24, "rfx_ui_extra_state_t size");

enum rfx_soul_acquisition_phase : uint8_t {
    RFX_SOUL_INACTIVE, RFX_SOUL_PRAYING, RFX_SOUL_READY, RFX_SOUL_DRINKING, RFX_SOUL_RESULT,
    RFX_SOUL_KEY_GAP, RFX_SOUL_KEY_REVEAL
};

typedef struct {
    uint8_t enabled, available, focus, drink;
    uint16_t price; /* Key reveal phase uses this field for overlay opacity from 0 to 255. */
    enum rfx_soul_acquisition_phase acquisition;
    uint8_t sound_events, rank, key;
} rfx_search_offer_ui_t;
static_assert(sizeof(rfx_search_offer_ui_t) == 10, "search offer ABI");

typedef struct {
    uint8_t active_kind, soul_id, stat_spot_mask, focused_extra_spot;
    uint8_t stat_soul_id, buff_soul_id, cursed_soul_tier, next_round_buff_mask;
    uint16_t active_price;
    uint8_t search_remaining, search_capacity, virtue_max_bonus, cursed_max_bonus, pad0, pad1;
} rfx_bar_soul_ui_t;
static_assert(sizeof(rfx_bar_soul_ui_t) == 16 &&
              offsetof(rfx_bar_soul_ui_t, active_price) == 8, "bar soul ABI");

typedef struct {
    uint8_t run_kind, ascension_level, ascension_unlocked, ai_personality, ai_tell_emote, speed_clock_sec;
    uint16_t turn_clock_ms, mutator_mask;
    uint8_t active_rule2_id, visual_shader_mode, unlocked_shader_mask, puzzle_index;
    uint8_t puzzle_total, puzzle_status, puzzle_hint_open, reverse_boss_active;
    uint8_t pad_a[2];
    uint32_t puzzle_solved_mask;
    uint8_t pass_play_turn, crowd_vote_active, crowd_vote_counts[3], shop_relics[3];
    uint8_t shop_prices[3], equipped_relics[3], restroom_pitstop_open, run_grade;
    uint16_t run_score, endless_best_round;
    uint32_t daily_ymd;
    uint16_t daily_best_score, trophies_mask;
    char receipt_code[12];
    uint16_t hof_scores[8];
    uint8_t hof_meta[8], hof_rounds[8];
    uint8_t pad[32];
} rfx_v2_state_t;
static_assert(sizeof(rfx_v2_state_t) == 128, "v2 state size");
static_assert(offsetof(rfx_v2_state_t, turn_clock_ms) == 6 &&
              offsetof(rfx_v2_state_t, puzzle_solved_mask) == 20 &&
              offsetof(rfx_v2_state_t, run_score) == 40 &&
              offsetof(rfx_v2_state_t, daily_ymd) == 44 &&
              offsetof(rfx_v2_state_t, receipt_code) == 52 &&
              offsetof(rfx_v2_state_t, hof_scores) == 64 &&
              offsetof(rfx_v2_state_t, pad) == 96, "v2 state ABI");

typedef struct {
    uint8_t first, second, selected;
} rfx_key_dialogue_choice_t;
enum rfx_status openreflux_ada_query_key_choice(rfx_key_dialogue_choice_t *choice);

/*
 * Serialize calls on the host thread. Initialize the Ada library before use.
 * The host owns the max_align_t-aligned arena and any mounted mapping.
 * Keep the arena live until reinitialization and a mapping live until remount
 * or reinitialization. Views returned by the core borrow the mounted mapping.
 * Save bytes are optional on init. Pass NULL and zero for a fresh run.
 */
enum rfx_status openreflux_ada_init(void *arena, size_t arena_bytes,
                                  uint8_t ruleset_mode, uint64_t seed,
                                  const uint8_t *save_bytes, size_t save_length);
enum rfx_status openreflux_ada_mount_pak(const rfx_mmap_view_t *view);
enum rfx_status openreflux_ada_tick_60hz(const rfx_input_frame_t *input,
                                       rfx_render_state_t *render);
/* The host may use elapsed time for bar walking while input, menus and other scenes retain one tick. */
enum rfx_status openreflux_ada_tick_frame(const rfx_input_frame_t *input,
                                         rfx_render_state_t *out, float bar_walk_seconds);

enum rfx_status openreflux_ada_apply_pvp_cmd(const rfx_pvp_cmd_t *cmd);

/* out_length reports bytes excluding the NUL, including on BUFFER_TOO_SMALL. */
enum rfx_status openreflux_ada_build_pvp_json(uint8_t seat_id, char *buffer, size_t capacity,
                                            size_t *out_length);
enum rfx_status openreflux_ada_set_mirror_loadout(uint8_t cursed_count, uint8_t lost_tier,
                                                  uint8_t candles, uint8_t virtue_count);
/* Export writes exactly RFX_SAVE_BYTES bytes on success. */
enum rfx_status openreflux_ada_export_save(uint8_t *buffer, size_t capacity);
enum rfx_status openreflux_ada_save_revision(uint32_t *out_revision);
/*
 * Pass sizeof(*hud). Copy only complete fields that fit within hud_bytes.
 * Mask bits use zero-based slots, or ID minus one for endings/seals/relics.
 * Card levels also index by ID minus one. pvp_pin is a 4-digit decimal PIN
 * (0000..9999) with leading zeroes. seed_code holds eight ASCII bytes.
 */
enum rfx_status openreflux_ada_query_hud(rfx_hud_state_t *hud, size_t hud_bytes);
/* The current RPK texture for the player's hand, or 0 when no hand is shown. */
enum rfx_status openreflux_ada_query_player_hand(uint8_t *texture_id);
enum rfx_status openreflux_ada_query_menu(rfx_game_menu_state_t *menu);
uint8_t openreflux_ada_query_ending_scene(rfx_ending_scene_t *out);
uint8_t openreflux_ada_query_ui_extra(rfx_ui_extra_state_t *out);
/* Copies an SRO1 reference into a fresh isolated session after mounting the local pack. */
enum rfx_status openreflux_ada_mount_search_reference(const rfx_mmap_view_t *view);
/* Both persistent entry points accept OPF1 or legacy SRO1 on a fresh instance. */
enum rfx_status openreflux_ada_import_profile(const rfx_mmap_view_t *view);
enum rfx_status openreflux_ada_import_search_reference(const rfx_mmap_view_t *view);
enum rfx_status openreflux_ada_query_search_offer(rfx_search_offer_ui_t *offer);
enum rfx_status openreflux_ada_query_bar_soul(rfx_bar_soul_ui_t *out);
enum rfx_status openreflux_ada_query_v2(rfx_v2_state_t *out);
enum rfx_status openreflux_ada_v2_action(uint8_t cmd, uint8_t arg0, uint8_t arg1, uint32_t arg2);
enum rfx_status openreflux_ada_menu_pointer(uint8_t row, uint8_t action);
enum rfx_status openreflux_ada_set_render_resolution(uint8_t resolution);
enum rfx_status openreflux_ada_query_host_settings(rfx_host_settings_t *out);
enum rfx_status openreflux_ada_set_host_settings(const rfx_host_settings_t *in);
enum rfx_status openreflux_ada_load_snapshot(uint8_t slot);
enum rfx_status openreflux_ada_resolve_video_slice(const rfx_video_cue_t *cue,
                                                   rfx_mmap_view_t *slice);

static_assert(RFX_SAVE_BYTES == 2560, "save size");
static_assert(CHAR_BIT == 8 && sizeof(float) == 4, "scalar ABI");
static_assert(sizeof(enum rfx_ruleset_mode) == 1 && sizeof(enum rfx_scene_mode) == 1 &&
              sizeof(enum rfx_drink_id) == 1 && sizeof(enum rfx_card_id) == 1 &&
              sizeof(enum rfx_rule_id) == 1 && sizeof(enum rfx_ending_id) == 1 &&
              sizeof(enum rfx_match_phase) == 1 && sizeof(enum rfx_bluff_emote) == 1 &&
              sizeof(enum rfx_status) == 1, "enum ABI");
static_assert(sizeof(rfx_mmap_view_t) == 16 &&
              offsetof(rfx_mmap_view_t, byte_length) == 8, "mapping ABI");
static_assert(sizeof(rfx_input_frame_t) == 24 &&
              offsetof(rfx_input_frame_t, buttons_pressed) == 16 &&
              offsetof(rfx_input_frame_t, turbo_hold) == 21, "input ABI");
static_assert(sizeof(rfx_video_cue_t) == 40 &&
              offsetof(rfx_video_cue_t, start_idr_pts) == 8 &&
              offsetof(rfx_video_cue_t, playback_rate_q4) == 33, "video ABI");
static_assert(sizeof(rfx_pvp_cmd_t) == 8 &&
              offsetof(rfx_pvp_cmd_t, session_token) == 4, "PvP ABI");
static_assert(sizeof(rfx_render_state_t) == 88 &&
              offsetof(rfx_render_state_t, player_intox) == 2 &&
              offsetof(rfx_render_state_t, drunk_shader_pct) == 16 &&
              offsetof(rfx_render_state_t, prologue_sounds) == 44 &&
              offsetof(rfx_render_state_t, prologue_blackout) == 46 &&
              offsetof(rfx_render_state_t, prologue_wave_frame) == 47 &&
              offsetof(rfx_render_state_t, active_video) == 48, "render ABI");
static_assert(RFX_BTN_CARD(RFX_MAX_HAND_CARDS - 1) == (UINT32_C(1) << 17),
              "card button range");
static_assert(RFX_ENDING_TOAST_TO_HELL == RFX_ENDING_COUNT, "ending ID range");

#endif

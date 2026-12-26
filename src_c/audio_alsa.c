#define _DEFAULT_SOURCE
#include "rfx_platform.h"

#if defined(RFX_BACKEND_SDL3)
#include <SDL3/SDL.h>
#else
#include <alsa/asoundlib.h>
#include <sys/mman.h>
#include <unistd.h>
#endif
#include <errno.h>
#include <math.h>
#include <pthread.h>
#include <stddef.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>

#define AUDIO_FRAMES 800u
#define BAR_VOICE_MAX_FRAMES (20u * 48000u)
#define BAR_VOICE_ROW_BYTES 12u
#define WS_HOP 256u
#define WS_SEARCH 64
#define BATTLE_STEM_FIRST UINT32_C(0x10100)
#define BATTLE_STEM_END UINT32_C(0x10700)
#define REACTION_VOICE_BASE UINT32_C(0x30000)
#define EXTRA_SFX_BASE UINT32_C(0x80001)
#define EXTRA_SFX_COUNT 45u
#define BANTER_MAX_LINES 1024u
#define PI_F 3.14159265358979323846f

enum banter_event {
    BATTLE_START = 1, BOTTLE_WAIT, BOTTLE_CONFIRM, BOTTLE_CHANGE, TRICK_WAIT,
    TRICK_CARD, GLASS_WAIT, GLASS_SELECTED, CHEERS, FAM_RULE, DUEL_WIN, DUEL_DRAW, DUEL_LOSE,
    SYS_STARTUP = 14, SYS_NEWGAME, SYS_CONTINUE, SYS_PAUSE, SYS_SETTINGS, SYS_EXIT,
    BAR_GREETING, PAINTING_LINE
};

enum extra_sfx {
    SFX_BOTTLE_CHANGE = 1, SFX_RACK_DOWN, SFX_ROUND_START, SFX_CHALLENGE_BONUS,
    SFX_SWITCH_PHASE, SFX_FRAMEIN, SFX_FOCUS_HAND, SFX_CLICK_HAND, SFX_ROTATE_BOARD,
    SFX_JUDGE_BOTTLE_SLOTIN, SFX_NUMBER_UP = 12, SFX_NUMBER_DOWN, SFX_GAIN_COINS,
    SFX_LOSE_COINS, SFX_LEVEL_UP, SFX_OPEN_MENU = 18, SFX_SWITCH_TAB, SFX_OPEN_DIALOG = 20,
    SFX_DOOR_BELL = 22, SFX_CLICK_IMPORTANT, SFX_SIT_DOWN,
    SFX_FOOTSTEP_BAR_L = 27, SFX_FOOTSTEP_TOILET_L = 29,
    SFX_PLAYER_LIMIT = 31, SFX_PLAYER_VOMIT, SFX_EXTINGUISH_LIFE, SFX_TRICK_IGNITE,
    SFX_TRICK_SHATTER, SFX_TRICK_BLESSING, SFX_TRICK_SPIRYTUS, SFX_TRICK_WATER,
    SFX_TRICK_MADNESSBELL_FAIL = 39, SFX_COINTOSS_DECIDED = 40, SFX_TRICK_CARD_SERVE = 41,
    SFX_LEVEL4_OVERKILL_PUKE = 43, SFX_BLACKOUT = 44, SFX_PLAYER_VOMIT_TOILET = 45
};

struct pcm_effect {
    const uint8_t *data;
    size_t frames;
};

struct sfx_voice {
    struct pcm_effect pcm;
    size_t cursor;
    bool active;
};

/* Stereo delay lengths in samples at 48 kHz. */
#define ER_LEN 2048u
static const unsigned room_comb_len[2][4] = {{1557, 1617, 1491, 1422}, {1580, 1640, 1514, 1445}};
static const unsigned room_allpass_len[2][2] = {{225, 556}, {248, 579}};

struct room_dsp {
    float comb[2][4][1640], allpass[2][2][579];
    float comb_filter[2][4];
    float er_buf[2][ER_LEN];
    unsigned comb_pos[2][4], allpass_pos[2][2];
    unsigned er_pos[2];
    unsigned silent[2];
};

struct room_params {
    float feedback, damp, sfx_wet, voice_wet;
};

static const struct room_params room_presets[] = {
    [RFX_SCENE_BAR3D] = {0.78f, 0.42f, 0.22f, 0.07f},
    [RFX_SCENE_RESTROOM3D] = {0.85f, 0.20f, 0.32f, 0.14f},
    [RFX_SCENE_TABLETOP] = {0.66f, 0.48f, 0.12f, 0.03f},
};

struct rfx_audio_ctx {
    pthread_mutex_t lock;
#if defined(RFX_BACKEND_SDL3)
    SDL_AudioStream *stream;
    bool sdl_audio_init;
#else
    snd_pcm_t *pcm;
#endif
    pthread_t thread, bar_thread;
    bool thread_running, callback_active;
    bool bar_thread_running, bar_req_init, bar_voice_decoding;
    pthread_cond_t decode_done, bar_req;
    _Atomic bool stop_thread;
    _Atomic bool pcm_failed;
    _Atomic float vol_master, vol_bgm, vol_sfx, vol_voice;
    _Atomic bool room_reverb;
    _Atomic uint8_t pan_slot;
    _Atomic uint8_t scene_mode;
    _Atomic float drunk_pct;
    struct room_dsp room_sfx, room_voice;
    float smooth_vb, smooth_vs, smooth_vv, smooth_reverb_wet, declick_gain;
    bool smooth_init;
    _Atomic size_t atomic_cursor;
    _Atomic uint16_t atomic_banter_id;
    _Atomic uint8_t atomic_reaction_id;
    _Atomic bool atomic_paused;
    _Atomic uint8_t reaction_valid[RFX_REACTION_VOICE_COUNT];
    _Atomic bool atomic_has_music;
    uint8_t pending_bar_voice_id;
    uint32_t pending_stem_id;
    bool pending_stem_valid;
    float pending_muffle;
    bool pending_turbo;
    FILE *dump_fp;
    const uint8_t *toc;
    uint32_t count;
    const uint8_t *data, *music;
    size_t frames, cursor;
    uint32_t stem;
    bool selected, turbo, ws_ready, paused;
    unsigned ws_pos;
    float x1[2], x2[2], y1[2], y2[2];
    struct pcm_effect effects[RFX_SFX_COUNT];
    struct pcm_effect extra_sfx[EXTRA_SFX_COUNT];
    struct pcm_effect prologue_effects[16];
    struct pcm_effect soul_effects[7];
    struct pcm_effect trick_effects[12], ending_sfx[64];
    struct pcm_effect femme_trick_sfx[6];
    uint8_t last_cutin_pulse;
    unsigned ending_sfx_count;
    struct pcm_effect reaction_tracks[RFX_VOICE_TRACK_COUNT];
    struct pcm_effect reaction;
    size_t reaction_cursor;
    uint8_t reaction_id;
    float reaction_duck;
    const uint8_t *bar_voice_rows, *bar_voice_data;
    unsigned bar_voice_count;
    uint8_t bar_voice_id;
    size_t bar_voice_cursor, bar_voice_frames;
    unsigned bar_voice_active;
    const uint8_t *ending_voice_rows, *ending_voice_data;
    const uint8_t *ending_voice_pcm;
    unsigned ending_voice_count;
    uint8_t last_ending_id;
    uint16_t last_ending_page;
    uint16_t ending_voice_id, last_ending_voice_id;
    size_t ending_voice_cursor, ending_voice_frames;
    const uint8_t *banter_rows, *banter_voice_rows, *banter_voice_data, *banter_voice_pcm;
    unsigned banter_count, banter_voice_count;
    size_t banter_voice_cursor, banter_voice_frames;
    double banter_remain_sec, idle_silence_sec;
    double dump_accum_frames;
    enum banter_event banter_event;
    uint32_t banter_rng;
    uint16_t banter_voice_id, banter_last_voice, prev_sfx_mask;
    bool banter_initialized, pending_bar_greeting;
    bool pending_duel_win, pending_duel_draw;
    uint8_t prev_painting_line;
    uint8_t prev_scene, prev_phase, prev_tray_count, prev_hand_count, prev_menu_page, prev_cutin_pulse;
    uint8_t prev_lineup[RFX_MAX_TRAY_SLOTS], prev_hand_cards[RFX_MAX_HAND_CARDS];
    uint16_t prev_coins;
    int16_t prev_player_intox, prev_femme_intox;
    uint8_t prev_candles, prev_level, prev_cursor_slot, prev_menu_cursor, prev_vfx_kind, prev_vfx_frame;
    float prev_walk_pos[2];
    double step_dist;
    bool step_toggle, extra_init;
    struct sfx_voice voices[8];
    int16_t output[AUDIO_FRAMES * 2u];
};

static struct rfx_audio_ctx g_audio_ctx;
static uint8_t bar_voice_buf[2][2u * BAR_VOICE_MAX_FRAMES];
static union { max_align_t align; uint8_t bytes[131072]; } inflate_arena;
static size_t inflate_used;

static void dsp_reset(struct room_dsp *d)
{
    memset(d, 0, sizeof(*d));
    d->silent[0] = d->silent[1] = 144000u;
}

static inline float flush_small(float sample_value)
{
    return fabsf(sample_value) < 1e-18f ? 0.0f : sample_value;
}

static float room_process(struct room_dsp *restrict d, unsigned c, float input,
                          const struct room_params *restrict params)
{
    const bool active = fabsf(input) > 1e-6f;
    if (active)
        d->silent[c] = 0;
    else if (d->silent[c] >= 144000u)
        return 0.0f;
    else if (++d->silent[c] == 144000u) {
        memset(d->comb[c], 0, sizeof(d->comb[c]));
        memset(d->allpass[c], 0, sizeof(d->allpass[c]));
        memset(d->comb_filter[c], 0, sizeof(d->comb_filter[c]));
        memset(d->comb_pos[c], 0, sizeof(d->comb_pos[c]));
        memset(d->allpass_pos[c], 0, sizeof(d->allpass_pos[c]));
        memset(d->er_buf[c], 0, sizeof(d->er_buf[c]));
        d->er_pos[c] = 0;
        return 0.0f;
    }

    unsigned er_pos = d->er_pos[c];
    unsigned tap1 = c == 0 ? 528u : 816u;
    unsigned tap2 = c == 0 ? 1104u : 1488u;
    float er = 0.16f * d->er_buf[c][(er_pos + ER_LEN - tap1) % ER_LEN]
             + 0.10f * d->er_buf[c][(er_pos + ER_LEN - tap2) % ER_LEN];
    d->er_buf[c][er_pos] = active ? flush_small(input) : 0.0f;
    d->er_pos[c] = (er_pos + 1u) % ER_LEN;
    float comb_input = input + er * 0.45f;

    float wet = 0.0f;
    for (unsigned i = 0; i < 4; ++i) {
        unsigned pos = d->comb_pos[c][i];
        float delayed = d->comb[c][i][pos];
        float filtered = delayed * (1.0f - params->damp) + d->comb_filter[c][i] * params->damp;
        d->comb_filter[c][i] = flush_small(filtered);
        d->comb[c][i][pos] = flush_small(comb_input + params->feedback * d->comb_filter[c][i]);
        d->comb_pos[c][i] = pos + 1 == room_comb_len[c][i] ? 0 : pos + 1;
        wet += delayed;
    }
    wet *= 0.25f;
    for (unsigned i = 0; i < 2; ++i) {
        unsigned pos = d->allpass_pos[c][i];
        float output = flush_small(d->allpass[c][i][pos] - 0.5f * wet);
        d->allpass[c][i][pos] = flush_small(wet + 0.5f * output);
        d->allpass_pos[c][i] = pos + 1 == room_allpass_len[c][i] ? 0 : pos + 1;
        wet = output;
    }
    return wet + er;
}

static inline bool audio_device_open(const rfx_audio_ctx_t *ctx)
{
#if defined(RFX_BACKEND_SDL3)
    return ctx->stream != NULL;
#else
    return ctx->pcm != NULL;
#endif
}

static inline bool audio_async_active(const rfx_audio_ctx_t *ctx)
{
    return (ctx->thread_running || ctx->callback_active) && !atomic_load(&ctx->pcm_failed);
}

static voidpf voice_zalloc(voidpf opaque, uInt items, uInt size)
{
    (void)opaque;
    size_t alignment = _Alignof(max_align_t);
    size_t start = (inflate_used + alignment - 1u) / alignment * alignment;
    size_t bytes = (size_t)items * size;
    if ((size && bytes / size != items) || start > sizeof(inflate_arena.bytes) ||
        bytes > sizeof(inflate_arena.bytes) - start) return Z_NULL;
    inflate_used = start + bytes;
    return inflate_arena.bytes + start;
}

static void voice_zfree(voidpf opaque, voidpf address)
{
    (void)opaque;
    (void)address;
}

static bool decode_voice(uint8_t *out, size_t frames, const uint8_t *source, uLong length)
{
    z_stream stream = {0};
    inflate_used = 0;
    stream.zalloc = voice_zalloc;
    stream.zfree = voice_zfree;
    stream.next_in = (Bytef *)source;
    stream.avail_in = (uInt)length;
    stream.next_out = out;
    stream.avail_out = (uInt)(2u * frames);
    if (inflateInit(&stream) != Z_OK) return false;
    int status = inflate(&stream, Z_FINISH);
    bool ok = status == Z_STREAM_END && stream.total_out == 2u * frames && stream.total_in == length;
    inflateEnd(&stream);
    return ok;
}
/* Previous grain's second half, and the next output hop. */
static int16_t wsola_buf[WS_HOP * 4u];

static uint32_t read32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 |
           (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static uint16_t read16(const uint8_t *p)
{
    return (uint16_t)p[0] | (uint16_t)p[1] << 8;
}

static void sync_audio_atomics_locked(rfx_audio_ctx_t *ctx)
{
    atomic_store(&ctx->atomic_cursor, ctx->cursor);
    atomic_store(&ctx->atomic_has_music, ctx->music && ctx->frames);
    atomic_store(&ctx->atomic_banter_id, ctx->banter_voice_id);
    atomic_store(&ctx->atomic_reaction_id, ctx->reaction.data ? ctx->reaction_id : 0);
    atomic_store(&ctx->atomic_paused, ctx->paused);
    for (unsigned i = 0; i < RFX_REACTION_VOICE_COUNT; ++i)
        atomic_store(&ctx->reaction_valid[i], ctx->reaction_tracks[i].data != NULL);
}

static void *bar_voice_thread_fn(void *arg);
static void stop_audio_playback(rfx_audio_ctx_t *ctx);
#if defined(RFX_BACKEND_SDL3)
static void SDLCALL sdl_audio_get_cb(void *userdata, SDL_AudioStream *stream,
                                    int additional_amount, int total_amount);
#else
static void *audio_thread_fn(void *arg);
#endif

static void clear_banter(rfx_audio_ctx_t *ctx)
{
    ctx->banter_event = 0;
    ctx->banter_voice_id = 0;
    ctx->banter_voice_pcm = NULL;
    ctx->banter_voice_cursor = ctx->banter_voice_frames = 0;
    ctx->banter_remain_sec = 0.0;
    sync_audio_atomics_locked(ctx);
}

static uint64_t read64(const uint8_t *p)
{
    return (uint64_t)read32(p) | (uint64_t)read32(p + 4) << 32;
}

static bool in_range(uint64_t off, uint64_t len, size_t size)
{
    return off <= size && len <= (uint64_t)size - off;
}

static bool is_effect(uint32_t id)
{
    return id >= RFX_SFX_PCM_BASE && id < RFX_SFX_PCM_BASE + RFX_SFX_COUNT;
}

static bool is_extra_effect(uint32_t id)
{
    return id >= EXTRA_SFX_BASE && id < EXTRA_SFX_BASE + EXTRA_SFX_COUNT;
}

static bool is_prologue_effect(uint32_t id)
{
    return id >= 0x40000 && id < 0x40010;
}

static bool is_reaction_voice(uint32_t id)
{
    return id > REACTION_VOICE_BASE && id <= REACTION_VOICE_BASE + RFX_VOICE_TRACK_COUNT;
}

static bool is_battle_stem(uint32_t id)
{
    return id >= BATTLE_STEM_FIRST && id < BATTLE_STEM_END;
}

rfx_audio_ctx_t *rfx_audio_static_ctx(void)
{
    return &g_audio_ctx;
}

bool rfx_audio_init(rfx_audio_ctx_t *ctx, bool headless)
{
    if (!ctx) return false;
    memset(ctx, 0, sizeof(*ctx));
    dsp_reset(&ctx->room_sfx);
    dsp_reset(&ctx->room_voice);
    if (pthread_mutex_init(&ctx->lock, NULL) != 0) return false;
    if (pthread_cond_init(&ctx->decode_done, NULL) != 0) { pthread_mutex_destroy(&ctx->lock); return false; }
    if (pthread_cond_init(&ctx->bar_req, NULL) != 0) {
        pthread_cond_destroy(&ctx->decode_done);
        pthread_mutex_destroy(&ctx->lock);
        return false;
    }
    ctx->bar_req_init = true;
    atomic_init(&ctx->stop_thread, false);
    atomic_init(&ctx->pcm_failed, false);
    atomic_init(&ctx->vol_master, 1.0f);
    atomic_init(&ctx->vol_bgm, 1.0f);
    atomic_init(&ctx->vol_sfx, 1.0f);
    atomic_init(&ctx->vol_voice, 1.0f);
    atomic_init(&ctx->room_reverb, false);
    atomic_init(&ctx->pan_slot, 1);
    atomic_init(&ctx->scene_mode, 0);
    atomic_init(&ctx->drunk_pct, 0.0f);
    atomic_init(&ctx->atomic_cursor, 0);
    atomic_init(&ctx->atomic_has_music, false);
    atomic_init(&ctx->atomic_banter_id, 0);
    atomic_init(&ctx->atomic_reaction_id, 0);
    atomic_init(&ctx->atomic_paused, false);
    for (unsigned i = 0; i < RFX_REACTION_VOICE_COUNT; ++i)
        atomic_init(&ctx->reaction_valid[i], 0);
    const char *dump_path = getenv("OPENREFLUX_AUDIO_DUMP");
    if (dump_path && *dump_path) {
        ctx->dump_fp = fopen(dump_path, "wb");
        if (!ctx->dump_fp) perror(dump_path);
    }
    const char *driver = getenv("SDL_AUDIODRIVER");
    if (headless || ctx->dump_fp || (driver && !strcmp(driver, "dummy"))) return true;
#if defined(RFX_BACKEND_SDL3)
    if (SDL_InitSubSystem(SDL_INIT_AUDIO)) {
        ctx->sdl_audio_init = true;
        SDL_AudioSpec spec = { .format = SDL_AUDIO_S16LE, .channels = 2, .freq = 48000 };
        ctx->stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, NULL, NULL);
        if (ctx->stream) {
            ctx->bar_thread_running = pthread_create(&ctx->bar_thread, NULL, bar_voice_thread_fn, ctx) == 0;
            ctx->callback_active = ctx->bar_thread_running &&
                SDL_SetAudioStreamGetCallback(ctx->stream, sdl_audio_get_cb, ctx) &&
                SDL_ResumeAudioStreamDevice(ctx->stream);
        }
        if (!ctx->callback_active) stop_audio_playback(ctx);
    }
#else
    const char *devices[] = { "plughw:0,0", "default" };
    for (size_t i = 0; i < sizeof(devices) / sizeof(devices[0]); ++i) {
        snd_pcm_t *pcm = NULL;
        if (snd_pcm_open(&pcm, devices[i], SND_PCM_STREAM_PLAYBACK,
                         0) < 0) continue;
        if (snd_pcm_set_params(pcm, SND_PCM_FORMAT_S16_LE,
                               SND_PCM_ACCESS_RW_INTERLEAVED, 2, 48000, 1,
                               100000) == 0) {
            ctx->pcm = pcm;
            ctx->bar_thread_running = pthread_create(&ctx->bar_thread, NULL, bar_voice_thread_fn, ctx) == 0;
            ctx->thread_running = ctx->bar_thread_running &&
                pthread_create(&ctx->thread, NULL, audio_thread_fn, ctx) == 0;
            if (!ctx->thread_running) stop_audio_playback(ctx);
            break;
        }
        snd_pcm_close(pcm);
    }
#endif
    return true;
}

void rfx_audio_set_volumes(rfx_audio_ctx_t *ctx, uint8_t master, uint8_t bgm, uint8_t sfx, uint8_t voice)
{
    if (!ctx) return;
    pthread_mutex_lock(&ctx->lock);
    atomic_store(&ctx->vol_master, (master > 100 ? 100 : master) / 100.0f);
    atomic_store(&ctx->vol_bgm, (bgm > 100 ? 100 : bgm) / 100.0f);
    atomic_store(&ctx->vol_sfx, (sfx > 100 ? 100 : sfx) / 100.0f);
    atomic_store(&ctx->vol_voice, (voice > 100 ? 100 : voice) / 100.0f);
    pthread_mutex_unlock(&ctx->lock);
}

void rfx_audio_set_enhanced(rfx_audio_ctx_t *ctx, bool enabled)
{
    if (!ctx) return;
    pthread_mutex_lock(&ctx->lock);
    atomic_store(&ctx->room_reverb, enabled);
    pthread_mutex_unlock(&ctx->lock);
}

void rfx_audio_set_pan_slot(rfx_audio_ctx_t *ctx, uint8_t slot)
{
    if (ctx) atomic_store(&ctx->pan_slot, slot <= 2 ? slot : 1);
}

double rfx_audio_music_time_sec(const rfx_audio_ctx_t *ctx)
{
    return ctx && atomic_load(&ctx->atomic_has_music) ? atomic_load(&ctx->atomic_cursor) / 48000.0 : -1.0;
}

static bool mount_voices(const uint8_t *bank, uint64_t size, bool ending,
                         const uint8_t **out_rows, const uint8_t **out_data, unsigned *out_count)
{
    if (size < 8 || memcmp(bank, "BVA", 3) || (bank[3] != '1' && bank[3] != '2') || bank[6] || bank[7])
        return false;
    if (ending && bank[3] != '2') return false;
    bool sparse = bank[3] == '2';
    unsigned count = bank[4] | (unsigned)bank[5] << 8;
    uint64_t header = 8u + (uint64_t)count * BAR_VOICE_ROW_BYTES;
    if (!count || count > 255 || header >= size) return false;
    const uint8_t *rows = bank + 8;
    uint64_t expected = 0;
    for (unsigned i = 0; i < count; ++i) {
        const uint8_t *row = rows + i * BAR_VOICE_ROW_BYTES;
        uint64_t offset = read32(row), length = read32(row + 4), frames = read32(row + 8);
        bool empty = sparse && !frames && !length;
        if (offset != expected || (!empty && (!frames || frames > BAR_VOICE_MAX_FRAMES ||
            !length || length > 2u * BAR_VOICE_MAX_FRAMES + 4096u)) ||
            !in_range(offset, length, size - header))
            return false;
        expected += length;
    }
    if (expected != size - header) return false;
    *out_rows = rows;
    *out_data = bank + header;
    *out_count = count;
    return true;
}

static bool mount_ending_voices(const uint8_t *bank, uint64_t size, unsigned max_count,
                                const uint8_t **out_rows, const uint8_t **out_data, unsigned *out_count)
{
    if (size < 8 || memcmp(bank, "BVA2", 4) || bank[6] || bank[7]) return false;
    unsigned count = bank[4] | (unsigned)bank[5] << 8;
    uint64_t header = 8u + (uint64_t)count * 12u;
    if (count > max_count || header > size) return false;
    const uint8_t *rows = bank + 8;
    uint64_t expected = header;
    for (unsigned i = 0; i < count; ++i) {
        const uint8_t *row = rows + i * 12u;
        uint64_t offset = read32(row), length = read32(row + 4), frames = read32(row + 8);
        if (!offset && !length && !frames) continue;
        if (offset != expected || length != frames * 2u || !in_range(offset, length, size))
            return false;
        expected += length;
    }
    if (expected != size) return false;
    *out_rows = rows;
    *out_data = bank;
    *out_count = count;
    return true;
}

static bool mount_ending_sfx(rfx_audio_ctx_t *ctx, const uint8_t *bank, uint64_t size)
{
    if (size < 8 || memcmp(bank, "ESX1", 4) || bank[6] || bank[7]) return false;
    unsigned count = bank[4] | (unsigned)bank[5] << 8;
    uint64_t header = 8u + (uint64_t)count * 12u, expected = header;
    if (count > 64 || header > size) return false;
    for (unsigned i = 0; i < count; ++i) {
        const uint8_t *row = bank + 8u + i * 12u;
        uint64_t offset = read32(row), length = read32(row + 4), frames = read32(row + 8);
        if (offset != expected || length != frames * 4u || !in_range(offset, length, size))
            return false;
        expected += length;
    }
    if (expected != size) return false;
    for (unsigned i = 0; i < count; ++i) {
        const uint8_t *row = bank + 8u + i * 12u;
        size_t frames = read32(row + 8);
        ctx->ending_sfx[i] = (struct pcm_effect){frames ? bank + read32(row) : NULL, frames};
    }
    ctx->ending_sfx_count = count;
    return true;
}

static void drop_inactive_pages(const uint8_t *data, size_t length, long page_size)
{
#if defined(RFX_BACKEND_SDL3)
    (void)data;
    (void)length;
    (void)page_size;
#else
    if (length < 8u * 1024u * 1024u || page_size <= 0) return;
    size_t page = (size_t)page_size;
    size_t skip = (page - (uintptr_t)data % page) % page;
    if (skip < length && length - skip >= page)
        (void)madvise((void *)(data + skip), (length - skip) / page * page, MADV_DONTNEED);
#endif
}

static bool mount_pak_locked(rfx_audio_ctx_t *ctx, const rfx_mapped_file_t *pak)
{
    if (!ctx) return false;
    ctx->toc = NULL;
    ctx->count = 0;
    ctx->data = NULL;
    ctx->music = NULL;
    ctx->frames = 0;
    ctx->selected = false;
    ctx->ws_ready = false;
    memset(ctx->effects, 0, sizeof(ctx->effects));
    memset(ctx->extra_sfx, 0, sizeof(ctx->extra_sfx));
    ctx->extra_init = false;
    ctx->step_dist = 0.0;
    ctx->step_toggle = false;
    memset(ctx->prologue_effects, 0, sizeof(ctx->prologue_effects));
    memset(ctx->trick_effects, 0, sizeof(ctx->trick_effects));
    memset(ctx->femme_trick_sfx, 0, sizeof(ctx->femme_trick_sfx));
    ctx->last_cutin_pulse = 0;
    memset(ctx->ending_sfx, 0, sizeof(ctx->ending_sfx));
    ctx->ending_sfx_count = 0;
    ctx->ending_voice_rows = ctx->ending_voice_data = NULL;
    ctx->ending_voice_pcm = NULL;
    ctx->ending_voice_count = 0;
    ctx->ending_voice_id = ctx->last_ending_voice_id = 0;
    ctx->ending_voice_cursor = ctx->ending_voice_frames = 0;
    ctx->banter_rows = ctx->banter_voice_rows = ctx->banter_voice_data = NULL;
    ctx->banter_count = ctx->banter_voice_count = 0;
    ctx->banter_initialized = false;
    ctx->pending_bar_greeting = false;
    ctx->pending_duel_win = false;
    ctx->pending_duel_draw = false;
    ctx->idle_silence_sec = 0.0;
    ctx->dump_accum_frames = 0.0;
    ctx->banter_last_voice = 0;
    ctx->banter_rng = UINT32_C(0x9e3779b9);
    clear_banter(ctx);
    memset(ctx->reaction_tracks, 0, sizeof(ctx->reaction_tracks));
    for (unsigned i = 0; i < RFX_REACTION_VOICE_COUNT; ++i)
        atomic_store(&ctx->reaction_valid[i], 0);
    ctx->reaction = (struct pcm_effect){0};
    ctx->reaction_cursor = 0;
    ctx->reaction_duck = 0;
    ctx->bar_voice_rows = NULL;
    ctx->bar_voice_data = NULL;
    ctx->bar_voice_count = 0;
    ctx->bar_voice_id = 0;
    ctx->pending_bar_voice_id = 0;
    ctx->bar_voice_cursor = ctx->bar_voice_frames = 0;
    memset(ctx->voices, 0, sizeof(ctx->voices));
    if (!pak || !pak->data || pak->size < 64 ||
        memcmp(pak->data, "RPK1", 4) != 0 || read32(pak->data + 4) != 1)
        return false;
    uint32_t count = read32(pak->data + 12);
    uint64_t off = read64(pak->data + 16), bytes = read64(pak->data + 24);
    if (bytes != (uint64_t)count * 64u || !in_range(off, bytes, pak->size))
        return false;
    const uint8_t *toc = pak->data + (size_t)off;
#if defined(RFX_BACKEND_SDL3)
    const long page_size = 0;
#else
    const long page_size = sysconf(_SC_PAGESIZE);
#endif
    unsigned bar_lines = 0;
    bool ending_sfx_mounted = false;
    for (uint32_t i = 0; i < count; ++i) {
        const uint8_t *entry = toc + (size_t)i * 64u;
        uint32_t kind = read32(entry);
        if (kind != 4 && kind != 11 && kind != 13 && kind != 57 && kind != 58 &&
            kind != 64 && kind != 66) continue;
        uint64_t start = read64(entry + 8), len = read64(entry + 16);
        if (!len || !in_range(start, len, pak->size)) return false;
        if (kind == 11) {
            if (read32(entry + 4) || len < 8 || memcmp(pak->data + start, "BDR1", 4)) return false;
            bar_lines = pak->data[start + 5];
        } else if (kind == 13) {
            if (ctx->bar_voice_count || read32(entry + 4) || read32(entry + 24) != 48000 ||
                read32(entry + 28) != 1 || !mount_voices(pak->data + start, len, false,
                    &ctx->bar_voice_rows, &ctx->bar_voice_data, &ctx->bar_voice_count))
                return false;
            drop_inactive_pages(pak->data + start, (size_t)len, page_size);
        } else if (kind == 64) {
            const uint8_t *bank = pak->data + start;
            if (ctx->banter_rows || read32(entry + 4) || len < 8 ||
                memcmp(bank, "BBT1", 4) || read16(bank + 6) ||
                !read16(bank + 4) || read16(bank + 4) > BANTER_MAX_LINES ||
                len != 8u + 8u * read16(bank + 4)) return false;
            ctx->banter_rows = bank + 8;
            ctx->banter_count = read16(bank + 4);
        } else if (kind == 66) {
            if (ctx->banter_voice_rows || read32(entry + 4) || read32(entry + 24) != 48000 ||
                read32(entry + 28) != 1 || !mount_ending_voices(pak->data + start, len, BANTER_MAX_LINES,
                    &ctx->banter_voice_rows, &ctx->banter_voice_data, &ctx->banter_voice_count)) return false;
            drop_inactive_pages(pak->data + start, (size_t)len, page_size);
        } else if (kind == 57) {
            if (ctx->ending_voice_rows || read32(entry + 4) || read32(entry + 24) != 48000 ||
                read32(entry + 28) != 1 || !mount_ending_voices(pak->data + start, len, 255,
                    &ctx->ending_voice_rows, &ctx->ending_voice_data, &ctx->ending_voice_count)) return false;
            drop_inactive_pages(pak->data + start, (size_t)len, page_size);
        } else if (kind == 58) {
            if (ending_sfx_mounted || read32(entry + 4) || read32(entry + 24) != 48000 ||
                read32(entry + 28) != 2 || !mount_ending_sfx(ctx, pak->data + start, len)) return false;
            ending_sfx_mounted = true;
            drop_inactive_pages(pak->data + start, (size_t)len, page_size);
        } else if (read32(entry + 24) != 48000 || read32(entry + 28) != 2 || len % 4u) {
            return false;
        }
    }
    if (ctx->bar_voice_count && ctx->bar_voice_count != bar_lines) return false;
    for (unsigned i = 0; i < ctx->banter_count; ++i) {
        const uint8_t *row = ctx->banter_rows + 8u * i;
        unsigned voice = read16(row + 4);
        if (row[0] < BATTLE_START || row[0] > PAINTING_LINE || !row[2] ||
            row[2] > row[3] || row[3] > 5 || !voice || voice > ctx->banter_voice_count ||
            read16(row + 6)) return false;
    }
    for (uint32_t i = 0; i < count; ++i) {
        const uint8_t *entry = toc + (size_t)i * 64u;
        if (read32(entry) != 4) continue;
        uint32_t id = read32(entry + 4);
        const uint8_t *data = pak->data + (size_t)read64(entry + 8);
        size_t length = (size_t)read64(entry + 16);
        if (is_effect(id)) {
            ctx->effects[id - RFX_SFX_PCM_BASE] = (struct pcm_effect){ data, length / 4u };
        } else if (is_extra_effect(id)) {
            ctx->extra_sfx[id - EXTRA_SFX_BASE] = (struct pcm_effect){data, length / 4u};
        } else if (id >= 55u && id <= 56u) {
            ctx->soul_effects[id - 55u] = (struct pcm_effect){data, length / 4u};
        } else if (id >= UINT32_C(0x50020) && id <= UINT32_C(0x50024)) {
            ctx->soul_effects[id - UINT32_C(0x50020) + 2] = (struct pcm_effect){data, length / 4u};
        } else if (is_prologue_effect(id)) {
            ctx->prologue_effects[id - 0x40000] = (struct pcm_effect){data, length / 4u};
        } else if (id >= 0x70001u && id <= 0x7000cu) {
            ctx->trick_effects[id - 0x70001u] = (struct pcm_effect){data, length / 4u};
        } else if (id >= 0x70010u && id <= 0x70015u) {
            ctx->femme_trick_sfx[id - 0x70010u] = (struct pcm_effect){data, length / 4u};
        } else if (is_reaction_voice(id)) {
            ctx->reaction_tracks[id - REACTION_VOICE_BASE - 1] = (struct pcm_effect){ data, length / 4u };
        } else {
            /* The core checks payload CRCs at startup. Fault inactive music back in on use. */
            drop_inactive_pages(data, length, page_size);
        }
    }
    for (unsigned i = 0; i < RFX_REACTION_VOICE_COUNT; ++i)
        atomic_store(&ctx->reaction_valid[i], ctx->reaction_tracks[i].data != NULL);
    /* The mapping must remain alive until unmount or shutdown. */
    ctx->toc = toc;
    ctx->count = count;
    /* The mapping base is recovered from the TOC offset during selection. */
    ctx->data = pak->data;
    unsigned extra_loaded = 0;
    for (unsigned i = 0; i < EXTRA_SFX_COUNT; ++i)
        if (ctx->extra_sfx[i].data) ++extra_loaded;
    fprintf(stderr, "audio: extra_sfx=%u/%u\n", extra_loaded, EXTRA_SFX_COUNT);
    return true;
}

static int16_t sample(const uint8_t *data, size_t frames, size_t frame, unsigned ch)
{
    const uint8_t *p = data + (frame % frames) * 4u + ch * 2u;
    uint16_t v = (uint16_t)p[0] | (uint16_t)((uint16_t)p[1] << 8);
    return (int16_t)(v < 32768u ? (int32_t)v : (int32_t)v - 65536);
}

static size_t advance(size_t pos, size_t n, size_t frames)
{
    n %= frames;
    return pos >= frames - n ? pos - (frames - n) : pos + n;
}

static void wsola_next(rfx_audio_ctx_t *ctx, const uint8_t *data)
{
    size_t best = ctx->cursor;
    if (ctx->ws_ready) {
        double best_score = -2.0;
        for (int delta = -WS_SEARCH; delta <= WS_SEARCH; delta += 2) {
            size_t shift = (size_t)(delta + WS_SEARCH);
            size_t base = advance(ctx->cursor, ctx->frames - (WS_SEARCH % ctx->frames), ctx->frames);
            size_t candidate = advance(base, shift, ctx->frames);
            double dot = 0.0, a = 1.0, b = 1.0;
            for (unsigned j = 0; j < WS_HOP; j += 4) {
                for (unsigned c = 0; c < 2; ++c) {
                    double x = wsola_buf[j * 2u + c];
                    double y = sample(data, ctx->frames, advance(candidate, j, ctx->frames), c);
                    dot += x * y; a += x * x; b += y * y;
                }
            }
            double score = dot / sqrt(a * b);
            if (score > best_score) { best_score = score; best = candidate; }
        }
    }
    for (unsigned j = 0; j < WS_HOP; ++j) {
        float weight = 0.5f - 0.5f * cosf(PI_F * (float)j / (float)WS_HOP);
        for (unsigned c = 0; c < 2; ++c) {
            int16_t current = sample(data, ctx->frames, advance(best, j, ctx->frames), c);
            float value = ctx->ws_ready ? (1.0f - weight) * wsola_buf[j * 2u + c] + weight * current : current;
            wsola_buf[WS_HOP * 2u + j * 2u + c] = (int16_t)value;
            wsola_buf[j * 2u + c] = sample(data, ctx->frames, advance(best, j + WS_HOP, ctx->frames), c);
        }
    }
    /* Keep the nominal analysis timeline independent of correlation offsets. */
    ctx->cursor = advance(ctx->cursor, WS_HOP * 5u / 2u, ctx->frames);
    ctx->ws_ready = true;
    ctx->ws_pos = 0;
}

static struct sfx_voice *select_effect_voice(rfx_audio_ctx_t *ctx)
{
    struct sfx_voice *voice = &ctx->voices[0];
    for (unsigned i = 0; i < sizeof(ctx->voices) / sizeof(ctx->voices[0]); ++i) {
        if (!ctx->voices[i].active) return &ctx->voices[i];
        if (ctx->voices[i].cursor > voice->cursor) voice = &ctx->voices[i];
    }
    return voice;
}

static void play_extra(rfx_audio_ctx_t *ctx, unsigned idx)
{
    if (idx == 0 || idx > EXTRA_SFX_COUNT) return;
    struct pcm_effect effect = ctx->extra_sfx[idx - 1u];
    if (effect.data) *select_effect_voice(ctx) = (struct sfx_voice){.pcm = effect, .active = true};
}

void rfx_audio_ending_scene(rfx_audio_ctx_t *ctx, const rfx_ending_scene_t *scene)
{
    if (!ctx || !scene || atomic_load(&ctx->atomic_paused)) return;
    pthread_mutex_lock(&ctx->lock);
    if (scene->trick_sfx_card >= 1 && scene->trick_sfx_card <= 12) {
        struct pcm_effect effect = ctx->trick_effects[scene->trick_sfx_card - 1];
        if (effect.data) *select_effect_voice(ctx) = (struct sfx_voice){.pcm = effect, .active = true};
        /* These tricks share VFX kinds with other cards. Use the exact card pulse. */
        switch (scene->trick_sfx_card) {
        case RFX_CARD_CHECK: play_extra(ctx, SFX_TRICK_IGNITE); break;
        case RFX_CARD_BREAKTHROUGH: play_extra(ctx, SFX_TRICK_SHATTER); break;
        case RFX_CARD_DEMONS_BLESSING: play_extra(ctx, SFX_TRICK_BLESSING); break;
        case RFX_CARD_BELL_OF_CONFUSION: play_extra(ctx, SFX_TRICK_MADNESSBELL_FAIL); break;
        }
    }
    if (scene->active) {
        if (scene->sfx_id >= 1 && scene->sfx_id <= ctx->ending_sfx_count) {
            struct pcm_effect effect = ctx->ending_sfx[scene->sfx_id - 1];
            if (effect.data) *select_effect_voice(ctx) = (struct sfx_voice){.pcm = effect, .active = true};
        }
        uint16_t voice = (scene->flags & 4u) && scene->call_voice_id ? scene->call_voice_id : scene->voice_id;
        if (scene->ending_id != ctx->last_ending_id ||
            scene->page_index != ctx->last_ending_page ||
            voice != ctx->last_ending_voice_id) {
            ctx->last_ending_id = scene->ending_id;
            ctx->last_ending_page = scene->page_index;
            ctx->last_ending_voice_id = voice;
            ctx->ending_voice_pcm = NULL;
            ctx->ending_voice_cursor = 0;
            ctx->ending_voice_frames = 0;
            ctx->ending_voice_id = 0;
            if (voice >= 1 && voice <= ctx->ending_voice_count) {
                const uint8_t *row = ctx->ending_voice_rows + (voice - 1u) * BAR_VOICE_ROW_BYTES;
                size_t frames = read32(row + 8);
                ctx->ending_voice_pcm = frames ? ctx->ending_voice_data + read32(row) : NULL;
                ctx->ending_voice_cursor = 0;
                ctx->ending_voice_frames = frames;
                ctx->ending_voice_id = voice;
                if (frames) clear_banter(ctx);
            }
        }
    } else {
        ctx->ending_voice_pcm = NULL;
        ctx->last_ending_id = 0;
        ctx->last_ending_page = 0;
        ctx->last_ending_voice_id = 0;
        ctx->ending_voice_id = 0;
        ctx->ending_voice_cursor = ctx->ending_voice_frames = 0;
    }
    pthread_mutex_unlock(&ctx->lock);
}

void rfx_audio_ui_extra(rfx_audio_ctx_t *ctx, const rfx_ui_extra_state_t *extra)
{
    if (!ctx || !extra || atomic_load(&ctx->atomic_paused)) return;
    pthread_mutex_lock(&ctx->lock);
    if (extra->cutin_sfx_pulse != ctx->last_cutin_pulse) {
        ctx->last_cutin_pulse = extra->cutin_sfx_pulse;
        unsigned id = extra->cutin_sfx_pulse & 0x0fu;
        if (id >= 1u && id <= 6u) {
            struct pcm_effect effect = ctx->femme_trick_sfx[id - 1u];
            if (effect.data)
                *select_effect_voice(ctx) = (struct sfx_voice){.pcm = effect, .active = true};
        }
    }
    pthread_mutex_unlock(&ctx->lock);
}

void rfx_audio_soul_events(rfx_audio_ctx_t *ctx, uint8_t events)
{
    if (!ctx || ctx->paused) return;
    for (unsigned i = 0; i < sizeof ctx->soul_effects / sizeof ctx->soul_effects[0]; ++i) {
        struct pcm_effect effect = ctx->soul_effects[i];
        if ((events & (1u << i)) && effect.data)
            *select_effect_voice(ctx) = (struct sfx_voice){.pcm = effect, .active = true};
    }
}

static void trigger_sfx(rfx_audio_ctx_t *ctx, unsigned event)
{
    struct pcm_effect effect = ctx->effects[event];
    if (effect.data) *select_effect_voice(ctx) = (struct sfx_voice){.pcm = effect, .active = true};
}

bool rfx_audio_mount_pak(rfx_audio_ctx_t *ctx, const rfx_mapped_file_t *pak)
{
    if (!ctx) return false;
    pthread_mutex_lock(&ctx->lock);
    while (ctx->bar_voice_decoding) pthread_cond_wait(&ctx->decode_done, &ctx->lock);
    bool ok = mount_pak_locked(ctx, pak);
    if (ok && audio_async_active(ctx) && ctx->bar_thread_running &&
        ctx->pending_bar_voice_id != ctx->bar_voice_id)
        pthread_cond_signal(&ctx->bar_req);
    sync_audio_atomics_locked(ctx);
    pthread_mutex_unlock(&ctx->lock);
    return ok;
}

static const uint8_t *select_stem(rfx_audio_ctx_t *ctx, uint32_t stem_id)
{
    const uint8_t *selected = NULL;
    uint32_t best = UINT32_MAX;
    for (uint32_t i = 0; i < ctx->count; ++i) {
        const uint8_t *entry = ctx->toc + (size_t)i * 64u;
        uint32_t id = read32(entry + 4);
        if (read32(entry) != 4 || is_effect(id) || is_extra_effect(id) ||
            is_prologue_effect(id) || is_reaction_voice(id)) continue;
        if (id == stem_id) { selected = entry; break; }
        if (id < best) { selected = entry; best = id; }
    }

    const uint8_t *old_music = ctx->music;
    const uint8_t *music = selected ? ctx->data + (size_t)read64(selected + 8) : NULL;
    size_t frames = selected ? (size_t)(read64(selected + 16) / 4u) : 0;
    bool same_timeline = old_music && music && read32(selected + 4) == stem_id &&
                         frames == ctx->frames && is_battle_stem(ctx->stem) &&
                         (ctx->stem >> 8) == (stem_id >> 8);

    ctx->stem = stem_id;
    ctx->selected = true;
    ctx->music = music;
    ctx->frames = frames;
    ctx->ws_ready = false;
    ctx->ws_pos = WS_HOP;
    if (same_timeline) { sync_audio_atomics_locked(ctx); return old_music; }

    ctx->cursor = 0;
    memset(ctx->x1, 0, sizeof(ctx->x1)); memset(ctx->x2, 0, sizeof(ctx->x2));
    memset(ctx->y1, 0, sizeof(ctx->y1)); memset(ctx->y2, 0, sizeof(ctx->y2));
    sync_audio_atomics_locked(ctx);
    return NULL;
}


void rfx_audio_set_paused(rfx_audio_ctx_t *ctx, bool paused, uint32_t next_stem)
{
    if (!ctx) return;
    pthread_mutex_lock(&ctx->lock);
    if (ctx->paused == paused && ctx->pending_stem_valid && ctx->pending_stem_id == next_stem) {
        pthread_mutex_unlock(&ctx->lock);
        return;
    }
    ctx->paused = paused;
    atomic_store(&ctx->atomic_paused, paused);
    ctx->pending_stem_id = next_stem;
    ctx->pending_stem_valid = true;
    if (!paused && audio_async_active(ctx) && ctx->bar_thread_running &&
        ctx->pending_bar_voice_id != ctx->bar_voice_id)
        pthread_cond_signal(&ctx->bar_req);
    pthread_mutex_unlock(&ctx->lock);
}

uint8_t rfx_audio_reaction_active(const rfx_audio_ctx_t *ctx, uint8_t pending)
{
    if (!ctx) return 0;
    uint8_t result = 0;
    if (!atomic_load(&ctx->atomic_paused)) {
        if (pending && pending <= RFX_REACTION_VOICE_COUNT)
            result = atomic_load(&ctx->reaction_valid[pending - 1]) ? pending : 0;
        else result = atomic_load(&ctx->atomic_reaction_id);
    }
    return result;
}

static void start_banter(rfx_audio_ctx_t *ctx, enum banter_event event, uint8_t sub_id, unsigned stage)
{
    unsigned best = 0, choices = 0;
    uint16_t selected = 0;
    for (unsigned i = 0; i < ctx->banter_count; ++i) {
        const uint8_t *row = ctx->banter_rows + 8u * i;
        if (row[0] != event || (row[1] && row[1] != sub_id) ||
            stage < row[2] || stage > row[3]) continue;
        uint16_t voice = read16(row + 4);
        const uint8_t *pcm_row = ctx->banter_voice_rows + (voice - 1u) * BAR_VOICE_ROW_BYTES;
        if (!read32(pcm_row + 8)) continue;
        unsigned rank = 1u + 2u * (row[1] == sub_id) + (voice != ctx->banter_last_voice);
        if (rank < best) continue;
        if (rank > best) {
            best = rank;
            choices = 0;
        }
        ctx->banter_rng ^= ctx->banter_rng << 13;
        ctx->banter_rng ^= ctx->banter_rng >> 17;
        ctx->banter_rng ^= ctx->banter_rng << 5;
        if (ctx->banter_rng % ++choices == 0) selected = voice;
    }
    if (!selected) return;

    const uint8_t *row = ctx->banter_voice_rows + (selected - 1u) * BAR_VOICE_ROW_BYTES;
    ctx->banter_voice_pcm = ctx->banter_voice_data + read32(row);
    ctx->banter_voice_frames = read32(row + 8);
    ctx->banter_voice_cursor = 0;
    ctx->banter_voice_id = ctx->banter_last_voice = selected;
    sync_audio_atomics_locked(ctx);
    ctx->banter_event = event;
    ctx->banter_remain_sec = ctx->banter_voice_frames / 48000.0;
    ctx->idle_silence_sec = 0.0;
}

static bool keep_scene_banter(const rfx_audio_ctx_t *ctx, uint8_t scene, bool bar_dialogue)
{
    return ctx->banter_event >= SYS_STARTUP &&
        (scene == RFX_SCENE_TITLE || (scene == RFX_SCENE_BAR3D && !bar_dialogue) ||
         scene == RFX_SCENE_PAINTING || ctx->banter_event == SYS_PAUSE ||
         ctx->banter_event == SYS_SETTINGS || ctx->banter_event == SYS_EXIT ||
         ((ctx->banter_event == SYS_NEWGAME || ctx->banter_event == SYS_CONTINUE) &&
          (scene == RFX_SCENE_PROLOGUE || scene == RFX_SCENE_PROLOGUE_WALK ||
           scene == RFX_SCENE_TABLETOP)));
}

static uint8_t removed_banter_card(const rfx_audio_ctx_t *ctx, const uint8_t *hand, unsigned count)
{
    unsigned matched = 0;
    for (unsigned i = 0; i < ctx->prev_hand_count; ++i) {
        uint8_t card = ctx->prev_hand_cards[i];
        unsigned j = 0;
        while (j < count && (card != hand[j] || (matched & (1u << j)))) ++j;
        if (j == count) return card;
        matched |= 1u << j;
    }
    return 0;
}

void rfx_audio_battle_banter(rfx_audio_ctx_t *ctx, const rfx_render_state_t *state,
                             const rfx_hud_state_t *hud, const rfx_game_menu_state_t *menu,
                             const rfx_ui_extra_state_t *ux, bool paused, double dt_sec)
{
    if (!ctx || !state || !hud || !menu || !ux) return;
    pthread_mutex_lock(&ctx->lock);
    const uint8_t phase = hud->match_phase;
    const bool tabletop = state->scene_mode == RFX_SCENE_TABLETOP;
    const bool entering = tabletop && (!ctx->banter_initialized || ctx->prev_scene != RFX_SCENE_TABLETOP);
    const bool phase_changed = phase != ctx->prev_phase;
    const bool is_draw = rfx_match_is_draw(state, hud);
    const uint16_t edges = hud->sfx_event_mask & ~ctx->prev_sfx_mask;
    const uint8_t tray_count = hud->tray_count > RFX_MAX_TRAY_SLOTS ? RFX_MAX_TRAY_SLOTS : hud->tray_count;
    const uint8_t hand_count = hud->hand_count > RFX_MAX_HAND_CARDS ? RFX_MAX_HAND_CARDS : hud->hand_count;
    const bool rule_menu = menu->menu_page == RFX_MENU_RULE_SUGGEST;
    const bool rule_edge = (rule_menu && ctx->prev_menu_page != RFX_MENU_RULE_SUGGEST) ||
        ux->cutin_sfx_pulse != ctx->prev_cutin_pulse;
    const bool speech = ctx->reaction.data || ctx->bar_voice_cursor < ctx->bar_voice_frames ||
        ctx->ending_voice_cursor < ctx->ending_voice_frames ||
        (hud->reaction_voice_id && hud->reaction_voice_id <= RFX_VOICE_TRACK_COUNT &&
         ctx->reaction_tracks[hud->reaction_voice_id - 1u].data);

    const uint8_t scene = state->scene_mode;
    const bool same_scene = ctx->extra_init && scene == ctx->prev_scene;
    const bool walking = scene == RFX_SCENE_BAR3D || scene == RFX_SCENE_RESTROOM3D;
    if (paused || !same_scene || !walking) {
        ctx->step_dist = 0.0;
        ctx->step_toggle = false;
    }
    if (!paused) {
        if (ctx->extra_init && ctx->prev_scene == RFX_SCENE_TITLE &&
            (scene == RFX_SCENE_BAR3D || tabletop ||
             scene == RFX_SCENE_PROLOGUE || scene == RFX_SCENE_PROLOGUE_WALK)) {
            play_extra(ctx, SFX_DOOR_BELL);
            play_extra(ctx, SFX_CLICK_IMPORTANT);
        }
        if (!same_scene && scene == RFX_SCENE_RESTROOM3D && ctx->prev_scene == RFX_SCENE_TABLETOP)
            play_extra(ctx, SFX_PLAYER_VOMIT_TOILET);
        if (tabletop) {
            if (!same_scene) {
                play_extra(ctx, SFX_SIT_DOWN);
                play_extra(ctx, SFX_RACK_DOWN);
                play_extra(ctx, SFX_ROUND_START);
            }
            if (same_scene && ctx->prev_phase == RFX_PHASE_LINEUP_AND_CHANGE) {
                if (phase == RFX_PHASE_LINEUP_AND_CHANGE &&
                    (tray_count != ctx->prev_tray_count ||
                     memcmp(ctx->prev_lineup, hud->tray_drink_ids, tray_count)))
                    play_extra(ctx, SFX_BOTTLE_CHANGE);
                if (phase == RFX_PHASE_PREP_CARDS || phase == RFX_PHASE_GLASS_PICK) {
                    play_extra(ctx, SFX_CHALLENGE_BONUS);
                    play_extra(ctx, SFX_SWITCH_PHASE);
                }
            }
            if (!same_scene || phase_changed) {
                if (phase == RFX_PHASE_PREP_CARDS) {
                    play_extra(ctx, SFX_FRAMEIN);
                    play_extra(ctx, SFX_TRICK_CARD_SERVE);
                } else if (phase == RFX_PHASE_RESOLUTION_AND_RULES) {
                    play_extra(ctx, SFX_ROTATE_BOARD);
                    play_extra(ctx, SFX_JUDGE_BOTTLE_SLOTIN);
                }
            }
            if (same_scene) {
                if (state->coins != ctx->prev_coins)
                    play_extra(ctx, state->coins > ctx->prev_coins ? SFX_GAIN_COINS : SFX_LOSE_COINS);
                if (state->player_intox > ctx->prev_player_intox || state->femme_intox > ctx->prev_femme_intox)
                    play_extra(ctx, SFX_NUMBER_UP);
                if (state->player_intox < ctx->prev_player_intox || state->femme_intox < ctx->prev_femme_intox)
                    play_extra(ctx, SFX_NUMBER_DOWN);
                if (phase == RFX_PHASE_PREP_CARDS && !phase_changed &&
                    hud->cursor_slot < hand_count && hud->cursor_slot != ctx->prev_cursor_slot)
                    play_extra(ctx, SFX_FOCUS_HAND);
            }
            if (edges & RFX_SFX_CARD) play_extra(ctx, SFX_CLICK_HAND);
            if (edges & RFX_SFX_LOSS) {
                play_extra(ctx, SFX_PLAYER_LIMIT);
                if (!is_draw) {
                    play_extra(ctx, SFX_PLAYER_VOMIT);
                    play_extra(ctx, SFX_BLACKOUT);
                }
            }
            if ((edges & RFX_SFX_WIN) && hud->story_level >= 4 &&
                (hud->match_outcome == 2 || state->femme_intox >= state->femme_max_intox + 5))
                play_extra(ctx, SFX_LEVEL4_OVERKILL_PUKE);
            if (!same_scene || ux->active_vfx_kind != ctx->prev_vfx_kind ||
                (ux->active_vfx_frame == 0 && ctx->prev_vfx_frame != 0)) {
                if (ux->active_vfx_kind == 6) play_extra(ctx, SFX_TRICK_WATER);
                if (ux->active_vfx_kind == 7) play_extra(ctx, SFX_TRICK_SPIRYTUS);
                if (ux->active_vfx_kind == 6 || ux->active_vfx_kind == 7)
                    play_extra(ctx, SFX_COINTOSS_DECIDED);
            }
        }
        if (ctx->extra_init) {
            if (hud->active_candles < ctx->prev_candles) play_extra(ctx, SFX_EXTINGUISH_LIFE);
            if (hud->player_level > ctx->prev_level) play_extra(ctx, SFX_LEVEL_UP);
        }
        if (walking && same_scene) {
            double dist = hypot((double)state->cam_pos[0] - ctx->prev_walk_pos[0],
                                (double)state->cam_pos[2] - ctx->prev_walk_pos[1]);
            if (isfinite(dist)) ctx->step_dist += dist;
            if (ctx->step_dist >= 0.65) {
                unsigned left = scene == RFX_SCENE_BAR3D ? SFX_FOOTSTEP_BAR_L : SFX_FOOTSTEP_TOILET_L;
                play_extra(ctx, left + ctx->step_toggle);
                ctx->step_toggle = !ctx->step_toggle;
                ctx->step_dist = fmod(ctx->step_dist, 0.65);
            }
        }
    }
    if (ctx->extra_init && menu->menu_page != RFX_MENU_CLOSED) {
        if (ctx->prev_menu_page == RFX_MENU_CLOSED) {
            switch (menu->menu_page) {
            case RFX_MENU_RULE_SUGGEST:
            case RFX_MENU_QUIT:
            case RFX_MENU_RETURN_TO_TITLE:
            case RFX_MENU_SEARCH_OFFER:
            case RFX_MENU_BAD_END_CHOICE:
                play_extra(ctx, SFX_OPEN_DIALOG);
                break;
            default:
                play_extra(ctx, SFX_OPEN_MENU);
                break;
            }
        } else if (menu->menu_cursor != ctx->prev_menu_cursor) {
            play_extra(ctx, SFX_SWITCH_TAB);
        }
    }
    ctx->extra_init = true;
    ctx->prev_coins = state->coins;
    ctx->prev_player_intox = state->player_intox;
    ctx->prev_femme_intox = state->femme_intox;
    ctx->prev_candles = hud->active_candles;
    ctx->prev_level = hud->player_level;
    ctx->prev_cursor_slot = hud->cursor_slot;
    ctx->prev_menu_cursor = menu->menu_cursor;
    ctx->prev_vfx_kind = ux->active_vfx_kind;
    ctx->prev_vfx_frame = ux->active_vfx_frame;
    ctx->prev_walk_pos[0] = state->cam_pos[0];
    ctx->prev_walk_pos[1] = state->cam_pos[2];

    const bool bar = scene == RFX_SCENE_BAR3D;
    const bool bar_dialogue = bar && (hud->ui_flags & RFX_UI_BAR_DIALOGUE);
    const bool painting = scene == RFX_SCENE_PAINTING;
    const bool keep_banter = keep_scene_banter(ctx, scene, bar_dialogue) ||
        (paused && ctx->banter_event >= SYS_STARTUP);
    const bool battle = tabletop && (rule_menu || (!paused && menu->menu_page == RFX_MENU_CLOSED));
    const unsigned stage = hud->story_level < 1 ? 1 : hud->story_level > 5 ? 5 : hud->story_level;
    enum banter_event event = 0;
    uint8_t sub_id = 0;

    if (!tabletop || entering)
        ctx->pending_duel_win = false;
    if (tabletop && (edges & RFX_SFX_WIN) && (speech || ctx->banter_voice_id || paused))
        ctx->pending_duel_win = true;
    if (!tabletop || !is_draw)
        ctx->pending_duel_draw = false;
    else if (phase_changed || (edges & RFX_SFX_LOSS))
        ctx->pending_duel_draw = true;

    if (speech || ctx->banter_voice_id || !battle || paused || phase_changed)
        ctx->idle_silence_sec = 0.0;
    if (!audio_device_open(ctx) && ctx->dump_fp && dt_sec > 0.0) {
        ctx->dump_accum_frames += (dt_sec > 0.25 ? 0.25 : dt_sec) * 48000.0;
        if (ctx->dump_accum_frames > 48000.0) ctx->dump_accum_frames = 48000.0;
    }
    if (!audio_device_open(ctx) && !ctx->dump_fp && ctx->banter_voice_id && (!paused || keep_banter) && dt_sec > 0.0) {
        ctx->banter_remain_sec -= dt_sec;
        if (ctx->banter_remain_sec <= 0.0) clear_banter(ctx);
    }

    if (!bar || bar_dialogue)
        ctx->pending_bar_greeting = false;
    else if (!same_scene)
        ctx->pending_bar_greeting = true;

    if ((speech && !(paused && keep_banter)) || (!battle && !keep_banter) || bar_dialogue)
        clear_banter(ctx);

    if (!ctx->banter_initialized && scene == RFX_SCENE_TITLE)
        event = SYS_STARTUP;
    else if (ctx->banter_initialized && ctx->prev_scene == RFX_SCENE_TITLE &&
             (scene == RFX_SCENE_PROLOGUE || scene == RFX_SCENE_PROLOGUE_WALK))
        event = SYS_NEWGAME;
    else if (ctx->banter_initialized && ctx->prev_scene == RFX_SCENE_TITLE && (bar || tabletop))
        event = SYS_CONTINUE;
    else if (menu->menu_page == RFX_MENU_PAUSE && ctx->prev_menu_page == RFX_MENU_CLOSED)
        event = SYS_PAUSE;
    else if (menu->menu_page == RFX_MENU_SETTINGS && ctx->prev_menu_page != RFX_MENU_SETTINGS)
        event = SYS_SETTINGS;
    else if ((menu->menu_page == RFX_MENU_QUIT || menu->menu_page == RFX_MENU_RETURN_TO_TITLE) &&
             ctx->prev_menu_page != menu->menu_page)
        event = SYS_EXIT;
    else if (painting && hud->ui_cursor && (!same_scene || hud->ui_cursor != ctx->prev_painting_line)) {
        event = PAINTING_LINE;
        sub_id = hud->ui_cursor;
    } else if (ctx->pending_bar_greeting && !ctx->banter_voice_id && !speech && !paused) {
        event = BAR_GREETING;
        ctx->pending_bar_greeting = false;
    } else if (battle && !speech && ctx->banter_event < SYS_STARTUP) {
        if (rule_menu) {
            if (rule_edge) {
                event = FAM_RULE;
                sub_id = hud->active_rule_id;
            }
        } else if (entering) {
            event = BATTLE_START;
        } else if (phase == RFX_PHASE_LINEUP_AND_CHANGE) {
            if (phase_changed) event = BOTTLE_WAIT;
            else if (tray_count != ctx->prev_tray_count ||
                     memcmp(ctx->prev_lineup, hud->tray_drink_ids, tray_count)) event = BOTTLE_CHANGE;
        } else if (ctx->prev_phase == RFX_PHASE_LINEUP_AND_CHANGE && phase != RFX_PHASE_LINEUP_AND_CHANGE) {
            event = BOTTLE_CONFIRM;
        } else if (phase_changed && phase == RFX_PHASE_PREP_CARDS) {
            event = TRICK_WAIT;
        }
        if (!event && (phase == RFX_PHASE_PREP_CARDS || (edges & RFX_SFX_CARD))) {
            sub_id = removed_banter_card(ctx, hud->hand_card_ids, hand_count);
            if (sub_id || (edges & RFX_SFX_CARD)) event = TRICK_CARD;
        }
        if (!event && phase_changed && phase == RFX_PHASE_GLASS_PICK) event = GLASS_WAIT;
        if (!event && (edges & RFX_SFX_CHEERS)) event = CHEERS;
        if (!event && ((ctx->prev_phase == RFX_PHASE_GLASS_PICK && phase == RFX_PHASE_RESOLUTION_AND_RULES) ||
                       (phase == RFX_PHASE_GLASS_PICK && (edges & RFX_SFX_GLASS)))) event = GLASS_SELECTED;
        if (!event && rule_edge) {
            event = FAM_RULE;
            sub_id = hud->active_rule_id;
        }
        if (!event && (edges & RFX_SFX_WIN)) event = DUEL_WIN;
        if (!event && ctx->pending_duel_draw) event = DUEL_DRAW;
        if (!event && (edges & RFX_SFX_LOSS)) event = DUEL_LOSE;
        if (event == DUEL_DRAW) ctx->pending_duel_draw = false;
        if (!event && ctx->pending_duel_win && !ctx->banter_voice_id && !paused)
            event = DUEL_WIN;
        if (event == DUEL_WIN) ctx->pending_duel_win = false;
        if (!event && !ctx->banter_voice_id && !paused && menu->menu_page == RFX_MENU_CLOSED &&
            (phase == RFX_PHASE_LINEUP_AND_CHANGE || phase == RFX_PHASE_PREP_CARDS ||
             phase == RFX_PHASE_GLASS_PICK) && dt_sec > 0.0) {
            ctx->idle_silence_sec += dt_sec;
            if (ctx->idle_silence_sec >= 9.0) {
                ctx->idle_silence_sec = 0.0;
                event = phase == RFX_PHASE_LINEUP_AND_CHANGE ? BOTTLE_WAIT :
                    phase == RFX_PHASE_PREP_CARDS ? TRICK_WAIT : GLASS_WAIT;
                sub_id = 0;
            }
        }
    }
    if (event) start_banter(ctx, event, sub_id, stage);
    if (event == SYS_CONTINUE && !ctx->banter_voice_id) start_banter(ctx, SYS_NEWGAME, 0, stage);
    ctx->banter_initialized = true;
    ctx->prev_scene = state->scene_mode;
    ctx->prev_phase = phase;
    ctx->prev_painting_line = painting ? hud->ui_cursor : 0;
    ctx->prev_tray_count = tray_count;
    ctx->prev_hand_count = hand_count;
    memcpy(ctx->prev_lineup, hud->tray_drink_ids, tray_count);
    memcpy(ctx->prev_hand_cards, hud->hand_card_ids, hand_count);
    ctx->prev_menu_page = menu->menu_page;
    ctx->prev_cutin_pulse = ux->cutin_sfx_pulse;
    ctx->prev_sfx_mask = hud->sfx_event_mask;
    pthread_mutex_unlock(&ctx->lock);
}

uint16_t rfx_audio_banter_active(const rfx_audio_ctx_t *ctx)
{
    return ctx ? atomic_load(&ctx->atomic_banter_id) : 0;
}

static size_t decode_bar_voice(uint8_t *restrict pcm, uint8_t line,
                               const uint8_t *restrict rows,
                               const uint8_t *restrict data, unsigned count)
{
    if (!line || line > count) return 0;
    const uint8_t *row = rows + (line - 1u) * BAR_VOICE_ROW_BYTES;
    size_t frames = read32(row + 8);
    if (!frames || !decode_voice(pcm, frames, data + read32(row), read32(row + 4))) return 0;

    uint8_t *restrict low = pcm;
    uint8_t *restrict high = pcm + frames;
    uint16_t previous = 0;
    for (size_t frame = 0; frame < frames; ++frame) {
        uint16_t delta = (uint16_t)low[frame] | (uint16_t)high[frame] << 8;
        previous = (uint16_t)(previous + delta);
        low[frame] = (uint8_t)previous;
        high[frame] = (uint8_t)(previous >> 8);
    }
    return frames;
}

static void select_bar_voice(rfx_audio_ctx_t *ctx, uint8_t line)
{
    if (line == ctx->bar_voice_id) return;
    ctx->bar_voice_id = line;
    ctx->bar_voice_cursor = 0;
    ctx->bar_voice_frames = decode_bar_voice(bar_voice_buf[ctx->bar_voice_active], line, ctx->bar_voice_rows,
                                             ctx->bar_voice_data, ctx->bar_voice_count);
}

static void *bar_voice_thread_fn(void *arg)
{
    rfx_audio_ctx_t *ctx = arg;
    pthread_mutex_lock(&ctx->lock);
    while (!atomic_load(&ctx->stop_thread)) {
        while (!atomic_load(&ctx->stop_thread) &&
               (ctx->paused || ctx->pending_bar_voice_id == ctx->bar_voice_id ||
                !ctx->bar_voice_rows || !ctx->bar_voice_data || atomic_load(&ctx->pcm_failed)))
            pthread_cond_wait(&ctx->bar_req, &ctx->lock);
        if (atomic_load(&ctx->stop_thread)) break;

        uint8_t target = ctx->pending_bar_voice_id;
        const uint8_t *rows = ctx->bar_voice_rows, *data = ctx->bar_voice_data;
        unsigned count = ctx->bar_voice_count;
        ctx->bar_voice_frames = ctx->bar_voice_cursor = 0;
        ctx->bar_voice_id = 0;
        ctx->bar_voice_decoding = true;
        pthread_mutex_unlock(&ctx->lock);

        unsigned staging = 1u - ctx->bar_voice_active;
        size_t frames = decode_bar_voice(bar_voice_buf[staging], target, rows, data, count);

        pthread_mutex_lock(&ctx->lock);
        if (ctx->pending_bar_voice_id == target && !atomic_load(&ctx->stop_thread)) {
            ctx->bar_voice_id = target;
            if (frames) {
                ctx->bar_voice_active = staging;
                ctx->bar_voice_frames = frames;
            }
            ctx->bar_voice_cursor = 0;
        }
        ctx->bar_voice_decoding = false;
        pthread_cond_broadcast(&ctx->decode_done);
    }
    pthread_mutex_unlock(&ctx->lock);
    return NULL;
}

static bool first_win_voice(uint8_t track)
{
    return track >= 145 && track <= 152;
}

static void mix_audio_chunk_locked(rfx_audio_ctx_t *ctx, int16_t *out, unsigned chunk_frames,
                                   const uint8_t *fade_from, float muffle, bool freeze_narrative, bool turbo)
{
    if (chunk_frames > AUDIO_FRAMES) chunk_frames = AUDIO_FRAMES;
    float vm = atomic_load(&ctx->vol_master);
    float vb = atomic_load(&ctx->vol_bgm) * vm;
    float vs = atomic_load(&ctx->vol_sfx) * vm;
    float vv = atomic_load(&ctx->vol_voice) * vm;
    const float declick_alpha = 1.0f - expf(-1.0f / (0.008f * 48000.0f));
    const float declick_target = ctx->paused ? 0.0f : 1.0f;
    const uint8_t *pcm_data = freeze_narrative ? NULL : ctx->music;
    if (!freeze_narrative && turbo != ctx->turbo) { ctx->turbo = turbo; ctx->ws_ready = false; ctx->ws_pos = WS_HOP; }
    const bool enhanced = atomic_load(&ctx->room_reverb);
    const float target_wet = enhanced ? 1.0f : 0.0f;
    if (!ctx->smooth_init) {
        ctx->smooth_vb = vb;
        ctx->smooth_vs = vs;
        ctx->smooth_vv = vv;
        ctx->smooth_reverb_wet = target_wet;
        ctx->smooth_init = true;
    }

    const struct room_params *room = NULL;
    uint8_t scene = atomic_load(&ctx->scene_mode);
    if ((enhanced || ctx->smooth_reverb_wet > 0.0f) &&
        scene < sizeof(room_presets) / sizeof(room_presets[0]) && room_presets[scene].sfx_wet > 0.0f)
        room = &room_presets[scene];
    const float room_sfx_wet = room ? room->sfx_wet : 0.0f;
    const float room_voice_wet = room ? room->voice_wet : 0.0f;
    const float effect_scale = 0.28f * 32767.0f;

    float eff_muffle = muffle;
    float pan_gain[2] = {1.0f, 1.0f};
    if (enhanced) {
        eff_muffle = fminf(1.0f, muffle + 0.38f * atomic_load(&ctx->drunk_pct));
        if (scene == RFX_SCENE_TABLETOP) {
            uint8_t slot = atomic_load(&ctx->pan_slot);
            float pan = slot == 0 ? -0.35f : slot == 2 ? 0.35f : 0.0f;
            pan_gain[0] = 1.0f - fmaxf(0.0f, pan * 0.5f);
            pan_gain[1] = 1.0f + fminf(0.0f, pan * 0.5f);
        }
    }
    float cutoff = 20000.0f * powf(350.0f / 20000.0f, eff_muffle);
    float omega = 2.0f * PI_F * cutoff / 48000.0f;
    float cosine = cosf(omega), alpha = sinf(omega) * 0.70710678118f;
    float inv = 1.0f / (1.0f + alpha);
    float b0 = (1.0f - cosine) * 0.5f * inv, b1 = 2.0f * b0;
    float a1 = -2.0f * cosine * inv, a2 = (1.0f - alpha) * inv;
        for (unsigned i = 0; i < chunk_frames; ++i) {
            ctx->smooth_vb += (vb - ctx->smooth_vb) * 0.002f;
            ctx->smooth_vs += (vs - ctx->smooth_vs) * 0.002f;
            ctx->smooth_vv += (vv - ctx->smooth_vv) * 0.002f;
            ctx->smooth_reverb_wet += (target_wet - ctx->smooth_reverb_wet) * 0.002f;
            ctx->declick_gain += (declick_target - ctx->declick_gain) * declick_alpha;
            if (fabsf(ctx->declick_gain - declick_target) < 1e-4f) ctx->declick_gain = declick_target;
            /* Clear muted tails once their gains have faded to silence. */
            if (vb == 0.0f && ctx->smooth_vb < 1e-4f) ctx->smooth_vb = 0.0f;
            if (vs == 0.0f && ctx->smooth_vs > 0.0f && ctx->smooth_vs < 1e-4f) {
                ctx->smooth_vs = 0.0f;
                dsp_reset(&ctx->room_sfx);
            }
            if (vv == 0.0f && ctx->smooth_vv > 0.0f && ctx->smooth_vv < 1e-4f) {
                ctx->smooth_vv = 0.0f;
                dsp_reset(&ctx->room_voice);
            }
            if (target_wet == 0.0f && ctx->smooth_reverb_wet > 0.0f && ctx->smooth_reverb_wet < 1e-4f) {
                ctx->smooth_reverb_wet = 0.0f;
                dsp_reset(&ctx->room_sfx);
                dsp_reset(&ctx->room_voice);
            }
            if (pcm_data && turbo && ctx->ws_pos == WS_HOP) wsola_next(ctx, pcm_data);
            float effects[2] = {0.0f, 0.0f};
            for (unsigned v = 0; v < sizeof(ctx->voices) / sizeof(ctx->voices[0]); ++v) {
                struct sfx_voice *voice = &ctx->voices[v];
                if (!voice->active) continue;
                for (unsigned c = 0; c < 2; ++c)
                    effects[c] += sample(voice->pcm.data, voice->pcm.frames, voice->cursor, c) / 32768.0f;
                if (++voice->cursor == voice->pcm.frames) voice->active = false;
            }
            float speech = 0.0f;
            bool bar_voice_active = !freeze_narrative && ctx->bar_voice_cursor < ctx->bar_voice_frames;
            if (bar_voice_active) {
                size_t frame = ctx->bar_voice_cursor++;
                const uint8_t *bar_pcm = bar_voice_buf[ctx->bar_voice_active];
                uint16_t v = (uint16_t)bar_pcm[frame] | (uint16_t)bar_pcm[ctx->bar_voice_frames + frame] << 8;
                speech = v < 32768u ? (float)v : (float)((int32_t)v - 65536);
            }
            bool ending_voice_active = !freeze_narrative && ctx->ending_voice_pcm &&
                ctx->ending_voice_cursor < ctx->ending_voice_frames;
            if (ending_voice_active) {
                size_t frame = ctx->ending_voice_cursor++;
                const uint8_t *pcm = ctx->ending_voice_pcm + frame * 2u;
                uint16_t v = (uint16_t)pcm[0] | (uint16_t)pcm[1] << 8;
                speech += v < 32768u ? (float)v : (float)((int32_t)v - 65536);
                if (ctx->ending_voice_cursor == ctx->ending_voice_frames) ctx->ending_voice_id = 0;
            }
            bool banter_active = (audio_device_open(ctx) || ctx->dump_fp) && ctx->banter_voice_pcm;
            if (banter_active) {
                uint16_t v = read16(ctx->banter_voice_pcm + 2u * ctx->banter_voice_cursor++);
                speech += v < 32768u ? (float)v : (float)((int32_t)v - 65536);
                if (ctx->banter_voice_cursor == ctx->banter_voice_frames) clear_banter(ctx);
            }
            bool reaction_active = !freeze_narrative && ctx->reaction.data != NULL;
            float duck = (reaction_active || bar_voice_active || ending_voice_active || banter_active)
                ? 0.4f : 0.0f;
            ctx->reaction_duck += (duck - ctx->reaction_duck) * 0.002f;
            for (unsigned c = 0; c < 2; ++c) {
                float y = 0.0f;
                if (!freeze_narrative) {
                    float x = pcm_data ? (turbo ? wsola_buf[WS_HOP * 2u + ctx->ws_pos * 2u + c] : sample(pcm_data, ctx->frames, ctx->cursor, c)) : 0.0f;
                    if (fade_from && !turbo) {
                        float gain = chunk_frames > 1u ? (float)i / (float)(chunk_frames - 1u) : 1.0f;
                        x = (1.0f - gain) * sample(fade_from, ctx->frames, ctx->cursor, c) + gain * x;
                    }
                    y = b0 * x + b1 * ctx->x1[c] + b0 * ctx->x2[c] - a1 * ctx->y1[c] - a2 * ctx->y2[c];
                    ctx->x2[c] = ctx->x1[c]; ctx->x1[c] = x;
                    ctx->y2[c] = ctx->y1[c]; ctx->y1[c] = y;
                    y *= (1.0f - ctx->reaction_duck) * ctx->smooth_vb;
                }
                if (enhanced) effects[c] *= pan_gain[c];
                y += effects[c] * effect_scale * ctx->smooth_vs;
                y += 0.8f * speech * ctx->smooth_vv;
                float reaction = 0.0f;
                if (reaction_active) {
                    reaction = sample(ctx->reaction.data, ctx->reaction.frames, ctx->reaction_cursor, c);
                    y += 0.8f * reaction * ctx->smooth_vv;
                }
                if (room && ctx->smooth_reverb_wet > 0.0f) {
                    float sfx_in = enhanced ? effects[c] * effect_scale * room_sfx_wet : 0.0f;
                    float voice_in = enhanced ? 0.8f * (speech + reaction) * room_voice_wet : 0.0f;
                    if (ctx->smooth_vs > 0.0f)
                        y += room_process(&ctx->room_sfx, c, sfx_in, room) * ctx->smooth_vs * ctx->smooth_reverb_wet;
                    if (ctx->smooth_vv > 0.0f)
                        y += room_process(&ctx->room_voice, c, voice_in, room) * ctx->smooth_vv * ctx->smooth_reverb_wet;
                }
                const float knee = 0.82f * 32767.0f, room_left = 32767.0f - knee;
                if (fabsf(y) > knee)
                    y = copysignf(knee + room_left * tanhf((fabsf(y) - knee) / room_left), y);
                if (y > 32767.0f) y = 32767.0f;
                if (y < -32768.0f) y = -32768.0f;
                out[i * 2u + c] = (int16_t)(y * ctx->declick_gain);
            }
            if (reaction_active && ++ctx->reaction_cursor == ctx->reaction.frames)
                ctx->reaction = (struct pcm_effect){0};
            if (pcm_data) { if (turbo) ++ctx->ws_pos; else ctx->cursor = advance(ctx->cursor, 1, ctx->frames); }
        }
}

void rfx_audio_update(rfx_audio_ctx_t *ctx, const rfx_render_state_t *state,
                      uint32_t stem_id, uint16_t sfx_event_mask,
                      uint8_t reaction_voice_id, uint8_t bar_dialogue_line, uint8_t turbo_hold)
{
    if (!ctx || !state) return;
    float muffle = state->audio_muffle_pct;
    if (!isfinite(muffle) || muffle < 0.0f) muffle = 0.0f;
    if (muffle > 1.0f) muffle = 1.0f;
    pthread_mutex_lock(&ctx->lock);
    if ((atomic_load(&ctx->room_reverb) || ctx->smooth_reverb_wet > 0.0f) &&
        atomic_load(&ctx->scene_mode) != state->scene_mode) {
        dsp_reset(&ctx->room_sfx);
        dsp_reset(&ctx->room_voice);
    }
    atomic_store(&ctx->scene_mode, state->scene_mode);
    atomic_store(&ctx->drunk_pct, isfinite(state->drunk_shader_pct)
        ? fmaxf(0.0f, fminf(1.0f, state->drunk_shader_pct)) : 0.0f);
    const bool freeze_narrative = ctx->paused;
    const bool async_active = audio_async_active(ctx);
    if (!freeze_narrative) {
        uint8_t bar_id = state->scene_mode == RFX_SCENE_BAR3D ? bar_dialogue_line : 0;
        if (async_active) {
            ctx->pending_bar_voice_id = bar_id;
            if (ctx->bar_thread_running && bar_id != ctx->bar_voice_id)
                pthread_cond_signal(&ctx->bar_req);
        } else {
            /* A device failure can leave the worker using the shared inflate arena. */
            if (ctx->bar_thread_running)
                while (ctx->bar_voice_decoding) pthread_cond_wait(&ctx->decode_done, &ctx->lock);
            select_bar_voice(ctx, bar_id);
        }
        const bool prologue = state->scene_mode == RFX_SCENE_PROLOGUE ||
                              state->scene_mode == RFX_SCENE_PROLOGUE_WALK;
        const bool victory_speech = state->active_video.reel_id == RFX_VICTORY_REEL ||
            (state->scene_mode == RFX_SCENE_BAR3D && !bar_dialogue_line && !state->scene_blackout);
        const bool reaction_speech = state->scene_mode == RFX_SCENE_TABLETOP ||
            state->scene_mode == RFX_SCENE_FLOWCHART;
        const bool keep_speech = first_win_voice(ctx->reaction_id) ? victory_speech :
            prologue || (reaction_speech && ctx->reaction_id <= RFX_REACTION_VOICE_COUNT);
        if (!keep_speech) {
            ctx->reaction = (struct pcm_effect){0};
            ctx->reaction_id = 0;
        }
        const bool start_speech = first_win_voice(reaction_voice_id) ? victory_speech : prologue || reaction_speech;
        if (start_speech && reaction_voice_id > 0 && reaction_voice_id <= RFX_VOICE_TRACK_COUNT) {
            ctx->reaction = ctx->reaction_tracks[reaction_voice_id - 1];
            ctx->reaction_cursor = 0;
            ctx->reaction_id = reaction_voice_id;
        }
        if (sfx_event_mask & RFX_SFX_PLAYER_GLASS) sfx_event_mask &= ~RFX_SFX_GLASS;
        for (unsigned event = 0; event < RFX_SFX_COUNT; ++event)
            if (sfx_event_mask & (1u << event)) trigger_sfx(ctx, event);
        if (state->scene_mode == RFX_SCENE_PROLOGUE && state->prologue_sounds) {
            for (unsigned event = 0; event < 16; ++event) {
                struct pcm_effect effect = ctx->prologue_effects[event];
                if ((state->prologue_sounds & (1u << event)) && effect.data)
                    *select_effect_voice(ctx) = (struct sfx_voice){.pcm = effect, .active = true};
            }
        }
    }
    const bool narrative_playing = !freeze_narrative && (
        ctx->reaction.data ||
        ctx->bar_voice_cursor < ctx->bar_voice_frames ||
        ctx->ending_voice_cursor < ctx->ending_voice_frames);
    if ((state->scene_mode != RFX_SCENE_TABLETOP &&
         !keep_scene_banter(ctx, state->scene_mode, bar_dialogue_line != 0)) ||
        narrative_playing) clear_banter(ctx);
    if (async_active) {
        ctx->pending_stem_id = stem_id;
        ctx->pending_stem_valid = true;
        ctx->pending_muffle = muffle;
        ctx->pending_turbo = turbo_hold != 0;
        sync_audio_atomics_locked(ctx);
        pthread_mutex_unlock(&ctx->lock);
        return;
    }
    sync_audio_atomics_locked(ctx);
    unsigned chunks = 1u;
    if (!audio_device_open(ctx) && ctx->dump_fp) {
        chunks = (unsigned)(ctx->dump_accum_frames / AUDIO_FRAMES);
        if (chunks > 16u) chunks = 16u;
        ctx->dump_accum_frames -= (double)chunks * AUDIO_FRAMES;
        if (!chunks) {
            pthread_mutex_unlock(&ctx->lock);
            return;
        }
    }
    const uint8_t *fade_from = NULL;
    if (!freeze_narrative && (!ctx->selected || ctx->stem != stem_id)) fade_from = select_stem(ctx, stem_id);
    for (unsigned chunk = 0; chunk < chunks; ++chunk) {
        mix_audio_chunk_locked(ctx, ctx->output, AUDIO_FRAMES, fade_from, muffle,
                               freeze_narrative, turbo_hold != 0);
        if (ctx->dump_fp) fwrite(ctx->output, sizeof(int16_t), AUDIO_FRAMES * 2u, ctx->dump_fp);
        fade_from = NULL;
    }
    sync_audio_atomics_locked(ctx);
    pthread_mutex_unlock(&ctx->lock);
}

#if defined(RFX_BACKEND_SDL3)
static void SDLCALL sdl_audio_get_cb(void *userdata, SDL_AudioStream *stream,
                                    int additional_amount, int total_amount)
{
    (void)total_amount;
    if (additional_amount <= 0 || !userdata || !stream) return;
    rfx_audio_ctx_t *ctx = userdata;
    if (atomic_load(&ctx->stop_thread) || atomic_load(&ctx->pcm_failed)) return;

    int remaining = additional_amount / (int)(2u * sizeof(int16_t));
    if (remaining <= 0) return;
    int16_t local_out[256 * 2];
    while (remaining > 0 && !atomic_load(&ctx->stop_thread)) {
        unsigned chunk = remaining > 256 ? 256u : (unsigned)remaining;
        pthread_mutex_lock(&ctx->lock);
        const uint8_t *fade_from = NULL;
        if (!ctx->paused && ctx->pending_stem_valid &&
            (!ctx->selected || ctx->stem != ctx->pending_stem_id))
            fade_from = select_stem(ctx, ctx->pending_stem_id);
        mix_audio_chunk_locked(ctx, local_out, chunk, fade_from, ctx->pending_muffle,
                               ctx->paused, ctx->pending_turbo);
        sync_audio_atomics_locked(ctx);
        pthread_mutex_unlock(&ctx->lock);

        if (!SDL_PutAudioStreamData(stream, local_out, (int)(chunk * 2u * sizeof(int16_t)))) {
            atomic_store(&ctx->pcm_failed, true);
            break;
        }
        remaining -= (int)chunk;
    }
}
#endif

#if !defined(RFX_BACKEND_SDL3)
static void *audio_thread_fn(void *arg)
{
    rfx_audio_ctx_t *ctx = arg;
    int16_t local_out[AUDIO_FRAMES * 2u];
    while (!atomic_load(&ctx->stop_thread)) {
        pthread_mutex_lock(&ctx->lock);
        const uint8_t *fade_from = NULL;
        if (!ctx->paused && ctx->pending_stem_valid &&
            (!ctx->selected || ctx->stem != ctx->pending_stem_id))
            fade_from = select_stem(ctx, ctx->pending_stem_id);
        mix_audio_chunk_locked(ctx, local_out, AUDIO_FRAMES, fade_from, ctx->pending_muffle,
                               ctx->paused, ctx->pending_turbo);
        sync_audio_atomics_locked(ctx);
        pthread_mutex_unlock(&ctx->lock);

        size_t offset = 0;
        while (offset < AUDIO_FRAMES && !atomic_load(&ctx->stop_thread)) {
            snd_pcm_sframes_t written = snd_pcm_writei(
                ctx->pcm, local_out + offset * 2u, AUDIO_FRAMES - offset);
            if (written > 0) {
                offset += (size_t)written;
                continue;
            }
            if (atomic_load(&ctx->stop_thread)) break;
            if (written == 0) continue;
            if (snd_pcm_recover(ctx->pcm, (int)written, 1) < 0) {
                atomic_store(&ctx->pcm_failed, true);
                fprintf(stderr, "audio: PCM device failed (%s); falling back to silent timing\n", snd_strerror((int)written));
                break;
            }
        }
        if (atomic_load(&ctx->pcm_failed)) break;
    }
    return NULL;
}
#endif

static void stop_audio_playback(rfx_audio_ctx_t *ctx)
{
    atomic_store(&ctx->stop_thread, true);
#if defined(RFX_BACKEND_SDL3)
    if (ctx->stream) {
        SDL_SetAudioStreamGetCallback(ctx->stream, NULL, NULL);
        SDL_DestroyAudioStream(ctx->stream);
        ctx->stream = NULL;
    }
    ctx->callback_active = false;
#else
    if (ctx->thread_running) {
        if (ctx->pcm) snd_pcm_drop(ctx->pcm);
        pthread_join(ctx->thread, NULL);
        ctx->thread_running = false;
    }
#endif
    if (ctx->bar_thread_running) {
        pthread_mutex_lock(&ctx->lock);
        pthread_cond_broadcast(&ctx->bar_req);
        pthread_mutex_unlock(&ctx->lock);
        pthread_join(ctx->bar_thread, NULL);
        ctx->bar_thread_running = false;
    }
#if defined(RFX_BACKEND_SDL3)
    if (ctx->sdl_audio_init) {
        SDL_QuitSubSystem(SDL_INIT_AUDIO);
        ctx->sdl_audio_init = false;
    }
#else
    if (ctx->pcm) {
        snd_pcm_close(ctx->pcm);
        ctx->pcm = NULL;
    }
#endif
}

void rfx_audio_shutdown(rfx_audio_ctx_t *ctx)
{
    if (!ctx) return;
    stop_audio_playback(ctx);
    if (ctx->dump_fp) fclose(ctx->dump_fp);
    if (ctx->bar_req_init) pthread_cond_destroy(&ctx->bar_req);
    pthread_cond_destroy(&ctx->decode_done);
    pthread_mutex_destroy(&ctx->lock);
    memset(ctx, 0, sizeof(*ctx));
}

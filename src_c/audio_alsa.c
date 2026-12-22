#define _DEFAULT_SOURCE
#include "rfx_platform.h"

#include <alsa/asoundlib.h>
#include <errno.h>
#include <math.h>
#include <pthread.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>
#include <zlib.h>

#define AUDIO_FRAMES 800u
#define BAR_VOICE_MAX_FRAMES (20u * 48000u)
#define BAR_VOICE_ROW_BYTES 12u
#define WS_HOP 256u
#define WS_SEARCH 64
#define BATTLE_STEM_FIRST UINT32_C(0x10100)
#define BATTLE_STEM_END UINT32_C(0x10700)
#define REACTION_VOICE_BASE UINT32_C(0x30000)
#define PI_F 3.14159265358979323846f

enum banter_event {
    BATTLE_START = 1, BOTTLE_WAIT, BOTTLE_CONFIRM, BOTTLE_CHANGE, TRICK_WAIT,
    TRICK_CARD, GLASS_WAIT, GLASS_SELECTED, CHEERS, FAM_RULE, DUEL_WIN, DUEL_DRAW, DUEL_LOSE
};

struct pcm_effect {
    const uint8_t *data;
    size_t frames;
};

struct sfx_voice {
    struct pcm_effect pcm;
    size_t cursor;
    float phase, inc, env, decay, freq_end;
    bool active;
};

struct rfx_audio_ctx {
    pthread_mutex_t lock;
    snd_pcm_t *pcm;
    const uint8_t *toc;
    uint32_t count;
    const uint8_t *data, *music;
    size_t frames, cursor;
    uint32_t stem;
    bool selected, turbo, ws_ready, paused, hardware_pause;
    unsigned ws_pos;
    float x1[2], x2[2], y1[2], y2[2];
    struct pcm_effect effects[RFX_SFX_COUNT];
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
    double banter_remain_sec;
    uint32_t banter_rng;
    uint16_t banter_voice_id, banter_last_voice, prev_sfx_mask;
    bool banter_initialized;
    uint8_t prev_scene, prev_phase, prev_tray_count, prev_hand_count, prev_menu_page, prev_cutin_pulse;
    uint8_t prev_lineup[RFX_MAX_TRAY_SLOTS], prev_hand_cards[RFX_MAX_HAND_CARDS];
    struct sfx_voice voices[4];
    int16_t output[AUDIO_FRAMES * 2u];
};

static struct rfx_audio_ctx g_audio_ctx;
static uint8_t bar_voice_pcm[2u * BAR_VOICE_MAX_FRAMES];
static union { max_align_t align; uint8_t bytes[131072]; } inflate_arena;
static size_t inflate_used;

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

static void clear_banter(rfx_audio_ctx_t *ctx)
{
    ctx->banter_voice_id = 0;
    ctx->banter_voice_pcm = NULL;
    ctx->banter_voice_cursor = ctx->banter_voice_frames = 0;
    ctx->banter_remain_sec = 0.0;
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
    if (pthread_mutex_init(&ctx->lock, NULL) != 0) return false;
    const char *driver = getenv("SDL_AUDIODRIVER");
    if (headless || (driver && !strcmp(driver, "dummy"))) return true;
    const char *devices[] = { "plughw:0,0", "default" };
    for (size_t i = 0; i < sizeof(devices) / sizeof(devices[0]); ++i) {
        snd_pcm_t *pcm = NULL;
        if (snd_pcm_open(&pcm, devices[i], SND_PCM_STREAM_PLAYBACK,
                         SND_PCM_NONBLOCK) < 0) continue;
        if (snd_pcm_set_params(pcm, SND_PCM_FORMAT_S16_LE,
                               SND_PCM_ACCESS_RW_INTERLEAVED, 2, 48000, 1,
                               50000) == 0) {
            ctx->pcm = pcm;
            break;
        }
        snd_pcm_close(pcm);
    }
    return true;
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

static bool mount_ending_voices(const uint8_t *bank, uint64_t size,
                                const uint8_t **out_rows, const uint8_t **out_data, unsigned *out_count)
{
    if (size < 8 || memcmp(bank, "BVA2", 4) || bank[6] || bank[7]) return false;
    unsigned count = bank[4] | (unsigned)bank[5] << 8;
    uint64_t header = 8u + (uint64_t)count * 12u;
    if (header > size) return false;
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
    if (length < 8u * 1024u * 1024u || page_size <= 0) return;
    size_t page = (size_t)page_size;
    size_t skip = (page - (uintptr_t)data % page) % page;
    if (skip < length && length - skip >= page)
        (void)madvise((void *)(data + skip), (length - skip) / page * page, MADV_DONTNEED);
}

bool rfx_audio_mount_pak(rfx_audio_ctx_t *ctx, const rfx_mapped_file_t *pak)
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
    ctx->banter_last_voice = 0;
    ctx->banter_rng = UINT32_C(0x9e3779b9);
    clear_banter(ctx);
    memset(ctx->reaction_tracks, 0, sizeof(ctx->reaction_tracks));
    ctx->reaction = (struct pcm_effect){0};
    ctx->reaction_cursor = 0;
    ctx->reaction_duck = 0;
    ctx->bar_voice_rows = NULL;
    ctx->bar_voice_data = NULL;
    ctx->bar_voice_count = 0;
    ctx->bar_voice_id = 0;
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
    const long page_size = sysconf(_SC_PAGESIZE);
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
                len != 8u + 8u * read16(bank + 4)) return false;
            ctx->banter_rows = bank + 8;
            ctx->banter_count = read16(bank + 4);
        } else if (kind == 66) {
            if (ctx->banter_voice_rows || read32(entry + 4) || read32(entry + 24) != 48000 ||
                read32(entry + 28) != 1 || !mount_ending_voices(pak->data + start, len,
                    &ctx->banter_voice_rows, &ctx->banter_voice_data, &ctx->banter_voice_count)) return false;
            drop_inactive_pages(pak->data + start, (size_t)len, page_size);
        } else if (kind == 57) {
            if (ctx->ending_voice_rows || read32(entry + 4) || read32(entry + 24) != 48000 ||
                read32(entry + 28) != 1 || !mount_ending_voices(pak->data + start, len,
                    &ctx->ending_voice_rows, &ctx->ending_voice_data, &ctx->ending_voice_count) ||
                ctx->ending_voice_count > 255) return false;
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
        if (row[0] < BATTLE_START || row[0] > DUEL_LOSE || !row[2] ||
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
    /* The mapping must remain alive until unmount or shutdown. */
    ctx->toc = toc;
    ctx->count = count;
    /* The mapping base is recovered from the TOC offset during selection. */
    ctx->data = pak->data;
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
    for (unsigned i = 0; i < 4; ++i) {
        if (!ctx->voices[i].active) return &ctx->voices[i];
        if (ctx->voices[i].env < voice->env) voice = &ctx->voices[i];
    }
    return voice;
}

void rfx_audio_ending_scene(rfx_audio_ctx_t *ctx, const rfx_ending_scene_t *scene)
{
    if (!ctx || !scene || ctx->paused) return;
    pthread_mutex_lock(&ctx->lock);
    if (scene->trick_sfx_card >= 1 && scene->trick_sfx_card <= 12) {
        struct pcm_effect effect = ctx->trick_effects[scene->trick_sfx_card - 1];
        if (effect.data) *select_effect_voice(ctx) = (struct sfx_voice){.pcm = effect, .active = true, .env = 1.f};
    }
    if (scene->active) {
        if (scene->sfx_id >= 1 && scene->sfx_id <= ctx->ending_sfx_count) {
            struct pcm_effect effect = ctx->ending_sfx[scene->sfx_id - 1];
            if (effect.data) *select_effect_voice(ctx) = (struct sfx_voice){.pcm = effect, .active = true, .env = 1.f};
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
    if (!ctx || !extra || ctx->paused) return;
    pthread_mutex_lock(&ctx->lock);
    if (extra->cutin_sfx_pulse != ctx->last_cutin_pulse) {
        ctx->last_cutin_pulse = extra->cutin_sfx_pulse;
        unsigned id = extra->cutin_sfx_pulse & 0x0fu;
        if (id >= 1u && id <= 6u) {
            struct pcm_effect effect = ctx->femme_trick_sfx[id - 1u];
            if (effect.data)
                *select_effect_voice(ctx) = (struct sfx_voice){.pcm = effect, .active = true, .env = 1.f};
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
            *select_effect_voice(ctx) = (struct sfx_voice){.pcm = effect, .active = true, .env = 1.f};
    }
}

static void trigger_sfx(rfx_audio_ctx_t *ctx, unsigned event)
{
    static const struct { float start, end, duration, level; } tones[] = {
        { 1100, 800, 0.035f, 0.35f }, { 1400, 1800, 0.050f, 0.45f },
        { 850, 500, 0.055f, 0.45f }, { 1500, 2200, 0.120f, 0.65f },
        { 2400, 3000, 0.160f, 0.60f }, { 220, 75, 0.150f, 0.75f },
        { 330, 100, 0.180f, 0.75f }, { 500, 1500, 0.280f, 0.70f },
        { 180, 55, 0.240f, 0.80f }, { 650, 2000, 0.350f, 0.70f }
    };
    struct pcm_effect effect = ctx->effects[event];
    if (!effect.data && ((1u << event) & (RFX_SFX_CHEERS | RFX_SFX_FIRST_WIN))) return;
    struct sfx_voice *voice = select_effect_voice(ctx);
    *voice = (struct sfx_voice){ .pcm = effect, .active = true };
    if (effect.data) {
        voice->env = 1.0f;
        return;
    }
    if (event == 11 || event == 13) event = 4;
    if (event == 12) event = 0;
    voice->inc = 2.0f * PI_F * tones[event].start / 48000.0f;
    voice->freq_end = 2.0f * PI_F * tones[event].end / 48000.0f;
    voice->env = tones[event].level;
    voice->decay = tones[event].level / (tones[event].duration * 48000.0f);
}

static const uint8_t *select_stem(rfx_audio_ctx_t *ctx, uint32_t stem_id)
{
    const uint8_t *selected = NULL;
    uint32_t best = UINT32_MAX;
    for (uint32_t i = 0; i < ctx->count; ++i) {
        const uint8_t *entry = ctx->toc + (size_t)i * 64u;
        uint32_t id = read32(entry + 4);
        if (read32(entry) != 4 || is_effect(id) || is_prologue_effect(id) || is_reaction_voice(id)) continue;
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
    if (same_timeline) return old_music;

    ctx->cursor = 0;
    memset(ctx->x1, 0, sizeof(ctx->x1)); memset(ctx->x2, 0, sizeof(ctx->x2));
    memset(ctx->y1, 0, sizeof(ctx->y1)); memset(ctx->y2, 0, sizeof(ctx->y2));
    return NULL;
}


void rfx_audio_set_paused(rfx_audio_ctx_t *ctx, bool paused, uint32_t next_stem)
{
    if (!ctx || ctx->paused == paused) return;
    ctx->paused = paused;
    if (!ctx->pcm) return;
    if (paused) {
        // If the device cannot pause, stop supplying frames and let its short queue play out.
        ctx->hardware_pause = snd_pcm_pause(ctx->pcm, 1) == 0;
    } else if (ctx->selected && ctx->stem != next_stem) {
        (void)snd_pcm_drop(ctx->pcm);
        (void)snd_pcm_prepare(ctx->pcm);
    } else if (ctx->hardware_pause) {
        if (snd_pcm_pause(ctx->pcm, 0) < 0) (void)snd_pcm_prepare(ctx->pcm);
    } else if (snd_pcm_state(ctx->pcm) == SND_PCM_STATE_XRUN) {
        (void)snd_pcm_prepare(ctx->pcm);
    }
}

uint8_t rfx_audio_reaction_active(const rfx_audio_ctx_t *ctx, uint8_t pending)
{
    if (!ctx || ctx->paused) return 0;
    if (pending && pending <= RFX_REACTION_VOICE_COUNT)
        return ctx->reaction_tracks[pending - 1].data ? pending : 0;
    return ctx->reaction.data ? ctx->reaction_id : 0;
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
    ctx->banter_remain_sec = ctx->banter_voice_frames / 48000.0;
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
    if (!ctx || !ctx->banter_count || !state || !hud || !menu || !ux) return;
    pthread_mutex_lock(&ctx->lock);
    const uint8_t phase = hud->match_phase;
    const bool tabletop = state->scene_mode == RFX_SCENE_TABLETOP;
    const bool entering = tabletop && (!ctx->banter_initialized || ctx->prev_scene != RFX_SCENE_TABLETOP);
    const bool phase_changed = phase != ctx->prev_phase;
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

    if (!paused && ctx->banter_voice_id && dt_sec > 0.0) {
        ctx->banter_remain_sec -= dt_sec;
        if (!ctx->pcm && ctx->banter_remain_sec <= 0.0) clear_banter(ctx);
    }
    if (!tabletop || speech || (!rule_menu && (paused || menu->menu_page != RFX_MENU_CLOSED))) {
        clear_banter(ctx);
    } else {
        enum banter_event event = 0;
        uint8_t sub_id = 0;
        if (rule_menu) {
            if (rule_edge) {
                event = FAM_RULE;
                sub_id = hud->active_rule_id;
            }
        } else if (entering) {
            event = phase == RFX_PHASE_LINEUP_AND_CHANGE ? BOTTLE_WAIT : BATTLE_START;
        } else if (phase == RFX_PHASE_LINEUP_AND_CHANGE) {
            if (phase_changed) event = BOTTLE_WAIT;
            else if (tray_count != ctx->prev_tray_count ||
                     memcmp(ctx->prev_lineup, hud->tray_drink_ids, tray_count)) event = BOTTLE_CHANGE;
        } else if (ctx->prev_phase == RFX_PHASE_LINEUP_AND_CHANGE) {
            event = phase == RFX_PHASE_GLASS_PICK ? GLASS_WAIT :
                phase == RFX_PHASE_PREP_CARDS ? TRICK_WAIT : BOTTLE_CONFIRM;
        } else if (phase_changed && phase == RFX_PHASE_PREP_CARDS) {
            event = TRICK_WAIT;
        }
        if (!event && (phase == RFX_PHASE_PREP_CARDS || (edges & RFX_SFX_CARD))) {
            sub_id = removed_banter_card(ctx, hud->hand_card_ids, hand_count);
            if (sub_id || (edges & RFX_SFX_CARD)) event = TRICK_CARD;
        }
        if (!event && phase_changed && phase == RFX_PHASE_GLASS_PICK) event = GLASS_WAIT;
        if (!event && ((ctx->prev_phase == RFX_PHASE_GLASS_PICK && phase == RFX_PHASE_RESOLUTION_AND_RULES) ||
                       (phase == RFX_PHASE_GLASS_PICK && (edges & RFX_SFX_GLASS)))) event = GLASS_SELECTED;
        if (!event && (edges & RFX_SFX_CHEERS)) event = CHEERS;
        if (!event && rule_edge) {
            event = FAM_RULE;
            sub_id = hud->active_rule_id;
        }
        if (!event && (edges & RFX_SFX_WIN)) event = DUEL_WIN;
        if (!event && (edges & RFX_SFX_LOSS)) event = DUEL_LOSE;
        if (!event && phase_changed && phase == RFX_PHASE_MATCH_OVER &&
            !((hud->sfx_event_mask | edges) & (RFX_SFX_WIN | RFX_SFX_LOSS))) event = DUEL_DRAW;
        if (event) {
            unsigned stage = hud->story_level;
            start_banter(ctx, event, sub_id, stage < 1 ? 1 : stage > 5 ? 5 : stage);
        }
    }
    ctx->banter_initialized = true;
    ctx->prev_scene = state->scene_mode;
    ctx->prev_phase = phase;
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
    return ctx ? ctx->banter_voice_id : 0;
}

static void select_bar_voice(rfx_audio_ctx_t *ctx, uint8_t line)
{
    if (line == ctx->bar_voice_id) return;
    ctx->bar_voice_id = line;
    ctx->bar_voice_cursor = ctx->bar_voice_frames = 0;
    if (!line || line > ctx->bar_voice_count) return;

    const uint8_t *row = ctx->bar_voice_rows + (line - 1u) * BAR_VOICE_ROW_BYTES;
    const uint8_t *source = ctx->bar_voice_data + read32(row);
    uLong length = read32(row + 4);
    size_t frames = read32(row + 8);
    if (!frames) return;
    if (!decode_voice(bar_voice_pcm, frames, source, length))
        return;

    uint16_t previous = 0;
    for (size_t frame = 0; frame < frames; ++frame) {
        uint16_t delta = (uint16_t)bar_voice_pcm[frame] | (uint16_t)bar_voice_pcm[frames + frame] << 8;
        previous = (uint16_t)(previous + delta);
        bar_voice_pcm[frame] = (uint8_t)previous;
        bar_voice_pcm[frames + frame] = (uint8_t)(previous >> 8);
    }
    ctx->bar_voice_frames = frames;
}

static bool first_win_voice(uint8_t track)
{
    return track >= 145 && track <= 152;
}

void rfx_audio_update(rfx_audio_ctx_t *ctx, const rfx_render_state_t *state,
                      uint32_t stem_id, uint16_t sfx_event_mask,
                      uint8_t reaction_voice_id, uint8_t bar_dialogue_line, uint8_t turbo_hold)
{
    if (!ctx || !state || ctx->paused) return;
    pthread_mutex_lock(&ctx->lock);
    select_bar_voice(ctx, state->scene_mode == RFX_SCENE_BAR3D ? bar_dialogue_line : 0);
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
    if (state->scene_mode != RFX_SCENE_TABLETOP || ctx->reaction.data ||
        ctx->bar_voice_cursor < ctx->bar_voice_frames ||
        ctx->ending_voice_cursor < ctx->ending_voice_frames) clear_banter(ctx);
    const uint8_t *fade_from = NULL;
    if (!ctx->selected || ctx->stem != stem_id) fade_from = select_stem(ctx, stem_id);
    const uint8_t *pcm_data = ctx->music;
    if (sfx_event_mask & RFX_SFX_PLAYER_GLASS) sfx_event_mask &= ~RFX_SFX_GLASS;
    for (unsigned event = 0; event < RFX_SFX_COUNT; ++event)
        if (sfx_event_mask & (1u << event)) trigger_sfx(ctx, event);
    if (state->scene_mode == RFX_SCENE_PROLOGUE && state->prologue_sounds) {
        for (unsigned event = 0; event < 16; ++event) {
            struct pcm_effect effect = ctx->prologue_effects[event];
            if ((state->prologue_sounds & (1u << event)) && effect.data)
                *select_effect_voice(ctx) = (struct sfx_voice){.pcm = effect, .active = true, .env = 1.f};
        }
    }
    bool turbo = turbo_hold != 0;
    if (turbo != ctx->turbo) { ctx->turbo = turbo; ctx->ws_ready = false; ctx->ws_pos = WS_HOP; }
    float muffle = state->audio_muffle_pct;
    if (!isfinite(muffle) || muffle < 0.0f) muffle = 0.0f;
    if (muffle > 1.0f) muffle = 1.0f;
    float cutoff = 20000.0f * powf(350.0f / 20000.0f, muffle);
    float omega = 2.0f * PI_F * cutoff / 48000.0f;
    float cosine = cosf(omega), alpha = sinf(omega) * 0.70710678118f;
    float inv = 1.0f / (1.0f + alpha);
    float b0 = (1.0f - cosine) * 0.5f * inv, b1 = 2.0f * b0;
    float a1 = -2.0f * cosine * inv, a2 = (1.0f - alpha) * inv;
    for (unsigned i = 0; i < AUDIO_FRAMES; ++i) {
        if (pcm_data && turbo && ctx->ws_pos == WS_HOP) wsola_next(ctx, pcm_data);
        float effects[2] = {0.0f, 0.0f};
        for (unsigned v = 0; v < 4; ++v) {
            struct sfx_voice *voice = &ctx->voices[v];
            if (!voice->active) continue;
            if (voice->pcm.data) {
                for (unsigned c = 0; c < 2; ++c)
                    effects[c] += sample(voice->pcm.data, voice->pcm.frames, voice->cursor, c) / 32768.0f;
                if (++voice->cursor == voice->pcm.frames) voice->active = false;
                continue;
            }
            float tone = sinf(voice->phase) * voice->env;
            effects[0] += tone;
            effects[1] += tone;
            voice->phase += voice->inc;
            if (voice->phase >= 2.0f * PI_F) voice->phase -= 2.0f * PI_F;
            voice->inc += (voice->freq_end - voice->inc) * voice->decay / voice->env;
            voice->env -= voice->decay;
            if (voice->env <= voice->decay) voice->active = false;
        }
        float speech = 0.0f;
        bool bar_voice_active = ctx->bar_voice_cursor < ctx->bar_voice_frames;
        if (bar_voice_active) {
            size_t frame = ctx->bar_voice_cursor++;
            uint16_t v = (uint16_t)bar_voice_pcm[frame] | (uint16_t)bar_voice_pcm[ctx->bar_voice_frames + frame] << 8;
            speech = v < 32768u ? (float)v : (float)((int32_t)v - 65536);
        }
        bool ending_voice_active = ctx->ending_voice_pcm && ctx->ending_voice_cursor < ctx->ending_voice_frames;
        if (ending_voice_active) {
            size_t frame = ctx->ending_voice_cursor++;
            const uint8_t *pcm = ctx->ending_voice_pcm + frame * 2u;
            uint16_t v = (uint16_t)pcm[0] | (uint16_t)pcm[1] << 8;
            speech += v < 32768u ? (float)v : (float)((int32_t)v - 65536);
            if (ctx->ending_voice_cursor == ctx->ending_voice_frames) ctx->ending_voice_id = 0;
        }
        bool banter_active = ctx->pcm && ctx->banter_voice_pcm;
        if (banter_active) {
            uint16_t v = read16(ctx->banter_voice_pcm + 2u * ctx->banter_voice_cursor++);
            speech += v < 32768u ? (float)v : (float)((int32_t)v - 65536);
            if (ctx->banter_voice_cursor == ctx->banter_voice_frames) clear_banter(ctx);
        }
        float duck = (ctx->reaction.data || bar_voice_active || ending_voice_active || banter_active)
            ? 0.4f : 0.0f;
        ctx->reaction_duck += (duck - ctx->reaction_duck) * 0.002f;
        for (unsigned c = 0; c < 2; ++c) {
            float x = pcm_data ? (turbo ? wsola_buf[WS_HOP * 2u + ctx->ws_pos * 2u + c] : sample(pcm_data, ctx->frames, ctx->cursor, c)) : 0.0f;
            if (fade_from && !turbo) {
                float gain = (float)i / (float)(AUDIO_FRAMES - 1u);
                x = (1.0f - gain) * sample(fade_from, ctx->frames, ctx->cursor, c) + gain * x;
            }
            float y = b0 * x + b1 * ctx->x1[c] + b0 * ctx->x2[c] - a1 * ctx->y1[c] - a2 * ctx->y2[c];
            ctx->x2[c] = ctx->x1[c]; ctx->x1[c] = x;
            ctx->y2[c] = ctx->y1[c]; ctx->y1[c] = y;
            y *= 1.0f - ctx->reaction_duck;
            y += effects[c] * (0.28f * 32767.0f);
            y += 0.8f * speech;
            if (ctx->reaction.data)
                y += 0.8f * sample(ctx->reaction.data, ctx->reaction.frames, ctx->reaction_cursor, c);
            if (y > 32767.0f) y = 32767.0f;
            if (y < -32768.0f) y = -32768.0f;
            ctx->output[i * 2u + c] = (int16_t)y;
        }
        if (ctx->reaction.data && ++ctx->reaction_cursor == ctx->reaction.frames)
            ctx->reaction = (struct pcm_effect){0};
        if (pcm_data) { if (turbo) ++ctx->ws_pos; else ctx->cursor = advance(ctx->cursor, 1, ctx->frames); }
    }
    if (ctx->pcm) {
        snd_pcm_sframes_t written = snd_pcm_writei(ctx->pcm, ctx->output, AUDIO_FRAMES);
        if (written == -EPIPE || written == -ESTRPIPE) (void)snd_pcm_prepare(ctx->pcm);
    }
    pthread_mutex_unlock(&ctx->lock);
}

void rfx_audio_shutdown(rfx_audio_ctx_t *ctx)
{
    if (!ctx) return;
    if (ctx->pcm) snd_pcm_close(ctx->pcm);
    pthread_mutex_destroy(&ctx->lock);
    memset(ctx, 0, sizeof(*ctx));
}

#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif

#include "rfx_platform.h"

#include <errno.h>
#include <fcntl.h>
#include <linux/media.h>
#include <linux/videodev2.h>
#include <limits.h>
#include <poll.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>

#ifndef V4L2_PIX_FMT_AV1_FRAME
#define V4L2_PIX_FMT_AV1_FRAME v4l2_fourcc('A', 'V', '1', 'F')
#endif

#if defined(RFX_HAVE_AVCODEC)
#include <libavcodec/avcodec.h>
#include <libavutil/frame.h>
#include <libavutil/imgutils.h>

enum { SW_MAX_W = 1920, SW_MAX_H = 1088, SW_SLOTS = 2 };
static uint8_t sw_nv12[SW_SLOTS][SW_MAX_W * SW_MAX_H * 3 / 2];
static bool sw_held[SW_SLOTS];
#endif

enum {
    REELS = RFX_EXTRAS_REEL + 1, REQUIRED_REELS = RFX_BAR_MOTION_REEL, MAX_CUES = 256, RECORD_BYTES = 64,
    WIDTH = 1280, HEIGHT = 720, CAPTURE_COUNT = 8, OUTPUT_COUNT = 2,
    OUTPUT_BYTES = 512 * 1024, AV1_OUTPUT_BYTES = 2 * 1024 * 1024,
    VLD_PADDING_BYTES = 2048, IVF_HEADER_BYTES = 32, IVF_FRAME_BYTES = 12,
    RPK_FLAG_AV1 = 4,
    PATTERN_SIDE = 64, PATTERN_COUNT = 3
};

struct reel {
    const uint8_t *data;
    size_t size;
    uint32_t width, height;
};

struct cue_entry {
    uint32_t reel, clip;
    uint64_t start_pts, outcome_pts, end_pts;
    size_t start, idr, outcome, outcome_idr, end;
};

struct nal {
    const uint8_t *start, *header, *end;
};

struct bits {
    const uint8_t *cur, *end;
    unsigned byte, left, zeros, count;
    bool bad;
};

struct capture {
    int fd;
    bool dequeued, held, reference;
    struct v4l2_h264_dpb_entry dpb;
};

struct output {
    uint8_t *data;
    size_t size;
    int request;
};

struct picture {
    struct v4l2_ctrl_h264_slice_params slice;
    struct v4l2_ctrl_h264_decode_params decode;
    struct v4l2_ctrl_h264_pred_weights weights;
    uint16_t forget;
    int32_t poc_msb;
    int64_t frame_num_offset;
    bool has_weights;
};

struct rfx_video_ctx {
#if defined(RFX_HAVE_AVCODEC)
    AVCodecContext *av_ctx;
    AVPacket *av_pkt;
    AVFrame *av_frame;
#endif
    struct reel reels[REELS];
    struct cue_entry cues[MAX_CUES];
    size_t cue_count;
    const struct cue_entry *active;
    const uint8_t *cursor, *loop_start, *end;
    uint64_t deadline, end_pts, frame_number, loop_frame;
    uint64_t frames_decoded;
    double last_switch_ms, max_switch_ms;
    bool initialized, turbo, loop, av1;

    uint8_t pattern[PATTERN_COUNT][PATTERN_SIDE * PATTERN_SIDE * 3 / 2];
    bool pattern_held[PATTERN_COUNT];

    int video_fd, media_fd;
    struct capture capture[CAPTURE_COUNT];
    struct output output[OUTPUT_COUNT];
    bool hw_active, slice_control, raw_slice;
    unsigned output_index, dpb_count, refs[CAPTURE_COUNT];
    uint64_t sequence;
    uint32_t width, height, stride, uv_offset;
    struct v4l2_ctrl_h264_sps sps;
    struct v4l2_ctrl_h264_pps pps;
    struct v4l2_ctrl_h264_scaling_matrix sps_scaling, scaling;
    struct picture picture;
    bool have_sps, have_pps, sps_matrix;
    int32_t prev_poc_msb;
    uint16_t prev_poc_lsb, prev_frame_num;
    int64_t frame_num_offset;
    uint64_t paused_at;
};

static struct rfx_video_ctx g_video_ctx;

rfx_video_ctx_t *rfx_video_static_ctx(void)
{
    return &g_video_ctx;
}

static uint64_t monotonic_ns(void)
{
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0)
        return 0;
    return (uint64_t)ts.tv_sec * UINT64_C(1000000000) + (uint64_t)ts.tv_nsec;
}

static uint64_t read_le(const uint8_t *p, unsigned bytes)
{
    uint64_t value = 0;
    for (unsigned i = 0; i < bytes; ++i)
        value |= (uint64_t)p[i] << (8 * i);
    return value;
}

static bool in_range(uint64_t offset, uint64_t length, size_t size)
{
    return offset <= size && length <= size - offset;
}

static bool canonical_idr(const uint8_t *p, const uint8_t *end)
{
    static const uint8_t signature[] = {0, 0, 0, 1, 0x65};
    return end - p >= (ptrdiff_t)sizeof(signature) &&
           memcmp(p, signature, sizeof(signature)) == 0;
}

static struct nal start_code(const uint8_t *p, const uint8_t *end)
{
    const uint8_t *base = p;
    while ((p = memchr(p, 1, (size_t)(end - p))) != NULL) {
        if (p - base >= 2 && end - p >= 2 && p[-1] == 0 && p[-2] == 0) {
            unsigned zeros = p - base >= 3 && p[-3] == 0 ? 3 : 2;
            return (struct nal){p - zeros, p + 1, end};
        }
        ++p;
    }
    return (struct nal){end, end, end};
}

static struct nal next_nal(struct nal *next)
{
    struct nal current = *next;
    *next = start_code(current.header + 1, current.end);
    current.end = next->start;
    return current;
}

static unsigned get_bits(struct bits *b, unsigned count)
{
    unsigned value = 0;
    for (unsigned i = 0; i < count; ++i) {
        if (!b->left) {
            if (b->cur != b->end && b->zeros == 2 && *b->cur == 3) {
                ++b->cur;
                b->zeros = 0;
            }
            if (b->cur == b->end) {
                b->bad = true;
                return 0;
            }
            b->byte = *b->cur++;
            b->zeros = b->byte ? 0 : b->zeros + 1;
            b->left = 8;
        }
        value = (value << 1) | ((b->byte >> --b->left) & 1);
        ++b->count;
    }
    return value;
}

static unsigned ue(struct bits *b, unsigned max)
{
    unsigned zeros = 0;
    while (!get_bits(b, 1)) {
        if (b->bad || ++zeros == 31) {
            b->bad = true;
            return 0;
        }
    }
    unsigned value = (1u << zeros) - 1 + get_bits(b, zeros);
    if (value > max) {
        b->bad = true;
        return 0;
    }
    return value;
}

static int se(struct bits *b, int min, int max)
{
    unsigned code = ue(b, INT_MAX);
    int value = (code & 1) ? (int)(code / 2 + 1) : -(int)(code / 2);
    if (value < min || value > max) {
        b->bad = true;
        return 0;
    }
    return value;
}

static struct bits nal_bits(struct nal nal)
{
    return (struct bits){.cur = nal.header + 1, .end = nal.end};
}

struct access_unit {
    const uint8_t *end, *sps, *first_slice;
};

/* The pack uses AUDs. first_mb_in_slice also supports streams without AUDs. */
static struct access_unit find_unit(const uint8_t *p, const uint8_t *end)
{
    struct access_unit unit = {.end = end};
    struct nal next = start_code(p, end);
    while (next.start != end) {
        struct nal nal = next_nal(&next);
        unsigned type = *nal.header & 31;
        bool vcl = type == 1 || type == 5;
        if (unit.first_slice) {
            if (type == 9 || type == 7 || type == 8 || type == 6) {
                unit.end = nal.start;
                break;
            }
            if (vcl) {
                struct bits b = nal_bits(nal);
                if (ue(&b, 65535) == 0 && !b.bad) {
                    unit.end = nal.start;
                    break;
                }
            }
        }
        if (type == 7) unit.sps = nal.start;
        if (vcl && !unit.first_slice) unit.first_slice = nal.start;
    }
    return unit;
}

/* RPK timestamps are floor(frame * 1,000,000 / 30), in microseconds. */
static uint64_t pts_frame(uint64_t pts)
{
    return pts / 1000000 * 30 + (pts % 1000000 * 30 + 999999) / 1000000;
}

static uint64_t frame_pts(uint64_t frame)
{
    if (frame / 30 > (UINT64_MAX - 999999) / 1000000)
        return UINT64_MAX;
    return frame / 30 * 1000000 + frame % 30 * 1000000 / 30;
}

static bool index_outcome(const struct reel *reel, struct cue_entry *cue)
{
    const uint8_t *base = reel->data;
    const uint8_t *end = base + cue->end;
    uint64_t remaining = pts_frame(cue->outcome_pts) - pts_frame(cue->start_pts);
    cue->outcome = cue->start;
    cue->outcome_idr = cue->idr;
    if (remaining == 0) return cue->start_pts == cue->outcome_pts;

    for (const uint8_t *p = base + cue->start; p < end;) {
        struct access_unit unit = find_unit(p, end);
        if (!unit.first_slice) return false;
        if (remaining-- == 0) {
            if (!unit.sps || !canonical_idr(unit.first_slice, end)) return false;
            cue->outcome = (size_t)(unit.sps - base);
            cue->outcome_idr = (size_t)(unit.first_slice - base);
            return true;
        }
        p = unit.end;
    }
    return false;
}

static const uint8_t *ivf_packet_end(const uint8_t *frame, const uint8_t *end)
{
    size_t remaining = (size_t)(end - frame);
    if (remaining < IVF_FRAME_BYTES) return NULL;
    uint64_t bytes = read_le(frame, 4);
    if (!bytes || bytes > AV1_OUTPUT_BYTES - VLD_PADDING_BYTES ||
        bytes > remaining - IVF_FRAME_BYTES) return NULL;
    return frame + IVF_FRAME_BYTES + bytes;
}

static bool av1_frame(const uint8_t *p, const uint8_t *end, bool require_sequence)
{
    bool sequence = false;
    unsigned frames = 0;
    while (p < end) {
        unsigned header = *p++;
        unsigned type = (header >> 3) & 15;
        if ((header & 0x83u) != 2u) return false;
        if (header & 4u) {
            if (p == end) return false;
            ++p;
        }
        uint32_t size = 0;
        for (unsigned shift = 0; ; shift += 7) {
            if (p == end || shift >= 28) return false;
            uint8_t byte = *p++;
            size |= (uint32_t)(byte & 127u) << shift;
            if (!(byte & 128u)) break;
        }
        if (size > (size_t)(end - p)) return false;
        if (type == 1) sequence = true;
        if (type == 3 || type == 6) ++frames;
        p += size;
    }
    return frames == 1 && (!require_sequence || sequence);
}

static bool ivf_header(const struct reel *reel)
{
    const uint8_t *p = reel->data;
    return reel->size >= IVF_HEADER_BYTES && !memcmp(p, "DKIF", 4) &&
           read_le(p + 4, 2) == 0 && read_le(p + 6, 2) == IVF_HEADER_BYTES &&
           !memcmp(p + 8, "AV01", 4) && read_le(p + 12, 2) == reel->width &&
           read_le(p + 14, 2) == reel->height && read_le(p + 16, 4) == 30 &&
           read_le(p + 20, 4) == 1 && read_le(p + 24, 4) > 0;
}

static bool index_av1_outcome(const struct reel *reel, struct cue_entry *cue)
{
    uint64_t frame = pts_frame(cue->start_pts);
    uint64_t target = pts_frame(cue->outcome_pts);
    uint64_t limit = pts_frame(cue->end_pts);
    if (cue->start < IVF_HEADER_BYTES || cue->idr != cue->start + IVF_FRAME_BYTES ||
        limit > read_le(reel->data + 24, 4) || frame >= limit ||
        frame_pts(frame) != cue->start_pts || frame_pts(target) != cue->outcome_pts ||
        frame_pts(limit) != cue->end_pts) return false;
    const uint8_t *p = reel->data + cue->start;
    const uint8_t *end = reel->data + cue->end;
    while (p < end && frame < limit) {
        const uint8_t *next = ivf_packet_end(p, end);
        bool require_sequence = frame == target || p == reel->data + cue->start;
        if (!next || read_le(p + 4, 8) != frame ||
            !av1_frame(p + IVF_FRAME_BYTES, next, require_sequence)) return false;
        if (frame == target) {
            cue->outcome = (size_t)(p - reel->data);
            cue->outcome_idr = cue->outcome + IVF_FRAME_BYTES;
        }
        p = next;
        ++frame;
    }
    return p == end && frame == limit && cue->outcome >= cue->start;
}

static bool mount_pak(rfx_video_ctx_t *ctx, const rfx_mapped_file_t *pak)
{
    if (!pak || !pak->data || pak->size < RECORD_BYTES ||
        memcmp(pak->data, "RPK1", 4) != 0 || read_le(pak->data + 4, 4) != 1)
        return false;
    const uint8_t *base = pak->data;
    ctx->av1 = (read_le(base + 8, 4) & RPK_FLAG_AV1) != 0;
    uint64_t toc_count = read_le(base + 12, 4), toc = read_le(base + 16, 8);
    uint64_t toc_bytes = read_le(base + 24, 8), cues = read_le(base + 32, 8);
    uint64_t count = read_le(base + 40, 4);
    if (!toc_count || count > MAX_CUES || toc_bytes != toc_count * RECORD_BYTES ||
        !in_range(toc, toc_bytes, pak->size) ||
        !in_range(cues, count * RECORD_BYTES, pak->size))
        return false;

    for (uint64_t i = 0; i < toc_count; ++i) {
        const uint8_t *e = base + toc + i * RECORD_BYTES;
        if (read_le(e, 4) != 1) continue;
        uint64_t id = read_le(e + 4, 4), start = read_le(e + 8, 8), bytes = read_le(e + 16, 8);
        if (id >= REELS || ctx->reels[id].data || !bytes ||
            !in_range(start, bytes, pak->size)) return false;
        ctx->reels[id] = (struct reel){base + start, bytes,
                                      read_le(e + 24, 4), read_le(e + 28, 4)};
        if (ctx->av1 && !ivf_header(&ctx->reels[id])) return false;
    }
    ctx->width = ctx->av1 ? ctx->reels[0].width : WIDTH;
    ctx->height = ctx->av1 ? ctx->reels[0].height : HEIGHT;
    if (ctx->av1) {
        if (!((ctx->width == 1280 && ctx->height == 720) ||
              (ctx->width == 1920 && ctx->height == 1080))) return false;
        for (unsigned i = 0; i < REELS; ++i) {
            if (i >= REQUIRED_REELS && !ctx->reels[i].data) continue;
            if (ctx->reels[i].width != ctx->width || ctx->reels[i].height != ctx->height)
                return false;
        }
    }
    for (uint64_t i = 0; i < count; ++i) {
        const uint8_t *e = base + cues + i * RECORD_BYTES;
        uint64_t id = read_le(e, 4), clip = read_le(e + 4, 4);
        uint64_t start_pts = read_le(e + 8, 8), outcome_pts = read_le(e + 16, 8);
        uint64_t end_pts = read_le(e + 24, 8), start = read_le(e + 32, 8);
        uint64_t idr = read_le(e + 40, 8), end = read_le(e + 48, 8);
        if (id >= REELS || !clip || !ctx->reels[id].data ||
            start_pts > outcome_pts || outcome_pts >= end_pts ||
            start >= idr || idr >= end || end > ctx->reels[id].size ||
            (read_le(e + 56, 4) & ~UINT64_C(1)) || read_le(e + 60, 4))
            return false;
        for (size_t j = 0; j < i; ++j) {
            const struct cue_entry *prev = &ctx->cues[j];
            if (prev->reel == id && (prev->clip == clip || prev->start_pts == start_pts))
                return false;
        }
        struct cue_entry *cue = &ctx->cues[i];
        *cue = (struct cue_entry){.reel = id, .clip = clip, .start_pts = start_pts,
                                 .outcome_pts = outcome_pts, .end_pts = end_pts,
                                 .start = start, .idr = idr, .end = end};
        if (ctx->av1 ? !index_av1_outcome(&ctx->reels[id], cue)
                     : !index_outcome(&ctx->reels[id], cue)) return false;
    }
    ctx->cue_count = count;
    return true;
}

static const uint8_t scan4[] = {
    0, 1, 4, 8, 5, 2, 3, 6, 9, 12, 13, 10, 7, 11, 14, 15
};
static const uint8_t scan8[] = {
     0,  1,  8, 16,  9,  2,  3, 10, 17, 24, 32, 25, 18, 11,  4,  5,
    12, 19, 26, 33, 40, 48, 41, 34, 27, 20, 13,  6,  7, 14, 21, 28,
    35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51,
    58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63
};
static const uint8_t intra4[] = {
     6, 13, 20, 28, 13, 20, 28, 32, 20, 28, 32, 37, 28, 32, 37, 42
};
static const uint8_t inter4[] = {
    10, 14, 20, 24, 14, 20, 24, 27, 20, 24, 27, 30, 24, 27, 30, 34
};
static const uint8_t intra8[] = {
     6, 10, 13, 16, 18, 23, 25, 27, 10, 11, 16, 18, 23, 25, 27, 29,
    13, 16, 18, 23, 25, 27, 29, 31, 16, 18, 23, 25, 27, 29, 31, 33,
    18, 23, 25, 27, 29, 31, 33, 36, 23, 25, 27, 29, 31, 33, 36, 38,
    25, 27, 29, 31, 33, 36, 38, 40, 27, 29, 31, 33, 36, 38, 40, 42
};
static const uint8_t inter8[] = {
     9, 13, 15, 17, 19, 21, 22, 24, 13, 13, 17, 19, 21, 22, 24, 25,
    15, 17, 19, 21, 22, 24, 25, 27, 17, 19, 21, 22, 24, 25, 27, 28,
    19, 21, 22, 24, 25, 27, 28, 30, 21, 22, 24, 25, 27, 28, 30, 32,
    22, 24, 25, 27, 28, 30, 32, 33, 24, 25, 27, 28, 30, 32, 33, 35
};

static void scaling_list(struct bits *b, uint8_t *list, const uint8_t *scan,
                         const uint8_t *defaults, const uint8_t *fallback, unsigned size)
{
    if (!get_bits(b, 1)) {
        if (list != fallback) memcpy(list, fallback, size);
        return;
    }
    int last = 8, next = 8;
    for (unsigned j = 0; j < size; ++j) {
        if (next != 0) next = (last + se(b, -128, 127) + 256) % 256;
        if (j == 0 && next == 0) {
            memcpy(list, defaults, size);
            return;
        }
        if (next != 0) last = next;
        list[scan[j]] = (uint8_t)last;
    }
}

static void scaling_lists(struct bits *b, struct v4l2_ctrl_h264_scaling_matrix *m,
                          bool pps, bool transform_8x8, bool sps_matrix)
{
    for (unsigned i = 0; i < 6; ++i) {
        const uint8_t *defaults = i < 3 ? intra4 : inter4;
        const uint8_t *fallback = defaults;
        if (i % 3 != 0) fallback = m->scaling_list_4x4[i - 1];
        else if (pps && sps_matrix) fallback = m->scaling_list_4x4[i];
        scaling_list(b, m->scaling_list_4x4[i], scan4, defaults, fallback, 16);
    }
    if (!transform_8x8) return;
    for (unsigned i = 0; i < 2; ++i) {
        const uint8_t *defaults = i == 0 ? intra8 : inter8;
        scaling_list(b, m->scaling_list_8x8[i], scan8, defaults,
                     pps && sps_matrix ? m->scaling_list_8x8[i] : defaults, 64);
    }
}

static bool parse_sps(rfx_video_ctx_t *ctx, struct nal nal)
{
    struct bits b = nal_bits(nal);
    struct v4l2_ctrl_h264_sps sps = {0};
    sps.profile_idc = get_bits(&b, 8);
    sps.constraint_set_flags = get_bits(&b, 8) >> 2;
    /* V4L2 names constraint_set0 through 5 in ascending bit order. */
    unsigned constraints = sps.constraint_set_flags;
    sps.constraint_set_flags = 0;
    for (unsigned i = 0; i < 6; ++i)
        sps.constraint_set_flags |= ((constraints >> (5 - i)) & 1) << i;
    sps.level_idc = get_bits(&b, 8);
    sps.seq_parameter_set_id = ue(&b, 31);
    sps.chroma_format_idc = 1;
    memset(&ctx->sps_scaling, 16, sizeof(ctx->sps_scaling));
    bool sps_matrix = false;
    if (V4L2_H264_SPS_HAS_CHROMA_FORMAT(&sps)) {
        sps.chroma_format_idc = ue(&b, 3);
        if (sps.chroma_format_idc != 1) return false;
        sps.bit_depth_luma_minus8 = ue(&b, 0);
        sps.bit_depth_chroma_minus8 = ue(&b, 0);
        if (get_bits(&b, 1)) sps.flags |= V4L2_H264_SPS_FLAG_QPPRIME_Y_ZERO_TRANSFORM_BYPASS;
        sps_matrix = get_bits(&b, 1);
        if (sps_matrix) scaling_lists(&b, &ctx->sps_scaling, false, true, false);
    }
    sps.log2_max_frame_num_minus4 = ue(&b, 12);
    sps.pic_order_cnt_type = ue(&b, 2);
    /* The progressive, no-B reel profile uses POC type 0 or 2. */
    if (sps.pic_order_cnt_type == 1) return false;
    if (sps.pic_order_cnt_type == 0) sps.log2_max_pic_order_cnt_lsb_minus4 = ue(&b, 12);
    sps.max_num_ref_frames = ue(&b, CAPTURE_COUNT - 2);
    if (get_bits(&b, 1)) sps.flags |= V4L2_H264_SPS_FLAG_GAPS_IN_FRAME_NUM_VALUE_ALLOWED;
    sps.pic_width_in_mbs_minus1 = ue(&b, WIDTH / 16 - 1);
    sps.pic_height_in_map_units_minus1 = ue(&b, HEIGHT / 16 - 1);
    if (!get_bits(&b, 1)) return false;
    sps.flags |= V4L2_H264_SPS_FLAG_FRAME_MBS_ONLY;
    if (get_bits(&b, 1)) sps.flags |= V4L2_H264_SPS_FLAG_DIRECT_8X8_INFERENCE;
    if (get_bits(&b, 1))
        for (unsigned i = 0; i < 4; ++i) ue(&b, 0);
    if (b.bad || sps.pic_width_in_mbs_minus1 != WIDTH / 16 - 1 ||
        sps.pic_height_in_map_units_minus1 != HEIGHT / 16 - 1)
        return false;
    ctx->sps = sps;
    ctx->sps_matrix = sps_matrix;
    ctx->have_sps = true;
    ctx->have_pps = false;
    return true;
}

static bool more_rbsp_data(struct bits b)
{
    if (get_bits(&b, 1) == 0) return !b.bad;
    while (!b.bad)
        if (get_bits(&b, 1) != 0) return true;
    return false;
}

static bool parse_pps(rfx_video_ctx_t *ctx, struct nal nal)
{
    if (!ctx->have_sps) return false;
    struct bits b = nal_bits(nal);
    struct v4l2_ctrl_h264_pps pps = {0};
    pps.pic_parameter_set_id = ue(&b, 255);
    pps.seq_parameter_set_id = ue(&b, 31);
    if (pps.seq_parameter_set_id != ctx->sps.seq_parameter_set_id) return false;
    if (get_bits(&b, 1)) pps.flags |= V4L2_H264_PPS_FLAG_ENTROPY_CODING_MODE;
    if (get_bits(&b, 1)) pps.flags |= V4L2_H264_PPS_FLAG_BOTTOM_FIELD_PIC_ORDER_IN_FRAME_PRESENT;
    pps.num_slice_groups_minus1 = ue(&b, 0);
    pps.num_ref_idx_l0_default_active_minus1 = ue(&b, 31);
    pps.num_ref_idx_l1_default_active_minus1 = ue(&b, 31);
    if (get_bits(&b, 1)) pps.flags |= V4L2_H264_PPS_FLAG_WEIGHTED_PRED;
    pps.weighted_bipred_idc = get_bits(&b, 2);
    pps.pic_init_qp_minus26 = se(&b, -26, 25);
    pps.pic_init_qs_minus26 = se(&b, -26, 25);
    pps.chroma_qp_index_offset = se(&b, -12, 12);
    if (get_bits(&b, 1)) pps.flags |= V4L2_H264_PPS_FLAG_DEBLOCKING_FILTER_CONTROL_PRESENT;
    if (get_bits(&b, 1)) pps.flags |= V4L2_H264_PPS_FLAG_CONSTRAINED_INTRA_PRED;
    if (get_bits(&b, 1)) pps.flags |= V4L2_H264_PPS_FLAG_REDUNDANT_PIC_CNT_PRESENT;

    ctx->scaling = ctx->sps_scaling;
    bool sps_matrix = ctx->sps_matrix;
    pps.second_chroma_qp_index_offset = pps.chroma_qp_index_offset;
    if (more_rbsp_data(b)) {
        bool transform = get_bits(&b, 1);
        if (transform) pps.flags |= V4L2_H264_PPS_FLAG_TRANSFORM_8X8_MODE;
        if (get_bits(&b, 1)) {
            scaling_lists(&b, &ctx->scaling, true, transform, sps_matrix);
            pps.flags |= V4L2_H264_PPS_FLAG_SCALING_MATRIX_PRESENT;
        }
        pps.second_chroma_qp_index_offset = se(&b, -12, 12);
    }
    if (sps_matrix) pps.flags |= V4L2_H264_PPS_FLAG_SCALING_MATRIX_PRESENT;
    if (b.bad || pps.weighted_bipred_idc > 2) return false;
    ctx->pps = pps;
    ctx->have_pps = true;
    return true;
}

static bool parse_slice_header(rfx_video_ctx_t *ctx, struct nal nal)
{
    if (!ctx->have_pps) return false;
    struct picture *pic = &ctx->picture;
    memset(pic, 0, sizeof(*pic));
    struct v4l2_ctrl_h264_decode_params *d = &pic->decode;
    struct v4l2_ctrl_h264_slice_params *s = &pic->slice;
    const struct v4l2_ctrl_h264_sps *sp = &ctx->sps;
    unsigned flags = ctx->pps.flags;
    struct bits b = nal_bits(nal);
    bool idr = (*nal.header & 31) == 5;
    d->nal_ref_idc = (*nal.header >> 5) & 3;
    s->first_mb_in_slice = ue(&b, 0);
    s->slice_type = ue(&b, 9) % 5;
    bool pred = s->slice_type == V4L2_H264_SLICE_TYPE_P;
    if ((idr && (pred || !d->nal_ref_idc)) ||
        (!pred && s->slice_type != V4L2_H264_SLICE_TYPE_I) ||
        ue(&b, 255) != ctx->pps.pic_parameter_set_id) return false;
    unsigned bits = sp->log2_max_frame_num_minus4 + 4;
    unsigned modulus = 1u << bits;
    d->frame_num = get_bits(&b, bits);
    if (idr) {
        d->flags = V4L2_H264_DECODE_PARAM_FLAG_IDR_PIC;
        d->idr_pic_id = ue(&b, 65535);
    } else {
        if (pred) d->flags = V4L2_H264_DECODE_PARAM_FLAG_PFRAME;
        pic->frame_num_offset = ctx->frame_num_offset;
        if (d->frame_num < ctx->prev_frame_num) pic->frame_num_offset += modulus;
        for (unsigned i = 0; i < ctx->dpb_count; ++i) {
            struct v4l2_h264_dpb_entry *e = &d->dpb[i];
            *e = ctx->capture[ctx->refs[i]].dpb;
            e->pic_num = e->frame_num;
            if (e->frame_num > d->frame_num) e->pic_num -= modulus;
        }
    }
    unsigned begin = b.count;
    int64_t poc = 2 * (pic->frame_num_offset + d->frame_num) - !d->nal_ref_idc;
    if (!sp->pic_order_cnt_type) {
        unsigned n = sp->log2_max_pic_order_cnt_lsb_minus4 + 4;
        int range = 1 << n;
        d->pic_order_cnt_lsb = get_bits(&b, n);
        if (flags & V4L2_H264_PPS_FLAG_BOTTOM_FIELD_PIC_ORDER_IN_FRAME_PRESENT)
            d->delta_pic_order_cnt_bottom = se(&b, -65535, 65535);
        int delta = d->pic_order_cnt_lsb - ctx->prev_poc_lsb;
        int64_t msb = idr ? 0 : ctx->prev_poc_msb;
        if (!idr && delta <= -range / 2) msb += range;
        if (!idr && delta > range / 2) msb -= range;
        if (msb < INT32_MIN || msb > INT32_MAX) return false;
        pic->poc_msb = msb;
        poc = msb + d->pic_order_cnt_lsb;
    }
    d->pic_order_cnt_bit_size = b.count - begin;
    int64_t bottom = poc + d->delta_pic_order_cnt_bottom;
    if (poc < INT32_MIN || poc > INT32_MAX || bottom < INT32_MIN || bottom > INT32_MAX)
        return false;
    d->top_field_order_cnt = poc;
    d->bottom_field_order_cnt = bottom;
    if (flags & V4L2_H264_PPS_FLAG_REDUNDANT_PIC_CNT_PRESENT)
        s->redundant_pic_cnt = ue(&b, 127);
    if (pred) {
        s->num_ref_idx_l0_active_minus1 = get_bits(&b, 1) ? ue(&b, 31) :
            ctx->pps.num_ref_idx_l0_default_active_minus1;
        unsigned count = s->num_ref_idx_l0_active_minus1 + 1;
        unsigned list[32] = {0};
        for (unsigned i = 0; i < ctx->dpb_count; ++i) list[i] = i;
        unsigned used = ctx->dpb_count, num = d->frame_num;
        if (get_bits(&b, 1)) {
            for (unsigned i = 0; ; ++i) {
                unsigned op = ue(&b, 3);
                if (op == 3) break;
                if (b.bad || op == 2 || i >= count) return false;
                unsigned diff = ue(&b, modulus - 1) + 1;
                num = (op ? num + diff : num - diff) % modulus;
                unsigned j = 0;
                while (j < ctx->dpb_count && d->dpb[j].frame_num != num) ++j;
                if (j == ctx->dpb_count) return false;
                unsigned k = i;
                while (k < used && list[k] != j) ++k;
                if (k == used && used < 32) ++used;
                if (k == 32) --k;
                while (k > i) { list[k] = list[k - 1]; --k; }
                list[i] = j;
            }
        }
        if (used < count) return false;
        for (unsigned i = 0; i < count; ++i)
            s->ref_pic_list0[i] = (struct v4l2_h264_reference){V4L2_H264_FRAME_REF, list[i]};
        if (flags & V4L2_H264_PPS_FLAG_WEIGHTED_PRED) {
            struct v4l2_ctrl_h264_pred_weights *w = &pic->weights;
            struct v4l2_h264_weight_factors *f = &w->weight_factors[0];
            pic->has_weights = true;
            w->luma_log2_weight_denom = ue(&b, 7);
            w->chroma_log2_weight_denom = ue(&b, 7);
            for (unsigned i = 0; i < count; ++i) {
                bool luma = get_bits(&b, 1);
                f->luma_weight[i] = luma ? se(&b, -128, 127) : 1 << w->luma_log2_weight_denom;
                if (luma) f->luma_offset[i] = se(&b, -128, 127);
                bool chroma = get_bits(&b, 1);
                for (unsigned j = 0; j < 2; ++j) {
                    f->chroma_weight[i][j] = chroma ? se(&b, -128, 127) : 1 << w->chroma_log2_weight_denom;
                    if (chroma) f->chroma_offset[i][j] = se(&b, -128, 127);
                }
            }
        }
    }
    begin = b.count;
    if (d->nal_ref_idc) {
        if (idr) {
            get_bits(&b, 1);
            if (get_bits(&b, 1)) return false;
        } else if (get_bits(&b, 1)) {
            for (;;) {
                unsigned op = ue(&b, 6);
                if (!op) break;
                if (op != 1) return false; /* Short-term references only. */
                unsigned num = (d->frame_num - ue(&b, modulus - 1) - 1) % modulus;
                for (unsigned i = 0; i < ctx->dpb_count; ++i)
                    if (d->dpb[i].frame_num == num) pic->forget |= 1u << i;
            }
        }
    }
    d->dec_ref_pic_marking_bit_size = b.count - begin;
    if (pred && (flags & V4L2_H264_PPS_FLAG_ENTROPY_CODING_MODE))
        s->cabac_init_idc = ue(&b, 2);
    s->slice_qp_delta = se(&b, -51, 51);
    if (flags & V4L2_H264_PPS_FLAG_DEBLOCKING_FILTER_CONTROL_PRESENT) {
        s->disable_deblocking_filter_idc = ue(&b, 2);
        if (s->disable_deblocking_filter_idc != 1) {
            s->slice_alpha_c0_offset_div2 = se(&b, -6, 6);
            s->slice_beta_offset_div2 = se(&b, -6, 6);
        }
    }
    s->header_bit_size = 8 + b.count;
    return !b.bad;
}

enum { OUTPUT = V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE, CAPTURE = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE };

static bool failed(const char *step, int error)
{
    fprintf(stderr, "video: %s failed%s%s\n", step, error ? ": " : "",
            error ? strerror(error) : "");
    errno = error;
    return false;
}

static bool control(int fd, unsigned long op, void *arg, const char *step)
{
    int rc;
    do rc = ioctl(fd, op, arg); while (rc < 0 && errno == EINTR);
    return rc >= 0 || failed(step, errno);
}

static struct v4l2_buffer buffer(unsigned type, unsigned index, struct v4l2_plane *plane)
{
    return (struct v4l2_buffer){.type = type, .index = index, .memory = V4L2_MEMORY_MMAP,
                                .length = 1, .m.planes = plane};
}

static bool queue_capture(rfx_video_ctx_t *ctx, unsigned i)
{
    struct v4l2_plane plane = {0};
    struct v4l2_buffer buf = buffer(CAPTURE, i, &plane);
    if (!control(ctx->video_fd, VIDIOC_QBUF, &buf, "QBUF CAPTURE")) return false;
    ctx->capture[i].dequeued = false;
    return true;
}

#if defined(RFX_HAVE_AVCODEC)
static bool open_software(rfx_video_ctx_t *ctx)
{
    const AVCodec *codec = ctx->av1 ? avcodec_find_decoder_by_name("libdav1d") : NULL;
    if (!codec) codec = avcodec_find_decoder(ctx->av1 ? AV_CODEC_ID_AV1 : AV_CODEC_ID_H264);
    if (!codec || (ctx->av1 && (codec->capabilities & AV_CODEC_CAP_HARDWARE))) return false;
    ctx->av_ctx = avcodec_alloc_context3(codec);
    ctx->av_pkt = av_packet_alloc();
    ctx->av_frame = av_frame_alloc();
    if (!ctx->av_ctx || !ctx->av_pkt || !ctx->av_frame) return false;
    ctx->av_ctx->thread_count = 1;
    ctx->av_ctx->flags |= AV_CODEC_FLAG_LOW_DELAY;
    return avcodec_open2(ctx->av_ctx, codec, NULL) >= 0 &&
           av_new_packet(ctx->av_pkt, sizeof(sw_nv12[0])) >= 0;
}

static bool software_frame(const AVFrame *src, unsigned slot, rfx_video_frame_t *out)
{
    if (src->width <= 0 || src->height <= 0 ||
        (src->format != AV_PIX_FMT_YUV420P && src->format != AV_PIX_FMT_YUVJ420P &&
         src->format != AV_PIX_FMT_NV12)) return false;
    unsigned w = src->width > SW_MAX_W ? SW_MAX_W : src->width;
    unsigned h = src->height > SW_MAX_H ? SW_MAX_H : src->height;
    unsigned stride = (w + 1) & ~1u, rows = (h + 1) / 2;
    size_t offset = (size_t)w * h;
    uint8_t *y = sw_nv12[slot], *uv = y + offset;
    av_image_copy_plane(y, w, src->data[0], src->linesize[0], w, h);
    if (src->format == AV_PIX_FMT_NV12) {
        av_image_copy_plane(uv, stride, src->data[1], src->linesize[1], stride, rows);
    } else {
        for (unsigned row = 0; row < rows; ++row) {
            const uint8_t *u = src->data[1] + (ptrdiff_t)row * src->linesize[1];
            const uint8_t *v = src->data[2] + (ptrdiff_t)row * src->linesize[2];
            uint8_t *dst = uv + row * stride;
            for (unsigned x = 0; x < stride / 2; ++x) {
                dst[2 * x] = u[x];
                dst[2 * x + 1] = v[x];
            }
        }
    }
    sw_held[slot] = true;
    *out = (rfx_video_frame_t){.dmabuf_fd = -1, .width = w, .height = h,
        .stride_y = w, .stride_uv = stride, .offset_uv = offset,
        .sw_y = y, .sw_uv = uv, .valid = true};
    return true;
}
#endif

static void close_decoder(rfx_video_ctx_t *ctx)
{
#if defined(RFX_HAVE_AVCODEC)
    av_frame_free(&ctx->av_frame);
    av_packet_free(&ctx->av_pkt);
    avcodec_free_context(&ctx->av_ctx);
    memset(sw_held, 0, sizeof(sw_held));
#endif
    if (ctx->video_fd >= 0 && ctx->initialized) {
        int out = OUTPUT, cap = CAPTURE;
        control(ctx->video_fd, VIDIOC_STREAMOFF, &out, "STREAMOFF OUTPUT");
        control(ctx->video_fd, VIDIOC_STREAMOFF, &cap, "STREAMOFF CAPTURE");
    }
    ctx->hw_active = false;
    for (unsigned i = 0; i < OUTPUT_COUNT; ++i) {
        struct output *o = &ctx->output[i];
        if (o->data) munmap(o->data, o->size);
        if (o->request >= 0) close(o->request);
        *o = (struct output){.request = -1};
    }
    for (unsigned i = 0; i < CAPTURE_COUNT; ++i) {
        if (ctx->capture[i].fd >= 0) close(ctx->capture[i].fd);
        ctx->capture[i].fd = -1;
    }
    if (ctx->media_fd >= 0) close(ctx->media_fd);
    if (ctx->video_fd >= 0) close(ctx->video_fd);
    ctx->video_fd = ctx->media_fd = -1;
}

static bool open_decoder(rfx_video_ctx_t *ctx)
{
    int fd = ctx->video_fd = open("/dev/video0", O_RDWR | O_NONBLOCK | O_CLOEXEC);
    struct v4l2_capability cap = {0};
    if (fd < 0) return failed("open /dev/video0", errno);
    if (!control(fd, VIDIOC_QUERYCAP, &cap, "QUERYCAP")) return false;
    unsigned caps = cap.capabilities & V4L2_CAP_DEVICE_CAPS ? cap.device_caps : cap.capabilities;
    if (!(caps & V4L2_CAP_VIDEO_M2M_MPLANE) || !(caps & V4L2_CAP_STREAMING))
        return failed("QUERYCAP missing M2M_MPLANE or STREAMING", 0);
    if (!ctx->av1) {
        ctx->media_fd = open("/dev/media0", O_RDWR | O_CLOEXEC);
        if (ctx->media_fd < 0) return failed("open /dev/media0", errno);
    }
    struct v4l2_format fmt = {.type = OUTPUT};
    struct v4l2_pix_format_mplane *p = &fmt.fmt.pix_mp;
    uint32_t fourcc = ctx->av1 ? V4L2_PIX_FMT_AV1_FRAME : V4L2_PIX_FMT_H264_SLICE;
    p->width = ctx->width;
    p->height = ctx->height;
    p->num_planes = 1;
    p->pixelformat = fourcc;
    p->plane_fmt[0].sizeimage = ctx->av1 ? AV1_OUTPUT_BYTES : OUTPUT_BYTES;
    if (!control(fd, VIDIOC_S_FMT, &fmt, "S_FMT OUTPUT")) return false;
    if (p->pixelformat != fourcc ||
        p->num_planes != 1 || p->width < ctx->width || p->height < ctx->height)
        return failed("S_FMT OUTPUT incompatible coded format", 0);

    if (!ctx->av1) {
        struct v4l2_control mode = {.id = V4L2_CID_STATELESS_H264_DECODE_MODE};
        struct v4l2_control code = {.id = V4L2_CID_STATELESS_H264_START_CODE};
        if (control(fd, VIDIOC_G_CTRL, &mode, "G_CTRL DECODE_MODE"))
            ctx->slice_control = mode.value == V4L2_STATELESS_H264_DECODE_MODE_SLICE_BASED;
        else if (errno != EINVAL && errno != ENOTTY) return false;
        if (control(fd, VIDIOC_G_CTRL, &code, "G_CTRL START_CODE")) {
            if (code.value != V4L2_STATELESS_H264_START_CODE_ANNEX_B) {
                code.value = V4L2_STATELESS_H264_START_CODE_ANNEX_B;
                if (!control(fd, VIDIOC_S_CTRL, &code, "S_CTRL START_CODE ANNEX_B")) ctx->raw_slice = true;
            }
        } else if (errno != EINVAL && errno != ENOTTY) return false;
    }

    fmt = (struct v4l2_format){.type = CAPTURE};
    p->width = ctx->width;
    p->height = ctx->height;
    p->num_planes = 1;
    p->pixelformat = V4L2_PIX_FMT_NV12;
    if (!control(fd, VIDIOC_S_FMT, &fmt, "S_FMT CAPTURE")) return false;
    if (p->pixelformat != V4L2_PIX_FMT_NV12 ||
        p->num_planes != 1 || p->width < ctx->width || p->height < ctx->height)
        return failed("S_FMT CAPTURE incompatible NV12 format", 0);
    ctx->stride = p->plane_fmt[0].bytesperline;
    if (!ctx->stride) ctx->stride = p->width;
    if (ctx->stride < p->width || ctx->stride > UINT32_MAX / p->height)
        return failed("S_FMT CAPTURE invalid stride", 0);
    ctx->uv_offset = ctx->stride * p->height;

    struct v4l2_requestbuffers req = {.type = OUTPUT, .memory = V4L2_MEMORY_MMAP,
                                      .count = OUTPUT_COUNT};
    if (!control(fd, VIDIOC_REQBUFS, &req, "REQBUFS OUTPUT")) return false;
    if (req.count < OUTPUT_COUNT) return failed("REQBUFS OUTPUT insufficient buffers", 0);
    for (unsigned i = 0; i < OUTPUT_COUNT; ++i) {
        struct v4l2_plane plane = {0};
        struct v4l2_buffer buf = buffer(OUTPUT, i, &plane);
        if (!control(fd, VIDIOC_QUERYBUF, &buf, "QUERYBUF OUTPUT")) return false;
        void *map = mmap(NULL, plane.length, PROT_READ | PROT_WRITE, MAP_SHARED,
                         fd, plane.m.mem_offset);
        if (map == MAP_FAILED) return failed("mmap OUTPUT", errno);
        ctx->output[i].data = map;
        ctx->output[i].size = plane.length;
    }
    req = (struct v4l2_requestbuffers){.type = CAPTURE, .memory = V4L2_MEMORY_MMAP,
                                       .count = CAPTURE_COUNT};
    if (!control(fd, VIDIOC_REQBUFS, &req, "REQBUFS CAPTURE")) return false;
    if (req.count < CAPTURE_COUNT) return failed("REQBUFS CAPTURE insufficient buffers", 0);
    for (unsigned i = 0; i < CAPTURE_COUNT; ++i) {
        struct v4l2_exportbuffer exp = {.type = CAPTURE, .index = i, .flags = O_CLOEXEC};
        if (!control(fd, VIDIOC_EXPBUF, &exp, "EXPBUF CAPTURE")) return false;
        ctx->capture[i].fd = exp.fd;
        if (!queue_capture(ctx, i)) return false;
    }
    if (!ctx->av1) {
        for (unsigned i = 0; i < OUTPUT_COUNT; ++i)
            if (!control(ctx->media_fd, MEDIA_IOC_REQUEST_ALLOC, &ctx->output[i].request, "MEDIA_IOC_REQUEST_ALLOC"))
                return false;
    }
    int out = OUTPUT, capture = CAPTURE;
    return control(fd, VIDIOC_STREAMON, &out, "STREAMON OUTPUT") &&
           control(fd, VIDIOC_STREAMON, &capture, "STREAMON CAPTURE");
}

static void reset_dpb(rfx_video_ctx_t *ctx)
{
    while (ctx->dpb_count) ctx->capture[ctx->refs[--ctx->dpb_count]].reference = false;
}

static void remember(rfx_video_ctx_t *ctx, unsigned idx, uint64_t ts)
{
    struct picture *pic = &ctx->picture;
    struct v4l2_ctrl_h264_decode_params *d = &pic->decode;
    if (d->flags & V4L2_H264_DECODE_PARAM_FLAG_IDR_PIC) reset_dpb(ctx);
    if (!d->nal_ref_idc) return;
    ctx->prev_frame_num = d->frame_num;
    ctx->frame_num_offset = pic->frame_num_offset;
    ctx->prev_poc_msb = pic->poc_msb;
    ctx->prev_poc_lsb = d->pic_order_cnt_lsb;
    unsigned limit = ctx->sps.max_num_ref_frames;
    if (!limit) return;
    unsigned kept = 0;
    for (unsigned i = 0; i < ctx->dpb_count; ++i) {
        unsigned old = ctx->refs[i];
        if ((pic->forget & (1u << i)) || kept + 1 >= limit)
            ctx->capture[old].reference = false;
        else ctx->refs[kept++] = old;
    }
    memmove(ctx->refs + 1, ctx->refs, kept * sizeof(ctx->refs[0]));
    ctx->refs[0] = idx;
    ctx->dpb_count = kept + 1;
    ctx->capture[idx].reference = true;
    ctx->capture[idx].dpb = (struct v4l2_h264_dpb_entry){
        .reference_ts = ts, .frame_num = d->frame_num, .pic_num = d->frame_num,
        .fields = V4L2_H264_FRAME_REF, .top_field_order_cnt = d->top_field_order_cnt,
        .bottom_field_order_cnt = d->bottom_field_order_cnt,
        .flags = V4L2_H264_DPB_ENTRY_FLAG_VALID | V4L2_H264_DPB_ENTRY_FLAG_ACTIVE};
}

static bool wait_ready(int fd, short events)
{
    struct pollfd p = {.fd = fd, .events = events};
    int rc;
    do rc = poll(&p, 1, 500); while (rc < 0 && errno == EINTR);
    if (rc > 0 && (p.revents & events)) return true;
    const char *step = events == POLLPRI ? "wait_ready request" : "wait_ready CAPTURE";
    return failed(step, rc < 0 ? errno : rc == 0 ? ETIMEDOUT : EIO);
}

static bool submit_frame(rfx_video_ctx_t *ctx, unsigned idx, size_t bytes, rfx_video_frame_t *frame)
{
    struct output *o = &ctx->output[idx];
    int fd = ctx->video_fd;
    struct v4l2_plane plane = {.length = o->size, .bytesused = bytes};
    struct v4l2_buffer out = buffer(OUTPUT, idx, &plane);
    if (o->request >= 0) {
        out.flags = V4L2_BUF_FLAG_REQUEST_FD;
        out.request_fd = o->request;
    }
    uint64_t stamp = ++ctx->sequence;
    out.timestamp.tv_sec = stamp / 1000000;
    out.timestamp.tv_usec = stamp % 1000000;
    if (!control(fd, VIDIOC_QBUF, &out, "QBUF OUTPUT")) return false;
    if (o->request >= 0 &&
        (!control(o->request, MEDIA_REQUEST_IOC_QUEUE, NULL, "MEDIA_REQUEST_IOC_QUEUE") ||
         !wait_ready(o->request, POLLPRI))) return false;
    if (!wait_ready(fd, POLLIN)) return false;

    plane = (struct v4l2_plane){0};
    out = buffer(OUTPUT, 0, &plane);
    struct v4l2_plane dst = {0};
    struct v4l2_buffer cap = buffer(CAPTURE, 0, &dst);
    if (!control(fd, VIDIOC_DQBUF, &out, "DQBUF OUTPUT") ||
        !control(fd, VIDIOC_DQBUF, &cap, "DQBUF CAPTURE")) return false;
    if (out.index != idx || cap.index >= CAPTURE_COUNT)
        return failed("DQBUF unexpected index", 0);
    if (out.flags & V4L2_BUF_FLAG_ERROR) return failed("DQBUF OUTPUT FLAG_ERROR", 0);
    if (cap.flags & V4L2_BUF_FLAG_ERROR) return failed("DQBUF CAPTURE FLAG_ERROR", 0);
    if (o->request >= 0 &&
        !control(o->request, MEDIA_REQUEST_IOC_REINIT, NULL, "MEDIA_REQUEST_IOC_REINIT")) return false;
    ctx->output_index = (idx + 1) % OUTPUT_COUNT;
    struct capture *c = &ctx->capture[cap.index];
    c->held = c->dequeued = true;
    if (!ctx->av1) {
        uint64_t ts = (uint64_t)cap.timestamp.tv_sec * 1000000000 + cap.timestamp.tv_usec * 1000;
        remember(ctx, cap.index, ts ? ts : stamp * 1000);
    } else if (dst.bytesused < ctx->uv_offset + (uint64_t)ctx->stride * (ctx->height / 2)) {
        return failed("DQBUF incomplete NV12 frame", 0);
    }
    *frame = (rfx_video_frame_t){.dmabuf_fd = c->fd, .width = ctx->width, .height = ctx->height,
        .stride_y = ctx->stride, .stride_uv = ctx->stride, .offset_uv = ctx->uv_offset,
        .is_dmabuf = true, .valid = true};
    return true;
}

static bool decode_av1(rfx_video_ctx_t *ctx, const uint8_t *packet, const uint8_t *end,
                       rfx_video_frame_t *frame)
{
    unsigned idx = ctx->output_index;
    struct output *o = &ctx->output[idx];
    size_t bytes = (size_t)(end - packet);
    if (bytes > o->size || o->size - bytes < VLD_PADDING_BYTES)
        return failed("AV1 OUTPUT capacity", 0);
    /* The VIM1S driver accepts a complete OBU temporal unit without request controls. */
    memcpy(o->data, packet, bytes);
    memset(o->data + bytes, 0, VLD_PADDING_BYTES);
    return submit_frame(ctx, idx, bytes, frame);
}

static bool decode_frame(rfx_video_ctx_t *ctx, struct access_unit unit, rfx_video_frame_t *frame)
{
    unsigned idx = ctx->output_index;
    struct output *o = &ctx->output[idx];
    static const uint8_t eos[] = {0, 0, 0, 1, 11};
    size_t used = 0, tail = sizeof(eos) + VLD_PADDING_BYTES;
    if (o->size <= tail) return failed("decode_frame OUTPUT capacity", 0);
    struct nal next = start_code(ctx->cursor, unit.end);
    while (next.start != unit.end) {
        struct nal n = next_nal(&next);
        unsigned type = *n.header & 31;
        if (type == 7 && !parse_sps(ctx, n)) return failed("decode_frame parse_sps", 0);
        if (type == 8 && !parse_pps(ctx, n)) return failed("decode_frame parse_pps", 0);
        if (type != 1 && type != 5) continue;
        if (!used && !parse_slice_header(ctx, n)) return failed("decode_frame parse_slice_header", 0);
        if (used && (ctx->slice_control || ctx->raw_slice)) return failed("decode_frame multiple slices in slice mode", 0);
        const uint8_t *src = ctx->raw_slice ? n.header : n.start;
        size_t bytes = n.end - src;
        if (bytes > o->size - tail - used) return failed("decode_frame OUTPUT overflow", 0);
        memcpy(o->data + used, src, bytes);
        used += bytes;
    }
    if (!used) return failed("decode_frame missing slice", 0);
    memcpy(o->data + used, eos, sizeof(eos));
    memset(o->data + used + sizeof(eos), 0, VLD_PADDING_BYTES);
    struct picture *pic = &ctx->picture;
#define H264_CTRL(name, obj) { .id = V4L2_CID_STATELESS_H264_##name, .size = sizeof(obj), .ptr = &(obj) }
    struct v4l2_ext_control items[] = {
        H264_CTRL(SPS, ctx->sps), H264_CTRL(PPS, ctx->pps),
        H264_CTRL(SCALING_MATRIX, ctx->scaling), H264_CTRL(DECODE_PARAMS, pic->decode),
        H264_CTRL(SLICE_PARAMS, pic->slice), H264_CTRL(PRED_WEIGHTS, pic->weights)
    };
#undef H264_CTRL
    struct v4l2_ext_controls ctrls = {.which = V4L2_CTRL_WHICH_REQUEST_VAL,
        .request_fd = o->request, .controls = items,
        .count = ctx->slice_control ? 5u + pic->has_weights : 4u};
    int fd = ctx->video_fd;
    if (!control(fd, VIDIOC_S_EXT_CTRLS, &ctrls, "S_EXT_CTRLS")) return false;
    return submit_frame(ctx, idx, used + tail, frame);
}

bool rfx_video_init(rfx_video_ctx_t *ctx, const rfx_mapped_file_t *pak, bool headless)
{
    if (!ctx) return false;
    if (ctx->initialized) rfx_video_shutdown(ctx);
    memset(ctx, 0, sizeof(*ctx));
#if defined(RFX_HAVE_AVCODEC)
    memset(sw_held, 0, sizeof(sw_held));
#endif
    ctx->video_fd = ctx->media_fd = -1;
    for (unsigned i = 0; i < CAPTURE_COUNT; ++i) ctx->capture[i].fd = -1;
    for (unsigned i = 0; i < OUTPUT_COUNT; ++i) ctx->output[i].request = -1;
    if (!mount_pak(ctx, pak)) return false;
    if (!headless || ctx->av1) {
        ctx->hw_active = open_decoder(ctx);
        if (!ctx->hw_active) close_decoder(ctx);
#if defined(RFX_HAVE_AVCODEC)
        if (!ctx->hw_active && !open_software(ctx)) close_decoder(ctx);
#endif
    }
    if (ctx->av1 && !ctx->hw_active
#if defined(RFX_HAVE_AVCODEC)
        && !ctx->av_ctx
#endif
    ) return failed("AV1 decoder unavailable", 0);
    fprintf(stderr, "video: hw_active=%d codec=%s\n", ctx->hw_active, ctx->av1 ? "av1" : "h264");
    ctx->initialized = true;
    return true;
}

bool rfx_video_apply_cue(rfx_video_ctx_t *ctx, const rfx_video_cue_t *cue,
                         uint8_t turbo_hold, double *out_switch_ms)
{
    uint64_t before = monotonic_ns();
    if (!ctx || !ctx->initialized || !cue) return false;
    const struct cue_entry *entry = NULL;
    for (size_t i = 0; i < ctx->cue_count; ++i)
        if (ctx->cues[i].reel == cue->reel_id &&
            ctx->cues[i].start_pts == cue->start_idr_pts) {
            entry = &ctx->cues[i];
            break;
        }
    if (!entry) return false;
    const struct reel *reel = &ctx->reels[entry->reel];
    bool outcome = turbo_hold != 0;
    size_t start = outcome ? entry->outcome : entry->start;
    size_t idr = outcome ? entry->outcome_idr : entry->idr;
    if (!ctx->av1 && !canonical_idr(reel->data + idr, reel->data + entry->end)) return false;
    ctx->active = entry;
    ctx->cursor = ctx->loop_start = reel->data + start;
    ctx->end = reel->data + entry->end;
    ctx->frame_number = ctx->loop_frame = pts_frame(outcome ? entry->outcome_pts : entry->start_pts);
    ctx->end_pts = entry->end_pts;
    ctx->loop = cue->loop_clip != 0;
    ctx->turbo = turbo_hold != 0;
    ctx->deadline = 0;
    ctx->have_sps = ctx->have_pps = false;
    reset_dpb(ctx);
#if defined(RFX_HAVE_AVCODEC)
    if (ctx->av_ctx) avcodec_flush_buffers(ctx->av_ctx);
#endif
    uint64_t after = monotonic_ns();
    ctx->last_switch_ms = after >= before ? (double)(after - before) / 1000000.0 : 0;
    if (ctx->last_switch_ms > ctx->max_switch_ms) ctx->max_switch_ms = ctx->last_switch_ms;
    if (out_switch_ms) *out_switch_ms = ctx->last_switch_ms;
    return true;
}

void rfx_video_set_paused(rfx_video_ctx_t *ctx, bool paused)
{
    if (!ctx || !ctx->initialized) return;
    if (paused && !ctx->paused_at) {
        ctx->paused_at = monotonic_ns();
    } else if (!paused && ctx->paused_at) {
        if (ctx->deadline) ctx->deadline += monotonic_ns() - ctx->paused_at;
        ctx->paused_at = 0;
    }
}

void rfx_video_set_rate(rfx_video_ctx_t *ctx, bool turbo)
{
    if (ctx) ctx->turbo = turbo;
}

bool rfx_video_acquire_frame(rfx_video_ctx_t *ctx, rfx_video_frame_t *out_frame)
{
    if (!out_frame) return false;
    memset(out_frame, 0, sizeof(*out_frame));
    out_frame->dmabuf_fd = -1;
    if (!ctx || !ctx->initialized || !ctx->active || ctx->paused_at) return false;
    uint64_t now = monotonic_ns();
    if (ctx->deadline && now < ctx->deadline) return false;
    if (ctx->cursor >= ctx->end || frame_pts(ctx->frame_number) >= ctx->end_pts) {
        if (!ctx->loop) return false;
        ctx->cursor = ctx->loop_start;
        ctx->frame_number = ctx->loop_frame;
#if defined(RFX_HAVE_AVCODEC)
        if (ctx->av_ctx) avcodec_flush_buffers(ctx->av_ctx);
#endif
    }
#if defined(RFX_HAVE_AVCODEC)
    unsigned attempts = 0;
next_unit:
#endif
    struct access_unit unit;
    const uint8_t *packet = ctx->cursor;
    if (ctx->av1) {
        const uint8_t *end = ivf_packet_end(ctx->cursor, ctx->end);
        if (!end) return false;
        packet += IVF_FRAME_BYTES;
        unit = (struct access_unit){.end = end};
    } else {
        unit = find_unit(packet, ctx->end);
        if (!unit.first_slice || unit.end <= packet) return false;
    }
    if (ctx->hw_active) {
        bool available = false;
        for (unsigned i = 0; i < CAPTURE_COUNT; ++i) {
            struct capture *c = &ctx->capture[i];
            if (c->dequeued && !c->held && !c->reference && !queue_capture(ctx, i)) {
                ctx->hw_active = false;
                break;
            }
            if (!c->dequeued) available = true;
        }
        if (ctx->hw_active && !available) return false;
        if (ctx->hw_active &&
            (ctx->av1 ? decode_av1(ctx, packet, unit.end, out_frame)
                      : decode_frame(ctx, unit, out_frame))) goto decoded;
        ctx->hw_active = false;
        fprintf(stderr, "video: hardware decode failed, trying software\n");
        close_decoder(ctx);
    }
#if defined(RFX_HAVE_AVCODEC)
    if (!ctx->av_ctx && !open_software(ctx)) close_decoder(ctx);
#endif
    if (!ctx->av1) {
        struct nal next = start_code(ctx->cursor, unit.end);
        while (next.start != unit.end) {
            struct nal nal = next_nal(&next);
            unsigned type = *nal.header & 31;
            if (type == 5 && !canonical_idr(nal.start, nal.end)) return false;
        }
    }
    unsigned slot;
#if defined(RFX_HAVE_AVCODEC)
    if (ctx->av_ctx) {
        for (slot = 0; slot < SW_SLOTS && sw_held[slot]; ++slot) {}
        if (slot == SW_SLOTS) return false;
        AVPacket *pkt = ctx->av_pkt;
        size_t bytes = unit.end - packet;
        /* Each AU needs its own zero padding, including the last AU in the mapping. */
        if (bytes > sizeof(sw_nv12[0]) || !av_buffer_is_writable(pkt->buf)) return false;
        memcpy(pkt->data, packet, bytes);
        memset(pkt->data + bytes, 0, AV_INPUT_BUFFER_PADDING_SIZE);
        pkt->size = (int)bytes;
        int sent = avcodec_send_packet(ctx->av_ctx, pkt);
        if (sent < 0 && sent != AVERROR(EAGAIN)) return false;
        int rc = avcodec_receive_frame(ctx->av_ctx, ctx->av_frame);
        if (sent == AVERROR(EAGAIN)) unit.end = ctx->cursor;
        if (rc == AVERROR(EAGAIN) && sent == 0) {
            ctx->cursor = unit.end;
            if (++attempts < 4 && ctx->cursor < ctx->end) goto next_unit;
            return false;
        }
        if (rc < 0) return false;
        bool ok = software_frame(ctx->av_frame, slot, out_frame);
        av_frame_unref(ctx->av_frame);
        if (!ok) return false;
        goto decoded;
    }
#endif
    if (ctx->av1) return false;
    for (slot = 0; slot < PATTERN_COUNT && ctx->pattern_held[slot]; ++slot) {}
    if (slot == PATTERN_COUNT) return false;
    uint8_t *pixels = ctx->pattern[slot];
    for (unsigned y = 0; y < PATTERN_SIDE; ++y)
        for (unsigned x = 0; x < PATTERN_SIDE; ++x)
            pixels[y * PATTERN_SIDE + x] = (uint8_t)(16 + ((x + y + ctx->frame_number) % 220));
    memset(pixels + PATTERN_SIDE * PATTERN_SIDE, 128, PATTERN_SIDE * PATTERN_SIDE / 2);
    ctx->pattern_held[slot] = true;
    out_frame->width = out_frame->height = PATTERN_SIDE;
    out_frame->stride_y = out_frame->stride_uv = PATTERN_SIDE;
    out_frame->offset_uv = PATTERN_SIDE * PATTERN_SIDE;
    out_frame->sw_y = pixels;
    out_frame->sw_uv = pixels + out_frame->offset_uv;
    out_frame->valid = true;
decoded:
    ctx->cursor = unit.end;
    out_frame->pts = frame_pts(ctx->frame_number);
    ++ctx->frame_number;
    ++ctx->frames_decoded;
    // Keep the frame cadence across host ticks. Reset after a missed period
    // so a blocked renderer does not have to play a burst of late frames.
    const uint64_t period = ctx->turbo ? UINT64_C(16666666) : UINT64_C(33333333);
    uint64_t pace = ctx->deadline && now - ctx->deadline < period ? ctx->deadline : now;
    ctx->deadline = pace + period;
    return true;
}

void rfx_video_release_frame(rfx_video_ctx_t *ctx, const rfx_video_frame_t *frame)
{
    if (!ctx || !ctx->initialized || !frame || !frame->valid) return;
    if (frame->is_dmabuf) {
        for (unsigned i = 0; i < CAPTURE_COUNT; ++i) {
            struct capture *c = &ctx->capture[i];
            if (!c->held || c->fd != frame->dmabuf_fd) continue;
            c->held = false;
            /* A released reference remains pinned until retired by the DPB. */
            if (ctx->hw_active && !c->reference && !queue_capture(ctx, i)) {
                ctx->hw_active = false;
                fprintf(stderr, "video: capture queue failed, trying software\n");
                close_decoder(ctx);
#if defined(RFX_HAVE_AVCODEC)
                if (!ctx->av_ctx && !open_software(ctx)) close_decoder(ctx);
#endif
            }
            break;
        }
        return;
    }
#if defined(RFX_HAVE_AVCODEC)
    for (unsigned i = 0; i < SW_SLOTS; ++i)
        if (frame->sw_y == sw_nv12[i]) sw_held[i] = false;
#endif
    for (unsigned i = 0; i < PATTERN_COUNT; ++i)
        if (frame->sw_y == ctx->pattern[i]) ctx->pattern_held[i] = false;
}

void rfx_video_shutdown(rfx_video_ctx_t *ctx)
{
    if (!ctx || !ctx->initialized) return;
    close_decoder(ctx);
    ctx->initialized = false;
}

bool rfx_video_is_hw_active(const rfx_video_ctx_t *ctx)
{
    return ctx != nullptr && ctx->hw_active;
}

void rfx_video_get_stats(const rfx_video_ctx_t *ctx, uint64_t *frames_decoded,
                         double *last_switch_ms, double *max_switch_ms)
{
    if (frames_decoded) *frames_decoded = ctx ? ctx->frames_decoded : 0;
    if (last_switch_ms) *last_switch_ms = ctx ? ctx->last_switch_ms : 0;
    if (max_switch_ms) *max_switch_ms = ctx ? ctx->max_switch_ms : 0;
}

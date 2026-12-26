#include "etc2_decode.h"

#include <string.h>

static const int8_t alpha_modifiers[16][8] = {
    {-3, -6,  -9, -15, 2, 5, 8, 14},
    {-3, -7, -10, -13, 2, 6, 9, 12},
    {-2, -5,  -8, -13, 1, 4, 7, 12},
    {-2, -4,  -6, -13, 1, 3, 5, 12},
    {-3, -6,  -8, -12, 2, 5, 7, 11},
    {-3, -7,  -9, -11, 2, 6, 8, 10},
    {-4, -7,  -8, -11, 3, 6, 7, 10},
    {-3, -5,  -8, -11, 2, 4, 7, 10},
    {-2, -6,  -8, -10, 1, 5, 7,  9},
    {-2, -5,  -8, -10, 1, 4, 7,  9},
    {-2, -4,  -8, -10, 1, 3, 7,  9},
    {-2, -5,  -7, -10, 1, 4, 6,  9},
    {-3, -4,  -7, -10, 2, 3, 6,  9},
    {-1, -2,  -3, -10, 0, 1, 2,  9},
    {-4, -6,  -8,  -9, 3, 5, 7,  8},
    {-3, -5,  -7,  -9, 2, 4, 6,  8},
};

static const int rgb_modifiers[8][4] = {
    { 2,   8,  -2,   -8},
    { 5,  17,  -5,  -17},
    { 9,  29,  -9,  -29},
    {13,  42, -13,  -42},
    {18,  60, -18,  -60},
    {24,  80, -24,  -80},
    {33, 106, -33, -106},
    {47, 183, -47, -183},
};

static const int distances[8] = {3, 6, 11, 16, 23, 32, 41, 64};

static inline uint8_t clamp_byte(int value)
{
    return (unsigned)value > 255u ? (uint8_t)-(value >= 0) : (uint8_t)value;
}

static int expand5(int value)
{
    return (value << 3) | (value >> 2);
}

static void decode_planar(const uint8_t *restrict rgb, uint8_t pixels[restrict 16][3])
{
    /* Each row is an RGB676 endpoint in origin, horizontal, vertical order. */
    int endpoints[3][3] = {
        {(rgb[0] >> 1) & 63,
         ((rgb[0] & 1) << 6) | ((rgb[1] >> 1) & 63),
         ((rgb[1] & 1) << 5) | ((rgb[2] & 24) >> 1) |
             ((rgb[2] & 3) << 1) | (rgb[3] >> 7)},
        {(rgb[3] & 124) >> 1 | (rgb[3] & 1),
         rgb[4] >> 1,
         ((rgb[4] & 1) << 5) | (rgb[5] >> 3)},
        {((rgb[5] & 7) << 3) | (rgb[6] >> 5),
         ((rgb[6] & 31) << 2) | (rgb[7] >> 6),
         rgb[7] & 63},
    };

    for (unsigned i = 0; i < 3; ++i) {
        int *color = endpoints[i];
        color[0] = (color[0] << 2) | (color[0] >> 4);
        color[1] = (color[1] << 1) | (color[1] >> 6);
        color[2] = (color[2] << 2) | (color[2] >> 4);
    }

    for (int p = 0; p < 16; ++p) {
        int x = p >> 2;
        int y = p & 3;
        for (unsigned c = 0; c < 3; ++c) {
            int origin = endpoints[0][c];
            int value = 4 * origin + x * (endpoints[1][c] - origin) +
                        y * (endpoints[2][c] - origin);
            pixels[p][c] = clamp_byte((value + 2) / 4);
        }
    }
}

static void t_palette(const uint8_t *rgb, uint8_t colors[4][3])
{
    int first[3] = {((rgb[0] & 24) >> 1) | (rgb[0] & 3),
                    rgb[1] >> 4, rgb[1] & 15};
    int second[3] = {rgb[2] >> 4, rgb[2] & 15, rgb[3] >> 4};
    int distance = distances[((rgb[3] & 12) >> 1) | (rgb[3] & 1)];

    for (unsigned c = 0; c < 3; ++c) {
        int base = second[c] * 17;
        colors[0][c] = (uint8_t)(first[c] * 17);
        colors[1][c] = clamp_byte(base + distance);
        colors[2][c] = (uint8_t)base;
        colors[3][c] = clamp_byte(base - distance);
    }
}

static void h_palette(const uint8_t *rgb, uint8_t colors[4][3])
{
    int first[3] = {(rgb[0] >> 3) & 15,
                    ((rgb[0] & 7) << 1) | ((rgb[1] >> 4) & 1),
                    (rgb[1] & 8) | ((rgb[1] & 3) << 1) | (rgb[2] >> 7)};
    int second[3] = {(rgb[2] >> 3) & 15,
                     ((rgb[2] & 7) << 1) | (rgb[3] >> 7),
                     (rgb[3] >> 3) & 15};
    int first_rgb = (first[0] << 8) | (first[1] << 4) | first[2];
    int second_rgb = (second[0] << 8) | (second[1] << 4) | second[2];
    int distance_index = (rgb[3] & 4) | ((rgb[3] & 1) << 1) |
                         (first_rgb >= second_rgb);
    int distance = distances[distance_index];

    for (unsigned c = 0; c < 3; ++c) {
        int base1 = first[c] * 17;
        int base2 = second[c] * 17;
        colors[0][c] = clamp_byte(base1 + distance);
        colors[1][c] = clamp_byte(base1 - distance);
        colors[2][c] = clamp_byte(base2 + distance);
        colors[3][c] = clamp_byte(base2 - distance);
    }
}

static void decode_rgb(const uint8_t *restrict rgb, uint8_t pixels[restrict 16][3])
{
    bool differential = (rgb[3] & 2) != 0;
    int base[2][3];
    uint8_t colors[2][4][3];
    bool split = true;

    if (differential) {
        for (unsigned c = 0; c < 3; ++c) {
            int delta = rgb[c] & 7;
            if (delta >= 4)
                delta -= 8;
            base[0][c] = rgb[c] >> 3;
            base[1][c] = base[0][c] + delta;
        }

        if (base[1][0] < 0 || base[1][0] > 31) {
            t_palette(rgb, colors[0]);
            split = false;
        } else if (base[1][1] < 0 || base[1][1] > 31) {
            h_palette(rgb, colors[0]);
            split = false;
        } else if (base[1][2] < 0 || base[1][2] > 31) {
            decode_planar(rgb, pixels);
            return;
        }
    } else {
        for (unsigned c = 0; c < 3; ++c) {
            base[0][c] = rgb[c] >> 4;
            base[1][c] = rgb[c] & 15;
        }
    }

    if (split) {
        unsigned tables[2] = {rgb[3] >> 5, (rgb[3] >> 2) & 7};
        for (unsigned s = 0; s < 2; ++s) {
            for (unsigned c = 0; c < 3; ++c) {
                int value = differential ? expand5(base[s][c]) : base[s][c] * 17;
                for (unsigned i = 0; i < 4; ++i)
                    colors[s][i][c] = clamp_byte(value + rgb_modifiers[tables[s]][i]);
            }
        }
    }

    unsigned msb = ((unsigned)rgb[4] << 8) | rgb[5];
    unsigned lsb = ((unsigned)rgb[6] << 8) | rgb[7];
    bool flip = (rgb[3] & 1) != 0;
    for (unsigned p = 0; p < 16; ++p) {
        /* ETC2 stores selectors in column-major order, p = 4*x + y. */
        unsigned index = (((msb >> p) & 1u) << 1) | ((lsb >> p) & 1u);
        unsigned subblock = split && (flip ? (p & 3u) >= 2u : p >= 8u);
        memcpy(pixels[p], colors[subblock][index], sizeof pixels[p]);
    }
}

bool rfx_decode_etc2_rgba8_eac(const uint8_t *restrict src, size_t src_bytes,
                              unsigned width, unsigned height, uint8_t *restrict dst_rgba)
{
    if (!src || !dst_rgba || width == 0 || height == 0)
        return false;
    if (height > SIZE_MAX / 4u / width)
        return false;

    /* Round up without adding to width or height. */
    size_t bw = width / 4u + (width % 4u != 0);
    size_t bh = height / 4u + (height % 4u != 0);
    if (bw > SIZE_MAX / 16u / bh || src_bytes < bw * bh * 16u)
        return false;

    const uint8_t *block = src;
    for (size_t by = 0; by < bh; ++by) {
        for (size_t bx = 0; bx < bw; ++bx, block += 16) {
            uint8_t pixels[16][3];
            decode_rgb(block + 8, pixels);

            uint_least64_t alpha_indices = 0;
            for (unsigned i = 2; i < 8; ++i)
                alpha_indices = (alpha_indices << 8) | block[i];
            int multiplier = block[1] >> 4;
            const int8_t *modifiers = alpha_modifiers[block[1] & 15];

            for (unsigned p = 0; p < 16; ++p) {
                size_t x = bx * 4u + (p >> 2);
                size_t y = by * 4u + (p & 3u);
                if (x >= width || y >= height)
                    continue;

                unsigned index = (unsigned)((alpha_indices >> (45u - 3u * p)) & 7u);
                uint8_t *dst = dst_rgba + (y * width + x) * 4u;
                memcpy(dst, pixels[p], sizeof pixels[p]);
                dst[3] = clamp_byte(block[0] + modifiers[index] * multiplier);
            }
        }
    }
    return true;
}

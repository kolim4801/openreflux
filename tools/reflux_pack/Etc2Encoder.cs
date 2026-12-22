using System.Buffers.Binary;

namespace RefluxPack;

internal static class Etc2Encoder
{
    private static ReadOnlySpan<sbyte> AlphaModifiers =>
    [
        -3, -6, -9, -15, 2, 5, 8, 14,
        -3, -7, -10, -13, 2, 6, 9, 12,
        -2, -5, -8, -13, 1, 4, 7, 12,
        -2, -4, -6, -13, 1, 3, 5, 12,
        -3, -6, -8, -12, 2, 5, 7, 11,
        -3, -7, -9, -11, 2, 6, 8, 10,
        -4, -7, -8, -11, 3, 6, 7, 10,
        -3, -5, -8, -11, 2, 4, 7, 10,
        -2, -6, -8, -10, 1, 5, 7, 9,
        -2, -5, -8, -10, 1, 4, 7, 9,
        -2, -4, -8, -10, 1, 3, 7, 9,
        -2, -5, -7, -10, 1, 4, 6, 9,
        -3, -4, -7, -10, 2, 3, 6, 9,
        -1, -2, -3, -10, 0, 1, 2, 9,
        -4, -6, -8, -9, 3, 5, 7, 8,
        -3, -5, -7, -9, 2, 4, 6, 8
    ];

    private static ReadOnlySpan<short> RgbModifiers =>
    [
        2, 8, -2, -8, 5, 17, -5, -17, 9, 29, -9, -29, 13, 42, -13, -42,
        18, 60, -18, -60, 24, 80, -24, -80, 33, 106, -33, -106, 47, 183, -47, -183
    ];

    private readonly record struct Rgb(int R, int G, int B)
    {
        public Rgb Quantize(int levels) =>
            new((R * levels + 127) / 255, (G * levels + 127) / 255, (B * levels + 127) / 255);

        public Rgb Expand(bool differential) => differential
            ? new((R << 3) | (R >> 2), (G << 3) | (G >> 2), (B << 3) | (B >> 2))
            : new(R * 17, G * 17, B * 17);
    }

    private readonly record struct Subblock(int Error, int Table, uint Selectors);

    public static byte[] Encode(byte[] rgba, int width, int height)
    {
        ArgumentNullException.ThrowIfNull(rgba);
        ArgumentOutOfRangeException.ThrowIfNegativeOrZero(width);
        ArgumentOutOfRangeException.ThrowIfNegativeOrZero(height);
        if (rgba.Length != (long)width * height * 4L)
            throw new ArgumentException("Expected a tightly packed RGBA8 buffer.", nameof(rgba));

        int blocksX = (width + 3) / 4;
        int blocksY = (height + 3) / 4;
        byte[] result = new byte[checked(blocksX * blocksY * 16)];
        Span<byte> block = stackalloc byte[64];
        int offset = 0;
        for (int by = 0; by < blocksY; by++)
        for (int bx = 0; bx < blocksX; bx++)
        {
            // Both formats number selectors in column-major order. Repeat edge texels.
            for (int x = 0; x < 4; x++)
            for (int y = 0; y < 4; y++)
            {
                int px = Math.Min(bx * 4 + x, width - 1);
                int py = Math.Min(by * 4 + y, height - 1);
                rgba.AsSpan((py * width + px) * 4, 4).CopyTo(block.Slice((x * 4 + y) * 4, 4));
            }
            BinaryPrimitives.WriteUInt64BigEndian(result.AsSpan(offset), EncodeAlpha(block));
            BinaryPrimitives.WriteUInt64BigEndian(result.AsSpan(offset + 8), EncodeRgb(block));
            offset += 16;
        }
        return result;
    }

    private static ulong EncodeAlpha(ReadOnlySpan<byte> block)
    {
        int low = 255, high = 0, sum = 0;
        for (int i = 3; i < block.Length; i += 4)
        {
            low = Math.Min(low, block[i]);
            high = Math.Max(high, block[i]);
            sum += block[i];
        }
        if (low == high)
            return (ulong)low << 56;

        int average = (sum + 8) / 16;
        int bestError = 0;
        for (int i = 3; i < block.Length; i += 4)
        {
            int delta = block[i] - average;
            bestError += delta * delta;
        }
        ulong best = (ulong)average << 56;
        Span<int> palette = stackalloc int[8];
        for (int table = 0; table < 16; table++)
        {
            var modifiers = AlphaModifiers.Slice(table * 8, 8);
            int range = modifiers[7] - modifiers[3];
            int estimated = Math.Clamp((high - low + range / 2) / range, 1, 15);
            for (int multiplier = Math.Max(1, estimated - 1); multiplier <= Math.Min(15, estimated + 1); multiplier++)
            {
                int codeword = Math.Clamp((low + high - multiplier * (modifiers[3] + modifiers[7]) + 1) / 2, 0, 255);
                for (int s = 0; s < palette.Length; s++)
                    palette[s] = Math.Clamp(codeword + multiplier * modifiers[s], 0, 255);

                int error = 0;
                ulong indices = 0;
                for (int i = 0; i < 16 && error < bestError; i++)
                {
                    int closest = 0, distance = int.MaxValue;
                    for (int s = 0; s < palette.Length; s++)
                    {
                        int delta = Math.Abs(block[i * 4 + 3] - palette[s]);
                        if (delta < distance)
                        {
                            closest = s;
                            distance = delta;
                        }
                    }
                    error += distance * distance;
                    indices = (indices << 3) | (uint)closest;
                }
                if (error < bestError)
                {
                    bestError = error;
                    best = ((ulong)codeword << 56) | ((ulong)multiplier << 52) | ((ulong)table << 48) | indices;
                    if (bestError == 0)
                        return best;
                }
            }
        }
        return best;
    }

    private static ulong EncodeRgb(ReadOnlySpan<byte> block)
    {
        ulong best = 0;
        int bestError = int.MaxValue;
        for (int flip = 0; flip < 2; flip++)
        {
            int halfBit = flip == 0 ? 8 : 2;
            Rgb first = Average(block, halfBit, 0);
            Rgb second = Average(block, halfBit, halfBit);
            for (int mode = 0; mode < 2; mode++)
            {
                bool differential = mode == 1;
                Rgb a = first.Quantize(differential ? 31 : 15);
                Rgb b = second.Quantize(differential ? 31 : 15);
                uint colors;
                if (differential)
                {
                    int dr = b.R - a.R, dg = b.G - a.G, db = b.B - a.B;
                    if (dr is < -4 or > 3 || dg is < -4 or > 3 || db is < -4 or > 3)
                        continue;
                    colors = (uint)((a.R << 27) | ((dr & 7) << 24) | (a.G << 19) |
                        ((dg & 7) << 16) | (a.B << 11) | ((db & 7) << 8));
                }
                else
                {
                    colors = (uint)((a.R << 28) | (b.R << 24) | (a.G << 20) |
                        (b.G << 16) | (a.B << 12) | (b.B << 8));
                }

                Subblock left = FitRgb(block, a.Expand(differential), halfBit, 0);
                Subblock right = FitRgb(block, b.Expand(differential), halfBit, halfBit);
                int error = left.Error + right.Error;
                if (error < bestError)
                {
                    bestError = error;
                    uint header = colors | (uint)((left.Table << 5) | (right.Table << 2) | (mode << 1) | flip);
                    best = ((ulong)header << 32) | left.Selectors | right.Selectors;
                }
            }
        }
        return best;
    }

    private static Rgb Average(ReadOnlySpan<byte> block, int halfBit, int half)
    {
        int r = 0, g = 0, b = 0;
        for (int i = 0; i < 16; i++)
        {
            if ((i & halfBit) != half)
                continue;
            r += block[i * 4];
            g += block[i * 4 + 1];
            b += block[i * 4 + 2];
        }
        return new Rgb((r + 4) / 8, (g + 4) / 8, (b + 4) / 8);
    }

    private static Subblock FitRgb(ReadOnlySpan<byte> block, Rgb color, int halfBit, int half)
    {
        var best = new Subblock(int.MaxValue, 0, 0);
        Span<Rgb> palette = stackalloc Rgb[4];
        for (int table = 0; table < 8; table++)
        {
            for (int s = 0; s < palette.Length; s++)
            {
                int m = RgbModifiers[table * 4 + s];
                palette[s] = new Rgb(Math.Clamp(color.R + m, 0, 255), Math.Clamp(color.G + m, 0, 255),
                    Math.Clamp(color.B + m, 0, 255));
            }
            int error = 0;
            uint selectors = 0;
            for (int i = 0; i < 16 && error < best.Error; i++)
            {
                if ((i & halfBit) != half)
                    continue;
                int closest = 0, distance = int.MaxValue;
                for (int s = 0; s < palette.Length; s++)
                {
                    int dr = block[i * 4] - palette[s].R;
                    int dg = block[i * 4 + 1] - palette[s].G;
                    int db = block[i * 4 + 2] - palette[s].B;
                    int squared = dr * dr + dg * dg + db * db;
                    if (squared < distance)
                    {
                        closest = s;
                        distance = squared;
                    }
                }
                error += distance;
                selectors |= ((uint)closest & 1) << i;
                selectors |= ((uint)closest >> 1) << (i + 16);
            }
            if (error < best.Error)
                best = new Subblock(error, table, selectors);
        }
        return best;
    }
}

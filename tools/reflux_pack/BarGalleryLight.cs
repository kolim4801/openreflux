using System.Numerics;

namespace RefluxPack;

internal static class BarGalleryLight
{
    internal const int Width = 512;
    internal const int Height = 128;
    internal const int HeaderSize = 24;

    internal static PackAsset? Import(BarLighting lighting, PackAsset layout, string work,
        IReadOnlyList<(Vector3 Position, Vector3 Normal)> vertices)
    {
        if (vertices.Count < 4)
            return null;
        var low = vertices.Select(v => v.Position).Aggregate(Vector3.Min);
        var high = vertices.Select(v => v.Position).Aggregate(Vector3.Max);
        var normal = Vector3.Normalize(vertices.Select(v => v.Normal).Aggregate((a, b) => a + b));
        if (high.Z - low.Z > .002f || high.X - low.X < .1f || high.Y - low.Y < .1f ||
            !float.IsFinite(normal.LengthSquared()) || normal.Z > -.98f)
            return null;
        var occluders = BarShadows.ReadOccluders(layout.Path, opening: false);
        if (occluders is null)
            return null;

        var extent = high - low;
        var pixels = new byte[Width * Height * 3];
        Parallel.For(0, Height, y =>
        {
            for (int x = 0; x < Width; ++x)
            {
                var point = low + new Vector3(extent.X * (x + .5f) / Width,
                    extent.Y * (y + .5f) / Height, 0) + normal * .005f;
                var light = lighting.Bake(point, normal, occluders, ambientScale: 1.65f,
                    directScale: 30f, shadowNear: .012f, softShadows: true);
                int offset = (y * Width + x) * 3;
                pixels[offset] = DisplayByte(light.X);
                pixels[offset + 1] = DisplayByte(light.Y);
                pixels[offset + 2] = DisplayByte(light.Z);
            }
        });

        string path = Path.Combine(work, "bar-gallery-light.bin");
        using var output = new BinaryWriter(File.Create(path));
        output.Write("BGL1"u8);
        using (var source = File.OpenRead(layout.Path))
            output.Write(PakFormat.CopyRange(source, null, (ulong)source.Length, new byte[128 * 1024]));
        output.Write(low.X);
        output.Write(low.Y);
        output.Write(extent.X);
        output.Write(extent.Y);
        output.Write(pixels);
        Console.WriteLine($"Baked {Width} × {Height} gallery light samples from the installed search rig.");
        return new PackAsset(AssetKind.BarGalleryLight, 0, "bar-gallery-light.bin", Width, Height, path);
    }

    private static byte DisplayByte(float value) => (byte)MathF.Round(Math.Clamp(value, 0, 1) * 255);

    internal static void Verify(Stream pak, PakIndex index)
    {
        var entry = index.Entries.SingleOrDefault(e => e.Kind == AssetKind.BarGalleryLight);
        if (entry is null) return;
        var layout = index.Entries.SingleOrDefault(e => e.Kind == AssetKind.BarLayout && e.Id == 0);
        if (layout is null || entry.Id != 0 || entry.Param0 != Width || entry.Param1 != Height ||
            entry.Size != HeaderSize + Width * Height * 3)
            throw new InvalidDataException("Invalid gallery light texture.");
        pak.Position = checked((long)entry.Offset);
        using var reader = new BinaryReader(pak, System.Text.Encoding.UTF8, leaveOpen: true);
        if (!reader.ReadBytes(4).AsSpan().SequenceEqual("BGL1"u8) || reader.ReadUInt32() != layout.Crc)
            throw new InvalidDataException("Gallery lighting does not match the layout.");
        for (int axis = 0; axis < 2; ++axis)
            if (!(MathF.Abs(reader.ReadSingle()) <= 40))
                throw new InvalidDataException("Invalid gallery light origin.");
        for (int axis = 0; axis < 2; ++axis)
            if (!(reader.ReadSingle() is >= .1f and <= 40))
                throw new InvalidDataException("Invalid gallery light extent.");
    }
}

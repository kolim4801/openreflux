using System.Numerics;
using CUE4Parse.FileProvider;
using CUE4Parse.UE4.Assets.Exports.Texture;
using CUE4Parse_Conversion.Options;
using CUE4Parse_Conversion.Textures;

namespace RefluxPack;

internal static class BarEntrySurface
{
    private const int HeaderSize = 20;
    private const int MaxLayers = 32;
    private const int MaxBytes = 2 * 1024 * 1024;
    private const int VertexBytes = 8;
    private const int LayoutMaxBytes = 8 * 1024 * 1024;

    internal readonly record struct SurfaceVertex(Vector3 Position, Vector3 Normal, string? Texture, float Strength, bool ContactShadow = false);

    public static PackAsset? Import(DefaultFileProvider provider, string work, PackAsset geometry,
        string?[] paths, (Vector3 Position, Vector3 Normal)[][] batches, BarLighting lighting, bool mobile)
    {
        if (paths.All(path => path is null))
            return null;
        try
        {
            if (paths.Length > MaxLayers || batches.Length > 32)
                throw new InvalidDataException("Prologue surface exceeds the native rendering budget.");
            string path = Path.Combine(work, "bar-entry-surface.bin");
            using var mesh = File.OpenRead(geometry.Path);
            uint crc = PakFormat.CopyRange(mesh, null, (ulong)mesh.Length, new byte[128 * 1024]);
            int side = mobile ? 128 : 256;
            using var writer = new BinaryWriter(File.Create(path));
            writer.Write("BNS1"u8);
            writer.Write(crc);
            writer.Write(batches.Length);
            writer.Write(paths.Length);
            writer.Write(side);
            foreach (var batch in batches)
            {
                writer.Write(batch.Length);
                foreach ((Vector3 position, Vector3 normal) in batch)
                {
                    WriteDirection(writer, normal);
                    WriteDirection(writer, lighting.DominantDirection(position));
                }
            }

            var layer = new byte[side * side * 2];
            foreach (string? texture in paths)
            {
                if (texture is null)
                    Array.Fill(layer, (byte)128);
                else
                    DecodeLayer(provider, texture, layer, side);
                writer.Write(layer);
            }
            if (writer.BaseStream.Length > MaxBytes)
                throw new InvalidDataException("Prologue surface exceeds the native rendering budget.");
            Console.WriteLine($"Imported {paths.Count(path => path is not null)} prologue normal maps ({side} pixels) and vertex light directions.");
            return new PackAsset(AssetKind.BarEntrySurface, 0, "bar-entry-surface.bin", 0, 0, path);
        }
        catch (Exception ex) when (OriginalAudio.ReadFailure(ex) || ex is ArgumentException or OverflowException)
        {
            Console.Error.WriteLine($"Warning: Original prologue surface maps: {ex.GetBaseException().Message.Split('\n', 2)[0]}");
            return null;
        }
    }

    internal static PackAsset? ImportSparse(DefaultFileProvider provider, string work, PackAsset geometry,
        SurfaceVertex[][] batches, BarLighting lighting, BarShadows? occluders, bool mobile)
    {
        var maps = batches.SelectMany(batch => batch).Where(vertex => vertex.Texture is not null)
            .Select(vertex => (vertex.Texture!, vertex.Strength)).Distinct().ToArray();
        if (maps.Length == 0 && batches.All(batch => batch.Length == 0)) return null;
        try
        {
            if (maps.Length > MaxLayers || batches.Length > 256)
                throw new InvalidDataException("Bar surface exceeds the native rendering budget.");
            string path = Path.Combine(work, "bar-layout-surface.bin");
            using var mesh = File.OpenRead(geometry.Path);
            uint crc = PakFormat.CopyRange(mesh, null, (ulong)mesh.Length, new byte[128 * 1024]);
            int side = mobile ? 128 : 256;
            using var writer = new BinaryWriter(File.Create(path));
            writer.Write("BNS2"u8);
            writer.Write(crc);
            writer.Write(batches.Length);
            writer.Write(Math.Max(1, maps.Length));
            writer.Write(side);
            var slots = maps.Select((map, index) => (map, index)).ToDictionary(x => x.map, x => x.index + 1);
            foreach (var batch in batches)
            {
                writer.Write(batch.Length);
                foreach (var vertex in batch)
                {
                    byte layer = vertex.Texture is null ? (byte)0 : checked((byte)slots[(vertex.Texture, vertex.Strength)]);
                    byte occlusion = layer != 0 || vertex.ContactShadow ? occluders?.ContactOcclusion(vertex.Position, vertex.Normal) ?? 0 : (byte)0;
                    WriteDirection(writer, vertex.Normal, layer);
                    WriteDirection(writer, lighting.DominantDirection(vertex.Position), occlusion);
                }
            }

            var pixels = new byte[side * side * 2];
            if (maps.Length == 0)
            {
                Array.Fill(pixels, (byte)128);
                writer.Write(pixels);
            }
            foreach (var (texture, strength) in maps)
            {
                DecodeLayer(provider, texture, pixels, side);
                if (strength != 1)
                    for (int i = 0; i < pixels.Length; ++i)
                        pixels[i] = (byte)MathF.Round(128 + (pixels[i] - 128) * strength);
                writer.Write(pixels);
            }
            if (writer.BaseStream.Length > LayoutMaxBytes)
                throw new InvalidDataException("Bar surface exceeds the native rendering budget.");
            Console.WriteLine($"Imported {maps.Length} sparse bar normal map layers across {batches.Count(batch => batch.Length > 0)} batches.");
            return new PackAsset(AssetKind.BarLayoutSurface, 0, "bar-layout-surface.bin", 0, 0, path);
        }
        catch (Exception ex) when (OriginalAudio.ReadFailure(ex) || ex is ArgumentException or OverflowException)
        {
            Console.Error.WriteLine($"Warning: Original bar surface maps: {ex.GetBaseException().Message.Split('\n', 2)[0]}");
            return null;
        }
    }

    private static void WriteDirection(BinaryWriter writer, Vector3 direction, byte extra = 0)
    {
        if (!(direction.LengthSquared() > 0) || !float.IsFinite(direction.LengthSquared()))
            direction = Vector3.UnitY;
        direction = Vector3.Normalize(direction);
        writer.Write(Pack(direction.X));
        writer.Write(Pack(direction.Y));
        writer.Write(Pack(direction.Z));
        writer.Write(extra);

        static sbyte Pack(float value) => (sbyte)Math.Clamp(MathF.Round(value * 127), -127, 127);
    }

    private static void DecodeLayer(DefaultFileProvider provider, string asset, byte[] output, int side)
    {
        string path = $"PUKEY_GODDESS_SHOT_TRICK/Content/{asset[6..asset.LastIndexOf('.')]}.uasset";
        var texture = provider.LoadPackage(path).GetExports().OfType<UTexture2D>().Single();
        var decoded = TextureDecoder.Decode(texture, new ExportOptions(), CancellationToken.None);
        if (decoded is null || decoded.PixelFormat is not (EPixelFormat.PF_B8G8R8A8 or EPixelFormat.PF_R8G8B8A8) ||
            decoded.Width <= 0 || decoded.Height <= 0 || decoded.Data.LongLength != 4L * decoded.Width * decoded.Height)
            throw new InvalidDataException($"Unable to decode the normals for {texture.Name}.");
        var (width, height, rgba) = (decoded.Width, decoded.Height, decoded.Data);
        while (width > side || height > side)
            rgba = UeExtractor.HalfTexture(rgba, ref width, ref height);
        int red = decoded.PixelFormat == EPixelFormat.PF_B8G8R8A8 ? 2 : 0;
        for (int y = 0; y < side; ++y)
        for (int x = 0; x < side; ++x)
        {
            int from = ((y * height / side) * width + x * width / side) * 4;
            int to = (y * side + x) * 2;
            output[to] = rgba[from + red];
            output[to + 1] = rgba[from + 1];
        }
    }

    internal static void Verify(Stream pak, PakIndex index, bool sparse = false)
    {
        var kind = sparse ? AssetKind.BarLayoutSurface : AssetKind.BarEntrySurface;
        var entry = index.Entries.SingleOrDefault(e => e.Kind == kind);
        if (entry is null) return;
        var meshKind = sparse ? AssetKind.BarLayout : AssetKind.BarEntryProps;
        var geometry = index.Entries.SingleOrDefault(e => e.Kind == meshKind && e.Id == 0);
        int limit = sparse ? LayoutMaxBytes : MaxBytes;
        if (entry.Id != 0 || entry.Param0 != 0 || entry.Param1 != 0 || geometry is null ||
            entry.Size < HeaderSize || entry.Size > (ulong)limit)
            throw new InvalidDataException("Invalid bar surface data.");
        pak.Position = checked((long)entry.Offset);
        using var reader = new BinaryReader(pak, System.Text.Encoding.UTF8, leaveOpen: true);
        if (!reader.ReadBytes(4).AsSpan().SequenceEqual(sparse ? "BNS2"u8 : "BNS1"u8) || reader.ReadUInt32() != geometry.Crc)
            throw new InvalidDataException("Prologue surface data does not match the entry geometry.");
        uint count = reader.ReadUInt32(), layers = reader.ReadUInt32(), side = reader.ReadUInt32();
        if (count != geometry.Param0 || count == 0 || count > (sparse ? 256u : 32u) ||
            layers is 0 or > MaxLayers || side is not (128 or 256))
            throw new InvalidDataException("Invalid prologue surface dimensions.");
        ulong remaining = entry.Size - HeaderSize;
        for (int i = 0; i < count; ++i)
        {
            if (remaining < 4) throw new InvalidDataException("Truncated prologue surface batch.");
            uint vertices = reader.ReadUInt32();
            ulong bytes = (ulong)vertices * VertexBytes;
            if ((!sparse && vertices == 0) || vertices > 65536 || bytes > remaining - 4)
                throw new InvalidDataException("Invalid bar surface vertex count.");
            if (sparse)
            {
                var buffer = reader.ReadBytes(checked((int)bytes));
                for (int v = 3; v < buffer.Length; v += VertexBytes)
                    if (buffer[v] > layers || buffer[v + 4] > 127)
                        throw new InvalidDataException("Invalid bar surface layer index or occlusion.");
            }
            else
                pak.Seek((long)bytes, SeekOrigin.Current);
            remaining -= 4 + bytes;
        }
        if (remaining != layers * side * side * 2)
            throw new InvalidDataException("Invalid prologue normal map length.");
    }
}

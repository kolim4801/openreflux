using System.Numerics;
using CUE4Parse.FileProvider;
using CUE4Parse.UE4.Assets.Exports;
using CUE4Parse.UE4.Assets.Exports.Texture;
using CUE4Parse.UE4.Objects.UObject;
using CUE4Parse_Conversion.Options;
using CUE4Parse_Conversion.Textures;
using Newtonsoft.Json.Linq;

namespace RefluxPack;

internal static class BarFlames
{
    private const int Columns = 8, TileWidth = 64, TileHeight = 128;
    private const int Header = 20, FrameBytes = 20, PlacementBytes = 40;
    private const int MaxFrames = 64, MaxPlacements = 32, MaxTicks = 4096;
    private const string PropLayer = "/Maps/Sandbox/MainGame/LV_Sandbox_MainGame_Prop.umap";

    internal static PackAsset? Import(DefaultFileProvider provider, string work)
    {
        try
        {
            var layer = provider.Files.Values.SingleOrDefault(f => f.Path.EndsWith(PropLayer, StringComparison.Ordinal));
            if (layer is null) return null;
            var placements = provider.LoadPackage(layer).GetExports()
                .Where(o => o.ExportType == "PaperFlipbookComponent" && !o.GetOrDefault<bool>("bHiddenInGame"))
                .Select(o => (Component: o, Source: o.GetOrDefault<FPackageIndex>("SourceFlipbook")))
                .Where(p => p.Source?.ResolvedObject?.Name.Text == "PF_FIRE_A_TYPEA_LOOP")
                .ToArray();
            if (placements.Length == 0) return null;
            if (placements.Length > MaxPlacements || placements[0].Source?.Load<UObject>() is not { } loop)
                throw new InvalidDataException("Invalid bar flame placements.");
            var keys = BarLayout.Property(loop, "KeyFrames") as JArray
                ?? throw new InvalidDataException("Missing bar flame frames.");
            float fps = loop.GetOrDefault<float>("FramesPerSecond");
            if (!(fps is > 0 and <= 120) || keys.Count is < 1 or > MaxFrames)
                throw new InvalidDataException("Invalid bar flame frame rate.");
            int width = Columns * TileWidth, height = ((keys.Count + Columns - 1) / Columns) * TileHeight;
            var atlas = new byte[width * height * 4];
            var frames = new List<(Vector4 Bounds, int End)>(keys.Count);
            int ticks = 0;
            foreach (var key in keys)
            {
                string reference = key["Sprite"]?["ObjectPath"]?.Value<string>() ?? "";
                int suffix = reference.LastIndexOf('.');
                if (!reference.StartsWith("/Game/", StringComparison.Ordinal) || suffix <= 6)
                    throw new InvalidDataException("Missing installed flame frame reference.");
                string path = "PUKEY_GODDESS_SHOT_TRICK/Content/" + reference[6..suffix] + ".uasset";
                var sprite = provider.LoadPackage(path).GetExports().Single(o => o.ExportType == "PaperSprite");
                int run = key["FrameRun"]?.Value<int>() ?? 0;
                if (run <= 0 || run > MaxTicks - ticks) throw new InvalidDataException("Invalid flame frame duration.");
                ticks += run;
                frames.Add((CopyFrame(sprite, atlas, width, frames.Count), ticks));
            }

            string outputPath = Path.Combine(work, "bar-flames.bin");
            using var output = new BinaryWriter(File.Create(outputPath));
            output.Write("BFL1"u8);
            output.Write(fps);
            output.Write(frames.Count);
            output.Write(ticks);
            output.Write(placements.Length);
            foreach (var frame in frames)
            {
                output.Write(frame.Bounds.X);
                output.Write(frame.Bounds.Y);
                output.Write(frame.Bounds.Z);
                output.Write(frame.Bounds.W);
                output.Write(frame.End);
            }
            foreach (var item in placements)
            {
                var world = BarLayout.WorldTransform(item.Component);
                WriteVector(output, world.Translation * .01f);
                WriteVector(output, Vector3.TransformNormal(Vector3.UnitX, world));
                WriteVector(output, Vector3.TransformNormal(Vector3.UnitZ, world));
                float phase = item.Component.GetOrDefault<float>("AccumulatedTime") * fps;
                if (!float.IsFinite(phase) || phase < 0)
                    throw new InvalidDataException("Invalid bar flame placement phase.");
                output.Write(phase % ticks);
            }
            output.Write(Etc2Encoder.Encode(atlas, width, height));
            Console.WriteLine($"Imported {frames.Count} candle flame frames and {placements.Length} placed loops at {fps:0.##} fps.");
            return new PackAsset(AssetKind.BarFlames, 0, "bar-flames.bin", (uint)width, (uint)height, outputPath);
        }
        catch (Exception ex) when (OriginalAudio.ReadFailure(ex) || ex is ArgumentException or OverflowException)
        {
            Console.Error.WriteLine($"Warning: Original bar flames: {ex.GetBaseException().Message.Split('\n', 2)[0]}");
            return null;
        }
    }

    private static void WriteVector(BinaryWriter output, Vector3 vector)
    {
        if (!float.IsFinite(vector.LengthSquared()) || Vector3.Abs(vector).LengthSquared() > 900)
            throw new InvalidDataException("Invalid bar flame transform.");
        output.Write(vector.X);
        output.Write(vector.Z);
        output.Write(vector.Y);
    }

    private static Vector4 CopyFrame(UObject sprite, byte[] atlas, int atlasWidth, int frame)
    {
        var texture = sprite.GetOrDefault<FPackageIndex>("BakedSourceTexture")?.Load<UTexture2D>()
            ?? throw new InvalidDataException("Missing flame frame texture.");
        var vertices = BarLayout.Property(sprite, "BakedRenderData") as JArray
            ?? throw new InvalidDataException("Missing flame sprite bounds.");
        float[] Axis(string name) => vertices.Select(v => v[name]?.Value<float>() ?? float.NaN).ToArray();
        float[] x = Axis("X"), y = Axis("Y"), u = Axis("Z"), v = Axis("W");
        if (x.Length < 3 || x.Concat(y).Any(n => !float.IsFinite(n) || MathF.Abs(n) > 1600) ||
            u.Concat(v).Any(n => !(n is >= 0 and <= 1)))
            throw new InvalidDataException("Invalid installed flame sprite bounds.");
        var image = TextureDecoder.Decode(texture, new ExportOptions(), CancellationToken.None);
        if (image is null || image.PixelFormat != EPixelFormat.PF_R8G8B8A8 || image.Width <= 0 || image.Height <= 0 ||
            image.Data.LongLength != 4L * image.Width * image.Height)
            throw new InvalidDataException("Invalid installed flame pixels.");
        int left = (int)MathF.Round(u.Min() * image.Width), top = (int)MathF.Round(v.Min() * image.Height);
        int width = (int)MathF.Round(u.Max() * image.Width) - left;
        int height = (int)MathF.Round(v.Max() * image.Height) - top;
        if (width <= 0 || height <= 0 || x.Max() <= x.Min() || y.Max() <= y.Min())
            throw new InvalidDataException("Empty installed flame bounds.");
        int destX = frame % Columns * TileWidth + 2, destY = frame / Columns * TileHeight + 2;
        for (int j = 0; j < TileHeight - 4; ++j)
        for (int i = 0; i < TileWidth - 4; ++i)
        {
            int from = ((top + j * height / (TileHeight - 4)) * image.Width + left + i * width / (TileWidth - 4)) * 4;
            int to = ((destY + j) * atlasWidth + destX + i) * 4;
            image.Data.AsSpan(from, 4).CopyTo(atlas.AsSpan(to, 4));
        }
        return new Vector4(x.Min() * .01f, y.Min() * .01f, x.Max() * .01f, y.Max() * .01f);
    }

    internal static void Verify(Stream pak, PakIndex index)
    {
        var entry = index.Entries.SingleOrDefault(e => e.Kind == AssetKind.BarFlames);
        if (entry is null) return;
        if (entry.Id != 0 || entry.Size < Header || entry.Param0 != Columns * TileWidth)
            throw new InvalidDataException("Invalid bar flame asset.");
        pak.Position = checked((long)entry.Offset);
        using var reader = new BinaryReader(pak, System.Text.Encoding.UTF8, leaveOpen: true);
        if (!reader.ReadBytes(4).AsSpan().SequenceEqual("BFL1"u8) || !(reader.ReadSingle() is > 0 and <= 120))
            throw new InvalidDataException("Invalid bar flame playback rate.");
        int frames = reader.ReadInt32(), ticks = reader.ReadInt32(), placements = reader.ReadInt32();
        uint height = (uint)((frames + Columns - 1) / Columns * TileHeight);
        if (frames is < 1 or > MaxFrames || ticks < frames || ticks > MaxTicks ||
            placements is < 1 or > MaxPlacements || entry.Param1 != height ||
            entry.Size != (ulong)(Header + frames * FrameBytes + placements * PlacementBytes) + entry.Param0 * height)
            throw new InvalidDataException("Invalid bar flame atlas dimensions.");
        int previous = 0;
        for (int i = 0; i < frames; ++i)
        {
            float x0 = reader.ReadSingle(), y0 = reader.ReadSingle(), x1 = reader.ReadSingle(), y1 = reader.ReadSingle();
            int end = reader.ReadInt32();
            if (!(x0 >= -16 && y0 >= -16 && x1 <= 16 && y1 <= 16 && x0 < x1 && y0 < y1 &&
                end > previous && end <= ticks))
                throw new InvalidDataException("Invalid bar flame frame bounds.");
            previous = end;
        }
        if (previous != ticks) throw new InvalidDataException("Incomplete bar flame timeline.");
        for (int i = 0; i < placements; ++i)
        {
            for (int axis = 0; axis < 9; ++axis)
                if (!(reader.ReadSingle() is >= -30 and <= 30))
                    throw new InvalidDataException("Invalid bar flame transform.");
            if (!(reader.ReadSingle() is var phase && phase >= 0 && phase < ticks))
                throw new InvalidDataException("Invalid bar flame timing.");
        }
    }
}

using System.Globalization;
using CUE4Parse.FileProvider;
using CUE4Parse.UE4.Assets.Exports;
using CUE4Parse.UE4.Assets.Exports.Texture;
using CUE4Parse_Conversion.Options;
using CUE4Parse_Conversion.Textures;
using Newtonsoft.Json.Linq;
using SixLabors.ImageSharp;
using SixLabors.ImageSharp.PixelFormats;
using SixLabors.ImageSharp.Processing;

namespace RefluxPack;

internal static class ResultAnimation
{
    private const string Content = "PUKEY_GODDESS_SHOT_TRICK/Content";
    private const string Animations = Content + "/Bacchus/Gameplay/Character/Fam/Anim";
    internal const uint FirstClip = 261;
    internal const uint LastClip = 324;
    private const int RowBytes = 12;
    private const int RowLimit = 64;

    private readonly record struct Row(byte Strong, byte Level, byte TenthRound, ushort Min, ushort Max, uint Clip);

    public static PackAsset? Import(DefaultFileProvider provider, VideoProfile profile, string work,
                                    out List<SourceClip> clips)
    {
        clips = [];
        try
        {
            var chooser = provider.LoadPackage($"{Animations}/CT_MovieSource_Fam_V3.uasset").GetExports().ToArray();
            var sources = new Dictionary<string, SourceClip>(StringComparer.Ordinal);
            var rows = new List<Row>();
            foreach (bool strong in new[] { false, true })
            {
                string table = strong ? "Result.Strong" : "Result.Weak";
                var data = chooser.Single(export => export.Name == table && export.ExportType == "ChooserTable");
                var results = BarLayout.Property(data, "CookedResults") as JArray
                    ?? throw new InvalidDataException("Missing result chooser outputs.");
                if (results.Count == 0 || results.Count > RowLimit - rows.Count)
                    throw new InvalidDataException("Unexpected result chooser size.");
                var columns = (BarLayout.Property(data, "ColumnsStructs") as JArray
                    ?? throw new InvalidDataException("Missing result chooser conditions."))
                    .ToDictionary(column => (string?)column["InputValue"]?["Binding"]?["PropertyBindingChain"]?[0] ?? "");
                var alcohol = Column(columns, "AlcoholCurrent", "RowValues", results.Count);
                var level = Column(columns, "CurrentGameLevel", "RowValues", results.Count);
                var round = Column(columns, "bIsMultipleOfTenRound", "RowValuesWithAny", results.Count);

                for (int i = 0; i < results.Count; ++i)
                {
                    string reference = (string?)results[i]["Asset"]?["ObjectPath"]
                        ?? throw new InvalidDataException("Missing result animation reference.");
                    if (!sources.TryGetValue(reference, out var clip))
                    {
                        uint id = FirstClip + checked((uint)sources.Count);
                        clip = new SourceClip(0, id, ReadSource(provider, reference, profile, work, id), true);
                        sources.Add(reference, clip);
                    }
                    byte stage = (byte)Boundary(level[i], "Min", 0);
                    if (stage is < 1 or > 5 || Boundary(level[i], "Max", ushort.MaxValue) != stage)
                        throw new InvalidDataException("Unsupported result chapter range.");
                    byte tenth = (string?)round[i] switch
                    {
                        "EBoolColumnCellValue::MatchAny" => 0,
                        "EBoolColumnCellValue::MatchFalse" => 1,
                        "EBoolColumnCellValue::MatchTrue" => 2,
                        _ => throw new InvalidDataException("Unknown result round condition.")
                    };
                    ushort min = Boundary(alcohol[i], "Min", 0);
                    ushort max = Boundary(alcohol[i], "Max", ushort.MaxValue);
                    if (min > max) throw new InvalidDataException("Inverted result alcohol range.");
                    rows.Add(new Row(strong ? (byte)1 : (byte)0, stage, tenth, min, max, clip.ClipId));
                }
            }

            if (rows.Count is < 1 or > RowLimit)
                throw new InvalidDataException("Unexpected result chooser size.");
            string path = Path.Combine(work, "result-animation.bin");
            using var writer = new BinaryWriter(File.Create(path));
            writer.Write("RRS1"u8);
            writer.Write((uint)rows.Count);
            foreach (var row in rows)
            {
                writer.Write(row.Strong);
                writer.Write(row.Level);
                writer.Write(row.TenthRound);
                writer.Write((byte)0);
                writer.Write(row.Min);
                writer.Write(row.Max);
                writer.Write(row.Clip);
            }
            clips.AddRange(sources.Values);
            Console.WriteLine($"Imported {clips.Count} installed result animations and {rows.Count} chooser rows.");
            return new PackAsset(AssetKind.ResultAnimation, 0, "result-animation.bin", 0, 0, path);
        }
        catch (Exception ex) when (OriginalAudio.ReadFailure(ex) || ex is ArgumentException or
                                   InvalidOperationException or OverflowException or KeyNotFoundException)
        {
            Console.Error.WriteLine($"Warning: Original round results: {ex.GetBaseException().Message.Split('\n', 2)[0]}");
            return null;
        }
    }

    internal static JArray Column(Dictionary<string, JToken> columns, string key, string property, int count) =>
        columns.GetValueOrDefault(key)?[property] is JArray rows && rows.Count == count ? rows
            : throw new InvalidDataException($"Invalid result chooser column {key}.");

    internal static ushort Boundary(JToken row, string side, ushort unbounded)
    {
        if ((bool?)row["bNo" + side] == true) return unbounded;
        double value = (double?)row[side] ?? double.NaN;
        if (!(value >= 0 && value <= ushort.MaxValue && value == Math.Truncate(value)))
            throw new InvalidDataException("Unsupported result chooser bound.");
        return (ushort)value;
    }

    private static UObject Load(DefaultFileProvider provider, string reference, string type)
    {
        int suffix = reference.LastIndexOf('.');
        if (!reference.StartsWith("/Game/", StringComparison.Ordinal) || suffix <= 6 || reference.Split('/').Contains(".."))
            throw new InvalidDataException("Invalid package path for an original result animation.");
        return provider.LoadPackage($"{Content}/{reference[6..suffix]}.uasset").GetExports()
            .Single(export => export.ExportType == type);
    }

    internal static string ReadSource(DefaultFileProvider provider, string reference, VideoProfile profile, string work, uint id)
    {
        var actor = Load(provider, reference, "BCS_FamAnimationDataAsset");
        var data = BarLayout.Property(actor, "FamAnimationData") ?? throw new InvalidDataException("Missing result animation data.");
        if ((string?)data["MediaSource"]?["ObjectPath"] is string media)
        {
            var asset = Load(provider, media, "FileMediaSource");
            string? file = (string?)BarLayout.Property(asset, "FilePath");
            if (file == null || !file.StartsWith("./Bacchus/Movie/", StringComparison.Ordinal) ||
                !file.EndsWith(".mp4", StringComparison.OrdinalIgnoreCase) || file.Split('/').Contains("..") ||
                ((long?)data["MediaPlayerOptions"]?["SeekTime"]?["Ticks"] ?? 0L) != 0L)
                throw new InvalidDataException("Unsupported installed result movie.");
            string path = Path.Combine(work, $"result-{id}.mp4");
            File.WriteAllBytes(path, provider.SaveAsset($"{Content}/{file[2..]}"));
            return path;
        }

        string front = (string?)data["FlipbookFront"]?["AssetPathName"]
            ?? throw new InvalidDataException("Missing result front flipbook.");
        string back = (string?)data["FlipbookBack"]?["AssetPathName"]
            ?? throw new InvalidDataException("Missing result back flipbook.");
        return RenderFlipbooks(provider, front, back, profile, work, id);
    }

    private static (string[] Frames, double Fps) ReadFlipbook(DefaultFileProvider provider, string reference)
    {
        var flipbook = Load(provider, reference, "PaperFlipbook");
        var keys = BarLayout.Property(flipbook, "KeyFrames") as JArray
            ?? throw new InvalidDataException("Missing result flipbook frames.");
        // Paper2D uses 15 fps when the asset inherits its frame rate.
        double fps = (double?)BarLayout.Property(flipbook, "FramesPerSecond") ?? 15;
        if (!(fps is >= 1 and <= 60)) throw new InvalidDataException("Invalid result flipbook speed.");
        var frames = new List<string>();
        foreach (var key in keys)
        {
            int run = (int?)key["FrameRun"] ?? 0;
            string sprite = (string?)key["Sprite"]?["ObjectPath"]
                ?? throw new InvalidDataException("Missing result flipbook sprite.");
            if (run < 1 || run > 120 - frames.Count)
                throw new InvalidDataException("Invalid result flipbook duration.");
            frames.AddRange(Enumerable.Repeat(sprite, run));
        }
        if (frames.Count == 0) throw new InvalidDataException("Empty result flipbook.");
        return (frames.ToArray(), fps);
    }

    private static string RenderFlipbooks(DefaultFileProvider provider, string frontRef, string backRef,
                                         VideoProfile profile, string work, uint id)
    {
        var front = ReadFlipbook(provider, frontRef);
        var back = ReadFlipbook(provider, backRef);
        double cycle = front.Frames.Length / front.Fps;
        if (Math.Abs(cycle - back.Frames.Length / back.Fps) > 0.0001)
            throw new InvalidDataException("Result flipbook layers have different loop lengths.");
        int count = checked((int)Math.Round(cycle * 30));
        if (count < 1 || count > 360)
            throw new InvalidDataException("Invalid packed result frame count.");

        string rawPath = Path.Combine(work, $"result-{id}.rgb");
        string path = Path.Combine(work, $"result-{id}.mkv");
        using (var raw = File.Create(rawPath))
        {
            int width = profile.Width, height = profile.Height;
            var rgb = new byte[width * height * 3];
            string? previousFront = null, previousBack = null;
            byte[] foreground = [], background = [];
            for (int frame = 0; frame < count; ++frame)
            {
                string currentFront = front.Frames[(int)(frame * front.Fps / 30) % front.Frames.Length];
                string currentBack = back.Frames[(int)(frame * back.Fps / 30) % back.Frames.Length];
                if (currentFront != previousFront)
                    foreground = ReadSprite(provider, currentFront, width, height);
                if (currentBack != previousBack)
                    background = ReadSprite(provider, currentBack, width, height);

                if (currentFront != previousFront || currentBack != previousBack)
                {
                    for (int i = 0, j = 0; i < foreground.Length; i += 4, j += 3)
                    {
                        // Both installed frames use the Paper2D opacity-mask material.
                        var visible = foreground[i + 3] >= 85 ? foreground : background;
                        if (visible[i + 3] >= 85)
                        {
                            rgb[j] = visible[i];
                            rgb[j + 1] = visible[i + 1];
                            rgb[j + 2] = visible[i + 2];
                        }
                        else
                        {
                            rgb[j] = 0;
                            rgb[j + 1] = 255;
                            rgb[j + 2] = 0;
                        }
                    }
                    previousFront = currentFront;
                    previousBack = currentBack;
                }
                raw.Write(rgb);
            }
        }
        MediaTool.Ffmpeg("-f", "rawvideo", "-pixel_format", "rgb24", "-video_size",
            FormattableString.Invariant($"{profile.Width}x{profile.Height}"), "-framerate", "30",
            "-i", rawPath, "-c:v", "ffv1", path);
        File.Delete(rawPath);
        Console.WriteLine($"Imported two-layer result {id} ({front.Fps.ToString("G", CultureInfo.InvariantCulture)} fps).");
        return path;
    }

    private static byte[] ReadSprite(DefaultFileProvider provider, string reference, int width, int height)
    {
        var sprite = Load(provider, reference, "PaperSprite");
        var texture = sprite.GetOrDefault<CUE4Parse.UE4.Objects.UObject.FPackageIndex>("BakedSourceTexture")?.Load<UTexture2D>()
            ?? throw new InvalidDataException("Missing result sprite texture.");
        var decoded = TextureDecoder.Decode(texture, new ExportOptions(), CancellationToken.None);
        if (decoded is null || decoded.PixelFormat != EPixelFormat.PF_R8G8B8A8 ||
            decoded.Width <= 0 || decoded.Height <= 0 || decoded.Data.LongLength != (long)decoded.Width * decoded.Height * 4 ||
            Math.Abs((double)decoded.Width / decoded.Height - (double)width / height) > 0.01)
            throw new InvalidDataException("Invalid result sprite canvas.");
        using var image = Image.LoadPixelData<Rgba32>(decoded.Data, decoded.Width, decoded.Height);
        image.Mutate(op => op.Resize(width, height));
        var pixels = new byte[width * height * 4];
        image.CopyPixelDataTo(pixels);
        return pixels;
    }

    public static void Verify(Stream pak, PakIndex index)
    {
        var entry = index.Entries.SingleOrDefault(item => item.Kind == AssetKind.ResultAnimation);
        if (entry == null) return;
        if (entry.Id != 0 || entry.Param0 != 0 || entry.Param1 != 0 || entry.Size < 8)
            throw new InvalidDataException("Invalid result animation entry.");
        pak.Position = checked((long)entry.Offset);
        using var reader = new BinaryReader(pak, System.Text.Encoding.UTF8, leaveOpen: true);
        if (!reader.ReadBytes(4).AsSpan().SequenceEqual("RRS1"u8))
            throw new InvalidDataException("Invalid result animation header.");
        uint count = reader.ReadUInt32();
        if (count is < 1 or > RowLimit || entry.Size != 8 + count * RowBytes)
            throw new InvalidDataException("Invalid result animation table length.");
        var clips = index.Cues.Where(cue => cue.ReelId == 0 && (cue.Flags & 1) != 0)
            .Select(cue => cue.ClipId).ToHashSet();
        for (int i = 0; i < count; ++i)
        {
            byte strong = reader.ReadByte(), level = reader.ReadByte(), tenth = reader.ReadByte();
            if (strong > 1 || level is < 1 or > 5 || tenth > 2 || reader.ReadByte() != 0)
                throw new InvalidDataException("Invalid result animation selector.");
            ushort min = reader.ReadUInt16(), max = reader.ReadUInt16();
            uint clip = reader.ReadUInt32();
            if (min > max || !clips.Contains(clip))
                throw new InvalidDataException("Invalid result animation range or cue.");
        }
    }
}

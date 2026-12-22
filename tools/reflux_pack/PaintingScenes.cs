using System.Globalization;
using CUE4Parse.FileProvider;
using Newtonsoft.Json.Linq;

namespace RefluxPack;

internal static class PaintingScenes
{
    internal const uint Reel = 6;
    private const uint Music = 0x50010;
    private const string Content = "PUKEY_GODDESS_SHOT_TRICK/Content";
    private const string Root = Content + "/Bacchus";
    private const string TextTable = "DA_LocalizeTextData_Past";
    private static readonly string[] Places = ["FamRoom", "Toilet", "Bar"];
    private const int MaxLines = 48;
    private const int HeaderSize = 8;
    private sealed record Line(string Key, ushort Y);

    internal static List<PackAsset> Import(DefaultFileProvider provider, string work, out List<SourceClip> movies)
    {
        movies = [];
        try
        {
            var clips = new List<SourceClip>();
            var lines = new List<Line>();
            byte[] counts = new byte[Places.Length];
            for (int i = 0; i < Places.Length; ++i)
            {
                var (clip, dialogue) = ReadScene(provider, work, Places[i], (uint)i + 1);
                clips.Add(clip);
                counts[i] = checked((byte)dialogue.Count);
                lines.AddRange(dialogue);
            }
            if (lines.Count > MaxLines) throw new InvalidDataException("Too many painting captions");
            var assets = ReadCaptions(provider, work, lines);
            string music = OriginalAudio.DecodePcm(provider, "BGM", "bgm160", work, 2);
            assets.Add(new PackAsset(AssetKind.AudioPcm, Music, "painting_music.pcm", 48000, 2, music));
            string path = Path.Combine(work, "painting-scenes.bin");
            using (var data = new BinaryWriter(File.Create(path)))
            {
                data.Write("PNT1"u8);
                data.Write(counts);
                data.Write((byte)0);
                foreach (var row in lines) data.Write(row.Y);
            }
            assets.Add(new PackAsset(AssetKind.PaintingScenes, 0, "painting-scenes.bin", 0, 0, path));
            movies = clips;
            Console.WriteLine($"Imported {movies.Count} painting movies and {lines.Count} authored captions.");
            return assets;
        }
        catch (Exception ex) when (OriginalAudio.ReadFailure(ex) || ex is ArgumentException or
                                   InvalidOperationException or OverflowException)
        {
            Console.Error.WriteLine($"Warning: Original painting sequences: {ex.GetBaseException().Message.Split('\n', 2)[0]}");
            return [];
        }
    }

    internal static string[] DialogueKeys(DefaultFileProvider provider) =>
        Places.SelectMany(place => ReadScript(provider, place).Lines.Select(line => line.Key)).ToArray();

    private static (string Movie, List<Line> Lines) ReadScript(DefaultFileProvider provider, string place)
    {
        string script = $"/Game/Bacchus/EventScript/Search/Painting/CS_Search_Painting_{place}";
        var objects = provider.LoadPackage(Content + "/" + script[6..] + ".uasset").GetExports()
            .Select(JObject.FromObject).ToArray();
        var root = objects.Single(x => (string?)x["Name"] == Path.GetFileName(script));
        var commands = root["Properties"]?["Commands"] as JArray
            ?? throw new InvalidDataException("Missing painting script commands.");
        string? movie = null;
        ushort y = 0;
        var lines = new List<Line>();
        foreach (var reference in commands)
        {
            string? path = (string?)reference["ObjectPath"];
            if (path == null || !path.StartsWith(script + ".", StringComparison.Ordinal) ||
                !int.TryParse(path.AsSpan(script.Length + 1), CultureInfo.InvariantCulture, out int index) ||
                index < 0 || index >= objects.Length)
                throw new InvalidDataException("Invalid painting command link.");
            var command = objects[index];
            var props = command["Properties"] as JObject;
            switch ((string?)command["Type"])
            {
                case "BCS_ChobiCommand_PlayMovie":
                    if (movie is not null) throw new InvalidDataException("Multiple painting sources.");
                    movie = (string?)props?["Movie"]?["Path"]?["AssetPathName"];
                    break;
                case "BCS_ChobiCommand_SetComicDialoguePosition":
                    if ((float?)props?["Position"]?["X"] != 50 || (float?)props?["Position"]?["Y"] is not (>= 20 and <= 80))
                        throw new InvalidDataException("Unsupported painting caption anchor.");
                    y = checked((ushort)MathF.Round((float)props!["Position"]!["Y"]! * 10));
                    break;
                case "BCS_ChobiCommand_DialogueNoVoice":
                    if (y == 0 || (string?)props?["Text"]?["TableId"] != TextTable ||
                        (string?)props?["Text"]?["Key"] is not { Length: > 0 } key)
                        throw new InvalidDataException("Missing painting caption metadata.");
                    lines.Add(new Line(key, y));
                    break;
            }
        }
        if (movie is null || lines.Count == 0) throw new InvalidDataException("Incomplete painting scene.");
        return (movie, lines);
    }

    private static (SourceClip, List<Line>) ReadScene(DefaultFileProvider provider, string work, string place, uint clip)
    {
        var (movie, lines) = ReadScript(provider, place);
        var animated = provider.LoadPackage(GameAsset(movie)).GetExports()
            .Single(a => a.ExportType == "BCS_FamAnimationDataAsset");
        var data = BarLayout.Property(animated, "FamAnimationData") as JObject;
        if ((string?)data?["MediaPlayerOptions"]?["Loop"] != "EMediaPlayerOptionBooleanOverride::Enabled")
            throw new InvalidDataException("Unexpected painting playback mode.");
        var media = provider.LoadPackage(GameAsset((string?)data?["MediaSource"]?["ObjectPath"])).GetExports()
            .Single(a => a.ExportType == "FileMediaSource");
        string? file = (string?)BarLayout.Property(media, "FilePath");
        if (file is null || !file.StartsWith("./Bacchus/Movie/Event/", StringComparison.Ordinal) ||
            !file.EndsWith(".mp4", StringComparison.OrdinalIgnoreCase) || file.Split('/').Contains(".."))
            throw new InvalidDataException("Unsupported painting file media source.");
        string local = Path.Combine(work, $"painting-{clip}.mp4");
        File.WriteAllBytes(local, provider.SaveAsset($"{Content}/{file[2..]}"));
        return (new SourceClip(Reel, clip, local, true), lines);
    }

    private static string GameAsset(string? reference)
    {
        int suffix = reference?.LastIndexOf('.') ?? -1;
        if (reference is null || !reference.StartsWith("/Game/", StringComparison.Ordinal) ||
            suffix <= 6 || reference.Split('/').Contains(".."))
            throw new InvalidDataException("Invalid installed painting media link.");
        return $"{Content}/{reference[6..suffix]}.uasset";
    }

    private static List<PackAsset> ReadCaptions(DefaultFileProvider provider, string work, List<Line> lines)
    {
        var table = provider.LoadPackage($"{Root}/Text/{TextTable}.uasset").GetExports().Single(a => a.Name == TextTable);
        var languages = (BarLayout.Property(table, "Languages") as JArray)?.Values<string>().ToArray()
            ?? throw new InvalidDataException("Missing painting languages.");
        var rows = BarLayout.Property(table, "LocalizeTexts") as JArray
            ?? throw new InvalidDataException("Missing painting text table.");
        var keys = lines.Select(line => line.Key).ToHashSet(StringComparer.Ordinal);
        var data = rows.Where(row => (string?)row["Key"] is { } key && keys.Contains(key))
            .ToDictionary(row => (string)row["Key"]!, row => row["Texts"] as JArray, StringComparer.Ordinal);
        if (data.Count != keys.Count || data.Values.Any(row => row?.Count != languages.Length))
            throw new InvalidDataException("Incomplete painting text.");
        var assets = new List<PackAsset>();
        for (int i = 0; i < languages.Length; i++)
        {
            string language = languages[i] ?? throw new InvalidDataException("Missing painting language tag.");
            if (!ReactionSubtitles.IsLanguage(language)) throw new InvalidDataException("Invalid painting language.");
            try
            {
                var captions = lines.Select(line => (string?)data[line.Key]?[i]
                    ?? throw new InvalidDataException("Missing painting caption.")).ToArray();
                assets.Add(BarDialogue.Render(work, language, (uint)i + 1, captions, AssetKind.PaintingText));
            }
            catch (Exception ex) when (OriginalAudio.ReadFailure(ex))
            {
                Console.Error.WriteLine($"Warning: Painting captions {language}: {ex.GetBaseException().Message.Split('\n', 2)[0]}");
            }
        }
        if (!assets.Any(asset => asset.Name == "en")) throw new InvalidDataException("Missing English painting captions.");
        return assets;
    }

    internal static void Verify(Stream pak, PakIndex index)
    {
        var entry = index.Entries.SingleOrDefault(e => e.Kind == AssetKind.PaintingScenes);
        var texts = index.Entries.Where(e => e.Kind == AssetKind.PaintingText).ToArray();
        if (entry == null && texts.Length == 0) return;
        if (entry == null || entry.Id != 0 || entry.Param0 != 0 || entry.Param1 != 0 || entry.Size < HeaderSize ||
            !texts.Any(e => e.Name == "en") ||
            !index.Entries.Any(e => e.Kind == AssetKind.AudioPcm && e.Id == Music && e.Param0 == 48000 && e.Param1 == 2))
            throw new InvalidDataException("Missing painting scene assets.");
        pak.Position = checked((long)entry.Offset);
        using var reader = new BinaryReader(pak, System.Text.Encoding.UTF8, leaveOpen: true);
        if (!reader.ReadBytes(4).AsSpan().SequenceEqual("PNT1"u8))
            throw new InvalidDataException("Invalid painting scene header.");
        int total = 0;
        for (uint clip = 1; clip <= Places.Length; ++clip)
        {
            int length = reader.ReadByte();
            if (length == 0 || !index.Cues.Any(cue => cue.ReelId == Reel && cue.ClipId == clip && (cue.Flags & 1) != 0))
                throw new InvalidDataException("Invalid painting scene clip.");
            total += length;
        }
        if (reader.ReadByte() != 0 || total > MaxLines || entry.Size != (ulong)(HeaderSize + 2 * total))
            throw new InvalidDataException("Invalid painting caption count.");
        for (int i = 0; i < total; ++i)
            if (reader.ReadUInt16() is < 200 or > 800) throw new InvalidDataException("Invalid painting caption position.");
        foreach (var text in texts) BarDialogue.VerifyCaptionAsset(pak, text, total);
    }
}

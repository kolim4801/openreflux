using System.Globalization;
using System.Text;
using CUE4Parse.FileProvider;
using Newtonsoft.Json.Linq;

namespace RefluxPack;

internal static class FirstVictory
{
    internal const uint FirstClip = 40, LastClip = 47;
    internal const uint FirstVoice = 145, LastVoice = 152;
    internal const uint Stem = 0x5_0000, Sting = 54;
    private const int Lines = 8, MaxPages = 16;
    private const uint VoiceBase = ReactionDialogue.AudioBase;
    private const string Root = "PUKEY_GODDESS_SHOT_TRICK/Content/Bacchus";
    private const string Script = "CS_EVENT_010_00", Table = "DA_LocalizeTextData_Event";
    private readonly record struct Page(uint Clip, byte Line, bool Automatic, ushort Ticks);

    internal static List<PackAsset> Import(DefaultFileProvider provider, VideoProfile profile, string work,
                                          out List<SourceClip> clips)
    {
        clips = [];
        try
        {
            var exports = provider.LoadPackage($"{Root}/EventScript/Event/EVENT_010/{Script}.uasset")
                .GetExports().ToArray();
            var sequence = exports.Single(export => export.Name == Script);
            var order = BarLayout.Property(sequence, "Commands") as JArray
                ?? throw new InvalidDataException("Missing the installed first-victory presentation.");
            var pages = new List<Page>();
            var sources = new Dictionary<string, SourceClip>(StringComparer.Ordinal);
            var keys = new List<string>();
            uint clip = 0;
            ushort pendingWait = 0;
            int duelPages = 0;
            int summaryWait = 0, searchWait = 0;
            int searchFade = 30;
            foreach (var reference in order)
            {
                string address = (string?)reference["ObjectPath"] ?? "";
                int suffix = address.LastIndexOf('.');
                if (suffix < 0 || !int.TryParse(address.AsSpan(suffix + 1), NumberStyles.None,
                    CultureInfo.InvariantCulture, out int index) || index >= exports.Length)
                    throw new InvalidDataException("Invalid first-victory presentation entry.");
                var command = exports[index];
                switch (command.ExportType)
                {
                    case "BCS_ChobiCommand_PlayFamAnim":
                        string path = (string?)BarLayout.Property(command, "Anim")?["Path"]?["AssetPathName"]
                            ?? throw new InvalidDataException("Missing first-victory animation reference.");
                        if (path.Contains("/Idle/Standby/", StringComparison.Ordinal))
                        {
                            clip = 1;
                            break;
                        }
                        if (!sources.TryGetValue(path, out var item))
                        {
                            uint id = FirstClip + checked((uint)sources.Count);
                            if (id > LastClip) throw new InvalidDataException("Too many first-victory visual cues.");
                            item = new SourceClip(VictoryAnimation.Reel, id,
                                ResultAnimation.ReadSource(provider, path, profile, work, 500 + id),
                                Loop: path.Contains("/Anim/Idle/", StringComparison.Ordinal));
                            sources.Add(path, item);
                        }
                        clip = item.ClipId;
                        break;
                    case "CBS_Command_Wait":
                        double seconds = BarLayout.Property(command, "Seconds")?.Value<double>() ?? 0;
                        if (!(seconds is >= 0 and <= 3)) throw new InvalidDataException("Invalid first-victory wait.");
                        var ticks = checked((ushort)Math.Round(seconds * 60));
                        if (keys.Count == Lines - 1)
                        {
                            if (duelPages == 0) summaryWait += ticks;
                            else searchWait += ticks;
                            break;
                        }
                        pendingWait = ticks;
                        if (clip is >= FirstClip and <= LastClip && keys.Count == 3)
                        {
                            pages.Add(new Page(clip, 0, true, pendingWait));
                            pendingWait = 0;
                        }
                        break;
                    case "BCS_ChobiCommand_FadeIn" when duelPages != 0:
                        if (BarLayout.Property(command, "Duration")?.Value<double>() is double duration)
                        {
                            if (!(duration is >= 0 and <= 4))
                                throw new InvalidDataException("Invalid first-victory search fade.");
                            searchFade = checked((int)Math.Round(duration * 60));
                        }
                        break;
                    case "BCS_ChobiCommand_ShowLevelUp":
                        duelPages = pages.Count;
                        clip = 0;
                        pendingWait = 0;
                        break;
                    case "BCS_ChobiCommand_Dialogue":
                        var text = BarLayout.Property(command, "Text");
                        if ((string?)text?["TableId"] != Table || (string?)text?["Key"] is not string key) break;
                        if (!key.StartsWith("EVE_010_", StringComparison.Ordinal) || keys.Contains(key))
                            throw new InvalidDataException("Unexpected first-victory dialogue key.");
                        keys.Add(key);
                        bool auto = BarLayout.Property(command, "Auto")?.Value<bool>() ?? false;
                        pages.Add(new Page(clip, checked((byte)keys.Count), auto,
                            clip == 0 ? (ushort)0 : pendingWait));
                        pendingWait = 0;
                        break;
                }
            }

            if (keys.Count != Lines || pages.Count != duelPages + 1 || duelPages is < 1 or >= MaxPages ||
                summaryWait > 180 || searchWait > 180 ||
                pages.Take(duelPages).Any(page => page.Clip == 0) || pages[^1] is not { Clip: 0, Automatic: true })
                throw new InvalidDataException("Unexpected installed first-victory dialogue sequence.");

            Directory.CreateDirectory(work);
            var assets = new List<PackAsset> { WriteText(provider, work, keys) };
            for (int i = 0; i < keys.Count; ++i)
            {
                uint id = VoiceBase + FirstVoice + (uint)i;
                string path = OriginalAudio.DecodePcm(provider, "Voice", keys[i], work, 2);
                assets.Add(new PackAsset(AssetKind.AudioPcm, id, $"first-win-voice-{i + 1}.pcm", 48000, 2, path));
                if (i == keys.Count - 1)
                {
                    long ticks = Math.Max(60, (new FileInfo(path).Length + 3199) / 3200);
                    pages[^1] = pages[^1] with { Ticks = checked((ushort)ticks) };
                }
            }

            foreach (var (group, assetName, id) in new[] { ("BGM", "bgm130", Stem), ("ME", "me002", Sting) })
            {
                try
                {
                    string path = OriginalAudio.DecodePcm(provider, group, assetName, work, 2);
                    assets.Add(new PackAsset(AssetKind.AudioPcm, id, $"first-win-{assetName}.pcm", 48000, 2, path));
                }
                catch (Exception ex) when (OriginalAudio.ReadFailure(ex))
                {
                    Console.Error.WriteLine($"Warning: First victory music {assetName}: {ex.GetBaseException().Message.Split('\n', 2)[0]}");
                }
            }
            string metadata = Path.Combine(work, "first-win.bin");
            using var output = new BinaryWriter(File.Create(metadata));
            output.Write("FVS2"u8);
            output.Write(checked((byte)pages.Count));
            output.Write(checked((byte)duelPages));
            output.Write((byte)((assets.Any(a => a.Id == Stem && a.Kind == AssetKind.AudioPcm) ? 1 : 0) |
                               (assets.Any(a => a.Id == Sting && a.Kind == AssetKind.AudioPcm) ? 2 : 0)));
            output.Write((byte)0);
            foreach (var page in pages)
            {
                output.Write(page.Clip);
                output.Write(page.Line);
                output.Write((byte)(page.Automatic ? 1 : 0));
                output.Write(page.Ticks);
            }
            output.Write(checked((byte)summaryWait));
            output.Write(checked((byte)searchWait));
            output.Write(checked((byte)searchFade));
            assets.Add(new PackAsset(AssetKind.FirstVictory, 0, "first-win.bin", 0, 0, metadata));
            clips.AddRange(sources.Values);
            Console.WriteLine($"Imported {keys.Count} first-victory lines, {duelPages} duel pages and {clips.Count} local clips.");
            return assets;
        }
        catch (Exception ex) when (OriginalAudio.ReadFailure(ex) || ex is ArgumentException or OverflowException)
        {
            Console.Error.WriteLine($"Warning: First victory scene: {ex.GetBaseException().Message.Split('\n', 2)[0]}");
            return [];
        }
    }

    private static PackAsset WriteText(DefaultFileProvider provider, string work, IReadOnlyList<string> keys)
    {
        var table = provider.LoadPackage($"{Root}/Text/{Table}.uasset").GetExports().Single(e => e.Name == Table);
        var languages = (BarLayout.Property(table, "Languages") as JArray)?.Values<string>().ToArray()
            ?? throw new InvalidDataException("Missing first-victory languages.");
        var rows = BarLayout.Property(table, "LocalizeTexts") as JArray
            ?? throw new InvalidDataException("Missing first-victory captions.");
        var text = rows.OfType<JObject>().Where(row => (string?)row["Key"] is string key && keys.Contains(key))
            .ToDictionary(row => (string)row["Key"]!, row => (JArray?)row["Texts"], StringComparer.Ordinal);
        if (languages.Length is < 1 or > 32 || !languages.Contains("en") || text.Count != keys.Count ||
            languages.Any(language => language is null || !ReactionSubtitles.IsLanguage(language)) ||
            languages.Distinct(StringComparer.Ordinal).Count() != languages.Length ||
            text.Values.Any(values => values?.Count != languages.Length))
            throw new InvalidDataException("Invalid installed first-victory locale table.");

        var locales = new List<(string Language, string Path)>();
        for (int i = 0; i < languages.Length; ++i)
        {
            string language = languages[i]!;
            var captions = keys.Select(key => (string?)text[key]?[i]
                ?? throw new InvalidDataException("Missing installed first-victory caption.")).ToArray();
            var asset = BarDialogue.Render(work, language, (uint)i, captions, AssetKind.FirstVictoryText);
            locales.Add((language, asset.Path));
        }

        string path = Path.Combine(work, "first-win-text.bin");
        using var output = new BinaryWriter(File.Create(path));
        output.Write("FVT1"u8);
        output.Write(checked((ushort)locales.Count));
        output.Write((ushort)0);
        uint offset = checked((uint)(8 + locales.Count * 16));
        foreach (var locale in locales)
        {
            byte[] name = new byte[8];
            Encoding.ASCII.GetBytes(locale.Language, name);
            output.Write(name);
            output.Write(offset);
            uint size = checked((uint)new FileInfo(locale.Path).Length);
            output.Write(size);
            offset = checked(offset + size);
        }
        foreach (var locale in locales)
        {
            using var data = File.OpenRead(locale.Path);
            data.CopyTo(output.BaseStream);
        }
        return new PackAsset(AssetKind.FirstVictoryText, 0, "first-win-text.bin", 896, 112, path);
    }

    internal static void Verify(Stream pak, PakIndex index)
    {
        var script = index.Entries.SingleOrDefault(e => e.Kind == AssetKind.FirstVictory);
        var text = index.Entries.SingleOrDefault(e => e.Kind == AssetKind.FirstVictoryText);
        if (script is null && text is null) return;
        if (script is null || text is null || script.Id != 0 || script.Param0 != 0 || script.Param1 != 0 ||
            script.Size < 8 || text.Id != 0 || text.Param0 != 896 || text.Param1 != 112 || text.Size < 24)
            throw new InvalidDataException("Invalid first-victory asset dimensions.");
        using var reader = new BinaryReader(pak, Encoding.ASCII, leaveOpen: true);
        pak.Position = checked((long)script.Offset);
        var signature = reader.ReadBytes(4).AsSpan();
        bool hasTransition = signature.SequenceEqual("FVS2"u8);
        if (!hasTransition && !signature.SequenceEqual("FVS1"u8))
            throw new InvalidDataException("Invalid first-victory timeline.");
        byte pages = reader.ReadByte(), duel = reader.ReadByte(), audio = reader.ReadByte();
        if (pages is < 2 or > MaxPages || duel != pages - 1 || (audio & ~3) != 0 || reader.ReadByte() != 0 ||
            script.Size != 8u + 8u * pages + (hasTransition ? 3u : 0u))
            throw new InvalidDataException("Invalid first-victory page count.");
        var ids = index.Cues.Where(cue => cue.ReelId == VictoryAnimation.Reel).Select(cue => cue.ClipId).ToHashSet();
        byte nextLine = 1;
        for (int i = 0; i < pages; ++i)
        {
            uint clip = reader.ReadUInt32();
            byte line = reader.ReadByte(), automatic = reader.ReadByte();
            ushort ticks = reader.ReadUInt16();
            if ((i < duel ? !ids.Contains(clip) : clip != 0 || automatic != 1) || automatic > 1 ||
                (automatic == 1 && ticks == 0) || (line == 0 && automatic == 0) ||
                (line != 0 && line != nextLine++))
                throw new InvalidDataException("Invalid first-victory timeline page.");
        }
        if (hasTransition && (reader.ReadByte() > 180 || reader.ReadByte() > 180 || reader.ReadByte() > 240))
            throw new InvalidDataException("Invalid first-victory transition timing.");
        bool Audio(uint id) => index.Entries.Any(e => e.Kind == AssetKind.AudioPcm && e.Id == id &&
            e.Param0 == 48000 && e.Param1 == 2 && e.Size % 4 == 0);
        if (nextLine != Lines + 1 || Enumerable.Range(0, Lines).Any(i => !Audio(VoiceBase + FirstVoice + (uint)i)) ||
            ((audio & 1) != 0 && !Audio(Stem)) || ((audio & 2) != 0 && !Audio(Sting)))
            throw new InvalidDataException("Missing first-victory voice or music.");
        pak.Position = checked((long)text.Offset);
        if (!reader.ReadBytes(4).AsSpan().SequenceEqual("FVT1"u8))
            throw new InvalidDataException("Invalid first-victory caption bank.");
        ushort count = reader.ReadUInt16();
        uint offset = 8u + 16u * count;
        if (count is < 1 or > 32 || reader.ReadUInt16() != 0 || offset >= text.Size)
            throw new InvalidDataException("Invalid first-victory locale count.");
        var languages = new HashSet<string>(StringComparer.Ordinal);
        for (int i = 0; i < count; ++i)
        {
            string language = Encoding.ASCII.GetString(reader.ReadBytes(8)).TrimEnd('\0');
            uint start = reader.ReadUInt32(), length = reader.ReadUInt32();
            if (!ReactionSubtitles.IsLanguage(language) || !languages.Add(language) || start != offset ||
                length < 48 || (ulong)start + length > text.Size)
                throw new InvalidDataException("Invalid first-victory caption locale.");
            long next = pak.Position;
            pak.Position = checked((long)(text.Offset + start));
            if (!reader.ReadBytes(4).AsSpan().SequenceEqual("BDT1"u8) || reader.ReadUInt16() != Lines ||
                reader.ReadUInt16() != 0 || reader.ReadUInt32() != 0)
                throw new InvalidDataException("Invalid first-victory captions.");
            uint previous = 0;
            for (int row = 0; row < Lines; ++row)
            {
                uint end = reader.ReadUInt32();
                if (end <= previous || end > length - 44)
                    throw new InvalidDataException("Invalid first-victory caption row range.");
                previous = end;
            }
            if (previous != length - 44) throw new InvalidDataException("Incomplete first-victory caption rows.");
            pak.Position = next;
            offset = checked(start + length);
        }
        if (offset != text.Size || !languages.Contains("en"))
            throw new InvalidDataException("Incomplete first-victory locale bank.");
    }
}

using System.Text;
using CUE4Parse.FileProvider;
using CUE4Parse.UE4.Assets.Exports.Texture;
using CUE4Parse_Conversion.Options;
using CUE4Parse_Conversion.Textures;
using Newtonsoft.Json.Linq;
using SixLabors.ImageSharp;
using SixLabors.ImageSharp.PixelFormats;
using SixLabors.ImageSharp.Processing;

namespace RefluxPack;

internal static class EndingAssets
{
    internal const uint ExtrasReel = 7u, BgmBase = 0x6_0000u;
    internal static readonly (string Name, uint Id)[] BgmTracks =
        [("bgm160", 1u), ("bgm170", 2u), ("bgm180", 3u), ("bgm190", 4u), ("bgm200", 5u), ("bgm210", 6u)];
    private const string Content = "PUKEY_GODDESS_SHOT_TRICK/Content";
    private const string Root = Content + "/Bacchus";

    internal static List<SourceClip> ExtractExtraClips(DefaultFileProvider provider, VideoProfile profile, string work)
    {
        (uint Id, string Path, bool Loop)[] sources = [(114, "Movie/Event/T_EVENT_030_030.mp4", false),
            (115, "Movie/Event/T_EVENT_010_090.mp4", false), (501, "Movie/Player/T_PLAYER_LIGHTER_A.mp4", false),
            (502, "Movie/Player/T_PLAYER_ICEPICK_A.mp4", false), (509, "Movie/Player/T_PLAYER_TWOHAND_A.mp4", false),
            (510, "Movie/Fam/T_FAM_PUKE_A_04.mp4", false), (511, "Movie/Fam/T_FAM_PUKE_A_06.mp4", false),
            (512, "Movie/Fam/T_FAM_WIN_A_TYPEB.mp4", true), (513, "Movie/Logo/T_PRERENDER_OP_EN.mp4", false),
            (514, "Movie/Fam/T_FAM_CHEERS_A_TYPEC_01.mp4", false),
            (515, "Movie/Fam/T_FAM_CHEERS_A_TYPEC_02.mp4", false),
            (516, "Movie/Fam/T_FAM_SUGGEST_A_TYPEA.mp4", false),
            (517, "Movie/Fam/T_FAM_SUGGEST_A_TYPEB.mp4", false),
            (518, "Movie/Fam/T_FAM_SUGGEST_A_TYPEC.mp4", false),
            (519, "Movie/Fam/T_FAM_STANDBY_A_TYPEC_05.mp4", true),
            (520, "Movie/Fam/T_FAM_YES_A_TYPEA.mp4", false),
            (521, "Movie/Fam/T_FAM_YES_A_TYPEB.mp4", false),
            (522, "Movie/Fam/T_FAM_YES_A_TYPEC.mp4", false),
            (523, "Movie/Fam/T_FAM_STANDBY_A_TYPEC_06.mp4", false),
            (525, "Movie/Fam/STANDBY_A_TYPEA_20261014/T_FAM_STANDBY_A_TYPEA_04/T_FAM_STANDBY_A_TYPEA_04.mp4", true),
            (526, "Movie/Fam/T_FAM_RESULT_A_TYPEB_02.mp4", false),
            (527, "Movie/Fam/T_FAM_RESULT_A_TYPEC.mp4", false)];
        Directory.CreateDirectory(work);
        var clips = new List<SourceClip>();
        foreach (var (id, source, loop) in sources)
        {
            try
            {
                string path = Path.Combine(work, $"ending-extra-{id}.mp4");
                File.WriteAllBytes(path, provider.SaveAsset($"{Root}/{source}"));
                clips.Add(new SourceClip(ExtrasReel, id, path, loop));
            }
            catch (Exception ex) when (ex is KeyNotFoundException || OriginalAudio.ReadFailure(ex))
            { Console.Error.WriteLine($"Warning: ending clip {source}: {ex.Message}"); }
        }
        const string win = "/Game/Bacchus/Gameplay/Character/Fam/Anim/Win/DA_FamAnim_Win_00.DA_FamAnim_Win_00";
        try
        {
            clips.Add(new SourceClip(ExtrasReel, 524,
                ResultAnimation.ReadSource(provider, win, profile, work, 524), Loop: false));
        }
        catch (Exception ex) when (ex is KeyNotFoundException || OriginalAudio.ReadFailure(ex))
        { Console.Error.WriteLine($"Warning: ending clip {win}: {ex.Message}"); }
        return clips;
    }

    internal static byte[] DecodePanel(DefaultFileProvider provider, string assetRef, out ushort w, out ushort h)
    {
        int suffix = assetRef.LastIndexOf('.');
        if (!assetRef.StartsWith("/Game/", StringComparison.Ordinal) || assetRef.Split('/').Contains(".."))
            throw new InvalidDataException("Invalid ending panel reference.");
        string name = suffix > 6 ? assetRef[6..suffix] : assetRef[6..];
        var texture = provider.LoadPackage($"{Content}/{name}.uasset").GetExports().OfType<UTexture2D>().Single();
        var decoded = TextureDecoder.Decode(texture, new ExportOptions(), CancellationToken.None);
        if (decoded == null || decoded.Width <= 0 || decoded.Height <= 0 ||
            decoded.Data.LongLength != (long)decoded.Width * decoded.Height * 4 ||
            decoded.PixelFormat is not (EPixelFormat.PF_R8G8B8A8 or EPixelFormat.PF_B8G8R8A8))
            throw new InvalidDataException("Invalid ending panel texture.");
        byte[] rgba = (byte[])decoded.Data.Clone();
        if (decoded.PixelFormat == EPixelFormat.PF_B8G8R8A8)
            for (int i = 0; i < rgba.Length; i += 4) (rgba[i], rgba[i + 2]) = (rgba[i + 2], rgba[i]);
        double scale = Math.Min(1, Math.Min(1024.0 / decoded.Width, 576.0 / decoded.Height));
        int width = Math.Max(1, (int)Math.Round(decoded.Width * scale));
        int height = Math.Max(1, (int)Math.Round(decoded.Height * scale));
        using var image = Image.LoadPixelData<Rgba32>(rgba, decoded.Width, decoded.Height);
        if (width != decoded.Width || height != decoded.Height)
            image.Mutate(op => op.Resize(new ResizeOptions { Size = new Size(width, height), Mode = ResizeMode.Stretch,
                Sampler = KnownResamplers.Triangle, PremultiplyAlpha = true }));
        rgba = new byte[checked(width * height * 4)];
        image.CopyPixelDataTo(rgba);
        w = (ushort)width; h = (ushort)height;
        return Etc2Encoder.Encode(rgba, width, height);
    }

    internal static PackAsset WritePanels(string work, List<(ushort W, ushort H, byte[] Data)> panels)
    {
        Directory.CreateDirectory(work);
        string path = Path.Combine(work, "ending-panels.bin");
        using var writer = new BinaryWriter(File.Create(path));
        writer.Write("ENP1"u8); writer.Write(checked((uint)panels.Count));
        uint offset = checked((uint)(8 + panels.Count * 16));
        for (int i = 0; i < panels.Count; i++)
        {
            var panel = panels[i];
            if (panel.W == 0 || panel.H == 0 || panel.Data.Length != ((panel.W + 3) / 4) * ((panel.H + 3) / 4) * 16)
                throw new InvalidDataException("Invalid ending panel.");
            writer.Write(checked((ushort)(i + 1))); writer.Write(panel.W); writer.Write(panel.H); writer.Write((ushort)0);
            writer.Write(offset); writer.Write(checked((uint)panel.Data.Length));
            offset = checked(offset + (uint)panel.Data.Length);
        }
        foreach (var panel in panels) writer.Write(panel.Data);
        return new PackAsset(AssetKind.EndingPanels, 0, "ending-panels.bin", 0, (uint)panels.Count, path);
    }

    internal static PackAsset WriteText(DefaultFileProvider provider, string work, List<(string Table, string Key)> lines)
    {
        var tables = new Dictionary<string, (string?[] Languages, Dictionary<string, JArray?> Rows)>(StringComparer.Ordinal);
        foreach (string name in lines.Select(line => line.Table).Append("DA_LocalizeTextData_EndingCall").Distinct())
        {
            var table = provider.LoadPackage($"{Root}/Text/{name}.uasset").GetExports().Single(e => e.Name == name);
            var languages = (BarLayout.Property(table, "Languages") as JArray)?.Values<string>().ToArray()
                ?? throw new InvalidDataException($"Missing languages in {name}.");
            var rows = BarLayout.Property(table, "LocalizeTexts") as JArray
                ?? throw new InvalidDataException($"Missing text in {name}.");
            tables.Add(name, (languages, rows.OfType<JObject>().Where(row => (string?)row["Key"] != null)
                .ToDictionary(row => (string)row["Key"]!, row => (JArray?)row["Texts"], StringComparer.Ordinal)));
        }
        var locales = new List<(string Language, string Path)>();
        var languagesToRender = tables["DA_LocalizeTextData_EndingCall"].Languages
            .Where(s => s != null && s.Length <= 8 && ReactionSubtitles.IsLanguage(s)).Select(s => s!).Distinct().ToArray();
        if (!languagesToRender.Contains("en") || !languagesToRender.Contains("de"))
            throw new InvalidDataException("Missing required ending languages.");
        Directory.CreateDirectory(work);
        for (int i = 0; i < languagesToRender.Length; i++)
        {
            string lang = languagesToRender[i];
            try
            {
                string[] captions = lines.Select(line => {
                    var table = tables[line.Table];
                    string? Get(string language) {
                        int n = Array.IndexOf(table.Languages, language);
                        return n >= 0 && table.Rows.TryGetValue(line.Key, out var values) && values != null && n < values.Count
                            ? (string?)values[n] : null;
                    }
                    string? text = Get(lang);
                    if (string.IsNullOrWhiteSpace(text)) text = Get("en");
                    return string.IsNullOrWhiteSpace(text) ? line.Key : text;
                }).ToArray();
                locales.Add((lang, BarDialogue.Render(work, lang, (uint)i, captions, AssetKind.EndingText).Path));
            }
            catch (Exception ex) when (lang is not ("en" or "de") && OriginalAudio.ReadFailure(ex))
            { Console.Error.WriteLine($"Warning: ending text {lang}: {ex.Message}"); }
        }
        string path = Path.Combine(work, "ending-text.bin");
        using var writer = new BinaryWriter(File.Create(path));
        writer.Write("ENT1"u8); writer.Write(checked((ushort)locales.Count)); writer.Write(checked((ushort)lines.Count));
        uint offset = checked((uint)(8 + locales.Count * 16));
        foreach (var locale in locales)
        {
            byte[] name = new byte[8]; Encoding.ASCII.GetBytes(locale.Language, name); writer.Write(name);
            uint size = checked((uint)new FileInfo(locale.Path).Length); writer.Write(offset); writer.Write(size);
            offset = checked(offset + size);
        }
        foreach (var locale in locales) { using var data = File.OpenRead(locale.Path); data.CopyTo(writer.BaseStream); }
        return new PackAsset(AssetKind.EndingText, 0, "ending-text.bin", 896, 112, path);
    }

    internal static PackAsset WriteAudioBank(string work, string magic, AssetKind kind, string name, uint channels, List<string> pcmPaths)
    {
        if (!((magic == "BVA2" && kind is AssetKind.EndingVoices or AssetKind.BattleBanterVoices && channels == 1) ||
              (magic == "ESX1" && kind == AssetKind.EndingSfx && channels == 2)))
            throw new ArgumentException("Invalid ending audio bank format.");
        Directory.CreateDirectory(work);
        string path = Path.Combine(work, name);
        using var writer = new BinaryWriter(File.Create(path));
        writer.Write(Encoding.ASCII.GetBytes(magic)); writer.Write(checked((ushort)pcmPaths.Count)); writer.Write((ushort)0);
        uint offset = checked((uint)(8 + pcmPaths.Count * 12));
        foreach (string pcm in pcmPaths)
        {
            if (string.IsNullOrEmpty(pcm))
            {
                if (kind != AssetKind.EndingVoices) throw new InvalidDataException("Missing ending sound effect.");
                writer.Write(0u); writer.Write(0u); writer.Write(0u); continue;
            }
            uint size = checked((uint)new FileInfo(pcm).Length);
            if (size == 0 || size % (2 * channels) != 0) throw new InvalidDataException("Invalid ending PCM length.");
            writer.Write(offset); writer.Write(size); writer.Write(size / (2 * channels)); offset = checked(offset + size);
        }
        foreach (string pcm in pcmPaths.Where(p => !string.IsNullOrEmpty(p)))
        { using var data = File.OpenRead(pcm); data.CopyTo(writer.BaseStream); }
        return new PackAsset(kind, 0, name, 48000, channels, path);
    }

    internal static List<PackAsset> ImportBgms(DefaultFileProvider provider, string work)
    {
        var assets = new List<PackAsset>(); Directory.CreateDirectory(work);
        foreach (var (name, id) in BgmTracks)
            try { assets.Add(new PackAsset(AssetKind.AudioPcm, BgmBase + id, name, 48000, 2,
                OriginalAudio.DecodePcm(provider, "BGM", name, work, 2))); }
            catch (Exception ex) when (ex is KeyNotFoundException || OriginalAudio.ReadFailure(ex))
            { Console.Error.WriteLine($"Warning: ending BGM {name}: {ex.Message}"); }
        return assets;
    }

    internal static void VerifyBanks(Stream pak, PakIndex index, out int panelCount, out int lineCount, out int voiceCount, out int sfxCount)
    {
        panelCount = lineCount = voiceCount = sfxCount = 0;
        using var reader = new BinaryReader(pak, Encoding.ASCII, leaveOpen: true);
        TocEntry? Find(AssetKind kind) => index.Entries.SingleOrDefault(e => e.Kind == kind && e.Id == 0);
        void Header(TocEntry entry, string magic, int minimum)
        {
            if (entry.Size < (ulong)minimum) throw new InvalidDataException("Truncated ending bank.");
            pak.Position = checked((long)entry.Offset);
            if (!reader.ReadBytes(4).AsSpan().SequenceEqual(Encoding.ASCII.GetBytes(magic)))
                throw new InvalidDataException("Invalid ending bank signature.");
        }
        if (Find(AssetKind.EndingPanels) is { } panels)
        {
            Header(panels, "ENP1", 8); uint count = reader.ReadUInt32();
            if (count > ushort.MaxValue || 8UL + 16UL * count > panels.Size || panels.Param1 != count || panels.Param0 != 0)
                throw new InvalidDataException("Invalid ending panel count.");
            panelCount = (int)count; ulong next = 8UL + 16UL * count;
            for (int i = 0; i < panelCount; i++)
            {
                ushort slot = reader.ReadUInt16(), w = reader.ReadUInt16(), h = reader.ReadUInt16(), reserved = reader.ReadUInt16();
                uint off = reader.ReadUInt32(), size = reader.ReadUInt32();
                if (slot != i + 1 || w == 0 || h == 0 || w > 1024 || h > 576 || reserved != 0 || off != next ||
                    size != (uint)(((w + 3) / 4) * ((h + 3) / 4) * 16) || (ulong)off + size > panels.Size)
                    throw new InvalidDataException("Invalid ending panel entry.");
                next += size;
            }
            if (next != panels.Size) throw new InvalidDataException("Invalid ending panel payload.");
        }
        if (Find(AssetKind.EndingText) is { } text)
        {
            Header(text, "ENT1", 8); int count = reader.ReadUInt16(); lineCount = reader.ReadUInt16();
            ulong next = 8UL + 16UL * (uint)count; var languages = new HashSet<string>(StringComparer.Ordinal);
            if (count == 0 || next > text.Size || text.Param0 != 896 || text.Param1 != 112)
                throw new InvalidDataException("Invalid ending text count.");
            for (int i = 0; i < count; i++)
            {
                byte[] langBytes = reader.ReadBytes(8); string lang = Encoding.ASCII.GetString(langBytes).TrimEnd('\0');
                uint off = reader.ReadUInt32(), size = reader.ReadUInt32();
                if (!ReactionSubtitles.IsLanguage(lang) || !languages.Add(lang) || off != next ||
                    (ulong)off + size > text.Size || size < 12UL + 4UL * (uint)lineCount)
                    throw new InvalidDataException("Invalid ending text locale.");
                long resume = pak.Position; pak.Position = checked((long)(text.Offset + off));
                if (!reader.ReadBytes(4).AsSpan().SequenceEqual("BDT1"u8) || reader.ReadUInt16() != lineCount ||
                    reader.ReadUInt16() != 0 || reader.ReadUInt32() != 0)
                    throw new InvalidDataException("Invalid ending captions.");
                uint previous = 0; uint payload = checked(size - (uint)(12 + 4 * lineCount));
                for (int row = 0; row < lineCount; row++)
                {
                    uint end = reader.ReadUInt32();
                    if (end <= previous || end > payload) throw new InvalidDataException("Invalid ending caption offsets.");
                    previous = end;
                }
                if (previous != payload) throw new InvalidDataException("Incomplete ending captions.");
                pak.Position = resume; next += size;
            }
            if (next != text.Size || !languages.Contains("en")) throw new InvalidDataException("Incomplete ending text bank.");
        }
        int Audio(AssetKind kind, string magic, uint bytesPerFrame)
        {
            var bank = Find(kind); if (bank == null) return 0;
            Header(bank, magic, 8); int count = reader.ReadUInt16();
            if (reader.ReadUInt16() != 0 || 8UL + 12UL * (uint)count > bank.Size)
                throw new InvalidDataException("Invalid ending audio count.");
            ulong next = 8UL + 12UL * (uint)count;
            for (int i = 0; i < count; i++)
            {
                uint off = reader.ReadUInt32(), size = reader.ReadUInt32(), frames = reader.ReadUInt32();
                if (off == 0 && size == 0 && frames == 0 && kind == AssetKind.EndingVoices) continue;
                if (off != next || size == 0 || (ulong)frames * bytesPerFrame != size || (ulong)off + size > bank.Size)
                    throw new InvalidDataException("Invalid ending audio entry.");
                next += size;
            }
            if (next != bank.Size) throw new InvalidDataException("Incomplete ending audio bank.");
            return count;
        }
        voiceCount = Audio(AssetKind.EndingVoices, "BVA2", 2);
        sfxCount = Audio(AssetKind.EndingSfx, "ESX1", 4);
    }
}

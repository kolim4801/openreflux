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

internal sealed class Prologue
{
    internal const uint Reel = 1;
    internal const uint FirstClip = 120;
    internal const uint LastClip = 139;
    private const uint VoiceBase = ReactionDialogue.AudioBase + 128;
    private const string Content = "PUKEY_GODDESS_SHOT_TRICK/Content";
    private const string Root = Content + "/Bacchus";
    private const string Table = "DA_LocalizeTextData_Event";
    private const ushort Silence = 39;

    private readonly record struct Page(ushort Clip, byte Line, bool Voice, ushort Ticks, ushort Stem,
        ushort Sound, byte Fade, byte FadeTicks, bool Comic);

    private readonly DefaultFileProvider provider;
    private readonly string work;
    private readonly VideoProfile profile;
    private readonly List<PackAsset> assets = [];
    private readonly List<SourceClip> clips = [];
    private readonly List<Page> pages = [];
    private readonly Dictionary<string, byte> lines = new(StringComparer.Ordinal);
    private readonly Dictionary<byte, ushort> voiceTicks = [];
    private readonly Dictionary<string, ushort> panels = new(StringComparer.Ordinal);
    private readonly Dictionary<string, ushort> stems = new(StringComparer.Ordinal)
    { ["bgm010"] = 33, ["bgm070"] = 36, ["bgm150_2"] = 37 };
    private const uint EffectBase = 0x4_0000;
    private readonly Dictionary<string, int> effects = new(StringComparer.Ordinal);
    private ushort pendingSound;
    private byte fade;
    private byte fadeTicks;
    private ushort currentClip;
    private bool comic;
    private byte[]? revealTicks;
    private readonly ProloguePresentation? presentation;
    private int waveRow;
    private JObject? waveSpawn;
    private ushort stem = Silence;

    private Prologue(DefaultFileProvider provider, VideoProfile profile, string work)
    {
        this.provider = provider;
        this.profile = profile;
        this.work = work;
        presentation = ProloguePresentation.Import(provider, work);
    }

    public static List<PackAsset> Import(DefaultFileProvider provider, VideoProfile profile, string work,
        out List<SourceClip> clips)
    {
        clips = [];
        try
        {
            var story = new Prologue(provider, profile, work);
            story.Read("CS_EVENT_000_00");
            int first = story.pages.Count;
            story.currentClip = 0;
            story.comic = false;
            story.fade = 0;
            story.fadeTicks = 0;
            story.pendingSound = 0;
            story.Read("CS_EVENT_000_01");
            if (first < 1 || first >= story.pages.Count || story.pages.Count > 120 || story.lines.Count is < 1 or > 31)
                throw new InvalidDataException("Invalid installed prologue sequence length.");
            story.WriteText();
            story.AddMusic();
            story.WritePages(first);
            if (story.presentation is { } layout && story.revealTicks is { } reveal)
                story.assets.Add(layout.Write(work, story.pages.Select(page =>
                    (page.Comic, page.Line == 0 ? (byte)0 : reveal[page.Line - 1])).ToArray()));
            if (PrologueWalk.Import(provider, work, story.waveSpawn, story.waveRow) is { } walk)
                story.assets.Add(walk);
            if (PrologueSpotlight.Import(provider, work) is { } spotlight)
                story.assets.Add(spotlight);
            clips = story.clips;
            Console.WriteLine($"Imported {story.pages.Count} prologue pages, {story.lines.Count} lines and {clips.Count} panels.");
            return story.assets;
        }
        catch (Exception ex) when (OriginalAudio.ReadFailure(ex) || ex is ArgumentException or
                                   OverflowException or InvalidOperationException)
        {
            Console.Error.WriteLine($"Warning: Original prologue: {ex.GetBaseException().Message.Split('\n', 2)[0]}");
            return [];
        }
    }

    private void Read(string script)
    {
        var exports = provider.LoadPackage($"{Root}/EventScript/Event/EVENT_000/{script}.uasset")
            .GetExports().Select(item => JObject.FromObject(item)).ToArray();
        var root = exports.Single(item => (string?)item["Name"] == script);
        var commands = (JArray?)root["Properties"]?["Commands"]
            ?? throw new InvalidDataException("Missing installed prologue command sequence.");
        foreach (var reference in commands)
        {
            string? path = (string?)reference["ObjectPath"];
            if (path == null || !path.StartsWith($"/Game/Bacchus/EventScript/Event/EVENT_000/{script}.", StringComparison.Ordinal) ||
                !int.TryParse(path.AsSpan(path.LastIndexOf('.') + 1), CultureInfo.InvariantCulture, out int index) ||
                index < 0 || index >= exports.Length)
                throw new InvalidDataException("Invalid installed prologue command reference.");
            var command = exports[index];
            var props = command["Properties"];
            switch ((string?)command["Type"])
            {
                case "BCS_ChobiCommand_StartComic":
                    comic = true;
                    break;
                case "BCS_ChobiCommand_EndComic":
                    comic = false;
                    currentClip = 0;
                    break;
                case "BCS_ChobiCommand_ChangeComicImage":
                    var image = Reference(props?["Image"]);
                    if (image is not null && !image.Contains("/MT_Comic_Movie.", StringComparison.Ordinal))
                        currentClip = Panel(image, (bool?)props?["FullMode"] == true);
                    break;
                case "BCS_ChobiCommand_PlayMovie":
                    currentClip = Movie(Reference(props?["Movie"]) ?? throw new InvalidDataException("Missing prologue movie."));
                    break;
                case "BCS_ChobiCommand_PlayBGM":
                    var sound = Reference(props?["Sound"]);
                    if (sound is not null && stems.TryGetValue(Path.GetFileNameWithoutExtension(sound), out ushort source))
                        stem = source;
                    break;
                case "BCS_ChobiCommand_StopBGM":
                    stem = Silence;
                    break;
                case "BCS_ChobiCommand_SpawnActor":
                    if (props is JObject spawn && (string?)spawn["Name"] == "Event000FamWave")
                    {
                        waveSpawn = spawn;
                        waveRow = pages.Count + 1;
                    }
                    break;
                case "BCS_ChobiCommand_Dialogue":
                    AddDialogue(props);
                    break;
                case "BCS_ChobiCommand_PlaySE":
                    AddSound(Reference(props?["Sound"]));
                    break;
                case "BCS_ChobiCommand_FadeIn":
                    SetFade(false, (double?)props?["Duration"] ?? 0, (bool?)props?["Wait"] != false);
                    break;
                case "BCS_ChobiCommand_FadeOut":
                case "BCS_ChobiCommand_ComicBlackOut":
                    SetFade(true, (double?)props?["Duration"] ?? 0, (bool?)props?["Wait"] != false);
                    break;
                case "CBS_Command_Wait":
                    int ticks = checked((int)Math.Round(((double?)props?["Seconds"] ?? 0) * 60));
                    if (ticks > 0) AddPage(0, false, checked((ushort)ticks));
                    break;
                case "CBS_Command_RunScript":
                    var action = Reference(props?["Script"]);
                    if (action is not null && action.StartsWith("/Game/Bacchus/EventScript/Comic/", StringComparison.Ordinal))
                        ApplyComicTransition(action);
                    break;
                case "BCS_ChobiCommand_WaitNext":
                case "BCS_ChobiCommand_WaitConfirm":
                    AddPage(0, false, 0);
                    break;
            }
        }
    }

    private void AddPage(byte line, bool voiced, ushort ticks)
    {
        pages.Add(new Page(currentClip, line, voiced, ticks, stem, pendingSound, fade, fadeTicks, comic));
        fadeTicks = 0;
        pendingSound = 0;
    }

    private void SetFade(bool black, double seconds, bool wait)
    {
        if (!(seconds is >= 0 and <= 4))
            throw new InvalidDataException("Invalid installed prologue transition duration.");
        fade = black ? (byte)255 : (byte)0;
        fadeTicks = checked((byte)Math.Round(seconds * 60));
        if (wait && fadeTicks != 0) AddPage(0, false, fadeTicks);
    }

    private void ApplyComicTransition(string script)
    {
        var exports = Load(script).Select(item => JObject.FromObject(item)).ToArray();
        var root = exports.Single(item => (string?)item["Name"] == Path.GetFileNameWithoutExtension(script));
        foreach (var reference in (JArray?)root["Properties"]?["Commands"] ?? new JArray())
        {
            string? path = (string?)reference["ObjectPath"];
            if (path == null || !path.StartsWith(script[..(script.LastIndexOf('.') + 1)], StringComparison.Ordinal) ||
                !int.TryParse(path.AsSpan(path.LastIndexOf('.') + 1), CultureInfo.InvariantCulture, out int index) ||
                index < 0 || index >= exports.Length)
                throw new InvalidDataException("Invalid comic transition command reference.");
            var command = exports[index];
            var props = command["Properties"];
            switch ((string?)command["Type"])
            {
                case "BCS_ChobiCommand_HideComicBlackOut":
                    SetFade(false, (double?)props?["Duration"] ?? 0, true);
                    break;
                case "BCS_ChobiCommand_ComicBlackOut":
                case "BCS_ChobiCommand_FadeOut":
                    SetFade(true, (double?)props?["Duration"] ?? 0, false);
                    break;
                case "BCS_ChobiCommand_EndComic":
                    comic = false;
                    currentClip = 0;
                    break;
                case "CBS_Command_Wait":
                    int ticks = checked((int)Math.Round(((double?)props?["Seconds"] ?? 0) * 60));
                    if (ticks > 0) AddPage(0, false, checked((ushort)ticks));
                    break;
            }
        }
        // The second comic closes onto the current table rather than holding at black.
        if (Path.GetFileNameWithoutExtension(script) == "CS_Comic_ExitToSetup")
            SetFade(false, 0, false);
    }

    private void AddSound(string? reference)
    {
        if (reference is null || !reference.StartsWith("/Game/Bacchus/Audio/SE/", StringComparison.Ordinal))
            return;
        string name = Path.GetFileNameWithoutExtension(reference);
        if (!effects.TryGetValue(name, out int index))
        {
            index = effects.Count;
            if (index >= 16) throw new InvalidDataException("Too many prologue effects.");
            try
            {
                string pcm = OriginalAudio.DecodePcm(provider, "SE", name, work, 2);
                assets.Add(new PackAsset(AssetKind.AudioPcm, EffectBase + (uint)index, $"prologue_se_{index}.pcm", 48000, 2, pcm));
                effects.Add(name, index);
            }
            catch (Exception ex) when (OriginalAudio.ReadFailure(ex))
            {
                Console.Error.WriteLine($"Warning: Prologue effect {name}: {ex.GetBaseException().Message.Split('\n', 2)[0]}");
                return;
            }
        }
        pendingSound |= (ushort)(1 << index);
    }

    private void AddDialogue(JToken? props)
    {
        var text = props?["Text"];
        if ((string?)text?["TableId"] != Table || (string?)text?["Key"] is not string key)
            return;
        if (!lines.TryGetValue(key, out byte line))
        {
            line = checked((byte)(lines.Count + 1));
            lines.Add(key, line);
            try
            {
                string pcm = OriginalAudio.DecodePcm(provider, "Voice", key, work, 2);
                assets.Add(new PackAsset(AssetKind.AudioPcm, VoiceBase + line, $"prologue_voice_{line}.pcm", 48000, 2, pcm));
                voiceTicks.Add(line, checked((ushort)((new FileInfo(pcm).Length + 3199) / 3200)));
            }
            catch (Exception ex) when (OriginalAudio.ReadFailure(ex))
            {
                Console.Error.WriteLine($"Warning: Prologue voice {key}: {ex.GetBaseException().Message.Split('\n', 2)[0]}");
            }
        }
        bool voiced = voiceTicks.TryGetValue(line, out ushort duration);
        ushort ticks = (bool?)props?["Auto"] == true ? Math.Max(duration, (ushort)60) : (ushort)0;
        AddPage(line, voiced, ticks);
    }

    private void AddMusic()
    {
        foreach (var (name, id) in stems)
        {
            if (id == 33 || !pages.Any(page => page.Stem == id)) continue;
            try
            {
                string pcm = OriginalAudio.DecodePcm(provider, "BGM", name, work, 2);
                assets.Add(new PackAsset(AssetKind.AudioPcm, id, $"prologue_bgm_{id}.pcm", 48000, 2, pcm));
            }
            catch (Exception ex) when (OriginalAudio.ReadFailure(ex))
            {
                Console.Error.WriteLine($"Warning: Prologue music {name}: {ex.GetBaseException().Message.Split('\n', 2)[0]}");
                for (int i = 0; i < pages.Count; ++i)
                    if (pages[i].Stem == id) pages[i] = pages[i] with { Stem = Silence };
            }
        }
    }

    private ushort Panel(string reference, bool full)
    {
        if (panels.TryGetValue(reference, out ushort existing)) return existing;
        ushort id = NextClip();
        var texture = Load(reference).OfType<UTexture2D>().Single();
        var decoded = TextureDecoder.Decode(texture, new ExportOptions(), CancellationToken.None);
        if (decoded == null || decoded.PixelFormat != EPixelFormat.PF_R8G8B8A8 ||
            decoded.Width <= 0 || decoded.Height <= 0 || decoded.Data.LongLength != (long)decoded.Width * decoded.Height * 4)
            throw new InvalidDataException("Invalid original prologue panel texture.");
        string png = Path.Combine(work, $"prologue-panel-{id}.png");
        using var image = Image.LoadPixelData<Rgba32>(decoded.Data, decoded.Width, decoded.Height);
        float scale = full && presentation is { } layout ? layout.FullPanelScale : 1;
        int width = Math.Max(2, (int)MathF.Round(profile.Width * scale / 2) * 2);
        int height = Math.Max(2, (int)MathF.Round(profile.Height * scale / 2) * 2);
        image.Mutate(op => op.Resize(new ResizeOptions { Size = new Size(width, height), Mode = ResizeMode.Max }));
        if (scale < 1)
            image.Mutate(op => op.Pad(profile.Width, profile.Height, SixLabors.ImageSharp.Color.Black));
        image.SaveAsPng(png);
        // Pre-render a short repeating hold so the existing handheld video decoders handle stills too.
        string movie = Path.Combine(work, $"prologue-panel-{id}.mkv");
        MediaTool.Ffmpeg("-loop", "1", "-framerate", "30", "-i", png, "-frames:v", "15", "-c:v", "ffv1", movie);
        clips.Add(new SourceClip(Reel, id, movie, true));
        panels.Add(reference, id);
        return id;
    }

    private ushort Movie(string reference)
    {
        if (panels.TryGetValue(reference, out ushort existing)) return existing;
        ushort id = NextClip();
        var actor = Load(reference).Single(asset => asset.ExportType == "BCS_FamAnimationDataAsset");
        string source = (string?)BarLayout.Property(actor, "FamAnimationData")?["MediaSource"]?["ObjectPath"]
            ?? throw new InvalidDataException("Missing prologue file media source.");
        var file = Load(source).Single(asset => asset.ExportType == "FileMediaSource");
        string? path = (string?)BarLayout.Property(file, "FilePath");
        if (path == null || !path.StartsWith("./Bacchus/Movie/", StringComparison.Ordinal) ||
            !path.EndsWith(".mp4", StringComparison.OrdinalIgnoreCase) || path.Split('/').Contains(".."))
            throw new InvalidDataException("Invalid installed prologue video path.");
        string target = Path.Combine(work, $"prologue-film-{id}.mp4");
        File.WriteAllBytes(target, provider.SaveAsset($"{Content}/{path[2..]}"));
        clips.Add(new SourceClip(Reel, id, target, true));
        panels.Add(reference, id);
        return id;
    }

    private ushort NextClip()
    {
        var id = FirstClip + checked((uint)clips.Count);
        if (id > LastClip) throw new InvalidDataException("Too many installed prologue panels.");
        return (ushort)id;
    }

    private IEnumerable<UObject> Load(string reference)
    {
        int suffix = reference.LastIndexOf('.');
        if (!reference.StartsWith("/Game/", StringComparison.Ordinal) || suffix <= 6 || reference.Split('/').Contains(".."))
            throw new InvalidDataException("Invalid installed prologue resource reference.");
        return provider.LoadPackage($"{Content}/{reference[6..suffix]}.uasset").GetExports();
    }

    private static string? Reference(JToken? token) => (string?)token?["Path"]?["AssetPathName"];

    private void WriteText()
    {
        var table = provider.LoadPackage($"{Root}/Text/{Table}.uasset").GetExports().Single(asset => asset.Name == Table);
        var languages = (BarLayout.Property(table, "Languages") as JArray
            ?? throw new InvalidDataException("Missing prologue languages.")).Values<string>().ToArray();
        var rows = (BarLayout.Property(table, "LocalizeTexts") as JArray
            ?? throw new InvalidDataException("Missing installed prologue text.")).OfType<JObject>()
            .Where(row => (string?)row["Key"] is string key && lines.ContainsKey(key))
            .ToDictionary(row => (string)row["Key"]!, row => (JArray?)row["Texts"], StringComparer.Ordinal);
        for (int i = 0; i < languages.Length; ++i)
        {
            string? language = languages[i];
            if (language is null || !ReactionSubtitles.IsLanguage(language)) continue;
            string[] text = lines.OrderBy(pair => pair.Value).Select(pair =>
                (string?)rows.GetValueOrDefault(pair.Key)?[i] ?? "").ToArray();
            if (text.Any(string.IsNullOrWhiteSpace)) continue;
            if (language == "en") revealTicks = text.Select(ProloguePresentation.ReadTicks).ToArray();
            try
            {
                assets.Add(BarDialogue.Render(work, language, (uint)i + 1, text, AssetKind.PrologueText, presentation));
            }
            catch (Exception ex) when (OriginalAudio.ReadFailure(ex))
            {
                Console.Error.WriteLine($"Warning: Prologue text {language}: {ex.GetBaseException().Message.Split('\n', 2)[0]}");
            }
        }
        if (!assets.Any(asset => asset.Kind == AssetKind.PrologueText && asset.Name == "en"))
            throw new InvalidDataException("Missing English fallback for the installed prologue.");
    }

    public static void Verify(Stream pak, PakIndex index)
    {
        var entry = index.Entries.SingleOrDefault(asset => asset.Kind == AssetKind.Prologue);
        var text = index.Entries.Where(asset => asset.Kind == AssetKind.PrologueText).ToArray();
        if (entry == null && text.Length == 0) return;
        if (entry == null || entry.Id != 0 || entry.Param0 != 0 || entry.Param1 != 0 ||
            entry.Size < 8 || !text.Any(asset => asset.Name == "en"))
            throw new InvalidDataException("Incomplete prologue assets.");
        using var reader = new BinaryReader(pak, System.Text.Encoding.UTF8, leaveOpen: true);
        pak.Position = checked((long)entry.Offset);
        byte[] signature = reader.ReadBytes(4);
        bool hasTransitions = signature.AsSpan().SequenceEqual("PRL2"u8);
        if (!hasTransitions && !signature.AsSpan().SequenceEqual("PRL1"u8))
            throw new InvalidDataException("Invalid prologue signature.");
        byte total = reader.ReadByte(), first = reader.ReadByte(), lines = reader.ReadByte();
        if (total is < 2 or > 120 || first == 0 || first >= total || lines is < 1 or > 31 ||
            reader.ReadByte() != 0 || entry.Size != 8u + (hasTransitions ? 12u : 8u) * total)
            throw new InvalidDataException("Invalid prologue header.");
        var layout = index.Entries.SingleOrDefault(asset => asset.Kind == AssetKind.ProloguePresentation);
        if (layout is not null)
        {
            long storyPosition = pak.Position;
            pak.Position = checked((long)layout.Offset);
            if (layout.Id != 0 || layout.Param0 != 0 || layout.Param1 != 0 || layout.Size != 12ul + 2ul * total ||
                !reader.ReadBytes(4).AsSpan().SequenceEqual("PCP1"u8) || reader.ReadByte() != total ||
                reader.ReadByte() != 0 || reader.ReadUInt16() is < 21 or > 359 ||
                reader.ReadUInt16() is < 8 or > 120 || reader.ReadUInt16() != 0)
                throw new InvalidDataException("Invalid prologue presentation header.");
            for (int i = 0; i < total; ++i)
                if (reader.ReadByte() > 1 || reader.ReadByte() > 180)
                    throw new InvalidDataException("Invalid prologue caption reveal row.");
            pak.Position = storyPosition;
        }
        var clips = index.Cues.Where(cue => cue.ReelId == Reel && (cue.Flags & 1) != 0)
                              .Select(cue => cue.ClipId).ToHashSet();
        var audio = index.Entries.Where(asset => asset.Kind == AssetKind.AudioPcm)
                               .Select(asset => asset.Id).ToHashSet();
        for (int i = 0; i < total; ++i)
        {
            uint clip = reader.ReadUInt16();
            byte line = reader.ReadByte(), voiced = reader.ReadByte();
            ushort ticks = reader.ReadUInt16(), stem = reader.ReadUInt16();
            if ((clip != 0 && (clip is < FirstClip or > LastClip || !clips.Contains(clip))) ||
                line > lines || voiced > 1 || (line == 0 && voiced != 0) ||
                (voiced != 0 && !audio.Contains(VoiceBase + line)) ||
                (stem != Silence && !audio.Contains(stem)))
                throw new InvalidDataException($"Invalid prologue page {i + 1}.");
            if (hasTransitions)
            {
                ushort sound = reader.ReadUInt16();
                byte fade = reader.ReadByte(), ticksToFade = reader.ReadByte();
                if (fade is not (0 or 255) || ticksToFade > 240)
                    throw new InvalidDataException($"Invalid prologue fade on page {i + 1}.");
                for (int bit = 0; bit < 16; ++bit)
                    if ((sound & (1 << bit)) != 0 && !audio.Contains(EffectBase + (uint)bit))
                        throw new InvalidDataException($"Missing prologue effect on page {i + 1}.");
            }
        }
        foreach (var caption in text)
        {
            pak.Position = checked((long)caption.Offset);
            if (caption.Size <= 8u + 4u * (lines + 1u) || caption.Param0 != 896 || caption.Param1 != 112 ||
                !reader.ReadBytes(4).AsSpan().SequenceEqual("BDT1"u8) || reader.ReadUInt16() != lines ||
                reader.ReadUInt16() != 0 || reader.ReadUInt32() != 0)
                throw new InvalidDataException($"Invalid prologue captions for {caption.Name}.");
            uint previous = 0;
            ulong payload = caption.Size - 8u - 4u * (lines + 1u);
            for (int i = 0; i < lines; ++i)
            {
                uint end = reader.ReadUInt32();
                if (end <= previous || end > payload)
                    throw new InvalidDataException($"Invalid prologue caption row for {caption.Name}.");
                previous = end;
            }
            if (previous != payload)
                throw new InvalidDataException($"Incomplete prologue caption rows for {caption.Name}.");
        }
    }

    private void WritePages(int first)
    {
        string path = Path.Combine(work, "prologue.bin");
        using var output = new BinaryWriter(File.Create(path));
        output.Write("PRL2"u8);
        output.Write((byte)pages.Count);
        output.Write((byte)first);
        output.Write((byte)lines.Count);
        output.Write((byte)0);
        foreach (var page in pages)
        {
            output.Write(page.Clip);
            output.Write(page.Line);
            output.Write(page.Voice);
            output.Write(page.Ticks);
            output.Write(page.Stem);
            output.Write(page.Sound);
            output.Write(page.Fade);
            output.Write(page.FadeTicks);
        }
        assets.Add(new PackAsset(AssetKind.Prologue, 0, "prologue.bin", 0, 0, path));
    }
}

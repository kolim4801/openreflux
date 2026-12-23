using System.Globalization;
using System.Text;
using CUE4Parse.FileProvider;
using Newtonsoft.Json.Linq;

namespace RefluxPack;

internal sealed class EndingScenes
{
    internal const uint ExtrasReel = EndingAssets.ExtrasReel;
    private const string Root = "PUKEY_GODDESS_SHOT_TRICK/Content/Bacchus/EventScript/Event/";
    private const string CallTable = "DA_LocalizeTextData_EndingCall";
    private static readonly (byte Ue, byte Heading, string Key, string[] Scripts)[] Endings =
    [
        (0, 0, "END_000", ["EVENT_020/CS_EVENT_020_00"]),
        (5, 0, "END_050", ["EVENT_END06/CS_EVENT_END06_00"]),
        (4, 0, "END_040", ["EVENT_END05/CS_EVENT_END05_00"]),
        (6, 0, "END_060", ["EVENT_END07/CS_EVENT_END07_01"]),
        (1, 0, "END_010", ["EVENT_090/CS_EVENT_090_00", "EVENT_100/CS_EVENT_100_00"]),
        (3, 0, "END_030", ["EVENT_END02/CS_EVENT_END02_00", "EVENT_END03/CS_EVENT_END03_00"]),
        (7, 0, "END_070", ["EVENT_END08/CS_EVENT_END08_00"]),
        (2, 1, "END_020", ["EVENT_END02/CS_EVENT_END02_00"]),
        (8, 2, "END_080", ["EVENT_END09/CS_EVENT_END09_00"]),
        (9, 2, "END_090", ["EVENT_END10/CS_EVENT_END10_00"]),
        (10, 3, "END_100", ["EVENT_CHALLENGE_100/CS_EVENT_CHALLENGE_100_00"])
    ];
    private static readonly string[] Headings = ["END_HEADING_BAD", "END_HEADING_TRUE_Q", "END_HEADING_TRUE", "END_HEADING_HAPPY"];
    private static readonly Dictionary<string, (byte Reel, ushort Clip)> Movies = new(StringComparer.Ordinal)
    {
        ["DA_ComicMovie_PlayerBloodVomit"] = (0, 28), ["DA_ComicMovie_SpecialArt000"] = (1, 110),
        ["DA_ComicMovie_SpecialArt010"] = (1, 111), ["DA_ComicMovie_SpecialArt020"] = (1, 112),
        ["DA_ComicMovie_SpecialArt030"] = (1, 113), ["DA_ComicMovie_PukeyCorrido"] = (2, 200),
        ["DA_ComicMovie_Corrido"] = (2, 204), ["T_PRERENDER_TOILET_STAIRS_DEATH"] = (2, 203),
        ["DA_ComicMovie_EV030_030"] = (7, 114), ["DA_ComicMovie_EV010_090"] = (7, 115), ["DA_ComicMovie_Title"] = (1, 100), ["DA_ComicMovie_Painful"] = (2, 206),
    };
    private readonly record struct Page(ushort Panel, byte Reel, byte Flags, ushort Clip, ushort Line,
        ushort Voice, ushort Ticks, ushort Bgm, byte Sfx, byte CaptionY);
    private readonly record struct Entry(byte Ue, byte Heading, ushort First, ushort Count, ushort Title,
        ushort Call, ushort Voice, ushort HeadingLine);
    private readonly DefaultFileProvider provider;
    private readonly string work;
    private readonly List<(ushort W, ushort H, byte[] Data)> panels = [];
    private readonly List<(string Table, string Key)> lines = [];
    private readonly List<string> voices = [], sfx = [];
    private readonly Dictionary<string, ushort> panelIds = new(StringComparer.Ordinal), voiceIds = new(StringComparer.Ordinal);
    private readonly Dictionary<(string, string), byte> sfxIds = [];
    private readonly List<Page> pages = [];
    private ushort panel, clip, pendingBgm, titleLine, callLine, callVoice;
    private byte reel, pendingSfx, captionY;
    private bool full, black, changed;
    private int ending;

    private EndingScenes(DefaultFileProvider provider, string work) { this.provider = provider; this.work = work; }
    private static string? Ref(JToken? value) => (string?)value?["Path"]?["AssetPathName"] ?? (string?)value?["ObjectPath"];
    private static string Name(string path) => Path.GetFileNameWithoutExtension(path);
    private ushort Line(string table, string key)
    {
        int i = lines.IndexOf((table, key));
        if (i < 0) { if (lines.Count >= 255) throw new InvalidDataException("Too many ending lines."); lines.Add((table, key)); i = lines.Count - 1; }
        return checked((ushort)(i + 1));
    }
    private ushort Voice(string key)
    {
        if (voiceIds.TryGetValue(key, out ushort id)) return id;
        try
        {
            string pcm = OriginalAudio.DecodePcm(provider, "Voice", key, work, 1);
            voices.Add(pcm); id = checked((ushort)voices.Count); voiceIds.Add(key, id); return id;
        }
        catch (Exception ex) when (ex is KeyNotFoundException || OriginalAudio.ReadFailure(ex))
        { Console.Error.WriteLine($"Warning: ending voice {key}: {ex.Message}"); voiceIds.Add(key, 0); return 0; }
    }
    private byte Sound(string group, string name)
    {
        if (sfxIds.TryGetValue((group, name), out byte id)) return id;
        try
        {
            if (sfx.Count >= 64) throw new InvalidDataException("Too many ending sound effects.");
            sfx.Add(OriginalAudio.DecodePcm(provider, group, name, work, 2));
            id = checked((byte)sfx.Count); sfxIds.Add((group, name), id); return id;
        }
        catch (Exception ex) when (ex is KeyNotFoundException || OriginalAudio.ReadFailure(ex))
        { Console.Error.WriteLine($"Warning: ending sound {name}: {ex.Message}"); return 0; }
    }
    private void Emit(ushort line = 0, ushort voice = 0, bool auto = false, ushort ticks = 0, byte? flags = null, byte? sound = null)
    {
        pages.Add(new Page(panel, reel, flags ?? (byte)((full ? 1 : 0) | (auto ? 2 : 0) | (black ? 8 : 0)),
            clip, line, voice, ticks, pendingBgm, sound ?? pendingSfx, captionY));
        pendingBgm = 0; pendingSfx = 0; changed = false;
    }
    private void Walk(string rel, int depth = 0)
    {
        if (depth > 3) throw new InvalidDataException("Ending script nesting too deep.");
        string script = Path.GetFileName(rel);
        var exports = provider.LoadPackage(Root + rel + ".uasset").GetExports().Select(JObject.FromObject).ToArray();
        var root = exports.Single(x => (string?)x["Name"] == script);
        bool WalkCommands(JArray commands)
        {
            foreach (var reference in commands)
            {
                string? path = (string?)reference["ObjectPath"];
                if (path == null || !int.TryParse(path.AsSpan(path.LastIndexOf('.') + 1), NumberStyles.None,
                    CultureInfo.InvariantCulture, out int index) || index < 0 || index >= exports.Length)
                    throw new InvalidDataException("Invalid ending command reference.");
                var command = exports[index]; var p = command["Properties"];
                switch ((string?)command["Type"])
                {
                    case "CBS_Command_RunScript":
                        string? sub = Ref(p?["Script"]);
                        if (sub != null && Name(sub) == "CS_EVENT_020_Vomit") Walk("EVENT_020/CS_EVENT_020_Vomit", depth + 1);
                        break;
                    case "CBS_Command_If":
                        if (script == "CS_EVENT_END02_00" && ending == 5) return false;
                        if (script == "CS_EVENT_END02_00" && ending == 7 && p?["ElseCommands"] is JArray otherwise && !WalkCommands(otherwise)) return false;
                        break;
                    case "BCS_ChobiCommand_ChangeComicImage":
                        string? image = Ref(p?["Image"]);
                        if (image == null || image.Contains("MT_Comic_Movie", StringComparison.Ordinal)) break;
                        panel = 0; black = image.StartsWith("/Engine/EngineResources/Black", StringComparison.Ordinal);
                        if (!black)
                        {
                            if (!panelIds.TryGetValue(image, out panel))
                            {
                                if (panels.Count >= 64) throw new InvalidDataException("Too many ending panels.");
                                byte[] data = EndingAssets.DecodePanel(provider, image, out ushort w, out ushort h);
                                panels.Add((w, h, data)); panel = checked((ushort)panels.Count); panelIds.Add(image, panel);
                            }
                            full = (bool?)p?["FullMode"] == true; captionY = 0;
                        }
                        reel = 0; clip = 0; changed = true; break;
                    case "BCS_ChobiCommand_PlayMovie":
                    case "BCS_ChobiCommand_PlayFullscreenMovie":
                        string movie = Ref(p?["Movie"]) ?? throw new InvalidDataException("Missing ending movie.");
                        if (!Movies.TryGetValue(Name(movie), out var mapped)) throw new InvalidDataException($"Unknown ending movie {movie}.");
                        (reel, clip) = mapped; panel = 0; black = false; changed = true; break;
                    case "BCS_ChobiCommand_PlayBGM":
                        string bgm = Name(Ref(p?["Sound"]) ?? ""); if (bgm == "SC_bgm210_Once") bgm = "bgm210";
                        foreach (var track in EndingAssets.BgmTracks) if (track.Name == bgm) pendingBgm = checked((ushort)track.Id);
                        break;
                    case "BCS_ChobiCommand_StopBGM": pendingBgm = 0xffff; break;
                    case "BCS_ChobiCommand_PlaySE":
                        string? sound = Ref(p?["Sound"]); const string prefix = "/Game/Bacchus/Audio/";
                        if (sound != null && sound.StartsWith(prefix, StringComparison.Ordinal))
                        {
                            string[] parts = sound[prefix.Length..].Split('/');
                            if (parts.Length == 2 && parts[0] is "SE" or "ME") pendingSfx = Sound(parts[0], Name(parts[1]));
                        }
                        break;
                    case "BCS_ChobiCommand_SetComicDialoguePosition":
                        float? y = (float?)p?["Position"]?["Y"]; if (y is >= 20 and <= 80) captionY = (byte)MathF.Round(y.Value); break;
                    case "BCS_ChobiCommand_Dialogue":
                    case "BCS_ChobiCommand_DialogueNoVoice":
                        string? key = (string?)p?["Text"]?["Key"]; if (string.IsNullOrEmpty(key)) break;
                        string table = (string?)p?["Text"]?["TableId"] ?? throw new InvalidDataException("Missing ending dialogue table.");
                        ushort voice = (string?)command["Type"] == "BCS_ChobiCommand_Dialogue" && !key.StartsWith("PAST_", StringComparison.Ordinal) ? Voice(key) : (ushort)0;
                        bool auto = (bool?)p?["Auto"] == true;
                        long duration = voice == 0 ? 0 : (new FileInfo(voices[voice - 1]).Length + 1599) / 1600;
                        Emit(Line(table, key), voice, auto, auto ? (ushort)Math.Clamp(duration, 60, 600) : (ushort)0); break;
                    case "CBS_Command_Wait":
                        double seconds = (double?)p?["Seconds"] ?? 0;
                        if (seconds >= 0.35 && (changed || pendingSfx != 0 || pendingBgm != 0)) Emit(auto: true, ticks: (ushort)Math.Clamp(Math.Round(seconds * 60), 20, 360));
                        break;
                    case "BCS_ChobiCommand_WaitNext":
                        if (changed && (panel != 0 || clip != 0)) Emit();
                        break;
                    case "BCS_ChobiCommand_ShowDeathCall": panel = 0; reel = 0; clip = 0; Emit(titleLine, flags: 24, sound: Sound("SE", "Blackout")); break;
                    case "BCS_ChobiCommand_ShowEnding": panel = 0; reel = 0; clip = 0; Emit(callLine, callVoice, flags: 4); break;
                }
            }
            return true;
        }
        WalkCommands(root["Properties"]?["Commands"] as JArray ?? throw new InvalidDataException("Missing ending commands."));
    }
    internal static List<PackAsset> Import(DefaultFileProvider provider, VideoProfile profile, string work,
                                          out List<SourceClip> extraClips)
    {
        Directory.CreateDirectory(work); var scene = new EndingScenes(provider, work);
        extraClips = EndingAssets.ExtractExtraClips(provider, profile, work);
        var entries = new List<Entry>();
        for (int i = 0; i < Endings.Length; i++)
        {
            var e = Endings[i]; scene.ending = i; scene.panel = scene.clip = scene.pendingBgm = 0;
            scene.reel = scene.pendingSfx = scene.captionY = 0; scene.full = scene.black = scene.changed = false;
            scene.titleLine = scene.Line(CallTable, e.Key); scene.callLine = scene.Line(CallTable, e.Key + "_VOICE");
            scene.callVoice = scene.Voice(e.Key + "_VOICE"); ushort heading = scene.Line(CallTable, Headings[e.Heading]);
            int first = scene.pages.Count; foreach (string script in e.Scripts) scene.Walk(script);
            if (scene.pages.Count == first || (scene.pages[^1].Flags & 4) == 0)
            {
                scene.panel = 0; scene.reel = 0; scene.clip = 0;
                scene.Emit(scene.callLine, scene.callVoice, flags: 4);
            }
            entries.Add(new Entry(e.Ue, e.Heading, checked((ushort)first), checked((ushort)(scene.pages.Count - first)), scene.titleLine, scene.callLine, scene.callVoice, heading));
        }
        string path = Path.Combine(work, "ending-scripts.bin");
        using (var w = new BinaryWriter(File.Create(path)))
        {
            w.Write("ENS1"u8); w.Write((ushort)11); w.Write(checked((ushort)scene.pages.Count));
            foreach (var e in entries) { w.Write(e.Ue); w.Write(e.Heading); w.Write(e.First); w.Write(e.Count); w.Write(e.Title); w.Write(e.Call); w.Write(e.Voice); w.Write(e.HeadingLine); w.Write((ushort)0); }
            foreach (var p in scene.pages) { w.Write(p.Panel); w.Write(p.Reel); w.Write(p.Flags); w.Write(p.Clip); w.Write(p.Line); w.Write(p.Voice); w.Write(p.Ticks); w.Write(p.Bgm); w.Write(p.Sfx); w.Write(p.CaptionY); }
        }
        var bgms = EndingAssets.ImportBgms(provider, work);
        var assets = new List<PackAsset> { EndingAssets.WritePanels(work, scene.panels), new(AssetKind.EndingScripts, 0, "ending-scripts.bin", 11, (uint)scene.pages.Count, path),
            EndingAssets.WriteText(provider, work, scene.lines), EndingAssets.WriteAudioBank(work, "BVA2", AssetKind.EndingVoices, "ending-voices.bin", 1, scene.voices),
            EndingAssets.WriteAudioBank(work, "ESX1", AssetKind.EndingSfx, "ending-sfx.bin", 2, scene.sfx) };
        assets.AddRange(bgms);
        Console.WriteLine($"Imported 11 ending scripts ({scene.pages.Count} pages), {scene.panels.Count} panels, {scene.lines.Count} lines, {scene.voices.Count} voices, {scene.sfx.Count} SFX, {bgms.Count} BGMs, {extraClips.Count} extra clips.");
        return assets;
    }
    internal static void Verify(Stream pak, PakIndex index)
    {
        var banks = index.Entries.Where(e => (uint)e.Kind is >= 54 and <= 58).ToArray();
        if (banks.Length == 0) return;
        if (banks.Length != 5 || Enumerable.Range(54, 5).Any(k => banks.Count(e => (uint)e.Kind == k && e.Id == 0) != 1))
            throw new InvalidDataException("Incomplete ending banks.");
        EndingAssets.VerifyBanks(pak, index, out int panels, out int lines, out int voices, out int sounds);
        var entry = banks.Single(e => e.Kind == AssetKind.EndingScripts);
        if (entry.Size < 184 || entry.Param0 != 11) throw new InvalidDataException("Invalid ending scripts size.");
        pak.Position = checked((long)entry.Offset); using var r = new BinaryReader(pak, Encoding.ASCII, true);
        if (!r.ReadBytes(4).AsSpan().SequenceEqual("ENS1"u8) || r.ReadUInt16() != 11) throw new InvalidDataException("Invalid ending scripts header.");
        int count = r.ReadUInt16();
        if (entry.Param1 != count || entry.Size != 184UL + 16UL * (uint)count) throw new InvalidDataException("Invalid ending page count.");
        int next = 0; var ends = new HashSet<int>();
        for (int i = 0; i < 11; i++)
        {
            byte ue = r.ReadByte(), heading = r.ReadByte(); int first = r.ReadUInt16(), n = r.ReadUInt16();
            int title = r.ReadUInt16(), call = r.ReadUInt16(), voice = r.ReadUInt16(), headingLine = r.ReadUInt16(), reserved = r.ReadUInt16();
            if (ue != Endings[i].Ue || heading != Endings[i].Heading || first != next || n == 0 || first + n > count ||
                title == 0 || title > lines || call == 0 || call > lines || voice > voices || headingLine == 0 || headingLine > lines || reserved != 0)
                throw new InvalidDataException("Invalid ending entry.");
            next += n; ends.Add(next - 1);
        }
        if (next != count) throw new InvalidDataException("Incomplete ending pages.");
        for (int i = 0; i < count; i++)
        {
            int panel = r.ReadUInt16(), reel = r.ReadByte(), flags = r.ReadByte(), clip = r.ReadUInt16(), line = r.ReadUInt16();
            int voice = r.ReadUInt16(), ticks = r.ReadUInt16(), bgm = r.ReadUInt16(), sfx = r.ReadByte(), y = r.ReadByte();
            if (panel > panels || line > lines || voice > voices || sfx > sounds || (flags & ~31) != 0 || y > 80 ||
                (y != 0 && y < 20) || (clip == 0 && reel != 0) || (panel != 0 && clip != 0) ||
                (clip != 0 && !index.Cues.Any(c => c.ReelId == reel && c.ClipId == clip)) ||
                (bgm != 0 && bgm != 0xffff && (!EndingAssets.BgmTracks.Any(t => t.Id == bgm) ||
                    !index.Entries.Any(e => e.Kind == AssetKind.AudioPcm && e.Id == EndingAssets.BgmBase + bgm))) ||
                ((flags & 2) == 0 && ticks != 0) || ((flags & 2) != 0 && ticks == 0) || (ends.Contains(i) && (flags & 4) == 0))
                throw new InvalidDataException("Invalid ending page.");
        }
    }
}

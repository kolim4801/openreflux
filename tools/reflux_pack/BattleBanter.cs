using System.Text;
using System.Text.RegularExpressions;
using CUE4Parse.FileProvider;
using Newtonsoft.Json.Linq;

namespace RefluxPack;

internal static class BattleBanter
{
    internal const int Width = 800, Height = 68, MaxLines = 1024;
    private static readonly string[] Tables = ["Battle", "System", "Bar_Femme", "Past"];

    private enum EventKind : byte
    {
        BattleStart = 1, BottleWait = 2, BottleConfirm = 3, BottleChange = 4,
        TrickWait = 5, TrickCard = 6, GlassWait = 7, GlassSelected = 8, Cheers = 9,
        FamRule = 10, DuelWin = 11, DuelDraw = 12, DuelLose = 13,
        SysStartup = 14, SysNewGame, SysContinue, SysPause, SysSettings, SysExit, BarGreeting, PaintingLine
    }

    // Positions match rfx_card_id and rfx_rule_id in openreflux_bridge.h.
    private static readonly string[] Cards = ["", "CHECK", "COOLDOWN", "DEMONBLESSING", "HEAVENHELL",
        "DOPING", "RESETSHOT", "DEMONSLIVER", "BADBUZZ", "TWOHAND", "MADNESSBELL", "BREAKTHROUGH", "PUKEYKISS"];
    private static readonly string[] Rules = ["", "DOUBLE", "TRIPLE", "CHASER", "SPIRYTUS", "ASTARQUIL",
        "CHAOS", "SUDDENDEATH", "FOG", "ARMAGEDDON", "LIMIT", "DECREE", "HANGOVER", "TAX", "BLESS", "LAST"];
    private sealed record Line(string Key, EventKind Kind, byte SubId, byte Min, byte Max,
                               string[] Languages, JArray Text, string Fallback);

    private static (EventKind Kind, byte SubId) Classify(string table, string key)
    {
        if (table == "System")
            return (key.Split('_') is ["SYS", var action, _, ..] ? action switch
            {
                "STARTUP" => EventKind.SysStartup,
                "NEWGAME" => EventKind.SysNewGame,
                "CONTINUE" => EventKind.SysContinue,
                "POSE" => EventKind.SysPause,
                "SETTINGS" => EventKind.SysSettings,
                "EXIT" => EventKind.SysExit,
                _ => 0
            } : 0, 0);
        if (table == "Bar_Femme")
            return (key.StartsWith("BAR_F_START", StringComparison.Ordinal) ||
                    key.StartsWith("BAR_F_NEXTBATTLE", StringComparison.Ordinal) ? EventKind.BarGreeting : 0, 0);
        if (table != "Battle" || !key.StartsWith("BATTLE_", StringComparison.Ordinal)) return default;

        var parts = key.Split('_', 4);
        string name = parts.Length > 2 ? parts[2] : "";
        return parts[1] switch
        {
            "BOTTLE" => (EventKind.BottleWait, 0),
            "B-CONFIRM" => (EventKind.BottleConfirm, 0),
            "B-CANCEL" => (EventKind.BottleChange, 0),
            "D-TRICK" => (EventKind.TrickWait, 0),
            "TRICK" => (EventKind.TrickCard, (byte)Math.Max(0, Array.IndexOf(Cards, name))),
            "B-CHOICE" => (EventKind.GlassWait, 0),
            "CHEERS" => (EventKind.Cheers, 0),
            "F-TRICK" => (EventKind.FamRule, (byte)Math.Max(0, Array.IndexOf(Rules, name))),
            "WIN" => (EventKind.DuelWin, 0),
            "DRAW" => (EventKind.DuelDraw, 0),
            "LOSE" or "GAMEOVER" => (EventKind.DuelLose, 0),
            var part when part.StartsWith("PHASE", StringComparison.Ordinal) ||
                          part.StartsWith("START", StringComparison.Ordinal) => (EventKind.BattleStart, 0),
            var part when part.StartsWith("GLASS", StringComparison.Ordinal) =>
                (key.Contains("SELECT", StringComparison.Ordinal) ? EventKind.GlassSelected : EventKind.GlassWait, 0),
            "D-HIGH" or "D-LOW" => default,
            _ => (EventKind.BattleStart, 0)
        };
    }

    public static List<PackAsset> Import(DefaultFileProvider provider, string work)
    {
        try
        {
            string? TextAt(JArray text, int i) => i >= 0 && i < text.Count ? (string?)text[i] : null;

            var candidates = new List<Line>();
            foreach (string source in Tables)
            {
                try
                {
                    string table = $"DA_LocalizeTextData_{source}";
                    var asset = provider.LoadPackage($"PUKEY_GODDESS_SHOT_TRICK/Content/Bacchus/Text/{table}.uasset")
                        .GetExports().Single(e => e.Name == table);
                    JArray Read(string name) => BarLayout.Property(asset, name) as JArray
                        ?? throw new InvalidDataException($"Missing {table} property {name}.");
                    var tableLanguages = Read("Languages").Values<string>().ToArray();
                    int english = Array.IndexOf(tableLanguages, "en");
                    var entries = Read("LocalizeTexts").OfType<JObject>()
                        .Where(row => row["Key"]?.Type == JTokenType.String && row["Texts"] is JArray)
                        .ToLookup(row => (string)row["Key"]!, row => (JArray)row["Texts"]!, StringComparer.Ordinal);
                    var keys = source == "Past" ? PaintingScenes.DialogueKeys(provider) : entries.Select(group => group.Key).ToArray();
                    for (int i = 0; i < keys.Length; i++)
                    {
                        string key = keys[i];
                        var (kind, subId) = source == "Past" && key.StartsWith("PAST_", StringComparison.Ordinal)
                            ? (EventKind.PaintingLine, checked((byte)(i + 1))) : Classify(source, key);
                        if (kind == 0 || entries[key].FirstOrDefault() is not JArray text) continue;
                        string? fallback = TextAt(text, english);
                        if (string.IsNullOrWhiteSpace(fallback))
                            fallback = text.Values<string>().FirstOrDefault(value => !string.IsNullOrWhiteSpace(value));
                        if (fallback == null) continue;
                        (byte Min, byte Max) stages = Regex.Match(key, "_PHASE([0-9]{3})_").Groups[1].Value switch
                        {
                            "010" => (1, 1), "020" => (2, 2), "030" => (3, 3), "040" => (4, 5), "999" => (5, 5),
                            _ => (1, 5)
                        };
                        candidates.Add(new Line(key, kind, subId, stages.Min, stages.Max, tableLanguages, text, fallback));
                    }
                }
                catch (Exception ex) when (ex is KeyNotFoundException or InvalidOperationException || OriginalAudio.ReadFailure(ex))
                { Warn(source, ex); }
            }

            work = Directory.CreateDirectory(Path.Combine(work, "battle-banter")).FullName;
            var voices = new List<string>();
            var rows = new List<Line>();
            foreach (var row in candidates.OrderBy(r => r.Kind).ThenBy(r => r.SubId).ThenBy(r => r.Min)
                         .ThenBy(r => r.Key, StringComparer.Ordinal))
            {
                try
                {
                    string voiceKey = row.Key.StartsWith("SYS_SETTINGS_", StringComparison.Ordinal) &&
                        row.Key.EndsWith("_TEXT", StringComparison.Ordinal) ? row.Key[..^5] : row.Key;
                    string pcm;
                    if (voiceKey.StartsWith("BATTLE_TRICK_PUKEYKISS_", StringComparison.Ordinal))
                    {
                        try { pcm = OriginalAudio.DecodePcm(provider, "SE", voiceKey, work, 1); }
                        catch (Exception ex) when (ex is KeyNotFoundException || OriginalAudio.ReadFailure(ex))
                        { pcm = OriginalAudio.DecodePcm(provider, "Voice", voiceKey, work, 1); }
                    }
                    else
                        pcm = OriginalAudio.DecodePcm(provider, "Voice", voiceKey, work, 1);
                    if (!HasSignal(pcm)) continue;
                    voices.Add(pcm);
                    rows.Add(row);
                }
                catch (Exception ex) when (ex is KeyNotFoundException || OriginalAudio.ReadFailure(ex))
                { Warn(row.Key, ex); }
            }
            if (rows.Count == 0) return [];
            if (rows.Count > MaxLines) throw new InvalidDataException("Too many battle banter lines.");

            var locales = new List<PackAsset>();
            var languages = rows.SelectMany(row => row.Languages).Distinct(StringComparer.Ordinal).ToArray();
            for (int i = 0; i < languages.Length; i++)
            {
                if (languages[i] is not { Length: <= 8 } lang || !ReactionSubtitles.IsLanguage(lang))
                    continue;
                try
                {
                    string[] captions = rows.Select(row => TextAt(row.Text, Array.IndexOf(row.Languages, lang)) is { } caption &&
                        !string.IsNullOrWhiteSpace(caption) ? caption : row.Fallback).ToArray();
                    locales.Add(BarDialogue.Render(work, lang, (uint)i, captions, AssetKind.BattleBanterText));
                }
                catch (Exception ex) when (OriginalAudio.ReadFailure(ex) || ex is ArgumentException or OverflowException)
                { Warn(lang, ex); }
            }
            if (locales.Count == 0) return [];

            const string tableName = "battle-banter.bin", textName = "battle-banter-text.bin";
            string tablePath = Path.Combine(work, tableName), textPath = Path.Combine(work, textName);
            using (var writer = new BinaryWriter(File.Create(tablePath)))
            {
                writer.Write("BBT1"u8); writer.Write(checked((ushort)rows.Count)); writer.Write((ushort)0);
                for (int i = 0; i < rows.Count; i++)
                {
                    var row = rows[i];
                    writer.Write((byte)row.Kind); writer.Write(row.SubId); writer.Write(row.Min); writer.Write(row.Max);
                    writer.Write(checked((ushort)(i + 1))); writer.Write((ushort)0);
                }
            }
            using (var writer = new BinaryWriter(File.Create(textPath)))
            {
                writer.Write("BTL1"u8); writer.Write((uint)locales.Count); writer.Write(0u);
                uint offset = checked((uint)(12 + locales.Count * 16));
                foreach (var locale in locales)
                {
                    byte[] name = new byte[8];
                    Encoding.ASCII.GetBytes(locale.Name, name);
                    uint length = checked((uint)new FileInfo(locale.Path).Length);
                    writer.Write(name); writer.Write(offset); writer.Write(length);
                    offset = checked(offset + length);
                }
                foreach (var locale in locales)
                {
                    using var data = File.OpenRead(locale.Path);
                    data.CopyTo(writer.BaseStream);
                }
            }
            var bank = EndingAssets.WriteAudioBank(work, "BVA2", AssetKind.BattleBanterVoices, "battle-banter-voices.bin", 1, voices);
            int langCount = locales.Count;
            Console.WriteLine($"Imported {voices.Count} battle banter lines ({rows.Count} triggers) in {langCount} languages.");
            return [new(AssetKind.BattleBanterTable, 0, tableName, 0, 0, tablePath),
                    new(AssetKind.BattleBanterText, 0, textName, Width, Height, textPath), bank];
        }
        catch (Exception ex) when (ex is KeyNotFoundException or ArgumentException or OverflowException || OriginalAudio.ReadFailure(ex))
        { Warn("import", ex); return []; }
    }

    private static void Warn(string context, Exception ex) =>
        Console.Error.WriteLine($"Warning: Battle banter {context}: {ex.GetBaseException().Message.Split('\n', 2)[0]}");

    private static bool HasSignal(string pcm)
    {
        using var audio = File.OpenRead(pcm);
        Span<byte> buffer = stackalloc byte[4096];
        int read;
        while ((read = audio.Read(buffer)) != 0)
            if (buffer[..read].ContainsAnyExcept((byte)0)) return true;
        return false;
    }

    public static void Verify(Stream pak, PakIndex index)
    {
        var banks = index.Entries.Where(e => e.Kind is AssetKind.BattleBanterTable or AssetKind.BattleBanterText
            or AssetKind.BattleBanterVoices).OrderBy(e => e.Kind).ToArray();
        if (banks.Length == 0) return;
        if (banks.Length != 3 || banks[0].Kind != AssetKind.BattleBanterTable ||
            banks[1].Kind != AssetKind.BattleBanterText || banks[2].Kind != AssetKind.BattleBanterVoices ||
            banks.Any(e => e.Id != 0))
            throw new InvalidDataException("Incomplete battle banter banks.");
        TocEntry table = banks[0], text = banks[1], voices = banks[2];
        using var reader = new BinaryReader(pak, Encoding.ASCII, leaveOpen: true);
        void Header(TocEntry entry, ReadOnlySpan<byte> magic, uint minimum, uint param0, uint param1)
        {
            if (entry.Size < minimum || entry.Offset > (ulong)pak.Length || entry.Size > (ulong)pak.Length - entry.Offset ||
                entry.Param0 != param0 || entry.Param1 != param1)
                throw new InvalidDataException($"Invalid battle banter entry {entry.Name}.");
            pak.Position = (long)entry.Offset;
            if (!reader.ReadBytes(4).AsSpan().SequenceEqual(magic))
                throw new InvalidDataException($"Invalid battle banter signature in {entry.Name}.");
        }

        Header(voices, "BVA2"u8, 8, 48000, 1);
        int voiceCount = reader.ReadUInt16();
        ulong next = 8UL + 12UL * (uint)voiceCount;
        if (reader.ReadUInt16() != 0 || voiceCount is < 1 or > MaxLines || next > voices.Size)
            throw new InvalidDataException("Invalid battle banter voice count.");
        for (int i = 0; i < voiceCount; i++)
        {
            uint offset = reader.ReadUInt32(), size = reader.ReadUInt32(), frames = reader.ReadUInt32();
            if (offset != next || size == 0 || 2UL * frames != size || (ulong)offset + size > voices.Size)
                throw new InvalidDataException("Invalid battle banter voice bounds.");
            next += size;
        }
        if (next != voices.Size) throw new InvalidDataException("Unexpected battle banter voice payload.");

        Header(table, "BBT1"u8, 8, 0, 0);
        int rowCount = reader.ReadUInt16();
        if (reader.ReadUInt16() != 0 || rowCount is < 1 or > MaxLines || table.Size != 8UL + 8UL * (uint)rowCount)
            throw new InvalidDataException("Invalid battle banter trigger count.");
        for (int i = 0; i < rowCount; i++)
        {
            byte kind = reader.ReadByte(); reader.ReadByte();
            byte min = reader.ReadByte(), max = reader.ReadByte();
            ushort voice = reader.ReadUInt16(), flags = reader.ReadUInt16();
            if (kind < (byte)EventKind.BattleStart || kind > (byte)EventKind.PaintingLine ||
                min < 1 || min > max || max > 5 || voice < 1 || voice > voiceCount || flags != 0)
                throw new InvalidDataException("Invalid battle banter trigger.");
        }

        Header(text, "BTL1"u8, 12, Width, Height);
        uint langCount = reader.ReadUInt32();
        next = 12UL + 16UL * langCount;
        if (reader.ReadUInt32() != 0 || langCount == 0 || next > text.Size)
            throw new InvalidDataException("Invalid battle banter language count.");
        var languages = new HashSet<string>(StringComparer.Ordinal);
        for (uint i = 0; i < langCount; i++)
        {
            string lang = Encoding.ASCII.GetString(reader.ReadBytes(8)).TrimEnd('\0');
            uint offset = reader.ReadUInt32(), size = reader.ReadUInt32();
            if (!ReactionSubtitles.IsLanguage(lang) || !languages.Add(lang) || offset != next ||
                (ulong)offset + size > text.Size || size > int.MaxValue)
                throw new InvalidDataException("Invalid battle banter language descriptor.");
            long resume = pak.Position;
            BarDialogue.VerifyCaptionAsset(pak, text with { Name = lang, Offset = text.Offset + offset, Size = size },
                voiceCount, Width, Height);
            pak.Position = resume;
            next += size;
        }
        if (next != text.Size) throw new InvalidDataException("Unexpected battle banter text payload.");
    }
}

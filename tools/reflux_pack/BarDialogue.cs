using System.Buffers.Binary;
using System.Globalization;
using CUE4Parse.FileProvider;
using Newtonsoft.Json.Linq;

namespace RefluxPack;

internal static class BarDialogue
{
    private const string Root = "PUKEY_GODDESS_SHOT_TRICK/Content/Bacchus";
    private const string Table = "DA_LocalizeTextData_BarTalk";
    private const string Script = "CS_Search_BarDrinkTalk";
    private const int Width = 896;
    private const int Height = 112;
    private const int CaseSize = 8;
    private const int MaxCases = 32;
    private const int MaxLines = 255;

    private readonly record struct Case(byte Level, byte TableLevel, byte Required, byte Excluded,
                                         ushort First, ushort Count);

    public static List<PackAsset> Import(DefaultFileProvider provider, string work, out List<SourceClip> motions)
    {
        motions = [];
        try
        {
            var (cases, exchanges, keys, poses) = ReadRoutes(provider);
            var (languages, lines) = ReadText(provider, Table, keys.Keys);
            int requiredVoiceCount = keys.Count;
            var extraKeys = new Dictionary<string, byte>(keys, StringComparer.Ordinal);
            var extraPoses = new Dictionary<byte, string?>(poses);
            PackAsset? keyDialogue = KeyDialogue.Import(provider, work, extraKeys, extraPoses);
            if (keyDialogue != null)
            {
                try
                {
                    var (eventLanguages, eventLines) = ReadText(provider, KeyDialogue.Table,
                        extraKeys.Keys.Where(key => !keys.ContainsKey(key)));
                    if (!eventLanguages.SequenceEqual(languages))
                        throw new InvalidDataException("Bar and event dialogue use different language slots.");
                    foreach (var item in eventLines) lines.Add(item.Key, item.Value);
                    keys = extraKeys;
                    poses = extraPoses;
                }
                catch (Exception ex) when (OriginalAudio.ReadFailure(ex))
                {
                    Console.Error.WriteLine($"Warning: Chapter key captions: {ex.GetBaseException().Message.Split('\n', 2)[0]}");
                    keyDialogue = null;
                }
            }

            var assets = new List<PackAsset>();
            for (int i = 0; i < languages.Length; i++)
            {
                string language = languages[i]!;
                try
                {
                    var text = keys.OrderBy(row => row.Value).Select(row => (string?)lines[row.Key]?[i]
                        ?? throw new InvalidDataException($"Missing bar text in {language}.")).ToArray();
                    assets.Add(Render(work, language, (uint)i + 1, text));
                }
                catch (Exception ex) when (OriginalAudio.ReadFailure(ex))
                {
                    Console.Error.WriteLine($"Warning: Bar dialogue {language}: {ex.GetBaseException().Message.Split('\n', 2)[0]}");
                }
            }
            if (!assets.Any(asset => asset.Name == "en"))
                throw new InvalidDataException("Missing English fallback for original bar dialogue.");
            string routePath = Path.Combine(work, "bar-dialogue.bin");
            using (var writer = new BinaryWriter(File.Create(routePath)))
            {
                writer.Write("BDR1"u8);
                writer.Write(checked((byte)cases.Count));
                writer.Write(checked((byte)keys.Count));
                writer.Write(checked((ushort)exchanges.Count));
                foreach (var row in cases)
                {
                    writer.Write(row.Level);
                    writer.Write(row.TableLevel);
                    writer.Write(row.Required);
                    writer.Write(row.Excluded);
                    writer.Write(row.First);
                    writer.Write(row.Count);
                }
                foreach (var (first, second) in exchanges)
                {
                    writer.Write(first);
                    writer.Write(second);
                }
            }
            assets.Add(new PackAsset(AssetKind.BarDialogueRoutes, 0, "bar-dialogue.bin", 0, 0, routePath));
            if (keyDialogue != null) assets.Add(keyDialogue);
            if (BarDialogueVoice.Import(provider, work, keys.OrderBy(row => row.Value).Select(row => row.Key).ToArray(),
                                        requiredVoiceCount) is { } speech)
                assets.Add(speech);
            if (BarMotion.Import(provider, work, keys.Count, poses, out motions) is { } motionMap)
                assets.Add(motionMap);
            Console.WriteLine($"Imported {exchanges.Count} installed bar exchanges from {keys.Count} lines in {assets.Count(asset => asset.Kind == AssetKind.BarDialogueText)} languages.");
            return assets;
        }
        catch (Exception ex) when (OriginalAudio.ReadFailure(ex) || ex is ArgumentException or OverflowException)
        {
            Console.Error.WriteLine($"Warning: Original bar dialogue: {ex.GetBaseException().Message.Split('\n', 2)[0]}");
            return [];
        }
    }

    private static (string[] Languages, Dictionary<string, JArray?> Lines) ReadText(
        DefaultFileProvider provider, string table, IEnumerable<string> requested)
    {
        var keys = requested.ToHashSet(StringComparer.Ordinal);
        var asset = provider.LoadPackage($"{Root}/Text/{table}.uasset").GetExports().Single(a => a.Name == table);
        JArray Array(string name) =>
            JObject.FromObject(asset.Properties.Single(p => p.Name.Text == name))["Tag"] as JArray
            ?? throw new InvalidDataException($"Missing dialogue property {name}.");
        var languages = Array("Languages").Values<string>().ToArray();
        var lines = Array("LocalizeTexts").OfType<JObject>()
            .Where(row => (string?)row["Key"] is string key && keys.Contains(key))
            .ToDictionary(row => (string)row["Key"]!, row => (JArray?)row["Texts"], StringComparer.Ordinal);
        if (lines.Count != keys.Count || lines.Values.Any(row => row?.Count != languages.Length) ||
            languages.Any(lang => lang == null || !ReactionSubtitles.IsLanguage(lang)) ||
            languages.Distinct(StringComparer.Ordinal).Count() != languages.Length)
            throw new InvalidDataException($"Invalid language slots in {table}.");
        return (languages.Select(lang => lang!).ToArray(), lines);
    }

    private static (List<Case>, List<(byte, byte)>, Dictionary<string, byte>, Dictionary<byte, string?>)
        ReadRoutes(DefaultFileProvider provider)
    {
        var objects = provider.LoadPackage($"{Root}/EventScript/Search/{Script}.uasset")
            .GetExports().Select(asset => JObject.FromObject(asset)).ToArray();
        JObject Resolve(JToken reference)
        {
            string? path = (string?)reference["ObjectPath"], name = (string?)reference["ObjectName"];
            if (path == null || name == null || !path.StartsWith($"/Game/Bacchus/EventScript/Search/{Script}.", StringComparison.Ordinal) ||
                !int.TryParse(path.AsSpan(path.LastIndexOf('.') + 1), CultureInfo.InvariantCulture, out int index) ||
                index < 0 || index >= objects.Length || name.Split('\'')[0] != (string?)objects[index]["Type"])
                throw new InvalidDataException("Invalid local bar dialogue reference.");
            return objects[index];
        }

        IEnumerable<JObject> Children(JObject node, string key) =>
            ((JArray?)node["Properties"]?[key] ?? new JArray()).Select(Resolve);
        bool Is(JObject node, string type) => (string?)node["Type"] == type;

        var cases = new List<Case>();
        var exchanges = new List<(byte, byte)>();
        var keys = new Dictionary<string, byte>(StringComparer.Ordinal);
        var poses = new Dictionary<byte, string?>();
        var root = objects.Single(node => (string?)node["Name"] == Script);
        var dispatch = Children(root, "Commands").Single(node => Is(node, "CBS_Command_Switch"));
        foreach (var branch in Children(dispatch, "Cases"))
        {
            byte level = 0, tableLevel = 0, required = 0, excluded = 0;
            foreach (var condition in Children(branch, "Conditions"))
            {
                var props = condition["Properties"];
                string? type = (string?)condition["Type"], op = (string?)props?["Op"];
                bool negate = (bool?)props?["bNegate"] ?? false;
                byte flag = type switch
                {
                    "BCS_ChobiCondition_GameLevel" when op == null && !negate => 0,
                    "BCS_ChobiCondition_FamTableLevel" when op == "ECBS_CompareOp::GreaterOrEqual" && !negate => 0,
                    "BCS_ChobiCondition_ChallengeMode" => 1,
                    "BCS_ChobiCondition_EverAcquiredKey" when (string?)props?["KeyItemID"] == "KEY_SILVER" => 2,
                    "BCS_ChobiCondition_TipAcquired" when (string?)props?["ID"] == "Memo010" => 4,
                    "BCS_ChobiCondition_TipAcquired" when (string?)props?["ID"] == "LustSoul" => 8,
                    _ => throw new InvalidDataException($"Unsupported bar dialogue condition {type}.")
                };
                if (type == "BCS_ChobiCondition_GameLevel") level = (byte?)props?["Value"] ?? 1;
                if (type == "BCS_ChobiCondition_FamTableLevel") tableLevel = (byte?)props?["Value"] ?? 0;
                if (negate) excluded |= flag;
                else required |= flag;
            }

            ushort first = checked((ushort)exchanges.Count);
            var random = Children(branch, "Commands").SingleOrDefault(node => Is(node, "CBS_Command_Random"));
            if (random != null)
            {
                foreach (var candidate in Children(random, "Candidates"))
                {
                    if (!Is(candidate, "CBS_Command_Weight") || (int?)candidate["Properties"]?["Weight"] is > 1 or < 1)
                        throw new InvalidDataException("Unsupported bar dialogue candidate weight.");
                    var pair = new List<byte>(2);
                    string? pose = null;
                    foreach (var node in Children(candidate, "Commands"))
                    {
                        if (Is(node, "BCS_ChobiCommand_PlaySearchFamAnim"))
                            pose = (string?)node["Properties"]?["Anim"]?["Path"]?["AssetPathName"];
                        if (!Is(node, "BCS_ChobiCommand_Dialogue")) continue;
                        var text = node["Properties"]?["Text"];
                        string? key = (string?)text?["Key"];
                        if ((string?)text?["TableId"] != Table || string.IsNullOrEmpty(key))
                            throw new InvalidDataException("Unexpected original bar dialogue text reference.");
                        if (!keys.TryGetValue(key, out byte id))
                        {
                            id = checked((byte)(keys.Count + 1));
                            keys.Add(key, id);
                        }
                        if (!poses.TryAdd(id, pose) && poses[id] != pose) poses[id] = null;
                        pair.Add(id);
                    }
                    if (pair.Count != 2) throw new InvalidDataException("Bar dialogue exchange did not have two lines.");
                    exchanges.Add((pair[0], pair[1]));
                }
            }
            cases.Add(new Case(level, tableLevel, required, excluded, first, checked((ushort)(exchanges.Count - first))));
        }
        if (cases.Count is < 1 or > MaxCases || exchanges.Count == 0 || keys.Count is < 1 or > MaxLines)
            throw new InvalidDataException("Invalid original bar dialogue counts.");
        return (cases, exchanges, keys, poses);
    }

    internal static PackAsset Render(string work, string language, uint id, string[] text,
                                    AssetKind kind = AssetKind.BarDialogueText, ProloguePresentation? comic = null)
    {
        string prefix = kind switch
        {
            AssetKind.PrologueText => "prologue",
            AssetKind.TrickText => "trick-catalog",
            AssetKind.PaintingText => "painting",
            AssetKind.FirstVictoryText => "first-win",
            AssetKind.EndingText => "ending-text",
            AssetKind.BattleBanterText => "battle-banter-text",
            AssetKind.UiStrings => "ui-strings",
            _ => "bar-dialogue"
        };
        string name = $"{prefix}-{language}";
        string raw = Path.Combine(work, name + ".gray");
        string path = Path.Combine(work, name + ".bin");
        bool battle = kind == AssetKind.BattleBanterText;
        if (text.Length == 0 || text.Length > (battle ? BattleBanter.MaxLines : MaxLines))
            throw new InvalidDataException("Invalid dialogue caption count.");
        int width = battle ? BattleBanter.Width : Width;
        int height = battle ? BattleBanter.Height : Height;
        try
        {
            bool localFont = comic?.FontName is not null && language is not ("ja" or "zh-hans" or "zh-hant" or "ko" or "th");
            SubtitleRaster.Write(work, name, language, width, height, battle ? 30 : kind == AssetKind.PrologueText ? (comic is null ? 21 : localFont ? 36 : 28) : kind == AssetKind.TrickText ? 18 : kind == AssetKind.UiStrings ? 16 : 24,
                battle ? 2 : comic is null && kind != AssetKind.TrickText ? 5 : 7, text, localFont ? comic!.FontName : null, localFont ? comic!.FontDirectory : null,
                italic: comic is not null);
            using var raster = File.OpenRead(raw);
            using var output = new BinaryWriter(File.Create(path));
            output.Write("BDT1"u8);
            output.Write(checked((ushort)text.Length));
            output.Write((ushort)0);
            long index = output.BaseStream.Position;
            var offsets = new uint[text.Length + 1];
            output.BaseStream.Position += offsets.Length * 4;
            long payload = output.BaseStream.Position;
            byte[] frame = new byte[width * height];
            for (int i = 0; i < text.Length; i++)
            {
                raster.ReadExactly(frame);
                if (frame.Max() < 128 || frame.AsSpan(0, width).ContainsAnyExcept((byte)0) ||
                    frame.AsSpan(width * (height - 1), width).ContainsAnyExcept((byte)0))
                    throw new InvalidDataException($"A caption is blank or exceeds its raster (line {i + 1}).");
                offsets[i] = checked((uint)(output.BaseStream.Position - payload));
                for (int pos = 0; pos < frame.Length;)
                {
                    bool zero = frame[pos] == 0;
                    int count = 1;
                    while (count < 128 && pos + count < frame.Length && (frame[pos + count] == 0) == zero)
                        count++;
                    output.Write((byte)((zero ? 128 : 0) + count - 1));
                    if (!zero) output.Write(frame.AsSpan(pos, count));
                    pos += count;
                }
            }
            offsets[^1] = checked((uint)(output.BaseStream.Position - payload));
            output.BaseStream.Position = index;
            foreach (uint offset in offsets) output.Write(offset);
            return new PackAsset(kind, id, language, (uint)width, (uint)height, path);
        }
        finally
        {
            File.Delete(raw);
        }
    }

    public static void Verify(Stream pak, PakIndex index)
    {
        var routes = index.Entries.SingleOrDefault(e => e.Kind == AssetKind.BarDialogueRoutes);
        var captions = index.Entries.Where(e => e.Kind == AssetKind.BarDialogueText).ToArray();
        if (routes == null && captions.Length == 0) return;
        if (routes == null || routes.Id != 0 || routes.Param0 != 0 || routes.Param1 != 0 || routes.Size < 8)
            throw new InvalidDataException("Invalid bar dialogue route entry.");
        pak.Position = checked((long)routes.Offset);
        using var reader = new BinaryReader(pak, System.Text.Encoding.UTF8, leaveOpen: true);
        if (!reader.ReadBytes(4).AsSpan().SequenceEqual("BDR1"u8))
            throw new InvalidDataException("Invalid bar dialogue route signature.");
        byte cases = reader.ReadByte(), lines = reader.ReadByte();
        ushort exchanges = reader.ReadUInt16();
        if (cases is 0 or > MaxCases || lines == 0 || exchanges == 0 ||
            routes.Size != (ulong)(8 + cases * CaseSize + exchanges * 2))
            throw new InvalidDataException("Invalid bar dialogue route size.");
        int end = 0;
        for (int i = 0; i < cases; i++)
        {
            byte level = reader.ReadByte(), table = reader.ReadByte(), required = reader.ReadByte(), excluded = reader.ReadByte();
            ushort start = reader.ReadUInt16(), count = reader.ReadUInt16();
            if ((required | excluded) > 15 || (required & excluded) != 0 ||
                level > 6 || table > 6 || start != end || (end += count) > exchanges)
                throw new InvalidDataException("Invalid bar dialogue route branch.");
        }
        if (end != exchanges || reader.ReadBytes(exchanges * 2).Any(id => id == 0 || id > lines) ||
            !captions.Any(entry => entry.Name == "en") ||
            captions.Select(entry => entry.Name).Distinct(StringComparer.Ordinal).Count() != captions.Length)
            throw new InvalidDataException("Missing bar dialogue route or language data.");

        foreach (var entry in captions) VerifyCaptionAsset(pak, entry, lines);
    }

    internal static void VerifyCaptionAsset(Stream pak, TocEntry entry, int lines, int width = Width, int height = Height)
    {
        using var reader = new BinaryReader(pak, System.Text.Encoding.UTF8, leaveOpen: true);
        int header = 8 + (lines + 1) * 4;
        if (!ReactionSubtitles.IsLanguage(entry.Name) || entry.Param0 != width || entry.Param1 != height ||
            entry.Size <= (ulong)header || entry.Size > (ulong)header + (ulong)lines * (uint)(2 * width * height))
            throw new InvalidDataException("Invalid dialogue text entry.");
        pak.Position = checked((long)entry.Offset);
        byte[] data = reader.ReadBytes(checked((int)entry.Size));
        if (data.Length != (long)entry.Size || !data.AsSpan(0, 4).SequenceEqual("BDT1"u8) ||
            BinaryPrimitives.ReadUInt16LittleEndian(data.AsSpan(4)) != lines ||
            data[6] != 0 || data[7] != 0 || BinaryPrimitives.ReadUInt32LittleEndian(data.AsSpan(8)) != 0)
            throw new InvalidDataException("Invalid bar dialogue text signature or index.");
        int pos = header;
        for (int i = 1; i <= lines; i++)
        {
            uint offset = BinaryPrimitives.ReadUInt32LittleEndian(data.AsSpan(8 + i * 4));
            if (offset > data.Length - header || offset + header <= pos)
                throw new InvalidDataException("Invalid bar dialogue text row offset.");
            int endRow = checked((int)offset + header), pixels = 0;
            while (pos < endRow)
            {
                byte code = data[pos++];
                int count = (code & 127) + 1;
                pixels += count;
                if ((code & 128) == 0) pos += count;
            }
            if (pos != endRow || pixels != width * height)
                throw new InvalidDataException("Invalid bar dialogue text raster.");
        }
        if (pos != data.Length) throw new InvalidDataException("Unexpected data after bar text rows.");
    }
}

using System.Text;

namespace RefluxPack;

internal static class OriginalSearchSave
{
    private const int MaxSaveBytes = 16 * 1024 * 1024;
    private const byte BinaryStruct = 0x08, BoolTrue = 0x10;
    private static readonly UTF8Encoding Utf8 = new(false, true);
    private static readonly UnicodeEncoding Utf16 = new(false, false, true);

    internal sealed record Assignment(string Spot, string SoulId);
    internal sealed record SearchState(bool InProgress, bool? Win, int PlayerAlcohol, int RemainingSearchCount,
        int MaxSearchCount, IReadOnlyList<Assignment> Assignments);
    internal sealed record Snapshot(int SaveDataVersion, int ClearRoundIndex, int? GameLevel, int LevelWinCount,
        int ChallengeBattleRound, int Coins, int LP, int? PlayerLevel, int TotalXP, string? Difficulty,
        int OneNightCount, bool HasWonAgainstFam, bool BarDrinkBonusPending, int PersistentAlcoholMaxBonus,
        int? AlcoholMax, IReadOnlyList<int> UnlockedDrinkIds, IReadOnlyDictionary<int, int> SkillItemRanks,
        IReadOnlyDictionary<int, int> SeenSkillRanks, IReadOnlyList<int> AchievedEndingIds,
        IReadOnlyList<int> EndingIdsReachedThisRun, IReadOnlyList<string> AcquiredTipIds,
        IReadOnlyList<string> SeenPaintingIds, IReadOnlyList<string> OwnedKeyItemIds,
        IReadOnlyList<string> EverAcquiredKeyItemIds, IReadOnlyList<string> PendingNextRoundSoulIds,
        IReadOnlyList<string> RecentAcquiredSoulIds, IReadOnlyDictionary<string, int> AcquiredSoulCounts,
        SearchState? Search);
    private sealed record PropertyType(string Name, PropertyType[] Parameters);
    private sealed record Property(PropertyType Type, long Start, long End, byte Flags);

    internal static Snapshot Read(string path)
    {
        using var file = File.OpenRead(path);
        if (file.Length > MaxSaveBytes) throw new InvalidDataException("The search save exceeds the supported size.");
        using var reader = new BinaryReader(file);
        if (!reader.ReadBytes(4).AsSpan().SequenceEqual("GVAS"u8) || reader.ReadInt32() != 3)
            throw new InvalidDataException("Expected a version 3 GVAS save.");

        reader.ReadInt32(); // UE4 package version
        reader.ReadInt32(); // UE5 package version
        int major = reader.ReadUInt16(), minor = reader.ReadUInt16();
        reader.ReadUInt16(); // patch
        reader.ReadUInt32(); // changelist
        ReadString(reader, file.Length); // engine branch
        if (major != 5 || minor != 8 || reader.ReadInt32() != 3)
            throw new InvalidDataException("Expected UE 5.8 with optimized custom versions.");
        int versions = ReadCount(reader, file.Length, 1024);
        file.Position += 20L * versions;
        if (ReadString(reader, file.Length) != "/Script/Bacchus.BCS_SaveGame" || ReadByte(reader, file.Length) != 0)
            throw new InvalidDataException("Expected a tagged game save from the local installation.");

        var fields = ReadProperties(reader, file.Length);
        if (file.Length - file.Position != sizeof(int) || reader.ReadInt32() != 0)
            throw new InvalidDataException("Unexpected end marker for the saved game.");
        int N(string name) => Number(reader, fields, name);
        int? Optional(string name) => fields.ContainsKey(name) ? N(name) : null;
        int[] Ids(string name) => ReadArray(reader, fields, name, "IntProperty", ReadInt);
        string[] Names(string name) => ReadArray(reader, fields, name, "NameProperty", ReadName);
        Dictionary<int, int> Ranks(string name) => ReadMap(reader, fields, name, "IntProperty", ReadInt);
        if (Optional("GameLevel") is < 1 or > 5 || Optional("PlayerLevel") is < 1 or > 20)
            throw new InvalidDataException("Invalid saved game or player level.");
        return new Snapshot(N("SaveDataVersion"), N("ClearRoundIndex"), Optional("GameLevel"), N("LevelWinCount"),
            N("ChallengeBattleRound"), N("Coins"), N("LP"), Optional("PlayerLevel"), N("TotalXP"),
            ReadDifficulty(reader, fields), N("OneNightCount"), BooleanField(fields, "bHasWonAgainstFam") ?? false,
            BooleanField(fields, "bBarDrinkBonusPending") ?? false, N("PersistentAlcoholMaxBonus"), Optional("AlcoholMax"),
            Ids("UnlockedDrinkIDs"), Ranks("SkillItemRanks"), Ranks("SeenSkillRanks"), Ids("AchievedEndingIDs"),
            Ids("EndingIDsReachedThisRun"), Names("AcquiredTipIDs"), Names("SeenPaintingIDs"), Names("OwnedKeyItemIDs"),
            Names("EverAcquiredKeyItemIDs"), Names("PendingNextRoundSoulIDs"), Names("RecentAcquiredSoulIDs"),
            ReadMap(reader, fields, "AcquiredSoulCounts", "NameProperty", ReadName, StringComparer.OrdinalIgnoreCase),
            ReadSearch(reader, fields));
    }

    private static bool? BooleanField(Dictionary<string, Property> fields, string name)
    {
        if (!fields.TryGetValue(name, out var property)) return null;
        RequireType(property.Type, "BoolProperty", 0);
        if (property.Start != property.End || property.Flags is not (0 or BoolTrue))
            throw new InvalidDataException($"Invalid saved boolean {name}.");
        return property.Flags == BoolTrue;
    }

    private static string? ReadDifficulty(BinaryReader reader, Dictionary<string, Property> fields)
    {
        if (!fields.TryGetValue("Difficulty", out var property)) return null;
        var type = property.Type;
        var args = type.Parameters;
        bool isByte = type.Name == "ByteProperty";
        if (isByte ? args.Length > 1 : type.Name != "EnumProperty" || args.Length is < 1 or > 2)
            throw new InvalidDataException("Invalid saved difficulty type.");
        if (args.Length > 0)
        {
            if (args[0].Parameters.Length == 0) RequireType(args[0], "EBCS_Difficulty", 0);
            else RequireStruct(args[0], "EBCS_Difficulty");
        }
        if (args.Length == 2) RequireType(args[1], "ByteProperty", 0);
        reader.BaseStream.Position = property.Start;
        const string normal = "EBCS_Difficulty::Normal", hard = "EBCS_Difficulty::Hard";
        string value = isByte && property.End - property.Start == 1
            ? ReadByte(reader, property.End) switch { 0 => normal, 1 => hard, _ => throw new InvalidDataException("Unknown difficulty byte.") }
            : ReadString(reader, property.End);
        RequireEnd(reader, property.End);
        return value is normal or hard ? value : throw new InvalidDataException("Unknown saved difficulty.");
    }

    private static SearchState? ReadSearch(BinaryReader reader, Dictionary<string, Property> root)
    {
        if (!root.TryGetValue("SearchState", out var state)) return null;
        RequireType(state.Type, "StructProperty", 1);
        if (state.Flags != 0) throw new InvalidDataException("Expected a tagged search state.");
        RequireStruct(state.Type.Parameters[0], "BCS_SearchSaveState");
        reader.BaseStream.Position = state.Start;
        var fields = ReadProperties(reader, state.End);
        RequireEnd(reader, state.End);

        var assignments = new List<Assignment>();
        if (fields.TryGetValue("SoulAssignments", out var property))
        {
            RequireType(property.Type, "ArrayProperty", 1);
            RequireType(property.Type.Parameters[0], "StructProperty", 1);
            RequireStruct(property.Type.Parameters[0].Parameters[0], "BCS_SearchSavedSoulAssignment");
            reader.BaseStream.Position = property.Start;
            int count = ReadCount(reader, property.End, 128);
            var spots = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
            for (int i = 0; i < count; ++i)
            {
                var entry = ReadProperties(reader, property.End);
                long next = reader.BaseStream.Position;
                string spot = Name(reader, entry, "SpotName"), soul = Name(reader, entry, "SoulID");
                if (!spots.Add(spot)) throw new InvalidDataException("Duplicate spot in search assignments.");
                assignments.Add(new Assignment(spot, soul));
                reader.BaseStream.Position = next;
            }
            RequireEnd(reader, property.End);
        }
        int remaining = Number(reader, fields, "RemainingSearchCount"), max = Number(reader, fields, "MaxSearchCount");
        if (remaining < 0 || max < 0 || remaining > max) throw new InvalidDataException("Invalid saved search counts.");
        return new SearchState(BooleanField(fields, "bInProgress") ?? false, BooleanField(fields, "bWin"),
            Number(reader, fields, "PlayerAlcohol"), remaining, max, assignments);
    }

    private static Dictionary<T, int> ReadMap<T>(BinaryReader reader, Dictionary<string, Property> fields,
        string name, string keyType, Func<BinaryReader, long, T> readKey, IEqualityComparer<T>? comparer = null) where T : notnull
    {
        var result = new Dictionary<T, int>(comparer);
        if (!fields.TryGetValue(name, out var property)) return result;
        RequireType(property.Type, "MapProperty", 2);
        RequireType(property.Type.Parameters[0], keyType, 0);
        RequireType(property.Type.Parameters[1], "IntProperty", 0);
        reader.BaseStream.Position = property.Start;
        if (ReadCount(reader, property.End, 256) != 0)
            throw new InvalidDataException($"Unexpected removed keys in {name}.");
        int count = ReadCount(reader, property.End, 256);
        for (int i = 0; i < count; ++i)
        {
            T key = readKey(reader, property.End);
            int value = ReadInt(reader, property.End);
            if (value < 0 || (name == "AcquiredSoulCounts" && value == 0) || !result.TryAdd(key, value))
                throw new InvalidDataException($"Invalid or duplicate entry in {name}.");
        }
        RequireEnd(reader, property.End);
        return result;
    }

    private static T[] ReadArray<T>(BinaryReader reader, Dictionary<string, Property> fields,
        string name, string elementType, Func<BinaryReader, long, T> readElement)
    {
        if (!fields.TryGetValue(name, out var property)) return [];
        RequireType(property.Type, "ArrayProperty", 1);
        RequireType(property.Type.Parameters[0], elementType, 0);
        reader.BaseStream.Position = property.Start;
        var result = new T[ReadCount(reader, property.End, 256)];
        for (int i = 0; i < result.Length; ++i) result[i] = readElement(reader, property.End);
        RequireEnd(reader, property.End);
        return result;
    }

    private static int Number(BinaryReader reader, Dictionary<string, Property> fields, string name)
    {
        if (!fields.TryGetValue(name, out var property)) return 0;
        RequireType(property.Type, "IntProperty", 0);
        reader.BaseStream.Position = property.Start;
        int value = ReadInt(reader, property.End);
        RequireEnd(reader, property.End);
        if (value < 0) throw new InvalidDataException($"Negative saved value for {name}.");
        return value;
    }

    private static string Name(BinaryReader reader, Dictionary<string, Property> fields, string name)
    {
        if (!fields.TryGetValue(name, out var property)) throw new InvalidDataException($"Missing saved field {name}.");
        RequireType(property.Type, "NameProperty", 0);
        reader.BaseStream.Position = property.Start;
        string value = ReadName(reader, property.End);
        RequireEnd(reader, property.End);
        return value;
    }

    private static string ReadName(BinaryReader reader, long end)
    {
        string value = ReadString(reader, end);
        return !string.IsNullOrWhiteSpace(value) ? value : throw new InvalidDataException("Empty saved name.");
    }

    private static Dictionary<string, Property> ReadProperties(BinaryReader reader, long end)
    {
        var properties = new Dictionary<string, Property>(StringComparer.Ordinal);
        while (true)
        {
            string name = ReadString(reader, end);
            if (name == "None") return properties;
            PropertyType type = ReadType(reader, end, 0);
            int bytes = ReadInt(reader, end);
            byte flags = ReadByte(reader, end);
            long start = reader.BaseStream.Position;
            bool supported = flags == 0 || (flags == BoolTrue && type.Name == "BoolProperty") ||
                             (flags == BinaryStruct && type.Name == "StructProperty");
            if (name.Length == 0 || bytes < 0 || bytes > end - start || !supported ||
                !properties.TryAdd(name, new Property(type, start, start + bytes, flags)))
                throw new InvalidDataException($"Invalid tag for saved field {name}.");
            reader.BaseStream.Position = start + bytes;
        }
    }

    private static PropertyType ReadType(BinaryReader reader, long end, int depth)
    {
        if (depth > 8) throw new InvalidDataException("The saved property type is nested too deeply.");
        string name = ReadString(reader, end);
        var parameters = new PropertyType[ReadCount(reader, end, 8)];
        for (int i = 0; i < parameters.Length; ++i) parameters[i] = ReadType(reader, end, depth + 1);
        return new PropertyType(name, parameters);
    }

    private static void RequireStruct(PropertyType type, string name)
    {
        RequireType(type, name, 1);
        RequireType(type.Parameters[0], "/Script/Bacchus", 0);
    }

    private static void RequireType(PropertyType type, string name, int parameters)
    {
        if (type.Name != name || type.Parameters.Length != parameters)
            throw new InvalidDataException($"Expected saved type {name}.");
    }

    private static void RequireEnd(BinaryReader reader, long end)
    {
        if (reader.BaseStream.Position != end) throw new InvalidDataException("Unexpected bytes in a saved field.");
    }

    private static int ReadCount(BinaryReader reader, long end, int maximum)
    {
        int value = ReadInt(reader, end);
        if (value < 0 || value > maximum) throw new InvalidDataException("A saved collection exceeds the supported size.");
        return value;
    }

    private static int ReadInt(BinaryReader reader, long end)
    {
        if (end - reader.BaseStream.Position < sizeof(int)) throw new EndOfStreamException("Truncated saved value.");
        return reader.ReadInt32();
    }

    private static byte ReadByte(BinaryReader reader, long end)
    {
        if (reader.BaseStream.Position >= end) throw new EndOfStreamException("Truncated saved tag.");
        return reader.ReadByte();
    }

    private static string ReadString(BinaryReader reader, long end)
    {
        int length = ReadInt(reader, end);
        if (length == 0) return string.Empty;
        long bytes = length < 0 ? -2L * length : length;
        if (bytes > 4096 || bytes > end - reader.BaseStream.Position)
            throw new InvalidDataException("Invalid saved string length.");
        byte[] raw = new byte[(int)bytes];
        reader.BaseStream.ReadExactly(raw);
        string value = (length < 0 ? Utf16 : (Encoding)Utf8).GetString(raw);
        if (value[^1] != '\0' || value.AsSpan(0, value.Length - 1).Contains('\0'))
            throw new InvalidDataException("Invalid saved string terminator.");
        return value[..^1];
    }
}

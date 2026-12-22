using System.Text;

namespace RefluxPack;

internal static class OriginalSearchSave
{
    private const int MaxSaveBytes = 16 * 1024 * 1024;
    private const byte BinaryStruct = 0x08, BoolTrue = 0x10;
    private static readonly UTF8Encoding Utf8 = new(false, true);
    private static readonly UnicodeEncoding Utf16 = new(false, false, true);

    internal sealed record Assignment(string Spot, string SoulId);
    internal sealed record SearchState(bool InProgress, int PlayerAlcohol, int RemainingSearchCount,
        int MaxSearchCount, IReadOnlyList<Assignment> Assignments);
    internal sealed record Snapshot(int SaveDataVersion, int ClearRoundIndex, int LevelWinCount, int Coins,
        IReadOnlyDictionary<string, int> AcquiredSoulCounts, IReadOnlyList<string> RecentAcquiredSoulIds,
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
        return new Snapshot(
            Number(reader, fields, "SaveDataVersion"), Number(reader, fields, "ClearRoundIndex"),
            Number(reader, fields, "LevelWinCount"), Number(reader, fields, "Coins"),
            ReadAcquired(reader, fields), ReadRecent(reader, fields), ReadSearch(reader, fields));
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

        bool inProgress = false;
        if (fields.TryGetValue("bInProgress", out var active))
        {
            RequireType(active.Type, "BoolProperty", 0);
            if (active.Start != active.End) throw new InvalidDataException("Unexpected search status encoding.");
            inProgress = active.Flags == BoolTrue;
        }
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
        return new SearchState(inProgress, Number(reader, fields, "PlayerAlcohol"),
            Number(reader, fields, "RemainingSearchCount"), Number(reader, fields, "MaxSearchCount"), assignments);
    }

    private static Dictionary<string, int> ReadAcquired(BinaryReader reader, Dictionary<string, Property> fields)
    {
        var acquired = new Dictionary<string, int>(StringComparer.OrdinalIgnoreCase);
        if (!fields.TryGetValue("AcquiredSoulCounts", out var property)) return acquired;
        RequireType(property.Type, "MapProperty", 2);
        RequireType(property.Type.Parameters[0], "NameProperty", 0);
        RequireType(property.Type.Parameters[1], "IntProperty", 0);
        reader.BaseStream.Position = property.Start;
        if (ReadCount(reader, property.End, 256) != 0)
            throw new InvalidDataException("Unexpected removed keys in the saved acquisition map.");
        int count = ReadCount(reader, property.End, 256);
        for (int i = 0; i < count; ++i)
        {
            string soul = ReadString(reader, property.End);
            int quantity = ReadInt(reader, property.End);
            if (soul.Length == 0 || quantity <= 0 || !acquired.TryAdd(soul, quantity))
                throw new InvalidDataException("Invalid saved acquisition count.");
        }
        RequireEnd(reader, property.End);
        return acquired;
    }

    private static string[] ReadRecent(BinaryReader reader, Dictionary<string, Property> fields)
    {
        if (!fields.TryGetValue("RecentAcquiredSoulIDs", out var property)) return [];
        RequireType(property.Type, "ArrayProperty", 1);
        RequireType(property.Type.Parameters[0], "NameProperty", 0);
        reader.BaseStream.Position = property.Start;
        var recent = new string[ReadCount(reader, property.End, 256)];
        for (int i = 0; i < recent.Length; ++i) recent[i] = ReadString(reader, property.End);
        RequireEnd(reader, property.End);
        return recent;
    }

    private static int Number(BinaryReader reader, Dictionary<string, Property> fields, string name)
    {
        if (!fields.TryGetValue(name, out var property)) return 0;
        RequireType(property.Type, "IntProperty", 0);
        reader.BaseStream.Position = property.Start;
        int value = ReadInt(reader, property.End);
        RequireEnd(reader, property.End);
        return value;
    }

    private static string Name(BinaryReader reader, Dictionary<string, Property> fields, string name)
    {
        if (!fields.TryGetValue(name, out var property)) throw new InvalidDataException($"Missing saved field {name}.");
        RequireType(property.Type, "NameProperty", 0);
        reader.BaseStream.Position = property.Start;
        string value = ReadString(reader, property.End);
        RequireEnd(reader, property.End);
        if (value.Length == 0) throw new InvalidDataException($"Empty saved field {name}.");
        return value;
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

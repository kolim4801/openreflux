using System.Globalization;
using CUE4Parse.FileProvider;
using Newtonsoft.Json.Linq;

namespace RefluxPack;

internal static class PlayerProgression
{
    private const int Levels = 20;
    private const uint Magic = 0x31564c50; // PLV1
    private const int HeaderSize = 8, RowSize = 8;
    private const string TablePath =
        "PUKEY_GODDESS_SHOT_TRICK/Content/Bacchus/Gameplay/MainGame/DT_PlayerLevelStatus.uasset";

    private readonly record struct Level(ushort StraightXp, ushort StrongXp, byte AlcoholMax, byte HandLimit);

    internal static PackAsset? Import(DefaultFileProvider provider, string work)
    {
        try
        {
            var asset = provider.LoadPackage(TablePath).GetExports().Single(export => export.Name == "DT_PlayerLevelStatus");
            var rows = JObject.FromObject(asset)["Rows"] as JObject
                ?? throw new InvalidDataException("Missing the installed player level rows.");
            if (rows.Count != Levels) throw new InvalidDataException("Unexpected number of installed player levels.");
            var levels = new Level[Levels];
            for (int i = 0; i < levels.Length; ++i)
            {
                var row = rows[(i + 1).ToString(CultureInfo.InvariantCulture)] as JObject
                    ?? throw new InvalidDataException("Missing installed player level.");
                T Field<T>(string name) where T : struct => row[name]?.Value<T>()
                    ?? throw new InvalidDataException($"Missing installed player level field {name}.");
                levels[i] = new Level(Field<ushort>("XPToThisLevel"), Field<ushort>("XPToThisLevelHard"),
                    Field<byte>("AlcoholMax"), Field<byte>("HandLimit"));
            }
            Validate(levels);

            string path = Path.Combine(work, "player-levels.bin");
            using var output = new BinaryWriter(File.Create(path));
            output.Write(Magic);
            output.Write((uint)Levels);
            foreach (var level in levels)
            {
                output.Write(level.StraightXp);
                output.Write(level.StrongXp);
                output.Write(level.AlcoholMax);
                output.Write(level.HandLimit);
                output.Write((ushort)0);
            }
            Console.WriteLine($"Imported {Levels} installed player levels.");
            return new PackAsset(AssetKind.PlayerProgression, 0, "player-levels.bin", 0, 0, path);
        }
        catch (Exception ex) when (OriginalAudio.ReadFailure(ex) || ex is ArgumentException or OverflowException)
        {
            Console.Error.WriteLine($"Warning: Player levels: {ex.GetBaseException().Message.Split('\n', 2)[0]}");
            return null;
        }
    }

    private static void Validate(IReadOnlyList<Level> levels)
    {
        for (int i = 0; i < levels.Count; ++i)
        {
            var level = levels[i];
            if (level.AlcoholMax == 0 || level.HandLimit is < 1 or > 10 ||
                (i == 0 ? level.StraightXp != 0 || level.StrongXp != 0 : level.StraightXp == 0 || level.StrongXp == 0))
                throw new InvalidDataException("Invalid player level limits or XP.");
        }
    }

    internal static void Verify(Stream pak, PakIndex index)
    {
        var entry = index.Entries.SingleOrDefault(item => item.Kind == AssetKind.PlayerProgression);
        if (entry is null) return;
        if (entry.Id != 0 || entry.Param0 != 0 || entry.Param1 != 0 || entry.Size != HeaderSize + Levels * RowSize)
            throw new InvalidDataException("Invalid player level asset dimensions.");
        pak.Position = checked((long)entry.Offset);
        using var input = new BinaryReader(pak, System.Text.Encoding.UTF8, leaveOpen: true);
        if (input.ReadUInt32() != Magic || input.ReadUInt32() != Levels)
            throw new InvalidDataException("Invalid player level asset header.");
        var levels = new Level[Levels];
        for (int i = 0; i < levels.Length; ++i)
        {
            levels[i] = new Level(input.ReadUInt16(), input.ReadUInt16(), input.ReadByte(), input.ReadByte());
            if (input.ReadUInt16() != 0) throw new InvalidDataException("Invalid player level padding.");
        }
        Validate(levels);
    }
}

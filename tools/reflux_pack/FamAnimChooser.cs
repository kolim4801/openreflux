using CUE4Parse.FileProvider;
using CUE4Parse.UE4.Assets.Exports;
using Newtonsoft.Json.Linq;

namespace RefluxPack;

internal static class FamAnimChooser
{
    private const string TableName = "CT_MovieSource_Fam_V3";
    private const string Package = "PUKEY_GODDESS_SHOT_TRICK/Content/Bacchus/Gameplay/Character/Fam/Anim/" + TableName + ".uasset";
    private const string TagPrefix = "Bacchus.Anim.Fam.MainGame.";
    private const int HeaderSize = 40, RowSize = 12, RowLimit = 128;
    private const byte ExtrasReel = (byte)EndingAssets.ExtrasReel;

    private static readonly string[] Tables = ["Idle", "Cheers", "Drink.Weak", "Drink.Strong", "Suggest", "Suggest.Yes"];
    private static readonly (string Tag, string? Asset, byte Reel, byte Loop, ushort Clip)[] Specials =
    [
        ("FinalCheers", "DA_FamAnim_Cheer_C_01", ExtrasReel, 0, 515),
        ("FinalDrink", "DA_FamAnim_Drink_Final_C_00", 0, 0, 260),
        ("FinalResult", "DA_FamAnim_Result_Final_C_00", 0, 1, 268),
        ("Win.A", "DA_FamAnim_Win_00", ExtrasReel, 0, 524),
        ("Win.B", "DA_FamAnim_Win_01", ExtrasReel, 1, 512),
        ("OverkillLow", null, ExtrasReel, 0, 510),
        ("OverkillHigh", null, ExtrasReel, 0, 511)
    ];

    private readonly record struct Row(byte TableKind, byte Level, byte TenthRound, byte Reel,
                                       ushort Min, ushort Max, uint Clip);

    internal static PackAsset? Import(DefaultFileProvider provider, string work)
    {
        try
        {
            var tables = provider.LoadPackage(Package).GetExports()
                .Where(export => export.ExportType == "ChooserTable")
                .ToDictionary(export => export.Name, StringComparer.Ordinal);
            var (rootResults, rootColumns) = ReadTable(tables[TableName]);
            var rootTags = TagRows(rootColumns, rootResults.Count);
            foreach (var special in Specials)
            {
                if (special.Asset is null) continue;
                int row = Enumerable.Range(0, rootResults.Count)
                    .SingleOrDefault(i => HasTag(rootTags[i], TagPrefix + special.Tag), -1);
                if (row < 0 || AssetName(rootResults[row]) != special.Asset)
                    throw new InvalidDataException($"Unexpected Femme chooser result for {special.Tag}.");
            }

            var rows = new List<Row>();
            for (byte kind = 1; kind <= Tables.Length; ++kind)
            {
                string table = Tables[kind - 1];
                var (results, columns) = ReadTable(tables[table]);
                var tags = kind == 1 ? TagRows(columns, results.Count) : null;
                var bound = columns
                    .Where(column => column["InputValue"]?["Binding"]?["PropertyBindingChain"] is JArray { Count: > 0 })
                    .ToDictionary(column => (string)column["InputValue"]!["Binding"]!["PropertyBindingChain"]![0]!);
                var alcohol = ResultAnimation.Column(bound, "AlcoholCurrent", "RowValues", results.Count);
                var levels = ResultAnimation.Column(bound, "CurrentGameLevel", "RowValues", results.Count);
                var rounds = ResultAnimation.Column(bound, "bIsMultipleOfTenRound", "RowValuesWithAny", results.Count);

                int start = rows.Count;
                for (int i = 0; i < results.Count; ++i)
                {
                    if (tags != null && !HasTag(tags[i], TagPrefix + "Idle")) continue;
                    var (reel, clip) = MapClip(kind, AssetName(results[i]));
                    ushort level = ResultAnimation.Boundary(levels[i], "Min", 0);
                    if (level is < 1 or > 5 || ResultAnimation.Boundary(levels[i], "Max", ushort.MaxValue) != level)
                        throw new InvalidDataException($"Unsupported Femme chooser level range in {table}.");
                    byte tenth = (string?)rounds[i] switch
                    {
                        "EBoolColumnCellValue::MatchAny" => 0,
                        "EBoolColumnCellValue::MatchFalse" => 1,
                        "EBoolColumnCellValue::MatchTrue" => 2,
                        _ => throw new InvalidDataException($"Unknown Femme chooser round condition in {table}.")
                    };
                    ushort min = ResultAnimation.Boundary(alcohol[i], "Min", 0);
                    ushort max = ResultAnimation.Boundary(alcohol[i], "Max", ushort.MaxValue);
                    if (min > max)
                        throw new InvalidDataException($"Inverted Femme chooser alcohol range in {table}.");
                    rows.Add(new Row(kind, (byte)level, tenth, reel, min, max, clip));
                }
                if (rows.Count == start || rows.Count > RowLimit)
                    throw new InvalidDataException($"Unexpected Femme chooser row count in {table}.");
            }

            const string name = "fam-anim-chooser.bin";
            string path = Path.Combine(work, name);
            using var writer = new BinaryWriter(File.Create(path));
            writer.Write("FAC1"u8);
            writer.Write((uint)rows.Count);
            foreach (var special in Specials)
            {
                writer.Write(special.Reel);
                writer.Write(special.Loop);
                writer.Write(special.Clip);
            }
            writer.Write(0u);
            foreach (var row in rows)
            {
                writer.Write(row.TableKind);
                writer.Write(row.Level);
                writer.Write(row.TenthRound);
                writer.Write(row.Reel);
                writer.Write(row.Min);
                writer.Write(row.Max);
                writer.Write(row.Clip);
            }
            return new PackAsset(AssetKind.FamAnimChooser, 0, name, 0, 0, path);
        }
        catch (Exception ex) when (OriginalAudio.ReadFailure(ex) || ex is ArgumentException or
                                   InvalidOperationException or OverflowException or KeyNotFoundException)
        {
            Console.Error.WriteLine($"Warning: Original Femme chooser: {ex.GetBaseException().Message.Split('\n', 2)[0]}");
            return null;
        }
    }

    private static (JArray Results, JArray Columns) ReadTable(UObject table) =>
        (BarLayout.Property(table, "CookedResults") as JArray
             ?? throw new InvalidDataException($"Missing Femme chooser results in {table.Name}."),
         BarLayout.Property(table, "ColumnsStructs") as JArray
             ?? throw new InvalidDataException($"Missing Femme chooser columns in {table.Name}."));

    // The root and Idle GameplayTag columns have empty property binding chains.
    private static JArray TagRows(JArray columns, int count) =>
        columns.Select(column => column["RowValues"]).OfType<JArray>()
            .SingleOrDefault(rows => rows.Count == count && rows.Count != 0 &&
                rows.All(row => row is JArray tags && tags.All(tag => tag.Type == JTokenType.String)))
        ?? throw new InvalidDataException("Missing Femme chooser GameplayTag column.");

    private static bool HasTag(JToken row, string tag) =>
        row is JArray { Count: 1 } tags && (string?)tags[0] == tag;

    private static string AssetName(JToken result)
    {
        string path = (string?)result["Asset"]?["ObjectPath"]
            ?? throw new InvalidDataException("Missing Femme chooser animation reference.");
        string name = Path.GetFileName(path);
        int suffix = name.IndexOf('.');
        return suffix < 0 ? name : name[..suffix];
    }

    private static (byte Reel, uint Clip) MapClip(byte kind, string asset) => (kind, asset) switch
    {
        (1, "DA_FamAnim_Idle_A_00") => (0, 1),
        (1, "DA_FamAnim_Idle_A_02") => (0, 15),
        (1, "DA_FamAnim_Idle_B_01") => (0, 16),
        (1, "DA_FamAnim_Idle_B_00") => (0, 2),
        (1, "DA_FamAnim_Idle_C_03") => (0, 14),
        (1, "DA_FamAnim_Idle_C_01") => (0, 3),
        (2, "DA_FamAnim_Cheer_A_00") => (0, 6),
        (2, "DA_FamAnim_Cheer_B_00") => (0, 13),
        (2, "DA_FamAnim_Cheer_C_00") => (ExtrasReel, 514),
        (3, "DA_FamAnim_Drink_Weak_A_00") => (0, 7),
        (3, "DA_FamAnim_Drink_Weak_B_00") => (0, 257),
        (3, "DA_FamAnim_Drink_Weak_C_00") => (0, 259),
        (4, "DA_FamAnim_Drink_Strong_A_00") => (0, 256),
        (4, "DA_FamAnim_Drink_Strong_B_00") => (0, 258),
        (4, "DA_FamAnim_Drink_Strong_C_00") => (0, 260),
        (5, "DA_FamAnim_Suggest_A_00") => (ExtrasReel, 516),
        (5, "DA_FamAnim_Suggest_B_00") => (ExtrasReel, 517),
        (5, "DA_FamAnim_Suggest_C_00") => (ExtrasReel, 518),
        (5, "DA_FamAnim_Idle_C_05") => (ExtrasReel, 519),
        (6, "DA_FamAnim_Suggest_Yes_A_00") => (ExtrasReel, 520),
        (6, "DA_FamAnim_Suggest_Yes_B_00") => (ExtrasReel, 521),
        (6, "DA_FamAnim_Suggest_Yes_C_00") => (ExtrasReel, 522),
        (6, "DA_FamAnim_Idle_C_06") => (ExtrasReel, 523),
        _ => throw new InvalidDataException($"Unknown Femme chooser animation {asset} in {Tables[kind - 1]}.")
    };

    internal static void Verify(Stream pak, PakIndex index)
    {
        var entry = index.Entries.SingleOrDefault(asset => asset.Kind == AssetKind.FamAnimChooser);
        if (entry is null) return;
        if (entry.Id != 0 || entry.Param0 != 0 || entry.Param1 != 0 || entry.Size < HeaderSize)
            throw new InvalidDataException("Invalid Femme chooser entry.");
        pak.Position = checked((long)entry.Offset);
        using var reader = new BinaryReader(pak, System.Text.Encoding.UTF8, leaveOpen: true);
        if (!reader.ReadBytes(4).AsSpan().SequenceEqual("FAC1"u8))
            throw new InvalidDataException("Invalid Femme chooser header.");
        uint count = reader.ReadUInt32();
        if (count is < 1 or > RowLimit || entry.Size != HeaderSize + count * RowSize)
            throw new InvalidDataException("Invalid Femme chooser length.");

        var cues = index.Cues.ToDictionary(cue => (cue.ReelId, cue.ClipId));
        for (int i = 0; i < Specials.Length; ++i)
        {
            byte reel = reader.ReadByte(), loop = reader.ReadByte();
            ushort clip = reader.ReadUInt16();
            if (loop > 1 || !cues.TryGetValue((reel, clip), out var cue) || (cue.Flags & 1) != loop)
                throw new InvalidDataException($"Invalid Femme chooser special cue {i}.");
        }
        if (reader.ReadUInt32() != 0)
            throw new InvalidDataException("Invalid Femme chooser reserved field.");

        for (int i = 0; i < count; ++i)
        {
            byte kind = reader.ReadByte(), level = reader.ReadByte(), tenth = reader.ReadByte(), reel = reader.ReadByte();
            ushort min = reader.ReadUInt16(), max = reader.ReadUInt16();
            uint clip = reader.ReadUInt32();
            if (kind is < 1 or > 6 || level is < 1 or > 5 || tenth > 2 || reel is not (0 or ExtrasReel) || min > max)
                throw new InvalidDataException($"Invalid Femme chooser row {i}.");
            if (!cues.TryGetValue((reel, clip), out var cue) ||
                ((kind == 1 || (kind == 5 && clip == 519)) && (cue.Flags & 1) == 0))
                throw new InvalidDataException($"Invalid Femme chooser cue in row {i}.");
        }
    }
}

using System.Numerics;
using System.Text.Json;

namespace RefluxPack;

internal static class OriginalSearchReference
{
    internal static void Write(string path, OriginalSearchSave.Snapshot save, OriginalSoulCatalog.Metadata catalog,
        string steamDir, string usmap)
    {
        if (save.Search is not { InProgress: true } search || save.ClearRoundIndex != 1 || save.LevelWinCount != 1 ||
            save.Coins is < 0 or > 999 || search.PlayerAlcohol is < 0 or > 999 || search.Assignments.Count > 3)
            throw new InvalidDataException("This preview requires a recorded search after the first win.");

        byte acquired = 0;
        foreach (var (id, count) in save.AcquiredSoulCounts)
        {
            if (count != 1) throw new InvalidDataException("The preview only supports first-rank drink unlocks.");
            acquired |= (byte)(1 << DrinkIndex(id, catalog));
        }

        using var provider = UeExtractor.OpenProvider(steamDir, usmap);
        var (reach, radius) = BarSoulHints.ReadTargeting(provider);
        if (!BarSoulHints.ValidTargeting(reach, radius))
            throw new InvalidDataException("The installed targeting preset is missing or out of range.");

        using var bytes = new MemoryStream();
        using var writer = new BinaryWriter(bytes);
        writer.Write("SRO1"u8);
        writer.Write((ushort)save.Coins);
        writer.Write((ushort)search.PlayerAlcohol);
        writer.Write(acquired);
        writer.Write((byte)search.Assignments.Count);
        writer.Write((ushort)0);
        writer.Write(reach);
        writer.Write(radius);
        int offered = 0;
        foreach (var assignment in search.Assignments)
        {
            byte spot = SpotId(assignment.Spot);
            var soul = catalog.Souls[assignment.SoulId];
            int drink = DrinkIndex(assignment.SoulId, catalog);
            var target = catalog.Spots.GetValueOrDefault(assignment.Spot)?.Target;
            if (soul.RequiredCoins is not (>= 0 and <= 999) || target is null ||
                ((acquired | offered) & (1 << drink)) != 0)
                throw new InvalidDataException($"Unsupported offer at {assignment.Spot}.");
            offered |= 1 << drink;
            writer.Write(spot);
            writer.Write((byte)drink);
            writer.Write((ushort)soul.RequiredCoins.Value);
            WritePoint(writer, target.CenterMeters);
            foreach (var axis in target.HalfAxesMeters) WritePoint(writer, axis);
        }
        using var file = new FileStream(path, FileMode.CreateNew, FileAccess.Write);
        bytes.WriteTo(file);
    }

    private static int DrinkIndex(string id, OriginalSoulCatalog.Metadata catalog)
    {
        if (catalog.Souls[id].AcquireEffect is JsonElement effect && effect.EnumerateObject().Count() == 1 &&
            effect.TryGetProperty("UnlockDrinks", out var unlocks) && unlocks.ValueKind == JsonValueKind.Array &&
            unlocks.GetArrayLength() == 1 && unlocks[0].TryGetProperty("AssetPathName", out var path) &&
            DrinkFromAsset(path.GetString()) is int drink)
            return drink;
        throw new InvalidDataException($"Unsupported acquisition effect for {id}.");
    }

    internal static int? DrinkFromAsset(string? name)
    {
        if (name is null) return null;
        for (int i = 0; i < 7; ++i)
        {
            string asset = $"DA_Drink_{50 + i * 10:0000}";
            if (name.EndsWith($"/{asset}.{asset}", StringComparison.Ordinal)) return i;
        }
        return null;
    }

    internal static byte SpotId(string name)
    {
        int spot = Array.IndexOf(BarSoulHints.OfferSpots, name);
        if (spot < 0) throw new InvalidDataException($"Unsupported bar search spot {name}.");
        return (byte)(spot + 1);
    }

    internal static void WritePoint(BinaryWriter writer, OriginalSoulCatalog.Point point)
    {
        var vector = new Vector3(point.X, point.Y, point.Z);
        if (MathF.Abs(vector.X) > 16 || MathF.Abs(vector.Y) > 16 || MathF.Abs(vector.Z) > 16 ||
            !float.IsFinite(vector.LengthSquared()))
            throw new InvalidDataException("Unexpected search target coordinates.");
        writer.Write(vector.X);
        writer.Write(vector.Y);
        writer.Write(vector.Z);
    }
}

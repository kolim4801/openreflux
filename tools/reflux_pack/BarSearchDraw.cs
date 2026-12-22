using System.Numerics;
using CUE4Parse.FileProvider;
using Newtonsoft.Json.Linq;

namespace RefluxPack;

internal static class BarSearchDraw
{
    private const string Root = "PUKEY_GODDESS_SHOT_TRICK/Content/Bacchus/Gameplay/MainGame/Soul/";
    private const int TargetBytes = 52, HeaderBytes = 16, ItemBytes = 8;
    private static readonly string[] Series = ["Pride", "Sloth", "Lust", "Wrath", "Greed", "Envy", "Gluttony"];
    private const int BoostRank = 5;
    private const int PriceUnit = 1024;
    private sealed record Candidate(byte Code, byte RequiredDrinks, ushort Weight, ushort PriceAndUpgrade, bool LustTip);

    internal static PackAsset? Import(DefaultFileProvider provider, string work)
    {
        try
        {
            var names = BarSoulHints.OfferSpots;
            var targets = OriginalSoulCatalog.ReadSpots(provider, new HashSet<string>(names, StringComparer.OrdinalIgnoreCase));
            if (targets.Count != names.Length || targets.Values.Any(spot => spot.Target == null))
                throw new InvalidDataException("The installed map is missing one of the first bar search targets.");
            var (reach, radius) = BarSoulHints.ReadTargeting(provider);
            if (!BarSoulHints.ValidTargeting(reach, radius))
                throw new InvalidDataException("The installed search targeting preset is unavailable.");

            var offers = new List<Candidate>();
            bool authoredRoomTip = HasAuthoredRoomTip(provider);
            for (int rank = 1; rank <= BoostRank; ++rank)
            for (int i = 0; i < Series.Length; ++i)
            {
                var pool = rank == BoostRank ? "Common" : "Unique";
                string name = $"DA_Soul_{pool}_{Series[i]}{rank:00}";
                string source = $"{Root}{name}.uasset";
                if (!provider.Files.ContainsKey(source)) continue;
                var asset = provider.LoadPackage(source).GetExports().Single(e => e.ExportType == "BCS_SoulDataAsset");
                var condition = BarLayout.Property(asset, "AppearCondition") as JObject;
                string allowed = rank == 1 ? "RequiredUnlockedSpecialDrinkCount" : "RequiredSoulIDs";
                var predecessor = condition?["RequiredSoulIDs"] as JArray;
                string required = $"SOULS_UNIQUE_{Series[i].ToUpperInvariant()}{rank - 1:00}";
                bool lustTip = i == 2 && authoredRoomTip && condition?.Value<string>("RequiredTipID") == "LustSoul";
                if ((i == 2 && !lustTip) ||
                    condition?.Properties().Any(p => p.Name != allowed && !(lustTip && p.Name == "RequiredTipID")) == true ||
                    BarLayout.Property(asset, "AppearOn") is not null ||
                    BarLayout.Property(asset, "FixedSpotCandidates") is not null ||
                    (rank > 1 && (predecessor is not { Count: 1 } || (string?)predecessor[0] != required)))
                    continue;
                int minimum = condition?.Value<int>("RequiredUnlockedSpecialDrinkCount") ?? 0;
                var effect = BarLayout.Property(asset, "AcquireEffect") as JObject;
                var nextRound = BarLayout.Property(asset, "NextRoundEffect") as JObject;
                var drawSeries = (string?)BarLayout.Property(asset, "DrawSeriesID");
                int? price = BarLayout.Property(asset, "RequiredCoin")?.Value<int>();
                int? weight = BarLayout.Property(asset, "DrawWeight")?.Value<int>();
                if (price is not (>= 0 and <= 999) || minimum is < 0 or > 7)
                    throw new InvalidDataException($"Invalid installed offer values for {name}.");

                byte upgrade;
                if (rank == BoostRank)
                {
                    if (effect is not null || drawSeries is not null || weight is not null || !DoublesDrinkWeight(nextRound, i))
                        throw new InvalidDataException($"Unsupported next-round effect for {name}.");
                    upgrade = 0;
                    weight = 0; // Unweighted common fallback in the port.
                }
                else
                {
                    if (nextRound is not null || drawSeries != Series[i] || weight is not (>= 1 and <= 1000))
                        throw new InvalidDataException($"Invalid installed draw values for {name}.");
                    upgrade = ReadEffect(name, effect, i, rank);
                }
                offers.Add(new Candidate((byte)(i + 8 * (rank - 1)), (byte)minimum,
                    (ushort)weight.Value, (ushort)(price.Value + PriceUnit * upgrade), lustTip));
            }
            if (offers.Count < names.Length)
                throw new InvalidDataException("The installed data does not supply enough supported draw candidates.");

            string path = Path.Combine(work, "bar-search-draw.bin");
            var rule = provider.LoadPackage("PUKEY_GODDESS_SHOT_TRICK/Content/Bacchus/Gameplay/MainGame/DA_MainGameRule.uasset").GetExports()
                .Single(e => e.ExportType == "BCS_MainGameRuleDataAsset");
            int? limit = BarLayout.Property(rule, "MaxSearchAvailableCount")?.Value<int>();
            if (limit is not (>= 1 and <= 16))
                throw new InvalidDataException("Invalid installed search offer limit.");
            using var writer = new BinaryWriter(File.Create(path));
            writer.Write("SDR4"u8);
            writer.Write((byte)names.Length);
            writer.Write((byte)offers.Count);
            writer.Write((byte)limit.Value);
            writer.Write((byte)0);
            writer.Write(reach);
            writer.Write(radius);
            foreach (var name in names)
            {
                writer.Write(OriginalSearchReference.SpotId(name));
                writer.Write(new byte[3]);
                var target = targets[name].Target!;
                OriginalSearchReference.WritePoint(writer, target.CenterMeters);
                foreach (var axis in target.HalfAxesMeters) OriginalSearchReference.WritePoint(writer, axis);
            }
            foreach (var item in offers)
            {
                writer.Write(item.Code);
                writer.Write(item.RequiredDrinks);
                writer.Write(item.Weight);
                writer.Write(item.PriceAndUpgrade);
                writer.Write((ushort)(item.LustTip ? 1 : 0));
            }
            Console.WriteLine($"Imported {offers.Count} ranked drink offers and {names.Length} bar targets.");
            return new PackAsset(AssetKind.BarSearchDraw, 0, "bar-search-draw.bin", 0, 0, path);
        }
        catch (Exception ex) when (OriginalAudio.ReadFailure(ex) || ex is ArgumentException or OverflowException)
        {
            Console.Error.WriteLine($"Warning: Original bar search draw: {ex.GetBaseException().Message.Split('\n', 2)[0]}");
            return null;
        }
    }

    private static bool HasAuthoredRoomTip(DefaultFileProvider provider)
    {
        const string roomScript = "PUKEY_GODDESS_SHOT_TRICK/Content/Bacchus/EventScript/Event/EVENT_090/CS_EVENT_090_00.uasset";
        return provider.Files.ContainsKey(roomScript) &&
            provider.LoadPackage(roomScript).GetExports().Any(export =>
                export.ExportType == "BCS_ChobiCommand_MarkTipAcquired" &&
                (string?)BarLayout.Property(export, "ID") == "LustSoul");
    }

    private static bool DoublesDrinkWeight(JObject? effect, int drink) =>
        effect?.Count == 1 && effect["SpecialDrinkRateBoosts"] is JArray { Count: 1 } effects &&
        effects[0] is JObject boost && boost.Count == 2 && boost.Value<double?>("RateMultiplier") == 2.0 &&
        OriginalSearchReference.DrinkFromAsset((string?)boost["Drink"]?["AssetPathName"]) == drink;

    private static byte ReadEffect(string name, JObject? effect, int drink, int rank)
    {
        if (rank == 1 && effect?.Count == 1 && effect["UnlockDrinks"] is JArray { Count: 1 } unlocks &&
            OriginalSearchReference.DrinkFromAsset((string?)unlocks[0]?["AssetPathName"]) == drink)
            return 0;
        if (rank > 1 && effect?.Count == 2 && effect.Value<int?>("RankUpTo") == rank - 1 &&
            effect["RankUpSkillItems"] is JArray { Count: 1 } items)
            return TrickCatalog.NativeCard((string?)items[0]?["AssetPathName"]);
        throw new InvalidDataException($"Unsupported installed drink offer {name}.");
    }

    internal static void Verify(Stream pak, PakIndex index)
    {
        var entry = index.Entries.SingleOrDefault(e => e.Kind == AssetKind.BarSearchDraw);
        if (entry == null) return;
        if (entry.Id != 0 || entry.Param0 != 0 || entry.Param1 != 0 || entry.Size < HeaderBytes ||
            !index.Entries.Any(e => e.Kind == AssetKind.BarNavigation && e.Id == 0))
            throw new InvalidDataException("Invalid bar search draw entry.");

        pak.Position = checked((long)entry.Offset);
        using var reader = new BinaryReader(pak, System.Text.Encoding.UTF8, leaveOpen: true);
        byte[] signature = reader.ReadBytes(4);
        bool tipConditions = signature.AsSpan().SequenceEqual("SDR4"u8);
        int maxRank;
        if (tipConditions || signature.AsSpan().SequenceEqual("SDR3"u8)) maxRank = BoostRank;
        else if (signature.AsSpan().SequenceEqual("SDR2"u8)) maxRank = 4;
        else if (signature.AsSpan().SequenceEqual("SDR1"u8)) maxRank = 1;
        else throw new InvalidDataException("Invalid bar search draw signature.");
        int spots = reader.ReadByte(), count = reader.ReadByte();
        if (spots != BarSoulHints.OfferSpots.Length || count < spots ||
            count > Series.Length * maxRank ||
            reader.ReadByte() is not (>= 1 and <= 16) || reader.ReadByte() != 0 || !BarSoulHints.ValidTargeting(reader.ReadSingle(), reader.ReadSingle()) ||
            entry.Size != (ulong)(HeaderBytes + spots * TargetBytes + count * ItemBytes))
            throw new InvalidDataException("Invalid bar search header.");
        for (int spot = 1; spot <= spots; ++spot)
        {
            if (reader.ReadUInt32() != (uint)spot)
                throw new InvalidDataException("Invalid bar search spot.");
            Vector3 ReadVector()
            {
                float ReadCoordinate()
                {
                    float value = reader.ReadSingle();
                    if (value is not (>= -16f and <= 16f)) throw new InvalidDataException("Invalid bar search coordinate.");
                    return value;
                }
                return new Vector3(ReadCoordinate(), ReadCoordinate(), ReadCoordinate());
            }
            _ = ReadVector(); // center
            var directions = new Vector3[3];
            for (int axis = 0; axis < directions.Length; ++axis)
            {
                var half = ReadVector();
                float length = half.Length();
                if (length is not (>= .01f and <= 5f)) throw new InvalidDataException("Invalid bar search box extent.");
                directions[axis] = half / length;
                for (int prior = 0; prior < axis; ++prior)
                    if (MathF.Abs(Vector3.Dot(directions[axis], directions[prior])) > .02f)
                        throw new InvalidDataException("Invalid bar search box axes.");
            }
        }
        var seen = new HashSet<int>();
        for (int row = 0; row < count; ++row)
        {
            int code = reader.ReadByte(), minimum = reader.ReadByte();
            int weight = reader.ReadUInt16(), cost = reader.ReadUInt16();
            int rank = code / 8 + 1, upgrade = cost / PriceUnit;
            if (code % 8 >= Series.Length || rank > maxRank || minimum > 7 || cost % PriceUnit > 999 ||
                (rank == BoostRank ? weight != 0 || minimum != 0 : weight is < 1 or > 1000) ||
                (rank is 1 or BoostRank ? upgrade != 0 : upgrade is < 1 or > 12 or 7 or 8) ||
                reader.ReadUInt16() != (tipConditions && code % 8 == 2 ? 1 : 0) || !seen.Add(code))
                throw new InvalidDataException("Invalid bar search draw candidate.");
        }
    }
}

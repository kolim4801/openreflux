using System.Buffers.Binary;
using System.Numerics;

namespace RefluxPack;

internal static class OriginalProfileTransfer
{
    private const int HeaderSize = 128;
    private static readonly int[] TrickCatalog = [1, 9, 2, 3, 10, 11, 5, 4, 12, 6];
    private static readonly int[] SinCard = [4, 10, 12, 11, 3, 6, 5];
    private static readonly int[] EndingBits = [0, 4, 7, 5, 2, 1, 3, 6, 8, 9, 10];
    private static readonly Dictionary<string, int> SoulBits = BuildSoulBits();

    private static Dictionary<string, int> BuildSoulBits()
    {
        string[] sins = ["PRIDE", "SLOTH", "LUST", "WRATH", "GREED", "ENVY", "GLUTTONY"];
        string[] virtues = ["CHARITY", "HOPE", "FAITH", "JUSTICE", "PRUDENCE", "COURAGE", "ORDER"];
        string[] buffs = ["BLESSED", "DRUNKARD", "MISER", "REJECTION"];
        var bits = new Dictionary<string, int>(StringComparer.Ordinal)
        {
            ["SOULS_SPECIAL_SILVER01"] = 52, ["SOULS_SPECIAL_GOLD01"] = 53
        };
        for (int d = 0; d < sins.Length; ++d)
        {
            for (int r = 1; r <= 4; ++r) bits.Add($"SOULS_UNIQUE_{sins[d]}0{r}", d * 5 + r - 1);
            bits.Add($"SOULS_COMMON_{sins[d]}05", d * 5 + 4);
        }
        for (int i = 0; i < 3; ++i)
        {
            bits.Add($"SOULS_UNIQUE_ICE0{i + 1}", 35 + i);
            bits.Add($"SOULS_UNIQUE_DAREKA0{i + 1}", 38 + i);
        }
        for (int i = 0; i < virtues.Length; ++i) bits.Add($"SOULS_UNIQUE_{virtues[i]}01", 41 + i);
        for (int i = 0; i < buffs.Length; ++i) bits.Add($"SOULS_COMMON_{buffs[i]}01", 48 + i);
        return bits;
    }

    private static int SoulBit(string id, OriginalSoulCatalog.Metadata? catalog)
    {
        if (!SoulBits.TryGetValue(id, out int bit) || (catalog != null && !catalog.Souls.ContainsKey(id)))
            throw new InvalidDataException($"Unknown or missing installed soul {id}.");
        return bit;
    }

    private static int Tier(ulong bits, int offset) => ((bits >> offset) & 7) switch
    {
        0 => 0, 1 => 1, 3 => 2, 7 => 3,
        _ => throw new InvalidDataException("Non-contiguous cursed or lost soul tiers.")
    };

    private static int Key(string id) => id switch
    {
        "KEY_SILVER" => 1, "KEY_GOLD" => 2, "KEY_GODDESS_FRAGMENT" => 8,
        _ => throw new InvalidDataException($"Unknown key item {id}.")
    };

    internal static void Write(string path, OriginalSearchSave.Snapshot save, OriginalSoulCatalog.Metadata? catalog,
        string? steamDir, string? usmap)
    {
        if ((steamDir == null) != (usmap == null))
            throw new InvalidDataException("Specify both --steam-dir and --usmap.");
        int level = save.PlayerLevel ?? 1, stage = save.GameLevel ?? 1;
        if (save.SaveDataVersion < 0 || save.Coins is < 0 or > 999 || level is < 1 or > 20 || save.TotalXP < 0 ||
            save.LP is < 0 or > 3 || save.OneNightCount is < 0 or > 3 || save.AlcoholMax is < 0 or > 999)
            throw new InvalidDataException("Invalid saved player statistics.");
        int wins = save.LevelWinCount, challenge = save.ChallengeBattleRound;
        if (stage is < 1 or > 5 || save.ClearRoundIndex < 0 || wins < 0 || challenge < 0 ||
            (stage < 5 ? wins > 3 || challenge != 0 : wins > 98 || challenge > 98 || (wins > 0 && challenge > 0 && wins != challenge)))
            throw new InvalidDataException("Inconsistent saved stage or round counts.");
        int round = Math.Max(wins, challenge);
        int winCount = Math.Max(Math.Max(save.ClearRoundIndex, round), save.HasWonAgainstFam || stage > 1 ? 1 : 0);
        bool strong = save.Difficulty switch
        {
            null or "EBCS_Difficulty::Normal" => false, "EBCS_Difficulty::Hard" => true,
            _ => throw new InvalidDataException("Unknown saved difficulty.")
        };
        if (save.SeenPaintingIds.Count != 0)
            throw new InvalidDataException("Unsupported SeenPaintingIDs: original painting identifiers are unverified.");
        if (save.AcquiredTipIds.Any(string.IsNullOrWhiteSpace))
            throw new InvalidDataException("Empty tip identifier.");
        int endings = 0;
        foreach (int id in save.AchievedEndingIds.Concat(save.EndingIdsReachedThisRun))
        {
            if (id is < 0 or > 10) throw new InvalidDataException($"Unknown ending {id}.");
            endings |= 1 << EndingBits[id];
        }

        int keys = 0;
        foreach (string id in save.OwnedKeyItemIds) keys |= Key(id);
        int ever = keys;
        foreach (string id in save.EverAcquiredKeyItemIds) ever |= Key(id);
        ulong earned = (ulong)(ever & 3) << 52, active = 0;
        foreach (int id in save.UnlockedDrinkIds)
        {
            if (id is < 10 or > 120 || id % 10 != 0) throw new InvalidDataException($"Unknown drink {id}.");
            if (id is >= 50 and <= 110) active |= 1UL << ((id / 10 - 5) * 5);
        }
        earned |= active;
        byte[] known = new byte[12], upgrades = new byte[12];
        foreach (string id in save.RecentAcquiredSoulIds) SoulBit(id, catalog);
        foreach (var (id, count) in save.AcquiredSoulCounts)
        {
            int bit = SoulBit(id, catalog);
            bool boost = bit < 35 && bit % 5 == 4;
            if (count < 1 || (count != 1 && !boost && bit is not (>= 48 and <= 51)))
                throw new InvalidDataException($"Invalid acquisition count for {id}.");
            if (boost) continue;
            earned |= 1UL << bit;
            if (bit >= 35) continue;
            active |= 1UL << bit;
            int card = SinCard[bit / 5] - 1, rank = bit % 5 + 1;
            if (rank > 1) upgrades[card] = (byte)Math.Max((int)upgrades[card], rank);
        }
        int cursed = Tier(earned, 35), lost = Tier(earned, 38);
        byte virtues = (byte)((earned >> 41) & 127);
        int virtueCount = BitOperations.PopCount((uint)virtues);
        int expected = virtueCount * 5 + (cursed switch { 0 => 0, 1 => 5, 2 => 13, _ => 25 });
        if (save.PersistentAlcoholMaxBonus != 0 && save.PersistentAlcoholMaxBonus != expected)
            throw new InvalidDataException("PersistentAlcoholMaxBonus does not match acquired souls.");

        int buffs = 0, boosts = 0;
        foreach (string id in save.PendingNextRoundSoulIds)
        {
            int bit = SoulBit(id, catalog);
            if (bit is >= 48 and <= 51) buffs |= 1 << (bit - 48);
            else if (bit < 35 && bit % 5 == 4 && (earned & (1UL << (bit - 1))) != 0 && (active & (1UL << (bit - 4))) != 0)
                boosts |= 1 << (bit / 5);
            else throw new InvalidDataException($"Unsupported pending soul or missing Rank IV and drink unlock for {id}.");
        }
        ApplyRanks(save.SkillItemRanks, lost, known, upgrades);
        ApplyRanks(save.SeenSkillRanks, lost, known, null);

        var header = new byte[HeaderSize];
        byte[] sro = [];
        bool loss = save.Search is { InProgress: true, Win: false };
        if (save.Search is { InProgress: true } search)
            sro = SearchBytes(search, save.Coins, stage, keys, earned, lost, header, catalog, steamDir, usmap);

        "OPF1"u8.CopyTo(header);
        header[4] = (byte)((sro.Length > 0 ? 1 : 0) | (loss ? 2 | 64 : 0) |
            (save.AcquiredTipIds.Contains("LustSoul") ? 4 : 0) | (ever & 8) | (strong || endings != 0 ? 16 : 0) |
            (save.BarDrinkBonusPending ? 32 : 0) | (strong ? 128 : 0));
        BinaryPrimitives.WriteUInt16LittleEndian(header.AsSpan(6), (ushort)sro.Length);
        BinaryPrimitives.WriteUInt16LittleEndian(header.AsSpan(8), (ushort)save.Coins);
        BinaryPrimitives.WriteUInt16LittleEndian(header.AsSpan(10), (ushort)endings);
        BinaryPrimitives.WriteUInt32LittleEndian(header.AsSpan(12), (uint)save.TotalXP);
        BinaryPrimitives.WriteUInt32LittleEndian(header.AsSpan(16), (uint)winCount);
        header[20] = (byte)level;
        header[21] = (byte)Math.Max(save.LP, level >= 10 ? 3 : level >= 6 ? 2 : level >= 3 ? 1 : 0);
        header[22] = (byte)save.LP;
        header[23] = (byte)stage;
        header[24] = (byte)round;
        header[25] = (byte)keys;
        header[26] = (byte)save.OneNightCount;
        header[27] = (byte)cursed;
        header[28] = (byte)lost;
        header[29] = (byte)virtueCount;
        header[30] = virtues;
        header[31] = (byte)buffs;
        BinaryPrimitives.WriteUInt64LittleEndian(header.AsSpan(32), earned);
        BinaryPrimitives.WriteUInt64LittleEndian(header.AsSpan(40), active);
        known.CopyTo(header, 48);
        upgrades.CopyTo(header, 60);
        header[72] = (byte)boosts;
        // The native level and soul tables already account for the verified alcohol bonus.
        header[78] = (byte)(loss ? 1 : 0); // Restroom after loss, otherwise bar.
        WriteNew(path, [.. header, .. sro]);
    }

    private static void ApplyRanks(IReadOnlyDictionary<int, int> ranks, int lost, byte[] known, byte[]? upgrades)
    {
        foreach (var (id, rank) in ranks)
        {
            if (id is < 1 or > 10 || rank is < 0 or > 3)
                throw new InvalidDataException($"Invalid skill item {id} or rank {rank}.");
            int index = TrickCatalog[id - 1] - 1;
            byte tier = (byte)(rank + 1);
            known[index] = Math.Max(known[index], tier);
            // The first three skills already receive the Lost Soul baseline.
            if (upgrades != null && (id > 3 || tier > lost + 1))
                upgrades[index] = Math.Max(upgrades[index], tier);
        }
    }

    private static byte[] SearchBytes(OriginalSearchSave.SearchState search, int coins, int stage, int keys,
        ulong earned, int lost, byte[] header, OriginalSoulCatalog.Metadata? catalog, string? steamDir, string? usmap)
    {
        if (search.PlayerAlcohol is < 0 or > 999 || search.RemainingSearchCount < 0 ||
            search.MaxSearchCount is < 0 or > 15 || search.RemainingSearchCount > search.MaxSearchCount)
            throw new InvalidDataException("Invalid search alcohol or capacity.");
        header[75] = (byte)((search.MaxSearchCount << 4) | (search.MaxSearchCount - search.RemainingSearchCount));
        bool loss = search.Win == false;
        var spots = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        var sinOffers = new List<(byte SpotId, int Drink, int Rank, string SoulId, string SpotName)>();
        foreach (var assignment in search.Assignments)
        {
            InvalidDataException Unsupported() =>
                new($"Unsupported search assignment {assignment.Spot}:{assignment.SoulId}.");
            if (loss || !spots.Add(assignment.Spot) || !SoulBits.TryGetValue(assignment.SoulId, out int bit) ||
                (catalog != null && !catalog.Souls.ContainsKey(assignment.SoulId)))
                throw Unsupported();

            if (assignment.Spot == "WallMirror")
            {
                if (!(bit == 52 && stage == 1 && (keys & 1) == 0) &&
                    !(bit == 53 && stage == 2 && (keys & 2) == 0))
                    throw Unsupported();
            }
            else if (bit is >= 41 and <= 47 && header[73] == 0 && (earned & (1UL << bit)) == 0)
                header[73] = (byte)(bit - 40);
            else if (bit is >= 38 and <= 40 && header[73] == 0 && bit - 37 == lost + 1)
                header[73] = (byte)(8 + lost);
            else if (bit is >= 48 and <= 51 && header[74] == 0)
                header[74] = (byte)(bit - 47);
            else if (bit < 35 && sinOffers.Count < 3 && BarSoulHints.OfferSpots.Contains(assignment.Spot))
            {
                int rank = bit % 5 + 1;
                if (rank < 5 && (earned & (1UL << bit)) != 0) throw Unsupported();
                sinOffers.Add((OriginalSearchReference.SpotId(assignment.Spot), bit / 5, rank, assignment.SoulId, assignment.Spot));
            }
            else throw Unsupported();
        }

        if (sinOffers.Count == 0 && search.PlayerAlcohol == 0) return [];
        if (steamDir == null || usmap == null || catalog == null)
            throw new InvalidDataException("Active bar offers or nonzero search alcohol require --steam-dir and --usmap.");
        using var provider = UeExtractor.OpenProvider(steamDir, usmap);
        var (reach, radius) = BarSoulHints.ReadTargeting(provider);
        if (!BarSoulHints.ValidTargeting(reach, radius))
            throw new InvalidDataException("The installed targeting preset is missing or out of range.");

        int maxRank = sinOffers.Count == 0 ? 0 : sinOffers.Max(offer => offer.Rank);
        byte acquired = 0;
        for (int d = 0; d < 7; ++d)
            if ((earned & (1UL << (5 * d))) != 0) acquired |= (byte)(1 << d);

        using var bytes = new MemoryStream();
        using var writer = new BinaryWriter(bytes);
        writer.Write("SRO"u8);
        writer.Write((byte)(maxRank == 5 ? '3' : maxRank >= 2 ? '2' : '1'));
        writer.Write((ushort)coins);
        writer.Write((ushort)search.PlayerAlcohol);
        writer.Write(acquired);
        writer.Write((byte)sinOffers.Count);
        writer.Write((ushort)0);
        writer.Write(reach);
        writer.Write(radius);
        var offered = new HashSet<(int, int)>();
        foreach (var (spotId, drink, rank, soulId, spotName) in sinOffers)
        {
            var target = catalog.Spots.GetValueOrDefault(spotName)?.Target;
            if (catalog.Souls[soulId].RequiredCoins is not int price || price is < 0 or > 999 ||
                target == null || target.HalfAxesMeters.Length != 3 || !offered.Add((drink, rank)))
                throw new InvalidDataException($"Invalid or duplicate search offer at {spotName}.");
            int upgrade = rank is 1 or 5 ? 0 : SinCard[drink];
            writer.Write(spotId);
            writer.Write((byte)(drink + 8 * (rank - 1)));
            writer.Write((ushort)(price + 1024 * upgrade));
            OriginalSearchReference.WritePoint(writer, target.CenterMeters);
            var directions = new Vector3[3];
            for (int i = 0; i < 3; ++i)
            {
                var axis = target.HalfAxesMeters[i];
                OriginalSearchReference.WritePoint(writer, axis);
                var vector = new Vector3(axis.X, axis.Y, axis.Z);
                float extent = vector.Length();
                if (extent is < 0.01f or > 5f) throw new InvalidDataException($"Invalid target extent at {spotName}.");
                directions[i] = vector / extent;
                for (int j = 0; j < i; ++j)
                    if (MathF.Abs(Vector3.Dot(directions[i], directions[j])) > 0.02f)
                        throw new InvalidDataException($"Non-orthogonal target axes at {spotName}.");
            }
        }
        return bytes.ToArray();
    }

    private static void WriteNew(string path, byte[] data)
    {
        using var file = new FileStream(path, FileMode.CreateNew, FileAccess.Write);
        file.Write(data);
    }
}

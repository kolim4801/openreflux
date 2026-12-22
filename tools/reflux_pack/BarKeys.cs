using CUE4Parse.FileProvider;
using Newtonsoft.Json.Linq;

namespace RefluxPack;

internal static class BarKeys
{
    private const string Root = "PUKEY_GODDESS_SHOT_TRICK/Content/Bacchus/Gameplay/MainGame";
    private const int Size = 12;
    private static readonly string[] Names = ["Silver", "Gold"];

    internal static PackAsset? Import(DefaultFileProvider provider, string work)
    {
        try
        {
            var nextLevel = provider.LoadPackage($"{Root}/Level/DA_GameLevel_03.uasset")
                .GetExports().Single(e => e.ExportType == "BCS_GameLevelDataAsset");
            var lost = (BarLayout.Property(nextLevel, "KeyItemsLostOnLevelStart") as JArray)
                ?.Select(item => (string?)item["AssetPathName"]).ToArray() ?? [];
            if (lost.Length != Names.Length || !Names.All(name => lost.Contains(KeyPath(name))))
                throw new InvalidDataException("Unexpected installed key retention at Chapter 3.");

            string path = Path.Combine(work, "bar-keys.bin");
            using var writer = new BinaryWriter(File.Create(path));
            writer.Write("KOF1"u8);
            for (int i = 0; i < Names.Length; ++i)
            {
                string key = Names[i];
                int chapter = i + 1;
                var level = provider.LoadPackage($"{Root}/Level/DA_GameLevel_{chapter:00}.uasset")
                    .GetExports().Single(e => e.ExportType == "BCS_GameLevelDataAsset");
                var advance = BarLayout.Property(level, "AdvanceCondition") as JObject;
                var requiredKeys = advance?["RequiredKeyItems"] as JArray;
                if (advance?.Count != 2 || advance?.Value<bool>("bEnabled") != true ||
                    requiredKeys is not { Count: 1 } || (string?)requiredKeys[0]?["AssetPathName"] != KeyPath(key))
                    throw new InvalidDataException($"Unsupported installed chapter {chapter} advancement.");

                var soul = provider.LoadPackage($"{Root}/Soul/DA_Soul_Special_{key}01.uasset")
                    .GetExports().Single(e => e.ExportType == "BCS_SoulDataAsset");
                var condition = BarLayout.Property(soul, "AppearCondition") as JObject;
                int? wins = condition?.Value<int>("RequiredLevelWinCount");
                var chapters = condition?["AllowedGameLevels"] as JArray;
                var spots = BarLayout.Property(soul, "FixedSpotCandidates") as JArray;
                var grant = BarLayout.Property(soul, "AcquireEffect") as JObject;
                var items = grant?["GrantKeyItems"] as JArray;
                var passive = BarLayout.Property(soul, "PassiveEffect") as JObject;
                int? handBonus = passive?.Value<int>("HandLimitBonus");
                if (BarLayout.Property(soul, "bGuaranteedWhenAvailable")?.Value<bool>() != true ||
                    BarLayout.Property(soul, "RequiredCoin")?.Value<int>() is not (null or 0) ||
                    BarLayout.Property(soul, "AppearOn") is not null ||
                    condition?.Properties().Any(p => p.Name is not ("RequiredLevelWinCount" or "AllowedGameLevels" or "MinGameLevel")) != false ||
                    (condition.Value<int?>("MinGameLevel") ?? chapter) != chapter ||
                    chapters is not { Count: 1 } || (int?)chapters[0] != chapter || wins is not (>= 1 and <= 12) ||
                    spots is not { Count: 1 } || (string?)spots[0] != "EBCS_SearchModeInteractPointID::WallMirror" ||
                    grant?.Count != 1 || items is not { Count: 1 } || (string?)items[0]?["AssetPathName"] != KeyPath(key) ||
                    passive?.Count != 1 || handBonus is not (>= 1 and <= 3))
                    throw new InvalidDataException($"Unsupported installed {key} key offer.");
                writer.Write((byte)chapter);
                writer.Write((byte)wins.Value);
                writer.Write((byte)handBonus.Value);
                writer.Write((byte)0);
            }
            return new PackAsset(AssetKind.BarKeys, 0, "bar-keys.bin", 0, 0, path);
        }
        catch (Exception ex) when (OriginalAudio.ReadFailure(ex))
        {
            Console.Error.WriteLine($"Warning: Original wall mirror keys: {ex.GetBaseException().Message.Split('\n', 2)[0]}");
            return null;
        }
    }

    private static string KeyPath(string key) =>
        $"/Game/Bacchus/Gameplay/MainGame/KeyItem/DA_KeyItem_{key}.DA_KeyItem_{key}";

    internal static void Verify(Stream pak, PakIndex index)
    {
        var entry = index.Entries.SingleOrDefault(e => e.Kind == AssetKind.BarKeys);
        if (entry == null) return;
        if (entry.Id != 0 || entry.Param0 != 0 || entry.Param1 != 0 || entry.Size != Size ||
            !index.Entries.Any(e => e.Kind == AssetKind.BarNavigation && e.Id == 0))
            throw new InvalidDataException("Invalid wall mirror key catalog.");
        pak.Position = checked((long)entry.Offset);
        using var reader = new BinaryReader(pak, System.Text.Encoding.UTF8, leaveOpen: true);
        if (!reader.ReadBytes(4).AsSpan().SequenceEqual("KOF1"u8))
            throw new InvalidDataException("Invalid wall mirror key signature.");
        for (int chapter = 1; chapter <= Names.Length; ++chapter)
            if (reader.ReadByte() != chapter || reader.ReadByte() is < 1 or > 12 ||
                reader.ReadByte() is < 1 or > 3 || reader.ReadByte() != 0)
                throw new InvalidDataException("Invalid wall mirror key offer.");
    }
}

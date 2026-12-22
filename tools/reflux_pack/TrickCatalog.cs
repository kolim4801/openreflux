using CUE4Parse.FileProvider;
using CUE4Parse.UE4.Assets.Exports;
using CUE4Parse.UE4.Assets.Exports.Texture;
using CUE4Parse_Conversion.Options;
using CUE4Parse_Conversion.Textures;
using Newtonsoft.Json.Linq;

namespace RefluxPack;

internal static class TrickCatalog
{
    private const string Root = "PUKEY_GODDESS_SHOT_TRICK/Content/Bacchus";
    private const string TextTable = "DA_LocalizeTextData_Trick";
    internal const int Cards = 10, Ranks = 4;
    private const int BackTexture = 48, PreviewTexture = 96;
    private static readonly byte[] NativeIds = [1, 9, 2, 3, 10, 11, 5, 4, 12, 6];

    internal static byte NativeCard(string? path)
    {
        for (int i = 0; i < NativeIds.Length; ++i)
        {
            string item = $"DA_SkillItemV2_{i + 1:0000}";
            if (path?.EndsWith($"/{item}.{item}", StringComparison.Ordinal) == true)
                return NativeIds[i];
        }
        throw new InvalidDataException("Unknown installed trick item reference.");
    }
    private sealed record Card(string Title, string[] Descriptions, sbyte[] Alcohol);

    internal static List<PackAsset> Import(DefaultFileProvider provider, string work)
    {
        try
        {
            var assets = new List<PackAsset>();
            var cards = new Card[Cards];
            var menu = provider.LoadPackage($"{Root}/Art/UI/GameMenu/WB_TrickList.uasset").GetExports()
                .Single(export => export.Name == "Default__WB_TrickList_C");
            string? back = BarLayout.Property(menu, "CardBackTexture")?["AssetPathName"]?.Value<string>();
            if (back is null) throw new InvalidDataException("Missing the installed trick card back.");
            assets.Add(Texture(provider, work, BackTexture, back));

            for (int i = 0; i < Cards; ++i)
            {
                var item = provider.LoadPackage($"{Root}/Gameplay/MainGame/SkillItem/DA_SkillItemV2_{i + 1:0000}.uasset")
                    .GetExports().Single(export => export.ExportType == "BCS_SkillItemDataAsset");
                if (BarLayout.Property(item, "SkillItemID")?.Value<int>() != i + 1)
                    throw new InvalidDataException("Unexpected installed trick card order.");

                var skills = BarLayout.Property(item, "SkillDataMap") as JArray
                    ?? throw new InvalidDataException("Missing installed trick card ranks.");
                var skill = skills.Single(row => row["Key"]?.Value<string>() == "EBCS_SkillType::ActiveSkill")["Value"]
                    ?? throw new InvalidDataException("Missing the active trick card entry.");
                var icons = skill["Icons"] as JArray ?? throw new InvalidDataException("Missing trick card art.");
                var entries = skill["RankDataMap"] as JArray ?? throw new InvalidDataException("Missing trick card rules.");
                var alcohol = (BarLayout.Property(item, "RankRequiredAlcohol") as JArray)?.Values<sbyte>().ToArray();
                if (icons.Count != Ranks || entries.Count != Ranks || alcohol?.Length != Ranks)
                    throw new InvalidDataException("Invalid count of installed card ranks.");
                var descriptions = new string[Ranks];
                for (int rank = 0; rank < Ranks; ++rank)
                {
                    string key = rank.ToString(System.Globalization.CultureInfo.InvariantCulture);
                    var entry = entries.Single(row => row["Key"]?.Value<string>() == key);
                    descriptions[rank] = TextKey(entry["Value"]?["SkillDescriptionMain"]);
                    assets.Add(Texture(provider, work, BackTexture + 1 + i * Ranks + rank,
                        ObjectPath(icons[rank]) ?? throw new InvalidDataException("Missing trick card art path.")));
                }

                string? preview = BarLayout.Property(item, "DescriptionImage")?["AssetPathName"]?.Value<string>();
                if (!string.IsNullOrEmpty(preview))
                {
                    try { assets.Add(Texture(provider, work, PreviewTexture + i, preview)); }
                    catch (Exception ex) when (OriginalAudio.ReadFailure(ex))
                    {
                        Console.Error.WriteLine($"Warning: Trick preview {i + 1}: {ex.GetBaseException().Message.Split('\n', 2)[0]}");
                    }
                }
                cards[i] = new Card(TextKey(BarLayout.Property(item, "ItemName")), descriptions, alcohol);
            }

            assets.Add(WriteRules(work, cards));
            assets.AddRange(WriteText(provider, work, cards));
            Console.WriteLine($"Imported {Cards} installed trick cards and their {Cards * Ranks} ranks.");
            return assets;
        }
        catch (Exception ex) when (OriginalAudio.ReadFailure(ex) || ex is ArgumentException or OverflowException)
        {
            Console.Error.WriteLine($"Warning: Original trick catalog: {ex.GetBaseException().Message.Split('\n', 2)[0]}");
            return [];
        }
    }

    private static string? ObjectPath(JToken? value) => value?["ObjectPath"]?.Value<string>();
    private static string TextKey(JToken? value) =>
        value?["TableId"]?.Value<string>() == TextTable && value["Key"]?.Value<string>() is { } key
            ? key : throw new InvalidDataException("Unexpected trick card text reference.");

    private static PackAsset Texture(DefaultFileProvider provider, string work, int id, string reference)
    {
        const string prefix = "/Game/Bacchus/Art/Prop/";
        int suffix = reference.LastIndexOf('.');
        if (!reference.StartsWith(prefix, StringComparison.Ordinal) || suffix <= prefix.Length ||
            reference[..suffix].Split('/').Contains(".."))
            throw new InvalidDataException("Invalid installed trick texture path.");
        var texture = provider.LoadPackage($"{Root}/Art/Prop/{reference[prefix.Length..suffix]}.uasset")
            .GetExports().OfType<UTexture2D>().Single();
        var image = TextureDecoder.Decode(texture, new ExportOptions(), CancellationToken.None);
        if (image is null || image.PixelFormat != EPixelFormat.PF_R8G8B8A8 ||
            image.Width <= 0 || image.Height <= 0 || image.Data.LongLength != 4L * image.Width * image.Height)
            throw new InvalidDataException("Invalid trick texture data.");

        var (width, height, rgba) = (image.Width, image.Height, image.Data);
        while (width > 256 || height > 512) rgba = UeExtractor.HalfTexture(rgba, ref width, ref height);
        string name = $"trick-{id}.etc2", path = Path.Combine(work, name);
        File.WriteAllBytes(path, Etc2Encoder.Encode(rgba, width, height));
        return new PackAsset(AssetKind.Etc2Texture, (uint)id, name, (uint)width, (uint)height, path);
    }

    private static PackAsset WriteRules(string work, Card[] cards)
    {
        string path = Path.Combine(work, "trick-catalog.bin");
        using var output = new BinaryWriter(File.Create(path));
        output.Write("TRK1"u8);
        output.Write((byte)Cards);
        output.Write((byte)Ranks);
        output.Write((ushort)0);
        for (int i = 0; i < Cards; ++i)
        {
            output.Write(NativeIds[i]);
            foreach (sbyte alcohol in cards[i].Alcohol) output.Write(alcohol);
        }
        return new PackAsset(AssetKind.TrickCatalog, 0, "trick-catalog.bin", 0, 0, path);
    }

    private static IEnumerable<PackAsset> WriteText(DefaultFileProvider provider, string work, Card[] cards)
    {
        var table = provider.LoadPackage($"{Root}/Text/{TextTable}.uasset").GetExports()
            .Single(export => export.Name == TextTable);
        var languages = (BarLayout.Property(table, "Languages") as JArray)?.Values<string>().ToArray()
            ?? throw new InvalidDataException("Missing trick catalog languages.");
        var rows = (BarLayout.Property(table, "LocalizeTexts") as JArray)?.OfType<JObject>()
            .ToDictionary(e => e["Key"]!.Value<string>()!, e => (JArray?)e["Texts"], StringComparer.Ordinal)
            ?? throw new InvalidDataException("Missing trick catalog text.");
        var assets = new List<PackAsset>();
        for (int i = 0; i < languages.Length; ++i)
        {
            if (languages[i] is not { } language || !ReactionSubtitles.IsLanguage(language)) continue;
            string Text(string key) => (string?)rows.GetValueOrDefault(key)?[i] ?? "";
            var text = cards.SelectMany(card => card.Descriptions.Select(description =>
                $"{Text(card.Title)}\n{Text(description)}")).ToArray();
            if (text.Any(entry => entry.EndsWith('\n') || entry.StartsWith('\n'))) continue;
            try
            {
                assets.Add(BarDialogue.Render(work, language, (uint)i + 1, text, AssetKind.TrickText));
            }
            catch (Exception ex) when (OriginalAudio.ReadFailure(ex))
            {
                Console.Error.WriteLine($"Warning: Trick catalog text {language}: {ex.GetBaseException().Message.Split('\n', 2)[0]}");
            }
        }
        if (!assets.Any(asset => asset.Name == "en")) throw new InvalidDataException("Missing English trick catalog fallback.");
        return assets;
    }

    internal static void Verify(Stream pak, PakIndex index)
    {
        var table = index.Entries.SingleOrDefault(entry => entry.Kind == AssetKind.TrickCatalog);
        var texts = index.Entries.Where(entry => entry.Kind == AssetKind.TrickText).ToArray();
        if (table is null && texts.Length == 0) return;
        if (table is null || table.Id != 0 || table.Param0 != 0 || table.Param1 != 0 ||
            table.Size != 8 + Cards * (1 + Ranks) || !texts.Any(entry => entry.Name == "en"))
            throw new InvalidDataException("Incomplete trick catalog.");

        using var reader = new BinaryReader(pak, System.Text.Encoding.UTF8, leaveOpen: true);
        pak.Position = checked((long)table.Offset);
        if (!reader.ReadBytes(4).AsSpan().SequenceEqual("TRK1"u8) || reader.ReadByte() != Cards ||
            reader.ReadByte() != Ranks || reader.ReadUInt16() != 0)
            throw new InvalidDataException("Invalid trick catalog header.");
        for (int i = 0; i < Cards; ++i)
        {
            if (reader.ReadByte() != NativeIds[i]) throw new InvalidDataException("Unexpected card identification.");
            for (int rank = 0; rank < Ranks; ++rank)
                if (reader.ReadSByte() is < -8 or > 99) throw new InvalidDataException("Invalid card threshold.");
        }
        foreach (var text in texts)
        {
            pak.Position = checked((long)text.Offset);
            if (text.Param0 != 896 || text.Param1 != 112 || text.Size <= 8 + (Cards * Ranks + 1) * 4 ||
                !reader.ReadBytes(4).AsSpan().SequenceEqual("BDT1"u8) ||
                reader.ReadUInt16() != Cards * Ranks || reader.ReadUInt16() != 0)
                throw new InvalidDataException("Invalid localized trick catalog.");
        }
    }
}

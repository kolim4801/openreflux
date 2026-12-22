using System.Text;
using CUE4Parse.FileProvider;
using CUE4Parse.UE4.Assets.Exports.Texture;
using CUE4Parse_Conversion.Options;
using CUE4Parse_Conversion.Textures;
using Newtonsoft.Json.Linq;
using SixLabors.ImageSharp;
using SixLabors.ImageSharp.PixelFormats;
using SixLabors.ImageSharp.Processing;

namespace RefluxPack;

internal static class UiExtras
{
    private const string Content = "PUKEY_GODDESS_SHOT_TRICK/Content";
    private const string Root = Content + "/Bacchus";
    private const string UiTable = "DA_LocalizeTextData_UI", ItemTable = "DA_LocalizeTextData_Item";
    private static readonly string[] Ghosts = [
        "PF_GHOST_A_00_SilverKey_Menu", "PF_GHOST_A_00_GoldKey_Menu", "PF_GHOST_A_01_NormalTrick_Menu",
        "PF_GHOST_A_01_SpecialTrick_050_Menu", "PF_GHOST_A_01_SpecialTrick_060_Menu", "PF_GHOST_A_01_SpecialTrick_070_Menu",
        "PF_GHOST_A_01_SpecialTrick_080_Menu", "PF_GHOST_A_01_SpecialTrick_090_Menu", "PF_GHOST_A_01_SpecialTrick_100_Menu",
        "PF_GHOST_A_01_SpecialTrick_110_Menu", "PF_GHOST_A_02_PassiveNormal_Menu", "PF_GHOST_A_02_PassiveSpecial_Menu"];

    internal static List<PackAsset> Import(DefaultFileProvider provider, string work)
    {
        Directory.CreateDirectory(work);
        var tipsAsset = provider.LoadPackage($"{Root}/Gameplay/MainGame/Tips/DA_Tips.uasset").GetExports()
            .Single(e => e.Name == "DA_Tips");
        var tips = BarLayout.Property(tipsAsset, "Entries") as JArray
            ?? throw new InvalidDataException("Missing tips entries.");
        if (tips.Count != 17) throw new InvalidDataException("Invalid tips count.");
        string Table(JToken tip) => (string?)tip["TextTable"] is string name && name != "None" ? name : ItemTable;
        var tables = new Dictionary<string, (string?[] Languages, Dictionary<string, JArray?> Rows)>(StringComparer.Ordinal);
        foreach (string name in tips.Select(Table).Append(UiTable).Append(ItemTable).Distinct(StringComparer.Ordinal))
        {
            var table = provider.LoadPackage($"{Root}/Text/{name}.uasset").GetExports().Single(e => e.Name == name);
            var languages = (BarLayout.Property(table, "Languages") as JArray)?.Values<string>().ToArray()
                ?? throw new InvalidDataException($"Missing languages in {name}.");
            var textRows = BarLayout.Property(table, "LocalizeTexts") as JArray
                ?? throw new InvalidDataException($"Missing text in {name}.");
            tables.Add(name, (languages, textRows.OfType<JObject>().Where(row => (string?)row["Key"] != null)
                .ToDictionary(row => (string)row["Key"]!, row => (JArray?)row["Texts"], StringComparer.Ordinal)));
        }
        string? Get(string tableName, string lang, string key)
        {
            var table = tables[tableName];
            string? Find(string language)
            {
                int n = Array.IndexOf(table.Languages, language);
                return n >= 0 && table.Rows.TryGetValue(key, out var values) && values != null && n < values.Count
                    ? (string?)values[n] : null;
            }
            string? text = Find(lang);
            return string.IsNullOrWhiteSpace(text) ? Find("en") : text;
        }
        var languagesToRender = tables[UiTable].Languages
            .Where(s => s != null && s.Length <= 8 && ReactionSubtitles.IsLanguage(s)).Select(s => s!).Distinct().ToArray();
        if (!languagesToRender.Contains("en") || !languagesToRender.Contains("de"))
            throw new InvalidDataException("Missing required UI languages.");
        var locales = new List<(string Language, string Path)>();
        for (int i = 0; i < languagesToRender.Length; i++)
        {
            string lang = languagesToRender[i];
            try
            {
                var captions = new List<string?> { Get(UiTable, lang, "SYS_ATTENTION_010") };
                string[] attention = (Get(UiTable, lang, "SYS_ATTENTION_020") ?? "").Replace("\r\n", "\n").Split("\n\n");
                for (int j = 0; j < 4; j++) captions.Add(j < attention.Length ? attention[j].Trim() : "—");
                foreach (string key in new[] { "SYS_SELECT_DIFFICULTY", "SYS_SELECT_DIFFICULTY_01_TITLE",
                    "SYS_SELECT_DIFFICULTY_01_TEXT", "SYS_SELECT_DIFFICULTY_02_TITLE", "SYS_SELECT_DIFFICULTY_02_TEXT" })
                    captions.Add(Get(UiTable, lang, key));
                foreach (var tip in tips)
                {
                    string key = (string?)tip["TextKey"] ?? "";
                    string? title = Get(Table(tip), lang, key + "_TITLE");
                    captions.Add(string.IsNullOrWhiteSpace(title) ? (string?)tip["ID"] : title);
                }
                foreach (var tip in tips)
                {
                    string key = (string?)tip["TextKey"] ?? "";
                    string text = (Get(Table(tip), lang, key + "_TEXT") ?? "").Replace("\r\n", "\n");
                    while (text.Contains("\n\n", StringComparison.Ordinal)) text = text.Replace("\n\n", "\n");
                    if (text.Count(c => c == '\n') > 3 || text.Length > 220) text = text.Replace("\n", " ");
                    captions.Add(text.Trim());
                }
                string[] normalized = captions.Select(s => string.IsNullOrWhiteSpace(s) ? "—" : s.Replace("\r\n", "\n")).ToArray();
                locales.Add((lang, BarDialogue.Render(work, lang, (uint)i, normalized, AssetKind.UiStrings).Path));
            }
            catch (Exception ex) when (lang is not ("en" or "de") && OriginalAudio.ReadFailure(ex))
            { Console.Error.WriteLine($"Warning: UI text {lang}: {ex.Message}"); }
        }
        string uiPath = Path.Combine(work, "ui-strings.bin");
        using (var writer = new BinaryWriter(File.Create(uiPath)))
        {
            writer.Write("UIS1"u8); writer.Write(checked((ushort)locales.Count)); writer.Write((ushort)44);
            uint offset = checked((uint)(8 + locales.Count * 16));
            foreach (var locale in locales)
            {
                byte[] name = new byte[8]; Encoding.ASCII.GetBytes(locale.Language, name); writer.Write(name);
                uint size = checked((uint)new FileInfo(locale.Path).Length); writer.Write(offset); writer.Write(size);
                offset = checked(offset + size);
            }
            foreach (var locale in locales) { using var data = File.OpenRead(locale.Path); data.CopyTo(writer.BaseStream); }
        }
        string ghostPath = Path.Combine(work, "soul-ghosts.bin");
        using (var writer = new BinaryWriter(File.Create(ghostPath)))
        {
            writer.Write("GHO1"u8); writer.Write((ushort)12); writer.Write((ushort)4); writer.Write((ushort)96); writer.Write((ushort)96);
            foreach (string name in Ghosts)
            {
                var flipbook = provider.LoadPackage($"{Root}/Art/Character/Ghost/Animation_Menu/{name}.uasset")
                    .GetExports().Single(e => e.ExportType == "PaperFlipbook");
                var keys = BarLayout.Property(flipbook, "KeyFrames") as JArray
                    ?? throw new InvalidDataException("Missing ghost frames.");
                var textures = new List<string>();
                foreach (var key in keys)
                {
                    string spriteRef = (string?)key["Sprite"]?["ObjectPath"] ?? throw new InvalidDataException("Missing ghost sprite.");
                    var sprite = provider.LoadPackage(AssetPath(spriteRef)).GetExports().Single(e => e.ExportType == "PaperSprite");
                    string textureRef = (string?)BarLayout.Property(sprite, "BakedSourceTexture")?["ObjectPath"]
                        ?? (string?)BarLayout.Property(sprite, "SourceTexture")?["ObjectPath"]
                        ?? throw new InvalidDataException("Missing ghost texture.");
                    string texturePath = AssetPath(textureRef);
                    if (!textures.Contains(texturePath, StringComparer.Ordinal)) textures.Add(texturePath);
                }
                if (textures.Count == 0) throw new InvalidDataException("Empty ghost flipbook.");
                for (int f = 0; f < 4; f++)
                {
                    var texture = provider.LoadPackage(textures[f * textures.Count / 4]).GetExports().OfType<UTexture2D>().Single();
                    var decoded = TextureDecoder.Decode(texture, new ExportOptions(), CancellationToken.None);
                    if (decoded == null || decoded.Width <= 0 || decoded.Height <= 0 ||
                        decoded.Data.LongLength != (long)decoded.Width * decoded.Height * 4 ||
                        decoded.PixelFormat is not (EPixelFormat.PF_R8G8B8A8 or EPixelFormat.PF_B8G8R8A8))
                        throw new InvalidDataException("Invalid ghost texture.");
                    byte[] rgba = (byte[])decoded.Data.Clone();
                    if (decoded.PixelFormat == EPixelFormat.PF_B8G8R8A8)
                        for (int p = 0; p < rgba.Length; p += 4) (rgba[p], rgba[p + 2]) = (rgba[p + 2], rgba[p]);
                    using var image = Image.LoadPixelData<Rgba32>(rgba, decoded.Width, decoded.Height);
                    image.Mutate(op => op.Resize(new ResizeOptions { Size = new Size(96, 96), Mode = ResizeMode.Stretch,
                        Sampler = KnownResamplers.Triangle, PremultiplyAlpha = true }));
                    rgba = new byte[96 * 96 * 4]; image.CopyPixelDataTo(rgba);
                    byte[] encoded = Etc2Encoder.Encode(rgba, 96, 96);
                    if (encoded.Length != 9216) throw new InvalidDataException("Invalid ghost encoding.");
                    writer.Write(encoded);
                }
            }
        }
        var credits = provider.LoadPackage($"{Root}/EventScript/StaffRoll/DT_StaffRoll_Ending.uasset").GetExports()
            .Single(e => e.ExportType == "DataTable");
        var rows = JObject.FromObject(credits)["Rows"] as JObject ?? throw new InvalidDataException("Missing credit rows.");
        var creditRows = new List<(byte Kind, byte[] Left, byte[] Right)>();
        int blanks = 0;
        foreach (var row in rows.Properties().OrderBy(p => p.Name, StringComparer.Ordinal))
        {
            string left = ((string?)row.Value["Left"] ?? "").Trim();
            string center = ((string?)row.Value["Center"] ?? "").Trim();
            string right = ((string?)row.Value["Right"] ?? "").Trim();
            byte kind;
            if (left.Length == 0 && center.Length == 0 && right.Length == 0)
            { if (++blanks > 2) continue; kind = 0; }
            else
            {
                blanks = 0;
                if (center.Contains("アライアンス・アーツのロゴ", StringComparison.Ordinal)) { kind = 3; left = right = ""; }
                else if (center is "CHEERS, DARLING!" or "WHO YOU(Fuyuki Hayashi)" or "DEMON'S SHOT")
                { kind = 4; left = center; right = ""; }
                else if (center.Length != 0) { kind = 1; left = center; right = ""; }
                else kind = 2;
            }
            creditRows.Add((kind, Truncate(left), Truncate(right)));
        }
        string creditPath = Path.Combine(work, "credits.bin");
        using (var writer = new BinaryWriter(File.Create(creditPath)))
        {
            writer.Write("CRD1"u8); writer.Write(checked((ushort)creditRows.Count)); writer.Write((ushort)0);
            foreach (var row in creditRows)
            { writer.Write(row.Kind); writer.Write((byte)row.Left.Length); writer.Write((byte)row.Right.Length); writer.Write(row.Left); writer.Write(row.Right); }
        }
        Console.WriteLine($"Imported UI extras: {locales.Count} locales (44 strings), 12x4 soul ghosts, {creditRows.Count} credit rows.");
        return [new PackAsset(AssetKind.UiStrings, 0, "ui-strings.bin", 896, 112, uiPath),
            new PackAsset(AssetKind.SoulGhosts, 0, "soul-ghosts.bin", 12, 4, ghostPath),
            new PackAsset(AssetKind.CreditsData, 0, "credits.bin", (uint)creditRows.Count, 0, creditPath)];
    }

    private static string AssetPath(string reference)
    {
        int suffix = reference.LastIndexOf('.');
        if (!reference.StartsWith("/Game/", StringComparison.Ordinal) || suffix <= 6 || reference[..suffix].Split('/').Contains(".."))
            throw new InvalidDataException("Invalid ghost asset reference.");
        return $"{Content}/{reference[6..suffix]}.uasset";
    }

    private static byte[] Truncate(string value)
    {
        var bytes = new List<byte>();
        foreach (var rune in value.EnumerateRunes())
        {
            byte[] next = Encoding.UTF8.GetBytes(rune.ToString());
            if (bytes.Count + next.Length > 120) break;
            bytes.AddRange(next);
        }
        return bytes.ToArray();
    }

    internal static void Verify(Stream pak, PakIndex index)
    {
        using var reader = new BinaryReader(pak, Encoding.ASCII, leaveOpen: true);
        TocEntry? Find(AssetKind kind) => index.Entries.SingleOrDefault(e => e.Kind == kind && e.Id == 0);
        void Header(TocEntry entry, ReadOnlySpan<byte> magic, int minimum)
        {
            if (entry.Size < (ulong)minimum) throw new InvalidDataException("Truncated UI extras bank.");
            pak.Position = checked((long)entry.Offset);
            if (!reader.ReadBytes(4).AsSpan().SequenceEqual(magic)) throw new InvalidDataException("Invalid UI extras signature.");
        }
        if (Find(AssetKind.UiStrings) is { } text)
        {
            Header(text, "UIS1"u8, 8); int count = reader.ReadUInt16(), lines = reader.ReadUInt16();
            ulong next = 8UL + 16UL * (uint)count; var languages = new HashSet<string>(StringComparer.Ordinal);
            if (count == 0 || lines != 44 || next > text.Size || text.Param0 != 896 || text.Param1 != 112)
                throw new InvalidDataException("Invalid UI text count.");
            for (int i = 0; i < count; i++)
            {
                string lang = Encoding.ASCII.GetString(reader.ReadBytes(8)).TrimEnd('\0');
                uint off = reader.ReadUInt32(), size = reader.ReadUInt32();
                if (!ReactionSubtitles.IsLanguage(lang) || !languages.Add(lang) || off != next ||
                    (ulong)off + size > text.Size || size < 12UL + 4UL * (uint)lines)
                    throw new InvalidDataException("Invalid UI text locale.");
                long resume = pak.Position; pak.Position = checked((long)(text.Offset + off));
                if (!reader.ReadBytes(4).AsSpan().SequenceEqual("BDT1"u8) || reader.ReadUInt16() != lines ||
                    reader.ReadUInt16() != 0 || reader.ReadUInt32() != 0) throw new InvalidDataException("Invalid UI captions.");
                uint previous = 0, payload = checked(size - (uint)(12 + 4 * lines));
                for (int row = 0; row < lines; row++)
                {
                    uint end = reader.ReadUInt32();
                    if (end <= previous || end > payload) throw new InvalidDataException("Invalid UI caption offsets.");
                    previous = end;
                }
                if (previous != payload) throw new InvalidDataException("Incomplete UI captions.");
                pak.Position = resume; next += size;
            }
            if (next != text.Size || !languages.Contains("en")) throw new InvalidDataException("Incomplete UI text bank.");
        }
        if (Find(AssetKind.SoulGhosts) is { } ghosts)
        {
            Header(ghosts, "GHO1"u8, 12);
            if (reader.ReadUInt16() != 12 || reader.ReadUInt16() != 4 || reader.ReadUInt16() != 96 || reader.ReadUInt16() != 96 ||
                ghosts.Param0 != 12 || ghosts.Param1 != 4 || ghosts.Size != 12UL + 12UL * 4 * 9216)
                throw new InvalidDataException("Invalid ghost bank.");
        }
        if (Find(AssetKind.CreditsData) is { } credits)
        {
            Header(credits, "CRD1"u8, 8); int count = reader.ReadUInt16();
            if (count != credits.Param0 || reader.ReadUInt16() != 0) throw new InvalidDataException("Invalid credits header.");
            ulong position = 8;
            for (int i = 0; i < count; i++)
            {
                if (credits.Size - position < 3) throw new InvalidDataException("Truncated credit row.");
                byte kind = reader.ReadByte(), left = reader.ReadByte(), right = reader.ReadByte(); position += 3;
                if (kind > 4 || left > 120 || right > 120 || (ulong)left + right > credits.Size - position)
                    throw new InvalidDataException("Invalid credit row.");
                position += (uint)(left + right); pak.Position = checked((long)(credits.Offset + position));
            }
            if (position != credits.Size) throw new InvalidDataException("Incomplete credit bank.");
        }
    }
}

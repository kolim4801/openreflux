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

internal static class DuelEffects
{
    private const string Content = "PUKEY_GODDESS_SHOT_TRICK/Content";
    private const string Root = Content + "/Bacchus";
    internal const uint SfxBase = 0x7_0010u;

    private static readonly (string Path, ushort Frames, ushort Width, ushort Height)[] Vfx = [
        ("Art/Effect/TrickEffect/Animation/PF_TRICKEFFECT_CONFUSE_A", 12, 256, 256),
        ("Art/Effect/TrickEffect/Animation/PF_TRICKEFFECT_FIRE_A", 12, 256, 192),
        ("Art/Effect/TrickEffect/Animation/PF_TRICKEFFECT_HAMMER_A", 10, 256, 192),
        ("Art/Effect/TrickEffect/Animation/PF_TRICKEFFECT_SMOKE_A", 10, 256, 192),
        ("Art/Effect/TrickEffect/Animation/PF_TRICKEFFECT_THUNDER_A", 10, 256, 192),
        ("Art/Prop/CoinFlip/Animation/PF_COINFLIP_A_1212", 12, 192, 192)];
    private static readonly string[] CutInKeys = ["Bottle", "Rule", "Card", "BottleBottle", "BottleRule",
        "BottleCard", "RuleRule", "RuleCard", "CardCard"];

    internal static List<PackAsset> Import(DefaultFileProvider provider, string work)
    {
        Directory.CreateDirectory(work);
        string vfxPath = Path.Combine(work, "duel-vfx.bin");
        string cutinPath = Path.Combine(work, "fam-cutins.bin");
        try
        {
            WriteBank(provider, vfxPath, "VFX1", Vfx.Select(item =>
                ($"{Root}/{item.Path}.uasset", item.Frames, item.Width, item.Height)).ToArray());
        }
        catch (Exception ex) { throw new InvalidDataException("Failed to import duel VFX flipbooks.", ex); }
        try
        {
            var data = provider.LoadPackage($"{Root}/Gameplay/MainGame/SkillItem/FamSkill/DA_FamTrickCutIn.uasset")
                .GetExports().Single(e => e.Name == "DA_FamTrickCutIn");
            var entries = BarLayout.Property(data, "Flipbooks") as JArray
                ?? throw new InvalidDataException("Missing Femme cut-in flipbooks.");
            var books = CutInKeys.Select(key =>
            {
                var value = entries.Single(row => ((string?)row["Key"])?.Split("::").Last() == key)["Value"];
                string reference = (string?)value?["ObjectPath"] ?? (string?)value?["AssetPathName"]
                    ?? (string?)value?["Path"]?["AssetPathName"]
                    ?? throw new InvalidDataException($"Missing Femme cut-in {key} reference.");
                return (AssetPath(reference), (ushort)6, (ushort)512, (ushort)288);
            }).ToArray();
            WriteBank(provider, cutinPath, "FCI1", books);
        }
        catch (Exception ex) { throw new InvalidDataException("Failed to import Femme cut-in flipbooks.", ex); }

        var assets = new List<PackAsset> {
            new(AssetKind.DuelVfx, 0, "duel-vfx.bin", (uint)Vfx.Length, 0, vfxPath),
            new(AssetKind.FamCutIns, 0, "fam-cutins.bin", (uint)CutInKeys.Length, 0, cutinPath) };
        string[] names = ["FemmeTrick_Bottle", "FemmeTrick_Rule", "FemmeTrick_Card",
            "FemmeTrick_Combo1", "FemmeTrick_Combo2", "me004"];
        int audioCount = 0;
        for (int i = 0; i < names.Length; i++)
        {
            try
            {
                string output = OriginalAudio.DecodePcm(provider, i == 5 ? "ME" : "SE", names[i], work, 2);
                assets.Add(new PackAsset(AssetKind.AudioPcm, SfxBase + (uint)i, names[i] + ".pcm", 48000, 2, output));
                audioCount++;
            }
            catch (Exception ex) when (ex is KeyNotFoundException || OriginalAudio.ReadFailure(ex))
            { Console.Error.WriteLine($"Warning: Duel audio {names[i]}: {ex.GetBaseException().Message}"); }
        }
        Console.WriteLine($"Imported duel effects: {Vfx.Length} VFX flipbooks, {CutInKeys.Length} Femme cut-ins, {audioCount}/6 audio clips.");
        return assets;
    }

    private static string AssetPath(string reference)
    {
        int suffix = reference.LastIndexOf('.');
        if (!reference.StartsWith("/Game/", StringComparison.Ordinal) || suffix <= 6 ||
            reference.Contains("..", StringComparison.Ordinal) || reference.Contains('\\') ||
            reference.IndexOf('.', 6) != suffix || reference.IndexOf('/', suffix) >= 0)
            throw new InvalidDataException($"Invalid duel asset reference: {reference}.");
        return $"{Content}/{reference[6..suffix]}.uasset";
    }

    private static void WriteBank(DefaultFileProvider provider, string path, string magic,
        (string Path, ushort Frames, ushort Width, ushort Height)[] books)
    {
        using var writer = new BinaryWriter(File.Create(path));
        writer.Write(Encoding.ASCII.GetBytes(magic)); writer.Write(checked((ushort)books.Length)); writer.Write((ushort)0);
        long descriptors = writer.BaseStream.Position;
        writer.BaseStream.Position += books.Length * 16;
        foreach (var book in books)
        {
            try
            {
                var flipbook = provider.LoadPackage(book.Path).GetExports().Single(e => e.ExportType == "PaperFlipbook");
                var keys = BarLayout.Property(flipbook, "KeyFrames") as JArray
                    ?? throw new InvalidDataException("Missing keyframes.");
                double rate = (double?)BarLayout.Property(flipbook, "FramesPerSecond") ?? 24;
                if (!double.IsFinite(rate)) throw new InvalidDataException("Invalid frame rate.");
                ushort fps = (ushort)Math.Clamp((int)Math.Round(Math.Clamp(rate, 1, 60)), 1, 60);
                var frames = new List<string>();
                foreach (var key in keys)
                {
                    string spriteRef = (string?)key["Sprite"]?["ObjectPath"]
                        ?? throw new InvalidDataException("Missing sprite reference.");
                    int run = (int?)key["FrameRun"] ?? 1;
                    if (run < 1 || run > 100000 - frames.Count) throw new InvalidDataException("Invalid frame duration.");
                    frames.AddRange(Enumerable.Repeat(AssetPath(spriteRef), run));
                }
                if (frames.Count == 0) throw new InvalidDataException("Empty flipbook.");
                uint offset = checked((uint)writer.BaseStream.Position);
                uint frameBytes = checked((uint)(((book.Width + 3) / 4) * ((book.Height + 3) / 4) * 16));
                for (int frame = 0; frame < book.Frames; frame++)
                {
                    var sprite = provider.LoadPackage(frames[(int)((long)frame * frames.Count / book.Frames)])
                        .GetExports().Single(e => e.ExportType == "PaperSprite");
                    string textureRef = (string?)BarLayout.Property(sprite, "BakedSourceTexture")?["ObjectPath"]
                        ?? (string?)BarLayout.Property(sprite, "SourceTexture")?["ObjectPath"]
                        ?? throw new InvalidDataException("Missing sprite texture.");
                    var texture = provider.LoadPackage(AssetPath(textureRef)).GetExports().OfType<UTexture2D>().Single();
                    var decoded = TextureDecoder.Decode(texture, new ExportOptions(), CancellationToken.None);
                    if (decoded == null || decoded.Width <= 0 || decoded.Height <= 0 ||
                        decoded.Data.LongLength != (long)decoded.Width * decoded.Height * 4 ||
                        decoded.PixelFormat is not (EPixelFormat.PF_R8G8B8A8 or EPixelFormat.PF_B8G8R8A8))
                        throw new InvalidDataException("Invalid sprite texture.");
                    byte[] rgba = (byte[])decoded.Data.Clone();
                    if (decoded.PixelFormat == EPixelFormat.PF_B8G8R8A8)
                        for (int p = 0; p < rgba.Length; p += 4) (rgba[p], rgba[p + 2]) = (rgba[p + 2], rgba[p]);
                    using var image = Image.LoadPixelData<Rgba32>(rgba, decoded.Width, decoded.Height);
                    var uv = BarLayout.Property(sprite, "BakedSourceUV") ?? BarLayout.Property(sprite, "SourceUV");
                    var dim = BarLayout.Property(sprite, "BakedSourceDimension") ?? BarLayout.Property(sprite, "SourceDimension");
                    float x = uv?["X"]?.Value<float>() ?? 0, y = uv?["Y"]?.Value<float>() ?? 0;
                    float width = dim?["X"]?.Value<float>() ?? 0, height = dim?["Y"]?.Value<float>() ?? 0;
                    bool validDim = width > 0 && height > 0 && width <= decoded.Width && height <= decoded.Height;
                    if (validDim || x != 0 || y != 0)
                    {
                        int ux = (int)Math.Clamp(x, 0, decoded.Width - 1), uy = (int)Math.Clamp(y, 0, decoded.Height - 1);
                        int uw = (int)Math.Clamp(validDim ? width : decoded.Width, 1, decoded.Width - ux);
                        int uh = (int)Math.Clamp(validDim ? height : decoded.Height, 1, decoded.Height - uy);
                        if (ux != 0 || uy != 0 || uw != decoded.Width || uh != decoded.Height)
                            image.Mutate(op => op.Crop(new Rectangle(ux, uy, uw, uh)));
                    }
                    image.Mutate(op => op.Resize(new ResizeOptions { Size = new Size(book.Width, book.Height),
                        Mode = ResizeMode.Stretch, Sampler = KnownResamplers.Triangle, PremultiplyAlpha = true }));
                    rgba = new byte[book.Width * book.Height * 4]; image.CopyPixelDataTo(rgba);
                    byte[] encoded = Etc2Encoder.Encode(rgba, book.Width, book.Height);
                    if (encoded.Length != frameBytes) throw new InvalidDataException("Invalid ETC2 frame size.");
                    writer.Write(encoded);
                }
                long end = writer.BaseStream.Position; writer.BaseStream.Position = descriptors;
                writer.Write(book.Frames); writer.Write(book.Width); writer.Write(book.Height); writer.Write(fps);
                writer.Write(offset); writer.Write(frameBytes); descriptors += 16; writer.BaseStream.Position = end;
            }
            catch (Exception ex) { throw new InvalidDataException($"Invalid flipbook {book.Path}.", ex); }
        }
    }

    internal static void Verify(Stream pak, PakIndex index)
    {
        using var reader = new BinaryReader(pak, Encoding.ASCII, leaveOpen: true);
        void Bank(AssetKind kind, string magic, (ushort Frames, ushort Width, ushort Height)[] expected)
        {
            var entry = index.Entries.SingleOrDefault(e => e.Kind == kind && e.Id == 0);
            if (entry == null) return;
            ulong next = 8UL + (ulong)expected.Length * 16;
            if (entry.Size < next || entry.Param0 != expected.Length || entry.Param1 != 0)
                throw new InvalidDataException($"Invalid {magic} bank size or parameters.");
            pak.Position = checked((long)entry.Offset);
            if (!reader.ReadBytes(4).AsSpan().SequenceEqual(Encoding.ASCII.GetBytes(magic)) ||
                reader.ReadUInt16() != expected.Length || reader.ReadUInt16() != 0)
                throw new InvalidDataException($"Invalid {magic} header.");
            foreach (var item in expected)
            {
                ushort frames = reader.ReadUInt16(), width = reader.ReadUInt16(), height = reader.ReadUInt16(), fps = reader.ReadUInt16();
                uint offset = reader.ReadUInt32(), frameBytes = reader.ReadUInt32();
                uint size = (uint)(((item.Width + 3) / 4) * ((item.Height + 3) / 4) * 16);
                if (frames != item.Frames || width != item.Width || height != item.Height || fps is < 1 or > 60 ||
                    frameBytes != size || offset != next)
                    throw new InvalidDataException($"Invalid {magic} descriptor.");
                next += (ulong)frames * frameBytes;
                if (next > entry.Size) throw new InvalidDataException($"Truncated {magic} payload.");
            }
            if (next != entry.Size) throw new InvalidDataException($"Invalid {magic} payload size.");
        }
        Bank(AssetKind.DuelVfx, "VFX1", Vfx.Select(item => (item.Frames, item.Width, item.Height)).ToArray());
        Bank(AssetKind.FamCutIns, "FCI1", CutInKeys.Select(_ => ((ushort)6, (ushort)512, (ushort)288)).ToArray());
    }
}

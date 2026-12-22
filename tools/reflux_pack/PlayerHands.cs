using CUE4Parse.FileProvider;
using CUE4Parse.UE4.Assets.Exports.Texture;
using CUE4Parse_Conversion.Options;
using CUE4Parse_Conversion.Textures;

namespace RefluxPack;

internal static class PlayerHands
{
    private const string ResourceDirectory =
        "PUKEY_GODDESS_SHOT_TRICK/Content/Bacchus/Art/Character/Player/Media";

    public static List<PackAsset> Import(DefaultFileProvider provider, string work)
    {
        var assets = ImportSequence(provider, work, "T2DArray_Player_Drink", "drink", 20, 12);
        var hold = ImportSequence(provider, work, "T2DArray_Player_WaitCheer", "hold", 32, 1);
        var toast = ImportSequence(provider, work, "T2DArray_Player_Cheer", "toast", 33, 7);
        // Keep the hold and toast together so a partial import cannot play half a toast.
        if (hold.Count == 1 && toast.Count == 7)
        {
            assets.AddRange(hold);
            assets.AddRange(toast);
            if (assets.Count == 20 && HandTiming.Import(provider, work) is { } timing)
                assets.Add(timing);
        }
        return assets;
    }

    private static List<PackAsset> ImportSequence(DefaultFileProvider provider, string work,
        string resource, string label, uint firstTexture, int expectedFrames)
    {
        try
        {
            var texture = provider.LoadPackage($"{ResourceDirectory}/{resource}.uasset").GetExports().OfType<UTexture2DArray>().Single();
            var frames = TextureDecoder.DecodeTextureArray(texture, new ExportOptions(), CancellationToken.None);
            if (frames == null || frames.Length != expectedFrames)
                throw new InvalidDataException($"Expected {expectedFrames} frames for {resource}.");

            var assets = new List<PackAsset>(expectedFrames);
            for (int i = 0; i < frames.Length; ++i)
            {
                var frame = frames[i];
                var (width, height, rgba) = (frame.Width, frame.Height, frame.Data);
                if (frame.PixelFormat != EPixelFormat.PF_R8G8B8A8 ||
                    width <= 0 || height <= 0 || rgba.LongLength != 4L * width * height)
                    throw new InvalidDataException($"Invalid frame {i} for {resource}.");

                while (width > 960 || height > 540)
                    rgba = UeExtractor.HalfTexture(rgba, ref width, ref height);
                KeyGreen(rgba);
                string name = $"player_{label}_{i:D2}.etc2";
                string path = Path.Combine(work, name);
                File.WriteAllBytes(path, Etc2Encoder.Encode(rgba, width, height));
                assets.Add(new PackAsset(AssetKind.Etc2Texture, firstTexture + (uint)i, name,
                    (uint)width, (uint)height, path));
            }
            return assets;
        }
        catch (Exception ex)
        {
            Console.Error.WriteLine($"Warning: Original player hand asset {resource}: {ex.GetBaseException().Message}");
            return [];
        }
    }

    private static void KeyGreen(byte[] rgba)
    {
        for (int i = 0; i < rgba.Length; i += 4)
        {
            int foregroundGreen = Math.Max(rgba[i], rgba[i + 2]);
            int excess = rgba[i + 1] - foregroundGreen;
            // BC1 preserves the cooked green screen in RGB. Use a ramp on the compressed edges.
            int alpha = 255 - Math.Clamp((excess - 28) * 255 / 84, 0, 255);
            if (alpha < 255)
                rgba[i + 1] = (byte)foregroundGreen;
            rgba[i + 3] = (byte)alpha;
        }
    }
}

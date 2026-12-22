using CUE4Parse.FileProvider;
using CUE4Parse.UE4.Assets.Exports;
using CUE4Parse.UE4.Assets.Exports.Texture;
using CUE4Parse.UE4.Objects.UObject;
using CUE4Parse_Conversion.Options;
using CUE4Parse_Conversion.Textures;
using Newtonsoft.Json.Linq;
using SixLabors.ImageSharp;
using SixLabors.ImageSharp.PixelFormats;
using SixLabors.ImageSharp.Processing;

namespace RefluxPack;

internal static class TrayArt
{
    private const string Root = "PUKEY_GODDESS_SHOT_TRICK/Content/Bacchus";
    private const int Bottles = 12, Sequences = 4;
    private const int Tile = 128, Columns = 8, MaxTiles = 128, Header = 8 + Sequences * 8;
    private static readonly string[] Flipbooks = ["Flipbook Start", "Flipbook Loop", "Flipbook Selected", "Flipbook Pick"];
    private sealed record Frame(byte[] Pixels, Rectangle Bounds, Size Canvas);
    private sealed record Sequence(float Rate, List<Frame> Frames);

    internal static PackAsset? Import(DefaultFileProvider provider, string work)
    {
        try
        {
            var bottles = new List<Frame>(Bottles);
            for (int id = 1; id <= Bottles; ++id)
            {
                var drink = provider.LoadPackage($"{Root}/Gameplay/MainGame/Drink/DA_Drink_{10 * id:0000}.uasset")
                    .GetExports().Single(obj => obj.ExportType == "BCS_DrinkDataAsset");
                var reference = (string?)BarLayout.Property(drink,"Icon")?["ObjectPath"]
                    ?? throw new InvalidDataException("Missing the installed bottle image.");
                var texture = Load(provider,reference,"/Art/Prop/Drink/Texture/","Texture2D") as UTexture2D
                    ?? throw new InvalidDataException("Invalid installed bottle image type.");
                var frame = ReadFrame(texture);
                if (frame.Bounds.IsEmpty) throw new InvalidDataException("Empty installed bottle image.");
                bottles.Add(frame);
            }

            var glassClass = provider.Files.Values.Single(entry =>
                entry.Path.StartsWith($"{Root}/",StringComparison.Ordinal) &&
                entry.Path.EndsWith("/BP_Glass.uasset",StringComparison.Ordinal));
            var glass = provider.LoadPackage(glassClass).GetExports().Single(obj => obj.Name == "Default__BP_Glass_C");
            var glassFrames = new Dictionary<string,Frame>(StringComparer.Ordinal);
            var sequences = Flipbooks.Select(property =>
            {
                var reference = (string?)BarLayout.Property(glass,property)?["ObjectPath"]
                    ?? throw new InvalidDataException($"Missing the installed glass {property}.");
                return ReadSequence(provider,reference,glassFrames);
            }).ToArray();
            int tiles = Bottles + sequences.Sum(sequence => sequence.Frames.Count);
            if (tiles > MaxTiles) throw new InvalidDataException("The installed tray artwork exceeds the native atlas.");
            int width = Columns * Tile, height = (tiles + Columns - 1) / Columns * Tile;
            using var atlas = new Image<Rgba32>(width,height);
            DrawGroup(atlas,bottles,0);
            DrawGroup(atlas,sequences.SelectMany(sequence => sequence.Frames).ToList(),Bottles);
            var pixels = new byte[width * height * 4];
            atlas.CopyPixelDataTo(pixels);

            string file = Path.Combine(work,"duel-tray.bin");
            using var output = new BinaryWriter(File.Create(file));
            output.Write("DPA1"u8);
            output.Write((ushort)tiles);
            output.Write((byte)Bottles);
            output.Write((byte)Sequences);
            int first = Bottles;
            foreach (var sequence in sequences)
            {
                output.Write((ushort)first);
                output.Write((ushort)sequence.Frames.Count);
                output.Write(sequence.Rate);
                first += sequence.Frames.Count;
            }
            output.Write(Etc2Encoder.Encode(pixels,width,height));
            Console.WriteLine($"Imported {Bottles} installed bottle images and {tiles - Bottles} glass frames.");
            return new PackAsset(AssetKind.TrayArt,0,"duel-tray.bin",(uint)width,(uint)height,file);
        }
        catch (Exception ex) when (OriginalAudio.ReadFailure(ex) || ex is ArgumentException or OverflowException)
        {
            Console.Error.WriteLine($"Warning: Original tray artwork: {ex.GetBaseException().Message.Split('\n',2)[0]}");
            return null;
        }
    }

    private static UObject Load(DefaultFileProvider provider, string reference, string prefix, string type)
    {
        string start = "/Game/Bacchus" + prefix;
        int suffix = reference.LastIndexOf('.');
        if (!reference.StartsWith(start,StringComparison.Ordinal) || suffix <= start.Length ||
            reference[..suffix].Split('/').Contains(".."))
            throw new InvalidDataException("Invalid installed tray image path.");
        return provider.LoadPackage($"{Root}{reference["/Game/Bacchus".Length..suffix]}.uasset").GetExports()
            .Single(obj => obj.ExportType == type);
    }

    private static Sequence ReadSequence(DefaultFileProvider provider, string reference, Dictionary<string,Frame> cache)
    {
        var book = Load(provider,reference,"/Art/Prop/Glass/Animation/","PaperFlipbook");
        var frames = BarLayout.Property(book,"KeyFrames") as JArray
            ?? throw new InvalidDataException("Missing installed glass animation frames.");
        float fps = BarLayout.Property(book,"FramesPerSecond")?.Value<float>() ?? 15;
        if (!(fps is >= 1 and <= 60)) throw new InvalidDataException("Invalid installed glass animation speed.");
        var sequence = new List<Frame>();
        foreach (var key in frames)
        {
            string spritePath = (string?)key["Sprite"]?["ObjectPath"]
                ?? throw new InvalidDataException("Missing the installed glass sprite path.");
            int run = (int?)key["FrameRun"] ?? 0;
            if (run < 1 || run > MaxTiles - Bottles - sequence.Count)
                throw new InvalidDataException("Invalid installed glass animation duration.");
            if (!cache.TryGetValue(spritePath,out var frame))
            {
                var sprite = Load(provider,spritePath,"/Art/Prop/Glass/Texture/","PaperSprite");
                var texture = sprite.GetOrDefault<FPackageIndex>("BakedSourceTexture")?.Load<UTexture2D>()
                    ?? throw new InvalidDataException("Missing installed glass texture.");
                var dimension = BarLayout.Property(sprite,"BakedSourceDimension");
                var origin = BarLayout.Property(sprite,"BakedSourceUV");
                frame = ReadFrame(texture);
                if (dimension?["X"]?.Value<float>() != frame.Canvas.Width ||
                    dimension?["Y"]?.Value<float>() != frame.Canvas.Height ||
                    (origin?["X"]?.Value<float>() ?? 0) != 0 || (origin?["Y"]?.Value<float>() ?? 0) != 0)
                    throw new InvalidDataException("Unsupported installed glass sprite canvas.");
                cache.Add(spritePath,frame);
            }
            sequence.AddRange(Enumerable.Repeat(frame,run));
        }
        if (sequence.Count == 0) throw new InvalidDataException("Empty installed glass animation.");
        return new Sequence(fps,sequence);
    }

    private static Frame ReadFrame(UTexture2D texture)
    {
        var image = TextureDecoder.Decode(texture,new ExportOptions(),CancellationToken.None);
        if (image is null || image.PixelFormat != EPixelFormat.PF_R8G8B8A8 ||
            image.Width is < 1 or > 2048 || image.Height is < 1 or > 2048 ||
            image.Data.LongLength != 4L * image.Width * image.Height)
            throw new InvalidDataException("Invalid installed tray art texture.");
        int left = image.Width, top = image.Height, right = 0, bottom = 0;
        for (int y = 0; y < image.Height; ++y)
        for (int x = 0; x < image.Width; ++x)
        {
            int alpha = 4 * (y * image.Width + x) + 3;
            if (image.Data[alpha] < 85)
            {
                image.Data[alpha] = 0;
                continue;
            }
            left = Math.Min(x,left);
            top = Math.Min(y,top);
            right = Math.Max(x + 1,right);
            bottom = Math.Max(y + 1,bottom);
        }
        var canvas = new Size(image.Width,image.Height);
        if (right <= left || bottom <= top) return new Frame([],Rectangle.Empty,canvas);
        var bounds = new Rectangle(left,top,right-left,bottom-top);
        var pixels = new byte[4 * bounds.Width * bounds.Height];
        for (int y = 0; y < bounds.Height; ++y)
            image.Data.AsSpan(4 * ((top+y) * canvas.Width + left),4 * bounds.Width)
                .CopyTo(pixels.AsSpan(4*y*bounds.Width,4*bounds.Width));
        return new Frame(pixels,bounds,canvas);
    }

    private static void DrawGroup(Image<Rgba32> atlas, IReadOnlyList<Frame> frames, int first)
    {
        if (frames.Any(frame => frame.Canvas != frames[0].Canvas))
            throw new InvalidDataException("The installed tray images do not share their authored canvas.");
        var visible = frames.Where(frame => !frame.Bounds.IsEmpty).Select(frame => frame.Bounds).ToArray();
        if (visible.Length == 0) throw new InvalidDataException("Blank local tray art group.");
        int left = visible.Min(rect => rect.Left), top = visible.Min(rect => rect.Top);
        int width = visible.Max(rect => rect.Right) - left, height = visible.Max(rect => rect.Bottom) - top;
        float scale = (Tile - 8f) / Math.Max(width,height);
        int marginX = (Tile - (int)MathF.Round(width*scale)) / 2;
        int marginY = (Tile - (int)MathF.Round(height*scale)) / 2;
        for (int i = 0; i < frames.Count; ++i)
        {
            var frame = frames[i];
            if (frame.Bounds.IsEmpty) continue;
            var bounds = frame.Bounds;
            int x = (int)MathF.Round((bounds.Left - left) * scale), y = (int)MathF.Round((bounds.Top - top) * scale);
            int w = Math.Max(1,(int)MathF.Round((bounds.Right - left) * scale) - x);
            int h = Math.Max(1,(int)MathF.Round((bounds.Bottom - top) * scale) - y);
            using var image = Image.LoadPixelData<Rgba32>(frame.Pixels,bounds.Width,bounds.Height);
            image.Mutate(op => op.Resize(w,h));
            int tile = first + i;
            atlas.Mutate(op => op.DrawImage(image,new Point((tile % Columns)*Tile + marginX + x,
                (tile / Columns)*Tile + marginY + y),1f));
        }
    }

    internal static void Verify(Stream pak, PakIndex index)
    {
        var asset = index.Entries.SingleOrDefault(entry => entry.Kind == AssetKind.TrayArt);
        if (asset is null) return;
        if (asset.Id != 0 || asset.Param0 != Columns*Tile || asset.Size <= Header)
            throw new InvalidDataException("Invalid duel tray art entry.");
        pak.Position = checked((long)asset.Offset);
        using var input = new BinaryReader(pak,System.Text.Encoding.UTF8,leaveOpen:true);
        if (!input.ReadBytes(4).AsSpan().SequenceEqual("DPA1"u8))
            throw new InvalidDataException("Invalid tray art signature.");
        ushort count = input.ReadUInt16();
        if (count is <= Bottles or > MaxTiles || input.ReadByte() != Bottles || input.ReadByte() != Sequences ||
            asset.Param1 != Tile * ((count + Columns - 1) / Columns) ||
            asset.Size != Header + (ulong)asset.Param0 * asset.Param1)
            throw new InvalidDataException("Invalid tray atlas dimensions.");
        int next = Bottles;
        for (int i = 0; i < Sequences; ++i)
        {
            ushort first = input.ReadUInt16(), frames = input.ReadUInt16();
            float fps = input.ReadSingle();
            if (first != next || frames == 0 || !(fps is >= 1 and <= 60))
                throw new InvalidDataException("Invalid tray animation.");
            next += frames;
        }
        if (next != count) throw new InvalidDataException("Incomplete tray atlas.");
    }
}

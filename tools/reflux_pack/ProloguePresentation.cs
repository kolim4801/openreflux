using System.Buffers.Binary;
using System.Globalization;
using CUE4Parse.FileProvider;
using CUE4Parse.UE4.Assets.Exports;
using Newtonsoft.Json.Linq;

namespace RefluxPack;

internal sealed record ProloguePresentation(int ComicBottom, int WorldTop, float FullPanelScale,
    string? FontName, string? FontDirectory)
{
    private const string Root = "PUKEY_GODDESS_SHOT_TRICK/Content/Bacchus";

    public static ProloguePresentation? Import(DefaultFileProvider provider, string work)
    {
        try
        {
            var comic = provider.LoadPackage($"{Root}/Art/UI/Comic/WB_ComicEvent.uasset").GetExports().ToArray();
            var design = comic.Single(e => e.Name == "KeySizeBox");
            float width = Number(design, "WidthOverride"), height = Number(design, "HeightOverride");
            var caption = Layout(comic, "WB_MainGame_DialogueText");
            var panel = Layout(comic, "ScaleBox_0");
            var offsets = panel["Offsets"] ?? throw new InvalidDataException("Missing comic insets.");
            float spanX = width - Edge(offsets, "Left") - Edge(offsets, "Right");
            float spanY = height - Edge(offsets, "Top") - Edge(offsets, "Bottom");
            var dialogue = provider.LoadPackage($"{Root}/Art/UI/MainGame/WB_MainGame_DialogueText.uasset")
                .GetExports().ToArray();
            var stack = dialogue.Single(e => e.ExportType == "OverlaySlot" &&
                Name(BarLayout.Property(e, "Content")) == "HorizontalBox_0");
            float fontHeight = BarLayout.Property(dialogue.Single(e => e.Name == "TextBlock_1Line"), "Font")?["Size"]?.Value<float>() ?? 24;
            float top = BarLayout.Property(stack, "Padding")?["Top"]?.Value<float>() ?? 0;
            float scale = Math.Max(spanX / width, spanY / height);
            float bottom = Edge(caption["Offsets"], "Top") * (720 / height);
            if (!(scale is > 0.1f and <= 1) || !(bottom is > 20 and < 360))
                throw new InvalidDataException("Invalid comic safe area.");
            int worldTop = checked((int)MathF.Round((top + fontHeight) * 720 / height));
            if (worldTop is < 8 or > 120) throw new InvalidDataException("Invalid dialogue inset.");
            var font = ImportFont(provider, work);
            return new ProloguePresentation(checked((int)MathF.Round(bottom)), worldTop, scale, font.Name, font.Directory);
        }
        catch (Exception ex) when (OriginalAudio.ReadFailure(ex) || ex is ArgumentException or OverflowException)
        {
            Console.Error.WriteLine($"Warning: Original comic safe area: {ex.GetBaseException().Message.Split('\n', 2)[0]}");
            return null;
        }
    }

    private static JToken Layout(UObject[] exports, string widget) =>
        BarLayout.Property(exports.Single(e => e.ExportType == "CanvasPanelSlot" &&
            Name(BarLayout.Property(e, "Content")) == widget), "LayoutData")
        ?? throw new InvalidDataException($"Missing comic slot for {widget}.");

    private static string? Name(JToken? reference)
    {
        string? value = reference?["ObjectName"]?.Value<string>();
        return value is null ? null : value.TrimEnd('\'').Split('.').Last();
    }

    private static float Number(UObject node, string key) =>
        BarLayout.Property(node, key)?.Value<float>() ?? throw new InvalidDataException($"Missing {key}.");
    private static float Edge(JToken? edges, string name) => edges?[name]?.Value<float>() ?? 0;

    private static (string? Name, string? Directory) ImportFont(DefaultFileProvider provider, string work)
    {
        try
        {
            var composite = provider.LoadPackage($"{Root}/Gameplay/Font/Composite/Font_Main.uasset")
                .GetExports().Single(e => e.Name == "Font_Main");
            string? path = BarLayout.Property(composite, "CompositeFont")?["DefaultTypeface"]?["Fonts"]?[0]?
                ["Font"]?["LocalFontFaceAsset"]?["ObjectPath"]?.Value<string>();
            int suffix = path?.LastIndexOf('.') ?? 0;
            const string fontPath = "/Game/Bacchus/Gameplay/Font/";
            if (path is null || !path.StartsWith(fontPath, StringComparison.Ordinal) || suffix <= fontPath.Length ||
                path[..suffix].Split('/').Contains(".."))
                throw new InvalidDataException("Missing installed dialogue font.");
            byte[] data = provider.SaveAsset($"{Root}/Gameplay/Font/{path[fontPath.Length..suffix]}.ufont");
            if (data.Length < 16) throw new InvalidDataException("Truncated installed font.");
            int size = BinaryPrimitives.ReadInt32LittleEndian(data);
            if (size < 12 || size > data.Length - 4 || !data.AsSpan(4, 4).SequenceEqual(new byte[] { 0, 1, 0, 0 }))
                throw new InvalidDataException("Unsupported installed font payload.");
            string name = Path.GetFileNameWithoutExtension(path[..suffix]).Replace('-', ' ');
            const string directory = "prologue-fonts";
            Directory.CreateDirectory(Path.Combine(work, directory));
            using var output = File.Create(Path.Combine(work, directory, "prologue.ttf"));
            output.Write(data.AsSpan(4, size));
            return (name, directory);
        }
        catch (Exception ex) when (OriginalAudio.ReadFailure(ex) || ex is ArgumentException)
        {
            Console.Error.WriteLine($"Warning: Original dialogue font: {ex.GetBaseException().Message.Split('\n', 2)[0]}");
            return (null, null);
        }
    }

    public PackAsset Write(string work, IReadOnlyList<(bool Comic, byte Ticks)> rows)
    {
        string path = Path.Combine(work, "prologue-presentation.bin");
        using var output = new BinaryWriter(File.Create(path));
        output.Write("PCP1"u8);
        output.Write(checked((byte)rows.Count));
        output.Write((byte)0);
        output.Write(checked((ushort)ComicBottom));
        output.Write(checked((ushort)WorldTop));
        output.Write((ushort)0);
        foreach (var (comic, ticks) in rows)
        {
            output.Write(comic);
            output.Write(ticks);
        }
        return new PackAsset(AssetKind.ProloguePresentation, 0, "prologue-presentation.bin", 0, 0, path);
    }

    public static byte ReadTicks(string text)
    {
        int count = new StringInfo(text.Trim()).LengthInTextElements;
        return checked((byte)Math.Clamp(count * 2, 14, 180));
    }
}

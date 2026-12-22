using System.Buffers.Binary;
using CUE4Parse.FileProvider;
using CUE4Parse.UE4.Assets.Exports.Texture;
using CUE4Parse_Conversion.Options;
using CUE4Parse_Conversion.Textures;
using Newtonsoft.Json.Linq;

namespace RefluxPack;

internal static class OriginalUiChrome
{
    private const string Root = "PUKEY_GODDESS_SHOT_TRICK/Content/Bacchus";
    private const int AtlasSide = 512;
    private const int EndingCount = 11;

    private static readonly string[] ChromePaths =
    [
        "Art/UI/Logo/BACCHUS_logo_mihon_EN",
        "Art/UI/Logo/BACCHUS_logo_mihon_JP_fix",
        "Art/UI/Logo/BACCHUS_logo_A_RGB_SC_20260416",
        "", // Gothic frame is resolved from WB_Common_Frame.
        "Art/UI/Common/Texture/FRAME_HEADING_NORMAL",
        "Art/UI/Common/Texture/title03_Button_Normal_",
        "Art/UI/Common/Texture/title03_Button_Hovered_",
        "Art/UI/Common/Texture/Base_Button_Normal_",
        "Art/UI/Common/Texture/Base_Button_Hovered_",
        "Art/UI/Daialogue/Bacchus_GUI_05_AcceptBUTTON_psd/Bacchus_GUI_05_AcceptBUTTON_Base_Button_Normal",
        "Art/UI/Daialogue/Bacchus_GUI_05_AcceptBUTTON_psd/Bacchus_GUI_05_AcceptBUTTON_Base_Button_Hovered",
        "Art/UI/Daialogue/Bacchus_GUI_08_Money_psd/Bacchus_GUI_08_Money_Money_obi",
        "Art/UI/Daialogue/Bacchus_GUI_06_HandUI_OK-Cancel-01_normal_psd/Bacchus_GUI_06_HandUI_OK-Cancel-01_normal_Hand_money_coin",
        "Art/UI/Common/Bacchus_GUI_28_MessageObi",
        "Art/UI/Daialogue/Bacchus_GUI_01_DaialogueBASE-01_psd/Bacchus_GUI_01_DaialogueBASE-01_DialogueBox",
        "Art/Enviroment/Prop/Texture/T_Board01_C",
        "Art/UI/MainGame/Board/line_alcohol",
        "Art/UI/GameOver/EXPbar_Positive",
        "Art/UI/GameOver/EXPbar_Negative",
        "Art/UI/GameOver/daialgue_0316",
        "Art/UI/GameOver/obi_0316",
        .. Enumerable.Range(0, 10).Select(d => $"Art/UI/Common/Number/N2_{d}_Number_blackborder"),
        "Art/UI/Common/Number/N2_-_Number_blackborder",
        .. Enumerable.Range(0, 10).Select(d => $"Art/UI/Common/Number/N3_{d}_Number_focus"),
        "Art/UI/MainGame/BeforeStart/T_MainGame_BeforeStart_V2_Obi",
        "Art/UI/Setting/Texture/zabuton_Normal",
        "Art/UI/GameMenu/POSEMENU",
        "Art/UI/Daialogue/DialogueBox_Obi_White",
        "Art/UI/Daialogue/Bacchus_GUI_09_BOARDlayout_02_psd/Bacchus_GUI_09_BOARDlayout_02_shikiri",
        "Art/UI/Daialogue/Bacchus_GUI_09_BOARDlayout_02_psd/Bacchus_GUI_09_BOARDlayout_02_rule01",
        "Art/UI/Boot/AA_logo",
        "Art/UI/GameOver/line_0316",
        "Art/UI/GameOver/Triangle_arrow",
        "Art/UI/MainGame/BeforeStart/T_CardCheck",
        "Art/UI/Setting/Texture/checkbox_box",
        "Art/UI/Setting/Texture/DialogueBox_sub",
        "Art/UI/Daialogue/Bacchus_GUI_01_DaialogueBASE-02_psd/Bacchus_GUI_01_DaialogueBASE-02_Fam_Obi",
        "Art/UI/Daialogue/Bacchus_GUI_10_CoinFlip_psd/Bacchus_GUI_10_CoinFlip_coin_back",
        "Art/UI/Daialogue/Bacchus_GUI_06_HandUI_OK-Cancel-01_normal_psd/Bacchus_GUI_06_HandUI_OK-Cancel-01_normal_Hand_normal_obi_1W_Dup_0",
        "Art/UI/Daialogue/Bacchus_GUI_06_HandUI_OK-Cancel-02_Focus_psd/Bacchus_GUI_06_HandUI_OK-Cancel-02_Focus_Hand_focus_obi_1W_Dup_0",
        "Art/Prop/CoinFlip/Texture/T_COINFLIP_I_1212/T_COINFLIP_I_TYPEA",
        "Art/Prop/CoinFlip/Texture/T_COINFLIP_I_1212/T_COINFLIP_I_TYPEB",
        "Art/UI/Daialogue/Bacchus_GUI_06_HandUI_OK-Cancel-01_normal_psd/Bacchus_GUI_06_HandUI_OK-Cancel-01_normal_Hand_normal_obi_1W_Dup_1",
        "Art/UI/Daialogue/Bacchus_GUI_06_HandUI_OK-Cancel-02_Focus_psd/Bacchus_GUI_06_HandUI_OK-Cancel-02_Focus_Hand_focus_obi_1W_Dup_1",
        "Art/Enviroment/Prop/Texture/T_ChainShelf01_C",
        "Art/Enviroment/Prop/Texture/T_MAT_BASE",
        "Art/Enviroment/Prop/Texture/T_Toilet01_C",
        "Art/Enviroment/Prop/Texture/T_Toilet_Wall01_C",
        "Art/Enviroment/Prop/Texture/T_Tiles01_C",
        "Art/Enviroment/Prop/Texture/T_MI_Candle01_C",
        "Art/Enviroment/Prop/Texture/T_SPECIALART_010",
        "Art/Enviroment/Prop/Texture/T_Door02_C",
        "Art/PostProcess/LevelLook/Textures/T_LevelLook_Smoke_L2",
        "Art/PostProcess/LevelLook/Textures/T_LevelLook_Smoke_L3",
        "Art/PostProcess/LevelLook/Textures/T_LevelLook_Screen_L3",
        "Art/PostProcess/LevelLook/Textures/T_LevelLook_Blobs_L4",
        "Art/Prop/Key/T_KEY_I_00_SilverKey",
        "Art/Prop/Key/T_KEY_I_01_GoldKey",
        "Art/Prop/Key/T_KEY_I_02_GoddessKey",
        "Art/Prop/Skill/Texture/Rule/RuleIcon_01",
        "Art/Prop/Skill/Texture/Rule/RuleIcon_02",
        "Art/Prop/Skill/Texture/Rule/RuleIcon_03",
        "Art/Prop/Skill/Texture/Rule/RuleIcon_05",
        "Art/Prop/Skill/Texture/Rule/RuleIcon_06",
        "Art/Prop/Skill/Texture/Rule/RuleIcon_08",
        "Art/Prop/Skill/Texture/Rule/RuleIcon_09",
        "Art/Prop/Skill/Texture/Rule/RuleIcon_10",
        "Art/UI/Common/Texture/HELP_ICON",
        "Art/UI/Common/Texture/FRAME_HEADING_SERIF",
        "Art/UI/Daialogue/Bacchus_GUI_06_HandUI_OK-Cancel-01_normal_psd/Bacchus_GUI_06_HandUI_OK-Cancel-01_normal_Hand_normal_obi_2W_Dup_0",
        "Art/UI/Daialogue/Bacchus_GUI_06_HandUI_OK-Cancel-01_normal_psd/Bacchus_GUI_06_HandUI_OK-Cancel-01_normal_Hand_normal_obi_2W_Dup_1",
        "Art/UI/Daialogue/Bacchus_GUI_06_HandUI_OK-Cancel-02_Focus_psd/Bacchus_GUI_06_HandUI_OK-Cancel-02_Focus_Hand_focus_obi_2W_Dup_0",
        "Art/UI/Daialogue/Bacchus_GUI_06_HandUI_OK-Cancel-02_Focus_psd/Bacchus_GUI_06_HandUI_OK-Cancel-02_Focus_Hand_focus_obi_2W_Dup_1",
        "Art/UI/MainGame/StatusCheck/T_StatusCheckButton_Fill",
        "Art/UI/Daialogue/Bacchus_GUI_16_Title_psd/Bacchus_GUI_16_Title_NEWGAME_Button_Normal",
        "Art/UI/Daialogue/Bacchus_GUI_16_Title_psd/Bacchus_GUI_16_Title_NEWGAME_Button_Hovered",
        "Art/UI/Setting/Texture/zabuton_Hover",
        "Art/Effect/Glass/T_MAT_CIRCLE",
        "_Fab/ScreenFX/Essentials/Textures/Frost/T_Frost",
        "", // Choice hand texture array.
        "", // Number texture array, slice 10.
        "", // Number texture array, slice 21.
        "Art/Enviroment/Fab_Asset/Texture/Bone_1_Base_color",
        "Art/Enviroment/Fab_Asset/Texture/Bone_14_Base_color",
        "Art/UI/Common/Texture/title03_Button_Pressed_",
        "" // Reserved slot 103.
    ];

    internal static List<PackAsset> Import(DefaultFileProvider provider, string work)
    {
        var assets = new List<PackAsset>();
        ImportFont(0, "Oswald-Medium/Oswald-Medium.ufont", "ui-font-oswald.bin");
        ImportFont(1, "NotoSerif/NotoSerif-Black.ufont", "ui-font-notoserif.bin");
        int fonts = assets.Count;

        var chrome = ImportTextures(provider, work, AssetKind.UiChrome, "ui-chrome.bin", "UIC1"u8, ChromePaths);
        if (chrome is not null)
            assets.Add(chrome);

        var endingPaths = Enumerable.Range(0, EndingCount)
            .Select(i => $"Art/UI/Ending/Thumbnail/T_ENDING_{i * 10:D3}").ToArray();
        var thumbs = ImportTextures(provider, work, AssetKind.EndingThumbs, "ending-thumbs.bin", "END1"u8, endingPaths);
        if (thumbs is not null)
            assets.Add(thumbs);

        Console.WriteLine($"Imported {fonts} UI fonts, {chrome?.Param1 ?? 0}/{ChromePaths.Length} UI chrome textures, {thumbs?.Param1 ?? 0}/{EndingCount} ending thumbnails.");
        return assets;

        void ImportFont(uint id, string source, string name)
        {
            try
            {
                if (!provider.TrySaveAsset($"{Root}/Gameplay/Font/{source}", out var data) || data is null)
                    throw new InvalidDataException("Missing font file.");
                var (offset, size, extension) = FontPayload(data);
                string path = Path.Combine(work, name);
                string input = Path.Combine(work, $"ui-font-{Guid.NewGuid():N}{extension}");
                try
                {
                    using (var file = File.Create(input))
                        file.Write(data.AsSpan(offset, size));
                    MediaTool.Run("python3", ["-B", "-c", RasterizeFont, input, path]);
                }
                finally
                {
                    File.Delete(input);
                }
                assets.Add(new PackAsset(AssetKind.UiFont, id, name, AtlasSide, AtlasSide, path));
            }
            catch (Exception ex) when (OriginalAudio.ReadFailure(ex) || ex is ArgumentException or OverflowException or InvalidDataException)
            {
                Warn(name, ex);
            }
        }
    }

    private static (int Offset, int Size, string Extension) FontPayload(ReadOnlySpan<byte> data)
    {
        const int fontHeaderSize = 12;
        // A 65536-byte length prefix is identical to the raw TrueType signature.
        if (data.Length >= 8 && FontExtension(data[4..]) is { } extension)
        {
            int size = BinaryPrimitives.ReadInt32LittleEndian(data);
            if (size >= fontHeaderSize && size <= data.Length - 4)
                return (4, size, extension);
            throw new InvalidDataException("Invalid length-prefixed font payload.");
        }
        if (data.Length >= fontHeaderSize && FontExtension(data) is { } rawExtension)
            return (0, data.Length, rawExtension);
        throw new InvalidDataException("Invalid TTF or OTF payload.");

        static string? FontExtension(ReadOnlySpan<byte> font)
        {
            if (font[..4].SequenceEqual("OTTO"u8)) return ".otf";
            if (BinaryPrimitives.ReadUInt32BigEndian(font) == 0x00010000) return ".ttf";
            return null;
        }
    }

    private sealed record Texture(ushort Width, ushort Height, byte[] Data);

    private static PackAsset? ImportTextures(DefaultFileProvider provider, string work, AssetKind kind,
        string name, ReadOnlySpan<byte> magic, string[] paths)
    {
        var slots = new Texture?[paths.Length];
        CTexture[]? numberFrames = null;
        uint populated = 0;
        for (int i = 0; i < slots.Length; i++)
        {
            try
            {
                string? framePath = null;
                CTexture? image;
                if (kind == AssetKind.UiChrome && i == 3)
                {
                    (image, framePath) = FindGothicFrame(provider);
                    if (image is null)
                        throw new InvalidDataException("No gothic frame texture found.");
                }
                else if (kind == AssetKind.UiChrome && i == 97)
                {
                    var frames = DecodeArray("Art/Character/Player/Media/T2DArray_Choise_Wait");
                    if (frames.Length == 0)
                        throw new InvalidDataException("Choice hand texture array is empty.");
                    image = frames[0];
                }
                else if (kind == AssetKind.UiChrome && i is 98 or 99)
                {
                    numberFrames ??= DecodeArray("Art/UI/Common/Number/T2DA_Number");
                    int slice = i == 98 ? 10 : 21;
                    if (numberFrames.Length <= slice)
                        throw new InvalidDataException($"Number texture array missing slice {slice}.");
                    image = numberFrames[slice];
                }
                else
                {
                    if (string.IsNullOrEmpty(paths[i]))
                        continue;
                    string source = paths[i].StartsWith("_Fab/", StringComparison.Ordinal)
                        ? $"PUKEY_GODDESS_SHOT_TRICK/Content/{paths[i]}.uasset"
                        : $"{Root}/{paths[i]}.uasset";
                    if (!provider.TryLoadPackage(source, out var package) || package is null)
                        throw new InvalidDataException("Missing or unreadable texture package.");
                    var texture = package.GetExports().OfType<UTexture2D>().Single();
                    image = TextureDecoder.Decode(texture, new ExportOptions(), CancellationToken.None);
                }
                // The decoded pixel format determines channel order, including for number slice 21.
                var pixels = ToRgba8(image!);
                int sourceWidth = image!.Width, sourceHeight = image.Height;
                if (kind == AssetKind.UiChrome && i == 97)
                {
                    const int cropX = 640, cropY = 130;
                    int cropW = Math.Min(620, sourceWidth - cropX);
                    int cropH = Math.Min(950, sourceHeight - cropY);
                    if (cropW <= 0 || cropH <= 0)
                        throw new InvalidDataException("Choice hand crop is outside the texture.");

                    var crop = new byte[cropW * cropH * 4];
                    int rowBytes = cropW * 4;
                    for (int y = 0; y < cropH; y++)
                        Buffer.BlockCopy(pixels, ((cropY + y) * sourceWidth + cropX) * 4,
                            crop, y * rowBytes, rowBytes);

                    for (int p = 0; p < crop.Length; p += 4)
                    {
                        int fg = Math.Max(crop[p], crop[p + 2]);
                        int excess = crop[p + 1] - fg;
                        int alpha = 255 - Math.Clamp((excess - 28) * 255 / 84, 0, 255);
                        if (alpha < 255)
                            crop[p + 1] = (byte)fg;
                        crop[p + 3] = (byte)alpha;
                    }

                    pixels = crop;
                    sourceWidth = cropW;
                    sourceHeight = cropH;
                }

                int width = 256, height = 144;
                if (kind == AssetKind.UiChrome)
                {
                    int maxWidth = (i < 4 || i == 48 || i == 53 || i == 96) ? 1024 : 512;
                    int maxHeight = (i == 3 || i == 53 || i == 96) ? 576 : 512;
                    if (i is 98 or 99)
                        (maxWidth, maxHeight) = (256, 352);
                    double scale = Math.Min(1.0, Math.Min((double)maxWidth / sourceWidth, (double)maxHeight / sourceHeight));
                    width = Math.Max(1, (int)Math.Round(sourceWidth * scale));
                    height = Math.Max(1, (int)Math.Round(sourceHeight * scale));
                }
                var rgba = Resize(pixels, sourceWidth, sourceHeight, width, height);
                // ETC2 repeats edge texels for partial 4x4 blocks.
                slots[i] = new Texture((ushort)width, (ushort)height, Etc2Encoder.Encode(rgba, width, height));
                populated++;
                if (framePath is not null)
                    Console.WriteLine($"Imported gothic frame {framePath} ({sourceWidth}x{sourceHeight} -> {width}x{height}) into slot 3.");
            }
            catch (Exception ex) when ((kind == AssetKind.UiChrome && i >= 62) ||
                OriginalAudio.ReadFailure(ex) || ex is ArgumentException or OverflowException or InvalidDataException)
            {
                Warn($"{name} slot {i} ({Path.GetFileName(paths[i])})", ex);
            }
        }

        if (populated == 0)
            return null;
        try
        {
            string path = Path.Combine(work, name);
            using var output = new BinaryWriter(File.Create(path));
            output.Write(magic);
            output.Write((uint)slots.Length);
            // Offsets are relative to the start of this pack entry, including its header.
            uint offset = (uint)(8 + slots.Length * 16);
            for (int i = 0; i < slots.Length; i++)
            {
                var slot = slots[i];
                uint size = (uint)(slot?.Data.Length ?? 0);
                output.Write((ushort)i);
                output.Write(slot?.Width ?? (ushort)0);
                output.Write(slot?.Height ?? (ushort)0);
                output.Write((ushort)0);
                output.Write(slot is null ? 0u : offset);
                output.Write(size);
                offset += size;
            }
            foreach (var slot in slots)
                if (slot is not null)
                    output.Write(slot.Data);
            return new PackAsset(kind, 0, name, (uint)slots.Length, populated, path);
        }
        catch (Exception ex) when (OriginalAudio.ReadFailure(ex) || ex is ArgumentException or OverflowException or InvalidDataException)
        {
            Warn(name, ex);
            return null;
        }

        CTexture[] DecodeArray(string path)
        {
            var texture = provider.LoadPackage($"{Root}/{path}.uasset").GetExports().OfType<UTexture2DArray>().Single();
            return TextureDecoder.DecodeTextureArray(texture, new ExportOptions(), CancellationToken.None)
                ?? throw new InvalidDataException($"Unable to decode texture array {path}.");
        }
    }

    private static byte[] ToRgba8(CTexture image)
    {
        if (image is null || image.Width <= 0 || image.Height <= 0 ||
            image.Data.LongLength != 4L * image.Width * image.Height)
            throw new InvalidDataException("Invalid RGBA8 texture.");
        if (image.PixelFormat == EPixelFormat.PF_R8G8B8A8)
            return image.Data;
        if (image.PixelFormat == EPixelFormat.PF_B8G8R8A8)
        {
            var pixels = (byte[])image.Data.Clone();
            for (int i = 0; i < pixels.Length; i += 4)
                (pixels[i], pixels[i + 2]) = (pixels[i + 2], pixels[i]);
            return pixels;
        }
        throw new InvalidDataException($"Unsupported pixel format {image.PixelFormat}.");
    }

    private static (CTexture? Image, string? Path) FindGothicFrame(DefaultFileProvider provider)
    {
        if (!provider.TryLoadPackage($"{Root}/Art/UI/Common/WB_Common_Frame.uasset", out var frame) || frame is null)
            throw new InvalidDataException("Missing gothic frame widget package.");

        var candidates = new Queue<(string Path, int Depth)>();
        var seen = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        AddReferences(JToken.FromObject(frame.GetExports()), 0);
        CTexture? best = null;
        string? bestPath = null;
        bool bestPreferred = false;
        while (candidates.Count > 0)
        {
            var (path, depth) = candidates.Dequeue();
            try
            {
                string source = $"PUKEY_GODDESS_SHOT_TRICK/Content/{path[6..]}.uasset";
                if (!provider.TryLoadPackage(source, out var package) || package is null)
                    continue;
                foreach (var export in package.GetExports())
                {
                    if (export is UTexture2D texture)
                    {
                        var image = TextureDecoder.Decode(texture, new ExportOptions(), CancellationToken.None);
                        ToRgba8(image!);
                        bool preferred = image!.Width >= 640 && image.Height >= 360;
                        if (best is null || (preferred && !bestPreferred) ||
                            (preferred == bestPreferred && (long)image.Width * image.Height > (long)best.Width * best.Height))
                        {
                            best = image;
                            bestPath = path;
                            bestPreferred = preferred;
                        }
                    }
                    else if (depth == 0 && export.ExportType.Contains("Material", StringComparison.OrdinalIgnoreCase) &&
                             BarLayout.Property(export, "TextureParameterValues") is { } parameters)
                        AddReferences(parameters, 1);
                }
            }
            catch (Exception ex) when (OriginalAudio.ReadFailure(ex) || ex is ArgumentException or OverflowException or InvalidDataException)
            {
                Warn($"gothic frame candidate {path}", ex);
            }
        }
        return (best, bestPath);

        void AddReferences(JToken token, int depth)
        {
            foreach (var value in token is JContainer container ? container.DescendantsAndSelf().OfType<JValue>() : new[] { (JValue)token })
            {
                string? reference = value?.Type == JTokenType.String ? value.Value<string>() : null;
                if (reference is null || !reference.StartsWith("/Game/", StringComparison.OrdinalIgnoreCase))
                    continue;
                int dot = reference.IndexOf('.');
                string path = dot < 0 ? reference : reference[..dot];
                if (path.Split('/').Contains("..") || new[] { "FRAME_HEADING", "Base_Button", "POSEMENU", "line_0316", "title03_Button", "HELP_ICON", "Wait_icon" }
                    .Any(skip => path.Contains(skip, StringComparison.OrdinalIgnoreCase)))
                    continue;
                if (seen.Add(path))
                    candidates.Enqueue((path, depth));
            }
        }
    }

    private static byte[] Resize(byte[] source, int sourceWidth, int sourceHeight, int width, int height)
    {
        if (sourceWidth == width && sourceHeight == height)
            return source;

        var result = new byte[width * height * 4];
        Span<int> samples = stackalloc int[4];
        Span<double> weights = stackalloc double[4];
        double xScale = (double)sourceWidth / width, yScale = (double)sourceHeight / height;
        for (int y = 0; y < height; y++)
        {
            double sy = Math.Clamp((y + 0.5) * yScale - 0.5, 0, sourceHeight - 1);
            int y0 = (int)sy, y1 = Math.Min(y0 + 1, sourceHeight - 1);
            double fy = sy - y0;
            for (int x = 0; x < width; x++)
            {
                double sx = Math.Clamp((x + 0.5) * xScale - 0.5, 0, sourceWidth - 1);
                int x0 = (int)sx, x1 = Math.Min(x0 + 1, sourceWidth - 1);
                double fx = sx - x0;
                samples[0] = (y0 * sourceWidth + x0) * 4;
                samples[1] = (y0 * sourceWidth + x1) * 4;
                samples[2] = (y1 * sourceWidth + x0) * 4;
                samples[3] = (y1 * sourceWidth + x1) * 4;

                // Interpolate premultiplied color to avoid fringes around transparent art.
                weights[0] = (1 - fx) * (1 - fy) * source[samples[0] + 3];
                weights[1] = fx * (1 - fy) * source[samples[1] + 3];
                weights[2] = (1 - fx) * fy * source[samples[2] + 3];
                weights[3] = fx * fy * source[samples[3] + 3];
                double alpha = weights[0] + weights[1] + weights[2] + weights[3];
                int pixel = (y * width + x) * 4;
                result[pixel + 3] = (byte)Math.Round(alpha);
                if (result[pixel + 3] == 0)
                    continue;
                for (int c = 0; c < 3; c++)
                {
                    double color = 0;
                    for (int s = 0; s < samples.Length; s++)
                        color += source[samples[s] + c] * weights[s];
                    result[pixel + c] = (byte)Math.Round(color / alpha);
                }
            }
        }
        return result;
    }

    private static void Warn(string asset, Exception ex) =>
        Console.Error.WriteLine($"Warning: {asset}: {ex.GetBaseException().Message.Split('\n', 2)[0]}");

    private const string RasterizeFont = """
        import struct
        import sys
        from PIL import Image, ImageFont

        sys.excepthook = lambda kind, error, trace: print(f"{kind.__name__}: {error}", file=sys.stderr)

        def pack(font, side, padding, codepoints):
            ascent, descent = font.getmetrics()
            glyphs = []
            for cp in codepoints:
                char = chr(cp)
                mask, (left, top) = font.getmask2(char, mode="L", anchor="ls")
                advance = round(font.getlength(char))
                glyphs.append((mask, left, ascent + top, advance))

            atlas = Image.new("L", (side, side))
            table = [None] * len(glyphs)
            x = y = padding
            row_height = 0
            for index in sorted(range(len(glyphs)), key=lambda i: glyphs[i][0].size[1], reverse=True):
                mask, xoff, yoff, advance = glyphs[index]
                width, height = mask.size
                if not width or not height:
                    table[index] = (0, 0, 0, 0, xoff, yoff, advance, 0)
                    continue
                if width + 2 * padding > side:
                    return None
                if x + width + padding > side:
                    x = padding
                    y += row_height + padding
                    row_height = 0
                if y + height + padding > side:
                    return None

                atlas.paste(Image.frombytes("L", (width, height), bytes(mask)), (x, y))
                table[index] = (x, y, width, height, xoff, yoff, advance, 0)
                x += width + padding
                row_height = max(row_height, height)

            header = struct.pack("<4s6H", b"UIF1", side, side, ascent + descent,
                                 ascent, codepoints.start, len(codepoints))
            return header, table, atlas

        for px in range(34, 0, -1):
            font = ImageFont.truetype(sys.argv[1], px)
            packed = pack(font, 512, 2, range(0x20, 0x100))
            if packed is not None:
                break
        else:
            sys.exit("Glyphs do not fit the UI font atlas.")

        header, table, atlas = packed
        with open(sys.argv[2], "wb") as output:
            output.write(header)
            for glyph in table:
                output.write(struct.pack("<4H4h", *glyph))
            output.write(atlas.tobytes())
        """;
}

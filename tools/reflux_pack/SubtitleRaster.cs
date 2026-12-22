using System.Globalization;

namespace RefluxPack;

internal static class SubtitleRaster
{
    // One grayscale frame per line in order. Dimensions and layout are in packer pixels.
    public static void Write(string work, string name, string language, int width, int height,
                             int fontSize, int alignment, IReadOnlyList<string> lines,
                             string? fontName = null, string? fontDirectory = null, bool italic = false)
    {
        string font = fontName ?? (language switch
        {
            "ja" => "Noto Sans CJK JP",
            "zh-hans" => "Noto Sans CJK SC",
            "zh-hant" => "Noto Sans CJK TC",
            "ko" => "Noto Sans CJK KR",
            "th" => "Loma",
            _ => "DejaVu Sans"
        });
        string ass = name + ".ass";
        string raw = name + ".gray";
        try
        {
            using (var script = File.CreateText(Path.Combine(work, ass)))
            {
                script.WriteLine(FormattableString.Invariant($"""
                    [Script Info]
                    ScriptType: v4.00+
                    PlayResX: {width}
                    PlayResY: {height}
                    WrapStyle: 0

                    [V4+ Styles]
                    Format: Name, Fontname, Fontsize, PrimaryColour, SecondaryColour, OutlineColour, BackColour, Bold, Italic, Underline, StrikeOut, ScaleX, ScaleY, Spacing, Angle, BorderStyle, Outline, Shadow, Alignment, MarginL, MarginR, MarginV, Encoding
                    Style: Caption,{font},{fontSize},&H00FFFFFF,&H00FFFFFF,&H00000000,&H00000000,0,{(italic ? -1 : 0)},0,0,100,100,0,0,1,0,0,{alignment},12,12,8,1

                    [Events]
                    Format: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text
                    """));
                for (int i = 0; i < lines.Count; i++)
                {
                    string text = lines[i].Replace("\\", "\\\\", StringComparison.Ordinal)
                        .Replace("{", "\\{", StringComparison.Ordinal).Replace("}", "\\}", StringComparison.Ordinal)
                        .ReplaceLineEndings("\\N");
                    script.WriteLine(FormattableString.Invariant(
                        $"Dialogue: 0,{Timestamp(i)},{Timestamp(i + 1)},Caption,,0,0,0,,{text}"));
                }
            }
            MediaTool.Run("ffmpeg", ["-nostdin", "-hide_banner", "-loglevel", "error", "-y",
                "-filter_threads", "1", "-f", "lavfi", "-i", FormattableString.Invariant($"color=black:s={width}x{height}:r=1,format=gray"),
                "-vf", $"ass={ass}:shaping=complex{(fontDirectory is null ? "" : $":fontsdir={fontDirectory}")}", "-frames:v", lines.Count.ToString(CultureInfo.InvariantCulture),
                "-pix_fmt", "gray", "-threads", "1", "-f", "rawvideo", raw],
                rejectDiagnostics: true, workingDirectory: work);

        }
        finally
        {
            File.Delete(Path.Combine(work, ass));
        }
    }

    private static string Timestamp(int seconds) =>
        FormattableString.Invariant($"0:{seconds / 60:00}:{seconds % 60:00}.00");

}

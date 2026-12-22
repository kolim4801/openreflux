using System.Globalization;
using CUE4Parse.FileProvider;
using Newtonsoft.Json.Linq;

namespace RefluxPack;

internal static class ReactionSubtitles
{
    private const int Tracks = 128;
    private const int Width = 800;
    private const int Height = 68;
    private const string Table =
        "PUKEY_GODDESS_SHOT_TRICK/Content/Bacchus/Text/DA_LocalizeTextData_Battle.uasset";

    internal static bool IsLanguage(string value) =>
        value.Length is >= 2 and <= 15 && value.All(c => c is >= 'a' and <= 'z' or >= '0' and <= '9' or '-');

    public static List<PackAsset> Import(DefaultFileProvider provider, IEnumerable<(string Name, byte Track)> voices,
                                         string work)
    {
        var tracks = voices.OrderBy(voice => voice.Track).ToArray();
        if (tracks.Length == 0) return [];
        var result = new List<PackAsset>();
        try
        {
            var asset = provider.LoadPackage(Table).GetExports().Single(item => item.Name == "DA_LocalizeTextData_Battle");
            JArray ReadArray(string name) =>
                JObject.FromObject(asset.Properties.Single(property => property.Name.Text == name))["Tag"] as JArray
                ?? throw new InvalidDataException($"Missing subtitle table property {name}.");

            var languages = ReadArray("Languages").Values<string>().ToArray();
            var text = ReadArray("LocalizeTexts").OfType<JObject>()
                .Where(row => (string?)row["Key"] is string key && tracks.Any(track => track.Name == key))
                .ToDictionary(row => (string)row["Key"]!, row => (JArray?)row["Texts"], StringComparer.Ordinal);
            if (languages.Any(language => language == null || !IsLanguage(language)) ||
                languages.Distinct(StringComparer.Ordinal).Count() != languages.Length ||
                text.Values.Any(row => row?.Count != languages.Length))
                throw new InvalidDataException("Invalid language slots in the installed subtitle table.");

            for (int i = 0; i < languages.Length; i++)
            {
                string language = languages[i]!;
                try
                {
                    var lines = tracks.Select(track => (track.Track, Text: (string?)text.GetValueOrDefault(track.Name)?[i]))
                        .Where(line => !string.IsNullOrWhiteSpace(line.Text))
                        .Select(line => (line.Track, Text: line.Text!)).ToArray();
                    if (lines.Length != 0)
                        result.Add(Render(language, (uint)i + 1, lines, work));
                }
                catch (Exception ex) when (OriginalAudio.ReadFailure(ex))
                {
                    Console.Error.WriteLine($"Warning: Reaction subtitles {language}: {ex.GetBaseException().Message.Split('\n', 2)[0]}");
                }
            }
        }
        catch (Exception ex) when (OriginalAudio.ReadFailure(ex) || ex is ArgumentException)
        {
            Console.Error.WriteLine($"Warning: Original reaction subtitles: {ex.GetBaseException().Message.Split('\n', 2)[0]}");
        }
        return result;
    }

    private static PackAsset Render(string language, uint id, (byte Track, string Text)[] lines, string work)
    {
        string name = $"reaction-{language}";
        string path = Path.Combine(work, name + ".r8");
        string raw = name + ".gray";
        try
        {
            SubtitleRaster.Write(work, name, language, Width, Height, 30, 2, lines.Select(line => line.Text).ToArray());
            using var raster = File.OpenRead(Path.Combine(work, raw));
            if (raster.Length != lines.Length * Width * Height)
                throw new InvalidDataException("Unexpected subtitle raster size.");
            var rows = new byte[Tracks];
            for (int i = 0; i < lines.Length; i++)
                rows[lines[i].Track - 1] = checked((byte)(i + 1));
            using var output = File.Create(path);
            output.Write(rows);
            byte[] frame = new byte[Width * Height];
            foreach (var _ in lines)
            {
                raster.ReadExactly(frame);
                if (frame.Max() < 128 || frame.AsSpan(0, Width).ContainsAnyExcept((byte)0))
                    throw new InvalidDataException("A subtitle line is blank or exceeds the raster.");
                output.Write(frame);
            }
            return new PackAsset(AssetKind.SubtitleCoverage, id, language, Width, Height, path);
        }
        finally
        {
            File.Delete(Path.Combine(work, raw));
        }
    }

    public static void Verify(Stream pak, PakIndex index)
    {
        var languages = new HashSet<string>(StringComparer.Ordinal);
        foreach (var entry in index.Entries.Where(item => item.Kind == AssetKind.SubtitleCoverage))
        {
            ulong frameSize = (ulong)entry.Param0 * entry.Param1;
            if (!IsLanguage(entry.Name) || !languages.Add(entry.Name) || entry.Param0 is 0 or > 2048 ||
                entry.Param1 is 0 or > 256 || entry.Size <= Tracks || (entry.Size - Tracks) % frameSize != 0 ||
                (entry.Size - Tracks) / frameSize > Tracks)
                throw new InvalidDataException("Invalid reaction subtitle coverage entry.");
            int count = (int)((entry.Size - Tracks) / frameSize);
            byte[] rows = new byte[Tracks];
            pak.Position = checked((long)entry.Offset);
            pak.ReadExactly(rows);
            if (!rows.Where(row => row != 0).Order().Select(row => (int)row).SequenceEqual(Enumerable.Range(1, count)))
                throw new InvalidDataException($"Invalid reaction subtitle row map for {entry.Name}.");
        }
    }
}

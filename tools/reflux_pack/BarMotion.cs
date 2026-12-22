using CUE4Parse.FileProvider;
using Newtonsoft.Json.Linq;

namespace RefluxPack;

internal static class BarMotion
{
    internal const uint Reel = 3;
    private const string Content = "PUKEY_GODDESS_SHOT_TRICK/Content";
    private const string Root = "/Game/";

    public static PackAsset? Import(DefaultFileProvider provider, string work, int lineCount,
                                    Dictionary<byte, string?> poses, out List<SourceClip> clips)
    {
        clips = [];
        try
        {
            var movies = new Dictionary<string, SourceClip>(StringComparer.OrdinalIgnoreCase);
            var ids = new ushort[lineCount];
            foreach (var (line, reference) in poses.OrderBy(pair => pair.Key))
            {
                if (string.IsNullOrEmpty(reference)) continue;
                try
                {
                    string assetPath = $"{Content}/{AssetPath(reference)}.uasset";
                    var actor = provider.LoadPackage(assetPath).GetExports()
                        .Single(a => a.ExportType == "BCS_FamAnimationDataAsset");
                    var data = JObject.FromObject(actor)["Properties"]?["FamAnimationData"];
                    string source = (string?)data?["MediaSource"]?["ObjectPath"]
                        ?? throw new InvalidDataException("Missing actor media source.");
                    // Cooked package references include the export index after the package name.
                    string sourceAsset = $"{Content}/{AssetPath(source)}.uasset";
                    var media = provider.LoadPackage(sourceAsset).GetExports().Single(a => a.ExportType == "FileMediaSource");
                    string? relative = (string?)JObject.FromObject(media)["Properties"]?["FilePath"];
                    if (relative == null || !relative.StartsWith("./Bacchus/Movie/", StringComparison.Ordinal) ||
                        !relative.EndsWith(".mp4", StringComparison.OrdinalIgnoreCase) || relative.Split('/').Contains("..") ||
                        ((long?)data?["MediaPlayerOptions"]?["SeekTime"]?["Ticks"] ?? 0L) != 0L)
                        throw new InvalidDataException("Unsupported original bar movie path or seek position.");
                    string path = $"{Content}/{relative[2..]}";
                    if (!movies.TryGetValue(path, out SourceClip? clip))
                    {
                        uint id = checked((uint)movies.Count + 1);
                        string local = Path.Combine(work, $"bar-motion-{id}.mp4");
                        File.WriteAllBytes(local, provider.SaveAsset(path));
                        clip = new SourceClip(Reel, id, local, true);
                        movies.Add(path, clip);
                    }
                    ids[line - 1] = checked((ushort)clip.ClipId);
                }
                catch (Exception ex) when (OriginalAudio.ReadFailure(ex) || ex is ArgumentException or KeyNotFoundException)
                {
                    Console.Error.WriteLine($"Warning: Original bar motion {reference}: {ex.GetBaseException().Message.Split('\n', 2)[0]}");
                }
            }
            if (movies.Count == 0) return null;
            string output = Path.Combine(work, "bar-motion.bin");
            using var writer = new BinaryWriter(File.Create(output));
            writer.Write("BDM1"u8);
            writer.Write(checked((ushort)ids.Length));
            writer.Write((ushort)0);
            foreach (ushort id in ids) writer.Write(id);
            clips.AddRange(movies.Values);
            Console.WriteLine($"Imported {clips.Count} original bar movies for {ids.Count(id => id != 0)} spoken lines.");
            return new PackAsset(AssetKind.BarMotion, 0, "bar-motion.bin", 0, 0, output);
        }
        catch (Exception ex) when (OriginalAudio.ReadFailure(ex) || ex is ArgumentException or OverflowException)
        {
            Console.Error.WriteLine($"Warning: Original bar motion: {ex.GetBaseException().Message.Split('\n', 2)[0]}");
            return null;
        }
    }

    private static string AssetPath(string reference)
    {
        int suffix = reference.LastIndexOf('.');
        if (!reference.StartsWith(Root, StringComparison.Ordinal) || suffix <= Root.Length ||
            reference.Split('/').Contains(".."))
            throw new InvalidDataException("Invalid package path for an original bar movie.");
        return reference[Root.Length..suffix];
    }

    public static void Verify(Stream pak, PakIndex index)
    {
        var entry = index.Entries.SingleOrDefault(e => e.Kind == AssetKind.BarMotion);
        if (entry == null) return;
        var routes = index.Entries.SingleOrDefault(e => e.Kind == AssetKind.BarDialogueRoutes);
        if (routes == null || entry.Id != 0 || entry.Param0 != 0 || entry.Param1 != 0 || entry.Size < 8)
            throw new InvalidDataException("Invalid bar movie map.");
        pak.Position = checked((long)routes.Offset + 5);
        int expected = pak.ReadByte();
        pak.Position = checked((long)entry.Offset);
        using var reader = new BinaryReader(pak, System.Text.Encoding.UTF8, leaveOpen: true);
        if (!reader.ReadBytes(4).AsSpan().SequenceEqual("BDM1"u8))
            throw new InvalidDataException("Invalid bar movie map signature.");
        ushort count = reader.ReadUInt16();
        if (count != expected || count is 0 or > 255 || reader.ReadUInt16() != 0 || entry.Size != 8u + count * 2u)
            throw new InvalidDataException("Invalid bar movie map size.");
        var ids = index.Cues.Where(cue => cue.ReelId == Reel && (cue.Flags & 1) != 0)
            .Select(cue => cue.ClipId).ToHashSet();
        bool found = false;
        for (int i = 0; i < count; i++)
        {
            ushort id = reader.ReadUInt16();
            if (id == 0) continue;
            if (!ids.Contains(id)) throw new InvalidDataException($"Missing original bar movie {id}.");
            found = true;
        }
        if (!found)
            throw new InvalidDataException("The bar movie map is empty.");
    }
}

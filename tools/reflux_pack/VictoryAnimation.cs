using CUE4Parse.FileProvider;
using Newtonsoft.Json.Linq;

namespace RefluxPack;

internal static class VictoryAnimation
{
    internal const uint Reel = 4;
    private const uint Lead = 1;
    private const string Root = "PUKEY_GODDESS_SHOT_TRICK/Content/Bacchus";
    private const int HeaderSize = 12, RowSize = 12, RowLimit = 32;
    private readonly record struct Route(byte Chapter, byte Tenth, ushort Min, ushort Max, uint Clip);

    internal static PackAsset? Import(DefaultFileProvider provider, VideoProfile profile, string work,
                                     out List<SourceClip> clips)
    {
        clips = [];
        try
        {
            var commands = provider.LoadPackage($"{Root}/EventScript/Battle/CS_Battle_Win.uasset").GetExports();
            var lead = commands.Where(export => export.ExportType == "BCS_ChobiCommand_PlayFamAnim")
                .Select(export => (string?)BarLayout.Property(export, "Anim")?["Path"]?["AssetPathName"])
                .Single(path => path?.Contains("/Idle/Standby/", StringComparison.Ordinal) == true)
                ?? throw new InvalidDataException("Missing the installed victory standby pose.");
            var chooser = provider.LoadPackage($"{Root}/Gameplay/Character/Fam/Anim/CT_MovieSource_Fam_V3.uasset")
                .GetExports().Single(export => export.Name == "Puke" && export.ExportType == "ChooserTable");
            var results = BarLayout.Property(chooser, "CookedResults") as JArray
                ?? throw new InvalidDataException("Missing installed victory poses.");
            if (results.Count is < 1 or > RowLimit)
                throw new InvalidDataException("Unexpected victory route count.");
            var columns = (BarLayout.Property(chooser, "ColumnsStructs") as JArray
                ?? throw new InvalidDataException("Missing installed victory selectors."))
                .ToDictionary(column => (string?)column["InputValue"]?["Binding"]?["PropertyBindingChain"]?[0] ?? "");
            var levels = ResultAnimation.Column(columns, "CurrentGameLevel", "RowValues", results.Count);
            var alcohol = ResultAnimation.Column(columns, "AlcoholCurrent", "RowValues", results.Count);
            var rounds = ResultAnimation.Column(columns, "bIsMultipleOfTenRound", "RowValuesWithAny", results.Count);

            var routes = new List<Route>();
            var sources = new Dictionary<string, SourceClip>(StringComparer.Ordinal);
            for (int i = 0; i < results.Count; ++i)
            {
                string reference = (string?)results[i]["Asset"]?["ObjectPath"]
                    ?? throw new InvalidDataException("Missing the installed victory pose reference.");
                if (!sources.TryGetValue(reference, out var clip))
                {
                    uint id = Lead + 1 + checked((uint)sources.Count);
                    clip = new SourceClip(Reel, id, ResultAnimation.ReadSource(provider, reference,
                        profile, work, 400 + id));
                    sources.Add(reference, clip);
                }
                ushort chapter = ResultAnimation.Boundary(levels[i], "Min", 0);
                if (chapter is < 1 or > 5 || ResultAnimation.Boundary(levels[i], "Max", ushort.MaxValue) != chapter)
                    throw new InvalidDataException("Unexpected range in the installed victory chapter selector.");
                byte tenth = (string?)rounds[i] switch
                {
                    "EBoolColumnCellValue::MatchAny" => 0,
                    "EBoolColumnCellValue::MatchFalse" => 1,
                    "EBoolColumnCellValue::MatchTrue" => 2,
                    _ => throw new InvalidDataException("Unexpected victory round selector.")
                };
                ushort min = ResultAnimation.Boundary(alcohol[i], "Min", 0);
                ushort max = ResultAnimation.Boundary(alcohol[i], "Max", ushort.MaxValue);
                if (min > max) throw new InvalidDataException("Inverted victory alcohol range.");
                routes.Add(new Route(checked((byte)chapter), tenth, min, max, clip.ClipId));
            }

            var openingClip = new SourceClip(Reel, Lead, ResultAnimation.ReadSource(provider, lead,
                profile, work, 400 + Lead), Loop: true);
            string file = Path.Combine(work, "victory-poses.bin");
            using var output = new BinaryWriter(File.Create(file));
            output.Write("VIC1"u8);
            output.Write(Lead);
            output.Write(checked((uint)routes.Count));
            foreach (var route in routes)
            {
                output.Write(route.Chapter);
                output.Write(route.Tenth);
                output.Write((ushort)0);
                output.Write(route.Min);
                output.Write(route.Max);
                output.Write(route.Clip);
            }
            clips.Add(openingClip);
            clips.AddRange(sources.Values);
            Console.WriteLine($"Imported {routes.Count} installed victory routes and {clips.Count} local clips.");
            return new PackAsset(AssetKind.VictoryAnimation, 0, "victory-poses.bin", 0, 0, file);
        }
        catch (Exception ex) when (OriginalAudio.ReadFailure(ex) || ex is ArgumentException or
                                   InvalidOperationException or OverflowException or KeyNotFoundException)
        {
            Console.Error.WriteLine($"Warning: Original victory poses: {ex.GetBaseException().Message.Split('\n', 2)[0]}");
            return null;
        }
    }

    internal static void Verify(Stream pak, PakIndex index)
    {
        var entry = index.Entries.SingleOrDefault(asset => asset.Kind == AssetKind.VictoryAnimation);
        bool hasReel = index.Entries.Any(asset => asset.Kind == AssetKind.VideoReel && asset.Id == Reel);
        if (entry is null && !hasReel) return;
        if (entry is null || !hasReel || entry.Id != 0 || entry.Param0 != 0 || entry.Param1 != 0 ||
            entry.Size < HeaderSize)
            throw new InvalidDataException("Incomplete victory animation bank.");
        var clips = index.Cues.Where(cue => cue.ReelId == Reel).ToDictionary(cue => cue.ClipId);
        using var reader = new BinaryReader(pak, System.Text.Encoding.UTF8, leaveOpen: true);
        pak.Position = checked((long)entry.Offset);
        if (!reader.ReadBytes(4).AsSpan().SequenceEqual("VIC1"u8) || reader.ReadUInt32() != Lead ||
            !clips.Remove(Lead, out var lead) || lead.Flags != 1)
            throw new InvalidDataException("Invalid victory standby cue.");
        uint count = reader.ReadUInt32();
        if (count is < 1 or > RowLimit || entry.Size != HeaderSize + count * RowSize)
            throw new InvalidDataException("Invalid victory animation table length.");
        for (int i = 0; i < count; ++i)
        {
            byte chapter = reader.ReadByte(), tenth = reader.ReadByte();
            if (chapter is < 1 or > 5 || tenth > 2 || reader.ReadUInt16() != 0)
                throw new InvalidDataException("Invalid victory animation selector.");
            ushort min = reader.ReadUInt16(), max = reader.ReadUInt16();
            uint clip = reader.ReadUInt32();
            if (min > max || !clips.TryGetValue(clip, out var cue) || cue.Flags != 0)
                throw new InvalidDataException("Invalid victory animation cue.");
        }
    }
}

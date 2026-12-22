using CUE4Parse.FileProvider;
using Newtonsoft.Json.Linq;

namespace RefluxPack;

internal static class ReactionFraming
{
    private const uint StrongC = 260;
    private const uint TimeLimit = 60_000_000;
    private const string Directory = "PUKEY_GODDESS_SHOT_TRICK/Content/Bacchus/Gameplay/Character/Fam/Anim/Drink";

    private readonly record struct Framing(uint Clip, uint Start, uint Blend, float Scale)
    {
        public bool IsValid => Clip is > 0 and <= ushort.MaxValue &&
            Start <= TimeLimit && Blend <= TimeLimit && Scale is >= 1 and <= 2;
    }

    public static PackAsset? Import(DefaultFileProvider provider, string work)
    {
        try
        {
            var asset = provider.LoadPackage($"{Directory}/DA_FamAnim_Drink_Strong_C_00.uasset")
                .GetExports().Single(export => export.ExportType == "BCS_FamAnimationObject_DisplayTransform");
            JToken Read(string name) =>
                JObject.FromObject(asset.Properties.Single(property => property.Name.Text == name))["Tag"]
                ?? throw new InvalidDataException($"Missing display transform property {name}.");
            uint ReadTime(string name) => checked((uint)Math.Round((double)Read(name) * 1_000_000));

            // The installed scale is independent of the Unreal camera's world-space location offset.
            var framing = new Framing(StrongC, ReadTime("StartTime"), ReadTime("BlendInTime"),
                (float)Read("ScaleMultiplier"));
            if (!framing.IsValid)
                throw new InvalidDataException("Invalid reaction framing.");
            string path = Path.Combine(work, "reaction-framing.bin");
            using var writer = new BinaryWriter(File.Create(path));
            writer.Write("RFT1"u8);
            writer.Write(framing.Clip);
            writer.Write(framing.Start);
            writer.Write(framing.Blend);
            writer.Write(framing.Scale);
            Console.WriteLine($"Imported installed reaction framing for clip {framing.Clip} at {framing.Start} us.");
            return new PackAsset(AssetKind.ReactionFraming, 0, "reaction-framing.bin", 0, 0, path);
        }
        catch (Exception ex) when (OriginalAudio.ReadFailure(ex) || ex is OverflowException or InvalidOperationException)
        {
            Console.Error.WriteLine($"Warning: Original reaction framing: {ex.GetBaseException().Message.Split('\n', 2)[0]}");
            return null;
        }
    }

    public static void Verify(Stream pak, PakIndex index)
    {
        var entry = index.Entries.SingleOrDefault(item => item.Kind == AssetKind.ReactionFraming);
        if (entry == null) return;
        if (entry.Id != 0 || entry.Param0 != 0 || entry.Param1 != 0 || entry.Size != 20)
            throw new InvalidDataException("Invalid reaction framing entry.");
        pak.Position = checked((long)entry.Offset);
        using var reader = new BinaryReader(pak, System.Text.Encoding.UTF8, leaveOpen: true);
        if (!reader.ReadBytes(4).AsSpan().SequenceEqual("RFT1"u8))
            throw new InvalidDataException("Invalid reaction framing header.");
        var framing = new Framing(reader.ReadUInt32(), reader.ReadUInt32(), reader.ReadUInt32(), reader.ReadSingle());
        var cue = index.Cues.SingleOrDefault(item => item.ReelId == 0 && item.ClipId == framing.Clip);
        if (!framing.IsValid || cue == null || cue.EndPts <= cue.StartPts ||
            (ulong)framing.Start + framing.Blend >= cue.EndPts - cue.StartPts)
            throw new InvalidDataException("Reaction framing falls outside the video cue.");
    }
}

using CUE4Parse.UE4.Assets.Exports;
using CUE4Parse.FileProvider;
using CUE4Parse.UE4.Objects.UObject;
using Newtonsoft.Json.Linq;
using System.Text;

namespace RefluxPack;

internal sealed class BarSoulHints
{
    private const string Root = "PUKEY_GODDESS_SHOT_TRICK/Content/Bacchus";
    private const string RewardBlueprint = Root + "/Gameplay/Search/InteractObject/BP_InteractObjectReward.uasset";
    private const string TargetPreset = Root + "/Gameplay/Search/Player/Ability/DT_TargetPreset_Interact.uasset";
    internal static readonly string[] OfferSpots = ["Gramophone", "PaintingRight", "PaintingLeft"];

    private sealed record Material(float[] Profile, float[]? Motion);

    private readonly Dictionary<string, int> meshes;
    private readonly Material hint;
    private readonly Material? focus;
    private readonly float reach;
    private readonly float radius;

    private BarSoulHints(Dictionary<string, int> meshes, Material hint, Material? focus, float reach, float radius)
    {
        this.meshes = meshes;
        this.hint = hint;
        this.focus = focus;
        this.reach = reach;
        this.radius = radius;
    }

    internal static BarSoulHints? Read(DefaultFileProvider provider, IEnumerable<UObject> exports)
    {
        var markers = new Dictionary<string, int>(StringComparer.Ordinal);
        foreach (var actor in exports.Where(e => e.ExportType == "BP_InteractObjectReward_C"))
        {
            var id = BarLayout.Property(actor, "InteractPointID")?.Value<string>();
            int slot = id is null ? -1 : Array.IndexOf(OfferSpots, id.Split("::")[^1]);
            if (slot < 0) continue;
            var path = actor.GetOrDefault<FPackageIndex>("OutlineActor")?.Load<UObject>()?
                .GetOrDefault<FPackageIndex>("StaticMeshComponent")?.Load<UObject>()?.GetPathName();
            if (path is null || markers.ContainsValue(slot + 1) || !markers.TryAdd(path, slot + 1))
                return null;
        }
        if (!markers.ContainsValue(1) || !markers.ContainsValue(2)) return null;

        if (!provider.Files.Values.Any(f => f.Path.Equals(RewardBlueprint, StringComparison.Ordinal))) return null;
        var defaults = provider.LoadPackage(RewardBlueprint).GetExports()
            .SingleOrDefault(e => e.Name == "Default__BP_InteractObjectReward_C");
        var hint = ReadMaterial(defaults?.GetOrDefault<FPackageIndex>("HintOutlineMaterial")?.Load<UObject>());
        if (hint is null) return null;

        var focus = ReadMaterial(defaults?.GetOrDefault<FPackageIndex>("Outline Material")?.Load<UObject>());
        var (reach, radius) = ReadTargeting(provider);
        return new BarSoulHints(markers, hint, ValidTargeting(reach, radius) ? focus : null, reach, radius);
    }

    internal static (float Reach, float Radius) ReadTargeting(DefaultFileProvider provider)
    {
        if (!provider.Files.Values.Any(f => f.Path.Equals(TargetPreset, StringComparison.Ordinal))) return (0, 0);
        var targeting = provider.LoadPackage(TargetPreset).GetExports()
            .SingleOrDefault(e => e.ExportType == "TargetingSelectionTask_Trace");
        if (targeting is null) return (0, 0);
        return ((BarLayout.Property(targeting, "DefaultTraceLength")?.Value<float>("Value") ?? 0) * 0.01f,
                (BarLayout.Property(targeting, "DefaultSweptTraceRadius")?.Value<float>("Value") ?? 0) * 0.01f);
    }

    private static Material? ReadMaterial(UObject? material)
    {
        if (material is null) return null;
        var colors = BarLayout.Property(material, "VectorParameterValues") as JArray;
        var scalars = BarLayout.Property(material, "ScalarParameterValues") as JArray;
        var color = Find(colors, "Color");
        var values = new [] {
            color?.Value<float>("R") ?? -1, color?.Value<float>("G") ?? -1, color?.Value<float>("B") ?? -1,
            Scalar("EdgeWidthPx"), Scalar("GlowPx"), Scalar("CoreWhite"),
            Scalar("HaloOpacity"), Scalar("BandOpacity"),
        };
        var motion = new [] {
            Scalar("PulseAmount"), Scalar("PulsePeriod"), Scalar("PulseLow"), Scalar("PulsePeak"),
            Scalar("PulseRise"), Scalar("PulseDecay"), Scalar("RimBase", 0),
        };
        return Valid(values) ? new Material(values, ValidMotion(motion) ? motion : null) : null;

        float Scalar(string key, float fallback = -1) => Find(scalars, key)?.Value<float>() ?? fallback;

        static JToken? Find(JArray? settings, string key) =>
            settings?.FirstOrDefault(p => p["ParameterInfo"]?["Name"]?.Value<string>() == key)?["ParameterValue"];
    }

    private static bool Valid(float[] v) => v.All(float.IsFinite) &&
        v[0] is >= 0 and <= 16 && v[1] is >= 0 and <= 16 && v[2] is > 0 and <= 16 &&
        v[3] is >= 0.5f and <= 6 && v[4] >= v[3] && v[4] <= 24 &&
        v[5] is >= 0 and <= 1 && v[6] is >= 0 and <= 1 && v[7] is >= 0 and <= 1;

    internal static bool ValidTargeting(float reach, float radius) => reach is >= 0.25f and <= 3f &&
        radius is >= 0.005f and <= 0.15f;

    private static bool ValidMotion(float[] v) => v.All(float.IsFinite) &&
        v[0] is >= 0 and <= 1 && v[1] is >= 0.1f and <= 20 && v[2] is >= 0 and <= 2 &&
        v[3] >= v[2] && v[3] <= 4 && v[4] is >= 0.01f and <= 0.95f &&
        v[5] is >= 1 and <= 16 && v[6] is >= 0 and <= 0.25f;

    internal int Slot(UObject component)
    {
        int slot = meshes.GetValueOrDefault(component.GetPathName());
        return slot == 2 && focus is null ? 1 : slot;
    }

    internal PackAsset Write(string work)
    {
        string path = Path.Combine(work, "bar-soul-hints.bin");
        using var output = new BinaryWriter(File.Create(path));
        float[]? hintMotion = hint.Motion, focusMotion = focus?.Motion;
        bool animated = hintMotion is not null && focusMotion is not null;
        output.Write(animated ? "SHN3"u8 : focus is null ? "SHN1"u8 : "SHN2"u8);
        foreach (float value in hint.Profile) output.Write(value);
        if (focus is not null)
        {
            foreach (float value in focus.Profile) output.Write(value);
            output.Write(reach);
            output.Write(radius);
        }
        if (hintMotion is not null && focusMotion is not null)
        {
            foreach (float value in hintMotion) output.Write(value);
            foreach (float value in focusMotion) output.Write(value);
        }
        string style = animated ? "animated hint and focus" : focus is not null ? "hint and focus" : "hint";
        Console.WriteLine($"Imported {meshes.Count} placed interaction meshes with {style} materials.");
        return new PackAsset(AssetKind.BarSoulHints, 0, "bar-soul-hints.bin", 0, 0, path);
    }

    internal static void Verify(Stream pak, PakIndex index)
    {
        var entry = index.Entries.SingleOrDefault(e => e.Kind == AssetKind.BarSoulHints && e.Id == 0);
        if (entry is null) return;
        if (entry.Size is not (36 or 76 or 132) || entry.Param0 != 0 || entry.Param1 != 0)
            throw new InvalidDataException("Invalid bar soul hint dimensions.");
        pak.Position = checked((long)entry.Offset);
        using var reader = new BinaryReader(pak, Encoding.ASCII, leaveOpen: true);
        bool withFocus = entry.Size >= 76, animated = entry.Size == 132;
        if (!reader.ReadBytes(4).AsSpan().SequenceEqual(animated ? "SHN3"u8 : withFocus ? "SHN2"u8 : "SHN1"u8) ||
            !ReadProfile() || (withFocus && (!ReadProfile() || !ValidTargeting(reader.ReadSingle(), reader.ReadSingle()))) ||
            (animated && (!ReadMotion() || !ReadMotion())))
            throw new InvalidDataException("Invalid bar soul hint profile.");

        bool ReadProfile() => Valid(Enumerable.Range(0, 8).Select(_ => reader.ReadSingle()).ToArray());
        bool ReadMotion() => ValidMotion(Enumerable.Range(0, 7).Select(_ => reader.ReadSingle()).ToArray());
    }
}

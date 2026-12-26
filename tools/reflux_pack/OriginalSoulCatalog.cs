using CUE4Parse.FileProvider;
using CUE4Parse.UE4.Assets.Exports;
using CUE4Parse.UE4.Objects.UObject;
using System.Numerics;
using System.Text.Json;
using Newtonsoft.Json;
using Newtonsoft.Json.Linq;

namespace RefluxPack;

internal static class OriginalSoulCatalog
{
    private const string Root = "PUKEY_GODDESS_SHOT_TRICK/Content/Bacchus/";

    internal sealed record Soul(string Asset, int? RequiredCoins, int? DrawWeight, string? DrawSeries,
        string? NameTable, string? NameKey, JsonElement? AcquireEffect,
        IReadOnlyDictionary<string, string>? LocalizedNames = null);
    internal sealed record Point(float X, float Y, float Z);
    internal sealed record TargetBox(Point CenterMeters, Point[] HalfAxesMeters);
    internal sealed record Spot(string? OutlineMeshComponent, TargetBox? Target);
    internal sealed record Metadata(Dictionary<string, Soul> Souls, Dictionary<string, Spot> Spots);

    internal static Metadata Read(string steamDir, string usmap, OriginalSearchSave.Snapshot snapshot)
    {
        var ids = new HashSet<string>(snapshot.AcquiredSoulCounts.Keys, StringComparer.OrdinalIgnoreCase);
        ids.UnionWith(snapshot.RecentAcquiredSoulIds);
        ids.UnionWith(snapshot.PendingNextRoundSoulIds);
        if (snapshot.Search is { } search) ids.UnionWith(search.Assignments.Select(a => a.SoulId));
        ids.Remove("None");
        ids.Remove(string.Empty);
        var names = snapshot.Search?.Assignments.Select(a => a.Spot).ToHashSet(StringComparer.OrdinalIgnoreCase) ?? [];
        var found = new Dictionary<string, Soul>(StringComparer.OrdinalIgnoreCase);
        if (ids.Count == 0 && names.Count == 0) return new Metadata(found, []);

        using var provider = UeExtractor.OpenProvider(steamDir, usmap);
        foreach (var file in provider.Files.Values.Where(f => f.Path.StartsWith(Root, StringComparison.Ordinal) &&
                     f.Path.EndsWith(".uasset", StringComparison.Ordinal) &&
                     Path.GetFileName(f.Path).StartsWith("DA_Soul_", StringComparison.Ordinal)))
        {
            var asset = provider.LoadPackage(file).GetExports().Single(e => e.ExportType == "BCS_SoulDataAsset");
            string? id = BarLayout.Property(asset, "SoulID")?.Value<string>();
            if (id is null || !ids.Contains(id)) continue;
            var text = BarLayout.Property(asset, "SoulName");
            var effect = BarLayout.Property(asset, "AcquireEffect");
            JsonElement? acquisition = null;
            if (effect is not null)
            {
                using var document = JsonDocument.Parse(effect.ToString(Formatting.None));
                acquisition = document.RootElement.Clone();
            }
            int? price = BarLayout.Property(asset, "RequiredCoin")?.Value<int>();
            if (price is < 0 || !found.TryAdd(id, new Soul(asset.Name, price,
                    BarLayout.Property(asset, "DrawWeight")?.Value<int>(),
                    BarLayout.Property(asset, "DrawSeriesID")?.Value<string>(),
                    text?["TableId"]?.Value<string>(), text?["Key"]?.Value<string>(), acquisition)))
                throw new InvalidDataException($"Invalid or duplicate installed soul {id}.");
        }
        var missing = ids.Where(id => !found.ContainsKey(id)).Order(StringComparer.Ordinal).ToArray();
        if (missing.Length != 0)
            throw new InvalidDataException($"The local installation has no matching data for {string.Join(", ", missing)}.");
        ReadNames(provider, found);
        return new Metadata(found, ReadSpots(provider, names));
    }

    private static void ReadNames(DefaultFileProvider provider, Dictionary<string, Soul> souls)
    {
        var groups = souls.Where(row => row.Value.NameTable is not null && row.Value.NameKey is not null)
            .ToLookup(row => row.Value.NameTable!, StringComparer.Ordinal);
        foreach (var group in groups)
        {
            var file = provider.Files.Values.SingleOrDefault(f =>
                f.Path.Equals($"{Root}Text/{group.Key}.uasset", StringComparison.Ordinal));
            if (file is null) continue;
            var table = provider.LoadPackage(file).GetExports().Single(e => e.Name == group.Key);
            var languages = (BarLayout.Property(table, "Languages") as JArray)?.Values<string>().ToArray();
            var rows = BarLayout.Property(table, "LocalizeTexts") as JArray;
            if (languages is null || rows is null) continue;
            foreach (var row in group)
            {
                var texts = rows.SingleOrDefault(entry => entry["Key"]?.Value<string>() == row.Value.NameKey)?["Texts"] as JArray;
                if (texts?.Count != languages.Length) continue;
                var names = new Dictionary<string, string>(StringComparer.Ordinal);
                for (int i = 0; i < languages.Length; ++i)
                {
                    string? name = texts[i].Value<string>();
                    if (!string.IsNullOrEmpty(languages[i]) && !string.IsNullOrWhiteSpace(name))
                        names.Add(languages[i], name);
                }
                souls[row.Key] = row.Value with { LocalizedNames = names };
            }
        }
    }

    internal static Dictionary<string, Spot> ReadSpots(DefaultFileProvider provider, HashSet<string> names)
    {
        var spots = new Dictionary<string, Spot>(StringComparer.OrdinalIgnoreCase);
        if (names.Count == 0) return spots;
        var map = provider.Files.Values.Single(f => f.Path.EndsWith("/LV_Sandbox_MainGame_InteractObject.umap", StringComparison.Ordinal));
        foreach (var actor in provider.LoadPackage(map).GetExports().Where(e => e.ExportType == "BP_InteractObjectReward_C"))
        {
            var id = BarLayout.Property(actor, "InteractPointID")?.Value<string>();
            var name = id?.Split("::")[^1];
            if (name is null || !names.Contains(name)) continue;
            var outline = actor.GetOrDefault<FPackageIndex>("OutlineActor")?.Load<UObject>()?
                .GetOrDefault<FPackageIndex>("StaticMeshComponent")?.Load<UObject>()?.GetPathName();
            var box = actor.GetOrDefault<FPackageIndex>("Box")?.Load<UObject>();
            TargetBox? target = null;
            if (box is not null && BarLayout.Property(box, "BoxExtent") is { } extents)
            {
                Vector3 half = new(extents.Value<float>("X"), extents.Value<float>("Y"), extents.Value<float>("Z"));
                var world = BarLayout.WorldTransform(box);
                target = new TargetBox(Meters(world.Translation), [
                    Meters(Vector3.TransformNormal(new Vector3(half.X, 0, 0), world)),
                    Meters(Vector3.TransformNormal(new Vector3(0, half.Y, 0), world)),
                    Meters(Vector3.TransformNormal(new Vector3(0, 0, half.Z), world)),
                ]);
            }
            if (!spots.TryAdd(name, new Spot(outline, target)))
                throw new InvalidDataException($"Duplicate local interaction spot {name}.");
        }
        return spots;

        static Point Meters(Vector3 cm) => new(cm.X * 0.01f, cm.Z * 0.01f, cm.Y * 0.01f);
    }
}

using System.Globalization;
using CUE4Parse.FileProvider;
using CUE4Parse.UE4.Objects.UObject;
using Newtonsoft.Json.Linq;

namespace RefluxPack;

internal static class DrunkProfiles
{
    private const string Directory = "PUKEY_GODDESS_SHOT_TRICK/Content/Bacchus/Gameplay/MainGame/Other";
    private const string Ability = "GA_MainGame_UpdateDrunkEffect";
    private const string PostProcess = "BP_DrunkEffectPostProcess";
    private const int ProfileLimit = 8;
    private const int RecordBytes = 40;

    // Alpha -1 means the material inherits its vignette and has no explicit color override.
    private readonly record struct Profile(double Threshold, float Wave, float SpeedX, float SpeedY, float Brightness,
                                           float Red, float Green, float Blue, float Alpha)
    {
        public bool IsValid(double previous) =>
            Threshold > previous && Threshold is >= 0 and < 1 &&
            Wave is >= 0 and <= 1 && SpeedX is >= -4 and <= 4 && SpeedY is >= -4 and <= 4 &&
            Brightness is > 0 and <= 4 && Red is >= 0 and <= 1 && Green is >= 0 and <= 1 &&
            Blue is >= 0 and <= 1 && (Alpha == -1 || Alpha is >= 0 and <= 1);
    }

    public static PackAsset? Import(DefaultFileProvider provider, string work)
    {
        bool previous = provider.ReadScriptData;
        try
        {
            provider.ReadScriptData = true;
            var stages = ReadStages(ReadGraph(provider, Ability));
            var materials = ReadMaterials(ReadGraph(provider, PostProcess));
            provider.ReadScriptData = previous;

            var profiles = stages.Select(stage =>
                ReadProfile(provider, stage.Key, materials.GetValueOrDefault(stage.Value)
                    ?? throw new InvalidDataException($"Missing material for drink stage {stage.Value}."))).ToArray();
            Validate(profiles);
            string path = Path.Combine(work, "drunk-profiles.bin");
            using var writer = new BinaryWriter(File.Create(path));
            writer.Write("RDP1"u8);
            writer.Write((uint)profiles.Length);
            foreach (var profile in profiles)
            {
                writer.Write(profile.Threshold);
                writer.Write(profile.Wave);
                writer.Write(profile.SpeedX);
                writer.Write(profile.SpeedY);
                writer.Write(profile.Brightness);
                writer.Write(profile.Red);
                writer.Write(profile.Green);
                writer.Write(profile.Blue);
                writer.Write(profile.Alpha);
            }
            Console.WriteLine("Imported installed background effect thresholds: " +
                string.Join(", ", profiles.Select(profile => profile.Threshold.ToString("G", CultureInfo.InvariantCulture))));
            return new PackAsset(AssetKind.DrunkProfiles, 0, "drunk-profiles.bin", 0, 0, path);
        }
        catch (Exception ex) when (OriginalAudio.ReadFailure(ex) || ex is ArgumentException)
        {
            Console.Error.WriteLine($"Warning: Original background effect profiles: {ex.GetBaseException().Message.Split('\n', 2)[0]}");
            return null;
        }
        finally
        {
            provider.ReadScriptData = previous;
        }
    }

    private static JObject[] ReadGraph(DefaultFileProvider provider, string name)
    {
        var function = provider.LoadPackage($"{Directory}/{name}.uasset").GetExports().OfType<UFunction>()
            .Single(item => item.Name == $"ExecuteUbergraph_{name}");
        return (JObject.FromObject(function)["ScriptBytecode"] as JArray)?.OfType<JObject>().ToArray()
            ?? throw new InvalidDataException($"No script records for {name}.");
    }

    private static int? Level(JToken? statement)
    {
        var call = statement?["ContextExpression"];
        return (string?)call?["Function"] == "LevelUp" ? (int?)call?["Parameters"]?[0]?["Value"] : null;
    }

    private static SortedDictionary<double, int> ReadStages(JObject[] graph)
    {
        var statements = graph.ToDictionary(item => (int)item["StatementIndex"]!);
        var stages = new SortedDictionary<double, int>();
        var levels = new HashSet<int>();
        for (int i = 2; i + 2 < graph.Length; i++)
        {
            var call = graph[i]["Expression"] as JObject;
            var condition = graph[i + 1];
            var branch = graph[i + 2];
            if ((string?)call?["Function"]?["ObjectName"] != "Class'KismetMathLibrary:Greater_DoubleDouble'" ||
                (string?)graph[i - 1]["Expression"]?["ConversionType"] != "CST_FloatToDouble" ||
                (string?)graph[i - 2]["Expression"]?["ContextExpression"]?["Function"]?["ObjectName"] !=
                    "Class'BCS_DrinkerStatusComponent:GetAlcoholPercent'")
                continue;
            var bound = call?["Parameters"]?[1];
            if ((string?)bound?["Token"] != "EX_DoubleConst" || (double?)bound?["Value"] is not double threshold ||
                (string?)condition["Token"] != "EX_JumpIfNot" || (string?)branch["Token"] != "EX_Jump" ||
                (int?)branch["CodeOffset"] is not int target || (int?)condition["CodeOffset"] is not int next ||
                Level(statements.GetValueOrDefault(target)) is not int level || !levels.Add(level) ||
                !stages.TryAdd(threshold, level))
                throw new InvalidDataException("Unrecognized alcohol-to-post-process branch.");
            if (Level(statements.GetValueOrDefault(next)) is int baseLevel && !stages.TryAdd(0, baseLevel))
                throw new InvalidDataException("The effect has more than one baseline branch.");
        }
        if (stages.Count < 2 || !stages.ContainsKey(0))
            throw new InvalidDataException("No alcohol thresholds or baseline material in the installed game.");
        return stages;
    }

    private static Dictionary<int, string> ReadMaterials(JObject[] graph)
    {
        static string? Local(JToken? token) => (string?)token?["Variable"]?["Property"]?["Name"];
        var locals = graph.Where(item => (string?)item["Expression"]?["Token"] == "EX_ObjectConst")
            .Select(item => (Local(item["Variable"]), Name: (string?)item["Expression"]?["Value"]?["ObjectName"]))
            .Where(item => item.Item1 != null && item.Name?.StartsWith("MaterialInstanceConstant'MI_PostProcess_Drunk_", StringComparison.Ordinal) == true)
            .ToDictionary(item => item.Item1!, item => item.Name!.Split('\'')[1], StringComparer.Ordinal);
        var cases = graph.Where(item => (string?)item["Expression"]?["Token"] == "EX_SwitchValue")
            .SelectMany(item => item["Expression"]?["Cases"]?.OfType<JObject>() ?? []);
        var materials = new Dictionary<int, string>();
        foreach (var item in cases)
            if (Local(item["CaseTerm"]) is string local && locals.TryGetValue(local, out string? material) &&
                (int?)item["CaseIndexValueTerm"]?["Value"] is int level)
                materials.Add(level, material);
        return materials;
    }

    private static Profile ReadProfile(DefaultFileProvider provider, double threshold, string name)
    {
        var asset = provider.LoadPackage($"{Directory}/{name}.uasset").GetExports().Single(item => item.Name == name);
        JToken? Parameter(string list, string key)
        {
            var property = asset.Properties.FirstOrDefault(item => item.Name.Text == list);
            return (property == null ? null : JObject.FromObject(property)["Tag"] as JArray)?.OfType<JObject>()
                .SingleOrDefault(item => (string?)item["ParameterInfo"]?["Name"] == key)?["ParameterValue"];
        }
        float Scalar(string key) => (float?)Parameter("ScalarParameterValues", key)
            ?? throw new InvalidDataException($"Missing effect setting {key} in {name}.");
        var color = Parameter("VectorParameterValues", "VignetteColor");
        return new Profile(threshold, Scalar("WaveIntensity"), Scalar("Speed X"), Scalar("Speed Y"), Scalar("BrightScale"),
                           (float?)color?["R"] ?? 0, (float?)color?["G"] ?? 0,
                           (float?)color?["B"] ?? 0, (float?)color?["A"] ?? -1);
    }

    private static void Validate(Profile[] profiles)
    {
        if (profiles.Length is < 2 or > ProfileLimit || profiles[0].Threshold != 0)
            throw new InvalidDataException("Invalid background effect profile count or baseline threshold.");
        double previous = -1;
        foreach (var profile in profiles)
        {
            if (!profile.IsValid(previous)) throw new InvalidDataException("Invalid background effect profile values.");
            previous = profile.Threshold;
        }
    }

    public static void Verify(Stream pak, PakIndex index)
    {
        var entry = index.Entries.SingleOrDefault(item => item.Kind == AssetKind.DrunkProfiles);
        if (entry == null) return;
        if (entry.Id != 0 || entry.Param0 != 0 || entry.Param1 != 0 || entry.Size < 8)
            throw new InvalidDataException("Invalid drunk profile entry.");

        pak.Position = checked((long)entry.Offset);
        using var reader = new BinaryReader(pak, System.Text.Encoding.UTF8, leaveOpen: true);
        if (!reader.ReadBytes(4).AsSpan().SequenceEqual("RDP1"u8))
            throw new InvalidDataException("Invalid drunk profile signature.");
        uint count = reader.ReadUInt32();
        if (count is < 2 or > ProfileLimit || entry.Size != 8 + RecordBytes * count)
            throw new InvalidDataException("Invalid drunk profile table size.");
        Profile[] profiles = new Profile[count];
        for (int i = 0; i < profiles.Length; i++)
            profiles[i] = new Profile(reader.ReadDouble(), reader.ReadSingle(), reader.ReadSingle(), reader.ReadSingle(),
                reader.ReadSingle(), reader.ReadSingle(), reader.ReadSingle(), reader.ReadSingle(), reader.ReadSingle());
        Validate(profiles);
    }
}

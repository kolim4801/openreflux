using System.Numerics;
using CUE4Parse.FileProvider;
using CUE4Parse.UE4.Assets.Exports;
using Newtonsoft.Json.Linq;

namespace RefluxPack;

internal static class BarFog
{
    private const string Root = "PUKEY_GODDESS_SHOT_TRICK/Content/Bacchus/Maps/Sandbox/MainGame";
    private const int FloatCount = 12;
    private const int LegacyLayerCount = 2;
    private static readonly string[] Layers = ["Event000", "MainGame", "Seach_Win", "Seach_Lose"];

    public static PackAsset? Import(DefaultFileProvider provider, string work)
    {
        try
        {
            float[][] rows = Layers.Select(layer => ReadLayer(provider, layer)).ToArray();
            string path = Path.Combine(work, "bar-fog.bin");
            using var output = new BinaryWriter(File.Create(path));
            output.Write("BFG2"u8);
            foreach (var row in rows)
                foreach (float value in row)
                    output.Write(value);
            Console.WriteLine("Imported the installed opening, table and free-bar fog profiles.");
            return new PackAsset(AssetKind.BarFog, 0, "bar-fog.bin", 0, 0, path);
        }
        catch (Exception ex) when (OriginalAudio.ReadFailure(ex) || ex is ArgumentException or
                                   OverflowException or KeyNotFoundException)
        {
            Console.Error.WriteLine($"Warning: Original bar fog: {ex.GetBaseException().Message.Split('\n', 2)[0]}");
            return null;
        }
    }

    private static float[] ReadLayer(DefaultFileProvider provider, string layer)
    {
        var scene = provider.LoadPackage($"{Root}/LV_Sandbox_MainGame_Fog_{layer}.umap").GetExports().ToArray();
        var material = scene.Single(export => export.ExportType == "MaterialInstanceDynamic" && export.Name == "Main");
        var scalars = Parameters(material, "ScalarParameterValues");
        var vectors = Parameters(material, "VectorParameterValues");
        var color = Vector(vectors["Fog Color"]);
        var origin = SceneVector(Vector(vectors["Bounds Origin"])) * 0.01f;
        var extent = SceneVector(Vector(vectors["Primary Bounds Size"])) * 0.01f;
        if (Vector(vectors["Bounds Forward Vector"]) != Vector3.UnitX ||
            Vector(vectors["Bounds Right Vector"]) != Vector3.UnitY ||
            Vector(vectors["Bounds Up Vector"]) != Vector3.UnitZ ||
            Scalar(scalars["Only on Custom Depth"]) != 0 || Scalar(scalars["Enable Primary Bounds Feathering"]) != 0)
            throw new InvalidDataException($"Unsupported fog volume in {layer}.");
        float[] row = [
            origin.X, origin.Y, origin.Z, extent.X, extent.Y, extent.Z, color.X, color.Y, color.Z,
            Scalar(scalars["Fog Height"]) * 0.01f,
            Scalar(scalars["Fog Half Density Height"]) * 0.01f,
            Scalar(scalars["Camera Distance Scale"]) * 0.01f
        ];
        Validate(row);
        return row;
    }

    private static Dictionary<string, JToken> Parameters(UObject material, string property)
    {
        if (BarLayout.Property(material, property) is not JArray entries)
            throw new InvalidDataException($"Missing fog parameters {property}.");
        return entries.ToDictionary(
            entry => entry["ParameterInfo"]?["Name"]?.Value<string>() ?? throw new InvalidDataException("Missing fog parameter name."),
            entry => entry["ParameterValue"] ?? throw new InvalidDataException("Missing fog parameter value."),
            StringComparer.Ordinal);
    }

    private static Vector3 SceneVector(Vector3 unreal) => new(unreal.X, unreal.Z, unreal.Y);
    private static Vector3 Vector(JToken token) => new(Scalar(token["R"]), Scalar(token["G"]), Scalar(token["B"]));
    private static float Scalar(JToken? token) => token?.Value<float>() ?? float.NaN;

    private static void Validate(float[] row)
    {
        if (row.Any(value => !float.IsFinite(value)) ||
            row[..3].Any(value => MathF.Abs(value) > 1000) || MathF.Abs(row[9]) > 1000 ||
            row[3..6].Any(value => value is < .001f or > 1000) ||
            row[6..9].Any(value => value is < 0 or > 128) ||
            row[10] is < .001f or > 1000 || row[11] is < .001f or > 1000)
            throw new InvalidDataException("Invalid bar fog record.");
    }

    public static void Verify(Stream pak, PakIndex index)
    {
        var entry = index.Entries.SingleOrDefault(asset => asset.Kind == AssetKind.BarFog);
        if (entry is null) return;
        if (entry.Id != 0 || entry.Param0 != 0 || entry.Param1 != 0 || entry.Size < 4)
            throw new InvalidDataException("Invalid bar fog entry.");

        pak.Position = checked((long)entry.Offset);
        using var reader = new BinaryReader(pak, System.Text.Encoding.UTF8, leaveOpen: true);
        var header = reader.ReadBytes(4).AsSpan();
        int count = header.SequenceEqual("BFG1"u8) ? LegacyLayerCount :
            header.SequenceEqual("BFG2"u8) ? Layers.Length : 0;
        if (count == 0 || entry.Size != (ulong)(4 + count * FloatCount * 4))
            throw new InvalidDataException("Invalid bar fog header.");
        for (int i = 0; i < count; ++i)
        {
            float[] row = new float[FloatCount];
            for (int j = 0; j < row.Length; ++j) row[j] = reader.ReadSingle();
            Validate(row);
        }
    }
}

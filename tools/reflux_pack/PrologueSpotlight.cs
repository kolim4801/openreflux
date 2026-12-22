using System.Numerics;
using CUE4Parse.FileProvider;
using CUE4Parse.UE4.Assets.Exports;
using CUE4Parse.UE4.Assets.Exports.StaticMesh;
using CUE4Parse.UE4.Objects.UObject;
using CUE4Parse_Conversion.Dto;
using CUE4Parse_Conversion.Options;
using Newtonsoft.Json.Linq;

namespace RefluxPack;

internal static class PrologueSpotlight
{
    private const string Root = "PUKEY_GODDESS_SHOT_TRICK/Content/Bacchus";
    private const string ConeMaterial = "MI_LightShaftCone_Event000";
    private const string SourceMaterial = "MI_SpotSource_Event000";
    private const int ParameterCount = 18;

    public static PackAsset? Import(DefaultFileProvider provider, string work)
    {
        try
        {
            var scene = provider.LoadPackage($"{Root}/Maps/Sandbox/MainGame/LV_Sandbox_MainGame_Light_Event000.umap")
                .GetExports().ToArray();
            UObject Placement(string name) => scene.Single(obj => obj.ExportType == "StaticMeshComponent" &&
                BarLayout.Property(obj, "OverrideMaterials") is JArray list &&
                list.Any(reference => reference["ObjectPath"]?.Value<string>()?.EndsWith($"/{name}.0", StringComparison.Ordinal) == true));
            UObject Material(string name) => provider.LoadPackage($"{Root}/Art/Prop/GodRay/{name}.uasset")
                .GetExports().Single(obj => obj.Name == name);

            var cone = ReadMesh(Placement(ConeMaterial));
            var source = ReadMesh(Placement(SourceMaterial));
            var anchor = BarLayout.WorldTransform(Placement(ConeMaterial)).Translation;
            var spot = scene.Where(obj => obj.ExportType == "SpotLightComponent").Single(obj =>
            {
                var location = BarLayout.WorldTransform(obj).Translation;
                return MathF.Abs(location.X - anchor.X) < 0.1f &&
                    MathF.Abs(location.Y - anchor.Y) < 0.1f && location.Z > anchor.Z;
            });
            var location = Port(BarLayout.WorldTransform(spot).Translation) * 0.01f;
            var color = BarLayout.Property(spot, "LightColor");
            var coneValues = Material(ConeMaterial);
            var lamp = Parameter(Material(SourceMaterial), "VectorParameterValues", "Param");
            float[] values = [
                location.X, location.Y, location.Z,
                Number(color?["R"]) / 255, Number(color?["G"]) / 255, Number(color?["B"]) / 255,
                SlopeSquared(spot, "InnerConeAngle"), SlopeSquared(spot, "OuterConeAngle"), Number(BarLayout.Property(spot, "Intensity")),
                cone.Vertices.Min(p => p.Position.Y), cone.Vertices.Max(p => p.Position.Y),
                Number(Parameter(coneValues, "ScalarParameterValues", "Opacity")),
                Number(Parameter(coneValues, "ScalarParameterValues", "EdgePower")),
                Number(Parameter(coneValues, "ScalarParameterValues", "BottomFade")),
                Number(Parameter(coneValues, "ScalarParameterValues", "TopFade")),
                Number(lamp["R"]), Number(lamp["G"]), Number(lamp["B"])
            ];
            Validate(values);

            string path = Path.Combine(work, "prologue-spotlight.bin");
            using var output = new BinaryWriter(File.Create(path));
            output.Write("BSP1"u8);
            foreach (float value in values) output.Write(value);
            WriteMesh(output, cone);
            WriteMesh(output, source);
            Console.WriteLine("Imported the installed prologue spotlight, cone and light source meshes.");
            return new PackAsset(AssetKind.PrologueSpotlight, 0, "prologue-spotlight.bin", 0, 0, path);
        }
        catch (Exception ex) when (OriginalAudio.ReadFailure(ex) || ex is ArgumentException or OverflowException)
        {
            Console.Error.WriteLine($"Warning: Original prologue spotlight: {ex.GetBaseException().Message.Split('\n', 2)[0]}");
            return null;
        }
    }

    private record Vertex(Vector3 Position, Vector3 Normal, Vector2 Uv);
    private record Mesh(Vertex[] Vertices, int[] Indices);

    private static Mesh ReadMesh(UObject component)
    {
        var asset = component.GetOrDefault<FPackageIndex>("StaticMesh")?.Load<UStaticMesh>()
            ?? throw new InvalidDataException("Missing prologue light fixture mesh.");
        var mesh = new StaticMeshDto(asset, new ExportOptions()).LODs.First();
        var world = BarLayout.WorldTransform(component);
        if (!Matrix4x4.Invert(world, out var inverse)) throw new InvalidDataException("Invalid fixture transform.");
        var normalMatrix = Matrix4x4.Transpose(inverse);
        var vertices = mesh.Vertices.Select(v =>
        {
            var position = Port(Vector3.Transform(new Vector3(v.Position.X, v.Position.Y, v.Position.Z), world)) * 0.01f;
            var normal = Vector3.Normalize(Port(Vector3.TransformNormal(new Vector3(v.Normal.X, v.Normal.Y, v.Normal.Z), normalMatrix)));
            if (!float.IsFinite(position.LengthSquared()) || !float.IsFinite(normal.LengthSquared()))
                throw new InvalidDataException("Invalid fixture vertex.");
            return new Vertex(position, normal, new Vector2(v.Uv.U, v.Uv.V));
        }).ToArray();
        return new Mesh(vertices, mesh.Indices.Select(i => checked((int)i)).ToArray());
    }

    private static void WriteMesh(BinaryWriter writer, Mesh mesh)
    {
        if (mesh.Vertices.Length is < 3 or > 4096 || mesh.Indices.Length is < 3 or > 12288 || mesh.Indices.Length % 3 != 0 ||
            mesh.Indices.Any(index => index < 0 || index >= mesh.Vertices.Length))
            throw new InvalidDataException("Invalid prologue fixture mesh.");
        writer.Write(mesh.Vertices.Length);
        writer.Write(mesh.Indices.Length);
        foreach (var vertex in mesh.Vertices)
        {
            writer.Write(vertex.Position.X); writer.Write(vertex.Position.Y); writer.Write(vertex.Position.Z);
            writer.Write(vertex.Normal.X); writer.Write(vertex.Normal.Y); writer.Write(vertex.Normal.Z);
            writer.Write(vertex.Uv.X); writer.Write(vertex.Uv.Y);
        }
        foreach (int i in mesh.Indices) writer.Write((ushort)i);
    }

    private static Vector3 Port(Vector3 unreal) => new(unreal.X, unreal.Z, unreal.Y);
    private static float Number(JToken? value) => value?.Value<float>() ?? float.NaN;

    private static float SlopeSquared(UObject light, string name)
    {
        float angle = Number(BarLayout.Property(light, name));
        if (!(angle is > 0 and < 45)) throw new InvalidDataException("Unsupported prologue spotlight angle.");
        float slope = MathF.Tan(angle * (MathF.PI / 180));
        return slope * slope;
    }

    private static JToken Parameter(UObject material, string property, string name)
    {
        var values = BarLayout.Property(material, property) as JArray
            ?? throw new InvalidDataException("Missing spotlight material parameters.");
        return values.Single(value => name == value["ParameterInfo"]?["Name"]?.Value<string>())["ParameterValue"]
            ?? throw new InvalidDataException("Missing spotlight material parameter value.");
    }

    private static void Validate(float[] values)
    {
        if (values.Length != ParameterCount || values.Any(value => !float.IsFinite(value)) ||
            values[..3].Any(value => MathF.Abs(value) > 20) ||
            values[3..6].Any(value => value is < 0 or > 1) ||
            values[6] <= 0 || values[7] <= values[6] || values[7] >= 1 ||
            values[8] is <= 0 or > 1000000 || values[10] <= values[9] ||
            values[11] is <= 0 or > 1 || values[12..].Any(value => value is <= 0 or > 128))
            throw new InvalidDataException("Invalid prologue spotlight parameters.");
    }

    public static void Verify(Stream pak, PakIndex index)
    {
        var entry = index.Entries.SingleOrDefault(asset => asset.Kind == AssetKind.PrologueSpotlight);
        if (entry is null) return;
        if (entry.Id != 0 || entry.Param0 != 0 || entry.Param1 != 0 || entry.Size < 296)
            throw new InvalidDataException("Invalid prologue spotlight entry.");
        pak.Position = checked((long)entry.Offset);
        long end = checked((long)(entry.Offset + entry.Size));
        using var reader = new BinaryReader(pak, System.Text.Encoding.UTF8, leaveOpen: true);
        if (!reader.ReadBytes(4).AsSpan().SequenceEqual("BSP1"u8))
            throw new InvalidDataException("Invalid prologue spotlight header.");
        Validate(Enumerable.Range(0, ParameterCount).Select(_ => reader.ReadSingle()).ToArray());
        for (int mesh = 0; mesh < 2; ++mesh)
        {
            int vertices = reader.ReadInt32(), indices = reader.ReadInt32();
            if (vertices is < 3 or > 4096 || indices is < 3 or > 12288 || indices % 3 != 0 ||
                pak.Position + vertices * 32L + indices * 2L > end)
                throw new InvalidDataException("Invalid prologue light mesh sizes.");
            for (int i = 0; i < vertices * 8; ++i)
                if (!float.IsFinite(reader.ReadSingle())) throw new InvalidDataException("Invalid fixture vertex value.");
            for (int i = 0; i < indices; ++i)
                if (reader.ReadUInt16() >= vertices) throw new InvalidDataException("Invalid fixture vertex index.");
        }
        if (pak.Position != end) throw new InvalidDataException("Unexpected prologue spotlight payload.");
    }
}

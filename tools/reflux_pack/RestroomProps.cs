using System.Numerics;
using CUE4Parse.FileProvider;
using CUE4Parse.UE4.Assets.Exports.StaticMesh;
using CUE4Parse_Conversion.Meshes;

namespace RefluxPack;

internal static class RestroomProps
{
    private const string MeshRoot = "PUKEY_GODDESS_SHOT_TRICK/Content/Bacchus/Art/Enviroment";
    private static readonly (uint Id, string Name)[] Props =
    [
        (12, "Prop/Mesh/SM_Toilet01"),
        (13, "Prop/Mesh/SM_Candle01"),
        (14, "Prop/Mesh/SM_Mirror01"),
        (15, "Prop/Mesh/SM_Door02"),
        (16, "Prop/Mesh/SM_Picture02"),
        (17, "Fab_Asset/Bone/Bone_1"),
        (18, "Fab_Asset/Bone/Bone_14"),
        (19, "Prop/Mesh/SM_Sink01")
    ];

    public static List<PackAsset> Import(DefaultFileProvider provider, string work)
    {
        var assets = new List<PackAsset>(Props.Length);
        foreach (var (id, name) in Props)
        {
            try
            {
                assets.Add(ImportProp(provider, work, id, name));
            }
            catch (Exception ex)
            {
                Console.Error.WriteLine($"Warning: Original restroom prop {name}: {ex.GetBaseException().Message}");
            }
        }
        return assets;
    }

    private static PackAsset ImportProp(DefaultFileProvider provider, string work, uint id, string name)
    {
        var mesh = provider.LoadPackage($"{MeshRoot}/{name}.uasset").GetExports().OfType<UStaticMesh>().Single();
        if (!mesh.TryConvert(out var converted) || converted.LODs.Count == 0)
            throw new InvalidDataException($"No render geometry for {name}.");
        var lod = converted.LODs[0];
        if (lod.Vertices.Length is 0 or > 65536 || lod.Indices.Length == 0 ||
            lod.Indices.Length % 3 != 0 || lod.Indices.Any(index => index >= lod.Vertices.Length))
            throw new InvalidDataException($"Invalid vertex or index buffer for {name}.");

        var min = new Vector3(float.PositiveInfinity);
        var max = new Vector3(float.NegativeInfinity);
        foreach (var vertex in lod.Vertices)
        {
            var position = ToMetres(vertex.Position.X, vertex.Position.Y, vertex.Position.Z);
            if (!float.IsFinite(position.X) || !float.IsFinite(position.Y) || !float.IsFinite(position.Z))
                throw new InvalidDataException($"Non-finite vertex position for {name}.");
            min = Vector3.Min(min, position);
            max = Vector3.Max(max, position);
        }
        var size = max - min;
        var origin = new Vector3(min.X + size.X * 0.5f, min.Y, min.Z + size.Z * 0.5f);

        string meshName = Path.GetFileName(name) + ".mesh";
        string meshPath = Path.Combine(work, meshName);
        using (var output = new BinaryWriter(File.Create(meshPath)))
        {
            output.Write((uint)lod.Vertices.Length);
            output.Write((uint)lod.Indices.Length);
            foreach (var vertex in lod.Vertices)
            {
                var position = ToMetres(vertex.Position.X, vertex.Position.Y, vertex.Position.Z) - origin;
                output.Write(position.X);
                output.Write(position.Y);
                output.Write(position.Z);
                output.Write(vertex.Normal.X);
                output.Write(vertex.Normal.Z);
                output.Write(-vertex.Normal.Y);
                output.Write(vertex.Uv.U);
                output.Write(vertex.Uv.V);
                output.Write(vertex.Uv.U);
                output.Write(vertex.Uv.V);
            }
            foreach (uint index in lod.Indices)
                output.Write((ushort)index);
        }

        Console.WriteLine(FormattableString.Invariant(
            $"Imported restroom prop {name} ({size.X:F3} x {size.Y:F3} x {size.Z:F3} m)."));
        return new PackAsset(AssetKind.Mesh3D, id, meshName,
            (uint)lod.Vertices.Length, (uint)lod.Indices.Length, meshPath);
    }

    // Convert Unreal centimetres and Z-up axes to the port's metre, Y-up axes.
    private static Vector3 ToMetres(float x, float y, float z) => new(x * 0.01f, z * 0.01f, -y * 0.01f);
}

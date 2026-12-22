using CUE4Parse.FileProvider;
using CUE4Parse.UE4.Assets.Exports;
using CUE4Parse.UE4.Assets.Exports.StaticMesh;
using CUE4Parse.UE4.Assets.Exports.Texture;
using CUE4Parse_Conversion.Meshes;
using CUE4Parse_Conversion.Options;
using CUE4Parse_Conversion.Textures;

namespace RefluxPack;

internal static class BarProps
{
    private const string PropRoot = "PUKEY_GODDESS_SHOT_TRICK/Content/Bacchus/Art/Enviroment/Prop";
    private const uint MeshStart = 8;
    private const uint TextureStart = 16;

    // Placements use the native bar's floor plan, in metres.
    private static readonly (string Name, float X, float Y, float Z)[] Placements =
    [
        ("Table01", 0f, 0f, -2.65f),
        ("Counterchair01", 0.8f, 0f, -1.35f),
        ("Shelf01", 0f, 0.27f, -3.88f)
    ];

    public static List<PackAsset> Import(DefaultFileProvider provider, string work)
    {
        var assets = new List<PackAsset>(Placements.Length * 2);
        for (uint slot = 0; slot < Placements.Length; ++slot)
        {
            try
            {
                var (mesh, texture) = ImportProp(provider, work, slot);
                assets.Add(mesh);
                assets.Add(texture);
            }
            catch (Exception ex)
            {
                Console.Error.WriteLine($"Warning: Original bar prop {Placements[slot].Name}: {ex.GetBaseException().Message}");
            }
        }
        return assets;
    }

    private static (PackAsset Mesh, PackAsset Texture) ImportProp(DefaultFileProvider provider, string work, uint slot)
    {
        var placement = Placements[slot];
        var mesh = Load<UStaticMesh>(provider, $"Mesh/SM_{placement.Name}");
        if (!mesh.TryConvert(out var converted) || converted.LODs.Count == 0)
            throw new InvalidDataException($"No render geometry for {mesh.Name}.");
        var lod = converted.LODs[0];
        if (lod.Vertices.Length is 0 or > 65536 || lod.Indices.Length == 0 ||
            lod.Indices.Length % 3 != 0 || lod.Indices.Any(index => index >= lod.Vertices.Length))
            throw new InvalidDataException($"Invalid vertex or index buffer for {mesh.Name}.");

        string meshName = $"SM_{placement.Name}.mesh";
        string meshPath = Path.Combine(work, meshName);
        using (var output = new BinaryWriter(File.Create(meshPath)))
        {
            output.Write((uint)lod.Vertices.Length);
            output.Write((uint)lod.Indices.Length);
            foreach (var vertex in lod.Vertices)
            {
                // Convert Unreal centimetres and Z-up axes to the port's metre, Y-up axes.
                output.Write(placement.X + vertex.Position.X * 0.01f);
                output.Write(placement.Y + vertex.Position.Z * 0.01f);
                output.Write(placement.Z - vertex.Position.Y * 0.01f);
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
        var texture = Load<UTexture2D>(provider, $"Texture/T_{placement.Name}_C");
        var decoded = TextureDecoder.Decode(texture, new ExportOptions(), CancellationToken.None);
        if (decoded == null || decoded.PixelFormat != EPixelFormat.PF_R8G8B8A8 ||
            decoded.Width <= 0 || decoded.Height <= 0 ||
            decoded.Data.LongLength != 4L * decoded.Width * decoded.Height)
            throw new InvalidDataException($"Unable to decode the base color for {mesh.Name}.");

        var (width, height, rgba) = (decoded.Width, decoded.Height, decoded.Data);
        while (width > 512 || height > 512)
            rgba = UeExtractor.HalfTexture(rgba, ref width, ref height);
        string textureName = $"T_{placement.Name}_C.etc2";
        string texturePath = Path.Combine(work, textureName);
        File.WriteAllBytes(texturePath, Etc2Encoder.Encode(rgba, width, height));
        return (
            new PackAsset(AssetKind.Mesh3D, MeshStart + slot, meshName,
                (uint)lod.Vertices.Length, (uint)lod.Indices.Length, meshPath),
            new PackAsset(AssetKind.Etc2Texture, TextureStart + slot, textureName,
                (uint)width, (uint)height, texturePath));
    }

    private static T Load<T>(DefaultFileProvider provider, string path) where T : UObject =>
        provider.LoadPackage($"{PropRoot}/{path}.uasset").GetExports().OfType<T>().Single();
}

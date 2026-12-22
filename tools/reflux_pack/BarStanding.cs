using System.Numerics;
using CUE4Parse.FileProvider;
using CUE4Parse.UE4.Assets.Exports;
using CUE4Parse.UE4.Assets.Exports.StaticMesh;
using CUE4Parse.UE4.Assets.Exports.Texture;
using CUE4Parse.UE4.Objects.UObject;
using CUE4Parse_Conversion.Dto;
using CUE4Parse_Conversion.Options;
using CUE4Parse_Conversion.Textures;
using Newtonsoft.Json.Linq;

namespace RefluxPack;

internal static class BarStanding
{
    private const string ContentRoot = "PUKEY_GODDESS_SHOT_TRICK/Content";
    private const int TextureLimit = 1536;

    public static PackAsset? Import(DefaultFileProvider provider, string work)
    {
        try
        {
            return ImportPose(provider, work);
        }
        catch (Exception ex) when (ex is IOException or InvalidOperationException or ArgumentException or OverflowException)
        {
            Console.Error.WriteLine($"Warning: Original standing pose: {ex.GetBaseException().Message}");
            return null;
        }
    }

    private static PackAsset? ImportPose(DefaultFileProvider provider, string work)
    {
        var file = provider.Files.Values.SingleOrDefault(f =>
            f.Path.EndsWith("/Maps/Sandbox/MainGame/LV_Sandbox_SearchMode_Fam.umap", StringComparison.Ordinal));
        if (file is null)
            return null;
        var level = provider.LoadPackage(file);
        var actor = level.GetExports().Single(o => o.ExportType == "BP_LookPlayerCamera_C");
        var component = actor.GetOrDefault<FPackageIndex>("Plane")?.Load<UObject>();
        if (component is null)
            return null;
        var materials = component.GetOrDefault<FPackageIndex[]>("OverrideMaterials");
        var material = materials?.FirstOrDefault(index => index is { IsNull: false })?.Load<UObject>();
        if (material is null)
            return null;
        string? textureRef = BarLayout.Property(material, "TextureParameterValues")?
            .FirstOrDefault(p => p["ParameterInfo"]?["Name"]?.Value<string>() == "Texture")?
            ["ParameterValue"]?["ObjectPath"]?.Value<string>();
        if (textureRef is null || !textureRef.StartsWith("/Game/", StringComparison.Ordinal) ||
            textureRef.LastIndexOf('.') <= 6)
            return null;

        var meshRef = component.GetOrDefault<FPackageIndex>("StaticMesh");
        if (meshRef is null || meshRef.IsNull)
        {
            var template = provider.LoadPackage($"{ContentRoot}/Bacchus/Gameplay/Prop/BP_LookPlayerCamera.uasset")
                .GetExports().Single(o => o.Name == "Plane_GEN_VARIABLE");
            meshRef = template.GetOrDefault<FPackageIndex>("StaticMesh");
        }
        var mesh = meshRef?.Load<UStaticMesh>();
        if (mesh is null)
            return null;
        var geometry = new StaticMeshDto(mesh, new ExportOptions());
        var lod = geometry.LODs.FirstOrDefault();
        if (lod is null || lod.Vertices.Length == 0)
            return null;

        var world = BarLayout.WorldTransform(component);
        var center = world.Translation * 0.01f;
        float halfWidth = 0.005f * Vector3.TransformNormal(Vector3.UnitX, world).Length() *
            (lod.Vertices.Max(v => v.Position.X) - lod.Vertices.Min(v => v.Position.X));
        float halfHeight = 0.005f * Vector3.TransformNormal(Vector3.UnitY, world).Length() *
            (lod.Vertices.Max(v => v.Position.Y) - lod.Vertices.Min(v => v.Position.Y));
        var parent = material.GetOrDefault<FPackageIndex>("Parent")?.Load<UObject>();
        float alpha = parent is null ? 1f / 3f : BarLayout.Property(parent, "OpacityMaskClipValue")?.Value<float>() ?? 1f / 3f;
        if (!float.IsFinite(center.LengthSquared()) || (MathF.Abs(center.X) > 16 || MathF.Abs(center.Y) > 16 || MathF.Abs(center.Z) > 16) ||
            !(halfWidth is > 0 and <= 3) || !(halfHeight is > 0 and <= 5) || !(alpha is > 0 and < 1))
            return null;

        string path = $"{ContentRoot}/{textureRef[6..textureRef.LastIndexOf('.')]}.uasset";
        var texture = provider.LoadPackage(path).GetExports().OfType<UTexture2D>().Single();
        var decoded = TextureDecoder.Decode(texture, new ExportOptions(), CancellationToken.None);
        if (decoded is null || decoded.PixelFormat != EPixelFormat.PF_R8G8B8A8 ||
            decoded.Width <= 0 || decoded.Height <= 0 || decoded.Data.LongLength != 4L * decoded.Width * decoded.Height)
            return null;
        var (width, height, rgba) = (decoded.Width, decoded.Height, decoded.Data);
        while (width > TextureLimit || height > TextureLimit)
            rgba = UeExtractor.HalfTexture(rgba, ref width, ref height);

        string outputPath = Path.Combine(work, "bar_standing.bst");
        using var output = new BinaryWriter(File.Create(outputPath));
        output.Write("BST1"u8);
        output.Write(center.X);
        output.Write(center.Z);
        output.Write(center.Y);
        output.Write(halfWidth);
        output.Write(halfHeight);
        output.Write(alpha);
        output.Write(Etc2Encoder.Encode(rgba, width, height));
        Console.WriteLine($"Imported standing pose {texture.Name} at ({center.X:F2}, {center.Z:F2}, {center.Y:F2}), " +
            $"{2 * halfWidth:F3} × {2 * halfHeight:F3} m and {width}×{height} pixels.");
        return new PackAsset(AssetKind.BarStanding, 0, "bar_standing.bst", (uint)width, (uint)height, outputPath);
    }
}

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

internal static class PrologueWalk
{
    private const string Root = "PUKEY_GODDESS_SHOT_TRICK/Content/Bacchus";
    private const string Event = Root + "/EventScript/Event/EVENT_000";
    private const int Columns = 7, Rows = 4;
    private const int HeaderBytes = 104;

    public static PackAsset? Import(DefaultFileProvider provider, string work, JObject? spawn, int row)
    {
        if (spawn is null || row is < 1 or > 120) return null;
        try
        {
            return Read(provider, work, spawn, (byte)row);
        }
        catch (Exception ex) when (OriginalAudio.ReadFailure(ex) || ex is ArgumentException or
                                   OverflowException or InvalidOperationException)
        {
            Console.Error.WriteLine($"Warning: Original prologue walk: {ex.GetBaseException().Message.Split('\n', 2)[0]}");
            return null;
        }
    }

    private static PackAsset Read(DefaultFileProvider provider, string work, JObject spawn, byte row)
    {
        UObject[] Scene(string layer) => provider.LoadPackage(
            $"{Root}/Maps/Sandbox/MainGame/LV_Sandbox_{layer}.umap").GetExports().ToArray();
        var warp = Scene("MainGame_GamePlay").Single(obj =>
            BarLayout.Property(obj, "Tags") is JArray tags && tags.Values<string>().Contains("OP_EnterBar"));
        var entry = BarLayout.WorldTransform(Component(warp, "RootComponent"));
        var start = ToPort(entry.Translation) * 0.01f;
        var forward = Vector3.Normalize(ToPort(Vector3.TransformNormal(Vector3.UnitX, entry)));
        float yaw = MathF.Atan2(-forward.X, -forward.Z);
        float pitch = MathF.Asin(Math.Clamp(forward.Y, -1, 1));

        var volume = Scene("SearchMode_Fam").Single(obj => obj.ExportType == "BP_SendEventVolume_C");
        var key = provider.LoadPackage($"{Root}/Gameplay/Volume/BP_SendEventVolume.uasset")
            .GetExports().Single(obj => obj.Name == "Box_GEN_VARIABLE");
        var trigger = Bounds(Component(volume, "Box"), key);

        var wall = Scene("MainGame_Light_Event000").Single(obj => obj.ExportType == "BP_Event000_PassageBlock_C");
        var wallDefault = provider.LoadPackage($"{Event}/BP_Event000_PassageBlock.uasset")
            .GetExports().Single(obj => obj.Name == "Blocker_GEN_VARIABLE");
        var blocker = Bounds(Component(wall, "Blocker"), wallDefault);

        var wave = provider.LoadPackage($"{Event}/BP_Event000_FamWave.uasset").GetExports().ToArray();
        var defaults = wave.Single(obj => obj.Name == "Default__BP_Event000_FamWave_C");
        float duration = defaults.GetOrDefault<float>("InitialLifeSpan");
        if (!(duration is > 0 and <= 6))
            throw new InvalidDataException("Invalid wave actor lifespan.");
        var plane = wave.Single(obj => obj.Name == "Plane_GEN_VARIABLE");
        var mesh = Component<UStaticMesh>(plane, "StaticMesh");
        var vertices = new StaticMeshDto(mesh, new ExportOptions()).LODs.First().Vertices;
        var first = vertices.MinBy(v => MathF.Abs(v.Uv.U) + MathF.Abs(v.Uv.V));
        var right = vertices.MinBy(v => MathF.Abs(v.Uv.U - 1) + MathF.Abs(v.Uv.V));
        var bottom = vertices.MinBy(v => MathF.Abs(v.Uv.U) + MathF.Abs(v.Uv.V - 1));
        var corner = new Vector3(first.Position.X, first.Position.Y, first.Position.Z);
        var rightPos = new Vector3(right.Position.X, right.Position.Y, right.Position.Z);
        var bottomPos = new Vector3(bottom.Position.X, bottom.Position.Y, bottom.Position.Z);
        var position = XYZ(spawn["Location"]);
        float angle = (spawn["Rotation"]?["Yaw"]?.Value<float>() ?? 0) * (MathF.PI / 180);
        var placement = BarLayout.WorldTransform(plane) * Matrix4x4.CreateRotationZ(angle) *
            Matrix4x4.CreateTranslation(position);
        var across = (rightPos - corner) * 0.5f;
        var upwards = (corner - bottomPos) * 0.5f;
        var center = ToPort(Vector3.Transform(corner + across - upwards, placement)) * 0.01f;
        var worldRight = ToPort(Vector3.TransformNormal(across, placement)) * 0.01f;
        var worldUp = ToPort(Vector3.TransformNormal(upwards, placement)) * 0.01f;

        var material = provider.LoadPackage($"{Event}/M_Event000_FamWave.uasset")
            .GetExports().Single(obj => obj.Name == "M_Event000_FamWave");
        float alpha = BarLayout.Property(material, "OpacityMaskClipValue")?.Value<float>() ?? 1f / 3f;
        var texture = provider.LoadPackage($"{Event}/T_EVENT_000_060_Wave.uasset").GetExports()
            .OfType<UTexture2D>().Single();
        var decoded = TextureDecoder.Decode(texture, new ExportOptions(), CancellationToken.None);
        if (decoded is null || decoded.PixelFormat != EPixelFormat.PF_R8G8B8A8 ||
            decoded.Width % Columns != 0 || decoded.Height % Rows != 0 ||
            decoded.Width / Columns != decoded.Height / Rows || decoded.Data.LongLength != 4L * decoded.Width * decoded.Height ||
            !(alpha is > 0 and < 1))
            throw new InvalidDataException("Invalid installed wave atlas.");
        var (width, height, rgba) = (decoded.Width, decoded.Height, decoded.Data);
        while (width / Columns > 256)
            rgba = UeExtractor.HalfTexture(rgba, ref width, ref height);

        string path = Path.Combine(work, "prologue-walk.bin");
        using var output = new BinaryWriter(File.Create(path));
        output.Write("PWL1"u8);
        WriteVector(output, start);
        output.Write(yaw);
        output.Write(pitch);
        foreach (float coordinate in trigger.Concat(blocker)) output.Write(coordinate);
        WriteVector(output, center);
        WriteVector(output, worldRight);
        WriteVector(output, worldUp);
        output.Write((byte)Columns);
        output.Write((byte)Rows);
        output.Write((byte)(Columns * Rows));
        output.Write(row);
        output.Write((ushort)Math.Round(duration * 60));
        output.Write((ushort)0);
        output.Write(alpha);
        if (output.BaseStream.Position != HeaderBytes)
            throw new InvalidOperationException("Prologue movement header size changed.");
        output.Write(Etc2Encoder.Encode(rgba, width, height));
        Console.WriteLine(FormattableString.Invariant(
            $"Imported prologue entrance ({start.X:F2}, {start.Z:F2}), overlap volume and {Columns * Rows}-frame wave ({duration:F1} s)."));
        return new PackAsset(AssetKind.PrologueWalk, 0, "prologue-walk.bin", (uint)width, (uint)height, path);
    }

    public static void Verify(Stream pak, PakIndex index)
    {
        var entry = index.Entries.SingleOrDefault(item => item.Kind == AssetKind.PrologueWalk);
        if (entry is null) return;
        var story = index.Entries.SingleOrDefault(item => item.Kind == AssetKind.Prologue);
        uint width = entry.Param0, height = entry.Param1;
        if (entry.Id != 0 || story is null || width is < 1 or > 3584 || height is < 1 or > 2048 ||
            entry.Size != HeaderBytes + 16 * ((width + 3) / 4) * ((height + 3) / 4))
            throw new InvalidDataException("Invalid prologue movement data.");
        pak.Position = checked((long)story.Offset + 5);
        int firstEnd = pak.ReadByte();
        pak.Position = checked((long)entry.Offset);
        using var reader = new BinaryReader(pak, System.Text.Encoding.UTF8, leaveOpen: true);
        if (!reader.ReadBytes(4).AsSpan().SequenceEqual("PWL1"u8))
            throw new InvalidDataException("Invalid prologue movement header.");
        for (int i = 0; i < 22; ++i)
            if (reader.ReadSingle() is not (>= -20 and <= 20))
                throw new InvalidDataException("Invalid prologue movement coordinate.");
        int columns = reader.ReadByte(), rows = reader.ReadByte(), frames = reader.ReadByte(), firstWave = reader.ReadByte();
        int ticks = reader.ReadUInt16(), reserved = reader.ReadUInt16();
        float alpha = reader.ReadSingle();
        if (columns != Columns || rows != Rows || frames != rows * columns || firstWave < 1 || firstWave > firstEnd ||
            ticks is < 1 or > 360 || reserved != 0 || !(alpha is > 0 and < 1) ||
            width % columns != 0 || height % rows != 0)
            throw new InvalidDataException("Invalid prologue wave sequence.");
    }

    private static UObject Component(UObject actor, string field) => Component<UObject>(actor, field);

    private static T Component<T>(UObject actor, string field) where T : UObject =>
        actor.GetOrDefault<FPackageIndex>(field)?.Load<T>()
            ?? throw new InvalidDataException($"Missing original {field} component.");

    private static float[] Bounds(UObject box, UObject defaults)
    {
        var extent = XYZ(BarLayout.Property(box, "BoxExtent") ?? BarLayout.Property(defaults, "BoxExtent"));
        var transform = BarLayout.WorldTransform(box);
        Vector3 x = Vector3.Abs(ToPort(Vector3.TransformNormal(new Vector3(extent.X, 0, 0), transform))) * 0.01f;
        Vector3 z = Vector3.Abs(ToPort(Vector3.TransformNormal(new Vector3(0, extent.Y, 0), transform))) * 0.01f;
        Vector3 center = ToPort(transform.Translation) * 0.01f;
        return [center.X - x.X - z.X, center.X + x.X + z.X,
                center.Z - x.Z - z.Z, center.Z + x.Z + z.Z];
    }

    private static Vector3 XYZ(JToken? value) =>
        new(value?["X"]?.Value<float>() ?? 0, value?["Y"]?.Value<float>() ?? 0, value?["Z"]?.Value<float>() ?? 0);
    private static Vector3 ToPort(Vector3 xyz) => new(xyz.X, xyz.Z, xyz.Y);
    private static void WriteVector(BinaryWriter output, Vector3 value)
    {
        output.Write(value.X);
        output.Write(value.Y);
        output.Write(value.Z);
    }
}

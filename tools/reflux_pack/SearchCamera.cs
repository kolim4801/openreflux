using System.Buffers.Binary;
using CUE4Parse.FileProvider;
using CUE4Parse.UE4.Assets;
using CUE4Parse.UE4.Assets.Exports;
using CUE4Parse.UE4.Assets.Objects.Properties;
using CUE4Parse.UE4.Objects.StructUtils;
using Newtonsoft.Json.Linq;

namespace RefluxPack;

internal record SearchCamera(float WalkSpeed, float EyeHeight, float FieldOfView)
{
    private const string Root = "PUKEY_GODDESS_SHOT_TRICK/Content/Bacchus/Gameplay";

    public static SearchCamera? Read(DefaultFileProvider provider)
    {
        try
        {
            var player = provider.LoadPackage($"{Root}/Search/Player/BP_Player_Search.uasset").GetExports().ToArray();
            float capsule = player.Single(o => o.ExportType == "CapsuleComponent").GetOrDefault<float>("CapsuleHalfHeight");
            var camera = player.Single(o => o.ExportType == "GameplayCameraComponent");
            float componentHeight = Property(camera, "RelativeLocation")?["Z"]?.Value<float>() ?? 0;
            var rig = provider.LoadPackage($"{Root}/Camera/CR_FirstPerson_Search.uasset").GetExports().ToArray();
            var variables = provider.LoadPackage($"{Root}/Camera/Variable/CSV_PlayerCamera_Search.uasset").GetExports().ToArray();
            var lens = rig.Single(o => o.ExportType == "FieldOfViewCameraNode");
            var boom = rig.Single(o => o.ExportType == "BoomArmCameraNode");
            float fov = ResolveVariable(variables, lens, "FieldOfView")?.Value<float>() ?? 0;
            float offset = ResolveVariable(variables, boom, "BoomOffset")?["Z"]?.Value<float>() ?? 0;
            float eye = (capsule + componentHeight + offset) * 0.01f;
            float speed = WalkSpeedFromBag(provider);
            if (!(capsule > 0) || !(componentHeight > 0) || !(eye is >= 0.9f and <= 2.5f) ||
                !(fov is >= 35 and <= 120) || !(speed is >= 0.2f and <= 6.0f))
                return null;
            return new SearchCamera(speed, eye, fov);
        }
        catch (Exception ex) when (ex is IOException or InvalidOperationException or ArgumentException or OverflowException)
        {
            Console.Error.WriteLine($"Warning: Original search camera: {ex.GetBaseException().Message}");
            return null;
        }
    }

    internal static JToken? ResolveVariable(UObject[] variables, UObject node, string parameter)
    {
        string? reference = Property(node, parameter)?["Variable"]?["ObjectName"]?.Value<string>();
        var name = reference?.Split('\'') is [_, var objectName, _] ? objectName[(objectName.LastIndexOf(':') + 1)..] : null;
        var variable = variables.FirstOrDefault(o => o.Name == name);
        return (variable is not null ? Property(variable, "DefaultValue") : null)
            ?? Property(node, parameter)?["Value"];
    }

    private static JToken? Property(UObject obj, string name)
    {
        var property = obj.Properties.FirstOrDefault(p => p.Name.Text == name);
        return property is null ? null : JObject.FromObject(property)["Tag"];
    }

    private static float WalkSpeedFromBag(DefaultFileProvider provider)
    {
        var file = provider.Files.Values.Single(f =>
            f.Path.Equals($"{Root}/Search/Player/Data_PlayerSearch.uasset", StringComparison.OrdinalIgnoreCase));
        if (provider.LoadPackage(file) is not IoPackage package || package.ExportMap.Length != 1)
            return 0;
        var obj = package.ExportsLazy[0].Value;
        var property = obj.Properties.SingleOrDefault(p => p.Name.Text == "PropertyBag");
        if (property?.Tag is not StructProperty { Value.StructType: FInstancedPropertyBag bag } ||
            bag.SerialSize != 10 ||
            bag.PropertyDescs.Select(d => d.Name.Text).ToArray() is not ["MoveSpeed", "CameraRotationSpeedRate"] ||
            bag.PropertyDescs.Any(d => d.ValueType.ToString() != "Float"))
            return 0;

        // CUE4Parse exposes the descriptors and skips the ten-byte value block.
        // In this cooked export the block sits before the zero object-GUID flag.
        var export = package.ExportMap[0];
        int end = checked(package.Summary.TotalHeaderSize + (int)(export.CookedSerialOffset + export.CookedSerialSize));
        var bytes = provider.SaveAsset(file);
        int start = end - 4 - bag.SerialSize;
        if (start < 4 || end > bytes.Length || BinaryPrimitives.ReadInt32LittleEndian(bytes.AsSpan(start - 4)) != bag.SerialSize ||
            BinaryPrimitives.ReadUInt16LittleEndian(bytes.AsSpan(start)) != 0x0500 ||
            BinaryPrimitives.ReadUInt32LittleEndian(bytes.AsSpan(end - 4)) != 0)
            return 0;
        return BinaryPrimitives.ReadSingleLittleEndian(bytes.AsSpan(start + 2)) * 0.01f;
    }
}

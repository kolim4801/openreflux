using System.Numerics;
using CUE4Parse.FileProvider;
using CUE4Parse.UE4.Objects.UObject;
using Newtonsoft.Json.Linq;

namespace RefluxPack;

internal static class DuelView
{
    private const string Root = "PUKEY_GODDESS_SHOT_TRICK/Content/Bacchus";
    private const string Map = Root + "/Maps/Sandbox/MainGame/LV_Sandbox_MainGame_";
    private const string Camera = Root + "/Gameplay/Camera";
    internal const int SpotLimit = 12;
    private const int HeaderSize = 64, SpotSize = 48;

    internal static PackAsset? Import(DefaultFileProvider provider, string work)
    {
        try
        {
            var gameplay = provider.LoadPackage(Map + "GamePlay.umap").GetExports().ToArray();
            var pawn = gameplay.Single(obj => obj.ExportType == "BP_Drinker_Player_C");
            var root = pawn.GetOrDefault<FPackageIndex>("RootComponent")?.Load<CUE4Parse.UE4.Assets.Exports.UObject>()
                ?? throw new InvalidDataException("Missing the installed duelist placement.");
            var placement = BarLayout.WorldTransform(root);
            var rig = provider.LoadPackage(Camera + "/CR_FirstPerson_MainGame.uasset").GetExports().ToArray();
            var vars = provider.LoadPackage(Camera + "/Variable/CSV_PlayerCamera_MainGame.uasset").GetExports().ToArray();
            var lens = rig.Single(obj => obj.ExportType == "FieldOfViewCameraNode");
            float fov = SearchCamera.ResolveVariable(vars,lens,"FieldOfView")?.Value<float>() ?? 0;
            var worldOffset = rig.Where(obj => obj.ExportType == "OffsetCameraNode" &&
                (string?)BarLayout.Property(obj,"OffsetSpace") == "ECameraNodeSpace::World")
                .Select(obj => BarLayout.Property(obj,"TranslationOffset")?["Value"])
                .Single(value => value != null);
            var translation = worldOffset is null ? Vector3.Zero
                : new Vector3(worldOffset["X"]?.Value<float>() ?? 0, worldOffset["Y"]?.Value<float>() ?? 0,
                              worldOffset["Z"]?.Value<float>() ?? 0);
            var eye = placement.Translation + translation;
            var forward = Vector3.Normalize(Vector3.TransformNormal(Vector3.UnitX,placement));
            float yaw = MathF.Atan2(-forward.X,-forward.Y);
            float pitch = MathF.Asin(Math.Clamp(forward.Z,-1,1));
            if (!(fov is >= 35 and <= 120) || !float.IsFinite(yaw) ||
                !float.IsFinite(pitch) || !(eye.Z is > 60 and < 350) ||
                !float.IsFinite(eye.X) || !float.IsFinite(eye.Y))
                throw new InvalidDataException("Invalid installed duelist camera.");

            var objects = provider.LoadPackage(Map + "Light_MainGame.umap").GetExports().ToArray();
            var lighting = BarLighting.Read(objects,"duel")
                ?? throw new InvalidDataException("Missing the installed duel light rig.");
            if (lighting.SpotCount > SpotLimit) throw new InvalidDataException("Too many duel spotlights.");

            string path = Path.Combine(work,"duel-view.bin");
            using var output = new BinaryWriter(File.Create(path));
            output.Write("DTV1"u8);
            output.Write((uint)lighting.SpotCount);
            output.Write(eye.X * 0.01f);
            output.Write(eye.Z * 0.01f);
            output.Write(eye.Y * 0.01f);
            output.Write(yaw);
            output.Write(pitch);
            output.Write(fov);
            lighting.WriteRig(output);
            Console.WriteLine($"Imported the installed duelist placement and {fov:G}-degree lens.");
            return new PackAsset(AssetKind.DuelView,0,"duel-view.bin",0,0,path);
        }
        catch (Exception ex) when (OriginalAudio.ReadFailure(ex) || ex is ArgumentException or OverflowException)
        {
            Console.Error.WriteLine($"Warning: Duel camera and lighting: {ex.GetBaseException().Message.Split('\n',2)[0]}");
            return null;
        }
    }

    internal static void Verify(Stream pak, PakIndex index)
    {
        var entry = index.Entries.SingleOrDefault(asset => asset.Kind == AssetKind.DuelView);
        if (entry is null) return;
        if (entry.Id != 0 || entry.Param0 != 0 || entry.Param1 != 0 || entry.Size < HeaderSize ||
            !index.Entries.Any(asset => asset.Kind == AssetKind.BarLayout && asset.Id == 0))
            throw new InvalidDataException("Invalid duel view entry.");
        pak.Position = checked((long)entry.Offset);
        using var input = new BinaryReader(pak,System.Text.Encoding.UTF8,leaveOpen:true);
        if (!input.ReadBytes(4).AsSpan().SequenceEqual("DTV1"u8))
            throw new InvalidDataException("Invalid duel view header.");
        uint count = input.ReadUInt32();
        if (count is < 1 or > SpotLimit || entry.Size != HeaderSize + count * SpotSize)
            throw new InvalidDataException("Invalid duel view light count.");
        for (int i = 0; i < (HeaderSize - 8 + count * SpotSize) / 4; ++i)
        {
            float value = input.ReadSingle();
            if (!float.IsFinite(value) || (i == 5 && value is < 35 or > 120))
                throw new InvalidDataException("Invalid duel view values.");
        }
    }
}

using System.Numerics;
using CUE4Parse.FileProvider;
using CUE4Parse.UE4.Assets.Exports;
using CUE4Parse.UE4.Assets.Exports.Texture;
using CUE4Parse.UE4.Objects.UObject;
using CUE4Parse_Conversion.Options;
using CUE4Parse_Conversion.Textures;
using Newtonsoft.Json.Linq;

namespace RefluxPack;

internal static class BarRabbits
{
    private const string Root = "PUKEY_GODDESS_SHOT_TRICK/Content/Bacchus";
    private const int Side = 256, Count = 8, Header = 8 + (2 + Count) * 24;
    private static readonly string[] Points = [
        "RabbitBarTable", "RabbitBox", "RabbitFamRoomSide", "RabbitUnderFamTable",
        "RabbitTreasureBox", "RabbitToilet", "RabbitFamRoomChair", "RabbitArmorStool"
    ];

    internal static PackAsset? Import(DefaultFileProvider provider, string work)
    {
        try
        {
            var template = provider.LoadPackage($"{Root}/Gameplay/Search/Rabbit/BP_InteractObject_Rabbit.uasset")
                .GetExports().Single(o => o.Name == "Default__BP_InteractObject_Rabbit_C");
            var actors = provider.LoadPackage($"{Root}/Maps/Sandbox/MainGame/LV_Sandbox_MainGame_InteractObject.umap")
                .GetExports().Where(o => o.ExportType == "BP_InteractObject_Rabbit_C").ToArray();
            if (actors.Length != Count) throw new InvalidDataException("Unexpected installed rabbit placement count.");
            var rows = new float[Count][];
            uint mask = 0;
            foreach (var actor in actors)
            {
                string key = BarLayout.Property(actor, "InteractPointID")?.Value<string>()?.Split("::").Last() ?? "";
                int slot = Array.IndexOf(Points,key);
                if (slot < 0 || rows[slot] is not null) throw new InvalidDataException("Invalid installed rabbit placement ID.");
                var world = BarLayout.WorldTransform(Component(actor,"InteractBox"));
                var color = BarLayout.Property(Component(actor,"RabbitSprite"),"SpriteColor");
                Vector3 p = world.Translation * 0.01f;
                rows[slot] = [p.X,p.Z,p.Y,LinearTint(color,"R"),LinearTint(color,"G"),LinearTint(color,"B")];
                if (slot != 5 && slot != 6) mask |= 1u << slot;
            }

            var atlas = new byte[Side * Side * 2 * 4];
            var rabbit = ReadSprite(template,"RabbitSprite",atlas,0);
            var memo = ReadSprite(template,"MemoSprite",atlas,1);
            string file = Path.Combine(work,"bar-rabbits.bin");
            using var output = new BinaryWriter(File.Create(file));
            output.Write("BRC1"u8);
            output.Write(mask);
            foreach (var row in new[] {rabbit,memo}.Concat(rows))
                foreach (float value in row) output.Write(value);
            output.Write(Etc2Encoder.Encode(atlas,Side,Side * 2));
            Console.WriteLine($"Imported {BitOperations.PopCount(mask)} installed rabbit placements in the bar.");
            return new PackAsset(AssetKind.BarRabbits,0,"bar-rabbits.bin",Side,Side * 2,file);
        }
        catch (Exception ex) when (OriginalAudio.ReadFailure(ex) || ex is ArgumentException or OverflowException)
        {
            Console.Error.WriteLine($"Warning: Original bar rabbits: {ex.GetBaseException().Message.Split('\n',2)[0]}");
            return null;
        }
    }

    private static UObject Component(UObject actor,string name) =>
        actor.GetOrDefault<FPackageIndex>(name)?.Load<UObject>() ??
        throw new InvalidDataException($"Missing installed rabbit component {name}.");

    private static float LinearTint(JToken? color,string axis) =>
        MathF.Pow(Math.Clamp(color?[axis]?.Value<float>() ?? 1,0,1),1f / 2.2f);

    private static float[] ReadSprite(UObject actor,string component,byte[] atlas,int index)
    {
        var sprite = Component(Component(actor,component),"SourceSprite");
        var texture = sprite.GetOrDefault<FPackageIndex>("BakedSourceTexture")?.Load<UTexture2D>()
            ?? throw new InvalidDataException("Missing installed rabbit texture.");
        var vertices = BarLayout.Property(sprite,"BakedRenderData") as JArray
            ?? throw new InvalidDataException("Missing installed rabbit sprite bounds.");
        float[] Axis(string name) => vertices.Select(v => v[name]?.Value<float>() ?? float.NaN).ToArray();
        float[] x = Axis("X"), y = Axis("Y"), u = Axis("Z"), v = Axis("W");
        if (x.Length < 3 || x.Concat(y).Concat(u).Concat(v).Any(value => !float.IsFinite(value)) ||
            u.Concat(v).Any(value => value is < 0 or > 1))
            throw new InvalidDataException("Invalid rabbit sprite bounds.");
        var image = TextureDecoder.Decode(texture,new ExportOptions(),CancellationToken.None);
        if (image is null || image.PixelFormat != EPixelFormat.PF_R8G8B8A8 || image.Width <= 0 ||
            image.Height <= 0 || image.Data.LongLength != 4L * image.Width * image.Height)
            throw new InvalidDataException("Invalid installed rabbit sprite pixels.");
        // Crop the authored quad into the tile with transparent padding.
        int left = (int)MathF.Round(u.Min() * image.Width), top = (int)MathF.Round(v.Min() * image.Height);
        int width = (int)MathF.Round(u.Max() * image.Width) - left;
        int height = (int)MathF.Round(v.Max() * image.Height) - top;
        if (width <= 0 || height <= 0) throw new InvalidDataException("Empty rabbit sprite bounds.");
        for (int j = 0; j < Side-4; ++j)
        for (int i = 0; i < Side-4; ++i)
        {
            int from = ((top + j * height / (Side-4)) * image.Width + left + i * width / (Side-4)) * 4;
            int to = ((index * Side + j + 2) * Side + i + 2) * 4;
            image.Data.AsSpan(from,4).CopyTo(atlas.AsSpan(to,4));
        }
        return [(x.Max() - x.Min()) * .005f,(y.Max() - y.Min()) * .005f,
                2f/Side,(index * Side + 2f)/(Side * 2),(Side-4f)/Side,(Side-4f)/(Side*2)];
    }

    internal static void Verify(Stream pak,PakIndex index)
    {
        var entry = index.Entries.SingleOrDefault(e => e.Kind == AssetKind.BarRabbits);
        if (entry is null) return;
        if (entry.Id != 0 || entry.Param0 != Side || entry.Param1 != Side * 2 ||
            entry.Size != Header + (ulong)Side * (Side*2))
            throw new InvalidDataException("Invalid bar rabbit atlas.");
        pak.Position = checked((long)entry.Offset);
        using var reader = new BinaryReader(pak,System.Text.Encoding.UTF8,leaveOpen:true);
        if (!reader.ReadBytes(4).AsSpan().SequenceEqual("BRC1"u8) || reader.ReadUInt32() != 0x9f)
            throw new InvalidDataException("Invalid bar rabbit placements.");
        for (int i = 8; i < Header; i += 4)
            if (!float.IsFinite(reader.ReadSingle())) throw new InvalidDataException("Non-finite bar rabbit placement.");
    }
}

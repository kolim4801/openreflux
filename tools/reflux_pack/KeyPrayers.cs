using System.Globalization;
using CUE4Parse.FileProvider;
using CUE4Parse.UE4.Assets.Exports.Texture;
using CUE4Parse.UE4.Assets.Exports;
using CUE4Parse_Conversion.Options;
using CUE4Parse_Conversion.Textures;
using SixLabors.ImageSharp;
using SixLabors.ImageSharp.PixelFormats;
using SixLabors.ImageSharp.Processing;
using Newtonsoft.Json.Linq;

namespace RefluxPack;

internal static class KeyPrayers
{
    internal const uint FirstSound = 0x50020;
    internal const uint RevealClip = 4;
    internal const uint FirstKeyTexture = 106;
    private const int Width = 1280, Height = 720;
    private const string RevealMovie = "T_PLAYER_BLOODVOMIT_A";
    private const string Root = "PUKEY_GODDESS_SHOT_TRICK/Content/Bacchus";
    private static readonly string[] Types = ["Silver", "Gold"];
    private static readonly string[] Films = ["T_PRERENDER_CRIME", "T_PRERENDER_PUNISHMENT"];
    private static readonly string[] Sounds = ["CRIME", "T_PRERENDER_PUNISHMENT"];

    internal static List<PackAsset> Import(DefaultFileProvider provider, string work, out List<SourceClip> prayers)
    {
        prayers = [];
        try
        {
            var assets = new List<PackAsset>();
            var clips = new List<SourceClip>();
            var timing = new byte[12];
            "KPR2"u8.CopyTo(timing);
            // The installed script darkens for one second before the sound, then opens the movie a quarter second later.
            timing[6] = 60;
            timing[7] = 75;
            // Allow the authored .7-second fade-in before accepting confirmation of the revealed key.
            timing[8] = 156;
            timing[9] = 42;
            for (int i = 0; i < Types.Length; i++)
            {
                timing[4 + i] = ReadSoundDelay(provider, Types[i], Films[i], Sounds[i]);
                string local = Path.Combine(work, $"key-prayer-{i + 1}.mp4");
                File.WriteAllBytes(local, provider.SaveAsset($"{Root}/Movie/Player/{Films[i]}.mp4"));
                clips.Add(new SourceClip(SoulAcquisition.Reel, (uint)i + 2, local));
                AddSound(Sounds[i], FirstSound + (uint)i, "SE");
                assets.Add(ReadKeyImage(provider, work, Types[i], (uint)i));
            }
            AddSound("me006", FirstSound + 2, "ME");
            AddSound("KeyPuke", FirstSound + 3, "SE");
            AddSound("KeyReveal", FirstSound + 4, "SE");
            string reveal = Path.Combine(work, "key-reveal.mp4");
            File.WriteAllBytes(reveal, provider.SaveAsset($"{Root}/Movie/Player/{RevealMovie}.mp4"));
            clips.Add(new SourceClip(SoulAcquisition.Reel, RevealClip, reveal));
            string file = Path.Combine(work, "key-prayers.bin");
            File.WriteAllBytes(file, timing);
            assets.Add(new PackAsset(AssetKind.KeyPrayers, 0, "key-prayers.bin", 0, 0, file));
            prayers = clips;
            return assets;

            void AddSound(string name, uint id, string group)
            {
                try
                {
                    string pcm = OriginalAudio.DecodePcm(provider, group, name, work, 2);
                    assets.Add(new PackAsset(AssetKind.AudioPcm, id, $"{name}.pcm", 48000, 2, pcm));
                }
                catch (Exception ex) when (OriginalAudio.ReadFailure(ex))
                {
                    Console.Error.WriteLine($"Warning: Original key sound {name}: {ex.GetBaseException().Message.Split('\n', 2)[0]}");
                }
            }
        }
        catch (Exception ex) when (OriginalAudio.ReadFailure(ex) || ex is ArgumentException or OverflowException)
        {
            Console.Error.WriteLine($"Warning: Original key prayers: {ex.GetBaseException().Message.Split('\n', 2)[0]}");
            return [];
        }
    }

    private static PackAsset ReadKeyImage(DefaultFileProvider provider, string work, string key, uint index)
    {
        var script = provider.LoadPackage($"{Root}/EventScript/Search/CS_Search_GetKey_{key}.uasset").GetExports()
            .Select(JObject.FromObject).ToArray();
        if (!script.Any(command => Type(command) == "BCS_ChobiCommand_PlayFullscreenMovie" &&
                (bool?)command["Properties"]?["ChromaKey"] == true &&
                (bool?)command["Properties"]?["KeepOnEnd"] == true &&
                Asset(command, "Movie") == $"/Game/Bacchus/Movie/Player/{RevealMovie}.{RevealMovie}"))
            throw new InvalidDataException("Missing installed key reveal playback.");
        string name = $"T_KEY_I_{index:00}_{key}Key";
        string reference = $"/Game/Bacchus/Art/Prop/Key/{name}.{name}";
        var overlay = script.Single(command => Type(command) == "BCS_ChobiCommand_ShowScreenImage" &&
            Asset(command, "Image") == reference)["Properties"] as JObject;
        float? x = (float?)overlay?["Position"]?["X"], y = (float?)overlay?["Position"]?["Y"];
        float? height = (float?)overlay?["Height"], angle = (float?)overlay?["Angle"];
        if (x is not (>= 0 and <= 100) || y is not (>= 0 and <= 100) ||
            height is not (> 0 and <= 100) || angle is not (>= -180 and <= 180) ||
            (float?)overlay?["FadeSeconds"] != .7f)
            throw new InvalidDataException("Invalid installed key overlay geometry.");

        var texture = provider.LoadPackage($"{Root}/Art/Prop/Key/{name}.uasset").GetExports()
            .OfType<UTexture2D>().Single();
        var decoded = TextureDecoder.Decode(texture, new ExportOptions(), CancellationToken.None);
        if (decoded is null || decoded.PixelFormat != EPixelFormat.PF_R8G8B8A8 ||
            decoded.Width <= 0 || decoded.Height <= 0 || decoded.Data.LongLength != 4L * decoded.Width * decoded.Height)
            throw new InvalidDataException("Invalid installed key image.");

        using var image = Image.LoadPixelData<Rgba32>(decoded.Data, decoded.Width, decoded.Height);
        int targetHeight = (int)MathF.Round(height.Value * Height / 100);
        int targetWidth = Math.Max(1, (int)MathF.Round((float)targetHeight * image.Width / image.Height));
        image.Mutate(op => op.Resize(targetWidth, targetHeight).Rotate(angle.Value));
        using var canvas = new Image<Rgba32>(Width, Height);
        var position = new Point((int)MathF.Round(x.Value * Width / 100 - image.Width * .5f),
                                 (int)MathF.Round(y.Value * Height / 100 - image.Height * .5f));
        canvas.Mutate(op => op.DrawImage(image, position, 1));
        byte[] pixels = new byte[Width * Height * 4];
        canvas.CopyPixelDataTo(pixels);
        string file = Path.Combine(work, $"key-reveal-{index}.etc2");
        File.WriteAllBytes(file, Etc2Encoder.Encode(pixels, Width, Height));
        return new PackAsset(AssetKind.Etc2Texture, FirstKeyTexture + index, $"key-reveal-{index}.etc2", Width, Height, file);
    }

    private static byte ReadSoundDelay(DefaultFileProvider provider, string key, string movie, string sound)
    {
        string script = $"CS_Search_GetKey_{key}";
        var exports = provider.LoadPackage($"{Root}/EventScript/Search/{script}.uasset")
            .GetExports().Select(JObject.FromObject).ToArray();
        string prefix = $"/Game/Bacchus/EventScript/Search/{script}.";
        JObject Resolve(JToken reference)
        {
            string? path = (string?)reference["ObjectPath"];
            if (path is null || !path.StartsWith(prefix,StringComparison.Ordinal) ||
                !int.TryParse(path.AsSpan(prefix.Length),CultureInfo.InvariantCulture,out int i) || i < 0 || i >= exports.Length)
                throw new InvalidDataException("Invalid key prayer command link.");
            return exports[i];
        }
        byte ReadSequence(JArray commands, bool nested)
        {
            var actions = commands.Select(Resolve).Where(command => Type(command) != "CBS_Command_Comment").ToArray();
            for (int i = 0; i < actions.Length; ++i)
            {
                var action = actions[i];
                if (Type(action) == "CBS_Command_If" && !nested &&
                    action["Properties"]?["ElseCommands"] is JArray alternate)
                {
                    byte delay = ReadSequence(alternate, true);
                    if (delay > 0) return delay;
                }
                if (Type(action) != "BCS_ChobiCommand_PlayFullscreenMovie" ||
                    Asset(action, "Movie") != $"/Game/Bacchus/Movie/Player/{movie}.{movie}") continue;
                if ((bool?)action["Properties"]?["ChromaKey"] != true || i + 2 >= actions.Length ||
                    Type(actions[i + 1]) != "CBS_Command_Wait" ||
                    Type(actions[i + 2]) != "BCS_ChobiCommand_PlaySE" ||
                    Asset(actions[i + 2], "Sound") != $"/Game/Bacchus/Audio/SE/{sound}.{sound}")
                    throw new InvalidDataException("Missing keyed prayer sound timing.");
                double seconds = (double?)actions[i + 1]["Properties"]?["Seconds"] ?? 0;
                if (seconds is < .05 or > 1 || !double.IsFinite(seconds))
                    throw new InvalidDataException("Invalid prayer sound delay.");
                return checked((byte)Math.Round(seconds * 60));
            }
            return 0;
        }
        var root = exports.Single(node => (string?)node["Name"] == script);
        if (root["Properties"]?["Commands"] is not JArray rows)
            throw new InvalidDataException($"Missing installed {key} prayer commands.");
        byte result = ReadSequence(rows, false);
        if (result == 0) throw new InvalidDataException($"Missing installed {key} prayer.");
        return result;
    }

    private static string? Type(JObject action) => (string?)action["Type"];
    private static string? Asset(JObject action, string field) =>
        (string?)action["Properties"]?[field]?["Path"]?["AssetPathName"];

    internal static void Verify(Stream pak, PakIndex index)
    {
        var entry = index.Entries.SingleOrDefault(e => e.Kind == AssetKind.KeyPrayers);
        if (entry == null) return;
        if (entry.Id != 0 || entry.Param0 != 0 || entry.Param1 != 0 || entry.Size is not (8 or 12))
            throw new InvalidDataException("Invalid key prayer manifest.");
        pak.Position = checked((long)entry.Offset);
        using var reader = new BinaryReader(pak, System.Text.Encoding.UTF8, leaveOpen: true);
        var version = reader.ReadBytes(4);
        bool reveal = version.AsSpan().SequenceEqual("KPR2"u8);
        if ((!reveal && !version.AsSpan().SequenceEqual("KPR1"u8)) || entry.Size != (reveal ? 12u : 8u))
            throw new InvalidDataException("Invalid key prayer signature.");
        for (uint clip = 2; clip <= 3; ++clip)
            if (reader.ReadByte() is < 3 or > 60 || !index.Cues.Any(cue =>
                    cue.ReelId == SoulAcquisition.Reel && cue.ClipId == clip && cue.Flags == 0 &&
                    cue.EndPts > cue.StartPts && cue.EndPts - cue.StartPts <= 10_000_000))
                throw new InvalidDataException("Missing key prayer clip or timing.");
        if (reveal)
        {
            int sound = reader.ReadByte(), gap = reader.ReadByte(), first = reader.ReadByte(), fade = reader.ReadByte();
            if (sound is < 1 or > 120 || gap <= sound || gap > 150 || first < 1 || fade < 1 ||
                !index.Cues.Any(cue => cue.ReelId == SoulAcquisition.Reel && cue.ClipId == RevealClip &&
                    cue.Flags == 0 && cue.EndPts > cue.StartPts + (ulong)first * 1_000_000 / 60) ||
                !Enumerable.Range(0, 2).All(i => index.Entries.Any(e => e.Kind == AssetKind.Etc2Texture &&
                    e.Id == FirstKeyTexture + (uint)i && e.Param0 == Width && e.Param1 == Height)))
                throw new InvalidDataException("Missing key reveal media.");
        }
        if (reader.ReadUInt16() != 0) throw new InvalidDataException("Unexpected key prayer padding.");
    }
}

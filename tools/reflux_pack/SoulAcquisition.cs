using CUE4Parse.FileProvider;
using Newtonsoft.Json.Linq;

namespace RefluxPack;

internal static class SoulAcquisition
{
    internal const uint Reel = 5, Prayer = 1, ConfessAudio = 55, GainAudio = 56;
    private const string Root = "PUKEY_GODDESS_SHOT_TRICK/Content/Bacchus";
    private const string Script = Root + "/EventScript/Search/CS_Search_AcquireSoul";
    private const string Movie = "T_PLAYER_PRAY_SOUL_A";
    private const string DrinkFrames = "T2DArray_Player_Drink";

    internal static List<PackAsset> Import(DefaultFileProvider provider, string work, out SourceClip? prayer)
    {
        prayer = null;
        try
        {
            var commands = ReadCommands(provider);
            var movie = commands.Single(c => Type(c) == "BCS_ChobiCommand_PlaySkillMovie");
            if (Reference(movie["Properties"]?["Movie"]) != Movie)
                throw new InvalidDataException("Unexpected installed soul prayer movie.");

            var player = commands.Select((command, index) => (command, index))
                .Last(row => Type(row.command) == "BCS_ChobiCommand_PlayPlayerAnim");
            if (Reference(player.command["Properties"]?["Anim"]) != DrinkFrames)
                throw new InvalidDataException("Unexpected installed soul drink animation.");
            int frames = (int?)player.command["Properties"]?["MaxFrame"] ?? 0;
            var aftermath = commands.Skip(player.index + 1).Where(c => Type(c) != "CBS_Command_Comment").ToArray();
            if (aftermath.Length < 4 || Reference(aftermath[1]["Properties"]?["Sound"]) != "Drinking" ||
                Reference(aftermath[3]["Properties"]?["Sound"]) != "Soul_Gain")
                throw new InvalidDataException("Unexpected installed soul drink audio sequence.");
            int drink = Wait(aftermath[0]);
            int gain = checked(drink + Wait(aftermath[2]));
            Validate(frames, drink, gain);

            string local = Path.Combine(work, Movie + ".mp4");
            File.WriteAllBytes(local, provider.SaveAsset($"{Root}/Movie/Player/{Movie}.mp4"));
            if (new FileInfo(local).Length == 0) throw new InvalidDataException("Empty installed soul prayer movie.");
            var assets = new List<PackAsset>();
            // The prayer movie has a silent audio track. The original acquisition event supplies these sounds.
            AddEffect("Soul_Confess", ConfessAudio);
            AddEffect("Soul_Gain", GainAudio);
            string timing = Path.Combine(work, "soul-acquisition.bin");
            using (var output = File.Create(timing))
            {
                output.Write("SAQ1"u8);
                output.Write([(byte)frames, (byte)drink, (byte)gain, 0]);
            }
            assets.Add(new PackAsset(AssetKind.SoulAcquisition, 0, "soul-acquisition.bin", 0, 0, timing));
            prayer = new SourceClip(Reel, Prayer, local);
            return assets;

            void AddEffect(string name, uint id)
            {
                try
                {
                    string pcm = OriginalAudio.DecodePcm(provider, "SE", name, work, 2);
                    assets.Add(new PackAsset(AssetKind.AudioPcm, id, $"{name}.pcm", 48000, 2, pcm));
                }
                catch (Exception ex) when (OriginalAudio.ReadFailure(ex))
                {
                    Console.Error.WriteLine($"Warning: Original soul sound {name}: {ex.GetBaseException().Message.Split('\n', 2)[0]}");
                }
            }
        }
        catch (Exception ex) when (OriginalAudio.ReadFailure(ex) || ex is ArgumentException or OverflowException)
        {
            Console.Error.WriteLine($"Warning: Original soul acquisition: {ex.GetBaseException().Message.Split('\n', 2)[0]}");
            return [];
        }
    }

    private static JObject[] ReadCommands(DefaultFileProvider provider)
    {
        var exports = provider.LoadPackage(Script + ".uasset").GetExports().Select(item => JObject.FromObject(item)).ToArray();
        var root = exports.Single(item => (string?)item["Name"] == "CS_Search_AcquireSoul");
        var commands = root["Properties"]?["Commands"] as JArray
            ?? throw new InvalidDataException("Missing installed soul acquisition commands.");
        return commands.Select(reference =>
        {
            string? path = (string?)reference["ObjectPath"];
            const string prefix = "/Game/Bacchus/EventScript/Search/CS_Search_AcquireSoul.";
            if (path == null || !path.StartsWith(prefix, StringComparison.Ordinal) ||
                !int.TryParse(path.AsSpan(prefix.Length), out int index) || index < 0 || index >= exports.Length)
                throw new InvalidDataException("Invalid installed acquisition command reference.");
            return exports[index];
        }).ToArray();
    }

    private static string? Type(JObject command) => (string?)command["Type"];

    private static string? Reference(JToken? value) =>
        ((string?)value?["Path"]?["AssetPathName"])?.Split('.')[^1];

    private static int Wait(JObject command)
    {
        double seconds = (double?)command["Properties"]?["Seconds"] ?? 0;
        if (Type(command) != "CBS_Command_Wait" || !double.IsFinite(seconds) || seconds is <= 0 or > 3)
            throw new InvalidDataException("Unexpected installed soul acquisition delay.");
        return checked((int)Math.Ceiling(seconds * 60 - .0001));
    }

    private static void Validate(int frames, int drink, int gain)
    {
        if (frames is < 1 or > 64 || drink is < 1 or > 60 || gain <= drink || gain > 240)
            throw new InvalidDataException("Invalid imported soul acquisition timings.");
    }

    internal static void Verify(Stream pak, PakIndex index)
    {
        var entry = index.Entries.SingleOrDefault(e => e.Kind == AssetKind.SoulAcquisition && e.Id == 0);
        if (entry == null) return;
        var cue = index.Cues.SingleOrDefault(c => c.ReelId == Reel && c.ClipId == Prayer);
        if (entry.Size != 8 || entry.Param0 != 0 || entry.Param1 != 0 || cue == null ||
            cue.Flags != 0 || cue.EndPts <= cue.StartPts || cue.EndPts - cue.StartPts > 10_000_000)
            throw new InvalidDataException("Invalid soul acquisition entry or prayer cue.");
        pak.Position = checked((long)entry.Offset);
        using var reader = new BinaryReader(pak, System.Text.Encoding.UTF8, leaveOpen: true);
        if (!reader.ReadBytes(4).AsSpan().SequenceEqual("SAQ1"u8))
            throw new InvalidDataException("Invalid soul acquisition signature.");
        Validate(reader.ReadByte(), reader.ReadByte(), reader.ReadByte());
        if (reader.ReadByte() != 0) throw new InvalidDataException("Invalid soul acquisition padding.");
    }
}

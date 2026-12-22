using CUE4Parse.FileProvider;
using CUE4Parse.UE4.Assets.Exports;
using Newtonsoft.Json.Linq;

namespace RefluxPack;

internal sealed class ReactionDialogue
{
    internal const uint AudioBase = 0x3_0000;
    private const string ScriptRoot = "PUKEY_GODDESS_SHOT_TRICK/Content/Bacchus/EventScript";

    private readonly record struct Cue(ushort Clip, ushort Tick, byte FirstStage, byte LastStage, byte Track);
    private readonly record struct Line(string Name, byte FirstStage, byte LastStage, byte Track);

    private static readonly (ushort Clip, string Script)[] Animations =
    [
        (7, "Weak_A_00"), (256, "Strong_A_00"), (257, "Weak_B_00"),
        (258, "Strong_B_00"), (259, "Weak_C_00"), (260, "Strong_C_00")
    ];

    private readonly List<Cue> cues = [];
    public List<(string Group, string Name, uint Id)> Tracks { get; } = [];

    public static ReactionDialogue Read(DefaultFileProvider provider)
    {
        var result = new ReactionDialogue();
        var banks = new Dictionary<string, List<Line>>(StringComparer.Ordinal);
        foreach (var (clip, name) in Animations)
        {
            try
            {
                var exports = provider.LoadPackage($"{ScriptRoot}/FamAnim/CS_FamAnim_Drink_{name}.uasset")
                    .GetExports().ToArray();
                var wait = exports.Single(a => a.Name.StartsWith("CBS_Command_Wait_", StringComparison.Ordinal));
                double? seconds = (double?)Property(wait, "Seconds");
                var run = exports.Single(a => a.Name.StartsWith("CBS_Command_RunScript_", StringComparison.Ordinal));
                string? path = (string?)Property(run, "Script")?["Path"]?["AssetPathName"];
                if (seconds is null or < 0 or > 60 || path == null)
                    throw new InvalidDataException("Invalid reaction wait or voice bank reference.");
                string bank = Path.GetFileNameWithoutExtension(path);
                if (bank is not ("CS_Battle_Drink_Low" or "CS_Battle_Drink_High"))
                    throw new InvalidDataException("Unknown drink voice bank.");
                if (!banks.TryGetValue(bank, out List<Line>? lines))
                {
                    lines = ReadBank(provider, bank);
                    banks.Add(bank, lines);
                    foreach (var line in lines)
                        result.Tracks.Add(("Voice", line.Name, AudioBase + line.Track));
                }
                ushort tick = checked((ushort)Math.Round(seconds.Value * 60));
                foreach (var line in lines)
                    result.cues.Add(new Cue(clip, tick, line.FirstStage, line.LastStage, line.Track));
            }
            catch (Exception ex) when (OriginalAudio.ReadFailure(ex))
            {
                Console.Error.WriteLine($"Warning: Original reaction dialogue {name}: {ex.GetBaseException().Message.Split('\n', 2)[0].TrimEnd()}");
            }
        }
        return result;
    }

    private static List<Line> ReadBank(DefaultFileProvider provider, string bank)
    {
        var lines = new List<Line>();
        var ids = new HashSet<byte>();
        int trackBase = bank.EndsWith("_High", StringComparison.Ordinal) ? 65 : 1;
        foreach (var export in provider.LoadPackage($"{ScriptRoot}/Battle/{bank}.uasset").GetExports())
        {
            if (!export.Name.StartsWith("BCS_ChobiCommand_Dialogue_", StringComparison.Ordinal)) continue;
            var text = Property(export, "Text");
            string? name = (string?)text?["Key"];
            if ((string?)text?["TableId"] != "DA_LocalizeTextData_Battle" || name == null) continue;
            string[] parts = name.Split('_');
            if (parts.Length != 4 || parts[0] != "BATTLE" || parts[1] is not ("D-HIGH" or "D-LOW"))
                continue;
            bool late = parts[2] == "PHASE040";
            if ((!late && parts[2] != "PHASE000") || parts[3].Length != 3 ||
                !int.TryParse(parts[3], out int variation) || variation < 0 || variation >= 320 || variation % 10 != 0)
                continue;
            byte track = checked((byte)(trackBase + (late ? 32 : 0) + variation / 10));
            if (ids.Add(track))
                lines.Add(new Line(name, (byte)(late ? 4 : 1), (byte)(late ? 4 : 3), track));
        }
        return lines;
    }

    private static JToken? Property(UObject asset, string name)
    {
        var tag = asset.Properties.FirstOrDefault(item => item.Name.Text == name);
        return tag == null ? null : JObject.FromObject(tag)["Tag"];
    }

    public static void Verify(Stream pak, PakIndex index)
    {
        var entry = index.Entries.SingleOrDefault(item => item.Kind == AssetKind.DialogueCues);
        if (entry == null) return;
        if (entry.Id != 0 || entry.Size < 8 || entry.Param0 != 0 || entry.Param1 != 0)
            throw new InvalidDataException("Invalid reaction voice table entry.");

        pak.Position = checked((long)entry.Offset);
        using var reader = new BinaryReader(pak, System.Text.Encoding.UTF8, leaveOpen: true);
        if (!reader.ReadBytes(4).AsSpan().SequenceEqual("RVC1"u8))
            throw new InvalidDataException("Invalid reaction voice table signature.");
        ushort count = reader.ReadUInt16();
        if (count == 0 || entry.Size != 8u + 8u * count || reader.ReadUInt16() != 0)
            throw new InvalidDataException("Invalid reaction voice table length.");

        var events = new HashSet<(ushort Clip, byte Stage, byte Track)>();
        bool hasVoice = false;
        for (int i = 0; i < count; i++)
        {
            ushort clip = reader.ReadUInt16();
            ushort tick = reader.ReadUInt16();
            byte first = reader.ReadByte();
            byte last = reader.ReadByte();
            byte track = reader.ReadByte();
            byte reserved = reader.ReadByte();
            var cue = index.Cues.FirstOrDefault(item => item.ReelId == 0 && item.ClipId == clip);
            if ((cue != null && !index.Flags.HasFlag(PakFlags.Synthetic) &&
                 tick * 1_000_000UL / 60 >= cue.EndPts - cue.StartPts) ||
                first == 0 || first > last || last > 6 || track is < 1 or > 128 ||
                reserved != 0 || !events.Add((clip, first, track)))
                throw new InvalidDataException($"Invalid reaction voice timing for clip {clip}.");

            // Partial local installations can omit some speech payloads.
            hasVoice |= index.Entries.Any(item => item.Kind == AssetKind.AudioPcm &&
                item.Id == AudioBase + track && item.Param0 == 48000 && item.Param1 == 2 && item.Size % 4 == 0);
        }
        if (!hasVoice)
            throw new InvalidDataException("The reaction voice table has no playable local audio.");
    }

    public void AddCueTable(List<PackAsset> assets, string work)
    {
        if (cues.Count == 0 || !assets.Any(asset => asset.Kind == AssetKind.AudioPcm && asset.Id > AudioBase &&
                                                  asset.Id <= AudioBase + 128))
            return;
        string path = Path.Combine(work, "reaction_voice_cues.bin");
        using var writer = new BinaryWriter(File.Create(path));
        writer.Write("RVC1"u8);
        writer.Write(checked((ushort)cues.Count));
        writer.Write((ushort)0);
        foreach (var cue in cues)
        {
            writer.Write(cue.Clip);
            writer.Write(cue.Tick);
            writer.Write(cue.FirstStage);
            writer.Write(cue.LastStage);
            writer.Write(cue.Track);
            writer.Write((byte)0);
        }
        assets.Add(new PackAsset(AssetKind.DialogueCues, 0, "reaction_voice_cues.bin", 0, 0, path));
    }
}

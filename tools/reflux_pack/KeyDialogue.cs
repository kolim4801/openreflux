using System.Globalization;
using CUE4Parse.FileProvider;
using Newtonsoft.Json.Linq;

namespace RefluxPack;

internal static class KeyDialogue
{
    internal const string Table = "DA_LocalizeTextData_Event";
    private const string Root = "PUKEY_GODDESS_SHOT_TRICK/Content/Bacchus/EventScript/Event";
    private const int RowSize = 5;
    private const int IntroSize = 20;
    private readonly record struct Intro(float X, float Z, float Yaw, float Pitch,
                                         byte FadeOut, byte Hold, byte FadeIn);

    private sealed record Step(string? Line, string? FirstChoice, string? SecondChoice, string? FirstReply, string? SecondReply,
                               string? Pose, string? FirstPose, string? SecondPose);

    internal static PackAsset? Import(DefaultFileProvider provider, string work, Dictionary<string, byte> keys,
                                      Dictionary<byte, string?> poses)
    {
        try
        {
            var (silver, intro) = Read(provider, "030");
            var (gold, goldIntro) = Read(provider, "050");
            if (intro != goldIntro) intro = null;
            var rows = new List<byte[]>();
            var newKeys = new Dictionary<string, byte>(keys, StringComparer.Ordinal);
            var newPoses = new Dictionary<byte, string?>(poses);
            Write(silver);
            byte goldStart = (byte)(rows.Count + 1);
            Write(gold);
            string path = Path.Combine(work, "key-dialogue.bin");
            using (var file = new BinaryWriter(File.Create(path)))
            {
                file.Write(intro.HasValue ? "KDL2"u8 : "KDL1"u8);
                file.Write((byte)rows.Count);
                file.Write((byte)1);
                file.Write(goldStart);
                file.Write((byte)0);
                if (intro is { } stage)
                {
                    file.Write(stage.X);
                    file.Write(stage.Z);
                    file.Write(stage.Yaw);
                    file.Write(stage.Pitch);
                    file.Write(stage.FadeOut);
                    file.Write(stage.Hold);
                    file.Write(stage.FadeIn);
                    file.Write((byte)0);
                }
                foreach (var row in rows) file.Write(row);
            }
            foreach (var item in newKeys) keys.TryAdd(item.Key, item.Value);
            foreach (var item in newPoses) poses.TryAdd(item.Key, item.Value);
            return new PackAsset(AssetKind.KeyDialogue, 0, "key-dialogue.bin", 0, 0, path);

            void Write(List<Step> dialogue)
            {
                for (int i = 0; i < dialogue.Count; i++)
                {
                    var step = dialogue[i];
                    byte next = (byte)(i == dialogue.Count - 1 ? 0 : rows.Count + 2);
                    if (step.Line is { } line)
                    {
                        rows.Add([Register(line, step.Pose), 0, 0, next, 0]);
                    }
                    else if (step.FirstReply is { } first && step.SecondReply is { } second)
                    {
                        byte firstRow = (byte)(rows.Count + 2), secondRow = (byte)(rows.Count + 3);
                        rows.Add([0, Register(step.FirstChoice!), Register(step.SecondChoice!), firstRow, secondRow]);
                        byte after = next == 0 ? (byte)0 : (byte)(secondRow + 1);
                        rows.Add([Register(first, step.FirstPose), 0, 0, after, 0]);
                        rows.Add([Register(second, step.SecondPose), 0, 0, after, 0]);
                    }
                    else
                    {
                        rows.Add([0, Register(step.FirstChoice!), Register(step.SecondChoice!), next, next]);
                    }
                }
            }

            byte Register(string line, string? pose = null)
            {
                if (!newKeys.TryGetValue(line, out byte id))
                {
                    id = checked((byte)(newKeys.Count + 1));
                    newKeys.Add(line, id);
                }
                if (pose != null) newPoses.TryAdd(id, pose);
                return id;
            }
        }
        catch (Exception ex) when (OriginalAudio.ReadFailure(ex) || ex is ArgumentException or OverflowException)
        {
            Console.Error.WriteLine($"Warning: Chapter key dialogue: {ex.GetBaseException().Message.Split('\n', 2)[0]}");
            return null;
        }
    }

    private static (List<Step>, Intro?) Read(DefaultFileProvider provider, string chapter)
    {
        string script = $"CS_EVENT_{chapter}_00";
        string prefix = $"/Game/Bacchus/EventScript/Event/EVENT_{chapter}/{script}.";
        var exports = provider.LoadPackage($"{Root}/EVENT_{chapter}/{script}.uasset")
            .GetExports().Select(JObject.FromObject).ToArray();
        var root = exports.Single(node => (string?)node["Name"] == script);
        var actions = Children(root, "Commands").ToArray();
        var steps = new List<Step>();
        string? pose = null;
        for (int i = 0; i < actions.Length; ++i)
        {
            var action = actions[i];
            JToken? props = action["Properties"];
            switch (Type(action))
            {
                case "BCS_ChobiCommand_PlayFamAnim":
                    pose = Pose(action);
                    break;
                case "BCS_ChobiCommand_Dialogue" when (props?["Text"] is JObject text):
                    steps.Add(new Step(Text(text), null, null, null, null, pose, null, null));
                    break;
                case "BCS_ChobiCommand_WaitChoice":
                    if (props?["Choices"] is not JArray choices || choices.Count != 2)
                        throw new InvalidDataException("Expected two responses in the installed key dialogue.");
                    var branches = new (string? Line, string? Pose)[2];
                    if (i + 1 < actions.Length && Type(actions[i + 1]) == "CBS_Command_Switch")
                    {
                        foreach (var branch in Children(actions[++i], "Cases"))
                        {
                            var condition = Children(branch, "Conditions").Single();
                            int selection = (int?)condition["Properties"]?["Value"] ?? 1;
                            if (Type(condition) != "CBS_Condition_ResultIndex" || selection is < 1 or > 2 ||
                                branches[selection - 1].Line != null)
                                throw new InvalidDataException("Unexpected installed key dialogue branch.");
                            var commands = Children(branch, "Commands").ToArray();
                            branches[selection - 1] = (
                                Text(commands.Single(row => Type(row) == "BCS_ChobiCommand_Dialogue")["Properties"]?["Text"]),
                                Pose(commands.Single(row => Type(row) == "BCS_ChobiCommand_PlayFamAnim")));
                        }
                        if (branches.Any(branch => branch.Line == null))
                            throw new InvalidDataException("Missing key dialogue reply.");
                    }
                    steps.Add(new Step(null, Text(choices[0]), Text(choices[1]), branches[0].Line, branches[1].Line,
                                       null, branches[0].Pose, branches[1].Pose));
                    break;
                case "CBS_Command_Switch":
                    throw new InvalidDataException("Unexpected choice branch in the installed key dialogue.");
            }
        }
        if (steps.Count is < 2 or > 15 || steps[0].Line is null || steps[^1].Line is null && steps[^1].FirstReply is null ||
            steps.Count(row => row.Line is null) != 1)
            throw new InvalidDataException("Invalid installed key dialogue sequence.");
        try
        {
            return (steps, ReadIntro(actions));
        }
        catch (InvalidDataException ex)
        {
            Console.Error.WriteLine($"Warning: Chapter key entrance {chapter}: {ex.Message}");
            return (steps, null);
        }

        IEnumerable<JObject> Children(JObject node, string name)
        {
            if (node["Properties"]?[name] is not JArray refs)
                throw new InvalidDataException($"Missing key dialogue {name}.");
            foreach (var reference in refs)
            {
                string? path = (string?)reference["ObjectPath"];
                if (path == null || !path.StartsWith(prefix, StringComparison.Ordinal) ||
                    !int.TryParse(path.AsSpan(prefix.Length), CultureInfo.InvariantCulture, out int index) ||
                    index < 0 || index >= exports.Length)
                    throw new InvalidDataException("Invalid key dialogue object reference.");
                var child = exports[index];
                if (Type(child) != "CBS_Command_Comment") yield return child;
            }
        }

        string Text(JToken? text) =>
            (string?)text?["TableId"] == Table && (string?)text?["Key"] is string key &&
            key.StartsWith($"EVE_{chapter}_", StringComparison.Ordinal)
                ? key : throw new InvalidDataException("Invalid key dialogue text reference.");
    }

    private static Intro ReadIntro(JObject[] actions)
    {
        if (actions.Length < 7 ||
            Type(actions[0]) != "BCS_ChobiCommand_FadeOut" || Type(actions[1]) != "BCS_ChobiCommand_WarpPlayer" ||
            (string?)actions[1]["Properties"]?["Point"] != "AfterInteractGlass" ||
            Type(actions[2]) != "BCS_ChobiCommand_SetPlayerLocation" ||
            Type(actions[3]) != "BCS_ChobiCommand_SetPlayerRotation" ||
            Type(actions[4]) != "CBS_Command_Wait" || Type(actions[5]) != "BCS_ChobiCommand_FadeIn" ||
            Type(actions[6]) != "BCS_ChobiCommand_Dialogue")
            throw new InvalidDataException("Unexpected key conversation entrance.");
        var location = actions[2]["Properties"]?["Location"];
        var rotation = actions[3]["Properties"]?["Rotation"];
        float Degrees(JToken? value, float limit)
        {
            float degrees = (float?)value ?? float.NaN;
            if (!(MathF.Abs(degrees) <= limit)) throw new InvalidDataException("Invalid key conversation angle.");
            return degrees * (MathF.PI / 180);
        }
        byte Ticks(JObject action, string property)
        {
            double seconds = (double?)action["Properties"]?[property] ?? 0;
            if (!(seconds is >= .05 and <= 2)) throw new InvalidDataException("Invalid key conversation transition time.");
            return checked((byte)Math.Round(seconds * 60));
        }
        float x = ((float?)location?["X"] ?? float.NaN) * .01f;
        float z = ((float?)location?["Y"] ?? float.NaN) * .01f;
        float originalYaw = Degrees(rotation?["Yaw"], 180);
        float pitch = Degrees(rotation?["Pitch"], 90);
        if (!(MathF.Abs(x) <= 16 && MathF.Abs(z) <= 16))
            throw new InvalidDataException("The key conversation starts outside the bar.");
        float yaw = MathF.Atan2(-MathF.Cos(originalYaw), -MathF.Sin(originalYaw));
        byte fadeOut = Ticks(actions[0], "Duration"), hold = Ticks(actions[4], "Seconds"),
             fadeIn = Ticks(actions[5], "Duration");
        var fades = actions.Select((action, index) => (action, index))
            .Where(item => Type(item.action) == "BCS_ChobiCommand_FadeOut").ToArray();
        if (fades.Length != 3 || fades[1].index != 7 ||
            Ticks(fades[1].action, "Duration") != fadeOut || Ticks(fades[2].action, "Duration") != fadeOut)
            throw new InvalidDataException("Unexpected fades in the installed key conversation.");
        var speaker = actions[(fades[1].index + 1)..fades[2].index];
        var exit = actions[(fades[2].index + 1)..];
        if (!speaker.Any(action => Type(action) == "BCS_ChobiCommand_ShowSearchFam") ||
            !exit.Any(action => Type(action) == "BCS_ChobiCommand_HideSearchFam") ||
            !Segment(speaker, hold) || !Segment(exit, 0))
            throw new InvalidDataException("Unexpected speaker or exit transition in the installed key conversation.");
        return new Intro(x, z, yaw, pitch, fadeOut, hold, fadeIn);

        bool Segment(JObject[] rows, byte expectedHold)
        {
            var brighten = rows.Where(action => Type(action) == "BCS_ChobiCommand_FadeIn").ToArray();
            var waits = rows.Where(action => Type(action) == "CBS_Command_Wait").ToArray();
            return brighten.Length == 1 && Ticks(brighten[0], "Duration") == fadeIn &&
                (expectedHold == 0 ? waits.Length == 0 : waits.Length == 1 && Ticks(waits[0], "Seconds") == expectedHold);
        }
    }

    private static string? Type(JObject action) => (string?)action["Type"];

    private static string? Pose(JObject action) =>
        (string?)action["Properties"]?["Anim"]?["Path"]?["AssetPathName"];

    internal static void Verify(Stream pak, PakIndex index)
    {
        var entry = index.Entries.SingleOrDefault(e => e.Kind == AssetKind.KeyDialogue);
        if (entry == null) return;
        var routes = index.Entries.Single(e => e.Kind == AssetKind.BarDialogueRoutes && e.Id == 0);
        pak.Position = checked((long)routes.Offset + 5);
        int lines = pak.ReadByte();
        pak.Position = checked((long)entry.Offset);
        using var reader = new BinaryReader(pak, System.Text.Encoding.UTF8, leaveOpen: true);
        if (entry.Id != 0 || entry.Param0 != 0 || entry.Param1 != 0 || lines < 1 || entry.Size < 8)
            throw new InvalidDataException("Invalid key dialogue manifest.");
        var signature = reader.ReadBytes(4);
        bool hasIntro = signature.AsSpan().SequenceEqual("KDL2"u8);
        if (!hasIntro && !signature.AsSpan().SequenceEqual("KDL1"u8))
            throw new InvalidDataException("Invalid key dialogue signature.");
        int count = reader.ReadByte(), silver = reader.ReadByte(), gold = reader.ReadByte();
        if (silver != 1 || gold <= 1 || count <= gold || count > 34 || reader.ReadByte() != 0 ||
            entry.Size != 8u + (uint)((hasIntro ? IntroSize : 0) + count * RowSize))
            throw new InvalidDataException("Invalid key dialogue bounds.");
        if (hasIntro)
        {
            if (!(MathF.Abs(reader.ReadSingle()) <= 16) || !(MathF.Abs(reader.ReadSingle()) <= 16) ||
                !(MathF.Abs(reader.ReadSingle()) <= MathF.PI) || !(MathF.Abs(reader.ReadSingle()) <= MathF.PI / 2) ||
                reader.ReadByte() is < 3 or > 120 || reader.ReadByte() is < 3 or > 120 ||
                reader.ReadByte() is < 3 or > 120 || reader.ReadByte() != 0)
                throw new InvalidDataException("Invalid key dialogue entrance.");
        }
        for (int i = 1; i <= count; ++i)
        {
            int line = reader.ReadByte(), first = reader.ReadByte(), second = reader.ReadByte();
            int next = reader.ReadByte(), alternate = reader.ReadByte();
            int end = i < gold ? gold - 1 : count;
            bool nextValid = next == 0 || (next > i && next <= end);
            bool lineValid = line > 0 && line <= lines && first == 0 && second == 0 && alternate == 0;
            bool choiceValid = line == 0 && first > 0 && first <= lines && second > 0 && second <= lines &&
                               next > i && alternate > i && alternate <= end && i != silver && i != gold;
            if (!nextValid || (!lineValid && !choiceValid))
                throw new InvalidDataException($"Invalid key dialogue step {i}.");
        }
    }
}

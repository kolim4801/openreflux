using CUE4Parse.FileProvider;
using CUE4Parse.UE4.Objects.UObject;
using Newtonsoft.Json.Linq;

namespace RefluxPack;

internal static class HandTiming
{
    private const string Root = "PUKEY_GODDESS_SHOT_TRICK/Content/Bacchus";
    private const string Widget = "WB_PlayerAnimation";
    private const string Cheer = "GA_MainGameState_Cheer";
    private const string Selected = "GA_MainGameState_SelectedGlassBoth";
    private const string DrinkFrames = "T2DArray_Player_Drink";
    private const string ToastFrames = "T2DArray_Player_Cheer";
    private const int HeaderBytes = 12;

    public static PackAsset? Import(DefaultFileProvider provider, string work)
    {
        bool previous = provider.ReadScriptData;
        try
        {
            provider.ReadScriptData = true;
            var widget = Exports(provider, "Art/UI/PlayerAnimation", Widget);
            var cheer = Exports(provider, "Gameplay/MainGame/State", Cheer);
            var selected = Exports(provider, "Gameplay/MainGame/State", Selected);
            var main = Code(cheer, $"ExecuteUbergraph_{Cheer}");
            var drink = FrameMap(provider, DrinkFrames, 12);
            var toast = FrameMap(provider, ToastFrames, 7);
            int toastMax = (int?)JObject.FromObject(widget.Single(a => a.Name == $"Default__{Widget}_C"))
                ["Properties"]?["MaxFrame"] ?? 0;
            int drinkSetting = Array.FindIndex(main, row => IsCall(row, "SetObjectPropertyByName") &&
                ((string?)Call(row)?["Parameters"]?[2]?["Value"]?["ObjectName"]) == $"Texture2DArray'{DrinkFrames}'");
            if (toastMax != toast.Length || drinkSetting < 0 || !IsCall(main[drinkSetting + 1], "SetIntPropertyByName") ||
                (string?)Call(main[drinkSetting + 1])?["Parameters"]?[1]?["Value"] != "MaxFrame" ||
                (int?)Call(main[drinkSetting + 1])?["Parameters"]?[2]?["Value"] != drink.Length)
                throw new InvalidDataException("Player texture frame maps disagree with their animation limits.");

            var timer = Code(widget, $"ExecuteUbergraph_{Widget}").Single(row => IsCall(row, "K2_SetTimerDelegate"));
            double period = (double?)Call(timer)?["Parameters"]?[1]?["Value"] ?? 0;
            int fps = period > 0 ? checked((int)Math.Round(1 / period)) : 0;
            if (fps is < 1 or > 60 || Math.Abs(period - 1.0 / fps) > .000005)
                throw new InvalidDataException("Unsupported original player animation cadence.");

            var begin = Code(selected, "K2_ActivateAbility").Single(row => IsCall(row, $"ExecuteUbergraph_{Selected}"));
            int selectedTarget = (int)begin["Parameters"]![0]!["Value"]!;
            var selectedMain = Code(selected, $"ExecuteUbergraph_{Selected}");
            int selectedJump = At(selectedMain, selectedTarget);
            var hold = selectedMain[At(selectedMain, (int)selectedMain[selectedJump]["CodeOffset"]!)];
            if (!IsCall(hold, "WaitDelay"))
                throw new InvalidDataException("No wait after both drinks are selected.");

            var sound = main.Skip(drinkSetting + 2).Single(row => IsCall(row, "Delay") && DelayTarget(row) is int target &&
                IsCall(main[At(main, target)], "PlaySE") &&
                (string?)Call(main[At(main, target)])?["Parameters"]?[1]?["Value"]?["ObjectName"] == "SoundWave'Drinking'");
            int apply = Array.FindIndex(main, row => row["Function"] is JValue name && (string?)name == "Apply Drink Player");
            if (apply < 2 || !IsCall(main[apply - 2], "Delay"))
                throw new InvalidDataException("No delay before applying the player's drink result.");
            var strong = Code(cheer, "IsFamDrinkStrong?").Single(row => IsCall(row, "GreaterEqual_IntInt"));
            if ((string?)Call(strong)?["Parameters"]?[0]?["Variable"]?["Property"]?["Name"] != "Drink Alcohol Sum Bartender")
                throw new InvalidDataException("Unexpected source for the strong reaction threshold.");

            byte[] header = [
                (byte)fps, DelayTicks(hold), DelayTicks(sound), DelayTicks(main[apply - 2]),
                (byte)toast.Length, (byte)drink.Length,
                checked((byte)((int?)Call(strong)?["Parameters"]?[1]?["Value"] ?? 0)), 0
            ];
            Validate(header, toast, drink);
            string path = Path.Combine(work, "hand-timing.bin");
            using var output = File.Create(path);
            output.Write("PHP1"u8);
            output.Write(header);
            output.Write(toast);
            output.Write(drink);
            Console.WriteLine($"Imported player timing at {fps} fps with {toast.Length} toast frames and {drink.Length} drink frames.");
            return new PackAsset(AssetKind.HandTiming, 0, "hand-timing.bin", 0, 0, path);
        }
        catch (Exception ex) when (OriginalAudio.ReadFailure(ex) || ex is ArgumentException or OverflowException or IndexOutOfRangeException)
        {
            Console.Error.WriteLine($"Warning: Original player timing: {ex.GetBaseException().Message.Split('\n', 2)[0]}");
            return null;
        }
        finally
        {
            provider.ReadScriptData = previous;
        }
    }

    private static CUE4Parse.UE4.Assets.Exports.UObject[] Exports(DefaultFileProvider provider, string directory, string name) =>
        provider.LoadPackage($"{Root}/{directory}/{name}.uasset").GetExports().ToArray();

    private static JObject[] Code(CUE4Parse.UE4.Assets.Exports.UObject[] assets, string name) =>
        (JObject.FromObject(assets.OfType<UFunction>().Single(row => row.Name == name))["ScriptBytecode"] as JArray)
            ?.OfType<JObject>().ToArray() ?? throw new InvalidDataException($"No timing instructions in {name}.");

    private static JToken? Call(JObject row) => row["Expression"] ?? row;

    private static bool IsCall(JObject row, string name) =>
        Call(row)?["Function"] is JObject f &&
        ((string?)f["ObjectName"])?.EndsWith($":{name}'", StringComparison.Ordinal) == true;

    private static int At(JObject[] code, int address)
    {
        int index = Array.FindIndex(code, row => (int?)row["StatementIndex"] == address);
        return index >= 0 ? index : throw new InvalidDataException($"Unrecognized player animation branch {address}.");
    }

    private static int? DelayTarget(JObject row) =>
        (int?)Call(row)?["Parameters"]?[2]?["Properties"]?.OfType<JObject>()
            .FirstOrDefault(node => (string?)node["Token"] == "EX_SkipOffsetConst")?["Value"];

    private static byte DelayTicks(JObject row)
    {
        double seconds = (double?)Call(row)?["Parameters"]?[1]?["Value"] ?? 0;
        // A scheduled event is delivered by the first completed 60 Hz tick after its delay.
        return checked((byte)Math.Ceiling(seconds * 60 - .0001));
    }

    private static byte[] FrameMap(DefaultFileProvider provider, string asset, int slices)
    {
        var map = Exports(provider, "Art/Character/Player/Media", asset)
            .Single(a => a.ExportType == "BCS_TextureArrayFrameMap");
        var property = map.Properties.Single(p => p.Name.Text == "FrameToSlice");
        var frameMap = (JObject.FromObject(property)["Tag"] as JArray)?.Values<int>().ToArray()
            ?? throw new InvalidDataException($"No frame-to-slice map for {asset}.");
        if (!frameMap.Distinct().Order().SequenceEqual(Enumerable.Range(0, slices)))
            throw new InvalidDataException($"Invalid source slices for {asset}.");
        return frameMap.Select(value => checked((byte)value)).ToArray();
    }

    private static void Validate(byte[] header, byte[] toast, byte[] drink)
    {
        if (header.Length != 8 || header[0] is < 1 or > 60 || header[1] is < 1 or > 120 ||
            header[2] == 0 || header[3] < header[2] || header[6] is < 1 or > 64 || header[7] != 0 ||
            toast.Length != header[4] || drink.Length != header[5] ||
            toast.Length is < 1 or > 64 || drink.Length is < 1 or > 64 ||
            header[3] * header[0] >= drink.Length * 60 ||
            toast.Any(i => i >= 7) || drink.Any(i => i >= 12))
            throw new InvalidDataException("Invalid imported player animation timings.");
    }

    public static void Verify(Stream pak, PakIndex index)
    {
        var entry = index.Entries.SingleOrDefault(item => item.Kind == AssetKind.HandTiming);
        if (entry == null) return;
        if (entry.Id != 0 || entry.Param0 != 0 || entry.Param1 != 0 || entry.Size < HeaderBytes)
            throw new InvalidDataException("Invalid hand timing entry.");
        pak.Position = checked((long)entry.Offset);
        using var reader = new BinaryReader(pak, System.Text.Encoding.UTF8, leaveOpen: true);
        if (!reader.ReadBytes(4).AsSpan().SequenceEqual("PHP1"u8))
            throw new InvalidDataException("Invalid hand timing signature.");
        byte[] header = reader.ReadBytes(8);
        if (entry.Size != (ulong)HeaderBytes + header[4] + header[5])
            throw new InvalidDataException("Invalid hand timing length.");
        Validate(header, reader.ReadBytes(header[4]), reader.ReadBytes(header[5]));
    }
}

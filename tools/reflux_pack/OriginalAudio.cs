using System.Buffers.Binary;
using System.ComponentModel;
using CUE4Parse.FileProvider;
using CUE4Parse.UE4.Assets.Exports.Sound;
using Newtonsoft.Json.Linq;

namespace RefluxPack;

internal static class OriginalAudio
{
    private const string AudioDirectory =
        "PUKEY_GODDESS_SHOT_TRICK/Content/Bacchus/Audio";
    private const string DecoderVariable = "OPENREFLUX_BINK_FFMPEG";

    // Original title and bar stem IDs match OpenReflux.FFI. Effects use 40 plus their event bit index.
    private static readonly (string Group, string Name, uint Id)[] Sources =
    [
        ("BGM", "bgm010", 33), ("BGM", "bgm080", 34),
        ("SE", "FocusButton", 40), ("SE", "ClickButton", 41), ("SE", "CancelSelected", 42),
        ("SE", "TakeTrickCard", 43), ("SE", "SelectGlass", 44), ("SE", "Drinking", 45),
        ("SE", "DrinkingReaction", 46), ("SE", "FemmeTrick_Rule", 47),
        ("ME", "me002", 48), ("ME", "me004", 49),
        ("SE", "CheersReaction", 50), ("SE", "SelectGlass", 51),
        ("SE", "FocusGlass", 52), ("SE", "PutGlass", 53),
        ("SE", "Trick_Lighter", 0x7_0001), ("SE", "Trick_IcePick", 0x7_0002),
        ("SE", "Trick_DemonBlessing", 0x7_0003), ("SE", "Cointoss", 0x7_0004),
        ("SE", "Trick_Doping", 0x7_0005), ("SE", "Trick_ResetShot", 0x7_0006),
        ("SE", "Trick_TwoHand", 0x7_0009), ("SE", "Trick_Bell", 0x7_000A),
        ("SE", "Trick_Hammer", 0x7_000B), ("SE", "T_PLAYER_PUKEYKISS_A_SE", 0x7_000C),
        ("SE", "BottleChange", 0x8_0001), ("SE", "RackDown", 0x8_0002),
        ("SE", "RoundStart", 0x8_0003), ("SE", "ChallengeBonus", 0x8_0004),
        ("SE", "SwitchPhase", 0x8_0005), ("SE", "Framein", 0x8_0006),
        ("SE", "FocusHand", 0x8_0007), ("SE", "ClickHand", 0x8_0008),
        ("SE", "RotateBoard", 0x8_0009), ("SE", "JudgeBottleSlotin", 0x8_000A),
        ("SE", "GainTP", 0x8_000B), ("SE", "Baccuhs_NumberUp_1", 0x8_000C),
        ("SE", "Baccuhs_NumberDown_1", 0x8_000D), ("SE", "GainCoins", 0x8_000E),
        ("SE", "LoseCoins", 0x8_000F), ("SE", "LevelUp", 0x8_0010),
        ("SE", "StatUp", 0x8_0011), ("SE", "OpenMenu", 0x8_0012),
        ("SE", "SwitchTab", 0x8_0013), ("SE", "Opendialog", 0x8_0014),
        ("SE", "Error", 0x8_0015), ("SE", "DoorBell", 0x8_0016),
        ("SE", "ClickButton_Important", 0x8_0017), ("SE", "SitDown", 0x8_0018),
        ("SE", "SearchFocus", 0x8_0019), ("SE", "Memo_Open", 0x8_001A),
        ("SE/Footstep", "Footstep_Bar_L", 0x8_001B), ("SE/Footstep", "Footstep_Bar_R", 0x8_001C),
        ("SE/Footstep", "Footstep_Toilet_L", 0x8_001D), ("SE/Footstep", "Footstep_Toilet_R", 0x8_001E),
        ("SE", "Playerlimit", 0x8_001F), ("SE", "PlayerVomit", 0x8_0020),
        ("SE", "ExtinguishLife", 0x8_0021), ("SE", "Trick_Check_Ignite", 0x8_0022),
        ("SE", "Trick_Breakthrough_Shatter", 0x8_0023), ("SE", "Trick_DemonBlessing_Effect", 0x8_0024),
        ("SE", "Trick_HeavenHell_Spirytus", 0x8_0025), ("SE", "Trick_HeavenHell_Water", 0x8_0026),
        ("SE", "Trick_MadnessBell_Fail", 0x8_0027), ("SE", "Cointoss_Decided", 0x8_0028),
        ("SE", "TrickCardServe", 0x8_0029), ("SE", "TrickCardError", 0x8_002A),
        ("SE", "LEVEL4_OVERKILL_PUKE_SE", 0x8_002B), ("SE", "Blackout", 0x8_002C),
        ("SE", "PlayerVomit_Toilet", 0x8_002D)
    ];

    public static List<PackAsset> Import(DefaultFileProvider provider, string work)
    {
        var assets = new List<PackAsset>();
        var decoded = new Dictionary<string, string?>(StringComparer.OrdinalIgnoreCase);
        var reactions = ReactionDialogue.Read(provider);
        foreach (var (group, name, id) in Sources.Concat(LevelMusic(provider)).Concat(reactions.Tracks))
        {
            string assetName = group == "Voice"
                ? FormattableString.Invariant($"reaction_{id - ReactionDialogue.AudioBase:000}.pcm")
                : id >= 0x8_0001u && id <= 0x8_002Du
                    ? FormattableString.Invariant($"sfx_{id - 0x8_0000u:00}.pcm")
                    : $"{name}.pcm";
            if (decoded.TryGetValue(name, out string? previous))
            {
                if (previous != null)
                    assets.Add(new PackAsset(AssetKind.AudioPcm, id, assetName, 48000, 2, previous));
                continue;
            }

            try
            {
                string output = DecodePcm(provider, group, name, work, 2);
                decoded.Add(name, output);
                assets.Add(new PackAsset(AssetKind.AudioPcm, id, assetName, 48000, 2, output));
            }
            catch (Exception ex) when (ex is KeyNotFoundException || ReadFailure(ex))
            {
                decoded.Add(name, null);
                string reason = ex.GetBaseException().Message.Split('\n', 2)[0].TrimEnd();
                Console.Error.WriteLine($"Warning: Original audio {group}/{name}: {reason} Use {DecoderVariable} for an FFmpeg build with Unreal Bink Audio (UEBA) support.");
            }
        }
        reactions.AddCueTable(assets, work);
        if (assets.Any(asset => asset.Kind == AssetKind.DialogueCues))
            assets.AddRange(ReactionSubtitles.Import(provider, reactions.Tracks.Select(track =>
                (track.Name, Track: checked((byte)(track.Id - ReactionDialogue.AudioBase)))), work));
        return assets;
    }

    internal static string DecodePcm(DefaultFileProvider provider, string group, string name, string work, int channels)
    {
        if (name.Length == 0 || !name.All(c => char.IsAsciiLetterOrDigit(c) || c is '_' or '-'))
            throw new InvalidDataException("Invalid audio asset name.");
        string input = Path.Combine(work, $"{name}.binka");
        string output = Path.Combine(work, $"{name}.pcm");
        string? configuredDecoder = Environment.GetEnvironmentVariable(DecoderVariable);
        string decoder = string.IsNullOrWhiteSpace(configuredDecoder) ? "ffmpeg" : configuredDecoder;
        try
        {
            var wave = provider.LoadPackage($"{AudioDirectory}/{group}/{name}.uasset")
                .GetExports().OfType<USoundWave>().Single();
            using (var stream = File.Create(input))
                WriteBink(wave, stream);
            MediaTool.Run(decoder,
                ["-nostdin", "-hide_banner", "-loglevel", "error", "-xerror", "-y",
                 "-f", "binka", "-i", input, "-map", "0:a:0", "-ar", "48000", "-ac",
                 channels.ToString(System.Globalization.CultureInfo.InvariantCulture),
                 "-c:a", "pcm_s16le", "-f", "s16le", output],
                rejectDiagnostics: true);
            ValidatePcm(input, output, channels);
            return output;
        }
        catch
        {
            File.Delete(output);
            throw;
        }
        finally
        {
            File.Delete(input);
        }
    }

    internal static bool ReadFailure(Exception ex) =>
        ex is IOException or InvalidDataException or InvalidOperationException or NotSupportedException or
          Win32Exception or Newtonsoft.Json.JsonException ||
        ex.GetType().Namespace?.StartsWith("CUE4Parse", StringComparison.Ordinal) == true;

    private static List<(string Group, string Name, uint Id)> LevelMusic(DefaultFileProvider provider)
    {
        const string directory = "PUKEY_GODDESS_SHOT_TRICK/Content/Bacchus/Gameplay/MainGame/Level";
        var entries = new List<(string Group, string Name, uint Id)>();
        const string director = "PUKEY_GODDESS_SHOT_TRICK/Content/Bacchus/Gameplay/Audio/BP_MainGame_AudioDirector.uasset";
        try
        {
            var defaults = provider.LoadPackage(director).GetExports()
                .First(asset => asset.Name == "Default__BP_MainGame_AudioDirector_C");
            var tag = defaults.Properties.FirstOrDefault(property => property.Name.Text == "LoseSearchBGM");
            string? sound = tag == null ? null : MusicName((string?)JObject.FromObject(tag)["Tag"]?["AssetPathName"]);
            if (sound != null)
                entries.Add(("BGM", sound, 35));
        }
        catch (Exception ex) when (ReadFailure(ex))
        {
            Console.Error.WriteLine($"Warning: Original post-defeat music routing: {ex.GetBaseException().Message.Split('\n', 2)[0].TrimEnd()}");
        }

        for (uint level = 1; level <= 5; level++)
        {
            string name = FormattableString.Invariant($"DA_GameLevel_{level:00}");
            try
            {
                var asset = provider.LoadPackage($"{directory}/{name}.uasset").GetExports().First();
                var thresholds = new HashSet<uint>();
                foreach (var tag in asset.Properties)
                {
                    if (tag.Name.Text == "BattleBGMByAlcohol" && JObject.FromObject(tag)["Tag"] is JArray tracks)
                    {
                        foreach (var track in tracks)
                        {
                            var minimum = (uint?)track["MinAlcohol"];
                            string? sound = MusicName((string?)track["Sound"]?["AssetPathName"]);
                            if (minimum is <= 255 && sound != null && thresholds.Add(minimum.Value))
                                entries.Add(("BGM", sound, 0x1_0000u + level * 256u + minimum.Value));
                        }
                    }
                    else if (tag.Name.Text == "SearchBGM")
                    {
                        string? sound = MusicName((string?)JObject.FromObject(tag)["Tag"]?["AssetPathName"]);
                        // The generic bar stem already has a slot for this track.
                        if (sound != null && !sound.Equals("bgm080", StringComparison.OrdinalIgnoreCase))
                            entries.Add(("BGM", sound, 0x2_0000u + level));
                    }
                }
            }
            catch (Exception ex) when (ReadFailure(ex))
            {
                Console.Error.WriteLine($"Warning: Original music routing {name}: {ex.GetBaseException().Message.Split('\n', 2)[0].TrimEnd()}");
            }
        }
        return entries;
    }

    private static string? MusicName(string? path)
    {
        const string prefix = "/Game/Bacchus/Audio/BGM/";
        if (path == null || !path.StartsWith(prefix, StringComparison.OrdinalIgnoreCase))
            return null;
        return Path.GetFileNameWithoutExtension(path);
    }

    private static void WriteBink(USoundWave wave, Stream output)
    {
        if (wave.RunningPlatformData is { } streaming && streaming.AudioFormat.Text == "BINKA")
        {
            foreach (var chunk in streaming.Chunks)
            {
                byte[] data = chunk.BulkData.Data ?? throw new InvalidDataException("A streamed BINKA chunk has no bulk data.");
                if (chunk.AudioDataSize < 0 || chunk.AudioDataSize > data.Length)
                    throw new InvalidDataException("Invalid streamed BINKA chunk length.");
                ReadOnlySpan<byte> payload = data.AsSpan(0, chunk.AudioDataSize);
                output.Write(payload[SeekTableLength(payload)..]);
            }
        }
        else if (wave.CompressedFormatData?.Formats is { } formats)
        {
            foreach (var (format, bulk) in formats)
            {
                if (format.Text != "BINKA" || bulk.Data is not { Length: > 0 } data)
                    continue;
                output.Write(data);
                break;
            }
        }
        if (output.Length == 0)
            throw new InvalidDataException("The sound asset has no BINKA stream.");
    }

    private static int SeekTableLength(ReadOnlySpan<byte> chunk)
    {
        if (!chunk.StartsWith("SEEK"u8))
            return 0;
        if (chunk.Length < 5)
            throw new InvalidDataException("Truncated BINKA seek table header.");

        // Even spacing stores a frame interval and starting frame before its offsets.
        // Uneven spacing stores offset deltas, the first frame and then time deltas.
        if (chunk[4] == 0)
            return SkipDeltas(chunk, 11);
        if (chunk[4] == 1)
            return SkipDeltas(chunk, SkipDeltas(chunk, 5) + 4);
        throw new InvalidDataException($"Unsupported BINKA seek table version {chunk[4]}.");
    }

    private static int SkipDeltas(ReadOnlySpan<byte> chunk, int offset)
    {
        if (offset > chunk.Length - 4)
            throw new InvalidDataException("Truncated BINKA seek table.");
        int count = BinaryPrimitives.ReadInt32LittleEndian(chunk[offset..]);
        if (count < 0 || count > (chunk.Length - offset - 4) / 2)
            throw new InvalidDataException("Invalid BINKA seek table length.");
        return offset + 4 + 2 * count;
    }

    private static void ValidatePcm(string input, string output, int channels)
    {
        long length = new FileInfo(output).Length;
        int frameBytes = 2 * channels;
        if (length == 0 || length % frameBytes != 0)
            throw new InvalidDataException("Invalid PCM frame data.");

        using var source = File.OpenRead(input);
        Span<byte> header = stackalloc byte[16];
        source.ReadExactly(header);
        if (!header.StartsWith("ABEU"u8) || BinaryPrimitives.ReadUInt32LittleEndian(header[8..]) != 48000)
            return;
        uint frames = BinaryPrimitives.ReadUInt32LittleEndian(header[12..]);
        if (length != frameBytes * (long)frames)
            throw new InvalidDataException($"Decoded {length / frameBytes} frames, expected {frames} from the UEBA header.");
    }
}

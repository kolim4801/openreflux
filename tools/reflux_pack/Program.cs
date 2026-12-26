using System.Text.Json;

namespace RefluxPack;

internal static class Program
{
    private const string Usage = """
        Usage:
          reflux_pack --synthetic --output <pak> [--profile vim1s|1080p] [--video-codec h264|av1]
          reflux_pack --steam-dir <path> --output <pak> [--profile vim1s|1080p] [--video-codec h264|av1] [--usmap <file>] [--dump-toml <path>]
          reflux_pack --auto-steam --output <pak> [--profile vim1s|1080p] [--video-codec h264|av1] [--usmap <file>] [--dump-toml <path>]
          reflux_pack --steam-dir <path> --usmap <file> --base-pak <pak> --output <pak>
          reflux_pack --auto-steam --usmap <file> --base-pak <pak> --output <pak>
          reflux_pack --verify <pak>
          reflux_pack --inspect-profile <GameData.sav> [--steam-dir <path> --usmap <file>] [--profile-out <newfile>]
            Active bar offers require both --steam-dir and --usmap.
          reflux_pack --inspect-search-save <GameData.sav> [--steam-dir <path> --usmap <file> [--reference-out <newfile>]]
          reflux_pack --help
        """;

    private static int Main(string[] args)
    {
        try
        {
            bool synthetic = false, autoSteam = false;
            string? steamDir = null, verify = null, output = null, profileName = null, usmap = null, dumpToml = null, basePak = null, videoCodec = null, searchSave = null, referenceOut = null;
            string? profileOut = null;
            var seen = new HashSet<string>(StringComparer.Ordinal);
            for (int i = 0; i < args.Length; i++)
            {
                string option = args[i];
                if (!seen.Add(option))
                    throw new ArgumentException($"Duplicate option: {option}");
                if (option == "--help")
                {
                    if (args.Length != 1)
                        throw new ArgumentException("--help cannot be combined with other options.");
                    Console.WriteLine(Usage);
                    return 0;
                }
                if (option == "--synthetic")
                {
                    synthetic = true;
                    continue;
                }
                if (option == "--auto-steam")
                {
                    autoSteam = true;
                    continue;
                }
                if (option is not ("--steam-dir" or "--verify" or "--output" or "--profile" or "--usmap" or "--dump-toml" or
                    "--base-pak" or "--video-codec" or "--inspect-search-save" or "--inspect-profile" or "--reference-out" or "--profile-out"))
                    throw new ArgumentException($"Unknown option: {option}");
                if (++i >= args.Length || string.IsNullOrWhiteSpace(args[i]) || args[i].StartsWith("--", StringComparison.Ordinal))
                    throw new ArgumentException($"Missing value for {option}.");
                switch (option)
                {
                    case "--steam-dir": steamDir = args[i]; break;
                    case "--verify": verify = args[i]; break;
                    case "--inspect-profile":
                    case "--inspect-search-save":
                        if (searchSave != null) throw new ArgumentException("Specify only one save to inspect.");
                        searchSave = args[i];
                        break;
                    case "--profile-out": profileOut = args[i]; break;
                    case "--reference-out": referenceOut = args[i]; break;
                    case "--output": output = args[i]; break;
                    case "--profile": profileName = args[i]; break;
                    case "--usmap": usmap = args[i]; break;
                    case "--dump-toml": dumpToml = args[i]; break;
                    case "--base-pak": basePak = args[i]; break;
                    case "--video-codec": videoCodec = args[i]; break;
                }
            }

            if (profileOut != null && referenceOut != null)
                throw new ArgumentException("--profile-out and --reference-out are mutually exclusive.");
            if (searchSave != null)
            {
                if (synthetic || autoSteam || verify != null || output != null || profileName != null || basePak != null ||
                    dumpToml != null || videoCodec != null || (steamDir is null) != (usmap is null))
                    throw new ArgumentException("Inspect a save on its own or with both --steam-dir and --usmap.");
                var save = OriginalSearchSave.Read(searchSave);
                var catalog = steamDir is null ? null : OriginalSoulCatalog.Read(steamDir, usmap!, save);
                if (profileOut != null)
                    OriginalProfileTransfer.Write(profileOut, save, catalog, steamDir, usmap);
                if (referenceOut != null)
                {
                    if (catalog is null) throw new ArgumentException("--reference-out requires --steam-dir and --usmap.");
                    OriginalSearchReference.Write(referenceOut, save, catalog, steamDir!, usmap!);
                }
                Console.WriteLine(JsonSerializer.Serialize(new { Save = save, SoulMetadata = catalog?.Souls, SpotMetadata = catalog?.Spots },
                    new JsonSerializerOptions(JsonSerializerDefaults.Web) { WriteIndented = true }));
                return 0;
            }

            if (referenceOut != null || profileOut != null)
                throw new ArgumentException("Transfer output requires --inspect-profile or --inspect-search-save.");
            if ((synthetic ? 1 : 0) + (autoSteam ? 1 : 0) + (steamDir != null ? 1 : 0) + (verify != null ? 1 : 0) != 1)
                throw new ArgumentException("Specify exactly one mode: --synthetic, --auto-steam, --steam-dir, or --verify.");
            if (autoSteam)
            {
                steamDir = SteamDiscovery.FindGameDirectory();
                Console.WriteLine($"Discovered Steam install: {steamDir}");
            }
            if (basePak != null && (steamDir == null || usmap == null || profileName != null || dumpToml != null || videoCodec != null))
                throw new ArgumentException("--base-pak requires --steam-dir and --usmap and uses the existing pack's profile and codec.");
            if (verify != null)
            {
                if (output != null || profileName != null || usmap != null || dumpToml != null || videoCodec != null)
                    throw new ArgumentException("--verify cannot be combined with build options.");
                ReelBuilder.VerifyPak(verify);
                using var file = File.OpenRead(verify);
                var index = PakFormat.Read(file);
                var verifiedProfile = index.Flags.HasFlag(PakFlags.Profile1080p) ? VideoProfile.Hd : VideoProfile.Vim1s;
                Console.WriteLine($"Verified {index.Entries.Count} TOC entries, {index.Cues.Count} cues; ffprobe confirmed constant {verifiedProfile.Width}x{verifiedProfile.Height} resolution.");
                return 0;
            }
            if (output == null)
                throw new ArgumentException("--output is required when building a pak.");
            if (synthetic && (usmap != null || dumpToml != null))
                throw new ArgumentException("--usmap and --dump-toml require --steam-dir.");
            var profile = profileName switch
            {
                null or "vim1s" => VideoProfile.Vim1s,
                "1080p" => VideoProfile.Hd,
                _ => throw new ArgumentException("--profile must be vim1s or 1080p.")
            };

            bool av1 = videoCodec switch
            {
                null or "h264" => false,
                "av1" => true,
                _ => throw new ArgumentException("--video-codec must be h264 or av1.")
            };
            using var work = new WorkDirectory();
            if (basePak != null)
            {
                var (props, handFrames, audioClips) = LocalAssetUpdate.UpdatePack(basePak, output, steamDir!, usmap!, work.Path);
                Console.WriteLine($"Imported {props} original bar props, {handFrames} player hand frames and {audioClips} original audio clips into {output}.");
                return 0;
            }

            PakFlags flags;
            List<SourceClip> clips;
            List<PackAsset> assets;
            if (synthetic)
                SyntheticFixtures.Build(work.Path, profile, out flags, out clips, out assets);
            else
                UeExtractor.Extract(steamDir!, work.Path, profile, usmap, dumpToml, out flags, out clips, out assets);
            if (av1) flags |= PakFlags.Av1;
            var cues = ReelBuilder.Build(clips, profile, work.Path, assets, av1);
            PakFormat.Write(output, flags, assets, cues);
            Console.WriteLine($"Wrote {output}: {assets.Count} TOC entries, {cues.Count} cues, {profile.Width}x{profile.Height}.");
            return 0;
        }
        catch (Exception ex)
        {
            Console.Error.WriteLine($"Error: {ex.Message}");
            return 1;
        }
    }
}

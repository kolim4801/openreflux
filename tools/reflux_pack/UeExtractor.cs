using System.Collections;
using System.Reflection;
using System.Text;
using CUE4Parse.FileProvider;
using CUE4Parse.UE4.Versions;
using CUE4Parse.UE4.Assets.Exports.Texture;
using CUE4Parse.UE4.Assets.Exports;
using CUE4Parse.MappingsProvider;
using CUE4Parse.MappingsProvider.Usmap;
using CUE4Parse_Conversion.Textures;
using CUE4Parse_Conversion;
using CUE4Parse_Conversion.Options;
using Newtonsoft.Json;

namespace RefluxPack;

internal static class UeExtractor
{
    public static DefaultFileProvider OpenProvider(string steamDir, string? usmapPath)
    {
        string root = Path.GetFullPath(steamDir);
        var candidates = new List<string>();
        if (Path.GetFileName(root.TrimEnd(Path.DirectorySeparatorChar, Path.AltDirectorySeparatorChar))
            .Equals("Paks", StringComparison.OrdinalIgnoreCase)) candidates.Add(root);
        candidates.Add(Path.Combine(root, "Content", "Paks"));
        candidates.Add(Path.Combine(root, "PUKEY_GODDESS_SHOT_TRICK", "Content", "Paks"));
        if (Directory.Exists(root))
            candidates.AddRange(Directory.EnumerateDirectories(root).OrderBy(x => x, StringComparer.OrdinalIgnoreCase)
                .Select(x => Path.Combine(x, "Content", "Paks")));
        string paks = candidates.FirstOrDefault(Directory.Exists)
            ?? throw new DirectoryNotFoundException($"Unreal Content/Paks directory not found under {root}.");
        var provider = new DefaultFileProvider(paks, SearchOption.AllDirectories,
            new VersionContainer(EGame.GAME_UE5_8), StringComparer.OrdinalIgnoreCase);
        if (usmapPath != null)
            provider.MappingsContainer = new FileUsmapTypeMappingsProvider(usmapPath);
        provider.Initialize();
        provider.Mount();
        return provider;
    }

    public static void Extract(string steamDir, string work, VideoProfile profile, string? usmapPath,
        string? dumpTomlPath, out PakFlags flags, out List<SourceClip> clips, out List<PackAsset> assets)
    {
        Directory.CreateDirectory(work);
        flags = profile.Width == 1920 ? PakFlags.Profile1080p : 0;
        clips = [];
        assets = [];
        var outputClips = clips;
        var outputAssets = assets;
        using var provider = OpenProvider(steamDir, usmapPath);
        var names = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        var counts = new Dictionary<AssetKind, uint>();
        var summaries = new SortedDictionary<string, object>(StringComparer.Ordinal);
        var strings = new SortedDictionary<string, object>(StringComparer.Ordinal);
        var movies = new SortedDictionary<string, string>(StringComparer.OrdinalIgnoreCase);

        void Add(AssetKind kind, string sourceName, string path, uint p0 = 0, uint p1 = 0)
        {
            uint id = counts.GetValueOrDefault(kind);
            counts[kind] = checked(id + 1);
            outputAssets.Add(new PackAsset(kind, id, CleanName(sourceName, names), p0, p1, path));
        }
        void ConvertAudio(string input, string sourceName)
        {
            string output = Path.Combine(work, $"audio_{counts.GetValueOrDefault(AssetKind.AudioPcm)}.pcm");
            string seconds = Path.GetExtension(input).Equals(".mp4", StringComparison.OrdinalIgnoreCase) ? "30" : "45";
            try
            {
                MediaTool.Ffmpeg("-i", input, "-map", "0:a:0", "-t", seconds, "-ar", "48000", "-ac", "2", "-f", "s16le", output);
                if (new FileInfo(output).Length == 0) throw new InvalidDataException("Empty decoded audio.");
            }
            catch
            {
                File.Delete(output);
                throw;
            }
            Add(AssetKind.AudioPcm, Path.GetFileNameWithoutExtension(sourceName) + ".pcm", output, 48000, 2);
        }

        foreach (var file in provider.Files.Values.OrderBy(f => AudioPriority(f.Path))
            .ThenBy(f => f.Path, StringComparer.OrdinalIgnoreCase).ThenBy(f => f.Path, StringComparer.Ordinal))
        {
            string name = file.Path;
            string stem = Path.GetFileNameWithoutExtension(name);
            string ext = Path.GetExtension(name).ToLowerInvariant();
            try
            {
                if (ext is ".mp4" or ".bik" or ".mov")
                {
                    if (!movies.ContainsKey(stem))
                    {
                        string path = Path.Combine(work, $"movie_{movies.Count}{ext}");
                        File.WriteAllBytes(path, provider.SaveAsset(file));
                        movies.Add(stem, path);
                    }
                    continue;
                }
                if (ext is ".ogg" or ".wav")
                {
                    if (AudioPriority(name) < 3 && counts.GetValueOrDefault(AssetKind.AudioPcm) < 32)
                    {
                        string input = Path.Combine(work, $"audio_source_{counts.GetValueOrDefault(AssetKind.AudioPcm)}{ext}");
                        File.WriteAllBytes(input, provider.SaveAsset(file));
                        ConvertAudio(input, name);
                    }
                    continue;
                }
                if (ext != ".uasset") continue;
                object? package = LoadPackage(provider, file, name);
                if (package == null) continue;
                foreach (object export in Exports(package))
                {
                    try
                    {
                        string type = export.GetType().Name;
                        if (export is UTexture2D texture && counts.GetValueOrDefault(AssetKind.Etc2Texture) < 16 &&
                            Matches(name, "card", "drink", "gui", "bar", "toilet", "room", "title") &&
                            !Matches(name, "spritesheet", "sprite_sheet", "atlas"))
                        {
                            var decoded = TextureDecoder.Decode(texture, new ExportOptions(), CancellationToken.None);
                            if (decoded == null) continue;
                            int width = Convert.ToInt32(Member(decoded, "Width"));
                            int height = Convert.ToInt32(Member(decoded, "Height"));
                            byte[]? data = Bytes(Member(decoded, "Data"));
                            if (width <= 0 || height <= 0 || data == null || data.Length != checked(width * height * 4))
                                throw new InvalidDataException("Decoded texture has no RGBA8 pixel data.");
                            if (width > 512 || height > 512)
                                while (width > 256 || height > 256) data = HalfTexture(data, ref width, ref height);
                            string output = Path.Combine(work, $"texture_{counts.GetValueOrDefault(AssetKind.Etc2Texture)}.etc2");
                            File.WriteAllBytes(output, Etc2Encoder.Encode(data, width, height));
                            Add(AssetKind.Etc2Texture, stem + ".etc2", output, (uint)width, (uint)height);
                        }
                        else if (type == "UStaticMesh" && counts.GetValueOrDefault(AssetKind.Mesh3D) < 8 &&
                            Matches(name, "bar", "toilet", "restroom", "room", "stool", "counter"))
                        {
                            string output = Path.Combine(work, $"mesh_{counts.GetValueOrDefault(AssetKind.Mesh3D)}.mesh");
                            var (vertices, indices) = WriteMesh(export, output);
                            Add(AssetKind.Mesh3D, stem + ".mesh", output, vertices, indices);
                        }
                        else if (type == "USoundWave" && AudioPriority(name) < 3 && counts.GetValueOrDefault(AssetKind.AudioPcm) < 32)
                        {
                            byte[]? audio = DecodeSound(export);
                            if (audio == null) throw new InvalidDataException("No decodable compressed sound data.");
                            string input = Path.Combine(work, $"sound_source_{counts.GetValueOrDefault(AssetKind.AudioPcm)}.bin");
                            File.WriteAllBytes(input, audio);
                            ConvertAudio(input, name);
                        }
                        else if (type is "UDataTable" or "UStringTable")
                        {
                            object value = Member(export, type == "UDataTable" ? "RowMap" : "StringTable") ?? export;
                            string json = JsonConvert.SerializeObject(value, Formatting.None,
                                new JsonSerializerSettings { ReferenceLoopHandling = ReferenceLoopHandling.Ignore });
                            value = JsonConvert.DeserializeObject(json) ?? json;
                            if (type == "UStringTable") strings[name] = value;
                            else summaries[name] = value;
                        }
                    }
                    catch (Exception ex) { Warn(name, ex); }
                }
            }
            catch (Exception ex) { Warn(name, ex); }
        }
        var canonical = new (uint Reel, uint Id, string Name, bool Loop)[]
        {
            (0,1,"T_FAM_STANDBY_A_TYPEA_01",true), (0,2,"T_FAM_STANDBY_A_TYPEB",true),
            (0,3,"T_FAM_STANDBY_A_TYPEC_01",true), (0,4,"T_FAM_BOW_A",false),
            (0,5,"T_FAM_SHUFFLE_A_TYPEB",false), (0,6,"T_FAM_CHEERS_A_TYPEA",false),
            (0,7,"T_FAM_DRINK_A_TYPEA_01",false), (0,8,"T_FAM_DRINK_A_KEY",false),
            (0,9,"T_FAM_RULE_CUTIN",false), (0,10,"T_FAM_RESULT_A_TYPEA_02",false),
            (0,11,"T_FAM_STANDBY_A_TYPEA_CLOSE",false), (0,12,"T_FAM_STANDBY_A_TYPEA_MABATAKI",false),
            (0,13,"T_FAM_CHEERS_A_TYPEB",false), (0,14,"T_FAM_STANDBY_A_TYPEC_03",true),
            (0,15,"T_FAM_STANDBY_A_TYPEA_03",true), (0,16,"T_FAM_STANDBY_A_TYPEB_02",true),
            (0,21,"T_PLAYER_LIGHTER_A",false), (0,22,"T_PLAYER_ICEPICK_A",false),
            (0,23,"T_PLAYER_PRAY_A",false), (0,24,"T_PLAYER_COINTOSS_A_01",false),
            (0,25,"T_PLAYER_DOPING_A",false), (0,26,"T_PLAYER_RESETSHOT_A",false),
            (0,27,"T_PLAYER_PRAY_SOUL_A",false), (0,28,"T_PLAYER_BLOODVOMIT_A",false),
            (0,29,"T_PLAYER_TWOHAND_A",false), (0,30,"T_PLAYER_BELL_A",false),
            (0,31,"T_PLAYER_HAMMER_A",false), (0,32,"T_PLAYER_PUKEYKISS_A",false),
            (0,33,"T_PLAYER_BLOODVOMIT_A",false),
            (0,256,"T_FAM_DRINK_A_TYPEA_02",false), (0,257,"T_FAM_DRINK_B_TYPEA_01",false),
            (0,258,"T_FAM_DRINK_B_TYPEA_02",false), (0,259,"T_FAM_DRINK_A_TYPEC_01",false),
            (0,260,"T_FAM_DRINK_A_TYPEC_02",false),
            (1,100,"T_PRERENDER_TITLE",true), (1,101,"T_PRERENDER_OP_JP",false),
            (1,102,"T_PRERENDER_OP_SC",false), (1,110,"T_SPECIALART_000",false),
            (1,111,"T_SPECIALART_010",false), (1,112,"T_SPECIALART_020",false),
            (1,113,"T_SPECIALART_030",false), (2,200,"T_PRERENDER_PUKEY_CORRIDO",false),
            (2,201,"T_PRERENDER_PUKEY",false), (2,202,"T_PRERENDER_TOILET_STAIRS",false),
            (2,203,"T_PRERENDER_TOILET_STAIRS_DEATH",false), (2,204,"T_PRERENDER_CORRIDO",false),
            (2,205,"T_PRERENDER_DOOR_OPEN",false), (2,206,"T_PRERENDER_PAINFUL",false)
        };
        foreach (var item in canonical)
            if (movies.TryGetValue(item.Name, out string? path))
                outputClips.Add(new SourceClip(item.Reel, item.Id, path, item.Loop));
        uint nextClip = 40;
        foreach (var movie in movies)
        {
            if (outputClips.Count >= 198) break; // Reserve two fallback cues.
            if (canonical.Any(c => c.Name.Equals(movie.Key, StringComparison.OrdinalIgnoreCase)) ||
                !Path.GetExtension(movie.Value).Equals(".mp4", StringComparison.OrdinalIgnoreCase) ||
                !Matches(movie.Key, "T_FAM_", "T_PLAYER_", "tabletop", "femme")) continue;
            outputClips.Add(new SourceClip(0, nextClip++, movie.Value, Matches(movie.Key, "STANDBY", "TITLE")));
        }
        if (movies.Count == 0) throw new InvalidDataException($"No movies found under {steamDir}.");
        for (uint reel = 0; reel < 3; reel++)
            if (!outputClips.Any(c => c.ReelId == reel))
            {
                uint id = reel == 0 ? 1u : reel == 1 ? 100u : 200u;
                outputClips.Add(new SourceClip(reel, id, outputClips.FirstOrDefault()?.Path ?? movies.First().Value));
            }
        if (counts.GetValueOrDefault(AssetKind.AudioPcm) == 0)
        {
            string[] preferred = ["T_PRERENDER_TITLE", "T_PRERENDER_OP_JP", "T_PRERENDER_PAINFUL",
                "T_SPECIALART_000", "T_PRERENDER_TOILET_STAIRS_DEATH", "T_PRERENDER_CORRIDO"];
            foreach (string stem in preferred.Union(movies.Keys, StringComparer.OrdinalIgnoreCase))
            {
                if (counts.GetValueOrDefault(AssetKind.AudioPcm) >= 6) break;
                if (!movies.TryGetValue(stem, out string? path) || !path.EndsWith(".mp4", StringComparison.OrdinalIgnoreCase))
                    continue;
                try { ConvertAudio(path, stem); }
                catch (Exception ex) { Warn(stem, ex); }
            }
        }
        if (counts.GetValueOrDefault(AssetKind.AudioPcm) == 0)
            for (int i = 0; i < 2; i++)
            {
                string path = Path.Combine(work, $"fallback_stem_{i}.pcm");
                MediaTool.Ffmpeg("-f", "lavfi", "-i", $"sine=f={220 + i * 110}:duration=2.0",
                    "-ar", "48000", "-ac", "2", "-f", "s16le", path);
                Add(AssetKind.AudioPcm, $"stem_{i}.pcm", path, 48000, 2);
            }
        if (movies.TryGetValue("T_PRERENDER_OP_JP", out string? opening))
        {
            string path = Path.Combine(work, "opening_audio.pcm");
            try
            {
                MediaTool.Ffmpeg("-i", opening, "-map", "0:a:0", "-ar", "48000", "-ac", "2", "-f", "s16le", path);
                if (new FileInfo(path).Length != 0)
                    outputAssets.Add(new PackAsset(AssetKind.AudioPcm, 32, "opening_audio.pcm", 48000, 2, path));
            }
            catch (Exception ex) { Warn("Opening film audio", ex); }
        }
        if (counts.GetValueOrDefault(AssetKind.Etc2Texture) == 0)
        {
            byte[] pixels = new byte[4 * 4 * 4];
            for (int i = 0; i < pixels.Length; i += 4) { pixels[i] = 128; pixels[i + 1] = 96; pixels[i + 2] = 72; pixels[i + 3] = 255; }
            string path = Path.Combine(work, "fallback.etc2");
            File.WriteAllBytes(path, Etc2Encoder.Encode(pixels, 4, 4));
            Add(AssetKind.Etc2Texture, "fallback.etc2", path, 4, 4);
        }
        while (counts.GetValueOrDefault(AssetKind.Mesh3D) < 3)
        {
            uint id = counts.GetValueOrDefault(AssetKind.Mesh3D);
            string path = Path.Combine(work, $"fallback_room_{id}.mesh");
            WriteFallbackMesh(path);
            Add(AssetKind.Mesh3D, new[] { "bar3d.mesh", "restroom3d.mesh", "room3d.mesh" }[id], path, 20, 30);
        }
        if (usmapPath != null)
        {
            outputAssets.AddRange(OriginalAudio.Import(provider, work));
            outputAssets.AddRange(BattleBanter.Import(provider, work));
            outputAssets.AddRange(BarDialogue.Import(provider, work, out var barClips));
            outputClips.AddRange(barClips);
            outputAssets.AddRange(SoulAcquisition.Import(provider, work, out var soulPrayer));
            if (soulPrayer != null)
            {
                outputClips.Add(soulPrayer);
                var prayers = KeyPrayers.Import(provider, work, out var keyClips);
                outputAssets.AddRange(prayers);
                outputClips.AddRange(keyClips);
            }
            outputAssets.AddRange(Prologue.Import(provider, profile, work, out var prologue));
            outputClips.AddRange(prologue);
            outputAssets.AddRange(PaintingScenes.Import(provider, work, out var paintings));
            outputClips.AddRange(paintings);
            if (ResultAnimation.Import(provider, profile, work, out var results) is { } resultTable)
            {
                outputAssets.Add(resultTable);
                outputClips.AddRange(results);
            }
            if (VictoryAnimation.Import(provider, profile, work, out var victoryClips) is { } victoryTable)
            {
                outputAssets.Add(victoryTable);
                outputAssets.AddRange(FirstVictory.Import(provider, profile, work, out var firstVictoryClips));
                outputClips.AddRange(victoryClips);
                outputClips.AddRange(firstVictoryClips);
            }
            if (ReactionFraming.Import(provider, work) is { } framing)
                outputAssets.Add(framing);
            if (DrunkProfiles.Import(provider, work) is { } profiles)
                outputAssets.Add(profiles);
            outputAssets.AddRange(BarProps.Import(provider, work));
            outputAssets.AddRange(BarLayout.Import(provider, work));
            outputAssets.AddRange(TrickCatalog.Import(provider, work));
            if (TrayArt.Import(provider,work) is { } trayArt)
                outputAssets.Add(trayArt);
            if (BarRabbits.Import(provider,work) is { } rabbits)
                outputAssets.Add(rabbits);
            if (PlayerProgression.Import(provider, work) is { } playerLevels)
                outputAssets.Add(playerLevels);
            outputAssets.AddRange(PlayerHands.Import(provider, work));
            outputAssets.AddRange(OriginalUiChrome.Import(provider, work));
            outputAssets.AddRange(UiExtras.Import(provider, work));
            outputAssets.AddRange(DuelEffects.Import(provider, work));
            outputAssets.AddRange(EndingScenes.Import(provider, profile, work, out var extraClips));
            outputClips.AddRange(extraClips);
            if (FamAnimChooser.Import(provider, work) is { } famChooser)
                outputAssets.Add(famChooser);
        }
        if (strings.Count > 0)
        {
            string path = Path.Combine(work, "localization.json");
            File.WriteAllText(path, JsonConvert.SerializeObject(strings, Formatting.Indented), new UTF8Encoding(false));
            Add(AssetKind.LocTable, "localization.json", path);
        }
        if (dumpTomlPath != null)
        {
            string? parent = Path.GetDirectoryName(Path.GetFullPath(dumpTomlPath));
            if (parent != null) Directory.CreateDirectory(parent);
            File.WriteAllText(dumpTomlPath, JsonConvert.SerializeObject(new { dataTables = summaries, stringTables = strings }, Formatting.Indented), new UTF8Encoding(false));
        }
        foreach (string rule in new[] { "classic_101.toml", "reflux_extended.toml" })
        {
            using Stream source = Assembly.GetExecutingAssembly().GetManifestResourceStream(rule)
                ?? throw new InvalidDataException($"Missing embedded ruleset {rule}.");
            string path = Path.Combine(work, rule);
            using (Stream destination = File.Create(path)) source.CopyTo(destination);
            Add(AssetKind.RulesetToml, rule, path);
        }
    }

    private static bool Matches(string name, params string[] terms) =>
        terms.Any(term => name.Contains(term, StringComparison.OrdinalIgnoreCase));

    private static int AudioPriority(string name)
    {
        string stem = Path.GetFileNameWithoutExtension(name);
        return stem.StartsWith("bgm", StringComparison.OrdinalIgnoreCase) ? 0 :
            stem.StartsWith("SYS_", StringComparison.OrdinalIgnoreCase) ||
            stem.StartsWith("EVE_", StringComparison.OrdinalIgnoreCase) ||
            stem.StartsWith("SE_", StringComparison.OrdinalIgnoreCase) ? 1 : 3;
    }

    internal static byte[] HalfTexture(byte[] source, ref int width, ref int height)
    {
        int w = Math.Max(1, (width + 1) / 2), h = Math.Max(1, (height + 1) / 2);
        byte[] result = new byte[checked(w * h * 4)];
        for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) for (int c = 0; c < 4; c++)
        {
            int sum = 0, count = 0;
            for (int dy = 0; dy < 2 && y * 2 + dy < height; dy++)
                for (int dx = 0; dx < 2 && x * 2 + dx < width; dx++)
                { sum += source[((y * 2 + dy) * width + x * 2 + dx) * 4 + c]; count++; }
            result[(y * w + x) * 4 + c] = (byte)(sum / count);
        }
        width = w; height = h; return result;
    }

    private static byte[]? DecodeSound(object sound)
    {
        var assembly = typeof(TextureDecoder).Assembly;
        foreach (string typeName in new[] { "CUE4Parse_Conversion.Sounds.SoundDecoder", "CUE4Parse_Conversion.Sounds.SoundExtensions" })
        {
            Type? type = assembly.GetType(typeName);
            if (type == null) continue;
            foreach (var method in type.GetMethods(BindingFlags.Public | BindingFlags.Static).Where(m => m.Name == "Decode"))
            {
                var parameters = method.GetParameters();
                if (parameters.Length == 0 || !parameters[0].ParameterType.IsInstanceOfType(sound)) continue;
                object?[] args = new object?[parameters.Length]; args[0] = sound;
                bool usable = true;
                for (int i = 1; i < args.Length; i++)
                {
                    if (parameters[i].IsOut) args[i] = null;
                    else if (parameters[i].ParameterType == typeof(bool)) args[i] = false;
                    else if (parameters[i].HasDefaultValue) args[i] = parameters[i].DefaultValue;
                    else { usable = false; break; }
                }
                if (!usable) continue;
                try
                {
                    object? result = method.Invoke(null, args);
                    byte[]? data = Bytes(result) ?? args.Skip(1).Select(Bytes).FirstOrDefault(b => b is { Length: > 0 });
                    if (data is { Length: > 0 }) return data;
                }
                catch (Exception) { }
            }
        }
        return FindAudio(sound);
    }

    private static void WriteFallbackMesh(string path)
    {
        // Floor and four walls, with inward-facing normals and independent UVs.
        float[][] faces = [
            [-4,0,-4, -4,0,4, 4,0,4, 4,0,-4, 0,1,0],
            [-4,0,-4, 4,0,-4, 4,3,-4, -4,3,-4, 0,0,1],
            [4,0,4, -4,0,4, -4,3,4, 4,3,4, 0,0,-1],
            [-4,0,4, -4,0,-4, -4,3,-4, -4,3,4, 1,0,0],
            [4,0,-4, 4,0,4, 4,3,4, 4,3,-4, -1,0,0]];
        using var writer = new BinaryWriter(File.Create(path));
        writer.Write(20u); writer.Write(30u);
        foreach (float[] face in faces)
            for (int i = 0; i < 4; i++)
            {
                for (int j = 0; j < 3; j++) writer.Write(face[i * 3 + j]);
                for (int j = 12; j < 15; j++) writer.Write(face[j]);
                float u = i is 1 or 2 ? 1 : 0, v = i >= 2 ? 1 : 0;
                writer.Write(u); writer.Write(v); writer.Write(u); writer.Write(v);
            }
        for (ushort i = 0; i < 5; i++)
            foreach (int index in new[] { 0, 1, 2, 0, 2, 3 }) writer.Write((ushort)(i * 4 + index));
    }

    private static string CleanName(string name, HashSet<string> used)
    {
        string clean = new(name.Select(c => c is >= ' ' and <= '~' && c != '/' && c != '\\' ? c : '_').ToArray());
        if (clean.Length == 0) clean = "asset";
        string candidate = clean[..Math.Min(28, clean.Length)];
        for (int i = 1; !used.Add(candidate); i++)
        {
            string suffix = "_" + i;
            candidate = clean[..Math.Min(clean.Length, 28 - suffix.Length)] + suffix;
        }
        return candidate;
    }

    private static object? Member(object? obj, string name) => obj?.GetType().GetProperty(name, BindingFlags.Public | BindingFlags.Instance)?.GetValue(obj)
        ?? obj?.GetType().GetField(name, BindingFlags.Public | BindingFlags.Instance)?.GetValue(obj);

    private static byte[]? Bytes(object? value) => value switch
    {
        byte[] b => b,
        ReadOnlyMemory<byte> m => m.ToArray(),
        Memory<byte> m => m.ToArray(),
        _ => null
    };

    private static object? LoadPackage(object provider, object file, string path)
    {
        foreach (var method in provider.GetType().GetMethods().Where(m => m.Name == "TryLoadPackage"))
        {
            var p = method.GetParameters();
            if (p.Length != 2 || !p[1].IsOut) continue;
            object? arg = p[0].ParameterType.IsInstanceOfType(file) ? file : p[0].ParameterType == typeof(string) ? path : null;
            if (arg == null) continue;
            object?[] args = [arg, null];
            if (method.Invoke(provider, args) is true) return args[1];
        }
        return null;
    }

    private static IEnumerable<object> Exports(object package)
    {
        var method = package.GetType().GetMethods().FirstOrDefault(m => m.Name == "GetExports" && !m.IsGenericMethod && m.GetParameters().Length == 0);
        if (method?.Invoke(package, null) is IEnumerable exports)
            foreach (object? export in exports) if (export != null) yield return export;
    }

    private static byte[]? FindAudio(object sound)
    {
        foreach (string name in new[] { "RawData", "CompressedData", "Data" })
        {
            object? value = Member(sound, name);
            byte[]? bytes = Bytes(value) ?? Bytes(Member(value, "Data"));
            if (bytes is { Length: > 0 }) return bytes;
        }
        return null;
    }

    private static (uint, uint) WriteMesh(object mesh, string path)
    {
        object? lod = Items(Member(Member(mesh, "RenderData"), "LODResources")).FirstOrDefault();
        object? buffers = Member(lod, "VertexBuffers") ?? lod;
        object? positions = Member(buffers, "PositionVertexBuffer");
        object? vertices = Member(buffers, "StaticMeshVertexBuffer") ?? Member(buffers, "VertexBuffer");
        object? indexBuffer = Member(lod, "IndexBuffer");
        var pos = Items(Member(positions, "Vertices") ?? Member(positions, "Data")).ToArray();
        var verts = Items(Member(vertices, "Vertices") ?? Member(vertices, "Data")).ToArray();
        var indices = Items(Member(indexBuffer, "Indices") ?? Member(indexBuffer, "Data")).Select(Convert.ToUInt32).ToArray();
        if (pos.Length == 0 || verts.Length != pos.Length || indices.Length == 0 || pos.Length > 65536 || indices.Any(i => i >= pos.Length || i > ushort.MaxValue))
            throw new InvalidDataException("LOD0 mesh buffers are unavailable or exceed 16-bit indices.");
        using var writer = new BinaryWriter(File.Create(path));
        writer.Write((uint)pos.Length); writer.Write((uint)indices.Length);
        for (int i = 0; i < pos.Length; i++)
        {
            WriteVector(writer, Member(pos[i], "Position") ?? pos[i], 3);
            WriteVector(writer, Member(verts[i], "Normal") ?? Member(verts[i], "TangentZ"), 3);
            var uvs = Items(Member(verts[i], "UV") ?? Member(verts[i], "UVs") ?? Member(verts[i], "TexCoords")).ToArray();
            WriteVector(writer, uvs.ElementAtOrDefault(0), 2);
            WriteVector(writer, uvs.ElementAtOrDefault(1) ?? uvs.ElementAtOrDefault(0), 2);
        }
        foreach (uint index in indices) writer.Write((ushort)index);
        return ((uint)pos.Length, (uint)indices.Length);
    }

    private static IEnumerable<object> Items(object? value)
    {
        if (value is IEnumerable items) foreach (object? item in items) if (item != null) yield return item;
    }

    private static void WriteVector(BinaryWriter writer, object? value, int dimensions)
    {
        if (value == null) throw new InvalidDataException("Missing mesh vertex attribute.");
        foreach (string axis in dimensions == 3 ? new[] { "X", "Y", "Z" } : new[] { "X", "Y" })
            writer.Write(Convert.ToSingle(Member(value, axis) ?? throw new InvalidDataException($"Missing vector component {axis}.")));
    }

    private static void Warn(string name, Exception ex) => Console.Error.WriteLine($"Warning: {name}: {ex.GetBaseException().Message}");
}

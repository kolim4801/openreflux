using System.IO;
using System.Reflection;
using System.Text;

namespace RefluxPack;

internal static class SyntheticFixtures
{
    public static void Build(string work, VideoProfile profile, out PakFlags flags,
        out List<SourceClip> clips, out List<PackAsset> assets)
    {
        flags = PakFlags.Synthetic | (profile.Width == 1920 ? PakFlags.Profile1080p : 0);
        clips = [];
        assets = [];
        Directory.CreateDirectory(work);

        int[] heights = [720, 704, 736];
        string[] videos = new string[heights.Length];
        for (int i = 0; i < heights.Length; i++)
        {
            videos[i] = Path.Combine(work, $"synthetic_{heights[i]}.mp4");
            MediaTool.Ffmpeg("-f", "lavfi", "-i", $"testsrc2=size=1280x{heights[i]}:rate=30:duration=1.5",
                "-an", "-c:v", "libx264", "-preset", "ultrafast", "-threads", "2", "-pix_fmt", "yuv420p", videos[i]);
        }
        uint[][] reelClips =
        [
            [1, 2, 3, .. Enumerable.Range(4, 11).Select(id => (uint)id),
                .. Enumerable.Range(21, 13).Select(id => (uint)id)],
            [100, 101, 110, 111, 112, 113],
            [200, 201, 202, 203]
        ];
        int clipIndex = 0;
        for (uint reel = 0; reel < reelClips.Length; reel++)
            foreach (uint id in reelClips[reel])
                clips.Add(new SourceClip(reel, id, videos[clipIndex++ % videos.Length],
                    id is 1 or 2 or 3 or 100 or 200));

        string[] textureNames = ["pandemonium_lightmap.etc2", "card_atlas.etc2", "ui_atlas.etc2"];
        const int size = 256;
        for (int texture = 0; texture < textureNames.Length; texture++)
        {
            byte[] rgba = new byte[size * size * 4];
            for (int y = 0; y < size; y++)
            for (int x = 0; x < size; x++)
            {
                int p = (y * size + x) * 4;
                int tile = ((x / 32) + (y / 32)) % 2;
                rgba[p] = (byte)(texture == 0 ? x : tile == 0 ? 210 : 45);
                rgba[p + 1] = (byte)(texture == 0 ? y : texture == 1 ? 80 + tile * 100 : 130);
                rgba[p + 2] = (byte)(texture == 0 ? 160 : texture == 1 ? 60 : 100 + tile * 100);
                rgba[p + 3] = 255;
            }
            string path = Path.Combine(work, textureNames[texture]);
            File.WriteAllBytes(path, Etc2Encoder.Encode(rgba, size, size));
            assets.Add(new PackAsset(AssetKind.Etc2Texture, (uint)texture, textureNames[texture], size, size, path));
        }

        string[] meshNames = ["bar3d_pandemonium.mesh", "restroom3d.mesh", "room3d_femme.mesh"];
        (float X, float Z, float Height)[] rooms = [(5, 4, 2.8f), (3, 3, 2.6f), (3, 3, 2.6f)];
        for (int i = 0; i < meshNames.Length; i++)
        {
            string path = Path.Combine(work, meshNames[i]);
            var vertices = new List<float[]>();
            var indices = new List<ushort>();
            void Quad((float X, float Y, float Z) a, (float X, float Y, float Z) b,
                (float X, float Y, float Z) c, (float X, float Y, float Z) d,
                float nx, float ny, float nz)
            {
                ushort start = (ushort)vertices.Count;
                (float X, float Y, float Z)[] points = [a, b, c, d];
                (float U, float V)[] uv = [(0, 0), (0, 1), (1, 1), (1, 0)];
                for (int j = 0; j < points.Length; j++)
                    vertices.Add([points[j].X, points[j].Y, points[j].Z, nx, ny, nz,
                        uv[j].U, uv[j].V, uv[j].U, uv[j].V]);
                indices.AddRange([start, (ushort)(start + 1), (ushort)(start + 2),
                    start, (ushort)(start + 2), (ushort)(start + 3)]);
            }

            var (x, z, height) = rooms[i];
            const float floor = -1.2f;
            float ceiling = floor + height;
            Quad((-x, floor, -z), (-x, floor, z), (x, floor, z), (x, floor, -z), 0, 1, 0);
            Quad((-x, ceiling, z), (-x, ceiling, -z), (x, ceiling, -z), (x, ceiling, z), 0, -1, 0);
            Quad((-x, floor, -z), (x, floor, -z), (x, ceiling, -z), (-x, ceiling, -z), 0, 0, 1);
            Quad((x, floor, z), (-x, floor, z), (-x, ceiling, z), (x, ceiling, z), 0, 0, -1);
            Quad((-x, floor, z), (-x, floor, -z), (-x, ceiling, -z), (-x, ceiling, z), 1, 0, 0);
            Quad((x, floor, -z), (x, floor, z), (x, ceiling, z), (x, ceiling, -z), -1, 0, 0);

            const float boxX = 0.6f, boxZ = 0.45f, top = -0.2f;
            Quad((-boxX, top, -boxZ), (-boxX, top, boxZ), (boxX, top, boxZ), (boxX, top, -boxZ), 0, 1, 0);
            Quad((boxX, floor, -boxZ), (-boxX, floor, -boxZ), (-boxX, top, -boxZ), (boxX, top, -boxZ), 0, 0, -1);
            Quad((-boxX, floor, boxZ), (boxX, floor, boxZ), (boxX, top, boxZ), (-boxX, top, boxZ), 0, 0, 1);
            Quad((-boxX, floor, -boxZ), (-boxX, floor, boxZ), (-boxX, top, boxZ), (-boxX, top, -boxZ), -1, 0, 0);
            Quad((boxX, floor, boxZ), (boxX, floor, -boxZ), (boxX, top, -boxZ), (boxX, top, boxZ), 1, 0, 0);

            using (var writer = new BinaryWriter(File.Create(path)))
            {
                writer.Write((uint)vertices.Count);
                writer.Write((uint)indices.Count);
                foreach (float[] vertex in vertices)
                    foreach (float component in vertex)
                        writer.Write(component);
                foreach (ushort index in indices)
                    writer.Write(index);
            }
            assets.Add(new PackAsset(AssetKind.Mesh3D, (uint)i, meshNames[i],
                (uint)vertices.Count, (uint)indices.Count, path));
        }

        for (int i = 0; i < 2; i++)
        {
            string name = $"stem_{i}.pcm";
            string path = Path.Combine(work, name);
            MediaTool.Ffmpeg("-f", "lavfi", "-i", $"sine=f={220 + i * 110}:duration=2.0",
                "-ar", "48000", "-ac", "2", "-f", "s16le", path);
            assets.Add(new PackAsset(AssetKind.AudioPcm, (uint)i, name, 48000, 2, path));
        }

        const string locName = "synthetic_strings.txt";
        string locPath = Path.Combine(work, locName);
        File.WriteAllText(locPath, "welcome=Welcome to the synthetic fixture\nplay=Play\nquit=Quit\n", new UTF8Encoding(false));
        assets.Add(new PackAsset(AssetKind.LocTable, 0, locName, 0, 0, locPath));

        string[] rules = ["classic_101.toml", "reflux_extended.toml"];
        for (int i = 0; i < rules.Length; i++)
        {
            string path = Path.Combine(work, rules[i]);
            using (Stream source = Assembly.GetExecutingAssembly().GetManifestResourceStream(rules[i])
                ?? throw new InvalidDataException($"Missing embedded ruleset {rules[i]}."))
            using (Stream destination = File.Create(path))
                source.CopyTo(destination);
            assets.Add(new PackAsset(AssetKind.RulesetToml, (uint)i, rules[i], 0, 0, path));
        }
    }
}

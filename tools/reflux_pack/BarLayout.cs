using System.Numerics;
using CUE4Parse.FileProvider;
using CUE4Parse.UE4.Assets.Exports;
using CUE4Parse.UE4.Assets.Exports.StaticMesh;
using CUE4Parse.UE4.Assets.Exports.Texture;
using CUE4Parse.UE4.Objects.UObject;
using CUE4Parse_Conversion.Dto;
using CUE4Parse_Conversion.Options;
using CUE4Parse_Conversion.Textures;
using Newtonsoft.Json.Linq;

namespace RefluxPack;

internal static class BarLayout
{
    private const int MaxBatches = 256;
    private const int MaxVertices = 65536;
    private const int MaxIndices = 600000;
    private const int MaxBytes = 96 * 1024 * 1024;
    private const int TextureSize = 512;
    private const int ArrayTextureSize = 256;

    private enum LayoutScene { Main, Entry, SearchPassage }
    private enum MirrorSurface { None, Glass, Frame }

    private record Surface(string Texture, Vector3 Tint, bool Masked, bool Unlit, bool Emissive,
                           bool HideDuringEntry = false, string? NormalTexture = null, float NormalStrength = 1,
                           MirrorSurface Mirror = MirrorSurface.None, bool GalleryLight = false, int SoulHintSlot = 0);
    private record Vertex(Vector3 Position, Vector3 Normal, float U, float V, bool ContactShadow);
    private record Part(Surface Surface, Batch Batch, (int X, int Z, int Y) Cell);

    private sealed class Batch
    {
        public readonly List<Vertex> Vertices = [];
        public readonly List<ushort> Indices = [];
    }

    public static List<PackAsset> Import(DefaultFileProvider provider, string work)
    {
        try
        {
            var bar = ImportLayout(provider, work, LayoutScene.Main);
            if (bar.Count > 0)
            {
                bar.AddRange(ImportEntry(provider, work));
                bar.AddRange(ImportSearchPassage(provider, work));
            }
            return bar;
        }
        catch (Exception ex) when (ex is IOException or InvalidOperationException or ArgumentException or OverflowException)
        {
            Console.Error.WriteLine($"Warning: Original bar layout: {ex.GetBaseException().Message}");
            return [];
        }
    }

    internal static List<PackAsset> ImportEntry(DefaultFileProvider provider, string work)
    {
        try
        {
            return ImportLayout(provider, work, LayoutScene.Entry);
        }
        catch (Exception ex) when (ex is IOException or InvalidOperationException or ArgumentException or OverflowException)
        {
            Console.Error.WriteLine($"Warning: Original prologue props: {ex.GetBaseException().Message}");
            return [];
        }
    }

    internal static List<PackAsset> ImportSearchPassage(DefaultFileProvider provider, string work)
    {
        try
        {
            return ImportLayout(provider, work, LayoutScene.SearchPassage);
        }
        catch (Exception ex) when (ex is IOException or InvalidOperationException or ArgumentException or OverflowException)
        {
            Console.Error.WriteLine($"Warning: Original search passage: {ex.GetBaseException().Message}");
            return [];
        }
    }

    private static Batch SimplifyBatch(Batch batch, LayoutSimplifier simplifier, bool decorative)
    {
        if (batch.Indices.Count <= 1800)
            return batch;
        var positions = new float[batch.Vertices.Count * 3];
        var attributes = new float[batch.Vertices.Count * 5];
        for (int i = 0; i < batch.Vertices.Count; ++i)
        {
            var vertex = batch.Vertices[i];
            positions[3 * i] = vertex.Position.X;
            positions[3 * i + 1] = vertex.Position.Y;
            positions[3 * i + 2] = vertex.Position.Z;
            attributes[5 * i] = vertex.Normal.X;
            attributes[5 * i + 1] = vertex.Normal.Y;
            attributes[5 * i + 2] = vertex.Normal.Z;
            attributes[5 * i + 3] = vertex.U;
            attributes[5 * i + 4] = vertex.V;
        }
        var indices = simplifier.Reduce(batch.Indices.Select(index => (uint)index).ToArray(), positions, attributes, decorative);
        var compact = new Batch();
        var remap = new Dictionary<uint, ushort>();
        foreach (uint index in indices)
        {
            if (!remap.TryGetValue(index, out ushort mapped))
            {
                mapped = checked((ushort)compact.Vertices.Count);
                remap.Add(index, mapped);
                compact.Vertices.Add(batch.Vertices[(int)index]);
            }
            compact.Indices.Add(mapped);
        }
        return compact;
    }

    private static List<PackAsset> ImportLayout(DefaultFileProvider provider, string work, LayoutScene scene)
    {
        bool entryOnly = scene == LayoutScene.Entry;
        bool searchPassage = scene == LayoutScene.SearchPassage;
        using var simplifier = LayoutSimplifier.Open();
        var batches = new Dictionary<(Surface Surface, int CellX, int CellZ, int CellY, bool Decorative), List<Batch>>();
        var navigation = scene == LayoutScene.Main ? new LayoutNavigation() : null;
        var collisionPlacements = new HashSet<(string Path, Matrix4x4 Transform)>();
        var meshes = new Dictionary<string, StaticMeshDto>();
        var loadedSurfaces = new Dictionary<string, Surface?>();
        var imported = new HashSet<string>();
        int placements = 0;
        BarLighting? lighting = null;
        BarSoulHints? hints = null;
        var (kind, name, description, required, layers) = scene switch
        {
            LayoutScene.Entry => (AssetKind.BarEntryProps, "bar-entry-props.b3d", "prologue props",
                new[] { "SM_GothicKnight01", "SM_GothicKnight_Sword01" }, new[] { "Light_Event000", "Opening_Env" }),
            LayoutScene.SearchPassage => (AssetKind.BarSearchPassage, "bar-search-passage.b3d", "search passage",
                new[] { "SM_Wall02", "SM_Door03" }, new[] { "Light_Search", "Opening_Env" }),
            _ => (AssetKind.BarLayout, "bar_layout.b3d", "bar layout",
                new[] { "SM_Floor01", "SM_Wall01", "SM_Table01", "SM_Shelf01" },
                new[] { "Env", "Prop", "InteractObject", "Light_Search" })
        };
        var sections = new HashSet<(string Mesh, Matrix4x4 Transform, int Slot, Surface Surface)>();
        foreach (string layer in layers)
        {
            bool passage = layer == "Opening_Env";
            string map = passage ? "Opening_Env" : $"MainGame_{layer}";
            var file = provider.Files.Values.SingleOrDefault(f =>
                f.Path.EndsWith($"/Maps/Sandbox/MainGame/LV_Sandbox_{map}.umap", StringComparison.Ordinal));
            if (file is null)
            {
                if (passage) continue;
                return [];
            }
            var exports = provider.LoadPackage(file).GetExports().ToArray();
            if (layer == "InteractObject")
                hints = BarSoulHints.Read(provider, exports);
            if (layer is "Light_Search" or "Light_Event000")
                lighting = BarLighting.Read(exports, description);
            if (scene != LayoutScene.Main && lighting is null)
                return [];
            // The passage uses the search rig, and draws only the two installed passage meshes.
            if (searchPassage && !passage)
                continue;

            foreach (var component in exports.Where(obj => obj.ExportType == "StaticMeshComponent"))
            {
                var meshRef = component.GetOrDefault<FPackageIndex>("StaticMesh");
                if (meshRef is null || meshRef.IsNull)
                    continue;

                if (((entryOnly && !passage) || searchPassage) && !required.Contains(meshRef.ResolvedObject?.Name.Text))
                    continue;

                if (component.GetOrDefault<bool>("bHiddenInGame"))
                    continue;

                var transform = WorldTransform(component);
                var position = transform.Translation;
                // The B1 stairwell and the off-map preview rooms have their own scene passes.
                if (position.X is < -810 or > 800 || position.Y is < -650 or > 250 ||
                    position.Z is < -90 or > 450 || !Matrix4x4.Invert(transform, out var inverse))
                    continue;

                var mesh = meshRef.Load<UStaticMesh>();
                string? meshPath = meshRef.ResolvedObject?.GetPathName();
                if (mesh is null || meshPath is null || mesh.Name == "Cube" ||
                    (mesh.Name == "Plane" && layer != "Light_Search"))
                    continue;

                if (!meshes.TryGetValue(meshPath, out var cached))
                {
                    cached = new StaticMeshDto(mesh, new ExportOptions());
                    meshes.Add(meshPath, cached);
                }

                var lod = cached.LODs.FirstOrDefault(l => l.Vertices.Length is > 0 and <= MaxVertices
                    && l.Indices.Length is > 0 and <= MaxIndices)
                    ?? cached.LODs.FirstOrDefault(l => l.Vertices.Length > 0 && l.Indices.Length is > 0 and <= MaxIndices);
                if (lod is null)
                    continue;

                if (navigation is not null && LayoutNavigation.IsCollider(mesh.Name) && collisionPlacements.Add((meshPath, transform)))
                {
                    var vertices = lod.Vertices.Select(v =>
                    {
                        var p = Vector3.Transform(new Vector3(v.Position.X, v.Position.Y, v.Position.Z), transform);
                        return new Vector3(p.X, p.Z, p.Y) * 0.01f;
                    }).ToArray();
                    navigation.Add(mesh.Name, vertices, lod.Indices);
                }

                int soulHintSlot = layer == "InteractObject" ? hints?.Slot(component) ?? 0 : 0;
                bool architecturalShadow = !entryOnly && layer == "Env" &&
                    mesh.Name is "SM_Pillar01" or "SM_Pillararch01" or "SM_Pillararch02" or "SM_Ceilingarch01";
                var overrides = component.GetOrDefault<FPackageIndex[]>("OverrideMaterials") ?? [];
                var normalTransform = Matrix4x4.Transpose(inverse);
                bool placed = false;
                foreach (var section in lod.Sections)
                {
                    int slot = section.MaterialIndex;
                    var material = slot >= 0 && slot < overrides.Length && overrides[slot] is { IsNull: false }
                        ? overrides[slot]
                        : slot >= 0 && slot < (mesh.StaticMaterials?.Length ?? 0)
                            ? mesh.StaticMaterials![slot].MaterialInterface : null;
                    if (material is null || material.IsNull || section.NumFaces == 0 || section.IsDisabled)
                        continue;

                    var materialPath = material.ResolvedObject?.GetPathName();
                    if (materialPath is null)
                        continue;
                    if (!loadedSurfaces.TryGetValue(materialPath, out var surface))
                    {
                        var source = material.Load<UObject>();
                        surface = MaterialSurface(source, (entryOnly && !passage) || source?.Name == "MI_Door02");
                        loadedSurfaces.Add(materialPath, surface);
                    }
                    if (surface is null)
                        continue;
                    if (soulHintSlot != 0)
                        surface = surface with { SoulHintSlot = soulHintSlot };
                    if (layer == "Env" && mesh.Name == "SM_Wall01" &&
                        material.ResolvedObject?.Name.Text == "MI_SRS_Env_Wall01_Concrete")
                        surface = surface with { GalleryLight = true };
                    if ((layer == "Prop" && mesh.Name == "SM_GothicKnight_Sword01") ||
                        (layer == "InteractObject" && mesh.Name == "SM_GothicKnight01"))
                        surface = surface with { HideDuringEntry = true };
                    if (!sections.Add((meshPath, transform, slot, surface)))
                        continue;
                    // Keep heavy ornaments in local batches so the renderer can cull them as the camera turns.
                    bool decorative = simplifier is not null && !LayoutNavigation.IsCollider(mesh.Name) &&
                        !mesh.Name.StartsWith("SM_Lamp", StringComparison.Ordinal) &&
                        !mesh.Name.StartsWith("SM_lightplane", StringComparison.Ordinal);
                    var batchKey = (surface, (int)MathF.Floor(position.X / 200f),
                        (int)MathF.Floor(position.Y / 200f), (int)MathF.Floor(position.Z / 200f), decorative);
                    if (!batches.TryGetValue(batchKey, out var group))
                        batches.Add(batchKey, group = []);

                    int elements = checked(section.NumFaces * 3);
                    int first = section.FirstIndex;
                    if (first < 0 || elements <= 0 || first > lod.Indices.Length - elements)
                        continue;
                    // Each large section is remapped in whole triangles to fit the 16-bit index buffers.
                    bool splitSection = lod.Vertices.Length > MaxVertices;
                    int chunk = splitSection ? MaxVertices / 3 * 3 : elements;
                    for (int offset = 0; offset < elements; offset += chunk)
                    {
                        int indexCount = Math.Min(chunk, elements - offset);
                        int maxNewVertices = splitSection ? indexCount : lod.Vertices.Length;
                        if (group.Count == 0 || group[^1].Vertices.Count + maxNewVertices > MaxVertices ||
                            group[^1].Indices.Count + indexCount > MaxIndices)
                            group.Add(new Batch());
                        var batch = group[^1];

                        var remap = new Dictionary<uint, ushort>();
                        foreach (uint index in lod.Indices.AsSpan(first + offset, indexCount))
                        {
                            if (!remap.TryGetValue(index, out ushort mapped))
                            {
                                var v = lod.Vertices[index];
                                var point = Vector3.Transform(new Vector3(v.Position.X, v.Position.Y, v.Position.Z), transform);
                                var normal = Vector3.TransformNormal(new Vector3(v.Normal.X, v.Normal.Y, v.Normal.Z), normalTransform);
                                if (normal.LengthSquared() > 0)
                                    normal = Vector3.Normalize(normal);
                                mapped = checked((ushort)batch.Vertices.Count);
                                remap.Add(index, mapped);
                                batch.Vertices.Add(new Vertex(
                                    new Vector3(point.X, point.Z, point.Y) * 0.01f,
                                    new Vector3(normal.X, normal.Z, normal.Y), v.Uv.U, v.Uv.V, architecturalShadow));
                            }
                            batch.Indices.Add(mapped);
                        }
                    }
                    placed = true;
                }
                if (placed)
                {
                    ++placements;
                    imported.Add(mesh.Name);
                }
            }
        }

        if (!required.All(imported.Contains))
            return [];

        string path = Path.Combine(work, name);
        var layersToWrite = batches.SelectMany(pair => pair.Value.Where(batch => batch.Indices.Count > 0)
            .Select(batch => new Part(pair.Key.Surface, simplifier is null || pair.Key.Surface.Emissive
                ? batch : SimplifyBatch(batch, simplifier, pair.Key.Decorative),
                (pair.Key.CellX, pair.Key.CellZ, pair.Key.CellY)))).ToArray();
        var textures = layersToWrite.Select(entry => entry.Surface.Texture).Distinct().ToArray();
        var textureSlots = textures.Select((asset, index) => (asset, index)).ToDictionary(x => x.asset, x => x.index);
        bool mobile = simplifier is not null;
        var drawBatches = GroupParts(layersToWrite, mobile);
        int count = drawBatches.Count;
        if (count is 0 or > MaxBatches || textures.Length is 0 or > MaxBatches)
            throw new InvalidDataException("Bar layout exceeds the native rendering budget.");

        using (var output = new BinaryWriter(File.Create(path)))
        {
            output.Write(mobile
                ? (lighting is null ? "B3M1"u8 : "B3M2"u8)
                : (lighting is null ? "B3D2"u8 : "B3D3"u8));
            output.Write(count);
            output.Write(textures.Length);
            foreach (string asset in textures)
            {
                var texture = EncodeTexture(provider, asset, mobile);
                output.Write(texture.Width);
                output.Write(texture.Height);
                output.Write(texture.Data);
            }
            foreach (var group in drawBatches)
            {
                output.Write(group.Sum(part => part.Batch.Vertices.Count));
                output.Write(group.Sum(part => part.Batch.Indices.Count));
                if (!mobile)
                {
                    var surface = group[0].Surface;
                    output.Write(textureSlots[surface.Texture]);
                    output.Write(Flags(surface));
                    WriteColor(output, surface.Tint);
                }
                foreach (var part in group)
                {
                    int flags = Flags(part.Surface);
                    int texture = textureSlots[part.Surface.Texture];
                    foreach (var vertex in part.Batch.Vertices)
                    {
                        output.Write(vertex.Position.X);
                        output.Write(vertex.Position.Y);
                        output.Write(vertex.Position.Z);
                        var surfaceLight = lighting is not null && !part.Surface.Unlit && !part.Surface.Emissive
                            ? lighting.Bake(vertex.Position, vertex.Normal) : vertex.Normal;
                        WriteColor(output, surfaceLight);
                        output.Write(vertex.U);
                        output.Write(vertex.V);
                        if (!mobile)
                            continue;
                        WriteColor(output, part.Surface.Tint);
                        output.Write((ushort)texture);
                        output.Write((ushort)flags);
                    }
                }
                int vertexOffset = 0;
                foreach (var part in group)
                {
                    foreach (ushort index in part.Batch.Indices)
                        output.Write(checked((ushort)(index + vertexOffset)));
                    vertexOffset += part.Batch.Vertices.Count;
                }
            }
            if (output.BaseStream.Length > MaxBytes)
                throw new InvalidDataException("Bar layout exceeds the native rendering budget.");
        }
        Console.WriteLine($"Imported {description}: {placements} placed components, {imported.Count} meshes, {count} draw batches, {textures.Length} textures, "
            + $"{layersToWrite.Sum(entry => entry.Batch.Indices.Count / 3)} triangles.");
        var layout = new PackAsset(kind, 0, name, (uint)count, 0, path);
        if (searchPassage)
            return [layout];
        if (entryOnly)
        {
            var entry = new List<PackAsset> { layout };
            var maps = layersToWrite.GroupBy(part => part.Surface.Texture)
                .ToDictionary(group => group.Key, group => group.Select(part => part.Surface.NormalTexture).Distinct().ToArray());
            if (lighting is not null && maps.Values.All(paths => paths.Length == 1) &&
                BarEntrySurface.Import(provider, work, layout, textures.Select(t => maps[t][0]).ToArray(),
                    drawBatches.Select(group => group.SelectMany(part => part.Batch.Vertices)
                        .Select(vertex => (vertex.Position, vertex.Normal)).ToArray()).ToArray(), lighting, mobile) is { } detail)
                entry.Add(detail);
            return entry;
        }
        if (navigation?.Write(work, SearchCamera.Read(provider)) is not { } movement)
        {
            Console.Error.WriteLine("Warning: No traversable route covers the bar interaction points.");
            return [];
        }
        var assets = new List<PackAsset> { layout, movement };
        if (BarKeys.Import(provider, work) is { } keys) assets.Add(keys);
        if (hints is not null && BarSearchDraw.Import(provider, work) is { } draw)
            assets.Add(draw);
        if (hints is not null && layersToWrite.Any(part => part.Surface.SoulHintSlot != 0))
            assets.Add(hints.Write(work));
        if (BarFog.Import(provider, work) is { } fog)
            assets.Add(fog);
        if (BarFlames.Import(provider, work) is { } flames)
            assets.Add(flames);
        if (lighting is not null && BarShadows.Import(lighting, layout, work) is { } shadows)
            assets.Add(shadows);
        if (lighting is not null && BarGalleryLight.Import(lighting, layout, work,
                layersToWrite.Where(part => part.Surface.GalleryLight)
                    .SelectMany(part => part.Batch.Vertices).Select(v => (v.Position, v.Normal)).ToArray()) is { } galleryLight)
            assets.Add(galleryLight);
        if (DuelView.Import(provider,work) is { } duel)
            assets.Add(duel);
        if (BarStanding.Import(provider, work) is { } standing)
            assets.Add(standing);
        if (lighting is not null)
            ImportSceneLighting(provider, work, layout, drawBatches, mobile, assets);
        return assets;
    }

    internal static void VerifyExtraGeometry(Stream pak, PakIndex index, AssetKind kind)
    {
        var entry = index.Entries.SingleOrDefault(e => e.Kind == kind);
        if (entry is null) return;
        if (entry.Id != 0 || entry.Param0 is 0 or > 32 || entry.Param1 != 0 ||
            entry.Size is < 12 or > (16 * 1024 * 1024) ||
            !index.Entries.Any(e => e.Kind == AssetKind.BarLayout && e.Id == 0))
            throw new InvalidDataException($"Invalid {kind} layer.");
        pak.Position = checked((long)entry.Offset);
        using var reader = new BinaryReader(pak, System.Text.Encoding.UTF8, leaveOpen: true);
        var magic = reader.ReadBytes(4).AsSpan();
        if ((!magic.SequenceEqual("B3D3"u8) && !magic.SequenceEqual("B3M2"u8)) ||
            reader.ReadUInt32() != entry.Param0 || reader.ReadUInt32() is 0 or > 32)
            throw new InvalidDataException($"Invalid {kind} layout header.");
    }

    private static void ImportSceneLighting(DefaultFileProvider provider, string work,
        PackAsset layout, List<List<Part>> drawBatches, bool mobile, List<PackAsset> assets)
    {
        BarLighting? ReadLight(string layer, string scene)
        {
            var file = provider.Files.Values.SingleOrDefault(f =>
                f.Path.EndsWith($"/Maps/Sandbox/MainGame/LV_Sandbox_MainGame_{layer}.umap", StringComparison.Ordinal));
            return file is null ? null : BarLighting.Read(provider.LoadPackage(file).GetExports().ToArray(), scene);
        }
        var entry = ReadLight("Light_Event000", "prologue bar");
        var table = ReadLight("Light_MainGame_Backup", "prologue table");
        if (entry is null || table is null) return;
        var openingOccluders = BarShadows.ReadOccluders(layout.Path, opening: true);
        string path = Path.Combine(work, "prologue-lighting.bin");
        using var output = new BinaryWriter(File.Create(path));
        output.Write("BSL1"u8);
        using (var source = File.OpenRead(layout.Path))
            output.Write(PakFormat.CopyRange(source, null, (ulong)source.Length, new byte[128 * 1024]));
        output.Write((uint)drawBatches.Count);
        foreach (var group in drawBatches)
        {
            output.Write(group.Sum(part => part.Batch.Vertices.Count));
            foreach (var part in group)
            foreach (var vertex in part.Batch.Vertices)
            {
                var entranceLight = entry.Bake(vertex.Position, vertex.Normal, openingOccluders);
                if (vertex.ContactShadow && openingOccluders is not null)
                {
                    float occlusion = openingOccluders.ContactOcclusion(vertex.Position, vertex.Normal) / 127f;
                    entranceLight *= 1f - .72f * occlusion;
                }
                WriteLight(entranceLight);
                WriteLight(table.Bake(vertex.Position, vertex.Normal));
            }
        }
        assets.Add(new PackAsset(AssetKind.BarSceneLight, 0, "prologue-lighting.bin", 0, 0, path));
        var selected = drawBatches.Select(group => group.Any(part => part.Surface.NormalTexture is not null || part.Batch.Vertices.Any(vertex => vertex.ContactShadow))
            ? group.SelectMany(part => part.Batch.Vertices.Select(vertex =>
                new BarEntrySurface.SurfaceVertex(vertex.Position, vertex.Normal,
                    part.Surface.NormalTexture, part.Surface.NormalStrength, vertex.ContactShadow))).ToArray()
            : []).ToArray();
        if (BarEntrySurface.ImportSparse(provider, work, layout, selected, entry, openingOccluders, mobile) is { } surface)
            assets.Add(surface);

        void WriteLight(Vector3 rgb)
        {
            output.Write((byte)MathF.Round(Math.Clamp(rgb.X, 0, 1) * 255));
            output.Write((byte)MathF.Round(Math.Clamp(rgb.Y, 0, 1) * 255));
            output.Write((byte)MathF.Round(Math.Clamp(rgb.Z, 0, 1) * 255));
            output.Write((byte)255);
        }
    }

    private static int Flags(Surface surface) =>
        (surface.Masked ? 1 : 0) | (surface.Unlit ? 2 : 0) | (surface.Emissive ? 4 : 0) |
        (surface.HideDuringEntry ? 8 : 0) | (surface.GalleryLight ? 64 : 0) | (surface.SoulHintSlot == 0 ? 0 : 128 | ((surface.SoulHintSlot - 1) << 8)) | (surface.Mirror switch
        {
            MirrorSurface.Glass => 16,
            MirrorSurface.Frame => 32,
            _ => 0
        });

    private static void WriteColor(BinaryWriter output, Vector3 tint)
    {
        output.Write(tint.X);
        output.Write(tint.Y);
        output.Write(tint.Z);
    }

    private static List<List<Part>> GroupParts(Part[] parts, bool mobile)
    {
        if (!mobile)
            return parts.Select(part => new List<Part> { part }).ToList();
        var groups = new List<List<Part>>();
        foreach (var cell in parts.GroupBy(part => part.Cell))
        {
            var group = new List<Part>();
            int vertices = 0, indices = 0;
            foreach (var part in cell)
            {
                if (vertices + part.Batch.Vertices.Count > MaxVertices ||
                    indices + part.Batch.Indices.Count > MaxIndices)
                {
                    groups.Add(group);
                    group = [];
                    vertices = indices = 0;
                }
                group.Add(part);
                vertices += part.Batch.Vertices.Count;
                indices += part.Batch.Indices.Count;
            }
            groups.Add(group);
        }
        return groups;
    }

    internal static JToken? Property(UObject obj, string name)
    {
        var property = obj.Properties.FirstOrDefault(p => p.Name.Text == name);
        return property is null ? null : JObject.FromObject(property)["Tag"];
    }

    internal static Matrix4x4 WorldTransform(UObject component, int depth = 0)
    {
        static float Axis(JToken? value, string name, float fallback = 0) =>
            value?[name]?.Value<float>() ?? fallback;
        static Vector3 XYZ(JToken? value, float fallback) =>
            new(Axis(value, "X", fallback), Axis(value, "Y", fallback), Axis(value, "Z", fallback));

        var position = XYZ(Property(component, "RelativeLocation"), 0);
        var scale = XYZ(Property(component, "RelativeScale3D"), 1);
        var rotation = Property(component, "RelativeRotation");
        const float radians = MathF.PI / 180f;
        var (sp, cp) = MathF.SinCos(Axis(rotation, "Pitch") * radians);
        var (sy, cy) = MathF.SinCos(Axis(rotation, "Yaw") * radians);
        var (sr, cr) = MathF.SinCos(Axis(rotation, "Roll") * radians);
        var local = new Matrix4x4(
            scale.X * cp * cy, scale.X * cp * sy, scale.X * sp, 0,
            scale.Y * (sr * sp * cy - cr * sy), scale.Y * (sr * sp * sy + cr * cy), -scale.Y * sr * cp, 0,
            scale.Z * (-cr * sp * cy - sr * sy), scale.Z * (cy * sr - cr * sp * sy), scale.Z * cr * cp, 0,
            position.X, position.Y, position.Z, 1);
        var parent = component.GetOrDefault<FPackageIndex>("AttachParent")?.Load<UObject>();
        return parent is null || depth == 8 ? local : local * WorldTransform(parent, depth + 1);
    }

    private static Surface? MaterialSurface(UObject? material, bool readNormals)
    {
        string? texture = null, normal = null;
        Vector3? tint = null;
        float? normalStrength = null;
        var mirror = material?.Name switch
        {
            "MI_Mirror" => MirrorSurface.Glass,
            "MI_OvalMirrorFrame" => MirrorSurface.Frame,
            _ => MirrorSurface.None
        };
        bool masked = false;
        bool unlit = false;
        bool emissive = false;
        for (int depth = 0; material is not null && depth < 8; ++depth)
        {
            if (material.Name.Contains("Outline", StringComparison.OrdinalIgnoreCase))
                return null;
            masked |= material.Name.Contains("Masked", StringComparison.OrdinalIgnoreCase);
            unlit |= material.Name.Contains("Unlit", StringComparison.OrdinalIgnoreCase);
            if ((texture is null || (readNormals && normal is null)) &&
                Property(material, "TextureParameterValues") is JArray textures)
            {
                texture ??= textures.Where(t => t["ParameterInfo"]?["Name"]?.Value<string>()
                        is "Base Texture" or "Color Map" or "Base Color" or "BaseColor" or "Albedo" or "Texture")
                    .Select(t => InstalledTexture(t["ParameterValue"])).FirstOrDefault(path => path is not null);
                if (readNormals)
                    normal ??= textures.Where(t => t["ParameterInfo"]?["Name"]?.Value<string>()
                            is "Normal Texture" or "Normal Map")
                        .Select(t => InstalledTexture(t["ParameterValue"])).FirstOrDefault(path => path is not null);
            }
            if (readNormals && normalStrength is null &&
                Property(material, "ScalarParameterValues") is JArray scalars)
            {
                var value = scalars.FirstOrDefault(s => s["ParameterInfo"]?["Name"]?.Value<string>()
                    == "Normal Intensity")?["ParameterValue"]?.Value<float>();
                if (value is >= 0 and <= 1)
                    normalStrength = value;
            }
            if (tint is null && Property(material, "VectorParameterValues") is JArray colors)
            {
                emissive |= material.Name.Equals("bottlelight_Inst", StringComparison.OrdinalIgnoreCase);
                var value = colors.FirstOrDefault(c => c["ParameterInfo"]?["Name"]?.Value<string>()
                    is "Base Color Tint" or "Color Map Tint" || emissive &&
                    c["ParameterInfo"]?["Name"]?.Value<string>() == "Param")?["ParameterValue"];
                if (value is JObject color)
                    tint = new Vector3(color.Value<float>("R"), color.Value<float>("G"), color.Value<float>("B"));
            }
            // Cooked standalone materials can bind their base color without a texture parameter.
            if (texture is null && material.ExportType == "Material" &&
                material.Name.StartsWith("M_", StringComparison.Ordinal) &&
                Property(material, "ReferencedDefaultTextures") is JArray defaults)
            {
                string prefix = material.Name[2..] + "_";
                string[] candidates = defaults.Select(InstalledTexture).OfType<string>()
                    .Where(path =>
                    {
                        string name = path[(path.LastIndexOf('/') + 1)..path.LastIndexOf('.')];
                        return name.StartsWith(prefix, StringComparison.Ordinal) &&
                            name.EndsWith("_BaseColor", StringComparison.Ordinal);
                    }).Distinct().ToArray();
                if (candidates.Length == 1)
                    texture = candidates[0];
            }
            material = material.GetOrDefault<FPackageIndex>("Parent")?.Load<UObject>();
        }
        return texture is null && tint is null ? null :
            new Surface(texture ?? "", tint ?? Vector3.One, masked, unlit, emissive,
                NormalTexture: normal, NormalStrength: normalStrength ?? 1, Mirror: mirror);

        static string? InstalledTexture(JToken? value)
        {
            var path = (value as JObject)?["ObjectPath"]?.Value<string>();
            return path?.StartsWith("/Game/", StringComparison.Ordinal) == true && path.LastIndexOf('.') > 6 ? path : null;
        }
    }

    private static (int Width, int Height, byte[] Data) EncodeTexture(DefaultFileProvider provider, string asset, bool mobile)
    {
        int limit = mobile ? ArrayTextureSize : TextureSize;
        if (asset.Length == 0)
        {
            int side = mobile ? ArrayTextureSize : 4;
            return (side, side, Etc2Encoder.Encode(Enumerable.Repeat((byte)255, side * side * 4).ToArray(), side, side));
        }

        string package = asset[6..asset.LastIndexOf('.')];
        string path = $"PUKEY_GODDESS_SHOT_TRICK/Content/{package}.uasset";
        var texture = provider.LoadPackage(path).GetExports().OfType<UTexture2D>().Single();
        var decoded = TextureDecoder.Decode(texture, new ExportOptions(), CancellationToken.None);
        if (decoded is null || decoded.PixelFormat != EPixelFormat.PF_R8G8B8A8 ||
            decoded.Width <= 0 || decoded.Height <= 0 || decoded.Data.LongLength != 4L * decoded.Width * decoded.Height)
            throw new InvalidDataException($"Unable to decode the base color for {texture.Name}.");

        var (width, height, rgba) = (decoded.Width, decoded.Height, decoded.Data);
        while (width > limit || height > limit)
            rgba = UeExtractor.HalfTexture(rgba, ref width, ref height);
        if (!mobile || (width == limit && height == limit))
            return (width, height, Etc2Encoder.Encode(rgba, width, height));
        var layer = new byte[limit * limit * 4];
        for (int y = 0; y < limit; ++y)
            for (int x = 0; x < limit; ++x)
                rgba.AsSpan((y * height / limit * width + x * width / limit) * 4, 4)
                    .CopyTo(layer.AsSpan((y * limit + x) * 4, 4));
        return (limit, limit, Etc2Encoder.Encode(layer, limit, limit));
    }
}

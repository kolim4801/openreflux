using System.Numerics;

namespace RefluxPack;

internal sealed class BarShadows
{
    internal const int Width = 112, Height = 28, Depth = 64;
    private static readonly Vector3 Origin = new(-8.25f, -.40f, -6.65f);
    private static readonly Vector3 Size = new(16.5f, 4.7f, 9.6f);
    private const int HeaderSize = 36;

    private readonly record struct Triangle(Vector3 A, Vector3 AB, Vector3 AC, Vector3 Low, Vector3 High)
    {
        public Vector3 Center => (Low + High) * .5f;

        public bool Hit(Vector3 from, Vector3 direction, float nearLimit, float far)
        {
            var p = Vector3.Cross(direction, AC);
            float det = Vector3.Dot(AB, p);
            if (MathF.Abs(det) < 1e-7f)
                return false;
            var edge = from - A;
            var q = Vector3.Cross(edge, AB);
            float u = Vector3.Dot(edge, p) / det;
            float v = Vector3.Dot(direction, q) / det;
            float distance = Vector3.Dot(AC, q) / det;
            return u >= 0 && v >= 0 && u + v <= 1 && distance > nearLimit && distance < far;
        }
    }

    private readonly record struct Node(Vector3 Low, Vector3 High, int Start, int Count, int Left, int Right)
    {
        public bool Hit(Vector3 from, Vector3 inverse, float nearLimit, float far)
        {
            var a = (Low - from) * inverse;
            var b = (High - from) * inverse;
            var near = Vector3.Min(a, b);
            var end = Vector3.Max(a, b);
            return MathF.Max(nearLimit, MathF.Max(near.X, MathF.Max(near.Y, near.Z))) <=
                MathF.Min(far, MathF.Min(end.X, MathF.Min(end.Y, end.Z)));
        }
    }

    private readonly Triangle[] geometry;
    private readonly List<Node> tree = [];

    private BarShadows(Triangle[] triangles)
    {
        geometry = triangles;
        Subdivide(0, triangles.Length);
    }

    private int Subdivide(int start, int count)
    {
        var low = new Vector3(float.MaxValue);
        var high = new Vector3(float.MinValue);
        for (int i = start; i < start + count; ++i)
        {
            low = Vector3.Min(low, geometry[i].Low);
            high = Vector3.Max(high, geometry[i].High);
        }
        int node = tree.Count;
        tree.Add(default);
        if (count < 12)
        {
            tree[node] = new Node(low, high, start, count, -1, -1);
            return node;
        }
        var span = high - low;
        var axis = span.X >= span.Y && span.X >= span.Z ? Vector3.UnitX
            : span.Y >= span.Z ? Vector3.UnitY : Vector3.UnitZ;
        Array.Sort(geometry, start, count, Comparer<Triangle>.Create((a, b) =>
            Vector3.Dot(a.Center, axis).CompareTo(Vector3.Dot(b.Center, axis))));
        int half = count / 2;
        int left = Subdivide(start, half);
        int right = Subdivide(start + half, count - half);
        tree[node] = new Node(low, high, 0, 0, left, right);
        return node;
    }

    internal bool Blocked(Vector3 from, Vector3 direction, float far, float near = .19f)
    {
        static float Inverse(float axis) => 1 / (MathF.Abs(axis) >= 1e-8f ? axis : MathF.CopySign(1e-8f, axis));
        return Hits(0, from, direction, new Vector3(Inverse(direction.X), Inverse(direction.Y), Inverse(direction.Z)), near, far);
    }

    internal byte ContactOcclusion(Vector3 position, Vector3 normal)
    {
        float length = normal.LengthSquared();
        if (!(length > 1e-8f) || !float.IsFinite(length))
            return 0;
        normal /= MathF.Sqrt(length);
        var axis = MathF.Abs(normal.Y) < .9f ? Vector3.UnitY : Vector3.UnitX;
        var tangent = Vector3.Normalize(Vector3.Cross(axis, normal));
        var bitangent = Vector3.Cross(normal, tangent);
        var origin = position + normal * .006f;
        const int samples = 24;
        float blocked = 0;
        for (int i = 0; i < samples; ++i)
        {
            float radiusSquared = (i + .5f) / samples;
            float radius = MathF.Sqrt(radiusSquared);
            float angle = 2.39996323f * i;
            var direction = normal * MathF.Sqrt(1 - radiusSquared) +
                radius * (MathF.Cos(angle) * tangent + MathF.Sin(angle) * bitangent);
            if (Blocked(origin, direction, .14f, near: .007f))
                blocked += 1;
            else if (Blocked(origin, direction, .32f, near: .14f))
                blocked += .55f;
        }
        return (byte)MathF.Round(blocked * 127 / samples);
    }

    private bool Hits(int at, Vector3 from, Vector3 direction, Vector3 inverse, float near, float far)
    {
        var node = tree[at];
        if (!node.Hit(from, inverse, near, far))
            return false;
        if (node.Left >= 0)
            return Hits(node.Left, from, direction, inverse, near, far) ||
                Hits(node.Right, from, direction, inverse, near, far);
        for (int i = node.Start; i < node.Start + node.Count; ++i)
            if (geometry[i].Hit(from, direction, near, far))
                return true;
        return false;
    }

    internal static BarShadows? ReadOccluders(string path, bool opening)
    {
        var triangles = ReadGeometry(path, opening);
        return triangles.Length == 0 ? null : new BarShadows(triangles);
    }

    private static Triangle[] ReadGeometry(string path, bool opening)
    {
        using var reader = new BinaryReader(File.OpenRead(path));
        var magic = reader.ReadBytes(4);
        bool mobile = magic.AsSpan().SequenceEqual("B3M2"u8);
        if (!mobile && !magic.AsSpan().SequenceEqual("B3D3"u8))
            return [];
        int batches = reader.ReadInt32();
        int textures = reader.ReadInt32();
        if (batches is <= 0 or > 256 || textures is <= 0 or > 256)
            throw new InvalidDataException("Invalid shadow source layout.");
        for (int texture = 0; texture < textures; ++texture)
        {
            int w = reader.ReadInt32(), h = reader.ReadInt32();
            if (w is <= 0 or > 2048 || h is <= 0 or > 2048)
                throw new InvalidDataException("Invalid shadow source texture.");
            reader.BaseStream.Seek(((w + 3) / 4) * ((h + 3) / 4) * 16, SeekOrigin.Current);
        }
        var triangles = new List<Triangle>();
        int exclude = opening ? 15 : 7;
        for (int i = 0; i < batches; ++i)
        {
            int n = reader.ReadInt32(), elements = reader.ReadInt32();
            if (n is <= 0 or > 65536 || elements is <= 0 or > 600000 || elements % 3 != 0)
                throw new InvalidDataException("Invalid shadow source geometry.");
            int material = 0;
            if (!mobile)
            {
                reader.ReadUInt32();
                material = reader.ReadInt32();
                reader.BaseStream.Seek(12, SeekOrigin.Current);
            }
            var vertices = new (Vector3 Position, int Material)[n];
            for (int j = 0; j < n; ++j)
            {
                var point = new Vector3(reader.ReadSingle(), reader.ReadSingle(), reader.ReadSingle());
                if (mobile)
                {
                    reader.BaseStream.Seek(34, SeekOrigin.Current);
                    material = reader.ReadUInt16();
                }
                else
                    reader.BaseStream.Seek(20, SeekOrigin.Current);
                vertices[j] = (point, material);
            }
            for (int j = 0; j < elements; j += 3)
            {
                var a = vertices[reader.ReadUInt16()];
                var b = vertices[reader.ReadUInt16()];
                var c = vertices[reader.ReadUInt16()];
                // Masked foliage, decals, emissive planes and unlit surfaces do not block these probes.
                if (((a.Material | b.Material | c.Material) & exclude) != 0)
                    continue;
                var ab = b.Position - a.Position;
                var ac = c.Position - a.Position;
                if (Vector3.Cross(ab, ac).LengthSquared() < 1e-12f)
                    continue;
                var low = Vector3.Min(a.Position, Vector3.Min(b.Position, c.Position));
                var high = Vector3.Max(a.Position, Vector3.Max(b.Position, c.Position));
                triangles.Add(new Triangle(a.Position, ab, ac, low, high));
            }
        }
        if (reader.BaseStream.Position != reader.BaseStream.Length)
            throw new InvalidDataException("Unexpected shadow source layout data.");
        return triangles.ToArray();
    }

    internal static PackAsset? Import(BarLighting lighting, PackAsset layout, string work)
    {
        var geometry = ReadOccluders(layout.Path, opening: false);
        if (geometry is null)
            return null;
        var volume = new byte[Width * Height * Depth];
        var dimensions = new Vector3(Width, Height, Depth);
        Parallel.For(0, Depth, z =>
        {
            for (int y = 0; y < Height; ++y)
            for (int x = 0; x < Width; ++x)
            {
                var p = Origin + Size * (new Vector3(x + .5f, y + .5f, z + .5f) / dimensions);
                volume[(z * Height + y) * Width + x] = (byte)MathF.Round(255 * lighting.Shadow(p, geometry));
            }
        });
        if (volume.Min() == volume.Max())
            return null;
        using var model = File.OpenRead(layout.Path);
        uint crc = PakFormat.CopyRange(model, null, (ulong)model.Length, new byte[128 * 1024]);
        string path = Path.Combine(work, "bar-shadows.bin");
        using var writer = new BinaryWriter(File.Create(path));
        writer.Write("BSH1"u8);
        writer.Write(crc);
        writer.Write(Depth);
        foreach (var v in new[] { Origin, Size })
        {
            writer.Write(v.X);
            writer.Write(v.Y);
            writer.Write(v.Z);
        }
        writer.Write(volume);
        Console.WriteLine($"Baked {volume.Length} static light probes from {geometry.geometry.Length} opaque bar triangles.");
        return new PackAsset(AssetKind.BarShadows, 0, "bar-shadows.bin", Width, Height, path);
    }

    internal static void Verify(Stream pak, PakIndex index)
    {
        var entry = index.Entries.SingleOrDefault(e => e.Kind == AssetKind.BarShadows);
        if (entry is null)
            return;
        var layout = index.Entries.SingleOrDefault(e => e.Kind == AssetKind.BarLayout && e.Id == 0);
        if (layout is null || entry.Id != 0 || entry.Param0 != Width || entry.Param1 != Height ||
            entry.Size != HeaderSize + Width * Height * Depth)
            throw new InvalidDataException("Invalid bar shadow volume.");
        pak.Position = checked((long)entry.Offset);
        using var reader = new BinaryReader(pak, System.Text.Encoding.UTF8, leaveOpen: true);
        if (!reader.ReadBytes(4).AsSpan().SequenceEqual("BSH1"u8) || reader.ReadUInt32() != layout.Crc ||
            reader.ReadInt32() != Depth)
            throw new InvalidDataException("Bar shadows do not match the layout.");
        foreach (var v in new[] { Origin, Size })
            if (reader.ReadSingle() != v.X || reader.ReadSingle() != v.Y || reader.ReadSingle() != v.Z)
                throw new InvalidDataException("Invalid bar shadow bounds.");
    }
}

using System.Numerics;

namespace RefluxPack;

internal sealed class LayoutNavigation
{
    private const int Width = 164;
    private const int Height = 80;
    private const float Cell = 0.1f;
    private const float PlayerRadius = 0.20f;
    private static readonly Vector2 Origin = new(-8.2f, -5.6f);
    private readonly bool[] floor = new bool[Width * Height];
    private readonly bool[] solid = new bool[Width * Height];

    public static bool IsCollider(string mesh) => mesh is
        "SM_Floor01" or "SM_Wall01" or "SM_Wall03" or "SM_Backroom01" or "SM_Partition01" or
        "SM_Pillar01" or "SM_Pillararch01" or "SM_Pillararch02" or "SM_Door01" or "SM_Door02" or
        "SM_Table01" or "SM_Counterchair01" or "SM_Shelf01" or "SM_Chest1_A" or "SM_Locker01" or
        "SM_Sofa01" or "SM_GothicKnight01";

    public void Add(string mesh, Vector3[] vertices, uint[] indices)
    {
        if (mesh is "SM_Table01" or "SM_Counterchair01" or "SM_Shelf01" or "SM_Chest1_A" or
            "SM_Locker01" or "SM_Sofa01" or "SM_GothicKnight01")
        {
            var a = new Vector2(vertices.Min(v => v.X), vertices.Min(v => v.Z)) - new Vector2(PlayerRadius);
            var b = new Vector2(vertices.Max(v => v.X), vertices.Max(v => v.Z)) + new Vector2(PlayerRadius);
            foreach (var (index, point) in Cells(a, b))
                if (point.X >= a.X && point.X <= b.X && point.Y >= a.Y && point.Y <= b.Y)
                    solid[index] = true;
            return;
        }
        for (int i = 0; i + 2 < indices.Length; i += 3)
        {
            var a = vertices[indices[i]];
            var b = vertices[indices[i + 1]];
            var c = vertices[indices[i + 2]];
            if (mesh == "SM_Floor01")
            {
                if (MathF.Abs(a.Y) < 0.2f && MathF.Abs(b.Y) < 0.2f && MathF.Abs(c.Y) < 0.2f)
                    AddFloor(Project(a), Project(b), Project(c));
            }
            else
            {
                AddWallSlice(a, b, c, 0.40f);
                AddWallSlice(a, b, c, 0.95f);
                AddWallSlice(a, b, c, 1.45f);
            }
        }
    }

    private static Vector2 Project(Vector3 point) => new(point.X, point.Z);
    private static float Cross(Vector2 a, Vector2 b) => a.X * b.Y - a.Y * b.X;

    private void AddFloor(Vector2 a, Vector2 b, Vector2 c)
    {
        if (MathF.Abs(Cross(b - a, c - a)) < 0.00001f)
            return;
        foreach (var (index, p) in Cells(Vector2.Min(a, Vector2.Min(b, c)), Vector2.Max(a, Vector2.Max(b, c))))
        {
            float ab = Cross(b - a, p - a), bc = Cross(c - b, p - b), ca = Cross(a - c, p - c);
            if ((ab >= 0 && bc >= 0 && ca >= 0) || (ab <= 0 && bc <= 0 && ca <= 0))
                floor[index] = true;
        }
    }

    private void AddWallSlice(Vector3 a, Vector3 b, Vector3 c, float y)
    {
        Span<Vector2> intersections = stackalloc Vector2[3];
        int count = 0;
        if (Intersects(a, b, y)) intersections[count++] = Project(Vector3.Lerp(a, b, (y - a.Y) / (b.Y - a.Y)));
        if (Intersects(b, c, y)) intersections[count++] = Project(Vector3.Lerp(b, c, (y - b.Y) / (c.Y - b.Y)));
        if (Intersects(c, a, y)) intersections[count++] = Project(Vector3.Lerp(c, a, (y - c.Y) / (a.Y - c.Y)));
        if (count != 2)
            return;
        var start = intersections[0];
        var end = intersections[1];
        var axis = end - start;
        float length = axis.LengthSquared();
        if (length <= 0.000001f)
            return;
        var radius = new Vector2(PlayerRadius);
        foreach (var (index, point) in Cells(Vector2.Min(start, end) - radius, Vector2.Max(start, end) + radius))
        {
            float projection = Math.Clamp(Vector2.Dot(point - start, axis) / length, 0f, 1f);
            if (Vector2.DistanceSquared(point, start + projection * axis) <= PlayerRadius * PlayerRadius)
                solid[index] = true;
        }
    }

    private static bool Intersects(Vector3 a, Vector3 b, float y) => (a.Y <= y) != (b.Y <= y);

    private static IEnumerable<(int Index, Vector2 Center)> Cells(Vector2 min, Vector2 max)
    {
        var lo = (min - Origin) / Cell;
        var hi = (max - Origin) / Cell;
        for (int z = Math.Max(0, (int)MathF.Floor(lo.Y)); z <= Math.Min(Height - 1, (int)MathF.Floor(hi.Y)); ++z)
            for (int x = Math.Max(0, (int)MathF.Floor(lo.X)); x <= Math.Min(Width - 1, (int)MathF.Floor(hi.X)); ++x)
                yield return (z * Width + x, Origin + new Vector2(x + 0.5f, z + 0.5f) * Cell);
    }

    public PackAsset? Write(string work, SearchCamera? camera)
    {
        var reached = new byte[Width * Height];
        var queue = new Queue<int>();
        int start = (int)MathF.Floor(-Origin.Y / Cell) * Width + (int)MathF.Floor(-Origin.X / Cell);
        if (!floor[start] || solid[start])
            return null;
        reached[start] = 1;
        queue.Enqueue(start);
        while (queue.TryDequeue(out int index))
        {
            int x = index % Width, z = index / Width;
            if (x > 0) AddNeighbor(index - 1);
            if (x < Width - 1) AddNeighbor(index + 1);
            if (z > 0) AddNeighbor(index - Width);
            if (z < Height - 1) AddNeighbor(index + Width);
        }

        // Port interactions use approach points inside the visible room.
        Vector2[] wanted = [new(0, -0.22f), new(-0.08f, 0.68f), new(2.6f, -0.63f),
            new(2, 0), new(-4.05f, 0.12f), new(5.58f, -1.02f)];
        var marks = new Vector2[wanted.Length];
        for (int i = 0; i < wanted.Length; ++i)
        {
            var point = wanted[i];
            var nearby = Cells(point - Vector2.One * 1.3f, point + Vector2.One * 1.3f)
                .Where(cell => reached[cell.Index] != 0)
                .OrderBy(cell => Vector2.DistanceSquared(point, cell.Center)).ToArray();
            if (nearby.Length == 0)
                return null;
            marks[i] = nearby[0].Center;
        }

        string path = Path.Combine(work, "bar_navigation.bnv");
        using var output = new BinaryWriter(File.Create(path));
        output.Write(camera is null ? "BNV1"u8 : "BNV2"u8);
        output.Write(Width);
        output.Write(Height);
        output.Write(Origin.X);
        output.Write(Origin.Y);
        output.Write(Cell);
        foreach (var mark in marks)
        {
            output.Write(mark.X);
            output.Write(mark.Y);
        }
        if (camera is not null)
        {
            output.Write(camera.WalkSpeed);
            output.Write(camera.EyeHeight);
            output.Write(camera.FieldOfView);
            Console.WriteLine($"Imported search camera: {camera.EyeHeight:F2} m eye height, {camera.FieldOfView:F1}° field of view, {camera.WalkSpeed:F2} m/s.");
        }
        output.Write(reached);
        Console.WriteLine($"Imported bar navigation: {reached.Count(cell => cell != 0)} walkable cells.");
        return new PackAsset(AssetKind.BarNavigation, 0, "bar_navigation.bnv", Width, Height, path);

        void AddNeighbor(int index)
        {
            if (!floor[index] || solid[index] || reached[index] != 0)
                return;
            reached[index] = 1;
            queue.Enqueue(index);
        }
    }
}

using System.Runtime.InteropServices;

namespace RefluxPack;

// Optional offline packer tool. The handheld runtime only reads the optimized mesh buffers.
internal sealed class LayoutSimplifier : IDisposable
{
    [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
    private delegate nuint SimplifyWithAttributes(
        [Out] uint[] output, uint[] indices, nuint count, float[] positions, nuint vertices,
        nuint positionStride, float[] attributes, nuint attributeStride, float[] weights,
        nuint attributeCount, IntPtr locked, nuint target, float error, uint options, IntPtr resultError);

    [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
    private delegate nuint SimplifyDecorative(
        [Out] uint[] output, uint[] indices, nuint count, float[] positions, nuint vertices,
        nuint stride, nuint target, float error, IntPtr resultError);

    [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
    private delegate void OptimizeVertexCache(
        [Out] uint[] output, uint[] indices, nuint count, nuint vertices);

    private readonly IntPtr library;
    private readonly SimplifyWithAttributes simplify;
    private readonly SimplifyDecorative simplifyDecorative;
    private readonly OptimizeVertexCache optimize;

    private LayoutSimplifier(IntPtr library, IntPtr callback, IntPtr decorative, IntPtr cache)
    {
        this.library = library;
        simplify = Marshal.GetDelegateForFunctionPointer<SimplifyWithAttributes>(callback);
        simplifyDecorative = Marshal.GetDelegateForFunctionPointer<SimplifyDecorative>(decorative);
        optimize = Marshal.GetDelegateForFunctionPointer<OptimizeVertexCache>(cache);
    }

    public static LayoutSimplifier? Open()
    {
        string? path = Environment.GetEnvironmentVariable("OPENREFLUX_MESHOPT_LIBRARY");
        if (string.IsNullOrWhiteSpace(path))
            return null;
        if (!NativeLibrary.TryLoad(Path.GetFullPath(path), out var library))
            throw new IOException($"Unable to load meshoptimizer at {path}.");
        if (NativeLibrary.TryGetExport(library, "meshopt_simplifyWithAttributes", out var callback) &&
            NativeLibrary.TryGetExport(library, "meshopt_simplifySloppy", out var decorative) &&
            NativeLibrary.TryGetExport(library, "meshopt_optimizeVertexCache", out var cache))
            return new LayoutSimplifier(library, callback, decorative, cache);
        NativeLibrary.Free(library);
        throw new IOException("The meshoptimizer library lacks the required simplification and cache APIs.");
    }

    public uint[] Reduce(uint[] indices, float[] positions, float[] attributes, bool decorative)
    {
        const int attributeCount = 5;
        int vertices = positions.Length / 3;
        float[] weights = [0.35f, 0.35f, 0.35f, 0.65f, 0.65f];
        var output = new uint[indices.Length];
        int target = decorative ? Math.Max(360, indices.Length / 39 * 3) : Math.Max(600, indices.Length / 15 * 3);
        nuint count = simplify(output, indices, (nuint)indices.Length, positions, (nuint)vertices,
            3 * sizeof(float), attributes, attributeCount * sizeof(float), weights, attributeCount,
            IntPtr.Zero, (nuint)target, 0.02f, 0, IntPtr.Zero);
        if (decorative && count > (nuint)(target * 2))
        {
            var reduced = new uint[indices.Length];
            nuint reducedCount = simplifyDecorative(reduced, indices, (nuint)indices.Length,
                positions, (nuint)vertices, 3 * sizeof(float), (nuint)target, 0.035f, IntPtr.Zero);
            if (reducedCount >= 3 && reducedCount < count)
            {
                output = reduced;
                count = reducedCount;
            }
        }
        if (count < 3 || count > (nuint)output.Length || count % 3 != 0)
            throw new InvalidDataException("Invalid meshoptimizer index count.");
        var reordered = new uint[(int)count];
        optimize(reordered, output, count, (nuint)vertices);
        return reordered;
    }

    public void Dispose() => NativeLibrary.Free(library);
}

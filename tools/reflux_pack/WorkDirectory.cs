namespace RefluxPack;

internal sealed class WorkDirectory : IDisposable
{
    public string Path { get; }
    private bool disposed;

    public WorkDirectory()
    {
        string name = "reflux_pack_" + Guid.NewGuid().ToString("N");
        try
        {
            string baseDir = Environment.GetEnvironmentVariable("TMPDIR") is { Length: > 0 } envTmp
                ? envTmp : System.IO.Path.GetTempPath();
            Path = Directory.CreateDirectory(System.IO.Path.Combine(baseDir, name)).FullName;
        }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException)
        {
            Path = Directory.CreateDirectory(System.IO.Path.Combine(System.IO.Path.GetTempPath(), name)).FullName;
        }
    }

    public void Dispose()
    {
        if (disposed)
            return;
        Directory.Delete(Path, recursive: true);
        disposed = true;
    }
}

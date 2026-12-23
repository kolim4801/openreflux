using System.Text.RegularExpressions;
using Microsoft.Win32;

namespace RefluxPack;

internal static class SteamDiscovery
{
    public static string FindGameDirectory()
    {
        var roots = new List<string>();
        string home = Environment.GetFolderPath(Environment.SpecialFolder.UserProfile);
        if (OperatingSystem.IsWindows())
        {
            AddRegistryRoot(roots, Registry.CurrentUser, @"Software\Valve\Steam", "SteamPath");
            AddRegistryRoot(roots, Registry.LocalMachine, @"SOFTWARE\WOW6432Node\Valve\Steam", "InstallPath");
            AddRegistryRoot(roots, Registry.LocalMachine, @"SOFTWARE\Valve\Steam", "InstallPath");
            roots.Add(@"C:\Program Files (x86)\Steam");
            roots.Add(@"C:\Program Files\Steam");
        }
        else if (OperatingSystem.IsMacOS())
            roots.Add(Path.Combine(home, "Library", "Application Support", "Steam"));
        else if (OperatingSystem.IsLinux())
        {
            roots.Add(Path.Combine(home, ".local", "share", "Steam"));
            roots.Add(Path.Combine(home, ".steam", "steam"));
            roots.Add(Path.Combine(home, ".var", "app", "com.valvesoftware.Steam", ".local", "share", "Steam"));
        }

        foreach (string root in roots.Where(Directory.Exists))
        {
            var libraries = new List<string> { root };
            string folders = Path.Combine(root, "steamapps", "libraryfolders.vdf");
            if (File.Exists(folders))
                libraries.AddRange(Values(File.ReadAllText(folders), "path"));

            foreach (string library in libraries)
            {
                string steamapps = Path.Combine(library, "steamapps");
                string manifest = Path.Combine(steamapps, "appmanifest_4150720.acf");
                var names = new List<string>();
                if (File.Exists(manifest))
                    names.AddRange(Values(File.ReadAllText(manifest), "installdir"));
                names.Add("PUKEY_GODDESS_SHOT_TRICK");
                foreach (string name in names)
                {
                    string game = Path.Combine(steamapps, "common", name);
                    if (Directory.Exists(Path.Combine(game, "PUKEY_GODDESS_SHOT_TRICK", "Content", "Paks")))
                        return game;
                }
            }
        }
        throw new DirectoryNotFoundException("Steam game installation not found. Install the game or specify its directory with --steam-dir.");
    }

    private static IEnumerable<string> Values(string text, string key) =>
        Regex.Matches(text, "\\\"" + Regex.Escape(key) + "\\\"\\s*\\\"((?:\\\\\\\\|[^\\\"])*)\\\"", RegexOptions.IgnoreCase)
            .Select(match => match.Groups[1].Value.Replace(@"\\", @"\"));

    [System.Runtime.Versioning.SupportedOSPlatform("windows")]
    private static void AddRegistryRoot(List<string> roots, RegistryKey hive, string path, string value)
    {
        using var key = hive.OpenSubKey(path);
        if (key?.GetValue(value) is string root && !string.IsNullOrWhiteSpace(root))
            roots.Add(root);
    }
}

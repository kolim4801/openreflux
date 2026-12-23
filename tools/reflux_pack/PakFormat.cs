using System.Text;

namespace RefluxPack;

internal enum AssetKind : uint
{
    VideoReel = 1, Etc2Texture, Mesh3D, AudioPcm, LocTable, RulesetToml, DialogueCues, SubtitleCoverage, DrunkProfiles, HandTiming, BarDialogueRoutes, BarDialogueText, BarDialogueVoice, BarMotion, BarLayout, BarNavigation, BarStanding, ReactionFraming, ResultAnimation, Prologue, PrologueText, BarSceneLight, PrologueWalk, BarFog, PrologueSpotlight, ProloguePresentation, TrickCatalog, TrickText, PlayerProgression, VictoryAnimation, FirstVictory, FirstVictoryText, DuelView, TrayArt, BarRabbits, BarShadows, BarFlames, BarEntryProps, BarEntrySurface, BarLayoutSurface, BarSearchPassage, BarGalleryLight, BarSoulHints, SoulAcquisition, BarSearchDraw, PaintingScenes, PaintingText, BarKeys, KeyPrayers, KeyDialogue, UiFont = 51, UiChrome = 52, EndingThumbs = 53, EndingPanels = 54, EndingScripts = 55, EndingText = 56, EndingVoices = 57, EndingSfx = 58, UiStrings = 59, SoulGhosts = 60, CreditsData = 61, DuelVfx = 62, FamCutIns = 63
    , BattleBanterTable = 64, BattleBanterText = 65, BattleBanterVoices = 66, FamAnimChooser = 67
}

[Flags]
internal enum PakFlags : uint
{
    Synthetic = 1, Profile1080p = 2, Av1 = 4
}

internal sealed record PackAsset(AssetKind Kind, uint Id, string Name, uint Param0, uint Param1, string Path);
internal sealed record TocEntry(AssetKind Kind, uint Id, ulong Offset, ulong Size, uint Param0, uint Param1,
    uint Crc, string Name);
internal sealed record VideoCue(uint ReelId, uint ClipId, ulong StartPts, ulong OutcomePts, ulong EndPts,
    ulong SpsPpsOffset, ulong IdrNalOffset, ulong EndByteOffset, uint Flags);
internal sealed record PakIndex(PakFlags Flags, IReadOnlyList<TocEntry> Entries, IReadOnlyList<VideoCue> Cues);

internal static class PakFormat
{
    private const int Page = 4096;
    private const int Record = 64;
    private const int NameBytes = 28;
    private const PakFlags KnownFlags = PakFlags.Synthetic | PakFlags.Profile1080p | PakFlags.Av1;

    public static void Write(string path, PakFlags flags, IReadOnlyList<PackAsset> assets, IReadOnlyList<VideoCue> cues)
    {
        if ((flags & ~KnownFlags) != 0 || assets.Count == 0)
            throw new InvalidDataException("Invalid pack flags or empty asset list.");
        path = Path.GetFullPath(path);
        Directory.CreateDirectory(Path.GetDirectoryName(path)!);
        string temporary = path + "." + Guid.NewGuid().ToString("N") + ".part";
        try
        {
            using (var file = new FileStream(temporary, FileMode.CreateNew, FileAccess.ReadWrite))
            using (var writer = new BinaryWriter(file, Encoding.ASCII, leaveOpen: true))
            using (var tables = new MemoryStream())
            using (var table = new BinaryWriter(tables, Encoding.ASCII, leaveOpen: true))
            {
                ulong tocOffset = Page;
                ulong tocBytes = checked((ulong)assets.Count * Record);
                ulong cueOffset = Align(tocOffset + tocBytes);
                ulong payloadOffset = Align(cueOffset + checked((ulong)cues.Count * Record));
                var keys = new HashSet<(AssetKind, uint)>();
                byte[] buffer = new byte[128 * 1024];

                foreach (var asset in assets)
                {
                    if (!Enum.IsDefined(asset.Kind) || !keys.Add((asset.Kind, asset.Id)))
                        throw new InvalidDataException($"Invalid or duplicate asset {asset.Kind}/{asset.Id}.");
                    byte[] name = EncodeName(asset.Name);
                    using var source = File.OpenRead(asset.Path);
                    if (source.Length == 0)
                        throw new InvalidDataException($"Empty payload for {asset.Name}.");

                    file.Position = checked((long)payloadOffset);
                    ulong size = (ulong)source.Length;
                    uint crc = CopyRange(source, file, size, buffer);
                    table.Write((uint)asset.Kind);
                    table.Write(asset.Id);
                    table.Write(payloadOffset);
                    table.Write(size);
                    table.Write(asset.Param0);
                    table.Write(asset.Param1);
                    table.Write(crc);
                    table.Write(name);
                    payloadOffset = Align(checked(payloadOffset + size));
                }

                foreach (var cue in cues)
                {
                    table.Write(cue.ReelId);
                    table.Write(cue.ClipId);
                    table.Write(cue.StartPts);
                    table.Write(cue.OutcomePts);
                    table.Write(cue.EndPts);
                    table.Write(cue.SpsPpsOffset);
                    table.Write(cue.IdrNalOffset);
                    table.Write(cue.EndByteOffset);
                    table.Write(cue.Flags);
                    table.Write(0u);
                }

                byte[] metadata = tables.ToArray();
                file.Position = (long)tocOffset;
                file.Write(metadata.AsSpan(0, checked((int)tocBytes)));
                file.Position = (long)cueOffset;
                file.Write(metadata.AsSpan((int)tocBytes));
                file.SetLength(checked((long)payloadOffset));
                file.Position = 0;
                writer.Write("RPK1"u8);
                writer.Write(1u);
                writer.Write((uint)flags);
                writer.Write((uint)assets.Count);
                writer.Write(tocOffset);
                writer.Write(tocBytes);
                writer.Write(cueOffset);
                writer.Write((uint)cues.Count);
                writer.Write(Crc32C.Compute(metadata));
                writer.Write(payloadOffset);
                writer.Write(0ul);
            }
            File.Move(temporary, path, overwrite: true);
        }
        finally
        {
            File.Delete(temporary);
        }
    }

    // Reads the index and checks every payload before returning any entry to the caller.
    public static PakIndex Read(Stream file)
    {
        using var reader = new BinaryReader(file, Encoding.ASCII, leaveOpen: true);
        file.Position = 0;
        if (!reader.ReadBytes(4).AsSpan().SequenceEqual("RPK1"u8) || reader.ReadUInt32() != 1)
            throw new InvalidDataException("Invalid RPK1 magic or version.");
        var flags = (PakFlags)reader.ReadUInt32();
        uint tocCount = reader.ReadUInt32();
        ulong tocOffset = reader.ReadUInt64();
        ulong tocBytes = reader.ReadUInt64();
        ulong cueOffset = reader.ReadUInt64();
        uint cueCount = reader.ReadUInt32();
        uint expectedCrc = reader.ReadUInt32();
        ulong total = reader.ReadUInt64();
        ulong reserved = reader.ReadUInt64();
        ulong cueBytes = (ulong)cueCount * Record;
        if (reserved != 0 || (flags & ~KnownFlags) != 0 || total != (ulong)file.Length ||
            total % Page != 0 || tocCount == 0 || tocBytes != (ulong)tocCount * Record)
            throw new InvalidDataException("Invalid RPK1 header fields.");

        CheckRange(tocOffset, tocBytes, total);
        CheckRange(cueOffset, cueBytes, total);
        var regions = new List<(ulong Start, ulong End)> { (tocOffset, tocOffset + tocBytes), (cueOffset, cueOffset + cueBytes) };
        byte[] buffer = new byte[128 * 1024];
        file.Position = (long)tocOffset;
        uint crc = CopyRange(file, null, tocBytes, buffer);
        file.Position = (long)cueOffset;
        crc = CopyRange(file, null, cueBytes, buffer, crc);
        if (crc != expectedCrc)
            throw new InvalidDataException("TOC/cue CRC-32C mismatch.");

        var entries = new List<TocEntry>();
        var keys = new HashSet<(AssetKind, uint)>();
        file.Position = (long)tocOffset;
        for (uint i = 0; i < tocCount; i++)
        {
            var kind = (AssetKind)reader.ReadUInt32();
            uint id = reader.ReadUInt32();
            ulong offset = reader.ReadUInt64();
            ulong size = reader.ReadUInt64();
            uint param0 = reader.ReadUInt32();
            uint param1 = reader.ReadUInt32();
            uint storedCrc = reader.ReadUInt32();
            byte[] name = reader.ReadBytes(NameBytes);
            int length = Array.IndexOf(name, (byte)0);
            if (length < 0)
                length = NameBytes;
            if (!Enum.IsDefined(kind) || !keys.Add((kind, id)) || size == 0 || length == 0 ||
                name.Take(length).Any(b => b is < 32 or > 126) || name.Skip(length).Any(b => b != 0))
                throw new InvalidDataException($"Invalid TOC entry {i}.");
            CheckRange(offset, size, total);
            regions.Add((offset, offset + size));
            entries.Add(new TocEntry(kind, id, offset, size, param0, param1, storedCrc,
                Encoding.ASCII.GetString(name, 0, length)));
        }

        ulong previousEnd = Page;
        foreach (var region in regions.OrderBy(r => r.Start).ThenBy(r => r.End))
        {
            if (region.Start < previousEnd)
                throw new InvalidDataException("Overlapping pak regions.");
            previousEnd = region.End;
        }

        var cues = new List<VideoCue>();
        var cueIds = new HashSet<(uint, uint)>();
        file.Position = (long)cueOffset;
        for (uint i = 0; i < cueCount; i++)
        {
            var cue = new VideoCue(reader.ReadUInt32(), reader.ReadUInt32(), reader.ReadUInt64(),
                reader.ReadUInt64(), reader.ReadUInt64(), reader.ReadUInt64(), reader.ReadUInt64(),
                reader.ReadUInt64(), reader.ReadUInt32());
            if (reader.ReadUInt32() != 0 || (cue.Flags & ~1u) != 0 || cue.ClipId == 0 ||
                !cueIds.Add((cue.ReelId, cue.ClipId)) ||
                cue.StartPts > cue.OutcomePts || cue.OutcomePts >= cue.EndPts ||
                cue.SpsPpsOffset >= cue.IdrNalOffset || cue.IdrNalOffset >= cue.EndByteOffset)
                throw new InvalidDataException($"Invalid cue entry {i}.");
            cues.Add(cue);
        }

        foreach (var entry in entries)
        {
            file.Position = (long)entry.Offset;
            if (CopyRange(file, null, entry.Size, buffer) != entry.Crc)
                throw new InvalidDataException($"Payload CRC-32C mismatch for {entry.Name}.");
        }
        return new PakIndex(flags, entries, cues);
    }

    public static uint CopyRange(Stream source, Stream? destination, ulong bytes, byte[] buffer, uint crc = 0)
    {
        while (bytes > 0)
        {
            int length = (int)Math.Min(bytes, (ulong)buffer.Length);
            Span<byte> chunk = buffer.AsSpan(0, length);
            source.ReadExactly(chunk);
            crc = Crc32C.Compute(chunk, crc);
            destination?.Write(chunk);
            bytes -= (uint)length;
        }
        return crc;
    }

    private static ulong Align(ulong value) => checked((value + Page - 1) & ~(ulong)(Page - 1));

    private static void CheckRange(ulong offset, ulong size, ulong total)
    {
        if (offset < Page || offset % Page != 0 || offset > total || size > total - offset)
            throw new InvalidDataException("Pak region is out of bounds or misaligned.");
    }

    private static byte[] EncodeName(string name)
    {
        if (name.Length is 0 or > NameBytes || name.Any(c => c is < ' ' or > '~'))
            throw new InvalidDataException($"Invalid TOC name: {name}");
        byte[] result = new byte[NameBytes];
        Encoding.ASCII.GetBytes(name.AsSpan(), result);
        return result;
    }
}

internal static class Crc32C
{
    private static readonly uint[] Table = BuildTable();

    public static uint Compute(ReadOnlySpan<byte> bytes, uint previous = 0)
    {
        uint crc = ~previous;
        foreach (byte value in bytes)
            crc = Table[(crc ^ value) & 0xff] ^ (crc >> 8);
        return ~crc;
    }

    private static uint[] BuildTable()
    {
        var table = new uint[256];
        for (uint i = 0; i < table.Length; i++)
        {
            uint crc = i;
            for (int bit = 0; bit < 8; bit++)
                crc = (crc >> 1) ^ ((crc & 1) != 0 ? 0x82F63B78u : 0u);
            table[i] = crc;
        }
        return table;
    }
}

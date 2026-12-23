using System.Buffers.Binary;
using System.Diagnostics;

namespace RefluxPack;

internal readonly record struct VideoProfile(int Width, int Height)
{
    public static VideoProfile Vim1s => new(1280, 720);
    public static VideoProfile Hd => new(1920, 1080);
}

internal sealed record SourceClip(uint ReelId, uint ClipId, string Path, bool Loop = false);

internal static class ReelBuilder
{
    private static readonly string[] H264Names = ["reel_tabletop.h264", "reel_endings.h264", "reel_room.h264", "reel_bar.h264", "reel_victory.h264", "reel_soul.h264", "reel_paintings.h264", "reel_extras.h264"];
    private static readonly string[] Av1Names = ["reel_tabletop.ivf", "reel_endings.ivf", "reel_room.ivf", "reel_bar.ivf", "reel_victory.ivf", "reel_soul.ivf", "reel_paintings.ivf", "reel_extras.ivf"];
    private const int IvfHeaderBytes = 32;
    private const int IvfFrameBytes = 12;
    private const int Av1PacketLimit = 2 * 1024 * 1024 - 2048;

    private readonly record struct Nal(long Offset, int Prefix, byte Header)
    {
        public int Type => Header & 31;
    }

    private readonly record struct Idr(ulong Frame, ulong Sps, ulong Offset);
    private sealed record ClipScan(ulong Frames, List<Idr> Idrs);

    public static IReadOnlyList<VideoCue> Build(IReadOnlyList<SourceClip> clips, VideoProfile profile,
        string work, List<PackAsset> assets, bool av1, uint? onlyReel = null,
        (Stream Stream, TocEntry Entry, VideoCue Last)? prefix = null)
    {
        var names = av1 ? Av1Names : H264Names;
        var cues = new List<VideoCue>();
        var canonicalPaths = new Dictionary<string, string>(OperatingSystem.IsWindows()
            ? StringComparer.OrdinalIgnoreCase : StringComparer.Ordinal);
        if (clips.Any(clip => clip.ReelId >= names.Length || clip.ClipId == 0 ||
                           (onlyReel.HasValue && clip.ReelId != onlyReel.Value)) ||
            clips.Select(clip => (clip.ReelId, clip.ClipId)).Distinct().Count() != clips.Count)
            throw new InvalidDataException("Invalid or duplicate source clip IDs.");

        for (uint reelId = onlyReel ?? 0; reelId < (onlyReel.HasValue ? onlyReel.Value + 1 : names.Length); reelId++)
        {
            var sources = clips.Where(c => c.ReelId == reelId).OrderBy(c => c.ClipId).ToArray();
            if (sources.Length == 0)
            {
                if (!onlyReel.HasValue && reelId is BarMotion.Reel or VictoryAnimation.Reel or SoulAcquisition.Reel or PaintingScenes.Reel or 7u) continue;
                throw new InvalidDataException($"No video clips found for {names[reelId]}.");
            }

            string reelPath = Path.Combine(work, names[reelId]);
            using var reel = File.Create(reelPath);
            ulong baseFrame = 0;
            if (prefix is { } existing)
            {
                if (onlyReel != reelId || existing.Entry.Id != reelId ||
                    existing.Last.ReelId != reelId || existing.Last.EndByteOffset > existing.Entry.Size)
                    throw new InvalidDataException("Invalid existing reel prefix.");
                existing.Stream.Position = checked((long)existing.Entry.Offset);
                PakFormat.CopyRange(existing.Stream, reel, existing.Last.EndByteOffset, new byte[128 * 1024]);
                baseFrame = checked((existing.Last.EndPts * 30 + 999_999) / 1_000_000);
            }
            else if (av1)
            {
                WriteIvfHeader(reel, profile, 0);
            }
            foreach (var clip in sources)
            {
                string sourcePath = Path.GetFullPath(clip.Path);
                if (!canonicalPaths.TryGetValue(sourcePath, out string? canonical))
                {
                    string size = FormattableString.Invariant($"{profile.Width}:{profile.Height}");
                    string filter = $"fps=30,scale={size}:force_original_aspect_ratio=decrease:force_divisible_by=2,pad={size}:(ow-iw)/2:(oh-ih)/2,setsar=1";
                    string[] input = ["-i", sourcePath, "-map", "0:v:0", "-an", "-sn", "-dn", "-vf", filter,
                        "-pix_fmt", "yuv420p", "-threads", "4", "-g", "15", "-keyint_min", "15"];
                    if (av1)
                    {
                        canonical = Path.Combine(work, $"canonical_{canonicalPaths.Count}.ivf");
                        MediaTool.Ffmpeg([.. input, "-c:v", "libaom-av1", "-usage", "realtime", "-cpu-used", "8",
                            "-lag-in-frames", "0", "-b:v", "0", "-crf", "28", "-row-mt", "1", "-f", "ivf", canonical]);
                    }
                    else
                    {
                        string encoded = Path.Combine(work, "normalized.h264");
                        canonical = Path.Combine(work, $"canonical_{canonicalPaths.Count}.h264");
                        MediaTool.Ffmpeg([.. input, "-c:v", "libx264", "-profile:v", "high", "-level", "4.1",
                            "-sc_threshold", "0", "-bf", "0", "-x264-params", "repeat-headers=1:aud=1", "-f", "h264", encoded]);
                        Canonicalize(encoded, canonical);
                    }
                    canonicalPaths.Add(sourcePath, canonical);
                }
                using var source = File.OpenRead(canonical);
                if (av1) ReadIvfHeader(source, profile);
                var scan = av1 ? ScanIvf(source, source.Length, 0) : ScanClip(source, source.Length);
                var first = scan.Idrs[0];
                var outcome = ChooseOutcome(scan);
                ulong baseByte = (ulong)reel.Position;
                ulong sourceStart = av1 ? (ulong)IvfHeaderBytes : 0;
                source.Position = (long)sourceStart;
                if (av1) CopyIvfFrames(source, reel, baseFrame);
                else source.CopyTo(reel);
                cues.Add(new VideoCue(reelId, clip.ClipId, Pts(baseFrame), Pts(baseFrame + outcome.Frame),
                    Pts(baseFrame + scan.Frames), baseByte + (first.Sps - sourceStart), baseByte + (first.Offset - sourceStart),
                    (ulong)reel.Position, clip.Loop ? 1u : 0));
                baseFrame += scan.Frames;
            }
            if (av1)
            {
                reel.Position = 0;
                WriteIvfHeader(reel, profile, checked((uint)baseFrame));
            }
            assets.Add(new PackAsset(AssetKind.VideoReel, reelId, names[reelId],
                (uint)profile.Width, (uint)profile.Height, reelPath));
        }
        return cues;
    }

    public static void VerifyPak(string pakPath)
    {
        using var pak = File.OpenRead(pakPath);
        var index = PakFormat.Read(pak);
        ReactionDialogue.Verify(pak, index);
        ReactionFraming.Verify(pak, index);
        ResultAnimation.Verify(pak, index);
        FamAnimChooser.Verify(pak, index);
        VictoryAnimation.Verify(pak, index);
        FirstVictory.Verify(pak, index);
        DuelView.Verify(pak,index);
        TrayArt.Verify(pak,index);
        BarRabbits.Verify(pak,index);
        BarShadows.Verify(pak,index);
        BarGalleryLight.Verify(pak,index);
        BarSoulHints.Verify(pak,index);
        BarSearchDraw.Verify(pak, index);
        BarKeys.Verify(pak, index);
        KeyPrayers.Verify(pak, index);
        PaintingScenes.Verify(pak, index);
        EndingScenes.Verify(pak, index);
        BattleBanter.Verify(pak, index);
        UiExtras.Verify(pak, index);
        DuelEffects.Verify(pak, index);
        SoulAcquisition.Verify(pak, index);
        BarFlames.Verify(pak,index);
        BarLayout.VerifyExtraGeometry(pak,index,AssetKind.BarEntryProps);
        BarLayout.VerifyExtraGeometry(pak,index,AssetKind.BarSearchPassage);
        BarEntrySurface.Verify(pak,index);
        BarEntrySurface.Verify(pak,index,sparse: true);
        BarFog.Verify(pak,index);
        Prologue.Verify(pak, index);
        PrologueWalk.Verify(pak, index);
        PrologueSpotlight.Verify(pak, index);
        TrickCatalog.Verify(pak, index);
        PlayerProgression.Verify(pak, index);
        ReactionSubtitles.Verify(pak, index);
        DrunkProfiles.Verify(pak, index);
        HandTiming.Verify(pak, index);
        BarDialogue.Verify(pak, index);
        KeyDialogue.Verify(pak, index);
        BarDialogueVoice.Verify(pak, index);
        BarMotion.Verify(pak, index);
        var profile = index.Flags.HasFlag(PakFlags.Profile1080p) ? VideoProfile.Hd : VideoProfile.Vim1s;
        bool av1 = index.Flags.HasFlag(PakFlags.Av1);
        var names = av1 ? Av1Names : H264Names;
        var reels = index.Entries.Where(e => e.Kind == AssetKind.VideoReel).OrderBy(e => e.Id).ToArray();
        var reelIds = reels.Select(reel => reel.Id).ToHashSet();
        if (!reelIds.Contains(0) || !reelIds.Contains(1) || !reelIds.Contains(2) ||
            reels.Any(reel => reel.Id >= names.Length) || index.Cues.Any(cue => !reelIds.Contains(cue.ReelId)))
            throw new InvalidDataException("Expected three main reels and recognised optional reels.");

        using var work = new WorkDirectory();
        byte[] buffer = new byte[128 * 1024];
        Span<byte> idrBytes = stackalloc byte[5];
        foreach (var entry in reels)
        {
            if (entry.Param0 != profile.Width || entry.Param1 != profile.Height)
                throw new InvalidDataException($"Wrong TOC resolution for {entry.Name}.");
            string path = Path.Combine(work.Path, names[entry.Id]);
            pak.Position = (long)entry.Offset;
            using (var destination = File.Create(path))
                PakFormat.CopyRange(pak, destination, entry.Size, buffer);

            ulong baseByte = av1 ? IvfHeaderBytes : 0u;
            ulong baseFrame = 0;
            var av1KeyFrames = new HashSet<ulong>();
            using (var reel = File.OpenRead(path))
            {
                uint headerFrames = av1 ? ReadIvfHeader(reel, profile) : 0;
                foreach (var cue in index.Cues.Where(c => c.ReelId == entry.Id).OrderBy(c => c.EndByteOffset))
                {
                    if (cue.EndByteOffset <= baseByte || cue.EndByteOffset > entry.Size ||
                        cue.SpsPpsOffset < baseByte || cue.IdrNalOffset >= cue.EndByteOffset ||
                        cue.EndByteOffset - cue.IdrNalOffset < 5)
                        throw new InvalidDataException($"Invalid byte range for reel {entry.Id}, clip {cue.ClipId}.");
                    if (!av1)
                    {
                        pak.Position = checked((long)(entry.Offset + cue.IdrNalOffset));
                        pak.ReadExactly(idrBytes);
                        if (!idrBytes.SequenceEqual(new byte[] { 0, 0, 0, 1, 0x65 }))
                            throw new InvalidDataException($"Wrong IDR signature for reel {entry.Id}, clip {cue.ClipId}.");
                    }

                    reel.Position = (long)baseByte;
                    var scan = av1 ? ScanIvf(reel, (long)cue.EndByteOffset, baseFrame) : ScanClip(reel, (long)cue.EndByteOffset);
                    if (av1)
                        foreach (var key in scan.Idrs)
                            av1KeyFrames.Add(baseFrame + key.Frame);
                    var first = scan.Idrs[0];
                    var outcome = ChooseOutcome(scan);
                    if (cue.SpsPpsOffset != first.Sps || cue.IdrNalOffset != first.Offset ||
                        cue.StartPts != Pts(baseFrame) || cue.OutcomePts != Pts(baseFrame + outcome.Frame) ||
                        cue.EndPts != Pts(baseFrame + scan.Frames))
                        throw new InvalidDataException($"Cue differs from video frames for reel {entry.Id}, clip {cue.ClipId}.");
                    baseByte = cue.EndByteOffset;
                    baseFrame += scan.Frames;
                }
                if (av1 && headerFrames != baseFrame)
                    throw new InvalidDataException($"IVF frame count differs for {entry.Name}.");
            }

            ulong probed = 0;
            MediaTool.Run("ffprobe",
                ["-v", "error", "-select_streams", "v:0", "-show_entries", "frame=width,height,pict_type,key_frame",
                    "-of", "csv=p=0", path],
                line =>
                {
                    if (string.IsNullOrWhiteSpace(line))
                        return;
                    string[] fields = line.Split(',');
                    // ffprobe emits frame fields in native order, followed by optional side data.
                    if (fields.Length < 4 || fields[0] is not ("0" or "1") ||
                        !int.TryParse(fields[1], out int width) || !int.TryParse(fields[2], out int height) ||
                        width != profile.Width || height != profile.Height || fields[3] is not ("I" or "P"))
                        throw new InvalidDataException($"Unexpected decoded frame in {entry.Name}: {line}");
                    if (av1 && av1KeyFrames.Contains(probed) != (fields[0] == "1"))
                        throw new InvalidDataException($"AV1 frame {probed} in {entry.Name} has a different seek status.");
                    probed++;
                }, rejectDiagnostics: true);
            if (probed == 0 || probed != baseFrame || baseByte != entry.Size)
                throw new InvalidDataException($"Frame count or cue coverage mismatch for {entry.Name}.");
        }
    }

    private static void WriteIvfHeader(Stream stream, VideoProfile profile, uint frames)
    {
        Span<byte> header = stackalloc byte[IvfHeaderBytes];
        header.Clear();
        "DKIF"u8.CopyTo(header);
        BinaryPrimitives.WriteUInt16LittleEndian(header[6..], IvfHeaderBytes);
        "AV01"u8.CopyTo(header[8..]);
        BinaryPrimitives.WriteUInt16LittleEndian(header[12..], checked((ushort)profile.Width));
        BinaryPrimitives.WriteUInt16LittleEndian(header[14..], checked((ushort)profile.Height));
        BinaryPrimitives.WriteUInt32LittleEndian(header[16..], 30);
        BinaryPrimitives.WriteUInt32LittleEndian(header[20..], 1);
        BinaryPrimitives.WriteUInt32LittleEndian(header[24..], frames);
        stream.Write(header);
    }

    private static uint ReadIvfHeader(Stream stream, VideoProfile profile)
    {
        Span<byte> header = stackalloc byte[IvfHeaderBytes];
        stream.ReadExactly(header);
        if (!header[..4].SequenceEqual("DKIF"u8) || BinaryPrimitives.ReadUInt16LittleEndian(header[4..]) != 0 ||
            BinaryPrimitives.ReadUInt16LittleEndian(header[6..]) != IvfHeaderBytes ||
            !header[8..12].SequenceEqual("AV01"u8) ||
            BinaryPrimitives.ReadUInt16LittleEndian(header[12..]) != profile.Width ||
            BinaryPrimitives.ReadUInt16LittleEndian(header[14..]) != profile.Height ||
            BinaryPrimitives.ReadUInt32LittleEndian(header[16..]) != 30 ||
            BinaryPrimitives.ReadUInt32LittleEndian(header[20..]) != 1)
            throw new InvalidDataException("Expected 30 fps AV1 IVF at the pack resolution.");
        return BinaryPrimitives.ReadUInt32LittleEndian(header[24..]);
    }

    private static ClipScan ScanIvf(Stream stream, long end, ulong startFrame)
    {
        var keys = new List<Idr>();
        byte[] packet = new byte[Av1PacketLimit];
        Span<byte> header = stackalloc byte[IvfFrameBytes];
        ulong frames = 0;
        while (stream.Position < end)
        {
            ulong offset = (ulong)stream.Position;
            int bytes = ReadIvfFrame(stream, end, header, packet);
            if (BinaryPrimitives.ReadUInt64LittleEndian(header[4..]) != startFrame + frames)
                throw new InvalidDataException("IVF timestamps must count visible frames.");
            if (HasAv1Sequence(packet.AsSpan(0, bytes)))
                keys.Add(new Idr(frames, offset, offset + IvfFrameBytes));
            frames++;
        }
        if (keys.Count == 0 || keys[0].Frame != 0)
            throw new InvalidDataException("AV1 clip does not start with a sequence header.");
        return new ClipScan(frames, keys);
    }

    private static int ReadIvfFrame(Stream stream, long end, Span<byte> header, byte[] packet)
    {
        if (end - stream.Position < IvfFrameBytes)
            throw new InvalidDataException("Incomplete IVF frame header.");
        stream.ReadExactly(header);
        uint bytes = BinaryPrimitives.ReadUInt32LittleEndian(header);
        if (bytes == 0 || bytes > packet.Length || bytes > end - stream.Position)
            throw new InvalidDataException("Invalid IVF payload size.");
        stream.ReadExactly(packet.AsSpan(0, (int)bytes));
        return (int)bytes;
    }

    private static void CopyIvfFrames(Stream source, Stream destination, ulong frame)
    {
        byte[] packet = new byte[Av1PacketLimit];
        Span<byte> header = stackalloc byte[IvfFrameBytes];
        while (source.Position < source.Length)
        {
            int bytes = ReadIvfFrame(source, source.Length, header, packet);
            BinaryPrimitives.WriteUInt64LittleEndian(header[4..], frame++);
            destination.Write(header);
            destination.Write(packet, 0, bytes);
        }
    }

    private static bool HasAv1Sequence(ReadOnlySpan<byte> packet)
    {
        bool sequence = false;
        int frames = 0;
        while (!packet.IsEmpty)
        {
            byte header = packet[0];
            int type = (header >> 3) & 15;
            int length = (header & 4) == 0 ? 1 : 2;
            if ((header & 0x83) != 2 || packet.Length <= length)
                throw new InvalidDataException("Invalid AV1 OBU header.");
            if (type == 1) sequence = true;
            if (type is 3 or 6) frames++;
            uint bytes = 0;
            for (int shift = 0; ; shift += 7)
            {
                if (length >= packet.Length || shift >= 28)
                    throw new InvalidDataException("Invalid AV1 OBU length.");
                byte part = packet[length++];
                bytes |= (uint)(part & 127) << shift;
                if ((part & 128) == 0) break;
            }
            if (bytes > packet.Length - length)
                throw new InvalidDataException("AV1 OBU outside its IVF frame.");
            packet = packet[(length + (int)bytes)..];
        }
        if (frames != 1)
            throw new InvalidDataException("Expected one coded frame per AV1 packet.");
        return sequence;
    }

    private static ulong Pts(ulong frame) => checked(frame * 1_000_000 / 30);

    private static Idr ChooseOutcome(ClipScan scan)
    {
        // Minimize the distance to 60% and prefer the earlier IDR on a tie.
        return scan.Idrs.MinBy(idr => Math.Abs(checked((long)idr.Frame * 5 - (long)scan.Frames * 3)));
    }

    private static ClipScan ScanClip(Stream stream, long end)
    {
        long start = stream.Position;
        ulong frames = 0;
        bool haveAccessUnit = false;
        bool hasSlice = false;
        long sps = -1;
        bool pps = false;
        var idrs = new List<Idr>();
        foreach (var nal in ScanNals(stream, end))
        {
            switch (nal.Type)
            {
                case 9:
                    if ((!haveAccessUnit && nal.Offset != start) || (haveAccessUnit && !hasSlice))
                        throw new InvalidDataException("Invalid Annex-B access unit boundary.");
                    haveAccessUnit = true;
                    frames++;
                    hasSlice = false;
                    sps = -1;
                    pps = false;
                    break;
                case 7 when !hasSlice:
                    sps = nal.Offset;
                    pps = false;
                    break;
                case 8 when !hasSlice:
                    pps = sps >= 0;
                    break;
                case 1 or 5 when !hasSlice:
                    if (!haveAccessUnit)
                        throw new InvalidDataException("Missing access unit delimiter.");
                    if (nal.Type == 5)
                    {
                        if (!pps || nal.Prefix != 4 || nal.Header != 0x65)
                            throw new InvalidDataException("IDR is missing SPS/PPS or its canonical start code.");
                        idrs.Add(new Idr(frames - 1, (ulong)sps, (ulong)nal.Offset));
                    }
                    hasSlice = true;
                    break;
            }
        }
        if (!hasSlice || idrs.Count == 0 || idrs[0].Frame != 0)
            throw new InvalidDataException("Clip does not start with an independently decodable IDR.");
        return new ClipScan(frames, idrs);
    }

    private static IEnumerable<Nal> ScanNals(Stream stream, long end)
    {
        long position = stream.Position;
        for (int zeros = 0; position < end; position++)
        {
            int value = stream.ReadByte();
            if (value == 0)
            {
                zeros = Math.Min(zeros + 1, 3);
                continue;
            }
            if (value == 1 && zeros >= 2 && position + 1 < end)
            {
                long offset = position - zeros;
                int prefix = zeros + 1;
                int header = stream.ReadByte();
                position++;
                yield return new Nal(offset, prefix, (byte)header);
            }
            zeros = 0;
        }
    }

    private static void Canonicalize(string input, string output)
    {
        using var scanner = File.OpenRead(input);
        using var raw = File.OpenRead(input);
        using var canonical = File.Create(output);
        byte[] buffer = new byte[128 * 1024];
        Nal? previous = null;
        foreach (var nal in ScanNals(scanner, scanner.Length))
        {
            if (previous is { } unit)
                CopyNal(unit, nal.Offset);
            previous = nal;
        }
        if (previous is not { } last)
            throw new InvalidDataException("ffmpeg produced no Annex-B NALs.");
        CopyNal(last, raw.Length);

        void CopyNal(Nal nal, long end)
        {
            canonical.Write(new byte[] { 0, 0, 0, 1 });
            raw.Position = nal.Offset + nal.Prefix;
            long remaining = end - raw.Position;
            while (remaining > 0)
            {
                int count = (int)Math.Min(remaining, buffer.Length);
                raw.ReadExactly(buffer.AsSpan(0, count));
                canonical.Write(buffer, 0, count);
                remaining -= count;
            }
        }
    }
}

internal static class MediaTool
{
    public static void Ffmpeg(params string[] args) =>
        Run("ffmpeg", ["-nostdin", "-hide_banner", "-loglevel", "error", "-y", "-filter_threads", "1", .. args]);

    public static void Run(string program, IEnumerable<string> args, Action<string>? stdout = null,
        bool rejectDiagnostics = false, string? workingDirectory = null)
    {
        var start = new ProcessStartInfo(program) { UseShellExecute = false, RedirectStandardError = true,
            RedirectStandardOutput = true };
        start.WorkingDirectory = workingDirectory ?? "";
        foreach (string arg in args)
            start.ArgumentList.Add(arg);
        using var process = Process.Start(start) ?? throw new IOException($"Could not start {program}.");
        var diagnostics = process.StandardError.ReadToEndAsync();
        try
        {
            while (process.StandardOutput.ReadLine() is { } line)
                stdout?.Invoke(line);
            process.WaitForExit();
        }
        finally
        {
            if (!process.HasExited)
            {
                process.Kill(entireProcessTree: true);
                process.WaitForExit();
            }
        }
        string errors = diagnostics.GetAwaiter().GetResult().Trim();
        if (process.ExitCode != 0 || (rejectDiagnostics && errors.Length != 0))
            throw new InvalidDataException($"{program} failed ({process.ExitCode}): {errors}");
    }
}

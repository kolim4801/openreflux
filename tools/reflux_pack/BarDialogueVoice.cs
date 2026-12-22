using System.Buffers.Binary;
using System.IO.Compression;
using CUE4Parse.FileProvider;

namespace RefluxPack;

internal static class BarDialogueVoice
{
    private const int MaxFrames = 20 * 48000;
    private const int RowSize = 12;

    public static PackAsset? Import(DefaultFileProvider provider, string work, string[] keys, int requiredCount)
    {
        string path = Path.Combine(work, "bar-voice.bank");
        try
        {
            using var output = new BinaryWriter(File.Create(path));
            output.Write(requiredCount == keys.Length ? "BVA1"u8 : "BVA2"u8);
            output.Write(checked((ushort)keys.Length));
            output.Write((ushort)0);

            long index = output.BaseStream.Position;
            output.BaseStream.Position += keys.Length * RowSize;
            long payload = output.BaseStream.Position;
            var rows = new (uint Offset, uint Length, uint Frames)[keys.Length];

            for (int i = 0; i < keys.Length; i++)
            {
                string pcm;
                try
                {
                    pcm = OriginalAudio.DecodePcm(provider, "Voice", keys[i], work, 1);
                }
                catch (Exception ex) when (i >= requiredCount && (ex is KeyNotFoundException || OriginalAudio.ReadFailure(ex)))
                {
                    rows[i] = (checked((uint)(output.BaseStream.Position - payload)), 0, 0);
                    continue;
                }
                try
                {
                    long length = new FileInfo(pcm).Length;
                    if (length is < 2 or > 2 * MaxFrames || length % 2 != 0)
                        throw new InvalidDataException($"Invalid bar voice duration for line {i + 1}.");
                    byte[] data = File.ReadAllBytes(pcm);
                    int frames = data.Length / 2;
                    byte[] predicted = new byte[data.Length];
                    ushort previous = 0;
                    for (int frame = 0; frame < frames; frame++)
                    {
                        ushort sample = BinaryPrimitives.ReadUInt16LittleEndian(data.AsSpan(2 * frame, 2));
                        ushort delta = unchecked((ushort)(sample - previous));
                        predicted[frame] = (byte)delta;
                        predicted[frames + frame] = (byte)(delta >> 8);
                        previous = sample;
                    }

                    long offset = output.BaseStream.Position;
                    using (var compressed = new ZLibStream(output.BaseStream, CompressionLevel.SmallestSize, leaveOpen: true))
                        compressed.Write(predicted);
                    rows[i] = (checked((uint)(offset - payload)),
                               checked((uint)(output.BaseStream.Position - offset)), (uint)frames);
                }
                finally
                {
                    File.Delete(pcm);
                }
            }

            output.BaseStream.Position = index;
            foreach (var (offset, length, frames) in rows)
            {
                output.Write(offset);
                output.Write(length);
                output.Write(frames);
            }
            Console.WriteLine($"Imported {rows.Count(row => row.Frames != 0)} original bar voices as lossless 48 kHz mono.");
            return new PackAsset(AssetKind.BarDialogueVoice, 0, "bar-voice.bank", 48000, 1, path);
        }
        catch (Exception ex) when (OriginalAudio.ReadFailure(ex) || ex is OverflowException)
        {
            Console.Error.WriteLine($"Warning: Original bar voices: {ex.GetBaseException().Message.Split('\n', 2)[0]}");
            File.Delete(path);
            return null;
        }
    }

    public static void Verify(Stream pak, PakIndex index)
    {
        var entry = index.Entries.SingleOrDefault(e => e.Kind == AssetKind.BarDialogueVoice);
        if (entry == null) return;
        var routes = index.Entries.SingleOrDefault(e => e.Kind == AssetKind.BarDialogueRoutes);
        if (routes == null || entry.Id != 0 || entry.Param0 != 48000 || entry.Param1 != 1 || entry.Size < 8)
            throw new InvalidDataException("Invalid bar voice bank entry.");

        pak.Position = checked((long)routes.Offset + 5);
        var expectedCount = pak.ReadByte();
        pak.Position = checked((long)entry.Offset);
        using var reader = new BinaryReader(pak, System.Text.Encoding.UTF8, leaveOpen: true);
        var signature = reader.ReadBytes(4);
        bool sparse = signature.AsSpan().SequenceEqual("BVA2"u8);
        if (!sparse && !signature.AsSpan().SequenceEqual("BVA1"u8))
            throw new InvalidDataException("Invalid bar voice signature.");
        ushort count = reader.ReadUInt16();
        uint header = 8u + (uint)count * RowSize;
        if (count != expectedCount || count is 0 or > 255 || reader.ReadUInt16() != 0 || header >= entry.Size)
            throw new InvalidDataException("Invalid bar voice bank size.");

        uint expected = 0;
        var rows = new (uint Offset, uint Length, uint Frames)[count];
        for (int i = 0; i < count; i++)
        {
            uint offset = reader.ReadUInt32(), length = reader.ReadUInt32(), frames = reader.ReadUInt32();
            bool empty = sparse && frames == 0 && length == 0;
            if (offset != expected || (!empty && (frames is 0 or > MaxFrames ||
                length == 0 || length > 2 * MaxFrames + 4096)) ||
                (ulong)header + offset + length > entry.Size)
                throw new InvalidDataException("Invalid bar voice row range.");
            rows[i] = (offset, length, frames);
            expected = checked(expected + length);
        }
        if ((ulong)header + expected != entry.Size)
            throw new InvalidDataException("Unexpected data after bar voice rows.");

        foreach (var (offset, length, frames) in rows)
        {
            if (frames == 0) continue;
            pak.Position = checked((long)entry.Offset + header + offset);
            using var compressed = new MemoryStream(reader.ReadBytes(checked((int)length)), writable: false);
            using var samples = new ZLibStream(compressed, CompressionMode.Decompress);
            byte[] data = new byte[2 * frames];
            samples.ReadExactly(data);
            if (samples.ReadByte() != -1)
                throw new InvalidDataException("Unexpected decompressed bar voice length.");
        }
    }
}

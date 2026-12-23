namespace RefluxPack;

internal static class LocalAssetUpdate
{
    public static (int Props, int HandFrames, int AudioClips) UpdatePack(string basePath, string outputPath, string steamDir, string usmap, string work)
    {
        using var provider = UeExtractor.OpenProvider(steamDir, usmap);
        var assets = BarProps.Import(provider, work);
        int props = assets.Count / 2;
        assets.AddRange(RestroomProps.Import(provider, work));
        assets.AddRange(BarLayout.Import(provider, work));
        assets.AddRange(TrickCatalog.Import(provider, work));
        if (TrayArt.Import(provider,work) is { } trayArt)
            assets.Add(trayArt);
        if (BarRabbits.Import(provider,work) is { } rabbits)
            assets.Add(rabbits);
        if (PlayerProgression.Import(provider, work) is { } playerLevels)
            assets.Add(playerLevels);
        var hands = PlayerHands.Import(provider, work);
        assets.AddRange(hands);
        var audio = OriginalAudio.Import(provider, work);
        assets.AddRange(audio);
        var battleBanter = BattleBanter.Import(provider, work);
        assets.AddRange(battleBanter);
        assets.AddRange(BarDialogue.Import(provider, work, out var barClips));
        assets.AddRange(SoulAcquisition.Import(provider, work, out var soulPrayer));
        if (ReactionFraming.Import(provider, work) is { } framing)
            assets.Add(framing);
        if (DrunkProfiles.Import(provider, work) is { } profiles)
            assets.Add(profiles);
        assets.AddRange(OriginalUiChrome.Import(provider, work));
        assets.AddRange(UiExtras.Import(provider, work));
        assets.AddRange(DuelEffects.Import(provider, work));
        if (assets.Count == 0)
            throw new InvalidDataException("No original bar, player hand or audio assets could be imported.");
        var keys = assets.Select(asset => (asset.Kind, asset.Id)).ToHashSet();
        bool dialogueUpdated = assets.Any(asset => asset.Kind == AssetKind.BarDialogueRoutes);
        if (assets.Any(asset => asset.Kind == AssetKind.BarLayout))
        {
            keys.Add((AssetKind.BarSceneLight, 0));
            keys.Add((AssetKind.BarShadows, 0));
            keys.Add((AssetKind.BarFog, 0));
            keys.Add((AssetKind.BarFlames, 0));
            keys.Add((AssetKind.BarEntryProps, 0));
            keys.Add((AssetKind.BarEntrySurface, 0));
            keys.Add((AssetKind.BarLayoutSurface, 0));
            keys.Add((AssetKind.BarSearchPassage, 0));
            keys.Add((AssetKind.BarGalleryLight, 0));
            keys.Add((AssetKind.BarSoulHints, 0));
            keys.Add((AssetKind.BarSearchDraw, 0));
            keys.Add((AssetKind.BarKeys, 0));
        }
        PakIndex index;
        IReadOnlyList<VideoCue> cues;
        using (var source = File.OpenRead(basePath))
        {
            index = PakFormat.Read(source);
            cues = index.Cues;
            var profile = index.Flags.HasFlag(PakFlags.Profile1080p) ? VideoProfile.Hd : VideoProfile.Vim1s;
            bool av1 = index.Flags.HasFlag(PakFlags.Av1);
            if (soulPrayer != null)
            {
                var keyPrayers = KeyPrayers.Import(provider, work, out var keyClips);
                var soulCues = ReelBuilder.Build([soulPrayer, ..keyClips], profile, work, assets, av1, onlyReel: SoulAcquisition.Reel);
                assets.AddRange(keyPrayers);
                foreach (var item in keyPrayers) keys.Add((item.Kind, item.Id));
                keys.Add((AssetKind.KeyPrayers, 0));
                keys.Add((AssetKind.VideoReel, SoulAcquisition.Reel));
                cues = cues.Where(cue => cue.ReelId != SoulAcquisition.Reel).Concat(soulCues).ToArray();
            }
            if (barClips.Count > 0)
            {
                var barCues = ReelBuilder.Build(barClips, profile, work, assets, av1, onlyReel: BarMotion.Reel);
                keys.Add((AssetKind.VideoReel, BarMotion.Reel));
                cues = cues.Where(cue => cue.ReelId != BarMotion.Reel).Concat(barCues).ToArray();
            }
            if (ResultAnimation.Import(provider, profile, work, out var resultClips) is { } resultTable)
            {
                var tabletop = index.Entries.Single(entry => entry.Kind == AssetKind.VideoReel && entry.Id == 0);
                bool hasResultTable = index.Entries.Any(entry => entry.Kind == AssetKind.ResultAnimation && entry.Id == 0);
                bool IsResult(VideoCue cue) => cue.ReelId == 0 &&
                    cue.ClipId is >= ResultAnimation.FirstClip and <= ResultAnimation.LastClip;
                if (!hasResultTable && cues.Any(IsResult))
                    throw new InvalidDataException("Existing pack already uses reserved result clip IDs.");
                var last = cues.Where(cue => cue.ReelId == 0 && !IsResult(cue)).MaxBy(cue => cue.EndByteOffset)
                    ?? throw new InvalidDataException("Missing tabletop reel prefix.");
                if (cues.Any(cue => IsResult(cue) && cue.EndByteOffset <= last.EndByteOffset))
                    throw new InvalidDataException("The result movies need a contiguous suffix on the tabletop reel.");
                var resultCues = ReelBuilder.Build(resultClips, profile, work, assets, av1,
                    onlyReel: 0, prefix: (source, tabletop, last));
                assets.Add(resultTable);
                keys.Add((AssetKind.ResultAnimation, 0));
                keys.Add((AssetKind.VideoReel, 0));
                cues = cues.Where(cue => !IsResult(cue)).Concat(resultCues).ToArray();
            }
            if (VictoryAnimation.Import(provider, profile, work, out var victoryClips) is { } victoryTable)
            {
                var firstVictory = FirstVictory.Import(provider, profile, work, out var firstVictoryClips);
                if (firstVictory.Count > 0 || !index.Entries.Any(entry => entry.Kind == AssetKind.FirstVictory))
                {
                    victoryClips.AddRange(firstVictoryClips);
                    var victoryCues = ReelBuilder.Build(victoryClips, profile, work, assets, av1,
                        onlyReel: VictoryAnimation.Reel);
                    assets.Add(victoryTable);
                    assets.AddRange(firstVictory);
                    foreach (var item in firstVictory) keys.Add((item.Kind, item.Id));
                    keys.Add((AssetKind.VictoryAnimation, 0));
                    keys.Add((AssetKind.VideoReel, VictoryAnimation.Reel));
                    cues = cues.Where(cue => cue.ReelId != VictoryAnimation.Reel).Concat(victoryCues).ToArray();
                }
            }
            var prologue = Prologue.Import(provider, profile, work, out var prologueClips);
            if (prologueClips.Count > 0)
            {
                bool IsPrologue(VideoCue cue) => cue.ReelId == Prologue.Reel &&
                    cue.ClipId is >= Prologue.FirstClip and <= Prologue.LastClip;
                if (!index.Entries.Any(entry => entry.Kind == AssetKind.Prologue) && cues.Any(IsPrologue))
                    throw new InvalidDataException("Existing pack already uses reserved prologue clip IDs.");
                var reel = index.Entries.Single(entry => entry.Kind == AssetKind.VideoReel && entry.Id == Prologue.Reel);
                var last = cues.Where(cue => cue.ReelId == Prologue.Reel && !IsPrologue(cue)).MaxBy(cue => cue.EndByteOffset)
                    ?? throw new InvalidDataException("Missing title reel prefix.");
                if (cues.Any(cue => IsPrologue(cue) && cue.EndByteOffset <= last.EndByteOffset))
                    throw new InvalidDataException("The prologue movies need a contiguous suffix on the title reel.");
                var prologueCues = ReelBuilder.Build(prologueClips, profile, work, assets, av1,
                    onlyReel: Prologue.Reel, prefix: (source, reel, last));
                assets.AddRange(prologue);
                foreach (var item in prologue) keys.Add((item.Kind, item.Id));
                keys.Add((AssetKind.PrologueWalk, 0));
                keys.Add((AssetKind.ProloguePresentation, 0));
                keys.Add((AssetKind.VideoReel, Prologue.Reel));
                cues = cues.Where(cue => !IsPrologue(cue)).Concat(prologueCues).ToArray();
            }
            var paintings = PaintingScenes.Import(provider, work, out var paintingClips);
            if (paintingClips.Count > 0)
            {
                var paintingCues = ReelBuilder.Build(paintingClips, profile, work, assets, av1,
                    onlyReel: PaintingScenes.Reel);
                assets.AddRange(paintings);
                foreach (var item in paintings) keys.Add((item.Kind, item.Id));
                keys.Add((AssetKind.VideoReel, PaintingScenes.Reel));
                cues = cues.Where(cue => cue.ReelId != PaintingScenes.Reel).Concat(paintingCues).ToArray();
            }
            var endings = EndingScenes.Import(provider, profile, work, out var extraClips);
            if (endings.Count > 0)
            {
                assets.AddRange(endings);
                foreach (var item in endings) keys.Add((item.Kind, item.Id));
            }
            if (extraClips.Count > 0)
            {
                var extraCues = ReelBuilder.Build(extraClips, profile, work, assets, av1,
                    onlyReel: EndingScenes.ExtrasReel);
                keys.Add((AssetKind.VideoReel, EndingScenes.ExtrasReel));
                cues = cues.Where(cue => cue.ReelId != EndingScenes.ExtrasReel).Concat(extraCues).ToArray();
            }
            if (FamAnimChooser.Import(provider, work) is { } famChooser)
            {
                assets.Add(famChooser);
                keys.Add((AssetKind.FamAnimChooser, 0));
            }
            var buffer = new byte[128 * 1024];
            foreach (var entry in index.Entries)
            {
                if (keys.Contains((entry.Kind, entry.Id)) || (dialogueUpdated &&
                    entry.Kind is AssetKind.BarDialogueText or AssetKind.BarDialogueVoice or AssetKind.BarMotion or AssetKind.KeyDialogue) ||
                    battleBanter.Any(asset => asset.Kind == entry.Kind))
                    continue;
                string path = Path.Combine(work, $"payload_{entry.Kind}_{entry.Id}");
                source.Position = checked((long)entry.Offset);
                using (var destination = File.Create(path))
                    PakFormat.CopyRange(source, destination, entry.Size, buffer);
                assets.Add(new PackAsset(entry.Kind, entry.Id, entry.Name, entry.Param0, entry.Param1, path));
            }
        }
        PakFormat.Write(outputPath, index.Flags, assets, cues);
        return (props, hands.Count(asset => asset.Kind == AssetKind.Etc2Texture), audio.Count(asset => asset.Kind == AssetKind.AudioPcm));
    }
}

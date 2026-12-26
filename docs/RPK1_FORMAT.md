# OpenReflux RPK1 Format & Technical Notes

## Local assets

A synthetic pack provides test fixtures without a Steam install.

```sh
dotnet run --project tools/reflux_pack -c Release -- \
  --synthetic --output build/reflux_synthetic.pak
build/x86_64_rel/openreflux --pak build/reflux_synthetic.pak --headless --frames 120
```

With a local Steam installation and the USMAP for that build, the packer imports the available original counter, stool and shelving, including their base-color textures. Each furniture model and its texture are imported as a pair. The packer removes the green background from the original player hand frames and stores the drink at texture IDs 20–31, the raised glass at 32, and the toast at 33–39. The packer also reads the installed texture frame maps and the match's presentation delays. The solo sequence uses the raised glass while waiting to toast, then the original 24-frame toast and 35-frame drink at 24 fps. The gulp sound follows the original delay after the hand starts drinking. The visible alcohol meter, warning and backdrop use the drink-result delay. Opening the pause menu freezes the sequence. A match-ending pick uses the drink layer on its own. Packs that include the regular result animations play the original reaction sound once as that pose appears. The original gulp follows the player hand timing. Glass focus and board placement can use the installed stereo effects at PCM IDs 52 and 53. Older packs use the built-in glass sounds when either effect is absent.

The same import converts the original title music and the chapter-specific bar and battle music to 48 kHz stereo PCM, along with the glass selection, toast and drinking effects. It reads the battle thresholds and bar tracks from the installed chapter data. Aligned variations of a battle track keep their sample position when the bartender crosses an alcohol threshold, with a short crossfade at normal speed. It also reads the post-defeat search track from the original audio director. The port remembers whether free exploration is following a defeat in the run save and checkpoints. It uses FFmpeg with Unreal Bink Audio (UEBA) support. If the FFmpeg on PATH lacks UEBA support, set `OPENREFLUX_BINK_FFMPEG` to a compatible audio decoder executable. A build from [FFmpeg revision 243dfa399f](https://github.com/FFmpeg/FFmpeg/commit/243dfa399f) was tested. The importer warns and skips a track if decoding fails.

The packer also imports the bartender's weak and strong reaction voice pools from the installed game. The reaction cues carry the wait time from each animation script. OpenReflux triggers a line at that point, preserves the delay when paused, and uses the pool for the current chapter. The installed match's strong animation starts at a bartender drink total of four, while the voiced banks use the original weak and strong limits of one and five.
The installed battle text table supplies the matching subtitle for each imported variation. The packer uses FFmpeg with libass and system fonts to render the available languages, including CJK and Thai. Noto Sans CJK and Loma are used when available. The runtime keeps the matching line visible during speech and hides it while the game menu is open. It picks a language from the system locale and falls back to English. Set `OPENREFLUX_SUBTITLE_LANGUAGE=de` to choose German or `OPENREFLUX_SUBTITLE_LANGUAGE=off` to hide these subtitles.

Each subtitle coverage entry has kind 8. Its name is the language tag, and its two TOC parameters hold the frame width and height. The payload begins with a 128-byte map indexed by voice ID minus one. Zero means no line. Other values select a one-based row of tightly packed, eight-bit coverage frames following the map.

During the automatic drinking and toast sequences in solo duels, the video, hand and subtitles play without the match controls. The controls return for the next input. The odds panel or a connected PvP session shows the seed and PIN.

The installed game's match ability supplies the alcohol cutoffs for the backdrop. The packer follows its normal match branches to the selected material profiles and imports their wave amplitude, wave speed, brightness and explicit vignette colors. OpenReflux applies these values to its own backdrop and samples the original bartender clip independently of the distortion. Older packs use the built-in continuous effect.

The packer also reads the installed strong C reaction zoom. RPK1 kind 18, ID 0, stores `RFT1`, the reel 0 clip ID, start and blend duration in microseconds, and the scale as an IEEE 754 single. All fields are little-endian. The renderer applies that scale to the bartender layer at the decoded frame timestamp. The original effect scales to 120% at 4.1 seconds. The installed world-space offset and layer ordering still need a scene comparison. Packs without this record use the base framing.

For the regular post-drink pose, the packer reads the installed weak and strong result chooser rows. The strong variants use the installed movies. The weak variants combine the installed front and back flipbooks on their shared canvas and preserve their keyframe durations in the selected video codec. The regular pose can loop until the next lineup is shuffled. Values from both glasses determine which result bank to use. Normal duel wins can use the installed standby pose and the chapter-specific victory reaction. The packer reads six selection rows from the local setup, including the tenth-round variant. It imports the installed movies and the two-layer animations into the optional victory reel (ID 4), using the pack's codec. A normal win waits for the current drinking sequence, presents the standby pose, and plays the selected reaction after confirmation. The duel summary becomes available when the clip ends. Pausing freezes the reaction. The original follow-up dialogue, special finale, and alternate overkill routes remain separate.

RPK1 kind 19, ID 0, stores `RRS1` and a little-endian 32-bit row count. The 12-byte rows hold strength, chapter, the tenth-round condition (0 for any, 1 for false, 2 for true), and a reserved zero byte. A little-endian 16-bit minimum and maximum intoxication are followed by the little-endian 32-bit looping clip ID. An existing pack update writes result cues at the end of reel 0 and preserves all earlier encoded video frames.

The victory table uses RPK1 kind 30 and ID 0. Its `VIC1` header holds the standby clip ID and row count as 32-bit values. Each 12-byte row stores the chapter and tenth-round selector as bytes, a reserved 16-bit zero, the minimum and maximum alcohol as 16-bit values, and the 32-bit clip ID. The standby loops and the selected reaction plays once.

For a first Chapter 1 victory, the optional local first-victory bank takes precedence over the chapter reaction. It imports the installed three paired flipbooks, the transition pose, eight voice lines, localized captions, music, and the win sting. After the seventh line, the original one-second wait precedes the duel summary on black. Closing the summary starts the one-second search transition with input locked. Movement returns as the bar fades in, then the final line plays at the top of the screen. Confirmation advances manual lines and pausing suspends the scene. The save records the win and XP at settlement, which prevents the first-win introduction from replaying on runs with a previous victory. FVS2 appends the summary wait, search wait, and search fade to the FVS1 timeline as three 60 Hz tick counts. When the source omits the fade duration, the renderer uses a half-second transition. Existing FVS1 banks use the same timing defaults. Packs without a first-victory bank use their existing victory sequence.

The first-victory table uses RPK1 kind 31 and ID 0. Its `FVS1` header stores the total and pre-settlement page counts, a music/sting bitmask and a reserved zero. Each eight-byte page holds a clip ID, one-based dialogue line, automatic flag and delay in 60 Hz ticks. Kind 32 and ID 0 contain the `FVT1` caption bank with a little-endian locale count, reserved zero and 16-byte locale descriptors. Each descriptor holds eight ASCII bytes for the language tag, a 32-bit offset and a 32-bit length for a standard eight-row `BDT1` block.

The optional duel view uses the installed duelist placement, the horizontal lens value and the main-game light rig with the imported bar geometry. The renderer caches a 640 by 360 background once per pack mount. Tabletop and victory videos key the bartender over it. Motion samples the background only, and the zero-alcohol profile has no wave displacement in this view. The camera is fixed at the room anchor for this renderer. The original moving camera and full volumetric lighting remain separate.

The duel-view table uses RPK1 kind 33 and ID 0. Its `DTV1` header stores a 32-bit spotlight count, the eye position, yaw, pitch and horizontal field of view, then two four-float vectors for sun color and direction. Each spotlight uses three four-float vectors for position and signed radius squared, direction and inner cutoff, and power and outer cutoff. A positive radius applies inverse-square attenuation.

The optional tray atlas is assembled from the installed drink icons and the glass actor's four flipbooks. The native tray shows the known lineup bottles, then plays the glass placement, idle, focus and pickup animations. The selected glass uses the authored clip rate. The native reveal mask still controls access to the drink name and alcohol value. The renderer uses the same glass frames for covered drinks and keeps the existing selection, fermentation and adjacency rules. Older packs use the basic tray display.

The atlas uses RPK1 kind 34 and ID 0. Its `DPA1` header holds a little-endian 16-bit tile count and a byte each for the bottle and clip counts. Each of four eight-byte clip records stores the first tile, frame count and IEEE 754 frame rate. The ETC2 RGBA8 body uses eight 128-pixel tiles per row. Frames within the bottle and glass groups share their respective authored canvas alignment.

Effect profiles use RPK1 kind 9 and asset ID 0. The payload begins with `RDP1` and a little-endian 32-bit profile count. Each 40-byte record has a binary64 threshold, then four binary32 values for wave amplitude, X and Y speed, and brightness, then binary32 RGBA for an explicit vignette. Alpha `-1` marks an inherited vignette. Profiles are sorted by threshold, with the baseline at zero. The game compares a single-precision alcohol fraction widened to binary64 against the strict cutoff.

The pause menu includes a trick guide. A compatible local pack supplies ten original card names, forty rank illustrations and descriptions in the fifteen game languages, and the alcohol requirement for each rank. New runs start with Check, Double-Fist, and Cool Off at rank one. Special ranks enter the guide when they appear in the player's hand. The guide stores discoveries in the run save. Existing saves recover the basic ranks from campaign progress and record special ranks as they appear in play. Guide details leave the current encounter paused. Packs without trick assets use built-in card names.

A compatible local pack also supplies the installed twenty player levels. Each row sets the base alcohol tolerance, hand capacity, and XP cost for this level on each difficulty. A fresh run using the local profile begins with 100 coins. At duel settlement, the port adds the positive alcohol from the player's drinks to lifetime XP, carries unused XP into the next level, and saves the result. The pause menu and duel summary show level progress. Existing saves preserve their balance and level when first mounted with the profile. Packs without the profile keep the native defaults.

The player-level asset uses RPK1 kind 29 and ID 0. Its `PLV1` header begins with a 32-bit signature and a 32-bit row count. The eight-byte rows contain two little-endian 16-bit XP costs (Straight and Strong), one byte each for alcohol tolerance and hand capacity, and two reserved zero bytes.

The hand timing table uses RPK1 kind 10 and asset ID 0. Its payload starts with `PHP1` and eight bytes for the animation rate, glass hold delay, gulp delay, visible alcohol delay, toast frame count, drink frame count, strong reaction threshold and a reserved zero. Delays use 60 Hz simulation ticks. The remaining bytes map each toast frame and then each drink frame to a zero-based texture slice.

The bar interaction loads two-line conversations from the installed bar-talk script and text table. The packer retains the order of its conditions and the pairs of lines in each random pool. The current campaign supplies the story stage, Silver Key flag, and the room-event tip for Lust. Challenge status and the separate Memo010 flag are reserved for game states that provide them. While a conversation is open, confirm advances to the next line, and cancel closes it. Its language follows the dialogue locale and uses English when that locale is unavailable. The subtitle off setting still allows interactive bar text. Each displayed line starts the matching original voice. The mixer plays speech over the current bar music and ends it when the conversation closes.

Bar dialogue routes use RPK1 kind 11 and ID 0. The `BDR1` header holds the case and line counts as bytes and the exchange count as a little-endian 16-bit value. Each eight-byte case contains a story stage, minimum table level, required flags, excluded flags, start index and count. The flags identify challenge mode, the Silver Key, Memo010 and the Lust Soul in that order. The two indices are little-endian 16-bit values. Each exchange contains two one-based line IDs. Kind 12 entries hold text coverage for each language. The `BDT1` header holds a little-endian 16-bit line count and reserved zero, followed by little-endian 32-bit offsets relative to the compressed payload. Each run encodes one to 128 pixels. The high bit selects a run of zeros and other runs carry literal coverage bytes.

For each bar dialogue line the packer also resolves the referenced animation and its local FileMediaSource. OpenReflux uses the original movie behind the counter, keys out the green background and aims the camera at the speaker for the conversation. The view returns to its former direction when the dialogue closes.

The optional bar reel uses RPK1 video reel ID 3 in the same codec as the other reels. Kind 14 and asset ID 0 hold its line map. The `BDM1` signature is followed by a little-endian 16-bit line count, a reserved zero and one little-endian 16-bit clip ID for each line. A zero clip ID leaves the current line without a movie. Updating a pack preserves the three main reels and replaces the optional bar reel and its cues.

During free exploration, the local pack can supply the installed standing pose and its placement in
the bar. The renderer faces the original masked plane toward the camera. The dialogue movie takes
its place as soon as the first frame arrives. The standing pose returns when the dialogue closes.

The standing pose uses RPK1 kind 17, ID 0, and width and height in the TOC. A `BST1` header
contains six 32-bit floats for center X/Y/Z, half-width, half-height, and the alpha cutoff. The remaining
bytes are the local texture encoded as ETC2 RGBA. Older packs continue to use their existing bar content.

The bar voice bank uses RPK1 kind 13 and ID 0, with TOC parameters 48000 Hz and one channel. A `BVA1` header holds a little-endian 16-bit line count and reserved zero. Each row has a little-endian 32-bit payload-relative offset, compressed byte count and mono PCM frame count. Each line is a separate zlib stream. It stores the low bytes of the signed 16-bit sample deltas followed by their high bytes. The mixer inflates one line into bounded scratch space and reconstructs the original samples in place.

The optional bar layout comes from the installed Env, Prop, InteractObject and Light_Search levels.
It uses the original mesh placements, base-color textures, tinted materials, masked bottle labels and the
emissive light planes. The packer reads the installed search room's directional and spot lights and
bakes their diffuse contribution into the static geometry. Emissive and unlit surfaces keep their material
shading. The bar's walkable area comes from
the floor and collisions extracted from the imported structural meshes. Interaction points use OpenReflux's
own rules. Packs created without the compatible levels use the fallback bar.

Set `OPENREFLUX_MESHOPT_LIBRARY` to an absolute path to a meshoptimizer shared library when building
a pack for a handheld that needs fewer triangles. The packer simplifies the imported geometry with normals
and UVs as attributes. It reduces dense decorative meshes, resamples the original color maps for a texture
array, and groups meshes within each area. The handheld loads the result from the local pack.

The RPK1 layout entry uses kind 15 and ID 0. The `B3D2` signature is followed by 32-bit batch and texture
counts. Each texture has 32-bit width and height followed by ETC2 RGBA data. Each batch starts with 32-bit
vertex, index and texture-slot values, flags and three float tints. Vertices store position, normal and UV as
floats. Indices are 16-bit. The mobile `B3M1` variant stores 256×256 ETC2 layers and puts tint, layer
number and flags in the vertex data. Each mobile batch starts with 32-bit vertex and index counts.
The lit `B3D3` and `B3M2` variants store diffuse RGB in place of normals on lit surfaces.
Material bit 7 marks an outline mesh and bits 8–9 store its zero-based slot. The gramophone and right painting retain the previous slot IDs. The left painting uses slot 2.
Kind 16 and ID 0 hold `BNV1` or `BNV2`, two 32-bit grid dimensions, three floats for
origin X, origin Z and cell size, then six pairs of float interaction coordinates. In `BNV2`,
three additional floats store the installed search movement speed, camera eye height, and horizontal
field of view. The grid follows with one byte per cell. The host uses elapsed frame time for bar walking.
All numeric fields use little-endian order.

RPK1 kind 35 carries the compatible rabbit and memo atlas for the walkable bar.
The importer reads the installed interaction boxes and PaperSprites. Six markers in the bar use the
native camera-facing billboards and their authored positions. Inspecting a marker records its own slot
and switches it to the memo. The restroom and private-room markers are gated by their separate rooms.
Older packs continue to use their existing bar interactions. During exploration, the status panel
and map are available with F2 or the controller's Back/Select button. Escape, O and Start open the in-game menu. Interaction prompts appear in range.

RPK1 kind 36 and ID 0 hold the optional static shadow volume for search mode. The `BSH1` header
stores the layout CRC-32C, depth, then the origin and extent as three floats each. The TOC fields
store width and height. The remaining bytes are x-fastest R8 probes baked from the layout's
opaque triangles and installed search lights. The renderer samples them once per lit bar fragment.
The prologue entry uses its own lighting and darker window grading. The shadow volume is used only in the free bar.

RPK1 kind 24 and ID 0 store fog profiles from the installed prologue, table, and post-match bar layers.
The `BFG2` rows are ordered as opening, table, free bar after victory, and free bar after defeat.
Each row contains the volume center and half extents, RGB fog radiance, fog base height, density
half-height, and distance scale. The renderer clips viewing rays to the active volume. Earlier
`BFG1` packs supply only the first two rows.

RPK1 kind 37 and ID 0 hold optional candle flame animation for the bar and its prologue entrance.
The packer reads the installed prop layer, including the authored poses, loop phases, sprite bounds
and frame durations. A `BFL1` header stores the frame rate, frame count, loop duration in ticks and
placement count. Frame rows store the sprite bounds and cumulative end tick. Placement rows store
the origin, horizontal and vertical basis vectors and starting phase in ticks. An ETC2 atlas follows.

The prologue lighting data includes contact shadows on the columns and arches during the opening
walk. The packer folds the short-range occlusion into the existing vertex lighting.

RPK1 kind 38 and ID 0 hold the optional armor and sword placements and the entrance-passage
geometry from the installed prologue layers. The payload uses the lit `B3D3` or `B3M2` layout
format with the entry lighting baked into its vertices. The renderer draws this separate geometry
during the first prologue scene. Flag bit 3 in the main layout hides the corresponding free-bar
armor and sword during that entry scene.

RPK1 kind 41 and ID 0 hold the optional passage backdrop during free exploration. The
importer uses the installed placement, mesh and textures of the striped wall and end door,
with the native search-light bake. The layer uses the same lit geometry format as the entry props.

RPK1 kind 42 and ID 0 hold the optional search-mode light texture for the gallery plaster.
The `BGL1` header identifies the main geometry by CRC and gives the world-space X/Y bounds
for a 512 × 128 RGB8 light texture. Bit 6 selects the gallery plaster in the main geometry.
The packer bakes the installed light placements and source radius against the imported geometry.
The renderer samples this texture in place of coarse vertex lighting and the room shadow volume
on that wall during free exploration.

RPK1 kind 39 and ID 0 hold optional surface detail for the first prologue scene. The `BNS1`
header binds the normals to the geometry CRC and declares the batch count, texture layer count
and layer dimensions. Each batch begins with a vertex count followed by signed normalized
geometry and light directions, four bytes each. The two-channel normal textures follow in
the same layer order as the base textures.

RPK1 kind 40 and ID 0 hold optional normal maps for selected surfaces in the main bar layout.
The `BNS2` header binds to the main layout CRC and lists its batch count, the number of active
normal layers and their dimensions. A zero vertex count skips a batch. In a populated batch,
the fourth byte of each packed surface normal selects a one-based normal layer. A zero layer
leaves that vertex material on its existing lighting path. The fourth byte of each packed light
direction holds contact occlusion from 0 to 127. The packer traces short rays around the vertex
normal against the existing bar geometry. The current import uses the installed door normal map,
its material strength and the contact occlusion during the opening walk.

To update an existing local pack and retain its other media and cue table, use `--base-pak`. Previously imported audio is retained if the decoder skips it.

```sh
dotnet run --project tools/reflux_pack -c Release -- \
  --steam-dir "$STEAM_GAME_DIR" --usmap "$GAME_USMAP" \
  --base-pak "$EXISTING_PAK" --output build/reflux_assets.pak
dotnet run --project tools/reflux_pack -c Release -- \
  --verify build/reflux_assets.pak
```

The original story prologue is loaded from the installed Steam game. A fresh run shows the first section before entering the bar. With the optional movement data, the player enters at the installed `OP_EnterBar` point and walks through the original overlap volume to begin the second section before continuing to the table. Earlier packs begin the second section when the player starts the first duel. The title menu also offers a replay that returns to the title and preserves the current run. Confirm advances dialogue and cancel skips the current section. The packer retains the comic panels, movie, event captions, voices and two music tracks as local assets. The in-room portions use the two imported light rigs on the bar geometry. The importer carries blackout durations and one-shot sounds from the installed comic and scene commands. The walking section loads the opening passage blocker and bartender wave from the installed game. The wave uses all 28 atlas frames over the two-second actor lifetime. The walking section also loads the opening spotlight parameters and the installed cone and lamp geometry. The renderer uses an additive beam and a local surface light. The comic safe area, caption anchors and available Latin dialogue font come from the installed widget assets. The native dialogue renderer reveals caption glyph clusters progressively. Confirm exposes the current line before advancing to the next page. Reveal timing uses the length of the source English text. The original timing, fog, framing artwork and full room lighting still need closer comparison.

RPK1 kind 20 stores the storyboard with a `PRL2` header and 12-byte rows. It retains support for older `PRL1` rows. Rows store the media cue, caption, voice flag, hold time and stem, followed by a sound mask, blackout target and fade time. Hold and fade times use 60 Hz ticks. Kind 21 stores the event captions by language. Kind 22 stores a normalized RGB lighting stream for each of the two room views and binds it to the CRC of the bar layout geometry. The packer appends the clip cues to reel 1 without re-encoding the earlier media.

RPK1 kind 23, ID 0, stores the optional movement and wave data. The 104-byte `PWL1` header holds the spawn pose, the horizontal trigger and blocker bounds, the world-space wave quad, and the atlas layout, duration and opacity. The ETC2 RGBA atlas follows the header. The packer reads the entry, overlap box, passage blocker and wave actor from the installed scene files.

RPK1 kind 25, ID 0, stores the optional prologue light fixture. A four-byte `BSP1` signature is followed by 18 little-endian floats for the spot position, color, inner and outer cone slopes squared, intensity, beam height range and material parameters. The cone and lamp meshes follow as 32-bit vertex and index counts, position, normal and UV floats per vertex, and 16-bit indices. The values and meshes are imported from the installed opening map and its referenced assets.

RPK1 kind 26, ID 0, stores the optional comic presentation. The `PCP1` header holds the page count, comic caption baseline and room caption inset. Two bytes per storyboard page mark comic mode and the duration of its caption reveal in 60 Hz ticks. Older packs keep their original native caption behavior.

The alternative fresh-pack command omits `--base-pak`. Use `--video-codec av1` when creating a fresh AV1 pack for VIM1S. The default profile is 720p30, and AV1 encoding requires FFmpeg with libaom. Existing H.264 packs still load. The base-pack update preserves the input codec and existing cues when it appends new clips.

AV1 packs use the same RPK1 clip IDs and timestamps. Flag bit 2 identifies IVF video reels, and cue byte offsets identify a packet header and its AV1 temporal unit. The VIM1S decoder accepts that unit through its `AV1F` queue. Desktop builds can use FFmpeg with libdav1d. Keep Steam data, local packs, save files and build outputs outside version control.

## Inspecting a local search save

`reflux_pack --inspect-search-save /path/to/GameData.sav` reads an original UE 5.8 game save and prints the recorded bar assignments, acquired souls and coin balance as JSON. Add `--steam-dir` and `--usmap` to resolve those soul IDs against the installed definitions and include prices, acquisition effects and placed interaction geometry where the map provides it. The command opens the input read-only. Keep local saves and inspection output outside version control.

### Transferring an original profile

RefluxPack 0.1.7 reads UE 5.8 `GameData.sav` files without modifying them. Omit `--profile-out` to inspect the profile as JSON. For a profile without an active search, use two unused output paths.

```sh
RefluxPack --inspect-profile /path/to/GameData.sav --profile-out /path/to/profile.opf
openreflux --ruleset classic --import-profile /path/to/profile.opf --save /path/to/native.sav
```

For an active search with bar offers or nonzero alcohol after a win, add `--steam-dir /path/to/game --usmap /path/to/game.usmap` to RefluxPack and `--pak /path/to/reflux_assets.pak` to OpenReflux. The 128-byte `OPF1` header can carry a trailing `SRO1`, `SRO2` or `SRO3` record. Only transfers with this record require a navigation pack.

Both `--import-profile` and `--import-search` accept `OPF1` or legacy `SRO1` with `--ruleset classic` or `--ruleset extended`. Resume with the same `--save` path and omit the import option. The native save retains the chosen ruleset and exact verified coin balance, XP, level, candles, stage, round, endings, keys, soul unlocks, trick ranks, pending effects and search offers.

Unsupported data, including nonempty `SeenPaintingIDs` with unverified identifiers, stops conversion before output creation. Neither step overwrites an existing file. Keep original and native saves, transfer files, inspection output, mappings and local packs outside version control.

### Isolated first-win search preview

Generate a reference from a local save recorded during the bar search after the first win.

```sh
dotnet run --project tools/reflux_pack -c Release -- \
  --inspect-search-save /path/to/GameData.sav \
  --steam-dir /path/to/installed/Content/Paks --usmap /path/to/game.usmap \
  --reference-out build/search.ref
build/x86_64_rel/openreflux --pak /path/to/reflux_assets.pak --search-reference build/search.ref
```

On VIM1S, use the AArch64 binary under the device's normal runtime with the local AV1 pack. Launch the binary with these arguments in place of the launcher script's regular save arguments. The preview loads straight into the bar with the recorded alcohol, coin balance, available offers and supported acquisitions. Aim at an offer and press X or E to inspect it. Buying spends the recorded price, removes the offer and unlocks the corresponding drink. Cancelling leaves the offer available. The preview uses its own confirmation panel and a view segment against the installed target boxes. The gramophone and both paintings use their installed outline mesh bindings. The focus color follows the object that the purchase action will inspect. The outline disappears when that offer is acquired. Packs made before the left painting binding continue to load and can still supply its target box through the separate reference.

The preview runs in memory and rejects `--save`. Relaunch to restore the starting reference. The reference file is created only at a new path and contains local recorded data. Keep it alongside local packs and fixtures. The `SRO1` format uses a 20-byte little-endian header with starting coins, alcohol, seven first-rank drink unlock flags, offer count, reach and radius. Each 52-byte offer contains a spot ID, drink index, price, world-space box center and three half-axis vectors. This covers the gramophone and both paintings for the recorded first-win search. With a newly packed reference scene, a successful purchase plays the keyed prayer movie over the bar, holds the first hand pose until confirmation, then plays the installed drink frame map and the acquisition effects. The native confirmation and result prompts are independent of the installed dialogue widgets. A package from before this import still supports the immediate purchase preview.

The optional RPK1 kind 44 uses an eight-byte `SAQ1` record with the source hand frame limit, drinking sound tick, result tick and a reserved byte. The packer reads those delays from the local acquisition sequence. The companion prayer video is reel 5, clip 1, encoded in the same codec and resolution as the local pack. The prayer source's AAC track is silent. The confession and gain effects come from the installed sound assets, and the hand uses the existing 24 fps slice map.

### Continuing a recorded search with a native save

Use the same local `search.ref` file and compatible local pack to create a fresh OpenReflux save that starts in the recorded bar search.

```sh
build/x86_64_rel/openreflux --pak /path/to/reflux_assets.pak \
  --import-search build/search.ref --save build/imported-search.sav
build/x86_64_rel/openreflux --pak /path/to/reflux_assets.pak --save build/imported-search.sav
```

The import creates the destination atomically and requires a new path. It starts with the recorded alcohol, coins, offers and supported acquired souls. The standard save holds those offers together with the target geometry. A purchase checkpoints the new balance and unlock before the acquisition presentation. Resume the native save from the title menu. The recorded offers remain available through exploration and are cleared when the next duel finishes. The imported save can continue normal play. The separate `--search-reference` option still runs the resettable preview in memory.

A native save remains 2,560 bytes. A marked record at byte 86 of a run snapshot occupies its existing 170-byte reserved tail. The native coin and unlock fields are authoritative. An all-zero tail carries no pending offers. The runtime reads v1 through v5 saves. It writes the earliest compatible version for the recorded features. Rank V searches require v3 and keep their purchased boosts in the search tail. The persistent room tip requires v4. An older extended save that records a room visit receives the tip on load. Version 5 stores pending buffs, stat and buff offers, the virtue mask and search capacity and usage.

### Offers after solo victories

An updated local pack can draw offers after extended solo victories in Chapters 1–5 when the result returns the player to the bar. The packer reads prices, draw weights, target boxes, interaction reach and supported prerequisites from the installed game. The port draws weighted offers without replacement. It seeds the draw from the duel checkpoint and leaves the bottle stream untouched. The native save keeps the offers, the player's current alcohol and the actual coin balance. A purchased upgrade raises the corresponding trick card tier when the associated special drink deals the card.

Rank V requires rank IV and an active unlock for its special drink. Its purchase doubles that drink's draw weight during the next duel, including lineup changes, and expires when the duel ends. Continuing a save before the duel keeps the effect. Each rank V offer can be purchased once per bar search. The installed common rewards carry no serialized draw weight. The port fills vacant slots with an equal draw from eligible rank V offers after its weighted offers. The complete original lottery and fixed rewards still need verification.

The local import includes all seven series. Envy's first rank requires the authored number of unlocked special drinks. Lust requires the `LustSoul` tip, which the installed room event grants on the first successful visit. The native room entry records that flag for the profile, including when a player reloads an earlier run snapshot. Bar dialogue uses the flag when selecting a route.

RPK1 kind 45 carries an optional `SDR4` catalog. The older `SDR1`, `SDR2` and `SDR3` catalogs still load. The header records the target and candidate counts, authored offer limit, reach and radius. Each target has a spot ID, three reserved bytes and 12 box floats. In `SDR2` and later versions, the candidate ID encodes the drink in its low three bits and the zero-based rank above them. The 16-bit price field contains the coin cost in its low ten bits and the native upgrade card ID above them. Rank V has zero weight and zero card ID. The final candidate field is one for a tip-dependent Lust offer and zero for other offers.

Run these optional checks with an updated pack that contains this catalog. Each output path must be new. The ranked-offer checks add the prerequisites to the first-win fixture, play another duel and reload the offers. The rank V check also purchases an offer, compares bottle draws with and without the boost, and checks expiry after the duel. The room-tip check enters the unlocked room, verifies migration and snapshot restore, and uses the resulting tip state to check normal Lust offers.

```sh
build/x86_64_rel/test_gate4_restroom_persistence --first-win-offers /path/to/reflux_assets.pak build/first-win.sav
build/x86_64_rel/test_gate4_restroom_persistence --ranked-offers /path/to/reflux_assets.pak build/first-win.sav build/ranked-offers.sav
build/x86_64_rel/test_gate4_restroom_persistence --rank-five-offers /path/to/reflux_assets.pak build/first-win.sav build/rank-five.sav
build/x86_64_rel/test_gate4_restroom_persistence --room-tip-offers /path/to/reflux_assets.pak build/first-win.sav build/room-tip.sav
```

### Wall mirror keys

An updated local pack reads the guaranteed Silver and Gold key offers and the associated chapter requirements. After three wins in Chapter 1 or 2, inspect the wall mirror and accept the key. It costs no coins and adds one slot to the hand capacity. The next duel starts the next chapter. Entering Chapter 3 removes both held keys. Each acquired key soul still contributes its hand bonus. The updated media pack adds the two key-specific prayer movies and their timed sound effects, followed by the installed drinking hand animation, the shared reveal movie and the corresponding key image and audio cues. Confirm the reveal to reach the acquisition message. The next confirmation starts the corresponding bar conversation when the pack contains the event data. Both responses are selectable with the controller, keyboard or pointer. The Silver answers lead to different replies. The captions and available voices come from the installed game. The installed entrance coordinates place the player at the bar. The entrance, speaker reveal and return to exploration use the fade timing from the local event data. The exchange uses the port's existing bar camera and animation renderer.

```sh
build/x86_64_rel/test_gate4_restroom_persistence --wall-keys /path/to/reflux_assets.pak build/first-win.sav
build/x86_64_rel/test_gate4_restroom_persistence --key-prayers /path/to/reflux_assets.pak build/first-win.sav
build/x86_64_rel/test_gate4_restroom_persistence --key-reveals /path/to/reflux_assets.pak build/first-win.sav
build/x86_64_rel/test_gate4_restroom_persistence --key-dialogue /path/to/reflux_assets.pak build/first-win.sav
build/x86_64_rel/test_gate4_restroom_persistence --key-entry /path/to/reflux_assets.pak build/first-win.sav
```

### Painting stories

Inspect the paintings in the room, restroom and bar to play their locally imported movie loops. An updated pack includes the caption order and positions from the installed scripts, localized text, and the original `bgm160` music. The film pack uses AV1 or H.264 according to the selected profile. Press Confirm to advance through the captions or Cancel to close the story. Closing it applies the existing triptych progression and checkpoints the result. Packs without the optional painting bank keep the direct inspection behavior. Building the bank with the music uses the same `OPENREFLUX_BINK_FFMPEG` decoder setting as the other imported music.

The room-event tip also checkpoints when the room entry grants it.

```sh
build/x86_64_rel/test_gate4_restroom_persistence --painting-scenes /path/to/reflux_assets.pak
```

## In-game controls

Press Esc or controller B during exploration or a solo match to open the game menu. It shows the current stage, coins, limit and candles. It can resume, open settings, return to the title, or quit. Returning to the title and quitting ask for confirmation. Look speed, walking speed and vertical inversion apply for the current session. Open Settings from the title or pause screen to select a 3D render resolution. Tap a preset or use Left/Right. The host saves the choice across launches. VIM1S defaults to 384 × 216 and MSI Claw defaults to Native.


## Battle Banter

These optional banks use asset ID 0 and little-endian fields.

- Kind 64 (`battle-banter.bin`) starts with `BBT1`, a `u16` row count, and a reserved zero `u16`. Each eight-byte row has four `u8` fields for event kind, sub-ID, minimum stage, and maximum stage, followed by a one-based `u16` voice and a zero `u16` flags field. Stages run from 1 through 5. Card and rule events use their card or rule ID as the sub-ID and fall back to 0.
- Kind 65 (`battle-banter-text.bin`) starts with `BTL1`, a `u32` locale count, and a reserved zero `u32`. Each descriptor has an eight-byte zero-padded ASCII language tag, a bank-relative `u32` offset, and a `u32` length. Each `BDT1` locale block contains a `u16` line count, a zero `u16`, and `count + 1` payload-relative `u32` offsets. Lines match the one-based voice indices. RLE expands each line to 800 × 68 coverage bytes. The low seven bits of each code give the run length minus one. The high bit selects zeros when set and literal bytes when clear.
- Kind 66 (`battle-banter-voices.bin`) sets Param0 to 48000 and Param1 to 1. Its `BVA2` header has a `u16` count and a zero `u16`, followed by rows of three `u32` fields for bank-relative offset, byte length, and frame count. Voice data is signed 16-bit mono PCM at 48 kHz.

Event kinds 1–13 are battle start, bottle wait, bottle confirm, bottle change, trick wait, trick card, glass wait, glass selected, cheers, Femme rule, duel win, duel draw, and duel loss, respectively.

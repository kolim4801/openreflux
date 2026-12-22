# Changelog

## v0.1.3

- Restored true 1:1 original visual parity across the duel and drinking loop, including full-brightness neon-pink backlit gothic arched bar windows with baked bloom across all three duel camera views and `LINEUP`, `PREP_CARDS`, `GLASS_PICK`, `TOAST`, `DRINK`, `REACTION`, and `RULE_CHANGE`.
- Added transparent 3D foreground bar-counter, tablecloth, prop, and pink candle flame occlusion layers, placing Femme behind the wooden counter and gothic tablecloth.
- Centered all three shimmering shot glasses on the tablecloth across `PREP_CARDS`, `GLASS_PICK`, and `TOAST`; restored the live `TRAY_START`, `TRAY_LOOP`, `TRAY_SELECTED`, and `TRAY_PICK` glass flipbooks; and kept the scoreboard visible through toasting, drinking, and reactions while keeping remaining glasses on the tablecloth during toasting and drinking.
- Added a dark mahogany scoreboard with a sleek horned ram skull, glowing neon-green eyes, unobstructed neon magenta and lime-green intoxication bars, a top-left active rule ribbon, and alternating gothic iron chain links. Restored ornate gothic frame cropping and fanned trick cards in `PREP_CARDS`, a translucent `RULE_CHANGE` modal backdrop, and clean outlined subtitles without pill boxes.

## v0.1.2

- The Lady stays visible behind the hanging bottle shelf and glowing pink shot glasses during Lineup, Trick Prep, and Glass Pick. All six `CT_MovieSource_Fam_V3:Idle` loops follow the BGM cursor, including the `BAR3D` standing bob and `Idle_C_01` drift. Banter appears in clean top-center subtitle pills.
- Restored the complete original UE5 SE/ME bank with slots 40–53, 42 extended gameplay SE cues (`0x80001..0x8002A`), eight concurrent mixer voices, and zero synthetic beeps.
- Expanded the Femme voice bank with `SYS_*`, `BAR_F_*`, `PAST_*`, and the full `BATTLE_*` set, plus idle duel chatter every 9 seconds and support for up to 1024 lines per `BVA2`, `BTL1`, or `BBT1` bank.
- Added opt-in silent stereo PCM capture via `OPENREFLUX_AUDIO_DUMP`.

## v0.1.1 (22 Dec 2026) — Full In-Duel Voice & 15-Language Subtitle Parity

- Added in-duel Femme banter with original voice playback, music ducking, and synchronized captions.
- Subtitle coverage spans duels, the bar, the prologue, Wall Mirror keys, the first victory, and all 11 endings in 15 languages.

## v0.1.0 (22 Dec 2026) — Early Preview (Active Development)

- Full visual and gameplay parity for the original loop covers the prologue and 3D entrance walk, 3D bar and spotlight lighting, Stage 1–5 duels with swirling crimson, violet smoke, and abyss backdrops, high-alcohol Femme poses and One_Shot movies, and the 40-rank Drunken Deception trick card guide.
- The campaign includes the 3D Restroom revive, triptych painting stories, Wall Mirror Silver and Gold keys, Bad Endings, and 99 Showdowns in Hell.
- Added Reflux Extended mode, a built-in LAN WebSocket PvP controller, and 15-language subtitles.
- RefluxPack supports Linux x64, Windows x64, and macOS arm64 for local asset packing.
- Verified 99 consecutive reel switches on MSI Claw and 99 hardware AV1 cue switches on Khadas VIM1S ARM64.

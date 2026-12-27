# Changelog

## [1.0.2]

2026-12-27

- Matched UE5 Bar search capacity (`clamp(1 + alcohol / 5, 1, 4)`), flat pricing (50c Bar soul, 10c Restroom Cursed Soul, free Mirror Key), and removed wall-frame glows for unavailable or exhausted offers. Added Sin Soul icons, names and effect text to `RFX_MENU_SEARCH_OFFER`, plus top-right Bar/Restroom coin and search counters.
- Added Stage-5 *99 Showdowns* Stool skip bribes: +5 rounds for 400c or +10 rounds for 800c, with clickable pointer support.
- Completed Femme's Deception parity: one-turn rule lifecycle via `bEndsFamSkillOnBegin`; `Rule_Roll_Serial` tracking for consecutive identical rolls, suggest modals and cut-ins; UE5 single/combo swap costs (50/100/200/300, `(A+B)*7/10`, 210 for Sudden Death + Chaos Trick, without Double/Triple multiplication); and Stage-5 `Fam_Table_Level` pools and combo rates.
- Matched bottle transforms for Sudden Death, Water Chaser, Hellspirytus, Armageddon and Astaquila, including halved Femme ABV, swap restore and immediate PvP rule lineup reroll. Trick Tax costs 100c (x2/x3 under Double/Triple) and blocks when broke; Puzzle retains its legacy 10c. Added 3x Cool Off Ending #02, uniform Blessed starting-card draw and the Classic 101 Rank-V 2x drink weight boost.
- Added direct duel mouse controls (`rfx_render_duel_pointer`) for Lineup Change/Lock In and styled/fallback Glass Pick slots, plus dual-rule `RFX_MENU_RULE_SUGGEST` and Prep HUD parity.
- Added `test_parity_full`: 9/9 CTests and 6/6 real-pack checks, with zero post-boot heap allocations.

## [1.0.1]

2026-12-26

- RefluxPack 0.1.7 exports original UE 5.8 profiles as `OPF1`. Classic 101 and Reflux Extended can import saves with or without an active search, preserving verified coins, unlocks, ranks, endings and campaign progress. Unsupported input fails before creating a save.
- Classic now applies `Soul_Trick_Ranks` and records the Lust tip on room visits. Imported Rank V boosts expire after one duel.
- Added `test_profile_transfer` for both rulesets, save and resume, duel completion, all 11 endings and corrupt input rejection.
- Updated release links, package filenames, checksums and the documented installer default.

## [1.0.0]

2026-12-26

- **Smoothness (S1–S20):** 16-slot lazy LRU `ui_str` texture cache; `dt`-damped `PREP_CARDS` hover, `GLASS_PICK` focus, and menu cursor glide; broadened `>60.5 Hz` camera/`rim_glow_warn`/`scene_blackout` interpolation; macOS Mach `mach_wait_until` pacing; radial deadzone and cubic stick curve; lock-free `rfx_audio_reaction_active` and pause fast-paths; O(1) double-buffered `bar_voice_buf[2]` swap; 8 ms exponential de-click ramp; serial-matched video upload/DMA-BUF skip; duel hold-last-frame guard; `dt`-damped `smooth_drunk_pct`; 2-pass batched candle halos/flames; resize FBO recovery; epsilon `bar_cache` camera compare; visual-only discrete yaw smoothing; and KMSDRM stepped walking resolution (`720p/540p/native → 360p`, `360p → 216p`, snapping crisp when stationary).
- **Performance (P1–P20):** 2-pass opaque-first front-to-back AABB sorting in `draw_free_lit_geometry` and `draw_free_mobile_geometry`; texture tie-break/bind dedup; precomputed AABB center/extent and branchless `bar_batch_visible`; transient FBO invalidations; bloom/cache tracking; viewport/FBO bind dedup; branchless CRT phosphor mask (`post_fx.frag`, `-7 inst`, `-0.25 cyc` on Mali-G31); `ui_sdf.frag` hot-mode reorder; branchless `etc2_decode.c` plus `restrict`; `restrict` tight loops in `decode_dialogue_text` and `decode_bar_voice`; hoisted invariants in `mix_audio_chunk_locked` / Room DSP; `flush_ui` state caching with full invalidation across non-UI passes; auto-scaled SW video decoder threads (`min(4, online CPUs)`); Linux page-aligned `madvise(MADV_WILLNEED)` hint; and C23 Release `-O3 -fno-math-errno -fno-trapping-math` (Ada flags unchanged for determinism).
- **Shader verification:** VIM1S Mali-G31 Panfrost shaderdb reports `60/60` shaders at `0:0 spills:fills` with `MESA_SHADER_CACHE_DISABLE=true BIFROST_MESA_DEBUG=shaderdb`; zero compile errors.
- **Desktop metrics:** `soak-99` improved from `57.61` to `57.97 fps`, with `51.00 MiB` RSS, `extra_sfx=45/45`, and `7/7` CTest PASS.
- **VIM1S metrics:** Mali-G31 Panfrost AV1 HW `soak-99` improved from `9.78` to `9.86 fps`; RSS fell from `120.76` to `93.39 MiB` (`-22.7%`); `max_switch_ms` improved from `0.026` to `0.025 ms`; `hw_active=1`.

## [0.2.7]

2026-12-25

- Fix Linux installer save persistence and launcher argument handling; default to the extended ruleset.
- Find RefluxPack on PATH as `RefluxPack`, `reflux_pack`, or `reflux-pack`.
- Fix the Level 4/5 overkill puke SFX race using `hud->match_outcome == 2` when intoxication updates are delayed.

## [0.2.6]

2026-12-25

- Parallel CMake builds make `reflux_sim` and `test_femme_chooser` wait for the `openreflux_ada` gprbuild dependency.
- `--help` and `-h` print usage to stdout and exit `0`; invalid flags print to stderr and exit `1`.
- KMSDRM `720p` and native modes automatically disable bloom to avoid Mali-G31 Panfrost GPU timeouts.
- `One_Shot_Exact` trick animations play in full, including `Pukey Kiss`. `Cancel` skips any trick clip; `Confirm` skips `Pukey Kiss` while still advancing short trick cards.
- Simultaneous-bust `CS_Battle_Draw` awards coins, gives non-overkill `Iron Stomach` and `Last Call` priority, plays the Femme puke one-shot and exhausted standby clip `525` when present, and triggers `BATTLE_DRAW` voice banter. The draw banner reads `DRAW - REPLAY ROUND` / `UNENTSCHIEDEN - RUNDE NEU`; replay starts at Turn 1 with candles and round progress preserved.
- Bar candles cast gently flickering amber halos over the cached room. Restroom candle lighting adds a second flicker harmonic.
- Animated specular glints sweep across tabletop shot glasses and shelf bottles.
- Match coverage exercises simultaneous busts, draw coin rewards, and saves by Iron Stomach or Last Call.
- RefluxPack 0.1.6 adds three optional Femme clips and three extra SFX. Packs generated with RefluxPack 0.1.5 remain compatible.

## v0.2.5

2026-12-25

- **Duel backdrops.** Baked backdrop resolution is independent of walking resolution. KMSDRM on VIM1S bakes at `720p`, desktop `NATIVE` bakes up to `2560` pixels wide, and fixed desktop modes bake at least `1280` pixels wide.
- **Desktop 4x MSAA.** Restored multisampling during bar exploration with soul hints active and in `RFX_SCENE_RESTROOM3D`. A single-sample, alpha-only pass accepts depth-equal fragments (`GL_LEQUAL`) to keep soul-hint IDs crisp.
- **Dithering.** Sub-LSB Interleaved Gradient Noise (IGN) in `bar3d.frag`, `bar_bloom.frag`, and `video_drunk.frag` smooths banding in dark gradients while preserving soul-hint alpha IDs.
- **Upscaling.** A 5-tap Contrast Adaptive Sharpening (CAS/RCAS) shader in `post_fx.frag` (`u_mode == 5`) sharpens scaled `216p`, `360p`, and `540p` rendering.
- **Sprite filtering.** Desktop bar sprites (`rabbits`, `standing_actor`, `wave`) now use trilinear mipmaps and maximum anisotropy alongside UI chrome and cards. KMSDRM retains ETC2 textures without mipmaps.
- **Performer chroma key.** Luminance-preserving green despill and anti-aliased silhouette smoothing in uniform control flow clean up keyed edges.
- **CRT and candle glow.** CRT post-FX runs at `highp` with 4-tap phosphor bloom and halation, subtle edge-weighted RGB convergence, and smooth SDF rounded bezel corners. The Restroom gains warm additive candle glow halos.
- **Audio.** An always-on soft-knee `tanh` ceiling limiter controls peaks. Per-sample exponential gain ramps keep BGM, SFX, voice, and reverb-wet changes click-free. A 2-tap stereo early-reflection ring buffer feeds the Schroeder reverb tail and clears when the silence bypass kicks in after 3 seconds.
- **Femme reaction audio.** Play `BOTTLE_CONFIRM` on leaving lineup, prioritize `CHEERS` over `GLASS_SELECTED`, queue `DUEL_WIN`, and trigger `SYS_EXIT` on quit and return-to-title dialogs. Enable intermediate-ABV drink reactions and play MadnessBell swirl, coin-toss, and modal dialog SFX.

### Verification

- **Khadas VIM1S.** All 19 compiled fragment shaders recorded `0:0` Bifrost fragment register spills. Hardware AV1 `soak-99` recorded `hw_active=1`, `switches=99`, `avg_switch_ms=0.007 ms`, and `total_mb=77.99 MiB`.
- **Desktop.** `7/7` CTests passed in `1.67s`.

## 0.2.4

2026-12-25

### Khadas VIM1S

- All 9 scenes ran faster on Mali-G31 Panfrost with OpenGL ES 3.1 Mesa 25.0.7. All 20 fragment shaders recorded `0:0` Bifrost register spills.
  - `bar3d_panning_216p_nobloom` went from 103.0 to 64.9 ms (1.59x, 9.7 to 15.4 FPS).
  - `bar3d_panning_360p_nobloom` went from 294.9 to 225.2 ms (1.31x).
  - `bar3d_panning_720p_bloom` went from 638.9 to 608.1 ms (-4.8%).
  - `bar3d_static_cached_720p` went from 15.1 to 11.8 ms (1.28x, 84.7 FPS).
  - `bar3d_static_crt_720p` went from 28.2 to 20.2 ms (1.39x, 49.4 FPS).
  - `duel_lineup_L1_720p` went from 146.5 to 117.4 ms (1.25x).
  - `duel_prep_5cards_L2_720p` went from 96.9 to 91.1 ms (-6.0%).
  - `duel_glass_pick_L4_mosaic_720p` went from 115.2 to 105.0 ms (1.10x).
  - `restroom_720p` went from 128.4 to 121.1 ms (-5.7%).
- Hardware AV1 `soak-99` recorded `hw_active=1`, `switches=99`, and `avg_switch_ms=0.008 ms`.

### Desktop / Cross-Platform (x86_64, Linux/Windows/macOS)

- Reduced `soak-99` peak RSS from 265.34 to 51.04 MiB (5.2x lower) by deferring `rfx_mmap_release_cold_pages` until after the full asset mount.
- Reduced asset mount time (`MOUNT_MS`) from 4492.7 to 1807.0 ms (2.49x faster). `bar3d` panning ran 1.37x–1.52x faster, and `restroom_720p` ran 1.61x faster (84.2 to 52.2 ms).
- Specialized the `bar_lit_opaque` and `bar_lit_masked` shaders with KMSDRM vertex room fog, precomputed sRGB tint, and state caching. Also specialized `bar_restroom`, `video_backdrop`, and `video_keyed_nv12` / `external_keyed`.
- Added tile-GPU `glInvalidateFramebuffer`, skipped the bloom pass when bloom is off, and scissor-clipped overlays, duel foreground, and soul hints. Batched bar rabbits, made PBO uploads contiguous, and deduplicated Panfrost EGLImages.
- Bypassed idle audio reverb after 3 seconds of silence. Enabled Release `-O2` with `-mtune=cortex-a35` on `aarch64`, used ARMv8 hardware CRC32C on Apple Silicon, and unrolled the CRC32C loop 4x.
- Restored pure `highp` shaders and eliminated register spills across all Bifrost fragment shaders. Visual parity checks on x86_64 measured 76.27–112.55 dB PSNR (`max=1`).

## v0.2.3

- Added optional pure-C23, zero-dependency **Room Audio / DSP** under `Settings -> Audio & Video -> ROOM AUDIO`. Default `OFF` preserves exact 1:1 dry parity; `room_reverb` persists in `settings.cfg` via `rfx_host_settings_t` byte 10 with zero ABI change. Scene-aware Schroeder/Freeverb-lite stereo reverb adds a warm `BAR3D` lounge, tiled `RESTROOM3D` mirror slapback, and subtle `TABLETOP` intimacy, alongside intoxication-linked biquad low-pass warmth, subtle L/C/R glass panning (`pan_slot`), and a smooth `tanhf` soft bus limiter.
- Optimized shaders and GL sync (`61ca74d`): panning `bar3d` is `2.01x` faster (`332.12 ms -> 164.86 ms`), CRT post-FX `1.54x` faster (`15.02 ms -> 9.78 ms`), and `PREP_CARDS` `1.16x` faster (`33.18 ms -> 28.72 ms`). Cached MSAA blit validation removes the per-frame `glGetError()` pipeline stall; other changes skip MSAA on software rasterizers, precompute sRGB tint per vertex, skip opaque `compute_backdrop()`, remove discarded CRT/Retro fetches, and use integer `bayer4()` bit ops.

## v0.2.2

- Narrowed and shifted the timed-puzzle `PREP_CARDS` title banner (`x=166, w=654, y=90`) to clear the top-left `ESC` icon, top `Speed Clock`, and top-right scoreboard.
- Applied gothic torn-parchment styling and mixed-case labels to `RFX_MENU_QUIT`, `RFX_MENU_RETURN_TO_TITLE`, `RFX_MENU_RESTORE_ERROR`, and fallback pause labels: `Quit Game`, `Title Screen`, `Cancel`, `Back`, `Drunken Deception`, and `Settings`.
- Updated README performance table byte sizes and live v9 [Deep-Dive](https://youtu.be/eIy6_V_2OS0) and [Companion Short](https://youtube.com/shorts/8a8NGaKM5I8) links.

## v0.2.1

- Applied 1:1 gothic torn-parchment UI polish across all v0.2.0 menus and HUD: centered seventh Extras Hub button, Relic Shop icons and layout without a duplicate coin or top line, non-overlapping left-side Puzzle hint card, bright emerald checkmarks, dark pill behind the speed clock, and Pit-Stop GoddessKey sizing.
- Matched original UE5 `PREP_CARDS` card-view and hover-popup behavior 1:1: turn start, post-card-play, Cancel, and mouse-off show unobstructed fanned cards with a glowing `Pick a Shot` and no popup; hover or keyboard/gamepad navigation through `rfx_render_prep_focus_card` lifts the focused card and shows the bottom torn-parchment popup. Added inverse-rotated card hit-testing and popup hit-test exclusion, and cleaned up the HUD by hiding `CROWD VOTE` and tucking `Speed Clock` / `2ND RULE` inside the frame.

## v0.2.0

- Restored exact 1:1 original UE5 Bar Scene parity across 54 souls: 35 Sin, 2 Key, 3 Cursed (`10c`) at the Restroom Mirror on loss (`+5/+8/+12` cumulative, `+25` maximum intoxication), 3 Lost (`50c`) ranking up Check/Double-Fist/Cool Off, 7 Virtue (`50c`, `+5` maximum intoxication each), 4 Common next-round buffs (`50c`), Black Bunny (`+50c` plus trophy), and Bar Drink (`Rule_Gauge=1`). Added animated floating 3D soul ghosts, active buff chips, and `RFX_MENU_SEARCH_OFFER` details.
- Added Bar Tab Relics shop with 8 charms, including Iron Stomach and Bartender's Ear; 24 handcrafted one-turn Lethal Puzzles (`openreflux-puzzles`); and Daily Seeded Challenge (`YYYY-MM-DD`) with score/grade `S/A/B/C`, receipt code, Top-8 Hall of Fame, 8 Mutators, and Ascension 1-10 (`openreflux-challenges`).
- Added Play-as-Femme Reverse Boss, Couch Pass-and-Play with privacy curtain, and LAN Crowd Rule Voting (`VOTE` over `:8666` / `femme_ctrl.html`).
- Added Endless "Last Call" Survival with dual rules from R4 and a Restroom Pit-Stop modal, plus Speed Bar Turn Clock (`Off/8s/12s/15s/20s/30s`).
- Added Adaptive Femme AI Personalities (`Classic`, `Calculating`, `Chaotic`, `Mind-Gamer`) with emote tells.
- Added 16 Bar Trophies that unlock 4 bonus post-processing shaders (`CRT Scanlines`, `1-Bit Noir`, `Retro 216p`, `Neon Overdrive`) via `shaders/post_fx.frag`.
- Fixed `Menu_Trophies` Enter/click shader selection and `2ND RULE` / `TELL` badge placement.
- Save v5 data fits inside unused bytes of the existing 2,560-byte save and remains backward compatible with v1-v4 saves. Zero `.pak` changes: `h264_v11.pak` and `av1_v11.pak` are unchanged.

## v0.1.6

- Upgraded bar bloom to a 4-level Dual-Kawase pyramid (3 levels on KMSDRM) with tighter neon highlight thresholds and soft magenta spill preservation, plus ACES filmic tonemapping, desktop 4x MSAA, trilinear mipmaps, and 8x anisotropic filtering (disabled on KMSDRM).
- Added 2-pass shallow-DoF bokeh on cached duel backdrops, comic black cel ink outlines (`MI_PP_SRSOutline`) on non-emissive 3D bar props, and a warmer 3-octave smoky volumetric spotlight cone with dust motes and top lamp flare.
- Added exact UE5 overlay filter parity across all duel phases (`u_backdrop_only` unified `M_PostProcess_Drunk` + `DA_PPDark_MainGame` grain/vignette, `MI_PP_LevelLook_L2` swirling crimson smoke + S-curve LUT, `MI_PP_LevelLook_L3` `T_LevelLook_Screen_L3` pink veil + marbled edge + cool moonlit `LUT_L3_Fam`, and `MI_PP_LevelLook_L4` `Blobs_L4` + monochrome `LUT_L4_Fam` + swirl-free color-blended elliptical 20x20 mosaic honoring `MosaicOffStates`).
- Kept Femme continuously present during clip seeks via held DMA-BUF fallback, added warm-pink backlight hair light-wrap and cleaner green-screen despill, reset stale video uniforms in `begin_room_sprites()` (fixing the Restroom skull candle red box), upgraded dual-layer glass reflections, glowing `?` halos, sculpted plum-charcoal horned ram skull crest, 60 px / 34 px serif scoreboard numerals, and moonlit Restroom gnarled window branches, wall shadows, Fresnel ink silhouettes, and tighter frost vignette.
- Zero `.pak` format changes (compatible with existing `h264_v11.pak` and `av1_v11.pak`).

## v0.1.5

- Accumulate mouse and touch look deltas across zero-tick frames above 60 Hz and interpolate 3D camera movement (`cam_pos`, `cam_yaw_rad`, `cam_pitch_rad`, `drunk_shader_pct`) on VSync displays above 65 Hz.
- Use a 16,384-slot UI instance VBO ring with orphaning and cached framebuffer, viewport, and depth/alpha state to remove steady-state `glGetError()`/`glGetIntegerv()` syncs. Extend the static 3D bar FBO cache to SDL3 desktops and handhelds with matching depth format, and pre-bake title-screen duel backdrops progressively, one pair per frame.
- Add a three-frame ready video ring with non-blocking interactive cue handoff; hardware decode via VA-API on Linux, D3D11VA on Windows, and VideoToolbox on macOS with automatic software fallback; held-frame VA-API `EGLImageKHR` reuse; planar YUV420P shader conversion without scalar CPU chroma interleave; and double-buffered GL PBO uploads with direct fallback.
- Use non-blocking KMSDRM atomic page flips (`DRM_MODE_ATOMIC_NONBLOCK | DRM_MODE_PAGE_FLIP_EVENT`) with synchronous fallback, SDL3 hardware-driven `SDL_SetAudioStreamGetCallback` in place of the 5 ms polling thread, and a dedicated sleeping bar-voice zlib decode worker with staging buffer for SDL3 and KMSDRM ALSA. Add a Windows high-resolution waitable timer for non-VSync pacing and Ada `openreflux_ada_save_revision` dirty tracking to eliminate per-tick 2.5 KiB save exports.
- Fix headless `!c->gl_ready` guards in `release_bar_layout()`, `release_bar_framebuffer()`, `release_bar_geometry()`, and `rfx_render_mount_pak()` to prevent null GL function pointer crashes on Windows and macOS.
- Add `gnat` to the `windows-x64` Debian trixie CI job so `gprlib` finds `gnatbind`.

## v0.1.4

- Added native Windows `x64` (`openreflux.exe`, 653 KiB) and macOS `arm64` (`openreflux`, 517 KiB) engines with Desktop OpenGL Core, a pure-C23 ETC2-EAC decoder fallback, and portable Win32/macOS file mapping, clocks, and `poll`/`WSAPoll` PvP networking.
- Added GPU NV12 fragment shader conversion with zero duplicate frame uploads and removed the 8.29 MiB static `sw_rgba` buffer. Added an async single-owner video decode worker with slice multithreading and delayed frame-2 prefetch, progressive duel backdrop caching, cached EGLImages/DRM FBs/uniforms, fast non-modeset KMS flips, a dedicated audio thread, a coalescing background save writer, and adaptive VSync fixed-timestep pacing.
- Added Linux `x86_64` hardware video decode through FFmpeg VA-API and zero-copy linear NV12 DMA-BUF mapping, with automatic transfer/software fallback.
- Added SDL3 Audio on Linux `x86_64`, Windows, and macOS, with zero desktop ALSA dependency; ARM64 KMSDRM retains blocking ALSA.
- Added an Audio & Video settings submenu with Master, Music, SFX, and Voice volume sliders, Fullscreen, Bloom, Gamepad Rumble, and FPS HUD, persisted in portable `settings.cfg`. Hotkeys: `F11`/`Alt+Enter` fullscreen, `F3` FPS HUD, and `F9` mute.
- Added gamepad haptic rumble cues for clinks, drinking, trick cards/cut-ins, rule changes, wins, and heavy intoxication hits.
- Added resolution-scaled duel backdrop baking and a bloom toggle for ARM64 handhelds/SBCs such as Khadas VIM1S, plus architectural contact occlusion (`codex/architecture-shadows-candidate`).
- Added one-click `--auto-steam` discovery to RefluxPack and the Linux installer using `libraryfolders.vdf` and `appmanifest_4150720.acf`.
- Added GitHub Actions CI for Linux `x86_64`, Linux `aarch64` (including a zero FFmpeg check), RefluxPack, Windows `x64`, and macOS `arm64`.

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

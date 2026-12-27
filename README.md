# OpenReflux — Native C23 + Ada 2022 Port of Drunken Goddess Reflux (v1.0.2 Stable)

> **Status — Stable Release (v1.0.2)**
> OpenReflux v1.0.2 runs natively on Linux `x86_64` and `aarch64`, Windows `x64`, and macOS `arm64`. RefluxPack 0.1.7 adds profile transfer. Packs from 0.1.5–0.1.7 remain compatible.
>
> **Clean-Room Release (Zero Game Data)**  
> OpenReflux is licensed under `GPL-3.0-or-later` and ships zero copyrighted game assets. It requires a legal Steam copy of [*Drunken Goddess Reflux* (`PUKEY GODDESS SHOT TRICK`, Steam AppID `4150720`)](https://store.steampowered.com/app/4150720/).
>
> **Official Website & Direct Downloads** · [goodoldgames.dev/en/page/drunken-goddess-reflux](https://goodoldgames.dev/en/page/drunken-goddess-reflux)  
> **Public Source & Releases** · [github.com/kolim4801/openreflux](https://github.com/kolim4801/openreflux)

## Watch OpenReflux in Action

The OpenReflux v0.2.5 comparison videos showcase visual and audio polish side-by-side with the original Steam UE5: 4x MSAA, IGN shadow dithering, a cleaner Femme cutout, upgraded CRT/CAS, restroom candle halos, soft-knee audio limiting, and full Femme voice reaction fixes.

- [Deep-Dive](https://youtu.be/7fVQNDDPpN0) · 1080p
- [Companion Short](https://youtube.com/shorts/olKV81VK2Xc)

## Why OpenReflux? — Performance vs. Original UE5

| Measure | Original UE5 | OpenReflux |
| --- | --- | --- |
| Engine binary | 144.4 MiB (`PUKEY_GODDESS_SHOT_TRICK-Win64-Shipping.exe`, Unreal Engine 5.8) | Linux `x86_64`: 680 KiB (`695,872 B`); Linux `aarch64`: 712 KiB (`728,760 B`); Windows `x64`: 738 KiB (`755,200 B`); macOS `arm64`: 606 KiB (`620,536 B`). |
| Runtime stack | Windows x64 UE5 requires Proton/Wine on Linux and cannot run on ARM64 SBCs. | Native C23 + Ada 2022, GLES 3.0+ or Desktop OpenGL Core, SDL3 Audio on desktop and ALSA on ARM64 KMSDRM, zero garbage collection, a fixed 64 KiB static Ada core arena, and memory-mapped RPK1 packs. |
| Linux x86_64 | Windows x64 only (requires Proton/Wine on Linux). | Zero ALSA; CTest `7/7` synthetic + real `h264_v11.pak` (`test_abi_layout`, `test_gate4_restroom_persistence`, `test_v2_features`); headless soak-99: `58.71 fps`, `0.003 ms` average switch, `265.12 MiB` RSS, `99/99` switches, `extra_sfx=42/42`. |
| Linux handheld | Windows x64 only (requires Proton/Wine on Linux). | MSI Claw (`x86_64`), prior `19bdc64` run (Claw offline for v0.1.6): `59.99 fps`, `0.003 ms` average / `0.021 ms` maximum switch, `239.07 MiB` RSS (−57.4% vs prior build), `99/99` switches, `extra_sfx=42/42`. |
| Single-board ARM64 | Not available (no ARM64 UE5 build). | Khadas VIM1S (`aarch64`, Mali-G31 Panfrost, zero FFmpeg): `201.06 MiB` RSS, `hw_active=1`, hardware `AV1`, `0.009 ms` average switch, `99/99` switches, `extra_sfx=42/42`. |
| Windows x64 | Native Windows build. | `openreflux.exe`, Wine soak-99: `57.09 fps`, `0.004 ms` average switch, `99/99` switches, `extra_sfx=42/42`. |
| macOS arm64 | Not available. | Apple Silicon native Mach-O, `7/7` CTests PASS (`3.38s`). |
| Saves and determinism | Unreal Engine save format. | Deterministic 2,560-byte atomic saves (`v1`–`v5`) with reproducible PRNG duel seeds. |

### v1.0.2 (2026-12-27)

- Matched UE5 Bar searches, offer pricing and HUD, plus Stage-5 *99 Showdowns* Stool skip bribes.
- Completed Femme's Deception rule, swap, bottle and Trick Tax parity; added direct duel mouse controls and dual-rule UI parity.
- Added `test_parity_full`: 9/9 CTests and 6/6 real-pack checks, with zero post-boot heap allocations.

### v1.0.1 (2026-12-26)

- [Transfer an original UE 5.8 profile](docs/RPK1_FORMAT.md#transferring-an-original-profile) into Classic 101 or Reflux Extended, with or without an active search. RefluxPack 0.1.7 exports `OPF1` with `--inspect-profile` and `--profile-out`. Use `openreflux --import-profile` to create a native save that preserves verified unlocks, coins and progress exactly. Unsupported data stops the transfer.
- `test_profile_transfer` covers both rulesets, resuming and completing a duel, all 11 endings and malformed inputs.
- Updated [release links and package names](#downloads-v102), including the macOS ARM64 packer.

### v1.0.0 Stable (2026-12-26)

- **Smoothness (S1–S20):** 16-slot lazy LRU `ui_str` texture cache; `dt`-damped `PREP_CARDS` hover, `GLASS_PICK` focus, and menu cursor glide; broadened `>60.5 Hz` camera/`rim_glow_warn`/`scene_blackout` interpolation; macOS Mach `mach_wait_until` pacing; radial deadzone and cubic stick curve; lock-free `rfx_audio_reaction_active` and pause fast-paths; O(1) double-buffered `bar_voice_buf[2]` swap; 8 ms exponential de-click ramp; serial-matched video upload/DMA-BUF skip; duel hold-last-frame guard; `dt`-damped `smooth_drunk_pct`; 2-pass batched candle halos/flames; resize FBO recovery; epsilon `bar_cache` camera compare; visual-only discrete yaw smoothing; and KMSDRM stepped walking resolution (`720p/540p/native → 360p`, `360p → 216p`, snapping crisp when stationary).
- **Performance (P1–P20):** 2-pass opaque-first front-to-back AABB sorting in `draw_free_lit_geometry` and `draw_free_mobile_geometry`; texture tie-break/bind dedup; precomputed AABB center/extent and branchless `bar_batch_visible`; transient FBO invalidations; bloom/cache tracking; viewport/FBO bind dedup; branchless CRT phosphor mask (`post_fx.frag`, `-7 inst`, `-0.25 cyc` on Mali-G31); `ui_sdf.frag` hot-mode reorder; branchless `etc2_decode.c` plus `restrict`; `restrict` tight loops in `decode_dialogue_text` and `decode_bar_voice`; hoisted invariants in `mix_audio_chunk_locked` / Room DSP; `flush_ui` state caching with full invalidation across non-UI passes; auto-scaled SW video decoder threads (`min(4, online CPUs)`); Linux page-aligned `madvise(MADV_WILLNEED)` hint; and C23 Release `-O3 -fno-math-errno -fno-trapping-math` (Ada flags unchanged for determinism).
- **Verified metrics:** Desktop `soak-99` `57.61 → 57.97 fps`, `51.00 MiB` RSS, `extra_sfx=45/45`, `7/7` CTest PASS. VIM1S Mali-G31 Panfrost AV1 HW `soak-99` `9.78 → 9.86 fps`, `120.76 → 93.39 MiB` RSS (`-22.7%`), `max_switch_ms` `0.026 → 0.025 ms`, `hw_active=1`, and `60/60` shaders `0:0 spills:fills` (`MESA_SHADER_CACHE_DISABLE=true BIFROST_MESA_DEBUG=shaderdb`); zero compile errors.

### v0.2.6 graphics and audio (2026-12-25)

- Bar candles cast gently flickering amber halos, restroom candles use a second flicker harmonic, and animated glints sweep across tabletop shot glasses and shelf bottles.
- RefluxPack 0.1.6 adds three Femme clips and three extended SFX.

### v0.2.5 graphics and audio (2026-12-25)

- Duel backdrops bake independently of walking resolution. Desktop bar exploration and the Restroom regain 4x MSAA, with crisp soul hints in the bar.
- Sub-LSB dithering smooths dark gradients, 5-tap CAS sharpens scaled rendering, and desktop mipmaps with maximum anisotropy improve bar sprite filtering.
- Performer chroma keying reduces green spill and smooths silhouettes. CRT mode adds phosphor bloom, subtle RGB convergence, and rounded bezel corners. Restroom candles cast warm glow halos.
- Audio gains ramp smoothly, an always-on soft-knee limiter controls peaks, and stereo early reflections feed the room reverb tail.
- Five Femme reaction voice, banter, and SFX wiring fixes cover `BOTTLE_CONFIRM`, `CHEERS` priority, queued `DUEL_WIN`, `SYS_EXIT`, intermediate-ABV drink reaction voices, MadnessBell swirl and coin-toss SFX, and modal dialog SFX.
- Verification covered `0:0` Bifrost fragment register spills across all 19 compiled fragment shaders and hardware AV1 `soak-99` on VIM1S (`hw_active=1`, `switches=99`, `avg_switch_ms=0.007 ms`, `total_mb=77.99 MiB`). Desktop CTests passed `7/7` in `1.67s`. See the [v0.2.5 changelog](CHANGELOG.md#v025) for details.

### v0.2.4 performance

- **Khadas VIM1S (Mali-G31 Panfrost).** All 9 benchmark scenes ran faster, with `0:0` Bifrost register spills across all 20 fragment shaders. At 216p with bloom off, bar panning went from 103.0 to 64.9 ms (1.59x, 9.7 to 15.4 FPS). The hardware AV1 `soak-99` recorded `hw_active=1`, `switches=99`, and `avg_switch_ms=0.008 ms`.
- **Desktop.** `soak-99` peak RSS fell from 265.34 to 51.04 MiB (5.2x lower), and asset mount time fell from 4492.7 to 1807.0 ms (2.49x faster). Bar panning sped up 1.37x–1.52x, and `restroom_720p` went from 84.2 to 52.2 ms (1.61x). See the [v0.2.4 changelog](CHANGELOG.md#024) for the full benchmark results.

## v0.2.0 Replayability & Bar Parity

- **Bar parity:** Exact 1:1 UE5 Bar Scene 54-soul stat parity, animated floating 3D soul ghosts, active buff chips, and `RFX_MENU_SEARCH_OFFER` details.
- **Bar Tab Relics:** Shop with 8 charms, including Iron Stomach and Bartender's Ear.
- **Lethal Puzzles:** 24 handcrafted one-turn puzzles; use `[R]` to reset and `[F2]` for a hint.
- **Daily Seeded Challenge:** Date seeds, grades, receipt codes, Top-8 Hall of Fame, 8 Mutators, and Ascension 1-10.
- **Social play:** Play-as-Femme Reverse Boss, Couch Pass-and-Play with privacy curtain, and LAN Crowd Rule Voting.
- **Endless and timed play:** "Last Call" Survival with dual rules and Restroom Pit-Stop, plus the Speed Bar Turn Clock.
- **Adaptive Femme and trophies:** Four AI personalities with emote tells; 16 Bar Trophies unlock four bonus shaders.

Find these features in the **Extras & Modes** menu. During puzzles and boss play, use `[R]` to reset a puzzle, `[F2]` for a hint, and `[1-4]` to bluff as Femme.

## What Makes OpenReflux Unique (Beyond 1:1 Parity)

- **Optional ROOM AUDIO.** Enable scene-aware reverb and subtle audio processing under Settings -> Audio & Video -> ROOM AUDIO; it defaults to OFF for dry parity.

- **Smooth motion and playback.** High-refresh input accumulation and camera interpolation, cached GPU state and rendering, queued hardware video decoding and PBO uploads, and non-blocking display and audio pacing reduce stalls.

- **Original game loop and visual parity.** The prologue and 3D entrance walk lead into 3D bar exploration and spotlight lighting. Stage 1–5 duels feature crimson vortex, violet smoke, and abyss backdrops, plus the bottle lineup, the 40-rank Drunken Deception trick card guide, high-alcohol Femme poses, and One_Shot reactions. The campaign includes Wall Mirror Silver and Gold keys, 3D Restroom revives, triptych painting stories, Bad Endings, and 99 Showdowns in Hell.
- **v0.1.6 visual and overlay filter parity.** Original UE5 overlay filters include drunk ripple wave distortion, Level 2 swirling crimson smoke, Level 3 moonlit shadow veil, Level 4 monochrome pixel mosaic, and Restroom frost. Comic cel ink outlines, Dual-Kawase neon bloom, shallow-DoF bokeh windows, continuous Femme presence when picking cups and drinking, and original giant fanned tarot cards with a `112×198` tarot catalog aspect ratio complete the visuals.
- **Bar visuals.** Lady is always visible behind the hanging bottle shelf and glowing pink shot glasses, with beat-synced idle loops.
- **Original UE5 SFX bank.** RefluxPack 0.1.6 supports 45 extended cues, played through 8 mixer voices without synthetic beeps.
- **Reflux Extended Mode (`--ruleset extended`).** Enables the extended duel and campaign rules. The installer defaults to extended; pass `--ruleset classic` for Classic 101.
- **Built-in LAN WebSocket PvP (`--pvp-port`).** The engine serves the embedded `femme_ctrl.html` controller for a second player on the local network.
- **Story routes flowchart.**
- **616 original voiced Femme lines and 15-language subtitle parity.** The voice bank includes 297 banter lines/triggers in 11 languages, 211 bar, 67 endings, 19 reactions, 14 prologue, and 8 first-victory lines. Subtitles cover duels, the bar, the prologue, Wall Mirror keys, the first victory, and all 11 endings. Select the subtitle language with `OPENREFLUX_SUBTITLE_LANGUAGE`, for example `de` for German or `off` to hide subtitles.
- **Selectable 3D render resolution scaling.** Choose Native, 720p, 540p, 360p, or 216p under Settings. The interface and video stay at output resolution.

## Downloads (`v1.0.2`)

The current packer is RefluxPack 0.1.7. Packs generated with RefluxPack 0.1.5–0.1.7 still work.

| Target | Packages |
| --- | --- |
| Linux x86_64 engine | `openreflux-1.0.2-linux-x86_64.run`, `openreflux-1.0.2-linux-x86_64.tar.gz` |
| Linux ARM64 engine | `openreflux-1.0.2-linux-aarch64.run`, `openreflux-1.0.2-linux-aarch64.tar.gz` |
| Windows x64 engine | `openreflux-1.0.2-win-x64.zip` |
| macOS arm64 engine | `openreflux-1.0.2-macos-arm64.tar.gz` |
| RefluxPack for Linux x64 | `reflux-pack-0.1.7-linux-x64.tar.gz` |
| RefluxPack for Windows x64 | `reflux-pack-0.1.7-win-x64.zip` |
| RefluxPack for macOS arm64 | `reflux-pack-0.1.7-macos-arm64.tar.gz` |
| Source archive | `openreflux-1.0.2-src.tar.gz` |

Find the packages and the combined `openreflux-1.0.2-SHA256SUMS.txt` covering all engine, RefluxPack, and source archives on the [GitHub Releases page](https://github.com/kolim4801/openreflux/releases/tag/v1.0.2) and in the [official website download table](https://goodoldgames.dev/en/page/drunken-goddess-reflux). For local builds, `tools/make-release.sh` emits `openreflux-1.0.2-SHA256SUMS-x86_64.txt`, `openreflux-1.0.2-SHA256SUMS-aarch64.txt`, `openreflux-1.0.2-SHA256SUMS-win64.txt`, `openreflux-1.0.2-SHA256SUMS-macos_arm64.txt`, or `openreflux-1.0.2-SHA256SUMS-src.txt` for the selected target.

## Quickstart (Installer & Packing Your Steam Copy)

1. Download the engine package for your platform and RefluxPack for the machine where you will generate the asset pack. Verify the downloads using `openreflux-1.0.2-SHA256SUMS.txt`.
2. Unpack RefluxPack and generate a local pack from your Steam installation. Use `--auto-steam` for one-click Steam game discovery, or set `STEAM_GAME_DIR` to the installed game directory. Set `GAME_USMAP` to the mapping file for that build. On Windows, use `RefluxPack.exe`. Use `--profile vim1s --video-codec av1` for hardware AV1 playback on Khadas VIM1S.

   ```sh
   ./RefluxPack --steam-dir "$STEAM_GAME_DIR" --usmap "$GAME_USMAP" --output reflux_assets.pak
   # Or replace --steam-dir "$STEAM_GAME_DIR" with --auto-steam.
   ./RefluxPack --verify reflux_assets.pak
   ```

3. Run the installer for the target architecture with your pack. For the extracted engine archive, run `sh ./install` with the same options.

   ```sh
   sh ./openreflux-1.0.2-linux-x86_64.run --pak reflux_assets.pak
   "$HOME/.local/bin/openreflux"
   ```

   On Linux you can combine packing and installation with `--auto-steam --usmap "$GAME_USMAP" --packer ./RefluxPack`, or use `--steam-dir "$STEAM_GAME_DIR"` for an explicit path. Use `--engine-only` to install while leaving the installed pack alone, `--game-dir DIR` to write a console launcher, or `--help` to list installer options.

## Linux Runtime Dependencies

| Platform | Libraries |
| --- | --- |
| x86_64 | SDL3 (including audio), FFmpeg (`libavcodec` and `libavutil`), libpng, EGL/GLESv2, zlib. Zero ALSA dependency on Linux `x86_64`, Windows, or macOS. |
| ARM64 | SDL2, libdrm, libgbm, ALSA, EGL/GLESv2, zlib. Zero FFmpeg in the ARM64 engine runtime. |

## Build From Source

The engine build requires a C23 compiler, GNAT with Ada 2022 support, GPRbuild, CMake, pkg-config, and development packages for the target libraries. The test scripts use Python 3. Building RefluxPack requires .NET 10. Local asset conversion uses FFmpeg and ffprobe.

```sh
cmake -S . -B build/x86_64_rel -DRFX_BUILD_MODE=Release -DCMAKE_BUILD_TYPE=Release
cmake --build build/x86_64_rel -j
ctest --test-dir build/x86_64_rel --output-on-failure
```

For ARM64 cross-compilation, install the AArch64 GNU C and GNAT toolchains and ARM64 development libraries.

```sh
cmake -S . -B build/aarch64_rel -DCMAKE_TOOLCHAIN_FILE=cmake/toolchain-aarch64.cmake \
  -DRFX_BUILD_MODE=Release -DCMAKE_BUILD_TYPE=Release
cmake --build build/aarch64_rel -j
```

For Windows `x64`, install the MinGW-w64 C and GNAT toolchains and target dependencies; set `RFX_WIN64_DEPS` to their root:

```sh
cmake -S . -B build/win64_rel -DCMAKE_TOOLCHAIN_FILE=cmake/toolchain-win64.cmake -DRFX_WIN64_DEPS="$RFX_WIN64_DEPS" -DRFX_BUILD_MODE=Release -DCMAKE_BUILD_TYPE=Release
cmake --build build/win64_rel -j
```

For macOS `arm64`, install the native compiler, GNAT, and target dependencies:

```sh
cmake -S . -B build/macos_arm64_rel -DRFX_ARCH=macos_arm64 -DRFX_BUILD_MODE=Release -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=gcc
cmake --build build/macos_arm64_rel -j
```

See [OpenReflux RPK1 Format & Technical Notes](docs/RPK1_FORMAT.md) for record layouts, synthetic packs, and search-save inspection and import.

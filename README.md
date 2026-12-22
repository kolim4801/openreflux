# OpenReflux — Native C23 + Ada 2022 Port of Drunken Goddess Reflux (v0.1.1)

> **Status — Still in Active Development (`v0.1.1` Early Preview)**  
> The release includes native Linux `x86_64` and Linux `ARM64` (`aarch64`) engine installers and archives, plus RefluxPack for Linux `x64`, Windows `x64`, and macOS `arm64`. Native Windows and macOS game engine builds are not yet shipped. Scene work, polish, and platform support are ongoing.
>
> **Clean-Room Release (Zero Game Data)**  
> OpenReflux is licensed under `GPL-3.0-or-later` and ships zero copyrighted game assets. It requires a legal Steam copy of [*Drunken Goddess Reflux* (`PUKEY GODDESS SHOT TRICK`, Steam AppID `4150720`)](https://store.steampowered.com/app/4150720/).
>
> **Official Website & Direct Downloads** · [goodoldgames.dev/en/page/drunken-goddess-reflux](https://goodoldgames.dev/en/page/drunken-goddess-reflux)  
> **Public Source & Releases** · [github.com/kolim4801/openreflux](https://github.com/kolim4801/openreflux)

## Why OpenReflux? — Performance vs. Original UE5

| Measure | Original UE5 | OpenReflux |
| --- | --- | --- |
| Engine binary | 144.4 MiB (`PUKEY_GODDESS_SHOT_TRICK-Win64-Shipping.exe`, Unreal Engine 5.8) | ~564 KiB on Linux `x86_64` and ~583 KiB on Linux `aarch64`. Over 250× smaller. |
| Runtime stack | Windows x64 UE5 requires Proton/Wine on Linux and cannot run on ARM64 SBCs. | Native C23 + Ada 2022, GLES 3.0+, ALSA, zero garbage collection, a fixed 64 KiB static Ada core arena, and zero-copy `mmap` RPK1 packs. |
| Linux handheld | Windows x64 only (requires Proton/Wine on Linux). | MSI Claw with Intel LNL and Mesa GLES 3.2 passed `--soak-99` at 43.83 FPS across 99 consecutive reel switches, with 505.65 MiB total RSS, native SDL3 + ALSA, and zero Proton overhead. |
| Single-board ARM64 | Not available (no ARM64 UE5 build). | Khadas VIM1S with 2 GB RAM and Mali-G31 Panfrost GLES 3.1 passed `--soak-99` at 22.81 FPS across 99 consecutive hardware V4L2 AV1 cue switches, with zero FFmpeg, 624.22 MiB total RAM, and 31.08 MiB / 128 MiB CMA. Supports read-only microSD operation. |
| Saves and determinism | Unreal Engine save format. | Deterministic 2,560-byte atomic saves (`v1`–`v4`) with reproducible PRNG duel seeds. |

## What Makes OpenReflux Unique (Beyond 1:1 Parity)

- **Original game loop and visual parity.** The prologue and 3D entrance walk lead into 3D bar exploration and spotlight lighting. Stage 1–5 duels feature crimson vortex, violet smoke, and abyss backdrops, plus the bottle lineup, the 40-rank Drunken Deception trick card guide, high-alcohol Femme poses, and One_Shot reactions. The campaign includes Wall Mirror Silver and Gold keys, 3D Restroom revives, triptych painting stories, Bad Endings, and 99 Showdowns in Hell.
- **Reflux Extended Mode (`--ruleset extended`).** Enables the extended duel and campaign rules. The installer defaults to classic.
- **Built-in LAN WebSocket PvP (`--pvp-port`).** The engine serves the embedded `femme_ctrl.html` controller for a second player on the local network.
- **Story routes flowchart.**
- **Full in-duel Femme voice and 15-language subtitle parity.** Subtitles cover duels, the bar, the prologue, Wall Mirror keys, the first victory, and all 11 endings. Select the subtitle language with `OPENREFLUX_SUBTITLE_LANGUAGE`, for example `de` for German or `off` to hide subtitles.
- **Selectable 3D render resolution scaling.** Choose Native, 720p, 540p, 360p, or 216p under Settings. The interface and video stay at output resolution.

## Downloads (`v0.1.1`)

| Target | Packages |
| --- | --- |
| Linux x86_64 engine | `openreflux-0.1.1-linux-x86_64.run`, `openreflux-0.1.1-linux-x86_64.tar.gz` |
| Linux ARM64 engine | `openreflux-0.1.1-linux-aarch64.run`, `openreflux-0.1.1-linux-aarch64.tar.gz` |
| RefluxPack for Linux x64 | `reflux-pack-0.1.1-linux-x64.tar.gz` |
| RefluxPack for Windows x64 | `reflux-pack-0.1.1-win-x64.zip` |
| RefluxPack for macOS arm64 | `reflux-pack-0.1.1-osx-arm64.tar.gz` |
| Source archive | `openreflux-0.1.1-src.tar.gz` |

Find the packages and the combined `openreflux-0.1.1-SHA256SUMS.txt` covering all engine, RefluxPack, and source archives on the [GitHub Releases page](https://github.com/kolim4801/openreflux/releases) and in the [official website download table](https://goodoldgames.dev/en/page/drunken-goddess-reflux). For local builds, `tools/make-release.sh` emits per-target checksum files: `openreflux-0.1.1-SHA256SUMS-x86_64.txt`, `openreflux-0.1.1-SHA256SUMS-aarch64.txt`, or `openreflux-0.1.1-SHA256SUMS-src.txt`.

## Quickstart (Installer & Packing Your Steam Copy)

1. Download your Linux engine installer and RefluxPack for the machine where you will generate the asset pack. Verify the downloads using `openreflux-0.1.1-SHA256SUMS.txt`.
2. Unpack RefluxPack and generate a local pack from your Steam installation. Set `STEAM_GAME_DIR` to the installed game directory and `GAME_USMAP` to the mapping file for that build. On Windows, use `RefluxPack.exe`. Use `--profile vim1s --video-codec av1` for hardware AV1 playback on Khadas VIM1S.

   ```sh
   ./RefluxPack --steam-dir "$STEAM_GAME_DIR" --usmap "$GAME_USMAP" --output reflux_assets.pak
   ./RefluxPack --verify reflux_assets.pak
   ```

3. Run the installer for the target architecture with your pack. For the extracted engine archive, run `sh ./install` with the same options.

   ```sh
   sh ./openreflux-0.1.1-linux-x86_64.run --pak reflux_assets.pak
   "$HOME/.local/bin/openreflux"
   ```

   On Linux you can combine packing and installation with `--steam-dir "$STEAM_GAME_DIR" --usmap "$GAME_USMAP" --packer ./RefluxPack`. Use `--engine-only` to install while leaving the installed pack alone, `--game-dir DIR` to write a console launcher, or `--help` to list installer options.

## Linux Runtime Dependencies

| Platform | Libraries |
| --- | --- |
| x86_64 | SDL3, FFmpeg (`libavcodec` and `libavutil`), libpng, ALSA, EGL/GLESv2, zlib |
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

See [OpenReflux RPK1 Format & Technical Notes](docs/RPK1_FORMAT.md) for record layouts, synthetic packs, and search-save inspection and import.

OpenReflux for macOS arm64

This clean-room release contains zero game assets. You need your own legally
obtained game files and RefluxPack to create a compatible asset pack.

1. Install runtime dependencies: brew install sdl3 ffmpeg libpng zlib
2. Run RefluxPack --auto-steam --output reflux_assets.pak to create a pack.
3. Run ./bin/openreflux --pak reflux_assets.pak --save save.dat.

F11 or Alt+Enter toggles fullscreen. F3 toggles the FPS display and F9 toggles mute;
see Settings > Audio & Video for display and audio options.

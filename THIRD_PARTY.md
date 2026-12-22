# Third-party dependencies

| Component | Dependencies |
| --- | --- |
| Linux x86_64 engine | SDL3, FFmpeg (`libavcodec` and `libavutil`), libpng |
| Linux ARM64 engine | SDL2, libdrm, gbm (`libgbm`) |
| Both Linux engine targets | ALSA, EGL, GLESv2, zlib, and the GCC/GNAT Ada 2022 runtime |
| RefluxPack (`tools/reflux_pack`) | CUE4Parse and CUE4Parse-Conversion. Local asset conversion also calls FFmpeg and ffprobe. |

These projects are distributed under their respective licenses.

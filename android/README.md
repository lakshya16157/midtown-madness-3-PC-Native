# Midtown Madness 3 for Android

The same recompiled game as the PC version, built for 64-bit ARM phones and tablets (Android 11 or newer,
Vulkan). The app holds no game files: on first start it installs them from the player's own disc image.

## Build

The game's own code is generated from the player's `default.xbe` and is not in this repository; make it
first as the PC version does (see the main README). Then, on Linux with the Android SDK and NDK r30:

```bash
cmake -S . -B build-android -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE=$NDK/build/cmake/android.toolchain.cmake \
  -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-30 -DANDROID_STL=c++_static \
  -DCMAKE_BUILD_TYPE=RelWithDebInfo -DXBOXRECOMP_RENDERER=SDL3_GPU -DMM3_THIN_LTO=ON \
  -DMM3_PLAY_PROFILE=$PWD/android/play-counts.json.gz
ninja -C build-android mm3_recomp
ANDROID_SDK=... ANDROID_NDK=... KEY=my.keystore android/apk.sh 1.0
```

`PROFILE=1 android/apk.sh` makes a package that `simpleperf` may sample.

| Part | Where |
|---|---|
| Start screen, disc importer | `java/.../MainActivity.java`, `Importer.java` |
| Touch controls and their settings | `TouchControls.java`, `ControlSettings.java` |
| Renderer (SDL3 GPU, Vulkan), tile-GPU mode | `tools/xboxrecomp/src/video/nv2a_sdlgpu.c` |

Test options go into `files/env.txt` of the app's folder, one `NAME=VALUE` per line.

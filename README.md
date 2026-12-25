# NEXUS EMU

NEXUS EMU is an early native Android frontend for the PlayStation 1, using the PCSX-ReARMed Libretro core.

## Current build

- Android application: Kotlin
- Native frontend: C++ / JNI
- Emulator core: PCSX-ReARMed (Libretro)
- Target ABI: `arm64-v8a`
- Build: GitHub Actions debug APK
- Game files and BIOS are imported from the device; they are not bundled.

## First-run instructions

1. Install the debug APK from the GitHub Actions artifact named `NEXUS-EMU-build45-arm64`.
2. Open NEXUS EMU and choose **IMPORT BIOS** to select a BIOS file you are legally entitled to use.
3. Choose **IMPORT GAME** to import a game image you are legally entitled to use.
4. For a multi-file disc image, select its `.cue` file and every referenced track file together. If you select a `.bin` alone, NEXUS also searches the imported game folder for a matching CUE descriptor and checks its referenced tracks.
5. Use the on-screen controller to test input.

Imported files are copied into the app's private storage under `files/nexus/`.

## Current implementation

- Loads the ARM64 PCSX-ReARMed Libretro shared library dynamically.
- Connects Libretro video output to an Android `SurfaceView`.
- Provides touchscreen D-pad, face buttons, Start, Select, and shoulder buttons.
- Provides one experimental save-state slot through Libretro serialization.
- Supports importing multiple files in one selection so CUE/BIN disc sets can be kept together.
- Restarts the core after BIOS import so the newly copied BIOS can be detected.

## Known limitations

This is an initial integration build, not yet a fully tested release:
- Audio output is not implemented yet.
- Save-state slot 1 is implemented but has not yet been tested in a real gameplay session; memory-card management is not implemented yet.
- Core options and several optional Libretro environment interfaces are not implemented yet.
- Compatibility with individual games and BIOS files has not yet been verified on a physical Android device.
- The first launch and game loading still need to be tested on a real phone.

## Legal and licensing

NEXUS EMU does not provide BIOS files or commercial game images. Users must supply files they are legally entitled to use.

PCSX-ReARMed is distributed under GPL-2.0. Its license text is included in the APK at `assets/licenses/PCSX-ReARMed-COPYING.txt`. Before distributing builds, preserve the required notices and provide the corresponding source code and build information as required by the GPL. Upstream project: https://github.com/libretro/pcsx_rearmed

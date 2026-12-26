# Building MultiSamplomatic Live

This is a CMake/JUCE C++20 VST3 instrument. For Windows x64 there is also a [ready-made build](https://github.com/maciejczub/MultiSamplomatic_Live/releases/latest).

## Requirements

- CMake 3.22 or later (use 4.2+ for the Visual Studio 2026 generator).
- Git, on your PATH, and an internet connection for the first configure.
- A toolchain supporting C++20, plus the platform development SDK.
- JUCE **8.0.6**, fetched by CMake from its official repository. No extra VST3 SDK installation is needed with this configuration.

Run the commands below from the extracted project's root (the directory containing `CMakeLists.txt`). Keep the default JUCE version and plugin identity.

## Windows x64 — tested platform

Install [Visual Studio Community](https://visualstudio.microsoft.com/vs/community/) with **Desktop development with C++**, the MSVC toolset and a Windows SDK; install [CMake](https://cmake.org/download/) and [Git](https://git-scm.com/download/win).

### Option 1 — batch file

Double-click `BUILD_WINDOWS.bat`. It lets CMake select an installed Visual Studio generator, configures a 64-bit build, and compiles the Release VST3 target. The first build can take several minutes.

If CMake selects the wrong generator, open Command Prompt in the project root and run one of:

```bat
BUILD_WINDOWS.bat "Visual Studio 18 2026"
BUILD_WINDOWS.bat "Visual Studio 17 2022"
```

Use the generator matching your installed version. Delete or rename the old **build** directory before switching generators.

### Option 2 — command line

Visual Studio 2026 (requires CMake 4.2+):

```bat
cmake -S . -B build -G "Visual Studio 18 2026" -A x64
cmake --build build --config Release --target MultiSamplomaticV4_VST3
```

For Visual Studio 2022, replace the generator with `"Visual Studio 17 2022"`.

Output:

```text
build/MultiSamplomaticV4_artefacts/Release/VST3/MultiSamplomatic Live.vst3
```

Close REAPER and copy the **entire VST3 bundle directory** into `C:\Program Files\Common Files\VST3` (administrator permission may be required). Rescan in REAPER under Preferences > Plug-ins > VST.

The Windows/REAPER application has been tested by the original tester. This updated convenience wrapper and the GitHub workflow require a final smoke test.

## macOS — build guidance, not yet verified

Install a suitable [Xcode](https://developer.apple.com/xcode/) version with command-line tools. Install CMake and Git, and make sure `cmake`, `git` and `xcodebuild` are available in Terminal.

```sh
cmake -S . -B build-macos -G Xcode
cmake --build build-macos --config Release --target MultiSamplomaticV4_VST3
```

This builds for the architecture selected by the native Xcode toolchain. Use a clean build folder if changing architectures. For an optional universal build, use:

```sh
cmake -S . -B build-universal -G Xcode -DCMAKE_OSX_ARCHITECTURES="arm64;x86_64"
cmake --build build-universal --config Release --target MultiSamplomaticV4_VST3
```

To install the native build for your user account:

```sh
mkdir -p "$HOME/Library/Audio/Plug-Ins/VST3"
ditto "build-macos/MultiSamplomaticV4_artefacts/Release/VST3/MultiSamplomatic Live.vst3" \
  "$HOME/Library/Audio/Plug-Ins/VST3/MultiSamplomatic Live.vst3"
```

Quit the host before replacing a bundle; back up any earlier version outside scanned directories. Rescan plug-ins. Published macOS binaries may require appropriate code signing/notarisation; this source package does not supply signed binaries or certify a minimum supported macOS version. The REAPER bridge is Windows-only.

## Linux — build guidance, not yet verified

Use a modern C++20 compiler (e.g. GCC 12+), CMake, Git, Make and pkg-config. Example dependencies for Ubuntu 22.04/24.04 and related Debian-based systems, based on the JUCE 8.0.6 dependency list:

```sh
sudo apt update
sudo apt install build-essential cmake git pkg-config \
  libasound2-dev libjack-jackd2-dev ladspa-sdk \
  libfreetype-dev libfontconfig1-dev \
  libx11-dev libxcomposite-dev libxcursor-dev libxext-dev \
  libxinerama-dev libxrandr-dev libxrender-dev \
  libglu1-mesa-dev mesa-common-dev
```

Package names vary by distribution; follow [JUCE 8.0.6 Linux dependencies](https://github.com/juce-framework/JUCE/blob/8.0.6/docs/Linux%20Dependencies.md) if additional packages are requested. The project explicitly disables the JUCE browser and curl features.

```sh
cmake -S . -B build-linux -DCMAKE_BUILD_TYPE=Release
cmake --build build-linux --target MultiSamplomaticV4_VST3 --parallel 2
```

Output and per-user installation:

```sh
mkdir -p "$HOME/.vst3"
cp -a "build-linux/MultiSamplomaticV4_artefacts/Release/VST3/MultiSamplomatic Live.vst3" "$HOME/.vst3/"
```

Rescan in a native Linux VST3 host. The REAPER bridge is Windows-only; file drag/drop and ordinary file loading are the intended alternatives. Linux architecture compatibility and GUI behavior still need community testing.

## Offline or reproducible dependency setup

JUCE 8.0.6 resolves to commit `51a8a6d7aeae7326956d747737ccf1575e61e209`. The project normally fetches the pinned tag. To build against a local copy instead, extract/clone the matching complete JUCE tree separately and add `-DFETCHCONTENT_SOURCE_DIR_JUCE=/absolute/path/to/JUCE` to the appropriate configure command (quote paths with spaces). Use a new build directory. No JUCE source is modified by this project.

See [third-party notices](../THIRD_PARTY_NOTICES.md) before distributing a binary.

## Compatibility and troubleshooting

- The internal target is deliberately **MultiSamplomaticV4_VST3**, and the output directory includes **MultiSamplomaticV4_artefacts**. Do not rename the CMake target or VST3 identity merely to match the public version.
- Do not keep this plug-in and MultiSamplomatic V5, or two builds of either, in scanned folders at the same time: they share one identity. Installing MultiSamplomatic Live does not overwrite `MultiSamplomatic V5.vst3`, so move that bundle away. Back up the old bundle and projects before replacing it.
- If configuration fails, check CMake/Git/compiler versions and the error, use a fresh build folder, and retry with the correct generator.
- If the host does not find the plug-in, check architecture, complete bundle installation, search paths and host scan cache.
- A successful compile is not a successful host test. Run the [release smoke test](RELEASE_SMOKE_TEST.md) on the intended machine.
- [JUCE 8.0.6 documentation](https://github.com/juce-framework/JUCE/tree/8.0.6/docs) · [CMake documentation](https://cmake.org/documentation/)

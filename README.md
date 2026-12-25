# MultiSamplomatic V5

**Subject Audio · Release 5.1.0 · VST3 multisampler**

A streamlined, multi-output sampler designed around working quickly with audio samples and MIDI inside REAPER. Load individual hits, slice loops non-destructively, build layered instruments and route samples to separate mixer channels.

> **This is a fork of [djsubject/MultiSamplomatic_V5](https://github.com/djsubject/MultiSamplomatic_V5).** It adds length-preserving pitch modes in REAPER, lower CPU use for live playing, the sustain pedal and a new window; see the [release notes](CHANGELOG.md).
>
> Projects and kits open in both versions, because the fork keeps the identity of the original plug-in. For the same reason, only one of them can be installed at a time. The fork has no ready-made builds yet, so it has to be [built from source](docs/BUILD.md); the releases and the PDF manual of the original project do not include these changes. It is tested only on Windows with REAPER.

![MultiSamplomatic V5: the Map page](docs/screenshots/map.png)

## Features

- 128 sample slots, dynamic lanes and 16 stereo output pairs.
- Key and velocity zones, root-note tuning, per-slot polyphony, sample reverse and one-shot playback.
- Waveform trimming, zoom and remembered source-file views.
- Graphical volume ADSR, per-slot velocity sensitivity and optional inversion.
- Global pitch mode: classic resampling or, in REAPER, its built-in length-preserving pitch shifters (élastique, SoundTouch, Rubber Band and others).
- Independent loop points, Continuous and Sustain looping, WAV loop metadata import and adjustable overlap crossfade (XFADE).
- Per-sample or global low-pass, high-pass, band-pass and notch filtering, pitch bend, gain and pan.
- Smart key-zone and velocity-layer drag-and-drop import, zone duplication using Alt+Drag, multi-selection editing and undo/redo.
- MIDI CC learn and adjustable mapping ranges; master volume (CC7) and pan (CC10); sustain pedal (CC64).
- 516 host automation parameters, grouped by slot.
- Missing sample protection, manual and folder-based recovery, and portable kits with copied audio. See [sample management](docs/RELEASE2_SAMPLE_MANAGEMENT.md).
- Project state and reusable kits.
- A scalable window with Map, Mixer and Live pages.
- Optional Windows REAPER bridge for importing selected Arrange audio items, keeping trim boundaries and optionally rendering altered pitch or playback rate.

- Optional strict graphical zero-crossing snap, sample-level waveform zoom and anti-click fades.
- 16 choke groups, 16 round-robin groups with four selection modes, and per-slot mute/solo.

## Getting started

1. Build the VST3 following [Build instructions](docs/BUILD.md), or install a compatible prebuilt VST3 bundle when available from the project's releases.
2. Insert MultiSamplomatic V5 as an instrument. Load or drag audio files into the sampler, map the samples to MIDI notes, and play.
3. For separate outputs, configure your host's routing. For importing from REAPER Arrange, load the optional [bridge scripts](docs/REAPER_BRIDGE.md).

[**Download the illustrated V5.1.0 user manual (PDF)**](https://raw.githubusercontent.com/djsubject/MultiSamplomatic_V5/main/docs/MultiSamplomatic_V5.1.0_User_Manual.pdf) · [Build instructions](docs/BUILD.md) · [Release notes](CHANGELOG.md) · [Known limitations](docs/KNOWN_LIMITATIONS.md) · [Release provenance](docs/RELEASE_PROVENANCE.md)
## Supported and tested environments

| Platform | Status |
| --- | --- |
| Windows x64 with REAPER | Main tested platform; all 44 final alpha checks, real-world beta testing and all 12 final release smoke tests passed (user-reported). |
| macOS (Intel / Apple Silicon) | CMake build guidance provided; build and host behaviour not yet verified. |
| Linux x64 (native VST3) | Community build contributed by axel_ef. Built on LMDE 7 / Debian 13 without source modifications. Tested by the contributor in REAPER 7.86+dev1221 and Ardour 9.10.45. |

The REAPER Lua bridge currently uses Windows AppData paths and is not supported on macOS or Linux in this release. Ordinary file-based sampling does not need the bridge.

## Screenshots

![Mixer page with all sounds](docs/screenshots/mixer.png)

![Live page for the stage](docs/screenshots/live.png)

![PITCH MODE menu with REAPER's pitch shifters](docs/screenshots/pitch-mode.png)

![Velocity layers sharing one key zone](docs/screenshots/velocity-layers.png)

![Loop in the enlarged waveform](docs/screenshots/loop-crossfade.png)

See the [V5.1 feature guide](docs/V5.1_FEATURE_GUIDE.md) for new controls and changes since the illustrated manual.

## Community development

This project is shared with the community for further development. Fixes, forks, portability work and improvements are welcome. Please report issues with your OS, host version, reproduction steps and relevant settings. See [CONTRIBUTING.md](CONTRIBUTING.md).

The original sampler and bridge source is licensed under [0BSD](LICENSE), with no requirement to personally credit the creator. JUCE and its bundled components have separate licences; a distributed JUCE-linked VST3 must comply with those terms. See [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

No sample library is included. Projects and reference-only kits use external audio paths. Portable kits copy audio into a companion folder.


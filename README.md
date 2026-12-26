# MultiSamplomatic Live

**VST3 multisampler for playing live, with many instances at once**

A multi-output sampler for working quickly with audio samples and MIDI inside REAPER. Load individual hits, slice loops non-destructively, build layered instruments and route samples to separate mixer channels. It is optimized for the stage: stability, low CPU use and short audio blocks come before new features.

**[Download for Windows x64](https://github.com/maciejczub/MultiSamplomatic_Live/releases/latest)** · [Installation](#installation) · [Release notes](CHANGELOG.md)

> **This is a fork of [MultiSamplomatic V5](https://github.com/djsubject/MultiSamplomatic_V5) by Subject Audio**, based on its version 5.1.0. The two have since grown apart: the fork has its own window and a largely reworked sound engine, and is developed independently.
>
> Projects and kits of MultiSamplomatic V5 open in MultiSamplomatic Live, because it keeps the identity of the original plug-in. For the same reason, only one of the two can be installed at a time. Exchanging projects with V5.2.0 or later of the original has not been tested. The releases and the PDF manual of the original project do not include the changes of the fork. It is tested only on Windows with REAPER.

## Made for the stage

- **Many instances.** Instances do not wait for each other while playing, so REAPER can spread them over CPU cores. An instance without sounding notes costs next to nothing, and closing its window saves the rest.
- **Even load.** On stage the longest audio block matters, not the average. Pitch shifters are prepared in advance and their work is spread over time, also between instances. Starting notes does not allocate memory.
- **Clean Classic mode.** Transposed notes are interpolated, at a small part of the CPU cost of a pitch shifter. **Keep length** can be turned off for single sounds that do not need one.
- **No hanging notes or clicks.** Bypass, a full set of voices, loops and lost MIDI events are handled so that notes end, and end smoothly.
- **A page for playing.** Live shows the kit, voices, pedal, pitch wheel and last sound in large text, with a button that stops all notes.

As an example, 16 instances playing 64 held Classic notes in total took about 2.5% of the time of a 64-frame buffer at 48 kHz on one core of a Ryzen 9 9950X. The same notes through SoundTouch took 13% on average and 63% in the longest block, and 5% and 21% on eight cores. See [CPU use](docs/V5.1_FEATURE_GUIDE.md#cpu-use) and [Live playback](docs/V5.1_FEATURE_GUIDE.md#live-playback) in the guide, and try your own set on your own computer before a concert.

![MultiSamplomatic Live: the Map page](docs/screenshots/map.png)

## Features

- 128 sample slots, dynamic lanes and 16 stereo output pairs.
- Key and velocity zones, root-note tuning, per-slot polyphony, sample reverse and one-shot playback.
- Waveform trimming, zoom and remembered source-file views.
- Graphical volume ADSR, per-slot velocity sensitivity, velocity curves and optional inversion; softer notes can start later in the sample.
- Global pitch mode: classic resampling or, in REAPER, its built-in length-preserving pitch shifters (élastique, SoundTouch, Rubber Band and others).
- Independent loop points, Continuous and Sustain looping, WAV loop metadata import and adjustable overlap crossfade (XFADE).
- Per-sample or global low-pass, high-pass, band-pass and notch filtering with a cutoff envelope, pitch bend, gain and pan.
- Smart key-zone and velocity-layer drag-and-drop import, zone duplication using Alt+Drag, multi-selection editing and undo/redo.
- MIDI CC learn and adjustable mapping ranges; master volume (CC7) and pan (CC10); sustain pedal (CC64).
- 516 host automation parameters, grouped by slot.
- Missing sample protection, manual and folder-based recovery, and portable kits with copied audio. See [sample management](docs/RELEASE2_SAMPLE_MANAGEMENT.md).
- Project state and reusable kits.
- A scalable window with Map, Mixer and Live pages.
- Optional Windows REAPER bridge for importing selected Arrange audio items, keeping trim boundaries and optionally rendering altered pitch or playback rate.
- Optional strict graphical zero-crossing snap, sample-level waveform zoom and anti-click fades.
- 16 choke groups, 16 round-robin groups with four selection modes, and per-slot mute/solo.

## Installation

1. Download `MultiSamplomatic_Live_…_Windows_x64.zip` from the [latest release](https://github.com/maciejczub/MultiSamplomatic_Live/releases/latest) and extract it.
2. Close REAPER. If `MultiSamplomatic V5.vst3` is in one of your VST3 folders, move it out: both plug-ins have the same identity.
3. Copy the whole folder `MultiSamplomatic Live.vst3` to `C:\Program Files\Common Files\VST3`.
4. Start REAPER. If the plug-in is not on the list, rescan under **Preferences > Plug-ins > VST**.

Back up your projects before you replace a version you play with. The build is not signed. For other systems, or to build it yourself, see the [build instructions](docs/BUILD.md).

## Getting started

1. Insert MultiSamplomatic Live as an instrument. Load or drag audio files into the sampler, map the samples to MIDI notes, and play.
2. For separate outputs, configure your host's routing. For importing from REAPER Arrange, load the optional [bridge scripts](docs/REAPER_BRIDGE.md).

[**Illustrated manual of the original V5.1.0 (PDF)**](https://raw.githubusercontent.com/djsubject/MultiSamplomatic_V5/main/docs/MultiSamplomatic_V5.1.0_User_Manual.pdf) · [Build instructions](docs/BUILD.md) · [Release notes](CHANGELOG.md) · [Known limitations](docs/KNOWN_LIMITATIONS.md) · [Release provenance](docs/RELEASE_PROVENANCE.md)

## Supported and tested environments

| Platform | Status |
| --- | --- |
| Windows x64 with REAPER | The only platform the fork is tested on. |
| macOS (Intel / Apple Silicon) | CMake build guidance from the original project; not verified. |
| Linux x64 (native VST3) | Not verified for the fork. The original V5.1 was built and tested by axel_ef on LMDE 7 / Debian 13, in REAPER 7.86+dev1221 and Ardour 9.10.45. |

The REAPER Lua bridge currently uses Windows AppData paths and is not supported on macOS or Linux in this release. Ordinary file-based sampling does not need the bridge.

## Screenshots

![Mixer page with all sounds](docs/screenshots/mixer.png)

![Live page for the stage](docs/screenshots/live.png)

![PITCH MODE menu with REAPER's pitch shifters](docs/screenshots/pitch-mode.png)

![Velocity layers sharing one key zone](docs/screenshots/velocity-layers.png)

![Loop in the enlarged waveform](docs/screenshots/loop-crossfade.png)

See the [feature guide](docs/V5.1_FEATURE_GUIDE.md) for new controls and changes since the illustrated manual.

## Community development

This project is shared with the community for further development. Fixes, forks, portability work and improvements are welcome. Please report issues with your OS, host version, reproduction steps and relevant settings. See [CONTRIBUTING.md](CONTRIBUTING.md).

The original sampler and bridge source is licensed under [0BSD](LICENSE), with no requirement to personally credit the creator. JUCE and its bundled components have separate licences, so the ready-made build as a whole is distributed under the [AGPLv3](licenses/AGPL-3.0.txt); its source is attached to each release. See [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

No sample library is included. Projects and reference-only kits use external audio paths. Portable kits copy audio into a companion folder.


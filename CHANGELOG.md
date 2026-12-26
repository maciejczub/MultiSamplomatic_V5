# Release notes

## MultiSamplomatic Live 1.0.0

The first release of the fork, with its own version numbers. The list describes the changes since MultiSamplomatic V5.1.0.

- A ready-made build for Windows x64, which does not need the Visual C++ Redistributable.
- The fork is now called **MultiSamplomatic Live**, and its file `MultiSamplomatic Live.vst3`. Its identity is unchanged, so projects and kits of MultiSamplomatic V5 open as before. Remove `MultiSamplomatic V5.vst3` when installing it.
- New plug-in window with three pages, in place of the old one with its Compact and Classic layouts. **Map**: a large key map for moving, resizing, copying, arranging and deleting zones, a playable keyboard, a searchable list of sounds, and the settings of one or several sounds with a waveform that shows where each voice is playing and graphs for the envelope and the filter. **Mixer**: a table with the values and groups of all sounds, above the same settings. **Live**: large status text and a button that stops all notes. The window size and the scale of text are adjustable separately.
- Dropped files show their zones in advance and are placed by the notes, velocities and repetitions in their headers or names.
- New and opened kits can be undone, and missing files are searched for in a whole folder at once.
- Global PITCH MODE: in REAPER, notes can be transposed with REAPER's own pitch shifters (élastique, SoundTouch, Rubber Band and others), keeping the original sample length. Classic resampling remains the default.
- PITCH MODE can also follow the REAPER project's default pitch shift mode, including later changes to it.
- **Keep length** can be turned off for single sounds. They are then resampled without a pitch shifter, which needs much less CPU.
- The mode is saved with projects and kits and supports undo/redo. Existing automation parameters are unchanged.
- Much lower CPU use, especially with several instances: they no longer block each other when REAPER processes tracks in parallel.
- Classic is much cleaner: transposed notes, and samples with another sample rate than the project, are interpolated instead of taking the nearest frame. The distortion of a transposed tone drops from about -35 dB to about -80 dB. Notes that are not transposed sound exactly as before.
- In live playback, starting transposed notes in a REAPER pitch mode no longer causes CPU spikes or memory allocation; see Live playback in the feature guide.
- Pitch shifters that start together, also in several instances, no longer do their heaviest work in the same audio block. With 16 instances of SoundTouch the longest block takes about a third of the time it took. In exchange, pitch bend in a REAPER pitch mode can follow up to 10 ms later.
- Bypassing the plug-in ends its notes. A key or pedal released during bypass no longer leaves a note hanging.
- Releasing a **Loop, then tail** sound during the crossfade of its loop no longer clicks.
- A note that exceeds the 64 notes of an instance fades out the oldest one instead of cutting it off.
- Fast movements of a filter's cutoff, for example by its envelope, no longer cause loud bursts. Its response is unchanged.
- Reset All Controllers also centers the pitch wheel.
- Slots that use the same file share its audio in memory, and kits like that load faster.
- The open editor uses far less CPU: it is repainted only when something changes.
- MIDI events placed outside the audio block by a host are no longer lost, which could leave notes hanging. Switching a slot from One Shot to a loop no longer leaves released notes sounding.
- Replacing the sample of a sounding slot stops its notes.
- The Live page shows the pitch wheel as a bar, with its effect on the sound played last in semitones.
- New sounds start with a pitch bend range of 1 semitone instead of 24. Saved projects and kits keep their ranges.
- An envelope for the cutoff of the filter, with its amount in octaves and an influence of velocity.
- Soft notes can begin later in the sample, for a softer attack, and each sound has a velocity curve: Linear, Soft or Hard.
- Sustain pedal (CC64): released notes are held until the pedal is up. If CC64 is assigned to a filter, it keeps controlling the filter instead.

## V5.1.0

- Anti-click voice termination, endpoint fades and minimum release smoothing.
- Optional strict zero-crossing snap for graphical trim edits.
- Independent loop markers, Continuous and Sustain modes, supported embedded WAV loops on fresh import.
- Improved sample-level waveform rendering and source-length-dependent zoom.
- 16 choke groups and 16 round-robin groups with Sequential, Random, Random - No Repeat and Shuffle modes.
- Per-slot and global band-pass and notch filters alongside low-pass and high-pass.
- Per-slot mute/solo, Shift-click clear-all and filename selection with modifiers.
- Existing plugin identity, automation IDs and REAPER bridge retained.
- Based on Alpha 8, all 44 final alpha tests passed and beta testing completed to the user's satisfaction. Final package smoke test pending.

## Development history

## V5.1 Alpha 8 - Slot mute, solo and filename selection

Per-slot M/S with Shift-click clear-all, multi-selection, project/kit and undo persistence. Mute overrides solo; missing/empty solo slots do not restrict playback. MIDI and mapping keyboard exclude inaudible slots before RR/choke. Existing voices fade at the next block; audition bypasses M/S and retains choke behaviour. Filename clicks select with modifiers; dragging still maps samples. Condensed lane controls. Windows testing pending.

## V5.1 Alpha 7 - Filter types and waveform rendering

Added band-pass (unity peak gain) and notch to per-slot and global filters. Existing type IDs and automation unchanged. Connected waveform rendering begins at four source frames per display column; sample dots retain their existing threshold. Windows testing pending.

## V5.1 Alpha 6 Fix 1 - RR menu access

Click or right-click the RR label, or right-click the group dropdown, to access the assigned group mode. Left-click dropdown selection remains unchanged. Audio engine unchanged.

## V5.1 Alpha 6 - Advanced round-robin

Right-click the RR group dropdown to select Sequential, Random, Random - No Repeat, or Shuffle. Modes are per group and saved in projects and kits. Shuffle tracks played slots and resets the currently eligible subset when exhausted. Audition bypasses selection.

## V5.1 Alpha 4 - Choke groups

Per-slot CHOKE OFF or 1-16. Eligible note layers are collected before older group voices receive the existing 3 ms termination fade. MIDI, mapping keyboard and audition participate. Groups are instance-local and use current slot assignments. Clear/replace resets group; snapshots and XML retain it. Existing projects default OFF. At voice-pool capacity a fading voice may be reused early. Windows build and host testing pending.

## V5.1 Alpha 3 Fix 2 - source-length-independent waveform zoom

Dynamic minimum view of 32 source frames (or full source if shorter), double precision view navigation and persistence. Audio engine and marker storage unchanged. Windows testing pending.

## V5.1 Alpha 3 Fix 1 - sample-level waveform rendering

Short samples and high zoom use connected sample points, with dots at six or more pixels per frame. Existing overview rendering and playback are unchanged.

## V5.1 Alpha 2 - Independent loops

- Independent graphical LS/LE markers, strict zero snap, continuous and sustain modes.
- Legacy loops default to full trimmed region and continuous mode.
- Loop settings included in snapshots and state.
- Experimental: Windows build and playback tests pending.

## V5.1 Alpha 1 Fix 1 - Strict snap (pending host tests)

- Graphical trim edits affect only the current slot.
- Strict shared zero crossings across all channels; no free-movement fallback.
- Playback engine unchanged.

## V5.1 Alpha 1 - Graphical zero-crossing snap (unvalidated)

- Optional SNAP ZERO toggle, off for older projects.
- Graphical trim dragging only; bounded stereo-aware search.
- V5.0.2 playback engine retained.

# Release notes

## V5.0.2 Alpha 1 - Anti-click preview (unvalidated)

- 3 ms forced termination fade using spare engine voices; hard steal fallback at capacity.
- 3 ms non-looping endpoint fade, capped at half playback duration; very short regions bypass.
- Minimum 3 ms MIDI and audition release; longer release and one-shot behaviour retained.
- No GUI, parameter or state format changes. Windows build and host testing pending.

## V5 — Release 2 (5.0.1)

- Preserve missing sample references and settings; protect occupied missing slots against accidental replacement.
- Manual Locate and folder-based recovery, including ambiguous-match selection and grouped undo.
- Portable kit export copies source files once per unique path, uses separate numbered folders for filename collisions, and avoids overwriting previous exports.
- Existing reference-only kits remain supported. Product identity and automation parameters are unchanged.
- Release 2 Alpha 3 engine retained without functional changes. Final smoke test pending.

## V5 — Release 1 (5.0.0)

First public source release, based on the tested V5 Beta 2A feature set. The original user reported all 30 Beta 2A tests passing after extensive staged testing of the earlier builds.

- Source, DSP, GUI, state format, 516 parameter identities/order and bridge Lua scripts preserved without modification.
- Public vendor: Subject Audio. Product: MultiSamplomatic V5. The existing 5.0.0 version and plug-in codes are unchanged.
- Loop playback sustains while the note is held; XFADE (0–100 source milliseconds) blends the tail and head of the trimmed sample region. Zero retains the existing hard wrap. Crossfade is limited by the trim length. It shortens the repeat period, which may change perceived pitch on very short tonal loops.
- Volume velocity depth and inversion, Alt+Drag zone copying, and remembered waveform views per source file.
- Compact and Classic layouts, resizing and screen fitting.
- Complete V4 mapping, automation, undo, multi-output and Windows REAPER integration feature set retained.
- New public README, illustrated manual, Windows/macOS/Linux build instructions, corrected Windows build workflow and 0BSD licence for original project code.

**Not included:** independent loop markers/embedded loop metadata, per-sample filter ADSR, or real-time independent time-stretch. These are outside the frozen Release 1 scope.

**Platform validation:** original user tested Windows/REAPER. The updated package itself has not yet been compiled or host-tested. macOS and Linux need community validation.

## V5.1 Alpha 3
- Import valid infinite forward integer WAV smpl loops on fresh sample loads and REAPER imports when fully within trim. Saved state and recovery are unchanged.


## V5.1 Alpha 5 preview
Sequential round-robin groups OFF/1-16. One eligible slot per group per mapped note, in slot order; ungrouped layers remain active. Selection precedes choking. Audition bypasses round-robin. Cursors are instance-local and reset on prepare or state load.

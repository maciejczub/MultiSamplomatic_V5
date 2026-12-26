# Known limitations

- The core VST3 has been extensively tested by the original user on Windows/REAPER. Other hosts and macOS/Linux need practical testing. The REAPER bridge currently requires Windows.
- Projects and reference-only kits reference external audio paths. Portable kits copy available source files into a companion folder; missing references remain external. Move the whole portable kit folder together. Folder recovery is filename-based, not audio fingerprinting.
- Host automation belongs to a numbered slot, not the audio file. Deleting a slot and shifting later slots may change which audio a slot's automation affects.
- Avoid simultaneous MIDI CC and host automation of the same parameter unless that interaction is intentional. A host envelope can override or restore an edited value.
- Looping repeats the independent loop region within START–END. Crossfade can reduce discontinuities, but cannot guarantee a seamless transition for every sound. It changes the repeat period and may alter the perceived pitch on extremely short loops.
- Audition release can also release MIDI voices associated with the same slot; unrelated slots are not intended to be affected.
- Length-preserving pitch modes use REAPER's own pitch shifters and are unavailable in other hosts, where notes play in Classic mode. Each transposed note costs extra CPU, and an instance uses up to about 130 MB of additional memory with élastique 3 Pro. In live playback notes start resampled and at most 16 transposed notes at a time use a pitch shifter, so a render can differ slightly; see Live playback in the [feature guide](V5.1_FEATURE_GUIDE.md). The pitch shifter reads slightly ahead, so on note-off a Sustain loop may already have repeated once more than the playback position suggests.
- Host-independent pitch shifting and time-stretch are not included.
- Windows Smart Import can render REAPER item pitch/rate/stretch with Glue. Take FX and fades are not baked by the normal original-source workflow. Named rendered files must be retained; directory cleanup may not recognise plug-in media references. File locks may prevent redundant peak-cache cleanup.
- Host-owned parameters such as wet, bypass or delta are separate from the sampler's 516 automation parameters.

See the user manual for operation and troubleshooting.

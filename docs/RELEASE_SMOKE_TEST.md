# V5.1.0 smoke test

Final package smoke test pending. Use project copies and retain Alpha 8 as fallback.

- [ ] Compile, install only one bundle, rescan and confirm the name MultiSamplomatic Live and the vendor Subject Audio.
- [ ] Open existing V4/V5 projects, also ones saved under the name MultiSamplomatic V5; verify audio, mapping, routing and automation.
- [ ] Test trim, reverse, ADSR, velocity, loop/crossfade and audition.
- [ ] Test overlapping zones, velocity layers, Alt+Drag and undo/redo.
- [ ] Test CC7/10, filter CC and host automation.
- [ ] Test the sustain pedal (CC64) with loops, repeated notes and transport stop; verify no hanging notes. Hold a looped note, bypass the plug-in, release the key and end the bypass: verify silence.
- [ ] Test multiple instances and separate outputs.
- [ ] Save/reopen project and reference-only kit; load legacy kit.
- [ ] Move a sample, reopen project, confirm missing settings and reference retained; recover manually.
- [ ] Recover multiple missing samples from a folder; verify undo/redo.
- [ ] Export portable kit twice; verify unique folders, shared source deduplication and filename collision protection.
- [ ] Move portable folder, make originals unavailable, reload and verify sound/settings.
- [ ] Test Windows REAPER bridge import.
- [ ] Change the size and the scale of the window; verify that the project is unchanged and that both are remembered. Also open it on a computer with the settings of 5.1.0.
- [ ] Play the keyboard by dragging, then scroll with the right button, the middle button and the overview, and verify that scrolling plays nothing.
- [ ] Select sounds in the list and on the map, and verify that both agree; mute and solo several at once, search by name, and play with Follow keys on and off. Zoom in and verify that the map scrolls to a sound chosen in the list, and that it stays when this is turned off.
- [ ] Move and resize one and several zones, copy with Alt-drag, cancel with Esc, select with a frame, and arrange, duplicate and delete from the right-click menu; verify that one undo reverses each change and that notes of other sounds go on playing during a delete.
- [ ] Change every value of the sound panel for one and for several sounds by dragging, with Shift, with the wheel while held, and by typing; verify the bars in the list, and one undo per change. Record Level and Pan automation from the panel in REAPER and play it back.
- [ ] Hold Enter with a sound selected, also in the enlarged waveform and with a loop; verify that it plays until the key is released, and that Enter only confirms while a value is being typed.
- [ ] Set Start, End and the loop on the waveform and by typing, with Snap to zero on and off, move the whole loop, reverse the sound, and verify that the zoom is remembered for each file; enlarge the waveform and return with Esc. Play notes and verify that the lines follow the sound, also in a loop, reversed, transposed and in a REAPER pitch mode.
- [ ] Open a project with filter CC assignments from an earlier version and verify that they work; learn another controller, change and invert its range, remove it and undo. Drag the envelope points and the filter graph for one and several sounds, and switch between a separate and a shared filter.
- [ ] Turn the filter on, choose Cutoff above the envelope graph and set an amount above and below zero; verify the sweep during attack, decay and release, softer notes with Velocity at 100 %, a cutoff controller moved meanwhile, a shared filter, and undo.
- [ ] Set Soft notes skip and play softly and hard; verify the softer attack without clicks, the dashed line, a reversed and a looped sound, and velocity layers. Choose each velocity curve and compare the levels.
- [ ] Drag files and a folder from Explorer over the map at different heights and over the rest of the window; verify that the zones match the preview, change the octave in the strip, and undo. Try a damaged file and more files than there are empty slots; verify that nothing changes.
- [ ] Import several REAPER items with the listener running, without it, and with nothing selected; import from the script itself as well.
- [ ] Save, change and open kits, undo opening, export with samples and open the moved folder; locate missing files from a folder and one by one, and replace the file of a sound.
- [ ] Open the Mixer with a large kit: scroll with the wheel over the bars and verify that no value changes; drag, type and reset values of one and of several sounds, turn the wheel while a bar is held, choose outputs, groups and the round robin order, and verify one undo per change and the same values on the map. Select rows and change the envelope, filter and markers in the panel below the table; enlarge the waveform and return with Esc.
- [ ] Open the Live page and play with the sustain pedal: verify the voices, the pedal and the last sound. Move the pitch wheel to both ends and verify the bar and the semitones for sounds with different ranges. Press Stop all notes with held keys, pedal notes, a loop, a one-shot sound and a long release, in Classic and in a REAPER pitch mode; verify silence without a click and that the next notes play. Click, drag, right-click and press Delete and Ctrl+Z on this page; verify that the kit does not change.

- [ ] Verify independent loops, WAV loop import and zero snap.
- [ ] Verify choke, all RR modes, mute/solo and audition.
- [ ] Verify all four filter types and anti-click behaviour.
- [ ] Verify PITCH MODE: length kept when transposing, loops, reverse, pitch bend, undo/redo, project and kit recall.
- [ ] In Classic, play bright and tonal sounds a few semitones above and below their root, held in a loop, reversed and with pitch bend; verify that they are free of grit and that loops do not click. Verify that drums at their root sound as before.
- [ ] In a REAPER pitch mode, turn Keep length off for one of two sounds and play both transposed; verify that only this one changes its length, also after saving and reopening the project, and that the switch is hidden in Classic.
- [ ] Verify Same as REAPER project: follows Project Settings changes, including with several project tabs open.
- [ ] Open a project saved with a REAPER pitch mode in another host; verify Classic playback and that the choice is retained.
- [ ] Play fast chords live with a small buffer in Classic and in a REAPER pitch mode; verify no crackles or hanging notes, then compare with an offline render.

# Changelog

## v3.3.0

- Rebuilt the entire factory bank into 128 sample-calibrated club, trance, uplifting, and psy percussion presets across 8 styles (`Uplifting`, `Trance`, `Club`, `Psy`, `Progressive`, `Rolling`, `Pre-Shifted`, and `Classic Trance`) covering snares, toms, bells, and rims matched against real club/trance drum samples, using all six `Body Shell` voicings, all six wire sources (`Clap Sizzle`, `Rattle Grain`, etc.), key-tracked `Box cut`, and `Pre-shift`.

## v3.2.0

- Added six `Body Shell` voicings (`Classic`, `Heavy Chest`, `Hex Synth`, `Hand Drum`, `Hollow Wood`, and `FM Metal`), two wire sources (`Clap Sizzle` and `Rattle Grain`), a key-tracked 0 to 15 dB `Box cut` mud filter, and a 0 to 60 ms `Pre-shift` aspirated scoop lead-in before the strike.
- Expanded the factory preset bank from 56 to 84 presets across `Dubstep`, `House`, `Pop`, `Synthwave`, `World`, `Wood & FM`, and `Pre-Shifted` categories while preserving slots 0-55 in order.

## v3.1.0

- C3 (MIDI note 60) now plays each preset's own pitch. Before, a preset sounded as designed only on its `Root` key, which is anywhere from E1 to D5, so C3 played most presets higher or lower than designed. Other keys move the pitch by their distance from C3, times `Tracking`.
- `Root` keeps its value in presets and projects, and now sets the pitch of C3. `Audition`, rolls and `Freeze` sound as before.
- Note names follow the hosts that call MIDI note 60 "C3": `Root`, the note readout, the exported file names and the EQ notes read one octave lower than before. Typed names use the same octaves.

## v3.0.4

- Moved the plugin version label from the top-left header to the bottom-right corner of the hover info bar.

## v3.0.3

- Raised Hold MIDI note polyphony from 8 to 24 voices while preserving mono/choke modes and per-hit loudness.
- Excluded `python`, `python3`, and `pythonw` helper processes from writing the last-session state file.
- Verified the Windows VST3 binary exists and is non-empty in CI before `pluginval` validation and packaging.

## v3.0.2

- Added clean editor destructor listener, timer, and hidden-tab `LookAndFeel` teardown, truncated temporary WAV files before re-rendering drag hits, and widened `Auto-Audition` in the Patch Browser.
- Fixed `Cb2`/`B#1` enharmonic octave-crossing EQ note entry, prioritized `Esc` modal dismissal before `Cmd+Z`, and guarded shortcuts during active text edits.
- Direct value entry pre-fills and parses formatted dB and unit values (`0` sets `0.0 dB`), and resetting to default clears active MIDI CC overrides.

## v3.0.1

- pluginval, auval and the VST3 test host no longer write the last-session file.
- Standalone crash recovery reads the settings file the app writes.
- The control menu calls the lock item "Lock Param", as the other suite plugins do. It said "Lock value".
- A mono block longer than the host announced renders in parts, with each hit on its sample and no memory allocation on the audio thread.
- Extended Settings hides the tuning file, Reset to 12-TET and CC profile buttons, which did nothing in openSmacker.
- The Settings Guide lists the file types that drag and drop imports (.preset, .fxp, .zip), the Drag hit button, the four right-click items, and Esc as a close key. It named .syx and .mid files and WAV and MID buttons that openSmacker does not have.
- Extended Settings hides the controls that openSmacker does not use, and the Post-FX tab.

## v3.0.0

A complete rewrite. The synth, the effects, the editor, the presets, and the tests are new. Every feature that openSmacker shares with openKicker now has the controls, ranges, and defaults of openKicker.

New:

- `Root` sets the note that `Audition` and rolls play, and each preset has its own. Version 2 played every preset at A4.
- The pitch dive has a curve and a second, faster snap. The body and the wires have separate decay curves. The transient has tone, length, and punch.
- `Hold MIDI notes` plays up to 8 notes with its own envelope, and `Mono` lets each hit stop the one before it.
- Drum pads next to a waveform that shows the hit with every effect.
- A reverse swell is the hit itself played backwards. It lands on the beat, and a tempo change moves it.
- `Host sync`, `Tempo`, and `Time signature` keep rolls, echo, and reverse in time without a host clock.
- A right click on any control or button assigns a MIDI CC. CC 20 reverses the next hits.
- The limiter looks 64 samples ahead and comes last, so no peak passes `Ceiling`. The plugin now reports 64 samples of latency, or none with the zero-latency mode in `Setup`.
- All 56 presets are rebuilt under their old names.

Fixed:

- A new hit no longer cuts the reverb of the one before it.
- The first flam stroke no longer comes one gap late.
- The output gain no longer lifts peaks above the limiter ceiling.

Removed:

- `Roll note`, which did not change the pitch of the roll. Use `Root`.
- The host parameter `MIDI pitch`, which had no effect. Set `Tracking` to 0% for a fixed pitch.
- The three layer CC dials and their Learn buttons. Their CC numbers move to the layer levels as normal MIDI CC assignments.
- `Limiter release`.

Projects, A/B slots, and user presets from version 2 load with their controls, locks, MIDI CC assignments, and frozen hits. The synth is new, so they do not sound identical. Automation of a control whose range changed does not carry over: pitch dive, decays, transient tone, envelope times, reverb gate, output, and ceiling.

## v2.9.0

- Upgrades with shared commercial suite library, MIDI/panic fixes, and CLAP plugin format.
- Guards multi-bus mono buffer bounds with zero-allocation oversized mono block chunking, preserves locked master section across state/preset recall, and fixes temp WAV overwrite and Linux standalone config path.

## v2.8.8

- Unifies parameter locking across all parameters under a single Right/Alt-click `Lock Param` menu item (checked when enabled) and removes separate lock icons and section locks.
- Adds a Value submenu alongside MIDI CC in knob/control right-click menus.

## v2.8.7

- Makes host-synced roll hits repeatable after seeks.
- Adds right-click MIDI CC parameter assignments saved with the session.

## v2.8.6

- Synchronizes locked WAV cache access across audio and UI threads and avoids audio-thread capture allocations.
- Caps locked WAV / A/B slot decoding size, clamps voice-mode indexing, and guards async UI menus and list models against lifetime races.

## v2.8.5

- Lengthens snare, tom, and bell tails so they ring instead of cracking like rim shots. Rims stay short.
- Right-click an EQ note to pick a note in that band.

## v2.8.4

- Tracks MIDI pitch and updates the shared suite UI, CI, and tests.
- Aligns the JUCE 8 license and hardens CI.

## v2.8.3

- **Note-Snapped EQ:** Snap all three EQ bands to chromatic notes (A-G with sharps) across two-octave ranges (`E1` to `E3`, `B4` to `B6`, `A#7` to `A#9`), matching OpenKicker's EQ design and behavior.

## v2.8.2

- **Parameter Locking:** Add per-parameter locking across every plugin parameter, persisted in session state and preserved across preset loads and randomization.

## v2.8.1

- **UI & Suite Fixes:** UI polish, Learn for key zones and roll note, unit formatting and typed-value entry, per-slot A/B undo, inline preset confirms, 40x40 preset steppers, and screen-reader titles.

## v2.8.0

Upgrades the core synth, reverb, and distortion DSP:

- **4x oversampled ADAA wavefolder distortion:** `DistortionShaper` suppresses foldback aliasing across distortion curves.
- **Pre-sum distortion routing:** `SmackEngine` shapes layers before summing to avoid body-to-wire intermodulation crushing.
- **Oversampled FM bell:** Preserves high-octave FM depth without sub-fundamental aliasing.
- **Physical snare-wire comb network:** Couples nonlinearly to bottom-head modal amplitude.
- **Struck 2-pole shell modal bank:** Models circular-membrane stiffness dispersion.
- **ZDF TPT SVF shell bandpass & ADAA saturation:** Suppresses high-drive aliasing in the shell path.
- **12 dB ZDF SVF layer filters:** Steeply reject out-of-band snare sub-bleed.
- **Two-stage pitch trajectory:** Combines fast stick-head snap with slower body settle.
- **ClubTom velvet membrane coupling:** Velocity-scaled excitation without high-frequency hash buzz, plus an oversampled rimshot transient exciting three wood and hoop modes (1.8, 4.2, and 8.7 kHz).
- **8-line Householder FDN reverb:** Shapes LF and HF RT60 independently with a dense tail.

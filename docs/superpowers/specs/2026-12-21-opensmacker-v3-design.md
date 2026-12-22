# openSmacker v3.0.0: complete redo on the openKicker feature set

Date: 2026-12-21. Alan asked for a complete redo of openSmacker, based on openKicker's features where the features of the two plugins intersect.

Alan did not review this document before the build. The standing rule is to move straight to implementation. Apart from that request, every choice here was made during the build.

## Goal

Replace the synth, the engine, the plugin layer, the editor, the presets and the tests. Where openKicker and openSmacker have the same feature, openSmacker takes openKicker's version of it: controls, names, ranges, defaults and behavior. What only openSmacker has stays. What only openKicker has stays out.

Reference versions: openKicker v3.13.0 (`8720c8c`), openSmacker v2.9.0 (`c9143ee`). Old code: `git show c9143ee:<path>`.

## Approaches

1. **Port openKicker's structure and write a new percussion voice for it (chosen).** Both plugins then share class names, state format, MIDI routing, suite row and card layout. The voice, the layer buses, the flam, the roll and Freeze are written new.
2. Restyle v2 and keep its synth. Smallest diff, but it keeps two old synth models, a reverb inside the voice and a different MIDI and preset system. It is not a redo.
3. Merge both plugins on a shared library. Better in the long run, but it changes openKicker, which Alan did not ask for.

## Feature map

| Feature | Base | v3 behavior |
|---|---|---|
| Pitch dive | openKicker | Range, Time, Curve, Key Tracking, Snap Range, Snap Time |
| Transient | openKicker | Source, Level, Tone, Length, Punch. Sources stay Stick, Mallet, Rimshot, Laser |
| Tail | openKicker | Decay is the time to silence, with openKicker's curve. Body and wires each have their own |
| MIDI playback | openKicker | Hold MIDI Notes, Mono Mode, ADSR. The ADSR replaces the one-shot tail card |
| Drive, compressor, reverb, reverse | openKicker | Same controls and ranges, off by default |
| Output | openKicker | 3-band EQ, Output, Ceiling, Limiter with 64-sample lookahead, peak meter |
| Clock | openKicker | Host Sync, Tempo, Time Signature |
| MIDI CC | openKicker | Any CC to any control or button from the right-click menu. Fixed: 7, 11, 20 reverse, 64, 74, 120, 121, 123. The first five lose their fixed role when they are assigned |
| Locks, A/B, undo, presets, library, setup | openKicker | Same suite row and preset browser |
| Voices, wires, flam, roll, echo | openSmacker | Kept |
| Velocity and pressure per layer, Freeze, layer outputs | openSmacker | Kept |
| Sub, knock, body models, master filters, scenes | openKicker only | Not added |

Where the two differ in quality, the drive keeps openSmacker's 4x oversampled shaper, and the reverb keeps its 8-line network. The tape and tube curves lost the offset that v2 left under a steady tone.

## Faults in v2 that v3 fixes

- Every preset auditioned at A4 (440 Hz). The preset table had a note column that nothing read. v3 adds **Root**: the note Audition and Roll play, and the pitch of every key at 0% Key Tracking. Each preset sets its own.
- The roll note control did not change the pitch of the roll. Root replaces it.
- `midi_mode` had no effect. Removed.
- "Lock master section" had no control. Locks on single controls do the same. Removed.
- A new hit cut the reverb tail, because the reverb was inside the voice. v3 has one reverb after the voices.
- The output gain came after the limiter, so the ceiling did not hold.
- The first flam stroke came one gap late.

## Signal flow

```
voices (body, wires, strike; unit level)
  -> 3 stereo layer buses: level, high pass, low pass -> layer outputs (delayed to match the limiter)
  -> drive (body + strike, and wires, shaped apart) -> width -> compressor -> echo -> reverb (gate reopens per hit)
  -> EQ -> brightness (CC 74) -> output x CC 7 x CC 11 -> limiter
```

- A voice is a pure generator. Hit time runs forward, or backward for a reverse swell, so a swell needs no render cache.
- A flam is N voices with start delays. A new one-shot chokes the previous one with a short fade.
- Freeze renders the three layers once, on the message thread. Levels, filters and effects stay live.

### Engine rules

- Latency is 64 samples, or none in zero-latency mode. The layer outputs come after level and filters and wait for the same 64 samples.
- A new one-shot replaces earlier one-shots, but not a running swell. A new swell or Mono replaces both.
- Hold mode plays 8 notes. The same key replaces itself, and a ninth note replaces the oldest. Frozen hits, Audition, roll hits, grace strokes and swells are always one-shots.
- Audition and the roll play Root. The roll runs only while the transport plays.
- The chance of a roll step comes from `std::mt19937_64`, seeded with the step number. A bounce repeats the roll that was heard.
- A swell takes the level of Reverse Mix, and the plain hit takes the rest. Grace strokes belong to the plain hit.
- A hit up to .04 beats early counts as on the beat. While the host is stopped, a swell lasts one whole step.
- A start, a stop or a jump of more than .02 beats cancels swells and restarts the roll. Without a host position the engine counts beats itself.
- The echo repeats every 3/8 of a beat. The reverb gate counts from the strike, not from the start of a flam or a swell.
- CC 120 stops all sound. CC 121 resets volume, expression, brightness, pitch bend, the reverse cue and the pedal. CC 123 releases held notes.
- Turning Freeze off during a frozen hit cuts that hit.

## Parameters

An ID keeps its meaning and its exact v2 range. A control whose meaning or range changed has a new ID with version hint 3, so old automation cannot drive a wrong value. Shared controls have openKicker's defaults.

- **Kept from v2:** voice_mode, tone_q, tone_level, body_hpf, body_lpf, key_tracking, noise_type, noise_attack, noise_hold, noise_hpf, noise_lpf, noise_stereo_width, noise_level, wire_tension, click_type, click_level, transient_hpf, transient_lpf, amp_enabled, amp_sustain, pre_bursts, pre_spread, pre_decay, pre_jitter, flam_spread, pre_level, dist_*, comp_*, reverb_size, reverb_decay, reverb_damp, reverb_mix, echo_mix, reverse_mode, reverse_mix, lock_in, stereo_width, limiter_enabled, eq_*, roll_enabled, roll_subdivision, roll_probability, roll_velocity, roll_accent_velocity, roll_accent_every, the six velocity and aftertouch depths.
- **New, with openKicker's ID:** sweep_octaves, sweep_ms, sweep_shape, snap_octaves, snap_ms, click_hz, click_ms, click_punch, mono_mode, amp_attack_ms, amp_decay_ms, amp_release_ms, clock_sync, tempo_bpm, time_sig, reverse_on, midi_volume, midi_expression, midi_brightness.
- **New:** root_note, body_decay_ms, tone_shape, wire_decay_ms, noise_shape, reverb_gate_ms, output_db, ceiling_db.
- **Removed:** tone_decay, tone_pitch_env, tone_pitch_decay, amp_attack, amp_decay, amp_release, noise_decay, noise_curve, click_freq, limiter_ceiling, limiter_release, reverb_gate, midi_mode, output_gain, preset, roll_note, midi_cc_body, midi_cc_wire, midi_cc_transient.

## Old sessions and presets

Plugin identity is unchanged, so hosts load v2 projects into v3. `SoundState` converts a v2 state tree before it is applied:

- Carries removed controls to their replacements, scaled where units changed. Root becomes A4, v2's fixed root. Body and wire decays are fitted to the fall of the v2 layers, which had an amplitude envelope and voice-specific limits on top of their own decay.
- Moves locks and controllers to the new IDs, and turns the three layer CC numbers into CC assignments on the layer levels.
- Takes the frozen layers from the v2 WAV and divides the layer levels out, so a frozen hit keeps its audio and the levels stay live.
- Converts both A/B slots. v2 user presets (`.preset`) load through the same path.

The engine is new, so a v2 project will not sound identical. The converted factory presets were compared with 56 renders of the real v2.9.0 build: the tails are about 6% longer on average, with similar peaks. The changelog says so.

## Presets

- The 56 names keep their v2 program numbers. Every sound is new, and each has its own Root.
- A preset resets everything except the 22 controls of the playing setup: tracking, mono, clock, roll, velocity and pressure depths, MIDI levels, limiter and ceiling.
- EQ, compressor and echo stay flat in the bank, so they are free for the mix.
- At Root and velocity 110, peaks are .45 to .86 and loudness is -11.7 to -21 LUFS. The time to -40 dB is 120 to 320 ms for snares, 145 to 405 for toms, 150 to 780 for bells and 45 to 115 for rims.

## Plugin rules

- The plugin starts on program 0. A Program Change loads on the message thread and first lets go of the values that controllers hold. A preset picked by hand keeps the held value of a locked control. Numbers without a preset are ignored.
- Preset, import, paste and init keep locked values. A compare slot brings its own locks. Only a project brings the MIDI setup.
- Panic is CC 120 plus CC 121. The channel filter applies to every message.
- A host that reports neither tempo nor beat position counts as no host, so the plugin runs at Tempo. With Host Sync on, 4/4 takes the bar length of the host. With Host Sync off, Tempo and Time Signature apply, with the playing state of the host.
- Freeze renders at the sample rate of the session. An offline render freezes without the message thread.
- Mutate skips the playing setup, Output, Freeze and locked controls. Imported files and saved patches take their file name.
- A mono output averages both sides.
- In a host, the editor takes the computer keyboard only with the QWERTY option. In the Standalone app it always does.

## Editor

For producers who know openKicker. The window has one job: pick a drum, hear it, and shape its three layers. It keeps openKicker's shell (header, tabs, suite row, cards, hover bar), its palette and its type, so both plugins read as one family.

**Palette:** ink `#0d1317`, steel `#152026`, edge `#283842`, text `#e6f0f5`, dim `#869ca8`, cyan `#5ce1ff`, amber `#ffbe3b`, mint `#48f0c8`.

**A colour means a layer.** Body is mint, wires are cyan, the transient is amber, on every page. The drum artwork in the header has the same three rings.

**Type:** the system sans that openKicker uses. 26 bold for the name, 18 bold for card titles, 15 for buttons and menus, 13 bold for control names, 12.5 bold for values.

**The one loud element** is a 2x2 block of drum pads inside the waveform card. Everything else stays quiet.

### Pages

Hit, essential view (default window, no scrolling):

```
[badge] openSmacker v3.0.0         [Uplifting / Backbeat Snare v] [<] [>]   [Audition G3]
[Hit]  Perform  Effects                                             [Advanced controls]
Undo Redo  A B  A to B  B to A  Drag hit  Presets Library Panic Setup
+---------------------------------------------------------------+ +-----------------+
| MIDI note  [Snare][Tom ]  One-shot  ~~~~\/\/\/\~~~~~~~~~~~~~  | | MIDI playback   |
| G3         [Bell ][Rim ]            /\/\/\/\----------------  | | [Hold MIDI notes]
| 196 Hz                    0 ms    50     100     150   210 ms | | [Mono] [Freeze] |
+---------------------------------------------------------------+ +-----------------+
| * Pitch dive                 | * Body       | * Wires                             |
| Root Tracking Range Time     | Level  Ring  | [Source v] Level Tension Width      |
| * Transient                               | * Tail                               |
| [Source v] Level Tone Length Punch        | Body decay/curve  Wire decay/curve   |
| * Output                                                                         |
| (Low EQ) (Mid EQ) (High EQ)  Width Output Ceiling [Limiter]          Output peak |
```

- With Hold MIDI notes on, the essential view shows MIDI envelope (Attack, Decay, Sustain, Release) in place of Tail.
- **Advanced controls** adds a second row to each card (dive curve, snap, layer filters, wire attack and hold) and shows Tail and MIDI envelope side by side. The Hit page then needs 800 px and scrolls in a smaller window.

Perform and Effects have the card title on the left and one row of controls:

```
Perform                                          Effects
| Flam     strokes spacing level + 3 |           | Reverse     [on] [mode] mix               |
| Roll     [on] [rate] velocity accent + 2 |     | Drive       [type] drive tone mix         |
| Velocity body wire transient | Pressure ... |  | Compressor  threshold ratio mix + 3       |
| Clock    [sync] tempo [time] | MIDI ...     |  | Echo  mix | Reverb  size decay mix + 2     |
```

### Review of the first draft

- The drum was a menu in the Body card, as body models are in openKicker. Four options fit on the screen and the choice comes first, so it became the pads.
- Velocity and pressure were one card with six long names. Two cards with one-word names fit at the smallest window.
- The waveform was one point per pixel, as in openKicker. That misses the peaks of noise, so each pixel column now spans the lowest to the highest sample.
- Echo had a row for one dial. It now shares a row with Reverb, which follows it in the signal path.

### Rules

- A control that has no effect dims and stays editable. Its tooltip says what turns it on. A test checks that a dimmed control does not change the sound.
- A right click or an Alt click on a control opens Lock, MIDI CC, Value and Reset. On a button it opens MIDI CC. On the background it lists everything.
- A control shows what plays, so an assigned controller moves it. An edit by hand takes over.
- Every slider, menu and button has a spoken title. Tab reaches each of them and arrow keys turn dials. A click does not take the keyboard away from the host.
- The window is 900x570 to 1600x1280, opens at 1080x764, and its size is saved with the project.
- The preset browser, the patch library and Setup open below the header, so Audition and the preset menu stay in reach.
- One 30 Hz timer refreshes everything. The waveform renders on its own thread, from a copy of the sound.

## Done when

- [x] Core, plugin and editor tests pass.
- [x] A session saved by the real v2.9.0 build loads, with A/B, locks, CC and a frozen hit.
- [x] VST3, AU, LV2, CLAP and Standalone build. pluginval strictness 5 and auval pass.
- [x] Every page is captured and looked at, at the smallest, default and largest window size.
- [x] All 56 presets meet the level, tail and distinctness checks.
- [x] README, CHANGELOG, docs and preview match the code. Version is 3.0.0.
- [x] Commits are local, with the personal identity. No push and no tag push.

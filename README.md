# openSmacker

A tunable percussion synthesizer plugin for snares, toms, bells, and rim shots. Each hit layers a struck drum body, wires, and a transient. The pitch, tail, drive, reverb, reverse, output, and MIDI controls work the same way as in openKicker.

[Download latest release](https://github.com/alanmarcero/openSmacker/releases/latest) | [Install with OpenVST Manager](https://github.com/alanmarcero/alan-m-OpenVSTManager/releases/latest) | [All plugins](https://alanmarcero.com/plugins)

![openSmacker](docs/screenshots/preview.png)

## Features

The editor has three pages. `Hit` shapes the sound, `Perform` holds flams, rolls, velocity, and MIDI, and `Effects` holds reverse, drive, compressor, echo, and reverb. `Advanced controls` adds the less common controls to every page.

- Four drums (`Snare`, `Tom`, `Bell`, `Rim`) on pads next to a waveform of the hit as it plays, with six `Body Shell` voicings (`Classic`, `Heavy Chest`, `Hex Synth`, `Hand Drum`, `Hollow Wood`, `FM Metal`), a key-tracked `Box cut` filter (0 to 15 dB), and a 0 to 60 ms `Pre-shift` rising lead-in before the focal strike.
- A pitch dive of up to 6 octaves, and a second, faster snap of up to 5 octaves for a harder attack. `Root` sets the pitch that C3 plays, and `Audition` and rolls play C3. `Tracking` sets how far the pitch follows the keys above and below C3. Note names follow the hosts that call MIDI note 60 "C3".
- Six wire sources (`Snare Wires`, `White Sizzle`, `Velvet Air`, `Metallic Ring`, `Clap Sizzle`, `Rattle Grain`) and four transients (`Stick`, `Mallet`, `Rimshot`, `Laser`), each with its own level and filters.
- Separate decay times and curves for the body and the wires, from 15 ms to 4 s until silence.
- `Hold MIDI notes` turns the drum into an instrument with an ADSR envelope and up to 24 notes. `Mono` lets each hit stop the one before it.
- `Freeze` renders the hit into the project and plays the recording on every key. Levels, filters, and effects stay live.
- Flams of 1 to 5 strokes, and host-synced rolls with accents and probability.
- Reverse swells that land on the beat, 4x oversampled drive, a parallel compressor, a tempo echo, and a reverb with a gate that reopens on every hit.
- A 3-band EQ with frequencies that snap to notes, and a lookahead limiter that holds every peak below `Ceiling`.
- 84 factory presets across 13 styles: the original 56 presets in Uplifting, Rolling, Progressive, Psy, Tech, and Classic, plus 28 calibrated presets across Dubstep, House, Pop, Synthwave, World, Wood & FM, and Pre-Shifted.
- Searchable user presets with favorites in `Documents/Alan Marcero/openSmacker/Presets`, a patch library, undo and redo, A/B compare, and drag and drop of the hit as a 24-bit WAV.

## Controls

Controls in italics appear with `Advanced controls`. Double-click a value to type it, or a dial to reset it. Hold Shift while you drag for finer steps.

| Page | Card | Controls |
| --- | --- | --- |
| Hit | MIDI playback | Hold MIDI notes, Mono, Freeze |
| Hit | Pitch dive | Root (C0 to C6), Tracking, Dive range (0 to 6 octaves), Dive time (5 to 400 ms), *Dive curve*, *Snap range* (0 to 5 octaves), *Snap time* (0.2 to 12 ms) |
| Hit | Body | Shell (`Classic`, `Heavy Chest`, `Hex Synth`, `Hand Drum`, `Hollow Wood`, `FM Metal`), Level, Ring, Box cut (0 to 15 dB), *High pass*, *Low pass* |
| Hit | Wires | Source (`Snare Wires`, `White Sizzle`, `Velvet Air`, `Metallic Ring`, `Clap Sizzle`, `Rattle Grain`), Level, Tension, Width (0 to 200%), *Attack* (0 to 20 ms), *Hold* (0 to 30 ms), *High pass*, *Low pass* |
| Hit | Transient | Source, Level, Tone (500 Hz to 14 kHz), Length (0.5 to 40 ms), Punch, *High pass*, *Low pass* |
| Hit | Tail | Body decay, Body curve, Wire decay, Wire curve, *Pre-shift* (0 to 60 ms) |
| Hit | MIDI envelope | Attack, Decay, Sustain, Release (up to 20 s) |
| Hit | Output | Low EQ (A-1 to A1), Mid EQ (A2 to A4), High EQ (A5 to A7), each +/-12 dB, Width, Output (-24 to +12 dB), Ceiling (-18 to 0 dB), Limiter, peak meter |
| Perform | Flam | Strokes (1 to 5), Spacing (2 to 45 ms), Level, *Decay*, *Humanize*, *Width* |
| Perform | Roll | Roll, Rate (`1/8`, `1/16`, `1/32`), Velocity, Accent, *Accent every* (1 to 16), *Probability* |
| Perform | Velocity, Pressure | One amount each for the body, the wires, and the transient |
| Perform | Clock | Host sync, Tempo (40 to 240 BPM), Time signature |
| Perform | MIDI | Volume, Expression, Brightness |
| Effects | Reverse | Reverse MIDI, Sync mode (`Off`, `Beat End (Sync)`, `Beat 4 Auto`, `1/2 Beat`, `1/4 Beat`), Mix |
| Effects | Drive | Type (`Tape`, `Tube`, `Hard Clip`, `Wavefold`), Drive, Mix, *Tone* |
| Effects | Compressor | Threshold, Ratio, Mix, *Attack*, *Release*, *Makeup* |
| Effects | Echo, Reverb | Echo mix, Reverb size, Decay (50 ms to 2.5 s), Mix, *Damp*, *Gate* (0 to 1.4 s) |

Right-click any control, or hold Alt and click it, to lock it, assign a MIDI CC, pick a value, or reset it. A locked control keeps its value when you load another preset. Buttons take a MIDI CC the same way.

These controllers work without an assignment:

| CC | Function |
| --- | --- |
| 7, 11, 74 | Volume, expression, brightness |
| 20 | Reverse the next hits |
| 64 | Sustain pedal |
| 120, 121, 123 | All sound off, reset controllers, all notes off |

A MIDI Program Change loads the factory preset with that number.

## Outputs and latency

The main stereo output comes with three optional stereo outputs for the body, the wires, and the transient. They follow the level and the filters of their layer and skip the effects.

The limiter looks 64 samples ahead, and the plugin reports that latency to the host. The zero-latency mode in `Setup` turns the lookahead off.

## Projects from version 2

Version 3 has a new synth. Projects, A/B slots, and user presets from version 2 load with their controls converted, their MIDI CC assignments, and their frozen hits. They do not sound identical, so keep version 2 for a mix that must not change.

## Installation

Install with [OpenVST Manager](https://github.com/alanmarcero/alan-m-OpenVSTManager/releases/latest) (recommended) to download and place plugin binaries automatically.

For manual installation on Windows x64, download `openSmacker-Windows.zip` from the [latest GitHub Release](https://github.com/alanmarcero/openSmacker/releases/latest), extract it, and copy the formats you use into standard system plugin directories:

- VST3 (`openSmacker.vst3`): `C:\Program Files\Common Files\VST3`
- CLAP (`openSmacker.clap`): `C:\Program Files\Common Files\CLAP`
- LV2 (`openSmacker.lv2`): `C:\Program Files\Common Files\LV2`
- Standalone (`openSmacker.exe`): run from any folder

If macOS or Linux release archives are published later, standard plugin folders are `/Library/Audio/Plug-Ins/VST3`, `/Library/Audio/Plug-Ins/Components` (AU), and `/Library/Audio/Plug-Ins/LV2` on macOS, and `~/.vst3` and `~/.lv2` on Linux. Rescan plugins in your DAW after copying files.

## Formats and platforms

`CMakeLists.txt` configures `VST3`, `AU` (macOS), `LV2`, `CLAP`, and `Standalone` targets.

All plugins in this collection are in beta. Prebuilt GitHub releases currently ship Windows x64 binaries (`openSmacker-Windows.zip`), while macOS and Linux release builds are not yet kept up to date.

## Build from source

Requires CMake 3.22 or newer and a C++20 compiler. CMake fetches JUCE 8.0.9, Catch2 v3.9.1, and the CLAP wrapper via `FetchContent`.

```sh
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release --parallel
ctest --test-dir build --output-on-failure
```

On multi-config generators such as Visual Studio or Xcode, pass `-C Release` to `ctest`.

## License

GNU Affero General Public License v3.0 (AGPL-3.0). See [LICENSE](LICENSE) and [THIRD_PARTY.md](THIRD_PARTY.md). JUCE remains under its own license.

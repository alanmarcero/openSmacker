# openSmacker

A tunable percussion synthesizer plugin for dance snares, toms, FM bells, and rim shots, combining modal shell synthesis, nonlinear snare wires, and four-mode transient shaping.

[Download latest release](https://github.com/alanmarcero/openSmacker-releases/releases/latest) | [Install with OpenVST Manager](https://github.com/alanmarcero/alan-m-OpenVSTManager-releases/releases/latest) | [All plugins](https://alanmarcero.com/plugins)

![openSmacker](docs/screenshots/preview.png)

## Features

openSmacker synthesizes four percussion voice types (`Snare`, `Tom`, `Bell`, `Rim`) across four editor views (`Hit`, `Layers`, `Effects`, and `MIDI`) with an `Advanced controls` toggle for extended filter, flam, and effects parameters.

The synthesis engine combines three dry layers and pre-strike articulation:
- Body uses a 3-mode struck 2-pole shell modal bank (Snare, Tom, Rim) or 4x oversampled FM synthesis (Bell), shaped through a ZDF TPT state-variable shell bandpass filter, ADAA tanh saturation, a two-stage pitch sweep (-24.0 to +36.0 st), and 12 dB/oct ZDF SVF high-pass and low-pass filters.
- Wires offer four textures (`Snare wires` driven by an 8-comb bank coupled nonlinearly to bottom-head motion, `White sizzle`, `Velvet air`, and `Metallic ring`) with wire tension, attack/hold/decay/curve envelope, high-pass and low-pass filters, and stereo width.
- Transient strike selects `Stick`, `Mallet`, `Rimshot` (oversampled three-mode wood and hoop excitation), or `Laser`, paired with 1 to 5 pre-strike flam hits with spacing, decay, timing humanization, and stereo spread.

Amplitude playback supports `One-shot` hits or `Hold notes` (`MIDI gate`) ADSR mode sustaining until a matching MIDI note-off (release up to 20 s). The `Hit` view shows a live waveform preview of the dry one-shot and a beat-synced drumhead graphic.

The `Effects` view runs 4x oversampled ADAA pre-sum `Saturation` (`Tape`, `Tube`, `Hard clip`, `Wavefold`), a parallel stereo `Compressor`, an 8-line Householder FDN `Gated reverb` (decay 50 to 2500 ms, gate 0 to 600 ms), `Echo mix`, a host-synced `Reverse sync` swell (`Off`, `Beat end (sync)`, `Beat 4 auto`, `1/2 beat`, `1/4 beat`), and `Freeze hit` (which renders and embeds the hit in session state). The `Output` strip on `Hit` provides a note-snapped 3-band EQ (`E1`-`E3`, `B4`-`B6`, `A#7`-`A#9`, +/-12 dB), stereo width, output gain, a brickwall limiter, and a peak meter.

The `MIDI` view configures `Fixed (root)` or `Note tracking` pitch mode, separate velocity and aftertouch depth per layer (body, wires, strike), assignable per-layer CCs (defaults CC 20, 21, 22 with MIDI Learn), and host-synced rolls (`1/8`, `1/16`, `1/32`) with probability, velocity, accent velocity, accent interval (1 to 16), and a learnable roll note (default `A4`, note 69). Standard CC 7 (output), CC 74 (filter), CC 120/123 (all sound/notes off), and CC 121 (reset) are supported alongside right-click `Lock Param` and right-click MIDI CC (0-127) mapping.

Audio routing exposes the main stereo `Output` plus three optional dry auxiliary stereo buses (`Body`, `Wires`, `Transient`) with 0 samples of reported latency. The plugin ships with 56 factory presets across 6 dance styles (16 Uplifting, plus 8 each in Rolling, Progressive, Psy, Tech, and Classic), searchable user presets with favorites in `Documents/Alan Marcero/openSmacker/Presets`, Undo/Redo (`Cmd/Ctrl+Z`, `Shift+Cmd/Ctrl+Z`), A/B compare, `Drag WAV` export, and 70% to 200% aspect-locked window scaling.

## Controls

| View | Controls | Range / options |
| --- | --- | --- |
| Hit | Voice, Body decay, Pitch sweep, Body level, Key tracking, Strike type/level/frequency, MIDI gate ADSR, Output strip | 4 voices, Body decay 15-1200 ms, Pitch sweep -24 to +36 st, 4 strike types, Release 0-20 s, 3-band note EQ (+/-12 dB), Limiter ceiling -12 to 0 dB, Output -36 to +12 dB |
| Layers | Flam hits (1-5, spacing, decay, humanize, spread, level), Wire texture/tension/decay/filters/width, Advanced: Shell Q, Pitch decay, Body/Strike HPF & LPF | 4 wire textures, Wire decay 15-1200 ms, Shell Q 0.5-15.0, Pitch decay 3-150 ms, Flam spacing 2-45 ms |
| Effects | Saturation (type, drive, tone, mix), Compressor (threshold, ratio, attack, release, makeup, mix), Room reverb (size, decay, damping, gate, mix), Echo mix, Reverse sync/mix, Freeze hit | 4 saturation curves, Comp -40 to 0 dB (1:1-20:1), Reverb decay 50-2500 ms, Gate 0-600 ms, 5 reverse modes |
| MIDI | Pitch mode, Per-layer velocity/aftertouch/CC (Body, Wires, Strike), Host roll (on/off, rate, probability, velocity, accent, accent every, roll note) | `Fixed (root)` / `Note tracking`, CCs 20/21/22 default + Learn, Roll `1/8` / `1/16` / `1/32` |

## Formats and platforms

`CMakeLists.txt` configures the plugin for `VST3`, `AU`, `LV2`, and `Standalone` targets (with `AU` built on macOS).

All plugins in this collection are in beta. Prebuilt GitHub releases currently ship Windows x64 binaries (`openSmacker-Windows.zip`), while macOS and Linux release builds are not yet kept up to date.

## Build from source

Requires CMake 3.22 or newer and a C++20 compiler. CMake fetches JUCE 8.0.9 and Catch2 v3.9.1 via `FetchContent`.

```sh
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release --parallel
ctest --test-dir build --output-on-failure
```

On multi-config generators such as Visual Studio or Xcode, pass `-C Release` to `ctest`.

## License

GNU Affero General Public License v3.0 (AGPL-3.0). See [LICENSE](LICENSE). JUCE remains under its own license.

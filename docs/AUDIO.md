# openSmacker audio

A hit has three layers: the drum body, the wires, and the transient. Each layer has its own level, filters, velocity amount, and pressure amount. The layers then share one chain of effects.

## Signal flow

```
note -> flam and reverse swell -> voices
voices -> body, wires, transient -> level, high pass, low pass -> layer outputs
layers -> drive -> width -> compressor -> echo -> reverb -> EQ -> brightness -> output -> limiter -> main output
```

A voice computes each sample from the time since the strike. A reverse swell runs that time backwards, so it needs no recording of the hit. It can start at once and still ends on the beat after a tempo change.

## Body

The body is a bank of five partials. The drum sets their frequencies as multiples of the note.

| Drum | Partials | Time to -40 dB in the factory presets |
| --- | --- | --- |
| Snare | 1, 1.62, 2.42, 3.14, 4.21 | 120 to 320 ms |
| Tom | 1, 1.51, 2.02, 2.74, 3.60 | 145 to 405 ms |
| Bell | 1, 2.00, 2.71, 4.09, 5.43 | 150 to 780 ms |
| Rim | 1, 1.86, 2.85, 4.18, 5.90 | 45 to 115 ms |

Higher partials fade sooner, and `Ring` stretches them. A harder hit raises them, so it sounds brighter as well as louder. Every partial and every transient tone fades out before it reaches half the sample rate, so high notes and steep dives do not alias.

`Pitch dive` starts the hit above the note. `Snap range` adds a second dive that is over within milliseconds. Both dives move every partial of a snare, tom, or bell, but only the lowest partial of a rim.

## Wires

- `Snare Wires` sends noise through three short resonators on each side. Loose wires rattle with the motion of the drum head, also when the body level is 0%.
- `White Sizzle` is saturated noise that gets brighter with `Tension`.
- `Velvet Air` is a stream of sparse, soft pulses that gets denser with `Tension`.
- `Metallic Ring` is six partials on each side that follow the note.

## Transient

- `Stick` is a short tone with filtered noise.
- `Mallet` is a low, soft tone.
- `Rimshot` is three short partials.
- `Laser` is a tone that drops fast.

`Punch` lifts the first milliseconds of the whole hit, not only of the transient.

## Notes and envelopes

C3 (MIDI note 60) plays the pitch of `Root`. Other keys move the pitch by their distance from C3 in semitones, times `Tracking`.

`Body decay` and `Wire decay` are the times until those layers are silent, and the curves set how early they drop. A new hit stops the one before it with a short fade.

With `Hold MIDI notes`, the MIDI envelope takes the place of both decays while a key is down. Up to 24 notes sound together, and a twenty-fifth note replaces the oldest. These hits always play as one-shots: `Audition`, rolls, frozen hits, reverse swells, and the strokes of a flam before the full hit.

A flam starts on the note. The full hit follows after `Spacing` times the number of strokes before it.

## Effects

- The drive runs at 4x oversampling. It shapes the wires apart from the body and the transient, so the noise does not make the drum rough. The dry and wet signals mix before the rate comes back down, so they stay in phase.
- `Width` above 100% widens only the range above 250 Hz.
- The echo repeats every 3/8 of a beat and swaps sides.
- The reverb has eight cross-coupled delay lines. Its gate opens on every hit, and the gate time counts from the strike, also after a flam or a swell.
- The limiter looks 64 samples ahead and also catches peaks between two samples. The layer outputs are delayed by the same 64 samples to stay in line with the main output.

## Freeze

`Freeze` renders the three layers at the pitch of `Root` and stores them in the project. Every key then plays that recording at the same pitch. Velocity, pressure, layer levels, filters, flams, and effects still work.

## Checks

The tests play all 56 presets on C3 (MIDI note 60), where each plays its `Root`, with velocity 110 at 48 kHz. They check the peak level, the length, the DC offset, how much the limiter does, that toms and bells sound at `Root`, and that C3 sounds the same as `Audition`. No two presets of one drum may sound alike at the same pitch. Factory peaks are between -7 and -1.3 dBFS.

Other tests check the pitch, envelopes, and aliasing of the voice and the drive, that the output does not depend on the block size, and that projects saved with version 2.9.0 load.

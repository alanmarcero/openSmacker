#include "Presets.h"

#include "Parameters.h"

#include <algorithm>
#include <array>

namespace opensmacker::presets {
namespace {

using enum core::VoiceMode;
using enum core::BodyCharacter;
using enum core::WireType;
using enum core::StrikeType;
using enum core::DistortionType;

struct Dive {
    float octaves, ms, snapOctaves, snapMs;
};

struct Body {
    float ring, decayMs, curve, level, highPassHz;
    core::BodyCharacter shell = classic;
    float scoopDb = 0.0f;
};

struct Wires {
    core::WireType type;
    float decayMs, curve, tension, width, level, highPassHz, lowPassHz;
    float attackMs = 0.0f;
};

struct Strike {
    core::StrikeType type;
    float level, hz, ms, punch;
};

struct Finish {
    float outputDb;
    float room = 0.0f;
    float roomMs = 400.0f;
    float flamStrokes = 1.0f;
    float flamMs = 11.0f;
    float drive = 0.0f;
    core::DistortionType driveType = tape;
    float preShiftMs = 0.0f;
};

struct Design {
    const char* name;
    core::VoiceMode drum;
    float root;
    Dive dive;
    Body body;
    Wires wires;
    Strike strike;
    Finish finish;
};

// 128 sample-calibrated club, trance, uplifting, and psy percussion presets across 8 styles.
constexpr std::array<Design, 128> kDesigns{ {
    // Uplifting
    { "Uplifting / Backbeat Snare", snare, 54, { 2.0f, 22.4f, 2.2f, 6.0f }, { 0.8f, 210.0f, 0.24f, 0.66f, 39.0f, hexSynth, 8.6f },
      { velvetAir, 320.0f, 0.22f, 0.39f, 1.24f, 0.88f, 610.0f, 17459.0f, 0.0f }, { mallet, 0.62f, 3391.0f, 16.0f, 0.36f }, { -3.88f, 0.08f, 400.0f, 1.0f, 12.0f, 0.24f, tape, 0.0f } },
    { "Uplifting / Euphoria Snare", snare, 54, { 2.6f, 93.7f, 2.2f, 0.5f }, { 5.8f, 175.0f, 0.42f, 0.77f, 249.0f, classic, 5.3f },
      { snareWires, 265.3f, 0.42f, 0.56f, 0.45f, 0.56f, 201.0f, 13615.0f, 0.0f }, { mallet, 0.22f, 3888.0f, 2.5f, 0.58f }, { 2.0f, 0.08f, 400.0f, 1.0f, 12.0f, 0.24f, tube, 0.0f } },
    { "Uplifting / Silver Mesh Snare", snare, 66, { 3.2f, 198.0f, 2.2f, 1.79f }, { 14.0f, 175.0f, 0.24f, 0.5f, 35.0f, fmMetal, 12.3f },
      { snareWires, 235.0f, 0.22f, 0.46f, 0.45f, 0.91f, 180.0f, 8198.0f, 0.0f }, { stick, 0.35f, 1853.0f, 2.5f, 0.58f }, { -2.53f, 0.05f, 370.0f, 1.0f, 12.0f, 0.24f, tape, 0.0f } },
    { "Uplifting / Skyward Snare", snare, 56, { 0.0f, 152.4f, 0.89f, 0.5f }, { 0.8f, 212.9f, 0.24f, 0.5f, 38.0f, hexSynth, 10.4f },
      { velvetAir, 287.7f, 0.22f, 0.33f, 0.45f, 0.56f, 180.0f, 10440.0f, 0.0f }, { laser, 0.41f, 8359.0f, 16.0f, 0.08f }, { 5.86f, 0.08f, 400.0f, 1.0f, 12.0f, 0.11f, tape, 0.0f } },
    { "Uplifting / Clap Layer Snare", snare, 50, { 3.2f, 18.2f, 0.1f, 0.93f }, { 4.3f, 175.0f, 0.24f, 0.9f, 256.0f, classic, 12.5f },
      { snareWires, 235.0f, 0.22f, 0.98f, 0.45f, 0.92f, 226.0f, 7300.0f, 0.0f }, { stick, 0.45f, 1953.0f, 8.9f, 0.58f }, { -1.25f, 0.08f, 390.0f, 1.0f, 12.0f, 0.24f, tube, 10.4f } },
    { "Uplifting / Anthem Lift Snare", snare, 59, { 1.62f, 19.6f, 1.52f, 0.84f }, { 12.5f, 179.5f, 0.42f, 0.5f, 57.0f, fmMetal, 4.9f },
      { metallicRing, 235.0f, 0.22f, 0.64f, 0.79f, 0.56f, 1900.0f, 9958.0f, 0.0f }, { mallet, 0.22f, 9400.0f, 5.4f, 0.27f }, { 7.79f, 0.07f, 380.0f, 1.0f, 12.0f, 0.0f, tape, 0.0f } },
    { "Uplifting / Crystal Air Snare", snare, 48, { 2.0f, 120.0f, 1.52f, 1.0f }, { 12.3f, 240.0f, 0.24f, 0.9f, 50.0f, hexSynth, 2.8f },
      { clapSizzle, 260.0f, 0.42f, 0.26f, 0.45f, 0.56f, 180.0f, 3200.0f, 0.0f }, { laser, 0.3f, 2200.0f, 8.0f, 0.58f }, { -1.31f, 0.08f, 400.0f, 1.0f, 12.0f, 0.24f, tape, 0.0f } },
    { "Uplifting / Pure 138 Snare", snare, 48, { 1.93f, 61.9f, 0.74f, 0.67f }, { 0.9f, 277.6f, 0.24f, 0.5f, 196.0f, hollowWood, 11.0f },
      { rattleGrain, 235.0f, 0.22f, 0.85f, 1.3f, 0.56f, 1800.0f, 17900.0f, 0.0f }, { stick, 0.29f, 8600.0f, 2.5f, 0.58f }, { -1.1f, 0.08f, 400.0f, 1.0f, 12.0f, 0.24f, tube, 0.0f } },
    { "Uplifting / Anthem Tom", tom, 48, { 0.31f, 22.0f, 2.09f, 6.0f }, { 2.1f, 395.0f, 0.22f, 0.84f, 93.0f, classic, 6.1f },
      { whiteSizzle, 145.0f, 0.15f, 0.4f, 0.45f, 0.28f, 1224.0f, 8973.0f, 0.0f }, { laser, 0.72f, 9024.0f, 5.2f, 0.15f }, { 2.0f, 0.06f, 340.0f, 1.0f, 12.0f, 0.24f, tape, 0.0f } },
    { "Uplifting / Lift Fill Tom", tom, 39, { 2.2f, 130.0f, 1.65f, 0.55f }, { 1.5f, 250.0f, 0.22f, 0.84f, 50.0f, heavyChest, 0.0f },
      { whiteSizzle, 68.1f, 0.58f, 0.23f, 1.6f, 0.08f, 1658.0f, 3428.0f, 0.0f }, { stick, 0.22f, 4181.0f, 11.7f, 0.58f }, { 2.0f, 0.03f, 340.0f, 1.0f, 12.0f, 0.24f, tube, 0.0f } },
    { "Uplifting / Upper Rack Tom", tom, 59, { 0.45f, 32.9f, 0.32f, 0.79f }, { 1.4f, 385.0f, 0.22f, 0.84f, 95.0f, classic, 0.0f },
      { velvetAir, 145.0f, 0.58f, 0.98f, 0.45f, 0.04f, 180.0f, 3200.0f, 0.0f }, { mallet, 0.34f, 1400.0f, 13.8f, 0.08f }, { 2.0f, 0.05f, 340.0f, 1.0f, 12.0f, 0.24f, tape, 0.0f } },
    { "Uplifting / High Skin Tom", tom, 46, { 0.25f, 29.9f, 0.32f, 0.5f }, { 1.0f, 395.0f, 0.36f, 0.84f, 61.0f, classic, 6.5f },
      { metallicRing, 30.0f, 0.32f, 0.98f, 0.45f, 0.08f, 2290.0f, 6531.0f, 0.0f }, { mallet, 0.24f, 1377.0f, 4.9f, 0.08f }, { 2.0f, 0.02f, 340.0f, 1.0f, 12.0f, 0.24f, tape, 0.0f } },
    { "Uplifting / Melodic Cascade Tom", tom, 59, { 1.95f, 115.0f, 1.47f, 4.5f }, { 6.8f, 395.0f, 0.36f, 0.84f, 36.0f, hexSynth, 2.0f },
      { clapSizzle, 145.0f, 0.58f, 0.12f, 1.6f, 0.25f, 180.0f, 3200.0f, 0.0f }, { mallet, 0.22f, 8400.0f, 16.0f, 0.51f }, { 2.0f, 0.06f, 340.0f, 1.0f, 12.0f, 0.2f, tape, 0.0f } },
    { "Uplifting / Mainstage Floor Tom", tom, 57, { 1.35f, 68.0f, 1.16f, 0.77f }, { 3.8f, 295.0f, 0.22f, 0.84f, 95.0f, handDrum, 3.2f },
      { clapSizzle, 145.0f, 0.15f, 0.89f, 0.45f, 0.22f, 180.0f, 3200.0f, 0.0f }, { rimshot, 0.22f, 4400.0f, 2.5f, 0.08f }, { 2.3f, 0.05f, 340.0f, 1.0f, 12.0f, 0.14f, tape, 0.0f } },
    { "Uplifting / Glass Pin Bell", bell, 65, { 0.45f, 16.4f, 1.51f, 6.0f }, { 7.1f, 380.0f, 0.24f, 0.76f, 140.0f, classic, 2.3f },
      { velvetAir, 97.5f, 0.15f, 0.29f, 1.21f, 0.36f, 277.0f, 7770.0f, 0.0f }, { laser, 0.29f, 1395.0f, 2.5f, 0.4f }, { 2.0f, 0.06f, 460.0f, 1.0f, 12.0f, 0.06f, tape, 0.0f } },
    { "Uplifting / Cut Crystal Bell", bell, 65, { 0.45f, 39.9f, 2.2f, 0.5f }, { 2.8f, 380.0f, 0.45f, 0.79f, 340.0f, heavyChest, 5.0f },
      { velvetAir, 40.0f, 0.44f, 0.05f, 0.45f, 0.36f, 180.0f, 3200.0f, 0.0f }, { stick, 0.62f, 7382.0f, 13.9f, 0.58f }, { 2.0f, 0.04f, 460.0f, 1.0f, 12.0f, 0.24f, tube, 0.0f } },
    { "Uplifting / Arc Light Chime", bell, 86, { 0.45f, 70.0f, 2.01f, 2.47f }, { 4.9f, 380.0f, 0.24f, 0.76f, 140.0f, hexSynth, 5.0f },
      { velvetAir, 132.9f, 0.15f, 0.05f, 0.45f, 0.36f, 2400.0f, 18500.0f, 0.0f }, { rimshot, 0.22f, 6265.0f, 3.7f, 0.08f }, { 2.0f, 0.07f, 460.0f, 1.0f, 12.0f, 0.24f, tape, 0.0f } },
    { "Uplifting / Blue Glass Bell", bell, 86, { 0.45f, 15.0f, 2.2f, 6.0f }, { 1.4f, 380.0f, 0.45f, 0.94f, 340.0f, hexSynth, 5.0f },
      { velvetAir, 280.0f, 0.41f, 0.17f, 0.45f, 0.36f, 2400.0f, 8230.0f, 0.0f }, { stick, 0.22f, 1100.0f, 14.0f, 0.58f }, { -0.94f, 0.08f, 460.0f, 1.0f, 12.0f, 0.24f, tape, 0.0f } },
    { "Uplifting / Halo Shimmer Bell", bell, 74, { 0.45f, 18.3f, 0.25f, 6.0f }, { 1.9f, 380.0f, 0.24f, 0.76f, 140.0f, heavyChest, 2.4f },
      { clapSizzle, 40.0f, 0.15f, 0.74f, 0.9f, 0.36f, 180.0f, 8816.0f, 0.0f }, { stick, 0.72f, 4808.0f, 2.5f, 0.58f }, { 2.0f, 0.05f, 460.0f, 1.0f, 12.0f, 0.24f, tube, 0.0f } },
    { "Uplifting / Mainstage Rim", rim, 61, { 2.41f, 10.2f, 1.65f, 1.5f }, { 0.8f, 134.0f, 0.42f, 0.94f, 130.0f, classic, 1.8f },
      { whiteSizzle, 110.0f, 0.44f, 0.54f, 1.09f, 0.14f, 180.0f, 4995.0f, 0.0f }, { mallet, 0.72f, 9288.0f, 5.1f, 0.18f }, { 6.73f, 0.05f, 220.0f, 1.0f, 12.0f, 0.0f, tape, 0.0f } },
    { "Uplifting / Club Knock Rim", rim, 78, { 0.09f, 28.0f, 0.54f, 0.85f }, { 9.1f, 98.0f, 0.3f, 0.66f, 130.0f, fmMetal, 12.5f },
      { snareWires, 110.0f, 0.44f, 0.98f, 0.45f, 0.58f, 576.0f, 3200.0f, 0.0f }, { stick, 0.31f, 1100.0f, 16.0f, 0.32f }, { 2.0f, 0.03f, 220.0f, 1.0f, 12.0f, 0.23f, tube, 0.0f } },
    { "Uplifting / Bright Rail Rim", rim, 76, { 0.99f, 8.0f, 2.2f, 0.74f }, { 11.5f, 98.0f, 0.3f, 0.66f, 130.0f, classic, 4.6f },
      { velvetAir, 62.0f, 0.32f, 0.21f, 1.37f, 0.58f, 180.0f, 9819.0f, 0.0f }, { stick, 0.22f, 5546.0f, 16.0f, 0.58f }, { -2.65f, 0.03f, 220.0f, 1.0f, 12.0f, 0.24f, tape, 0.0f } },
    { "Uplifting / Edge Pop Rim", rim, 78, { 1.28f, 28.0f, 0.8f, 6.0f }, { 0.8f, 98.0f, 0.3f, 0.66f, 380.0f, hexSynth, 12.5f },
      { rattleGrain, 110.0f, 0.32f, 0.66f, 0.9f, 0.58f, 180.0f, 5209.0f, 0.0f }, { laser, 0.22f, 9947.0f, 2.5f, 0.58f }, { 2.0f, 0.04f, 220.0f, 1.0f, 12.0f, 0.24f, tape, 0.0f } },
    { "Uplifting / Crisp Snap Rim", rim, 78, { 0.62f, 28.0f, 0.74f, 0.5f }, { 0.8f, 98.0f, 0.3f, 0.66f, 130.0f, hexSynth, 2.6f },
      { rattleGrain, 62.0f, 0.32f, 0.88f, 0.45f, 0.3f, 2400.0f, 4800.0f, 0.0f }, { laser, 0.22f, 6961.0f, 2.5f, 0.1f }, { 2.0f, 0.02f, 220.0f, 1.0f, 12.0f, 0.24f, tube, 0.0f } },

    // Trance
    { "Trance / Arena Build Snare", snare, 53, { 3.2f, 46.4f, 0.1f, 3.81f }, { 1.1f, 290.0f, 0.26f, 0.5f, 179.0f, hollowWood, 2.8f },
      { velvetAir, 365.0f, 0.42f, 0.26f, 1.13f, 0.6f, 723.0f, 18500.0f, 0.0f }, { stick, 0.72f, 10500.0f, 2.5f, 0.31f }, { -1.21f, 0.1f, 420.0f, 1.0f, 12.0f, 0.24f, tape, 0.0f } },
    { "Trance / Peak Drop Snare", snare, 59, { 3.2f, 8.0f, 1.91f, 4.03f }, { 0.8f, 175.0f, 0.24f, 0.5f, 46.0f, heavyChest, 1.0f },
      { clapSizzle, 262.2f, 0.42f, 0.26f, 0.45f, 0.65f, 320.0f, 18200.0f, 0.0f }, { mallet, 0.37f, 1100.0f, 3.8f, 0.08f }, { 2.0f, 0.08f, 400.0f, 1.0f, 12.0f, 0.2f, tube, 0.0f } },
    { "Trance / Gated Hall Snare", snare, 48, { 2.57f, 8.0f, 1.59f, 3.75f }, { 1.0f, 290.0f, 0.24f, 0.5f, 364.0f, hexSynth, 12.5f },
      { snareWires, 268.5f, 0.22f, 0.79f, 0.64f, 0.88f, 918.0f, 3746.0f, 0.0f }, { stick, 0.44f, 2370.0f, 6.0f, 0.12f }, { 10.76f, 0.08f, 400.0f, 1.0f, 12.0f, 0.06f, tape, 0.0f } },
    { "Trance / Vocal Pocket Snare", snare, 57, { 0.55f, 68.3f, 0.24f, 3.45f }, { 2.7f, 186.0f, 0.24f, 0.88f, 66.0f, handDrum, 2.4f },
      { whiteSizzle, 268.9f, 0.22f, 0.69f, 0.59f, 0.92f, 180.0f, 16177.0f, 0.0f }, { laser, 0.22f, 8801.0f, 2.5f, 0.58f }, { -2.85f, 0.08f, 400.0f, 1.0f, 12.0f, 0.24f, tape, 0.0f } },
    { "Trance / Wide Ribbon Snare", snare, 66, { 3.2f, 8.0f, 2.2f, 0.95f }, { 11.1f, 290.0f, 0.24f, 0.5f, 35.0f, handDrum, 4.1f },
      { metallicRing, 250.1f, 0.22f, 0.56f, 0.89f, 0.92f, 180.0f, 16482.0f, 0.0f }, { stick, 0.52f, 6846.0f, 15.5f, 0.58f }, { 2.0f, 0.08f, 400.0f, 1.0f, 12.0f, 0.11f, tape, 0.0f } },
    { "Trance / Sunset Clap Snare", snare, 54, { 1.28f, 140.0f, 2.2f, 3.24f }, { 8.2f, 290.0f, 0.24f, 0.65f, 43.0f, heavyChest, 10.4f },
      { velvetAir, 365.0f, 0.23f, 0.98f, 0.55f, 0.87f, 952.0f, 14258.0f, 0.0f }, { mallet, 0.33f, 2924.0f, 2.9f, 0.17f }, { 6.15f, 0.11f, 430.0f, 1.0f, 12.0f, 0.03f, tape, 0.0f } },
    { "Trance / Stadium Sizzle Snare", snare, 48, { 1.32f, 118.6f, 2.2f, 0.67f }, { 2.5f, 175.0f, 0.24f, 0.5f, 81.0f, hollowWood, 9.3f },
      { whiteSizzle, 235.0f, 0.22f, 0.6f, 0.45f, 0.69f, 757.0f, 8776.0f, 0.0f }, { mallet, 0.22f, 1102.0f, 2.5f, 0.58f }, { 2.0f, 0.06f, 370.0f, 1.0f, 12.0f, 0.24f, tape, 0.0f } },
    { "Trance / Breakdown Fill Tom", tom, 50, { 0.32f, 22.0f, 0.2f, 0.5f }, { 7.5f, 250.0f, 0.22f, 0.93f, 38.0f, classic, 5.3f },
      { metallicRing, 37.0f, 0.15f, 0.37f, 1.6f, 0.28f, 1886.0f, 3200.0f, 0.0f }, { laser, 0.31f, 1100.0f, 16.0f, 0.58f }, { 2.0f, 0.03f, 340.0f, 1.0f, 12.0f, 0.24f, tape, 0.0f } },
    { "Trance / Warm Shell Tom", tom, 39, { 2.2f, 130.0f, 0.1f, 3.0f }, { 7.5f, 250.0f, 0.22f, 0.84f, 95.0f, hexSynth, 6.5f },
      { metallicRing, 145.0f, 0.58f, 0.98f, 1.11f, 0.28f, 195.0f, 13361.0f, 0.0f }, { stick, 0.52f, 1286.0f, 16.0f, 0.58f }, { 2.0f, 0.05f, 340.0f, 1.0f, 12.0f, 0.24f, tube, 0.0f } },
    { "Trance / Hex Dive Tom", tom, 39, { 1.24f, 91.7f, 1.49f, 0.5f }, { 6.6f, 395.0f, 0.22f, 0.96f, 36.0f, heavyChest, 0.5f },
      { clapSizzle, 145.0f, 0.22f, 0.05f, 0.45f, 0.28f, 180.0f, 13176.0f, 0.0f }, { laser, 0.27f, 1100.0f, 8.5f, 0.24f }, { 2.0f, 0.06f, 340.0f, 1.0f, 12.0f, 0.24f, tape, 0.0f } },
    { "Trance / Melodic Sweep Tom", tom, 55, { 2.1f, 125.0f, 1.86f, 4.49f }, { 6.5f, 260.0f, 0.36f, 0.84f, 89.0f, hexSynth, 6.5f },
      { whiteSizzle, 145.0f, 0.34f, 0.64f, 0.57f, 0.26f, 180.0f, 12886.0f, 0.0f }, { laser, 0.22f, 9200.0f, 5.1f, 0.23f }, { 2.0f, 0.07f, 340.0f, 1.0f, 12.0f, 0.24f, tape, 0.0f } },
    { "Trance / Deep Anthem Tom", tom, 39, { 1.96f, 87.9f, 1.9f, 6.0f }, { 1.6f, 395.0f, 0.22f, 0.84f, 36.0f, heavyChest, 3.6f },
      { metallicRing, 30.0f, 0.15f, 0.08f, 1.32f, 0.28f, 180.0f, 3200.0f, 0.0f }, { stick, 0.72f, 2233.0f, 2.5f, 0.51f }, { 2.0f, 0.02f, 340.0f, 1.0f, 12.0f, 0.07f, tape, 0.0f } },
    { "Trance / Beacon Bell", bell, 65, { 0.45f, 52.0f, 1.71f, 0.69f }, { 3.0f, 380.0f, 0.24f, 0.82f, 140.0f, classic, 5.0f },
      { velvetAir, 40.0f, 0.58f, 0.9f, 0.45f, 0.27f, 180.0f, 4346.0f, 0.0f }, { laser, 0.24f, 1100.0f, 7.8f, 0.58f }, { 2.0f, 0.05f, 460.0f, 1.0f, 12.0f, 0.24f, tape, 0.0f } },
    { "Trance / Starlight Chime", bell, 65, { 0.45f, 70.0f, 0.85f, 0.6f }, { 7.8f, 380.0f, 0.24f, 0.94f, 140.0f, handDrum, 1.4f },
      { velvetAir, 241.8f, 0.15f, 0.96f, 1.6f, 0.08f, 371.0f, 15174.0f, 0.0f }, { mallet, 0.24f, 8359.0f, 3.6f, 0.48f }, { 2.0f, 0.07f, 460.0f, 1.0f, 12.0f, 0.03f, tape, 0.0f } },
    { "Trance / Brushed Tube Bell", bell, 65, { 0.05f, 15.0f, 2.2f, 6.0f }, { 1.5f, 755.0f, 0.45f, 0.76f, 140.0f, classic, 0.0f },
      { metallicRing, 280.0f, 0.15f, 0.13f, 1.08f, 0.04f, 180.0f, 3200.0f, 0.0f }, { mallet, 0.63f, 1300.0f, 16.0f, 0.58f }, { -2.46f, 0.08f, 460.0f, 1.0f, 12.0f, 0.24f, tape, 0.0f } },
    { "Trance / Crystal Ping Bell", bell, 79, { 0.45f, 70.0f, 1.97f, 1.15f }, { 3.1f, 380.0f, 0.24f, 0.9f, 140.0f, classic, 5.0f },
      { whiteSizzle, 280.0f, 0.15f, 0.55f, 1.6f, 0.36f, 2102.0f, 16798.0f, 0.0f }, { rimshot, 0.23f, 2326.0f, 16.0f, 0.45f }, { 2.0f, 0.1f, 460.0f, 1.0f, 12.0f, 0.24f, tape, 0.0f } },
    { "Trance / Tight Trance Rim", rim, 78, { 0.08f, 28.0f, 1.15f, 1.3f }, { 10.5f, 134.0f, 0.3f, 0.66f, 130.0f, heavyChest, 9.0f },
      { whiteSizzle, 110.0f, 0.32f, 0.08f, 0.93f, 0.58f, 391.0f, 16738.0f, 0.0f }, { mallet, 0.72f, 1100.0f, 2.5f, 0.58f }, { 2.0f, 0.04f, 220.0f, 1.0f, 12.0f, 0.24f, tape, 0.0f } },
    { "Trance / Hollow Studio Rim", rim, 55, { 3.2f, 28.0f, 0.67f, 6.0f }, { 0.9f, 134.0f, 0.42f, 0.66f, 130.0f, handDrum, 12.5f },
      { whiteSizzle, 72.5f, 0.32f, 0.05f, 0.45f, 0.23f, 505.0f, 18500.0f, 0.0f }, { stick, 0.22f, 8896.0f, 16.0f, 0.3f }, { 6.39f, 0.03f, 220.0f, 1.0f, 12.0f, 0.0f, tape, 0.0f } },
    { "Trance / Offbeat Click Rim", rim, 55, { 1.76f, 11.3f, 2.2f, 1.83f }, { 12.1f, 134.0f, 0.42f, 0.66f, 287.0f, handDrum, 12.5f },
      { whiteSizzle, 110.0f, 0.32f, 0.98f, 1.09f, 0.58f, 180.0f, 14489.0f, 0.0f }, { stick, 0.37f, 7546.0f, 11.5f, 0.21f }, { 2.0f, 0.04f, 220.0f, 1.0f, 12.0f, 0.24f, tape, 0.0f } },
    { "Trance / Velvet Edge Rim", rim, 66, { 0.0f, 28.0f, 1.03f, 0.5f }, { 0.8f, 98.0f, 0.3f, 0.66f, 347.0f, hollowWood, 12.0f },
      { metallicRing, 62.0f, 0.32f, 0.21f, 0.45f, 0.58f, 180.0f, 15804.0f, 0.0f }, { laser, 0.59f, 5355.0f, 2.5f, 0.08f }, { 2.0f, 0.02f, 220.0f, 1.0f, 12.0f, 0.14f, tape, 0.0f } },

    // Club
    { "Club / Jacking Clap Snare", snare, 49, { 0.67f, 10.4f, 1.34f, 5.19f }, { 9.7f, 244.0f, 0.42f, 0.6f, 118.0f, handDrum, 12.2f },
      { whiteSizzle, 235.0f, 0.37f, 0.21f, 0.45f, 0.62f, 685.0f, 6280.0f, 0.0f }, { laser, 0.59f, 10500.0f, 3.4f, 0.08f }, { 2.0f, 0.08f, 390.0f, 1.0f, 12.0f, 0.24f, tape, 10.3f } },
    { "Club / Terrace Pocket Snare", snare, 66, { 0.0f, 18.6f, 0.79f, 5.25f }, { 1.6f, 175.0f, 0.42f, 0.76f, 321.0f, hexSynth, 6.8f },
      { velvetAir, 235.0f, 0.22f, 0.98f, 0.45f, 0.92f, 180.0f, 3959.0f, 0.0f }, { mallet, 0.51f, 2918.0f, 14.9f, 0.08f }, { 2.0f, 0.07f, 380.0f, 1.0f, 12.0f, 0.24f, tube, 0.0f } },
    { "Club / Loft Crisp Snare", snare, 52, { 0.37f, 11.1f, 2.2f, 6.0f }, { 13.9f, 290.0f, 0.42f, 0.52f, 55.0f, classic, 8.4f },
      { whiteSizzle, 365.0f, 0.42f, 0.84f, 0.45f, 0.92f, 301.0f, 4139.0f, 0.0f }, { stick, 0.72f, 1100.0f, 2.5f, 0.52f }, { 2.0f, 0.09f, 410.0f, 1.0f, 12.0f, 0.24f, tape, 0.0f } },
    { "Club / Deep Floor Snare", snare, 54, { 1.37f, 15.5f, 0.1f, 0.8f }, { 1.4f, 290.0f, 0.42f, 0.6f, 35.0f, heavyChest, 11.0f },
      { snareWires, 235.0f, 0.42f, 0.82f, 0.45f, 0.88f, 1802.0f, 9370.0f, 0.0f }, { stick, 0.72f, 2445.0f, 6.7f, 0.58f }, { 2.0f, 0.08f, 390.0f, 1.0f, 12.0f, 0.24f, tape, 0.0f } },
    { "Club / Piano Groove Snare", snare, 64, { 1.4f, 21.8f, 2.2f, 0.5f }, { 6.0f, 175.0f, 0.24f, 0.6f, 318.0f, handDrum, 0.0f },
      { velvetAir, 337.3f, 0.22f, 0.56f, 0.45f, 0.7f, 336.0f, 5833.0f, 0.0f }, { mallet, 0.72f, 1100.0f, 6.8f, 0.08f }, { -1.44f, 0.09f, 400.0f, 1.0f, 12.0f, 0.24f, tube, 0.0f } },
    { "Club / Studio Tight Snare", snare, 52, { 2.17f, 12.5f, 0.52f, 6.0f }, { 8.7f, 175.0f, 0.42f, 0.9f, 41.0f, classic, 0.0f },
      { snareWires, 235.0f, 0.22f, 0.98f, 1.16f, 0.6f, 905.0f, 17871.0f, 0.0f }, { rimshot, 0.35f, 1100.0f, 2.5f, 0.58f }, { -3.38f, 0.07f, 380.0f, 1.0f, 12.0f, 0.24f, tape, 0.0f } },
    { "Club / Warm Shell Snare", snare, 66, { 0.41f, 125.2f, 0.99f, 0.5f }, { 3.0f, 175.0f, 0.24f, 0.9f, 59.0f, heavyChest, 6.2f },
      { clapSizzle, 235.0f, 0.3f, 0.68f, 0.86f, 0.89f, 180.0f, 10824.0f, 0.0f }, { mallet, 0.25f, 1388.0f, 16.0f, 0.58f }, { -2.98f, 0.08f, 390.0f, 1.0f, 12.0f, 0.24f, tape, 11.6f } },
    { "Club / Loft Skin Tom", tom, 39, { 0.35f, 22.0f, 1.22f, 6.0f }, { 6.4f, 250.0f, 0.36f, 0.84f, 37.0f, heavyChest, 6.2f },
      { clapSizzle, 145.0f, 0.15f, 0.8f, 1.16f, 0.25f, 180.0f, 3342.0f, 0.0f }, { laser, 0.4f, 6400.0f, 16.0f, 0.58f }, { 2.0f, 0.05f, 340.0f, 1.0f, 12.0f, 0.2f, tape, 0.0f } },
    { "Club / Hand Conga Tom", tom, 42, { 1.94f, 130.0f, 2.2f, 4.52f }, { 1.0f, 395.0f, 0.36f, 0.91f, 36.0f, handDrum, 2.0f },
      { rattleGrain, 145.0f, 0.47f, 0.11f, 1.07f, 0.08f, 251.0f, 18500.0f, 0.0f }, { rimshot, 0.22f, 5255.0f, 5.0f, 0.58f }, { 2.0f, 0.06f, 340.0f, 1.0f, 12.0f, 0.24f, tube, 0.0f } },
    { "Club / Ibiza Perc Tom", tom, 39, { 1.95f, 130.0f, 0.51f, 1.9f }, { 6.8f, 395.0f, 0.3f, 0.96f, 63.0f, handDrum, 6.5f },
      { rattleGrain, 145.0f, 0.58f, 0.96f, 0.52f, 0.26f, 1755.0f, 5221.0f, 0.0f }, { laser, 0.29f, 7800.0f, 2.5f, 0.52f }, { 2.0f, 0.06f, 340.0f, 1.0f, 12.0f, 0.18f, tape, 0.0f } },
    { "Club / Cedar Floor Tom", tom, 59, { 0.49f, 22.0f, 0.1f, 3.96f }, { 1.2f, 250.0f, 0.22f, 0.87f, 95.0f, handDrum, 4.8f },
      { velvetAir, 145.0f, 0.57f, 0.36f, 1.0f, 0.28f, 180.0f, 3227.0f, 0.0f }, { rimshot, 0.31f, 2351.0f, 2.5f, 0.58f }, { 2.0f, 0.05f, 340.0f, 1.0f, 12.0f, 0.01f, tape, 0.0f } },
    { "Club / Groove Bounce Tom", tom, 39, { 1.25f, 130.0f, 1.72f, 0.5f }, { 4.8f, 255.0f, 0.22f, 0.84f, 36.0f, handDrum, 6.5f },
      { rattleGrain, 50.3f, 0.58f, 0.77f, 1.6f, 0.27f, 180.0f, 3793.0f, 0.0f }, { rimshot, 0.27f, 6200.0f, 3.0f, 0.58f }, { 2.0f, 0.03f, 340.0f, 1.0f, 12.0f, 0.24f, tube, 0.0f } },
    { "Club / Club Cowbell", bell, 86, { 0.45f, 70.0f, 2.2f, 1.45f }, { 10.3f, 467.8f, 0.45f, 0.76f, 140.0f, classic, 4.6f },
      { velvetAir, 280.0f, 0.58f, 0.69f, 0.45f, 0.14f, 830.0f, 7576.0f, 0.0f }, { stick, 0.72f, 1100.0f, 10.5f, 0.41f }, { 2.0f, 0.08f, 460.0f, 1.0f, 12.0f, 0.0f, tape, 0.0f } },
    { "Club / Terrace Alloy Bell", bell, 86, { 0.45f, 30.6f, 0.1f, 4.4f }, { 2.0f, 720.0f, 0.24f, 0.94f, 192.0f, heavyChest, 4.8f },
      { rattleGrain, 148.9f, 0.15f, 0.33f, 1.42f, 0.32f, 2203.0f, 9385.0f, 0.0f }, { rimshot, 0.37f, 8200.0f, 3.1f, 0.48f }, { 2.0f, 0.07f, 460.0f, 1.0f, 12.0f, 0.24f, tube, 0.0f } },
    { "Club / Muted Brass Bell", bell, 76, { 0.21f, 33.0f, 1.14f, 3.83f }, { 7.1f, 380.0f, 0.24f, 0.83f, 140.0f, heavyChest, 5.0f },
      { velvetAir, 166.7f, 0.15f, 0.83f, 0.45f, 0.36f, 180.0f, 3200.0f, 0.0f }, { laser, 0.22f, 5349.0f, 3.6f, 0.23f }, { 2.0f, 0.07f, 460.0f, 1.0f, 12.0f, 0.24f, tape, 0.0f } },
    { "Club / House Ping Bell", bell, 65, { 0.45f, 70.0f, 2.2f, 6.0f }, { 12.2f, 420.0f, 0.45f, 0.76f, 140.0f, hexSynth, 5.0f },
      { metallicRing, 144.0f, 0.44f, 0.05f, 0.64f, 0.34f, 199.0f, 8750.0f, 0.0f }, { laser, 0.7f, 9600.0f, 2.5f, 0.42f }, { 2.0f, 0.07f, 460.0f, 1.0f, 12.0f, 0.2f, tape, 0.0f } },
    { "Club / Wood Clave Rim", rim, 55, { 2.29f, 12.4f, 1.68f, 1.74f }, { 1.5f, 98.0f, 0.3f, 0.66f, 130.0f, fmMetal, 6.0f },
      { metallicRing, 110.0f, 0.44f, 0.82f, 1.6f, 0.58f, 1044.0f, 12007.0f, 0.0f }, { rimshot, 0.22f, 1100.0f, 6.3f, 0.58f }, { 2.0f, 0.03f, 220.0f, 1.0f, 12.0f, 0.06f, tape, 0.0f } },
    { "Club / Side Stick Rim", rim, 61, { 1.21f, 28.0f, 2.2f, 1.68f }, { 8.3f, 98.0f, 0.42f, 0.89f, 380.0f, hollowWood, 12.1f },
      { rattleGrain, 110.0f, 0.32f, 0.98f, 0.98f, 0.14f, 357.0f, 4954.0f, 0.0f }, { mallet, 0.72f, 5075.0f, 4.9f, 0.1f }, { 2.0f, 0.05f, 220.0f, 1.0f, 12.0f, 0.16f, tube, 0.0f } },
    { "Club / Booth Snap Rim", rim, 56, { 3.2f, 10.5f, 1.67f, 6.0f }, { 13.1f, 98.0f, 0.42f, 0.92f, 130.0f, classic, 0.3f },
      { snareWires, 62.0f, 0.44f, 0.85f, 0.45f, 0.29f, 180.0f, 5778.0f, 0.0f }, { laser, 0.72f, 7205.0f, 12.8f, 0.58f }, { 2.0f, 0.02f, 220.0f, 1.0f, 12.0f, 0.09f, tape, 0.0f } },
    { "Club / Dry Wood Rim", rim, 55, { 3.2f, 25.0f, 2.2f, 0.51f }, { 6.5f, 98.0f, 0.3f, 0.66f, 130.0f, classic, 5.7f },
      { velvetAir, 62.0f, 0.33f, 0.65f, 0.45f, 0.58f, 180.0f, 3200.0f, 0.0f }, { mallet, 0.22f, 7184.0f, 9.2f, 0.17f }, { 9.38f, 0.02f, 220.0f, 1.0f, 12.0f, 0.12f, tape, 0.0f } },

    // Psy
    { "Psy / Cut Through Snare", snare, 56, { 0.8f, 24.2f, 2.2f, 0.5f }, { 3.3f, 290.0f, 0.42f, 0.9f, 165.0f, handDrum, 11.2f },
      { snareWires, 365.0f, 0.22f, 0.98f, 0.45f, 0.9f, 700.0f, 4073.0f, 0.0f }, { laser, 0.27f, 9480.0f, 2.5f, 0.58f }, { 2.0f, 0.09f, 410.0f, 1.0f, 12.0f, 0.24f, tape, 18.0f } },
    { "Psy / Taut Skin Snare", snare, 56, { 2.6f, 38.4f, 2.2f, 2.2f }, { 0.8f, 175.0f, 0.24f, 0.9f, 150.0f, hexSynth, 7.6f },
      { whiteSizzle, 235.0f, 0.22f, 0.12f, 0.45f, 0.56f, 700.0f, 10336.0f, 0.0f }, { stick, 0.72f, 7510.0f, 2.5f, 0.08f }, { 2.0f, 0.08f, 390.0f, 1.0f, 12.0f, 0.24f, tube, 0.0f } },
    { "Psy / Laser Crack Snare", snare, 56, { 1.88f, 234.1f, 2.16f, 0.9f }, { 2.3f, 175.0f, 0.24f, 0.5f, 35.0f, heavyChest, 0.0f },
      { snareWires, 235.0f, 0.22f, 0.78f, 0.58f, 0.92f, 1312.0f, 11891.0f, 0.0f }, { laser, 0.38f, 10500.0f, 7.3f, 0.34f }, { -1.42f, 0.07f, 390.0f, 1.0f, 12.0f, 0.24f, tape, 0.0f } },
    { "Psy / Twilight Wire Snare", snare, 66, { 2.4f, 92.9f, 0.84f, 4.94f }, { 3.9f, 290.0f, 0.24f, 0.5f, 420.0f, fmMetal, 0.0f },
      { metallicRing, 317.4f, 0.22f, 0.61f, 0.71f, 0.74f, 2100.0f, 17500.0f, 0.0f }, { laser, 0.22f, 10200.0f, 13.2f, 0.11f }, { 2.0f, 0.09f, 400.0f, 1.0f, 12.0f, 0.13f, tape, 0.0f } },
    { "Psy / Goa Tight Snare", snare, 56, { 1.29f, 94.3f, 1.18f, 6.0f }, { 5.6f, 290.0f, 0.24f, 0.5f, 114.0f, fmMetal, 12.5f },
      { velvetAir, 300.5f, 0.22f, 0.21f, 0.45f, 0.66f, 766.0f, 7018.0f, 0.0f }, { rimshot, 0.54f, 8168.0f, 5.1f, 0.56f }, { 2.0f, 0.09f, 400.0f, 1.0f, 12.0f, 0.24f, tube, 0.0f } },
    { "Psy / Pitch Pocket Tom", tom, 55, { 2.2f, 22.0f, 0.1f, 1.66f }, { 7.5f, 395.0f, 0.36f, 0.96f, 58.0f, handDrum, 2.7f },
      { snareWires, 128.3f, 0.23f, 0.62f, 1.19f, 0.11f, 2012.0f, 4412.0f, 0.0f }, { stick, 0.72f, 1174.0f, 11.5f, 0.58f }, { 2.0f, 0.04f, 340.0f, 1.0f, 12.0f, 0.24f, tape, 0.0f } },
    { "Psy / Dry Circuit Tom", tom, 53, { 1.65f, 44.0f, 2.12f, 0.5f }, { 1.0f, 250.0f, 0.36f, 0.96f, 38.0f, hexSynth, 6.4f },
      { whiteSizzle, 145.0f, 0.57f, 0.63f, 1.6f, 0.04f, 502.0f, 7842.0f, 0.0f }, { stick, 0.22f, 6800.0f, 16.0f, 0.08f }, { 3.2f, 0.06f, 340.0f, 1.0f, 12.0f, 0.04f, tape, 0.0f } },
    { "Psy / Laser Dive Tom", tom, 56, { 2.2f, 86.0f, 2.2f, 5.0f }, { 7.4f, 265.0f, 0.28f, 0.96f, 95.0f, classic, 6.5f },
      { metallicRing, 145.0f, 0.15f, 0.22f, 0.45f, 0.28f, 1600.0f, 18500.0f, 18.0f }, { laser, 0.72f, 10500.0f, 14.0f, 0.45f }, { 3.5f, 0.03f, 340.0f, 2.0f, 22.0f, 0.14f, tape, 0.0f } },
    { "Psy / Acid Bongo Tom", tom, 40, { 1.33f, 56.9f, 2.2f, 0.5f }, { 1.7f, 395.0f, 0.22f, 0.84f, 77.0f, hexSynth, 0.0f },
      { snareWires, 138.2f, 0.15f, 0.46f, 0.45f, 0.28f, 180.0f, 3200.0f, 0.0f }, { rimshot, 0.72f, 9142.0f, 2.5f, 0.08f }, { 2.0f, 0.04f, 340.0f, 1.0f, 12.0f, 0.24f, tape, 0.0f } },
    { "Psy / Triplet Zap Tom", tom, 39, { 2.2f, 24.0f, 2.2f, 2.37f }, { 2.2f, 294.8f, 0.22f, 0.84f, 36.0f, hexSynth, 1.4f },
      { whiteSizzle, 30.0f, 0.58f, 0.71f, 0.45f, 0.26f, 675.0f, 3200.0f, 0.0f }, { laser, 0.36f, 9800.0f, 8.4f, 0.08f }, { 2.0f, 0.02f, 340.0f, 1.0f, 12.0f, 0.2f, tube, 0.0f } },
    { "Psy / Signal Key Bell", bell, 75, { 0.45f, 19.6f, 0.1f, 0.57f }, { 10.4f, 380.0f, 0.24f, 0.76f, 319.0f, classic, 2.2f },
      { snareWires, 216.9f, 0.17f, 0.95f, 1.34f, 0.36f, 513.0f, 5165.0f, 0.0f }, { rimshot, 0.22f, 7397.0f, 6.6f, 0.52f }, { 2.0f, 0.07f, 460.0f, 1.0f, 12.0f, 0.24f, tape, 0.0f } },
    { "Psy / Clockwork Bell", bell, 69, { 0.27f, 68.8f, 2.2f, 2.39f }, { 2.2f, 380.0f, 0.45f, 0.76f, 340.0f, handDrum, 1.9f },
      { velvetAir, 96.5f, 0.15f, 0.08f, 1.15f, 0.36f, 180.0f, 17442.0f, 0.0f }, { laser, 0.59f, 1100.0f, 2.5f, 0.58f }, { 2.0f, 0.06f, 460.0f, 1.0f, 12.0f, 0.0f, tape, 0.0f } },
    { "Psy / FM Alloy Bell", bell, 65, { 0.45f, 70.0f, 2.08f, 5.65f }, { 5.5f, 640.0f, 0.45f, 0.76f, 174.0f, handDrum, 0.0f },
      { whiteSizzle, 51.3f, 0.35f, 0.07f, 0.69f, 0.14f, 2200.0f, 3200.0f, 0.0f }, { rimshot, 0.72f, 3600.0f, 6.0f, 0.1f }, { 2.0f, 0.05f, 460.0f, 1.0f, 12.0f, 0.22f, tape, 0.0f } },
    { "Psy / Fractal Ping Bell", bell, 65, { 0.45f, 70.0f, 1.04f, 3.48f }, { 12.5f, 460.0f, 0.24f, 0.76f, 140.0f, hexSynth, 4.6f },
      { metallicRing, 162.9f, 0.15f, 0.44f, 0.45f, 0.36f, 1304.0f, 3200.0f, 0.0f }, { laser, 0.22f, 10400.0f, 2.5f, 0.58f }, { 2.0f, 0.07f, 460.0f, 1.0f, 12.0f, 0.24f, tape, 0.0f } },
    { "Psy / Edge Flick Rim", rim, 78, { 2.98f, 28.0f, 1.2f, 2.5f }, { 0.8f, 98.0f, 0.42f, 0.66f, 130.0f, heavyChest, 0.0f },
      { rattleGrain, 62.0f, 0.32f, 0.76f, 1.2f, 0.58f, 180.0f, 18500.0f, 0.0f }, { stick, 0.22f, 3339.0f, 9.9f, 0.29f }, { 2.0f, 0.03f, 220.0f, 1.0f, 12.0f, 0.24f, tape, 0.0f } },
    { "Psy / Chrome Edge Rim", rim, 63, { 3.2f, 28.0f, 0.65f, 0.93f }, { 0.8f, 98.0f, 0.39f, 0.66f, 130.0f, heavyChest, 3.2f },
      { velvetAir, 75.9f, 0.32f, 0.49f, 0.45f, 0.58f, 303.0f, 5943.0f, 0.0f }, { laser, 0.72f, 1100.0f, 2.5f, 0.08f }, { 2.0f, 0.03f, 220.0f, 1.0f, 12.0f, 0.24f, tube, 0.0f } },
    { "Psy / FM Clang Rim", rim, 64, { 3.2f, 8.0f, 0.1f, 6.0f }, { 13.5f, 134.0f, 0.42f, 0.66f, 130.0f, fmMetal, 1.2f },
      { metallicRing, 110.0f, 0.32f, 0.05f, 0.45f, 0.56f, 180.0f, 11357.0f, 0.0f }, { laser, 0.45f, 10200.0f, 4.7f, 0.38f }, { 2.0f, 0.03f, 220.0f, 1.0f, 12.0f, 0.22f, tape, 0.0f } },
    { "Psy / Laser Click Rim", rim, 55, { 2.5f, 28.0f, 0.77f, 6.0f }, { 7.3f, 98.0f, 0.3f, 0.66f, 130.0f, hollowWood, 12.5f },
      { velvetAir, 73.9f, 0.44f, 0.22f, 0.45f, 0.4f, 180.0f, 3200.0f, 0.0f }, { stick, 0.57f, 10500.0f, 2.5f, 0.23f }, { 2.0f, 0.03f, 220.0f, 1.0f, 12.0f, 0.24f, tape, 0.0f } },

    // Progressive
    { "Progressive / Wire Brush Snare", snare, 50, { 2.19f, 102.0f, 2.2f, 0.5f }, { 0.8f, 184.6f, 0.24f, 0.5f, 133.0f, hexSynth, 7.5f },
      { velvetAir, 235.0f, 0.22f, 0.1f, 0.71f, 0.56f, 423.0f, 10609.0f, 0.0f }, { stick, 0.53f, 6357.0f, 14.3f, 0.46f }, { -1.07f, 0.08f, 400.0f, 1.0f, 12.0f, 0.24f, tape, 0.0f } },
    { "Progressive / Half Time Snare", snare, 48, { 1.47f, 260.0f, 2.2f, 0.5f }, { 5.4f, 285.0f, 0.42f, 0.5f, 170.0f, hollowWood, 12.0f },
      { velvetAir, 360.0f, 0.22f, 0.47f, 0.45f, 0.82f, 2200.0f, 4800.0f, 0.0f }, { mallet, 0.72f, 1150.0f, 4.8f, 0.58f }, { -1.2f, 0.08f, 400.0f, 1.0f, 12.0f, 0.24f, tube, 0.0f } },
    { "Progressive / Velvet Soft Snare", snare, 63, { 3.0f, 16.4f, 1.86f, 6.0f }, { 2.4f, 185.0f, 0.42f, 0.5f, 189.0f, handDrum, 11.5f },
      { rattleGrain, 245.0f, 0.22f, 0.8f, 0.7f, 0.56f, 2100.0f, 16500.0f, 0.0f }, { mallet, 0.72f, 7400.0f, 2.5f, 0.58f }, { -0.94f, 0.08f, 390.0f, 1.0f, 12.0f, 0.24f, tape, 0.0f } },
    { "Progressive / Coastal Air Snare", snare, 49, { 2.4f, 9.5f, 2.2f, 0.5f }, { 0.9f, 228.7f, 0.24f, 0.9f, 85.0f, handDrum, 11.8f },
      { velvetAir, 365.0f, 0.22f, 0.48f, 0.45f, 0.71f, 1600.0f, 18200.0f, 0.0f }, { mallet, 0.32f, 6200.0f, 10.4f, 0.08f }, { 2.0f, 0.09f, 410.0f, 1.0f, 12.0f, 0.24f, tape, 0.0f } },
    { "Progressive / Round Skin Tom", tom, 48, { 0.48f, 22.0f, 2.2f, 6.0f }, { 2.6f, 395.0f, 0.31f, 0.84f, 36.0f, hexSynth, 6.5f },
      { snareWires, 145.0f, 0.46f, 0.73f, 0.45f, 0.28f, 2400.0f, 11552.0f, 0.0f }, { mallet, 0.22f, 1100.0f, 16.0f, 0.58f }, { 2.0f, 0.06f, 340.0f, 1.0f, 12.0f, 0.24f, tape, 0.0f } },
    { "Progressive / Deep Pair Tom", tom, 54, { 0.5f, 22.0f, 0.85f, 1.23f }, { 5.2f, 360.0f, 0.22f, 0.84f, 37.0f, heavyChest, 6.0f },
      { velvetAir, 145.0f, 0.15f, 0.44f, 1.6f, 0.18f, 180.0f, 3241.0f, 0.0f }, { laser, 0.22f, 3100.0f, 2.5f, 0.31f }, { 2.0f, 0.05f, 340.0f, 1.0f, 12.0f, 0.24f, tube, 0.0f } },
    { "Progressive / Warm Birch Tom", tom, 50, { 0.45f, 22.0f, 1.67f, 0.5f }, { 1.2f, 395.0f, 0.22f, 0.96f, 36.0f, handDrum, 5.8f },
      { whiteSizzle, 145.0f, 0.58f, 0.28f, 1.43f, 0.24f, 1400.0f, 5156.0f, 0.0f }, { mallet, 0.72f, 1800.0f, 2.5f, 0.56f }, { -0.99f, 0.05f, 340.0f, 1.0f, 12.0f, 0.17f, tape, 0.0f } },
    { "Progressive / Organic Hand Tom", tom, 39, { 0.85f, 22.0f, 2.2f, 0.8f }, { 6.2f, 370.0f, 0.22f, 0.84f, 36.0f, handDrum, 4.8f },
      { rattleGrain, 145.0f, 0.58f, 0.65f, 0.45f, 0.22f, 576.0f, 5057.0f, 0.0f }, { mallet, 0.23f, 4800.0f, 2.5f, 0.54f }, { 2.0f, 0.07f, 340.0f, 1.0f, 12.0f, 0.23f, tape, 0.0f } },
    { "Progressive / Tube Choir Bell", bell, 65, { 0.45f, 70.0f, 2.2f, 0.5f }, { 11.5f, 750.0f, 0.45f, 0.94f, 140.0f, heavyChest, 4.8f },
      { snareWires, 243.8f, 0.15f, 0.84f, 1.37f, 0.04f, 180.0f, 3200.0f, 0.0f }, { mallet, 0.24f, 1500.0f, 6.7f, 0.08f }, { 2.0f, 0.07f, 460.0f, 1.0f, 12.0f, 0.2f, tape, 0.0f } },
    { "Progressive / Bell Drop", bell, 75, { 0.44f, 15.0f, 0.93f, 0.5f }, { 11.8f, 740.0f, 0.24f, 0.76f, 140.0f, handDrum, 5.0f },
      { velvetAir, 125.7f, 0.15f, 0.8f, 0.45f, 0.04f, 1687.0f, 8532.0f, 0.0f }, { mallet, 0.22f, 1600.0f, 2.5f, 0.46f }, { 2.0f, 0.07f, 460.0f, 1.0f, 12.0f, 0.24f, tube, 0.0f } },
    { "Progressive / Soft Glass Chime", bell, 65, { 0.0f, 70.0f, 0.64f, 0.52f }, { 1.4f, 420.0f, 0.24f, 0.93f, 140.0f, classic, 5.0f },
      { velvetAir, 227.0f, 0.15f, 0.57f, 1.43f, 0.32f, 1800.0f, 3257.0f, 0.0f }, { mallet, 0.22f, 5200.0f, 2.5f, 0.09f }, { 8.6f, 0.07f, 460.0f, 1.0f, 12.0f, 0.0f, tape, 0.0f } },
    { "Progressive / Hollow Rail Rim", rim, 71, { 3.2f, 28.0f, 2.2f, 4.36f }, { 4.0f, 102.7f, 0.42f, 0.66f, 130.0f, fmMetal, 7.5f },
      { whiteSizzle, 62.0f, 0.32f, 0.71f, 0.45f, 0.58f, 180.0f, 18500.0f, 0.0f }, { stick, 0.72f, 9332.0f, 2.5f, 0.58f }, { -2.78f, 0.03f, 220.0f, 1.0f, 12.0f, 0.24f, tape, 0.0f } },
    { "Progressive / Soft Cedar Rim", rim, 78, { 0.89f, 8.0f, 2.2f, 0.5f }, { 14.0f, 98.0f, 0.3f, 0.66f, 262.0f, heavyChest, 6.2f },
      { snareWires, 62.0f, 0.32f, 0.98f, 1.6f, 0.38f, 180.0f, 18500.0f, 0.0f }, { rimshot, 0.54f, 1556.0f, 2.5f, 0.19f }, { 2.0f, 0.03f, 220.0f, 1.0f, 12.0f, 0.04f, tape, 0.0f } },
    { "Progressive / Muted Stick Rim", rim, 78, { 3.05f, 28.0f, 2.2f, 0.5f }, { 10.0f, 98.0f, 0.42f, 0.94f, 130.0f, handDrum, 1.3f },
      { metallicRing, 110.0f, 0.32f, 0.81f, 0.8f, 0.58f, 1114.0f, 14631.0f, 0.0f }, { mallet, 0.6f, 2045.0f, 2.5f, 0.58f }, { -2.66f, 0.04f, 220.0f, 1.0f, 12.0f, 0.24f, tape, 0.0f } },

    // Rolling
    { "Rolling / Shuffle Wire Snare", snare, 58, { 0.27f, 260.0f, 0.71f, 4.97f }, { 3.8f, 175.0f, 0.24f, 0.57f, 73.0f, classic, 10.4f },
      { velvetAir, 281.3f, 0.22f, 0.19f, 0.5f, 0.92f, 180.0f, 10401.0f, 0.0f }, { laser, 0.63f, 1375.0f, 2.5f, 0.47f }, { -1.44f, 0.08f, 400.0f, 2.0f, 23.6f, 0.24f, tape, 9.4f } },
    { "Rolling / Pickup Drag Snare", snare, 58, { 3.15f, 20.5f, 0.37f, 1.62f }, { 5.0f, 175.0f, 0.24f, 0.86f, 418.0f, heavyChest, 12.5f },
      { velvetAir, 235.0f, 0.22f, 0.54f, 1.41f, 0.66f, 427.0f, 10710.0f, 0.0f }, { rimshot, 0.44f, 6349.0f, 2.5f, 0.27f }, { -2.37f, 0.07f, 380.0f, 2.0f, 17.2f, 0.24f, tube, 0.0f } },
    { "Rolling / Sixteenth Ghost Snare", snare, 49, { 2.03f, 8.6f, 0.4f, 4.96f }, { 4.0f, 290.0f, 0.42f, 0.54f, 35.0f, heavyChest, 3.6f },
      { velvetAir, 365.0f, 0.34f, 0.13f, 0.45f, 0.56f, 180.0f, 5565.0f, 0.0f }, { rimshot, 0.41f, 9751.0f, 2.5f, 0.58f }, { 2.0f, 0.09f, 410.0f, 2.0f, 15.1f, 0.22f, tape, 0.0f } },
    { "Rolling / Tight Pocket Snare", snare, 59, { 0.93f, 8.0f, 1.47f, 1.73f }, { 1.8f, 290.0f, 0.24f, 0.72f, 35.0f, classic, 0.0f },
      { whiteSizzle, 365.0f, 0.22f, 0.05f, 1.33f, 0.92f, 180.0f, 11631.0f, 0.0f }, { laser, 0.37f, 4365.0f, 2.5f, 0.33f }, { -2.99f, 0.09f, 410.0f, 2.0f, 14.0f, 0.24f, tape, 0.0f } },
    { "Rolling / Triplet Tom", tom, 39, { 0.59f, 75.0f, 0.1f, 0.5f }, { 1.2f, 250.0f, 0.22f, 0.84f, 89.0f, hexSynth, 2.4f },
      { metallicRing, 145.0f, 0.15f, 0.78f, 0.86f, 0.28f, 1381.0f, 3830.0f, 0.0f }, { mallet, 0.22f, 1100.0f, 3.3f, 0.54f }, { 11.5f, 0.05f, 340.0f, 1.0f, 12.0f, 0.0f, tape, 0.0f } },
    { "Rolling / Rack Bounce Tom", tom, 59, { 1.8f, 48.0f, 1.29f, 1.46f }, { 6.9f, 265.0f, 0.22f, 0.84f, 80.0f, handDrum, 6.1f },
      { clapSizzle, 145.0f, 0.15f, 0.95f, 0.45f, 0.28f, 536.0f, 18500.0f, 0.0f }, { rimshot, 0.55f, 8400.0f, 2.5f, 0.58f }, { 2.0f, 0.06f, 340.0f, 1.0f, 12.0f, 0.24f, tube, 0.0f } },
    { "Rolling / Rolling Low Tom", tom, 49, { 0.3f, 115.0f, 0.1f, 1.49f }, { 1.4f, 388.0f, 0.22f, 0.96f, 36.0f, heavyChest, 6.4f },
      { snareWires, 145.0f, 0.17f, 0.68f, 1.26f, 0.05f, 222.0f, 4007.0f, 0.0f }, { mallet, 0.22f, 1250.0f, 2.5f, 0.58f }, { 2.0f, 0.05f, 340.0f, 1.0f, 12.0f, 0.24f, tape, 0.0f } },
    { "Rolling / Glass Pair Bell", bell, 65, { 0.45f, 70.0f, 1.16f, 1.46f }, { 5.5f, 380.0f, 0.24f, 0.76f, 140.0f, classic, 5.0f },
      { metallicRing, 122.5f, 0.15f, 0.17f, 1.6f, 0.36f, 180.0f, 10250.0f, 0.0f }, { stick, 0.35f, 1972.0f, 16.0f, 0.08f }, { 2.0f, 0.07f, 460.0f, 1.0f, 12.0f, 0.24f, tape, 0.0f } },
    { "Rolling / Quiet Chime", bell, 79, { 0.45f, 32.2f, 2.2f, 0.61f }, { 3.4f, 560.0f, 0.45f, 0.94f, 140.0f, heavyChest, 3.7f },
      { velvetAir, 280.0f, 0.58f, 0.89f, 1.51f, 0.28f, 1364.0f, 10619.0f, 0.0f }, { mallet, 0.69f, 5400.0f, 16.0f, 0.58f }, { 2.0f, 0.08f, 460.0f, 1.0f, 12.0f, 0.14f, tape, 0.0f } },
    { "Rolling / Clack Pair Rim", rim, 76, { 3.03f, 15.6f, 0.15f, 6.0f }, { 1.1f, 134.0f, 0.3f, 0.66f, 380.0f, hollowWood, 8.1f },
      { metallicRing, 110.0f, 0.32f, 0.12f, 0.73f, 0.55f, 870.0f, 3200.0f, 0.0f }, { mallet, 0.22f, 6502.0f, 16.0f, 0.43f }, { 2.0f, 0.04f, 220.0f, 1.0f, 12.0f, 0.24f, tape, 0.0f } },
    { "Rolling / Rim Pocket", rim, 55, { 0.92f, 23.4f, 2.2f, 6.0f }, { 2.0f, 98.0f, 0.3f, 0.66f, 300.0f, hollowWood, 11.5f },
      { rattleGrain, 110.0f, 0.44f, 0.37f, 0.45f, 0.54f, 843.0f, 3200.0f, 0.0f }, { rimshot, 0.22f, 8800.0f, 9.0f, 0.32f }, { 2.0f, 0.05f, 220.0f, 1.0f, 12.0f, 0.24f, tube, 0.0f } },
    { "Rolling / Quick Step Rim", rim, 72, { 1.44f, 21.8f, 0.41f, 0.58f }, { 1.2f, 134.0f, 0.3f, 0.68f, 130.0f, hollowWood, 11.9f },
      { clapSizzle, 110.0f, 0.34f, 0.43f, 1.54f, 0.58f, 356.0f, 5354.0f, 0.0f }, { rimshot, 0.22f, 10500.0f, 2.7f, 0.58f }, { -1.39f, 0.03f, 220.0f, 1.0f, 12.0f, 0.24f, tape, 0.0f } },

    // Pre-Shifted
    { "Pre-Shifted / Vacuum Lead Snare", snare, 48, { 1.63f, 32.0f, 2.2f, 3.17f }, { 14.0f, 175.0f, 0.24f, 0.9f, 35.0f, heavyChest, 0.0f },
      { velvetAir, 235.0f, 0.22f, 0.83f, 0.67f, 0.75f, 180.0f, 10202.0f, 0.0f }, { stick, 0.72f, 10500.0f, 2.5f, 0.58f }, { -2.95f, 0.07f, 390.0f, 1.0f, 12.0f, 0.24f, tape, 25.3f } },
    { "Pre-Shifted / Heartbeat Sweep Snare", snare, 48, { 0.31f, 260.0f, 0.1f, 0.8f }, { 6.4f, 287.7f, 0.24f, 0.72f, 348.0f, fmMetal, 1.3f },
      { velvetAir, 235.0f, 0.22f, 0.49f, 1.28f, 0.63f, 180.0f, 6766.0f, 0.0f }, { stick, 0.48f, 4569.0f, 2.5f, 0.19f }, { 2.0f, 0.08f, 390.0f, 1.0f, 12.0f, 0.0f, tape, 15.5f } },
    { "Pre-Shifted / Anthem Rush Snare", snare, 53, { 0.27f, 8.0f, 2.2f, 0.5f }, { 14.0f, 175.0f, 0.24f, 0.75f, 63.0f, heavyChest, 12.5f },
      { clapSizzle, 320.0f, 0.42f, 0.71f, 0.45f, 0.67f, 420.0f, 9200.0f, 0.0f }, { mallet, 0.48f, 2100.0f, 2.5f, 0.15f }, { 8.34f, 0.09f, 410.0f, 1.0f, 12.0f, 0.0f, tape, 28.0f } },
    { "Pre-Shifted / Club Scoop Snare", snare, 48, { 1.62f, 8.0f, 1.38f, 0.5f }, { 14.0f, 176.5f, 0.24f, 0.84f, 319.0f, fmMetal, 7.7f },
      { clapSizzle, 236.6f, 0.22f, 0.24f, 0.45f, 0.86f, 820.0f, 12139.0f, 0.0f }, { laser, 0.22f, 10500.0f, 10.1f, 0.58f }, { 2.0f, 0.08f, 400.0f, 1.0f, 12.0f, 0.0f, tape, 22.5f } },
    { "Pre-Shifted / Early Flam Snare", snare, 48, { 3.2f, 161.7f, 1.24f, 6.0f }, { 3.1f, 175.0f, 0.24f, 0.9f, 280.0f, classic, 12.5f },
      { velvetAir, 235.0f, 0.42f, 0.9f, 0.45f, 0.71f, 180.0f, 9832.0f, 0.0f }, { laser, 0.22f, 1913.0f, 2.9f, 0.58f }, { 2.0f, 0.08f, 390.0f, 1.0f, 12.0f, 0.0f, tape, 26.0f } },
    { "Pre-Shifted / Euphoric Pull Snare", snare, 53, { 0.7f, 68.1f, 2.2f, 6.0f }, { 11.9f, 175.0f, 0.24f, 0.57f, 221.0f, heavyChest, 0.8f },
      { whiteSizzle, 235.0f, 0.22f, 0.05f, 1.28f, 0.92f, 180.0f, 9501.0f, 0.0f }, { laser, 0.3f, 2358.0f, 16.0f, 0.25f }, { 2.0f, 0.08f, 390.0f, 1.0f, 12.0f, 0.19f, tape, 29.5f } },
    { "Pre-Shifted / Early Pocket Tom", tom, 57, { 1.66f, 130.0f, 2.2f, 5.15f }, { 1.0f, 302.4f, 0.36f, 0.91f, 90.0f, hexSynth, 6.5f },
      { snareWires, 112.6f, 0.15f, 0.12f, 0.45f, 0.28f, 180.0f, 7963.0f, 0.0f }, { laser, 0.33f, 3367.0f, 2.5f, 0.12f }, { 2.0f, 0.04f, 340.0f, 1.0f, 12.0f, 0.24f, tape, 12.0f } },
    { "Pre-Shifted / Lead-In Fill Tom", tom, 49, { 1.56f, 22.0f, 1.42f, 0.5f }, { 3.4f, 395.0f, 0.22f, 0.84f, 36.0f, heavyChest, 6.5f },
      { snareWires, 145.0f, 0.15f, 0.73f, 0.45f, 0.1f, 447.0f, 3200.0f, 0.0f }, { mallet, 0.59f, 8917.0f, 2.5f, 0.48f }, { 2.0f, 0.04f, 340.0f, 1.0f, 12.0f, 0.24f, tube, 17.0f } },
    { "Pre-Shifted / Rush Accent Rim", rim, 55, { 1.22f, 28.0f, 2.2f, 3.33f }, { 4.4f, 134.0f, 0.3f, 0.66f, 220.0f, hexSynth, 9.9f },
      { velvetAir, 110.0f, 0.4f, 0.5f, 1.52f, 0.36f, 180.0f, 5784.0f, 0.0f }, { laser, 0.62f, 4135.0f, 2.8f, 0.1f }, { 5.85f, 0.04f, 220.0f, 1.0f, 12.0f, 0.05f, tape, 10.0f } },
    { "Pre-Shifted / Pre-Beat Click Rim", rim, 76, { 3.2f, 8.1f, 1.05f, 6.0f }, { 2.3f, 98.0f, 0.3f, 0.66f, 130.0f, heavyChest, 12.5f },
      { clapSizzle, 88.0f, 0.32f, 0.94f, 0.45f, 0.58f, 648.0f, 6866.0f, 0.0f }, { mallet, 0.22f, 7893.0f, 2.5f, 0.58f }, { 6.88f, 0.03f, 220.0f, 1.0f, 12.0f, 0.0f, tape, 14.0f } },

    // Classic Trance
    { "Classic Trance / Downbeat Snare", snare, 52, { 0.0f, 22.3f, 0.1f, 6.0f }, { 2.7f, 175.0f, 0.24f, 0.5f, 35.0f, classic, 9.0f },
      { rattleGrain, 365.0f, 0.42f, 0.05f, 0.45f, 0.56f, 242.0f, 13833.0f, 0.0f }, { stick, 0.22f, 2079.0f, 16.0f, 0.58f }, { 2.0f, 0.1f, 420.0f, 1.0f, 12.0f, 0.24f, tape, 0.0f } },
    { "Classic Trance / Paper Head Snare", snare, 56, { 0.0f, 8.0f, 0.1f, 0.5f }, { 3.2f, 290.0f, 0.42f, 0.5f, 81.0f, heavyChest, 3.2f },
      { snareWires, 339.9f, 0.22f, 0.71f, 1.6f, 0.77f, 180.0f, 18141.0f, 0.0f }, { mallet, 0.72f, 1100.0f, 16.0f, 0.58f }, { -6.15f, 0.09f, 400.0f, 1.0f, 12.0f, 0.16f, tube, 0.0f } },
    { "Classic Trance / Hex Synth Snare", snare, 48, { 1.08f, 101.0f, 1.55f, 0.96f }, { 0.8f, 290.0f, 0.24f, 0.86f, 35.0f, heavyChest, 11.2f },
      { metallicRing, 235.0f, 0.22f, 0.92f, 0.45f, 0.56f, 509.0f, 3540.0f, 0.0f }, { rimshot, 0.71f, 2726.0f, 10.1f, 0.45f }, { -2.0f, 0.08f, 390.0f, 1.0f, 12.0f, 0.24f, tape, 0.0f } },
    { "Classic Trance / Dusty Rack Tom", tom, 59, { 1.42f, 130.0f, 1.31f, 0.59f }, { 6.0f, 250.0f, 0.36f, 0.84f, 95.0f, classic, 2.4f },
      { velvetAir, 145.0f, 0.58f, 0.5f, 0.45f, 0.28f, 305.0f, 3200.0f, 0.0f }, { rimshot, 0.25f, 1616.0f, 13.1f, 0.13f }, { 2.0f, 0.05f, 340.0f, 1.0f, 12.0f, 0.0f, tape, 0.0f } },
    { "Classic Trance / Rubber Head Tom", tom, 39, { 0.85f, 62.0f, 2.2f, 0.5f }, { 4.2f, 255.0f, 0.22f, 0.84f, 36.0f, handDrum, 2.0f },
      { velvetAir, 145.0f, 0.15f, 0.2f, 0.45f, 0.22f, 1800.0f, 3222.0f, 0.0f }, { rimshot, 0.22f, 5800.0f, 3.8f, 0.47f }, { 2.0f, 0.04f, 340.0f, 1.0f, 12.0f, 0.1f, tube, 0.0f } },
    { "Classic Trance / Analog Floor Tom", tom, 50, { 1.55f, 126.0f, 0.49f, 4.21f }, { 1.3f, 392.0f, 0.36f, 0.86f, 36.0f, classic, 6.5f },
      { rattleGrain, 132.4f, 0.15f, 0.25f, 0.45f, 0.06f, 234.0f, 3272.0f, 0.0f }, { stick, 0.23f, 2400.0f, 2.9f, 0.58f }, { 2.0f, 0.04f, 340.0f, 1.0f, 12.0f, 0.22f, tape, 0.0f } },
    { "Classic Trance / Bronze Lip Bell", bell, 65, { 0.45f, 15.0f, 1.14f, 0.87f }, { 1.8f, 400.0f, 0.24f, 0.76f, 149.0f, classic, 0.4f },
      { clapSizzle, 280.0f, 0.48f, 0.05f, 0.45f, 0.35f, 708.0f, 3780.0f, 0.0f }, { stick, 0.72f, 6800.0f, 2.5f, 0.58f }, { 2.0f, 0.08f, 460.0f, 1.0f, 12.0f, 0.18f, tape, 0.0f } },
    { "Classic Trance / Vintage Chime", bell, 65, { 0.0f, 25.6f, 0.72f, 1.31f }, { 1.4f, 380.0f, 0.24f, 0.94f, 140.0f, heavyChest, 5.0f },
      { whiteSizzle, 69.1f, 0.15f, 0.05f, 0.62f, 0.08f, 209.0f, 3671.0f, 0.0f }, { rimshot, 0.4f, 10500.0f, 3.4f, 0.39f }, { 2.0f, 0.06f, 460.0f, 1.0f, 12.0f, 0.24f, tube, 0.0f } },
    { "Classic Trance / Woodblock Rim", rim, 55, { 0.37f, 28.0f, 0.1f, 0.74f }, { 1.0f, 98.0f, 0.3f, 0.66f, 199.0f, handDrum, 12.1f },
      { clapSizzle, 62.0f, 0.42f, 0.51f, 0.45f, 0.3f, 368.0f, 3200.0f, 0.0f }, { stick, 0.28f, 2028.0f, 16.0f, 0.58f }, { 9.78f, 0.02f, 220.0f, 1.0f, 12.0f, 0.1f, tape, 0.0f } },
    { "Classic Trance / Club Rim", rim, 78, { 1.11f, 8.0f, 0.37f, 1.88f }, { 1.0f, 98.0f, 0.3f, 0.92f, 130.0f, heavyChest, 12.5f },
      { velvetAir, 87.2f, 0.32f, 0.21f, 1.56f, 0.14f, 928.0f, 3200.0f, 0.0f }, { laser, 0.72f, 5379.0f, 2.5f, 0.08f }, { 2.0f, 0.03f, 220.0f, 1.0f, 12.0f, 0.24f, tube, 0.0f } },
} };

const juce::StringArray kPlayingSetup{ params::kKeyTracking, params::kMonoMode, params::kClockSync, params::kTempoBpm, params::kTimeSignature,
                                       params::kRollEnabled, params::kRollRate, params::kRollProbability, params::kRollVelocity, params::kRollAccent,
                                       params::kRollAccentEvery, params::kBodyVelocity, params::kWireVelocity, params::kClickVelocity,
                                       params::kBodyPressure, params::kWirePressure, params::kClickPressure, params::kMidiVolume,
                                       params::kMidiExpression, params::kMidiBrightness, params::kLimiterEnabled, params::kCeiling };

} // namespace

const std::vector<FactoryPreset>& factoryPresets() {
    static const std::vector<FactoryPreset> presets = [] {
        std::vector<FactoryPreset> result;
        std::ranges::transform(kDesigns, std::back_inserter(result), [](const Design& design) {
            const auto& [name, drum, root, dive, body, wires, strike, finish] = design;
            return FactoryPreset{ name, {
                { params::kVoiceMode, static_cast<float>(drum) }, { params::kRootNote, root },
                { params::kSweepOctaves, dive.octaves }, { params::kSweepMs, dive.ms },
                { params::kSnapOctaves, dive.snapOctaves }, { params::kSnapMs, dive.snapMs },
                { params::kBodyRing, body.ring }, { params::kBodyDecay, body.decayMs }, { params::kBodyShape, body.curve },
                { params::kBodyLevel, body.level }, { params::kBodyHighPass, body.highPassHz },
                { params::kBodyCharacter, static_cast<float>(body.shell) }, { params::kBodyScoop, body.scoopDb },
                { params::kPreShift, finish.preShiftMs },
                { params::kWireType, static_cast<float>(wires.type) }, { params::kWireAttack, wires.attackMs },
                { params::kWireDecay, wires.decayMs }, { params::kWireShape, wires.curve }, { params::kWireTension, wires.tension },
                { params::kWireWidth, wires.width }, { params::kWireLevel, wires.level },
                { params::kWireHighPass, wires.highPassHz }, { params::kWireLowPass, wires.lowPassHz },
                { params::kClickType, static_cast<float>(strike.type) }, { params::kClickLevel, strike.level },
                { params::kClickHz, strike.hz }, { params::kClickMs, strike.ms }, { params::kClickPunch, strike.punch },
                { params::kFlamStrokes, finish.flamStrokes }, { params::kFlamSpacing, finish.flamMs },
                { params::kDistType, static_cast<float>(finish.driveType) }, { params::kDistDrive, finish.drive },
                { params::kDistMix, 2.0f * finish.drive },
                { params::kReverbSize, 0.4f }, { params::kReverbDecay, finish.roomMs }, { params::kReverbMix, finish.room },
                { params::kOutput, finish.outputDb }
            } };
        });
        return result;
    }();
    return presets;
}

std::vector<juce::String> factoryNames() {
    std::vector<juce::String> names;
    std::ranges::transform(factoryPresets(), std::back_inserter(names), &FactoryPreset::name);
    return names;
}

bool isPlayingSetup(const juce::String& id) { return kPlayingSetup.contains(id); }

void apply(const FactoryPreset& preset, juce::AudioProcessorValueTreeState& state, const std::function<bool(const juce::String& id)>& isProtected) {
    std::ranges::for_each(state.processor.getParameters(), [&](juce::AudioProcessorParameter* entry) {
        auto* parameter = dynamic_cast<juce::RangedAudioParameter*>(entry);
        if (parameter == nullptr || isPlayingSetup(parameter->paramID) || isProtected(parameter->paramID)) return;
        const auto value = std::ranges::find_if(preset.values, [parameter](const auto& saved) { return parameter->paramID == saved.first; });
        if (value == preset.values.end()) {
            parameter->setValueNotifyingHost(parameter->getDefaultValue());
            return;
        }
        parameter->setValueNotifyingHost(parameter->convertTo0to1(value->second));
    });
}

} // namespace opensmacker::presets

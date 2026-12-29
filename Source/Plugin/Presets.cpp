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

// Hosts store the program number, so the order must not change.
constexpr std::array<Design, 84> kDesigns{ {
    { "Uplifting / Backbeat Snare", snare, 55, { 0.7f, 38, 0.9f, 1.8f }, { 3.2f, 190, 0.35f, 0.80f, 90 },
      { snareWires, 300, 0.35f, 0.62f, 1.00f, 0.80f, 350, 12000 }, { stick, 0.50f, 3200, 6, 0.25f }, { 4, 0.05f } },
    { "Uplifting / Euphoria Snare", snare, 59, { 0.6f, 60, 1.0f, 1.6f }, { 4.0f, 210, 0.30f, 0.52f, 150 },
      { snareWires, 440, 0.20f, 0.55f, 1.35f, 0.88f, 900, 17000 }, { stick, 0.42f, 4600, 5, 0.20f }, { 2.5f, 0.14f, 600 } },
    { "Uplifting / Silver Mesh Snare", snare, 64, { 0.45f, 24, 0.8f, 1.2f }, { 9.0f, 200, 0.45f, 0.42f, 240 },
      { snareWires, 240, 0.40f, 0.95f, 1.10f, 0.78f, 2200, 18000 }, { stick, 0.48f, 7200, 4, 0.35f }, { 6, 0.04f } },
    { "Uplifting / Skyward Snare", snare, 60, { 2.0f, 180, 0.6f, 2.4f }, { 4.5f, 260, 0.35f, 0.84f, 160 },
      { velvetAir, 420, 0.20f, 0.90f, 1.25f, 0.62f, 2500, 18000 }, { laser, 0.56f, 5200, 18, 0.15f }, { 3.5f, 0.10f, 500 } },
    { "Uplifting / Glass Pin Bell", bell, 76, { 0, 40, 0.25f, 1.0f }, { 1.5f, 520, 0.45f, 0.86f, 200 },
      { metallicRing, 60, 0.50f, 0.95f, 0.80f, 0.34f, 2500, 18000 }, { stick, 0.44f, 8000, 3, 0.25f }, { 5, 0.05f } },
    { "Uplifting / Cut Crystal Bell", bell, 81, { 0, 40, 0.20f, 0.8f }, { 15.0f, 820, 0.38f, 0.62f, 300 },
      { metallicRing, 460, 0.35f, 1.00f, 1.20f, 0.52f, 1500, 18000 }, { stick, 0.36f, 5400, 4, 0.20f }, { 2.5f, 0.07f } },
    { "Uplifting / Arc Light Chime", bell, 79, { 0.18f, 60, 0.30f, 1.5f }, { 4.0f, 960, 0.28f, 0.72f, 240 },
      { velvetAir, 560, 0.25f, 0.80f, 1.60f, 0.26f, 2500, 18000, 14 }, { laser, 0.40f, 4600, 20, 0.10f }, { 3, 0.12f, 600 } },
    { "Uplifting / Blue Glass Bell", bell, 74, { 0, 40, 0.15f, 1.2f }, { 3.0f, 1040, 0.28f, 0.86f, 160 },
      { velvetAir, 20, 0.50f, 0.50f, 0.50f, 0, 1400, 9000 }, { mallet, 0.62f, 3800, 14, 0 }, { 2, 0.06f } },
    { "Uplifting / Anthem Tom", tom, 45, { 1.0f, 260, 0.7f, 3.0f }, { 3.5f, 480, 0.30f, 0.90f, 45 },
      { snareWires, 300, 0.30f, 0.45f, 1.00f, 0.36f, 700, 10000 }, { stick, 0.50f, 3000, 7, 0.30f }, { 3, 0.12f, 500 } },
    { "Uplifting / Lift Fill Tom", tom, 52, { 0.75f, 200, 0.7f, 2.5f }, { 4.0f, 380, 0.32f, 0.88f, 70 },
      { velvetAir, 110, 0.50f, 0.55f, 1.00f, 0.26f, 1300, 13000 }, { stick, 0.44f, 3200, 6, 0.25f }, { 4, 0.07f, 400, 2, 18 } },
    { "Uplifting / Upper Rack Tom", tom, 55, { 0.3f, 140, 0.4f, 2.0f }, { 8.0f, 360, 0.30f, 0.86f, 90 },
      { velvetAir, 130, 0.50f, 0.60f, 0.90f, 0.30f, 2500, 16000 }, { rimshot, 0.50f, 3400, 10, 0.10f }, { 4, 0.05f } },
    { "Uplifting / High Skin Tom", tom, 59, { 0.12f, 60, 1.1f, 1.6f }, { 1.0f, 230, 0.40f, 0.94f, 110 },
      { whiteSizzle, 25, 0.50f, 0.20f, 0.60f, 0.24f, 800, 6000 }, { stick, 0.60f, 1700, 9, 0.45f }, { 5, 0.03f } },
    { "Uplifting / Mainstage Rim", rim, 62, { 0.25f, 14, 0.9f, 1.4f }, { 3.5f, 110, 0.35f, 0.76f, 180 },
      { whiteSizzle, 170, 0.35f, 0.50f, 1.20f, 0.60f, 900, 11000 }, { rimshot, 0.62f, 2000, 14, 0.40f }, { 5, 0.16f, 300 } },
    { "Uplifting / Pryda Knock", rim, 53, { 0.4f, 30, 1.2f, 1.8f }, { 2.0f, 150, 0.35f, 0.96f, 110 },
      { snareWires, 150, 0.40f, 0.30f, 0.90f, 0.36f, 300, 4500 }, { rimshot, 0.50f, 1200, 14, 0.35f }, { 6, 0.22f, 340 } },
    { "Uplifting / Bright Rail Rim", rim, 69, { 0.2f, 10, 0.6f, 1.0f }, { 10.0f, 130, 0.35f, 0.70f, 260 },
      { metallicRing, 100, 0.40f, 0.70f, 1.10f, 0.40f, 1500, 16000 }, { stick, 0.44f, 6000, 5, 0.30f }, { 11, 0.03f } },
    { "Uplifting / Edge Pop Rim", rim, 61, { 2.2f, 40, 1.0f, 1.2f }, { 2.0f, 110, 0.40f, 0.94f, 200 },
      { whiteSizzle, 30, 0.50f, 0.50f, 0.90f, 0.16f, 900, 10000 }, { laser, 0.46f, 2000, 18, 0.45f }, { 4, 0.05f } },

    { "Rolling / Shuffle Wire Snare", snare, 57, { 0.55f, 30, 0.8f, 1.5f }, { 3.0f, 170, 0.40f, 0.72f, 130 },
      { snareWires, 260, 0.40f, 0.42f, 1.20f, 0.82f, 600, 13000 }, { stick, 0.46f, 4300, 5, 0.20f }, { 4, 0.04f, 400, 2, 19 } },
    { "Rolling / Pickup Drag Snare", snare, 53, { 0.6f, 36, 0.7f, 2.0f }, { 3.0f, 190, 0.35f, 0.80f, 100 },
      { snareWires, 250, 0.35f, 0.30f, 1.05f, 0.78f, 280, 9000 }, { stick, 0.44f, 2700, 6, 0.15f }, { 6, 0.04f, 400, 3, 24 } },
    { "Rolling / Glass Pair Bell", bell, 77, { 0, 40, 0.20f, 1.0f }, { 9.0f, 700, 0.40f, 0.78f, 240 },
      { metallicRing, 240, 0.40f, 0.65f, 1.00f, 0.34f, 1800, 14000 }, { stick, 0.38f, 4400, 4, 0.15f }, { 3.5f, 0.06f, 400, 2, 42 } },
    { "Rolling / Quiet Chime", bell, 72, { 0, 40, 0.10f, 1.5f }, { 0.5f, 940, 0.22f, 0.86f, 150 },
      { velvetAir, 60, 0.50f, 0.30f, 0.60f, 0, 1200, 6000 }, { mallet, 0.08f, 1500, 12, 0 }, { 3.5f, 0.08f, 600 } },
    { "Rolling / Triplet Tom", tom, 52, { 1.3f, 160, 0.6f, 2.0f }, { 3.0f, 270, 0.42f, 0.90f, 80 },
      { whiteSizzle, 90, 0.50f, 0.80f, 0.90f, 0.26f, 2500, 16000 }, { stick, 0.36f, 5200, 4, 0.30f }, { 4, 0.02f } },
    { "Rolling / Rack Bounce Tom", tom, 50, { 0.5f, 220, 0.6f, 3.0f }, { 3.6f, 380, 0.30f, 0.90f, 60 },
      { snareWires, 160, 0.40f, 0.35f, 1.00f, 0.34f, 400, 5000 }, { stick, 0.42f, 2700, 7, 0.20f }, { 4, 0.05f, 400, 2, 30 } },
    { "Rolling / Clack Pair Rim", rim, 60, { 0.2f, 12, 0.7f, 1.2f }, { 3.5f, 90, 0.45f, 0.78f, 180 },
      { whiteSizzle, 70, 0.40f, 0.50f, 1.10f, 0.32f, 700, 9000 }, { mallet, 0.62f, 2600, 8, 0.30f }, { 4, 0.04f, 400, 2, 22 } },
    { "Rolling / Rim Pocket", rim, 72, { 0.3f, 10, 0.5f, 1.0f }, { 6.0f, 75, 0.45f, 0.72f, 420 },
      { snareWires, 60, 0.50f, 0.60f, 0.80f, 0.40f, 400, 5000 }, { stick, 0.40f, 1800, 6, 0.35f }, { 11, 0.02f } },

    { "Progressive / Wire Brush Snare", snare, 57, { 0.3f, 30, 0.3f, 2.0f }, { 2.6f, 180, 0.30f, 0.50f, 140 },
      { velvetAir, 360, 0.10f, 0.60f, 1.20f, 0.95f, 700, 10000, 8 }, { mallet, 0.26f, 2000, 8, 0 }, { 3, 0.07f } },
    { "Progressive / Half Time Snare", snare, 48, { 0.7f, 60, 0.7f, 3.0f }, { 3.0f, 360, 0.25f, 0.92f, 50 },
      { snareWires, 460, 0.25f, 0.35f, 0.90f, 0.70f, 220, 6500 }, { stick, 0.44f, 1900, 9, 0.25f }, { 4, 0.14f, 600 } },
    { "Progressive / Tube Choir Bell", bell, 69, { 0, 40, 0.10f, 1.5f }, { 15.0f, 980, 0.18f, 0.66f, 150 },
      { metallicRing, 700, 0.15f, 0.30f, 1.60f, 0.50f, 700, 9000, 12 }, { mallet, 0.18f, 2000, 10, 0 }, { 2, 0.12f, 600 } },
    { "Progressive / Bell Drop", bell, 67, { 1.2f, 400, 0.20f, 2.0f }, { 6.0f, 940, 0.28f, 0.84f, 140 },
      { metallicRing, 160, 0.40f, 0.30f, 1.00f, 0.14f, 900, 8000 }, { mallet, 0.30f, 1900, 9, 0.10f }, { 2.5f, 0.10f } },
    { "Progressive / Round Skin Tom", tom, 47, { 0.35f, 400, 0.2f, 4.0f }, { 0.8f, 500, 0.25f, 0.96f, 45 },
      { velvetAir, 20, 0.50f, 0.50f, 0.50f, 0.04f, 700, 8000 }, { mallet, 0.36f, 1500, 12, 0 }, { 2.5f, 0.08f } },
    { "Progressive / Deep Pair Tom", tom, 41, { 0.6f, 300, 0.5f, 4.0f }, { 3.4f, 480, 0.28f, 0.95f, 38 },
      { velvetAir, 90, 0.40f, 0.40f, 0.70f, 0.18f, 500, 5000 }, { mallet, 0.46f, 1500, 12, 0.15f }, { 2.5f, 0.07f, 400, 2, 42 } },
    { "Progressive / Side Stick Rim", rim, 74, { 0.1f, 8, 0.4f, 1.0f }, { 1.4f, 95, 0.40f, 0.92f, 240 },
      { whiteSizzle, 25, 0.50f, 0.90f, 0.70f, 0.40f, 2500, 18000 }, { stick, 0.36f, 9000, 3, 0.30f }, { 7.5f, 0.06f } },
    { "Progressive / Hollow Rail Rim", rim, 59, { 0.2f, 16, 0.4f, 1.5f }, { 9.0f, 140, 0.25f, 0.84f, 160 },
      { metallicRing, 120, 0.40f, 0.20f, 0.80f, 0.20f, 700, 6000 }, { mallet, 0.40f, 1200, 10, 0.10f }, { 8.5f, 0.09f, 260 } },

    { "Psy / Cut Through Snare", snare, 62, { 2.4f, 80, 1.0f, 1.0f }, { 3.5f, 170, 0.45f, 0.90f, 200 },
      { whiteSizzle, 250, 0.45f, 0.70f, 0.80f, 0.66f, 1400, 14000 }, { laser, 0.50f, 3800, 8, 0.55f }, { 1, 0, 400, 1, 11, 0.12f, hardClip } },
    { "Psy / Taut Skin Snare", snare, 66, { 0.6f, 40, 1.4f, 0.9f }, { 10.0f, 220, 0.45f, 0.90f, 200 },
      { snareWires, 230, 0.45f, 0.95f, 0.70f, 0.40f, 800, 11000 }, { rimshot, 0.72f, 2600, 9, 0.50f }, { 3, 0.02f } },
    { "Psy / Signal Key Bell", bell, 73, { 0.8f, 90, 0.4f, 1.0f }, { 9.0f, 440, 0.45f, 0.70f, 260 },
      { metallicRing, 200, 0.45f, 0.75f, 1.10f, 0.50f, 1800, 15000 }, { laser, 0.56f, 4200, 16, 0.25f }, { 5.5f, 0.03f } },
    { "Psy / Clockwork Bell", bell, 86, { 0.1f, 14, 0.3f, 0.6f }, { 12.0f, 360, 0.50f, 0.70f, 380 },
      { metallicRing, 140, 0.50f, 0.95f, 0.90f, 0.40f, 2300, 18000 }, { stick, 0.50f, 6200, 3, 0.35f }, { 5.5f } },
    { "Psy / Pitch Pocket Tom", tom, 50, { 3.0f, 260, 0.4f, 1.6f }, { 2.4f, 310, 0.38f, 0.94f, 70 },
      { velvetAir, 30, 0.50f, 0.60f, 0.90f, 0.10f, 1000, 11000 }, { laser, 0.30f, 2600, 10, 0.40f }, { 4, 0.02f } },
    { "Psy / Dry Circuit Tom", tom, 53, { 1.2f, 400, 0.2f, 1.2f }, { 0.5f, 340, 0.30f, 0.90f, 70 },
      { whiteSizzle, 140, 0.40f, 0.50f, 0.60f, 0.34f, 700, 9000 }, { stick, 0.24f, 2400, 4, 0.10f }, { 2, 0, 400, 1, 11, 0.12f, hardClip } },
    { "Psy / Edge Flick Rim", rim, 68, { 1.1f, 20, 1.0f, 0.8f }, { 4.0f, 100, 0.50f, 0.70f, 200 },
      { whiteSizzle, 90, 0.45f, 1.00f, 1.00f, 0.66f, 2500, 17000 }, { rimshot, 0.62f, 3600, 8, 0.55f }, { 4 } },
    { "Psy / Chrome Edge Rim", rim, 66, { 0.5f, 9, 0.8f, 0.8f }, { 11.0f, 130, 0.45f, 0.56f, 220 },
      { metallicRing, 170, 0.35f, 0.90f, 1.10f, 0.62f, 1200, 17000 }, { stick, 0.46f, 5000, 4, 0.40f }, { 9.5f, 0.03f } },

    { "Tech / Crossbar Snare", snare, 56, { 0.6f, 26, 0.9f, 1.4f }, { 6.0f, 180, 0.40f, 0.76f, 120 },
      { metallicRing, 230, 0.35f, 0.55f, 0.90f, 0.62f, 500, 11000 }, { rimshot, 0.56f, 2100, 9, 0.40f }, { -0.5f, 0.04f, 400, 1, 11, 0.25f, tube } },
    { "Tech / Close Mic Snare", snare, 50, { 0.45f, 40, 0.7f, 1.8f }, { 1.6f, 210, 0.40f, 0.90f, 90 },
      { snareWires, 230, 0.40f, 0.50f, 0.20f, 0.72f, 260, 6000 }, { mallet, 0.60f, 1500, 9, 0.30f }, { 0.5f, 0, 400, 1, 11, 0.20f } },
    { "Tech / Steel Dot Bell", bell, 70, { 0.2f, 40, 0.5f, 0.8f }, { 8.0f, 400, 0.42f, 0.66f, 230 },
      { metallicRing, 300, 0.40f, 0.05f, 1.00f, 0.64f, 600, 9000 }, { rimshot, 0.40f, 3000, 9, 0.30f }, { -2, 0.03f, 400, 1, 11, 0.30f, tube } },
    { "Tech / Muted Pipe Bell", bell, 68, { 0, 40, 0.3f, 1.5f }, { 0.8f, 320, 0.60f, 0.92f, 150 },
      { velvetAir, 50, 0.50f, 0.50f, 0.60f, 0.10f, 900, 6000 }, { mallet, 0.60f, 2600, 9, 0.30f }, { 4.5f } },
    { "Tech / Floor Pocket Tom", tom, 43, { 0.5f, 150, 0.8f, 2.4f }, { 1.6f, 320, 0.38f, 0.92f, 40 },
      { snareWires, 90, 0.50f, 0.20f, 0.50f, 0.36f, 200, 2200 }, { mallet, 0.66f, 1300, 10, 0.35f }, { 0, 0.03f, 400, 1, 11, 0.24f, tube } },
    { "Tech / Low Runner Tom", tom, 40, { 0.9f, 90, 0.9f, 1.8f }, { 5.0f, 230, 0.45f, 0.92f, 36 },
      { whiteSizzle, 45, 0.50f, 0.50f, 0.50f, 0.20f, 1500, 12000 }, { stick, 0.50f, 2000, 8, 0.40f }, { 3, 0, 400, 1, 11, 0.20f } },
    { "Tech / Hard Lip Rim", rim, 63, { 0.7f, 10, 1.1f, 0.9f }, { 4.0f, 105, 0.35f, 0.86f, 170 },
      { whiteSizzle, 90, 0.40f, 0.50f, 0.80f, 0.26f, 500, 8000 }, { laser, 0.42f, 2800, 10, 0.50f }, { -1, 0, 400, 1, 11, 0.45f, hardClip } },
    { "Tech / Dry Tap Rim", rim, 65, { 0.15f, 8, 0.5f, 1.0f }, { 1.0f, 90, 0.45f, 0.88f, 200 },
      { whiteSizzle, 20, 0.50f, 0, 0.50f, 0.14f, 500, 4000 }, { rimshot, 0.66f, 1500, 9, 0.25f }, { 5.5f } },

    { "Classic / Downbeat Snare", snare, 52, { 0.9f, 60, 0.6f, 2.0f }, { 3.0f, 250, 0.30f, 0.94f, 70 },
      { whiteSizzle, 340, 0.30f, 0.10f, 0.70f, 0.50f, 900, 7000 }, { stick, 0.50f, 2900, 6, 0.35f }, { 3, 0.07f, 400, 1, 11, 0.15f } },
    { "Classic / Paper Head Snare", snare, 55, { 0.1f, 20, 0.5f, 1.0f }, { 1.0f, 150, 0.35f, 0.62f, 140 },
      { whiteSizzle, 260, 0.30f, 0, 0.60f, 0.86f, 700, 4500 }, { stick, 0.30f, 5200, 4, 0.15f }, { 11 } },
    { "Classic / Bronze Lip Bell", bell, 64, { 0, 40, 0.10f, 1.0f }, { 5.0f, 700, 0.35f, 0.62f, 130 },
      { metallicRing, 640, 0.30f, 0, 0.90f, 0.46f, 400, 8000 }, { rimshot, 0.34f, 1700, 12, 0.10f }, { 4.5f, 0.06f } },
    { "Classic / Vintage Chime", bell, 71, { 0.05f, 200, 0.15f, 1.5f }, { 7.0f, 860, 0.26f, 0.78f, 170 },
      { whiteSizzle, 700, 0.15f, 0.20f, 0.90f, 0.12f, 1300, 7000 }, { mallet, 0.24f, 2400, 9, 0 }, { -4, 0.10f, 600, 1, 11, 0.35f } },
    { "Classic / Dusty Rack Tom", tom, 49, { 0.4f, 240, 0.5f, 3.0f }, { 2.6f, 420, 0.25f, 0.84f, 55 },
      { whiteSizzle, 420, 0.20f, 0, 0.90f, 0.34f, 300, 3200 }, { mallet, 0.40f, 2400, 9, 0.15f }, { -1.5f, 0.06f, 400, 1, 11, 0.24f } },
    { "Classic / Rubber Head Tom", tom, 43, { 1.0f, 400, 0.3f, 5.0f }, { 0.5f, 520, 0.22f, 0.98f, 40 },
      { velvetAir, 60, 0.40f, 0.30f, 0.50f, 0, 500, 3500 }, { mallet, 0.14f, 900, 14, 0 }, { 2, 0.02f } },
    { "Classic / Woodblock Rim", rim, 79, { 0.15f, 10, 0.3f, 1.0f }, { 0.6f, 100, 0.30f, 0.94f, 350 },
      { velvetAir, 20, 0.50f, 0.50f, 0.40f, 0, 1000, 8000 }, { mallet, 0.40f, 3800, 7, 0.20f }, { 8.5f } },
    { "Classic / Club Rim", rim, 57, { 0.3f, 12, 0.8f, 1.4f }, { 4.5f, 100, 0.40f, 0.86f, 130 },
      { snareWires, 130, 0.35f, 0.50f, 0.90f, 0.46f, 500, 9000 }, { rimshot, 0.62f, 1500, 12, 0.35f }, { 2.5f, 0.10f, 260, 1, 11, 0.15f, tube } },

    { "Dubstep / Heavy Chest Snare", snare, 55, { 1.8f, 22, 1.3f, 2.4f }, { 1.8f, 210, 0.28f, 0.82f, 90, heavyChest, 5.2f },
      { clapSizzle, 340, 0.22f, 0.56f, 1.15f, 0.74f, 320, 11500 }, { rimshot, 0.50f, 4800, 4, 0.42f }, { -1.5f, 0.06f, 380, 1, 11, 0.20f, tube } },
    { "Dubstep / Sub Drop Tom", tom, 38, { 2.6f, 55, 1.8f, 1.2f }, { 0.6f, 245, 0.34f, 0.90f, 36, heavyChest, 11.5f },
      { clapSizzle, 55, 0.45f, 0.62f, 0.85f, 0.54f, 2400, 17000 }, { laser, 0.46f, 6800, 3, 0.36f }, { -0.5f, 0.02f, 320, 1, 11, 0.30f, hardClip } },
    { "Dubstep / Anvil Ping Bell", bell, 75, { 0.15f, 28, 0.35f, 1.2f }, { 6.5f, 620, 0.38f, 0.80f, 210, classic, 3.5f },
      { rattleGrain, 220, 0.38f, 0.72f, 1.20f, 0.42f, 1600, 14500 }, { rimshot, 0.46f, 5200, 4, 0.30f }, { 2.0f, 0.05f, 420, 1, 11, 0.16f, tube } },
    { "Dubstep / Alloy Snap Rim", rim, 64, { 1.2f, 16, 1.0f, 1.2f }, { 5.2f, 82, 0.45f, 0.72f, 190, fmMetal, 6.8f },
      { clapSizzle, 95, 0.45f, 0.46f, 0.75f, 0.50f, 1800, 16500 }, { laser, 0.52f, 6200, 3, 0.32f }, { -1.5f, 0.02f, 260, 1, 11, 0.22f, hardClip } },

    { "House / Jacking Clap Snare", snare, 54, { 1.8f, 26, 1.3f, 2.2f }, { 3.2f, 195, 0.36f, 0.74f, 85, handDrum, 3.8f },
      { clapSizzle, 295, 0.32f, 0.68f, 1.05f, 0.78f, 420, 11500, 5.0f }, { rimshot, 0.42f, 2900, 5, 0.32f }, { 1.0f, 0.09f, 340, 2, 12, 0.16f, tape } },
    { "House / Loft Skin Tom", tom, 46, { 0.25f, 45, 1.4f, 1.4f }, { 6.8f, 265, 0.34f, 0.88f, 115, handDrum, 5.5f },
      { rattleGrain, 210, 0.38f, 0.66f, 1.15f, 0.48f, 1800, 14000, 8.0f }, { rimshot, 0.40f, 4200, 5, 0.30f }, { 5.5f, 0.04f, 360, 2, 15 } },
    { "House / Latin Cowbell", bell, 66, { 0.05f, 24, 0.25f, 1.1f }, { 7.5f, 340, 0.44f, 0.84f, 280, heavyChest, 8.5f },
      { rattleGrain, 120, 0.42f, 0.44f, 0.75f, 0.46f, 650, 5200 }, { rimshot, 0.52f, 2200, 8, 0.28f }, { 0.5f, 0.03f, 300, 1, 11, 0.20f, tube } },
    { "House / Garage Wood Rim", rim, 58, { 1.5f, 18, 0.75f, 1.0f }, { 2.4f, 76, 0.44f, 0.82f, 185, hollowWood, 5.2f },
      { metallicRing, 82, 0.42f, 0.50f, 0.55f, 0.44f, 520, 6800 }, { laser, 0.56f, 4400, 3, 0.36f }, { 2.5f, 0.03f, 240, 1, 11, 0.14f, tape } },

    { "Pop / Tight Pocket Snare", snare, 56, { 0.45f, 12, 1.8f, 0.9f }, { 1.4f, 190, 0.36f, 0.68f, 165, heavyChest, 8.5f },
      { whiteSizzle, 285, 0.30f, 0.82f, 1.05f, 0.82f, 1800, 17500 }, { stick, 0.52f, 7600, 3, 0.40f }, { -0.5f, 0.03f, 320, 1, 11, 0.12f, tape } },
    { "Pop / Studio Floor Tom", tom, 44, { 1.5f, 70, 1.2f, 2.0f }, { 2.8f, 380, 0.30f, 0.90f, 48, classic, 9.0f },
      { clapSizzle, 250, 0.34f, 0.58f, 1.10f, 0.46f, 1900, 16500 }, { stick, 0.44f, 5400, 4, 0.28f }, { 1.5f, 0.24f, 340 } },
    { "Pop / Bright Studio Chime", bell, 78, { 0.0f, 30, 0.20f, 0.9f }, { 10.5f, 680, 0.36f, 0.76f, 260, classic, 2.6f },
      { clapSizzle, 210, 0.40f, 0.84f, 1.30f, 0.30f, 2200, 17500 }, { stick, 0.42f, 6800, 3, 0.22f }, { 3.5f, 0.07f, 460 } },
    { "Pop / Crisp Snap Rim", rim, 67, { 0.15f, 8, 0.4f, 0.9f }, { 0.9f, 78, 0.44f, 0.84f, 340, hollowWood, 8.0f },
      { whiteSizzle, 45, 0.48f, 0.72f, 1.20f, 0.34f, 2200, 17500 }, { stick, 0.54f, 7200, 3, 0.42f }, { 4.5f, 0.02f, 200, 2, 16 } },

    { "Synthwave / Hex Drum Snare", snare, 52, { 2.4f, 65, 0.8f, 1.6f }, { 6.2f, 285, 0.26f, 0.82f, 65, hexSynth, 5.5f },
      { velvetAir, 365, 0.24f, 0.64f, 1.10f, 0.68f, 240, 7800 }, { laser, 0.50f, 1950, 11, 0.42f }, { 0.5f, 0.22f, 420, 1, 11, 0.16f, tape } },
    { "Synthwave / Neon Dive Tom", tom, 51, { 1.4f, 130, 1.5f, 2.4f }, { 4.8f, 330, 0.32f, 0.90f, 58, classic, 9.2f },
      { whiteSizzle, 135, 0.38f, 0.54f, 0.65f, 0.36f, 340, 8800 }, { laser, 0.38f, 1950, 4, 0.30f }, { 2.5f, 0.06f, 380, 1, 11, 0.14f, tape } },
    { "Synthwave / Arcade Beacon Bell", bell, 83, { 0.95f, 110, 0.60f, 0.8f }, { 4.5f, 520, 0.40f, 0.78f, 320, classic, 7.5f },
      { snareWires, 130, 0.40f, 0.62f, 0.95f, 0.38f, 900, 6400 }, { laser, 0.56f, 3400, 12, 0.28f }, { 1.5f, 0.06f, 440, 1, 11, 0.18f, hardClip } },
    { "Synthwave / Outrun Hex Rim", rim, 60, { 1.9f, 18, 0.85f, 0.9f }, { 3.2f, 92, 0.42f, 0.80f, 165, hexSynth, 6.2f },
      { whiteSizzle, 96, 0.40f, 0.44f, 0.65f, 0.48f, 620, 9600 }, { rimshot, 0.56f, 4900, 4, 0.26f }, { 2.5f, 0.04f, 260 } },

    { "World / Hand Frame Snare", snare, 58, { 0.85f, 24, 0.9f, 2.2f }, { 4.6f, 225, 0.32f, 0.76f, 72, handDrum, 7.4f },
      { rattleGrain, 330, 0.28f, 0.44f, 1.25f, 0.68f, 280, 9600 }, { rimshot, 0.36f, 2350, 5, 0.34f }, { 3.5f, 0.06f, 380, 1, 11, 0.10f, tape } },
    { "World / Talking Skin Tom", tom, 48, { 1.9f, 130, 0.4f, 3.0f }, { 11.5f, 330, 0.32f, 0.88f, 95, handDrum, 2.0f },
      { rattleGrain, 310, 0.32f, 0.42f, 1.05f, 0.16f, 350, 3200 }, { mallet, 0.24f, 1100, 16, 0.20f }, { 3.5f, 0.05f, 360, 1, 11, 0.0f, tape, 10.0f } },
    { "World / Temple Bronze Bell", bell, 72, { 0.04f, 36, 0.18f, 1.3f }, { 11.0f, 780, 0.30f, 0.78f, 185, handDrum, 3.2f },
      { rattleGrain, 320, 0.32f, 0.64f, 1.35f, 0.36f, 1250, 12500 }, { mallet, 0.36f, 2900, 7, 0.18f }, { 3.0f, 0.08f, 520 } },
    { "World / Bamboo Clave Rim", rim, 75, { 0.35f, 10, 0.8f, 1.0f }, { 2.8f, 94, 0.44f, 0.90f, 290, hollowWood, 3.6f },
      { rattleGrain, 86, 0.44f, 0.68f, 0.75f, 0.34f, 680, 8200 }, { stick, 0.46f, 5600, 4, 0.28f }, { 5.5f, 0.03f, 220 } },

    { "Wood & FM / Hollow Shell Snare", snare, 53, { 1.5f, 28, 0.95f, 1.8f }, { 2.2f, 235, 0.36f, 0.80f, 118, hollowWood, 7.8f },
      { rattleGrain, 315, 0.30f, 0.76f, 0.85f, 0.66f, 260, 14800 }, { stick, 0.48f, 1650, 5, 0.32f }, { 1.5f, 0.04f, 360, 1, 11, 0.20f, tube } },
    { "Wood & FM / Cedar Chest Tom", tom, 42, { 0.15f, 35, 0.90f, 0.9f }, { 1.2f, 220, 0.38f, 0.92f, 140, heavyChest, 12.0f },
      { velvetAir, 25, 0.50f, 0.38f, 0.55f, 0.08f, 2400, 7000 }, { stick, 0.64f, 3900, 3, 0.52f }, { 4.0f, 0.02f, 280, 3, 9, 0.12f, tape } },
    { "Wood & FM / Brushed Tube Bell", bell, 80, { 0.45f, 85, 0.15f, 1.8f }, { 2.2f, 880, 0.30f, 0.76f, 150, handDrum, 4.4f },
      { clapSizzle, 480, 0.28f, 0.82f, 1.35f, 0.52f, 2400, 16000, 16.0f }, { mallet, 0.30f, 1600, 14, 0.12f }, { 2.5f, 0.18f, 580, 2, 26, 0.10f, tape } },
    { "Wood & FM / FM Clang Rim", rim, 76, { 0.20f, 8, 0.40f, 0.8f }, { 11.5f, 85, 0.44f, 0.80f, 130, fmMetal, 11.0f },
      { metallicRing, 75, 0.44f, 0.28f, 0.85f, 0.52f, 380, 4600 }, { mallet, 0.46f, 1350, 10, 0.24f }, { -1.5f, 0.03f, 200, 2, 12, 0.20f, tube } },

    { "Pre-Shifted / Vacuum Lead Snare", snare, 51, { 1.9f, 42, 1.4f, 1.3f }, { 2.5f, 190, 0.34f, 0.72f, 102, heavyChest, 4.2f },
      { velvetAir, 270, 0.26f, 0.36f, 0.95f, 0.76f, 260, 8600 }, { mallet, 0.32f, 3400, 5, 0.24f }, { -1.0f, 0.06f, 360, 1, 11, 0.16f, tape, 18.0f } },
    { "Pre-Shifted / Heartbeat Sweep Snare", snare, 55, { 1.2f, 26, 1.0f, 1.1f }, { 3.6f, 205, 0.36f, 0.72f, 112, handDrum, 6.2f },
      { clapSizzle, 295, 0.28f, 0.62f, 1.18f, 0.84f, 340, 11800 }, { laser, 0.38f, 4900, 4, 0.26f }, { 2.5f, 0.08f, 380, 1, 11, 0.14f, tape, 25.0f } },
    { "Pre-Shifted / Early Pocket Tom", tom, 49, { 0.95f, 140, 0.75f, 2.0f }, { 2.8f, 295, 0.34f, 0.90f, 62, heavyChest, 5.0f },
      { clapSizzle, 110, 0.40f, 0.56f, 0.90f, 0.30f, 540, 9200 }, { stick, 0.40f, 2600, 6, 0.30f }, { 3.0f, 0.04f, 340, 1, 11, 0.10f, tape, 14.0f } },
    { "Pre-Shifted / Rush Accent Rim", rim, 62, { 0.6f, 12, 0.9f, 1.0f }, { 2.2f, 72, 0.46f, 0.82f, 195, hollowWood, 4.6f },
      { clapSizzle, 74, 0.44f, 0.58f, 0.95f, 0.46f, 680, 10800 }, { rimshot, 0.54f, 2900, 6, 0.36f }, { 4.0f, 0.03f, 220, 1, 11, 0.12f, tape, 12.0f } },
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

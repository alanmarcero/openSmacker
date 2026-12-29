#include "Parameters.h"

#include <algorithm>
#include <cmath>
#include <functional>

namespace opensmacker::params {
namespace {

using Settings = core::EngineSettings;
using Range = juce::NormalisableRange<float>;
using Apply = void (*)(Settings&, float);

// Audio Units need a higher hint for parameters that a later release adds.
constexpr int kSinceV1 = 1;
constexpr int kSinceV3 = 3;
// Three layers at full level then add up to about 0 dB.
constexpr float kLayerHeadroom = 0.5f;

struct Format {
    std::function<juce::String(float)> toText;
    // Also reads what a user is likely to type.
    std::function<float(const juce::String&)> fromText;
};

struct Definition {
    const char* id;
    std::function<std::unique_ptr<juce::RangedAudioParameter>()> make;
    Apply apply;
};

float parseNumber(const juce::String& text) { return text.getFloatValue(); }
float parsePercent(const juce::String& text) { return text.getFloatValue() / 100.0f; }

float parseHz(const juce::String& text) {
    const float number = text.getFloatValue();
    return text.containsIgnoreCase("k") ? number * 1000.0f : number;
}

float parseMs(const juce::String& text) {
    const auto unit = text.trim();
    const bool isSeconds = unit.endsWithIgnoreCase("s") && !unit.endsWithIgnoreCase("ms");
    const float number = unit.getFloatValue();
    return isSeconds ? number * 1000.0f : number;
}

// C3 is note 60. A plain number is a MIDI note.
float parseNote(const juce::String& text) {
    if (const auto midi = suite::eq::parseNoteMidi(text)) return static_cast<float>(*midi);
    return text.trim().getFloatValue();
}

const Format kNumber{ [](float value) { return juce::String(value, 2); }, parseNumber };
const Format kInteger{ [](float value) { return juce::String(juce::roundToInt(value)); }, parseNumber };
const Format kNote{ [](float value) { return noteName(juce::roundToInt(value)); }, parseNote };
const Format kHz{ [](float hz) { return formatHz(hz); }, parseHz };
const Format kOctaves{ [](float value) { return juce::String(value, 1) + " oct"; }, parseNumber };
const Format kRatio{ [](float value) { return juce::String(value, 1) + ":1"; }, parseNumber };
const Format kBpm{ [](float value) { return juce::String(value, 1) + " BPM"; }, parseNumber };
const Format kPercent{ [](float value) { return juce::String(juce::roundToInt(value * 100.0f)) + "%"; }, parsePercent };
const Format kBipolar{ [](float value) {
    const int percent = juce::roundToInt(value * 100.0f);
    return juce::String(percent > 0 ? "+" : "") + juce::String(percent) + "%";
}, parsePercent };
const Format kDb{ [](float db) {
    const float tenths = std::round(db * 10.0f) / 10.0f;
    if (tenths == 0.0f) return juce::String("0.0 dB");
    return juce::String(tenths > 0.0f ? "+" : "") + juce::String(tenths, 1) + " dB";
}, parseNumber };
const Format kMs{ [](float ms) {
    if (std::round(ms) >= 1000.0f) return juce::String(ms / 1000.0f, 2) + " s";
    if (std::round(ms * 10.0f) >= 100.0f) return juce::String(juce::roundToInt(ms)) + " ms";
    return juce::String(ms, 1) + " ms";
}, parseMs };
const Format kHighPass{ [](float hz) {
    if (hz <= core::kHighPassOffHz) return juce::String("Off");
    return formatHz(hz);
}, parseHz }; // "Off" reads as 0, which is below the range.
const Format kLowPass{ [](float hz) {
    if (hz >= core::kLowPassOffHz) return juce::String("Off");
    return formatHz(hz);
}, [](const juce::String& text) {
    if (text.trim().equalsIgnoreCase("off")) return 20000.0f;
    return parseHz(text);
} };

Range centred(float low, float high, float centre) {
    Range range(low, high);
    range.setSkewForCentre(centre);
    return range;
}

// An EQ frequency that moves in semitones and stores Hz.
class NoteParameter final : public juce::AudioParameterFloat {
public:
    NoteParameter(const juce::ParameterID& id, const juce::String& hostName, int low, int high, int initial)
        : AudioParameterFloat(id, hostName,
                              { suite::eq::noteToHz(low), suite::eq::noteToHz(high),
                                [low, high](float, float, float proportion) {
                                    return suite::eq::noteToHz(juce::roundToInt(std::lerp(static_cast<float>(low), static_cast<float>(high), proportion)));
                                },
                                [low, high](float, float, float hz) {
                                    return static_cast<float>(suite::eq::nearestMidi(hz, low, high) - low) / static_cast<float>(high - low);
                                },
                                [low, high](float, float, float hz) { return suite::eq::noteToHz(suite::eq::nearestMidi(hz, low, high)); } },
                              suite::eq::noteToHz(initial),
                              juce::AudioParameterFloatAttributes()
                                  .withStringFromValueFunction([low, high](float hz, int) { return suite::eq::formatNote(hz, low, high); })
                                  .withValueFromStringFunction([low, high](const juce::String& text) {
                                      return suite::eq::parseNoteOrHz(text, low, high, parseHz);
                                  })),
          numNotes_(high - low + 1) {}

    // The range counts in Hz, so it does not know the steps.
    int getNumSteps() const override { return numNotes_; }

private:
    const int numNotes_;
};

Definition number(const char* id, const char* name, const Range& range, float initial, const Format& format, Apply apply, int since = kSinceV1) {
    return { id, [=] {
        const auto attributes = juce::AudioParameterFloatAttributes()
                                    .withStringFromValueFunction([format](float value, int) { return format.toText(value); })
                                    .withValueFromStringFunction(format.fromText);
        return std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{ id, since }, name, range, initial, attributes);
    }, apply };
}

Definition integer(const char* id, const char* name, int low, int high, int initial, const Format& format, Apply apply, int since = kSinceV1) {
    return { id, [=] {
        const auto attributes = juce::AudioParameterIntAttributes()
                                    .withStringFromValueFunction([format](int value, int) { return format.toText(static_cast<float>(value)); })
                                    .withValueFromStringFunction([format](const juce::String& text) { return juce::roundToInt(format.fromText(text)); });
        return std::make_unique<juce::AudioParameterInt>(juce::ParameterID{ id, since }, name, low, high, initial, attributes);
    }, apply };
}

Definition choice(const char* id, const char* name, const juce::StringArray& options, Apply apply, int initial = 0, int since = kSinceV1) {
    return { id, [=] { return std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{ id, since }, name, options, initial); }, apply };
}

Definition toggle(const char* id, const char* name, bool initial, Apply apply, int since = kSinceV1) {
    return { id, [=] { return std::make_unique<juce::AudioParameterBool>(juce::ParameterID{ id, since }, name, initial); }, apply };
}

Definition note(const char* id, const char* name, int low, int high, int initial, Apply apply) {
    return { id, [=] { return std::make_unique<NoteParameter>(juce::ParameterID{ id, kSinceV1 }, name, low, high, initial); }, apply };
}

// A parameter without a setter belongs to the processor.
const std::vector<Definition>& definitions() {
    using namespace core;
    const Range unit{ 0.0f, 1.0f, 0.01f };
    const Range twice{ 0.0f, 2.0f, 0.01f };
    const Range bipolar{ -1.0f, 1.0f };
    const Range eqGain{ -12.0f, 12.0f, 0.1f };
    static const std::vector<Definition> all{
        choice(kVoiceMode, "Drum", { "Snare", "Tom", "Bell", "Rim" }, [](Settings& s, float v) { s.voice.mode = static_cast<VoiceMode>(v); }),
        integer(kRootNote, "Root Note", 24, 96, 57, kNote, [](Settings& s, float v) { s.rootNote = static_cast<int>(v); }, kSinceV3),
        number(kKeyTracking, "Key Tracking", unit, 1.0f, kPercent, [](Settings& s, float v) { s.keyTracking = v; }),
        number(kSweepOctaves, "Dive Range", { 0.0f, 6.0f }, 0.6f, kOctaves, [](Settings& s, float v) { s.voice.sweepOctaves = v; }, kSinceV3),
        number(kSweepMs, "Dive Time", centred(5.0f, 400.0f, 70.0f), 40.0f, kMs, [](Settings& s, float v) { s.voice.sweepMs = v; }, kSinceV3),
        number(kSweepShape, "Dive Curve", bipolar, 0.55f, kBipolar, [](Settings& s, float v) { s.voice.sweepShape = v; }, kSinceV3),
        number(kSnapOctaves, "Snap Range", { 0.0f, 5.0f }, 0.8f, kOctaves, [](Settings& s, float v) { s.voice.snapOctaves = v; }, kSinceV3),
        number(kSnapMs, "Snap Time", centred(0.2f, 12.0f, 2.0f), 2.0f, kMs, [](Settings& s, float v) { s.voice.snapMs = v; }, kSinceV3),

        choice(kBodyCharacter, "Body Shell", { "Classic", "Heavy Chest", "Hex Synth", "Hand Drum", "Hollow Wood", "FM Metal" },
               [](Settings& s, float v) { s.voice.bodyCharacter = static_cast<BodyCharacter>(v); }, 0, kSinceV3),
        number(kBodyRing, "Ring", { 0.5f, 15.0f, 0.1f }, 3.5f, kNumber, [](Settings& s, float v) { s.voice.ring = v; }),
        number(kBodyDecay, "Body Decay", centred(15.0f, 4000.0f, 300.0f), 180.0f, kMs, [](Settings& s, float v) { s.voice.bodyDecayMs = v; }, kSinceV3),
        number(kBodyShape, "Body Curve", bipolar, 0.3f, kBipolar, [](Settings& s, float v) { s.voice.bodyShape = v; }, kSinceV3),
        number(kBodyScoop, "Body Box Cut", { 0.0f, 15.0f, 0.1f }, 0.0f, kDb, [](Settings& s, float v) { s.voice.bodyScoopDb = v; }, kSinceV3),
        number(kBodyLevel, "Body Level", unit, 0.85f, kPercent, [](Settings& s, float v) { s.layers[0].level = v * kLayerHeadroom; }),
        number(kBodyHighPass, "Body High Pass", { 20.0f, 4000.0f, 1.0f, 0.35f }, 20.0f, kHighPass, [](Settings& s, float v) { s.layers[0].highPassHz = v; }),
        number(kBodyLowPass, "Body Low Pass", { 100.0f, 20000.0f, 1.0f, 0.35f }, 20000.0f, kLowPass, [](Settings& s, float v) { s.layers[0].lowPassHz = v; }),
        number(kPreShift, "Pre-Shift", { 0.0f, 60.0f, 0.1f }, 0.0f, kMs, [](Settings& s, float v) { s.voice.preShiftMs = v; }, kSinceV3),

        choice(kWireType, "Wire Source", { "Snare Wires", "White Sizzle", "Velvet Air", "Metallic Ring", "Clap Sizzle", "Rattle Grain" },
               [](Settings& s, float v) { s.voice.wireType = static_cast<WireType>(v); }),
        number(kWireAttack, "Wire Attack", { 0.0f, 20.0f, 0.1f }, 0.0f, kMs, [](Settings& s, float v) { s.voice.wireAttackMs = v; }),
        number(kWireHold, "Wire Hold", { 0.0f, 30.0f, 0.1f }, 2.0f, kMs, [](Settings& s, float v) { s.voice.wireHoldMs = v; }),
        number(kWireDecay, "Wire Decay", centred(15.0f, 4000.0f, 300.0f), 210.0f, kMs, [](Settings& s, float v) { s.voice.wireDecayMs = v; }, kSinceV3),
        number(kWireShape, "Wire Curve", bipolar, 0.3f, kBipolar, [](Settings& s, float v) { s.voice.wireShape = v; }, kSinceV3),
        number(kWireTension, "Wire Tension", unit, 0.55f, kPercent, [](Settings& s, float v) { s.voice.wireTension = v; }),
        number(kWireWidth, "Wire Width", twice, 1.0f, kPercent, [](Settings& s, float v) { s.voice.wireWidth = v; }),
        number(kWireLevel, "Wire Level", unit, 0.8f, kPercent, [](Settings& s, float v) { s.layers[1].level = v * kLayerHeadroom; }),
        number(kWireHighPass, "Wire High Pass", { 20.0f, 2500.0f, 1.0f, 0.35f }, 280.0f, kHighPass, [](Settings& s, float v) { s.layers[1].highPassHz = v; }),
        number(kWireLowPass, "Wire Low Pass", { 800.0f, 20000.0f, 1.0f, 0.35f }, 11000.0f, kLowPass, [](Settings& s, float v) { s.layers[1].lowPassHz = v; }),

        choice(kClickType, "Transient Source", { "Stick", "Mallet", "Rimshot", "Laser" }, [](Settings& s, float v) { s.voice.strikeType = static_cast<StrikeType>(v); }),
        number(kClickLevel, "Transient Level", unit, 0.5f, kPercent, [](Settings& s, float v) { s.layers[2].level = v * kLayerHeadroom; }),
        number(kClickHz, "Transient Tone", centred(500.0f, 14000.0f, 3500.0f), 3800.0f, kHz, [](Settings& s, float v) { s.voice.strikeHz = v; }, kSinceV3),
        number(kClickMs, "Transient Length", centred(0.5f, 40.0f, 6.0f), 6.0f, kMs, [](Settings& s, float v) { s.voice.strikeMs = v; }, kSinceV3),
        number(kClickPunch, "Transient Punch", { 0.0f, 1.0f }, 0.0f, kPercent, [](Settings& s, float v) { s.voice.punch = v; }, kSinceV3),
        number(kClickHighPass, "Transient High Pass", { 20.0f, 12000.0f, 1.0f, 0.35f }, 20.0f, kHighPass, [](Settings& s, float v) { s.layers[2].highPassHz = v; }),
        number(kClickLowPass, "Transient Low Pass", { 100.0f, 20000.0f, 1.0f, 0.35f }, 20000.0f, kLowPass, [](Settings& s, float v) { s.layers[2].lowPassHz = v; }),

        toggle(kAmpEnabled, "Hold MIDI Notes", false, [](Settings& s, float v) { s.holdNotes = v > 0.5f; }),
        toggle(kMonoMode, "Mono Mode", false, [](Settings& s, float v) { s.monoMode = v > 0.5f; }, kSinceV3),
        number(kAmpAttack, "Envelope Attack", centred(0.0f, 10000.0f, 300.0f), 0.0f, kMs, [](Settings& s, float v) { s.voice.ampAttackMs = v; }, kSinceV3),
        number(kAmpDecay, "Envelope Decay", centred(0.0f, 10000.0f, 300.0f), 100.0f, kMs, [](Settings& s, float v) { s.voice.ampDecayMs = v; }, kSinceV3),
        number(kAmpSustain, "Envelope Sustain", unit, 0.8f, kPercent, [](Settings& s, float v) { s.voice.ampSustain = v; }),
        number(kAmpRelease, "Envelope Release", centred(0.0f, 20000.0f, 600.0f), 300.0f, kMs, [](Settings& s, float v) { s.voice.ampReleaseMs = v; }, kSinceV3),
        toggle(kFreeze, "Freeze Hit", false, nullptr),

        integer(kFlamStrokes, "Flam Strokes", 1, HitPool::kMaxStrokes, 1, kInteger, [](Settings& s, float v) { s.flam.strokes = static_cast<int>(v); }),
        number(kFlamSpacing, "Flam Spacing", { 2.0f, 45.0f, 0.1f }, 11.0f, kMs, [](Settings& s, float v) { s.flam.spreadMs = v; }),
        number(kFlamDecay, "Flam Decay", { 2.0f, 35.0f, 0.1f }, 8.0f, kMs, [](Settings& s, float v) { s.flam.decayMs = v; }),
        number(kFlamHumanize, "Flam Humanize", unit, 0.12f, kPercent, [](Settings& s, float v) { s.flam.jitter = v; }),
        number(kFlamWidth, "Flam Width", unit, 0.4f, kPercent, [](Settings& s, float v) { s.flam.width = v; }),
        number(kFlamLevel, "Flam Level", unit, 0.55f, kPercent, [](Settings& s, float v) { s.flam.level = v; }),

        toggle(kRollEnabled, "Roll", false, [](Settings& s, float v) { s.roll.isEnabled = v > 0.5f; }),
        choice(kRollRate, "Roll Rate", { "1/8", "1/16", "1/32" }, [](Settings& s, float v) { s.roll.stepBeats = 0.5 / std::exp2(static_cast<double>(v)); }, 1),
        number(kRollProbability, "Roll Probability", unit, 1.0f, kPercent, [](Settings& s, float v) { s.roll.probability = v; }),
        number(kRollVelocity, "Roll Velocity", unit, 0.35f, kPercent, [](Settings& s, float v) { s.roll.velocity = v; }),
        number(kRollAccent, "Roll Accent", unit, 0.85f, kPercent, [](Settings& s, float v) { s.roll.accentVelocity = v; }),
        integer(kRollAccentEvery, "Roll Accent Every", 1, 16, 4, kInteger, [](Settings& s, float v) { s.roll.accentEvery = static_cast<int>(v); }),

        number(kBodyVelocity, "Body Velocity", unit, 1.0f, kPercent, [](Settings& s, float v) { s.layers[0].velocityDepth = v; }),
        number(kWireVelocity, "Wire Velocity", unit, 1.0f, kPercent, [](Settings& s, float v) { s.layers[1].velocityDepth = v; }),
        number(kClickVelocity, "Transient Velocity", unit, 1.0f, kPercent, [](Settings& s, float v) { s.layers[2].velocityDepth = v; }),
        number(kBodyPressure, "Body Pressure", unit, 0.0f, kPercent, [](Settings& s, float v) { s.layers[0].pressureDepth = v; }),
        number(kWirePressure, "Wire Pressure", unit, 0.0f, kPercent, [](Settings& s, float v) { s.layers[1].pressureDepth = v; }),
        number(kClickPressure, "Transient Pressure", unit, 0.0f, kPercent, [](Settings& s, float v) { s.layers[2].pressureDepth = v; }),

        toggle(kClockSync, "Host Sync", true, nullptr, kSinceV3),
        number(kTempoBpm, "Tempo", { 40.0f, 240.0f }, 128.0f, kBpm, nullptr, kSinceV3),
        choice(kTimeSignature, "Time Signature", { "4/4", "3/4", "2/4", "5/4", "6/4", "6/8", "7/8", "9/8", "12/8" }, nullptr, 0, kSinceV3),

        toggle(kReverseEnabled, "Reverse MIDI", false, [](Settings& s, float v) { s.effects.reverseEnabled = v > 0.5f; }, kSinceV3),
        choice(kReverseMode, "Reverse Sync Mode", { "Off", "Beat End (Sync)", "Beat 4 Auto", "1/2 Beat", "1/4 Beat" }, [](Settings& s, float v) { s.effects.reverseMode = static_cast<ReverseSyncMode>(v); }),
        number(kReverseMix, "Reverse Mix", unit, 1.0f, kPercent, [](Settings& s, float v) { s.effects.reverseMix = v; }),
        choice(kDistType, "Distortion Type", { "Tape", "Tube", "Hard Clip", "Wavefold" }, [](Settings& s, float v) { s.effects.drive.type = static_cast<DistortionType>(v); }),
        number(kDistDrive, "Distortion Drive", unit, 0.0f, kPercent, [](Settings& s, float v) { s.effects.drive.drive = v; }),
        number(kDistTone, "Distortion Tone", { -1.0f, 1.0f, 0.01f }, 0.0f, kBipolar, [](Settings& s, float v) { s.effects.drive.tone = v; }),
        number(kDistMix, "Distortion Mix", unit, 0.0f, kPercent, [](Settings& s, float v) { s.effects.drive.mix = v; }),
        number(kCompThresh, "Comp Threshold", { -40.0f, 0.0f, 0.5f }, -14.0f, kDb, [](Settings& s, float v) { s.effects.compressor.thresholdDb = v; }),
        number(kCompRatio, "Comp Ratio", { 1.0f, 20.0f, 0.1f }, 4.0f, kRatio, [](Settings& s, float v) { s.effects.compressor.ratio = v; }),
        number(kCompAttack, "Comp Attack", { 0.1f, 50.0f, 0.1f, 0.35f }, 5.0f, kMs, [](Settings& s, float v) { s.effects.compressor.attackMs = v; }),
        number(kCompRelease, "Comp Release", { 10.0f, 500.0f, 1.0f, 0.35f }, 80.0f, kMs, [](Settings& s, float v) { s.effects.compressor.releaseMs = v; }),
        number(kCompMakeup, "Comp Makeup", { 0.0f, 24.0f, 0.5f }, 0.0f, kDb, [](Settings& s, float v) { s.effects.compressor.makeupDb = v; }),
        number(kCompMix, "Comp Mix", unit, 0.0f, kPercent, [](Settings& s, float v) { s.effects.compressor.mix = v; }),
        number(kEchoMix, "Echo Mix", unit, 0.0f, kPercent, [](Settings& s, float v) { s.effects.echoMix = v; }),
        number(kReverbSize, "Reverb Size", { 0.1f, 1.0f, 0.01f }, 0.65f, kPercent, [](Settings& s, float v) { s.effects.reverb.size = v; }),
        number(kReverbDecay, "Reverb Decay", { 50.0f, 2500.0f, 10.0f, 0.35f }, 680.0f, kMs, [](Settings& s, float v) { s.effects.reverb.decayMs = v; }),
        number(kReverbDamp, "Reverb Damp", unit, 0.4f, kPercent, [](Settings& s, float v) { s.effects.reverb.damp = v; }),
        number(kReverbGate, "Reverb Gate", { 0.0f, 1400.0f, 5.0f }, 0.0f, kMs, [](Settings& s, float v) { s.effects.reverb.gateMs = v; }, kSinceV3),
        number(kReverbMix, "Reverb Mix", unit, 0.0f, kPercent, [](Settings& s, float v) { s.effects.reverb.mix = v; }),

        number(kStereoWidth, "Stereo Width", twice, 1.0f, kPercent, [](Settings& s, float v) { s.effects.stereoWidth = v; }),
        note(kEqLowFreq, "Low EQ Freq", suite::eq::kLowMinMidi, suite::eq::kLowMaxMidi, 40, [](Settings& s, float v) { s.effects.eq.lowHz = v; }),
        number(kEqLowDb, "Low EQ Gain", eqGain, 0.0f, kDb, [](Settings& s, float v) { s.effects.eq.lowDb = v; }),
        note(kEqMidFreq, "Mid EQ Freq", suite::eq::kMidMinMidi, suite::eq::kMidMaxMidi, 81, [](Settings& s, float v) { s.effects.eq.midHz = v; }),
        number(kEqMidDb, "Mid EQ Gain", eqGain, 0.0f, kDb, [](Settings& s, float v) { s.effects.eq.midDb = v; }),
        note(kEqHighFreq, "High EQ Freq", suite::eq::kHighMinMidi, suite::eq::kHighMaxMidi, 117, [](Settings& s, float v) { s.effects.eq.highHz = v; }),
        number(kEqHighDb, "High EQ Gain", eqGain, 0.0f, kDb, [](Settings& s, float v) { s.effects.eq.highDb = v; }),
        number(kOutput, "Output", { -24.0f, 12.0f }, 0.0f, kDb, [](Settings& s, float v) { s.effects.outputGain = dsp::dbToGain(v); }, kSinceV3),
        toggle(kLimiterEnabled, "Limiter", true, [](Settings& s, float v) { s.effects.limiterEnabled = v > 0.5f; }),
        number(kCeiling, "Ceiling", { -18.0f, 0.0f }, -0.3f, kDb, [](Settings& s, float v) { s.effects.ceiling = dsp::dbToGain(v); }, kSinceV3),
        number(kMidiVolume, "MIDI Volume", { 0.0f, 1.0f }, 1.0f, kPercent, [](Settings& s, float v) { s.midiVolume = v; }, kSinceV3),
        number(kMidiExpression, "MIDI Expression", { 0.0f, 1.0f }, 1.0f, kPercent, [](Settings& s, float v) { s.midiExpression = v; }, kSinceV3),
        number(kMidiBrightness, "MIDI Brightness", { 0.0f, 1.0f }, 1.0f, kPercent, [](Settings& s, float v) { s.midiBrightness = v; }, kSinceV3),
    };
    return all;
}

} // namespace

juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout() {
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    std::ranges::for_each(definitions(), [&layout](const Definition& definition) { layout.add(definition.make()); });
    return layout;
}

const std::vector<Binding>& engineBindings() {
    static const std::vector<Binding> bindings = [] {
        std::vector<Binding> result;
        std::ranges::for_each(definitions(), [&result](const Definition& definition) {
            if (definition.apply != nullptr) result.push_back({ definition.id, definition.apply });
        });
        return result;
    }();
    return bindings;
}

double beatsPerBarForSignature(int index) noexcept {
    const auto [beats, unit] = kTimeSignatures[static_cast<size_t>(std::clamp(index, 0, static_cast<int>(kTimeSignatures.size()) - 1))];
    return 4.0 * beats / unit;
}

juce::String noteName(int midiNote) { return juce::MidiMessage::getMidiNoteName(midiNote, true, true, suite::eq::kMiddleCOctave); }

juce::String formatHz(float hz) {
    if (std::round(hz) >= 1000.0f) return juce::String(hz / 1000.0f, 2) + " kHz";
    return juce::String(juce::roundToInt(hz)) + " Hz";
}

} // namespace opensmacker::params

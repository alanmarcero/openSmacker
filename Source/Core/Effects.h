#pragma once

#include "SmackVoice.h"

#include <array>
#include <span>
#include <utility>
#include <vector>

namespace opensmacker::core {

// A level, mix or amount below this is off.
inline constexpr float kSilentLevel = 0.001f;
inline constexpr float kHighPassOffHz = 20.5f;
inline constexpr float kLowPassOffHz = 19900.0f;

enum class ReverseSyncMode { off = 0, beatEnd, beat4Auto, halfBeat, quarterBeat };

// Beat 4 Auto reverses only the hits on the last beat of a bar.
[[nodiscard]] bool shouldReverse(ReverseSyncMode mode, double ppq, double beatsPerBar) noexcept;
[[nodiscard]] double reverseTargetPpq(ReverseSyncMode mode, double ppq, double beatsPerBar) noexcept;
[[nodiscard]] int samplesUntilPpq(double ppq, double targetPpq, double bpm, double sampleRate) noexcept;

enum class DistortionType { tape = 0, tube, hardClip, wavefold };

struct DriveSettings {
    DistortionType type = DistortionType::tape;
    float drive = 0.0f;
    float tone = 0.0f;
    float mix = 0.0f;

    bool operator==(const DriveSettings&) const noexcept = default;
};

struct DriveVoicing {
    DriveVoicing(const DriveSettings& settings, double sampleRate) noexcept;

    DistortionType type;
    bool isOn;
    double gain;
    double makeup;
    double darken;
    double brighten;
    double smoothing;
    float offsetTracking;
};

// One channel. Dry and wet mix at the 4x rate, so they stay in phase.
class DriveStage {
public:
    [[nodiscard]] float process(float input, const DriveVoicing& voicing, float mix) noexcept;

private:
    dsp::Oversampler4x up_;
    dsp::Oversampler4x down_;
    DistortionType type_ = DistortionType::tape;
    double lastInput_ = 0.0;
    double lastArea_ = 0.0;
    double toneState_ = 0.0;
    float offset_ = 0.0f;
    bool isRunning_ = false;
};

// Widens only above 250 Hz, so that the low end stays centred.
class StereoWidth {
public:
    void prepare(double sampleRate) noexcept;
    void reset() noexcept { lowSide_ = 0.0f; }
    void process(float& left, float& right, float width) noexcept;

private:
    float coefficient_ = 0.0f;
    float lowSide_ = 0.0f;
};

struct CompressorSettings {
    float thresholdDb = -14.0f;
    float ratio = 4.0f;
    float attackMs = 5.0f;
    float releaseMs = 80.0f;
    float makeupDb = 0.0f;
    float mix = 0.0f;

    bool operator==(const CompressorSettings&) const noexcept = default;
};

class StereoCompressor {
public:
    void prepare(double sampleRate) noexcept;
    void reset() noexcept;
    void process(float& left, float& right, const CompressorSettings& settings) noexcept;

private:
    double sampleRate_ = 48000.0;
    float envelopeDb_ = -120.0f;
};

// Each repeat swaps sides.
class TempoEcho {
public:
    static constexpr double kBeats = 0.375;
    static constexpr double kSlowestBpm = 20.0;

    void prepare(double sampleRate);
    void reset() noexcept;
    void process(float& left, float& right, double bpm, float mix) noexcept;

private:
    double sampleRate_ = 48000.0;
    std::vector<float> left_;
    std::vector<float> right_;
    size_t writeIndex_ = 0;
    double delay_ = 0.0;
};

struct ReverbSettings {
    float size = 0.65f;
    float decayMs = 680.0f;
    float damp = 0.4f;
    // Zero leaves the gate open.
    float gateMs = 0.0f;
    float mix = 0.0f;

    bool operator==(const ReverbSettings&) const noexcept = default;
};

// A feedback delay network.
class GatedReverb {
public:
    static constexpr float kGateReleaseMs = 14.0f;

    void prepare(double sampleRate);
    void reset() noexcept;
    // The gate counts from the strike, which is still ahead in a swell or a flam.
    void openGate(int samplesUntilStrike) noexcept { sinceHit_ = -samplesUntilStrike; }
    void process(float& left, float& right, const ReverbSettings& settings) noexcept;

private:
    static constexpr size_t kNumLines = 8;

    struct Diffuser {
        std::vector<float> buffer;
        size_t index = 0;
        float feedback = 0.0f;
        [[nodiscard]] float process(float input) noexcept;
    };

    struct Line {
        std::vector<float> delay;
        std::vector<float> smear;
        size_t delayIndex = 0;
        size_t smearIndex = 0;
        double lfoPhase = 0.0;
        double length = 0.0;
        float lowState = 0.0f;
        float highState = 0.0f;
        float lowGain = 0.0f;
        float midGain = 0.0f;
        float highGain = 0.0f;
    };

    void design(const ReverbSettings& settings) noexcept;

    double sampleRate_ = 48000.0;
    std::array<std::array<Diffuser, 3>, 2> diffusers_{};
    std::array<Line, kNumLines> lines_{};
    std::array<float, 2> rumble_{};
    float rumbleCoefficient_ = 0.0f;
    float lowCoefficient_ = 0.0f;
    float highCoefficient_ = 0.0f;
    ReverbSettings designed_{ .size = -1.0f };
    int64_t sinceHit_ = 0;
    bool isSilent_ = true;
};

struct ThreeBandEqSettings {
    float lowHz = 80.0f;
    float lowDb = 0.0f;
    float midHz = 1000.0f;
    float midDb = 0.0f;
    float highHz = 7500.0f;
    float highDb = 0.0f;

    bool operator==(const ThreeBandEqSettings&) const noexcept = default;
};

class ThreeBandEq {
public:
    void prepare(double sampleRate) noexcept;
    void reset() noexcept;
    void process(float& left, float& right, const ThreeBandEqSettings& settings) noexcept;

private:
    enum class BandType { lowShelf, bell, highShelf };

    struct Band {
        BandType type = BandType::bell;
        std::array<double, 5> weights{ 1.0, 0.0, 0.0, 0.0, 0.0 };
        std::array<std::array<double, 2>, 2> state{};
        float logHz = 0.0f;
        float db = 0.0f;
        bool isPrimed = false;
    };

    double sampleRate_ = 48000.0;
    float glide_ = 1.0f;
    std::array<Band, 3> bands_{ Band{ .type = BandType::lowShelf }, Band{ .type = BandType::bell }, Band{ .type = BandType::highShelf } };
};

class PeakLimiter {
public:
    static constexpr int kLatency = 64;

    void prepare(double sampleRate) noexcept;
    void reset() noexcept;
    // Without lookahead there is no delay, but the gain drops at once and peaks between two samples pass.
    void process(std::span<float> left, std::span<float> right, float ceiling, bool hasLookahead) noexcept;

private:
    static constexpr size_t kTaps = 12;
    static constexpr size_t kPhases = 4;
    static constexpr size_t kDetectorDelay = 5;
    static constexpr size_t kWindow = static_cast<size_t>(kLatency) - kDetectorDelay + 1;

    std::array<std::array<float, kTaps>, kPhases> interpolation_{};
    std::array<std::array<float, static_cast<size_t>(kLatency) + 1>, 2> history_{};
    std::array<float, kWindow> requiredGain_{};
    std::array<float, kWindow> easedGain_{};
    double easedSum_ = 0.0;
    size_t historyIndex_ = 0;
    size_t windowIndex_ = 0;
    float fastGain_ = 1.0f;
    float slowGain_ = 1.0f;
    float fastRelease_ = 0.0f;
    float slowAttack_ = 0.0f;
    float slowRelease_ = 0.0f;
};

struct EffectSettings {
    DriveSettings drive;
    float stereoWidth = 1.0f;
    CompressorSettings compressor;
    float echoMix = 0.0f;
    ReverbSettings reverb;
    ThreeBandEqSettings eq;
    float outputGain = 1.0f;
    bool limiterEnabled = true;
    float ceiling = 0.966f;
    ReverseSyncMode reverseMode = ReverseSyncMode::off;
    float reverseMix = 1.0f;
    bool reverseEnabled = false;

    bool operator==(const EffectSettings&) const noexcept = default;
};

struct RackControls {
    double bpm = 120.0;
    float gain = 1.0f;
    float brightnessHz = 20000.0f;
};

// Everything between the layer buses and the limiter.
class EffectsRack {
public:
    void prepare(double sampleRate);
    void reset() noexcept;
    void openGate(int samplesUntilStrike) noexcept { reverb_.openGate(samplesUntilStrike); }
    void process(const StemPointers& stems, std::span<float> left, std::span<float> right, const EffectSettings& settings,
                 const RackControls& controls) noexcept;

private:
    enum Control : size_t { driveMix, width, echoMix, reverbMix, gain, brightness, numControls };

    double sampleRate_ = 48000.0;
    // The last two are for the wires, so that they do not smear the body.
    std::array<DriveStage, 4> drives_{};
    StereoWidth width_;
    StereoCompressor compressor_;
    TempoEcho echo_;
    GatedReverb reverb_;
    ThreeBandEq eq_;
    std::array<dsp::Svf, 2> brightnessFilters_{};
    std::array<dsp::Glide, numControls> glides_{};
    bool isPrimed_ = false;
};

} // namespace opensmacker::core

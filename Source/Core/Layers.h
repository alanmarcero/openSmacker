#pragma once

#include "SmackDsp.h"

#include <array>
#include <cstdint>
#include <utility>
#include <vector>

namespace opensmacker::core {

enum class VoiceMode { snare = 0, tom, bell, rim };
enum class WireType { snareWires = 0, whiteSizzle, velvetAir, metallicRing };
enum class StrikeType { stick = 0, mallet, rimshot, laser };

struct VoiceSettings {
    VoiceMode mode = VoiceMode::snare;
    float sweepOctaves = 0.6f;
    float sweepMs = 40.0f;
    float sweepShape = 0.55f;
    float snapOctaves = 0.8f;
    float snapMs = 2.0f;

    float ring = 3.5f;
    float bodyDecayMs = 180.0f;
    float bodyShape = 0.3f;

    WireType wireType = WireType::snareWires;
    float wireAttackMs = 0.0f;
    float wireHoldMs = 2.0f;
    float wireDecayMs = 210.0f;
    float wireShape = 0.3f;
    float wireTension = 0.55f;
    float wireWidth = 1.0f;

    StrikeType strikeType = StrikeType::stick;
    float strikeHz = 3800.0f;
    float strikeMs = 6.0f;
    float punch = 0.0f;

    float ampAttackMs = 0.0f;
    float ampDecayMs = 100.0f;
    float ampSustain = 0.8f;
    float ampReleaseMs = 300.0f;

    bool operator==(const VoiceSettings&) const noexcept = default;
};

struct HitClock {
    double sampleRate = 48000.0;
    // Since the strike. It counts down while a hit plays backwards.
    float ms = 0.0f;
    double direction = 1.0;
};

inline constexpr size_t kNumModes = 5;

// What stays the same for a whole block.
struct BodyVoicing {
    BodyVoicing(const VoiceSettings& settings, float velocity, bool sustained) noexcept;

    std::array<double, kNumModes> ratios{};
    std::array<float, kNumModes> gains{};
    std::array<float, kNumModes> decayRates{};
    dsp::FallCurve curve;
    bool overtonesDive = true;
    bool isSustained = false;
};

// A fundamental and its overtones, each with its own decay.
class BodyBank {
public:
    void start() noexcept { phases_.fill(0.0); }
    // The overtones of a rim follow noteHz, because the hoop does not bend with the head.
    [[nodiscard]] float next(const BodyVoicing& voicing, double headHz, double noteHz, const HitClock& clock) noexcept;
    [[nodiscard]] float headMotion() const noexcept { return headMotion_; }

private:
    std::array<double, kNumModes> phases_{};
    float headMotion_ = 0.0f;
};

inline constexpr size_t kWireLinesPerSide = 3;
inline constexpr size_t kNumMetalPartials = 6;

struct WireVoicing {
    WireVoicing(const VoiceSettings& settings, double sampleRate) noexcept;

    WireType type;
    float tension;
    float width;
    float feedback;
    float resonanceGain;
    float rattle;
    // At a high sample rate less of the noise is audible, so its level rises.
    float rateGain;
    float smoothing;
    double airDensityHz;
    float airGain;
    std::array<size_t, kWireLinesPerSide * 2> lineDelays{};
    std::array<double, kNumMetalPartials> metalRatios{};
};

class WireSource {
public:
    void prepare(double sampleRate);
    void start(uint32_t seed) noexcept;
    [[nodiscard]] std::pair<float, float> next(const WireVoicing& voicing, float headMotion, double noteHz, const HitClock& clock) noexcept;

private:
    std::array<dsp::Noise, 2> noise_{};
    // Equal lengths, so that they share one write index.
    std::array<std::vector<float>, kWireLinesPerSide * 2> lines_{};
    std::array<double, kNumMetalPartials * 2> phases_{};
    std::array<float, 2> tone_{};
    std::array<dsp::Svf, 2> bandLimit_{};
    size_t writeIndex_ = 0;
};

struct StrikeVoicing {
    StrikeVoicing(const VoiceSettings& settings, double sampleRate) noexcept;

    StrikeType type;
    float hz;
    float lengthMs;
    dsp::FallCurve curve;
    dsp::SvfCoeffs noiseBand;
};

// The transient at the start of a hit.
class StrikeSource {
public:
    void start(uint32_t seed) noexcept;
    [[nodiscard]] float next(const StrikeVoicing& voicing, const HitClock& clock) noexcept;

private:
    dsp::Noise noise_;
    dsp::Svf noiseBand_;
    std::array<double, 3> phases_{};
};

// The ADSR of Hold mode.
class AmpEnvelope {
public:
    void start() noexcept;
    void release() noexcept;
    [[nodiscard]] float next(const VoiceSettings& settings, double sampleRate) noexcept;
    [[nodiscard]] bool isFinished() const noexcept { return stage_ == Stage::release && level_ <= 0.0f; }

private:
    enum class Stage { attack, decay, release };

    Stage stage_ = Stage::attack;
    float level_ = 0.0f;
    float releaseFrom_ = 0.0f;
};

} // namespace opensmacker::core

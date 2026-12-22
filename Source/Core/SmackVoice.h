#pragma once

#include "Layers.h"

#include <array>
#include <cstdint>
#include <vector>

namespace opensmacker::core {

// In this order: body, wires, strike.
inline constexpr size_t kNumLayers = 3;
inline constexpr size_t kNumStems = kNumLayers * 2;

// Left and right of each layer.
using StemPointers = std::array<float*, kNumStems>;

// The layers of one hit at unit level.
struct FrozenHit {
    std::array<std::vector<float>, kNumStems> stems;
    double sampleRate = 48000.0;
};

struct Hit {
    double noteHz = 220.0;
    float velocity = 1.0f;
    std::array<float, kNumLayers> gain{ 1.0f, 1.0f, 1.0f };
    float pan = 0.0f;
    // The time constant of the fade of a grace stroke. Zero for other hits.
    float graceMs = 0.0f;
    int delaySamples = 0;
    // Above zero, the hit plays backwards and lands after this many samples.
    int reverseSamples = 0;
    uint32_t seed = 1u;
    bool held = false;
    bool frozen = false;
};

struct Performance {
    double bendRatio = 1.0;
    std::array<float, kNumLayers> gain{ 1.0f, 1.0f, 1.0f };
    const FrozenHit* frozen = nullptr;
};

// Every envelope is a function of the time since the strike, so a hit can play backwards without a stored copy.
class SmackVoice {
public:
    static constexpr float kChokeMs = 3.0f;

    void prepare(double sampleRate);
    void reset() noexcept;
    void start(const VoiceSettings& settings, const Hit& hit) noexcept;
    void release() noexcept;
    void choke() noexcept;
    void retimeReverse(int samplesUntilStrike) noexcept;
    // Adds to the stems.
    void render(const VoiceSettings& settings, const Performance& performance, const StemPointers& stems, int count) noexcept;

    [[nodiscard]] bool isActive() const noexcept { return active_; }
    [[nodiscard]] bool isReversing() const noexcept { return active_ && hit_.reverseSamples > 0; }
    [[nodiscard]] int samplesUntilStrike() const noexcept;
    [[nodiscard]] double remainingSeconds(const VoiceSettings& settings) const noexcept;
    // Until every one-shot layer is silent.
    [[nodiscard]] static float lengthMs(const VoiceSettings& settings) noexcept;

private:
    double sampleRate_ = 48000.0;
    Hit hit_{};
    BodyBank body_;
    WireSource wires_;
    StrikeSource strike_;
    AmpEnvelope amp_;
    int64_t age_ = 0;
    float fade_ = 1.0f;
    bool active_ = false;
    bool choking_ = false;
};

// One whole one-shot hit, for Freeze.
[[nodiscard]] FrozenHit renderStems(const VoiceSettings& settings, const Hit& hit, double sampleRate);

} // namespace opensmacker::core

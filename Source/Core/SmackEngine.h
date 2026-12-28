#pragma once

#include "Effects.h"
#include "HitPool.h"

#include <bitset>
#include <limits>
#include <optional>
#include <span>
#include <variant>
#include <vector>

namespace opensmacker::core {

// The key that plays Root's pitch, and that Tracking counts from. It is C3 in hosts that call middle C "C3".
inline constexpr int kBaseKey = 60;

struct NoteOn {
    int sample = 0;
    int note = kBaseKey;
    float velocity = 1.0f;
    int channel = 1;
    // Plays the base key once, even in Hold mode.
    bool isAudition = false;

    bool operator==(const NoteOn&) const noexcept = default;
};

struct NoteOff {
    int sample = 0;
    int note = kBaseKey;
    int channel = 1;
};

struct ControlChange {
    int sample = 0;
    int controller = 0;
    int value = 0;
};

struct Pressure {
    int sample = 0;
    // Empty for channel pressure.
    std::optional<int> note;
    int channel = 1;
    float amount = 0.0f;
};

struct PitchBend {
    int sample = 0;
    float semitones = 0.0f;
};

using InputEvent = std::variant<NoteOn, NoteOff, ControlChange, Pressure, PitchBend>;

struct Transport {
    double bpm = 120.0;
    // Without a host position the engine counts beats itself.
    std::optional<double> ppq;
    double beatsPerBar = 4.0;
    bool isPlaying = false;

    bool operator==(const Transport&) const noexcept = default;
};

struct LayerSettings {
    float level = 0.8f;
    float highPassHz = 20.0f;
    float lowPassHz = 20000.0f;
    float velocityDepth = 1.0f;
    float pressureDepth = 0.0f;

    bool operator==(const LayerSettings&) const noexcept = default;
};

struct RollSettings {
    bool isEnabled = false;
    double stepBeats = 0.25;
    float probability = 1.0f;
    float velocity = 0.35f;
    float accentVelocity = 0.85f;
    int accentEvery = 4;

    bool operator==(const RollSettings&) const noexcept = default;
};

struct EngineSettings {
    VoiceSettings voice;
    // The pitch of the base key, as a MIDI note.
    int rootNote = 57;
    float keyTracking = 1.0f;
    float masterTuneCents = 0.0f;
    std::array<LayerSettings, kNumLayers> layers{};
    FlamSettings flam;
    RollSettings roll;
    EffectSettings effects;
    bool holdNotes = false;
    bool monoMode = false;
    bool zeroLatency = false;
    float midiVolume = 1.0f;
    float midiExpression = 1.0f;
    float midiBrightness = 1.0f;
    std::bitset<128> assignedControllers;
    // The caller keeps it alive for the whole block.
    const FrozenHit* frozen = nullptr;

    bool operator==(const EngineSettings&) const noexcept = default;
};

// Applies an assigned controller at the sample where it arrives.
struct ControllerHook {
    void* context = nullptr;
    void (*apply)(void* context, int controller, int value, EngineSettings& settings) noexcept = nullptr;
};

struct OutputBuffers {
    std::span<float> left;
    std::span<float> right;
    // Null for a layer output that the host does not use.
    StemPointers layers{};
};

[[nodiscard]] double trackedFrequencyHz(int note, const EngineSettings& settings) noexcept;

class LayerBus {
public:
    void prepare(double sampleRate) noexcept;
    // The next block starts at its settings without a glide.
    void reset() noexcept;
    void process(std::span<float> left, std::span<float> right, const LayerSettings& settings) noexcept;

private:
    double sampleRate_ = 48000.0;
    dsp::Glide level_;
    std::array<dsp::Svf, 2> highPass_{};
    std::array<dsp::Svf, 2> lowPass_{};
    float highPassHz_ = 0.0f;
    float lowPassHz_ = 0.0f;
    bool isPrimed_ = false;
};

class SmackEngine {
public:
    static constexpr int kLatencySamples = PeakLimiter::kLatency;

    void prepare(double sampleRate);
    void panic() noexcept;
    void process(const EngineSettings& settings, const Transport& transport, std::span<const InputEvent> events,
                 const OutputBuffers& output, const ControllerHook& hook = {}) noexcept;

    [[nodiscard]] bool isReversing() const noexcept { return pool_.isReversing(); }
    [[nodiscard]] double remainingTailSeconds() const noexcept;
    [[nodiscard]] double beatPosition() const noexcept { return beat_; }

private:
    static constexpr int kChunk = 64;

    // The last values of the controllers with a fixed role.
    struct Controllers {
        float volume = 1.0f;
        float expression = 1.0f;
        float brightness = 1.0f;
        float bendSemitones = 0.0f;
        bool isReverseCued = false;
    };

    void handle(const InputEvent& event, const ControllerHook& hook) noexcept;
    void renderUntil(int end, const OutputBuffers& output) noexcept;
    void renderChunk(int count, const OutputBuffers& output) noexcept;
    void resetEffects() noexcept;

    double sampleRate_ = 48000.0;
    EngineSettings live_{};
    HitPool pool_;
    std::array<LayerBus, kNumLayers> buses_{};
    std::array<std::array<float, kChunk>, kNumStems> stems_{};
    std::array<std::array<float, kLatencySamples>, kNumStems> layerDelays_{};
    EffectsRack rack_;
    PeakLimiter limiter_;
    double beat_ = 0.0;
    double bpm_ = 120.0;
    double beatsPerBar_ = 4.0;
    double lastRollPpq_ = std::numeric_limits<double>::lowest();
    int64_t effectTailSamples_ = 0;
    uint32_t hitCount_ = 0;
    int position_ = 0;
    size_t delayIndex_ = 0;
    Controllers controllers_;
    bool isPlaying_ = false;
    bool isIdle_ = true;
};

inline constexpr double kLongestHitSeconds = 8.0;

// Left and right, until the tail is silent. In Hold mode the key stays down for the attack and the decay.
[[nodiscard]] std::array<std::vector<float>, 2> renderHit(EngineSettings settings, const Transport& transport, const NoteOn& strike, double sampleRate);

} // namespace opensmacker::core

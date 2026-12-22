#include "Layers.h"

#include <bit>
#include <numeric>

namespace opensmacker::core {
namespace {

struct BodyTable {
    std::array<double, kNumModes> ratios;
    std::array<float, kNumModes> gains;
    // Shares of the body decay, at the default Ring.
    std::array<float, kNumModes> decays;
    float level;
    bool overtonesDive;
};

constexpr std::array<BodyTable, 4> kBodies{ {
    { { 1.0, 1.62, 2.42, 3.14, 4.21 }, { 1.0f, 0.42f, 0.20f, 0.10f, 0.05f }, { 1.0f, 0.60f, 0.42f, 0.30f, 0.20f }, 0.72f, true },
    { { 1.0, 1.51, 2.02, 2.74, 3.60 }, { 1.0f, 0.26f, 0.20f, 0.09f, 0.04f }, { 1.0f, 0.62f, 0.48f, 0.34f, 0.22f }, 0.80f, true },
    { { 1.0, 2.00, 2.71, 4.09, 5.43 }, { 1.0f, 0.55f, 0.38f, 0.20f, 0.10f }, { 1.0f, 0.82f, 0.64f, 0.44f, 0.28f }, 0.58f, true },
    { { 1.0, 1.86, 2.85, 4.18, 5.90 }, { 0.8f, 0.62f, 0.46f, 0.30f, 0.16f }, { 1.0f, 0.62f, 0.44f, 0.30f, 0.20f }, 0.50f, false },
} };

constexpr float kDefaultRing = 3.5f;
constexpr float kBodyOnsetMs = 0.15f;
constexpr float kVelvetRms = 0.38f;
// In samples at kReferenceRate: three for the left side, then three for the right.
constexpr std::array<double, kWireLinesPerSide * 2> kWireLines{ 37.0, 71.0, 127.0, 41.0, 79.0, 139.0 };
constexpr float kLongestLineScale = 1.32f;
constexpr double kWireToneHz = 7000.0;
constexpr std::array<double, kNumMetalPartials> kMetalRatios{ 1.414, 2.236, 3.146, 4.243, 4.732, 6.083 };
constexpr std::array<double, 3> kRimRatios{ 0.474, 1.105, 2.29 };
constexpr std::array<float, 3> kRimGains{ 0.58f, 0.52f, 0.44f };
constexpr std::array<float, 3> kRimDecays{ 0.35f, 0.25f, 0.18f };
// Shares of the sample rate.
constexpr double kFadeEnd = 0.47;
constexpr double kFadeWidth = 0.07;

// The sine fades out below Nyquist, so that a dive or a high note cannot alias.
[[nodiscard]] float oscillate(double& phase, double cycles) noexcept {
    phase += cycles;
    phase -= std::floor(phase);
    const double fade = std::clamp((kFadeEnd - std::abs(cycles)) / kFadeWidth, 0.0, 1.0);
    return static_cast<float>(fade * std::sin(dsp::kTwoPi * phase));
}

} // namespace

BodyVoicing::BodyVoicing(const VoiceSettings& settings, float velocity, bool sustained) noexcept
    : curve(settings.bodyShape), isSustained(sustained) {
    const auto& table = kBodies[static_cast<size_t>(settings.mode)];
    const float ringScale = std::pow(std::max(0.1f, settings.ring) / kDefaultRing, 0.6f);
    const float overtoneLevel = std::lerp(0.5f, 1.0f, std::clamp(velocity, 0.0f, 1.0f));
    ratios = table.ratios;
    overtonesDive = table.overtonesDive;
    std::ranges::for_each(std::views::iota(size_t{ 0 }, kNumModes), [&](size_t mode) {
        const bool isOvertone = mode > 0;
        const float decayShare = std::min(1.0f, table.decays[mode] * (isOvertone ? ringScale : 1.0f));
        gains[mode] = table.gains[mode] * table.level * (isOvertone ? overtoneLevel : 1.0f);
        decayRates[mode] = 1.0f / std::max(1.0f, settings.bodyDecayMs * decayShare);
    });
}

float BodyBank::next(const BodyVoicing& voicing, double headHz, double noteHz, const HitClock& clock) noexcept {
    const float onset = std::clamp(clock.ms / kBodyOnsetMs, 0.0f, 1.0f);
    float sum = 0.0f;
    std::ranges::for_each(std::views::iota(size_t{ 0 }, kNumModes), [&](size_t mode) {
        const bool dives = mode == 0 || voicing.overtonesDive;
        const double hz = (dives ? headHz : noteHz) * voicing.ratios[mode];
        const float wave = oscillate(phases_[mode], clock.direction * hz / clock.sampleRate);
        const float ringing = voicing.curve.at(voicing.isSustained ? 0.0f : clock.ms * voicing.decayRates[mode]);
        const float partial = wave * ringing * voicing.gains[mode];
        if (mode == 0) headMotion_ = partial;
        sum += partial;
    });
    return sum * onset;
}

WireVoicing::WireVoicing(const VoiceSettings& settings, double sampleRate) noexcept
    : type(settings.wireType),
      tension(std::clamp(settings.wireTension, 0.0f, 1.0f)),
      width(settings.wireWidth),
      feedback(0.38f + 0.42f * tension),
      resonanceGain(0.30f * std::sqrt(1.0f - feedback * feedback)),
      rattle(0.85f * (1.0f - tension)),
      rateGain(static_cast<float>(std::sqrt(sampleRate / dsp::kReferenceRate))),
      smoothing(dsp::lowPassCoefficient(kWireToneHz, sampleRate)),
      airDensityHz(std::lerp(2500.0, 9000.0, static_cast<double>(tension))),
      airGain(kVelvetRms * std::sqrt(static_cast<float>(sampleRate / airDensityHz) * (2.0f - smoothing) / smoothing)) {
    const double lengthScale = static_cast<double>(kLongestLineScale - 0.56f * tension) * sampleRate / dsp::kReferenceRate;
    std::ranges::transform(kWireLines, lineDelays.begin(), [lengthScale](double length) {
        return static_cast<size_t>(std::max(1L, std::lround(length * lengthScale)));
    });
    const double stretch = 0.85 + 0.3 * static_cast<double>(tension);
    std::ranges::transform(kMetalRatios, metalRatios.begin(), [stretch](double ratio) { return std::pow(ratio, stretch); });
}

void WireSource::prepare(double sampleRate) {
    const double longest = *std::ranges::max_element(kWireLines) * kLongestLineScale * sampleRate / dsp::kReferenceRate;
    // A power of two, so that a mask can wrap the index.
    const size_t length = std::bit_ceil(static_cast<size_t>(std::ceil(longest)) + 1);
    std::ranges::for_each(lines_, [length](std::vector<float>& line) { line.assign(length, 0.0f); });
    const auto bandLimit = dsp::svfCoeffs(dsp::FilterShape::lowPass, 20000.0, 0.707, sampleRate);
    bandLimit_.fill({ bandLimit });
}

void WireSource::start(uint32_t seed) noexcept {
    noise_ = { dsp::Noise(seed), dsp::Noise(seed * 0x9E3779B1u + 0x7F4A7C15u) };
    std::ranges::for_each(lines_, [](std::vector<float>& line) { std::ranges::fill(line, 0.0f); });
    std::ranges::for_each(bandLimit_, [](dsp::Svf& filter) { filter.reset(); });
    phases_.fill(0.0);
    tone_.fill(0.0f);
    writeIndex_ = 0;
}

std::pair<float, float> WireSource::next(const WireVoicing& voicing, float headMotion, double noteHz, const HitClock& clock) noexcept {
    const size_t lineMask = lines_.front().size() - 1;
    std::array<float, 2> sides{};

    std::ranges::for_each(std::views::iota(size_t{ 0 }, sides.size()), [&](size_t side) {
        switch (voicing.type) {
            case WireType::snareWires: {
                const float white = noise_[side].next() * voicing.rateGain;
                const auto sideLines = std::views::iota(side * kWireLinesPerSide, (side + 1) * kWireLinesPerSide);
                const float resonance = std::accumulate(sideLines.begin(), sideLines.end(), 0.0f, [&](float sum, size_t index) {
                    auto& line = lines_[index];
                    line[writeIndex_] = white + voicing.feedback * line[(writeIndex_ - voicing.lineDelays[index]) & lineMask];
                    return sum + line[writeIndex_];
                });
                // Loose wires bounce off the head, so they get louder while it swings.
                const float bounce = 1.0f - voicing.rattle + voicing.rattle * std::min(1.0f, 1.6f * std::abs(headMotion));
                sides[side] = 0.72f * (0.42f * white + voicing.resonanceGain * resonance) * bounce;
                return;
            }
            case WireType::whiteSizzle: {
                const float hard = std::tanh(1.8f * noise_[side].next()) * voicing.rateGain;
                tone_[side] += voicing.smoothing * (hard - tone_[side]);
                sides[side] = 0.72f * std::lerp(hard, 1.6f * (hard - tone_[side]), 0.5f + 0.5f * voicing.tension);
                return;
            }
            case WireType::velvetAir: {
                const float pulse = noise_[side].nextVelvet(voicing.airDensityHz, clock.sampleRate) * voicing.airGain;
                tone_[side] += voicing.smoothing * (pulse - tone_[side]);
                sides[side] = tone_[side];
                return;
            }
            case WireType::metallicRing: {
                const double detune = side == 0 ? 1.0 : 1.004;
                const auto partials = std::views::iota(size_t{ 0 }, kNumMetalPartials);
                const float ring = std::accumulate(partials.begin(), partials.end(), 0.0f, [&](float sum, size_t partial) {
                    const double hz = noteHz * detune * voicing.metalRatios[partial];
                    return sum + oscillate(phases_[side * kNumMetalPartials + partial], hz / clock.sampleRate);
                });
                sides[side] = 0.56f * std::tanh(0.75f * ring) + 0.08f * noise_[side].next() * voicing.rateGain;
                return;
            }
        }
    });
    writeIndex_ = (writeIndex_ + 1) & lineMask;

    const bool needsBandLimit = clock.sampleRate > 64000.0;
    if (needsBandLimit) {
        sides[0] = bandLimit_[0].process(sides[0]);
        sides[1] = bandLimit_[1].process(sides[1]);
    }
    const float mid = 0.5f * (sides[0] + sides[1]);
    const float side = 0.5f * (sides[0] - sides[1]) * voicing.width;
    return { mid + side, mid - side };
}

StrikeVoicing::StrikeVoicing(const VoiceSettings& settings, double sampleRate) noexcept
    : type(settings.strikeType),
      hz(settings.strikeHz),
      lengthMs(std::max(0.1f, settings.strikeMs)),
      curve(0.5f),
      noiseBand(dsp::svfCoeffs(dsp::FilterShape::bandPass, static_cast<double>(settings.strikeHz), 0.8, sampleRate)) {}

void StrikeSource::start(uint32_t seed) noexcept {
    noise_ = dsp::Noise(seed ^ 0x5A5A5A5Au);
    noiseBand_.reset();
    phases_.fill(0.0);
}

float StrikeSource::next(const StrikeVoicing& voicing, const HitClock& clock) noexcept {
    const float level = voicing.curve.at(clock.ms / voicing.lengthMs);
    if (level <= 0.0f) return 0.0f;
    const double cyclesPerHz = clock.direction / clock.sampleRate;
    switch (voicing.type) {
        case StrikeType::stick: {
            noiseBand_.c = voicing.noiseBand;
            const auto hz = static_cast<double>(voicing.hz + 3600.0f * std::exp(-clock.ms / 1.6f));
            const float tick = oscillate(phases_[0], hz * cyclesPerHz);
            return level * (0.55f * tick + 1.1f * noiseBand_.process(noise_.next()));
        }
        case StrikeType::mallet: {
            const double hz = std::clamp(0.24 * static_cast<double>(voicing.hz), 100.0, 900.0);
            return level * 2.2f * std::min(1.0f, clock.ms / 0.5f) * oscillate(phases_[0], hz * cyclesPerHz);
        }
        case StrikeType::rimshot: {
            const auto partials = std::views::iota(size_t{ 0 }, phases_.size());
            return level * std::accumulate(partials.begin(), partials.end(), 0.0f, [&](float sum, size_t partial) {
                const double hz = kRimRatios[partial] * static_cast<double>(voicing.hz);
                const float fade = std::exp(-clock.ms / (kRimDecays[partial] * voicing.lengthMs));
                return sum + kRimGains[partial] * fade * oscillate(phases_[partial], hz * cyclesPerHz);
            });
        }
        case StrikeType::laser: {
            const float drop = 0.35f + 3.0f * std::exp(-clock.ms / (0.28f * voicing.lengthMs));
            const double cycles = static_cast<double>(voicing.hz * drop) * cyclesPerHz;
            return level * (0.85f * oscillate(phases_[0], cycles) + 0.2f * oscillate(phases_[1], 2.0 * cycles));
        }
    }
    return 0.0f;
}

void AmpEnvelope::start() noexcept {
    stage_ = Stage::attack;
    level_ = 0.0f;
}

void AmpEnvelope::release() noexcept {
    if (stage_ == Stage::release) return;
    stage_ = Stage::release;
    releaseFrom_ = level_;
}

float AmpEnvelope::next(const VoiceSettings& settings, double sampleRate) noexcept {
    const auto step = [sampleRate](float milliseconds, float span) {
        const auto samples = static_cast<float>(static_cast<double>(milliseconds) * 0.001 * sampleRate);
        return span / std::max(1.0f, samples);
    };
    const float sustain = std::clamp(settings.ampSustain, 0.0f, 1.0f);
    switch (stage_) {
        case Stage::attack:
            level_ = std::min(1.0f, level_ + step(settings.ampAttackMs, 1.0f));
            if (level_ >= 1.0f) stage_ = Stage::decay;
            return level_;
        case Stage::decay:
            level_ = std::max(sustain, level_ - step(settings.ampDecayMs, 1.0f - sustain));
            return level_;
        // At least 1 ms, because an instant stop clicks.
        case Stage::release:
            level_ = std::max(0.0f, level_ - step(std::max(1.0f, settings.ampReleaseMs), releaseFrom_));
            return level_;
    }
    return level_;
}

} // namespace opensmacker::core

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

constexpr BodyTable kHexSynthBody{
    { 1.0, 3.0, 5.0, 7.0, 9.0 }, { 1.0f, -0.22f, 0.09f, -0.04f, 0.0f }, { 1.0f, 0.85f, 0.70f, 0.45f, 0.35f }, 0.62f, true
};
constexpr BodyTable kHandDrumBody{
    { 1.0, 1.47, 2.09, 2.56, 3.12 }, { 1.0f, 0.48f, 0.24f, 0.12f, 0.05f }, { 1.0f, 0.72f, 0.48f, 0.30f, 0.18f }, 0.60f, true
};
constexpr BodyTable kHollowWoodBody{
    { 1.0, 2.756, 5.404, 8.933, 13.34 }, { 0.76f, 0.68f, 0.38f, 0.20f, 0.09f }, { 0.58f, 0.44f, 0.24f, 0.13f, 0.08f }, 0.58f, false
};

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
    : character(settings.bodyCharacter),
      curve(settings.bodyShape),
      scoopDb(std::clamp(settings.bodyScoopDb, 0.0f, 15.0f)),
      overtoneLevel(std::lerp(0.5f, 1.0f, std::clamp(velocity, 0.0f, 1.0f))),
      isSustained(sustained) {
    const auto& classicTable = kBodies[static_cast<size_t>(settings.mode)];
    // Loose snare wires track the classic head motion even when the audible shell changes or Body Level is 0%.
    headGain = classicTable.gains[0] * classicTable.level;
    headDecayRate = 1.0f / std::max(1.0f, settings.bodyDecayMs);

    const BodyTable* selected = &classicTable;
    if (character == BodyCharacter::hexSynth) selected = &kHexSynthBody;
    if (character == BodyCharacter::handDrum) selected = &kHandDrumBody;
    if (character == BodyCharacter::hollowWood) selected = &kHollowWoodBody;
    const auto& table = *selected;

    const float ringScale = std::pow(std::max(0.1f, settings.ring) / kDefaultRing, 0.6f);
    if (scoopDb > 0.01f) scoopAmplitude = std::pow(10.0, -static_cast<double>(scoopDb) / 40.0);
    fmRatio = 1.414 + 0.28 * static_cast<double>(ringScale);
    fmModIndex = 3.1f * overtoneLevel;
    ratios = table.ratios;
    overtonesDive = table.overtonesDive;
    std::ranges::for_each(std::views::iota(size_t{ 0 }, kNumModes), [&](size_t mode) {
        const bool isOvertone = mode > 0;
        const float ringFactor = isOvertone ? ringScale : 1.0f;
        const float decayShare = std::min(1.0f, table.decays[mode] * ringFactor);
        const float velocityScale = isOvertone ? overtoneLevel : 1.0f;
        float characterScale = 1.0f;
        if (character == BodyCharacter::heavyChest) characterScale = isOvertone ? 0.72f : 1.24f;
        gains[mode] = table.gains[mode] * table.level * velocityScale * characterScale;
        decayRates[mode] = 1.0f / std::max(1.0f, settings.bodyDecayMs * decayShare);
    });
}

void BodyBank::start(uint32_t seed) noexcept {
    phases_.fill(0.0);
    headPhase_ = 0.0;
    noise_ = dsp::Noise(seed ^ 0xA5A5A5A5u);
    hexNoiseBand_.reset();
    scoopFilter_.reset();
}

float BodyBank::next(const BodyVoicing& voicing, double headHz, double noteHz, const HitClock& clock) noexcept {
    const float headProgress = voicing.isSustained ? 0.0f : clock.ms * voicing.headDecayRate;
    const float headRing = voicing.curve.at(headProgress);
    headMotion_ = oscillate(headPhase_, clock.direction * headHz / clock.sampleRate) * headRing * voicing.headGain;

    const float onset = std::clamp(clock.ms / kBodyOnsetMs, 0.0f, 1.0f);
    float sum = 0.0f;
    if (voicing.character == BodyCharacter::fmMetal) {
        const double fmBaseHz = voicing.overtonesDive ? headHz : noteHz;
        const double carrierCycles = clock.direction * headHz / clock.sampleRate;
        const double modCycles = clock.direction * fmBaseHz * voicing.fmRatio / clock.sampleRate;
        phases_[0] += carrierCycles;
        phases_[0] -= std::floor(phases_[0]);
        phases_[1] += modCycles;
        phases_[1] -= std::floor(phases_[1]);

        const double absCarrier = std::abs(carrierCycles);
        const double absMod = std::abs(modCycles);
        const double carrierFade = std::clamp((kFadeEnd - absCarrier) / kFadeWidth, 0.0, 1.0);
        const float ampProgress = voicing.isSustained ? 0.0f : clock.ms * voicing.decayRates[0];
        const float ringProgress = voicing.isSustained ? 0.0f : clock.ms * voicing.decayRates[1];
        const float ampEnv = voicing.curve.at(ampProgress);
        const float ringEnv = voicing.curve.at(ringProgress);
        float modCap = voicing.fmModIndex;
        if (absMod > 1.0e-6) {
            const double sidebandRoom = std::max(0.0, kFadeEnd - absCarrier);
            modCap = std::min(modCap, static_cast<float>(sidebandRoom / (1.5 * absMod)));
        }
        const double modPhase = static_cast<double>(modCap * ringEnv) * std::sin(dsp::kTwoPi * phases_[1]);
        sum = static_cast<float>(carrierFade * std::sin(dsp::kTwoPi * phases_[0] + modPhase)) * 0.82f * ampEnv;
    }
    if (voicing.character != BodyCharacter::fmMetal) {
        std::ranges::for_each(std::views::iota(size_t{ 0 }, kNumModes), [&](size_t mode) {
            const bool dives = mode == 0 || voicing.overtonesDive;
            const double baseHz = dives ? headHz : noteHz;
            const double hz = baseHz * voicing.ratios[mode];
            const float wave = oscillate(phases_[mode], clock.direction * hz / clock.sampleRate);
            const float progress = voicing.isSustained ? 0.0f : clock.ms * voicing.decayRates[mode];
            const float ringing = voicing.curve.at(progress);
            sum += wave * ringing * voicing.gains[mode];
        });
    }
    if (voicing.character == BodyCharacter::heavyChest) {
        const double thirdShare = 3.0 * std::abs(headHz) / clock.sampleRate;
        const auto satFade = static_cast<float>(std::clamp((kFadeEnd - thirdShare) / kFadeWidth, 0.0, 1.0));
        const float saturated = std::tanh(1.55f * sum) * 0.88f;
        sum = std::lerp(sum, saturated, satFade);
    }
    if (voicing.character == BodyCharacter::hexSynth) {
        const float noiseProgress = voicing.isSustained ? 0.0f : clock.ms * voicing.decayRates[4];
        const float noiseEnv = voicing.curve.at(noiseProgress);
        const double carrierShare = std::abs(headHz) / clock.sampleRate;
        const auto nyquistFade = static_cast<float>(std::clamp((kFadeEnd - carrierShare) / kFadeWidth, 0.0, 1.0));
        if (noiseEnv > 0.0f && nyquistFade > 0.0f) {
            const double bendHz = std::clamp(headHz * 2.7, 80.0, clock.sampleRate * 0.42);
            hexNoiseBand_.c = dsp::svfCoeffs(dsp::FilterShape::bandPass, bendHz, 3.6, clock.sampleRate);
            const auto rateGain = static_cast<float>(std::sqrt(clock.sampleRate / dsp::kReferenceRate));
            sum += 0.22f * voicing.overtoneLevel * noiseEnv * nyquistFade * hexNoiseBand_.process(noise_.next()) * rateGain;
        }
    }

    float audible = sum * onset;
    if (voicing.scoopDb > 0.01f) {
        if (!voicing.isSustained && headRing <= 0.0f) return 0.0f;
        const double scoopHz = std::clamp(noteHz * 2.15, 255.0, 680.0);
        const double g = std::tan(std::numbers::pi * std::clamp(scoopHz, 5.0, clock.sampleRate * 0.49) / clock.sampleRate);
        const double k = 1.0 / 0.82;
        const double a1 = 1.0 / (1.0 + g * (g + k));
        const double a2 = g * a1;
        scoopFilter_.c = { a1, a2, g * a2, 1.0, k * (voicing.scoopAmplitude * voicing.scoopAmplitude - 1.0), 0.0 };
        audible = scoopFilter_.process(audible);
    }
    return audible;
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
      airGain(kVelvetRms * std::sqrt(static_cast<float>(sampleRate / airDensityHz) * (2.0f - smoothing) / smoothing)),
      clapLow(dsp::svfCoeffs(dsp::FilterShape::bandPass, 1080.0 * (0.835 + 0.30 * static_cast<double>(tension)), 2.3, sampleRate)),
      clapHigh(dsp::svfCoeffs(dsp::FilterShape::bandPass, 2350.0 * (0.835 + 0.30 * static_cast<double>(tension)), 2.7, sampleRate)),
      rattleHigh(dsp::svfCoeffs(dsp::FilterShape::highPass, std::lerp(2800.0, 5400.0, static_cast<double>(tension)), 1.15, sampleRate)) {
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
    std::ranges::for_each(clapLow_, [](dsp::Svf& filter) { filter.reset(); });
    std::ranges::for_each(clapHigh_, [](dsp::Svf& filter) { filter.reset(); });
    std::ranges::for_each(rattleBand_, [](dsp::Svf& filter) { filter.reset(); });
    beads_[0] = { Bead{ 1.0f, 34.0f, 0.9f }, Bead{ 0.47f, 61.0f, 0.75f } };
    beads_[1] = { Bead{ 0.73f, 46.0f, 0.85f }, Bead{ 0.21f, 74.0f, 0.7f } };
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
            case WireType::clapSizzle: {
                clapLow_[side].c = voicing.clapLow;
                clapHigh_[side].c = voicing.clapHigh;
                const float clipped = std::tanh(2.1f * noise_[side].next()) * voicing.rateGain;
                tone_[side] += voicing.smoothing * (clipped - tone_[side]);
                const float palm = 1.55f * clapLow_[side].process(clipped) + 1.45f * clapHigh_[side].process(clipped);
                const float airSheen = (0.24f + 0.22f * voicing.tension) * (clipped - tone_[side]);
                sides[side] = palm + airSheen;
                return;
            }
            case WireType::rattleGrain: {
                rattleBand_[side].c = voicing.rattleHigh;
                const float minHz = std::lerp(22.0f, 45.0f, voicing.tension);
                const float spanHz = std::lerp(26.0f, 40.0f, voicing.tension);
                float burst = 0.0f;
                std::ranges::for_each(beads_[side], [&](Bead& bead) {
                    bead.phase += bead.rateHz / static_cast<float>(clock.sampleRate);
                    if (bead.phase >= 1.0f) {
                        bead.phase -= std::floor(bead.phase);
                        bead.rateHz = minHz + spanHz * (0.5f * (noise_[side].next() + 1.0f));
                        bead.amp = 0.45f + 0.55f * (0.5f * (noise_[side].next() + 1.0f));
                    }
                    const float attack = std::min(1.0f, bead.phase * 8.0f);
                    burst += bead.amp * attack * std::exp(-6.5f * bead.phase);
                });
                const float sizzle = rattleBand_[side].process(std::tanh(1.9f * noise_[side].next())) * voicing.rateGain;
                sides[side] = 0.85f * sizzle * (0.10f + 1.35f * burst);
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

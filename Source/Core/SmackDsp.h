#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <numbers>
#include <ranges>
#include <utility>

// Shared by the voice and the effects. Nothing here allocates memory.
namespace opensmacker::dsp {

inline constexpr double kTwoPi = 2.0 * std::numbers::pi;
// Delay lengths and noise levels are tuned at this rate.
inline constexpr double kReferenceRate = 48000.0;

[[nodiscard]] inline float dbToGain(float db) noexcept { return std::pow(10.0f, db / 20.0f); }

template <std::floating_point Number>
[[nodiscard]] Number finiteOr(Number value, Number fallback = {}) noexcept {
    return std::isfinite(value) ? value : fallback;
}

// The share of a step that a one-pole filter covers in this many samples.
[[nodiscard]] inline float onePole(double milliseconds, double sampleRate, size_t samples = 1) noexcept {
    return static_cast<float>(1.0 - std::exp(-1000.0 * static_cast<double>(samples) / (milliseconds * sampleRate)));
}

[[nodiscard]] inline float lowPassCoefficient(double hz, double sampleRate) noexcept {
    return static_cast<float>(1.0 - std::exp(-kTwoPi * std::min(hz, 0.45 * sampleRate) / sampleRate));
}

// Falls from 1 to exactly 0. A higher curve falls faster at the start.
class FallCurve {
public:
    explicit FallCurve(float curve) noexcept
        : rate_(std::exp2(2.0f + 2.0f * std::clamp(curve, -1.0f, 1.0f))), end_(std::exp(-rate_)) {}

    [[nodiscard]] float at(float progress) const noexcept {
        if (progress <= 0.0f) return 1.0f;
        if (progress >= 1.0f) return 0.0f;
        return (std::exp(-rate_ * progress) - end_) / (1.0f - end_);
    }

private:
    float rate_;
    float end_;
};

// Smooths a control change, so that it does not click.
class Glide {
public:
    Glide() = default;
    Glide(double sampleRate, double milliseconds) noexcept : coefficient_(onePole(milliseconds, sampleRate)) {}

    void snap(float target) noexcept { value_ = target; }
    [[nodiscard]] float next(float target) noexcept { return value_ += coefficient_ * (target - value_); }

private:
    float coefficient_ = 1.0f;
    float value_ = 0.0f;
};

struct SvfCoeffs {
    double a1 = 0.0;
    double a2 = 0.0;
    double a3 = 0.0;
    double m0 = 1.0;
    double m1 = 0.0;
    double m2 = 0.0;
};

enum class FilterShape { lowPass, highPass, bandPass };

// The band-pass has 0 dB gain at its centre.
[[nodiscard]] inline SvfCoeffs svfCoeffs(FilterShape shape, double hz, double q, double sampleRate) noexcept {
    const double g = std::tan(std::numbers::pi * std::clamp(hz, 5.0, sampleRate * 0.49) / sampleRate);
    const double k = 1.0 / std::max(0.05, q);
    const double a1 = 1.0 / (1.0 + g * (g + k));
    const double a2 = g * a1;
    const double a3 = g * a2;
    switch (shape) {
        case FilterShape::lowPass: return { a1, a2, a3, 0.0, 0.0, 1.0 };
        case FilterShape::highPass: return { a1, a2, a3, 1.0, -k, -1.0 };
        case FilterShape::bandPass: return { a1, a2, a3, 0.0, k, 0.0 };
    }
    return {};
}

// Double-precision state keeps low cutoffs clean at high sample rates.
struct Svf {
    SvfCoeffs c{};
    double ic1 = 0.0;
    double ic2 = 0.0;

    [[nodiscard]] float process(float input) noexcept {
        const double v3 = static_cast<double>(input) - ic2;
        const double v1 = c.a1 * ic1 + c.a2 * v3;
        const double v2 = ic2 + c.a2 * ic1 + c.a3 * v3;
        ic1 = 2.0 * v1 - ic1;
        ic2 = 2.0 * v2 - ic2;
        return static_cast<float>(c.m0 * static_cast<double>(input) + c.m1 * v1 + c.m2 * v2);
    }

    void reset() noexcept {
        ic1 = 0.0;
        ic2 = 0.0;
    }
};

class Noise {
public:
    Noise() = default;
    explicit Noise(uint32_t seed) noexcept : state_(seed == 0u ? 0x9E3779B9u : seed) {}

    [[nodiscard]] float next() noexcept {
        state_ ^= state_ << 13u;
        state_ ^= state_ >> 17u;
        state_ ^= state_ << 5u;
        return static_cast<float>(state_ >> 8u) * (2.0f / 16777216.0f) - 1.0f;
    }

    // One pulse per 1/density window, with a random place and sign.
    [[nodiscard]] float nextVelvet(double densityHz, double sampleRate) noexcept {
        if (countdown_ <= 0) {
            const int window = std::max(2, static_cast<int>(std::lround(sampleRate / std::max(50.0, densityHz))));
            countdown_ = window;
            pulseAt_ = std::min(window - 1, static_cast<int>(0.5f * (next() + 1.0f) * static_cast<float>(window)));
            pulseSign_ = std::copysign(1.0f, next());
        }
        --countdown_;
        return countdown_ == pulseAt_ ? pulseSign_ : 0.0f;
    }

private:
    uint32_t state_ = 0x9E3779B9u;
    int countdown_ = 0;
    int pulseAt_ = 0;
    float pulseSign_ = 1.0f;
};

// Two all-pass branches double or halve the rate with a delay of a few samples.
struct HalfbandStage {
    static constexpr size_t kSections = 4;
    static constexpr std::array<double, kSections> kBranch0{ 0.03668150216364802, 0.27463175937945444,
                                                             0.56109869787919531, 0.76974183386322703 };
    static constexpr std::array<double, kSections> kBranch1{ 0.13654762463195794, 0.42313861743656711,
                                                             0.67754004997416184, 0.88920281218984905 };

    std::array<double, kSections> state0{};
    std::array<double, kSections> state1{};

    [[nodiscard]] static double allpass(double input, const std::array<double, kSections>& weights,
                                        std::array<double, kSections>& state) noexcept {
        double value = input;
        std::ranges::for_each(std::views::iota(size_t{ 0 }, kSections), [&](size_t section) {
            const double output = weights[section] * value + state[section];
            state[section] = value - weights[section] * output;
            value = output;
        });
        return value;
    }

    [[nodiscard]] std::pair<double, double> up(double input) noexcept {
        return { allpass(input, kBranch0, state0), allpass(input, kBranch1, state1) };
    }

    [[nodiscard]] double down(double older, double newer) noexcept {
        return 0.5 * (allpass(newer, kBranch0, state0) + allpass(older, kBranch1, state1));
    }
};

// Up and down share their state, so each direction needs its own instance.
class Oversampler4x {
public:
    [[nodiscard]] std::array<double, 4> up(double input) noexcept {
        const auto [first, second] = outer_.up(input);
        const auto [a, b] = inner_.up(first);
        const auto [c, d] = inner_.up(second);
        return { a, b, c, d };
    }

    [[nodiscard]] float down(const std::array<double, 4>& input) noexcept {
        const double first = inner_.down(input[0], input[1]);
        const double second = inner_.down(input[2], input[3]);
        return static_cast<float>(outer_.down(first, second));
    }

private:
    HalfbandStage outer_;
    HalfbandStage inner_;
};

} // namespace opensmacker::dsp

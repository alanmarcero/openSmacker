#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <functional>
#include <numbers>
#include <numeric>
#include <ranges>
#include <span>
#include <vector>

namespace probe {

[[nodiscard]] inline std::vector<float> generate(size_t count, const std::function<float(size_t)>& sampleAt) {
    std::vector<float> samples(count);
    std::ranges::transform(std::views::iota(size_t{ 0 }, count), samples.begin(), sampleAt);
    return samples;
}

[[nodiscard]] inline std::vector<float> sine(size_t count, double hz, double rate, float gain = 1.0f) {
    return generate(count, [=](size_t index) {
        return gain * static_cast<float>(std::sin(2.0 * std::numbers::pi * hz * static_cast<double>(index) / rate));
    });
}

[[nodiscard]] inline float peak(std::span<const float> samples) {
    return std::accumulate(samples.begin(), samples.end(), 0.0f, [](float top, float sample) { return std::max(top, std::abs(sample)); });
}

[[nodiscard]] inline float rms(std::span<const float> samples) {
    const double energy = std::transform_reduce(samples.begin(), samples.end(), 0.0, std::plus<>{},
                                                [](float sample) { return static_cast<double>(sample) * sample; });
    return static_cast<float>(std::sqrt(energy / static_cast<double>(std::max<size_t>(1, samples.size()))));
}

[[nodiscard]] inline float decibels(float gain) { return 20.0f * std::log10(std::max(gain, 1.0e-9f)); }

[[nodiscard]] inline bool allFinite(std::span<const float> samples) {
    return std::ranges::all_of(samples, [](float sample) { return std::isfinite(sample); });
}

// The amplitude of one frequency, through a Hann window.
[[nodiscard]] inline float toneLevel(std::span<const float> samples, double hz, double rate) {
    const auto length = static_cast<double>(samples.size());
    const auto [real, imaginary] = std::accumulate(
        samples.begin(), samples.end(), std::pair{ 0.0, 0.0 },
        [&, index = 0.0](std::pair<double, double> sum, float sample) mutable {
            const double window = 0.5 - 0.5 * std::cos(2.0 * std::numbers::pi * index / length);
            const double angle = 2.0 * std::numbers::pi * hz * index / rate;
            index += 1.0;
            return std::pair{ sum.first + sample * window * std::cos(angle), sum.second + sample * window * std::sin(angle) };
        });
    return static_cast<float>(4.0 * std::hypot(real, imaginary) / length);
}

// From the first and last upward zero crossing.
[[nodiscard]] inline double crossingHz(std::span<const float> samples, double rate) {
    std::vector<double> crossings;
    std::ranges::for_each(std::views::iota(size_t{ 1 }, samples.size()), [&](size_t index) {
        const float before = samples[index - 1];
        const float after = samples[index];
        if (before >= 0.0f || after < 0.0f) return;
        crossings.push_back(static_cast<double>(index) - static_cast<double>(after) / static_cast<double>(after - before));
    });
    if (crossings.size() < 2) return 0.0;
    return static_cast<double>(crossings.size() - 1) * rate / (crossings.back() - crossings.front());
}

// White noise reads near 0.5, and a low tone near 0.
[[nodiscard]] inline float brightness(std::span<const float> samples) {
    std::vector<float> differences(samples.size());
    std::adjacent_difference(samples.begin(), samples.end(), differences.begin());
    const float level = rms(samples);
    if (level <= 0.0f) return 0.0f;
    return 0.5f * rms(differences) / level;
}

[[nodiscard]] inline std::span<const float> slice(const std::vector<float>& samples, double startMs, double lengthMs, double rate) {
    const auto start = std::min(samples.size(), static_cast<size_t>(startMs * 0.001 * rate));
    const auto length = std::min(samples.size() - start, static_cast<size_t>(lengthMs * 0.001 * rate));
    return std::span(samples).subspan(start, length);
}

} // namespace probe

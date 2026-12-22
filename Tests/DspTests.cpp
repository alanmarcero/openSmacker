#include "AudioProbe.h"
#include "SmackDsp.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

namespace dsp = opensmacker::dsp;
using Catch::Matchers::WithinAbs;
using Catch::Matchers::WithinRel;

namespace {
constexpr double kRate = 48000.0;

std::vector<float> filtered(dsp::SvfCoeffs coefficients, const std::vector<float>& input) {
    dsp::Svf filter{ coefficients };
    std::vector<float> output(input.size());
    std::ranges::transform(input, output.begin(), [&](float sample) { return filter.process(sample); });
    return output;
}

std::vector<float> resampledRoundTrip(const std::vector<float>& input) {
    dsp::Oversampler4x up;
    dsp::Oversampler4x down;
    std::vector<float> output(input.size());
    std::ranges::transform(input, output.begin(), [&](float sample) { return down.down(up.up(sample)); });
    return output;
}
} // namespace

TEST_CASE("A fall curve starts at one and ends at exactly zero", "[dsp][envelope]") {
    const dsp::FallCurve curve(0.5f);
    CHECK(curve.at(0.0f) == 1.0f);
    CHECK(curve.at(1.0f) == 0.0f);
    CHECK(curve.at(2.0f) == 0.0f);
}

TEST_CASE("A higher curve value falls faster at the start", "[dsp][envelope]") {
    CHECK(dsp::FallCurve(1.0f).at(0.2f) < dsp::FallCurve(0.0f).at(0.2f));
    CHECK(dsp::FallCurve(0.0f).at(0.2f) < dsp::FallCurve(-1.0f).at(0.2f));
}

TEST_CASE("A low-pass is 3 dB down at its cutoff", "[dsp][filter]") {
    const auto output = filtered(dsp::svfCoeffs(dsp::FilterShape::lowPass, 1000.0, std::numbers::sqrt2 / 2.0, kRate),
                                 probe::sine(24000, 1000.0, kRate));
    CHECK_THAT(probe::toneLevel(probe::slice(output, 100.0, 400.0, kRate), 1000.0, kRate), WithinAbs(0.707, 0.01));
}

TEST_CASE("A high-pass removes a tone far below its cutoff", "[dsp][filter]") {
    const auto output = filtered(dsp::svfCoeffs(dsp::FilterShape::highPass, 1000.0, std::numbers::sqrt2 / 2.0, kRate),
                                 probe::sine(24000, 50.0, kRate));
    CHECK(probe::peak(probe::slice(output, 100.0, 400.0, kRate)) < 0.005f);
}

TEST_CASE("A band-pass passes its centre at full level", "[dsp][filter]") {
    const auto output = filtered(dsp::svfCoeffs(dsp::FilterShape::bandPass, 1000.0, 8.0, kRate),
                                 probe::sine(24000, 1000.0, kRate));
    CHECK_THAT(probe::toneLevel(probe::slice(output, 200.0, 300.0, kRate), 1000.0, kRate), WithinAbs(1.0, 0.01));
}

TEST_CASE("The same noise seed gives the same noise", "[dsp][noise]") {
    dsp::Noise first(7u);
    dsp::Noise second(7u);
    dsp::Noise other(8u);
    const auto firstRun = probe::generate(256, [&](size_t) { return first.next(); });
    CHECK((firstRun == probe::generate(256, [&](size_t) { return second.next(); })));
    CHECK((firstRun != probe::generate(256, [&](size_t) { return other.next(); })));
}

TEST_CASE("Velvet noise fires at the requested density", "[dsp][noise]") {
    dsp::Noise noise(3u);
    const auto pulses = probe::generate(48000, [&](size_t) { return noise.nextVelvet(2000.0, kRate); });
    CHECK(std::ranges::count_if(pulses, [](float pulse) { return pulse != 0.0f; }) == 2000);
}

TEST_CASE("Oversampling up and down keeps an audible tone at its level", "[dsp][oversampling]") {
    const auto output = resampledRoundTrip(probe::sine(24000, 1000.0, kRate));
    CHECK_THAT(probe::toneLevel(probe::slice(output, 100.0, 400.0, kRate), 1000.0, kRate), WithinAbs(1.0, 0.002));
}

TEST_CASE("Oversampling keeps the top octave within half a decibel", "[dsp][oversampling]") {
    const auto output = resampledRoundTrip(probe::sine(24000, 18000.0, kRate));
    CHECK_THAT(probe::decibels(probe::toneLevel(probe::slice(output, 100.0, 400.0, kRate), 18000.0, kRate)), WithinAbs(0.0, 0.5));
}

TEST_CASE("A glide reaches its target without a jump", "[dsp][glide]") {
    dsp::Glide glide(kRate, 5.0f);
    glide.snap(0.0f);
    const auto ramp = probe::generate(2400, [&](size_t) { return glide.next(1.0f); });
    CHECK(ramp.front() < 0.01f);
    CHECK_THAT(ramp.back(), WithinRel(1.0f, 0.001f));
}

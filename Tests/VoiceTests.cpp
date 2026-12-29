#include "AudioProbe.h"
#include "SmackVoice.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

using namespace opensmacker::core;
using Catch::Matchers::WithinAbs;
using Catch::Matchers::WithinRel;

namespace {
constexpr double kRate = 48000.0;
constexpr size_t kBody = 0;
constexpr size_t kWires = 2;
constexpr size_t kStrike = 4;

using Stems = std::array<std::vector<float>, kNumStems>;

struct VoiceRig {
    explicit VoiceRig(const VoiceSettings& voiceSettings, const Hit& hit = {}, double sampleRate = kRate)
        : settings(voiceSettings), rate(sampleRate) {
        voice.prepare(rate);
        voice.start(settings, hit);
    }

    Stems render(double milliseconds, const Performance& performance = {}) {
        const auto count = static_cast<size_t>(milliseconds * 0.001 * rate);
        Stems stems;
        std::ranges::for_each(stems, [count](std::vector<float>& stem) { stem.assign(count, 0.0f); });
        StemPointers pointers{};
        std::ranges::transform(stems, pointers.begin(), [](std::vector<float>& stem) { return stem.data(); });
        voice.render(settings, performance, pointers, static_cast<int>(count));
        return stems;
    }

    VoiceSettings settings;
    double rate;
    SmackVoice voice;
};

VoiceSettings steadyTom() {
    VoiceSettings settings;
    settings.mode = VoiceMode::tom;
    settings.sweepOctaves = 0.0f;
    settings.snapOctaves = 0.0f;
    settings.bodyDecayMs = 800.0f;
    return settings;
}

double lateTomHz(double rate) {
    VoiceRig rig(steadyTom(), { .noteHz = 110.0 }, rate);
    const auto stems = rig.render(600.0);
    return probe::crossingHz(probe::slice(stems[kBody], 300.0, 250.0, rate), rate);
}

float wireLevelBelow10k(double rate) {
    VoiceSettings settings;
    settings.wireDecayMs = 400.0f;
    VoiceRig rig(settings, {}, rate);
    const auto stems = rig.render(100.0);
    opensmacker::dsp::Svf lowPass{ opensmacker::dsp::svfCoeffs(opensmacker::dsp::FilterShape::lowPass, 10000.0, 0.707, rate) };
    std::vector<float> filtered(stems[kWires].size());
    std::ranges::transform(stems[kWires], filtered.begin(), [&](float sample) { return lowPass.process(sample); });
    return probe::rms(filtered);
}

std::vector<float> strikeOf(StrikeType type, float hz = 3800.0f) {
    VoiceSettings settings;
    settings.strikeType = type;
    settings.strikeHz = hz;
    return VoiceRig(settings).render(10.0)[kStrike];
}

std::vector<float> wiresOf(WireType type) {
    VoiceSettings settings;
    settings.wireType = type;
    return VoiceRig(settings).render(100.0)[kWires];
}

std::vector<float> bodyOf(VoiceMode mode) {
    VoiceSettings settings;
    settings.mode = mode;
    return VoiceRig(settings).render(100.0)[kBody];
}

std::vector<float> characterBodyOf(BodyCharacter character, double noteHz = 200.0, double rate = kRate) {
    VoiceSettings settings;
    settings.bodyCharacter = character;
    return VoiceRig(settings, { .noteHz = noteHz }, rate).render(140.0)[kBody];
}
} // namespace

TEST_CASE("The body lands on the played note", "[voice][pitch]") {
    CHECK_THAT(lateTomHz(kRate), WithinRel(110.0, 0.002));
}

TEST_CASE("The body keeps its pitch at a high sample rate", "[voice][pitch]") {
    CHECK_THAT(lateTomHz(192000.0), WithinRel(110.0, 0.002));
}

TEST_CASE("The dive starts above the note and lands on it", "[voice][pitch]") {
    auto settings = steadyTom();
    settings.sweepOctaves = 2.0f;
    settings.sweepMs = 60.0f;
    VoiceRig rig(settings, { .noteHz = 110.0 });
    const auto stems = rig.render(600.0);
    CHECK(probe::crossingHz(probe::slice(stems[kBody], 0.0, 12.0, kRate), kRate) > 180.0);
    CHECK_THAT(probe::crossingHz(probe::slice(stems[kBody], 300.0, 250.0, kRate), kRate), WithinRel(110.0, 0.002));
}

TEST_CASE("The snap is a second, shorter dive", "[voice][pitch]") {
    auto settings = steadyTom();
    settings.snapOctaves = 2.0f;
    settings.snapMs = 12.0f;
    const auto stems = VoiceRig(settings, { .noteHz = 440.0 }).render(100.0);
    CHECK(probe::crossingHz(probe::slice(stems[kBody], 0.0, 6.0, kRate), kRate) > 550.0);
    CHECK_THAT(probe::crossingHz(probe::slice(stems[kBody], 20.0, 80.0, kRate), kRate), WithinRel(440.0, 0.01));
}

TEST_CASE("Pitch bend moves the body by its ratio", "[voice][pitch]") {
    VoiceRig rig(steadyTom(), { .noteHz = 110.0 });
    const auto stems = rig.render(600.0, { .bendRatio = 2.0 });
    CHECK_THAT(probe::crossingHz(probe::slice(stems[kBody], 300.0, 250.0, kRate), kRate), WithinRel(220.0, 0.002));
}

TEST_CASE("A body partial above Nyquist stays silent", "[voice][pitch]") {
    VoiceSettings settings;
    settings.mode = VoiceMode::bell;
    VoiceRig rig(settings, { .noteHz = 30000.0 });
    CHECK(probe::peak(rig.render(50.0)[kBody]) == 0.0f);
}

TEST_CASE("The body is silent when its decay time ends", "[voice][envelope]") {
    VoiceSettings settings;
    settings.bodyDecayMs = 100.0f;
    const auto stems = VoiceRig(settings).render(200.0);
    CHECK(probe::peak(probe::slice(stems[kBody], 0.0, 100.0, kRate)) > 0.5f);
    CHECK(probe::peak(probe::slice(stems[kBody], 101.0, 99.0, kRate)) == 0.0f);
}

TEST_CASE("The wires are silent when attack, hold and decay end", "[voice][envelope]") {
    VoiceSettings settings;
    settings.wireAttackMs = 5.0f;
    settings.wireHoldMs = 20.0f;
    settings.wireDecayMs = 60.0f;
    const auto stems = VoiceRig(settings).render(200.0);
    CHECK(probe::peak(probe::slice(stems[kWires], 5.0, 20.0, kRate)) > 0.4f);
    CHECK(probe::peak(probe::slice(stems[kWires], 86.0, 100.0, kRate)) == 0.0f);
}

TEST_CASE("The strike is silent after its length", "[voice][envelope]") {
    VoiceSettings settings;
    settings.strikeMs = 4.0f;
    const auto stems = VoiceRig(settings).render(20.0);
    CHECK(probe::peak(probe::slice(stems[kStrike], 0.0, 4.0, kRate)) > 0.4f);
    CHECK(probe::peak(probe::slice(stems[kStrike], 4.1, 15.0, kRate)) == 0.0f);
}

TEST_CASE("A finished one-shot frees its voice", "[voice][envelope]") {
    VoiceSettings settings;
    settings.bodyDecayMs = 100.0f;
    settings.wireDecayMs = 50.0f;
    VoiceRig rig(settings);
    (void)rig.render(90.0);
    CHECK(rig.voice.isActive());
    (void)rig.render(20.0);
    CHECK_FALSE(rig.voice.isActive());
}

TEST_CASE("Hit length is the longest layer", "[voice][envelope]") {
    VoiceSettings settings;
    settings.bodyDecayMs = 100.0f;
    settings.wireAttackMs = 5.0f;
    settings.wireHoldMs = 20.0f;
    settings.wireDecayMs = 200.0f;
    CHECK(SmackVoice::lengthMs(settings) == 225.0f);
}

TEST_CASE("The time left is the swell, the release of a held note, or the rest of a one-shot", "[voice][envelope]") {
    auto settings = steadyTom();
    settings.ampReleaseMs = 300.0f;
    const auto secondsLeft = [&settings](const Hit& hit) {
        VoiceRig rig(settings, hit);
        (void)rig.render(100.0);
        return rig.voice.remainingSeconds(settings);
    };
    CHECK_THAT(secondsLeft({ .reverseSamples = 96000 }), WithinAbs(1.9, 0.001));
    CHECK_THAT(secondsLeft({ .held = true }), WithinAbs(0.3, 0.001));
    CHECK_THAT(secondsLeft({}), WithinAbs(0.7, 0.001));
}

TEST_CASE("Every layer peaks near full scale at unit level", "[voice][level]") {
    const auto stems = VoiceRig(VoiceSettings{}).render(200.0);
    CHECK_THAT(probe::peak(stems[kBody]), WithinAbs(0.85, 0.15));
    CHECK_THAT(probe::peak(stems[kWires]), WithinAbs(0.85, 0.15));
    CHECK_THAT(probe::peak(stems[kStrike]), WithinAbs(0.85, 0.15));
}

TEST_CASE("The four voices peak within 3 dB of each other", "[voice][level]") {
    const auto [quietest, loudest] = std::minmax({ probe::peak(bodyOf(VoiceMode::snare)), probe::peak(bodyOf(VoiceMode::tom)),
                                                   probe::peak(bodyOf(VoiceMode::bell)), probe::peak(bodyOf(VoiceMode::rim)) });
    CHECK(probe::decibels(loudest / quietest) < 3.0f);
}

TEST_CASE("Wire level does not depend on the sample rate", "[voice][level]") {
    CHECK_THAT(probe::decibels(wireLevelBelow10k(96000.0) / wireLevelBelow10k(48000.0)), WithinAbs(0.0, 1.0));
}

TEST_CASE("The four wire types sound different", "[voice][wires]") {
    const float wires = probe::brightness(wiresOf(WireType::snareWires));
    const float sizzle = probe::brightness(wiresOf(WireType::whiteSizzle));
    const float metal = probe::brightness(wiresOf(WireType::metallicRing));
    CHECK(sizzle > wires * 1.1f);
    CHECK(metal < wires * 0.7f);
    CHECK((wiresOf(WireType::velvetAir) != wiresOf(WireType::snareWires)));
}

TEST_CASE("Zero wire width gives identical channels", "[voice][wires]") {
    VoiceSettings settings;
    settings.wireWidth = 0.0f;
    const auto stems = VoiceRig(settings).render(50.0);
    CHECK((stems[kWires] == stems[kWires + 1]));
}

TEST_CASE("Wire width widens the wires", "[voice][wires]") {
    const auto stems = VoiceRig(VoiceSettings{}).render(50.0);
    CHECK((stems[kWires] != stems[kWires + 1]));
}

TEST_CASE("Loose snare wires follow the head more than tight ones", "[voice][wires]") {
    VoiceSettings settings;
    settings.bodyDecayMs = 60.0f;
    settings.wireHoldMs = 30.0f;
    settings.wireDecayMs = 600.0f;
    settings.wireTension = 0.0f;
    const auto loose = VoiceRig(settings).render(200.0)[kWires];
    settings.wireTension = 1.0f;
    const auto tight = VoiceRig(settings).render(200.0)[kWires];
    const auto dropAfterHead = [](const std::vector<float>& wires) {
        return probe::rms(probe::slice(wires, 0.0, 30.0, kRate)) / probe::rms(probe::slice(wires, 70.0, 30.0, kRate));
    };
    CHECK(dropAfterHead(loose) > dropAfterHead(tight) * 1.3f);
}

TEST_CASE("The four strike sources sound different", "[voice][strike]") {
    const float stick = probe::brightness(strikeOf(StrikeType::stick));
    const float mallet = probe::brightness(strikeOf(StrikeType::mallet));
    CHECK(mallet < stick * 0.4f);
    CHECK((strikeOf(StrikeType::rimshot) != strikeOf(StrikeType::stick)));
    CHECK((strikeOf(StrikeType::laser) != strikeOf(StrikeType::rimshot)));
}

TEST_CASE("Strike tone moves the strike up", "[voice][strike]") {
    CHECK(probe::brightness(strikeOf(StrikeType::stick, 9000.0f)) > probe::brightness(strikeOf(StrikeType::stick, 1500.0f)) * 1.5f);
}

TEST_CASE("A laser is silent until it falls below Nyquist", "[voice][strike]") {
    VoiceSettings settings;
    settings.strikeType = StrikeType::laser;
    settings.strikeHz = 14000.0f;
    settings.strikeMs = 40.0f;
    // It falls from 47 kHz and is still above 30 kHz after 5 ms.
    CHECK(probe::peak(VoiceRig(settings).render(5.0)[kStrike]) == 0.0f);
}

TEST_CASE("Punch lifts the front of the hit and not its tail", "[voice][strike]") {
    auto settings = steadyTom();
    const auto plain = VoiceRig(settings).render(200.0)[kBody];
    settings.punch = 1.0f;
    const auto punched = VoiceRig(settings).render(200.0)[kBody];
    CHECK(probe::rms(probe::slice(punched, 0.0, 4.0, kRate)) > probe::rms(probe::slice(plain, 0.0, 4.0, kRate)) * 1.2f);
    CHECK_THAT(probe::rms(probe::slice(punched, 60.0, 100.0, kRate)) / probe::rms(probe::slice(plain, 60.0, 100.0, kRate)),
               WithinAbs(1.0, 0.001));
}

TEST_CASE("A harder hit has a brighter body", "[voice][velocity]") {
    auto settings = steadyTom();
    settings.ring = 10.0f;
    const auto soft = VoiceRig(settings, { .velocity = 0.2f }).render(60.0)[kBody];
    const auto hard = VoiceRig(settings, { .velocity = 1.0f }).render(60.0)[kBody];
    CHECK(probe::brightness(hard) > probe::brightness(soft) * 1.05f);
}

TEST_CASE("Ring lengthens the overtones", "[voice][body]") {
    auto settings = steadyTom();
    settings.ring = 1.0f;
    const auto dull = VoiceRig(settings).render(300.0)[kBody];
    settings.ring = 12.0f;
    const auto ringing = VoiceRig(settings).render(300.0)[kBody];
    CHECK(probe::brightness(probe::slice(ringing, 150.0, 100.0, kRate)) > probe::brightness(probe::slice(dull, 150.0, 100.0, kRate)) * 1.1f);
}

TEST_CASE("The four voices have different bodies", "[voice][body]") {
    CHECK(probe::brightness(bodyOf(VoiceMode::bell)) > probe::brightness(bodyOf(VoiceMode::tom)) * 1.2f);
    CHECK((bodyOf(VoiceMode::snare) != bodyOf(VoiceMode::tom)));
    CHECK((bodyOf(VoiceMode::rim) != bodyOf(VoiceMode::snare)));
}

TEST_CASE("The same seed repeats a hit exactly", "[voice][noise]") {
    const Hit hit{ .seed = 5u };
    CHECK((VoiceRig(VoiceSettings{}, hit).render(50.0) == VoiceRig(VoiceSettings{}, hit).render(50.0)));
}

TEST_CASE("A delayed hit starts after its delay", "[voice][timing]") {
    VoiceRig rig(VoiceSettings{}, { .delaySamples = 480 });
    const auto stems = rig.render(30.0);
    CHECK(probe::peak(probe::slice(stems[kBody], 0.0, 10.0, kRate)) == 0.0f);
    CHECK(probe::peak(probe::slice(stems[kBody], 10.0, 20.0, kRate)) > 0.3f);
}

TEST_CASE("A choke cancels a hit that has not sounded yet", "[voice][timing]") {
    VoiceRig rig({}, { .delaySamples = 480 });
    rig.voice.choke();
    CHECK(probe::peak(rig.render(50.0)[kStrike]) == 0.0f);
    CHECK_FALSE(rig.voice.isActive());
}

TEST_CASE("A key released before its delayed stroke leaves a one-shot", "[voice][hold]") {
    VoiceRig rig(steadyTom(), { .delaySamples = 480, .held = true });
    rig.voice.release();
    const auto stems = rig.render(1000.0);
    CHECK(probe::rms(probe::slice(stems[kBody], 20.0, 50.0, kRate)) > 0.1f);
    CHECK(probe::peak(probe::slice(stems[kBody], 900.0, 100.0, kRate)) == 0.0f);
}

TEST_CASE("A choke fades to silence without a click", "[voice][timing]") {
    VoiceRig rig(steadyTom());
    (void)rig.render(40.0);
    rig.voice.choke();
    const auto tail = rig.render(10.0)[kBody];
    std::vector<float> steps(tail.size());
    std::adjacent_difference(tail.begin(), tail.end(), steps.begin());
    CHECK(probe::peak(std::span(steps).subspan(1)) < 0.08f);
    CHECK_FALSE(rig.voice.isActive());
}

TEST_CASE("A held note sustains until release and then ends", "[voice][hold]") {
    VoiceSettings settings;
    settings.bodyDecayMs = 50.0f;
    settings.ampSustain = 0.5f;
    settings.ampReleaseMs = 40.0f;
    VoiceRig rig(settings, { .held = true });
    const auto sustained = rig.render(500.0);
    CHECK(probe::peak(probe::slice(sustained[kBody], 400.0, 100.0, kRate)) > 0.2f);
    rig.voice.release();
    (void)rig.render(45.0);
    CHECK_FALSE(rig.voice.isActive());
}

TEST_CASE("Sustain is the level of a held note after its decay", "[voice][hold]") {
    auto settings = steadyTom();
    const auto levelWith = [&settings](float sustain) {
        settings.ampSustain = sustain;
        const auto stems = VoiceRig(settings, { .held = true }).render(400.0);
        return probe::rms(probe::slice(stems[kBody], 200.0, 200.0, kRate));
    };
    CHECK_THAT(levelWith(0.4f) / levelWith(1.0f), WithinAbs(0.4, 0.001));
}

TEST_CASE("Releasing a note again does not lengthen its release", "[voice][hold]") {
    VoiceSettings settings;
    settings.ampReleaseMs = 100.0f;
    VoiceRig rig(settings, { .held = true });
    (void)rig.render(50.0);
    rig.voice.release();
    (void)rig.render(60.0);
    rig.voice.release();
    (void)rig.render(45.0);
    CHECK_FALSE(rig.voice.isActive());
}

TEST_CASE("A strike longer than the release plays to its end", "[voice][hold]") {
    VoiceSettings settings;
    settings.strikeMs = 60.0f;
    settings.ampReleaseMs = 1.0f;
    VoiceRig rig(settings, { .held = true });
    rig.voice.release();
    (void)rig.render(55.0);
    CHECK(rig.voice.isActive());
    (void)rig.render(10.0);
    CHECK_FALSE(rig.voice.isActive());
}

TEST_CASE("A short tap in Hold mode releases from the level it reached", "[voice][hold]") {
    VoiceSettings settings;
    settings.ampAttackMs = 1000.0f;
    settings.ampReleaseMs = 100.0f;
    VoiceRig rig(settings, { .held = true });
    (void)rig.render(100.0);
    rig.voice.release();
    const auto released = rig.render(60.0);
    CHECK(probe::peak(released[kBody]) < 0.2f);
    CHECK(probe::peak(probe::slice(released[kBody], 40.0, 20.0, kRate)) > 0.01f);
}

TEST_CASE("A flam stroke is short and sits on its side", "[voice][flam]") {
    const Hit grace{ .pan = -0.5f, .graceMs = 4.0f };
    VoiceRig rig(VoiceSettings{}, grace);
    const auto stems = rig.render(60.0);
    CHECK_FALSE(rig.voice.isActive());
    CHECK_THAT(probe::rms(stems[kBody + 1]) / probe::rms(stems[kBody]), WithinAbs(0.5, 0.001));
}

TEST_CASE("A reverse swell rises and ends on its last sample", "[voice][reverse]") {
    auto settings = steadyTom();
    settings.bodyDecayMs = 200.0f;
    settings.wireDecayMs = 200.0f;
    constexpr int kSwellSamples = 9600;
    VoiceRig rig(settings, { .reverseSamples = kSwellSamples });
    const auto swell = rig.render(200.0)[kBody];
    CHECK(probe::rms(probe::slice(swell, 150.0, 45.0, kRate)) > probe::rms(probe::slice(swell, 20.0, 45.0, kRate)) * 3.0f);
    CHECK_FALSE(rig.voice.isActive());
    CHECK(std::abs(swell.back()) < 0.05f);
}

TEST_CASE("A reverse swell fades in", "[voice][reverse]") {
    const auto swell = VoiceRig(steadyTom(), { .reverseSamples = 4800 }).render(100.0)[kBody];
    CHECK(probe::peak(probe::slice(swell, 0.0, 2.0, kRate)) < probe::peak(probe::slice(swell, 10.0, 10.0, kRate)) * 0.3f);
}

TEST_CASE("A new tempo moves the end of a reverse swell", "[voice][reverse]") {
    VoiceRig rig(steadyTom(), { .reverseSamples = 48000 });
    (void)rig.render(100.0);
    rig.voice.retimeReverse(480);
    (void)rig.render(9.0);
    CHECK(rig.voice.isActive());
    (void)rig.render(2.0);
    CHECK_FALSE(rig.voice.isActive());
}

TEST_CASE("A frozen hit replays its stems exactly", "[voice][freeze]") {
    const VoiceSettings settings;
    const FrozenHit frozen = renderStems(settings, {}, kRate);
    REQUIRE(frozen.stems[kBody].size() > 4800);
    VoiceRig rig(settings, { .noteHz = 440.0, .frozen = true });
    const auto replay = rig.render(100.0, { .frozen = &frozen });
    CHECK(std::ranges::equal(replay[kBody], std::span(frozen.stems[kBody]).first(replay[kBody].size())));
    CHECK(std::ranges::equal(replay[kWires + 1], std::span(frozen.stems[kWires + 1]).first(replay[kWires + 1].size())));
}

TEST_CASE("A frozen hit keeps its pitch at another sample rate", "[voice][freeze]") {
    constexpr double kDoubleRate = 2.0 * kRate;
    const FrozenHit frozen = renderStems(steadyTom(), { .noteHz = 110.0 }, kRate);
    const auto replay = VoiceRig(steadyTom(), { .frozen = true }, kDoubleRate).render(600.0, { .frozen = &frozen });
    CHECK_THAT(probe::crossingHz(probe::slice(replay[kBody], 300.0, 250.0, kDoubleRate), kDoubleRate), WithinRel(110.0, 0.002));
}

TEST_CASE("A frozen hit without its stems ends", "[voice][freeze]") {
    VoiceRig rig(VoiceSettings{}, { .frozen = true });
    (void)rig.render(5.0);
    CHECK_FALSE(rig.voice.isActive());
}

TEST_CASE("Rendered stems stop when the hit is over", "[voice][freeze]") {
    VoiceSettings settings;
    settings.bodyDecayMs = 100.0f;
    settings.wireDecayMs = 100.0f;
    const auto length = static_cast<double>(renderStems(settings, {}, kRate).stems[kBody].size()) / kRate * 1000.0;
    CHECK_THAT(length, WithinAbs(102.0, 1.0));
}

TEST_CASE("All six body characters produce distinct finite audio and silence above Nyquist", "[voice][body]") {
    const auto classic = characterBodyOf(BodyCharacter::classic);
    const auto heavyChest = characterBodyOf(BodyCharacter::heavyChest);
    const auto hexSynth = characterBodyOf(BodyCharacter::hexSynth);
    const auto handDrum = characterBodyOf(BodyCharacter::handDrum);
    const auto hollowWood = characterBodyOf(BodyCharacter::hollowWood);
    const auto fmMetal = characterBodyOf(BodyCharacter::fmMetal);

    const std::array all{ &classic, &heavyChest, &hexSynth, &handDrum, &hollowWood, &fmMetal };
    CHECK(std::ranges::all_of(all, [](const std::vector<float>* samples) {
        return probe::allFinite(*samples) && probe::peak(*samples) > 0.35f && probe::peak(*samples) <= 1.15f;
    }));
    CHECK((heavyChest != classic));
    CHECK((hexSynth != classic));
    CHECK((handDrum != classic));
    CHECK((hollowWood != handDrum));
    CHECK((fmMetal != hollowWood));
    CHECK(probe::rms(heavyChest) > probe::rms(classic) * 1.05f);
    CHECK(probe::brightness(hollowWood) > probe::brightness(handDrum) * 1.15f);

    const std::array characters{ BodyCharacter::classic, BodyCharacter::heavyChest, BodyCharacter::hexSynth,
                                 BodyCharacter::handDrum, BodyCharacter::hollowWood, BodyCharacter::fmMetal };
    CHECK(std::ranges::all_of(characters, [](BodyCharacter character) {
        return probe::peak(characterBodyOf(character, 30000.0)) == 0.0f;
    }));
}

TEST_CASE("Body character and box cut leave loose snare wire bounce unchanged", "[voice][body][wires]") {
    VoiceSettings base;
    base.wireTension = 0.0f;
    const auto classicWires = VoiceRig(base).render(120.0)[kWires];

    VoiceSettings altered = base;
    altered.bodyCharacter = BodyCharacter::fmMetal;
    altered.bodyScoopDb = 15.0f;
    CHECK((VoiceRig(altered).render(120.0)[kWires] == classicWires));
}

TEST_CASE("Body box cut carves the shell mud band while keeping the fundamental intact", "[voice][body]") {
    auto settings = steadyTom();
    settings.ring = 12.0f;
    const Hit hit{ .noteHz = 200.0 };
    const auto flat = VoiceRig(settings, hit).render(300.0)[kBody];

    settings.bodyScoopDb = 14.0f;
    const auto scooped = VoiceRig(settings, hit).render(300.0)[kBody];

    const auto flatTail = probe::slice(flat, 20.0, 220.0, kRate);
    const auto scoopedTail = probe::slice(scooped, 20.0, 220.0, kRate);
    // For a 200 Hz tom, mode 2 sits at 404 Hz right inside the 380 Hz scoop band.
    const float mudRatio = probe::toneLevel(scoopedTail, 404.0, kRate) / probe::toneLevel(flatTail, 404.0, kRate);
    const float rootRatio = probe::toneLevel(scoopedTail, 200.0, kRate) / probe::toneLevel(flatTail, 200.0, kRate);
    CHECK(mudRatio < 0.35f);
    CHECK(rootRatio > 0.75f);
}

TEST_CASE("Clap sizzle and rattle grain render distinct finite stereo wire textures", "[voice][wires]") {
    const auto clap = wiresOf(WireType::clapSizzle);
    const auto rattle = wiresOf(WireType::rattleGrain);
    CHECK(probe::allFinite(clap));
    CHECK(probe::allFinite(rattle));
    CHECK(probe::peak(clap) > 0.3f);
    CHECK(probe::peak(rattle) > 0.3f);
    CHECK((clap != rattle));
    CHECK((clap != wiresOf(WireType::whiteSizzle)));
    CHECK(probe::brightness(rattle) > probe::brightness(clap) * 1.3f);
}

TEST_CASE("Pre-shift builds a rising wire scoop before the main strike lands", "[voice][timing]") {
    VoiceSettings settings;
    settings.preShiftMs = 30.0f;
    settings.bodyDecayMs = 120.0f;
    settings.wireDecayMs = 120.0f;
    CHECK_THAT(SmackVoice::lengthMs(settings), WithinAbs(152.0, 0.01));

    const auto stems = VoiceRig(settings).render(160.0);
    CHECK(probe::peak(probe::slice(stems[kBody], 0.0, 29.0, kRate)) == 0.0f);
    CHECK(probe::peak(probe::slice(stems[kStrike], 0.0, 29.0, kRate)) == 0.0f);
    CHECK(probe::rms(probe::slice(stems[kWires], 16.0, 12.0, kRate))
          > probe::rms(probe::slice(stems[kWires], 0.0, 12.0, kRate)) * 2.5f);
    CHECK(probe::peak(probe::slice(stems[kBody], 30.0, 20.0, kRate)) > 0.4f);
    CHECK(probe::peak(probe::slice(stems[kStrike], 30.0, 10.0, kRate)) > 0.4f);
}

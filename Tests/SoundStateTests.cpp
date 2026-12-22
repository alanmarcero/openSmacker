#include "ParameterRouting.h"
#include "PluginRig.h"
#include "Presets.h"
#include "SoundState.h"

#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <limits>
#include <numbers>
#include <ranges>

using namespace opensmacker;
using namespace opensmacker::test;
using Catch::Matchers::WithinAbs;

namespace {

[[nodiscard]] juce::ValueTree readFixture(const juce::String& name) {
    const auto data = fixtureData(name);
    auto sound = state::read(data.getData(), data.getSize());
    REQUIRE(sound.isValid());
    return sound;
}

[[nodiscard]] juce::ValueTree convert(const juce::ValueTree& legacy) {
    const auto text = legacy.toXmlString();
    auto sound = state::read(text.toRawUTF8(), text.getNumBytesAsUTF8());
    REQUIRE(sound.isValid());
    return sound;
}

// As a part of the peak.
constexpr float kCloseFall = 0.05f;

struct LegacyValue {
    const char* id;
    float value;
};

[[nodiscard]] juce::ValueTree legacySound(const std::vector<LegacyValue>& values) {
    juce::ValueTree sound("PARAMETERS", { { "factoryBank", 2 }, { "synthModel", 2 }, { "presetName", "Mine" } });
    std::ranges::for_each(values, [&sound](const LegacyValue& entry) {
        sound.appendChild(juce::ValueTree("PARAM", { { "id", entry.id }, { "value", entry.value } }), nullptr);
    });
    return sound;
}

// v2 put this envelope over a whole one-shot, on top of the layer envelopes.
struct LegacyShot {
    float decayMs;
    float sustain;
    float releaseMs;
    float hitMs;

    [[nodiscard]] float at(float ms) const {
        if (ms >= hitMs) return 0.0f;
        const float level = std::exp(-ms / (decayMs * std::lerp(0.62f, 1.25f, sustain)));
        const float landing = std::min(releaseMs, 0.5f * hitMs);
        const float landed = std::max(0.0f, (ms - hitMs + landing) / landing);
        return level * 0.5f * (1.0f + std::cos(std::numbers::pi_v<float> * landed));
    }
};

// Between a v3 fall and the v2 fall that it replaces.
template <typename LegacyFall>
[[nodiscard]] float largestGap(const juce::ValueTree& sound, const char* lengthId, const char* shapeId, LegacyFall&& legacyFall) {
    const dsp::FallCurve curve(savedValue(sound, shapeId));
    const float length = savedValue(sound, lengthId);
    const auto gaps = std::views::iota(0, 400) | std::views::transform([&](int ms) {
        return std::abs(curve.at(static_cast<float>(ms) / length) - legacyFall(static_cast<float>(ms)));
    });
    return std::ranges::max(gaps);
}

// 32 channels, as v2 wrote them: the mix, body, wires and strike in stereo for each of four drums.
[[nodiscard]] juce::String legacyBank(int channels, int frames) {
    juce::MemoryOutputStream wav;
    const int dataBytes = frames * channels * 4;
    wav.write("RIFF", 4);
    wav.writeInt(36 + dataBytes);
    wav.write("WAVEfmt ", 8);
    wav.writeInt(16);
    wav.writeShort(3);
    wav.writeShort(static_cast<short>(channels));
    wav.writeInt(44100);
    wav.writeInt(44100 * channels * 4);
    wav.writeShort(static_cast<short>(channels * 4));
    wav.writeShort(32);
    wav.write("data", 4);
    wav.writeInt(dataBytes);
    std::ranges::for_each(std::views::iota(0, frames * channels), [&](int index) { wav.writeFloat(static_cast<float>(index % channels) / 100.0f); });
    return wav.getMemoryBlock().toBase64Encoding();
}

[[nodiscard]] core::FrozenHit exampleHit() {
    core::FrozenHit hit;
    hit.sampleRate = 44100.0;
    std::ranges::for_each(std::views::iota(size_t{ 0 }, hit.stems.size()),
                          [&hit](size_t stem) { hit.stems[stem] = { 0.1f * static_cast<float>(stem), -0.5f, 0.25f }; });
    return hit;
}

[[nodiscard]] std::shared_ptr<const core::FrozenHit> frozenHitOf(const juce::ValueTree& sound) {
    return std::static_pointer_cast<const core::FrozenHit>(state::readContext(sound).attachment);
}

} // namespace

TEST_CASE("A v2 project keeps every value that v3 still has", "[state][legacy]") {
    ParameterRig rig;
    const auto data = fixtureData("v2-session-edited.bin");
    const auto original = juce::ValueTree::fromXml(juce::String::fromUTF8(static_cast<const char*>(data.getData()) + 8));
    const auto converted = readFixture("v2-session-edited.bin");
    juce::StringArray changed;
    int kept = 0;
    std::ranges::for_each(rangedParameters(rig.host), [&](const juce::RangedAudioParameter* parameter) {
        const auto before = original.getChildWithProperty("id", parameter->paramID);
        if (!before.isValid()) return;
        ++kept;
        if (savedValue(converted, parameter->paramID) != static_cast<float>(before["value"])) changed.add(parameter->paramID);
    });
    CHECK(kept == 64);
    CHECK(changed.joinIntoString(", ") == "");
}

TEST_CASE("Values that v3 stores under a new name carry over", "[state][legacy]") {
    const auto sound = readFixture("v2-session-edited.bin");
    CHECK_THAT(savedValue(sound, params::kClickHz), WithinAbs(5000.0, 1.0));
    CHECK_THAT(savedValue(sound, params::kAmpAttack), WithinAbs(2.0, 0.01));
    CHECK_THAT(savedValue(sound, params::kAmpDecay), WithinAbs(100.0, 0.5));
    CHECK_THAT(savedValue(sound, params::kAmpRelease), WithinAbs(500.0, 1.0));
    // The v2 output was at -6 dB, and v3 layers run at half the v2 level.
    CHECK_THAT(savedValue(sound, params::kOutput), WithinAbs(0.02, 0.01));
    CHECK_THAT(savedValue(sound, params::kCeiling), WithinAbs(-2.0, 0.05));
    CHECK_THAT(savedValue(sound, params::kReverbGate), WithinAbs(300.0, 1.0));
}

TEST_CASE("A v2 project keeps A4 as its root", "[state][legacy]") {
    CHECK(savedValue(readFixture("v2-session-default.bin"), params::kRootNote) == 69.0f);
}

TEST_CASE("Converted wires fall like the v2 wires", "[state][legacy]") {
    const auto sound = convert(legacySound({ { "tone_decay", 200.0f }, { "noise_decay", 266.0f }, { "noise_curve", -0.5f }, { "noise_hold", 0.0f },
                                             { "amp_decay", 184.0f }, { "amp_sustain", 0.34f }, { "amp_release", 140.0f } }));
    const LegacyShot shot{ 184.0f, 0.34f, 140.0f, 266.0f };
    CHECK(largestGap(sound, params::kWireDecay, params::kWireShape, [&](float ms) { return shot.at(ms) * std::exp(-3.5f * ms / 266.0f); }) < kCloseFall);
}

TEST_CASE("A straight v2 wire fall stays straighter than the others", "[state][legacy]") {
    const auto sound = convert(legacySound({ { "tone_decay", 600.0f }, { "noise_decay", 200.0f }, { "noise_curve", 1.0f }, { "noise_hold", 0.0f },
                                             { "amp_decay", 600.0f }, { "amp_sustain", 1.0f }, { "amp_release", 100.0f } }));
    const LegacyShot shot{ 600.0f, 1.0f, 100.0f, 600.0f };
    CHECK(largestGap(sound, params::kWireDecay, params::kWireShape, [&](float ms) { return shot.at(ms) * std::max(0.0f, 1.0f - ms / 200.0f); }) < 0.13f);
}

TEST_CASE("Converted wires end with the v2 hit", "[state][legacy]") {
    const auto sound = convert(legacySound({ { "tone_decay", 300.0f }, { "noise_attack", 20.0f }, { "noise_hold", 30.0f }, { "noise_decay", 200.0f },
                                             { "noise_curve", 0.0f }, { "amp_decay", 600.0f }, { "amp_sustain", 1.0f } }));
    // The hit lasts as long as its body, and the wires fall after their attack and hold.
    CHECK_THAT(savedValue(sound, params::kWireDecay), WithinAbs(250.0, 0.1));
}

TEST_CASE("A converted shell falls like the v2 shell", "[state][legacy]") {
    const auto snare = convert(legacySound({ { "voice_mode", 0.0f }, { "tone_decay", 200.0f }, { "noise_decay", 100.0f },
                                             { "amp_decay", 184.0f }, { "amp_sustain", 0.34f }, { "amp_release", 140.0f } }));
    const LegacyShot shot{ 184.0f, 0.34f, 140.0f, 200.0f };
    CHECK(largestGap(snare, params::kBodyDecay, params::kBodyShape, [&](float ms) { return shot.at(ms) * std::exp(-ms / 96.0f); }) < kCloseFall);
}

TEST_CASE("A converted shell follows a short v2 envelope", "[state][legacy]") {
    const auto snare = convert(legacySound({ { "voice_mode", 0.0f }, { "tone_decay", 400.0f }, { "noise_decay", 100.0f },
                                             { "amp_decay", 40.0f }, { "amp_sustain", 0.0f }, { "amp_release", 20.0f } }));
    const LegacyShot shot{ 40.0f, 0.0f, 20.0f, 400.0f };
    CHECK(largestGap(snare, params::kBodyDecay, params::kBodyShape, [&](float ms) { return shot.at(ms) * std::exp(-ms / 160.0f); }) < kCloseFall);
}

TEST_CASE("A converted bell rings through the whole v2 hit", "[state][legacy]") {
    const auto bell = convert(legacySound({ { "voice_mode", 2.0f }, { "tone_decay", 260.0f }, { "noise_decay", 40.0f },
                                            { "amp_decay", 239.0f }, { "amp_sustain", 0.58f }, { "amp_release", 182.0f } }));
    const LegacyShot shot{ 239.0f, 0.58f, 182.0f, 260.0f };
    CHECK(savedValue(bell, params::kBodyDecay) == 260.0f);
    CHECK(largestGap(bell, params::kBodyDecay, params::kBodyShape, [&](float ms) { return shot.at(ms) * std::exp(-ms / 247.0f); }) < 0.1f);
}

TEST_CASE("A converted rim keeps the short knock that v2 limited it to", "[state][legacy]") {
    const auto rim = convert(legacySound({ { "voice_mode", 3.0f }, { "tone_decay", 1200.0f }, { "amp_decay", 600.0f }, { "amp_sustain", 1.0f } }));
    const LegacyShot shot{ 600.0f, 1.0f, 180.0f, 1200.0f };
    CHECK(largestGap(rim, params::kBodyDecay, params::kBodyShape, [&](float ms) { return shot.at(ms) * std::exp(-ms / 55.0f); }) < kCloseFall);
}

TEST_CASE("A converted pitch dive starts as high and settles as slowly as v2", "[state][legacy]") {
    const auto sound = convert(legacySound({ { "tone_pitch_env", 24.0f }, { "tone_pitch_decay", 40.0f } }));
    CHECK_THAT(savedValue(sound, params::kSnapOctaves) + savedValue(sound, params::kSweepOctaves), WithinAbs(2.0, 0.001));
    CHECK(largestGap(sound, params::kSweepMs, params::kSweepShape, [](float ms) { return std::exp(-ms / 46.0f); }) < 0.01f);
}

TEST_CASE("A v2 sweep from below starts on the note", "[state][legacy]") {
    const auto sound = convert(legacySound({ { "tone_pitch_env", -12.0f } }));
    CHECK(savedValue(sound, params::kSnapOctaves) == 0.0f);
    CHECK(savedValue(sound, params::kSweepOctaves) == 0.0f);
}

TEST_CASE("A v2 sound that lacks a parameter plays its v2 default", "[state][legacy]") {
    ParameterRig rig;
    const auto defaults = legacyParameters();
    std::vector<LegacyValue> values;
    std::ranges::transform(defaults, std::back_inserter(values), [](const LegacyParameter& old) { return LegacyValue{ old.id.toRawUTF8(), old.initial }; });
    const auto complete = convert(legacySound(values));
    const auto empty = convert(legacySound({}));
    juce::StringArray wrong;
    std::ranges::for_each(rangedParameters(rig.host), [&](const juce::RangedAudioParameter* parameter) {
        const auto& id = parameter->paramID;
        const float fallback = parameter->convertFrom0to1(parameter->getDefaultValue());
        const float expected = complete.getChildWithProperty("id", id).getProperty("value", fallback);
        const float actual = empty.getChildWithProperty("id", id).getProperty("value", fallback);
        if (std::abs(expected - actual) > 1.0e-4f * std::max(1.0f, std::abs(expected))) wrong.add(id);
    });
    CHECK(wrong.joinIntoString(", ") == "");
}

TEST_CASE("A damaged v2 value does not reach the conversion", "[state][legacy]") {
    const auto sound = convert(legacySound({ { "tone_decay", std::numeric_limits<float>::quiet_NaN() } }));
    CHECK(std::isfinite(savedValue(sound, params::kBodyDecay)));
}

TEST_CASE("Locks and controllers of a v2 project stay on their controls", "[state][legacy]") {
    ParameterRig rig;
    ParameterRouting routing(rig.state);
    routing.restoreState(readFixture("v2-session-edited.bin"), true);
    CHECK(routing.isLocked(params::kBodyLevel));
    CHECK(routing.isLocked(params::kReverbMix));
    CHECK_FALSE(routing.isLocked(params::kWireLevel));
    CHECK(routing.assignment(params::kReverbMix) == 45);
}

TEST_CASE("The layer controllers of v2 become controllers on the layer levels", "[state][legacy]") {
    ParameterRig rig;
    ParameterRouting routing(rig.state);
    routing.restoreState(readFixture("v2-session-edited.bin"), true);
    CHECK(routing.assignment(params::kBodyLevel) == 30);
    CHECK(routing.assignment(params::kWireLevel) == ParameterRouting::kUnassigned);
    CHECK(routing.assignment(params::kClickLevel) == 22);
}

TEST_CASE("A lock and a controller follow a parameter to its new name", "[state][legacy]") {
    auto legacy = legacySound({});
    legacy.setProperty("locked_params", "tone_decay,output_gain", nullptr);
    juce::ValueTree mappings("MidiCcMappings");
    mappings.appendChild(juce::ValueTree("Mapping", { { "id", "click_freq" }, { "cc", 50 } }), nullptr);
    legacy.appendChild(mappings, nullptr);

    ParameterRig rig;
    ParameterRouting routing(rig.state);
    routing.restoreState(convert(legacy), true);
    CHECK(routing.isLocked(params::kBodyDecay));
    CHECK(routing.isLocked(params::kOutput));
    CHECK(routing.assignment(params::kClickHz) == 50);
}

TEST_CASE("The other compare slot of a v2 project is converted too", "[state][legacy]") {
    const auto project = readFixture("v2-session-edited.bin");
    CHECK(static_cast<int>(project["abSlot"]) == 0);
    const auto* other = project["abOther"].getBinaryData();
    REQUIRE(other != nullptr);
    const auto sound = state::read(other->getData(), other->getSize());
    REQUIRE(sound.isValid());
    CHECK(savedValue(sound, params::kBodyLevel) == 0.25f);
    CHECK(savedValue(sound, params::kRootNote) == 69.0f);
}

TEST_CASE("A v2 project that is open on slot B keeps slot A as the other one", "[state][legacy]") {
    auto legacy = legacySound({});
    legacy.setProperty("abActive", 1, nullptr);
    legacy.setProperty("abSlot0", legacySound({ { "tone_level", 0.25f } }).toXmlString(), nullptr);
    legacy.setProperty("abSlot1", legacySound({ { "tone_level", 0.75f } }).toXmlString(), nullptr);
    const auto project = convert(legacy);
    CHECK(static_cast<int>(project["abSlot"]) == 1);
    const auto* other = project["abOther"].getBinaryData();
    REQUIRE(other != nullptr);
    CHECK(savedValue(state::read(other->getData(), other->getSize()), params::kBodyLevel) == 0.25f);
}

TEST_CASE("A v2 sound from an older bank or by the user does not take a factory name", "[state][legacy]") {
    const auto nameWith = [](const char* property, int value) {
        auto legacy = legacySound({ { "preset", 12.0f } });
        legacy.removeProperty("presetName", nullptr);
        legacy.setProperty(property, value, nullptr);
        return state::readContext(convert(legacy)).presetName;
    };
    CHECK(nameWith("factoryBank", 2) == presets::factoryPresets()[12].name);
    CHECK(nameWith("factoryBank", 1).isEmpty());
    CHECK(nameWith("customSound", 1).isEmpty());
}

TEST_CASE("A converted project keeps its name and counts as edited", "[state][legacy]") {
    const auto project = readFixture("v2-session-default.bin");
    const auto context = state::readContext(project);
    CHECK(context.presetName == "Uplifting / Backbeat Snare");
    CHECK_FALSE(context.custom);
    CHECK(context.edited);
    CHECK(static_cast<int>(project["editorWidth"]) == 1080);
    CHECK(project.getChildWithName("OpenAMExtendedSettings").isValid());
}

TEST_CASE("A v2 preset file loads", "[state][legacy]") {
    const auto sound = readFixture("v2-user-preset.preset");
    CHECK_THAT(savedValue(sound, params::kBodyLevel), WithinAbs(0.9, 0.001));
    CHECK(savedValue(sound, params::kRootNote) == 69.0f);
}

TEST_CASE("A v3 sound comes back as it was saved", "[state]") {
    juce::ValueTree sound(state::kSoundTree);
    state::writeContext(sound, { .custom = true, .presetName = "Mine" });
    sound.appendChild(juce::ValueTree("PARAM", { { "id", params::kBodyLevel }, { "value", 0.4 } }), nullptr);
    const auto data = state::encode(sound);
    const auto restored = state::read(data.getData(), data.getSize());
    CHECK(restored.toXmlString() == sound.toXmlString());
}

TEST_CASE("Data without a sound reads as nothing", "[state]") {
    const juce::String text("not a sound");
    const juce::String otherPlugin("<openEDMKick stateVersion=\"3\"/>");
    CHECK_FALSE(state::read(text.toRawUTF8(), text.getNumBytesAsUTF8()).isValid());
    CHECK_FALSE(state::read(otherPlugin.toRawUTF8(), otherPlugin.getNumBytesAsUTF8()).isValid());
    CHECK_FALSE(state::read(nullptr, 0).isValid());
}

TEST_CASE("The name, program and edit marker of a sound survive a save", "[state][presets]") {
    juce::ValueTree sound(state::kSoundTree);
    state::writeContext(sound, { .program = 12, .custom = true, .presetName = "Mine", .edited = true, .attachment = nullptr });
    const auto data = state::encode(sound);
    const auto restored = state::readContext(state::read(data.getData(), data.getSize()));
    CHECK(restored.program == 12);
    CHECK(restored.custom);
    CHECK(restored.presetName == "Mine");
    CHECK(restored.edited);
    CHECK(restored.attachment == nullptr);
}

TEST_CASE("A factory sound finds its program by name", "[state][presets]") {
    juce::ValueTree sound(state::kSoundTree);
    state::writeContext(sound, { .program = 0, .presetName = presets::factoryPresets()[17].name });
    const auto restored = state::readContext(sound);
    CHECK(restored.program == 17);
    CHECK_FALSE(restored.custom);
}

TEST_CASE("A factory sound without a name takes the name of its program", "[state][presets]") {
    juce::ValueTree sound(state::kSoundTree);
    state::writeContext(sound, { .program = 17 });
    const auto restored = state::readContext(sound);
    CHECK(restored.presetName == presets::factoryPresets()[17].name);
    CHECK_FALSE(restored.custom);
}

TEST_CASE("A sound with a factory name that no longer exists becomes a custom sound", "[state][presets]") {
    juce::ValueTree sound(state::kSoundTree);
    state::writeContext(sound, { .program = 17, .presetName = "Gone / Retired Snare" });
    const auto restored = state::readContext(sound);
    CHECK(restored.custom);
    CHECK(restored.presetName == "Gone / Retired Snare");
}

TEST_CASE("A program number outside the factory bank is pulled into it", "[state][presets]") {
    juce::ValueTree sound(state::kSoundTree);
    state::writeContext(sound, { .program = 900, .custom = true });
    CHECK(state::readContext(sound).program == static_cast<int>(presets::factoryPresets().size()) - 1);
    state::writeContext(sound, { .program = -4, .custom = true });
    CHECK(state::readContext(sound).program == 0);
}

TEST_CASE("A frozen hit survives a save", "[state][freeze]") {
    juce::ValueTree sound(state::kSoundTree);
    state::writeContext(sound, { .attachment = std::make_shared<core::FrozenHit>(exampleHit()) });
    const auto data = state::encode(sound);
    const auto restored = frozenHitOf(state::read(data.getData(), data.getSize()));
    REQUIRE(restored != nullptr);
    CHECK(restored->sampleRate == 44100.0);
    CHECK(restored->stems == exampleHit().stems);
}

TEST_CASE("Samples that would break the effects load as silence or at a safe level", "[state][freeze]") {
    auto hit = exampleHit();
    hit.stems[1][0] = std::numeric_limits<float>::quiet_NaN();
    hit.stems[2][1] = std::numeric_limits<float>::infinity();
    hit.stems[3][0] = -1.0e20f;
    juce::ValueTree sound(state::kSoundTree);
    state::writeContext(sound, { .attachment = std::make_shared<core::FrozenHit>(hit) });
    const auto restored = frozenHitOf(sound);
    REQUIRE(restored != nullptr);
    CHECK(restored->stems[1][0] == 0.0f);
    CHECK(restored->stems[2][1] == 0.0f);
    CHECK(restored->stems[2][2] == 0.25f);
    CHECK(restored->stems[3][0] == -8.0f);
}

TEST_CASE("A sound without a usable frozen hit has none", "[state][freeze]") {
    juce::ValueTree sound(state::kSoundTree);
    CHECK(frozenHitOf(sound) == nullptr);
    state::writeContext(sound, { .attachment = std::make_shared<core::FrozenHit>(exampleHit()) });
    REQUIRE(frozenHitOf(sound) != nullptr);
    sound.getChildWithName("FrozenHit").setProperty("rate", 0.0, nullptr);
    CHECK(frozenHitOf(sound) == nullptr);
    sound.getChildWithName("FrozenHit").setProperty("rate", 44100.0, nullptr);
    sound.getChildWithName("FrozenHit").setProperty("samples", juce::MemoryBlock("odd", 3), nullptr);
    CHECK(frozenHitOf(sound) == nullptr);
}

TEST_CASE("A hit that v2 froze plays at its old level", "[state][legacy][freeze]") {
    auto legacy = legacySound({ { "voice_mode", 2.0f }, { "tone_level", 0.5f }, { "noise_level", 1.0f }, { "click_level", 0.25f } });
    legacy.setProperty("locked_wav_bank", legacyBank(32, 3), nullptr);
    const auto sound = convert(legacy);
    const auto hit = frozenHitOf(sound);
    REQUIRE(hit != nullptr);
    CHECK(hit->sampleRate == 44100.0);

    core::EngineSettings settings;
    std::ranges::for_each(params::engineBindings(), [&](const params::Binding& binding) {
        const auto saved = sound.getChildWithProperty("id", binding.id);
        if (saved.isValid()) binding.apply(settings, saved["value"]);
    });
    // The bell is the third drum, so its body starts at channel 18.
    const float output = settings.effects.outputGain;
    CHECK_THAT(hit->stems[0][2] * settings.layers[0].level * output, WithinAbs(0.18, 1.0e-5));
    CHECK_THAT(hit->stems[1][2] * settings.layers[0].level * output, WithinAbs(0.19, 1.0e-5));
    CHECK_THAT(hit->stems[2][2] * settings.layers[1].level * output, WithinAbs(0.20, 1.0e-5));
    CHECK_THAT(hit->stems[5][2] * settings.layers[2].level * output, WithinAbs(0.23, 1.0e-5));
}

TEST_CASE("A frozen layer at level zero stays silent", "[state][legacy][freeze]") {
    auto legacy = legacySound({ { "tone_level", 0.0f } });
    legacy.setProperty("locked_wav_bank", legacyBank(32, 3), nullptr);
    const auto hit = frozenHitOf(convert(legacy));
    REQUIRE(hit != nullptr);
    CHECK(hit->stems[0][1] == 0.0f);
    CHECK(hit->stems[2][1] > 0.0f);
}

TEST_CASE("Older frozen hits without separate layers are left out", "[state][legacy][freeze]") {
    auto legacy = legacySound({ { "lock_in", 1.0f } });
    legacy.setProperty("locked_wav_bank", legacyBank(2, 3), nullptr);
    CHECK(frozenHitOf(convert(legacy)) == nullptr);
}

TEST_CASE("A frozen hit that is not audio is left out", "[state][legacy][freeze]") {
    auto legacy = legacySound({});
    legacy.setProperty("locked_wav_bank", juce::MemoryBlock("no audio", 8).toBase64Encoding(), nullptr);
    CHECK(frozenHitOf(convert(legacy)) == nullptr);
}

TEST_CASE("A frozen hit that claims more audio than it holds is left out", "[state][legacy][freeze]") {
    auto legacy = legacySound({});
    juce::MemoryBlock bank;
    REQUIRE(bank.fromBase64Encoding(legacyBank(32, 3)));
    bank.setSize(60);
    legacy.setProperty("locked_wav_bank", bank.toBase64Encoding(), nullptr);
    CHECK(frozenHitOf(convert(legacy)) == nullptr);
}

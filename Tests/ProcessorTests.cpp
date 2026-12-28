#include "AudioProbe.h"
#include "Presets.h"
#include "ProcessorRig.h"
#include "SoundState.h"

#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <cstdlib>
#include <juce_audio_formats/juce_audio_formats.h>
#include <limits>
#include <new>

namespace {
// While this points at a counter, it counts the allocations of the thread.
thread_local size_t* allocationCount = nullptr;
} // namespace

void* operator new(std::size_t bytes) {
    if (allocationCount != nullptr) ++*allocationCount;
    if (auto* memory = std::malloc(std::max<size_t>(bytes, 1))) return memory;
    throw std::bad_alloc();
}
void* operator new[](std::size_t bytes) { return ::operator new(bytes); }
void operator delete(void* memory) noexcept { std::free(memory); }
void operator delete[](void* memory) noexcept { std::free(memory); }
void operator delete(void* memory, std::size_t) noexcept { std::free(memory); }
void operator delete[](void* memory, std::size_t) noexcept { std::free(memory); }

using namespace opensmacker;
using namespace opensmacker::test;
using Catch::Matchers::WithinAbs;
using Catch::Matchers::WithinRel;

namespace {

// The default Root is A2, which plays at C3.
constexpr int kRootKey = core::kBaseKey;
constexpr double kRootHz = 220.0;
constexpr int kReverseBeatEnd = 1;
constexpr int kReverseBeatFour = 2;

[[nodiscard]] std::span<const float> side(const juce::AudioBuffer<float>& audio, int channel) {
    return { audio.getReadPointer(channel), static_cast<size_t>(audio.getNumSamples()) };
}

// Moves every parameter to another value.
void moveEverything(OpenSmackerProcessor& processor) {
    std::ranges::for_each(rangedParameters(processor), [](juce::RangedAudioParameter* parameter) {
        const float step = 1.0f / static_cast<float>(std::clamp(parameter->getNumSteps() - 1, 1, 4));
        const float next = parameter->getValue() + step;
        parameter->setValueNotifyingHost(next > 1.0f ? 0.0f : next);
    });
}

[[nodiscard]] juce::ValueTree savedTree(ProcessorRig& rig) {
    const auto data = rig.save();
    return state::read(data.getData(), data.getSize());
}

// By hand, which is one undo step.
void turnBodyLevel(ProcessorRig& rig, float value) { editParameter(parameterIn(rig.processor.parameters, params::kBodyLevel), value); }

} // namespace

TEST_CASE("The plugin has a stereo output and three layer outputs that start off", "[processor][buses]") {
    ProcessorRig rig;
    REQUIRE(rig.processor.getBusCount(false) == 4);
    CHECK(rig.processor.getBusCount(true) == 0);
    CHECK(rig.processor.getBus(false, 0)->isEnabled());
    CHECK(rig.processor.getBus(false, 1)->getName() == "Body");
    CHECK_FALSE(rig.processor.getBus(false, 1)->isEnabled());
    CHECK(rig.processor.getBus(false, 2)->getName() == "Wires");
    CHECK_FALSE(rig.processor.getBus(false, 2)->isEnabled());
    CHECK(rig.processor.getBus(false, 3)->getName() == "Transient");
    CHECK_FALSE(rig.processor.getBus(false, 3)->isEnabled());
}

TEST_CASE("The main output is mono or stereo and a layer output is stereo or off", "[processor][buses]") {
    ProcessorRig rig;
    const auto stereo = juce::AudioChannelSet::stereo();
    const auto mono = juce::AudioChannelSet::mono();
    const auto off = juce::AudioChannelSet::disabled();
    const auto accepts = [&rig](const juce::Array<juce::AudioChannelSet>& outputs) {
        juce::AudioProcessor::BusesLayout layout;
        layout.outputBuses = outputs;
        return rig.processor.checkBusesLayoutSupported(layout);
    };
    CHECK(accepts({ stereo, off, off, off }));
    CHECK(accepts({ mono, off, off, off }));
    CHECK(accepts({ stereo, stereo, off, stereo }));
    CHECK_FALSE(accepts({ stereo, mono, off, off }));
    CHECK_FALSE(accepts({ off, stereo, off, off }));
    CHECK_FALSE(accepts({ juce::AudioChannelSet::create5point1(), off, off, off }));
}

TEST_CASE("Each layer output carries its own layer", "[processor][buses]") {
    ProcessorRig rig;
    REQUIRE(rig.processor.enableAllBuses());
    rig.set(params::kWireLevel, 0.0f);
    const auto audio = rig.play(4800, { { noteOn(kRootKey) } }, 8);
    CHECK(probe::peak(side(audio, 0)) > 0.05f);
    CHECK(probe::peak(side(audio, 2)) > 0.05f);
    CHECK(probe::peak(side(audio, 3)) > 0.05f);
    CHECK(probe::peak(side(audio, 4)) == 0.0f);
    CHECK(probe::peak(side(audio, 6)) > 0.01f);
}

TEST_CASE("A mono output hears both sides of the hit", "[processor][buses]") {
    ProcessorRig stereo;
    ProcessorRig mono;
    juce::AudioProcessor::BusesLayout layout;
    layout.outputBuses = { juce::AudioChannelSet::mono(), juce::AudioChannelSet::disabled(), juce::AudioChannelSet::disabled(), juce::AudioChannelSet::disabled() };
    REQUIRE(mono.processor.setBusesLayout(layout));
    const auto both = stereo.play(4800, { { noteOn(kRootKey) } });
    const auto single = mono.play(4800, { { noteOn(kRootKey) } }, 1);
    std::vector<float> difference(4800);
    std::ranges::transform(std::views::iota(0, 4800), difference.begin(), [&](int index) {
        return 0.5f * (both.getSample(0, index) + both.getSample(1, index)) - single.getSample(0, index);
    });
    CHECK(probe::peak(side(single, 0)) > 0.1f);
    CHECK(probe::peak(difference) < 1.0e-5f);
}

TEST_CASE("A host may send fewer channels and longer blocks than it announced", "[processor][buses]") {
    ProcessorRig rig;
    REQUIRE(rig.processor.enableAllBuses());
    CHECK(probe::peak(side(rig.play(8192, { { noteOn(kRootKey) } }, 1), 0)) > 0.1f);
    CHECK(probe::peak(side(rig.play(8192, { { noteOn(kRootKey) } }, 2), 1)) > 0.1f);
    CHECK(rig.play(0, { { noteOn(kRootKey) } }).getNumSamples() == 0);
}

TEST_CASE("A long mono block renders without allocating and keeps its hits on their sample", "[processor][buses][realtime]") {
    // The rig prepares for 512 samples. The second hit lands in the tenth part of the long block.
    ProcessorRig whole;
    ProcessorRig parts;
    const std::vector<TimedMessage> hits{ { noteOn(kRootKey), 0 }, { noteOn(kRootKey), 5000 } };
    juce::AudioBuffer<float> audio(1, 8192);
    juce::MidiBuffer midi;
    std::ranges::for_each(hits, [&midi](const TimedMessage& timed) { midi.addEvent(timed.message, timed.sample); });
    size_t count = 0;
    allocationCount = &count;
    whole.processor.processBlock(audio, midi);
    allocationCount = nullptr;
    CHECK(count == 0);

    std::vector<float> reference;
    std::ranges::for_each(std::views::iota(0, 16), [&](int block) {
        std::vector<TimedMessage> inBlock;
        std::ranges::for_each(hits, [&](const TimedMessage& timed) {
            if (timed.sample / 512 == block) inBlock.push_back({ timed.message, timed.sample % 512 });
        });
        const auto part = parts.play(512, inBlock, 1);
        reference.insert(reference.end(), part.getReadPointer(0), part.getReadPointer(0) + 512);
    });
    std::vector<float> difference(8192);
    std::ranges::transform(std::views::iota(0, 8192), difference.begin(), [&](int index) {
        return audio.getSample(0, index) - reference[static_cast<size_t>(index)];
    });
    CHECK(probe::peak(side(audio, 0).subspan(5000)) > 0.1f);
    CHECK(probe::peak(difference) < 1.0e-5f);
}

TEST_CASE("A running host invents no notes", "[processor][midi]") {
    ProcessorRig rig;
    rig.startHost(0.0);
    CHECK(probe::peak(side(rig.play(48000), 0)) == 0.0f);
    CHECK(probe::peak(side(rig.play(4800, { { noteOn(kRootKey) } }), 0)) > 0.1f);
}

TEST_CASE("Processing allocates nothing", "[processor][realtime]") {
    ProcessorRig rig;
    REQUIRE(rig.processor.enableAllBuses());
    rig.set(params::kRollEnabled, 1.0f);
    rig.set(params::kFreeze, 1.0f);
    rig.set(params::kReverseMode, kReverseBeatEnd);
    rig.set(params::kEchoMix, 0.5f);
    rig.set(params::kReverbMix, 0.5f);
    rig.set(params::kCompMix, 1.0f);
    rig.processor.runPendingWork();
    rig.processor.routing().assignCc(params::kBodyLevel, 40);
    rig.processor.routing().assignCc("nextPreset", 41);
    rig.processor.routing().assignCc("audition", 42);
    constexpr double kBeatsPerBlock = 512.0 / 24000.0;
    const std::array<juce::uint8, 12> sysEx{};
    juce::MidiBuffer midi;
    midi.addEvent(noteOn(60), 0);
    midi.addEvent(controller(40, 90), 10);
    midi.addEvent(controller(41, 127), 11);
    midi.addEvent(controller(42, 127), 12);
    midi.addEvent(juce::MidiMessage::pitchWheel(1, 9000), 13);
    midi.addEvent(juce::MidiMessage::channelPressureChange(1, 90), 14);
    midi.addEvent(juce::MidiMessage::programChange(1, 3), 15);
    midi.addEvent(juce::MidiMessage::createSysExMessage(sysEx.data(), 12), 16);
    midi.addEvent(controller(121, 0), 17);
    midi.addEvent(juce::MidiMessage::noteOff(1, 60), 300);
    juce::AudioBuffer<float> audio(8, 512);
    size_t count = 0;
    allocationCount = &count;
    std::ranges::for_each(std::views::iota(0, 20), [&](int block) {
        rig.startHost(block * kBeatsPerBlock);
        rig.processor.processBlock(audio, midi);
    });
    allocationCount = nullptr;
    CHECK(count == 0);
    CHECK(probe::peak(side(audio, 0)) > 0.0f);
}

TEST_CASE("An assigned controller acts at its sample and leaves the host value alone", "[processor][midi]") {
    ProcessorRig rig;
    rig.makeTom();
    rig.processor.routing().assignCc(params::kOutput, 40);
    const float before = rig.value(params::kOutput);
    const auto audio = rig.play(19200, { { noteOn(kRootKey) }, { controller(40, 0), 9600 } });
    const float loud = probe::rms(side(audio, 0).subspan(4800, 4000));
    const float quiet = probe::rms(side(audio, 0).subspan(12000, 4000));
    CHECK(loud > 0.05f);
    CHECK(quiet < loud * 0.1f);
    CHECK(rig.value(params::kOutput) == before);
}

TEST_CASE("Reset All Controllers gives assigned controls their host values back", "[processor][midi]") {
    ProcessorRig rig;
    rig.makeTom();
    rig.processor.routing().assignCc(params::kOutput, 40);
    const auto audio = rig.play(19200, { { controller(40, 0) }, { noteOn(kRootKey) }, { controller(121, 0), 9600 } });
    const float held = probe::rms(side(audio, 0).subspan(4800, 4000));
    const float restored = probe::rms(side(audio, 0).subspan(12000, 4000));
    CHECK(restored > 0.05f);
    CHECK(held < restored * 0.3f);
    CHECK_FALSE(rig.processor.routing().isOverridden(params::kOutput));
}

TEST_CASE("A loaded sound ends what a controller holds, even with the same value", "[processor][midi]") {
    ProcessorRig rig;
    rig.processor.routing().assignCc(params::kBodyLevel, 40);
    rig.processor.copyPatch();
    rig.play(512, { { controller(40, 0) } });
    REQUIRE(rig.processor.routing().isOverridden(params::kBodyLevel));
    REQUIRE(rig.processor.pastePatch());
    CHECK_FALSE(rig.processor.routing().isOverridden(params::kBodyLevel));
}

TEST_CASE("The volume controller leaves the volume alone while a control uses it", "[processor][midi]") {
    ProcessorRig rig;
    rig.makeTom();
    rig.processor.routing().assignCc(params::kWireLevel, 7);
    CHECK(probe::peak(side(rig.play(4800, { { controller(7, 0) }, { noteOn(kRootKey) } }), 0)) > 0.1f);
}

TEST_CASE("Panic silences a held note and gives controls their host values back", "[processor][midi]") {
    ProcessorRig rig;
    rig.makeTom();
    rig.set(params::kAmpEnabled, 1.0f);
    rig.set(params::kAmpSustain, 1.0f);
    rig.processor.routing().assignCc(params::kBodyLevel, 40);
    rig.play(4800, { { noteOn(kRootKey) }, { controller(40, 127) } });
    rig.processor.triggerPanic();
    CHECK(probe::peak(side(rig.play(4800), 0)) == 0.0f);
    CHECK_FALSE(rig.processor.routing().isOverridden(params::kBodyLevel));
}

TEST_CASE("The MIDI settings reach the sound", "[processor][midi]") {
    ProcessorRig rig;
    rig.makeTom();
    auto settings = rig.processor.extendedSettings();
    settings.rt.midiChannelFilter = 2;
    settings.rt.masterTuneA4Hz = 445.0;
    settings.rt.masterTuneCents = 100.0;
    rig.processor.applyExtendedSettings(settings);
    CHECK(probe::peak(side(rig.play(4800, { { noteOn(kRootKey) } }), 0)) == 0.0f);
    const auto audio = rig.play(48000, { { juce::MidiMessage::noteOn(2, kRootKey, 1.0f) } });
    // A3 at 445 / 2 Hz, one semitone up.
    CHECK_THAT(probe::crossingHz(side(audio, 0).subspan(9600, 19200), kRate), WithinRel(235.73, 0.002));
}

TEST_CASE("Without a host the beat runs at Tempo", "[processor][clock]") {
    ProcessorRig rig;
    rig.set(params::kTempoBpm, 120.0f);
    rig.play(6000);
    CHECK_THAT(rig.processor.displayBeatPhase.load(), WithinAbs(0.25, 0.0001));
    rig.play(24000);
    CHECK_THAT(rig.processor.displayBeatPhase.load(), WithinAbs(0.25, 0.0001));
}

TEST_CASE("A host position without a tempo counts as no host", "[processor][clock]") {
    ProcessorRig rig;
    rig.set(params::kTempoBpm, 120.0f);
    rig.host.position.setTimeInSamples(juce::int64{ 0 });
    rig.processor.setPlayHead(&rig.host);
    rig.play(6000);
    CHECK_THAT(rig.processor.displayBeatPhase.load(), WithinAbs(0.25, 0.0001));
}

TEST_CASE("With Host Sync the beat follows the host", "[processor][clock]") {
    ProcessorRig rig;
    rig.set(params::kClockSync, 1.0f);
    rig.set(params::kTempoBpm, 120.0f);
    rig.startHost(8.5, 60.0);
    rig.play(4800);
    CHECK_THAT(rig.processor.displayBeatPhase.load(), WithinAbs(0.6, 0.0001));
    rig.startHost(-0.75, 60.0);
    rig.play(4800);
    CHECK_THAT(rig.processor.displayBeatPhase.load(), WithinAbs(0.35, 0.0001));
}

TEST_CASE("Without Host Sync the beat runs at Tempo while the host plays", "[processor][clock]") {
    ProcessorRig rig;
    rig.set(params::kClockSync, 0.0f);
    rig.set(params::kTempoBpm, 120.0f);
    rig.startHost(8.5, 60.0);
    rig.play(6000);
    CHECK_THAT(rig.processor.displayBeatPhase.load(), WithinAbs(0.25, 0.0001));
}

TEST_CASE("The beat rests while the host is stopped", "[processor][clock]") {
    ProcessorRig rig;
    rig.startHost(8.5);
    rig.play(4800);
    rig.host.position.setIsPlaying(false);
    rig.play(4800);
    CHECK(rig.processor.displayBeatPhase.load() == OpenSmackerProcessor::kRestingPhase);
}

TEST_CASE("The host meter decides which beat ends the bar", "[processor][clock]") {
    // Beat 4 Auto reverses only a hit on the last beat, so that hit starts quietly.
    const auto startOnBeatThree = [](int numerator, float ownSignature) {
        ProcessorRig rig;
        rig.makeTom();
        rig.set(params::kReverseMode, kReverseBeatFour);
        rig.set(params::kTimeSignature, ownSignature);
        rig.startHost(2.0);
        rig.host.position.setTimeSignature(juce::AudioPlayHead::TimeSignature{ numerator, 4 });
        return probe::peak(side(rig.play(2400, { { noteOn(kRootKey) } }), 0));
    };
    constexpr float kFourFour = 0.0f;
    constexpr float kThreeFour = 1.0f;
    const float forward = startOnBeatThree(4, kFourFour);
    CHECK(forward > 0.1f);
    CHECK(startOnBeatThree(3, kFourFour) < forward * 0.3f);
    CHECK(startOnBeatThree(4, kThreeFour) < forward * 0.3f);
}

TEST_CASE("The peak waits until the meter takes it", "[processor][display]") {
    ProcessorRig rig;
    const float loudest = rig.play(4800, { { noteOn(kRootKey) } }).getMagnitude(0, 4800);
    rig.play(48000);
    CHECK(rig.processor.displayPeak.exchange(0.0f) == loudest);
    rig.play(48000);
    CHECK(rig.processor.displayPeak.load() < loudest * 0.01f);
}

TEST_CASE("An audition shows C3 at the pitch of Root", "[processor][display]") {
    ProcessorRig rig;
    rig.set(params::kRootNote, 45.0f);
    CHECK(rig.processor.currentHit().strike.note == core::kBaseKey);
    rig.play(512, { { noteOn(64, 0.5f) } });
    CHECK(rig.processor.currentHit().strike.note == 64);
    CHECK_THAT(rig.processor.currentHit().strike.velocity, WithinAbs(0.5, 0.01));
    rig.processor.triggerAudition();
    CHECK(probe::peak(side(rig.play(4800), 0)) > 0.1f);
    const auto hit = rig.processor.currentHit();
    CHECK(hit.strike.note == core::kBaseKey);
    CHECK_THAT(core::trackedFrequencyHz(hit.strike.note, hit.settings), WithinRel(110.0, 1.0e-9));
}

TEST_CASE("The host learns how long the tail still is", "[processor]") {
    ProcessorRig rig;
    CHECK(rig.processor.getTailLengthSeconds() == 0.0);
    rig.play(512, { { noteOn(kRootKey) } });
    CHECK(rig.processor.getTailLengthSeconds() > 0.05);
    rig.play(480000);
    CHECK(rig.processor.getTailLengthSeconds() == 0.0);
}

TEST_CASE("A bypassed plugin is silent and still hears the key go up", "[processor]") {
    ProcessorRig rig;
    rig.makeTom();
    rig.set(params::kAmpEnabled, 1.0f);
    rig.set(params::kAmpSustain, 1.0f);
    rig.set(params::kAmpRelease, 10.0f);
    rig.play(4800, { { noteOn(kRootKey) } });
    juce::AudioBuffer<float> audio(2, 4800);
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::noteOff(1, kRootKey), 0);
    rig.processor.processBlockBypassed(audio, midi);
    CHECK(audio.getMagnitude(0, 4800) == 0.0f);
    CHECK(rig.processor.displayPeak.load() == 0.0f);
    CHECK(probe::peak(side(rig.play(4800), 0)) == 0.0f);
}

TEST_CASE("Every program loads its factory preset", "[processor][programs]") {
    ProcessorRig rig;
    const auto& factory = presets::factoryPresets();
    REQUIRE(rig.processor.getNumPrograms() == static_cast<int>(factory.size()));
    juce::StringArray wrong;
    std::ranges::for_each(std::views::iota(0, rig.processor.getNumPrograms()), [&](int index) {
        rig.processor.setCurrentProgram(index);
        const auto& preset = factory[static_cast<size_t>(index)];
        const auto root = std::ranges::find_if(preset.values, [](const auto& saved) { return juce::String(saved.first) == params::kRootNote; });
        const bool isLoaded = rig.processor.getCurrentProgram() == index && rig.processor.presetDisplayName() == preset.name
            && rig.processor.getProgramName(index) == preset.name && rig.value(params::kRootNote) == root->second;
        if (!isLoaded) wrong.add(preset.name);
    });
    CHECK(wrong.joinIntoString(", ") == "");
}

TEST_CASE("The plugin starts with the first preset and nothing to undo", "[processor][programs]") {
    ProcessorRig rig;
    CHECK(rig.processor.getCurrentProgram() == 0);
    CHECK(rig.processor.presetDisplayName() == presets::factoryPresets().front().name);
    CHECK_FALSE(rig.processor.canUndo());
}

TEST_CASE("A program number that does not exist changes nothing", "[processor][programs]") {
    ProcessorRig rig;
    rig.processor.setCurrentProgram(5);
    rig.processor.setCurrentProgram(-1);
    rig.processor.setCurrentProgram(rig.processor.getNumPrograms());
    CHECK(rig.processor.getCurrentProgram() == 5);
    CHECK(rig.processor.getProgramName(-1).isEmpty());
}

TEST_CASE("An edit puts a star after the preset name", "[processor][programs]") {
    ProcessorRig rig;
    const auto name = rig.processor.presetDisplayName();
    rig.set(params::kBodyLevel, 0.1f);
    CHECK(rig.processor.presetDisplayName() == name + " *");
    CHECK(rig.processor.presetName() == name);
    rig.processor.setCurrentProgram(0);
    CHECK(rig.processor.presetDisplayName() == name);
}

TEST_CASE("A Program Change loads its preset and lets go of held controllers", "[processor][programs][midi]") {
    ProcessorRig rig;
    rig.processor.routing().setLocked(params::kBodyLevel, true);
    rig.processor.routing().assignCc(params::kBodyLevel, 40);
    rig.play(512, { { controller(40, 0) }, { juce::MidiMessage::programChange(1, 12) } });
    REQUIRE(rig.processor.getCurrentProgram() == 0);
    rig.processor.runPendingWork();
    CHECK(rig.processor.getCurrentProgram() == 12);
    CHECK_FALSE(rig.processor.routing().isOverridden(params::kBodyLevel));
}

TEST_CASE("A project brings every value back", "[processor][state]") {
    ProcessorRig source;
    moveEverything(source.processor);
    source.set(params::kFreeze, 0.0f);
    const auto saved = source.save();
    ProcessorRig restored;
    const auto fresh = hostValues(restored.processor);
    restored.load(saved);
    CHECK(hostValues(restored.processor) == hostValues(source.processor));
    CHECK(hostValues(restored.processor) != fresh);
}

TEST_CASE("A project brings locks, controllers, settings and the window size back", "[processor][state]") {
    ProcessorRig source;
    source.processor.routing().setLocked(params::kBodyLevel, true);
    source.processor.routing().assignCc(params::kWireLevel, 40);
    source.processor.routing().assignCc("panic", 41);
    auto settings = source.processor.extendedSettings();
    settings.rt.velocityCurve = 0.5f;
    settings.rt.zeroLatencyMode = true;
    source.processor.applyExtendedSettings(settings);
    source.processor.setEditorSize(1200, 800);

    ProcessorRig restored;
    restored.load(source.save());
    CHECK(restored.processor.routing().isLocked(params::kBodyLevel));
    CHECK(restored.processor.routing().assignment(params::kWireLevel) == 40);
    CHECK(restored.processor.routing().assignment("panic") == 41);
    CHECK(restored.processor.extendedSettings().rt.velocityCurve == 0.5f);
    CHECK(restored.processor.getLatencySamples() == 0);
    CHECK(restored.processor.editorWidth() == 1200);
    CHECK(restored.processor.editorHeight() == 800);
}

TEST_CASE("A project brings the preset name and its star back", "[processor][state]") {
    ProcessorRig source;
    source.processor.setCurrentProgram(12);
    source.set(params::kBodyLevel, 0.1f);
    ProcessorRig restored;
    restored.load(source.save());
    CHECK(restored.processor.getCurrentProgram() == 12);
    CHECK(restored.processor.presetDisplayName() == juce::String(presets::factoryPresets()[12].name) + " *");
}

TEST_CASE("Damaged data leaves the sound alone", "[processor][state]") {
    ProcessorRig rig;
    rig.processor.setCurrentProgram(7);
    const auto before = hostValues(rig.processor);
    const juce::MemoryBlock text("not a project", 13);
    rig.load(text);
    rig.processor.setStateInformation(nullptr, 0);
    rig.processor.setStateInformation(text.getData(), -1);
    CHECK(hostValues(rig.processor) == before);
    CHECK(rig.processor.getCurrentProgram() == 7);
}

TEST_CASE("A saved value that is not a number loads as the default", "[processor][state]") {
    ProcessorRig rig;
    auto project = savedTree(rig);
    project.getChildWithProperty("id", params::kBodyLevel).setProperty("value", "nan", nullptr);
    project.getChildWithProperty("id", params::kWireLevel).setProperty("value", std::numeric_limits<double>::infinity(), nullptr);
    rig.set(params::kBodyLevel, 0.1f);
    rig.load(state::encode(project));
    ProcessorRig fresh;
    fresh.processor.initPatch();
    CHECK(rig.value(params::kWireLevel) == fresh.value(params::kWireLevel));
    CHECK(std::isfinite(rig.value(params::kBodyLevel)));
}

TEST_CASE("A v2 project loads with its name, locks and controllers", "[processor][state][legacy]") {
    ProcessorRig rig;
    rig.load(fixtureData("v2-session-edited.bin"));
    CHECK(rig.value(params::kRootNote) == 69.0f);
    CHECK(rig.processor.routing().isLocked(params::kReverbMix));
    CHECK(rig.processor.routing().assignment(params::kReverbMix) == 45);
    CHECK(rig.processor.presetDisplayName().endsWith(" *"));
    CHECK(probe::peak(side(rig.play(4800, { { noteOn(69) } }), 0)) > 0.01f);
}

TEST_CASE("A v2 project is saved again as a clean v3 project", "[processor][state][legacy]") {
    ProcessorRig rig;
    rig.load(fixtureData("v2-session-edited.bin"));
    const auto project = savedTree(rig);
    juce::StringArray unknown;
    std::ranges::for_each(std::views::iota(0, project.getNumChildren()), [&](int index) {
        const auto child = project.getChild(index);
        if (child.hasType("PARAM") && rig.processor.parameters.getParameter(child["id"].toString()) == nullptr) unknown.add(child["id"].toString());
    });
    CHECK(unknown.joinIntoString(", ") == "");
    CHECK_FALSE(project.hasProperty("locked_params"));
    CHECK_FALSE(project.getChildWithName("MidiCcMappings").isValid());
}

TEST_CASE("Both compare slots of a project come back", "[processor][state][compare]") {
    ProcessorRig source;
    source.processor.setCurrentProgram(3);
    source.processor.selectAbSlot(1);
    source.processor.setCurrentProgram(4);
    ProcessorRig restored;
    restored.load(source.save());
    CHECK(restored.processor.abSlot() == 1);
    CHECK(restored.processor.getCurrentProgram() == 4);
    restored.processor.selectAbSlot(0);
    CHECK(restored.processor.getCurrentProgram() == 3);
}

TEST_CASE("A project with one sound has it in both compare slots", "[processor][state][compare]") {
    ProcessorRig source;
    source.processor.setCurrentProgram(9);
    auto project = savedTree(source);
    project.removeProperty("abOther", nullptr);
    ProcessorRig restored;
    restored.load(state::encode(project));
    restored.processor.selectAbSlot(1);
    CHECK(restored.processor.getCurrentProgram() == 9);
}

TEST_CASE("A compare slot keeps its sound, name and locks", "[processor][compare]") {
    ProcessorRig rig;
    rig.processor.setCurrentProgram(3);
    rig.processor.routing().setLocked(params::kBodyLevel, true);
    const auto first = hostValues(rig.processor);
    rig.processor.selectAbSlot(1);
    rig.processor.routing().setLocked(params::kBodyLevel, false);
    rig.processor.setCurrentProgram(4);
    REQUIRE(hostValues(rig.processor) != first);
    rig.processor.selectAbSlot(0);
    CHECK(hostValues(rig.processor) == first);
    CHECK(rig.processor.presetDisplayName() == presets::factoryPresets()[3].name);
    CHECK(rig.processor.routing().isLocked(params::kBodyLevel));
}

TEST_CASE("Copying a compare slot works in both directions", "[processor][compare]") {
    ProcessorRig rig;
    rig.processor.setCurrentProgram(3);
    rig.processor.copyAbSlot(true);
    rig.processor.setCurrentProgram(4);
    rig.processor.selectAbSlot(1);
    CHECK(rig.processor.getCurrentProgram() == 3);
    rig.processor.setCurrentProgram(5);
    rig.processor.selectAbSlot(0);
    rig.processor.copyAbSlot(false);
    CHECK(rig.processor.abSlot() == 0);
    CHECK(rig.processor.getCurrentProgram() == 5);
}

TEST_CASE("Assigned controllers do not change with the compare slot", "[processor][compare][midi]") {
    ProcessorRig rig;
    rig.processor.selectAbSlot(1);
    rig.processor.routing().assignCc(params::kBodyLevel, 40);
    rig.processor.selectAbSlot(0);
    CHECK(rig.processor.routing().assignment(params::kBodyLevel) == 40);
}

TEST_CASE("A locked control keeps its value through every kind of preset", "[processor][locks]") {
    ProcessorRig other;
    other.set(params::kBodyLevel, 0.9f);
    const auto sound = other.processor.captureSound();

    ProcessorRig rig;
    rig.set(params::kBodyLevel, 0.123f);
    const float locked = rig.value(params::kBodyLevel);
    rig.processor.routing().setLocked(params::kBodyLevel, true);
    rig.processor.setCurrentProgram(8);
    CHECK(rig.value(params::kBodyLevel) == locked);
    rig.processor.initPatch();
    CHECK(rig.value(params::kBodyLevel) == locked);
    rig.processor.mutatePatch(1.0f);
    CHECK(rig.value(params::kBodyLevel) == locked);
    CHECK(rig.processor.applySound(sound, "Other"));
    CHECK(rig.value(params::kBodyLevel) == locked);
    CHECK(rig.processor.routing().isLocked(params::kBodyLevel));
}

TEST_CASE("A preset brings no locks", "[processor][locks]") {
    ProcessorRig other;
    other.processor.routing().setLocked(params::kBodyLevel, true);
    ProcessorRig rig;
    REQUIRE(rig.processor.applySound(other.processor.captureSound(), "Other"));
    CHECK_FALSE(rig.processor.routing().isLocked(params::kBodyLevel));
}

TEST_CASE("Freeze keeps the hit while the sound under it changes", "[processor][freeze]") {
    ProcessorRig rig;
    rig.set(params::kFreeze, 1.0f);
    rig.processor.runPendingWork();
    const auto frozen = rig.processor.currentHit().render();
    REQUIRE_FALSE(frozen[0].empty());
    rig.set(params::kBodyDecay, 2000.0f);
    rig.set(params::kVoiceMode, 2.0f);
    CHECK(rig.processor.currentHit().render() == frozen);
    rig.set(params::kFreeze, 0.0f);
    rig.processor.runPendingWork();
    CHECK(rig.processor.currentHit().render() != frozen);
}

TEST_CASE("Freeze reaches the audio", "[processor][freeze]") {
    ProcessorRig rig;
    rig.makeTom();
    const auto playedHz = [&rig] {
        const auto audio = rig.play(96000, { { noteOn(kRootKey + 12) } });
        return probe::crossingHz(side(audio, 0).subspan(9600, 19200), kRate);
    };
    rig.set(params::kFreeze, 1.0f);
    rig.processor.runPendingWork();
    // A frozen hit plays every key at its own pitch.
    CHECK_THAT(playedHz(), WithinRel(kRootHz, 0.002));
    // The processor drops the hit later, on the message thread.
    rig.set(params::kFreeze, 0.0f);
    CHECK_THAT(playedHz(), WithinRel(2.0 * kRootHz, 0.002));
}

TEST_CASE("A frozen hit sounds like the live one at the rate of the session", "[processor][freeze]") {
    ProcessorRig rig;
    rig.makeTom();
    rig.processor.setRateAndBufferSizeDetails(96000.0, 512);
    rig.processor.prepareToPlay(96000.0, 512);
    const auto live = rig.play(192000, { { noteOn(kRootKey) } });
    rig.set(params::kFreeze, 1.0f);
    rig.processor.runPendingWork();
    const auto frozen = rig.play(192000, { { noteOn(kRootKey) } });
    std::vector<float> difference(192000);
    std::ranges::transform(side(live, 0), side(frozen, 0), difference.begin(), std::minus{});
    CHECK(probe::peak(side(live, 0)) > 0.1f);
    CHECK(probe::peak(difference) < 1.0e-4f);
}

TEST_CASE("An offline render freezes without waiting for the message thread", "[processor][freeze]") {
    ProcessorRig rig;
    rig.makeTom();
    rig.processor.setNonRealtime(true);
    rig.set(params::kFreeze, 1.0f);
    const auto audio = rig.play(48000, { { noteOn(kRootKey + 12) } });
    CHECK_THAT(probe::crossingHz(side(audio, 0).subspan(9600, 19200), kRate), WithinRel(kRootHz, 0.002));
}

TEST_CASE("A frozen hit survives the project", "[processor][freeze][state]") {
    ProcessorRig source;
    source.set(params::kFreeze, 1.0f);
    source.processor.runPendingWork();
    source.set(params::kBodyDecay, 2000.0f);
    ProcessorRig restored;
    restored.load(source.save());
    restored.processor.runPendingWork();
    CHECK(restored.processor.currentHit().render() == source.processor.currentHit().render());
}

TEST_CASE("A preset replaces a frozen hit unless Freeze is locked", "[processor][freeze][locks]") {
    ProcessorRig rig;
    rig.set(params::kFreeze, 1.0f);
    rig.processor.runPendingWork();
    const auto frozen = rig.processor.currentHit().stems;
    REQUIRE(frozen != nullptr);
    rig.processor.routing().setLocked(params::kFreeze, true);
    rig.processor.setCurrentProgram(8);
    CHECK(rig.value(params::kFreeze) == 1.0f);
    CHECK(rig.processor.currentHit().stems == frozen);
    rig.processor.routing().setLocked(params::kFreeze, false);
    rig.processor.setCurrentProgram(9);
    CHECK(rig.value(params::kFreeze) == 0.0f);
    CHECK(rig.processor.currentHit().stems == nullptr);
}

TEST_CASE("Undo brings a frozen hit back", "[processor][freeze][undo]") {
    ProcessorRig rig;
    rig.set(params::kFreeze, 1.0f);
    rig.processor.runPendingWork();
    rig.set(params::kBodyDecay, 2000.0f);
    const auto frozen = rig.processor.currentHit().render();
    editParameter(parameterIn(rig.processor.parameters, params::kFreeze), 0.0f);
    rig.processor.runPendingWork();
    REQUIRE(rig.processor.currentHit().render() != frozen);
    REQUIRE(rig.processor.undo());
    rig.processor.runPendingWork();
    CHECK(rig.processor.currentHit().render() == frozen);
}

TEST_CASE("Loading a preset is one undo step", "[processor][undo]") {
    ProcessorRig rig;
    rig.set(params::kBodyLevel, 0.1f);
    const auto before = hostValues(rig.processor);
    const auto name = rig.processor.presetDisplayName();
    rig.processor.setCurrentProgram(12);
    const auto after = hostValues(rig.processor);
    REQUIRE(rig.processor.undo());
    CHECK(hostValues(rig.processor) == before);
    CHECK(rig.processor.presetDisplayName() == name);
    CHECK_FALSE(rig.processor.canUndo());
    REQUIRE(rig.processor.redo());
    CHECK(hostValues(rig.processor) == after);
    CHECK(rig.processor.presetDisplayName() == presets::factoryPresets()[12].name);
}

TEST_CASE("Each compare slot has its own undo history", "[processor][undo][compare]") {
    ProcessorRig rig;
    turnBodyLevel(rig, 0.1f);
    rig.processor.selectAbSlot(1);
    CHECK_FALSE(rig.processor.canUndo());
    rig.processor.selectAbSlot(0);
    CHECK(rig.processor.canUndo());
}

TEST_CASE("Copying into a compare slot clears the undo history of that slot only", "[processor][undo][compare]") {
    ProcessorRig rig;
    turnBodyLevel(rig, 0.1f);
    rig.processor.selectAbSlot(1);
    turnBodyLevel(rig, 0.2f);
    rig.processor.selectAbSlot(0);
    rig.processor.copyAbSlot(true);
    CHECK(rig.processor.canUndo());
    rig.processor.selectAbSlot(1);
    CHECK_FALSE(rig.processor.canUndo());
}

TEST_CASE("A project that opens on slot B collects undo steps for slot B", "[processor][undo][compare][state]") {
    ProcessorRig source;
    source.processor.selectAbSlot(1);
    ProcessorRig rig;
    rig.load(source.save());
    turnBodyLevel(rig, 0.1f);
    REQUIRE(rig.processor.canUndo());
    rig.processor.selectAbSlot(0);
    CHECK_FALSE(rig.processor.canUndo());
}

TEST_CASE("A project starts with nothing to undo", "[processor][undo][state]") {
    ProcessorRig rig;
    const auto project = rig.save();
    turnBodyLevel(rig, 0.1f);
    REQUIRE(rig.processor.canUndo());
    rig.load(project);
    CHECK_FALSE(rig.processor.canUndo());
}

TEST_CASE("The exported file is the last hit at its note and velocity", "[processor][export]") {
    ProcessorRig rig;
    rig.makeTom();
    rig.play(512, { { noteOn(kRootKey + 13, 0.5f) } });
    const auto file = rig.processor.renderHitToTemporaryWav();
    REQUIRE(file.existsAsFile());
    CHECK(file.getFileName().startsWith("openSmacker-Cs4-"));
    std::unique_ptr<juce::AudioFormatReader> reader(juce::WavAudioFormat().createReaderFor(file.createInputStream().release(), true));
    REQUIRE(reader != nullptr);
    CHECK(reader->numChannels == 2);
    CHECK(reader->bitsPerSample == 24);
    CHECK(reader->sampleRate == OpenSmackerProcessor::kExportRate);
    juce::AudioBuffer<float> audio(2, static_cast<int>(reader->lengthInSamples));
    REQUIRE(reader->read(&audio, 0, audio.getNumSamples(), 0, true, true));
    file.deleteFile();
    CHECK_THAT(probe::crossingHz(side(audio, 0).subspan(8820, 17640), OpenSmackerProcessor::kExportRate), WithinRel(466.16, 0.002));
    CHECK(audio.getMagnitude(0, 64) > 0.001f);
    const auto played = rig.processor.currentHit().render();
    CHECK_THAT(audio.getMagnitude(0, 0, audio.getNumSamples()), WithinAbs(probe::peak(played[0]), 0.0001));
}

TEST_CASE("A silent sound exports no file", "[processor][export]") {
    ProcessorRig rig;
    rig.makeTom();
    rig.set(params::kBodyLevel, 0.0f);
    CHECK(rig.processor.renderHitToTemporaryWav() == juce::File());
}

TEST_CASE("An export deletes the ones from more than 12 hours ago", "[processor][export]") {
    ProcessorRig rig;
    const auto file = rig.processor.renderHitToTemporaryWav();
    REQUIRE(file.existsAsFile());
    const auto old = file.getSiblingFile("openSmacker-old-" + juce::Uuid().toString() + ".wav");
    REQUIRE(file.moveFileTo(old));
    const auto age = [&old](double hours) { return old.setLastModificationTime(juce::Time::getCurrentTime() - juce::RelativeTime::hours(hours)); };
    REQUIRE(age(11.0));
    REQUIRE(rig.processor.renderHitToTemporaryWav().deleteFile());
    REQUIRE(old.existsAsFile());
    REQUIRE(age(13.0));
    REQUIRE(rig.processor.renderHitToTemporaryWav().deleteFile());
    CHECK_FALSE(old.existsAsFile());
}

TEST_CASE("The exported hit follows the host meter", "[processor][export][clock]") {
    ProcessorRig rig;
    rig.makeTom();
    rig.set(params::kReverseMode, kReverseBeatFour);
    const auto startLevel = [&rig](int numerator) {
        rig.startHost(0.0);
        rig.host.position.setTimeSignature(juce::AudioPlayHead::TimeSignature{ numerator, 4 });
        rig.play(512);
        return probe::peak(std::span(rig.processor.currentHit().render()[0]).first(2400));
    };
    // Beat 4 Auto reverses a hit on the last beat, and a bar of one beat has no other.
    CHECK(startLevel(1) < startLevel(4) * 0.3f);
}

TEST_CASE("The exported swell follows the host tempo", "[processor][export][clock]") {
    ProcessorRig rig;
    rig.makeTom();
    rig.set(params::kReverseMode, kReverseBeatEnd);
    rig.set(params::kReverseMix, 1.0f);
    rig.startHost(0.0, 60.0);
    rig.play(512);
    // The swell ends on the next beat, one second later.
    CHECK_THAT(static_cast<double>(rig.processor.currentHit().render()[0].size()) / OpenSmackerProcessor::kExportRate, WithinAbs(1.0, 0.05));
}

TEST_CASE("The current hit changes with the host tempo and not without a reason", "[processor][export][clock]") {
    ProcessorRig rig;
    rig.startHost(0.0, 60.0);
    rig.play(512);
    const auto hit = rig.processor.currentHit();
    CHECK(rig.processor.currentHit() == hit);
    rig.startHost(1.0, 120.0);
    rig.play(512);
    CHECK(rig.processor.currentHit() != hit);
}

TEST_CASE("Zero latency mode reports no latency", "[processor][latency]") {
    ProcessorRig rig;
    CHECK(rig.processor.getLatencySamples() == core::SmackEngine::kLatencySamples);
    auto settings = rig.processor.extendedSettings();
    settings.rt.zeroLatencyMode = true;
    rig.processor.applyExtendedSettings(settings);
    CHECK(rig.processor.getLatencySamples() == 0);
    settings.rt.zeroLatencyMode = false;
    rig.processor.applyExtendedSettings(settings);
    CHECK(rig.processor.getLatencySamples() == core::SmackEngine::kLatencySamples);
}

TEST_CASE("Zero latency mode plays a hit without the delay of the limiter", "[processor][latency]") {
    ProcessorRig rig;
    rig.makeTom();
    REQUIRE(probe::peak(side(rig.play(core::SmackEngine::kLatencySamples, { { noteOn(kRootKey) } }), 0)) == 0.0f);
    auto settings = rig.processor.extendedSettings();
    settings.rt.zeroLatencyMode = true;
    rig.processor.applyExtendedSettings(settings);
    rig.processor.prepareToPlay(kRate, 512);
    CHECK(probe::peak(side(rig.play(core::SmackEngine::kLatencySamples, { { noteOn(kRootKey) } }), 0)) > 0.0f);
}

TEST_CASE("A saved sound holds no assigned controllers", "[processor][library][midi]") {
    ProcessorRig rig;
    rig.processor.routing().assignCc(params::kBodyLevel, 40);
    rig.processor.routing().assignCc("panic", 41);
    const auto sound = rig.processor.captureSound();
    ProcessorRig other;
    other.load(sound);
    CHECK(other.processor.routing().assignedControllers().none());
}

TEST_CASE("A saved patch loads again from the library", "[processor][library]") {
    ProcessorRig rig;
    rig.set(params::kBodyLevel, 0.123f);
    const float saved = rig.value(params::kBodyLevel);
    REQUIRE(rig.processor.savePatch("My Room"));
    CHECK(rig.processor.presetDisplayName() == "My Room");
    rig.processor.setCurrentProgram(3);
    const auto patches = rig.processor.patchBanks().manager().query({ .bankId = "user_default" });
    REQUIRE(patches.size() == 1);
    CHECK(rig.processor.loadPatch(patches.front()));
    CHECK(rig.value(params::kBodyLevel) == saved);
    CHECK(rig.processor.presetDisplayName() == "My Room");
}

TEST_CASE("The name of a saved patch is the name of its file", "[processor][library]") {
    ProcessorRig rig;
    REQUIRE(rig.processor.savePatch(" Room 1/2 "));
    CHECK(rig.processor.presetName() == "Room 1_2");
    CHECK_FALSE(rig.processor.savePatch(presets::factoryPresets().front().name));
    CHECK(rig.processor.presetName() == "Room 1_2");
}

TEST_CASE("A factory patch in the library loads its program", "[processor][library]") {
    ProcessorRig rig;
    rig.processor.patchBanks().refresh();
    const auto patches = rig.processor.patchBanks().manager().query({ .bankId = "factory" });
    REQUIRE(patches.size() > 17);
    CHECK(rig.processor.loadPatch(patches[17]));
    CHECK(rig.processor.getCurrentProgram() == 17);
}

TEST_CASE("Patch files of every kind load under their file name", "[processor][library]") {
    ProcessorRig source;
    source.set(params::kBodyLevel, 0.123f);
    const auto sound = source.processor.captureSound();
    REQUIRE(source.folder.createDirectory());
    const auto wrapped = source.folder.getChildFile("Wrapped.fxp");
    REQUIRE(suite::PatchBankManager::writeFxpChunk(wrapped, JucePlugin_PluginCode, "Inner name", sound));
    const auto plain = source.folder.getChildFile("Plain.preset");
    REQUIRE(plain.replaceWithData(sound.getData(), sound.getSize()));

    ProcessorRig rig;
    CHECK(rig.processor.importPatchFile(wrapped));
    CHECK(rig.processor.presetDisplayName() == "Wrapped");
    CHECK(rig.value(params::kBodyLevel) == source.value(params::kBodyLevel));
    rig.processor.setCurrentProgram(0);
    CHECK(rig.processor.importPatchFile(plain));
    CHECK(rig.processor.presetDisplayName() == "Plain");
    CHECK(rig.value(params::kBodyLevel) == source.value(params::kBodyLevel));
    CHECK(rig.processor.importPatchFile(fixture("v2-user-preset.preset")));
    CHECK_THAT(rig.value(params::kBodyLevel), WithinAbs(0.9, 0.001));
}

TEST_CASE("A file that holds no sound is refused", "[processor][library]") {
    ProcessorRig rig;
    REQUIRE(rig.folder.createDirectory());
    const auto text = rig.folder.getChildFile("Notes.preset");
    REQUIRE(text.replaceWithText("drum"));
    CHECK_FALSE(rig.processor.importPatchFile(text));
    CHECK_FALSE(rig.processor.importPatchFile(rig.folder.getChildFile("Missing.preset")));
    CHECK(rig.processor.presetDisplayName() == presets::factoryPresets().front().name);
}

TEST_CASE("A patch pack goes out and comes back as a bank", "[processor][library]") {
    ProcessorRig source;
    REQUIRE(source.processor.savePatch("My Room"));
    const auto pack = source.folder.getChildFile("Pack.zip");
    REQUIRE(source.processor.exportPatchPack(pack));
    ProcessorRig rig;
    REQUIRE(rig.processor.importPatchFile(pack));
    CHECK(rig.processor.patchBanks().manager().query({ .bankId = "user_Pack" }).size() == 1);
}

TEST_CASE("Revert loads the saved sound again", "[processor][library]") {
    ProcessorRig rig;
    rig.processor.setCurrentProgram(6);
    const auto factory = hostValues(rig.processor);
    rig.set(params::kBodyLevel, 0.1f);
    rig.processor.revertPatch();
    CHECK(hostValues(rig.processor) == factory);
    REQUIRE(rig.processor.savePatch("My Room"));
    rig.set(params::kBodyLevel, 0.1f);
    rig.processor.revertPatch();
    CHECK(hostValues(rig.processor) == factory);
    CHECK(rig.processor.presetDisplayName() == "My Room");
}

TEST_CASE("Revert finds a preset that the preset browser saved", "[processor][library]") {
    ProcessorRig rig;
    rig.set(params::kBodyLevel, 0.123f);
    const float saved = rig.value(params::kBodyLevel);
    // The browser writes its files itself.
    const auto sound = rig.processor.captureSound();
    REQUIRE(rig.processor.patchBanks().presetFolder().createDirectory());
    REQUIRE(rig.processor.patchBanks().presetFolder().getChildFile("My Room.preset").replaceWithData(sound.getData(), sound.getSize()));
    rig.processor.setUserPreset("My Room");
    rig.set(params::kBodyLevel, 0.9f);
    rig.processor.revertPatch();
    CHECK(rig.value(params::kBodyLevel) == saved);
}

TEST_CASE("Revert leaves a sound alone that was never saved", "[processor][library]") {
    ProcessorRig rig;
    rig.processor.initPatch();
    rig.set(params::kBodyLevel, 0.1f);
    const auto before = hostValues(rig.processor);
    rig.processor.revertPatch();
    CHECK(hostValues(rig.processor) == before);
    CHECK(rig.processor.presetDisplayName() == "Init *");
}

TEST_CASE("Init loads the default of every control", "[processor][library]") {
    ProcessorRig rig;
    moveEverything(rig.processor);
    rig.processor.initPatch();
    std::vector<float> defaults;
    std::ranges::transform(rangedParameters(rig.processor), std::back_inserter(defaults),
                           [](const juce::RangedAudioParameter* parameter) { return parameter->getDefaultValue(); });
    CHECK(hostValues(rig.processor) == defaults);
    CHECK(rig.processor.presetDisplayName() == "Init");
}

TEST_CASE("Mutate changes the sound but not the way it is played", "[processor][library]") {
    ProcessorRig rig;
    const auto before = hostValues(rig.processor);
    rig.processor.mutatePatch(1.0f);
    const auto after = hostValues(rig.processor);
    juce::StringArray moved;
    std::ranges::for_each(rangedParameters(rig.processor), [&](const juce::RangedAudioParameter* parameter) {
        const auto index = static_cast<size_t>(parameter->getParameterIndex());
        const bool isKept = presets::isPlayingSetup(parameter->paramID) || parameter->paramID == params::kOutput || parameter->paramID == params::kFreeze;
        if (isKept && before[index] != after[index]) moved.add(parameter->paramID);
    });
    CHECK(moved.joinIntoString(", ") == "");
    CHECK(before != after);
    CHECK(rig.processor.presetDisplayName().endsWith(" *"));
    CHECK(rig.processor.undo());
    CHECK(hostValues(rig.processor) == before);
}

TEST_CASE("Paste brings the copied sound and its name back", "[processor][library]") {
    ProcessorRig rig;
    CHECK_FALSE(rig.processor.pastePatch());
    rig.processor.setCurrentProgram(6);
    const auto copied = hostValues(rig.processor);
    rig.processor.copyPatch();
    rig.processor.setCurrentProgram(7);
    CHECK(rig.processor.pastePatch());
    CHECK(hostValues(rig.processor) == copied);
    CHECK(rig.processor.presetDisplayName() == presets::factoryPresets()[6].name);
}

TEST_CASE("Buttons on controllers work while the window is closed", "[processor][actions]") {
    ProcessorRig rig;
    const auto press = [&rig](const juce::String& id) {
        rig.processor.routing().assignCc(id, 41);
        rig.play(64, { { controller(41, 127) } });
        rig.play(64, { { controller(41, 0) } });
        rig.processor.runPendingWork();
        rig.processor.routing().assignCc(id, ParameterRouting::kUnassigned);
    };
    press("nextPreset");
    CHECK(rig.processor.getCurrentProgram() == 1);
    press("undo");
    CHECK(rig.processor.getCurrentProgram() == 0);
    press("redo");
    CHECK(rig.processor.getCurrentProgram() == 1);
    press("copyAtoB");
    press("prevPreset");
    CHECK(rig.processor.getCurrentProgram() == 0);
    press("prevPreset");
    CHECK(rig.processor.getCurrentProgram() == rig.processor.getNumPrograms() - 1);
    press("nextPreset");
    CHECK(rig.processor.getCurrentProgram() == 0);
    press("abB");
    CHECK(rig.processor.abSlot() == 1);
    CHECK(rig.processor.getCurrentProgram() == 1);
    press("copyBtoA");
    press("abA");
    CHECK(rig.processor.abSlot() == 0);
    CHECK(rig.processor.getCurrentProgram() == 1);
}

TEST_CASE("A controller on Panic works while the window is closed", "[processor][actions]") {
    ProcessorRig rig;
    rig.makeTom();
    rig.set(params::kAmpEnabled, 1.0f);
    rig.set(params::kAmpSustain, 1.0f);
    rig.processor.routing().assignCc("panic", 41);
    rig.play(4800, { { noteOn(kRootKey) }, { controller(41, 127), 100 } });
    rig.processor.runPendingWork();
    CHECK(probe::peak(side(rig.play(4800), 0)) == 0.0f);
}

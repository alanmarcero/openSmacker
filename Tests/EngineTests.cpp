#include "AudioProbe.h"
#include "SmackEngine.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <limits>

using namespace opensmacker::core;
using Catch::Matchers::WithinAbs;
using Catch::Matchers::WithinRel;

namespace {
constexpr double kRate = 48000.0;
constexpr double kBpm = 120.0;
constexpr int kBeatSamples = 24000;
constexpr int kTomRoot = 45;
constexpr double kRootHz = 110.0;
// These keys play the tom one octave, and one octave and a fifth, above its Root.
constexpr int kHighKey = kBaseKey + 12;
constexpr int kHigherKey = kBaseKey + 19;
constexpr double kHighHz = 220.0;
constexpr double kHigherHz = 329.628;
constexpr size_t kBodyLayer = 0;
constexpr size_t kWireLayer = 1;
constexpr size_t kStrikeLayer = 2;
constexpr Transport kFromBeatZero{ .bpm = kBpm, .ppq = 0.0, .isPlaying = true };

struct Take {
    std::vector<float> left;
    std::vector<float> right;
    std::array<std::vector<float>, kNumStems> layers;
};

int sampleOf(const InputEvent& event) {
    return std::visit([](const auto& input) { return input.sample; }, event);
}

struct EngineRig {
    explicit EngineRig(EngineSettings engineSettings = {}) : settings(std::move(engineSettings)) { engine.prepare(kRate); }

    // Event samples count from the start of this take.
    Take play(int samples, const std::vector<InputEvent>& events = {}, int blockSize = 512, const ControllerHook& hook = {}) {
        const auto size = static_cast<size_t>(samples);
        Take take{ std::vector<float>(size), std::vector<float>(size), {} };
        std::ranges::for_each(take.layers, [size](std::vector<float>& layer) { layer.resize(size); });
        std::ranges::for_each(std::views::iota(0, (samples + blockSize - 1) / blockSize), [&](int block) {
            const int start = block * blockSize;
            const int count = std::min(blockSize, samples - start);
            std::vector<InputEvent> inBlock;
            std::ranges::copy_if(events, std::back_inserter(inBlock),
                                 [&](const InputEvent& event) { return sampleOf(event) >= start && sampleOf(event) < start + count; });
            std::ranges::for_each(inBlock, [start](InputEvent& event) { std::visit([start](auto& input) { input.sample -= start; }, event); });
            OutputBuffers output{ std::span(take.left).subspan(static_cast<size_t>(start), static_cast<size_t>(count)),
                                  std::span(take.right).subspan(static_cast<size_t>(start), static_cast<size_t>(count)), {} };
            std::ranges::transform(take.layers, output.layers.begin(), [start](std::vector<float>& layer) { return layer.data() + start; });
            engine.process(settings, transport, inBlock, output, hook);
            if (transport.ppq && transport.isPlaying) *transport.ppq += count * transport.bpm / 60.0 / kRate;
        });
        return take;
    }

    SmackEngine engine;
    EngineSettings settings;
    Transport transport = kFromBeatZero;
};

EngineSettings onlyLayer(size_t layer) {
    EngineSettings settings;
    settings.layers[0].level = layer == 0 ? 0.8f : 0.0f;
    settings.layers[1].level = layer == 1 ? 0.8f : 0.0f;
    settings.layers[2].level = layer == 2 ? 0.8f : 0.0f;
    return settings;
}

EngineSettings steadyTom() {
    auto settings = onlyLayer(kBodyLayer);
    settings.voice.mode = VoiceMode::tom;
    settings.voice.sweepOctaves = 0.0f;
    settings.voice.snapOctaves = 0.0f;
    settings.voice.bodyDecayMs = 900.0f;
    settings.rootNote = kTomRoot;
    return settings;
}

EngineSettings heldTom() {
    auto settings = steadyTom();
    settings.holdNotes = true;
    settings.voice.ampReleaseMs = 20.0f;
    return settings;
}

EngineSettings rolling() {
    auto settings = steadyTom();
    settings.voice.bodyDecayMs = 60.0f;
    settings.roll.isEnabled = true;
    return settings;
}

// Each hit of a roll is shorter than a thirty-second, so the thirty-seconds that sound are the hits.
int hitsIn(const Take& take) {
    constexpr int kSlot = kBeatSamples / 8;
    const auto sounds = [&take](int slot) { return probe::peak(std::span(take.left).subspan(static_cast<size_t>(slot * kSlot), kSlot)) > 0.02f; };
    return static_cast<int>(std::ranges::count_if(std::views::iota(0, static_cast<int>(take.left.size()) / kSlot), sounds));
}

double latePitch(const Take& take) { return probe::crossingHz(probe::slice(take.left, 300.0, 300.0, kRate), kRate); }

float levelAt(const Take& take, double hz, double startMs = 200.0) {
    return probe::toneLevel(probe::slice(take.left, startMs, 200.0, kRate), hz, kRate);
}
} // namespace

TEST_CASE("The engine is silent until a note arrives", "[engine]") {
    EngineRig rig;
    CHECK(probe::peak(rig.play(4800).left) == 0.0f);
}

TEST_CASE("Audition plays the pitch of Root", "[engine][pitch]") {
    EngineRig rig(steadyTom());
    const auto take = rig.play(48000, { NoteOn{ .note = 100, .isAudition = true } });
    CHECK_THAT(latePitch(take), WithinRel(kRootHz, 0.002));
}

TEST_CASE("C3 plays the pitch of Root, and other keys count semitones from C3", "[engine][pitch]") {
    std::ranges::for_each(std::array{ 24, 45, 57, 69, 96 }, [](int root) {
        EngineSettings settings;
        settings.rootNote = root;
        const double rootHz = 440.0 * std::exp2((root - 69) / 12.0);
        CHECK_THAT(trackedFrequencyHz(kBaseKey, settings), WithinRel(rootHz, 1.0e-9));
        CHECK_THAT(trackedFrequencyHz(kBaseKey - 12, settings), WithinRel(rootHz / 2.0, 1.0e-9));
        CHECK_THAT(trackedFrequencyHz(kBaseKey + 7, settings), WithinRel(rootHz * std::exp2(7.0 / 12.0), 1.0e-9));
        settings.keyTracking = 0.5f;
        CHECK_THAT(trackedFrequencyHz(kBaseKey, settings), WithinRel(rootHz, 1.0e-9));
        CHECK_THAT(trackedFrequencyHz(kBaseKey + 24, settings), WithinRel(rootHz * 2.0, 1.0e-9));
    });
}

TEST_CASE("Full key tracking plays the key that was pressed", "[engine][pitch]") {
    EngineRig rig(steadyTom());
    CHECK_THAT(latePitch(rig.play(48000, { NoteOn{ .note = kBaseKey } })), WithinRel(kRootHz, 0.002));
    const auto take = rig.play(48000, { NoteOn{ .note = kHighKey } });
    CHECK_THAT(latePitch(take), WithinRel(kHighHz, 0.002));
}

TEST_CASE("Without key tracking every key plays the root", "[engine][pitch]") {
    auto settings = steadyTom();
    settings.keyTracking = 0.0f;
    EngineRig rig(settings);
    const auto take = rig.play(48000, { NoteOn{ .note = 81 } });
    CHECK_THAT(latePitch(take), WithinRel(kRootHz, 0.002));
}

TEST_CASE("Pitch bend moves a sounding note", "[engine][pitch]") {
    EngineRig rig(steadyTom());
    const auto take = rig.play(48000, { NoteOn{ .note = kBaseKey }, PitchBend{ .sample = 4800, .semitones = 12.0f } });
    CHECK_THAT(latePitch(take), WithinRel(kHighHz, 0.002));
}

TEST_CASE("Master tune shifts the pitch in cents", "[engine][pitch]") {
    auto settings = steadyTom();
    settings.masterTuneCents = 1200.0f;
    EngineRig rig(settings);
    CHECK_THAT(latePitch(rig.play(48000, { NoteOn{ .note = kBaseKey } })), WithinRel(kHighHz, 0.002));
}

TEST_CASE("A new one-shot cuts the last one", "[engine][notes]") {
    EngineRig rig(steadyTom());
    const auto take = rig.play(48000, { NoteOn{ .note = kHighKey }, NoteOn{ .sample = 4800, .note = kHigherKey } });
    CHECK(levelAt(take, kHighHz) < levelAt(take, kHigherHz) * 0.02f);
}

TEST_CASE("Hold mode plays notes together", "[engine][notes]") {
    EngineRig rig(heldTom());
    const auto take = rig.play(48000, { NoteOn{ .note = kHighKey }, NoteOn{ .sample = 4800, .note = kHigherKey } });
    CHECK(levelAt(take, kHighHz) > levelAt(take, kHigherHz) * 0.5f);
}

TEST_CASE("Mono mode keeps only the last held note", "[engine][notes]") {
    auto settings = heldTom();
    settings.monoMode = true;
    EngineRig rig(settings);
    const auto take = rig.play(48000, { NoteOn{ .note = kHighKey }, NoteOn{ .sample = 4800, .note = kHigherKey } });
    CHECK(levelAt(take, kHighHz) < levelAt(take, kHigherHz) * 0.02f);
}

TEST_CASE("A held note sounds until its key is released", "[engine][notes]") {
    EngineRig rig(heldTom());
    const auto held = rig.play(96000, { NoteOn{ .note = kHighKey } });
    CHECK(probe::rms(probe::slice(held.left, 1800.0, 200.0, kRate)) > 0.1f);
    const auto released = rig.play(4800, { NoteOff{ .note = kHighKey } });
    CHECK(probe::peak(probe::slice(released.left, 50.0, 50.0, kRate)) == 0.0f);
}

TEST_CASE("A key on another channel does not release the note", "[engine][notes]") {
    const auto take = EngineRig(heldTom()).play(48000, { NoteOn{ .note = kHighKey }, NoteOff{ .sample = 100, .note = kHighKey, .channel = 2 } });
    CHECK(probe::rms(probe::slice(take.left, 800.0, 200.0, kRate)) > 0.1f);
}

TEST_CASE("Auditions and frozen hits end by themselves in Hold mode", "[engine][notes]") {
    EngineRig audition(heldTom());
    (void)audition.play(48000, { NoteOn{ .isAudition = true } });
    CHECK(audition.engine.remainingTailSeconds() == 0.0);
    auto settings = heldTom();
    const auto hit = renderStems(settings.voice, {}, kRate);
    settings.frozen = &hit;
    EngineRig frozen(settings);
    (void)frozen.play(48000, { NoteOn{} });
    CHECK(frozen.engine.remainingTailSeconds() == 0.0);
}

TEST_CASE("Striking a held key again replaces its note", "[engine][notes]") {
    const auto once = EngineRig(heldTom()).play(48000, { NoteOn{ .note = kHighKey } });
    const auto twice = EngineRig(heldTom()).play(48000, { NoteOn{ .note = kHighKey }, NoteOn{ .sample = 4800, .note = kHighKey } });
    CHECK_THAT(levelAt(twice, kHighHz), WithinRel(levelAt(once, kHighHz), 0.01f));
}

TEST_CASE("The sustain pedal holds released notes until it lifts", "[engine][notes]") {
    EngineRig rig(heldTom());
    const auto pedalled = rig.play(48000, { NoteOn{ .note = kHighKey }, ControlChange{ .sample = 100, .controller = 64, .value = 127 },
                                            NoteOff{ .sample = 200, .note = kHighKey } });
    CHECK(probe::rms(probe::slice(pedalled.left, 800.0, 200.0, kRate)) > 0.1f);
    const auto lifted = rig.play(4800, { ControlChange{ .controller = 64, .value = 0 } });
    CHECK(probe::peak(probe::slice(lifted.left, 50.0, 50.0, kRate)) == 0.0f);
}

TEST_CASE("Lifting the pedal leaves a key that is still down alone", "[engine][notes]") {
    // The taps leave a pedalled note behind in every voice.
    std::vector<InputEvent> events{ ControlChange{ .controller = 64, .value = 127 } };
    constexpr int kTaps = static_cast<int>(HitPool::kPolyphony) * HitPool::kMaxStrokes;
    std::ranges::for_each(std::views::iota(0, kTaps), [&events](int tap) {
        events.push_back(NoteOn{ .sample = 20 * tap, .note = kHighKey });
        events.push_back(NoteOff{ .sample = 20 * tap + 10, .note = kHighKey });
    });
    events.push_back(NoteOn{ .sample = 4800, .note = kHighKey });
    events.push_back(ControlChange{ .sample = 9600, .controller = 64, .value = 0 });
    const auto take = EngineRig(heldTom()).play(24000, events);
    CHECK(probe::rms(probe::slice(take.left, 400.0, 100.0, kRate)) > 0.1f);
}

TEST_CASE("Resetting the controllers also lifts the pedal", "[engine][notes]") {
    EngineRig rig(heldTom());
    (void)rig.play(4800, { NoteOn{ .note = kHighKey }, ControlChange{ .sample = 100, .controller = 64, .value = 127 }, NoteOff{ .sample = 200, .note = kHighKey } });
    const auto reset = rig.play(4800, { ControlChange{ .controller = 121, .value = 0 } });
    CHECK(probe::peak(probe::slice(reset.left, 50.0, 50.0, kRate)) == 0.0f);
}

TEST_CASE("Stopping every note also lifts the pedal", "[engine][notes]") {
    const auto levelAfter = [](int stopController) {
        EngineRig rig(heldTom());
        (void)rig.play(4800, { ControlChange{ .controller = 64, .value = 127 }, ControlChange{ .sample = 100, .controller = stopController, .value = 0 } });
        const auto take = rig.play(9600, { NoteOn{ .note = kHighKey }, NoteOff{ .sample = 200, .note = kHighKey } });
        return probe::peak(probe::slice(take.left, 100.0, 100.0, kRate));
    };
    CHECK(levelAfter(120) == 0.0f);
    CHECK(levelAfter(123) == 0.0f);
}

TEST_CASE("Auditions never take the voice of a held note", "[engine][notes]") {
    EngineRig rig(heldTom());
    std::vector<InputEvent> events{ NoteOn{ .note = kHighKey } };
    constexpr int kAuditions = static_cast<int>(HitPool::kPolyphony) * HitPool::kMaxStrokes;
    std::ranges::transform(std::views::iota(1, kAuditions + 1), std::back_inserter(events),
                           [](int index) { return NoteOn{ .sample = 100 * index, .isAudition = true }; });
    const auto take = rig.play(48000, events);
    CHECK(levelAt(take, kHighHz, 700.0) > 0.1f);
}

TEST_CASE("Twenty-four overlapping held notes render cleanly without stealing", "[engine][notes]") {
    STATIC_REQUIRE(HitPool::kPolyphony == 24);
    EngineRig rig(heldTom());
    std::vector<InputEvent> events;
    std::ranges::transform(std::views::iota(0, static_cast<int>(HitPool::kPolyphony)), std::back_inserter(events),
                           [](int index) { return NoteOn{ .sample = index, .note = kBaseKey + 2 * index }; });
    const auto take = rig.play(48000, events);
    CHECK(probe::allFinite(take.left));
    CHECK(probe::allFinite(take.right));
    CHECK(probe::peak(take.left) > 0.1f);
    const double newestHz = trackedFrequencyHz(kBaseKey + 2 * (static_cast<int>(HitPool::kPolyphony) - 1), rig.settings);
    const float newestLevel = levelAt(take, newestHz);
    CHECK(newestLevel > 0.01f);
    CHECK(std::ranges::all_of(std::views::iota(0, static_cast<int>(HitPool::kPolyphony)), [&](int index) {
        return levelAt(take, trackedFrequencyHz(kBaseKey + 2 * index, rig.settings)) > newestLevel * 0.5f;
    }));
}

TEST_CASE("A twenty-fifth held note replaces the oldest", "[engine][notes]") {
    EngineRig rig(heldTom());
    std::vector<InputEvent> events;
    std::ranges::transform(std::views::iota(0, static_cast<int>(HitPool::kPolyphony)), std::back_inserter(events),
                           [](int index) { return NoteOn{ .note = kBaseKey + 2 * index }; });
    const int newestNote = kBaseKey + 2 * static_cast<int>(HitPool::kPolyphony);
    events.push_back(NoteOn{ .sample = 10, .note = newestNote });
    const auto take = rig.play(48000, events);
    const float newestLevel = levelAt(take, trackedFrequencyHz(newestNote, rig.settings));
    CHECK(levelAt(take, kRootHz) < newestLevel * 0.1f);
    CHECK(levelAt(take, trackedFrequencyHz(kBaseKey + 2, rig.settings)) > newestLevel * 0.5f);
}

TEST_CASE("All notes off releases held notes", "[engine][notes]") {
    EngineRig rig(heldTom());
    (void)rig.play(4800, { NoteOn{ .note = kHighKey } });
    const auto released = rig.play(4800, { ControlChange{ .controller = 123, .value = 0 } });
    CHECK(probe::peak(probe::slice(released.left, 0.0, 10.0, kRate)) > 0.01f);
    CHECK(probe::peak(probe::slice(released.left, 50.0, 50.0, kRate)) == 0.0f);
}

TEST_CASE("All notes off fades a one-shot out", "[engine][notes]") {
    EngineRig rig(steadyTom());
    (void)rig.play(4800, { NoteOn{ .note = kHighKey } });
    const auto faded = rig.play(4800, { ControlChange{ .controller = 123, .value = 0 } });
    CHECK(probe::peak(probe::slice(faded.left, 50.0, 50.0, kRate)) == 0.0f);
}

TEST_CASE("All sound off stops at once", "[engine][notes]") {
    EngineRig rig(heldTom());
    (void)rig.play(4800, { NoteOn{ .note = kHighKey } });
    CHECK(probe::peak(rig.play(4800, { ControlChange{ .controller = 120, .value = 0 } }).left) == 0.0f);
}

TEST_CASE("CC 7 and CC 11 scale the output", "[engine][controllers]") {
    const std::vector<InputEvent> hit{ NoteOn{ .note = kHighKey } };
    const float full = probe::rms(EngineRig(steadyTom()).play(24000, hit).left);
    EngineRig quieter(steadyTom());
    (void)quieter.play(4800, { ControlChange{ .controller = 7, .value = 64 }, ControlChange{ .controller = 11, .value = 64 } });
    CHECK_THAT(probe::rms(quieter.play(24000, hit).left) / full, WithinAbs(0.254, 0.01));
}

TEST_CASE("The MIDI level settings scale the output", "[engine][controllers]") {
    const std::vector<InputEvent> hit{ NoteOn{ .note = kHighKey } };
    auto settings = steadyTom();
    const float full = probe::rms(EngineRig(settings).play(24000, hit).left);
    settings.midiVolume = 0.5f;
    settings.midiExpression = 0.5f;
    CHECK_THAT(probe::rms(EngineRig(settings).play(24000, hit).left), WithinRel(0.25f * full, 0.01f));
}

TEST_CASE("CC 74 darkens the output, and CC 121 restores it", "[engine][controllers]") {
    const std::vector<InputEvent> hit{ NoteOn{} };
    EngineRig rig(onlyLayer(kWireLayer));
    const float open = probe::brightness(rig.play(9600, hit).left);
    (void)rig.play(4800, { ControlChange{ .controller = 74, .value = 10 } });
    CHECK(probe::brightness(rig.play(9600, hit).left) < open * 0.3f);
    (void)rig.play(4800, { ControlChange{ .controller = 121, .value = 0 } });
    CHECK_THAT(probe::brightness(rig.play(9600, hit).left), WithinAbs(open, 0.02));
}

TEST_CASE("The MIDI brightness setting darkens the output", "[engine][controllers]") {
    const std::vector<InputEvent> hit{ NoteOn{} };
    auto settings = onlyLayer(kWireLayer);
    const float open = probe::brightness(EngineRig(settings).play(9600, hit).left);
    settings.midiBrightness = 0.1f;
    CHECK(probe::brightness(EngineRig(settings).play(9600, hit).left) < open * 0.3f);
}

TEST_CASE("Resetting the controllers centres the pitch bend", "[engine][controllers]") {
    EngineRig rig(steadyTom());
    (void)rig.play(4800, { PitchBend{ .semitones = 12.0f } });
    const auto take = rig.play(48000, { ControlChange{ .controller = 121, .value = 0 }, NoteOn{ .note = kBaseKey } });
    CHECK_THAT(latePitch(take), WithinRel(kRootHz, 0.002));
}

TEST_CASE("Resetting the controllers brings back the full level and forward hits", "[engine][controllers]") {
    const std::vector<InputEvent> hit{ NoteOn{ .note = kHighKey } };
    EngineRig rig(steadyTom());
    const float full = probe::rms(rig.play(48000, hit).left);
    (void)rig.play(480, { ControlChange{ .controller = 7, .value = 0 }, ControlChange{ .controller = 11, .value = 0 },
                          ControlChange{ .controller = 20, .value = 127 } });
    (void)rig.play(480, { ControlChange{ .controller = 121, .value = 0 } });
    CHECK_THAT(probe::rms(rig.play(48000, hit).left), WithinRel(full, 0.001f));
}

TEST_CASE("An assigned controller loses its fixed role", "[engine][controllers]") {
    const auto levelAfter = [](int controller, int value) {
        auto settings = steadyTom();
        settings.assignedControllers.set(static_cast<size_t>(controller));
        const std::vector<InputEvent> events{ ControlChange{ .controller = controller, .value = value }, NoteOn{ .note = kHighKey } };
        return levelAt(EngineRig(settings).play(24000, events), kHighHz);
    };
    const float plain = levelAfter(1, 0);
    CHECK(levelAfter(7, 0) == plain);
    CHECK(levelAfter(11, 0) == plain);
    CHECK(levelAfter(20, 127) == plain);
    CHECK(levelAfter(74, 0) == plain);
}

TEST_CASE("A pedal that is assigned to a control holds no notes", "[engine][controllers]") {
    auto settings = heldTom();
    settings.assignedControllers.set(64);
    const auto take = EngineRig(settings).play(9600, { NoteOn{ .note = kHighKey }, ControlChange{ .sample = 100, .controller = 64, .value = 127 },
                                                       NoteOff{ .sample = 200, .note = kHighKey } });
    CHECK(probe::peak(probe::slice(take.left, 100.0, 100.0, kRate)) == 0.0f);
}

TEST_CASE("A pedal that is assigned while it is down still lifts", "[engine][controllers]") {
    EngineRig rig(heldTom());
    (void)rig.play(4800, { ControlChange{ .controller = 64, .value = 127 }, NoteOn{ .note = kHighKey } });
    rig.settings.assignedControllers.set(64);
    const auto take = rig.play(9600, { ControlChange{ .controller = 64, .value = 0 }, NoteOff{ .sample = 100, .note = kHighKey } });
    CHECK(probe::peak(probe::slice(take.left, 100.0, 100.0, kRate)) == 0.0f);
}

TEST_CASE("An assigned controller changes the settings at its sample", "[engine][controllers]") {
    auto settings = steadyTom();
    settings.assignedControllers.set(7);
    EngineRig rig(settings);
    const ControllerHook mute{ nullptr, [](void*, int, int, EngineSettings& live) noexcept { live.layers[0].level = 0.0f; } };
    const auto take = rig.play(24000, { NoteOn{ .note = kHighKey }, ControlChange{ .sample = 12000, .controller = 7, .value = 127 } }, 24000, mute);
    CHECK(probe::peak(probe::slice(take.left, 0.0, 200.0, kRate)) > 0.3f);
    CHECK(probe::peak(probe::slice(take.left, 350.0, 100.0, kRate)) < 0.001f);
}

TEST_CASE("Velocity moves only the layers with velocity depth", "[engine][touch]") {
    const std::vector<InputEvent> soft{ NoteOn{ .velocity = 0.3f } };
    const std::vector<InputEvent> hard{ NoteOn{ .velocity = 1.0f } };
    auto settings = onlyLayer(kWireLayer);
    CHECK(probe::rms(EngineRig(settings).play(9600, soft).left) < probe::rms(EngineRig(settings).play(9600, hard).left) * 0.4f);
    settings.layers[kWireLayer].velocityDepth = 0.0f;
    CHECK_THAT(probe::rms(EngineRig(settings).play(9600, soft).left), WithinRel(probe::rms(EngineRig(settings).play(9600, hard).left), 0.001f));
}

TEST_CASE("Pressure raises only the layers with pressure depth", "[engine][touch]") {
    const std::vector<InputEvent> events{ NoteOn{ .note = kHighKey }, Pressure{ .sample = 4800, .amount = 1.0f } };
    auto settings = heldTom();
    settings.effects.limiterEnabled = false;
    const float plain = levelAt(EngineRig(settings).play(48000, events), kHighHz);
    settings.layers[kBodyLayer].pressureDepth = 1.0f;
    CHECK_THAT(levelAt(EngineRig(settings).play(48000, events), kHighHz) / plain, WithinAbs(2.0, 0.02));
}

TEST_CASE("Key pressure reaches only its own key and channel", "[engine][touch]") {
    auto settings = heldTom();
    settings.effects.limiterEnabled = false;
    settings.layers[kBodyLayer].pressureDepth = 1.0f;
    const auto levelWith = [&settings](const Pressure& pressure) {
        return levelAt(EngineRig(settings).play(24000, { NoteOn{ .note = kHighKey }, pressure }), kHighHz);
    };
    const float plain = levelWith({ .sample = 4800, .note = kHighKey, .amount = 0.0f });
    CHECK(levelWith({ .sample = 4800, .note = kHighKey, .amount = 1.0f }) > plain * 1.9f);
    CHECK(levelWith({ .sample = 4800, .note = kHigherKey, .amount = 1.0f }) == plain);
    CHECK(levelWith({ .sample = 4800, .note = kHighKey, .channel = 2, .amount = 1.0f }) == plain);
}

TEST_CASE("Pressure fades in", "[engine][touch]") {
    auto settings = heldTom();
    settings.zeroLatency = true;
    settings.effects.limiterEnabled = false;
    const std::vector<InputEvent> events{ NoteOn{ .note = kHighKey }, Pressure{ .sample = 4800, .amount = 1.0f } };
    const auto firstMs = [&settings, &events] { return probe::rms(probe::slice(EngineRig(settings).play(9600, events).left, 100.0, 1.0, kRate)); };
    const float plain = firstMs();
    settings.layers[kBodyLayer].pressureDepth = 1.0f;
    CHECK(firstMs() < plain * 1.5f);
}

TEST_CASE("A new note starts without the pressure of earlier notes", "[engine][touch]") {
    auto settings = heldTom();
    settings.effects.limiterEnabled = false;
    settings.layers[kBodyLayer].pressureDepth = 1.0f;
    const std::vector<InputEvent> note{ NoteOn{ .note = kHighKey } };
    EngineRig rig(settings);
    // More notes than voices, so that the last one gets a used voice.
    constexpr int kNotes = static_cast<int>(HitPool::kPolyphony) * HitPool::kMaxStrokes + 1;
    std::vector<InputEvent> pressed;
    std::ranges::for_each(std::views::iota(0, kNotes), [&pressed](int index) {
        pressed.insert(pressed.end(), { NoteOn{ .sample = 100 * index, .note = kHighKey }, Pressure{ .sample = 100 * index + 1, .amount = 1.0f } });
    });
    (void)rig.play(100 * kNotes, pressed);
    CHECK_THAT(levelAt(rig.play(24000, note), kHighHz), WithinRel(levelAt(EngineRig(settings).play(24000, note), kHighHz), 0.01f));
}

TEST_CASE("A flam starts at the note and the main stroke follows the last grace stroke", "[engine][flam]") {
    auto settings = onlyLayer(kStrikeLayer);
    settings.zeroLatency = true;
    settings.flam = { .strokes = 3, .spreadMs = 20.0f, .decayMs = 4.0f, .jitter = 0.0f, .width = 0.0f, .level = 0.5f };
    const auto take = EngineRig(settings).play(9600, { NoteOn{} });
    const auto loudest = [&](double startMs) { return probe::peak(probe::slice(take.left, startMs, 10.0, kRate)); };
    CHECK(loudest(0.0) > 0.05f);
    CHECK(loudest(20.0) > loudest(0.0) * 1.2f);
    CHECK(loudest(40.0) > loudest(20.0) * 1.5f);
    CHECK(probe::peak(probe::slice(take.left, 50.0, 100.0, kRate)) < 0.001f);
}

TEST_CASE("Flam decay sets the length of the grace strokes", "[engine][flam]") {
    const auto levelBeforeNextStroke = [](float decayMs) {
        auto settings = steadyTom();
        settings.zeroLatency = true;
        settings.flam = { .strokes = 2, .spreadMs = 40.0f, .decayMs = decayMs, .jitter = 0.0f };
        return probe::rms(probe::slice(EngineRig(settings).play(9600, { NoteOn{ .note = kHighKey } }).left, 20.0, 18.0, kRate));
    };
    CHECK(levelBeforeNextStroke(20.0f) > levelBeforeNextStroke(4.0f) * 4.0f);
}

TEST_CASE("Every stroke of a flam and every hit has its own noise", "[engine][flam]") {
    auto settings = onlyLayer(kWireLayer);
    settings.zeroLatency = true;
    settings.flam = { .strokes = 3, .spreadMs = 40.0f, .decayMs = 500.0f, .jitter = 0.0f, .width = 0.0f, .level = 1.0f };
    EngineRig rig(settings);
    // The share of one stretch of sound that another one repeats.
    const auto likeness = [](std::span<const float> a, std::span<const float> b) {
        return std::abs(std::inner_product(a.begin(), a.end(), b.begin(), 0.0f)) / (static_cast<float>(a.size()) * probe::rms(a) * probe::rms(b));
    };
    const auto first = rig.play(48000, { NoteOn{} }).left;
    const auto second = rig.play(48000, { NoteOn{} }).left;
    CHECK(likeness(probe::slice(first, 0.0, 10.0, kRate), probe::slice(first, 40.0, 10.0, kRate)) < 0.5f);
    CHECK(likeness(probe::slice(first, 0.0, 10.0, kRate), probe::slice(second, 0.0, 10.0, kRate)) < 0.5f);
}

TEST_CASE("Flam strokes alternate sides", "[engine][flam]") {
    auto settings = onlyLayer(kStrikeLayer);
    settings.zeroLatency = true;
    settings.flam = { .strokes = 3, .spreadMs = 20.0f, .decayMs = 4.0f, .jitter = 0.0f, .width = 1.0f, .level = 1.0f };
    const auto take = EngineRig(settings).play(9600, { NoteOn{} });
    CHECK(probe::rms(probe::slice(take.left, 0.0, 10.0, kRate)) > probe::rms(probe::slice(take.right, 0.0, 10.0, kRate)) * 1.2f);
    CHECK(probe::rms(probe::slice(take.right, 20.0, 10.0, kRate)) > probe::rms(probe::slice(take.left, 20.0, 10.0, kRate)) * 1.2f);
}

TEST_CASE("Jitter never delays the first stroke of a flam", "[engine][flam]") {
    auto settings = onlyLayer(kStrikeLayer);
    settings.zeroLatency = true;
    settings.flam = { .strokes = 3, .spreadMs = 40.0f, .jitter = 1.0f };
    EngineRig rig(settings);
    // Every hit draws its own jitter.
    const auto startsLate = [&rig](int) { return probe::peak(probe::slice(rig.play(9600, { NoteOn{} }).left, 0.0, 1.0, kRate)) < 0.01f; };
    CHECK(std::ranges::none_of(std::views::iota(0, 8), startsLate));
}

TEST_CASE("A new hit cancels the strokes that the last flam still owes", "[engine][flam]") {
    auto settings = onlyLayer(kStrikeLayer);
    settings.zeroLatency = true;
    settings.flam = { .strokes = 3, .spreadMs = 40.0f, .decayMs = 4.0f, .jitter = 0.0f, .width = 0.0f, .level = 0.5f };
    EngineRig rig(settings);
    (void)rig.play(480, { NoteOn{} });
    rig.settings.flam.strokes = 1;
    const auto take = rig.play(9600, { NoteOn{} });
    CHECK(probe::peak(probe::slice(take.left, 0.0, 10.0, kRate)) > 0.1f);
    CHECK(probe::peak(probe::slice(take.left, 15.0, 150.0, kRate)) < 0.001f);
}

TEST_CASE("The layer outputs line up with the main output", "[engine][layers]") {
    const auto largestGap = [](bool isZeroLatency) {
        EngineSettings settings;
        settings.zeroLatency = isZeroLatency;
        settings.effects.ceiling = 1.0f;
        settings.effects.outputGain = 0.25f;
        const auto take = EngineRig(settings).play(9600, { NoteOn{} });
        REQUIRE(probe::peak(take.left) > 0.1f);
        std::vector<float> difference(take.left.size());
        std::ranges::transform(std::views::iota(size_t{ 0 }, difference.size()), difference.begin(), [&take](size_t index) {
            return take.left[index] - 0.25f * (take.layers[0][index] + take.layers[2][index] + take.layers[4][index]);
        });
        return probe::peak(difference);
    };
    CHECK(largestGap(false) < 0.0001f);
    CHECK(largestGap(true) < 0.0001f);
}

TEST_CASE("The layer high-pass removes the low end", "[engine][layers]") {
    auto settings = steadyTom();
    const float open = levelAt(EngineRig(settings).play(24000, { NoteOn{ .note = kBaseKey } }), kRootHz);
    settings.layers[kBodyLayer].highPassHz = 1100.0f;
    // A 12 dB per octave filter is 40 dB down one decade below its cutoff.
    CHECK_THAT(probe::decibels(levelAt(EngineRig(settings).play(24000, { NoteOn{ .note = kBaseKey } }), kRootHz) / open), WithinAbs(-40.0, 1.0));
}

TEST_CASE("The layer low-pass darkens the wires", "[engine][layers]") {
    auto settings = onlyLayer(kWireLayer);
    const float open = probe::brightness(EngineRig(settings).play(9600, { NoteOn{} }).left);
    settings.layers[kWireLayer].lowPassHz = 1500.0f;
    CHECK(probe::brightness(EngineRig(settings).play(9600, { NoteOn{} }).left) < open * 0.4f);
}

TEST_CASE("A layer filter glides to its new frequency", "[engine][layers]") {
    EngineRig rig(steadyTom());
    const auto before = rig.play(4800, { NoteOn{ .note = kHighKey } });
    rig.settings.layers[kBodyLayer].lowPassHz = 40.0f;
    const auto after = rig.play(24000);
    CHECK(probe::rms(probe::slice(after.left, 0.0, 5.0, kRate)) > probe::rms(probe::slice(before.left, 95.0, 5.0, kRate)) * 0.8f);
    CHECK(probe::rms(probe::slice(after.left, 100.0, 50.0, kRate)) < 0.02f);
}

TEST_CASE("Beat End turns a hit into a swell that ends on the beat", "[engine][reverse]") {
    auto settings = steadyTom();
    settings.zeroLatency = true;
    settings.voice.bodyDecayMs = 400.0f;
    settings.effects.reverseMode = ReverseSyncMode::beatEnd;
    const auto take = EngineRig(settings).play(kBeatSamples + 4800, { NoteOn{ .note = kBaseKey } });
    CHECK(probe::rms(probe::slice(take.left, 440.0, 50.0, kRate)) > probe::rms(probe::slice(take.left, 150.0, 50.0, kRate)) * 2.0f);
    CHECK(probe::peak(probe::slice(take.left, 500.5, 90.0, kRate)) == 0.0f);
}

TEST_CASE("CC 20 reverses hits towards the next beat", "[engine][reverse]") {
    EngineRig rig(steadyTom());
    (void)rig.play(480, { ControlChange{ .controller = 20, .value = 127 }, NoteOn{ .sample = 1 } });
    CHECK(rig.engine.isReversing());
}

TEST_CASE("Half reverse mix keeps the forward hit at half level", "[engine][reverse]") {
    auto settings = steadyTom();
    settings.effects.reverseMode = ReverseSyncMode::beatEnd;
    settings.effects.reverseMix = 0.5f;
    const float forward = probe::peak(probe::slice(EngineRig(steadyTom()).play(4800, { NoteOn{} }).left, 0.0, 30.0, kRate));
    const float mixed = probe::peak(probe::slice(EngineRig(settings).play(4800, { NoteOn{} }).left, 0.0, 30.0, kRate));
    CHECK_THAT(mixed / forward, WithinAbs(0.5, 0.08));
}

TEST_CASE("A forward hit leaves a running swell alone", "[engine][reverse]") {
    auto settings = steadyTom();
    settings.effects.reverseMode = ReverseSyncMode::beatEnd;
    EngineRig rig(settings);
    (void)rig.play(4800, { NoteOn{} });
    rig.settings.effects.reverseMode = ReverseSyncMode::off;
    (void)rig.play(4800, { NoteOn{} });
    CHECK(rig.engine.isReversing());
}

TEST_CASE("A new swell takes over from a running one", "[engine][reverse]") {
    auto settings = steadyTom();
    settings.effects.reverseMode = ReverseSyncMode::beatEnd;
    const auto take = EngineRig(settings).play(kBeatSamples, { NoteOn{ .note = kHighKey }, NoteOn{ .sample = 4800, .note = kHigherKey } });
    CHECK(levelAt(take, kHighHz) < levelAt(take, kHigherHz) * 0.05f);
}

TEST_CASE("While the host is stopped a swell lasts one whole step", "[engine][reverse]") {
    auto settings = steadyTom();
    settings.effects.reverseMode = ReverseSyncMode::halfBeat;
    EngineRig rig(settings);
    rig.transport.isPlaying = false;
    rig.transport.ppq = 7.4;
    (void)rig.play(kBeatSamples / 2 - 480, { NoteOn{} });
    CHECK(rig.engine.isReversing());
    (void)rig.play(960);
    CHECK_FALSE(rig.engine.isReversing());
}

TEST_CASE("A swell follows a tempo change to its beat", "[engine][reverse]") {
    auto settings = steadyTom();
    settings.effects.reverseMode = ReverseSyncMode::beatEnd;
    EngineRig rig(settings);
    (void)rig.play(kBeatSamples / 2, { NoteOn{} });
    rig.transport.bpm = 2.0 * kBpm;
    (void)rig.play(kBeatSamples / 4 - 240);
    CHECK(rig.engine.isReversing());
    (void)rig.play(480);
    CHECK_FALSE(rig.engine.isReversing());
}

TEST_CASE("A host position with a rounding error does not stop a swell", "[engine][reverse]") {
    auto settings = steadyTom();
    settings.effects.reverseMode = ReverseSyncMode::beatEnd;
    EngineRig rig(settings);
    (void)rig.play(4800, { NoteOn{} });
    *rig.transport.ppq += 0.001;
    (void)rig.play(4800);
    CHECK(rig.engine.isReversing());
}

TEST_CASE("A swell stops when the host stops or jumps", "[engine][reverse]") {
    auto settings = steadyTom();
    settings.effects.reverseMode = ReverseSyncMode::beatEnd;
    EngineRig stopped(settings);
    (void)stopped.play(4800, { NoteOn{} });
    stopped.transport.isPlaying = false;
    (void)stopped.play(960);
    CHECK_FALSE(stopped.engine.isReversing());
    EngineRig jumped(settings);
    (void)jumped.play(4800, { NoteOn{} });
    jumped.transport.ppq = 40.0;
    (void)jumped.play(960);
    CHECK_FALSE(jumped.engine.isReversing());
}

TEST_CASE("A roll plays every sixteenth at any block size", "[engine][roll]") {
    CHECK(hitsIn(EngineRig(rolling()).play(kBeatSamples * 4, {}, 37)) == 16);
    CHECK(hitsIn(EngineRig(rolling()).play(kBeatSamples * 4, {}, 4096)) == 16);
}

TEST_CASE("A roll waits while the host is stopped", "[engine][roll]") {
    EngineRig rig(rolling());
    rig.transport.isPlaying = false;
    CHECK(hitsIn(rig.play(kBeatSamples)) == 0);
}

TEST_CASE("Zero roll probability plays nothing", "[engine][roll]") {
    auto settings = rolling();
    settings.roll.probability = 0.0f;
    CHECK(hitsIn(EngineRig(settings).play(kBeatSamples)) == 0);
}

TEST_CASE("Half roll probability skips some steps, and the same ones on every pass", "[engine][roll]") {
    auto settings = rolling();
    settings.roll.probability = 0.5f;
    const auto take = EngineRig(settings).play(kBeatSamples * 16);
    CHECK(take.left == EngineRig(settings).play(kBeatSamples * 16).left);
    CHECK(hitsIn(take) > 16);
    CHECK(hitsIn(take) < 48);
}

TEST_CASE("Roll accents are louder than the hits between them", "[engine][roll]") {
    auto settings = rolling();
    settings.zeroLatency = true;
    const auto take = EngineRig(settings).play(kBeatSamples);
    CHECK(probe::peak(probe::slice(take.left, 0.0, 100.0, kRate)) > probe::peak(probe::slice(take.left, 126.0, 100.0, kRate)) * 2.0f);
}

TEST_CASE("Without a host position the engine keeps its own beat", "[engine][roll]") {
    EngineRig rig(rolling());
    rig.transport.ppq = std::nullopt;
    CHECK(hitsIn(rig.play(kBeatSamples * 2)) == 8);
    CHECK_THAT(rig.engine.beatPosition(), WithinAbs(2.0, 0.001));
}

TEST_CASE("Without a host position every start begins on the beat", "[engine][roll]") {
    EngineRig rig(rolling());
    rig.transport.ppq = std::nullopt;
    (void)rig.play(kBeatSamples / 3);
    rig.transport.isPlaying = false;
    (void)rig.play(480);
    rig.transport.isPlaying = true;
    (void)rig.play(kBeatSamples / 2);
    CHECK_THAT(rig.engine.beatPosition(), WithinAbs(0.5, 0.001));
}

TEST_CASE("A tempo that is not a number counts as 120 BPM", "[engine][roll]") {
    EngineRig rig(rolling());
    rig.transport = { .bpm = std::numeric_limits<double>::quiet_NaN(), .isPlaying = true };
    CHECK(hitsIn(rig.play(kBeatSamples)) == 4);
}

TEST_CASE("Freeze plays the stored hit for every key", "[engine][freeze]") {
    auto settings = steadyTom();
    const auto frozen = renderStems(settings.voice, { .noteHz = 110.0 }, kRate);
    settings.frozen = &frozen;
    settings.voice.bodyDecayMs = 20.0f;
    const auto take = EngineRig(settings).play(48000, { NoteOn{ .note = 81 } });
    CHECK_THAT(latePitch(take), WithinRel(kRootHz, 0.002));
}

TEST_CASE("Layer levels stay live while a hit is frozen", "[engine][freeze]") {
    auto settings = steadyTom();
    const auto frozen = renderStems(settings.voice, { .noteHz = 110.0 }, kRate);
    settings.frozen = &frozen;
    settings.layers[kBodyLayer].level = 0.0f;
    CHECK(probe::peak(EngineRig(settings).play(4800, { NoteOn{} }).left) == 0.0f);
}

TEST_CASE("Output gain cannot push the signal past the ceiling", "[engine][output]") {
    EngineSettings settings;
    settings.effects.outputGain = 8.0f;
    settings.effects.ceiling = 0.5f;
    CHECK(probe::peak(EngineRig(settings).play(9600, { NoteOn{} }).left) <= 0.5f);
    settings.effects.limiterEnabled = false;
    CHECK(probe::peak(EngineRig(settings).play(9600, { NoteOn{} }).left) > 1.0f);
}

TEST_CASE("Zero-latency mode removes the limiter delay", "[engine][output]") {
    const auto firstSound = [](const Take& take) {
        return std::distance(take.left.begin(), std::ranges::find_if(take.left, [](float sample) { return std::abs(sample) > 0.001f; }));
    };
    auto settings = onlyLayer(kStrikeLayer);
    const auto delayed = firstSound(EngineRig(settings).play(4800, { NoteOn{} }));
    settings.zeroLatency = true;
    CHECK(delayed - firstSound(EngineRig(settings).play(4800, { NoteOn{} })) == SmackEngine::kLatencySamples);
}

TEST_CASE("The output does not depend on the block size", "[engine][output]") {
    const std::vector<InputEvent> events{ NoteOn{ .sample = 10 }, NoteOn{ .sample = 7001, .note = 60 } };
    const auto small = EngineRig().play(14400, events, 33);
    const auto large = EngineRig().play(14400, events, 4096);
    std::vector<float> difference(small.left.size());
    std::ranges::transform(small.left, large.left, difference.begin(), std::minus<>{});
    CHECK(probe::peak(difference) < 0.0001f);
}

TEST_CASE("The reverb gate reopens on every hit", "[engine][output]") {
    auto settings = onlyLayer(kStrikeLayer);
    settings.effects.reverb = { .decayMs = 1500.0f, .gateMs = 150.0f, .mix = 1.0f };
    const auto take = EngineRig(settings).play(48000, { NoteOn{}, NoteOn{ .sample = 24000 } });
    CHECK(probe::rms(probe::slice(take.left, 250.0, 200.0, kRate)) == 0.0f);
    CHECK(probe::rms(probe::slice(take.left, 550.0, 80.0, kRate)) > 0.0001f);
}

TEST_CASE("The reverb gate stays open until a swell lands", "[engine][output]") {
    auto settings = steadyTom();
    settings.effects.reverseMode = ReverseSyncMode::beatEnd;
    settings.effects.reverb = { .decayMs = 1500.0f, .gateMs = 100.0f, .mix = 1.0f };
    const auto take = EngineRig(settings).play(48000, { NoteOn{} });
    CHECK(probe::rms(probe::slice(take.left, 520.0, 70.0, kRate)) > 0.0001f);
    CHECK(probe::rms(probe::slice(take.left, 650.0, 100.0, kRate)) == 0.0f);
}

TEST_CASE("A hit after silence uses the new settings from its first sample", "[engine][output]") {
    auto settings = onlyLayer(kStrikeLayer);
    settings.zeroLatency = true;
    auto quiet = settings;
    quiet.layers[kStrikeLayer].level = 0.1f;
    quiet.effects.outputGain = 0.1f;
    EngineRig rig(quiet);
    (void)rig.play(24000, { NoteOn{} });
    rig.settings = settings;
    const auto later = rig.play(4800, { NoteOn{ .sample = 1 } });
    const auto fresh = EngineRig(settings).play(4800, { NoteOn{ .sample = 1 } });
    CHECK_THAT(probe::peak(probe::slice(later.left, 0.0, 1.0, kRate)), WithinRel(probe::peak(probe::slice(fresh.left, 0.0, 1.0, kRate)), 0.15f));
}

TEST_CASE("Echoes and early reflections sound after a short hit has ended", "[engine][output]") {
    auto settings = onlyLayer(kStrikeLayer);
    settings.voice.strikeMs = 2.0f;
    settings.voice.bodyDecayMs = 2.0f;
    settings.voice.wireHoldMs = 0.0f;
    settings.voice.wireDecayMs = 2.0f;
    const auto lateLevel = [&settings] { return probe::peak(probe::slice(EngineRig(settings).play(24000, { NoteOn{} }).left, 15.0, 400.0, kRate)); };
    REQUIRE(lateLevel() == 0.0f);
    settings.effects.reverb.mix = 1.0f;
    CHECK(lateLevel() > 0.001f);
    settings.effects.reverb.mix = 0.0f;
    settings.effects.echoMix = 1.0f;
    CHECK(lateLevel() > 0.05f);
}

TEST_CASE("Broken input cannot break the output", "[engine][output]") {
    constexpr float kNaN = std::numeric_limits<float>::quiet_NaN();
    EngineRig rig;
    rig.transport.bpm = 0.0;
    const auto take = rig.play(4800, { NoteOn{ .note = 400 }, NoteOn{ .sample = 1, .velocity = kNaN }, PitchBend{ .sample = 2, .semitones = kNaN },
                                       Pressure{ .sample = 3, .amount = kNaN }, ControlChange{ .sample = 4, .controller = 900, .value = 5000 } });
    CHECK(probe::allFinite(take.left));
    CHECK(probe::peak(take.left) > 0.01f);
}

TEST_CASE("The tail counts down to zero", "[engine][output]") {
    EngineRig rig(steadyTom());
    (void)rig.play(4800, { NoteOn{ .note = kHighKey } });
    CHECK_THAT(rig.engine.remainingTailSeconds(), WithinAbs(0.8, 0.05));
    (void)rig.play(48000);
    CHECK(rig.engine.remainingTailSeconds() == 0.0);
}

TEST_CASE("A rendered hit is the engine output without the limiter delay", "[engine][render]") {
    const auto settings = steadyTom();
    const auto take = EngineRig(settings).play(48000, { NoteOn{ .note = kHighKey, .velocity = 0.7f } });
    const auto hit = renderHit(settings, kFromBeatZero, { .note = kHighKey, .velocity = 0.7f }, kRate);
    REQUIRE(hit[0].size() > 24000);
    REQUIRE(hit[0].size() < take.left.size() - SmackEngine::kLatencySamples);
    CHECK(std::ranges::equal(hit[0], std::span(take.left).subspan(SmackEngine::kLatencySamples, hit[0].size())));
    CHECK(std::ranges::equal(hit[1], std::span(take.right).subspan(SmackEngine::kLatencySamples, hit[1].size())));
}

TEST_CASE("A rendered hit starts at once in zero-latency mode too", "[engine][render]") {
    auto settings = onlyLayer(kStrikeLayer);
    settings.zeroLatency = true;
    const auto take = EngineRig(settings).play(4800, { NoteOn{} });
    const auto hit = renderHit(settings, kFromBeatZero, {}, kRate);
    REQUIRE(hit[0].size() > 48);
    CHECK(std::ranges::equal(std::span(hit[0]).first(48), std::span(take.left).first(48)));
}

TEST_CASE("A rendered hit ends with its last audible sample", "[engine][render]") {
    const auto settings = steadyTom();
    const auto hit = renderHit(settings, kFromBeatZero, {}, kRate);
    const auto take = EngineRig(settings).play(96000, { NoteOn{} });
    REQUIRE_FALSE(hit[0].empty());
    CHECK(hit[0].size() == hit[1].size());
    CHECK(std::max(std::abs(hit[0].back()), std::abs(hit[1].back())) > 0.0f);
    CHECK(probe::peak(std::span(take.left).subspan(SmackEngine::kLatencySamples + hit[0].size())) < 0.0002f);
}

TEST_CASE("A rendered hit lasts as long as its longer side", "[engine][render]") {
    FrozenHit stored;
    stored.stems.fill(std::vector<float>(4800, 0.0f));
    stored.stems[1].assign(4800, 0.5f);
    stored.sampleRate = kRate;
    auto settings = onlyLayer(kBodyLayer);
    settings.frozen = &stored;
    CHECK(renderHit(settings, {}, NoteOn{}, kRate)[0].size() > 4700);
}

TEST_CASE("A rendered hit in Hold mode lets go of the key after the decay", "[engine][render]") {
    auto settings = heldTom();
    settings.voice.ampAttackMs = 10.0f;
    settings.voice.ampDecayMs = 90.0f;
    settings.voice.ampSustain = 1.0f;
    const auto hit = renderHit(settings, kFromBeatZero, {}, kRate);
    // 100 ms of attack and decay, then the 20 ms release.
    CHECK_THAT(static_cast<double>(hit[0].size()) / kRate, WithinAbs(0.12, 0.03));
}

TEST_CASE("A rendered hit is one hit even while Roll is on", "[engine][render]") {
    const auto single = renderHit(steadyTom(), kFromBeatZero, {}, kRate);
    REQUIRE_FALSE(single[0].empty());
    auto settings = steadyTom();
    settings.roll.isEnabled = true;
    CHECK(renderHit(settings, kFromBeatZero, {}, kRate) == single);
}

TEST_CASE("A rendered hit with an endless tail stops at the longest length", "[engine][render]") {
    auto settings = heldTom();
    settings.voice.ampSustain = 1.0f;
    settings.voice.ampReleaseMs = 60000.0f;
    const auto hit = renderHit(settings, kFromBeatZero, {}, kRate);
    CHECK(hit[0].size() == static_cast<size_t>(kLongestHitSeconds * kRate) - SmackEngine::kLatencySamples);
}

TEST_CASE("A sound without a level renders as an empty hit", "[engine][render]") {
    const auto hit = renderHit(onlyLayer(kNumLayers), kFromBeatZero, {}, kRate);
    CHECK(hit[0].empty());
    CHECK(hit[1].empty());
}

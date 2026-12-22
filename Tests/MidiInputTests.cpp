#include "MidiInput.h"
#include "PluginRig.h"
#include "Presets.h"

#include <catch2/matchers/catch_matchers_floating_point.hpp>

using namespace opensmacker;
using namespace opensmacker::core;
using namespace opensmacker::test;
using Catch::Matchers::WithinAbs;

namespace {

struct MidiRig : ParameterRig {
    std::vector<InputEvent> send(const std::vector<TimedMessage>& messages) {
        juce::MidiBuffer midi;
        std::ranges::for_each(messages, [&midi](const TimedMessage& timed) { midi.addEvent(timed.message, timed.sample); });
        const auto events = input.translate(midi, settings, routing);
        return { events.begin(), events.end() };
    }

    ParameterRouting routing{ state };
    suite::RtSettings settings;
    MidiInput input;
};

template <typename Event>
[[nodiscard]] Event eventAt(const std::vector<InputEvent>& events, size_t index) {
    REQUIRE(events.size() > index);
    REQUIRE(std::holds_alternative<Event>(events[index]));
    return std::get<Event>(events[index]);
}

} // namespace

TEST_CASE("Notes keep their sample, key, velocity and channel", "[midi]") {
    MidiRig rig;
    const auto events = rig.send({ { juce::MidiMessage::noteOn(3, 50, juce::uint8{ 127 }), 10 }, { juce::MidiMessage::noteOff(3, 50), 90 } });
    const auto on = eventAt<NoteOn>(events, 0);
    CHECK(on.sample == 10);
    CHECK(on.note == 50);
    CHECK(on.velocity == 1.0f);
    CHECK(on.channel == 3);
    CHECK_FALSE(on.isAudition);
    const auto off = eventAt<NoteOff>(events, 1);
    CHECK(off.sample == 90);
    CHECK(off.note == 50);
    CHECK(off.channel == 3);
}

TEST_CASE("The channel filter drops every other channel", "[midi]") {
    MidiRig rig;
    rig.settings.midiChannelFilter = 2;
    const auto events = rig.send({ { juce::MidiMessage::noteOn(1, 50, 1.0f) }, { juce::MidiMessage::noteOn(2, 60, 1.0f) },
                                   { juce::MidiMessage::controllerEvent(3, 7, 0) } });
    REQUIRE(events.size() == 1);
    CHECK(eventAt<NoteOn>(events, 0).note == 60);
}

TEST_CASE("The velocity curve shapes notes", "[midi]") {
    MidiRig rig;
    rig.settings.velocityCurve = 1.0f;
    // 64 / 127 to the power of 0.4.
    CHECK_THAT(eventAt<NoteOn>(rig.send({ { juce::MidiMessage::noteOn(1, 50, juce::uint8{ 64 }) } }), 0).velocity, WithinAbs(0.7602, 0.0005));
}

TEST_CASE("The aftertouch curve shapes key and channel pressure", "[midi]") {
    MidiRig rig;
    rig.settings.aftertouchCurve = 1.0f;
    const auto events = rig.send({ { juce::MidiMessage::aftertouchChange(1, 50, 64) }, { juce::MidiMessage::channelPressureChange(2, 64) } });
    const auto key = eventAt<Pressure>(events, 0);
    CHECK(key.note == 50);
    CHECK_THAT(key.amount, WithinAbs(0.7602, 0.0005));
    const auto channel = eventAt<Pressure>(events, 1);
    CHECK_FALSE(channel.note.has_value());
    CHECK(channel.channel == 2);
    CHECK_THAT(channel.amount, WithinAbs(0.7602, 0.0005));
}

TEST_CASE("Scale lock moves a key, its pressure and its release to the same note", "[midi]") {
    MidiRig rig;
    rig.settings.scaleLockRoot = 0;
    rig.settings.scaleLockType = static_cast<int>(suite::ScaleLockType::Major);
    const auto events = rig.send({ { juce::MidiMessage::noteOn(1, 61, 1.0f) }, { juce::MidiMessage::aftertouchChange(1, 61, 64) },
                                   { juce::MidiMessage::noteOff(1, 61) } });
    CHECK(eventAt<NoteOn>(events, 0).note == 60);
    CHECK(eventAt<Pressure>(events, 1).note == 60);
    CHECK(eventAt<NoteOff>(events, 2).note == 60);
}

TEST_CASE("The pitch wheel covers two semitones or the range from the settings", "[midi]") {
    MidiRig rig;
    CHECK(eventAt<PitchBend>(rig.send({ { juce::MidiMessage::pitchWheel(1, 0) } }), 0).semitones == -2.0f);
    CHECK(eventAt<PitchBend>(rig.send({ { juce::MidiMessage::pitchWheel(1, 8192) } }), 0).semitones == 0.0f);
    rig.settings.pitchBendRangeOverride = 12;
    CHECK(eventAt<PitchBend>(rig.send({ { juce::MidiMessage::pitchWheel(1, 0) } }), 0).semitones == -12.0f);
}

TEST_CASE("An inverted pedal holds when its controller is at zero", "[midi]") {
    MidiRig rig;
    CHECK(eventAt<ControlChange>(rig.send({ { juce::MidiMessage::controllerEvent(1, 64, 0) } }), 0).value == 0);
    rig.settings.sustainInverted = true;
    CHECK(eventAt<ControlChange>(rig.send({ { juce::MidiMessage::controllerEvent(1, 64, 0) } }), 0).value == 127);
    CHECK(eventAt<ControlChange>(rig.send({ { juce::MidiMessage::controllerEvent(1, 7, 100) } }), 0).value == 100);
}

TEST_CASE("Program Change asks for its program once", "[midi][program]") {
    MidiRig rig;
    CHECK_FALSE(rig.input.takeProgram().has_value());
    CHECK(rig.send({ { juce::MidiMessage::programChange(1, 12) } }).empty());
    CHECK(rig.input.takeProgram() == 12);
    CHECK_FALSE(rig.input.takeProgram().has_value());
}

TEST_CASE("Program Change to a number without a preset does nothing", "[midi][program]") {
    MidiRig rig;
    rig.send({ { juce::MidiMessage::programChange(1, static_cast<int>(presets::factoryPresets().size())) } });
    CHECK_FALSE(rig.input.takeProgram().has_value());
    rig.send({ { juce::MidiMessage::controllerEvent(1, 32, 1) }, { juce::MidiMessage::programChange(1, 12) } });
    CHECK_FALSE(rig.input.takeProgram().has_value());
    rig.send({ { juce::MidiMessage::controllerEvent(1, 32, 0) }, { juce::MidiMessage::programChange(1, 12) } });
    CHECK(rig.input.takeProgram() == 12);
}

TEST_CASE("Program Change can be turned off", "[midi][program]") {
    MidiRig rig;
    rig.settings.ignoreProgramChange = true;
    rig.send({ { juce::MidiMessage::programChange(1, 12) } });
    CHECK_FALSE(rig.input.takeProgram().has_value());
}

TEST_CASE("Bank select reaches the engine only when a control uses it", "[midi][program]") {
    MidiRig rig;
    const std::vector<TimedMessage> bankSelect{ { juce::MidiMessage::controllerEvent(1, 0, 5) }, { juce::MidiMessage::controllerEvent(1, 32, 5) } };
    CHECK(rig.send(bankSelect).empty());
    rig.routing.assignCc(params::kBodyLevel, 0);
    rig.routing.assignCc(params::kWireLevel, 32);
    const auto events = rig.send(bankSelect);
    CHECK(eventAt<ControlChange>(events, 0).controller == 0);
    CHECK(eventAt<ControlChange>(events, 1).controller == 32);
}

TEST_CASE("The Audition button plays the root once, before the notes of the block", "[midi][audition]") {
    MidiRig rig;
    rig.input.audition();
    const auto events = rig.send({ { juce::MidiMessage::noteOn(1, 50, 1.0f), 100 } });
    CHECK(eventAt<NoteOn>(events, 0).isAudition);
    CHECK(eventAt<NoteOn>(events, 0).sample == 0);
    CHECK(eventAt<NoteOn>(events, 1).note == 50);
    CHECK(rig.send({}).empty());
}

TEST_CASE("A controller on Audition plays at its own sample", "[midi][audition]") {
    MidiRig rig;
    rig.routing.assignCc("audition", 40);
    const auto events = rig.send({ { juce::MidiMessage::controllerEvent(1, 40, 127), 321 } });
    CHECK(eventAt<ControlChange>(events, 0).controller == 40);
    CHECK(eventAt<NoteOn>(events, 1).isAudition);
    CHECK(eventAt<NoteOn>(events, 1).sample == 321);
}

TEST_CASE("Panic stops the sound and resets the controllers before the notes of the block", "[midi]") {
    MidiRig rig;
    rig.input.panic();
    const auto events = rig.send({ { juce::MidiMessage::noteOn(1, 50, 1.0f) } });
    CHECK(eventAt<ControlChange>(events, 0).controller == 120);
    CHECK(eventAt<ControlChange>(events, 1).controller == 121);
    CHECK(eventAt<NoteOn>(events, 2).note == 50);
    CHECK(rig.send({}).empty());
}

TEST_CASE("The last hit is known by its note and velocity", "[midi]") {
    MidiRig rig;
    CHECK_FALSE(rig.input.lastNote().has_value());
    CHECK(rig.input.lastVelocity() == 1.0f);
    rig.settings.scaleLockType = static_cast<int>(suite::ScaleLockType::Major);
    rig.send({ { juce::MidiMessage::noteOn(1, 61, juce::uint8{ 64 }) } });
    CHECK(rig.input.lastNote() == 60);
    CHECK_THAT(rig.input.lastVelocity(), WithinAbs(0.5039, 0.0005));
    rig.input.audition();
    rig.send({});
    CHECK_FALSE(rig.input.lastNote().has_value());
    CHECK(rig.input.lastVelocity() == 1.0f);
}

TEST_CASE("System messages are skipped", "[midi]") {
    MidiRig rig;
    const std::array<juce::uint8, 6> sysEx{ 0x7e, 0x7f, 0x09, 0x01, 0x00, 0x00 };
    CHECK(rig.send({ { juce::MidiMessage::createSysExMessage(sysEx.data(), 6) }, { juce::MidiMessage::midiClock() } }).empty());
}

TEST_CASE("A damaged controller number is skipped", "[midi]") {
    MidiRig rig;
    CHECK(rig.send({ { juce::MidiMessage(0xb0, 200, 127) } }).empty());
}

TEST_CASE("More events than a block can hold are dropped", "[midi]") {
    MidiRig rig;
    const std::vector<TimedMessage> flood(9000, { juce::MidiMessage::noteOn(1, 50, 1.0f) });
    CHECK(rig.send(flood).size() == 8192);
}

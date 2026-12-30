#include "MidiInput.h"

#include "Presets.h"

#include <algorithm>

namespace core = opensmacker::core;

MidiInput::MidiInput() : numPrograms_(static_cast<int>(opensmacker::presets::factoryPresets().size())) { events_.reserve(kMaxEvents); }

std::span<const core::InputEvent> MidiInput::translate(const juce::MidiBuffer& midi, const suite::RtSettings& settings, ParameterRouting& routing) noexcept {
    events_.clear();
    const auto add = [this](const core::InputEvent& event) {
        if (events_.size() < kMaxEvents) events_.push_back(event);
    };
    const auto strike = [&](const core::NoteOn& note) {
        add(note);
        lastNote_.store(note.isAudition ? kNone : note.note);
        lastVelocity_.store(note.velocity);
    };
    if (isPanicDue_.exchange(false)) {
        add(core::ControlChange{ .controller = 120 });
        add(core::ControlChange{ .controller = 121 });
    }
    if (isAuditionDue_.exchange(false)) strike({ .isAudition = true });

    const auto assigned = routing.assignedControllers();
    const auto keyOf = [&settings](const juce::MidiMessage& message) {
        return suite::applyScaleLock(message.getNoteNumber(), settings.scaleLockRoot, static_cast<suite::ScaleLockType>(settings.scaleLockType));
    };
    const auto pressure = [&settings](int value) { return suite::shapeCurve01(static_cast<float>(value) / 127.0f, settings.aftertouchCurve); };
    std::ranges::for_each(midi, [&](const juce::MidiMessageMetadata& metadata) {
        // A copy of a SysEx message would allocate.
        if (metadata.numBytes > 3) return;
        const auto message = metadata.getMessage();
        const int channel = message.getChannel();
        const int sample = metadata.samplePosition;
        if (settings.midiChannelFilter > 0 && channel != settings.midiChannelFilter) return;

        if (message.isNoteOn()) {
            const float velocity = suite::shapeCurve01(message.getFloatVelocity(), settings.velocityCurve);
            return strike({ .sample = sample, .note = keyOf(message), .velocity = velocity, .channel = channel });
        }
        if (message.isNoteOff()) return add(core::NoteOff{ .sample = sample, .note = keyOf(message), .channel = channel });
        if (message.isAftertouch())
            return add(core::Pressure{ .sample = sample, .note = keyOf(message), .channel = channel, .amount = pressure(message.getAfterTouchValue()) });
        if (message.isChannelPressure())
            return add(core::Pressure{ .sample = sample, .channel = channel, .amount = pressure(message.getChannelPressureValue()) });
        if (message.isPitchWheel()) {
            const int range = settings.pitchBendRangeOverride > 0 ? settings.pitchBendRangeOverride : 2;
            const int fromCentre = (message.getPitchWheelValue() - 8192) * range;
            return add(core::PitchBend{ .sample = sample, .semitones = static_cast<float>(fromCentre) / 8192.0f });
        }
        if (message.isProgramChange()) {
            const int program = 128 * (128 * bankMsb_ + bankLsb_) + message.getProgramChangeNumber();
            if (!settings.ignoreProgramChange && program < numPrograms_) program_.store(program);
            return;
        }
        const int controller = message.getControllerNumber();
        // JUCE lets a damaged number above 127 through.
        if (!message.isController() || controller > 127) return;

        const int value = message.getControllerValue();
        const bool isAssigned = assigned[static_cast<size_t>(controller)];
        const bool isLearning = routing.isLearning();
        if (controller == 0 && !isAssigned && !isLearning) {
            bankMsb_ = value;
            return;
        }
        if (controller == 32 && !isAssigned && !isLearning) {
            bankLsb_ = value;
            return;
        }
        const int played = controller == 64 && settings.sustainInverted ? 127 - value : value;
        add(core::ControlChange{ .sample = sample, .controller = controller, .value = played });
        if (routing.captureActionCc(controller, played)) strike({ .sample = sample, .isAudition = true });
    });
    return events_;
}

std::optional<int> MidiInput::takeProgram() noexcept {
    const int program = program_.exchange(kNone);
    if (program == kNone) return {};
    return program;
}

std::optional<int> MidiInput::lastNote() const noexcept {
    const int note = lastNote_.load();
    if (note == kNone) return {};
    return note;
}

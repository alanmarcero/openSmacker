#pragma once

#include "MidiInput.h"
#include "ParameterRouting.h"
#include "PatchBanks.h"
#include "SmackEngine.h"
#include "suite/AbCompare.h"
#include "suite/ExtendedSettings.h"
#include "suite/LastSessionState.h"
#include "suite/LockFreeQueue.h"
#include "suite/ParameterUndo.h"

#include <array>
#include <atomic>
#include <functional>
#include <juce_audio_processors/juce_audio_processors.h>
#include <memory>
#include <vector>

namespace suite {
class StandaloneAudioBridge;
}

// A copy of all that shapes the last hit, so that another thread can render it.
struct CurrentHit {
    // Keeps settings.frozen alive.
    std::shared_ptr<const opensmacker::core::FrozenHit> stems;
    opensmacker::core::EngineSettings settings;
    opensmacker::core::Transport transport;
    opensmacker::core::NoteOn strike;

    bool operator==(const CurrentHit&) const = default;
    [[nodiscard]] std::array<std::vector<float>, 2> render() const;
};

class OpenSmackerProcessor final : public juce::AudioProcessor, private juce::Timer {
public:
    // The user folder holds the saved presets and the patch banks.
    explicit OpenSmackerProcessor(const juce::File& userFolder =
                                      juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile("Alan Marcero/openSmacker"));
    ~OpenSmackerProcessor() override;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) override;
    void processBlockBypassed(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return tailSeconds_.load(); }

    int getNumPrograms() override;
    int getCurrentProgram() override;
    void setCurrentProgram(int index) override;
    const juce::String getProgramName(int index) override;
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    // Empty when the sound never had a name.
    [[nodiscard]] juce::String presetName() const;
    // With a star after an edit.
    [[nodiscard]] juce::String presetDisplayName() const;
    // Names the current sound after the file that holds it.
    void setUserPreset(const juce::String& name);

    // Without the MIDI setup.
    [[nodiscard]] juce::MemoryBlock captureSound();
    // One undo step. Locked controls keep their values. Without a name, the saved one counts.
    bool applySound(const juce::MemoryBlock& data, const juce::String& name = {});
    void initPatch();
    void revertPatch();
    void mutatePatch(float amount);
    void copyPatch() { clipboard_ = captureSound(); }
    bool pastePatch() { return applySound(clipboard_); }

    bool loadPatch(const suite::PatchRecord& patch);
    bool importPatchFile(const juce::File& file);
    bool savePatch(const juce::String& name);
    bool exportPatchPack(const juce::File& pack);
    [[nodiscard]] PatchBanks& patchBanks() noexcept { return patchBanks_; }

    bool undo() { return history_.undo(); }
    bool redo() { return history_.redo(); }
    [[nodiscard]] bool canUndo() const { return history_.canUndo(); }
    [[nodiscard]] bool canRedo() const { return history_.canRedo(); }
    [[nodiscard]] int abSlot() const noexcept { return ab_.active(); }
    void selectAbSlot(int slot);
    void copyAbSlot(bool aToB);

    [[nodiscard]] suite::ExtendedSettings extendedSettings() const;
    void applyExtendedSettings(const suite::ExtendedSettings& next);

    void triggerAudition() noexcept { midiInput_.audition(); }
    void triggerPanic() noexcept { midiInput_.panic(); }
    // Program changes, buttons on controllers and the frozen hit. Runs on the message thread.
    void runPendingWork();
    [[nodiscard]] ParameterRouting& routing() noexcept { return routing_; }

    static constexpr double kExportRate = 44100.0;
    [[nodiscard]] CurrentHit currentHit() const;
    [[nodiscard]] juce::File renderHitToTemporaryWav() const;

    void setEditorSize(int width, int height) noexcept;
    [[nodiscard]] int editorWidth() const noexcept { return editorWidth_.load(); }
    [[nodiscard]] int editorHeight() const noexcept { return editorHeight_.load(); }

    juce::AudioProcessorValueTreeState parameters;

    // The highest peak since the editor last took it.
    std::atomic<float> displayPeak{ 0.0f };
    static constexpr float kRestingPhase = 1.0f;
    std::atomic<float> displayBeatPhase{ kRestingPhase };

private:
    struct LiveValue {
        void (*apply)(opensmacker::core::EngineSettings& settings, float value);
        const std::atomic<float>* value;
    };

    void timerCallback() override { runPendingWork(); }
    [[nodiscard]] suite::EditContext context() const;
    void setContext(const suite::EditContext& context);
    // Parameters that the sound does not hold go to their defaults.
    void setValues(const juce::ValueTree& sound, bool keepsLocked);
    // For projects and compare slots, which bring their own locks.
    void loadSound(const juce::ValueTree& sound, bool includeMidi);
    // One undo step. A locked Freeze keeps its hit.
    void loadPreset(const juce::String& stepName, suite::EditContext next, const std::function<void()>& load);
    void storeExtendedSettings(const suite::ExtendedSettings& next);
    void updateFrozenHit();
    [[nodiscard]] opensmacker::core::EngineSettings engineSettings(const suite::RtSettings& settings, const opensmacker::core::FrozenHit* hit) const noexcept;

    ParameterRouting routing_{ parameters };
    std::vector<LiveValue> liveValues_;
    const std::atomic<float>* const freeze_;
    const std::atomic<float>* const clockSync_;
    const std::atomic<float>* const tempo_;
    const std::atomic<float>* const timeSignature_;

    opensmacker::core::SmackEngine engine_;
    MidiInput midiInput_;
    std::vector<float> scratchRight_;
    // The events of one part of a long mono block.
    std::vector<opensmacker::core::InputEvent> partEvents_;
    std::atomic<double> tailSeconds_{ 0.0 };
    // From the last block, for hits that the editor renders.
    std::atomic<double> bpm_;
    std::atomic<double> beatsPerBar_{ 4.0 };

    // Guards the next three members. The audio thread takes it only in an offline render.
    juce::CriticalSection stateLock_;
    suite::EditContext context_;
    suite::ExtendedSettings extendedSettings_;
    suite::AbCompare ab_;
    suite::TripleBuffer<std::shared_ptr<const opensmacker::core::FrozenHit>> frozenHit_;
    suite::TripleBuffer<suite::RtSettings> rtSettings_;

    std::atomic<bool> isEdited_{ false };
    std::atomic<int> editorWidth_{ 0 };
    std::atomic<int> editorHeight_{ 0 };
    juce::MemoryBlock clipboard_;
    PatchBanks patchBanks_;
    // The first use creates the bridge, which the audio thread must not do.
    suite::StandaloneAudioBridge& standalone_;
    suite::ParameterUndo history_{ *this };
    suite::LastSessionState lastSession_{ *this, "openSmacker" };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(OpenSmackerProcessor)
};

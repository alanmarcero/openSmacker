#pragma once

#include "suite/PatchBankManager.h"
#include "suite/PresetLibrary.h"

#include <juce_core/juce_core.h>

// The factory presets, the saved presets, and one folder for each user bank.
class PatchBanks {
public:
    explicit PatchBanks(const juce::File& userFolder);

    [[nodiscard]] suite::PatchBankManager& manager() noexcept { return manager_; }
    [[nodiscard]] juce::File presetFolder() const { return library_.directory(); }

    // Reads the folders again.
    void refresh();
    bool save(const juce::String& name, const juce::MemoryBlock& sound);
    bool createBank(const juce::String& name);
    bool importPack(const juce::File& pack);
    // Every saved patch, or the given sound when there are none.
    bool exportPack(const juce::File& pack, const juce::String& soundName, const juce::MemoryBlock& sound);

private:
    juce::File banksFolder_;
    suite::PresetLibrary library_;
    suite::PatchBankManager manager_{ "openSmacker" };
};

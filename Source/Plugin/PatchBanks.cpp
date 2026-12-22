#include "PatchBanks.h"

#include "Presets.h"

#include <algorithm>
#include <iterator>
#include <ranges>

namespace {

constexpr const char* kCategory = "Percussion/Drum";
constexpr const char* kPatchFiles = "*.preset;*.xml;*.fxp";

} // namespace

PatchBanks::PatchBanks(const juce::File& userFolder)
    : banksFolder_(userFolder.getChildFile("UserBanks")), library_("openSmacker", opensmacker::presets::factoryNames()) {
    library_.setDirectory(userFolder.getChildFile("Presets"));
}

void PatchBanks::refresh() {
    suite::BankRecord factory{ .id = "factory", .name = "Factory" };
    std::ranges::transform(opensmacker::presets::factoryNames(), std::back_inserter(factory.patches), [&factory](const juce::String& name) {
        const auto slot = static_cast<int>(factory.patches.size());
        return suite::PatchRecord{ .uri = "factory::" + juce::String(slot),
                                   .bankId = factory.id,
                                   .slotIndex = slot,
                                   .name = name,
                                   .nativeCategory = name.upToFirstOccurrenceOf(" / ", false, false),
                                   .stdCategory = kCategory,
                                   .contentHash = suite::fnv1a64(name.toRawUTF8(), name.getNumBytesAsUTF8()) };
    });

    std::vector<suite::BankRecord> banks{ std::move(factory) };
    const auto addFolder = [&banks](const juce::String& id, const juce::String& name, const juce::File& folder) {
        const auto index = static_cast<int>(banks.size());
        auto& bank = banks.emplace_back(suite::BankRecord{
            .id = id, .name = name, .kind = suite::BankKind::User, .readOnly = false, .originalIndex = index, .folderPath = folder });
        auto files = folder.findChildFiles(juce::File::findFiles, false, kPatchFiles);
        files.sort();
        std::ranges::transform(files, std::back_inserter(bank.patches), [&](const juce::File& file) {
            const auto title = file.getFileNameWithoutExtension();
            juce::MemoryBlock sound;
            file.loadFileAsData(sound);
            return suite::PatchRecord{ .uri = id + "::" + title,
                                       .bankId = id,
                                       .bankIndex = index,
                                       .slotIndex = static_cast<int>(bank.patches.size()),
                                       .name = title,
                                       .nativeCategory = name,
                                       .stdCategory = kCategory,
                                       .contentHash = suite::fnv1a64(sound.getData(), sound.getSize()),
                                       .readOnly = false,
                                       .sourceFile = file };
        });
    };
    addFolder("user_default", "User Presets", presetFolder());
    auto folders = banksFolder_.findChildFiles(juce::File::findDirectories, false);
    folders.sort();
    std::ranges::for_each(folders, [&](const juce::File& folder) { addFolder("user_" + folder.getFileName(), folder.getFileName(), folder); });
    manager_.setBanks(std::move(banks));
}

bool PatchBanks::save(const juce::String& name, const juce::MemoryBlock& sound) {
    if (!library_.save(name, sound)) return false;
    refresh();
    return true;
}

bool PatchBanks::createBank(const juce::String& name) {
    const auto folderName = suite::PresetLibrary::sanitise(name);
    if (folderName.isEmpty() || !banksFolder_.getChildFile(folderName).createDirectory()) return false;
    refresh();
    return true;
}

bool PatchBanks::importPack(const juce::File& pack) {
    // A bank of this name can hold patches that the user edited.
    const auto folder = banksFolder_.getNonexistentChildFile(pack.getFileNameWithoutExtension(), {});
    std::vector<juce::File> files;
    suite::PatchBankManager::extractZipToFolder(pack, folder, files);
    if (folder.getNumberOfChildFiles(juce::File::findFiles, kPatchFiles) == 0) {
        folder.deleteRecursively();
        return false;
    }
    refresh();
    return true;
}

bool PatchBanks::exportPack(const juce::File& pack, const juce::String& soundName, const juce::MemoryBlock& sound) {
    refresh();
    std::vector<juce::File> files;
    std::ranges::for_each(manager_.banks(), [&files](const suite::BankRecord& bank) {
        if (!bank.readOnly) std::ranges::transform(bank.patches, std::back_inserter(files), &suite::PatchRecord::sourceFile);
    });
    if (!files.empty()) return suite::PatchBankManager::exportFilesToZip(pack, files);

    const auto folder = juce::File::createTempFile({});
    const auto file = folder.getChildFile(suite::PresetLibrary::sanitise(soundName) + ".preset");
    const bool isExported = folder.createDirectory() && file.replaceWithData(sound.getData(), sound.getSize())
        && suite::PatchBankManager::exportFilesToZip(pack, { file });
    folder.deleteRecursively();
    return isExported;
}

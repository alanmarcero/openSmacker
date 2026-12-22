#include "PatchBanks.h"
#include "PluginRig.h"
#include "Presets.h"

using namespace opensmacker;
using namespace opensmacker::test;

namespace {

struct BankRig {
    BankRig() { banks.manager().setDatabaseFile(folder.getChildFile("patch-db.json")); }
    ~BankRig() { folder.deleteRecursively(); }

    [[nodiscard]] juce::StringArray patchNames(const juce::String& bankId) {
        juce::StringArray names;
        std::ranges::for_each(banks.manager().query({ .bankId = bankId }), [&names](const suite::PatchRecord& patch) { names.add(patch.name); });
        return names;
    }

    [[nodiscard]] juce::File zipOf(const juce::String& zipName, const juce::String& fileName) const {
        const auto file = folder.getChildFile("source").getChildFile(fileName);
        REQUIRE(file.create().wasOk());
        REQUIRE(file.replaceWithText("drum"));
        const auto zip = folder.getChildFile(zipName);
        REQUIRE(suite::PatchBankManager::exportFilesToZip(zip, { file }));
        return zip;
    }

    juce::File folder = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("openSmacker-test-" + juce::Uuid().toString());
    PatchBanks banks{ folder };
    juce::MemoryBlock sound{ "drum", 4 };
};

} // namespace

TEST_CASE("The library lists each factory preset under its program number", "[library]") {
    BankRig rig;
    rig.banks.refresh();
    const auto factory = rig.banks.manager().query({ .bankId = "factory" });
    REQUIRE(factory.size() == presets::factoryPresets().size());
    // v2 stored favorites under the same address.
    CHECK(factory[17].uri == "factory::17");
    CHECK(factory[17].slotIndex == 17);
    CHECK(factory[17].name == presets::factoryPresets()[17].name);
    CHECK(factory[17].readOnly);
    CHECK(factory[0].nativeCategory == "Uplifting");
}

TEST_CASE("A saved preset appears in the library", "[library]") {
    BankRig rig;
    REQUIRE(rig.banks.save("My Room", rig.sound));
    CHECK(rig.patchNames("user_default") == juce::StringArray{ "My Room" });
    const auto saved = rig.banks.manager().query({ .bankId = "user_default" });
    CHECK(saved.front().uri == "user_default::My Room");
    juce::MemoryBlock data;
    CHECK(saved.front().sourceFile.loadFileAsData(data));
    CHECK(data == rig.sound);
}

TEST_CASE("A user bank lists the patch files in its folder by name", "[library]") {
    BankRig rig;
    REQUIRE(rig.banks.createBank("Live Set"));
    const auto bank = rig.folder.getChildFile("UserBanks").getChildFile("Live Set");
    REQUIRE(bank.getChildFile("C.fxp").create().wasOk());
    REQUIRE(bank.getChildFile("A.preset").create().wasOk());
    REQUIRE(bank.getChildFile("B.xml").create().wasOk());
    REQUIRE(bank.getChildFile("notes.txt").create().wasOk());
    rig.banks.refresh();
    CHECK(rig.patchNames("user_Live Set") == juce::StringArray{ "A", "B", "C" });
}

TEST_CASE("Banks are in the order of their names", "[library]") {
    BankRig rig;
    REQUIRE(rig.banks.createBank("C"));
    REQUIRE(rig.banks.createBank("A"));
    REQUIRE(rig.banks.createBank("B"));
    juce::StringArray names;
    std::ranges::for_each(rig.banks.manager().banks(), [&names](const suite::BankRecord& bank) { names.add(bank.name); });
    CHECK(names == juce::StringArray{ "Factory", "User Presets", "A", "B", "C" });
}

TEST_CASE("A new bank stays inside the library folder", "[library]") {
    BankRig rig;
    CHECK_FALSE(rig.banks.createBank("  "));
    CHECK(rig.banks.createBank("../Elsewhere"));
    CHECK_FALSE(rig.folder.getChildFile("Elsewhere").exists());
    CHECK(rig.folder.getChildFile("UserBanks").getNumberOfChildFiles(juce::File::findDirectories) == 1);
}

TEST_CASE("An imported pack becomes a bank", "[library]") {
    BankRig rig;
    REQUIRE(rig.banks.importPack(rig.zipOf("Peak Time.zip", "Big Room.preset")));
    CHECK(rig.patchNames("user_Peak Time") == juce::StringArray{ "Big Room" });
}

TEST_CASE("An imported pack leaves a bank with the same name alone", "[library]") {
    BankRig rig;
    const auto pack = rig.zipOf("Peak Time.zip", "Big Room.preset");
    REQUIRE(rig.banks.importPack(pack));
    const auto edited = rig.folder.getChildFile("UserBanks/Peak Time/Big Room.preset");
    REQUIRE(edited.replaceWithText("edited"));
    CHECK(rig.banks.importPack(pack));
    CHECK(edited.loadFileAsString() == "edited");
}

TEST_CASE("A zip file without patches adds no bank", "[library]") {
    BankRig rig;
    CHECK_FALSE(rig.banks.importPack(rig.zipOf("Holiday.zip", "photo.jpg")));
    const auto damaged = rig.folder.getChildFile("Damaged.zip");
    REQUIRE(damaged.replaceWithText("not a zip"));
    CHECK_FALSE(rig.banks.importPack(damaged));
    CHECK(rig.folder.getChildFile("UserBanks").getNumberOfChildFiles(juce::File::findDirectories) == 0);
}

TEST_CASE("An exported pack brings every saved patch back", "[library]") {
    BankRig source;
    REQUIRE(source.banks.save("My Room", source.sound));
    // The preset browser writes its files itself.
    REQUIRE(source.banks.presetFolder().getChildFile("Late Tom.preset").replaceWithData(source.sound.getData(), source.sound.getSize()));
    const auto pack = source.folder.getChildFile("Export.zip");
    REQUIRE(source.banks.exportPack(pack, "Current", source.sound));

    BankRig target;
    REQUIRE(target.banks.importPack(pack));
    CHECK(target.patchNames("user_Export") == juce::StringArray{ "Late Tom", "My Room" });
}

TEST_CASE("Without saved patches a pack holds the current sound", "[library]") {
    BankRig source;
    const auto pack = source.folder.getChildFile("Export.zip");
    REQUIRE(source.banks.exportPack(pack, "Uplifting / Backbeat Snare", source.sound));

    BankRig target;
    REQUIRE(target.banks.importPack(pack));
    const auto patches = target.banks.manager().query({ .bankId = "user_Export" });
    REQUIRE(patches.size() == 1);
    juce::MemoryBlock data;
    CHECK(patches.front().sourceFile.loadFileAsData(data));
    CHECK(data == source.sound);
}

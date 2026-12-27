#include "ParameterRouting.h"
#include "PluginRig.h"
#include "suite/LastSessionState.h"
#include "suite/ParameterUndo.h"
#include "suite/PresetLibrary.h"
#include "suite/SuiteToolbar.h"

#include <thread>

using namespace opensmacker;
using namespace opensmacker::test;

namespace {

struct LibraryRig {
    LibraryRig() {
        folder.getChildFile("Presets").createDirectory();
        library.setDirectory(folder.getChildFile("Presets"));
    }
    ~LibraryRig() { folder.deleteRecursively(); }

    [[nodiscard]] juce::File favorites() const { return folder.getChildFile("favorites.txt"); }

    juce::File folder = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("openSmacker-test-" + juce::Uuid().toString());
    suite::PresetLibrary library{ "openSmacker", { "Uplifting / Backbeat Snare", "Rolling / Triplet Tom" } };
    juce::MemoryBlock sound{ "drum", 4 };
};

struct UndoRig : ParameterRig {
    UndoRig() {
        history.captureContext = [this] { return context; };
        history.restoreContext = [this](const suite::EditContext& restored) { context = restored; };
    }
    suite::ParameterUndo history{ host };
    suite::EditContext context;
};

} // namespace

TEST_CASE("A saved preset loads and a second save replaces it", "[suite][presets]") {
    LibraryRig rig;
    const juce::MemoryBlock replacement("deep", 4);
    REQUIRE(rig.library.save("My Room", rig.sound));
    REQUIRE(rig.library.save("My Room", replacement));
    juce::MemoryBlock loaded;
    CHECK(rig.library.load("My Room", loaded));
    CHECK(loaded == replacement);
}

TEST_CASE("Factory presets cannot be overwritten or deleted", "[suite][presets]") {
    LibraryRig rig;
    CHECK_FALSE(rig.library.save("Uplifting / Backbeat Snare", rig.sound));
    CHECK_FALSE(rig.library.remove("Rolling / Triplet Tom"));
}

TEST_CASE("Preset search finds factory and user presets", "[suite][presets]") {
    LibraryRig rig;
    REQUIRE(rig.library.save("Late Tom", rig.sound));
    const auto found = rig.library.list("tom");
    REQUIRE(found.size() == 2);
    CHECK(found[0].name == "Rolling / Triplet Tom");
    CHECK(found[1].name == "Late Tom");
    CHECK(rig.library.list("zz").empty());
}

TEST_CASE("The name of a preset cannot lead out of its folder", "[suite][presets]") {
    CHECK(suite::PresetLibrary::sanitise(" ../..\\My..Room ") == "._._My.Room");
}

TEST_CASE("A preset cannot take the name of another one", "[suite][presets]") {
    LibraryRig rig;
    REQUIRE(rig.library.save("My Room", rig.sound));
    REQUIRE(rig.library.save("Late Room", juce::MemoryBlock("deep", 4)));
    CHECK_FALSE(rig.library.rename("Late Room", "My Room"));
    juce::MemoryBlock kept;
    CHECK(rig.library.load("My Room", kept));
    CHECK(kept == rig.sound);
    CHECK(rig.library.exists("Late Room"));
}

TEST_CASE("A renamed preset keeps its star", "[suite][presets]") {
    LibraryRig rig;
    REQUIRE(rig.library.save("My Room", rig.sound));
    REQUIRE(rig.library.setFavorite("My Room", true));
    REQUIRE(rig.library.rename("My Room", "Late Room"));
    const auto starred = rig.library.list({}, true);
    REQUIRE(starred.size() == 1);
    CHECK(starred.front().name == "Late Room");
}

TEST_CASE("A deleted preset is gone together with its star", "[suite][presets]") {
    LibraryRig rig;
    REQUIRE(rig.library.save("My Room", rig.sound));
    REQUIRE(rig.library.setFavorite("My Room", true));
    REQUIRE(rig.library.remove("My Room"));
    REQUIRE(rig.library.save("My Room", rig.sound));
    CHECK(rig.library.list({}, true).empty());
}

TEST_CASE("Favorites from v2 still have their star", "[suite][presets][legacy]") {
    LibraryRig rig;
    REQUIRE(rig.library.save("My Room", rig.sound));
    REQUIRE(rig.favorites().replaceWithText("F:Rolling / Triplet Tom\nU:My Room\n"));
    const auto starred = rig.library.list({}, true);
    REQUIRE(starred.size() == 2);
    CHECK(starred[0].name == "Rolling / Triplet Tom");
    CHECK(starred[1].name == "My Room");
}

TEST_CASE("New favorites are stored where v2 reads them", "[suite][presets][legacy]") {
    LibraryRig rig;
    REQUIRE(rig.library.save("My Room", rig.sound));
    REQUIRE(rig.library.setFavorite("My Room", true));
    REQUIRE(rig.library.setFavorite("Uplifting / Backbeat Snare", true));
    const auto lines = juce::StringArray::fromLines(rig.favorites().loadFileAsString());
    CHECK(lines[0] == "U:My Room");
    CHECK(lines[1] == "F:Uplifting / Backbeat Snare");
}

TEST_CASE("Undo gives back data that is not a parameter", "[suite][undo]") {
    UndoRig rig;
    const auto frozen = std::make_shared<int>(1);
    rig.context.attachment = frozen;
    rig.history.beginGroup("Preset");
    rig.context.attachment = nullptr;
    rig.history.endGroup();
    REQUIRE(rig.history.undo());
    CHECK(rig.context.attachment == frozen);
    REQUIRE(rig.history.redo());
    CHECK(rig.context.attachment == nullptr);
}

TEST_CASE("A group that changes nothing adds no undo step", "[suite][undo]") {
    UndoRig rig;
    rig.context.attachment = std::make_shared<int>(1);
    rig.history.beginGroup("Preset");
    rig.history.endGroup();
    CHECK_FALSE(rig.history.canUndo());
}

TEST_CASE("An edit on another thread adds no undo step", "[suite][undo]") {
    UndoRig rig;
    auto& parameter = parameterIn(rig.state, params::kBodyLevel);
    std::thread([&parameter] { editParameter(parameter, 0.25f); }).join();
    REQUIRE(hostValue(rig.state, params::kBodyLevel) == 0.25f);
    CHECK_FALSE(rig.history.canUndo());
}

TEST_CASE("Validators and test hosts leave the last session alone", "[suite][session]") {
    CHECK(suite::LastSessionState::isPluginHelperProcessName("auvaltool"));
    CHECK(suite::LastSessionState::isPluginHelperProcessName("pluginval"));
    CHECK(suite::LastSessionState::isPluginHelperProcessName("vst3plugintesthost"));
    CHECK(suite::LastSessionState::isPluginHelperProcessName("python"));
    CHECK(suite::LastSessionState::isPluginHelperProcessName("python3"));
    CHECK(suite::LastSessionState::isPluginHelperProcessName("pythonw"));
    CHECK_FALSE(suite::LastSessionState::isPluginHelperProcessName("live"));
}

TEST_CASE("Crash recovery checks the file the Standalone app saves", "[suite][session]") {
#if JUCE_MAC
    CHECK(suite::LastSessionState::standaloneSettingsFile()
          == juce::File("~/Library/Application Support/" JucePlugin_Name ".settings"));
#endif
}

TEST_CASE("Hover info bar defaults to the plugin version string", "[suite][toolbar]") {
    juce::ScopedJuceInitialiser_GUI gui;
    suite::HoverInfoBar bar;
    CHECK(bar.versionText() == "v" JucePlugin_VersionString);
}

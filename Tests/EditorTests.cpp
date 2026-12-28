#include "EdmLookAndFeel.h"
#include "PluginEditor.h"
#include "Presets.h"
#include "ProcessorRig.h"

#include <catch2/matchers/catch_matchers_container_properties.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <functional>
#include <numeric>
#include <ranges>
#include <set>

using namespace opensmacker;
using namespace opensmacker::test;
using Catch::Matchers::IsEmpty;
using Catch::Matchers::WithinAbs;

namespace {

using Faults = std::vector<std::string>;

constexpr std::array kPages{ "page_hit", "page_perform", "page_fx" };
constexpr std::array<std::pair<int, int>, 3> kSizes{ { { 900, 570 }, { 1080, 764 }, { 1600, 1280 } } };
// Advanced controls, and the Hold switch, which swaps two cards.
constexpr std::array<std::pair<bool, float>, 3> kViews{ { { false, 0.0f }, { false, 1.0f }, { true, 0.0f } } };
constexpr int kNumLayouts = static_cast<int>(kPages.size() * kSizes.size() * kViews.size());

// Every visible component below this one, parents first.
[[nodiscard]] std::vector<juce::Component*> shownIn(const juce::Component& root) {
    std::vector<juce::Component*> shown;
    std::ranges::for_each(root.getChildren(), [&shown](juce::Component* child) {
        if (!child->isVisible()) return;
        shown.push_back(child);
        std::ranges::copy(shownIn(*child), std::back_inserter(shown));
    });
    return shown;
}

[[nodiscard]] juce::Component* findIn(juce::Component& root, const juce::String& id) {
    if (root.getComponentID() == id) return &root;
    juce::Component* found = nullptr;
    std::ignore = std::ranges::any_of(root.getChildren(), [&](juce::Component* child) {
        found = findIn(*child, id);
        return found != nullptr;
    });
    return found;
}

[[nodiscard]] int textWidth(const juce::Font& font, const juce::String& text) { return juce::GlyphArrangement::getStringWidthInt(font, text); }

[[nodiscard]] juce::MouseEvent mouseAt(juce::Component& target, juce::Point<float> position, juce::ModifierKeys modifiers) {
    const auto now = juce::Time::getCurrentTime();
    return { juce::Desktop::getInstance().getMainMouseSource(), position, modifiers, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, &target, &target, now, position, now, 1, false };
}

void drag(juce::Component& target, juce::Point<float> from, juce::Point<float> to, juce::ModifierKeys modifiers) {
    const auto press = mouseAt(target, from, modifiers);
    target.mouseDown(press);
    target.mouseDrag(press.withNewPosition(to));
    target.mouseUp(press.withNewPosition(to));
}

// On Windows, Image::getPixelAt reads each pixel back from the graphics card.
[[nodiscard]] std::vector<juce::Colour> pixelsOf(const juce::Image& image) {
    const juce::Image::BitmapData data(image, juce::Image::BitmapData::readOnly);
    std::vector<juce::Colour> pixels;
    std::ranges::transform(std::views::iota(0, data.width * data.height), std::back_inserter(pixels),
                           [&data](int index) { return data.getPixelColour(index % data.width, index / data.width); });
    return pixels;
}

[[nodiscard]] bool looksTheSame(const juce::Image& a, const juce::Image& b) {
    REQUIRE(a.getBounds() == b.getBounds());
    return pixelsOf(a) == pixelsOf(b);
}

struct EditorRig : ProcessorRig {
    template <typename Widget = juce::Component>
    [[nodiscard]] Widget& find(const juce::String& id) {
        auto* found = dynamic_cast<Widget*>(findIn(editor, id));
        INFO(id);
        REQUIRE(found != nullptr);
        return *found;
    }

    // A control and the slider, menu or button inside it share an ID.
    template <typename Widget>
    [[nodiscard]] Widget& widget(const juce::String& id) {
        const auto shown = shownIn(editor);
        const auto found = std::ranges::find_if(shown, [&id](juce::Component* component) {
            return component->getComponentID() == id && dynamic_cast<Widget*>(component) != nullptr;
        });
        INFO(id);
        REQUIRE(found != shown.end());
        return dynamic_cast<Widget&>(**found);
    }

    void press(const juce::String& id) {
        auto& button = widget<juce::Button>(id);
        REQUIRE(button.onClick != nullptr);
        button.onClick();
        editor.refresh();
    }

    void show(const juce::String& id, float value) {
        set(id, value);
        editor.refresh();
    }

    [[nodiscard]] juce::String showLayout(int index) {
        const auto size = kSizes[static_cast<size_t>(index) / 9];
        const auto view = kViews[static_cast<size_t>(index) / 3 % 3];
        const juce::String page = kPages[static_cast<size_t>(index) % 3];
        editor.setSize(size.first, size.second);
        editor.setAdvancedView(view.first);
        show(params::kAmpEnabled, view.second);
        press(page);
        return page + " " + juce::String(size.first) + (view.first ? " advanced" : " essential") + (view.second > 0.0f ? " held" : "");
    }

    std::unique_ptr<juce::AudioProcessorEditor> window{ processor.createEditorIfNeeded() };
    OpenSmackerEditor& editor{ dynamic_cast<OpenSmackerEditor&>(*window) };
};

// Every part of the engine sounds.
struct FullRig : EditorRig {
    FullRig() {
        set(params::kSweepOctaves, 1.0f);
        set(params::kSnapOctaves, 1.0f);
        set(params::kFlamStrokes, 3.0f);
        set(params::kDistDrive, 0.6f);
        set(params::kDistMix, 0.5f);
        set(params::kCompMix, 0.5f);
        set(params::kEchoMix, 0.3f);
        set(params::kReverbMix, 0.3f);
        set(params::kReverseMode, 1.0f);
    }
};

[[nodiscard]] Faults faultsInEveryLayout(const std::function<juce::String(const juce::Component&)>& faultOf) {
    EditorRig rig;
    Faults faults;
    std::ranges::for_each(std::views::iota(0, kNumLayouts), [&](int index) {
        const auto layout = rig.showLayout(index);
        std::ranges::for_each(shownIn(rig.editor), [&](const juce::Component* component) {
            const auto fault = faultOf(*component);
            if (fault.isEmpty()) return;
            const auto parent = component->getParentComponent()->getComponentID();
            faults.push_back((layout + ": " + parent + "/" + component->getComponentID() + " " + component->getName() + ": " + fault).toStdString());
        });
    });
    return faults;
}

// In the advanced view.
[[nodiscard]] Faults faultsOnEveryPage(EditorRig& rig, const std::function<juce::String(juce::Component&)>& faultOf) {
    Faults faults;
    rig.editor.setAdvancedView(true);
    std::ranges::for_each(kPages, [&](const char* page) {
        rig.press(page);
        std::ranges::for_each(shownIn(rig.editor), [&](juce::Component* component) {
            const auto fault = faultOf(*component);
            if (fault.isNotEmpty()) faults.push_back((component->getComponentID() + " " + component->getName() + ": " + fault).toStdString());
        });
    });
    return faults;
}

[[nodiscard]] juce::StringArray wordsOf(const juce::String& text) {
    auto words = juce::StringArray::fromTokens(text.toLowerCase(), " -", {});
    words.removeEmptyStrings();
    return words;
}

struct DimmedControls {
    int count = 0;
    Faults stillHeard;
};

// Makes one change at a time, then turns each control that dims and listens for a difference.
[[nodiscard]] DimmedControls turnDimmedControls(const std::vector<std::pair<const char*, float>>& changes) {
    DimmedControls dimmed;
    std::ranges::for_each(changes, [&dimmed](const std::pair<const char*, float>& change) {
        FullRig rig;
        rig.set(params::kReverbDecay, 100.0f);
        rig.set(params::kReverseMix, 0.5f);
        rig.set(params::kBodyVelocity, 0.7f);
        rig.set(params::kCeiling, -12.0f);
        rig.set(params::kTempoBpm, 240.0f);
        rig.play(1);
        rig.set(change.first, change.second);
        rig.processor.runPendingWork();
        const auto sound = rig.processor.currentHit().render();
        const auto stillHeard = faultsOnEveryPage(rig, [&](juce::Component& component) -> juce::String {
            auto* parameter = rig.processor.parameters.getParameter(component.getComponentID());
            if (parameter == nullptr || component.getAlpha() == 1.0f) return {};
            ++dimmed.count;
            const float before = parameter->getValue();
            parameter->setValueNotifyingHost(before < 0.5f ? 0.9f : 0.1f);
            const bool isTheSame = rig.processor.currentHit().render() == sound;
            parameter->setValueNotifyingHost(before);
            if (isTheSame) return {};
            return juce::String("still works with ") + change.first + " at " + juce::String(change.second);
        });
        std::ranges::copy(stillHeard, std::back_inserter(dimmed.stillHeard));
    });
    return dimmed;
}

} // namespace

TEST_CASE("Buttons are at least 40 pixels wide and high", "[plugin][gui][layout]") {
    CHECK_THAT(faultsInEveryLayout([](const juce::Component& component) -> juce::String {
        if (dynamic_cast<const juce::TextButton*>(&component) == nullptr || std::min(component.getWidth(), component.getHeight()) >= 40) return {};
        return component.getBounds().toString();
    }), IsEmpty());
}

TEST_CASE("Dials are at least 40 pixels wide", "[plugin][gui][layout]") {
    CHECK_THAT(faultsInEveryLayout([](const juce::Component& component) -> juce::String {
        auto* slider = dynamic_cast<juce::Slider*>(const_cast<juce::Component*>(&component));
        if (slider == nullptr) return {};
        const auto dial = slider->getLookAndFeel().getSliderLayout(*slider).sliderBounds;
        if (std::min(dial.getWidth(), dial.getHeight()) >= 40) return {};
        return dial.toString();
    }), IsEmpty());
}

TEST_CASE("Visible controls neither overlap nor stick out", "[plugin][gui][layout]") {
    CHECK_THAT(faultsInEveryLayout([](const juce::Component& component) -> juce::String {
        const auto& parent = *component.getParentComponent();
        const auto bounds = component.getBounds();
        if (bounds.isEmpty()) return "has no room";
        // A page taller than the window scrolls.
        const bool scrolls = dynamic_cast<const juce::Viewport*>(parent.getParentComponent()) != nullptr;
        if (!scrolls && !parent.getLocalBounds().contains(bounds)) return "sticks out";
        const auto& siblings = parent.getChildren();
        const auto covered = std::ranges::find_if(siblings, [&](const juce::Component* other) {
            return other != &component && other->isVisible() && other->getBounds().intersects(bounds);
        });
        if (covered == siblings.end()) return {};
        return "overlaps " + (*covered)->getComponentID() + " " + (*covered)->getName();
    }), IsEmpty());
}

TEST_CASE("Buttons, labels and menus have room for their whole text", "[plugin][gui][layout]") {
    CHECK_THAT(faultsInEveryLayout([](const juce::Component& component) -> juce::String {
        if (const auto* button = dynamic_cast<const juce::TextButton*>(&component)) {
            const juce::Font font(juce::FontOptions(ui::kControlFont, juce::Font::bold));
            if (textWidth(font, button->getButtonText()) <= button->getWidth() - 8) return {};
            return button->getButtonText() + " in " + juce::String(button->getWidth());
        }
        if (const auto* label = dynamic_cast<const juce::Label*>(&component)) {
            if (textWidth(label->getFont(), label->getText()) <= label->getWidth() - label->getBorderSize().getLeftAndRight()) return {};
            return label->getText() + " in " + juce::String(label->getWidth());
        }
        const auto* menu = dynamic_cast<const juce::ComboBox*>(&component);
        if (menu == nullptr || menu->getComponentID() == "preset") return {};
        const auto font = component.getLookAndFeel().getComboBoxFont(const_cast<juce::ComboBox&>(*menu));
        const auto items = std::views::iota(0, menu->getNumItems());
        const auto wide = std::ranges::find_if(items, [&](int item) { return textWidth(font, menu->getItemText(item)) > menu->getWidth() - 25; });
        if (wide == items.end()) return {};
        return menu->getItemText(*wide) + " in " + juce::String(menu->getWidth());
    }), IsEmpty());
}

TEST_CASE("The default window shows each page without scrolling", "[plugin][gui][layout]") {
    EditorRig rig;
    CHECK(rig.editor.getWidth() == 1080);
    CHECK(rig.editor.getHeight() == 764);
    auto& bar = rig.find<juce::Viewport>("workspace").getVerticalScrollBar();
    CHECK_FALSE(bar.isVisible());
    rig.press("page_perform");
    CHECK_FALSE(bar.isVisible());
    rig.press("page_fx");
    CHECK_FALSE(bar.isVisible());
}

TEST_CASE("Every parameter has a control", "[plugin][gui]") {
    EditorRig rig;
    std::set<juce::String> ids;
    std::ignore = faultsOnEveryPage(rig, [&ids](juce::Component& component) -> juce::String {
        ids.insert(component.getComponentID());
        return {};
    });
    Faults missing;
    std::ranges::for_each(rangedParameters(rig.processor), [&](const juce::RangedAudioParameter* parameter) {
        if (!ids.contains(parameter->paramID)) missing.push_back(parameter->paramID.toStdString());
    });
    CHECK_THAT(missing, IsEmpty());
}

TEST_CASE("A control uses the words that the host shows for its parameter", "[plugin][gui]") {
    EditorRig rig;
    int titles = 0;
    CHECK_THAT(faultsOnEveryPage(rig, [&](juce::Component& component) -> juce::String {
        const auto* button = dynamic_cast<const juce::TextButton*>(&component);
        const auto* label = dynamic_cast<const juce::Label*>(&component);
        const auto* owner = button != nullptr ? &component : component.getParentComponent();
        const auto* parameter = rig.processor.parameters.getParameter(owner->getComponentID());
        // A label with an ID, or inside a slider or a menu, shows a value.
        const bool isInWidget = dynamic_cast<const juce::Slider*>(owner) != nullptr || dynamic_cast<const juce::ComboBox*>(owner) != nullptr;
        const bool isTitle = button != nullptr || (label != nullptr && label->getComponentID().isEmpty() && !isInWidget);
        if (parameter == nullptr || !isTitle) return {};
        ++titles;
        const auto shown = button != nullptr ? button->getButtonText() : label->getText();
        const auto hostName = parameter->getName(100);
        const auto hostWords = wordsOf(hostName);
        if (std::ranges::all_of(wordsOf(shown), [&](const juce::String& word) { return hostWords.contains(word); })) return {};
        return shown + " is not in " + hostName;
    }), IsEmpty());
    CHECK(titles > 80);
}

TEST_CASE("Every slider, menu and button has a spoken title and takes the keyboard with Tab only", "[plugin][gui][accessibility]") {
    EditorRig rig;
    CHECK_THAT(faultsOnEveryPage(rig, [](juce::Component& component) -> juce::String {
        const bool isWidget = dynamic_cast<juce::Slider*>(&component) != nullptr || dynamic_cast<juce::ComboBox*>(&component) != nullptr
                              || dynamic_cast<juce::Button*>(&component) != nullptr;
        // The arrows of a scroll bar.
        if (!isWidget || component.findParentComponentOfClass<juce::ScrollBar>() != nullptr) return {};
        if (component.getTitle().isEmpty()) return "has no title";
        // Tab rightly skips a disabled button.
        if (component.isEnabled() && !component.getWantsKeyboardFocus()) return "is skipped by Tab";
        if (component.getMouseClickGrabsKeyboardFocus()) return "takes the keyboard on a click";
        return {};
    }), IsEmpty());
}

TEST_CASE("Every control explains itself", "[plugin][gui]") {
    EditorRig rig;
    CHECK_THAT(faultsOnEveryPage(rig, [&rig](juce::Component& component) -> juce::String {
        auto* client = dynamic_cast<juce::SettableTooltipClient*>(&component);
        const bool isControl = rig.processor.parameters.getParameter(component.getComponentID()) != nullptr;
        if (client == nullptr || !isControl || client->getTooltip().isNotEmpty()) return {};
        return "has no tooltip";
    }), IsEmpty());
}

TEST_CASE("A setting without an effect dims and says what gives it one", "[plugin][gui][activity]") {
    EditorRig rig;
    CHECK(rig.find(params::kCeiling).getAlpha() == 1.0f);
    rig.show(params::kLimiterEnabled, 0.0f);
    CHECK(rig.find(params::kCeiling).getAlpha() < 0.5f);
    // The dial, its title and its text box.
    const auto parts = shownIn(rig.find(params::kCeiling));
    CHECK(parts.size() == 3);
    CHECK(std::ranges::all_of(parts, [](juce::Component* part) {
        return dynamic_cast<juce::TooltipClient&>(*part).getTooltip() == "Turn on Limiter to use this.";
    }));
    rig.show(params::kLimiterEnabled, 1.0f);
    CHECK(rig.find(params::kCeiling).getAlpha() == 1.0f);
}

TEST_CASE("A control that dims with Freeze does not change the sound", "[plugin][gui][activity]") {
    const auto dimmed = turnDimmedControls({ { params::kFreeze, 1.0f } });
    CHECK_THAT(dimmed.stillHeard, IsEmpty());
    CHECK(dimmed.count > 25);
}

TEST_CASE("A control that dims with a layer or a dive does not change the sound", "[plugin][gui][activity]") {
    const auto dimmed = turnDimmedControls({ { params::kBodyLevel, 0.0f }, { params::kWireLevel, 0.0f }, { params::kClickLevel, 0.0f },
                                             { params::kSweepOctaves, 0.0f }, { params::kSnapOctaves, 0.0f } });
    CHECK_THAT(dimmed.stillHeard, IsEmpty());
    CHECK(dimmed.count > 25);
}

TEST_CASE("A control that dims with Hold, Flam or Reverse does not change the sound", "[plugin][gui][activity]") {
    const auto dimmed = turnDimmedControls({ { params::kAmpEnabled, 1.0f }, { params::kFlamStrokes, 1.0f }, { params::kReverseEnabled, 1.0f },
                                             { params::kReverseMode, 0.0f } });
    CHECK_THAT(dimmed.stillHeard, IsEmpty());
    CHECK(dimmed.count > 25);
}

TEST_CASE("A control that dims with an effect does not change the sound", "[plugin][gui][activity]") {
    const auto dimmed = turnDimmedControls({ { params::kDistDrive, 0.0f }, { params::kDistMix, 0.0f }, { params::kCompMix, 0.0f },
                                             { params::kReverbMix, 0.0f }, { params::kLimiterEnabled, 0.0f } });
    CHECK_THAT(dimmed.stillHeard, IsEmpty());
    CHECK(dimmed.count > 25);
}

TEST_CASE("Turning a part off dims its settings", "[plugin][gui][activity]") {
    struct Part {
        const char* id;
        float off;
        const char* page;
        const char* setting;
    };
    const std::vector<Part> parts{ { params::kAmpEnabled, 0.0f, "page_hit", params::kAmpAttack },
                                   { params::kSweepOctaves, 0.0f, "page_hit", params::kSweepMs },
                                   { params::kSnapOctaves, 0.0f, "page_hit", params::kSnapMs },
                                   { params::kBodyLevel, 0.0f, "page_hit", params::kBodyRing },
                                   { params::kWireLevel, 0.0f, "page_hit", params::kWireType },
                                   { params::kClickLevel, 0.0f, "page_hit", params::kClickType },
                                   { params::kFlamStrokes, 1.0f, "page_perform", params::kFlamSpacing },
                                   { params::kRollEnabled, 0.0f, "page_perform", params::kRollRate },
                                   { params::kRollAccentEvery, 1.0f, "page_perform", params::kRollVelocity },
                                   { params::kReverseMode, 0.0f, "page_fx", params::kReverseMix },
                                   { params::kDistDrive, 0.0f, "page_fx", params::kDistType },
                                   { params::kDistMix, 0.0f, "page_fx", params::kDistDrive },
                                   { params::kCompMix, 0.0f, "page_fx", params::kCompRatio },
                                   { params::kReverbMix, 0.0f, "page_fx", params::kReverbSize } };
    Faults wrong;
    std::ranges::for_each(parts, [&wrong](const Part& part) {
        FullRig rig;
        rig.set(params::kAmpEnabled, 1.0f);
        rig.set(params::kRollEnabled, 1.0f);
        rig.editor.setAdvancedView(true);
        rig.press(part.page);
        const auto& setting = rig.find(part.setting);
        const bool startsBright = setting.getAlpha() == 1.0f;
        rig.show(part.id, part.off);
        if (!startsBright || setting.getAlpha() == 1.0f) wrong.push_back(part.setting);
    });
    CHECK_THAT(wrong, IsEmpty());
}

TEST_CASE("Reverse MIDI dims the sync mode that it overrides", "[plugin][gui][activity]") {
    EditorRig rig;
    rig.press("page_fx");
    CHECK(rig.find(params::kReverseMode).getAlpha() == 1.0f);
    rig.show(params::kReverseEnabled, 1.0f);
    CHECK(rig.find(params::kReverseMode).getAlpha() < 1.0f);
}

TEST_CASE("Hold dims the decay unless something still plays one-shots", "[plugin][gui][activity]") {
    EditorRig rig;
    rig.editor.setAdvancedView(true);
    const auto& decay = rig.find(params::kBodyDecay);
    rig.show(params::kAmpEnabled, 1.0f);
    CHECK(decay.getAlpha() < 1.0f);
    rig.show(params::kFlamStrokes, 2.0f);
    CHECK(decay.getAlpha() == 1.0f);
    rig.set(params::kFlamStrokes, 1.0f);
    rig.show(params::kReverseEnabled, 1.0f);
    CHECK(decay.getAlpha() == 1.0f);
    rig.set(params::kReverseEnabled, 0.0f);
    rig.show(params::kReverseMode, 1.0f);
    CHECK(decay.getAlpha() == 1.0f);
}

TEST_CASE("A dial shows what a controller plays and leaves the host value alone", "[plugin][gui][routing]") {
    EditorRig rig;
    const float before = rig.value(params::kBodyLevel);
    rig.processor.routing().assignCc(params::kBodyLevel, 35);
    rig.processor.routing().applyCc(35, 127);
    rig.editor.refresh();
    CHECK_THAT(rig.widget<juce::Slider>(params::kBodyLevel).getValue(), WithinAbs(1.0, 0.001));
    REQUIRE(before < 0.9f);
    CHECK(rig.value(params::kBodyLevel) == before);
}

TEST_CASE("Turning a dial back to the host value ends what a controller holds", "[plugin][gui][routing]") {
    EditorRig rig;
    rig.processor.routing().assignCc(params::kBodyLevel, 35);
    rig.processor.routing().applyCc(35, 127);
    rig.editor.refresh();
    REQUIRE(rig.processor.routing().isOverridden(params::kBodyLevel));
    rig.widget<juce::Slider>(params::kBodyLevel).setValue(rig.value(params::kBodyLevel), juce::sendNotificationSync);
    CHECK_FALSE(rig.processor.routing().isOverridden(params::kBodyLevel));
}

TEST_CASE("A double click returns every dial to its default", "[plugin][gui]") {
    EditorRig rig;
    int dials = 0;
    CHECK_THAT(faultsOnEveryPage(rig, [&](juce::Component& component) -> juce::String {
        auto* slider = dynamic_cast<juce::Slider*>(&component);
        if (slider == nullptr) return {};
        ++dials;
        auto& parameter = parameterIn(rig.processor.parameters, slider->getComponentID());
        parameter.setValueNotifyingHost(parameter.getDefaultValue() < 0.5f ? 0.9f : 0.1f);
        rig.editor.refresh();
        slider->mouseDoubleClick(mouseAt(*slider, slider->getLocalBounds().toFloat().getCentre(), juce::ModifierKeys::leftButtonModifier));
        if (juce::approximatelyEqual(parameter.getValue(), parameter.getDefaultValue(), juce::absoluteTolerance(1.0e-4f))) return {};
        return juce::String(parameter.getValue()) + " and not " + juce::String(parameter.getDefaultValue());
    }), IsEmpty());
    CHECK(dials > 60);
}

TEST_CASE("The arrow keys turn every dial away from both ends", "[plugin][gui][accessibility]") {
    EditorRig rig;
    CHECK_THAT(faultsOnEveryPage(rig, [&rig](juce::Component& component) -> juce::String {
        auto* slider = dynamic_cast<juce::Slider*>(&component);
        if (slider == nullptr) return {};
        auto& parameter = parameterIn(rig.processor.parameters, slider->getComponentID());
        const auto leaves = [&](float end, int key) {
            parameter.setValueNotifyingHost(end);
            rig.editor.refresh();
            // The shortest reverb decays are close together, so the first step takes several presses.
            return std::ranges::any_of(std::views::iota(0, 12), [&](int) {
                slider->keyPressed(juce::KeyPress(key));
                rig.editor.refresh();
                return !juce::approximatelyEqual(parameter.getValue(), end, juce::absoluteTolerance(1.0e-4f));
            });
        };
        if (!leaves(0.0f, juce::KeyPress::upKey)) return "stays at its lowest value";
        if (!leaves(1.0f, juce::KeyPress::downKey)) return "stays at its highest value";
        return {};
    }), IsEmpty());
}

TEST_CASE("A drag is one undo step", "[plugin][gui][undo]") {
    EditorRig rig;
    auto& dial = rig.widget<juce::Slider>(params::kBodyLevel);
    const float before = rig.value(params::kBodyLevel);
    const juce::ModifierKeys left(juce::ModifierKeys::leftButtonModifier);
    dial.mouseDown(mouseAt(dial, { 20.0f, 20.0f }, left));
    dial.mouseDrag(mouseAt(dial, { 20.0f, 60.0f }, left));
    dial.mouseDrag(mouseAt(dial, { 20.0f, 90.0f }, left));
    dial.mouseUp(mouseAt(dial, { 20.0f, 90.0f }, left));
    REQUIRE(rig.value(params::kBodyLevel) < before - 0.1f);
    REQUIRE(rig.processor.undo());
    CHECK(rig.value(params::kBodyLevel) == before);
    CHECK_FALSE(rig.processor.canUndo());
}

TEST_CASE("Shift makes a drag finer", "[plugin][gui]") {
    EditorRig rig;
    auto& dial = rig.widget<juce::Slider>(params::kBodyLevel);
    const auto dragUp = [&](juce::ModifierKeys modifiers) {
        rig.show(params::kBodyLevel, 0.5f);
        drag(dial, { 20.0f, 50.0f }, { 20.0f, 20.0f }, modifiers);
        return rig.value(params::kBodyLevel) - 0.5f;
    };
    const float normal = dragUp(juce::ModifierKeys::leftButtonModifier);
    const float fine = dragUp(juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::shiftModifier);
    CHECK(normal > 0.1f);
    CHECK(fine > 0.0f);
    CHECK(fine < 0.5f * normal);
}

TEST_CASE("An arrow key is one undo step", "[plugin][gui][undo]") {
    EditorRig rig;
    auto& dial = rig.widget<juce::Slider>(params::kBodyLevel);
    const float before = rig.value(params::kBodyLevel);
    dial.keyPressed(juce::KeyPress(juce::KeyPress::downKey));
    REQUIRE_THAT(rig.value(params::kBodyLevel), WithinAbs(before - 0.01f, 0.001));
    REQUIRE(rig.processor.undo());
    CHECK(rig.value(params::kBodyLevel) == before);
}

TEST_CASE("A dial and a menu follow an undo that comes before the next refresh", "[plugin][gui][undo]") {
    EditorRig rig;
    auto& dial = rig.widget<juce::Slider>(params::kBodyLevel);
    const double level = dial.getValue();
    dial.setValue(0.3, juce::sendNotificationSync);
    REQUIRE(rig.processor.undo());
    rig.editor.refresh();
    CHECK_THAT(dial.getValue(), WithinAbs(level, 0.001));

    auto& menu = rig.widget<juce::ComboBox>(params::kWireType);
    const int source = menu.getSelectedItemIndex();
    menu.setSelectedItemIndex(source + 1, juce::sendNotificationSync);
    REQUIRE(rig.processor.undo());
    rig.editor.refresh();
    CHECK(menu.getSelectedItemIndex() == source);
}

TEST_CASE("A dial takes the text that its parameter reads", "[plugin][gui]") {
    EditorRig rig;
    auto& dial = rig.widget<juce::Slider>(params::kSweepMs);
    dial.setValue(dial.getValueFromText("0.25 s"), juce::sendNotificationSync);
    CHECK_THAT(rig.value(params::kSweepMs), WithinAbs(250.0, 0.5));
    rig.editor.refresh();
    CHECK(dial.getTextFromValue(dial.getValue()) == "250 ms");
}

TEST_CASE("A refresh does not undo a pick that the menu has not reported yet", "[plugin][gui]") {
    EditorRig rig;
    auto& menu = rig.widget<juce::ComboBox>(params::kWireType);
    menu.setSelectedItemIndex(2, juce::dontSendNotification);
    rig.editor.refresh();
    CHECK(menu.getSelectedItemIndex() == 2);
}

TEST_CASE("A menu sets its parameter and follows it", "[plugin][gui]") {
    EditorRig rig;
    auto& menu = rig.widget<juce::ComboBox>(params::kWireType);
    menu.setSelectedItemIndex(2, juce::sendNotificationSync);
    CHECK(rig.value(params::kWireType) == 2.0f);
    rig.show(params::kWireType, 1.0f);
    CHECK(menu.getText() == "White Sizzle");
}

TEST_CASE("A switch turns its parameter on and off", "[plugin][gui]") {
    EditorRig rig;
    rig.press(params::kMonoMode);
    CHECK(rig.value(params::kMonoMode) == 1.0f);
    CHECK(rig.widget<juce::Button>(params::kMonoMode).getToggleState());
    rig.press(params::kMonoMode);
    CHECK(rig.value(params::kMonoMode) == 0.0f);
    CHECK_FALSE(rig.widget<juce::Button>(params::kMonoMode).getToggleState());
}

TEST_CASE("The pads pick the drum and light the one that plays", "[plugin][gui][pads]") {
    EditorRig rig;
    const auto litPads = [&rig] {
        juce::StringArray lit;
        std::ranges::for_each(rig.find(params::kVoiceMode).getChildren(), [&lit](juce::Component* child) {
            const auto* pad = dynamic_cast<juce::Button*>(child);
            if (pad != nullptr && pad->getToggleState()) lit.add(pad->getButtonText());
        });
        return lit;
    };
    CHECK(litPads() == juce::StringArray("Snare"));
    rig.press("pad_Bell");
    CHECK(rig.value(params::kVoiceMode) == 2.0f);
    CHECK(litPads() == juce::StringArray("Bell"));
    rig.show(params::kVoiceMode, 3.0f);
    CHECK(litPads() == juce::StringArray("Rim"));
}

TEST_CASE("The ring of an EQ band steps through notes and leaves the gain alone", "[plugin][gui][eq]") {
    EditorRig rig;
    auto& ring = rig.widget<juce::Slider>(params::kEqLowFreq);
    const float gain = rig.value(params::kEqLowDb);
    ring.setValue(0.0, juce::sendNotificationSync);
    ring.keyPressed(juce::KeyPress(juce::KeyPress::upKey));
    rig.editor.refresh();
    CHECK(rig.widget<juce::Label>(params::kEqLowFreq).getText() == "A#-1");
    CHECK(rig.value(params::kEqLowDb) == gain);
}

TEST_CASE("The values of an EQ band can be typed", "[plugin][gui][eq]") {
    EditorRig rig;
    rig.widget<juce::Label>(params::kEqLowFreq).setText("G#0", juce::sendNotificationSync);
    CHECK_THAT(rig.value(params::kEqLowFreq), WithinAbs(51.91, 0.01));
    rig.widget<juce::Label>(params::kEqLowDb).setText("-4.5", juce::sendNotificationSync);
    CHECK_THAT(rig.value(params::kEqLowDb), WithinAbs(-4.5, 0.001));
    rig.editor.refresh();
    CHECK(rig.widget<juce::Label>(params::kEqLowDb).getText() == "-4.5 dB");
}

TEST_CASE("A drag or the wheel on the value of an EQ band turns its dial", "[plugin][gui][eq]") {
    EditorRig rig;
    auto& readout = rig.widget<juce::Label>(params::kEqLowDb);
    rig.show(params::kEqLowDb, 0.0f);
    drag(readout, { 10.0f, 10.0f }, { 10.0f, -40.0f }, juce::ModifierKeys::leftButtonModifier);
    const float dragged = rig.value(params::kEqLowDb);
    CHECK(dragged > 1.0f);
    readout.mouseWheelMove(mouseAt(readout, { 10.0f, 10.0f }, {}), { 0.0f, 0.5f, false, false, false });
    CHECK(rig.value(params::kEqLowDb) > dragged);
}

TEST_CASE("Automation does not replace a value that is being typed", "[plugin][gui][eq]") {
    EditorRig rig;
    auto& readout = rig.widget<juce::Label>(params::kEqLowDb);
    readout.showEditor();
    REQUIRE(readout.getCurrentTextEditor() != nullptr);
    readout.getCurrentTextEditor()->setText("-3");
    rig.show(params::kEqLowDb, 5.0f);
    REQUIRE(readout.getCurrentTextEditor() != nullptr);
    CHECK(readout.getCurrentTextEditor()->getText() == "-3");
}

TEST_CASE("The ring of an EQ band starts where its round gain dial ends", "[plugin][gui][eq]") {
    EditorRig rig;
    auto& ring = rig.widget<juce::Slider>(params::kEqLowFreq);
    auto& gain = rig.widget<juce::Slider>(params::kEqLowDb);
    CHECK(ring.getComponentAt(gain.getBounds().getCentre()) == &gain);
    CHECK(ring.getComponentAt(gain.getPosition().translated(2, 2)) == &ring);
}

TEST_CASE("The arc of a dial with a middle starts there", "[plugin][gui][look]") {
    EditorRig rig;
    CHECK(static_cast<float>(rig.widget<juce::Slider>(params::kEqLowDb).getProperties()[ui::kArcStart]) == 0.5f);
    CHECK_FALSE(rig.widget<juce::Slider>(params::kBodyLevel).getProperties().contains(ui::kArcStart));
}

TEST_CASE("A right click or an Alt click changes no control and presses no button", "[plugin][gui][routing]") {
    EditorRig rig;
    const std::array clicks{ juce::ModifierKeys(juce::ModifierKeys::rightButtonModifier),
                             juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::altModifier) };
    const auto before = hostValues(rig.processor);
    CHECK_THAT(faultsOnEveryPage(rig, [&](juce::Component& component) -> juce::String {
        const auto* button = dynamic_cast<juce::Button*>(&component);
        const bool isControl = rig.processor.parameters.getParameter(component.getComponentID()) != nullptr;
        if (button == nullptr && !isControl) return {};
        const bool isPressed = std::ranges::any_of(clicks, [&](juce::ModifierKeys modifiers) {
            component.mouseDown(mouseAt(component, { 20.0f, 20.0f }, modifiers));
            const bool goesDown = button != nullptr && button->isDown();
            component.mouseDrag(mouseAt(component, { 20.0f, 90.0f }, modifiers));
            component.mouseUp(mouseAt(component, { 20.0f, 20.0f }, modifiers));
            component.mouseDoubleClick(mouseAt(component, { 20.0f, 20.0f }, modifiers));
            return goesDown;
        });
        if (isPressed) return "goes down";
        return {};
    }), IsEmpty());
    CHECK(hostValues(rig.processor) == before);
}

TEST_CASE("Only a plain drag of the export button renders the hit", "[plugin][gui][export]") {
    EditorRig rig;
    auto& button = rig.widget<suite::DragExportButton>("dragHit");
    int renders = 0;
    button.onRender = [&renders] {
        ++renders;
        return juce::File();
    };
    drag(button, { 10.0f, 10.0f }, { 40.0f, 10.0f }, juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::altModifier);
    CHECK(renders == 0);
    drag(button, { 10.0f, 10.0f }, { 40.0f, 10.0f }, juce::ModifierKeys::leftButtonModifier);
    CHECK(renders == 1);
}

TEST_CASE("A click finds the control or button that it belongs to", "[plugin][gui][routing]") {
    EditorRig rig;
    auto& dial = rig.widget<juce::Slider>(params::kBodyLevel);
    CHECK(rig.editor.controlAt(&dial) == params::kBodyLevel);
    CHECK(rig.editor.controlAt(dial.getChildComponent(0)) == params::kBodyLevel);
    CHECK(rig.editor.controlAt(&rig.widget<juce::Button>("pad_Bell")) == params::kVoiceMode);
    CHECK(rig.editor.controlAt(&rig.widget<juce::Slider>(params::kEqLowFreq)) == params::kEqLowFreq);
    CHECK(rig.editor.controlAt(&rig.widget<juce::Slider>(params::kEqLowDb)) == params::kEqLowDb);
    CHECK(rig.editor.controlAt(&rig.widget<juce::Button>("undo")) == "undo");
    CHECK(rig.editor.controlAt(rig.find<juce::Viewport>("workspace").getViewedComponent()).isEmpty());
    CHECK(rig.editor.controlAt(&rig.editor).isEmpty());
    CHECK(rig.editor.controlAt(nullptr).isEmpty());
}

TEST_CASE("Text fields keep their own menu", "[plugin][gui][routing]") {
    EditorRig rig;
    auto& label = rig.widget<juce::Label>(params::kEqLowDb);
    label.showEditor();
    REQUIRE(label.getCurrentTextEditor() != nullptr);
    CHECK(rig.editor.controlAt(label.getCurrentTextEditor()).isEmpty());
}

TEST_CASE("The bar at the bottom describes the control under the pointer", "[plugin][gui]") {
    EditorRig rig;
    auto& bar = rig.find("hoverInfoBar");
    const auto look = [&](juce::Component* hovered) {
        rig.editor.describe(hovered);
        return bar.createComponentSnapshot(bar.getLocalBounds());
    };
    auto& dial = rig.widget<juce::Slider>(params::kBodyLevel);
    const auto idle = look(nullptr);
    const auto level = look(&dial);
    CHECK_FALSE(looksTheSame(level, idle));
    rig.processor.routing().assignCc(params::kBodyLevel, 35);
    CHECK_FALSE(looksTheSame(look(&dial), level));
    CHECK_FALSE(looksTheSame(look(&rig.widget<juce::Button>("panic")), idle));
    // The text of a menu is a component of its own.
    CHECK_FALSE(looksTheSame(look(rig.widget<juce::ComboBox>("preset").getChildComponent(0)), idle));
    CHECK(looksTheSame(look(nullptr), idle));
}

TEST_CASE("Every button action has a button, and every such button has an action", "[plugin][gui][routing]") {
    EditorRig rig;
    rig.press("presets");
    std::set<juce::String> buttons;
    std::ranges::for_each(shownIn(rig.editor), [&buttons](const juce::Component* component) {
        if (dynamic_cast<const suite::MidiActionButton*>(component) != nullptr) buttons.insert(component->getComponentID());
    });
    CHECK(buttons.size() == 22);
    CHECK(std::ranges::all_of(buttons, [&rig](const juce::String& id) { return rig.processor.routing().hasAction(id); }));
}

TEST_CASE("A controller presses a button of the open editor", "[plugin][gui][routing]") {
    EditorRig rig;
    rig.processor.routing().assignCc("viewToggle", 45);
    rig.play(64, { { controller(45, 127) } });
    rig.processor.runPendingWork();
    CHECK(rig.editor.isAdvancedView());
}

TEST_CASE("A controller does not press a disabled button", "[plugin][gui][routing]") {
    EditorRig rig;
    REQUIRE_FALSE(rig.widget<juce::Button>("undo").isEnabled());
    int presses = 0;
    rig.widget<juce::Button>("undo").onClick = [&presses] { ++presses; };
    CHECK(rig.editor.performMidiAction("undo"));
    CHECK(presses == 0);
}

TEST_CASE("Advanced controls shows more of the Hit page", "[plugin][gui]") {
    EditorRig rig;
    CHECK_FALSE(rig.find(params::kSweepShape).isVisible());
    rig.press("viewToggle");
    CHECK(rig.find(params::kSweepShape).isVisible());
    CHECK(rig.widget<juce::Button>("viewToggle").getToggleState());
    rig.press("viewToggle");
    CHECK_FALSE(rig.find(params::kSweepShape).isVisible());
}

TEST_CASE("Another page or view starts at the top", "[plugin][gui][layout]") {
    EditorRig rig;
    rig.editor.setSize(900, 570);
    auto& workspace = rig.find<juce::Viewport>("workspace");
    workspace.setViewPosition(0, 50);
    REQUIRE(workspace.getViewPositionY() == 50);
    rig.press("viewToggle");
    CHECK(workspace.getViewPositionY() == 0);
    workspace.setViewPosition(0, 50);
    rig.press("page_fx");
    CHECK(workspace.getViewPositionY() == 0);
}

TEST_CASE("A page that scrolls leaves room for the scroll bar", "[plugin][gui][layout]") {
    EditorRig rig;
    rig.editor.setSize(900, 570);
    auto& workspace = rig.find<juce::Viewport>("workspace");
    CHECK(workspace.getVerticalScrollBar().isVisible());
    CHECK(workspace.getViewedComponent()->getWidth() == workspace.getMaximumVisibleWidth());
}

TEST_CASE("The essential view shows the envelope only while notes are held", "[plugin][gui]") {
    EditorRig rig;
    CHECK(rig.find("Tail").isVisible());
    CHECK_FALSE(rig.find("MIDI envelope").isVisible());
    rig.show(params::kAmpEnabled, 1.0f);
    CHECK_FALSE(rig.find("Tail").isVisible());
    CHECK(rig.find("MIDI envelope").isVisible());
    rig.editor.setAdvancedView(true);
    CHECK(rig.find("Tail").isVisible());
}

TEST_CASE("The waveform says what it shows", "[plugin][gui][waveform]") {
    EditorRig rig;
    auto& title = rig.find<juce::Label>("hitKind");
    CHECK(title.getText() == "One-shot");
    rig.show(params::kAmpEnabled, 1.0f);
    CHECK(title.getText() == "Held note");
    rig.set(params::kFreeze, 1.0f);
    rig.processor.runPendingWork();
    rig.editor.refresh();
    CHECK(title.getText() == "Frozen hit");
    CHECK_FALSE(rig.find("noteHz").isVisible());
}

TEST_CASE("The waveform draws the hit again after a change", "[plugin][gui][waveform]") {
    EditorRig rig;
    auto& view = rig.find("waveform");
    const auto changesFrom = [&](const juce::Image& before) {
        // Another thread renders the hit.
        return std::ranges::any_of(std::views::iota(0, 5000), [&](int) {
            rig.editor.refresh();
            if (!looksTheSame(view.createComponentSnapshot(view.getLocalBounds()), before)) return true;
            juce::Thread::sleep(1);
            return false;
        });
    };
    const juce::Image empty(juce::Image::ARGB, view.getWidth(), view.getHeight(), true);
    REQUIRE(changesFrom(empty));
    const auto before = view.createComponentSnapshot(view.getLocalBounds());
    rig.set(params::kBodyDecay, 2500.0f);
    CHECK(changesFrom(before));
}

TEST_CASE("The note readout shows C3 at Root, then follows the last note and the tracking", "[plugin][gui][waveform]") {
    EditorRig rig;
    rig.show(params::kRootNote, 57.0f);
    CHECK(rig.find<juce::Label>("noteName").getText() == "C3");
    CHECK(rig.find<juce::Label>("noteHz").getText() == "220 Hz");
    rig.play(64, { { noteOn(72) } });
    rig.editor.refresh();
    CHECK(rig.find<juce::Label>("noteName").getText() == "C4");
    CHECK(rig.find<juce::Label>("noteHz").getText() == "440 Hz");
    rig.show(params::kKeyTracking, 0.0f);
    CHECK(rig.find<juce::Label>("noteHz").getText() == "220 Hz");
}

TEST_CASE("The peak meter holds the highest peak for a second", "[plugin][gui][meter]") {
    EditorRig rig;
    const auto& readout = rig.find<juce::Label>("peak");
    CHECK(readout.getText() == "-inf dB");
    rig.processor.displayPeak.store(0.5f);
    rig.editor.refresh();
    CHECK(readout.getText() == "-6.0 dB");
    CHECK(rig.processor.displayPeak.load() == 0.0f);
    const auto refresh = [&rig](int times) { std::ranges::for_each(std::views::iota(0, times), [&rig](int) { rig.editor.refresh(); }); };
    refresh(29);
    CHECK(readout.getText() == "-6.0 dB");
    refresh(1);
    CHECK(readout.getText() == "-inf dB");
}

TEST_CASE("The peak readout stays amber after a clip until a click", "[plugin][gui][meter]") {
    EditorRig rig;
    const auto& readout = rig.find<juce::Label>("peak");
    const auto calm = readout.findColour(juce::Label::textColourId);
    rig.processor.displayPeak.store(1.1f);
    rig.editor.refresh();
    std::ranges::for_each(std::views::iota(0, 60), [&rig](int) { rig.editor.refresh(); });
    CHECK(readout.findColour(juce::Label::textColourId) != calm);
    auto& meter = *readout.getParentComponent();
    meter.mouseDown(mouseAt(meter, { 5.0f, 5.0f }, juce::ModifierKeys::leftButtonModifier));
    CHECK(readout.findColour(juce::Label::textColourId) == calm);
}

TEST_CASE("The badge pulses on the beat and rests when the host stops", "[plugin][gui][clock]") {
    EditorRig rig;
    auto& badge = rig.find("badge");
    const auto look = [&](double ppq) {
        rig.startHost(ppq);
        rig.play(64);
        rig.editor.refresh();
        return badge.createComponentSnapshot(badge.getLocalBounds());
    };
    const auto resting = badge.createComponentSnapshot(badge.getLocalBounds());
    const auto downbeat = look(0.0);
    CHECK_FALSE(looksTheSame(downbeat, resting));
    CHECK_FALSE(looksTheSame(look(0.5), downbeat));
    CHECK(looksTheSame(look(8.0), downbeat));
    rig.host.position.setIsPlaying(false);
    rig.play(64);
    rig.editor.refresh();
    CHECK(looksTheSame(badge.createComponentSnapshot(badge.getLocalBounds()), resting));
}

TEST_CASE("Audition names its note and plays it", "[plugin][gui]") {
    EditorRig rig;
    auto& audition = rig.widget<juce::Button>("audition");
    rig.show(params::kRootNote, 57.0f);
    CHECK(audition.getButtonText() == "Audition A2");
    rig.show(params::kRootNote, 60.0f);
    CHECK(audition.getButtonText() == "Audition C3");
    CHECK(rig.play(512).getMagnitude(0, 512) == 0.0f);
    rig.press("audition");
    CHECK(rig.play(512).getMagnitude(0, 512) > 0.05f);
}

TEST_CASE("The preset menu loads a preset and shows its name and edits", "[plugin][gui][presets]") {
    EditorRig rig;
    auto& menu = rig.widget<juce::ComboBox>("preset");
    menu.setSelectedId(12, juce::sendNotificationSync);
    CHECK(rig.processor.getCurrentProgram() == 11);
    CHECK(menu.getText() == presets::factoryPresets()[11].name);
    rig.show(params::kBodyLevel, 0.2f);
    CHECK(menu.getText() == juce::String(presets::factoryPresets()[11].name) + " *");
}

TEST_CASE("Previous and Next step through the factory and saved presets", "[plugin][gui][presets]") {
    EditorRig rig;
    rig.set(params::kBodyLevel, 0.31f);
    REQUIRE(rig.processor.savePatch("Zed Hit"));
    const int last = rig.processor.getNumPrograms() - 1;
    rig.processor.setCurrentProgram(last);
    rig.press("nextPreset");
    CHECK(rig.processor.presetName() == "Zed Hit");
    CHECK_THAT(rig.value(params::kBodyLevel), WithinAbs(0.31, 0.001));
    rig.press("nextPreset");
    CHECK(rig.processor.getCurrentProgram() == 0);
    rig.press("prevPreset");
    CHECK(rig.processor.presetName() == "Zed Hit");
    rig.press("prevPreset");
    CHECK(rig.processor.presetName() == presets::factoryPresets()[static_cast<size_t>(last)].name);
}

TEST_CASE("Saving in the preset browser stores and names the sound", "[plugin][gui][presets]") {
    EditorRig rig;
    rig.press("presets");
    rig.show(params::kBodyLevel, 0.31f);
    rig.find<juce::TextEditor>("presetName").setText("Night Hit");
    rig.press("presetSave");
    CHECK(rig.processor.presetDisplayName() == "Night Hit");
    rig.processor.setCurrentProgram(3);
    rig.find<juce::TextEditor>("presetSearch").setText("night hit");
    rig.find<juce::TextEditor>("presetSearch").onTextChange();
    REQUIRE(rig.find<suite::PresetBrowser>("presetBrowser").rowCount() == 1);
    rig.press("nextPreset");
    CHECK_THAT(rig.value(params::kBodyLevel), WithinAbs(0.31, 0.001));
}

TEST_CASE("The preset browser keeps the selected preset while its rows move", "[plugin][gui][presets]") {
    EditorRig rig;
    REQUIRE(rig.processor.savePatch("Zed One"));
    REQUIRE(rig.processor.savePatch("Zed Two"));
    rig.press("presets");
    auto& list = rig.find<juce::ListBox>("presetList");
    const auto search = [&rig](const juce::String& text) {
        auto& field = rig.find<juce::TextEditor>("presetSearch");
        field.setText(text);
        field.onTextChange();
    };
    search("zed");
    list.selectRow(0);
    search("zed two");
    CHECK(list.getSelectedRow() == -1);
    CHECK_FALSE(rig.widget<juce::Button>("presetDelete").isEnabled());

    list.selectRow(0);
    search("zed");
    CHECK(list.getSelectedRow() == 1);
    // A click on the star moves the preset to the top.
    const auto star = list.getLocalBounds().toFloat().getTopRight().translated(-10.0f, 5.0f);
    list.getListBoxModel()->listBoxItemClicked(1, mouseAt(list, star, juce::ModifierKeys::leftButtonModifier));
    CHECK(list.getSelectedRow() == 0);

    rig.find<juce::TextEditor>("presetName").setText("Zed: Last");
    rig.press("presetRename");
    CHECK(list.getSelectedRow() == 0);
    rig.press("presetDelete");
    rig.press("presetDelete");
    const auto& browser = rig.find<suite::PresetBrowser>("presetBrowser");
    REQUIRE(browser.rowCount() == 1);
    CHECK(browser.rowName(0) == "Zed One");
}

TEST_CASE("The library lists what the preset browser saved", "[plugin][gui][presets]") {
    EditorRig rig;
    rig.press("presets");
    rig.find<juce::TextEditor>("presetName").setText("Night Hit");
    rig.press("presetSave");
    rig.press("library");
    CHECK(rig.processor.patchBanks().manager().query({ .bankId = "user_default" }).size() == 1);
}

TEST_CASE("One overlay shows at a time and Escape closes it", "[plugin][gui][overlays]") {
    EditorRig rig;
    const auto open = [&rig] {
        const juce::StringArray overlays("presetBrowser", "patchLibrary", "extendedSettings");
        juce::StringArray ids;
        std::ranges::for_each(shownIn(rig.editor), [&](const juce::Component* component) {
            if (overlays.contains(component->getComponentID())) ids.add(component->getComponentID());
        });
        return ids;
    };
    const juce::KeyPress escape(juce::KeyPress::escapeKey);
    CHECK_FALSE(rig.editor.keyPressed(escape));
    rig.press("presets");
    CHECK(open() == juce::StringArray("presetBrowser"));
    rig.press("library");
    CHECK(open() == juce::StringArray("patchLibrary"));
    rig.press("settings");
    CHECK(open() == juce::StringArray("extendedSettings"));
    CHECK(rig.editor.keyPressed(escape));
    CHECK(open().isEmpty());
    rig.press("library");
    rig.press("library");
    CHECK(open().isEmpty());
}

TEST_CASE("Setup changes the settings and opens with the current ones", "[plugin][gui][overlays]") {
    EditorRig rig;
    const auto openOnHoverBar = [&rig]() -> juce::ToggleButton& {
        rig.press("settings");
        const auto& children = rig.find("extendedSettings").getChildren();
        const auto tabs = std::ranges::find_if(children, [](juce::Component* child) { return dynamic_cast<juce::TabbedComponent*>(child) != nullptr; });
        REQUIRE(tabs != children.end());
        dynamic_cast<juce::TabbedComponent&>(**tabs).setCurrentTabIndex(3);
        const auto shown = shownIn(**tabs);
        const auto option = std::ranges::find_if(shown, [](juce::Component* component) {
            const auto* button = dynamic_cast<juce::ToggleButton*>(component);
            return button != nullptr && button->getButtonText().contains("Hover Parameter Bar");
        });
        REQUIRE(option != shown.end());
        return dynamic_cast<juce::ToggleButton&>(**option);
    };
    REQUIRE(rig.find("hoverInfoBar").isVisible());
    openOnHoverBar().setToggleState(false, juce::sendNotificationSync);
    CHECK_FALSE(rig.find("hoverInfoBar").isVisible());
    CHECK_FALSE(rig.processor.extendedSettings().hoverBarEnabled);

    // A project can bring other settings while the panel is closed.
    rig.press("settings");
    auto settings = rig.processor.extendedSettings();
    settings.hoverBarEnabled = true;
    rig.processor.applyExtendedSettings(settings);
    CHECK(openOnHoverBar().getToggleState());
}

TEST_CASE("The keyboard undoes and redoes", "[plugin][gui][undo]") {
    EditorRig rig;
    rig.press(params::kMonoMode);
    const juce::KeyPress undo('z', juce::ModifierKeys::commandModifier, 0);
    const juce::KeyPress redo('z', juce::ModifierKeys::commandModifier | juce::ModifierKeys::shiftModifier, 0);
    CHECK(rig.editor.keyPressed(undo));
    CHECK(rig.value(params::kMonoMode) == 0.0f);
    CHECK(rig.editor.keyPressed(redo));
    CHECK(rig.value(params::kMonoMode) == 1.0f);
    CHECK_FALSE(rig.editor.keyPressed(juce::KeyPress('q')));
}

TEST_CASE("The compare buttons switch and copy the slots", "[plugin][gui][compare]") {
    EditorRig rig;
    rig.set(params::kBodyLevel, 0.4f);
    rig.press("abB");
    CHECK(rig.processor.abSlot() == 1);
    CHECK(rig.widget<juce::Button>("abB").getToggleState());
    rig.set(params::kBodyLevel, 0.9f);
    rig.press("abA");
    CHECK_THAT(rig.value(params::kBodyLevel), WithinAbs(0.4, 0.001));
    rig.press("copyAtoB");
    rig.press("abB");
    CHECK_THAT(rig.value(params::kBodyLevel), WithinAbs(0.4, 0.001));
}

TEST_CASE("A preset file dropped on the window loads", "[plugin][gui][presets]") {
    EditorRig rig;
    rig.set(params::kBodyLevel, 0.31f);
    REQUIRE(rig.processor.savePatch("Dropped Hit"));
    const auto file = rig.processor.patchBanks().presetFolder().getChildFile("Dropped Hit.preset");
    REQUIRE(file.existsAsFile());
    rig.processor.setCurrentProgram(3);
    CHECK(rig.editor.isInterestedInFileDrag(file.getFullPathName()));
    CHECK(rig.editor.isInterestedInFileDrag(file.withFileExtension("fxp").getFullPathName()));
    CHECK(rig.editor.isInterestedInFileDrag(file.withFileExtension("zip").getFullPathName()));
    CHECK_FALSE(rig.editor.isInterestedInFileDrag(file.withFileExtension("wav").getFullPathName()));
    rig.editor.filesDropped(file.getFullPathName(), 0, 0);
    CHECK(rig.processor.presetName() == "Dropped Hit");
    CHECK_THAT(rig.value(params::kBodyLevel), WithinAbs(0.31, 0.001));
}

TEST_CASE("The project keeps the size of the window", "[plugin][gui][state]") {
    EditorRig rig;
    rig.editor.setSize(1300, 900);
    ProcessorRig restored;
    restored.load(rig.save());
    const std::unique_ptr<juce::AudioProcessorEditor> window(restored.processor.createEditor());
    CHECK(window->getWidth() == 1300);
    CHECK(window->getHeight() == 900);
}

TEST_CASE("A window size that the editor does not support is corrected", "[plugin][gui][state]") {
    ProcessorRig rig;
    rig.processor.setEditorSize(5000, 100);
    const std::unique_ptr<juce::AudioProcessorEditor> window(rig.processor.createEditor());
    CHECK(window->getWidth() == 1600);
    CHECK(window->getHeight() == 570);
}

TEST_CASE("Every dial shows its value in the same type", "[plugin][gui][look]") {
    std::set<float> heights;
    std::ignore = faultsInEveryLayout([&heights](const juce::Component& component) -> juce::String {
        const auto* label = dynamic_cast<const juce::Label*>(&component);
        if (label != nullptr && dynamic_cast<const juce::Slider*>(component.getParentComponent()) != nullptr) heights.insert(label->getFont().getHeight());
        return {};
    });
    CHECK(heights.size() == 1);
}

TEST_CASE("An open panel leaves Audition and the preset menu free", "[plugin][gui][overlay]") {
    EditorRig rig;
    const std::array<std::pair<const char*, const char*>, 3> panels{
        { { "presets", "presetBrowser" }, { "library", "patchLibrary" }, { "settings", "extendedSettings" } }
    };
    CHECK(std::ranges::all_of(panels, [&rig](const auto& panel) {
        rig.press(panel.first);
        const auto area = rig.editor.getLocalArea(&rig.find(panel.second), rig.find(panel.second).getLocalBounds());
        const auto header = rig.find("audition").getBounds().getUnion(rig.find("preset").getBounds());
        return !area.isEmpty() && !area.intersects(header);
    }));
}

TEST_CASE("A disabled button draws dimmed", "[plugin][gui][look]") {
    EditorRig rig;
    auto& button = rig.widget<juce::Button>("panic");
    const auto strength = [&button] {
        const auto pixels = pixelsOf(button.createComponentSnapshot(button.getLocalBounds()));
        return std::accumulate(pixels.begin(), pixels.end(), 0.0f, [](float sum, juce::Colour pixel) { return sum + pixel.getFloatAlpha(); });
    };
    const float enabled = strength();
    button.setEnabled(false);
    CHECK(strength() < 0.6f * enabled);
}

// The build server uses openSmacker-hit.png as the preview in the docs.
TEST_CASE("Capture the pages at the default size", "[plugin][gui][screenshots]") {
    const auto folder = juce::SystemStats::getEnvironmentVariable("OPENSMACKER_SCREENSHOTS", {});
    if (folder.isEmpty()) SKIP("Set OPENSMACKER_SCREENSHOTS to write the images");
    EditorRig rig;
    const auto capture = [&](const char* page, const juce::String& name) {
        rig.press(page);
        const auto image = rig.editor.createComponentSnapshot(rig.editor.getLocalBounds());
        juce::MemoryOutputStream png;
        REQUIRE(juce::PNGImageFormat().writeImageToStream(image, png));
        REQUIRE(juce::File(folder).getChildFile("openSmacker-" + name + ".png").replaceWithData(png.getData(), png.getDataSize()));
    };
    capture("page_perform", "perform");
    capture("page_fx", "effects");
    // The waveform renders on its own thread.
    juce::Thread::sleep(500);
    rig.press("page_hit");
    capture("page_hit", "hit");
}

TEST_CASE("Extended Settings hides buttons that have no callback", "[suite][settings]") {
    juce::ScopedJuceInitialiser_GUI gui;
    const auto visibleButtons = [](const ::suite::ExtendedSettingsDialog::Callbacks& callbacks) {
        ::suite::ExtendedSettingsDialog dialog({}, nullptr, nullptr, {}, callbacks);
        juce::StringArray texts;
        const auto visit = [&texts](auto&& self, juce::Component& parent) -> void {
            for (auto* child : parent.getChildren()) {
                if (auto* button = dynamic_cast<juce::TextButton*>(child); button != nullptr && button->isVisible())
                    texts.add(button->getButtonText());
                self(self, *child);
            }
        };
        for (auto* child : dialog.getChildren())
            if (auto* tabs = dynamic_cast<juce::TabbedComponent*>(child))
                for (int index = 0; index < tabs->getNumTabs(); ++index) visit(visit, *tabs->getTabContentComponent(index));
        return texts;
    };
    const auto none = visibleButtons({});
    for (const char* text : { "Load Scala (.scl)...", "Load Keyboard Map (.kbm)...", "Load AnaMark (.tun)...",
                              "Reset to 12-TET", "Save CC Profile", "Load CC Profile" }) {
        CAPTURE(text);
        CHECK_FALSE(none.contains(text));
    }
    ::suite::ExtendedSettingsDialog::Callbacks callbacks;
    callbacks.onResetTuning = [] {};
    callbacks.onLoadCcProfile = [](const juce::File&) {};
    const auto some = visibleButtons(callbacks);
    CHECK(some.contains("Reset to 12-TET"));
    CHECK(some.contains("Load CC Profile"));
}

TEST_CASE("The Guide tab names only file types the editor accepts", "[suite][settings]") {
    juce::ScopedJuceInitialiser_GUI gui;
    ::suite::ExtendedSettingsDialog dialog({}, nullptr, nullptr, {}, {});
    juce::String guide;
    for (auto* child : dialog.getChildren())
        if (auto* tabs = dynamic_cast<juce::TabbedComponent*>(child))
            for (auto* text : tabs->getTabContentComponent(tabs->getNumTabs() - 1)->getChildren())
                if (auto* box = dynamic_cast<juce::TextEditor*>(text)) guide = box->getText();
    REQUIRE(guide.contains("Drag & Drop"));
    ProcessorRig rig;
    std::unique_ptr<juce::AudioProcessorEditor> editor(rig.processor.createEditor());
    auto* target = dynamic_cast<juce::FileDragAndDropTarget*>(editor.get());
    REQUIRE(target != nullptr);
    juce::StringArray words;
    words.addTokens(guide, " ,\n", "");
    int types = 0;
    for (const auto& word : words) {
        if (!word.startsWithChar('.') || word.length() < 2) continue;
        CAPTURE(word);
        CHECK(target->isInterestedInFileDrag({ "/tmp/sound" + word }));
        ++types;
    }
    CHECK(types >= 3);
}

TEST_CASE("Extended Settings shows only the settings openSmacker reads", "[suite][settings]") {
    EditorRig rig;
    rig.press("settings");
    auto* dialog = &rig.find("extendedSettings");
    juce::StringArray shown;
    for (auto* child : dialog->getChildren())
        if (auto* tabs = dynamic_cast<juce::TabbedComponent*>(child)) {
            shown.addArray(tabs->getTabNames());
            for (int tab = 0; tab < tabs->getNumTabs(); ++tab)
                for (auto* control : tabs->getTabContentComponent(tab)->getChildren()) {
                    if (!control->isVisible()) continue;
                    if (auto* button = dynamic_cast<juce::Button*>(control)) shown.add(button->getButtonText());
                    if (auto* label = dynamic_cast<juce::Label*>(control)) shown.add(label->getText());
                }
        }
    REQUIRE(shown.contains("Velocity Curve:"));
    REQUIRE(shown.contains("Show Docked Bottom Hover Parameter Bar"));
    for (const char* unread : {
             "Realtime Quality:",
             "Offline Render Quality:",
             "Safety Limiter:",
             "HW Safety Buffer:",
             "Turbo MIDI (vs Authentic 31.25 kbps UART)",
             "CPU Multicore Processing",
             "OpenGL UI Acceleration (restart editor)",
             "Enable MPE (Per-Note Bend / Slide CC74 / Pressure)",
             "Assignable Macros (1-8):",
             "Polyphony Limit (0=Def):",
             "Vintage Drift:",
             "Voice Steal Priority:",
             "Mono Note Priority:",
             "Stereo Voice Spread:",
             "Authentic Hardware DAC Character",
             "Enable Mouse Scroll-Wheel on Knobs",
             "Show Tooltips",
             "Show On-Screen Keyboard",
             "Post-FX" }) {
        CAPTURE(unread);
        CHECK_FALSE(shown.contains(unread));
    }
}

TEST_CASE("Right-click and Alt-click on the peak meter preserve the amber clip latch and Patch Library hides unbound Exp .syx",
          "[plugin][gui][meter][library]") {
    EditorRig rig;
    const auto& readout = rig.find<juce::Label>("peak");
    const auto calm = readout.findColour(juce::Label::textColourId);
    rig.processor.displayPeak.store(1.15f);
    rig.editor.refresh();
    CHECK(readout.findColour(juce::Label::textColourId) != calm);

    auto& meter = *readout.getParentComponent();
    meter.mouseDown(mouseAt(meter, { 5.0f, 5.0f }, juce::ModifierKeys::rightButtonModifier));
    meter.mouseDown(mouseAt(meter, { 5.0f, 5.0f }, juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::altModifier));
    CHECK(readout.findColour(juce::Label::textColourId) != calm);

    meter.mouseDown(mouseAt(meter, { 5.0f, 5.0f }, juce::ModifierKeys::leftButtonModifier));
    CHECK(readout.findColour(juce::Label::textColourId) == calm);

    rig.press("library");
    auto& lib = rig.find("patchLibrary");
    REQUIRE(lib.isVisible());
    bool foundExpSyx = false;
    std::ranges::for_each(shownIn(lib), [&](const juce::Component* c) {
        if (const auto* btn = dynamic_cast<const juce::TextButton*>(c); btn != nullptr && btn->getButtonText() == "Exp .syx")
            foundExpSyx = true;
    });
    CHECK_FALSE(foundExpSyx);
}

TEST_CASE("Every parameter round-trips formatted text, parses plain zero, and ignores Cmd+Z during active text edits",
          "[plugin][parameters][keyboard]") {
    EditorRig rig;
    const std::array<float, 5> stops{ 0.0f, 0.25f, 0.5f, 0.75f, 1.0f };
    std::ranges::for_each(rig.processor.getParameters(), [&](juce::AudioProcessorParameter* rawParam) {
        auto* param = dynamic_cast<juce::RangedAudioParameter*>(rawParam);
        REQUIRE(param != nullptr);
        CAPTURE(param->getParameterID());
        const auto defText = param->getText(param->getDefaultValue(), 64);
        CHECK(param->getText(param->getValueForText(defText), 64) == defText);
        std::ranges::for_each(stops, [&](float stop) {
            const auto text = param->getText(stop, 64);
            CAPTURE(stop, text);
            CHECK(param->getText(param->getValueForText(text), 64) == text);
        });
    });

    const auto textAfterParse = [&](const char* id, const juce::String& input) {
        auto* param = rig.processor.parameters.getParameter(id);
        REQUIRE(param != nullptr);
        return param->getText(param->getValueForText(input), 64);
    };
    CHECK(textAfterParse(opensmacker::params::kOutput, "0") == "0.0 dB");
    CHECK(textAfterParse(opensmacker::params::kOutput, "-6") == "-6.0 dB");
    CHECK(textAfterParse(opensmacker::params::kEqLowDb, "0") == "0.0 dB");
    CHECK(textAfterParse(opensmacker::params::kCeiling, "0") == "0.0 dB");
    CHECK(textAfterParse(opensmacker::params::kRootNote, "C3") == "C3");
    CHECK(textAfterParse(opensmacker::params::kRootNote, "Cb3") == "B2");
    CHECK(textAfterParse(opensmacker::params::kRootNote, "60") == "C3");
    CHECK(textAfterParse(opensmacker::params::kBodyLevel, "50%") == "50%");
    CHECK(textAfterParse(opensmacker::params::kDistTone, "0") == "0%");
    CHECK(textAfterParse(opensmacker::params::kBodyHighPass, "Off") == "Off");
    CHECK(textAfterParse(opensmacker::params::kBodyLowPass, "Off") == "Off");
    CHECK(textAfterParse(opensmacker::params::kClickHz, "1.5 kHz") == "1.50 kHz");
    CHECK(textAfterParse(opensmacker::params::kEqLowFreq, "Cb1") == "B0");
    CHECK(textAfterParse(opensmacker::params::kEqLowFreq, "100 Hz") == "G1");

    rig.press(opensmacker::params::kMonoMode);
    REQUIRE(rig.value(opensmacker::params::kMonoMode) == 1.0f);

    juce::Label inlineEdit;
    inlineEdit.setEditable(true);
    inlineEdit.setBounds(0, 0, 40, 20);
    rig.editor.addAndMakeVisible(inlineEdit);
    inlineEdit.showEditor();
    REQUIRE(inlineEdit.isBeingEdited());
    CHECK_FALSE(rig.editor.keyPressed(juce::KeyPress('z', juce::ModifierKeys::commandModifier, 0)));
    CHECK(rig.value(opensmacker::params::kMonoMode) == 1.0f);

    inlineEdit.hideEditor(true);
    CHECK(rig.editor.keyPressed(juce::KeyPress('z', juce::ModifierKeys::commandModifier, 0)));
    CHECK(rig.value(opensmacker::params::kMonoMode) == 0.0f);

    auto* out = rig.processor.parameters.getParameter(opensmacker::params::kOutput);
    REQUIRE(out != nullptr);
    out->setValueNotifyingHost(out->getDefaultValue());
    const float defaultOutDb = out->convertFrom0to1(out->getDefaultValue());
    rig.processor.routing().assignCc(opensmacker::params::kOutput, 21);
    REQUIRE(rig.processor.routing().applyCc(21, 127));
    REQUIRE(rig.processor.routing().isOverridden(opensmacker::params::kOutput));
    rig.processor.routing().choose(opensmacker::params::kOutput, 1001);
    CHECK_FALSE(rig.processor.routing().isOverridden(opensmacker::params::kOutput));
    CHECK(juce::approximatelyEqual(rig.processor.routing().displayValue(opensmacker::params::kOutput), defaultOutDb));
}

TEST_CASE("Capture Wave 2 high-resolution renders across voice modes, pages, overlays, and sizes", "[plugin][gui][screenshots]") {
    const auto folder = juce::SystemStats::getEnvironmentVariable("OPENSMACKER_WAVE2_RENDERS", {});
    if (folder.isEmpty()) SKIP("Set OPENSMACKER_WAVE2_RENDERS to capture high-res snapshots");
    const juce::File outDir(folder);
    REQUIRE(outDir.createDirectory().wasOk());

    EditorRig rig;
    juce::Thread::sleep(400);

    const auto save = [&](const juce::String& name) {
        rig.editor.refresh();
        const auto image = rig.editor.createComponentSnapshot(rig.editor.getLocalBounds(), true, 2.0f);
        REQUIRE(image.isValid());
        const auto file = outDir.getChildFile(name);
        file.deleteFile();
        juce::FileOutputStream stream(file);
        REQUIRE(stream.openedOk());
        REQUIRE(juce::PNGImageFormat().writeImageToStream(image, stream));
    };

    auto* voiceParam = rig.processor.parameters.getParameter(opensmacker::params::kVoiceMode);
    REQUIRE(voiceParam != nullptr);
    const std::array<const char*, 4> voices{ "Snare", "Tom", "Bell", "Rim" };
    const std::array<std::pair<int, int>, 2> sizes{ { { 900, 570 }, { 1080, 764 } } };

    std::ranges::for_each(sizes, [&](const auto& sz) {
        rig.editor.setSize(sz.first, sz.second);
        const auto tag = juce::String(sz.first) + "x" + juce::String(sz.second);
        rig.press("page_hit");
        std::ranges::for_each(std::views::iota(0, 4), [&](int v) {
            voiceParam->setValueNotifyingHost(voiceParam->convertTo0to1(static_cast<float>(v)));
            rig.editor.refresh();
            save(juce::String("Hit-") + voices[static_cast<size_t>(v)] + "-ess-" + tag + ".png");
        });
        voiceParam->setValueNotifyingHost(0.0f);
        auto& advToggle = rig.find<juce::Button>("viewToggle");
        if (!advToggle.getToggleState()) rig.press("viewToggle");
        rig.press("page_hit");
        save("Hit-Snare-adv-" + tag + ".png");
        rig.press("page_perform");
        save("Perform-adv-" + tag + ".png");
        rig.press("page_fx");
        save("Effects-adv-" + tag + ".png");
        if (advToggle.getToggleState()) rig.press("viewToggle");

        rig.press("presets");
        save("Presets-" + tag + ".png");
        rig.press("presets");

        rig.press("library");
        save("Library-" + tag + ".png");
        rig.press("library");
    });
}

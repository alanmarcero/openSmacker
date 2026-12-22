cmake_minimum_required(VERSION 3.22)

project(OpenSmacker VERSION 3.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(MSVC)
    add_compile_options(/utf-8)
endif()

option(OS_BUILD_PLUGIN "Build the plugin" ON)
option(OS_BUILD_TESTS "Build the unit tests" ON)

include(FetchContent)
include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/OpenAMSuite.cmake)

add_library(opensmacker_core STATIC
    Source/Core/Layers.cpp
    Source/Core/SmackVoice.cpp
    Source/Core/HitPool.cpp
    Source/Core/Effects.cpp
    Source/Core/SmackEngine.cpp)
# A system include, because the plugin warns about the defaulted == of the settings, which compares floats.
target_include_directories(opensmacker_core SYSTEM PUBLIC Source/Core)
set_target_properties(opensmacker_core PROPERTIES POSITION_INDEPENDENT_CODE ON)

if(OS_BUILD_PLUGIN)
    FetchContent_Declare(juce
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG 8.0.9
        GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(juce)

    juce_add_binary_data(SmackerArt SOURCES assets/membrane.svg)
    set_target_properties(SmackerArt PROPERTIES POSITION_INDEPENDENT_CODE ON)

    juce_add_plugin(OpenSmacker
        COMPANY_NAME "Alan Marcero"
        BUNDLE_ID "com.alanmarcero.opensmacker"
        PRODUCT_NAME "openSmacker"
        PLUGIN_MANUFACTURER_CODE Amrc
        PLUGIN_CODE Osmk
        FORMATS VST3 AU LV2 Standalone
        LV2URI "https://github.com/alanmarcero/openSmacker"
        VST3_CATEGORIES Instrument Drum Synth
        AU_MAIN_TYPE kAudioUnitType_MusicDevice
        IS_SYNTH TRUE
        NEEDS_MIDI_INPUT TRUE
        NEEDS_MIDI_OUTPUT FALSE
        IS_MIDI_EFFECT FALSE
        EDITOR_WANTS_KEYBOARD_FOCUS FALSE
        COPY_PLUGIN_AFTER_BUILD FALSE
        ICON_BIG "${CMAKE_CURRENT_SOURCE_DIR}/assets/icon.png")

    target_sources(OpenSmacker PRIVATE
        Source/Plugin/Parameters.cpp
        Source/Plugin/ParameterRouting.cpp
        Source/Plugin/SoundState.cpp
        Source/Plugin/Presets.cpp
        Source/Plugin/PatchBanks.cpp
        Source/Plugin/MidiInput.cpp
        Source/Plugin/PluginProcessor.cpp
        Source/Plugin/EdmLookAndFeel.cpp
        Source/Plugin/Controls.cpp
        Source/Plugin/Displays.cpp
        Source/Plugin/Panels.cpp
        Source/Plugin/PluginEditor.cpp
        Source/suite/ParameterUndo.cpp
        Source/suite/AbCompare.cpp
        Source/suite/PresetLibrary.cpp
        Source/suite/SuiteBar.cpp)

    target_include_directories(OpenSmacker PRIVATE
        Source/Plugin
        Source)

    target_compile_definitions(OpenSmacker PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0)

    target_link_libraries(OpenSmacker
        PRIVATE
            opensmacker_core
            SmackerArt
            juce::juce_audio_processors
            juce::juce_audio_utils
            juce::juce_gui_basics
        PUBLIC
            juce::juce_recommended_config_flags
            juce::juce_recommended_lto_flags
            juce::juce_recommended_warning_flags)

    openam_configure_audio_drivers(OpenSmacker)
    openam_attach_low_latency_standalone(OpenSmacker "${CMAKE_CURRENT_SOURCE_DIR}/Source/suite/LowLatencyStandaloneApp.cpp")
    openam_add_clap_target(OpenSmacker "com.alanmarcero.opensmacker" "instrument" "drum" "synthesizer")
    openam_sign_macos_bundles(OpenSmacker)
endif()

if(OS_BUILD_TESTS)
    FetchContent_Declare(Catch2
        GIT_REPOSITORY https://github.com/catchorg/Catch2.git
        GIT_TAG v3.9.1
        GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(Catch2)

    add_executable(opensmacker_tests
        Tests/DspTests.cpp
        Tests/VoiceTests.cpp
        Tests/EffectsTests.cpp
        Tests/EngineTests.cpp)

    target_include_directories(opensmacker_tests PRIVATE Tests)
    target_link_libraries(opensmacker_tests PRIVATE opensmacker_core Catch2::Catch2WithMain)

    enable_testing()
    include(Catch)
    catch_discover_tests(opensmacker_tests)

    if(OS_BUILD_PLUGIN)
        add_executable(opensmacker_plugin_tests
            Tests/ParameterTests.cpp
            Tests/PresetTests.cpp
            Tests/SoundStateTests.cpp
            Tests/SuiteTests.cpp
            Tests/PatchBankTests.cpp
            Tests/MidiInputTests.cpp
            Tests/ProcessorTests.cpp
            Tests/EditorTests.cpp)
        target_include_directories(opensmacker_plugin_tests PRIVATE Source/Plugin Source Tests)
        target_include_directories(opensmacker_plugin_tests SYSTEM PRIVATE Source/Core)
        target_compile_definitions(opensmacker_plugin_tests PRIVATE
            OPENSMACKER_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/Tests/fixtures"
            $<TARGET_PROPERTY:OpenSmacker,COMPILE_DEFINITIONS>)
        target_link_libraries(opensmacker_plugin_tests PRIVATE OpenSmacker juce::juce_audio_utils Catch2::Catch2WithMain)
        # The tests that listen to the presets share one set of renders, so they share one process.
        catch_discover_tests(opensmacker_plugin_tests TEST_SPEC "~[audio]")
        add_test(NAME "Preset sounds" COMMAND opensmacker_plugin_tests "[audio]")
    endif()
endif()

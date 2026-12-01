cmake_minimum_required(VERSION 3.22)

option(SHOOTER_WEB_EDITOR "Build the experimental editor using the approved HTML design" OFF)
if(SHOOTER_WEB_EDITOR)
    set(SHOOTER_VERSION 0.3.15)
else()
    set(SHOOTER_VERSION 0.3.6)
endif()
project(ShooterVST VERSION ${SHOOTER_VERSION} LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
if(SHOOTER_WEB_EDITOR AND WIN32)
    set(SHOOTER_NEEDS_WEBVIEW2 TRUE)
else()
    set(SHOOTER_NEEDS_WEBVIEW2 FALSE)
endif()

set(SHOOTER_JUCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../OpenVST/research/JUCE"
    CACHE PATH "Path to a JUCE checkout (modules and extras/Build required)")

if(NOT EXISTS "${SHOOTER_JUCE_DIR}/modules/juce_core/juce_core.h"
   OR NOT EXISTS "${SHOOTER_JUCE_DIR}/extras/Build/CMake/JUCEUtils.cmake")
    message(FATAL_ERROR "SHOOTER_JUCE_DIR does not look like a JUCE checkout: ${SHOOTER_JUCE_DIR}")
endif()

add_subdirectory("${SHOOTER_JUCE_DIR}" "${CMAKE_BINARY_DIR}/juce" EXCLUDE_FROM_ALL)

set(SHOOTER_JUCE_MODULES
    juce_audio_processors
    juce_audio_formats
    juce_audio_basics
    juce_gui_basics
    juce_graphics
    juce_data_structures
    juce_events
    juce_core)

add_library(shooter_core STATIC
    src/Dsp.cpp
    src/Engine.cpp
    src/PlaylistStore.cpp
    src/PresetLibrary.cpp
    src/Processor.cpp
    src/TransientDetector.cpp
    src/PluginEditor.cpp)

target_include_directories(shooter_core PUBLIC src)
target_link_libraries(shooter_core PUBLIC ${SHOOTER_JUCE_MODULES})

target_compile_definitions(shooter_core PRIVATE JUCE_WEB_BROWSER=0)
target_compile_definitions(shooter_core PUBLIC
    JUCE_GLOBAL_MODULE_SETTINGS_INCLUDED=1
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_MODULE_AVAILABLE_juce_audio_processors=1
    JUCE_MODULE_AVAILABLE_juce_audio_formats=1
    JUCE_MODULE_AVAILABLE_juce_audio_basics=1
    JUCE_MODULE_AVAILABLE_juce_gui_basics=1
    JUCE_MODULE_AVAILABLE_juce_graphics=1
    JUCE_MODULE_AVAILABLE_juce_data_structures=1
    JUCE_MODULE_AVAILABLE_juce_events=1
    JUCE_MODULE_AVAILABLE_juce_core=1)

juce_add_plugin(ShooterVST
    COMPANY_NAME "Kowskii"
    BUNDLE_ID "com.kowskii.shooterkit"
    PLUGIN_MANUFACTURER_CODE Kows
    PLUGIN_CODE Shk1
    FORMATS VST3
    PRODUCT_NAME "Shooter Kit"
    DESCRIPTION "Four-playlist shot designer for game sound design"
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE
    NEEDS_WEB_BROWSER ${SHOOTER_WEB_EDITOR}
    NEEDS_WEBVIEW2 ${SHOOTER_NEEDS_WEBVIEW2}
    VST3_CATEGORIES Instrument Sampler
    VST3_AUTO_MANIFEST FALSE)

target_sources(ShooterVST PRIVATE src/Entry.cpp)
target_link_libraries(ShooterVST PRIVATE shooter_core)
if(SHOOTER_WEB_EDITOR)
    juce_add_binary_data(shooter_web_assets NAMESPACE ShooterWebAssets
        SOURCES ui/shooter-kit.html ui/native-bridge.js ui/preset-browser.js ui/preset-browser.css)
    target_sources(ShooterVST PRIVATE src/WebEditor.cpp)
    target_link_libraries(ShooterVST PRIVATE shooter_web_assets)
    target_compile_definitions(ShooterVST PRIVATE SHOOTER_WEB_EDITOR=1)
    if(WIN32)
        target_compile_definitions(ShooterVST PRIVATE JUCE_USE_WIN_WEBVIEW2_WITH_STATIC_LINKING=1)
    endif()
else()
    target_compile_definitions(ShooterVST PRIVATE JUCE_WEB_BROWSER=0)
endif()

enable_testing()

add_executable(shooter_tests tests/TestMain.cpp tests/ShooterAudioAudit.cpp)
target_compile_definitions(shooter_tests PRIVATE JUCE_WEB_BROWSER=0)
target_link_libraries(shooter_tests PRIVATE shooter_core)
add_test(NAME shooter_tests COMMAND shooter_tests)

add_executable(shooter_editor_snapshot tools/EditorSnapshot.cpp)
target_compile_definitions(shooter_editor_snapshot PRIVATE JUCE_WEB_BROWSER=0)
target_link_libraries(shooter_editor_snapshot PRIVATE shooter_core)

# Independent headless VST3 host probe: proves the built bundle can be
# discovered, instantiated, processed and state-restored by a host.
add_executable(shooter_host_probe tools/HostProbe.cpp)
target_compile_definitions(shooter_host_probe PRIVATE
    JUCE_GLOBAL_MODULE_SETTINGS_INCLUDED=1
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_PLUGINHOST_VST3=1
    JUCE_MODULE_AVAILABLE_juce_audio_processors=1
    JUCE_MODULE_AVAILABLE_juce_audio_formats=1
    JUCE_MODULE_AVAILABLE_juce_audio_basics=1
    JUCE_MODULE_AVAILABLE_juce_gui_basics=1
    JUCE_MODULE_AVAILABLE_juce_graphics=1
    JUCE_MODULE_AVAILABLE_juce_data_structures=1
    JUCE_MODULE_AVAILABLE_juce_events=1
    JUCE_MODULE_AVAILABLE_juce_core=1)
target_link_libraries(shooter_host_probe PRIVATE
    juce::juce_audio_processors
    juce::juce_audio_formats
    juce::juce_gui_basics
    juce::juce_graphics
    juce::juce_data_structures
    juce::juce_events
    juce::juce_core)

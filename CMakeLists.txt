cmake_minimum_required(VERSION 3.22)

if(APPLE)
    set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "")
endif()

file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/VERSION" TX802_VERSION LIMIT_COUNT 1)
string(STRIP "${TX802_VERSION}" TX802_VERSION)
if(NOT TX802_VERSION)
    set(TX802_VERSION "1.0.0")
endif()

project(OpenAM_TX802 VERSION ${TX802_VERSION} LANGUAGES C CXX)

if(MSVC)
    add_compile_options($<$<COMPILE_LANGUAGE:CXX>:/Zc:lambda>)
elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    link_libraries(atomic)
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(MSVC AND CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    add_compile_options(
        $<$<COMPILE_LANGUAGE:CXX>:/clang:-fdelayed-template-parsing>
        $<$<COMPILE_LANGUAGE:CXX>:/clang:-Wno-delayed-template-parsing-in-cxx20>)
endif()

if(MSVC)
    add_compile_options(/utf-8)
endif()

include(CTest)
enable_testing()
include(cmake/OpenAMSuite.cmake)

# Hardware emulation core library (zero UI/JUCE dependencies)
add_library(tx802_core STATIC
    src/hw/HD63B03Y.h
    src/hw/HD63B03Y.cpp
    src/hw/HD44780.h
    src/hw/HD44780.cpp
    src/hw/CompanionDataRom.h
    src/hw/CompanionDataRom.cpp
    src/hw/TX802Board.h
    src/hw/TX802Board.cpp
    src/dsp/FMVoiceBank.h
    src/dsp/FMVoiceBank.cpp
    src/dsp/YM2604_OPS2.h
    src/dsp/YM2604_OPS2.cpp
)
target_include_directories(tx802_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
set_target_properties(tx802_core PROPERTIES POSITION_INDEPENDENT_CODE ON)
if(MSVC AND CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    target_compile_options(tx802_core PRIVATE /O2 /clang:-O3)
endif()

# Headless hardware verification test
add_executable(test_tx802_hw tests/test_tx802_hw.cpp)
target_link_libraries(test_tx802_hw PRIVATE tx802_core)
add_test(NAME tx802_cpu_isa COMMAND test_tx802_hw --cpu-only)

option(TX802_BUILD_PLUGIN "Build VST3, AU, LV2, CLAP & Standalone JUCE 8 plugin" ON)

if(TX802_BUILD_PLUGIN)
    set(JUCE_SOURCE_DIR "" CACHE PATH "Optional path to local JUCE 8 source tree")
    if(JUCE_SOURCE_DIR AND EXISTS "${JUCE_SOURCE_DIR}/CMakeLists.txt")
        message(STATUS "Using local JUCE at: ${JUCE_SOURCE_DIR}")
        add_subdirectory("${JUCE_SOURCE_DIR}" "${CMAKE_BINARY_DIR}/juce" EXCLUDE_FROM_ALL)
    else()
        include(FetchContent)
        FetchContent_Declare(
            JUCE
            GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
            GIT_TAG 8.0.9
            GIT_SHALLOW TRUE
        )
        FetchContent_MakeAvailable(JUCE)
    endif()

    set(TX802_FORMATS VST3 Standalone)
    if(APPLE)
        list(APPEND TX802_FORMATS AU)
    elseif(UNIX)
        list(APPEND TX802_FORMATS LV2)
    endif()

    juce_add_binary_data(Tx802PresetData
        HEADER_NAME "Tx802PresetData.h"
        NAMESPACE tx802presets
        SOURCES presets/Alan_M_TX802_Bank_A.syx
    )
    set_target_properties(Tx802PresetData PROPERTIES POSITION_INDEPENDENT_CODE ON)

    juce_add_plugin(OpenAM_TX802
        COMPANY_NAME "Alan Marcero"
        COMPANY_WEBSITE "https://github.com/alanmarcero/OpenAM-TX802"
        BUNDLE_ID "com.alanmarcero.openamtx802"
        IS_SYNTH TRUE
        NEEDS_MIDI_INPUT TRUE
        NEEDS_MIDI_OUTPUT TRUE
        IS_MIDI_EFFECT FALSE
        EDITOR_WANTS_KEYBOARD_FOCUS FALSE
        COPY_PLUGIN_AFTER_BUILD FALSE
        PLUGIN_MANUFACTURER_CODE OpAm
        PLUGIN_CODE T802
        AU_MAIN_TYPE kAudioUnitType_MusicDevice
        LV2URI "https://github.com/alanmarcero/OpenAM-TX802"
        FORMATS ${TX802_FORMATS}
        PRODUCT_NAME "OpenAM-TX802"
        VST3_CATEGORIES Instrument Synth
        ICON_BIG "${CMAKE_CURRENT_SOURCE_DIR}/assets/icon.png"
    )

    target_sources(OpenAM_TX802 PRIVATE
        src/plugin/PluginProcessor.h
        src/plugin/PluginProcessor.cpp
        src/plugin/LcdComponent.h
        src/plugin/LcdComponent.cpp
        src/plugin/AlgorithmDisplay.h
        src/plugin/AlgorithmDisplay.cpp
        src/plugin/MiniKeyboard.h
        src/plugin/MiniKeyboard.cpp
        src/plugin/PluginEditor.h
        src/plugin/PluginEditor.cpp
        src/plugin/faceplate/PanelGeometry.h
        src/plugin/faceplate/PanelGeometry.cpp
        src/plugin/faceplate/PanelLabels.h
        src/plugin/faceplate/PanelLabels.cpp
        src/plugin/faceplate/FaceplateView.h
        src/plugin/faceplate/ChassisBake.h
        src/plugin/faceplate/ChassisBake.cpp
        src/plugin/faceplate/FaceplateFrame.h
        src/plugin/faceplate/FaceplateFrame.cpp
        src/plugin/faceplate/BloomPass.h
        src/plugin/faceplate/BloomPass.cpp
        src/plugin/faceplate/FactoryHits.h
        src/plugin/faceplate/FactoryHits.cpp
        src/plugin/StudioShelf.h
        src/plugin/StudioShelf.cpp
    )

    target_compile_definitions(OpenAM_TX802 PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0
        JUCE_DISPLAY_SPLASH_SCREEN=0
        JUCE_REPORT_APP_USAGE=0
    )

    target_link_libraries(OpenAM_TX802 PRIVATE
        tx802_core
        Tx802PresetData
        juce::juce_audio_utils
        juce::juce_audio_processors
        juce::juce_gui_extra
        juce::juce_opengl
        juce::juce_dsp
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags
    )

    if(MSVC AND CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        target_compile_options(OpenAM_TX802 PUBLIC /O2 /clang:-O3)
    endif()

    openam_configure_audio_drivers(OpenAM_TX802)
    openam_attach_low_latency_standalone(OpenAM_TX802 "${CMAKE_CURRENT_SOURCE_DIR}/src/suite/LowLatencyStandaloneApp.cpp")
    openam_add_clap_target(OpenAM_TX802 "com.alanmarcero.openamtx802" instrument synthesizer stereo)
    openam_sign_macos_bundles(OpenAM_TX802)

    # Offscreen screenshot & UI verification tool
    juce_add_console_app(render_screenshot PRODUCT_NAME "OpenAM_TX802_Shot")
    target_sources(render_screenshot PRIVATE
        tools/render_screenshot.cpp
        src/plugin/PluginProcessor.h
        src/plugin/PluginProcessor.cpp
        src/plugin/LcdComponent.h
        src/plugin/LcdComponent.cpp
        src/plugin/AlgorithmDisplay.h
        src/plugin/AlgorithmDisplay.cpp
        src/plugin/MiniKeyboard.h
        src/plugin/MiniKeyboard.cpp
        src/plugin/PluginEditor.h
        src/plugin/PluginEditor.cpp
        src/plugin/faceplate/PanelGeometry.h
        src/plugin/faceplate/PanelGeometry.cpp
        src/plugin/faceplate/PanelLabels.h
        src/plugin/faceplate/PanelLabels.cpp
        src/plugin/faceplate/FaceplateView.h
        src/plugin/faceplate/ChassisBake.h
        src/plugin/faceplate/ChassisBake.cpp
        src/plugin/faceplate/FaceplateFrame.h
        src/plugin/faceplate/FaceplateFrame.cpp
        src/plugin/faceplate/BloomPass.h
        src/plugin/faceplate/BloomPass.cpp
        src/plugin/faceplate/FactoryHits.h
        src/plugin/faceplate/FactoryHits.cpp
        src/plugin/StudioShelf.h
        src/plugin/StudioShelf.cpp
    )
    target_compile_definitions(render_screenshot PRIVATE
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0
        JUCE_DISPLAY_SPLASH_SCREEN=0
        JUCE_REPORT_APP_USAGE=0
        JucePlugin_Name="OpenAM-TX802"
        JucePlugin_VersionString="${TX802_VERSION}"
        JucePlugin_IsSynth=1
        JucePlugin_WantsMidiInput=1
        JucePlugin_ProducesMidiOutput=1
        JucePlugin_IsMidiEffect=0
        JucePlugin_EditorRequiresKeyboardFocus=0
    )
    target_link_libraries(render_screenshot PRIVATE
        tx802_core
        Tx802PresetData
        juce::juce_audio_utils
        juce::juce_audio_processors
        juce::juce_gui_extra
        juce::juce_opengl
        juce::juce_dsp
    )

    if(MSVC AND CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        target_compile_options(render_screenshot PRIVATE /O2 /clang:-O3)
    endif()

    add_test(NAME tx802_ui_suite_checks COMMAND render_screenshot --verify-ui)
endif()

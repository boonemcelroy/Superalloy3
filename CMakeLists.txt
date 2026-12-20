# ==============================================================================
#  Superalloy 3 — CMakeLists.txt
#  Windows (VS2026), macOS (Xcode) and Linux. VST3 always; AU on macOS; AAX when
#  the AAX SDK path is supplied:  -DWAVRELY_AAX_SDK=C:/SDKs/aax-sdk-2-x-x
#  JUCE: uses -DWAVRELY_JUCE_DIR=<path to JUCE checkout> if given, otherwise
#  fetches JUCE 9.0.6 from GitHub.
#  Loads side by side with Superalloy and Superalloy 2: its own plugin code
#  (Sal3), bundle ID and product name.
# ==============================================================================
cmake_minimum_required (VERSION 3.22)

if (APPLE)
    # Defaults only: a value given on the command line wins.
    set (CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "macOS architectures")
    set (CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "Minimum macOS version")
endif ()

project (Superalloy3 VERSION 0.2.0 LANGUAGES C CXX)

set (CMAKE_CXX_STANDARD 20)
set (CMAKE_CXX_STANDARD_REQUIRED ON)
set (CMAKE_CXX_EXTENSIONS OFF)

set (WAVRELY_JUCE_DIR "" CACHE PATH "Path to a JUCE checkout (optional)")
set (WAVRELY_AAX_SDK  "" CACHE PATH "Path to the Avid AAX SDK (optional)")
option (WAVRELY_BUILD_VERIFY "Build the verifySuperalloy3 harness" ON)
option (WAVRELY_BUILD_HOSTCHECK "Build the VST3 host check tool" OFF)
option (WAVRELY_BUILD_SNAPSHOT "Build the off-screen GUI snapshot tool" OFF)

if (WAVRELY_JUCE_DIR)
    add_subdirectory ("${WAVRELY_JUCE_DIR}" JUCE EXCLUDE_FROM_ALL)
else ()
    include (FetchContent)
    FetchContent_Declare (JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG        9.0.6
        GIT_SHALLOW    TRUE)
    FetchContent_MakeAvailable (JUCE)
endif ()

set (WAVRELY_FORMATS VST3)
if (APPLE)
    # Audio Unit for Logic Pro and other AU-only hosts (same processor, same DSP).
    list (APPEND WAVRELY_FORMATS AU)
endif ()
if (WAVRELY_AAX_SDK)
    juce_set_aax_sdk_path ("${WAVRELY_AAX_SDK}")
    list (APPEND WAVRELY_FORMATS AAX)
endif ()

juce_add_plugin (Superalloy3
    COMPANY_NAME               "wavRely Mastering Systems"
    COMPANY_WEBSITE            ""
    BUNDLE_ID                  com.wavrely.superalloy3
    PLUGIN_MANUFACTURER_CODE   Wvry
    PLUGIN_CODE                Sal3
    PRODUCT_NAME               "Superalloy 3"
    DESCRIPTION                "60 kV flux compressor: gain reduction from the metal's own magnetisation, timing through its resistance, glow from its heat"
    VERSION                    0.2.0
    FORMATS                    ${WAVRELY_FORMATS}
    IS_SYNTH                   FALSE
    NEEDS_MIDI_INPUT           FALSE
    NEEDS_MIDI_OUTPUT          FALSE
    IS_MIDI_EFFECT             FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD    FALSE
    VST3_CATEGORIES            Fx Dynamics Mastering
    AU_MAIN_TYPE               kAudioUnitType_Effect
    AAX_CATEGORY               AAX_ePlugInCategory_Dynamics)

# ------------------------------------------------------------------ GUI assets
# Rendered in Blender (render/*.py): the hero chain's layers, the faceplate and the
# fader cap; Barlow Semi Condensed (SIL Open Font License 1.1, Resources/Fonts/OFL.txt).
juce_add_binary_data (Superalloy3Assets SOURCES
    Resources/Fonts/BarlowSemiCondensed-Regular.ttf
    Resources/Fonts/BarlowSemiCondensed-Medium.ttf
    Resources/Fonts/BarlowSemiCondensed-SemiBold.ttf
    Resources/Hero/hero_base_1x.jpg
    Resources/Hero/hero_base_2x.jpg
    Resources/Hero/hero_wind_1x.jpg
    Resources/Hero/hero_wind_2x.jpg
    Resources/Hero/hero_glow_1x.png
    Resources/Hero/hero_glow_2x.png
    Resources/UI/plate_1x.jpg
    Resources/UI/plate_2x.jpg
    Resources/UI/fader_cap_1x.png
    Resources/UI/fader_cap_2x.png)

target_sources (Superalloy3 PRIVATE
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
    Source/S2Stage.cpp
    Source/S2/TransformerEngine.cpp)

target_include_directories (Superalloy3 PRIVATE Source)

target_compile_definitions (Superalloy3 PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    SUPERALLOY3_VERSION="${PROJECT_VERSION}")

target_link_libraries (Superalloy3
    PRIVATE
        Superalloy3Assets
        juce::juce_audio_utils
        juce::juce_audio_processors
        juce::juce_dsp
        juce::juce_gui_basics
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# Bit-exact, IEEE-strict maths: never fast-math in the DSP.
if (MSVC)
    target_compile_options (Superalloy3 PRIVATE /fp:precise /utf-8)
else ()
    target_compile_options (Superalloy3 PRIVATE -fno-fast-math -ffp-contract=off)
endif ()

# ------------------------------------------------------------------ harness
# JUCE-free physics and engineering checks on the engine (tools/verifySuperalloy3.cpp).
if (WAVRELY_BUILD_VERIFY)
    add_executable (verifySuperalloy3 tools/verifySuperalloy3.cpp)
    target_include_directories (verifySuperalloy3 PRIVATE Source tools)
    if (MSVC)
        target_compile_options (verifySuperalloy3 PRIVATE /O2 /fp:precise /utf-8)
    else ()
        target_compile_options (verifySuperalloy3 PRIVATE -O3 -fno-fast-math -ffp-contract=off)
    endif ()
endif ()

# ---------------------------------------------------- host check (end-to-end)
if (WAVRELY_BUILD_HOSTCHECK)
    juce_add_console_app (hostcheckSuperalloy3 PRODUCT_NAME "hostcheckSuperalloy3")
    target_sources (hostcheckSuperalloy3 PRIVATE tools/hostcheckSuperalloy3.cpp)
    target_include_directories (hostcheckSuperalloy3 PRIVATE tools)
    target_compile_definitions (hostcheckSuperalloy3 PRIVATE JUCE_PLUGINHOST_VST3=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
    target_link_libraries (hostcheckSuperalloy3 PRIVATE juce::juce_audio_utils juce::juce_audio_processors juce::juce_gui_extra)
    if (MSVC)
        target_compile_options (hostcheckSuperalloy3 PRIVATE /fp:precise /utf-8)
    else ()
        # its references (SC EQ, curve) must round exactly as the plugin does: no FMA contraction
        target_compile_options (hostcheckSuperalloy3 PRIVATE -fno-fast-math -ffp-contract=off)
    endif ()
endif ()

# ------------------------------------------------------------- GUI snapshot
if (WAVRELY_BUILD_SNAPSHOT)
    juce_add_console_app (snapshotSuperalloy3 PRODUCT_NAME "snapshotSuperalloy3")
    target_sources (snapshotSuperalloy3 PRIVATE tools/snapshotSuperalloy3.cpp Source/PluginProcessor.cpp Source/PluginEditor.cpp
                                               Source/S2Stage.cpp Source/S2/TransformerEngine.cpp)
    target_include_directories (snapshotSuperalloy3 PRIVATE Source)
    target_compile_definitions (snapshotSuperalloy3 PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JucePlugin_Build_Standalone=0
                                                        SUPERALLOY3_VERSION="${PROJECT_VERSION}")
    target_link_libraries (snapshotSuperalloy3 PRIVATE Superalloy3Assets juce::juce_audio_utils juce::juce_audio_processors juce::juce_dsp juce::juce_gui_basics)
    if (MSVC)
        target_compile_options (snapshotSuperalloy3 PRIVATE /fp:precise /utf-8)
    else ()
        target_compile_options (snapshotSuperalloy3 PRIVATE -fno-fast-math -ffp-contract=off)
    endif ()
endif ()

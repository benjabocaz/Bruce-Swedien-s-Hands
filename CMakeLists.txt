cmake_minimum_required(VERSION 3.22)
project(BruceSwediensHands VERSION 1.0.1)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include(FetchContent)
FetchContent_Declare(
    JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG 8.0.4
)
FetchContent_MakeAvailable(JUCE)

juce_add_plugin(BruceSwediensHands
    COMPANY_NAME "BenjaBocaz"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE
    PLUGIN_MANUFACTURER_CODE Bboc
    PLUGIN_CODE Bshd
    FORMATS AU
    PRODUCT_NAME "Bruce Swediens Hands"
)

juce_add_binary_data(BruceSwediensHandsData SOURCES
    Assets/background.png
    Assets/fader_cap.png
    Assets/knob.png
    Assets/btn_on.png
    Assets/btn_off.png
)
set_target_properties(BruceSwediensHandsData PROPERTIES POSITION_INDEPENDENT_CODE TRUE)

target_sources(BruceSwediensHands PRIVATE
    Source/PluginProcessor.h
    Source/PluginProcessor.cpp
    Source/PluginEditor.h
    Source/PluginEditor.cpp
)

target_compile_definitions(BruceSwediensHands PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_MODAL_LOOPS_PERMITTED=0
    JUCE_VST3_CAN_REPLACE_VST2=0
)

target_compile_options(BruceSwediensHands PRIVATE
    $<$<CXX_COMPILER_ID:AppleClang,Clang,GNU>:-fno-math-errno -fno-trapping-math -ffp-contract=fast>
)

target_link_libraries(BruceSwediensHands
    PRIVATE
        BruceSwediensHandsData
        juce::juce_audio_utils
        juce::juce_audio_processors
        juce::juce_gui_basics
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags
)

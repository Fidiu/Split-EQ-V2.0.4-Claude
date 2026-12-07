cmake_minimum_required(VERSION 3.22)
project(FidiuSplitEQ VERSION 2.0.4 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

include(FetchContent)
FetchContent_Declare(
    JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG 8.0.6
    GIT_SHALLOW TRUE
)
FetchContent_MakeAvailable(JUCE)

juce_add_plugin(FidiuSplitEQ
    COMPANY_NAME "Fidiu Audio"
    COMPANY_WEBSITE "https://fidiuaudio.com"
    PLUGIN_MANUFACTURER_CODE Fidu
    PLUGIN_CODE Fseq
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE
    FORMATS VST3 Standalone
    PRODUCT_NAME "Fidiu Split EQ"
    BUNDLE_ID "com.fidiuaudio.fidiuspliteq"
    VST3_CATEGORIES "Fx" "EQ" "Dynamics"
)

juce_generate_juce_header(FidiuSplitEQ)

set(FIDIU_VERSION_STRING "2.0.4")

juce_add_binary_data(FidiuBinaryData
    SOURCES
        Resources/Fonts/InterRegular.ttf
        Resources/Fonts/InterSemiBold.ttf
        Resources/Fonts/InterBold.ttf
        Resources/Fonts/JetBrainsMonoSemiBold.ttf
)

target_sources(FidiuSplitEQ
    PRIVATE
        Source/PluginProcessor.cpp
        Source/PluginEditor.cpp
)

target_include_directories(FidiuSplitEQ
    PRIVATE
        Source
        Source/DSP
        Source/UI
)

target_compile_options(FidiuSplitEQ
    PRIVATE
        $<$<CXX_COMPILER_ID:MSVC>:/utf-8>
)

target_compile_definitions(FidiuSplitEQ
    PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0
        JUCE_DISPLAY_SPLASH_SCREEN=0
        JUCE_REPORT_APP_USAGE=0
        JUCE_DIRECT2D=0        # no effect in JUCE 8 (the macro does not exist): the real switch is forceSoftwareRenderer() in PluginEditor.cpp
        FIDIU_VERSION_STRING="V2.0.4"
        JUCE_USE_OPENGL=1
)

target_link_libraries(FidiuSplitEQ
    PRIVATE
        FidiuBinaryData
        juce::juce_audio_utils
        juce::juce_dsp
        juce::juce_opengl
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags
)

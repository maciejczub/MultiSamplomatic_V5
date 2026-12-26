cmake_minimum_required(VERSION 3.22)
project(MultiSamplomaticV4 VERSION 1.0.0)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
# Windows: no need for the Visual C++ Redistributable on the computer of the user.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

include(FetchContent)
FetchContent_Declare(JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG 8.0.6
    GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(JUCE)

juce_add_plugin(MultiSamplomaticV4
    COMPANY_NAME "Subject Audio"
    BUNDLE_ID "com.openaudiotools.multisamplomatic.v4alpha3"
    PLUGIN_MANUFACTURER_CODE OAtl
    PLUGIN_CODE Msv6
    FORMATS VST3
    PRODUCT_NAME "MultiSamplomatic Live"
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    COPY_PLUGIN_AFTER_BUILD FALSE)

juce_generate_juce_header(MultiSamplomaticV4)
target_sources(MultiSamplomaticV4 PRIVATE
    Source/PluginProcessor.cpp
    Source/PluginProcessor.h
    Source/ReaperPitchShift.cpp
    Source/ReaperPitchShift.h
    Source/ui/Adding.cpp
    Source/ui/Adding.h
    Source/ui/Controls.cpp
    Source/ui/Controls.h
    Source/ui/Drop.cpp
    Source/ui/Drop.h
    Source/ui/KeyMap.cpp
    Source/ui/KeyMap.h
    Source/ui/KitFiles.cpp
    Source/ui/KitFiles.h
    Source/ui/MainView.cpp
    Source/ui/MainView.h
    Source/ui/Live.cpp
    Source/ui/Live.h
    Source/ui/Mixer.cpp
    Source/ui/Mixer.h
    Source/ui/Names.cpp
    Source/ui/Names.h
    Source/ui/NoteMap.cpp
    Source/ui/NoteMap.h
    Source/ui/PitchMenu.cpp
    Source/ui/PitchMenu.h
    Source/ui/PluginWindow.cpp
    Source/ui/PluginWindow.h
    Source/ui/ReaperImport.cpp
    Source/ui/ReaperImport.h
    Source/ui/Settings.h
    Source/ui/SoundList.cpp
    Source/ui/SoundList.h
    Source/ui/SoundMenu.cpp
    Source/ui/SoundMenu.h
    Source/ui/SoundPanel.cpp
    Source/ui/SoundPanel.h
    Source/ui/SoundValue.cpp
    Source/ui/SoundValue.h
    Source/ui/Sounds.cpp
    Source/ui/Sounds.h
    Source/ui/Strip.cpp
    Source/ui/Strip.h
    Source/ui/Theme.cpp
    Source/ui/Theme.h
    Source/ui/Values.cpp
    Source/ui/Values.h
    Source/ui/Waveform.cpp
    Source/ui/Graphs.cpp
    Source/ui/Graphs.h
    Source/ui/ControllerButton.cpp
    Source/ui/ControllerButton.h
    Source/ui/Waveform.h)

juce_add_binary_data(MultiSamplomaticFonts
    HEADER_NAME UiFonts.h
    NAMESPACE UiFonts
    SOURCES Source/ui/fonts/Inter-Regular.ttf Source/ui/fonts/Inter-SemiBold.ttf)

target_compile_definitions(MultiSamplomaticV4 PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_USE_MP3AUDIOFORMAT=1)

target_link_libraries(MultiSamplomaticV4 PRIVATE
    MultiSamplomaticFonts
    juce::juce_audio_utils
    juce::juce_audio_formats
    juce::juce_dsp
    PUBLIC juce::juce_recommended_config_flags
           juce::juce_recommended_lto_flags
           juce::juce_recommended_warning_flags)

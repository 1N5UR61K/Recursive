include(FetchContent)
FetchContent_Declare(JUCE
  GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
  GIT_TAG 8.0.4
  GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(JUCE)

juce_add_plugin(Recursive
  COMPANY_NAME "Recursive"  # no brand name for now (shown as the vendor in DAWs)
  BUNDLE_ID com.sourcery-audio.grimoire
  PLUGIN_MANUFACTURER_CODE Srcy
  PLUGIN_CODE Grmr
  FORMATS VST3 AU Standalone
  PRODUCT_NAME "Recursive"
  ICON_BIG "${CMAKE_CURRENT_SOURCE_DIR}/resources/icon.png"      # the logo sigil, black
  ICON_SMALL "${CMAKE_CURRENT_SOURCE_DIR}/resources/icon_small.png"
  IS_SYNTH FALSE
  NEEDS_MIDI_INPUT TRUE
  NEEDS_MIDI_OUTPUT FALSE
  IS_MIDI_EFFECT FALSE
  EDITOR_WANTS_KEYBOARD_FOCUS FALSE
  COPY_PLUGIN_AFTER_BUILD FALSE
  VST3_CATEGORIES Fx
  AU_MAIN_TYPE kAudioUnitType_MusicEffect)

target_sources(Recursive PRIVATE
  PluginProcessor.cpp
  PluginEditor.cpp
  Visualizers.cpp
  SamplerPage.cpp
  ModPanel.cpp)

target_compile_definitions(Recursive PUBLIC
  JUCE_WEB_BROWSER=0
  JUCE_USE_CURL=0
  JUCE_VST3_CAN_REPLACE_VST2=0
  JUCE_USE_MP3AUDIOFORMAT=1
  JUCE_DISPLAY_SPLASH_SCREEN=0)

target_link_libraries(Recursive
  PRIVATE
    mmfx_core
    juce::juce_audio_utils
    juce::juce_dsp
  PUBLIC
    juce::juce_recommended_config_flags
    juce::juce_recommended_lto_flags)

option(MMFX_BUILD_PLUGIN_TEST "Headless test app for the plugin classes" OFF)
if (MMFX_BUILD_PLUGIN_TEST)
  add_subdirectory(${CMAKE_CURRENT_LIST_DIR}/../tools/plugin_test ${CMAKE_BINARY_DIR}/plugin_test)
endif()

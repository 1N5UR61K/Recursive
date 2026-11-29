include(FetchContent)
FetchContent_Declare(JUCE
  GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
  GIT_TAG 8.0.4
  GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(JUCE)

juce_add_plugin(StrataFX
  COMPANY_NAME "Strata Audio"
  BUNDLE_ID com.strata-audio.strata-fx
  PLUGIN_MANUFACTURER_CODE Strt
  PLUGIN_CODE StFx
  FORMATS VST3 AU Standalone
  PRODUCT_NAME "Strata FX"
  IS_SYNTH FALSE
  NEEDS_MIDI_INPUT TRUE
  NEEDS_MIDI_OUTPUT FALSE
  IS_MIDI_EFFECT FALSE
  EDITOR_WANTS_KEYBOARD_FOCUS FALSE
  COPY_PLUGIN_AFTER_BUILD FALSE
  VST3_CATEGORIES Fx
  AU_MAIN_TYPE kAudioUnitType_MusicEffect)

target_sources(StrataFX PRIVATE
  PluginProcessor.cpp
  PluginEditor.cpp
  Visualizers.cpp)

target_compile_definitions(StrataFX PUBLIC
  JUCE_WEB_BROWSER=0
  JUCE_USE_CURL=0
  JUCE_VST3_CAN_REPLACE_VST2=0
  JUCE_DISPLAY_SPLASH_SCREEN=0)

target_link_libraries(StrataFX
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

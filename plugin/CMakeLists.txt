include(FetchContent)
FetchContent_Declare(JUCE
  GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
  GIT_TAG 8.0.17-security  # same as Sourcerer; includes the ASIO SDK headers
  GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(JUCE)

# Two products from the same code (v1.0):
#  - "Recursive" (target Recursive): the instrument. The sampler, the five modules and modulation.
#    (Keeps the old plugin code, so sessions from v0.x still find it.)
#  - "Recursive FX" (target RecursiveCore): the effect. The five modules and modulation on the live input,
#    no sampler (built with RECURSIVE_CORE=1).
juce_add_plugin(Recursive
  COMPANY_NAME "Recursive"  # no brand name for now (shown as the vendor in DAWs)
  BUNDLE_ID com.sourcery-audio.grimoire
  PLUGIN_MANUFACTURER_CODE Srcy
  PLUGIN_CODE Grmr
  FORMATS VST3 AU Standalone
  PRODUCT_NAME "Recursive"
  ICON_BIG "${CMAKE_CURRENT_SOURCE_DIR}/resources/icon.png"      # the logo sigil, black
  ICON_SMALL "${CMAKE_CURRENT_SOURCE_DIR}/resources/icon_small.png"
  IS_SYNTH TRUE
  NEEDS_MIDI_INPUT TRUE
  NEEDS_MIDI_OUTPUT FALSE
  IS_MIDI_EFFECT FALSE
  EDITOR_WANTS_KEYBOARD_FOCUS FALSE
  COPY_PLUGIN_AFTER_BUILD FALSE
  VST3_CATEGORIES Instrument Sampler
  AU_MAIN_TYPE kAudioUnitType_MusicDevice)

juce_add_plugin(RecursiveCore
  COMPANY_NAME "Recursive"
  BUNDLE_ID com.sourcery-audio.recursivecore
  PLUGIN_MANUFACTURER_CODE Srcy
  PLUGIN_CODE Rcor
  FORMATS VST3 AU Standalone
  PRODUCT_NAME "Recursive FX"
  ICON_BIG "${CMAKE_CURRENT_SOURCE_DIR}/resources/icon.png"
  ICON_SMALL "${CMAKE_CURRENT_SOURCE_DIR}/resources/icon_small.png"
  IS_SYNTH FALSE
  NEEDS_MIDI_INPUT TRUE
  NEEDS_MIDI_OUTPUT FALSE
  IS_MIDI_EFFECT FALSE
  EDITOR_WANTS_KEYBOARD_FOCUS FALSE
  COPY_PLUGIN_AFTER_BUILD FALSE
  VST3_CATEGORIES Fx
  AU_MAIN_TYPE kAudioUnitType_MusicEffect)

# Images built into the plugin (the logo, drawn tinted in the header and the backdrop).
juce_add_binary_data(RecursiveAssets HEADER_NAME RecursiveAssets.h NAMESPACE RecursiveAssets
  SOURCES resources/logo_mask.png)
set_target_properties(RecursiveAssets PROPERTIES POSITION_INDEPENDENT_CODE ON)

foreach(product Recursive RecursiveCore)
  target_sources(${product} PRIVATE
    PluginProcessor.cpp
    PluginEditor.cpp
    Visualizers.cpp
    SamplerPage.cpp
    ModPanel.cpp
    KeyCommands.cpp
    KeyCommandsWindow.cpp)

  target_compile_definitions(${product} PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_USE_MP3AUDIOFORMAT=1
    JUCE_DISPLAY_SPLASH_SCREEN=0
    JUCE_ASIO=1)  # RULE: every standalone we make offers ASIO on Windows (ignored elsewhere)

  target_link_libraries(${product}
    PRIVATE
      mmfx_core
      RecursiveAssets
      juce::juce_audio_utils
      juce::juce_dsp
    PUBLIC
      juce::juce_recommended_config_flags
      juce::juce_recommended_lto_flags)
endforeach()
target_compile_definitions(Recursive PRIVATE RECURSIVE_CORE=0)
target_compile_definitions(RecursiveCore PRIVATE RECURSIVE_CORE=1)
option(MMFX_BUILD_PLUGIN_TEST "Headless test app for the plugin classes" OFF)
if (MMFX_BUILD_PLUGIN_TEST)
  add_subdirectory(${CMAKE_CURRENT_LIST_DIR}/../tools/plugin_test ${CMAKE_BINARY_DIR}/plugin_test)
endif()

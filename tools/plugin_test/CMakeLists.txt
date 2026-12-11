# Headless test apps: RecursiveTest (the instrument, with the sampler) and
# RecursiveCoreTest (the effect, built like "Recursive Core").
foreach(app RecursiveTest RecursiveCoreTest)
  juce_add_console_app(${app} PRODUCT_NAME "${app}")
  target_sources(${app} PRIVATE main.cpp ../../plugin/PluginProcessor.cpp ../../plugin/PluginEditor.cpp ../../plugin/Visualizers.cpp ../../plugin/SamplerPage.cpp ../../plugin/ModPanel.cpp ../../plugin/KeyCommands.cpp ../../plugin/KeyCommandsWindow.cpp)
  target_compile_definitions(${app} PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_STANDALONE_APPLICATION=1 JUCE_MODAL_LOOPS_PERMITTED=1 JUCE_USE_MP3AUDIOFORMAT=1)
  target_link_libraries(${app} PRIVATE mmfx_core RecursiveAssets juce::juce_audio_processors juce::juce_audio_formats juce::juce_gui_basics juce::juce_dsp juce::juce_recommended_config_flags)
endforeach()
target_compile_definitions(RecursiveTest PRIVATE RECURSIVE_CORE=0)
target_compile_definitions(RecursiveCoreTest PRIVATE RECURSIVE_CORE=1)
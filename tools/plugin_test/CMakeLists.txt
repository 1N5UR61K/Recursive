juce_add_console_app(GrimoireTest PRODUCT_NAME "GrimoireTest")
target_sources(GrimoireTest PRIVATE main.cpp ../../plugin/PluginProcessor.cpp ../../plugin/PluginEditor.cpp ../../plugin/Visualizers.cpp)
target_compile_definitions(GrimoireTest PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_STANDALONE_APPLICATION=1 JUCE_MODAL_LOOPS_PERMITTED=1 JUCE_USE_MP3AUDIOFORMAT=1)
target_link_libraries(GrimoireTest PRIVATE mmfx_core juce::juce_audio_processors juce::juce_audio_formats juce::juce_gui_basics juce::juce_dsp juce::juce_recommended_config_flags)

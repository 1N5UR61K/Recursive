juce_add_console_app(StrataTest PRODUCT_NAME "StrataTest")
target_sources(StrataTest PRIVATE main.cpp ../../plugin/PluginProcessor.cpp ../../plugin/PluginEditor.cpp ../../plugin/Visualizers.cpp)
target_compile_definitions(StrataTest PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_STANDALONE_APPLICATION=1 JUCE_MODAL_LOOPS_PERMITTED=1)
target_link_libraries(StrataTest PRIVATE mmfx_core juce::juce_audio_processors juce::juce_gui_basics juce::juce_dsp juce::juce_recommended_config_flags)

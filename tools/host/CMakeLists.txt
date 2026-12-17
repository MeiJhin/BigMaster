# bigmaster-host : hôte VST3 minimal pour comparer Big Master à d'autres plug-ins (outil local de mesure).
juce_add_console_app(bigmaster-host PRODUCT_NAME "bigmaster-host")
target_sources(bigmaster-host PRIVATE HostMain.cpp)
target_compile_definitions(bigmaster-host PRIVATE
    JUCE_PLUGINHOST_VST3=1 JUCE_PLUGINHOST_AU=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_STANDALONE_APPLICATION=1)
target_link_libraries(bigmaster-host PRIVATE
    juce::juce_audio_processors juce::juce_audio_formats
    juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)

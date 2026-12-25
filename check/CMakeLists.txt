# GhostBushCheck: a console program that runs the plugin layer (controls, saved state, recordings in a project,
# notes, bounces, the panel) without a host. It compiles the plugin's own source files, so what it checks is what Logic gets. Not part of
# the plugin; the build workflow runs it on every push.

juce_add_console_app(GhostBushCheck PRODUCT_NAME "GhostBushCheck")

target_sources(GhostBushCheck PRIVATE
    Check.cpp
    ../plugin/Source/Parameters.cpp
    ../plugin/Source/PluginProcessor.cpp
    ../plugin/Source/PluginEditor.cpp
    ../plugin/Source/Controls.cpp
)

target_include_directories(GhostBushCheck PRIVATE ../plugin/Source)

target_compile_definitions(GhostBushCheck PRIVATE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_ALSA=0
    JUCE_JACK=0
    JUCE_MODAL_LOOPS_PERMITTED=0
    GHOSTBUSH_GOLDEN_DIR="${CMAKE_CURRENT_SOURCE_DIR}/golden"
    GHOSTBUSH_TEST_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../engine/tests"
    JucePlugin_Name="Ghost Bush"
    JucePlugin_VersionString="${PROJECT_VERSION}"
)

target_link_libraries(GhostBushCheck
    PRIVATE
        ghostbush_engine
        GhostBushFonts
        juce::juce_audio_processors
        juce::juce_gui_basics
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags
)

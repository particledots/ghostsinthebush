# The Ghost Bush plugin wrapper: what Logic sees (AU / VST3), the controls and the panel.
# The sound itself lives in ../engine.
#
# The identifiers below were chosen once, for the first build (0.1.0), and must never change
# (Logic finds saved projects' plugins by them). Plugin code Gbsh is used by no other particledots plugin
# (compared with every code in the particledots repos on 2026-12-25); Pdot is the shared particledots manufacturer code.

juce_add_plugin(GhostBush
    COMPANY_NAME                "particledots"
    BUNDLE_ID                   com.particledots.ghostbush
    PLUGIN_MANUFACTURER_CODE    Pdot
    PLUGIN_CODE                 Gbsh
    FORMATS                     AU VST3
    PRODUCT_NAME                "Ghost Bush"
    PLUGIN_NAME                 "Ghost Bush"
    DESCRIPTION                 "Four lo-fi samplers in a circle (inspired by the Djupviks Elektronik DE-8, not affiliated)"
    IS_SYNTH                    FALSE
    NEEDS_MIDI_INPUT            TRUE
    NEEDS_MIDI_OUTPUT           FALSE
    IS_MIDI_EFFECT              FALSE
    COPY_PLUGIN_AFTER_BUILD     FALSE
    VST3_CATEGORIES             Fx Sampler
    # A MIDI-controlled effect: Logic lists it in Audio FX slots (Audio Units > particledots) and in the instrument slot
    # (AU MIDI-controlled Effects > particledots), as KIOKUITO.
    AU_MAIN_TYPE                kAudioUnitType_MusicEffect
)

target_sources(GhostBush PRIVATE
    Source/Parameters.h
    Source/Parameters.cpp
    Source/PluginProcessor.h
    Source/PluginProcessor.cpp
    Source/PluginEditor.h
    Source/PluginEditor.cpp
    Source/Controls.h
    Source/Controls.cpp
    Source/Style.h
)

target_compile_definitions(GhostBush PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
)

target_link_libraries(GhostBush
    PRIVATE
        ghostbush_engine
        GhostBushFonts
        juce::juce_audio_processors
        juce::juce_gui_basics
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags
)

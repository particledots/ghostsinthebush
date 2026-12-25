// The plugin wrapper. It talks to Logic, passes the control values, the notes and the sound to the engine, and keeps the
// recordings inside the project. It contains no sound-making code.

#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <ghostbush/Engine.h>
#include <ghostbush/Presets.h>
#include "Parameters.h"

#include <array>

class GhostBushAudioProcessor : public juce::AudioProcessor,
                                private juce::AudioProcessorValueTreeState::Listener,
                                private juce::Timer
{
public:
    GhostBushAudioProcessor();
    ~GhostBushAudioProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    void setNonRealtime (bool offline) noexcept override;     // an offline bounce leaves the recordings as they were
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override  { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return "Init"; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState& getValueTreeState() { return apvts; }
    ghostbush::Params readParams() const;
    ghostbush::Engine& getEngine() { return engine; }

    // The PRESET menu. Not a control for Logic, and not Logic's own presets: only the panel sets one. The entry chosen last is
    // saved with the project; -1 = none yet.
    void applyPreset (int);
    int  shownPreset() const { return presetShown.load(); }
    bool noteSeen() const { return seenNote.load(); }         // Logic has sent a note since the plugin was opened
    void tickNow() { timerCallback(); }                       // for the check program: what happens 20 times a second

    // The panel's zoom (saved with the project). Index into kZooms.
    static constexpr int kNumZooms = 5;
    static constexpr float kZooms[kNumZooms] = { 0.75f, 1.0f, 1.25f, 1.5f, 2.0f };
    static constexpr int kDefaultZoom = 1;
    int getZoom() const { return zoom.load(); }
    void setZoom (int z) { zoom = juce::jlimit (0, kNumZooms - 1, z); }

    static bool isMomentary (const juce::String& id);         // REC, PLAY, HOLD, UNDO: never saved as pressed

private:
    void parameterChanged (const juce::String& id, float value) override;
    void timerCallback() override;

    juce::AudioProcessorValueTreeState apvts;
    ghostbush::Engine engine;
    std::array<std::array<std::atomic<float>*, GbParams::kSamplerControls>, ghostbush::kSamplers> value {};
    std::atomic<float> *wear {}, *goRound {}, *length {}, *recStart {}, *copyPlays {}, *trackMode {}, *clicks {}, *spread {}, *input {},
                       *snap {}, *scale {}, *key {}, *mix {}, *output {}, *keysPlay {}, *keysMode {}, *root {};
    std::atomic<int> zoom { kDefaultZoom }, presetShown { -1 };

    // The notes of a block, on their exact samples
    std::array<ghostbush::NoteEvent, 1024> notes {};
    std::atomic<bool> seenNote { false };
    int collectNotes (const juce::MidiBuffer&);

    // The side chain stands in for the track while the track has been silent for 2 seconds, or since Logic started: on a
    // Software Instrument track Logic can deliver the audio only there. (As in KIOKUITO; new: at once when Logic starts, so
    // that a recording that begins with the song has its beginning.)
    std::vector<float> inL, inR;
    long quietFor = 1L << 40;
    float sideMix = 0.0f;
    bool wasPlaying = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GhostBushAudioProcessor)
};

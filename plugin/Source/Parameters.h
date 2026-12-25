// The controls Logic sees: 54, fixed for good from version 0.1.0 (ids, order, ranges, menus). New ones only at the end.
//
// Every sampler has the same 9; their ids end in the sampler's number, 1 to 4. After them come 18 for all.

#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

namespace GbParams
{
    enum SamplerControl { sRec, sPlay, sHold, sLoop, sIn, sPitch, sFilter, sMod, sLevel, kSamplerControls };
    inline constexpr const char* const samplerIds[kSamplerControls] = { "rec", "play", "hold", "loop", "in", "pitch", "filter", "mod", "level" };
    inline constexpr int kSharedControls = 18, kNumControls = 4 * kSamplerControls + kSharedControls;

    // The id of a sampler's control: samplerId (0, sPitch) = "pitch1".
    inline juce::String samplerId (int sampler, SamplerControl c) { return juce::String (samplerIds[c]) + juce::String (sampler + 1); }

    inline constexpr const char* wear = "wear";
    inline constexpr const char* goRound = "goRound";
    inline constexpr const char* length = "length";
    inline constexpr const char* recStart = "recStart";
    inline constexpr const char* copyPlays = "copyPlays";
    inline constexpr const char* trackMode = "trackMode";
    inline constexpr const char* undo = "undo";
    inline constexpr const char* clicks = "clicks";
    inline constexpr const char* spread = "spread";
    inline constexpr const char* input = "input";
    inline constexpr const char* snap = "snap";
    inline constexpr const char* scale = "scale";
    inline constexpr const char* key = "key";
    inline constexpr const char* mix = "mix";
    inline constexpr const char* output = "output";
    inline constexpr const char* keysPlay = "keysPlay";
    inline constexpr const char* keysMode = "keysMode";
    inline constexpr const char* root = "root";

    juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

    // Read-outs, shared by Logic and the panel.
    juce::String percentText (float v);
    juce::String pitchText (float semitones);
    juce::String filterText (float v);
    juce::String modText (float v);
    juce::String levelText (float knob);
    juce::String inputText (float knob);
    juce::String mixText (float v);
    juce::String noteName (int note);          // 60 = C3, as in Logic
}

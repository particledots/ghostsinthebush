#include "Parameters.h"
#include <ghostbush/Curves.h>
#include <ghostbush/Params.h>
#include <ghostbush/Scales.h>

namespace GbParams
{

juce::String percentText (float v) { return juce::String (juce::roundToInt (v * 100.0f)) + "%"; }
juce::String modText (float v)     { return v < 0.005f ? juce::String ("off") : percentText (v); }

juce::String pitchText (float s)
{
    const auto t = juce::String (std::fabs (s), 1);
    return t == "0.0" ? t : (s > 0.0f ? "+" : "-") + t;
}

juce::String filterText (float v)
{
    if (std::fabs (v) < (float) ghostbush::kFilterOpen) return "open";
    const double hz = v < 0.0f ? ghostbush::lowPassHz (v) : ghostbush::highPassHz (v);
    return (v < 0.0f ? "LP " : "HP ") + (hz >= 999.5 ? juce::String (hz / 1000.0, 1) + " k" : juce::String (juce::roundToInt (hz)));
}

static juce::String decibels (float gain) { return gain < 0.0003f ? juce::String ("silent") : juce::String (20.0f * std::log10 (gain) + 0.0f, 1).replace ("-0.0", "0.0") + " dB"; }
juce::String levelText (float knob) { return decibels (ghostbush::levelGain (knob)); }
juce::String inputText (float knob) { return decibels (ghostbush::inputGain (knob)); }

juce::String mixText (float v)
{
    if (std::fabs (v) < 0.005f) return "both";
    if (v < -0.995f) return "track only";
    if (v > 0.995f)  return "samplers only";
    return (v < 0.0f ? "track " : "samplers ") + percentText (std::fabs (v));
}

juce::String noteName (int note) { return juce::MidiMessage::getMidiNoteName (note, true, true, 3); }

namespace
{
    using Layout = juce::AudioProcessorValueTreeState::ParameterLayout;

    void addFloat (Layout& l, const juce::String& id, const juce::String& name, float lo, float hi, float def, juce::String (*text) (float))
    {
        l.add (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { id, 1 }, name, juce::NormalisableRange<float> (lo, hi, 0.0f), def,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction ([text] (float v, int) { return text (v); })));
    }
    void addChoice (Layout& l, const juce::String& id, const juce::String& name, const juce::StringArray& items, int def)
    {
        l.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { id, 1 }, name, items, def));
    }
    void addBool (Layout& l, const juce::String& id, const juce::String& name, bool def)
    {
        l.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { id, 1 }, name, def));
    }
    juce::String rootText (int n, int) { return noteName (n); }
}

juce::AudioProcessorValueTreeState::ParameterLayout createLayout()
{
    Layout l;
    const ghostbush::Params P;                // the engine's defaults are the first-load settings
    for (int s = 0; s < ghostbush::kSamplers; ++s)
    {
        const auto& d = P.s[s];
        const juce::String n = juce::String (s + 1) + " ";
        auto id = [s] (SamplerControl c) { return samplerId (s, c); };
        addBool   (l, id (sRec), n + "Record", false);
        addBool   (l, id (sPlay), n + "Play", false);
        addBool   (l, id (sHold), n + "Hold play", false);
        addBool   (l, id (sLoop), n + "Loop", d.loop);
        addChoice (l, id (sIn), n + "Input from", { "Track", "Circle", "Both" }, d.in);
        addFloat  (l, id (sPitch), n + "Pitch", -12.0f, 12.0f, d.pitch, pitchText);
        addFloat  (l, id (sFilter), n + "Filter", -1.0f, 1.0f, d.filter, filterText);
        addFloat  (l, id (sMod), n + "Mod", 0.0f, 1.0f, d.mod, modText);
        addFloat  (l, id (sLevel), n + "Level", 0.0f, 1.0f, d.level, levelText);
    }
    juce::StringArray scales { "Off" };
    for (const auto& s : ghostbush::scales::kScales) scales.add (s.name);
    addFloat  (l, wear, "Wear", 0.0f, 1.0f, P.wear, percentText);
    addBool   (l, goRound, "Go round", P.goRound);
    addChoice (l, length, "Length", { "Until full", "1 beat", "2 beats", "1 bar", "2 bars", "4 bars" }, P.length);
    addChoice (l, recStart, "Recording starts", { "At once", "Next beat", "Next bar" }, P.recStart);
    addChoice (l, copyPlays, "Each copy plays", { "Once", "2 times", "4 times", "8 times" }, P.copyPlays);
    addChoice (l, trackMode, "Track meanwhile", { "Steps aside", "Keeps playing" }, P.trackMode);
    addBool   (l, undo, "Undo", false);
    addFloat  (l, clicks, "Clicks", 0.0f, 1.0f, P.clicks, percentText);
    addFloat  (l, spread, "Spread", 0.0f, 1.0f, P.spread, percentText);
    addFloat  (l, input, "Input", 0.0f, 1.0f, P.input, inputText);
    addChoice (l, snap, "Pitch snap", { "Off", "Semitones", "Steps" }, P.snap);
    addChoice (l, scale, "Scale", scales, P.scale);
    addChoice (l, key, "Key", { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" }, P.key);
    addFloat  (l, mix, "Mix", -1.0f, 1.0f, P.mix, mixText);
    addFloat  (l, output, "Output", 0.0f, 1.0f, P.output, levelText);
    addChoice (l, keysPlay, "Keys play", { "Off", "1", "2", "3", "4", "All", "In turn" }, P.keysPlay);
    addChoice (l, keysMode, "Keys mode", { "Held", "Full" }, P.keysMode);
    l.add (std::make_unique<juce::AudioParameterInt> (juce::ParameterID { root, 1 }, "Root note", 24, 96, P.root,
                                                      juce::AudioParameterIntAttributes().withStringFromValueFunction (rootText)));
    return l;
}

} // namespace GbParams

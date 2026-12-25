#include "PluginEditor.h"
#include <ghostbush/Curves.h>
#include <ghostbush/Pitch.h>

using namespace GbStyle;
using namespace GbParams;
using Kind = GbSegments::Kind;
using J = juce::Justification;
using View = ghostbush::SamplerView;
using Round = ghostbush::RoundView;

namespace
{
    // The approved draft's numbers (panel units), shared by the controls and the artwork.
    constexpr float kX[4] = { 16.0f, 272.0f, 528.0f, 784.0f }, kW = 240.0f, kTop = 62.0f, kH = 306.0f;
    constexpr float kWaveY = 80.0f, kStateY = 157.0f, kButtonY = 184.0f, kInY = 230.0f, kKnobY = 304.0f, kKnobStep = 58.0f, kLineY = 240.5f;
    constexpr float kY2 = 406.0f, kH2 = 178.0f, kY3 = 600.0f, kH3 = 48.0f;
    float knobX (int sampler, int knob) { return kX[sampler] + 33.0f + kKnobStep * (float) knob; }

    juce::Font words10()  { return font (10.0f); }
    juce::Font message()  { return font (11.5f); }

    // The 28 scales in words that fit the menu
    const juce::StringArray& scaleWords()
    {
        static const juce::StringArray s { "SCALE OFF", "MAJOR", "DORIAN", "PHRYGIAN", "LYDIAN", "MIXOLYDIAN", "NATURAL MINOR", "LOCRIAN", "HARM. MINOR", "MELODIC MINOR",
                                           "HARM. MAJOR", "HUNGARIAN MIN", "PHRYG. DOM.", "DOUBLE HARM.", "NEAPOL. MINOR", "NEAPOL. MAJOR", "ENIGMATIC", "MAJOR PENTA", "MINOR PENTA",
                                           "BLUES", "HIRAJOSHI", "IN SEN", "KUMOI", "IWATO", "WHOLE TONE", "OCTATONIC W-H", "OCTATONIC H-W", "PROMETHEUS", "CHROMATIC" };
        return s;
    }

    void frame (juce::Graphics& g, float x, float y, float w, float h, const char* title)
    {
        const float r = 9.0f, from = x + 12.0f, to = from + widthOf (title, capsFont()) + 10.0f, quarter = juce::MathConstants<float>::halfPi;
        juce::Path p;
        p.startNewSubPath (to, y);
        p.lineTo (x + w - r, y);           p.addCentredArc (x + w - r, y + r, r, r, 0.0f, 0.0f, quarter);
        p.lineTo (x + w, y + h - r);       p.addCentredArc (x + w - r, y + h - r, r, r, 0.0f, quarter, 2.0f * quarter);
        p.lineTo (x + r, y + h);           p.addCentredArc (x + r, y + h - r, r, r, 0.0f, 2.0f * quarter, 3.0f * quarter);
        p.lineTo (x, y + r);               p.addCentredArc (x + r, y + r, r, r, 0.0f, 3.0f * quarter, 4.0f * quarter);
        p.lineTo (from, y);
        g.setColour (gold());
        g.strokePath (p, juce::PathStrokeType (1.0f));
        textIn (g, title, capsFont(), x + 18.0f, y + 4.0f, goldText(), J::centredLeft);
    }
    void node (juce::Graphics& g, float x, float y)
    {
        g.setColour (panel());
        g.fillEllipse (x - 2.6f, y - 2.6f, 5.2f, 5.2f);
        g.setColour (gold());
        g.drawEllipse (x - 2.6f, y - 2.6f, 5.2f, 5.2f, 0.9f);
    }
    void arrow (juce::Graphics& g, float x, float y, float dx, float dy, float a)
    {
        const float k = 4.5f, px = -dy, py = dx;
        juce::Path p;
        p.startNewSubPath (x - dx * k * 1.3f + px * k * 0.75f, y - dy * k * 1.3f + py * k * 0.75f);
        p.lineTo (x, y);
        p.lineTo (x - dx * k * 1.3f - px * k * 0.75f, y - dy * k * 1.3f - py * k * 0.75f);
        g.setColour (gold().withMultipliedAlpha (a));
        g.strokePath (p, juce::PathStrokeType (1.1f));
    }

    // The words, shortened with "..." if they do not fit.
    juce::String fitted (const juce::String& s, const juce::Font& f, float width)
    {
        if (widthOf (s, f) <= width) return s;
        juce::String t = s;
        while (t.isNotEmpty() && widthOf (t.trimEnd() + "...", f) > width) t = t.dropLastCharacters (1);
        return t.trimEnd() + "...";
    }
}

// ================================================================================================ the picture of a recording

GbWave::GbWave (GhostBushAudioProcessor& p, int s) : proc (p), sampler (s) { setInterceptsMouseClicks (false, false); }

void GbWave::tick()
{
    const auto& v = proc.getEngine().view (sampler);
    const auto* bank = v.bank.load();
    bool changed = false;
    if (const int now = v.state.load(); now != state) { state = now; changed = true; }
    const float at = state == View::Playing || state == View::Recording ? v.place.load() : 0.0f;
    if (std::fabs (at - place) > 0.0005f) { place = at; changed = true; }
    any = false;
    for (size_t i = 0; i < bars.size(); ++i)
    {
        const float b = bank != nullptr ? bank->bars[i].load (std::memory_order_relaxed) : 0.0f;
        if (std::fabs (b - bars[i]) > 0.003f || (b == 0.0f) != (bars[i] == 0.0f)) { bars[i] = b; changed = true; }
        any = any || b > 0.0f;
    }
    if (changed) repaint();
}

void GbWave::paint (juce::Graphics& g)
{
    g.setColour (faint());
    g.drawRoundedRectangle (0.35f, 0.35f, kW - 0.7f, kH - 0.7f, 4.0f, 0.7f);
    const float middle = kH * 0.5f, wide = kW - 8.0f, step = wide / (float) ghostbush::kBars;
    if (state == View::Empty)
    {
        g.fillRect (4.0f, middle - 0.4f, wide, 0.8f);
        return;
    }
    g.setColour (state == View::Playing ? text().withAlpha (0.55f) : wave());
    for (int i = 0; i < ghostbush::kBars; ++i)
    {
        if (state == View::Recording && (float) i / (float) ghostbush::kBars > place) break;
        const float h = juce::jmax (0.8f, juce::jmin (1.0f, bars[(size_t) i] / 0.75f) * (kH * 0.5f - 6.0f));
        g.fillRect (4.0f + (float) i * step, middle - h, step * 0.62f, 2.0f * h);
    }
    if (state != View::Playing && state != View::Recording) return;
    g.setColour (lamp());
    g.fillRect (4.0f + wide * place - 0.8f, 3.0f, 1.6f, kH - 6.0f);
}

// ================================================================================================ panel

GhostBushPanel::GhostBushPanel (GhostBushAudioProcessor& p) : proc (p)
{
    setLookAndFeel (&lnf);

    // The fixed artwork, drawn once into a stored picture
    backdrop.setBounds (0, 0, panelW, panelH);
    backdrop.setInterceptsMouseClicks (false, false);
    backdrop.setBufferedToImage (true);
    addAndMakeVisible (backdrop);

    // Header: Preset and Zoom
    presetMenu.setName ("Preset");
    presetMenu.setTextWhenNothingSelected ("PRESET");
    for (int i = 0; i < ghostbush::presets::kCount; ++i)
        presetMenu.addItem (i == 4 ? juce::String ("ANSWERING M.") : juce::String (ghostbush::presets::name (i)).toUpperCase(), i + 1);
    presetMenu.setBounds (812, 14, 100, 21);
    presetMenu.onChange = [this] { if (const int i = presetMenu.getSelectedId() - 1; i >= 0) proc.applyPreset (i); };
    addAndMakeVisible (presetMenu);
    for (int i = 0; i < GhostBushAudioProcessor::kNumZooms; ++i)
        zoomMenu.addItem ("ZOOM " + juce::String (juce::roundToInt (GhostBushAudioProcessor::kZooms[i] * 100.0f)) + "%", i + 1);
    zoomMenu.setSelectedId (proc.getZoom() + 1, juce::dontSendNotification);
    zoomMenu.setBounds (922, 14, 100, 21);
    zoomMenu.setName ("Zoom");
    zoomMenu.onChange = [this]
    {
        const int z = zoomMenu.getSelectedId() - 1;
        if (z >= 0 && onZoomChosen) onZoomChosen (z);
    };
    addAndMakeVisible (zoomMenu);

    for (int s = 0; s < ghostbush::kSamplers; ++s) buildSampler (s);

    auto own = [this] (const char* id) { return [this, id] { return raw (id); }; };
    // THE CIRCLE
    knob (wear, 82, kY2 + 72, 44, false, [v = own (wear)] { return percentText (v()); }, 60);
    button (goRound, 196, kY2 + 66, true, 1.75f);
    menu (length, { 398, kY2 + 20, 100, 21 });
    menu (recStart, { 398, kY2 + 48, 100, 21 });
    menu (copyPlays, { 398, kY2 + 76, 100, 21 });
    menu (trackMode, { 398, kY2 + 104, 100, 21 }, { "STEPS ASIDE", "PLAYS ON" });
    push (GbParams::undo, "UNDO", { 398, kY2 + 140, 100, 21 }, [this]
    {
        auto& u = param (GbParams::undo);
        u.beginChangeGesture();
        u.setValueNotifyingHost (1.0f);
        u.setValueNotifyingHost (0.0f);
        u.endChangeGesture();
    });
    // CHIPS
    knob (clicks, 576, kY2 + 48, 26, false, [v = own (clicks)] { return percentText (v()); }, 66);
    knob (spread, 648, kY2 + 48, 26, false, [v = own (spread)] { return percentText (v()); }, 66);
    knob (input, 720, kY2 + 48, 26, true, [v = own (input)] { return inputText (v()); }, 66);
    segs (snap, { "OFF", "SEMI", "STEPS" }, { 582, kY2 + 112, 170, 21 }, Kind::Pill);
    menu (scale, { 544, kY2 + 143, 132, 21 }, scaleWords());
    juce::StringArray keys;
    for (const char* k : { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" }) keys.add (juce::String ("KEY ") + k);
    menu (key, { 684, kY2 + 143, 68, 21 }, keys);
    // MIX
    knob (mix, 854, kY2 + 60, 30, true, [v = own (mix)] { return mixText (v()); }, 98);
    knob (output, 954, kY2 + 60, 30, false, [v = own (output)] { return levelText (v()); }, 90);
    // KEYS
    menu (keysPlay, { 624, kY3 + 15, 104, 21 }, { "OFF", "SAMPLER 1", "SAMPLER 2", "SAMPLER 3", "SAMPLER 4", "ALL FOUR", "IN TURN" });
    segs (keysMode, { "HELD", "FULL" }, { 746, kY3 + 15, 132, 21 }, Kind::Pill);
    // Root note is a number to Logic; here it is chosen from a list
    push (GbParams::root, "C3", { 968, kY3 + 15, 42, 21 }, [this]
    {
        auto notes = rootMenu();
        notes.setLookAndFeel (&lnf);
        notes.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (findControl (GbParams::root)),
                             [safe = juce::Component::SafePointer<GhostBushPanel> (this)] (int n) { if (safe != nullptr && n > 0) safe->chooseRoot (n); });
    });
    lives.push_back ({ "message", { 28, kY3 + 14, 474, 24 }, [this] { return messageWords(); },
                       [] (juce::Graphics& g, const juce::String& s) { if (s.isNotEmpty()) textIn (g, fitted (s, message(), 466.0f), message(), 34, kY3 + 29, text(), J::centredLeft); }, {} });

    // The flow lines: the circle, and the two pairs that bend each other
    auto flow = [this] (const juce::String& id, juce::Rectangle<float> area) { lives.push_back ({ id, area, [this] { return flowState(); }, [] (juce::Graphics& g, const juce::String& s) { paintFlow (g, s); }, {} }); };
    flow ("flow", { 120, kLineY - 8, 800, kTop + kH + 22 - (kLineY - 8) });
    timerCallback();
    startTimerHz (30);
}

GhostBushPanel::~GhostBushPanel()
{
    stopTimer();
    owned.clear();
    setLookAndFeel (nullptr);
}

void GhostBushPanel::buildSampler (int s)
{
    const float x = kX[s];
    auto id = [s] (SamplerControl c) { return samplerId (s, c); };
    const juce::String n (s + 1);
    {
        auto w = std::make_unique<GbWave> (proc, s);
        waves[(size_t) s] = w.get();
        keep ("wave" + n, std::move (w), { x + 16, kWaveY, GbWave::kW, GbWave::kH });
    }
    button (id (sRec), x + 38, kButtonY, false);
    button (id (sPlay), x + 88, kButtonY, false);
    button (id (sHold), x + 138, kButtonY, false);
    segs (id (sLoop), { "LOOP" }, { x + 174, kButtonY - 11, 62, 22 }, Kind::Option);
    segs (id (sIn), { "TRACK", "CIRCLE", "BOTH" }, { x + 36, kInY, kW - 52, 21 }, Kind::Pill);
    auto own = [this, id] (SamplerControl c) { return raw (id (c)); };
    knob (id (sPitch), knobX (s, 0), kKnobY, 22, true, [this, s] { return pitchText (heardPitch (s)); }, 56);
    knob (id (sFilter), knobX (s, 1), kKnobY, 22, true, [own] { return filterText (own (sFilter)); }, 56);
    knob (id (sMod), knobX (s, 2), kKnobY, 22, false, [own] { return modText (own (sMod)); }, 56);
    knob (id (sLevel), knobX (s, 3), kKnobY, 22, false, [own] { return levelText (own (sLevel)); }, 56);

    lives.push_back ({ "state" + n, { x + 12, kStateY - 12, 216, 17 }, [this, s] { return stateWords (s) + "|" + rightWords (s); },
                       [x] (juce::Graphics& g, const juce::String& t)
                       {
                           const auto what = t.upToFirstOccurrenceOf ("|", false, false), right = t.fromFirstOccurrenceOf ("|", false, false);
                           const bool on = what == "PLAYING" || what == "RECORDING";
                           drawLamp (g, x + 21, kStateY - 3.6f, on);
                           textIn (g, what, font (10.0f, false, 1.0f), x + 31, kStateY, on ? text() : muted(), J::centredLeft);
                           textIn (g, right, words10(), x + 224, kStateY, muted(), J::centredRight);
                       }, {} });
}

// ------------------------------------------------------------------------------------------------ making controls

juce::RangedAudioParameter& GhostBushPanel::param (const juce::String& id) const
{
    auto* p = dynamic_cast<juce::RangedAudioParameter*> (proc.getValueTreeState().getParameter (id));
    jassert (p != nullptr);
    return *p;
}

float GhostBushPanel::raw (const juce::String& id) const { return proc.getValueTreeState().getRawParameterValue (id)->load(); }

// PITCH as the chip runs: with SNAP or SCALE on, where the shift lands.
float GhostBushPanel::heardPitch (int s) const
{
    const float knobAt = raw (samplerId (s, sPitch));
    const int how = juce::roundToInt (raw (snap)), which = juce::roundToInt (raw (scale));
    const auto& v = proc.getEngine().view (s);
    const int state = v.state.load();
    if ((how == 0 && which == 0) || state == View::Empty || state == View::Recording) return knobAt;
    const float made = v.recPitch.load();
    return made + ghostbush::pitch::quantize (knobAt - made, how, which, juce::roundToInt (raw (key)), juce::roundToInt (raw (GbParams::root)));
}

// Every note from C0 to C6, an octave in each column
juce::PopupMenu GhostBushPanel::rootMenu() const
{
    juce::PopupMenu m;
    const int now = juce::roundToInt (raw (GbParams::root));
    for (int n = 24; n <= 96; ++n)
    {
        if (n % 12 == 0 && n > 24) m.addColumnBreak();
        m.addItem (n, noteName (n), true, n == now);
    }
    return m;
}

void GhostBushPanel::chooseRoot (int note)
{
    auto& p = param (GbParams::root);
    p.beginChangeGesture();
    p.setValueNotifyingHost (p.convertTo0to1 ((float) note));
    p.endChangeGesture();
}

// The menu shows the preset chosen last. While it is open nothing is chosen in it, so the same one can be chosen again.
void GhostBushPanel::updateMenus()
{
    const int shown = proc.shownPreset() + 1;
    if (! presetMenu.isPopupActive() && presetMenu.getSelectedId() != shown) presetMenu.setSelectedId (shown, juce::dontSendNotification);
    if (auto* b = dynamic_cast<GbPush*> (findControl (GbParams::root))) b->setWords (noteName (juce::roundToInt (raw (GbParams::root))));
    if (auto* k = findControl (key)) setDim (*k, juce::roundToInt (raw (scale)) == 0);
}

void GhostBushPanel::keep (const juce::String& name, std::unique_ptr<juce::Component> c, juce::Rectangle<float> r)
{
    c->setName (name);
    c->setBounds (r.toNearestInt());
    addAndMakeVisible (*c);
    byId.push_back ({ name, c.get() });
    owned.push_back (std::move (c));
}

void GhostBushPanel::knob (const juce::String& id, float cx, float cy, float ring, bool middleDot, std::function<juce::String()> words, float width)
{
    const float r = ring + 2.0f, y = cy + ring + 26.0f;
    keep (id, std::make_unique<GbKnob> (proc.getValueTreeState(), id, middleDot), { cx - r, cy - r, 2.0f * r, 2.0f * r });
    lives.push_back ({ id, { cx - 0.5f * width, y - 10.0f, width, 14.0f }, std::move (words),
                       [cx, y] (juce::Graphics& g, const juce::String& s) { textIn (g, s, words10(), cx, y, muted(), J::centred); }, {} });
}

void GhostBushPanel::segs (const juce::String& id, juce::StringArray labels, juce::Rectangle<float> r, Kind kind)
{
    keep (id, std::make_unique<GbSegments> (param (id), std::move (labels), kind), r);
}

void GhostBushPanel::menu (const juce::String& id, juce::Rectangle<float> r, const juce::StringArray& shorter)
{
    keep (id, std::make_unique<GbMenu> (proc.getValueTreeState(), id, shorter), r);
}

GbButton& GhostBushPanel::button (const juce::String& id, float cx, float cy, bool latching, float size)
{
    auto b = std::make_unique<GbButton> (param (id), latching, size);
    auto& made = *b;
    const float r = std::ceil (15.0f * size + 1.0f);
    keep (id, std::move (b), { cx - r, cy - r, 2.0f * r, 2.0f * r });
    return made;
}

void GhostBushPanel::push (const juce::String& name, const juce::String& label, juce::Rectangle<float> r, std::function<void()> f)
{
    auto b = std::make_unique<GbPush> (label);
    b->onClick = std::move (f);
    keep (name, std::move (b), r);
}

void GhostBushPanel::attachPopups (juce::Component* parent)
{
    for (auto& c : owned)
        if (auto* s = dynamic_cast<juce::Slider*> (c.get())) s->setPopupDisplayEnabled (true, true, parent);
}

juce::Component* GhostBushPanel::findControl (const juce::String& id) const
{
    for (const auto& [name, c] : byId) if (name == id) return c;
    return nullptr;
}

juce::String GhostBushPanel::shownText (const juce::String& id) const
{
    for (const auto& l : lives) if (l.id == id) return l.shown;
    return {};
}

// ------------------------------------------------------------------------------------------------ words

juce::String GhostBushPanel::stateWords (int s) const
{
    const auto& v = proc.getEngine().view (s);
    const int state = v.state.load();
    if (state == View::Recording) return "RECORDING";
    if (v.pending.load())
    {
        if (! proc.getEngine().audioRunning()) return "WAITS FOR PLAY";
        return juce::roundToInt (raw (recStart)) == ghostbush::NextBeat ? "NEXT BEAT" : "NEXT BAR";
    }
    return state == View::Playing ? "PLAYING" : state == View::Waiting ? "WAITING" : "EMPTY";
}

juce::String GhostBushPanel::rightWords (int s) const
{
    const auto& v = proc.getEngine().view (s);
    const int state = v.state.load();
    if (state == View::Empty) return "room " + juce::String (ghostbush::roomSeconds (raw (samplerId (s, sPitch))), 1) + " s";
    if (state != View::Recording && (v.round.load() || v.copy.load() > 0)) return "trip " + juce::String (v.copy.load() / ghostbush::kSamplers + 1);
    return juce::String (v.seconds.load(), 2) + " s";
}

juce::String GhostBushPanel::messageWords() const
{
    const auto& engine = proc.getEngine();
    const auto& round = engine.roundView();
    const bool runs = engine.audioRunning();
    const int state = round.state.load(), plays = round.plays.load() + 1, records = round.records.load() + 1;
    const bool beat = juce::roundToInt (raw (recStart)) == ghostbush::NextBeat;
    if (state == Round::WaitsForLogic || (state != Round::Off && ! runs)) return "GO ROUND is on: press Play in Logic.";
    if (state == Round::WaitsForLine) return beat ? "GO ROUND begins on the next beat." : "GO ROUND begins on the next bar.";
    if (state == Round::FirstRecording) return "Going round: 1 is recording the track.";
    if (state == Round::Going) return records > 0 ? "Going round: " + juce::String (records) + " is recording what " + juce::String (plays) + " plays."
                                                  : "Going round: " + juce::String (plays) + " is playing its copy again.";
    bool empty = true;
    for (int s = 0; s < ghostbush::kSamplers; ++s)
    {
        const auto& v = engine.view (s);
        const juce::String me (s + 1), from (s == 0 ? 4 : s);
        if (v.pending.load() && v.state.load() != View::Recording)
            return ! runs ? "REC " + me + " is waiting: press Play in Logic." : "REC " + me + (beat ? " begins on the next beat. Press it again to call it off." : " begins on the next bar. Press it again to call it off.");
        if (v.state.load() == View::Recording)
        {
            if (v.silent.load()) return me + " records what " + from + " plays, but " + from + " is not playing.";
            const int in = juce::roundToInt (raw (samplerId (s, sIn)));
            return me + " is recording " + (in == ghostbush::FromTrack ? juce::String ("the track") : in == ghostbush::FromCircle ? "what " + from + " plays" : "the track and what " + from + " plays") + ". REC again ends it.";
        }
        if (v.state.load() != View::Empty) empty = false;
    }
    // Waiting for notes that can not come: Logic sends none to an Audio FX slot
    if (juce::roundToInt (raw (keysPlay)) != ghostbush::KeysOff && ! proc.noteSeen()) return "No notes yet. Logic sends them only to an instrument slot.";
    return empty ? "Play something in Logic and press GO ROUND." : juce::String();
}

// Only connections that are true are lit.
juce::String GhostBushPanel::flowState() const
{
    juce::String s;
    const bool going = raw (goRound) > 0.5f;
    for (int k = 0; k < ghostbush::kSamplers; ++k) s << (going || juce::roundToInt (raw (samplerId (k, sIn))) != ghostbush::FromTrack ? "1" : "0");
    for (int k = 0; k < ghostbush::kSamplers; ++k) s << (raw (samplerId (k, sMod)) >= 0.005f ? "1" : "0");
    return s;
}

// The lamps show what the samplers do. REC blinks while it waits for its line.
void GhostBushPanel::updateLamps()
{
    for (int s = 0; s < ghostbush::kSamplers; ++s)
    {
        const auto& v = proc.getEngine().view (s);
        const int state = v.state.load();
        const bool held = v.held.load();
        if (auto* b = dynamic_cast<GbButton*> (findControl (samplerId (s, sRec))))  b->showLamp (state == View::Recording ? 1 : v.pending.load() ? (ticks / 8) % 2 : 0);
        if (auto* b = dynamic_cast<GbButton*> (findControl (samplerId (s, sPlay)))) b->showLamp (state == View::Playing && ! held ? 1 : 0);
        if (auto* b = dynamic_cast<GbButton*> (findControl (samplerId (s, sHold)))) b->showLamp (state == View::Playing && held ? 1 : 0);
    }
}

void GhostBushPanel::timerCallback()
{
    ++ticks;
    updateLamps();
    updateMenus();
    for (auto* w : waves) w->tick();
    tickAreas.clearQuick();
    for (auto& l : lives)
    {
        const auto now = l.state();
        if (now == l.shown) continue;
        l.shown = now;
        tickAreas.add (l.area.getSmallestIntegerContainer());
        repaint (tickAreas.getLast());
    }
}

void GhostBushPanel::paintOverChildren (juce::Graphics& g)
{
    for (const auto& l : lives)
        if (g.clipRegionIntersects (l.area.getSmallestIntegerContainer()))
            l.draw (g, l.shown);
}

// ------------------------------------------------------------------------------------------------ artwork

std::vector<juce::Rectangle<float>> GhostBushPanel::textBoxes()
{
    std::vector<juce::Rectangle<float>> boxes;
    textLog() = &boxes;
    juce::Image img (juce::Image::ARGB, panelW, panelH, true);
    juce::Graphics g (img);
    paintArt (g);
    for (const auto& l : lives) l.draw (g, l.shown);
    textLog() = nullptr;
    return boxes;
}

void GhostBushPanel::paintFlow (juce::Graphics& g, const juce::String& state)
{
    auto alpha = [&state] (int i) { return state[i] == '1' ? 1.0f : dimAlpha; };
    auto stroke = [&g] (const juce::Path& p, float a, bool dotted)
    {
        g.setColour (gold().withMultipliedAlpha (a));
        if (! dotted) { g.strokePath (p, juce::PathStrokeType (1.0f)); return; }
        juce::Path d;
        const float dots[2] = { 1.5f, 3.2f };
        juce::PathStrokeType (1.0f).createDashedStroke (d, p, dots, 2);
        g.fillPath (d);
    };
    // The circle: 1 to 2 to 3 to 4, and back to 1
    for (int i = 0; i < 3; ++i)
    {
        const float a = kX[i] + kW, b = kX[i + 1];
        juce::Path p;
        p.startNewSubPath (a, kLineY);
        p.lineTo (b, kLineY);
        stroke (p, alpha (i + 1), false);
        node (g, a, kLineY);
        arrow (g, b - 1.0f, kLineY, 1.0f, 0.0f, alpha (i + 1));
    }
    {
        const float a = kX[3] + kW * 0.5f, b = kX[0] + kW * 0.5f, top = kTop + kH, y = top + 16.0f;
        juce::Path p;
        p.startNewSubPath (a, top);
        p.lineTo (a, y - 6.0f);  p.quadraticTo (a, y, a - 6.0f, y);
        p.lineTo (b + 6.0f, y);  p.quadraticTo (b, y, b, y - 6.0f);
        p.lineTo (b, top);
        stroke (p, alpha (0), false);
        node (g, a, top);
        arrow (g, b, top + 1.0f, 0.0f, -1.0f, alpha (0));
        arrow (g, 520.0f, y, -1.0f, 0.0f, alpha (0));
    }
    // The pairs. The line is lit if one of the two is bent, each arrow only if its own sampler is.
    for (int i : { 0, 2 })
    {
        const float a = knobX (i, 2), b = knobX (i + 1, 2), y = kKnobY - 37.0f, low = kKnobY - 26.0f;
        juce::Path p;
        p.startNewSubPath (a, low);
        p.lineTo (a, y + 5.0f);  p.quadraticTo (a, y, a + 5.0f, y);
        p.lineTo (b - 5.0f, y);  p.quadraticTo (b, y, b, y + 5.0f);
        p.lineTo (b, low);
        stroke (p, juce::jmax (alpha (4 + i), alpha (5 + i)), true);
        arrow (g, a, kKnobY - 25.0f, 0.0f, 1.0f, alpha (4 + i));
        arrow (g, b, kKnobY - 25.0f, 0.0f, 1.0f, alpha (5 + i));
    }
}

void GhostBushPanel::paintArt (juce::Graphics& g)
{
    g.fillAll (panel());

    // Header: the title between two gold ornament lines
    textAt (g, "PARTICLEDOTS", 22.0f, 29.0f, muted(), 11.0f, J::centredLeft, false, 3.0f);
    textIn (g, "GHOST BUSH", titleFont(), 520.0f, titleBaseline, goldText(), J::centred);
    g.setColour (gold());
    g.fillRect (270.0f, 24.5f, ornamentLeftEnd - 270.0f, 1.0f);
    g.fillRect (ornamentRightStart, 24.5f, 770.0f - ornamentRightStart, 1.0f);
    g.fillEllipse (268.2f, 23.2f, 3.6f, 3.6f);
    g.fillEllipse (768.2f, 23.2f, 3.6f, 3.6f);

    auto label = [&g] (const char* s, float cx, float y) { textIn (g, s, labelFont(), cx, y, text(), J::centred); };
    auto row = [&g] (const char* s, float x, float y) { textIn (g, s, labelFont(), x, y, text(), J::centredLeft); };

    const char* names[4] = { "SAMPLER 1", "SAMPLER 2", "SAMPLER 3", "SAMPLER 4" };
    for (int s = 0; s < 4; ++s)
    {
        const float x = kX[s];
        frame (g, x, kTop, kW, kH, names[s]);
        label ("REC", x + 38, kButtonY + 28);
        label ("PLAY", x + 88, kButtonY + 28);
        label ("HOLD", x + 138, kButtonY + 28);
        row ("IN", x + 16, kInY + 14.5f);
        const char* knobs[4] = { "PITCH", "FILTER", "MOD", "LEVEL" };
        for (int k = 0; k < 4; ++k) label (knobs[k], knobX (s, k), kKnobY + 35);
    }

    frame (g, 16, kY2, 496, kH2, "THE CIRCLE");
    label ("WEAR", 82, kY2 + 129);
    textIn (g, "GO ROUND", rowFont(), 196, kY2 + 110, text(), J::centred);
    textIn (g, "keeps re-recording", words10(), 196, kY2 + 125, muted(), J::centred);
    textIn (g, "1 > 2 > 3 > 4 > 1", words10(), 196, kY2 + 138, muted(), J::centred);
    row ("LENGTH", 276, kY2 + 34.5f);
    row ("REC STARTS", 276, kY2 + 62.5f);
    row ("EACH COPY PLAYS", 276, kY2 + 90.5f);
    row ("TRACK MEANWHILE", 276, kY2 + 118.5f);
    row ("LAST RECORDING", 276, kY2 + 154.5f);

    frame (g, 528, kY2, 240, kH2, "CHIPS");
    label ("CLICKS", 576, kY2 + 87);
    label ("SPREAD", 648, kY2 + 87);
    label ("INPUT", 720, kY2 + 87);
    row ("SNAP", 544, kY2 + 126.5f);

    frame (g, 784, kY2, 240, kH2, "MIX");
    label ("MIX", 854, kY2 + 103);
    label ("OUTPUT", 954, kY2 + 103);
    textIn (g, "MIX: track < both > samplers", words10(), 904, kY2 + 146, muted(), J::centred);
    textIn (g, "safety limiter always on", words10(), 904, kY2 + 161, muted(), J::centred);

    frame (g, 16, kY3, 496, kH3, "MESSAGES");
    frame (g, 528, kY3, 496, kH3, "KEYS");
    row ("KEYS PLAY", 546, kY3 + 29);
    row ("ROOT NOTE", 896, kY3 + 29);
}

// ================================================================================================ editor

GhostBushAudioProcessorEditor::GhostBushAudioProcessorEditor (GhostBushAudioProcessor& p)
    : juce::AudioProcessorEditor (p), proc (p), panel (p)
{
    addAndMakeVisible (panel);
    panel.setBounds (0, 0, panelW, panelH);
    panel.attachPopups (this);
    panel.onZoomChosen = [this] (int z) { applyZoom (z); };
    setResizable (false, false);
    applyZoom (proc.getZoom());
}

void GhostBushAudioProcessorEditor::applyZoom (int z)
{
    proc.setZoom (z);
    const float s = GhostBushAudioProcessor::kZooms[proc.getZoom()];
    setSize (juce::roundToInt ((float) panelW * s), juce::roundToInt ((float) panelH * s));
}

void GhostBushAudioProcessorEditor::paint (juce::Graphics& g) { g.fillAll (window()); }

void GhostBushAudioProcessorEditor::resized()
{
    panel.setTransform (juce::AffineTransform::scale ((float) getWidth() / (float) panelW));
}

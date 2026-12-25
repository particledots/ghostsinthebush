#include "PluginProcessor.h"
#include "PluginEditor.h"

using namespace GbParams;

static constexpr long kLongQuiet = 1L << 40;

GhostBushAudioProcessor::GhostBushAudioProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput  ("Input",     juce::AudioChannelSet::stereo(), true)
                          .withInput  ("Sidechain", juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output",    juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "Parameters", createLayout())
{
    for (int s = 0; s < ghostbush::kSamplers; ++s)
    {
        for (int c = 0; c < kSamplerControls; ++c)
            value[(size_t) s][(size_t) c] = apvts.getRawParameterValue (samplerId (s, (SamplerControl) c));
        for (auto c : { sRec, sPlay }) apvts.addParameterListener (samplerId (s, c), this);
    }
    apvts.addParameterListener (GbParams::undo, this);
    auto p = [this] (const char* id) { return apvts.getRawParameterValue (id); };
    wear = p (GbParams::wear); goRound = p (GbParams::goRound); length = p (GbParams::length); recStart = p (GbParams::recStart);
    copyPlays = p (GbParams::copyPlays); trackMode = p (GbParams::trackMode); clicks = p (GbParams::clicks); spread = p (GbParams::spread);
    input = p (GbParams::input); snap = p (GbParams::snap); scale = p (GbParams::scale); key = p (GbParams::key); mix = p (GbParams::mix);
    output = p (GbParams::output); keysPlay = p (GbParams::keysPlay); keysMode = p (GbParams::keysMode); root = p (GbParams::root);
    engine.idle (readParams());
    startTimerHz (20);
}

GhostBushAudioProcessor::~GhostBushAudioProcessor()
{
    stopTimer();
    for (int s = 0; s < ghostbush::kSamplers; ++s)
        for (auto c : { sRec, sPlay }) apvts.removeParameterListener (samplerId (s, c), this);
    apvts.removeParameterListener (GbParams::undo, this);
}

// ------------------------------------------------------------------------------------------------ controls

bool GhostBushAudioProcessor::isMomentary (const juce::String& id)
{
    if (id == GbParams::undo) return true;
    for (int s = 0; s < ghostbush::kSamplers; ++s)
        for (auto c : { sRec, sPlay, sHold })
            if (id == samplerId (s, c)) return true;
    return false;
}

// REC, PLAY and UNDO act the moment they go on, from the panel or from automation. (HOLD is read as it stands.)
void GhostBushAudioProcessor::parameterChanged (const juce::String& id, float v)
{
    if (v < 0.5f) return;
    if (id == GbParams::undo) { engine.press (ghostbush::BtnUndo); return; }
    for (int s = 0; s < ghostbush::kSamplers; ++s)
    {
        if (id == samplerId (s, sRec))       engine.press (ghostbush::BtnRec << s);
        else if (id == samplerId (s, sPlay)) engine.press (ghostbush::BtnPlay << s);
    }
}

ghostbush::Params GhostBushAudioProcessor::readParams() const
{
    auto f = [] (const std::atomic<float>* a) { return a->load (std::memory_order_relaxed); };
    auto i = [] (const std::atomic<float>* a) { return juce::roundToInt (a->load (std::memory_order_relaxed)); };
    ghostbush::Params P;
    for (int s = 0; s < ghostbush::kSamplers; ++s)
    {
        const auto& v = value[(size_t) s];
        auto& k = P.s[s];
        k.hold = f (v[sHold]) > 0.5f;  k.loop = f (v[sLoop]) > 0.5f;  k.in = i (v[sIn]);
        k.pitch = f (v[sPitch]);       k.filter = f (v[sFilter]);     k.mod = f (v[sMod]);     k.level = f (v[sLevel]);
    }
    P.wear = f (wear);           P.goRound = f (goRound) > 0.5f;  P.length = i (length);       P.recStart = i (recStart);
    P.copyPlays = i (copyPlays); P.trackMode = i (trackMode);     P.clicks = f (clicks);       P.spread = f (spread);
    P.input = f (input);         P.snap = i (snap);               P.scale = i (scale);         P.key = i (key);
    P.mix = f (mix);             P.output = f (output);           P.keysPlay = i (keysPlay);   P.keysMode = i (keysMode);
    P.root = i (root);
    return P;
}

// What a preset sets is written at the top of Presets.h. Everything else stays as it is, the recordings above all.
void GhostBushAudioProcessor::applyPreset (int index)
{
    if (index < 0 || index >= ghostbush::presets::kCount) return;
    const auto P = ghostbush::presets::get (index);
    auto set = [this] (const juce::String& id, float v)
    {
        auto* p = apvts.getParameter (id);
        const float n = p->convertTo0to1 (v);
        if (std::fabs (p->getValue() - n) < 1.0e-7f) return;
        p->beginChangeGesture();
        p->setValueNotifyingHost (n);
        p->endChangeGesture();
    };
    for (int s = 0; s < ghostbush::kSamplers; ++s)
    {
        const auto& k = P.s[s];
        for (const auto& [control, v] : { std::pair<SamplerControl, float> { sLoop, k.loop ? 1.0f : 0.0f }, { sIn, (float) k.in }, { sPitch, k.pitch },
                                          { sFilter, k.filter }, { sMod, k.mod }, { sLevel, k.level } })
            set (samplerId (s, control), v);
    }
    set (GbParams::wear, P.wear);                         set (GbParams::length, (float) P.length);       set (GbParams::recStart, (float) P.recStart);
    set (GbParams::copyPlays, (float) P.copyPlays);       set (GbParams::trackMode, (float) P.trackMode); set (GbParams::clicks, P.clicks);
    set (GbParams::spread, P.spread);                     set (GbParams::keysPlay, (float) P.keysPlay);   set (GbParams::keysMode, (float) P.keysMode);
    presetShown = index;
}

void GhostBushAudioProcessor::timerCallback()
{
    engine.idle (readParams());
    // UNDO ended GO ROUND: switch its button off
    if (engine.takeRoundStopped())
        if (auto* p = apvts.getParameter (GbParams::goRound); p != nullptr && p->getValue() > 0.5f)
        {
            p->beginChangeGesture();
            p->setValueNotifyingHost (0.0f);
            p->endChangeGesture();
        }
}

// ------------------------------------------------------------------------------------------------ sound

void GhostBushAudioProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    engine.setParams (readParams());
    engine.prepare (sampleRate);
    setLatencySamples (0);
    const auto n = (size_t) juce::jmax (samplesPerBlock, 16384);
    inL.assign (n, 0.0f);
    inR.assign (n, 0.0f);
    quietFor = kLongQuiet;
    sideMix = 0.0f;
    wasPlaying = false;
}

void GhostBushAudioProcessor::setNonRealtime (bool offline) noexcept
{
    AudioProcessor::setNonRealtime (offline);
    engine.setOffline (offline);
}

bool GhostBushAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto mono = juce::AudioChannelSet::mono(), stereo = juce::AudioChannelSet::stereo();
    const auto out = layouts.getMainOutputChannelSet();
    if (out != mono && out != stereo) return false;
    if (layouts.inputBuses.size() != 2) return false;
    const auto in = layouts.getChannelSet (true, 0), side = layouts.getChannelSet (true, 1);
    return (in == mono || in == stereo) && (side.isDisabled() || side == mono || side == stereo);
}

// Notes from any channel. How hard a key is struck, pitch bend and pedals are not used.
int GhostBushAudioProcessor::collectNotes (const juce::MidiBuffer& midi)
{
    int n = 0;
    for (const auto m : midi)
    {
        if (m.numBytes < 1 || m.numBytes > 3) continue;
        const auto message = m.getMessage();
        ghostbush::NoteEvent e;
        e.at = m.samplePosition;
        if (message.isNoteOnOrOff()) { e.note = message.getNoteNumber(); e.on = message.isNoteOn(); }
        else if (! message.isAllNotesOff() && ! message.isAllSoundOff()) continue;
        if (e.on) seenNote = true;
        if (n < (int) notes.size()) notes[(size_t) n++] = e;
        else if (! e.on) notes.back() = { e.at, -1, false };      // (more than 1024 in one block: rather silence than a key that hangs)
    }
    return n;
}

void GhostBushAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    const int noteCount = collectNotes (midi);
    midi.clear();
    const int total = buffer.getNumSamples();
    auto out = getBusBuffer (buffer, false, 0);
    const int numOut = out.getNumChannels();
    if (numOut == 0 || total == 0 || inL.empty()) return;

    ghostbush::Transport t;
    if (auto* ph = getPlayHead())
        if (const auto pos = ph->getPosition())
        {
            t.known = true;
            t.playing = pos->getIsPlaying();
            if (const auto s = pos->getTimeInSamples()) t.position = *s;
            const auto quarters = pos->getPpqPosition();
            const auto tempo = pos->getBpm();
            if (quarters.hasValue() && tempo.hasValue() && *tempo > 1.0)
            {
                t.musical = true;
                t.quarters = *quarters;
                t.perMinute = *tempo;
                if (const auto sig = pos->getTimeSignature(); sig.hasValue() && sig->numerator > 0 && sig->denominator > 0)
                {
                    t.beatLength = 4.0 / sig->denominator;
                    t.barLength = t.beatLength * sig->numerator;
                }
                const auto bar = pos->getPpqPositionOfLastBarStart();
                t.barStart = bar.hasValue() ? *bar : std::floor (t.quarters / t.barLength) * t.barLength;
            }
        }
    if (t.playing && ! wasPlaying) quietFor = kLongQuiet;
    wasPlaying = t.playing;
    engine.setParams (readParams());

    // The inputs and the output share memory, so the inputs are copied out first (in pieces, should a block be over-long).
    auto in = getBusBuffer (buffer, true, 0);
    juce::AudioBuffer<float> side;
    if (auto* bus = getBus (true, 1); bus != nullptr && bus->isEnabled()) side = getBusBuffer (buffer, true, 1);
    const float step = (float) (1.0 / (0.02 * juce::jmax (1.0, getSampleRate())));
    const long enough = (long) (2.0 * getSampleRate());
    int note = 0;
    for (int from = 0; from < total;)
    {
        const int n = juce::jmin (total - from, (int) inL.size());
        const auto* first = notes.data() + note;
        int count = 0;
        for (; note < noteCount && (notes[(size_t) note].at < from + n || from + n >= total); ++note, ++count) notes[(size_t) note].at = juce::jmax (0, notes[(size_t) note].at - from);
        const int inCh = in.getNumChannels(), sideCh = side.getNumChannels();
        const float* l = inCh > 0 ? in.getReadPointer (0) + from : nullptr;
        const float* r = inCh > 1 ? in.getReadPointer (1) + from : l;
        const float* sl = sideCh > 0 ? side.getReadPointer (0) + from : nullptr;
        const float* sr = sideCh > 1 ? side.getReadPointer (1) + from : sl;
        for (int i = 0; i < n; ++i)
        {
            float a = l != nullptr ? l[i] : 0.0f, b = r != nullptr ? r[i] : 0.0f;
            const float c = sl != nullptr ? sl[i] : 0.0f, d = sr != nullptr ? sr[i] : 0.0f;
            quietFor = std::fabs (a) > 1.0e-6f || std::fabs (b) > 1.0e-6f ? 0 : juce::jmin (quietFor + 1, kLongQuiet);
            if (quietFor > enough) { if (std::fabs (c) > 1.0e-6f || std::fabs (d) > 1.0e-6f || sideMix > 0.0f) sideMix = quietFor == kLongQuiet ? 1.0f : juce::jmin (1.0f, sideMix + step); }
            else if (sideMix > 0.0f) sideMix = juce::jmax (0.0f, sideMix - step);
            if (sideMix > 0.0f) { a += sideMix * (c - a); b += sideMix * (d - b); }
            inL[(size_t) i] = a;
            inR[(size_t) i] = b;
        }

        if (numOut > 1)
            engine.process (inL.data(), inR.data(), out.getWritePointer (0) + from, out.getWritePointer (1) + from, n, t, first, count);
        else
        {
            if (inCh > 1 || sideCh > 1) for (int i = 0; i < n; ++i) inL[(size_t) i] = 0.5f * (inL[(size_t) i] + inR[(size_t) i]);
            engine.process (inL.data(), nullptr, out.getWritePointer (0) + from, nullptr, n, t, first, count, true);
        }
        if (t.position >= 0) t.position += n;
        t.quarters += n * t.perMinute / 60.0 / juce::jmax (1.0, getSampleRate());
        from += n;
    }
    for (int c = 2; c < numOut; ++c) out.clear (c, 0, total);
}

juce::AudioProcessorEditor* GhostBushAudioProcessor::createEditor() { return new GhostBushAudioProcessorEditor (*this); }

// ------------------------------------------------------------------------------------------------ the project
//
// The controls as JUCE writes them, and a RECORDING for each sampler that holds one: its cells, two bytes each, as text.

void GhostBushAudioProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    for (auto child : state)                                      // a project never opens with a button pressed
        if (isMomentary (child["id"].toString())) child.setProperty ("value", 0.0f, nullptr);
    state.setProperty ("zoom", zoom.load(), nullptr);
    if (presetShown >= 0) state.setProperty ("preset", presetShown.load(), nullptr);
    else state.removeProperty ("preset", nullptr);
    if (auto xml = state.createXml())
    {
        xml->setAttribute ("pluginVersion", JucePlugin_VersionString);
        const auto recordings = engine.save();
        for (int s = 0; s < ghostbush::kSamplers; ++s)
        {
            const auto& r = recordings[(size_t) s];
            if (r.cells.empty()) continue;
            juce::MemoryOutputStream bytes;
            for (const auto c : r.cells) bytes.writeShort (c);    // (low byte first, on every Mac)
            auto* e = xml->createNewChildElement ("RECORDING");
            e->setAttribute ("sampler", s + 1);
            e->setAttribute ("length", juce::String (r.length, 17, false));
            e->setAttribute ("pitch", juce::String (r.recPitch, 9, false));
            e->setAttribute ("copy", r.copy);
            e->setAttribute ("round", r.round ? 1 : 0);
            e->setAttribute ("goes", r.goes ? 1 : 0);
            e->setAttribute ("cells", juce::Base64::toBase64 (bytes.getData(), bytes.getDataSize()));
        }
        copyXmlToBinary (*xml, destData);
    }
}

void GhostBushAudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    auto xml = getXmlFromBinary (data, sizeInBytes);
    if (xml == nullptr || ! xml->hasTagName (apvts.state.getType())) return;
    ghostbush::Recordings recordings;
    for (auto* e = xml->getChildByName ("RECORDING"); e != nullptr;)
    {
        auto* next = e->getNextElementWithTagName ("RECORDING");
        if (const int s = e->getIntAttribute ("sampler") - 1; s >= 0 && s < ghostbush::kSamplers)
        {
            auto& r = recordings[(size_t) s];
            juce::MemoryOutputStream bytes;
            if (juce::Base64::convertFromBase64 (bytes, e->getStringAttribute ("cells")))
            {
                juce::MemoryInputStream read (bytes.getData(), bytes.getDataSize(), false);
                r.cells.resize (juce::jmin ((size_t) ghostbush::kCells, bytes.getDataSize() / 2));
                for (auto& c : r.cells) c = read.readShort();
                r.length = e->getStringAttribute ("length").getDoubleValue();
                r.recPitch = e->getStringAttribute ("pitch").getFloatValue();
                r.copy = e->getIntAttribute ("copy");
                r.round = e->getIntAttribute ("round") != 0;
                r.goes = e->getIntAttribute ("goes") != 0;
            }
        }
        xml->removeChildElement (e, true);
        e = next;
    }
    auto tree = juce::ValueTree::fromXml (*xml);
    for (auto child : tree)
        if (isMomentary (child["id"].toString())) child.setProperty ("value", 0.0f, nullptr);
    apvts.replaceState (tree);
    if (tree.hasProperty ("zoom")) setZoom ((int) tree["zoom"]);
    presetShown = tree.hasProperty ("preset") ? juce::jlimit (-1, ghostbush::presets::kCount - 1, (int) tree["preset"]) : -1;
    engine.load (recordings);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new GhostBushAudioProcessor(); }

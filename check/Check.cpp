// GhostBushCheck: runs the plugin layer without a host.
//
//   1. The list of controls is exactly the stored one (golden/layout-0.1.0.txt: ids, order, version, ranges, defaults,
//      menu lists). From 0.1.0 on nothing may be renamed, reordered, re-ranged or removed; new controls only at the end.
//   2. Saved projects: this version's state comes back exactly, recordings too, and a project saved by every earlier version
//      (golden/state-<version>.xml, written once by that version) loads as it was saved. No button comes back pressed.
//   3. Presets: what they set, what they leave alone, how loud they are.
//   4. First load: a loop in, GO ROUND pressed, and it wears down. Sound through the plugin: every bus layout, the side chain,
//      buttons from automation, notes on their samples, Logic's Play and Stop, bounces.
//   5. The panel: every zoom, every text fits and touches nothing, no controls overlap, every control is there and works.
//   6. Drawing: the fixed artwork is a stored picture; the live update costs much less than drawing the whole panel.
//   7. Heavy random automation through the plugin stays finite and below full scale. CPU of the whole plugin layer.
//
// The build workflow runs it on every push and fails if any check fails. "--snapshot <folder>" writes panel pictures.

#include "PluginEditor.h"
#include "PluginProcessor.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <functional>
#include <memory>
#include <random>
#include <vector>

using namespace ghostbush;
using namespace GbParams;
using View = SamplerView;

static int checks = 0, failures = 0;
#define CHECK(cond, ...)                                                   \
    do {                                                                   \
        ++checks;                                                          \
        if (! (cond)) {                                                    \
            std::printf ("FAIL line %d: %s   ", __LINE__, #cond);          \
            std::printf (__VA_ARGS__);                                     \
            std::printf ("\n");                                            \
            ++failures;                                                    \
        }                                                                  \
    } while (0)

static constexpr int kShippedControls = 54;                   // 0.1.0
static const char* const kVersions[] = { "0.1.0" };           // every version whose saved state is stored in golden/
using Proc = GhostBushAudioProcessor;

static std::vector<juce::RangedAudioParameter*> allParams (Proc& proc)
{
    std::vector<juce::RangedAudioParameter*> v;
    for (auto* base : proc.getParameters())
        if (auto* p = dynamic_cast<juce::RangedAudioParameter*> (base)) v.push_back (p);
    return v;
}
static float realValue (juce::RangedAudioParameter* p) { return p->convertFrom0to1 (p->getValue()); }
static juce::RangedAudioParameter* param (Proc& proc, const juce::String& id) { return dynamic_cast<juce::RangedAudioParameter*> (proc.getValueTreeState().getParameter (id)); }
static void set (Proc& proc, const juce::String& id, float v) { auto* p = param (proc, id); p->setValueNotifyingHost (p->convertTo0to1 (v)); }
static bool momentary (const juce::String& id) { return Proc::isMomentary (id); }

// ------------------------------------------------------------------------------------------------ 1. the control list

static juce::StringArray dumpLayout (Proc& proc)
{
    juce::StringArray lines;
    int i = 0;
    for (auto* p : allParams (proc))
    {
        const auto& r = p->getNormalisableRange();
        juce::String line;
        line << i++ << " " << p->paramID << " v" << p->getVersionHint() << " | " << p->getName (100)
             << " | range " << juce::String (r.start, 4) << ".." << juce::String (r.end, 4) << " step " << juce::String (r.interval, 4)
             << " skew " << juce::String (r.skew, 4)
             << " | default " << juce::String (p->convertFrom0to1 (p->getDefaultValue()), 4);
        if (auto* c = dynamic_cast<juce::AudioParameterChoice*> (p)) line << " | choices " << c->choices.joinIntoString (";");
        if (dynamic_cast<juce::AudioParameterBool*> (p) != nullptr) line << " | switch";
        if (! p->isAutomatable()) line << " | not automatable";
        lines.add (line);
    }
    return lines;
}

static void testControlList (Proc& proc, const juce::File& goldenDir)
{
    const auto now = dumpLayout (proc);
    juce::StringArray old;
    old.addLines (goldenDir.getChildFile ("layout-0.1.0.txt").loadFileAsString());
    old.removeEmptyStrings();
    CHECK (old.size() == kShippedControls, "reference list has %d controls", old.size());
    CHECK (now.size() >= old.size(), "control count %d is smaller than the shipped %d", now.size(), old.size());
    int same = 0;
    for (int i = 0; i < old.size() && i < now.size(); ++i)
    {
        if (old[i] == now[i]) ++same;
        else std::printf ("control %d differs:\n   shipped: %s\n   now:     %s\n", i, old[i].toRawUTF8(), now[i].toRawUTF8());
    }
    CHECK (same == old.size(), "%d of %d controls identical to 0.1.0 (ids, order, version, range, default, menus)", same, old.size());
    for (int i = old.size(); i < now.size(); ++i)
        CHECK (now[i].contains (" v2 "), "control added after 0.1.0 must be version 2: %s", now[i].toRawUTF8());
    for (auto* p : allParams (proc))
        CHECK (p->paramID.containsOnly ("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789"), "id %s", p->paramID.toRawUTF8());
    int unequal = 0;                                          // the samplers have the same controls (but for where sampler 1 listens)
    for (int s = 1; s < 4; ++s)
        for (int c = 0; c < kSamplerControls; ++c)
        {
            auto a = now[c].fromFirstOccurrenceOf (" | range", true, false), b = now[c + s * kSamplerControls].fromFirstOccurrenceOf (" | range", true, false);
            if (c == sIn) a = a.replace ("default 0.0", "default 1.0");
            if (a != b) ++unequal;
        }
    CHECK (unequal == 0, "%d controls differ between the samplers", unequal);
    std::printf ("control list: %d controls, first %d identical to 0.1.0\n", now.size(), same);
}

// ------------------------------------------------------------------------------------------------ audio helpers

struct FakeLogic : public juce::AudioPlayHead
{
    bool playing = true;
    double quarters = 0.0, bpm = 150.0;
    int64_t samples = 0;
    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo i;
        i.setIsPlaying (playing);
        i.setBpm (bpm);
        i.setTimeInSamples (samples);
        i.setPpqPosition (quarters);
        i.setTimeSignature (juce::AudioPlayHead::TimeSignature { 4, 4 });
        i.setPpqPositionOfLastBarStart (std::floor (quarters / 4.0 + 1.0e-9) * 4.0);
        return i;
    }
};

static float noiseAt (long i, unsigned seed) { return 0.4f * (2.0f * chance (seed, (uint32_t) i) - 1.0f); }
static const std::vector<float>& phrase()
{
    static std::vector<float> p;
    if (p.empty())
    {
        juce::MemoryBlock b;
        juce::File (GHOSTBUSH_TEST_DIR).getChildFile ("approved/phrase.s16").loadFileAsData (b);
        juce::MemoryInputStream in (b, false);
        while (! in.isExhausted()) p.push_back ((float) in.readShort() / 32767.0f);
        if (p.empty()) { std::printf ("FAIL: the test phrase is missing\n"); std::exit (1); }
    }
    return p;
}
using Input = std::function<float (long)>;
static float track (long i) { return phrase()[(size_t) i % phrase().size()]; }
static float silence (long) { return 0.0f; }
static float hiss (long i) { return noiseAt (i, 8); }

struct Runner
{
    Proc proc;
    FakeLogic logic;
    double rate;
    int block, channels;
    juce::AudioBuffer<float> buffer;
    juce::MidiBuffer midi;
    std::vector<float> in, out, outR;
    long clock = 0;

    explicit Runner (double sr = 48000.0, int blockSize = 256) : rate (sr), block (blockSize)
    {
        proc.setPlayHead (&logic);
        proc.setRateAndBufferSizeDetails (sr, blockSize);
        proc.prepareToPlay (sr, blockSize);
        channels = std::max (proc.getTotalNumInputChannels(), proc.getTotalNumOutputChannels());
        buffer.setSize (channels, blockSize);
    }
    void run (long samples, const Input& track_ = silence, const Input& side = nullptr)
    {
        for (; samples > 0; samples -= block)
        {
            buffer.clear();
            for (int i = 0; i < block; ++i)
            {
                const float v = track_ (clock + i);
                buffer.setSample (0, i, v);
                buffer.setSample (1, i, v);
                if (side && channels > 3) { const float s = side (clock + i); buffer.setSample (2, i, s); buffer.setSample (3, i, s); }
            }
            const float* l = buffer.getReadPointer (0);
            in.insert (in.end(), l, l + block);
            proc.processBlock (buffer, midi);
            midi.clear();
            clock += block;
            if (logic.playing) { logic.quarters += block * logic.bpm / 60.0 / rate; logic.samples += block; }
            out.insert (out.end(), l, l + block);
            outR.insert (outR.end(), buffer.getReadPointer (1), buffer.getReadPointer (1) + block);
        }
        proc.tickNow();
    }
    void rewind() { logic.quarters = 0.0; logic.samples = 0; clock = 0; }
    void stop() { logic.playing = false; run (2048); logic.playing = true; }
    void tap (const juce::String& id) { set (proc, id, 1.0f); set (proc, id, 0.0f); }
    // a recording straight from the track, on sampler s
    void record (int s, long n, const Input& t = track)
    {
        const float from = param (proc, samplerId (s, sIn))->getValue(), when = param (proc, recStart)->getValue(), how = param (proc, length)->getValue();
        set (proc, samplerId (s, sIn), 0.0f); set (proc, recStart, 0.0f); set (proc, length, 0.0f);
        tap (samplerId (s, sRec)); run (n, t); tap (samplerId (s, sRec)); run (block);
        param (proc, samplerId (s, sIn))->setValueNotifyingHost (from); param (proc, recStart)->setValueNotifyingHost (when); param (proc, length)->setValueNotifyingHost (how);
    }
    const View& view (int s) { return proc.getEngine().view (s); }
    int state (int s) { return view (s).state.load(); }
};

static double rmsOf (const std::vector<float>& v, size_t a, size_t b) { double s = 0; for (size_t i = a; i < b; ++i) s += (double) v[i] * v[i]; return std::sqrt (s / (double) std::max<size_t> (1, b - a)); }
static double dB (double x) { return 20.0 * std::log10 (x + 1.0e-12); }
static double trebleOf (const std::vector<float>& a, double hz, double rate, size_t from, size_t to)
{
    Svf x, y; Corner c; c.set (hz, rate); x.set (c, 1.0 / 0.5412); y.set (c, 1.0 / 1.3066); double s = 0, l, h;
    for (size_t i = from; i < to; ++i) { x.run (a[i], l, h); y.run (h, l, h); s += h * h; }
    return std::sqrt (s / (double) (to - from));
}
static bool sameRecordings (const Recordings& a, const Recordings& b)
{
    for (size_t s = 0; s < 4; ++s) if (a[s].cells != b[s].cells || a[s].length != b[s].length || a[s].recPitch != b[s].recPitch || a[s].copy != b[s].copy || a[s].goes != b[s].goes || a[s].round != b[s].round) return false;
    return true;
}
static juce::MemoryBlock saveProject (Proc& p) { juce::MemoryBlock b; p.getStateInformation (b); return b; }
static void openProject (Proc& p, const juce::MemoryBlock& b) { p.setStateInformation (b.getData(), (int) b.getSize()); }

// Written once per version (an existing file is never replaced): the control list of 0.1.0, and a saved state in the
// shape this version writes: every control at a random value, short recordings in samplers 1 and 3.
static void writeGolden (const juce::File& goldenDir)
{
    goldenDir.createDirectory();
    const auto list = goldenDir.getChildFile ("layout-0.1.0.txt");
    if (! list.existsAsFile() && juce::String (JucePlugin_VersionString) == "0.1.0")
    {
        Proc proc;
        list.replaceWithText (dumpLayout (proc).joinIntoString ("\n") + "\n", false, false, "\n");
        std::printf ("wrote %s\n", list.getFullPathName().toRawUTF8());
    }
    const auto f = goldenDir.getChildFile (juce::String ("state-") + JucePlugin_VersionString + ".xml");
    if (f.existsAsFile()) { std::printf ("%s exists: not replaced\n", f.getFullPathName().toRawUTF8()); return; }
    Runner r;
    r.record (0, 2560); set (r.proc, "pitch3", -3.0f); r.run (4096); r.record (2, 3328);
    r.proc.applyPreset (6);                                   // (its name is saved; the controls are moved all over afterwards)
    std::mt19937 g (2026u);
    for (auto* p : allParams (r.proc))
        p->setValueNotifyingHost (std::uniform_real_distribution<float> (0.0f, 1.0f) (g));
    r.proc.setZoom (3);
    const auto block = saveProject (r.proc);
    if (auto xml = juce::AudioProcessor::getXmlFromBinary (block.getData(), (int) block.getSize()))
    {
        xml->writeTo (f);
        std::printf ("wrote %s\n", f.getFullPathName().toRawUTF8());
    }
}

// ------------------------------------------------------------------------------------------------ 2. saved projects

static void testSavedProjects (const juce::File& goldenDir)
{
    {
        Runner a;
        a.record (0, 30208); a.record (3, 20480);
        std::mt19937 g (31u);
        for (auto* p : allParams (a.proc)) if (! momentary (p->paramID) || p->paramID.startsWith ("hold")) p->setValueNotifyingHost (std::uniform_real_distribution<float> (0.0f, 1.0f) (g));
        a.proc.setZoom (4);
        const auto block = saveProject (a.proc);
        Proc b;
        openProject (b, block);
        int wrong = 0;
        auto pa = allParams (a.proc), pb = allParams (b);
        for (size_t i = 0; i < pa.size(); ++i)
        {
            const float want = momentary (pa[i]->paramID) ? 0.0f : realValue (pa[i]);
            if (std::fabs (realValue (pb[i]) - want) > 1.0e-4f) { ++wrong; std::printf ("  %s is %g, expected %g\n", pa[i]->paramID.toRawUTF8(), realValue (pb[i]), want); }
        }
        CHECK (wrong == 0, "project saved by this version: %d controls changed", wrong);
        CHECK (b.getZoom() == 4, "zoom saved with the project (%d)", b.getZoom());
        const auto ra = a.proc.getEngine().save(), rb = b.getEngine().save();
        CHECK (ra[0].cells.size() > 4000 && ra[3].cells.size() > 3000 && ra[1].cells.empty() && sameRecordings (ra, rb), "the recordings come back exactly");
        CHECK (saveProject (b) == block, "saved again: the same data");
    }
    {   // all four full
        Runner r; for (auto id : { "in2", "in3", "in4" }) set (r.proc, id, 0.0f); set (r.proc, recStart, 0.0f); set (r.proc, length, 0.0f);
        for (int s = 0; s < 4; ++s) r.tap (samplerId (s, sRec));
        r.run (48000 * 8 + 1024, track);
        const auto block = saveProject (r.proc); const auto a = r.proc.getEngine().save();
        CHECK (a[0].cells.size() >= 63999 && a[3].cells.size() >= 63999, "8 seconds each: %d cells", (int) a[0].cells.size());
        CHECK (block.getSize() < 800000, "four full recordings: %d bytes in the project", (int) block.getSize());
        Runner o; openProject (o.proc, block); CHECK (sameRecordings (a, o.proc.getEngine().save()), "and they come back"); r.stop(); r.rewind(); r.out.clear(); r.run (200000); o.run (200000);
        CHECK (r.out == o.out && rmsOf (r.out, 0, r.out.size()) > 0.1, "and sound the same, to the last bit");
        std::printf ("saved project: four full recordings take %.2f MB and come back exactly\n", (double) block.getSize() / 1.0e6);
    }
    for (const char* version : kVersions)
    {
        const auto f = goldenDir.getChildFile (juce::String ("state-") + version + ".xml");
        auto xml = juce::XmlDocument::parse (f);
        CHECK (xml != nullptr, "stored state of %s exists (%s)", version, f.getFullPathName().toRawUTF8());
        if (xml == nullptr) continue;
        juce::MemoryBlock block;
        juce::AudioProcessor::copyXmlToBinary (*xml, block);
        Proc loaded;
        openProject (loaded, block);
        int checked = 0, wrong = 0;
        for (auto* e : xml->getChildWithTagNameIterator ("PARAM"))
        {
            const auto id = e->getStringAttribute ("id");
            auto* p = param (loaded, id);
            if (p == nullptr) { ++wrong; std::printf ("  %s: control %s is gone\n", version, id.toRawUTF8()); continue; }
            ++checked;
            const float want = momentary (id) ? 0.0f : (float) e->getDoubleAttribute ("value");
            if (std::fabs (realValue (p) - want) > 1.0e-4f) { ++wrong; std::printf ("  %s: %s is %g, saved %g\n", version, id.toRawUTF8(), realValue (p), want); }
        }
        CHECK (checked >= kShippedControls && wrong == 0, "project saved by %s: %d controls restored, %d wrong", version, checked, wrong);
        CHECK (loaded.getZoom() == xml->getIntAttribute ("zoom") && loaded.shownPreset() == xml->getIntAttribute ("preset", -1), "%s: zoom and preset", version);
        const auto r = loaded.getEngine().save(); juce::MemoryOutputStream cells; for (auto c : r[2].cells) cells.writeShort (c);
        juce::String saved; for (auto* e : xml->getChildWithTagNameIterator ("RECORDING")) if (e->getIntAttribute ("sampler") == 3) saved = e->getStringAttribute ("cells");
        CHECK (saved.length() > 500 && saved == juce::Base64::toBase64 (cells.getData(), cells.getDataSize()) && r[1].cells.empty() && ! r[0].cells.empty(), "%s: its recordings", version);
        std::printf ("saved project of %s: %d controls and its recordings restored exactly\n", version, checked);
    }
    // First load: the engine's own defaults
    Proc fresh;
    const Params want, got = fresh.readParams();
    bool same = got.wear == want.wear && got.goRound == want.goRound && got.length == want.length && got.recStart == want.recStart && got.copyPlays == want.copyPlays && got.trackMode == want.trackMode
                && got.clicks == want.clicks && got.spread == want.spread && got.input == want.input && got.snap == want.snap && got.scale == want.scale && got.key == want.key
                && got.mix == want.mix && got.output == want.output && got.keysPlay == want.keysPlay && got.keysMode == want.keysMode && got.root == want.root;
    for (int s = 0; s < 4; ++s)
    {
        const auto &a = want.s[s], &b = got.s[s];
        same = same && a.hold == b.hold && a.loop == b.loop && a.in == b.in && a.pitch == b.pitch && a.filter == b.filter && a.mod == b.mod && a.level == b.level;
    }
    CHECK (same, "the control defaults are the engine's first-load settings");
    CHECK (Proc::kZooms[fresh.getZoom()] == 1.0f, "default zoom 100%%");
    juce::MemoryBlock junk ("not a project", 13);
    openProject (fresh, junk);
    CHECK (fresh.readParams().length == TwoBars, "rubbish as project data changes nothing");
}

// ------------------------------------------------------------------------------------------------ 3. presets

static void testPresets()
{
    auto leftAlone = [] (const juce::String& id)
    {
        if (momentary (id)) return true;
        for (auto* n : { goRound, input, mix, output, snap, scale, key, root }) if (id == n) return true;
        return false;
    };
    Runner r;
    r.record (0, 24064); r.record (1, 20480);
    const auto before4 = r.proc.getEngine().save();
    CHECK (r.proc.shownPreset() == -1, "no preset at first");
    std::mt19937 g (61u);
    juce::StringArray seen;
    for (int i = 0; i < presets::kCount; ++i)
    {
        for (auto* p : allParams (r.proc)) if (! momentary (p->paramID) && p->paramID != goRound) p->setValueNotifyingHost (std::uniform_real_distribution<float> (0.0f, 1.0f) (g));
        std::vector<float> before; for (auto* p : allParams (r.proc)) before.push_back (p->getValue());
        r.proc.applyPreset (i);
        int touched = 0, wrong = 0, k = 0; juce::String all;
        for (auto* p : allParams (r.proc)) { if (leftAlone (p->paramID) && p->getValue() != before[(size_t) k]) ++touched; if (! leftAlone (p->paramID)) all << juce::String (p->getValue(), 4) << " "; ++k; }
        const auto want = presets::get (i); const auto got = r.proc.readParams();
        auto near_ = [&wrong] (float u, float v) { if (std::fabs (u - v) > 1.0e-4f) ++wrong; };
        for (int s = 0; s < 4; ++s)
        {
            const auto &x = want.s[s], &y = got.s[s];
            near_ (x.pitch, y.pitch); near_ (x.filter, y.filter); near_ (x.mod, y.mod); near_ (x.level, y.level); if (x.loop != y.loop || x.in != y.in) ++wrong;
        }
        near_ (want.wear, got.wear); near_ (want.clicks, got.clicks); near_ (want.spread, got.spread);
        if (want.length != got.length || want.recStart != got.recStart || want.copyPlays != got.copyPlays || want.trackMode != got.trackMode || want.keysPlay != got.keysPlay || want.keysMode != got.keysMode) ++wrong;
        CHECK (touched == 0 && wrong == 0 && r.proc.shownPreset() == i, "preset %s: %d controls that are not its business, %d settings wrong", presets::name (i), touched, wrong);
        CHECK (! seen.contains (all), "preset %s is like another one", presets::name (i)); seen.add (all);
        if (i == 0) { int off = 0; for (auto* p : allParams (r.proc)) if (! leftAlone (p->paramID) && std::fabs (p->getValue() - p->getDefaultValue()) > 1e-6f) ++off; CHECK (off == 0, "Init: %d controls not at their defaults", off); }
        r.run (20480, track);
        Proc again; openProject (again, saveProject (r.proc)); CHECK (again.shownPreset() == i, "the preset's name is saved with the project (%d)", again.shownPreset());
    }
    auto after4 = r.proc.getEngine().save();
    CHECK (sameRecordings (before4, after4), "all presets later, the recordings are untouched");
    CHECK (r.proc.getNumPrograms() == 1, "the presets are not Logic's own, so Logic can never set one by itself");
    // How loud they are beside Init. By hand: the same loop in all four, played with PLAY or a key, one sampler at a time (all
    // four together would only show what the safety limiter does). GO ROUND: copies 1 to 14.
    double least = 100, most = -100, init[2] {};
    for (int i = 0; i < presets::kCount; ++i)
    {
        const bool keys = presets::get (i).keysPlay != KeysOff;
        Runner q; for (int s = 0; s < 4; ++s) q.record (s, 153600);
        for (int s = 0; s < 4; ++s) { set (q.proc, samplerId (s, sHold), 1.0f); q.run (256); set (q.proc, samplerId (s, sHold), 0.0f); }
        q.proc.applyPreset (i); q.run (24000); double power = 0;
        for (int s = 0; s < 4; ++s)
        {
            const int n = s == 0 ? 48 : s == 1 ? 55 : s == 2 ? 60 : 64;
            if (keys) q.midi.addEvent (juce::MidiMessage::noteOn (1, n, 0.7f), 0); else q.tap (samplerId (s, sPlay));
            const auto from = q.out.size(); q.run (120064); power += std::pow (rmsOf (q.out, from, q.out.size()), 2) + std::pow (rmsOf (q.outR, from, q.outR.size()), 2);
            if (keys) q.midi.addEvent (juce::MidiMessage::noteOff (1, n), 0); else { set (q.proc, samplerId (s, sHold), 1.0f); q.run (256); set (q.proc, samplerId (s, sHold), 0.0f); }
            q.run (4096);
        }
        const double hand = dB (std::sqrt (power / 8));
        Runner w; w.proc.applyPreset (i); set (w.proc, mix, 1.0f); set (w.proc, goRound, 1.0f); w.run (153600 * 14, track);
        size_t at = 0; while (at < w.out.size() && std::fabs (w.out[at]) < 1e-6f) ++at;
        const double round = dB (std::sqrt (0.5 * (std::pow (rmsOf (w.out, at, w.out.size()), 2) + std::pow (rmsOf (w.outR, at, w.outR.size()), 2))));
        if (i == 0) { init[0] = hand; init[1] = round; }
        const double a = hand - init[0], b = round - init[1];
        std::printf ("preset %s: %+.1f dB by hand, %+.1f dB in GO ROUND, beside Init\n", presets::name (i), a, b);
        least = std::min ({ least, a, b }); most = std::max ({ most, a, b });
        CHECK (std::fabs (a) < 2.5 && std::fabs (b) < 2.5, "preset %s: %+.1f and %+.1f dB beside Init", presets::name (i), a, b);
    }
    std::printf ("saved project: %d presets set what they should and nothing else; %+.1f to %+.1f dB beside Init\n", presets::kCount, least, most);
}

// ------------------------------------------------------------------------------------------------ 4. sound

static void testFirstLoad()
{
    // As Bryn will do it: a loop on the track, GO ROUND, nothing else touched.
    Runner r;
    r.run (76800, track);
    CHECK (r.in == r.out && r.in == r.outR, "first load: the track passes through untouched, bit for bit");
    std::unique_ptr<juce::AudioProcessorEditor> ed (r.proc.createEditor());
    auto* go = dynamic_cast<GbButton*> (dynamic_cast<GhostBushAudioProcessorEditor*> (ed.get())->getPanel().findControl (goRound));
    go->press(); go->release();
    const long N = 153600;
    r.run (N * 34, track);                                    // (from the next bar on)
    int falls = 0; double was = 100, first = 0;
    std::printf ("first load:");
    for (int k : { 1, 5, 9, 17, 32 })                         // trip 1, 2, 3, 5, 8
    {
        const auto a = (size_t) (76800 + N * k), b = a + (size_t) N;
        const double level = dB (rmsOf (r.out, a, b)), treble = dB (trebleOf (r.out, 1800, 48000, a, b)) - level; if (treble < was) ++falls; was = treble; if (k == 1) first = treble;
        CHECK (level > -28.0 && level < -12.0, "copy %d is heard (%.1f dB)", k, level);
        std::printf (" copy %d %.1f dB, its treble %.1f below;", k, level, -treble);
    }
    std::printf ("\n");
CHECK (falls == 5 && was - first < -9.0, "GO ROUND: it wears down by itself, trip by trip (%d of 5, %.1f dB)", falls, was - first);
}

static void testSound()
{
    {   // buttons from automation, Logic's Stop and Play
        Runner r; r.record (0, 24064);
        CHECK (r.state (0) == View::Playing && std::fabs (r.view (0).seconds * 48000.0 - 24064) < 1.0, "Record, twice pressed: %g samples", r.view (0).seconds * 48000.0);
        r.run (5120); r.tap ("play1"); r.run (256); CHECK (r.view (0).place < 0.02f, "Play: from the beginning"); set (r.proc, "loop1", 0.0f); r.run (30000); CHECK (r.state (0) == View::Waiting, "Loop off");
        set (r.proc, "hold1", 1.0f); r.run (1024); CHECK (r.state (0) == View::Playing && r.view (0).held, "Hold play"); set (r.proc, "hold1", 0.0f); r.run (1024); CHECK (r.state (0) == View::Waiting, "let go");
        set (r.proc, "loop1", 1.0f); r.tap ("play1"); r.run (512); r.stop(); CHECK (r.state (0) == View::Waiting, "Logic stops"); r.run (512); CHECK (r.state (0) == View::Playing, "Logic plays");
        set (r.proc, goRound, 1.0f); r.run (400000, track); r.tap (GbParams::undo); r.run (512, track); r.run (512, track);
        CHECK (realValue (param (r.proc, goRound)) == 0.0f && r.state (1) == View::Empty && r.state (0) == View::Playing, "Undo ends GO ROUND, its switch goes off, all is as before");
        juce::Thread::sleep (300); r.tap (GbParams::undo); r.proc.tickNow(); CHECK (r.state (1) != View::Empty, "Undo works while Logic is stopped, and is also redo");
    }
    {   // notes on their samples, any channel
        Runner r; r.record (0, 48128); set (r.proc, "loop1", 0.0f); set (r.proc, clicks, 0.0f); r.run (60000); set (r.proc, mix, 1.0f); r.run (4096);
        auto from = r.out.size(); r.midi.addEvent (juce::MidiMessage::noteOn (7, 36, 0.5f), 100); r.run (2048); size_t k = from; while (k < r.out.size() && std::fabs (r.out[k]) < 1e-7f) ++k;
        CHECK (k - from >= 100 && k - from < 112 && r.proc.noteSeen(), "C1 plays sampler 1 from its sample (%d)", (int) (k - from));
        set (r.proc, keysPlay, 1.0f); r.run (60000); r.midi.addEvent (juce::MidiMessage::noteOn (2, 72, 0.5f), 0); r.run (4096); CHECK (r.state (0) == View::Playing && std::fabs (r.view (0).place - 2.0 * 4096 / 48128) < 0.002, "C4: an octave up (%g)", r.view (0).place.load());
        r.midi.addEvent (juce::MidiMessage::noteOn (2, 72, 0.0f), 0); r.run (512); CHECK (r.state (0) == View::Waiting, "a note-on without velocity lets go");
        for (int i = 0; i < 3000; ++i) r.midi.addEvent (juce::MidiMessage::noteOn (1, 48 + i % 80, 0.5f), i % 256); for (int i = 0; i < 128; ++i) r.midi.addEvent (juce::MidiMessage::noteOff (1, i), 255); r.run (512); CHECK (r.state (0) == View::Waiting, "3000 notes in a block: no key hangs");
    }
    {   // bus layouts
        Proc p;
        auto layout = p.getBusesLayout();
        const auto off = juce::AudioChannelSet::disabled(), mono = juce::AudioChannelSet::mono(), stereo = juce::AudioChannelSet::stereo();
        auto ok = [&] (juce::AudioChannelSet in, juce::AudioChannelSet side, juce::AudioChannelSet out)
        {
            layout.inputBuses.getReference (0) = in; layout.inputBuses.getReference (1) = side; layout.outputBuses.getReference (0) = out;
            return p.checkBusesLayoutSupported (layout);
        };
        CHECK (ok (stereo, off, stereo) && ok (mono, off, stereo) && ok (mono, off, mono) && ok (stereo, stereo, stereo) && ok (mono, mono, stereo), "mono, stereo and mono-to-stereo, with and without side chain");
        CHECK (! ok (off, off, stereo) && ! ok (stereo, off, juce::AudioChannelSet::create5point1()), "nothing else");
        // each of them passes the track and wears it down
        for (const auto& [in, out] : { std::pair<juce::AudioChannelSet, juce::AudioChannelSet> { mono, mono }, { mono, stereo }, { stereo, stereo } })
        {
            Proc q; FakeLogic logic; q.setPlayHead (&logic); auto l = q.getBusesLayout(); l.inputBuses.getReference (0) = in; l.inputBuses.getReference (1) = off; l.outputBuses.getReference (0) = out;
            CHECK (q.setBusesLayout (l), "can be set"); q.setRateAndBufferSizeDetails (44100.0, 128); q.prepareToPlay (44100.0, 128); set (q, spread, 1.0f);
            const int n = std::max (in.size(), out.size()); juce::AudioBuffer<float> b (n, 128); juce::MidiBuffer m; bool passes = true; double level = 0;
            for (long k = 0; k < 6000; ++k)
            {
                if (k == 300) set (q, goRound, 1.0f);
                b.clear(); for (int c = 0; c < in.size(); ++c) for (int i = 0; i < 128; ++i) b.setSample (c, i, track (k * 128 + i));
                q.processBlock (b, m); logic.quarters += 128 * 2.5 / 44100; logic.samples += 128;
                for (int c = 0; c < out.size(); ++c) for (int i = 0; i < 128; ++i) { const float v = b.getSample (c, i); if (k < 300 && v != track (k * 128 + i)) passes = false; if (k > 5000) level += (double) v * v; }
            }
            CHECK (passes && level > 1.0, "%d in, %d out: the track passes, then the copies are heard (%g)", in.size(), out.size(), level);
        }
    }
    {   // the side chain stands in for a silent track, from the first sample
        Runner r; r.run (48000, [] (long i) { return hiss (i); }, track); CHECK (r.in == r.out, "with sound on the track the side chain is ignored");
        Runner q; q.run (48128, silence, track); double e = 0; for (size_t i = 0; i < q.out.size(); ++i) e = std::max (e, (double) std::fabs (q.out[i] - track ((long) i))); CHECK (e < 1e-6, "an instrument slot: the side chain from the first sample (%g)", e);
        q.run (48128, [] (long i) { return hiss (i); }, track); CHECK (std::fabs (q.out.back() - hiss (q.clock - 1)) < 1e-6f, "sound on the track takes over"); q.run (48000 * 3, silence, track); CHECK (std::fabs (q.out.back() - track (q.clock - 1)) < 1e-6f, "two seconds of silence: the side chain again");
    }
    {   // over-long and empty blocks
        Runner r (48000.0, 64); juce::AudioBuffer<float> big (r.channels, 40000), none (r.channels, 0); juce::MidiBuffer m; big.clear();
        for (int c = 0; c < 2; ++c) for (int i = 0; i < 40000; ++i) big.setSample (c, i, track (i)); auto before = big; r.proc.processBlock (big, m); r.proc.processBlock (none, m);
        bool same = true; for (int i = 0; i < 40000; ++i) if (big.getSample (1, i) != before.getSample (1, i)) same = false; CHECK (same, "an over-long block passes whole");
    }
    {   // offline bounces: the same, and the recordings are left alone. In the instrument slot too.
        for (const bool slot : { false, true })
        {
            Runner r; auto go = [&] (long n) { if (slot) r.run (n, silence, track); else r.run (n, track); };
            set (r.proc, goRound, 1.0f); set (r.proc, spread, 0.4f); go (600064); r.stop(); const auto was = r.proc.getEngine().save(); std::vector<float> first;
            for (int k = 0; k < 2; ++k)
            {
                r.proc.setNonRealtime (true); r.rewind(); r.out.clear(); go (900096); if (k == 0) first = r.out; else CHECK (first == r.out, "two bounces, the same to the last bit"); r.stop(); r.proc.setNonRealtime (false);
                CHECK (sameRecordings (was, r.proc.getEngine().save()), "a bounce leaves the recordings as they were"); r.clock = r.logic.samples = 777; go (12800); r.stop(); set (r.proc, goRound, 0.0f); set (r.proc, goRound, 1.0f);
            }
            CHECK (rmsOf (first, first.size() / 2, first.size()) > 0.03, "and the copies are in it");
        }
        std::printf ("bounce: identical to the last bit, recordings untouched\n");
    }
}

// ------------------------------------------------------------------------------------------------ 5. the panel

static std::vector<juce::Component*> controlsOf (GhostBushPanel& panel)
{
    std::vector<juce::Component*> controls;
    for (auto* c : panel.getChildren()) if (c != &panel.getBackdrop()) controls.push_back (c);
    return controls;
}

static int checkTexts (GhostBushPanel& panel, const char* what)
{
    using namespace GbStyle;
    const auto boxes = panel.textBoxes();
    int outside = 0, touching = 0, onControl = 0;
    for (size_t i = 0; i < boxes.size(); ++i)
    {
        const auto& b = boxes[i];
        if (b.getX() < 4.0f || b.getRight() > (float) panelW - 4.0f || b.getY() < 0.0f || b.getBottom() > (float) panelH) ++outside;
        for (size_t j = i + 1; j < boxes.size(); ++j)
            if (b.reduced (0.3f).intersects (boxes[j].reduced (0.3f)))
                if (++touching < 8) std::printf ("  %s: texts touch: %s and %s\n", what, b.toString().toRawUTF8(), boxes[j].toString().toRawUTF8());
        for (auto* c : controlsOf (panel))
        {
            const auto r = c->getBounds().toFloat();
            const auto m = r.getCentre();
            const bool round = dynamic_cast<GbKnob*> (c) != nullptr || dynamic_cast<GbButton*> (c) != nullptr;
            const bool hit = round ? b.getConstrainedPoint (m).getDistanceFrom (m) < r.getWidth() * 0.5f - 2.5f : b.reduced (0.3f).intersects (r.reduced (1.0f));
            if (hit && ++onControl < 8)
                std::printf ("  %s: text %s lies on control %s %s\n", what, b.toString().toRawUTF8(), c->getName().toRawUTF8(), c->getBounds().toString().toRawUTF8());
        }
    }
    CHECK (outside == 0 && touching == 0 && onControl == 0, "%s: %d texts: %d off the panel, %d pairs touching, %d on a control",
           what, (int) boxes.size(), outside, touching, onControl);
    return (int) boxes.size();
}

static void testPanel()
{
    using namespace GbStyle;
    const float w = widthOf ("GHOST BUSH", titleFont());
    CHECK (w > 60.0f && w <= titleRight - titleLeft, "title width %.1f fits the title area (%.0f)", w, titleRight - titleLeft);
    std::printf ("title \"GHOST BUSH\": %.1f of %.0f panel units\n", w, titleRight - titleLeft);
    for (int z = 0; z < Proc::kNumZooms; ++z)
    {
        Proc proc;
        proc.setZoom (z);
        std::unique_ptr<juce::AudioProcessorEditor> ed (proc.createEditor());
        const float s = Proc::kZooms[z];
        CHECK (ed->getWidth() == juce::roundToInt (panelW * s) && ed->getHeight() == juce::roundToInt (panelH * s), "zoom %.0f%%: window %d x %d", s * 100.0f, ed->getWidth(), ed->getHeight());
        const auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
        int spill = 0, inside = 0;
        for (int y = (int) (10 * s); y < (int) (40 * s); ++y)
        {
            for (int x = (int) std::ceil (titleLeft * s); x < (int) (titleRight * s); ++x) if (img.getPixelAt (x, y).getBrightness() > 0.6f) ++inside;
            for (int x = (int) std::ceil ((ornamentLeftEnd + 1.5f) * s); x < (int) ((titleLeft - 0.5f) * s); ++x) if (img.getPixelAt (x, y).getBrightness() > 0.6f) ++spill;
            for (int x = (int) std::ceil ((titleRight + 0.5f) * s); x < (int) ((ornamentRightStart - 1.5f) * s); ++x) if (img.getPixelAt (x, y).getBrightness() > 0.6f) ++spill;
        }
        CHECK (inside > 60 && spill == 0, "zoom %.0f%%: title drawn inside its ornaments (%d lit pixels inside, %d outside)", s * 100.0f, inside, spill);
        // The panel's own drawing measures its texts the same at every zoom, so the checks below hold for all of them
        checkTexts (dynamic_cast<GhostBushAudioProcessorEditor*> (ed.get())->getPanel(), "every zoom");
    }

    Runner r;
    auto& proc = r.proc;
    std::unique_ptr<juce::AudioProcessorEditor> edBase (proc.createEditor());
    auto* ed = dynamic_cast<GhostBushAudioProcessorEditor*> (edBase.get());
    if (ed == nullptr) { CHECK (false, "the panel opens"); return; }
    auto& panel = ed->getPanel();
    CHECK (panel.getBackdrop().getCachedComponentImage() != nullptr, "the panel's fixed artwork is stored as a picture");
    const int texts = checkTexts (panel, "first load");

    // Controls: inside the panel, not overlapping, labels and menu entries fit
    const auto controls = controlsOf (panel);
    int menus = 0, tooWide = 0, switches = 0, notFit = 0, outside = 0, overlapping = 0;
    for (auto* c : controls)
    {
        if (c->getX() < 0 || c->getY() < 0 || c->getRight() > panelW || c->getBottom() > panelH) ++outside;
        if (auto* cb = dynamic_cast<juce::ComboBox*> (c))
        {
            ++menus;
            const float room = GbLookAndFeel::menuTextRoom (*cb) + 0.1f;
            for (int i = 0; i < cb->getNumItems(); ++i)
                if (const float t = widthOf (cb->getItemText (i), menuFont()); t > room && ++tooWide < 8) std::printf ("  menu text too wide: %s (%.1f of %.1f)\n", cb->getItemText (i).toRawUTF8(), t, room);
        }
        if (auto* sg = dynamic_cast<GbSegments*> (c)) { ++switches; if (! sg->labelsFit() && ++notFit < 8) std::printf ("  switch labels do not fit: %s\n", sg->getLabels().joinIntoString (",").toRawUTF8()); }
        if (auto* pb = dynamic_cast<GbPush*> (c)) if (! pb->labelFits() && ++notFit < 8) std::printf ("  button label does not fit: %s\n", pb->getName().toRawUTF8());
    }
    auto isRound = [] (juce::Component* c) { return dynamic_cast<GbKnob*> (c) != nullptr || dynamic_cast<GbButton*> (c) != nullptr; };
    for (size_t i = 0; i < controls.size(); ++i)
        for (size_t j = i + 1; j < controls.size(); ++j)
        {
            auto *a = controls[i], *b = controls[j];
            bool hit = a->getBounds().intersects (b->getBounds());
            if (hit && isRound (a) && isRound (b)) hit = a->getBounds().toFloat().getCentre().getDistanceFrom (b->getBounds().toFloat().getCentre()) < 0.5f * (float) (a->getWidth() + b->getWidth());
            if (hit && ++overlapping < 6) std::printf ("  controls overlap: %s (%s) and %s (%s)\n", a->getName().toRawUTF8(), a->getBounds().toString().toRawUTF8(), b->getName().toRawUTF8(), b->getBounds().toString().toRawUTF8());
        }
    CHECK (outside == 0 && overlapping == 0, "%d controls outside the panel, %d pairs overlap", outside, overlapping);
    CHECK (tooWide == 0 && notFit == 0, "%d menu entries too wide (of %d menus), %d labels that do not fit", tooWide, menus, notFit);
    std::printf ("panel: %d texts and %d controls, none touching or overlapping; %d menus and %d switches whose texts all fit\n", texts, (int) controls.size(), menus, switches);

    // Every control of the list is on the panel, and works
    auto mouse = [] (juce::Component* c, float x, float y) { return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), { x, y }, {}, 1.0f, 0, 0, 0, 0, c, c, juce::Time::getCurrentTime(), { x, y }, juce::Time::getCurrentTime(), 1, false); };
    int missing = 0, dead = 0;
    for (auto* p : allParams (proc))
    {
        const auto id = p->paramID;
        auto* c = panel.findControl (id);
        if (c == nullptr) { ++missing; std::printf ("  not on the panel: %s\n", id.toRawUTF8()); continue; }
        const float before = p->getValue(); bool works = c->isEnabled() && (dimOf (*c) > 0.99f) == (id != key);         // (KEY is dimmed while SCALE is off)
        if (auto* k = dynamic_cast<juce::Slider*> (c)) { const double v = k->getMinimum() + 0.3 * (k->getMaximum() - k->getMinimum()); k->setValue (v, juce::sendNotificationSync); works = works && std::fabs (realValue (p) - v) < 1e-3 && p->getValue() != before; }
        else if (auto* m = dynamic_cast<juce::ComboBox*> (c)) for (int i = 1; i <= m->getNumItems(); ++i) { m->setSelectedId (i, juce::sendNotificationSync); works = works && juce::roundToInt (realValue (p)) == i - 1; }
        else if (auto* s = dynamic_cast<GbSegments*> (c)) { const int n = s->getLabels().size(); for (int i = 0; i < juce::jmax (2, n); ++i) { s->mouseDown (mouse (s, ((float) i + 0.5f) * (float) s->getWidth() / (float) n, 8)); works = works && juce::roundToInt (realValue (p)) == (n == 1 ? (before > 0.5f ? 1 : 0) ^ (i % 2 == 0 ? 1 : 0) : i); } }
        else if (auto* b = dynamic_cast<GbButton*> (c)) { b->press(); works = works && p->getValue() > 0.5f; b->release(); works = works && (p->getValue() > 0.5f) == (id == goRound); if (id == goRound) { b->press(); b->release(); } }
        else if (id == GbParams::root) for (int n = 24; n <= 96; ++n) { panel.chooseRoot (n); panel.tickNow(); works = works && proc.readParams().root == n && dynamic_cast<GbPush*> (c)->labelFits(); }
        else if (id != GbParams::undo) works = false;
        if (! works) { ++dead; std::printf ("  %s does not work on the panel\n", id.toRawUTF8()); }
        p->setValueNotifyingHost (before);
    }
    CHECK (missing == 0 && dead == 0, "%d controls not on the panel, %d that do not work", missing, dead);
    CHECK (panel.rootMenu().getNumItems() == 73, "Root note: %d notes", panel.rootMenu().getNumItems());
    r.run (1024); r.tap (GbParams::undo); r.run (1024);

    // Every knob at each end, and in between: the values still fit
    for (const float end : { 0.0f, 0.02f, 0.333f, 0.77f, 0.98f, 1.0f })
    {
        for (auto* p : allParams (proc)) if (dynamic_cast<juce::AudioParameterFloat*> (p) != nullptr) p->setValueNotifyingHost (end);
        panel.tickNow();
        checkTexts (panel, "every knob at one end");
    }
    for (auto* p : allParams (proc)) p->setValueNotifyingHost (p->getDefaultValue());
    panel.tickNow();
    CHECK (panel.shownText ("pitch1") == "0.0" && panel.shownText ("filter1") == "open" && panel.shownText ("mod1") == "off" && panel.shownText ("level1") == "0.0 dB" && panel.shownText (wear) == "50%" && panel.shownText (clicks) == "40%"
           && panel.shownText (spread) == "0%" && panel.shownText (input) == "0.0 dB" && panel.shownText (mix) == "both" && panel.shownText (output) == "0.0 dB", "values as in the approved picture");

    // What it says, step by step
    auto tick = [&] { proc.tickNow(); panel.tickNow(); };
    auto says = [&] (int s, const char* state, const char* right, const char* message, const char* when)
    {
        tick();
        CHECK (panel.stateWords (s) == state && panel.rightWords (s).startsWith (right) && panel.messageWords().startsWith (message), "%s: \"%s\", \"%s\", \"%s\"", when, panel.stateWords (s).toRawUTF8(), panel.rightWords (s).toRawUTF8(), panel.messageWords().toRawUTF8());
        CHECK (widthOf (panel.messageWords(), font (11.5f)) <= 466.0f, "%s: the message fits (%.0f): %s", when, widthOf (panel.messageWords(), font (11.5f)), panel.messageWords().toRawUTF8());
        checkTexts (panel, when);
    };
    auto* rec1 = dynamic_cast<GbButton*> (panel.findControl ("rec1")); auto* play1 = dynamic_cast<GbButton*> (panel.findControl ("play1")); auto* hold1 = dynamic_cast<GbButton*> (panel.findControl ("hold1"));
    auto press = [&] (GbButton* b) { b->press(); b->release(); };
    r.stop(); r.rewind(); r.run (1024, track);
    says (0, "EMPTY", "room 8.0 s", "Play something in Logic and press GO ROUND.", "empty");
    press (rec1); r.run (1024, track); says (0, "NEXT BAR", "room", "REC 1 begins on the next bar.", "waiting for the bar");
    int lit = 0; for (int i = 0; i < 32; ++i) { panel.tickNow(); lit += rec1->lampLit(); } CHECK (lit == 16, "REC blinks while it waits (%d of 32)", lit);
    juce::Thread::sleep (300); says (0, "WAITS FOR PLAY", "room", "REC 1 is waiting: press Play in Logic.", "Logic stopped"); press (rec1); press (rec1);
    r.rewind(); r.run (48128, track); says (0, "RECORDING", "1.00 s", "1 is recording the track. REC again ends it.", "recording"); CHECK (rec1->lampLit() && ! play1->lampLit(), "REC is lit");
    press (rec1); r.run (4096); says (0, "PLAYING", "1.00 s", "", "playing"); CHECK (! rec1->lampLit() && play1->lampLit() && dynamic_cast<GbWave*> (panel.findControl ("wave1"))->showsSound(), "PLAY is lit, the sound is drawn");
    hold1->press(); r.run (512); tick(); CHECK (hold1->lampLit() && ! play1->lampLit(), "HOLD is lit while held"); hold1->release(); r.run (512); says (0, "WAITING", "1.00 s", "", "let go"); CHECK (! hold1->lampLit() && ! play1->lampLit(), "dark");
    set (proc, recStart, 0.0f); press (dynamic_cast<GbButton*> (panel.findControl ("rec2"))); r.run (1024); says (1, "RECORDING", "0.0", "2 records what 1 plays, but 1 is not playing.", "2 records silence"); press (play1); r.run (512); says (1, "RECORDING", "0.0", "2 is recording what 1 plays. REC again ends it.", "2 records 1");
    set (proc, "in2", 2.0f); r.run (512); says (1, "RECORDING", "0.0", "2 is recording the track and what 1 plays.", "both"); press (dynamic_cast<GbButton*> (panel.findControl ("rec2"))); r.run (512); says (1, "PLAYING", "trip 1", "", "a copy");
    set (proc, keysPlay, 5.0f); says (0, "PLAYING", "", "No notes yet. Logic sends them only to an instrument slot.", "keys"); set (proc, keysPlay, 0.0f); set (proc, recStart, 2.0f);
    // GO ROUND, the lines
    CHECK (panel.flowState() == "01110000", "the circle's lines: %s", panel.flowState().toRawUTF8());
    set (proc, "in3", 0.0f); set (proc, "mod2", 0.4f); CHECK (panel.flowState() == "01010100", "3 takes the track; 2 is bent: %s", panel.flowState().toRawUTF8());
    auto* go = dynamic_cast<GbButton*> (panel.findControl (goRound)); press (go); r.run (512, track); CHECK (go->lampLit() && panel.flowState() == "11110100", "GO ROUND lights them all"); says (0, "PLAYING", "", "GO ROUND begins on the next bar.", "GO ROUND waits");
    r.stop(); r.rewind(); r.run (1024, track); says (0, "RECORDING", "0.02 s", "Going round: 1 is recording the track.", "the first recording"); r.run (153600, track); says (0, "PLAYING", "trip 1", "Going round: 2 is recording what 1 plays.", "the first copy"); r.run (153600 * 5, track); says (1, "PLAYING", "trip 2", "Going round: 3 is recording what 2 plays.", "the sixth"); CHECK (panel.stateWords (3) == "WAITING" && panel.rightWords (3) == "trip 1", "4 waits");
    set (proc, copyPlays, 1.0f); r.run (153600, track); says (2, "PLAYING", "trip 2", "Going round: 3 is playing its copy again.", "each copy twice");
    juce::Thread::sleep (300); tick(); says (2, "WAITING", "trip 2", "GO ROUND is on: press Play in Logic.", "Logic stopped"); dynamic_cast<GbPush*> (panel.findControl (GbParams::undo))->click(); tick(); CHECK (! go->lampLit() && panel.rightWords (0) == "1.00 s", "UNDO on the panel: all is back (%s)", panel.rightWords (0).toRawUTF8());
    // SNAP and SCALE show the pitch that is heard; KEY lights up
    r.run (1024); set (proc, "pitch1", 5.4f); set (proc, snap, 2.0f); panel.tickNow(); CHECK (panel.shownText ("pitch1") == "+7.0", "Steps: %s", panel.shownText ("pitch1").toRawUTF8()); set (proc, snap, 0.0f); set (proc, scale, 1.0f); panel.tickNow(); CHECK (panel.shownText ("pitch1") == "+5.0" && dimOf (*panel.findControl (key)) > 0.99f, "C major: %s", panel.shownText ("pitch1").toRawUTF8()); set (proc, scale, 0.0f); panel.tickNow(); CHECK (panel.shownText ("pitch1") == "+5.4", "off");
    // The PRESET and Zoom menus
    auto& menu = panel.getPresetMenu(); CHECK (menu.getNumItems() == presets::kCount && menu.getSelectedId() == 0 && menu.getTextWhenNothingSelected() == "PRESET", "the PRESET menu: %d entries, none chosen", menu.getNumItems());
    for (int i = 0; i < presets::kCount; ++i) { menu.setSelectedId (i + 1, juce::sendNotificationSync); panel.tickNow(); CHECK (proc.shownPreset() == i && std::fabs (proc.readParams().wear - presets::get (i).wear) < 1e-5f, "preset %d", i); checkTexts (panel, presets::name (i)); }
    auto& zoom = panel.getZoomMenu(); zoom.setSelectedId (4, juce::sendNotificationSync); CHECK (zoom.getNumItems() == 5 && proc.getZoom() == 3 && ed->getWidth() == juce::roundToInt (panelW * 1.5f), "Zoom 150%% resizes the window (%d)", ed->getWidth());
    std::printf ("panel: every one of the %d controls works; %d steps of what it says, each fits\n", (int) allParams (proc).size(), 18);
}

// ------------------------------------------------------------------------------------------------ 6. drawing cost

static void testDrawingCost()
{
    for (const int z : { 1, 4 })
    {
        Runner r (48000.0, 512);
        auto& proc = r.proc;
        proc.setZoom (z);
        for (int s = 0; s < 4; ++s) r.record (s, 48128);
        std::unique_ptr<juce::AudioProcessorEditor> edBase (proc.createEditor());
        auto* ed = dynamic_cast<GhostBushAudioProcessorEditor*> (edBase.get());
        const float s = Proc::kZooms[z];
        auto& panel = ed->getPanel();
        r.run (1536); panel.tickNow(); r.run (1536); panel.tickNow();
        auto areas = panel.lastTickAreas();
        CHECK (areas.size() == 0, "zoom %.0f%%: a tick while playing redraws the four pictures and nothing else (%d other parts)", s * 100.0f, areas.size());
        for (const char* id : { "wave1", "wave2", "wave3", "wave4", }) areas.add (panel.findControl (id)->getBounds());
        juce::Image img (juce::Image::ARGB, ed->getWidth(), ed->getHeight(), true);
        juce::RectangleList<int> live;
        for (const auto& a : areas) live.add (a.toFloat().transformedBy (juce::AffineTransform::scale (s)).getSmallestIntegerContainer());
        auto timeIt = [&] (bool liveOnly, int n)
        {
            const auto t0 = std::chrono::steady_clock::now();
            for (int i = 0; i < n; ++i) { juce::Graphics g (img); if (liveOnly) g.reduceClipRegion (live); ed->paintEntireComponent (g, true); }
            return std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - t0).count() / n;
        };
        auto& backdrop = panel.getBackdrop();
        backdrop.setBufferedToImage (false);
        timeIt (false, 3);
        const double whole = timeIt (false, 20);
        backdrop.setBufferedToImage (true);
        timeIt (true, 3);
        const double tick = timeIt (true, 60);
        std::printf ("drawing at zoom %.0f%%: live update %.2f ms, whole panel every time %.2f ms\n", s * 100.0f, tick, whole);
        CHECK (tick < 0.6 * whole, "zoom %.0f%%: the live update (%.2f ms) is much lighter than the whole panel (%.2f ms)", s * 100.0f, tick, whole);
        CHECK (tick < 10.0, "zoom %.0f%%: the live update takes %.2f ms (limit 10 ms; 30 updates a second)", s * 100.0f, tick);
        r.logic.playing = false; r.run (8192); panel.tickNow(); r.run (2048); panel.tickNow();
        CHECK (panel.lastTickAreas().isEmpty(), "nothing moving: nothing is redrawn (%d parts)", panel.lastTickAreas().size());
    }
}

// ------------------------------------------------------------------------------------------------ 7. automation, CPU

static void testAutomation()
{
    for (double rate : { 44100.0, 48000.0, 96000.0 })
    {
        Runner r (rate, 512);
        std::unique_ptr<juce::AudioProcessorEditor> open (r.proc.createEditor());
        auto& panel = dynamic_cast<GhostBushAudioProcessorEditor*> (open.get())->getPanel();
        std::mt19937 g (77u + (unsigned) rate);
        auto ps = allParams (r.proc);
        double top = 0; bool finite = true;
        for (int b = 0; b < 2000; ++b)
        {
            for (auto* p : ps) if (std::uniform_int_distribution<int> (0, p->paramID == goRound ? 60 : 9) (g) == 0) p->setValueNotifyingHost (std::uniform_real_distribution<float> (0.0f, 1.0f) (g));
            if (b % 101 == 0) r.logic.playing = ! r.logic.playing;
            if (b % 151 == 0) r.proc.setNonRealtime (b % 302 == 0);
            for (int k = 0; k < 3; ++k) { const int n = std::uniform_int_distribution<int> (0, 127) (g), at = std::uniform_int_distribution<int> (0, 511) (g); r.midi.addEvent (k == 0 ? juce::MidiMessage::noteOff (1, n) : juce::MidiMessage::noteOn (1, n, 0.7f), at); }
            if (b % 97 == 0) r.proc.applyPreset (b / 97 % presets::kCount);
            r.run (512, [] (long i) { return 2.0f * noiseAt (i, 9); });
            if (b % 5 == 0) panel.tickNow();
            if (b % 211 == 0) { const auto s = saveProject (r.proc); if (b % 422 == 0) openProject (r.proc, s); }
        }
        for (const auto* o : { &r.out, &r.outR }) for (float v : *o) { if (! std::isfinite (v)) finite = false; top = std::max (top, (double) std::fabs (v)); }
        CHECK (finite && top <= 1.0, "automation at %.0f Hz: max %g", rate, top);
        std::printf ("heavy automation through the plugin, every control, %.0f Hz: max output %.2f\n", rate, top);
    }
}

static void testCpu()
{
    Runner r (48000.0, 512);
    for (int s = 0; s < 4; ++s) { r.record (s, 96256); set (r.proc, samplerId (s, sMod), 0.5f); set (r.proc, samplerId (s, sFilter), -0.3f); }
    r.run (4096);
    const auto t0 = std::chrono::steady_clock::now();
    const int blocks = (int) (20.0 * 48000.0 / 512.0);
    for (int b = 0; b < blocks; ++b) { r.buffer.clear(); r.proc.processBlock (r.buffer, r.midi); }
    const double c = std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count() / 20.0 * 100.0;
    std::printf ("plugin cpu (%% of one core, 48 kHz, 512 block), all four playing, filtering and bending each other: %.2f\n", c);
    CHECK (c < 6.0, "all four playing cost %.2f%% (limit 6%%)", c);
}

// ------------------------------------------------------------------------------------------------ pictures

static void writePicture (juce::AudioProcessorEditor& editor, const juce::File& file)
{
    const auto image = editor.createComponentSnapshot (editor.getLocalBounds(), true, 1.0f);
    juce::FileOutputStream out (file);
    out.setPosition (0);
    out.truncate();
    juce::PNGImageFormat().writeImageToStream (image, out);
}

static void writeSnapshots (const juce::File& dir)
{
    dir.createDirectory();
    for (const auto& [zoom, tail] : { std::pair<int, const char*> { 0, "-75" }, { 1, "" }, { 4, "-200" } })
    {
        {
            Runner r; r.proc.setZoom (zoom);
            std::unique_ptr<juce::AudioProcessorEditor> editor (r.proc.createEditor());
            writePicture (*editor, dir.getChildFile (juce::String ("panel-first-load") + tail + ".png"));
        }
        {   // the approved draft's second picture: GO ROUND, 3 records what 2 plays
            Runner r; r.proc.setZoom (zoom);
            set (r.proc, goRound, 1.0f); r.run (153600 * 5, track);
            set (r.proc, "mod1", 0.35f); set (r.proc, "mod2", 0.2f); set (r.proc, "pitch3", -5.04f); set (r.proc, "filter3", -0.24f); set (r.proc, spread, 0.3f); set (r.proc, scale, 2.0f); set (r.proc, key, 2.0f);
            r.run (153600 + 95232, track);
            std::unique_ptr<juce::AudioProcessorEditor> editor (r.proc.createEditor());
            writePicture (*editor, dir.getChildFile (juce::String ("panel-running") + tail + ".png"));
        }
    }
}

// The panel beside the pictures Bryn approved (check/approved, drawn by a browser): averaged over 4 x 4 pixels, because two
// programs never draw an edge quite alike. The only text that may differ is FILTER 3: the draft had a made-up number there.
static void testApprovedPictures()
{
    const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("ghostbush-pictures-" + juce::String (juce::Time::getHighResolutionTicks()));
    writeSnapshots (dir);
    for (const char* name : { "panel-first-load.png", "panel-running.png" })
    {
        const auto a = juce::ImageFileFormat::loadFrom (juce::File (GHOSTBUSH_GOLDEN_DIR).getSiblingFile ("approved").getChildFile (name)), b = juce::ImageFileFormat::loadFrom (dir.getChildFile (name));
        CHECK (a.isValid() && b.isValid() && a.getBounds() == b.getBounds(), "%s: both pictures, the same size", name);
        if (! a.isValid() || a.getBounds() != b.getBounds()) continue;
        int off = 0, blocks = 0; double worst = 0, sum = 0;
        for (int y = 0; y + 4 <= a.getHeight(); y += 4)
            for (int x = 0; x + 4 <= a.getWidth(); x += 4)
            {
                if (juce::Rectangle<int> (590, 334, 60, 20).contains (x, y)) continue;
                double d[3] {}; for (int j = 0; j < 4; ++j) for (int i = 0; i < 4; ++i) { const auto p = a.getPixelAt (x + i, y + j), q = b.getPixelAt (x + i, y + j); d[0] += p.getRed() - q.getRed(); d[1] += p.getGreen() - q.getGreen(); d[2] += p.getBlue() - q.getBlue(); }
                const double e = std::max ({ std::fabs (d[0]), std::fabs (d[1]), std::fabs (d[2]) }) / 16; ++blocks; sum += e; worst = std::max (worst, e); if (e > 60) ++off;
            }
        std::printf ("panel: %s beside the approved picture: average difference %.2f of 255, largest %.0f\n", name, sum / blocks, worst);
        CHECK (off == 0 && sum / blocks < 1.5, "%s: %d of %d places differ from the approved picture (average %.2f, largest %.0f)", name, off, blocks, sum / blocks, worst);
    }
    dir.deleteRecursively();
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    const juce::File golden (GHOSTBUSH_GOLDEN_DIR);
    if (argc > 2 && juce::String (argv[1]) == "--snapshot") { writeSnapshots (juce::File::getCurrentWorkingDirectory().getChildFile (argv[2])); return 0; }
    if (argc > 1 && juce::String (argv[1]) == "--write-golden") { writeGolden (golden); return 0; }
    { Proc proc; testControlList (proc, golden); }
    testSavedProjects (golden);
    testPresets();
    testFirstLoad();
    testSound();
    testPanel();
    testApprovedPictures();
    testDrawingCost();
    testAutomation();
    testCpu();
    std::printf ("plugin checks: %d checks, %d failed\n", checks, failures);
    return failures == 0 ? 0 : 1;
}

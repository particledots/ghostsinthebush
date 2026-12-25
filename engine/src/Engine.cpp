#include <ghostbush/Engine.h>
#include <ghostbush/Pitch.h>

namespace ghostbush
{

Engine::Engine() : banks (new Bank[(size_t) (kSamplers * kBanks)]) { prepare (48000.0); }

void Engine::prepare (double sampleRate)
{
    const std::lock_guard<std::mutex> lock (guard);
    rate = sampleRate > 1000.0 ? sampleRate : 48000.0;
    glide = 1.0 - std::exp (-1.0 / (0.008 * rate));
    for (int s = 0; s < kSamplers; ++s) if (take[(size_t) s].on) endTake (s, true, false);
    if (round == RoundGoes) roundEnds (true);
    for (auto& c : chip) c.prepare (rate);
    last.prepare (rate);
    prm = next;
    wearNow = -1.0;
    startAgain();
    freshStart = true;
}

int Engine::freeBank (int s) const
{
    const auto i = (size_t) s;
    for (int b = 0; b < kBanks; ++b)
    {
        if (b == now.bank[i] || b == before.bank[i] || (kept && (b == keptNow.bank[i] || b == keptBefore.bank[i]))) continue;
        if (b == take[i].into || (recorder == s && b == into)) continue;
        return b;
    }
    return 0;                                                // (can not happen: six are enough)
}

// ------------------------------------------------------------------------------------------------ controls

// Where PITCH puts a sampler's clock, in semitones from the middle.
double Engine::targetPitch (int s) const
{
    const auto i = (size_t) s;
    const double knob = std::min (12.0f, std::max (-12.0f, prm.s[s].pitch));
    if (now.bank[i] < 0 || chip[i].isRecording()) return knob;
    const double made = banks[(size_t) (s * kBanks + now.bank[i])].recPitch;
    const int base = keyNote[i] >= 0 ? keyNote[i] : prm.root;
    double shift = pitch::quantize ((float) (knob - made), prm.snap, prm.scale, prm.key, base);
    if (prm.snap == pitch::SnapOff && prm.scale == 0) shift = knob - made;
    if (keyNote[i] >= 0) shift += keyNote[i] - prm.root;
    return foldSemitones (made + shift);
}

void Engine::aim (int s, bool at)
{
    const auto& k = prm.s[s];
    const double v = k.filter;
    chip[(size_t) s].setKnobs (targetPitch (s), unit (k.mod), std::isfinite (v) ? std::min (1.0, std::max (-1.0, v)) : 0.0, at);
}

void Engine::takeParams (bool at)
{
    prm = next;
    for (int s = 0; s < kSamplers; ++s)
    {
        const auto i = (size_t) s;
        const auto& k = prm.s[s];
        aim (s, at);
        chip[i].setClicks (unit (prm.clicks));
        chip[i].setLoop (k.loop);
        level[i].t = levelGain (k.level);
        static constexpr double side[kSamplers] = { -1.0, 1.0, -0.5, 0.5 };
        const double p = monoNow ? 0.0 : side[s] * unit (prm.spread), a = (p + 1.0) * kPi / 4.0;
        panL[i].t = p == 0.0 ? 1.0 : std::sqrt (2.0) * std::cos (a);
        panR[i].t = p == 0.0 ? 1.0 : std::sqrt (2.0) * std::sin (a);
        auto& r = take[i];
        r.track.t = k.in != FromCircle ? 1.0 : 0.0;
        r.circle.t = k.in != FromTrack ? 1.0 : 0.0;
        if (at) for (auto* g : { &level[i], &panL[i], &panR[i], &r.track, &r.circle }) g->v = g->t;
        if (k.hold != holdKnob[i]) { holdKnob[i] = k.hold; holdButton (s, holdKnob[i] || holdNote[i], false); }
    }
    input.t = inputGain (prm.input);
    trackMix.t = mixTrack (prm.mix);
    samplerMix.t = mixSamplers (prm.mix);
    output.t = levelGain (prm.output);
    aside.t = round == RoundGoes && player >= 0 && prm.trackMode == StepsAside ? 0.0 : 1.0;
    if (at) { for (auto* g : { &input, &trackMix, &samplerMix, &output, &aside }) g->v = g->t; wearSmooth = unit (prm.wear); }
}

// ------------------------------------------------------------------------------------------------ playing

void Engine::startPlaying (int s, int key, bool withPop)
{
    const auto i = (size_t) s;
    auto* b = bankOf (now, s);
    if (b == nullptr || b->length < 1.0 || chip[i].isRecording()) return;
    keyNote[i] = key;
    aim (s, false);
    chip[i].play (b, prm.s[s].loop, withPop ? -0.22 * unit (prm.clicks) : 0.0);
}

void Engine::playButton (int s, bool fromNote)
{
    const auto i = (size_t) s;
    if (round == RoundGoes || now.bank[i] < 0 || take[i].on) return;       // REC wins, as on the chip
    if (! fromNote) now.goes[i] = true;
    if (live) startPlaying (s, -1, true);
}

void Engine::holdButton (int s, bool on, bool fromNote)
{
    const auto i = (size_t) s;
    if (on == holding[i]) return;
    if (on)
    {
        if (round == RoundGoes || now.bank[i] < 0 || take[i].on) return;
        holding[i] = true;
        startPlaying (s, -1, true);
        return;
    }
    holding[i] = false;
    if (! take[i].on && round != RoundGoes) stopPlaying (s);
    if (! fromNote) now.goes[i] = false;
}

void Engine::recButton (int s)
{
    const auto i = (size_t) s;
    if (round != RoundOff) return;
    if (take[i].on) { endTake (s, true, true); return; }
    waiting[i] = ! waiting[i];
}

void Engine::note (const NoteEvent& e)
{
    if (e.note < 0)
    {
        for (int s = 0; s < kSamplers; ++s)
        {
            const auto i = (size_t) s;
            if (holdNote[i]) { holdNote[i] = false; holdButton (s, holdKnob[i], true); }
            if (keyNote[i] >= 0 && prm.keysMode == KeysHeld && chip[i].isPlaying()) stopPlaying (s);
        }
        return;
    }
    if (e.note < kNotePlay || e.note > 127) return;
    if (e.note < kNoteKeys)
    {
        const int s = (e.note - kNotePlay) % kSamplers;
        const auto i = (size_t) s;
        if (e.note < kNoteHold)     { if (e.on) playButton (s, true); }
        else if (e.note < kNoteRec) { holdNote[i] = e.on; holdButton (s, holdKnob[i] || e.on, true); }
        else if (e.on)              recButton (s);
        return;
    }
    if (prm.keysPlay == KeysOff || round == RoundGoes) return;
    auto can = [this] (int s) { return now.bank[(size_t) s] >= 0 && ! take[(size_t) s].on; };
    if (! e.on)
    {
        if (prm.keysMode != KeysHeld) return;
        for (int s = 0; s < kSamplers; ++s) if (keyNote[(size_t) s] == e.note && ! take[(size_t) s].on) stopPlaying (s);
        return;
    }
    if (prm.keysPlay == KeysInTurn)
    {
        int who = -1;                                        // the next one that is free, else the next one
        for (int k = 0; k < kSamplers && who < 0; ++k) if (const int s = (turn + k) % kSamplers; can (s) && ! chip[(size_t) s].isPlaying()) who = s;
        for (int k = 0; k < kSamplers && who < 0; ++k) if (const int s = (turn + k) % kSamplers; can (s)) who = s;
        if (who < 0) return;
        turn = (who + 1) % kSamplers;
        startPlaying (who, e.note, true);
        return;
    }
    for (int s = 0; s < kSamplers; ++s) if (playsByKeys (s) && can (s)) startPlaying (s, e.note, true);
}

// ------------------------------------------------------------------------------------------------ recording by hand

// LENGTH, halved until it fits the memory at this clock.
double Engine::lengthUnits (double clock, bool& quarters) const
{
    const double room = kCells / clock;
    quarters = prm.length != UntilFull;
    if (! quarters) return room;
    const double beat = song.beatLength > 0.01 ? song.beatLength : 1.0, bar = song.barLength > 0.01 ? song.barLength : 4.0;
    double q = prm.length == OneBeat ? beat : prm.length == TwoBeats ? 2.0 * beat : prm.length == OneBar ? bar : prm.length == TwoBars ? 2.0 * bar : 4.0 * bar;
    const double seconds = 1.0 / (perSample * rate);         // in one quarter
    while (q * seconds > room * (1.0 + 1.0e-9)) q *= 0.5;
    return q;
}

void Engine::beginTake (int s, double past)
{
    const auto i = (size_t) s;
    auto& r = take[i];
    waiting[i] = false;
    before = now; haveBefore = true;
    keyNote[i] = -1; holding[i] = false;
    const bool copy = prm.s[s].in != FromTrack;
    const double at = std::min (12.0f, std::max (-12.0f, prm.s[s].pitch)), clock = clockHz (at);
    r.all = lengthUnits (clock, r.quarters);
    r.timed = r.quarters;
    r.units = r.first = r.quarters ? past : 0.0;
    r.into = freeBank (s);
    r.on = true;
    r.track.v = r.track.t; r.circle.v = r.circle.t;
    const double seconds = r.quarters ? r.all / (perSample * rate) : r.all;
    auto* b = bankAt (s, r.into);
    b->recPitch = (float) at; b->round = false;
    const int from = (s + kSamplers - 1) % kSamplers;
    b->copy = copy && now.bank[(size_t) from] >= 0 ? bankOf (now, from)->copy + 1 : 0;
    chip[i].record (b, at, seconds, copy, 5u + (uint32_t) s + 16u * takes[i]++, unit (prm.wear));
}

void Engine::endTake (int s, bool keep, bool thenPlay)
{
    const auto i = (size_t) s;
    auto& r = take[i];
    if (! r.on) return;
    r.on = false;
    const double inc = r.quarters ? perSample : 1.0 / rate;
    // At its end by LENGTH: exactly that long, also when that is no whole number of samples or cells.
    const bool whole = r.timed && std::fabs (r.all - r.units) <= 0.75 * inc;
    const double cells = whole ? chip[i].recorded() + (r.first + r.all - r.units) / inc * chip[i].recStep() : chip[i].recorded();
    if (! keep || cells < 0.02 * kMiddleClock * 0.5) { chip[i].drop(); r.into = -1; aim (s, false); return; }     // (a slip of the finger is no recording)
    chip[i].close (cells);
    now.bank[i] = r.into; now.goes[i] = true;
    r.into = -1;
    aim (s, false);
    if (thenPlay && prm.s[s].loop && ! playsByKeys (s)) startPlaying (s, -1, false);
}

// Back to before the last REC press or GO ROUND, all four samplers. Again: forward.
void Engine::undoAll()
{
    if (round != RoundOff) { if (round == RoundGoes) roundEnds (true); round = RoundOff; }
    if (prm.goRound) { roundBarred = true; roundStopped = true; }
    for (int s = 0; s < kSamplers; ++s) { waiting[(size_t) s] = false; endTake (s, false, false); }
    if (! haveBefore) return;
    const Set was = now;
    std::swap (now, before);
    for (int s = 0; s < kSamplers; ++s)
    {
        const auto i = (size_t) s;
        const bool other = was.bank[i] != now.bank[i];
        if (now.bank[i] < 0 || ! now.goes[i]) { stopPlaying (s); aim (s, false); continue; }
        if ((other || ! chip[i].isPlaying()) && prm.s[s].loop && rolling() && ! playsByKeys (s) && live) startPlaying (s, -1, true);
        else if (other) stopPlaying (s);
        aim (s, false);
    }
}

// ------------------------------------------------------------------------------------------------ GO ROUND
//
// Sampler 1 records the track for one LENGTH, 2 records what 1 plays, 3 what 2 plays, 4 what 3 plays, 1 what 4 plays ...
// Only the newest finished copy is heard; the others wait.

void Engine::roundWaits()
{
    round = RoundWaits;
    copies = 0; rest = 0; player = recorder = into = -1;
    for (auto& w : waiting) w = false;
}

void Engine::roundBegins (double past)
{
    for (int s = 0; s < kSamplers; ++s) endTake (s, true, false);
    if (roundNew) { before = now; haveBefore = true; roundNew = false; }
    for (int s = 0; s < kSamplers; ++s) { stopPlaying (s); holding[(size_t) s] = false; now.goes[(size_t) s] = false; chip[(size_t) s].limiter.g = 1.0; }
    round = RoundGoes;
    copies = 0; rest = 0; player = recorder = into = -1;
    all = 0.0;
    roundRecords (past);
}

void Engine::roundRecords (double past)
{
    // One LENGTH for all four, so it has to fit the smallest memory. It can get shorter on the way (PITCH, tempo), never longer.
    double fastest = 0.0;
    for (int s = 0; s < kSamplers; ++s) fastest = std::max (fastest, clockHz (std::min (12.0f, std::max (-12.0f, prm.s[s].pitch))));
    const bool first = copies == 0;
    bool q = true;
    const double fits = lengthUnits (fastest, q);
    if (first) { inQuarters = q; all = fits; } else if (q == inQuarters) all = std::min (all, fits);
    if (! inQuarters) past = 0.0;
    units = firstUnits = past;

    recorder = (int) (copies % kSamplers);
    const auto i = (size_t) recorder;
    into = freeBank (recorder);
    auto* b = bankAt (recorder, into);
    b->recPitch = std::min (12.0f, std::max (-12.0f, prm.s[recorder].pitch));
    b->round = true; b->copy = (int) std::min (1000000L, copies);
    const double seconds = inQuarters ? all / (perSample * rate) : all;
    chip[i].record (b, b->recPitch, seconds, copies > 0, 1000u + (uint32_t) copies, unit (prm.wear));
    keyNote[i] = -1;
    auto& r = take[i];
    r.track.v = r.track.t; r.circle.v = r.circle.t;
    ++copies;
    rest = copyTimes (prm.copyPlays) - 1;
}

void Engine::roundTurns()
{
    const double inc = inQuarters ? perSample : 1.0 / rate;
    const double late = units - all;                         // less than a sample; the next LENGTH is that much shorter, so it stays in time
    if (recorder >= 0)
    {
        const auto i = (size_t) recorder;
        chip[i].close (chip[i].recorded() + (firstUnits + all - units) / inc * chip[i].recStep());
        now.bank[i] = into;
        if (player >= 0) { chip[(size_t) player].stop (false); keyNote[(size_t) player] = -1; now.goes[(size_t) player] = false; }
        player = recorder; recorder = into = -1;
        now.goes[(size_t) player] = true;
        rest = copyTimes (prm.copyPlays) - 1;
        startPlaying (player, -1, copies > 1);
    }
    else
    {
        startPlaying (player, -1, true);                     // the same copy once more
        if (rest > 0) --rest;
        rest = std::min (rest, copyTimes (prm.copyPlays) - 1);
    }
    units = late;
    if (rest == 0) roundRecords (late);
}

// GO ROUND is switched off, or Logic stops. The copy being made is dropped; the newest finished one stays.
void Engine::roundEnds (bool stopAll)
{
    if (recorder >= 0) { chip[(size_t) recorder].drop(); const int s = recorder; recorder = into = -1; aim (s, false); }
    if (stopAll && player >= 0) stopPlaying (player);
    round = RoundOff;
    player = -1;
}

// ------------------------------------------------------------------------------------------------ Logic's Play and Stop

void Engine::startAgain()
{
    for (auto& c : chip) c.clear();
    keyNote.fill (-1); holding.fill (false); holdNote.fill (false); holdKnob.fill (false); takes.fill (0);
    turn = 0; count = 0; last.g = 1.0;
    round = RoundOff; player = recorder = into = -1; copies = 0;
    takeParams (true);
}

void Engine::logicStarts()
{
    logicStops();                                            // (should it have stopped without a word)
    startAgain();
    if (prm.goRound && ! roundBarred) { roundWaits(); return; }
    for (int s = 0; s < kSamplers; ++s)
        if (now.goes[(size_t) s] && prm.s[s].loop && ! playsByKeys (s) && ! holding[(size_t) s]) startPlaying (s, -1, true);
}

void Engine::logicStops()
{
    for (int s = 0; s < kSamplers; ++s) endTake (s, true, false);
    if (round == RoundGoes) roundEnds (true);
    round = RoundOff;
    for (int s = 0; s < kSamplers; ++s) { stopPlaying (s); holding[(size_t) s] = false; holdNote[(size_t) s] = false; }
}

void Engine::buttons()
{
    const int b = pressed.exchange (0);
    if (b == 0) return;
    if (b & BtnUndo) undoAll();
    for (int s = 0; s < kSamplers; ++s)
    {
        if (b & (BtnRec << s)) recButton (s);
        if (b & (BtnPlay << s)) playButton (s, false);
    }
}

// ------------------------------------------------------------------------------------------------ sound

void Engine::process (const float* inL, const float* inR, float* outL, float* outR, int n, Transport t, const NoteEvent* notes, int noteCount, bool mono)
{
    if (n <= 0) return;
    const std::lock_guard<std::mutex> lock (guard);
    const auto time = nowMs();
    // Logic may stop calling when it is stopped, without a word: playing now is then a new start. But a mere hiccup while
    // playing (the song goes on exactly where it was) is not.
    if (! offline && time - lastAudio.load() > 250 && (t.position < 0 || expected < 0 || std::llabs (t.position - expected) > 4096)) freshStart = true;
    expected = t.known && t.playing && t.position >= 0 ? t.position + n : -1;
    lastAudio.store (time);

    const bool turned = mono != monoNow;
    monoNow = mono;
    live = true;
    song = t;
    const double bpm = t.musical && t.perMinute > 1.0 ? t.perMinute : 120.0;
    perSample = bpm / 60.0 / rate;
    const bool starts = t.known ? t.playing && (! seenSong || ! wasPlaying || freshStart) : freshStart;
    const bool stops = t.known && ! t.playing && (! seenSong || wasPlaying);
    if (starts) { prm = next; logicStarts(); }
    else if (stops) logicStops();
    if (t.known) { wasPlaying = t.playing; seenSong = true; }
    freshStart = false;
    takeParams (turned);

    // GO ROUND's switch
    if (prm.goRound != roundWas) { roundWas = prm.goRound; roundNew = prm.goRound; if (! prm.goRound) roundBarred = false; }
    if (! prm.goRound && round != RoundOff) { if (round == RoundGoes) roundEnds (false); round = RoundOff; }
    if (prm.goRound && ! roundBarred && round == RoundOff && rolling()) roundWaits();
    buttons();

    grid.begin (prm.recStart == NextBar, t, rate, n);
    const bool lines = prm.recStart != AtOnce && t.known && t.playing && t.musical;     // else there is nothing to wait for
    const bool mayStart = prm.recStart == AtOnce || rolling();
    const double secondsStep = 1.0 / rate;

    int e = 0;
    for (int i = 0; i < n; ++i)
    {
        for (; e < noteCount && (notes[e].at <= i || i == n - 1); ++e) note (notes[e]);

        // ---- what begins and ends on this sample ----
        const bool line = grid.hit (i);
        const bool go = lines ? line : mayStart;
        const double past = lines && line ? grid.pastLine() : 0.0;
        for (int s = 0; s < kSamplers; ++s)
        {
            const auto k = (size_t) s;
            auto& r = take[k];
            if (r.on)
            {
                const double inc = r.quarters ? perSample : secondsStep;
                const bool over = r.timed && r.units >= r.all - 0.4999 * inc;
                const bool full = chip[k].memoryFull() && (! r.timed || r.units < 0.98 * r.all);     // (a wobble may fill it a moment early)
                if (over || full) endTake (s, true, true);
            }
        }
        for (int s = 0; s < kSamplers; ++s) if (go && waiting[(size_t) s]) beginTake (s, past);
        if (round == RoundWaits && go && rolling()) roundBegins (past);
        else if (round == RoundGoes && units >= all - 0.4999 * (inQuarters ? perSample : secondsStep)) roundTurns();
        aside.t = round == RoundGoes && player >= 0 && prm.trackMode == StepsAside ? 0.0 : 1.0;

        if ((count++ & 15) == 0)
        {
            for (auto& c : chip) c.control (16);
            const double w = unit (prm.wear);
            if (w != wearSmooth) { wearSmooth += (w - wearSmooth) * std::min (1.0, 16.0 * glide); if (std::fabs (w - wearSmooth) < 1.0e-5) wearSmooth = w; }
            if (wearSmooth != wearNow) { wearNow = wearSmooth; wear.set (wearNow, rate); }
        }

        // ---- the four chips ----
        float l = inL[i], r = inR != nullptr ? inR[i] : l;
        if (! std::isfinite (l)) l = 0.0f;
        if (! std::isfinite (r)) r = 0.0f;
        const double in = 0.5 * ((double) l + r) * input.step (glide);
        const double was[kSamplers] = { chip[0].out(), chip[1].out(), chip[2].out(), chip[3].out() };
        double feed[kSamplers], sumL = 0.0, sumR = 0.0;
        for (int s = 0; s < kSamplers; ++s)
        {
            const auto k = (size_t) s;
            const double o = chip[k].run (was[s ^ 1], feed[s]), g = level[k].step (glide);
            const double gl = panL[k].step (glide), gr = panR[k].step (glide);
            sumL += o * g * gl; sumR += o * g * gr;
        }
        for (int s = 0; s < kSamplers; ++s)
        {
            const auto k = (size_t) s;
            auto& tk = take[k];
            const double fromCircle = feed[(s + kSamplers - 1) % kSamplers];
            if (tk.on)
            {
                const double x = tk.track.step (glide) * in + tk.circle.step (glide) * fromCircle;
                chip[k].take (chip[k].isCopy() ? x * chip[k].limiter.gain (std::fabs (x), 0.7) : x, wear, tk.units / tk.all);
                tk.units += tk.quarters ? perSample : secondsStep;
            }
            else if (s == recorder && round == RoundGoes)
            {
                if (copies == 1) chip[k].take (in, wear, units / all);
                else
                {
                    const double x = fromCircle + tk.track.step (glide) * tk.circle.step (glide) * in;       // (BOTH)
                    chip[k].take (x * chip[k].limiter.gain (std::fabs (x), 0.7), wear, units / all);
                }
            }
        }
        if (round == RoundGoes) units += inQuarters ? perSample : secondsStep;

        // ---- the mix ----
        const double tg = trackMix.step (glide) * aside.step (glide), sg = samplerMix.step (glide), og = output.step (glide);
        double a = (tg * l + sg * sumL) * og, b = (tg * r + sg * sumR) * og;
        const double safe = last.gain (std::max (std::fabs (a), std::fabs (b)), 1.0);
        if (safe != 1.0) { a *= safe; b *= safe; }
        outL[i] = (float) a;
        if (outR != nullptr) outR[i] = (float) b;
    }
    show();
}

// ------------------------------------------------------------------------------------------------ other threads

void Engine::setOffline (bool on)
{
    const std::lock_guard<std::mutex> lock (guard);
    if (on == offline) return;
    logicStops();
    if (on) { kept = true; keptNow = now; keptBefore = before; keptHaveBefore = haveBefore; }
    else if (kept) { now = keptNow; before = keptBefore; haveBefore = keptHaveBefore; kept = false; waiting.fill (false); }
    offline = on;
    freshStart = true;
    show();
}

Recordings Engine::save()
{
    const std::lock_guard<std::mutex> lock (guard);
    const Set& set = kept ? keptNow : now;
    Recordings all4;
    for (int s = 0; s < kSamplers; ++s)
    {
        const auto* b = bankOf (set, s);
        if (b == nullptr) continue;
        auto& r = all4[(size_t) s];
        r.cells.assign (b->cell.begin(), b->cell.begin() + std::min (kCells, (int) std::ceil (b->length)));
        r.length = b->length; r.recPitch = b->recPitch; r.copy = b->copy; r.round = b->round; r.goes = set.goes[(size_t) s];
    }
    return all4;
}

void Engine::load (const Recordings& all4)
{
    const std::lock_guard<std::mutex> lock (guard);
    for (int s = 0; s < kSamplers; ++s) endTake (s, false, false);
    if (round == RoundGoes) roundEnds (true);
    round = RoundOff;
    waiting.fill (false);
    pressed = 0;
    kept = false; haveBefore = false; before = Set(); now = Set();
    for (int s = 0; s < kSamplers; ++s)
    {
        stopPlaying (s);
        const auto& r = all4[(size_t) s];
        if (r.cells.empty() || ! (r.length >= 1.0)) continue;
        // (the chip may still be fading out the old sound, but it reads no cells for that)
        auto* b = bankAt (s, 0);
        b->cell.fill (0);
        const auto many = std::min (r.cells.size(), (size_t) kCells);
        for (size_t c = 0; c < many; ++c) b->cell[c] = (int16_t) std::min (380, std::max (-380, (int) r.cells[c]));
        b->length = std::min (r.length, (double) kCells);
        b->recPitch = std::isfinite (r.recPitch) ? std::min (12.0f, std::max (-12.0f, r.recPitch)) : 0.0f;
        b->copy = std::max (0, r.copy); b->round = r.round;
        b->picture (b->length);
        now.bank[(size_t) s] = 0; now.goes[(size_t) s] = r.goes;
    }
    if (offline) { kept = true; keptNow = now; keptBefore = before; keptHaveBefore = false; }
    freshStart = true;
    show();
}

void Engine::idle (const Params& p)
{
    if (audioRunning()) return;
    const std::lock_guard<std::mutex> lock (guard);
    if (audioRunning() || offline) return;
    // No sound is asked for: Logic is stopped. What was going on is over.
    if (! freshStart) { logicStops(); freshStart = true; }
    prm = p;
    live = false;
    song.known = true; song.playing = false;
    if (prm.goRound != roundWas) { roundWas = prm.goRound; roundNew = prm.goRound; if (! prm.goRound) roundBarred = false; }
    buttons();
    show();
}

void Engine::show()
{
    for (int s = 0; s < kSamplers; ++s)
    {
        const auto i = (size_t) s;
        auto& v = views[i];
        const auto& c = chip[i];
        const Bank* b = c.isRecording() ? c.recordsTo() : bankOf (now, s);
        const bool rec = c.isRecording();
        v.state = rec ? SamplerView::Recording : b == nullptr ? SamplerView::Empty : c.isPlaying() ? SamplerView::Playing : SamplerView::Waiting;
        v.pending = waiting[i];
        v.held = holding[i];
        v.bank = b;
        v.copy = b != nullptr ? b->copy : 0;
        v.round = b != nullptr && b->round;
        v.recPitch = b != nullptr ? b->recPitch : 0.0f;
        const bool mine = s == recorder && round == RoundGoes;
        const double gone = mine ? units / all : take[i].on ? (take[i].timed ? take[i].units / take[i].all : c.recorded() / kCells) : c.place();
        v.place = (float) std::min (1.0, std::max (0.0, gone));
        const double secs = mine ? (inQuarters ? units / (perSample * rate) : units) : take[i].on ? (take[i].quarters ? take[i].units / (perSample * rate) : take[i].units)
                                 : b != nullptr ? b->length / clockHz (b->recPitch) : 0.0;
        v.seconds = (float) secs;
        v.silent = take[i].on && prm.s[s].in == FromCircle && ! chip[(size_t) ((s + kSamplers - 1) % kSamplers)].isPlaying();
    }
    const bool wants = prm.goRound && ! roundBarred;
    roundSeen.state = round == RoundGoes ? (player >= 0 ? RoundView::Going : RoundView::FirstRecording) : round == RoundWaits ? RoundView::WaitsForLine : wants ? RoundView::WaitsForLogic : RoundView::Off;
    roundSeen.plays = player;
    roundSeen.records = recorder;
}

} // namespace ghostbush

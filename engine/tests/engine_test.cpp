// The Ghost Bush engine test. Plain C++, no plugin code. "engine_test [amount] [nocpu]"; fails if any check fails.
//
//   1. It sounds like the samples Bryn approved (the simulation they were made with runs beside it).
//   2. REC, LENGTH, GO ROUND: on the sample, at any block size and tempo; loops stay in time.
//   3. WEAR grows evenly, never dies, never blows up.  4. The limiter's ceiling.  5. No clicks from any moved control.
//   6. Two bounces are identical, and a bounce leaves the recordings alone.  7. Every sample rate.
//   8. SNAP, SCALE, KEY against a separate search.  9. Buttons, notes, UNDO, saving.  10. Random use of everything, and two
//   threads.  11. CPU.

#include "approved/approved_scenes.h"
#include <ghostbush/Engine.h>
#include <ghostbush/Pitch.h>
#include <ghostbush/Presets.h>

#include <cstdio>
#include <cstring>
#include <functional>
#include <random>
#include <string>
#include <thread>

using namespace ghostbush;
using Sound = std::vector<float>;
using State = SamplerView::State;

static int checks = 0, failures = 0;
#define CHECK(cond, ...)                                          \
    do {                                                          \
        ++checks;                                                 \
        if (! (cond)) {                                           \
            std::printf ("FAIL line %d: %s   ", __LINE__, #cond); \
            std::printf (__VA_ARGS__);                            \
            std::printf ("\n");                                   \
            ++failures;                                           \
        }                                                         \
    } while (0)

static double rms (const Sound& a, size_t from = 0, size_t n = (size_t) -1)
{
    n = std::min (n, a.size() - from); double s = 0; for (size_t i = from; i < from + n; ++i) s += (double) a[i] * a[i];
    return std::sqrt (s / (double) std::max<size_t> (1, n));
}
static double dB (double x) { return 20.0 * std::log10 (x + 1.0e-12); }
static double differenceDb (const Sound& a, const Sound& b, size_t from, size_t n)       // of a against b
{
    double e = 0, s = 0; for (size_t i = from; i < from + n; ++i) { const double d = (double) a[i] - b[i]; e += d * d; s += (double) b[i] * b[i]; }
    return 10.0 * std::log10 (e / (s + 1e-30) + 1e-30);
}
static double peak (const Sound& a, size_t from = 0) { double m = 0; for (size_t i = from; i < a.size(); ++i) m = std::max (m, (double) std::fabs (a[i])); return m; }
// How much there is above a frequency (a steep high-pass)
static double above (const Sound& a, double hz, double rate, size_t from = 0, size_t n = (size_t) -1)
{
    Svf x, y; Corner c; c.set (hz, rate); x.set (c, 1.0 / 0.5412); y.set (c, 1.0 / 1.3066); double s = 0, l, h; n = std::min (n, a.size() - from);
    for (size_t i = from; i < from + n; ++i) { x.run (a[i], l, h); y.run (h, l, h); s += h * h; }
    return std::sqrt (s / (double) n);
}

using Input = std::function<float (long)>;
static Input silence() { return [] (long) { return 0.0f; }; }
static Input sine (double hz, double rate, double level = 0.3) { return [=] (long i) { return (float) (level * std::sin (2.0 * kPi * hz * (double) i / rate)); }; }
static float noiseAt (long i, uint32_t seed) { return 0.4f * (2.0f * chance (seed, (uint32_t) i) - 1.0f); }

static Sound phrase()
{
    static Sound p;
    if (p.empty())
    {
        FILE* f = std::fopen (GHOSTBUSH_TEST_DIR "/approved/phrase.s16", "rb");
        if (f == nullptr) { std::printf ("FAIL: the test phrase is missing\n"); std::exit (1); }
        int16_t v; while (std::fread (&v, 2, 1, f) == 1) p.push_back ((float) v / 32767.0f);
        std::fclose (f);
    }
    return p;
}

// Logic, played by hand: a song position that moves, blocks of any size.
struct Song
{
    Engine e; Params p; Transport t; double rate, bpm; int block; long at = 0;       // at: samples into the song
    bool mono = false; double startQuarters = 0.0; Sound out, right; std::vector<NoteEvent> notes; std::function<void (long)> each; std::mt19937* anyBlock = nullptr;
    explicit Song (double bpm_ = 150.0, double rate_ = 48000.0, int block_ = 256) : rate (rate_), bpm (bpm_), block (block_)
    {
        e.prepare (rate); t.known = t.playing = t.musical = true; t.perMinute = bpm;
    }
    double quarters() const { return startQuarters + (double) at / rate * bpm / 60.0; }
    void run (long n, const Input& in)
    {
        std::vector<float> l, r;
        while (n > 0)
        {
            int m = anyBlock != nullptr ? 1 + (int) ((*anyBlock)() % 700) : block; m = (int) std::min<long> (m, n);
            l.resize ((size_t) m); r.resize ((size_t) m);
            if (each) each (at);
            for (int i = 0; i < m; ++i) l[(size_t) i] = r[(size_t) i] = in (at + i);
            t.quarters = quarters(); t.position = at; t.barStart = std::floor (t.quarters / t.barLength + 1e-9) * t.barLength;
            e.setParams (p);
            e.process (l.data(), r.data(), l.data(), mono ? nullptr : r.data(), m, t, notes.data(), (int) notes.size(), mono);
            notes.clear();
            out.insert (out.end(), l.begin(), l.end()); right.insert (right.end(), r.begin(), r.end());
            if (t.playing) at += m;
            n -= m;
        }
    }
    void quiet (long n) { run (n, silence()); }
    void stop (long n = 2048) { t.playing = false; quiet (n); t.playing = true; }
    void tap (int buttons) { e.press (buttons); }
    int state (int s) const { return e.view (s).state.load(); }
    double place (int s) const { return e.view (s).place.load(); }
    // a recording by hand of n samples, on sampler s, straight from the track
    void record (int s, long n, const Input& in)
    {
        const auto was = p; p.recStart = AtOnce; p.length = UntilFull; p.s[s].in = FromTrack; tap (BtnRec << s); run (n, in); tap (BtnRec << s);
        p = was; quiet (1);
    }
};

// ------------------------------------------------------------------------------------------------ 1. the approved sound

static void testApproved (int trips)
{
    const auto ph = phrase(); const long N = (long) ph.size();
    CHECK (N == 153600, "the phrase is 2 bars at 150 (%ld)", N);
    auto track = [&] (long i) { return ph[(size_t) (i % N)]; };
    for (const double w : { 0.5, 0.0, 1.0 })
    {
        const int passes = w == 0.5 ? 4 * trips + 1 : 9;
        const auto want = approved::round (ph, w, passes);
        Song s; s.p.goRound = true; s.p.mix = 1.0f; s.p.wear = (float) w; s.run (N * (passes + 1), track);
        double worst = -300; for (int k = 1; k <= passes; ++k) { Sound a (s.out.begin() + k * N, s.out.begin() + (k + 1) * N); worst = std::max (worst, differenceDb (a, want[(size_t) k], 0, (size_t) N - 1)); }
        CHECK (worst < -60.0, "GO ROUND at WEAR %.0f%%: copies 1 to %d differ by %.1f dB", w * 100, passes, worst);
        std::printf ("approved: GO ROUND at WEAR %.0f%%, copies 1 to %d: difference %.0f dB\n", w * 100, passes, worst);
    }
    for (const double pitch : { 0.0, -12.0, 12.0 })
    {
        const auto want = approved::pitched (ph, pitch, 158400);
        Song s; s.p.mix = 1.0f; s.p.s[0].loop = false; s.p.recStart = AtOnce; s.tap (BtnRec); s.run (N, track); s.quiet (4800);
        CHECK (s.state (0) == State::Waiting, "recorded, LOOP off: it waits"); s.p.s[0].pitch = (float) pitch; s.p.s[0].loop = true; s.quiet (24000);
        s.out.clear(); s.tap (BtnPlay); s.quiet (158400);
        const double d = differenceDb (s.out, want, 1500, 150000); CHECK (d < -60.0, "PITCH %+.0f: %.1f dB", pitch, d); std::printf ("approved: PITCH %+.0f: difference %.0f dB\n", pitch, d);
    }
    {
        const auto want = approved::filtered (ph); const long n = (long) want.size();
        Song s (150, 48000, 16); s.p.mix = 1.0f; s.p.s[0].filter = -1.0f; s.p.recStart = AtOnce; s.tap (BtnRec);
        s.each = [&] (long at) { if (at >= N) s.p.s[0].filter = (float) approved::filterAt ((double) (at - N) / (double) n); };
        s.run (N, track); s.out.clear(); s.quiet (n);
        // (the knob glides, so it is a few ms behind)
        double worst = 0; for (long a = 9600; a + 9600 < n; a += 9600) worst = std::max (worst, std::fabs (dB (rms (s.out, (size_t) a, 9600)) - dB (rms (want, (size_t) a, 9600))));
        const double d = differenceDb (s.out, want, 1500, (size_t) n - 3000); CHECK (d < -30.0 && worst < 0.4, "FILTER from end to end: %.1f dB, levels within %.2f dB", d, worst); std::printf ("approved: FILTER from end to end: difference %.0f dB\n", d);
    }
    {
        const auto want = approved::pair (ph); const long n = (long) want.size();
        Song s (150, 48000, 16); s.p.mix = 1.0f; s.p.recStart = AtOnce; s.p.length = UntilFull; s.p.s[1].in = FromTrack; for (int k : { 0, 1 }) s.p.s[k].loop = false;
        s.tap (BtnRec); s.run (N, track); s.tap (BtnRec); s.quiet (4800);
        const long from = s.at; s.tap (BtnRec << 1); s.run (N * 3 / 4, [&] (long i) { return ph[(size_t) ((i - from + 76800) % N)]; }); s.tap (BtnRec << 1); s.quiet (4800);
        for (int k : { 0, 1 }) s.p.s[k].loop = true; s.p.s[1].pitch = -7.0f; s.quiet (24000);
        const long start = s.at; s.each = [&] (long at) { s.p.s[0].mod = s.p.s[1].mod = (float) approved::modAt ((double) (at - start) / (double) n); };
        s.out.clear(); s.tap (BtnPlay | (BtnPlay << 1)); s.quiet (n); for (auto& x : s.out) x *= 0.7f;
        const double d = differenceDb (s.out, want, 1500, 300000); double worst = 0; for (long a = 9600; a + 24000 < n; a += 24000) worst = std::max (worst, std::fabs (dB (rms (s.out, (size_t) a, 24000)) - dB (rms (want, (size_t) a, 24000))));
        CHECK (d < -15.0 && worst < 1.0, "MOD, both ways: %.1f dB, levels within %.2f dB", d, worst); std::printf ("approved: MOD on a pair: difference %.0f dB, levels within %.2f dB\n", d, worst);
    }
}

// ------------------------------------------------------------------------------------------------ 2. timing

static void testTiming()
{
    struct Case { double bpm, rate; double bar, beat; };
    int cases = 0;
    for (const auto& c : { Case { 120, 48000, 4, 1 }, { 97.3, 48000, 4, 1 }, { 133.7, 44100, 3, 1 }, { 171.1, 96000, 3.5, 0.5 }, { 75, 44100, 4, 1 } })
    {
        const double spq = 60.0 / c.bpm * c.rate;            // samples in a quarter
        auto song = [&] (int block) { auto s = std::make_unique<Song> (c.bpm, c.rate, block); s->t.barLength = c.bar; s->t.beatLength = c.beat; return s; };
        for (const int start : { AtOnce, NextBeat, NextBar })
            for (const int length : { OneBeat, TwoBeats, OneBar })
            {
                ++cases;
                const long pressAt = (long) (0.37 * spq); const double q = length == OneBeat ? c.beat : length == TwoBeats ? 2 * c.beat : c.bar;
                const double line = start == AtOnce ? (double) pressAt : start == NextBeat ? c.beat * spq : c.bar * spq;
                auto go = [&] (int block, std::mt19937* any, bool look, Sound& out)
                {
                    auto s = song (block); s->p.recStart = start; s->p.length = length; s->anyBlock = any;
                    s->run (pressAt, sine (300, c.rate)); s->tap (BtnRec);
                    if (! look) { s->run ((long) (12.0 * c.bar * spq), sine (300, c.rate)); out = s->out; return; }
                    long began = -1, ended = -1; for (long i = pressAt; i < (long) (3.2 * c.bar * spq); ++i) { s->run (1, sine (300, c.rate)); if (began < 0 && s->state (0) == State::Recording) began = i; if (began >= 0 && ended < 0 && s->state (0) == State::Playing) ended = i; }
                    CHECK (std::fabs ((double) began - line) <= 0.51 && std::fabs ((double) ended - (line + q * spq)) <= 1.01, "%.1f bpm, %.0f Hz, start %d, length %d: recorded %ld to %ld, should be %.2f to %.2f", c.bpm, c.rate, start, length, began, ended, line, line + q * spq);
                    // it stays in time: many rounds later the play head is where the song says
                    const long more = (long) (60 * c.rate); s->block = 512; s->quiet (more); const double gone = ((double) s->at - (double) ended) / (q * spq), off = std::remainder (s->place (0) - gone, 1.0) * q * spq;
                    CHECK (std::fabs (off) < 1.6, "%.1f bpm, length %d: a minute later the loop is %.2f samples off", c.bpm, length, off);
                };
                Sound none, a, b, d; go (1, nullptr, true, none);
                if (length == OneBar) continue;
                std::mt19937 g (5); go (1, nullptr, false, a); go (480, nullptr, false, b); go (0, &g, false, d);
                CHECK (a == b && a == d, "%.1f bpm, start %d, length %d: the same at any block size", c.bpm, start, length);
            }
        // GO ROUND: every change of hands is on its line, and stays there
        for (const int times : { 0, 1 })
        {
            auto s = song (1); s->p.goRound = true; s->p.length = OneBar; s->p.copyPlays = times; const double all = c.bar * spq; int was = -1, k = 0; double worst = 0; long i = 0;
            for (; k < 9; ++i) { s->run (1, sine (300, c.rate)); const int r = s->e.roundView().records; if (r != was && r >= 0) { const double at = times == 0 ? k * all : (k == 0 ? 0 : (2 * k) * all); worst = std::max (worst, std::fabs ((double) i - at)); CHECK (r == k % 4, "sampler %d records copy %d", r + 1, k); ++k; } was = r; if (i > (long) (20 * all)) break; }
            CHECK (k == 9 && worst <= 0.51, "GO ROUND at %.1f bpm, %.0f Hz, each copy %d times: at most %.2f samples off its line", c.bpm, c.rate, 1 << times, worst);
        }
    }
    // From the middle of a bar it waits for the next; a cycle jump does not disturb it
    {
        Song s (120, 48000, 256); s.startQuarters = 2.0; s.p.goRound = true; s.p.length = OneBar; s.run (47900, sine (300, 48000)); CHECK (s.e.roundView().state == RoundView::WaitsForLine, "waits for the bar");
        s.run (300, sine (300, 48000)); CHECK (s.e.roundView().state == RoundView::FirstRecording, "records from the bar");
        s.run (96000 * 3 - 200, sine (300, 48000)); s.startQuarters -= 4.0 * 3; s.run (96300, sine (300, 48000)); CHECK (s.e.roundView().state == RoundView::Going && s.e.roundView().records == 0, "round the cycle: 1 records again (%d)", s.e.roundView().records.load());
    }
    // LENGTH that does not fit: half, and half again
    for (const auto& [bpm, pitch, length, want] : { std::tuple<double, float, int, double> { 120, 0, FourBars, 8.0 }, { 119, 0, FourBars, 4.0 * 60 / 119 * 2 }, { 60, 0, FourBars, 8.0 }, { 60, 12, FourBars, 4.0 }, { 30, 12, OneBar, 4.0 }, { 60, -12, FourBars, 16.0 }, { 120, 0, UntilFull, 8.0 }, { 120, 12, UntilFull, 4.0 }, { 120, -12, UntilFull, 16.0 } })
    {
        Song s (bpm, 48000, 480); s.p.recStart = AtOnce; s.p.length = length; s.p.s[0].pitch = pitch; s.quiet (4800); s.tap (BtnRec); long n = 0; do { s.quiet (480); n += 480; } while (s.state (0) == State::Recording && n < 48000 * 20);
        CHECK (std::fabs ((double) n / 48000.0 - want) < 0.03 && std::fabs (s.e.view (0).seconds - want) < 0.002, "%g bpm, PITCH %g, LENGTH %d: %.2f s (view %.3f), should be %.2f", bpm, pitch, length, n / 48000.0, s.e.view (0).seconds.load(), want);
    }
    {   // GO ROUND takes a LENGTH that fits all four
        Song s (120, 48000, 256); s.p.goRound = true; s.p.length = FourBars; s.p.s[2].pitch = 12.0f; s.quiet (48000 * 4 + 256); CHECK (s.e.roundView().records == 1, "2 bars, because sampler 3 has room for no more (%d)", s.e.roundView().records.load());
    }
    std::printf ("timing: %d ways to record, on the sample and in time at 5 tempos, same at any block size\n", cases);
}

// ------------------------------------------------------------------------------------------------ 3. wear

// How much of the original is still there, 0..1: likeness of the two loudness pictures in 8 bands, 20 ms at a time.
static double left (const Sound& a, size_t from, const Sound& original)
{
    double sum = 0; int bands = 0;
    for (double hz = 100; hz < 3300; hz *= 1.6, ++bands)
    {
        std::vector<double> p[2];
        for (int w = 0; w < 2; ++w)
        {
            const auto& x = w == 0 ? a : original; const size_t start = w == 0 ? from : 0;
            Svf f[4]; Corner lo, hi; lo.set (hz * 1.6, 48000); hi.set (hz, 48000); f[0].set (lo, 1.4); f[1].set (hi, 1.4); f[2].set (lo, 1.4); f[3].set (hi, 1.4); double e = 0, l, h;
            for (size_t i = 0; i < original.size(); ++i) { double y = x[start + i]; f[0].run (y, y, h); f[1].run (y, l, y); f[2].run (y, y, h); f[3].run (y, l, y); e += y * y; if (i % 960 == 959) { p[w].push_back (std::sqrt (e / 960)); e = 0; } }
        }
        double d = 0, o = 0; for (size_t i = 0; i < p[0].size(); ++i) { d += std::fabs (p[0][i] - p[1][i]); o += p[1][i]; } sum += std::max (0.0, 1.0 - d / o);
    }
    return sum / bands;
}

static void testWear (int amount)
{
    const auto ph = phrase(); const long N = (long) ph.size(); auto track = [&] (long i) { return ph[(size_t) (i % N)]; };
    std::vector<double> top;
    for (int k = 0; k <= 5; ++k)
    {
        Song s; s.p.goRound = true; s.p.mix = 1.0f; s.p.clicks = 0.0f; s.p.wear = (float) k * 0.2f; s.run (N * 34, track);
        top.push_back (left (s.out, (size_t) (N * 8), ph));
        CHECK (dB (rms (s.out, (size_t) (N * 32), (size_t) N)) > -32.0, "WEAR %d%%: alive after 8 trips", k * 20);
    }
    std::printf ("wear: of the original is left after 2 trips at 0, 20 ... 100%%:"); for (double t : top) std::printf (" %.0f%%", 100 * t); std::printf ("\n");
    for (int k = 1; k <= 5; ++k) CHECK (top[(size_t) k] < top[(size_t) k - 1] - 0.03, "more WEAR, less of the original (%d)", k);
    // Trip by trip, as on first load
    {
        Song s; s.p.goRound = true; s.p.mix = 1.0f; s.p.clicks = 0.0f; s.run (N * 26, track); double was = 100; int less = 0;
        for (int k : { 1, 5, 9, 13, 25 }) { const double t = left (s.out, (size_t) (N * k), ph); std::printf ("wear 50%%: copy %d: %.0f%% left\n", k, 100 * t); if (t < was) ++less; was = t; }
        CHECK (less == 5, "every trip takes some away (%d of 5)", less);
    }
    // 20 trips at random settings: nobody dies, nobody runs away
    std::mt19937 g (2025); auto u = [&g] { return (float) (g() % 10001) / 10000.0f; }; double least = 100, most = -100, high = 0;
    for (int n = 0; n < amount; ++n)
    {
        Song s (300.0, 48000, 512);                          // (a bar of 0.8 s, so that 80 copies do not take all day)
        s.p.goRound = true; s.p.length = TwoBars; s.p.mix = 1.0f; s.p.wear = u(); s.p.clicks = u(); s.p.input = 0.3f + 0.7f * u();
        for (auto& k : s.p.s) { k.pitch = -12.0f + 24.0f * u(); k.filter = -0.5f + u(); k.mod = 0.5f * u() * u(); k.level = 0.8f; }
        s.run (76800 * 82, track); const double a = dB (rms (s.out, 76800, 76800 * 4)), z = dB (rms (s.out, (size_t) 76800 * 77, 76800 * 4));
        least = std::min (least, z - a); most = std::max (most, z - a); high = std::max (high, peak (s.out));
        CHECK (z > -50.0 && z - a < 12.0 && peak (s.out) <= 1.0, "random set-up %d: %.1f dB at first, %.1f after 20 trips", n, a, z);
    }
    std::printf ("wear: %d random set-ups of 20 trips: %+.1f to %+.1f dB beside the first copies, peak %.2f\n", amount, least, most, high);
}

// ------------------------------------------------------------------------------------------------ 4. ceiling

static void testCeiling()
{
    Song s (120, 48000, 128); s.p.input = 1.0f; s.p.output = 1.0f; for (auto& k : s.p.s) { k.level = 1.0f; k.in = FromTrack; }
    s.p.recStart = AtOnce; s.p.length = OneBar; auto loud = [] (long i) { return 5.0f * noiseAt (i, 3); };
    s.tap (BtnRec * 15); s.run (96000 * 3, loud); s.p.clicks = 1.0f; for (auto& k : s.p.s) k.filter = 1.0f; s.run (96000 * 2, loud);
    CHECK (peak (s.out) <= 1.0 && peak (s.right) <= 1.0 && peak (s.out) > 0.9, "everything at its loudest: %g", peak (s.out));
    Song q; q.run (48000, [] (long i) { return i % 1000 == 7 ? NAN : i % 1000 == 8 ? INFINITY : 0.1f; }); bool ok = true; for (float x : q.out) ok = ok && std::isfinite (x); CHECK (ok, "rubbish from the track does no harm");
    Song d; Sound in; d.run (48000, [&in] (long i) { const float x = 0.99f * noiseAt (i, 9) / 0.4f; in.push_back (x); return x; }); CHECK (d.out == in && d.right == in, "first load: the track passes bit for bit");
    std::printf ("ceiling: never above full scale (%.3f)\n", peak (s.out));
}

// ------------------------------------------------------------------------------------------------ 5. clicks

// A click is wide: it shows above 14 kHz, where nothing else is here. The loudest millisecond, in dB.
static double loudestClick (const Sound& a, double rate, size_t from)
{
    Svf x[3]; Corner c; c.set (14000, rate); for (auto& f : x) f.set (c, 1.0); double l, h, most = 0, sum = 0; const int w = (int) (rate / 1000);
    for (size_t i = from; i < a.size(); ++i) { h = a[i]; for (auto& f : x) f.run (h, l, h); sum += h * h; if ((int) ((i - from) % (size_t) w) == w - 1) { if (i > from + (size_t) w * 8) most = std::max (most, sum / w); sum = 0; } }
    return 10.0 * std::log10 (most + 1e-20);
}

static void testClicks()
{
    struct Move { const char* name; std::function<void (Params&, float)> set; };      // x = 0..1
    std::vector<Move> moves;
    auto all4 = [&] (const char* n, float SamplerParams::* what, float lo, float hi) { moves.push_back ({ n, [=] (Params& p, float x) { for (auto& k : p.s) k.*what = lo + (hi - lo) * x; } }); };
    all4 ("PITCH", &SamplerParams::pitch, -12, 12); all4 ("FILTER", &SamplerParams::filter, -1, 1); all4 ("MOD", &SamplerParams::mod, 0, 1); all4 ("LEVEL", &SamplerParams::level, 0, 1);
    auto f = [&] (const char* n, float Params::* what, float lo, float hi) { moves.push_back ({ n, [=] (Params& p, float x) { p.*what = lo + (hi - lo) * x; } }); };
    f ("WEAR", &Params::wear, 0, 1); f ("CLICKS", &Params::clicks, 0, 0); f ("SPREAD", &Params::spread, 0, 1); f ("INPUT", &Params::input, 0, 1); f ("MIX", &Params::mix, -1, 1); f ("OUTPUT", &Params::output, 0, 0.85f);
    auto m = [&] (const char* n, int Params::* what, int most) { moves.push_back ({ n, [=] (Params& p, float x) { p.*what = std::min (most, (int) (x * (float) (most + 1))); } }); };
    m ("LENGTH", &Params::length, 5); m ("REC STARTS", &Params::recStart, 2); m ("EACH COPY PLAYS", &Params::copyPlays, 3); m ("TRACK MEANWHILE", &Params::trackMode, 1); m ("SNAP", &Params::snap, 2); m ("SCALE", &Params::scale, 28); m ("KEY", &Params::key, 11);
    m ("KEYS PLAY", &Params::keysPlay, 6); m ("KEYS MODE", &Params::keysMode, 1); moves.push_back ({ "ROOT NOTE", [] (Params& p, float x) { p.root = 24 + (int) (72 * x); } });
    moves.push_back ({ "LOOP", [] (Params& p, float x) { for (auto& k : p.s) k.loop = x > 0.5f; } }); moves.push_back ({ "IN", [] (Params& p, float x) { for (auto& k : p.s) k.in = std::min (2, (int) (x * 3)); } });
    const double rate = 48000; auto tone = sine (220, rate, 0.2);
    auto ready = [&] { auto s = std::make_unique<Song> (120, rate, 256); s->p.clicks = 0.0f; for (auto& k : s->p.s) { k.in = FromTrack; k.pitch = -5.0f; } s->p.recStart = AtOnce; s->p.length = UntilFull; s->run (4800, tone); s->tap (BtnRec * 15); s->run (48000 * 6, tone); s->tap (BtnRec * 15); s->run (4800, tone); s->p.snap = 1; for (int k = 0; k < 4; ++k) CHECK (s->state (k) == State::Playing, "playing"); return s; };
    auto still = ready(); still->out.clear(); still->run (72000, tone); const double floor_ = loudestClick (still->out, rate, 0);
    auto broken = still->out; for (size_t i = broken.size() / 2; i < broken.size(); ++i) broken[i] += 0.01f; const double click = loudestClick (broken, rate, 0);
    CHECK (click > floor_ + 6.0, "the test hears a step of 1%% (%.0f against %.0f dB)", click, floor_);
    double worst = -200; const char* who = "";
    for (const auto& mv : moves)
        for (const bool slow : { false, true })
        {
            auto s = ready(); if (std::string (mv.name) == "PITCH") s->p.snap = 0;
            std::mt19937 g (11); const long from = s->at;
            s->each = [&] (long at) { const long k = (at - from) / 256; if (slow) mv.set (s->p, 0.5f + 0.5f * (float) std::sin ((double) k * 0.05)); else if (k % 12 == 0) mv.set (s->p, (float) (g() % 1001) / 1000.0f); };
            s->out.clear(); s->right.clear(); s->run (72000, tone);
            // (PITCH and MOD can move the held steps themselves up to where the test listens; a real click is louder)
            const double c = std::max (loudestClick (s->out, rate, 0), loudestClick (s->right, rate, 0)); if (c > worst) { worst = c; who = mv.name; }
            CHECK (c < std::max (click, -68.0), "%s, %s: %.0f dB (a step of 1%% is %.0f, standing still %.0f)", mv.name, slow ? "swept" : "jumping", c, click, floor_);
        }
    std::printf ("clicks: %d controls swept and jumped: at most %.0f dB (%s); a step of 1%% would be %.0f, standing still %.0f\n", (int) moves.size(), worst, who, click, floor_);
    // While GO ROUND goes, with a steady tone that fits the loop, moving WEAR and INPUT and LEVEL
    for (const char* name : { "WEAR", "LEVEL", "SPREAD", "MIX", "TRACK MEANWHILE" })
    {
        auto run = [&] (bool moving) { Song s (120, rate, 256); s.p.goRound = true; s.p.length = OneBar; s.p.clicks = 0.0f; std::mt19937 g (12); s.each = [&] (long at) { if (moving && at > 96000 && (at / 256) % 40 == 0) for (const auto& mv : moves) if (std::string (mv.name) == name) mv.set (s.p, (float) (g() % 1001) / 1000.0f); }; s.run (96000 * 6, tone); return loudestClick (s.out, rate, 96000); };
        const double a = run (false), b = run (true); CHECK (b < std::max (a + 6.0, click), "GO ROUND, %s moving: %.0f dB, not moving %.0f", name, b, a);
    }
}

// ------------------------------------------------------------------------------------------------ 6. bounces

static bool same (const Recordings& a, const Recordings& b)
{
    for (size_t s = 0; s < 4; ++s) if (a[s].cells != b[s].cells || a[s].length != b[s].length || a[s].recPitch != b[s].recPitch || a[s].copy != b[s].copy || a[s].goes != b[s].goes || a[s].round != b[s].round) return false;
    return true;
}

static void testBounce()
{
    const auto ph = phrase(); auto track = [&] (long i) { return ph[(size_t) i % ph.size()]; };
    for (const bool round : { false, true })
    {
        Song s; s.p.wear = 0.7f; s.p.s[1].mod = 0.3f; s.p.spread = 0.5f; s.record (0, 70000, track); s.p.s[1].in = FromBoth; s.p.recStart = AtOnce; s.tap (BtnRec << 1); s.run (100000, track);
        s.p.goRound = round; s.run (500000, track); s.stop();
        const auto before = s.e.save(); Sound first;
        for (int k = 0; k < 3; ++k)
        {
            s.e.setOffline (true); s.at = 0; s.out.clear();
            s.each = [&s] (long at) { if (at == 25600) s.notes.push_back ({ 7, kNoteRec + 2, true }); if (at == 256000) s.notes.push_back ({ 9, kNotePlay + 3, true }); };
            s.run (900000, track); s.each = nullptr;
            CHECK (same (s.e.save(), before), "saved during a bounce: what was there before it");
            s.stop(); s.e.setOffline (false); CHECK (same (s.e.save(), before), "after bounce %d the recordings are as they were", k + 1);
            if (k == 0) first = s.out; else CHECK (first == s.out, "bounce %d is the same to the last bit (GO ROUND %d)", k + 1, (int) round);
            s.at = 1000 * k; s.run (30000 + 777 * k, track); s.stop(); if (round) { s.e.load (before); }
        }
        CHECK (rms (first) > 0.02, "and something is heard");
    }
    // A project that was opened again bounces the same as the one that was saved
    {
        Song s; s.p.goRound = true; s.run (900000, track); s.p.goRound = false; s.run (50000, track); s.stop(); Song o; o.p = s.p; o.e.load (s.e.save()); s.at = o.at = 0; s.out.clear(); s.run (400000, track); o.run (400000, track);
        CHECK (s.out == o.out && rms (s.out) > 0.05, "opened again: the same sound");
    }
    std::printf ("bounces: identical to the last bit, recordings untouched, a reopened project the same\n");
}

// ------------------------------------------------------------------------------------------------ 7. sample rates

static double pitchOf (const Sound& a, double rate, size_t from, size_t n) { int c = 0; double first = 0, last = 0; Svf f; Corner k; k.set (900, rate); f.set (k, 1.4); double l, h, w = 0; for (size_t i = from; i < from + n; ++i) { f.run (a[i], l, h); if (w <= 0 && l > 0 && i > from + 500) { const double at = (double) i - l / (l - w); if (c++ == 0) first = at; last = at; } w = l; } return c > 1 ? (c - 1) / (last - first) * rate : 0; }

static void testRates()
{
    double at48[3] {};
    for (const double rate : { 48000.0, 44100.0, 88200.0, 96000.0, 176400.0, 192000.0 })
    {
        Song s (120, rate, 256); s.p.mix = 1.0f; s.p.s[0].pitch = 0.0f; s.p.clicks = 0.0f; s.p.recStart = AtOnce; s.p.length = TwoBars; s.tap (BtnRec);
        s.run ((long) (4 * rate), sine (330, rate)); s.out.clear(); s.quiet ((long) (3 * rate)); const double hz = pitchOf (s.out, rate, (size_t) rate / 10, (size_t) (2.5 * rate)), lev = dB (rms (s.out, (size_t) rate / 10, (size_t) (2.5 * rate)));
        CHECK (std::fabs (hz - 330) < 0.1, "%.0f Hz: a tone of 330 comes back at %.3f", rate, hz);
        s.p.s[0].pitch = 7.0f; s.quiet ((long) rate / 4); s.out.clear(); s.quiet ((long) rate); const double up = pitchOf (s.out, rate, (size_t) rate / 10, (size_t) (0.8 * rate)); CHECK (std::fabs (up / 330 - std::exp2 (7.0 / 12)) < 0.001, "%.0f Hz: 7 semitones up (%.2f)", rate, up);
        const auto ph = phrase(); Song r (150, rate, 512); r.p.goRound = true; r.p.mix = 1.0f; r.run ((long) (3.2 * rate * 14), [&] (long i) { const double x = (double) i * 48000.0 / rate; const auto k = (size_t) x; const float f = (float) (x - (double) k); return ph[k % ph.size()] * (1 - f) + ph[(k + 1) % ph.size()] * f; });
        const double worn = dB (rms (r.out, (size_t) (3.2 * rate * 12), (size_t) (3.2 * rate))), top = dB (above (r.out, 1200, rate, (size_t) (3.2 * rate * 12), (size_t) (3.2 * rate)));
        if (rate == 48000.0) { at48[0] = lev; at48[1] = worn; at48[2] = top; }
        CHECK (std::fabs (lev - at48[0]) < 0.3 && std::fabs (worn - at48[1]) < 1.0 && std::fabs (top - at48[2]) < 1.5, "%.0f Hz: levels %.1f %.1f %.1f, at 48000 %.1f %.1f %.1f", rate, lev, worn, top, at48[0], at48[1], at48[2]);
        std::printf ("rates: %.0f Hz: tone %.2f Hz, copy 12 %.1f dB, its treble %.1f dB\n", rate, hz, worn, top);
    }
    Song s; s.record (0, 48000, sine (330, 48000)); const auto a = s.e.save(); s.e.prepare (96000); CHECK (same (a, s.e.save()), "another sample rate keeps the recordings");
}

// ------------------------------------------------------------------------------------------------ 8. scales

static void testScales()
{
    long wrong = 0, moved = 0, looked = 0;
    for (int scale = 0; scale <= scales::kNumScales; ++scale)
        for (int key = 0; key < 12; ++key)
            for (int snap = 0; snap < 3; ++snap)
                for (const int base : { 24, 49, 60, 71, 96 })
                    for (int x = -240; x <= 240; x += 7)
                    {
                        const float want = (float) x / 10.0f, got = pitch::quantize (want, snap, scale, key, base); ++looked;
                        if (x == 0) continue;
                        if (snap == 0 && scale == 0) { if (got != want) ++wrong; continue; }
                        // a separate search: every whole shift that is allowed, the nearest wins
                        double best = 1e9;
                        for (int o = -48; o <= 48; ++o)
                        {
                            const int pc = ((o % 12) + 12) % 12; if (snap == 2 && pc != 0 && std::abs (o) % 12 != 7) continue;
                            bool in = scale == 0 || pc == 0;
                            if (! in) { const auto& sc = scales::kScales[scale - 1]; for (int n = 0; n < sc.count; ++n) in = in || ((base + o) % 12 + 12) % 12 == (key + sc.notes[(size_t) n]) % 12; }
                            if (in) best = std::min (best, std::fabs ((double) o - want));
                        }
                        if (std::fabs (std::fabs ((double) got - want) - best) > 1e-5 || got != std::round (got)) ++wrong;
                    }
    for (int scale = 0; scale <= 28; ++scale) for (int key = 0; key < 12; ++key) for (int snap = 0; snap < 3; ++snap) for (int base = 0; base < 128; ++base) if (pitch::quantize (0.0f, snap, scale, key, base) != 0.0f) ++moved;
    CHECK (scales::kNumScales == 28 && wrong == 0 && moved == 0, "28 scales, 12 keys: %ld wrong of %ld, %ld unshifted ones moved", wrong, looked, moved);
    // And as it is heard
    auto heard = [] (float made, float now_, int snap, int scale, int key, int root, int note)
    {
        Song s; s.p.clicks = 0.0f; s.p.mix = 1.0f; s.p.s[0].pitch = made; s.p.snap = snap; s.p.scale = scale; s.p.key = key; s.p.root = root; s.quiet (9600); s.record (0, 96000, sine (400, 48000)); s.p.s[0].pitch = now_; if (note >= 0) { s.p.keysPlay = Keys1; s.quiet (4800); s.notes.push_back ({ 0, note, true }); }
        s.quiet (12000); s.out.clear(); s.quiet (48000); return 12.0 * std::log2 (pitchOf (s.out, 48000, 2400, 40000) / 400.0);
    };
    CHECK (std::fabs (heard (3.3f, 3.3f, 2, 5, 7, 61, -1)) < 0.02, "an unshifted recording stays where it is, whatever the scale");
    CHECK (std::fabs (heard (0, 5.6f, 1, 0, 0, 60, -1) - 6) < 0.02 && std::fabs (heard (0, 5.6f, 2, 0, 0, 60, -1) - 7) < 0.02, "Semitones, Steps");
    CHECK (std::fabs (heard (0, 3.6f, 0, 1, 0, 60, -1) - 4) < 0.02 && std::fabs (heard (0, 3.2f, 0, 1, 0, 60, -1) - 4) < 0.02 && std::fabs (heard (0, 3.2f, 0, 2, 0, 60, -1) - 3) < 0.02, "C major has E, C Dorian Eb");
    CHECK (std::fabs (heard (0, 0, 0, 1, 0, 60, 61) - 1) < 0.02 && std::fabs (heard (0, 0.4f, 0, 0, 0, 60, 67) - 7.4) < 0.02, "a key is never moved; PITCH shifts from it");
    CHECK (std::fabs (heard (0, 2.0f, 0, 1, 0, 60, 62) - 4) < 0.02 || std::fabs (heard (0, 2.0f, 0, 1, 0, 60, 62) - 3) < 0.02, "and in the scale");
    CHECK (std::fabs (heard (0, 0, 0, 0, 0, 60, 96) - 24) < 0.03, "a key too high for the chip plays in a lower octave");
    std::printf ("scales: 28 scales in 12 keys, %ld places against a separate search; an unshifted recording is never moved\n", looked);
}

// ------------------------------------------------------------------------------------------------ 9. buttons, notes, UNDO

static void testButtons()
{
    auto tone = sine (300, 48000);
    {   // the chip's buttons
        Song s; CHECK (s.state (0) == State::Empty, "empty at first"); s.tap (BtnPlay); s.quiet (512); CHECK (s.state (0) == State::Empty, "PLAY on an empty sampler does nothing");
        s.record (0, 48000, tone); s.quiet (512); CHECK (s.state (0) == State::Playing, "LOOP on: it plays at once");
        s.p.s[0].loop = false; s.quiet (48000); CHECK (s.state (0) == State::Waiting, "LOOP off: it stops at the end"); s.tap (BtnPlay); s.quiet (20000); CHECK (s.state (0) == State::Playing && std::fabs (s.place (0) - 20000.0 / 48000) < 0.001, "PLAY: from the beginning"); s.quiet (30000); CHECK (s.state (0) == State::Waiting, "to the end");
        s.p.s[0].loop = true; s.p.s[0].hold = true; s.quiet (100000); CHECK (s.state (0) == State::Playing && s.e.view (0).held, "HOLD, round and round with LOOP"); s.p.s[0].hold = false; s.quiet (512); CHECK (s.state (0) == State::Waiting, "only while held");
        s.p.recStart = AtOnce; s.tap (BtnRec); s.run (5000, tone); s.tap (BtnPlay); s.p.s[0].hold = true; s.run (5000, tone); CHECK (s.state (0) == State::Recording, "REC wins over PLAY and HOLD"); s.p.s[0].hold = false; s.run (512, tone); CHECK (s.state (0) == State::Recording, "and HOLD let go does not end it");
        s.stop(); CHECK (s.state (0) == State::Waiting && std::fabs (s.e.view (0).seconds - 10512 / 48000.0) < 0.001, "Logic stops: the recording is closed (%.4f s)", s.e.view (0).seconds.load());
        s.quiet (512); CHECK (s.state (0) == State::Playing && s.place (0) < 0.06, "Logic plays: from the beginning");
        s.p.s[0].hold = true; s.quiet (512); s.p.s[0].hold = false; s.quiet (512); s.stop(); s.quiet (512); CHECK (s.state (0) == State::Waiting, "stopped with HOLD: Logic does not start it again");
        s.p.recStart = NextBar; s.tap (BtnRec); s.quiet (512); CHECK (s.e.view (0).pending, "REC waits for the bar"); s.tap (BtnRec); s.quiet (200000); CHECK (! s.e.view (0).pending && s.state (0) == State::Waiting, "and can be called off");
        const auto was = s.e.save(); s.p.recStart = AtOnce; s.tap (BtnRec); s.run (200, tone); s.tap (BtnRec); s.quiet (512); CHECK (same (was, s.e.save()), "a slip of the finger is no recording");
    }
    {   // the circle by hand, LEVEL, IN
        Song s; s.p.mix = 1.0f; s.p.clicks = 0; s.record (0, 48000, tone); s.p.recStart = AtOnce; s.p.length = OneBar; s.p.s[0].level = 0.0f; s.quiet (9600); s.out.clear(); s.quiet (4800); CHECK (rms (s.out) < 1e-6, "LEVEL at nothing: silent");
        s.tap (BtnRec << 1); s.quiet (76800 + 9600); s.out.clear(); s.quiet (40000); CHECK (rms (s.out) > 0.1 && s.e.view (1).copy == 1, "but 2 has recorded it all the same (%g)", rms (s.out));
        s.tap (BtnRec << 3); s.quiet (512); CHECK (s.e.view (3).silent, "4 records 3, which plays nothing: the panel can say so"); s.tap (BtnRec << 3); s.quiet (512);
        s.p.s[0].hold = true; s.quiet (256); s.p.s[0].hold = false; s.p.s[2].in = FromBoth; s.tap (BtnRec << 2); s.run (76800, sine (1000, 48000)); s.p.s[1].level = 0; s.quiet (9600); s.out.clear(); s.quiet (40000); CHECK (above (s.out, 700, 48000) > 0.03 && rms (s.out) > 1.2 * above (s.out, 700, 48000), "BOTH: the track and the sampler before it");
    }
    {   // the pairs
        auto wobbles = [&] (int who, int partner) { Song q; q.p.mix = 1.0f; q.p.clicks = 0; for (auto& k : q.p.s) { k.in = FromTrack; k.level = 0.0f; } q.record (who, 90000, sine (500, 48000)); q.record (partner, 90000, sine (300, 48000)); q.p.s[who].level = 0.8f; q.p.s[who].mod = 1.0f; q.quiet (9600); q.out.clear(); q.quiet (24000); return above (q.out, 1300, 48000) > 0.015; };
        CHECK (wobbles (0, 1) && wobbles (1, 0) && wobbles (2, 3) && wobbles (3, 2) && ! wobbles (0, 2) && ! wobbles (1, 3), "1 and 2 bend each other, 3 and 4 too, nobody else");
    }
    {   // GO ROUND: who is heard, what is left afterwards
        Song s (120); s.p.length = OneBar; s.p.goRound = true; s.run (90000, tone); CHECK (rms (s.out, 1000) > 0.2, "the first recording: the track is heard"); s.run (96000, tone);
        s.out.clear(); s.run (48000, silence()); CHECK (s.state (1) == State::Playing || s.state (0) == State::Playing, "a copy is heard");
        s.run (96000 * 3, tone); int playing = 0; for (int k = 0; k < 4; ++k) playing += s.state (k) == State::Playing; CHECK (playing == 1, "only the newest copy is heard (%d)", playing);
        const int newest = s.e.roundView().plays; s.tap (BtnPlay << ((newest + 2) % 4)); s.run (512, tone); CHECK (s.state ((newest + 2) % 4) == State::Waiting, "PLAY does not disturb it");
        s.p.goRound = false; s.run (200000, tone); playing = 0; for (int k = 0; k < 4; ++k) playing += s.state (k) == State::Playing; CHECK (playing == 1 && s.state (newest) == State::Playing, "switched off: the newest finished copy goes on"); s.stop(); s.quiet (512); playing = 0; for (int k = 0; k < 4; ++k) playing += s.state (k) == State::Playing; CHECK (playing == 1 && s.state (newest) == State::Playing, "also when Logic starts again");
        s.p.goRound = true; s.run (300000, tone); s.stop(); s.at = 0; s.quiet (512); CHECK (s.e.roundView().state == RoundView::FirstRecording && s.e.roundView().records == 0, "Logic starts with GO ROUND on: it begins again with the track");
        Song k (120); k.p.goRound = true; k.p.length = OneBar; k.p.trackMode = KeepsPlaying; k.p.mix = -1.0f; k.run (250000, tone); CHECK (rms (k.out, 200000) > 0.2, "TRACK MEANWHILE Keeps playing"); k.p.trackMode = StepsAside; k.run (50000, tone); CHECK (rms (k.out, 270000) < 1e-4, "Steps aside");
        Song u (120); u.p.goRound = true; u.t.playing = false; u.quiet (1000); CHECK (u.e.roundView().state == RoundView::WaitsForLogic, "Logic stopped: it waits for Play");
        Song b (120); b.p.goRound = true; b.p.length = OneBar; b.p.mix = 1; b.p.clicks = 0; b.p.s[1].in = FromBoth; b.run (96000, tone); b.run (96000, sine (1500, 48000)); b.out.clear(); b.quiet (90000); CHECK (above (b.out, 1000, 48000) > 0.01, "IN at BOTH adds the track to the copy (%g)", above (b.out, 1000, 48000));
    }
    {   // UNDO
        Song s (120); s.record (0, 30000, tone); s.record (2, 40000, sine (500, 48000)); const auto a = s.e.save(); s.p.goRound = true; s.p.length = OneBar; s.run (96000 * 7, tone); s.tap (BtnUndo); s.run (512, tone); const auto b = s.e.save();
        CHECK (same (a, b), "UNDO: all four as before GO ROUND"); CHECK (s.e.takeRoundStopped() && s.e.roundView().state == RoundView::Off, "and GO ROUND stops"); s.run (100000, tone); CHECK (same (b, s.e.save()), "it stays off until its switch has been off"); CHECK (s.state (0) == State::Playing && s.state (2) == State::Playing, "what played before plays again");
        s.p.goRound = false; s.run (512, tone); s.tap (BtnUndo); s.run (512, tone); const auto c = s.e.save(); CHECK (! same (a, c) && c[1].cells.size() > 100, "again: the copies are back"); s.tap (BtnUndo); s.run (512, tone); CHECK (same (a, s.e.save()), "and again");
        s.record (0, 20000, sine (700, 48000)); CHECK (! same (a, s.e.save()), "a new one"); s.tap (BtnUndo); s.quiet (512); CHECK (same (a, s.e.save()), "UNDO after REC");
        s.p.recStart = AtOnce; s.tap (BtnRec); s.run (5000, tone); s.tap (BtnUndo); s.run (512, tone); CHECK (same (a, s.e.save()) && s.state (0) == State::Playing, "UNDO while recording drops it");
        Song e; e.tap (BtnUndo); e.quiet (512); CHECK (e.state (0) == State::Empty, "nothing to undo");
    }
    {   // the twelve notes, on their sample
        Song s (120, 48000, 1000); s.record (0, 48000, tone); s.p.s[0].loop = false; s.quiet (50000); s.p.clicks = 0; s.quiet (1000);
        s.out.clear(); s.p.mix = 1; s.notes.push_back ({ 333, 36, true }); s.quiet (1000); size_t first = 0; while (first < s.out.size() && std::fabs (s.out[first]) < 1e-7) ++first; CHECK (s.state (0) == State::Playing && first >= 333 && first < 345, "C1 plays 1, from its sample (%d)", (int) first);
        s.quiet (50000); s.notes.push_back ({ 0, 40, true }); s.quiet (1000); CHECK (s.state (0) == State::Playing, "E1 holds 1"); s.notes.push_back ({ 0, 40, false }); s.quiet (1000); CHECK (s.state (0) == State::Waiting, "until it is let go");
        s.p.recStart = AtOnce; s.p.s[3].in = FromTrack; s.notes.push_back ({ 100, 47, true }); s.run (1000, tone); s.notes.push_back ({ 0, 47, false }); s.run (29000, tone); CHECK (s.state (3) == State::Recording, "B1 records 4"); s.notes.push_back ({ 100, 47, true }); s.quiet (1000); CHECK (std::fabs (s.e.view (3).seconds - 30000 / 48000.0) < 1e-4, "and again ends it (%g)", s.e.view (3).seconds * 48000.0);
        // keys
        s.p.keysPlay = Keys1; s.p.s[0].loop = true; s.p.s[3].hold = true; s.quiet (256); s.p.s[3].hold = false; s.quiet (1000); s.notes.push_back ({ 0, 72, true }); s.quiet (9000); CHECK (s.state (0) == State::Playing && std::fabs (s.place (0) - 2 * 9000 / 48000.0) < 0.002, "C4: twice as fast (%g)", s.place (0)); s.notes.push_back ({ 0, 74, true }); s.notes.push_back ({ 0, 72, false }); s.quiet (1000); CHECK (s.state (0) == State::Playing, "the newer key goes on"); s.notes.push_back ({ 0, 74, false }); s.quiet (1000); CHECK (s.state (0) == State::Waiting, "Held: until it is let go");
        s.p.keysMode = KeysFull; s.notes.push_back ({ 0, 60, true }); s.notes.push_back ({ 5, 60, false }); s.quiet (3000); CHECK (s.state (0) == State::Playing, "Full: goes on"); s.stop(); s.quiet (1000); CHECK (s.state (0) == State::Waiting, "a sampler chosen in KEYS PLAY waits for a key when Logic starts");
        s.p.keysMode = KeysHeld; s.p.keysPlay = KeysInTurn; s.notes = { { 0, 60, true }, { 1, 64, true } }; s.quiet (1000); CHECK (s.state (0) == State::Playing && s.state (3) == State::Playing, "In turn: the next one that holds something"); s.notes = { { 0, -1, false } }; s.quiet (1000); CHECK (s.state (0) == State::Waiting && s.state (3) == State::Waiting, "all notes off");
        s.p.keysPlay = KeysAll; s.notes = { { 0, 60, true } }; s.quiet (1000); CHECK (s.state (0) == State::Playing && s.state (3) == State::Playing && s.state (1) == State::Empty, "All"); s.p.keysPlay = KeysOff; s.notes = { { 0, -1, false }, { 1, 60, true } }; s.quiet (1000); CHECK (s.state (0) == State::Waiting, "Off");
    }
    {   // saved and opened; while no audio runs
        Song s; s.p.s[1].pitch = 3.0f; s.quiet (9600); s.record (1, 30001, tone); const auto a = s.e.save(); Song o; o.e.load (a); CHECK (same (a, o.e.save()) && std::fabs (a[1].recPitch - 3.0f) < 1e-6f && a[0].cells.empty(), "opened: exactly the same"); auto bad = a; bad[1].length = 1e9; bad[1].cells.resize (200000, 32000); bad[2].length = NAN; bad[2].cells.assign (5, 1); o.e.load (bad); o.quiet (400000); CHECK (peak (o.out) <= 1.0, "rubbish in a project does no harm");
        std::this_thread::sleep_for (std::chrono::milliseconds (300)); s.tap (BtnUndo); s.e.idle (s.p); CHECK (s.state (1) == State::Empty, "UNDO works while Logic is stopped"); s.tap (BtnUndo); s.e.idle (s.p); CHECK (s.state (1) == State::Waiting, "and back"); s.tap (BtnRec << 1); s.e.idle (s.p); CHECK (s.e.view (1).pending, "REC waits for Play");
        s.p.recStart = NextBar; s.at = 0; s.run (5000, tone); CHECK (s.state (1) == State::Recording && std::fabs (s.e.view (1).seconds - 5000 / 48000.0) < 1e-3, "and starts with the bar");
        // Logic stops calling without a word, and starts somewhere else
        std::this_thread::sleep_for (std::chrono::milliseconds (300)); s.e.idle (s.p); CHECK (s.state (1) == State::Waiting, "Logic went away: the recording is closed"); s.at = 700000; s.quiet (512); CHECK (s.state (1) == State::Playing && s.place (1) < 0.2, "and starts again from the beginning");
    }
    {   // mono and stereo
        auto go = [&] (bool mono, float spread) { auto q = std::make_unique<Song>(); q->mono = mono; q->p.spread = spread; q->p.mix = 1; q->record (0, 48000, tone); q->quiet (9600); q->out.clear(); q->right.clear(); q->quiet (48000); return q; };
        const auto a = go (true, 1.0f), b = go (false, 0.0f), c = go (false, 1.0f); CHECK (a->out == b->out && b->out == b->right, "mono: SPREAD does nothing; without it both sides are the same");
        CHECK (rms (c->right) < 1e-6 && std::fabs (dB (rms (c->out)) - dB (rms (b->out)) - 3.01) < 0.05, "stereo: 1 to the left (%g, %+.2f dB)", rms (c->right), dB (rms (c->out)) - dB (rms (b->out)));
    }
    std::printf ("buttons: REC, PLAY, HOLD, LOOP, IN, MOD pairs, GO ROUND, UNDO, notes, keys, saving: as planned\n");
}

// ------------------------------------------------------------------------------------------------ 10. random use, threads

static void randomParams (Params& p, std::mt19937& g)
{
    auto u = [&g] { return (float) (g() % 1001) / 1000.0f; }; auto n = [&g] (int most) { return (int) (g() % (unsigned) (most + 1)); };
    auto& k = p.s[g() % 4];
    switch (g() % 14)
    {
        case 0: k.loop = n (1) != 0; k.hold = n (3) == 0; break;       case 1: k.in = n (2); break;           case 2: k.pitch = -12 + 24 * u(); break;    case 3: k.filter = -1 + 2 * u(); break;
        case 4: k.mod = u(); break;                                     case 5: k.level = u(); break;           case 6: p.wear = u(); p.clicks = u(); break;  case 7: p.goRound = n (2) == 0; break;
        case 8: p.length = n (5); p.recStart = n (2); break;            case 9: p.copyPlays = n (3); p.trackMode = n (1); break;                          case 10: p.spread = u(); p.input = u(); break;
        case 11: p.snap = n (2); p.scale = n (28); p.key = n (11); break; case 12: p.mix = -1 + 2 * u(); p.output = u(); break;                          default: p.keysPlay = n (6); p.keysMode = n (1); p.root = 24 + n (72); break;
    }
}

static void testRandom (int amount)
{
    double top = 0;
    for (int round = 0; round < amount; ++round)
    {
        std::mt19937 g (900u + (unsigned) round); const double rates[] = { 44100, 48000, 96000 }; Song s (40.0 + g() % 260, rates[round % 3], 256); s.anyBlock = &g; s.t.barLength = 1 + g() % 6; if (round % 5 == 4) s.t.musical = false; if (round % 7 == 6) s.t.known = false;
        for (int k = 0; k < 250; ++k)
        {
            for (int j = 0; j < 3; ++j) randomParams (s.p, g);
            if (g() % 3 == 0) s.tap ((int) (g() % 256));
            if (g() % 23 == 0) s.tap (BtnUndo); if (g() % 41 == 0) s.t.playing = ! s.t.playing; if (g() % 67 == 0) s.e.setOffline (g() % 2 == 0); if (g() % 97 == 0) s.e.load (s.e.save()); if (g() % 131 == 0) s.e.prepare (s.rate); if (g() % 29 == 0) { s.at = (long) (g() % 1000000); }
            for (int j = 0; j < 4; ++j) s.notes.push_back ({ j, (int) (g() % 129) - 1, g() % 2 == 0 });
            s.run ((long) (g() % 6000), [&] (long i) { return 1.5f * noiseAt (i, 4); });
        }
        s.e.setOffline (false); bool ok = true; for (float x : s.out) ok = ok && std::isfinite (x); top = std::max ({ top, peak (s.out), peak (s.right) }); CHECK (ok && top <= 1.0, "random use %d: finite and below full scale (%g)", round, top);
    }
    std::printf ("random: %d songs of random use of everything: peak %.3f\n", amount, top);
}

static void testThreads()
{
    Song s; std::atomic<bool> done { false }; std::atomic<int> saves { 0 };
    std::thread other ([&]
    {
        std::mt19937 g (3); Params p;
        while (! done) { switch (g() % 6) { case 0: s.e.press ((int) (g() % 512)); break; case 1: { const auto r = s.e.save(); if (g() % 4 == 0) s.e.load (r); ++saves; break; } case 2: s.e.idle (p); break; case 3: if (g() % 5 == 0) s.e.setOffline (g() % 2 == 0); break; default: { float x = 0; for (int k = 0; k < 4; ++k) { const auto& v = s.e.view (k); x += v.place + (float) v.state; if (const auto* b = v.bank.load()) for (const auto& bar : b->bars) x += bar.load (std::memory_order_relaxed); } if (x < -1) std::printf ("?"); } } std::this_thread::sleep_for (std::chrono::microseconds (300)); }
    });
    std::mt19937 g (4); for (int k = 0; k < 1500; ++k) { randomParams (s.p, g); s.run (256, [] (long i) { return noiseAt (i, 5); }); if (k % 10 == 0) std::this_thread::sleep_for (std::chrono::microseconds (200)); }
    done = true; other.join(); CHECK (peak (s.out) <= 1.0, "two threads"); std::printf ("threads: %d saves and loads while the sound ran\n", saves.load());
}

// ------------------------------------------------------------------------------------------------ 11. CPU

static void testCpu()
{
    constexpr double kLimit = 6.0;
    Song s (120, 48000, 128); s.p.recStart = AtOnce; s.p.length = OneBar; s.p.wear = 0.8f; s.p.spread = 0.5f; for (auto& k : s.p.s) { k.in = FromBoth; k.mod = 0.5f; k.filter = -0.3f; }
    auto in = [] (long i) { return noiseAt (i, 6); }; Sound buffer (128); s.tap (BtnRec * 15); s.run (96000 + 512, in);
    double worst = 0; std::vector<double> took;
    for (int turn = 0; turn < 5; ++turn)
    {
        const auto t0 = std::chrono::steady_clock::now(); long n = 0;
        for (int b = 0; b < 48000 * 4 / 128; ++b)            // always two that record and two that play, every knob moving
        {
            if (b % 700 == 0) s.e.press (b / 700 % 2 == 0 ? BtnRec | (BtnRec << 1) : (BtnRec << 2) | (BtnRec << 3));
            for (auto& k : s.p.s) { k.filter = 0.5f * (float) std::sin (b * 0.01); k.pitch = 5.0f * (float) std::sin (b * 0.013); }
            for (int i = 0; i < 128; ++i) buffer[(size_t) i] = noiseAt (n + i, 6);
            s.t.quarters = s.quarters(); s.t.position = s.at; s.e.setParams (s.p); s.e.process (buffer.data(), nullptr, buffer.data(), nullptr, 128, s.t); s.at += 128; n += 128;
        }
        took.push_back (std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count() / 4.0 * 100.0);
    }
    std::sort (took.begin(), took.end()); worst = took[2];
    std::printf ("cpu: all four samplers recording or playing, filtering and bending, every knob moving: %.2f%% of one core (limit %.0f%%)\n", worst, kLimit);
    CHECK (worst < kLimit, "CPU %.2f%%", worst);
}

int main (int argc, char** argv)
{
    const int amount = argc > 1 ? std::max (1, std::atoi (argv[1])) : 12; const bool cpu = ! (argc > 2 && std::string (argv[2]) == "nocpu"), quick = argc > 3;
    if (! quick) { testApproved (cpu ? 8 : 3); testTiming(); testWear (amount); testRates(); testClicks(); }
    testCeiling(); testBounce(); testScales(); testButtons(); testRandom (amount); testThreads();
    if (cpu) testCpu();
    std::printf ("engine tests: %d checks, %d failed\n", checks, failures);
    return failures == 0 ? 0 : 1;
}

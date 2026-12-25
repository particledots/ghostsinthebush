// One answering-machine chip: memory cells, a clock, and the sound of recording to them and playing from them.
// Plain C++17, no JUCE.
//
// This is the sound Bryn approved on 25 December 2026 (engine/tests/approved/approved_chip.h), made ready for a plugin: any
// sample rate, no work that comes in lumps, knobs that glide. The engine test compares the two.
//
//   Recording: a slow leveller, soft distortion, a low-pass that follows the clock, then one cell for each tick of the clock,
//   in steps of 1/380 (sound kept as analogue levels, not as numbers of bits). A copy taken from another sampler also gets
//   what WEAR does: less top and bottom, more noise and distortion, a slight wobble, and short weak places.
//   Playing: the cells one after the other, held, through a low-pass that follows the clock; at the end of a loop the chip
//   switches off and on again (a short gap and a pop). What the next sampler records is the same sound without gap and pop.

#pragma once

#include "Curves.h"

#include <array>
#include <atomic>
#include <cstdint>

namespace ghostbush
{
    inline constexpr double kPi = 3.14159265358979323846;
    inline constexpr int kBars = 104;                        // the picture of a recording on the panel
    inline constexpr double kSteps = 380.0;

    // Repeatable chance: always the same number, 0..1, for the same two numbers.
    inline uint32_t scramble (uint32_t a) { a ^= a >> 16; a *= 0x7feb352dU; a ^= a >> 15; a *= 0x846ca68bU; a ^= a >> 16; return a; }
    inline float chance (uint32_t a, uint32_t b) { return (float) (scramble (a * 2654435761u + scramble (b + 77u)) & 0xffffff) / (float) 0xffffff; }

    // ---- small filters ----
    struct Corner { double g = 0.0; void set (double hz, double rate) { const double x = kPi * std::min (hz, rate * 0.45) / rate; g = x * (1.0 + x * x * (1.0 / 3.0 + x * x * (2.0 / 15.0 + x * x * 17.0 / 315.0))); } };
    struct Svf
    {
        double a = 0.0, b = 0.0, d = 1.0, k = 1.0, g = 0.0;
        void set (const Corner& c, double damping) { g = c.g; k = damping; d = 1.0 / (1.0 + g * (g + k)); }
        void clear() { a = b = 0.0; }
        void run (double x, double& lp, double& hp)
        {
            const double v3 = x - b, v1 = d * (a + g * v3), v2 = b + g * v1;
            a = 2.0 * v1 - a; b = 2.0 * v2 - b; lp = v2; hp = x - k * v1 - v2;
        }
    };
    struct LowPass4                                          // 24 dB an octave
    {
        Svf one, two;
        void set (double hz, double rate) { if (hz == was) return; was = hz; Corner c; c.set (hz, rate); one.set (c, 1.0 / 0.5412); two.set (c, 1.0 / 1.3066); }
        void clear() { one.clear(); two.clear(); }
        double run (double x) { double l, h; one.run (x, l, h); two.run (l, l, h); return l; }
        double was = -1.0;
    };
    struct OnePole
    {
        double z = 0.0, a = 0.0;
        void set (double hz, double rate) { a = 1.0 - std::exp (-2.0 * kPi * hz / rate); }
        double low (double x) { z += a * (x - z); return z; }
        double high (double x) { return x - low (x); }
    };

    // The one-knob filter. The feed has one of its own, so that it is not touched by the pops.
    struct KnobSetting
    {
        Corner lowC, highC; double blend = 0.0, boost = 1.0; bool low = false;
        void set (double v, double rate)
        {
            const double a = std::fabs (v);
            lowC.set (lowPassHz (v), rate); highC.set (highPassHz (v), rate);
            blend = std::min (1.0, std::max (0.0, (a - kFilterOpen) / 0.05)); boost = 1.0 + 1.8 * a * a; low = v < 0.0;
        }
    };
    struct KnobFilter
    {
        Svf l, h;
        void set (const KnobSetting& s) { l.set (s.lowC, 1.0 / 0.7071); h.set (s.highC, 1.0 / 0.7071); low = s.low; }
        void clear() { l.clear(); h.clear(); }
        double run (double x, double blend, double boost) { double lp, hp, d; l.run (x, lp, d); h.run (x, d, hp); return x + blend * ((low ? lp : hp * boost) - x); }
        bool low = false;
    };

    // Turns down at once, comes back slowly.
    struct Limiter
    {
        double g = 1.0, back = 0.0004;
        void prepare (double rate) { back = 1.0 - std::pow (1.0 - 0.0004, 48000.0 / rate); }
        double gain (double peak, double ceiling)
        {
            const double want = peak > ceiling ? ceiling / peak : 1.0;
            g += (1.0 - g) * back;
            if (g > 0.999999) g = 1.0;
            if (want < g) g = want;
            return g;
        }
    };

    // Everything WEAR does to one copy.
    struct Wear
    {
        double topA = 1.0, lowA = 0.0, noise = 0.0, drive = 0.05, holes = 0.0, holeDepth = 0.3, wow = 0.0, corner = 0.425, lo = 0.12, hi = 0.65;
        void set (double w, double rate)
        {
            topA = 1.0 - std::exp (-2.0 * kPi * 40000.0 * std::pow (1500.0 / 40000.0, std::pow (w, 0.85)) / rate);
            lowA = 1.0 - std::exp (-2.0 * kPi * std::pow (30.0, w) / rate);
            noise = w <= 0.0 ? 0.0 : std::pow (10.0, (-78.0 + 36.0 * w) / 20.0);
            drive = 0.05 + 1.2 * w;
            holes = 1.7 * std::pow (w, 1.7);
            holeDepth = 0.3 + 0.65 * w;
            wow = 0.0045 * w * w;
            corner = 0.425 * (1.0 + 6.0 * std::pow (1.0 - w, 3.0));
            lo = 0.12 + 0.28 * w;
            hi = 0.65 - 0.22 * w;
        }
    };

    // What a chip's memory holds.
    struct Bank
    {
        std::array<int16_t, kCells> cell {};                 // steps of 1/380
        double length = 0.0;                                 // in cells; not whole, so that loops keep time
        float  recPitch = 0.0f;                              // PITCH when it was made
        int    copy = 0;                                     // 0 = straight from the track, 1 = a copy of that, ...
        bool   round = false;                                // made by GO ROUND
        std::array<std::atomic<float>, kBars> bars {};       // for the panel
        void picture (double cells)                          // draws the bars anew
        {
            const int n = std::max (1, (int) cells);
            for (int b = 0; b < kBars; ++b)
            {
                int top = 0;
                for (int i = (int) ((int64_t) b * n / kBars), e = std::max (i + 1, (int) ((int64_t) (b + 1) * n / kBars)); i < e && i < kCells; ++i) top = std::max (top, std::abs ((int) cell[(size_t) i]));
                bars[(size_t) b].store ((float) (top / kSteps), std::memory_order_relaxed);
            }
        }
        void clearPicture() { for (auto& b : bars) b.store (0.0f, std::memory_order_relaxed); }
    };

    class Chip
    {
    public:
        void prepare (double sampleRate)
        {
            rate = sampleRate; per = 1.0 / rate;
            modLow.set (700.0, rate); lowTrack.set (40.0, rate);
            envUp = 1.0 - std::exp (-1.0 / (0.004 * rate)); envDown = 1.0 - std::exp (-1.0 / (0.9 * rate));
            gainGlide = 1.0 - std::pow (1.0 - 0.0006, 48000.0 / rate);
            popFade = std::exp (-1.0 / (0.0022 * rate));
            absorbTime = std::max (1, (int) (0.004 * rate));
            knobTime = 1.0 - std::exp (-1.0 / (0.008 * rate));
            limiter.prepare (rate);
            trackWear.set (0.35, rate);
            clear();
        }
        // Silence, and everything as it was when the plugin was opened. The memory is somewhere else.
        void clear()
        {
            playing = recording = false; bank = nullptr; pos = pop = absorb = absorbF = lastY = lastF = lastOut = 0.0; absorbLeft = 0;
            smooth.clear(); heard.clear(); feed.clear(); modLow.z = 0.0; still = 1 << 20; asleep = true; limiter.g = 1.0;
        }

        // ---- settings, taken over at once or gliding ----
        void setKnobs (double pitchTo, double modTo, double filterTo, bool now)
        {
            pitchT = pitchTo; modT = modTo; filterT = filterTo;
            if (now) { pitch = pitchT; mod = modT; filter = filterT; setFilter(); }
        }
        void setClicks (double c) { clicks = c; }
        // Every 16 samples: the filter follows its knob.
        void control (int samples)
        {
            if (filter == filterT) return;
            const double most = samples * 25.0 * per;        // (never faster than from end to end in 80 ms)
            const double move = (filterT - filter) * (1.0 - std::pow (1.0 - knobTime, samples));
            filter += std::min (most, std::max (-most, move));
            if (std::fabs (filterT - filter) < 1.0e-5) filter = filterT;
            const double from = setting.blend, up = setting.boost;
            setFilter();
            blendStep = (setting.blend - from) / samples; boostStep = (setting.boost - up) / samples; blend = from; boost = up; blendLeft = samples;
        }

        // ---- playing ----
        void play (Bank* b, bool loops, double popNow)
        {
            const double y = b->cell[0] / kSteps;
            if (playing) { absorb = lastY - y; absorbF = lastF - y; absorbLeft = absorbTime; }
            else if (absorbLeft > 0) { absorb = lastY; absorbF = lastF; absorbLeft = absorbTime; }
            bank = b; playing = true; pos = 0.0; gapOpen = false; pop = popNow; pitch = pitchT;
            looping = loops; latchGap(); asleep = false;
        }
        // The chip switches off in the middle of the sound.
        void stop (bool withPop = true)
        {
            if (! playing) return;
            playing = false;
            absorb = lastY; absorbF = lastF; absorbLeft = absorbTime;
            if (! withPop) pop = 0.0;
            else if (! gapOpen) pop = 0.16 * clicks + 0.35 * clicks * lastY;         // (in the gap of a loop it is off already)
        }
        void setLoop (bool l) { looping = l; }
        bool isPlaying() const { return playing; }
        double place() const { return playing && bank->length > 1.0 ? pos / bank->length : 0.0; }
        Bank* playsFrom() const { return playing ? bank : nullptr; }
        double cellsPerSample() const { return clock * per; }

        // One sample. partner = what bends the clock. Returns what is heard; next = what the next sampler records.
        double run (double partner, double& next)
        {
            const double m = modLow.low (partner);
            if (asleep && ! recording) { next = 0.0; return lastOut = 0.0; }
            glide();
            const double bend = mod * mod * 36.0 * m;
            if (const double s = pitch + bend; s != clockAt) { clockAt = s; clock = clockHz (s); }
            if (asleep) { next = 0.0; return lastOut = 0.0; }
            double y = 0.0, f = 0.0;
            if (playing) sound (y, f);
            if (absorbLeft > 0) { const double a = (double) absorbLeft / absorbTime; y += absorb * a; f += absorbF * a; if (--absorbLeft == 0) absorb = absorbF = 0.0; }
            lastY = y; lastF = f;
            if (! playing && absorbLeft == 0) { if (++still > (int) (0.25 * rate)) { smooth.clear(); heard.clear(); feed.clear(); pop = 0.0; asleep = true; } }
            else still = 0;
            smooth.set (0.425 * clock, rate);
            const double sm = smooth.run (y);
            pop *= popFade;
            if (blendLeft > 0) { blend += blendStep; boost += boostStep; if (--blendLeft == 0) { blend = setting.blend; boost = setting.boost; } }
            const double o = heard.run (sm + pop, blend, boost);
            next = feed.run (f, blend, boost);
            return lastOut = o;
        }
        double out() const { return lastOut; }

        // ---- recording ----
        // semitones = the clock, seconds = how long it will be (or could be), isCopy = with WEAR
        void record (Bank* b, double semitones, double seconds, bool isCopy, uint32_t chanceFrom, double wear)
        {
            stop();
            recBank = b; recording = true; full = false; fromCopy = isCopy; recPos = 0.0; lastCell = -1; xWas = step = 0.0; seed = chanceFrom; env = 0.0; gain = 1.0;
            antiAlias.clear(); top.z = low.z = lowTrack.z = 0.0;
            pitch = pitchT = semitones;
            cycles = std::max (1.0, std::round (seconds * (0.8 + 1.4 * chance (seed, 9))));
            barCells = std::max (1.0, seconds * clockHz (pitch)); lastCellValue = 0; barAt = -1; barTop = 0;
            b->clearPicture(); b->length = 0.0;
            holeCount = 0;
            if (isCopy)
            {
                Wear w; w.set (wear, rate);
                const int n = std::min (kMostHoles, (int) std::floor (w.holes * seconds + chance (seed, 5)));
                const double f = clockHz (pitch);
                for (int i = 0; i < n; ++i)
                    hole[(size_t) holeCount++] = { chance (seed, (uint32_t) (100 + i)) * seconds * f, (0.012 + 0.10 * chance (seed, (uint32_t) (200 + i)) * chance (seed, (uint32_t) (300 + i))) * f,
                                                   1.0 - w.holeDepth * (0.35 + 0.65 * chance (seed, (uint32_t) (400 + i))) };
            }
        }
        bool isRecording() const { return recording; }
        bool isCopy() const { return fromCopy; }
        bool memoryFull() const { return full; }
        double recorded() const { return recPos; }           // in cells
        double recStep() const { return step; }
        // One sample of recording; call after run(). part = how much of the time has gone, 0..1
        void take (double x, const Wear& now, double part)
        {
            const Wear& w = fromCopy ? now : trackWear;
            if (fromCopy) { low.a = w.lowA; x = low.high (x); } else x = lowTrack.high (x);
            const double a = std::fabs (x);
            env += (a > env ? envUp : envDown) * (a - env);
            double want = env < 0.004 ? 1.0 : env < w.lo ? w.lo / env : env > w.hi ? w.hi / env : 1.0;
            want = std::min (fromCopy ? 2.5 : 3.0, std::max (0.25, want));
            gain += (want - gain) * gainGlide;
            x *= gain;
            const double drive = fromCopy ? w.drive : 0.7;
            x = std::tanh (x * drive) / drive;
            if (fromCopy) { top.a = w.topA; x = top.low (x); }
            antiAlias.set ((fromCopy ? w.corner : 0.425) * clock, rate);
            x = antiAlias.run (x);
            const double wobble = fromCopy ? 1.0 + w.wow * std::sin (2.0 * kPi * cycles * part) : 1.0;
            const int c = (int) recPos;
            if (c != lastCell && c < kCells)
            {
                lastCell = c;
                const double back = step > 0.0 ? (recPos - c) / step : 0.0, at = x - back * (x - xWas);
                double v = at * weak (c) + (fromCopy ? w.noise : 0.0007) * (chance (seed, (uint32_t) (c + 1000)) + chance (seed, (uint32_t) (c + 900000)) - 1.0f) * (1.0 + 3.0 * std::fabs (at));
                const int q = (int) std::lround (std::min (1.0, std::max (-1.0, v)) * kSteps);
                recBank->cell[(size_t) c] = (int16_t) q;
                lastCellValue = q;
                const int bar = std::min (kBars - 1, (int) (c * (double) kBars / barCells));
                if (bar != barAt) { barAt = bar; barTop = 0; }
                if (std::abs (q) > barTop) { barTop = std::abs (q); recBank->bars[(size_t) bar].store ((float) (barTop / kSteps), std::memory_order_relaxed); }
            }
            xWas = x;
            step = clock * wobble * per;
            recPos += step;
            if (recPos >= kCells) full = true;
        }
        // The recording ends here. cells = its length
        void close (double cells)
        {
            recording = false;
            recBank->length = std::min ((double) kCells, std::max (0.0, cells));
            for (int c = lastCell + 1; c < kCells && c <= (int) recBank->length + 1; ++c) recBank->cell[(size_t) c] = (int16_t) lastCellValue;
            recBank->picture (recBank->length);
            recBank = nullptr;
        }
        void drop() { recording = false; recBank = nullptr; }
        Bank* recordsTo() const { return recBank; }

        Limiter limiter;                                     // on what this sampler records from the circle
    private:
        static constexpr int kMostHoles = 32;
        struct Hole { double centre = 0.0, half = 1.0, level = 1.0; };
        double weak (int cell) const
        {
            float g = 1.0f;
            for (int i = 0; i < holeCount; ++i)
            {
                const auto& h = hole[(size_t) i];
                const double t = std::fabs (cell - h.centre) / h.half;
                if (t >= 1.3) continue;
                g = std::min (g, (float) (t < 0.7 ? h.level : h.level + (1.0 - h.level) * (0.5 - 0.5 * std::cos (kPi * (t - 0.7) / 0.6))));
            }
            return g;
        }
        void setFilter() { setting.set (filter, rate); heard.set (setting); feed.set (setting); blend = setting.blend; boost = setting.boost; blendLeft = 0; }
        void glide()
        {
            if (pitch != pitchT) { pitch += knobTime * (pitchT - pitch); if (std::fabs (pitchT - pitch) < 1.0e-5) pitch = pitchT; }
            if (mod != modT) { mod += knobTime * (modT - mod); if (std::fabs (modT - mod) < 1.0e-6) mod = modT; }
        }
        void latchGap() { gapSeconds = looping ? 0.084 * clicks : 0.0; }     // (CLICKS counts from the next time round)
        void sound (double& y, double& f)
        {
            const auto& mem = bank->cell;
            const double len = bank->length;
            auto cell = [&mem] (int i) { return mem[(size_t) std::min (kCells - 1, i)] * (1.0 / kSteps); };
            const int whole = std::max (1, (int) len);
            const int c = (int) pos;
            const double st = clock * per, nx = pos + st;
            double v;                                        // each cell held for its tick, averaged over the host's sample
            if ((int) nx == c || nx >= len) v = cell (c);
            else { const double fr = std::min (1.0, (nx - (c + 1)) / st); v = cell (c) * (1.0 - fr) + cell (c + 1 < (int) len ? c + 1 : 0) * fr; }
            const bool off = gapSeconds > 0.0 && (gapOpen || pos > len - std::min (gapSeconds * clock, 0.5 * len));     // the chip is switched off
            {
                auto wrapped = [&] (int i) { return cell (i < 0 ? i + whole : i >= whole ? (i - whole) % whole : i); };
                const double t = pos - c;
                double p0 = wrapped (c - 1), p1 = wrapped (c), p2 = wrapped (c + 1), p3 = wrapped (c + 2);
                if (c == 0) p0 = p1;
                if (c + 1 >= whole) p2 = p3 = p1; else if (c + 2 >= whole) p3 = p2;
                f = p1 + 0.5 * t * (p2 - p0 + t * (2.0 * p0 - 5.0 * p1 + 4.0 * p2 - p3 + t * (3.0 * (p1 - p2) + p3 - p0)));
            }
            y = off ? 0.0 : v;
            if (off && ! gapOpen) { pop = 0.16 * clicks + 0.35 * clicks * cell (c); gapOpen = true; }
            pos = nx;
            if (pos < len) return;
            if (looping) { pos -= len; if (pos >= len) pos = 0.0; gapOpen = false; pop = -0.22 * clicks; latchGap(); }
            else { lastY = y; lastF = f; stop(); y = f = 0.0; }           // (the end of the sound fades in 4 ms, from the next lines of run())
        }

        double rate = 48000.0, per = 1.0 / 48000.0;
        // playing
        Bank* bank = nullptr;
        bool playing = false, looping = true, gapOpen = false, asleep = true;
        double pos = 0.0, gapSeconds = 0.0, pop = 0.0, popFade = 0.99, absorb = 0.0, absorbF = 0.0, lastY = 0.0, lastF = 0.0, lastOut = 0.0;
        int absorbLeft = 0, absorbTime = 192, still = 0;
        LowPass4 smooth;
        KnobFilter heard, feed;
        KnobSetting setting;
        double blend = 0.0, blendStep = 0.0, boost = 1.0, boostStep = 0.0; int blendLeft = 0;
        OnePole modLow;
        // knobs
        double pitch = 0.0, pitchT = 0.0, mod = 0.0, modT = 0.0, filter = 0.0, filterT = 0.0, clicks = 0.4, knobTime = 0.01, clock = 8000.0, clockAt = 1.0e9;
        // recording
        Bank* recBank = nullptr;
        bool recording = false, full = false, fromCopy = false;
        double recPos = 0.0, step = 0.0, xWas = 0.0, env = 0.0, gain = 1.0, cycles = 1.0, barCells = 1.0;
        double envUp = 0.0, envDown = 0.0, gainGlide = 0.0006;
        int lastCell = -1, lastCellValue = 0, barAt = -1, barTop = 0, holeCount = 0;
        uint32_t seed = 1;
        std::array<Hole, kMostHoles> hole;
        LowPass4 antiAlias;
        OnePole top, low, lowTrack;
        Wear trackWear;
    };
}

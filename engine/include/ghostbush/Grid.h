// Logic's musical grid: where the next beat or bar line is. Plain C++17, no JUCE. From KIOKUITO's Grid.h, for beats and bars.
//
// Everything is counted in quarter notes from the start of the song, as Logic tells it.

#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace ghostbush
{
    // What Logic says about the song at the first sample of a block.
    struct Transport
    {
        bool known = false, playing = false;
        int64_t position = -1;       // samples into the song, -1 = not told
        bool musical = false;        // the ones below are known
        double quarters = 0.0;       // the place in the song, in quarter notes
        double perMinute = 120.0;    // the tempo
        double barStart = 0.0;       // where the present bar began, in quarter notes
        double barLength = 4.0;      // how long a bar is, in quarter notes
        double beatLength = 1.0;     // and a beat
    };

    // Tells on which samples of a block a line is. Follows Logic's position from block to block, so that a line is never
    // missed nor counted twice, whatever the block size; a jump in the song (start, cycle) starts it afresh.
    class GridWatch
    {
    public:
        void reset() { rolling = false; }
        void begin (bool bars, const Transport& t, double sampleRate, int samples)
        {
            next = -1;
            if (! t.musical || ! t.playing || samples <= 0) { rolling = false; return; }
            perSample = t.perMinute / 60.0 / sampleRate;
            if (! (perSample > 0.0) || ! std::isfinite (t.quarters)) { rolling = false; return; }
            start = t.quarters;
            barStart = t.barStart;
            barLength = t.barLength > 0.01 ? t.barLength : 4.0;
            step = bars ? barLength : (t.beatLength > 0.01 ? t.beatLength : 1.0);
            count = samples;
            const double slack = 0.001 * sampleRate * perSample;             // 1 ms
            if (! rolling || std::fabs (start - expected) > slack) done = start - slack;
            done = std::max (done, start - slack);
            rolling = true;
            expected = start + count * perSample;
            find();
        }
        // True when sample i of the block is on a line. Call for every i in turn.
        bool hit (int i)
        {
            if (i != next) return false;
            // How far the sample is past the line, for loops that have to stay in time. Less than one sample; a song that
            // started a moment after the line counts from where it started.
            past = start + i * perSample - line;
            if (std::fabs (past) > 1.01 * perSample) past = 0.0;
            done = line;
            find();
            return true;
        }
        double pastLine() const { return past; }
    private:
        void find()
        {
            // The first line after 'done'. Lines within a bar start afresh at every bar line.
            const double tiny = 1.0e-7;
            const double base = barStart + std::floor ((done + tiny - barStart) / barLength) * barLength, end = base + barLength;
            line = base + (std::floor ((done + tiny - base) / step) + 1.0) * step;
            if (line > end - tiny) line = end;
            const double at = (line - start) / perSample;
            next = at < (double) count - 0.4999 ? (int) std::floor (std::max (0.0, at) + 0.4999) : -1;
        }
        int next = -1, count = 0;
        bool rolling = false;
        double perSample = 1.0, start = 0.0, barStart = 0.0, barLength = 4.0, step = 4.0, done = 0.0, expected = 0.0, line = 0.0, past = 0.0;
    };
}

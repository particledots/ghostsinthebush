// What the knobs mean. Shared by the sound, the panel's read-outs and Logic's read-outs, so they always agree.
// Plain C++17, no JUCE.

#pragma once

#include <algorithm>
#include <cmath>

namespace ghostbush
{
    inline constexpr double kMiddleClock = 8000.0;           // PITCH in the middle: the chip takes 8000 samples a second
    inline constexpr int    kCells = 64000;                  // and has room for 64000 of them

    inline float unit (float x) { return std::isfinite (x) ? std::min (1.0f, std::max (0.0f, x)) : 0.0f; }

    // The chip's clock in Hz. Never slower or faster than two octaves from the middle.
    inline double clockHz (double semitones) { return kMiddleClock * std::exp2 (std::min (24.0, std::max (-24.0, semitones)) / 12.0); }
    // A pitch beyond that is played in another octave, so that it stays in tune.
    inline double foldSemitones (double s) { while (s > 24.0) s -= 12.0; while (s < -24.0) s += 12.0; return s; }
    // Seconds of sound that fit at a PITCH.
    inline double roomSeconds (double semitones) { return kCells / clockHz (semitones); }

    // LEVEL and OUTPUT: silent, 0 dB at 0.8, +6 dB at the end.
    inline float levelGain (float knob)
    {
        const float k = unit (knob);
        if (k == 0.8f) return 1.0f;
        return k < 0.8f ? std::pow (k / 0.8f, 2.77f) : std::exp2 ((k - 0.8f) * 5.0f);
    }
    // INPUT: silent, 0 dB in the middle, +12 dB at the end.
    inline float inputGain (float knob)
    {
        const float k = unit (knob);
        if (k == 0.5f) return 1.0f;
        return k < 0.5f ? 4.0f * k * k : std::exp2 ((k - 0.5f) * 4.0f);
    }
    // MIX: how loud the track and the samplers are.
    inline float mixTrack (float mix)    { return std::min (1.0f, std::max (0.0f, 1.0f - mix)); }
    inline float mixSamplers (float mix) { return std::min (1.0f, std::max (0.0f, 1.0f + mix)); }

    // FILTER: the corner in Hz. Left of the middle low-pass, right of it high-pass.
    inline double lowPassHz (double v)  { return v < 0.0 ? 4500.0 * std::pow (170.0 / 4500.0, std::pow (-v, 0.85)) : 9000.0; }
    inline double highPassHz (double v) { return v > 0.0 ? 25.0 * std::pow (1500.0 / 25.0, std::pow (v, 0.7)) : 12.0; }
    inline constexpr double kFilterOpen = 0.02;              // nearer to the middle than this: open

    inline int copyTimes (int menu) { return 1 << std::min (3, std::max (0, menu)); }     // 1, 2, 4, 8
}

// Ghost Bush engine: SNAP, SCALE and KEY. The rules and the code are COMPLICATOR's Pitch.h, unchanged but for these words.
//
// They act on the shift that is heard: PITCH now against PITCH when the recording was made, in semitones.
//
//   Snap Off        the shift is used as it is (smooth).
//   Snap Semitones  the shift lands on whole semitones.
//   Snap Steps      the shift lands on octaves and fifths: 0, +-7, +-12, +-19, +-24 ...
//
//   Scale (Off + 28) and Key (C..B): with a scale on, the shift only lands where (base note + shift) is a note of that
//   scale in that key. The base note is ROOT NOTE (what the recording is taken to be in), or the key that is played.
//   No shift and whole octaves are always allowed, so an unshifted recording is never moved.
//   With a scale on and Snap Off, the shift still moves in whole notes (a scale has no "between" notes).
//
// Header only, no dependencies.

#pragma once
#include "Scales.h"
#include <cmath>
#include <cstdlib>
namespace ghostbush
{
namespace pitch
{
    enum Snap { SnapOff = 0, SnapSemitones = 1, SnapSteps = 2 };

    constexpr int kSteps[] = { -48, -43, -36, -31, -24, -19, -12, -7, 0, 7, 12, 19, 24, 31, 36, 43, 48 };
    constexpr float kCoarseRange = 48.0f;

    inline int wrap12 (int n) { n %= 12; return n < 0 ? n + 12 : n; }

    // True when 'offset' (whole semitones) is allowed above 'baseNote' for this scale mask and key.
    inline bool allowed (int offset, int baseNote, int mask, int key)
    {
        if (mask == 0 || wrap12 (offset) == 0) return true;            // no scale, or the note itself / its octaves
        return (mask >> wrap12 (baseNote + offset - key)) & 1;
    }

    // The offset (semitones) actually played for a Coarse knob value 'coarse' (-48..+48).
    inline float quantize (float coarse, int snap, int scaleMenu, int key, int baseNote)
    {
        if (coarse > kCoarseRange) coarse = kCoarseRange;
        if (coarse < -kCoarseRange) coarse = -kCoarseRange;
        const int mask = scales::maskFor (scaleMenu);
        if (snap == SnapOff && mask == 0) return coarse;

        int best = 0;
        float bestDist = 1.0e9f;
        auto consider = [&] (int o)
        {
            if (! allowed (o, baseNote, mask, key)) return;
            const float dist = std::fabs ((float) o - coarse);
            // Ties go to the offset nearer to 0, so the result never depends on the search order.
            if (dist < bestDist - 1.0e-6f || (std::fabs (dist - bestDist) <= 1.0e-6f && std::abs (o) < std::abs (best)))
            { best = o; bestDist = dist; }
        };
        if (snap == SnapSteps)
            for (int o : kSteps) consider (o);
        else
            for (int o = -48; o <= 48; ++o) consider (o);
        return (float) best;
    }
} // namespace pitch
} // namespace ghostbush

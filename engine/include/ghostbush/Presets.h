// The factory presets (the PRESET menu). Plain C++17, no JUCE.
//
// A preset sets LOOP, IN, PITCH, FILTER, MOD and LEVEL of the four samplers, WEAR, LENGTH, REC STARTS, EACH COPY PLAYS,
// TRACK MEANWHILE, CLICKS, SPREAD, KEYS PLAY and HELD / FULL. It never touches a recording, REC, PLAY, HOLD, UNDO, GO ROUND,
// INPUT, MIX, OUTPUT, SNAP, SCALE, KEY, ROOT NOTE or Zoom.
//
// The chosen entry is saved with a project, so the order never changes: new ones only at the end.

#pragma once

#include "Params.h"

namespace ghostbush
{
namespace presets
{
    inline constexpr int kCount = 8;

    inline const char* name (int i)
    {
        static const char* const names[kCount] = { "Init", "Wearing Down", "Slow Fade", "Falling Apart", "Answering Machine",
                                                   "Four Ghosts", "Quarrel", "Haunted Keys" };
        return i >= 0 && i < kCount ? names[i] : "";
    }

    inline Params get (int i)
    {
        Params p;
        auto each = [&p] (float SamplerParams::* what, float a, float b, float c, float d) { p.s[0].*what = a; p.s[1].*what = b; p.s[2].*what = c; p.s[3].*what = d; };
        auto levels = [&] (float v) { each (&SamplerParams::level, v, v, v, v); };
        switch (i)
        {
            case 1:                                          // GO ROUND: gone after a few trips, from side to side
                p.wear = 0.62f; p.spread = 0.35f; p.clicks = 0.35f;
                break;
            case 2:                                          // GO ROUND: hardly to be noticed at first
                p.wear = 0.2f; p.length = FourBars; p.copyPlays = 1; p.clicks = 0.12f; p.spread = 0.2f;
                levels (0.825f);
                break;
            case 3:                                          // GO ROUND: rubble within a minute
                p.wear = 0.92f; p.length = OneBar; p.clicks = 0.75f; p.spread = 0.5f;
                each (&SamplerParams::mod, 0.12f, 0.16f, 0.14f, 0.18f);
                levels (0.77f);
                break;
            case 4:                                          // messages: each sampler takes the track, plays once, thin and slow
                for (auto& s : p.s) { s.in = FromTrack; s.loop = false; s.pitch = -4.0f; s.filter = 0.22f; }
                p.length = UntilFull; p.recStart = AtOnce; p.clicks = 0.85f; p.wear = 0.45f;
                levels (0.86f);
                break;
            case 5:                                          // recordings made at PITCH 0 become a chord
                each (&SamplerParams::pitch, 0.0f, -12.0f, 7.0f, -5.0f);
                each (&SamplerParams::filter, 0.0f, 0.0f, 0.0f, -0.1f);
                p.spread = 0.8f; p.clicks = 0.25f;
                break;
            case 6:                                          // both pairs bend each other
                each (&SamplerParams::mod, 0.5f, 0.38f, 0.44f, 0.56f);
                each (&SamplerParams::pitch, 0.0f, -7.0f, 0.0f, -12.0f);
                p.spread = 0.6f; p.wear = 0.4f;
                break;
            case 7:                                          // chords from recordings while the keys are held
                p.keysPlay = KeysInTurn; p.keysMode = KeysHeld;
                p.clicks = 0.15f; p.spread = 0.5f; p.wear = 0.4f;
                each (&SamplerParams::filter, -0.12f, -0.12f, -0.12f, -0.12f);
                levels (0.82f);
                break;
            default: break;
        }
        return p;
    }
}
}

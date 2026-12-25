// Everything the controls can say to the engine, as plain numbers. Plain C++17, no JUCE.
//
// The plugin has 54 controls from version 0.1.0 on.

#pragma once

namespace ghostbush
{
    inline constexpr int kSamplers = 4;

    enum Source    { FromTrack = 0, FromCircle, FromBoth };
    enum Length    { UntilFull = 0, OneBeat, TwoBeats, OneBar, TwoBars, FourBars };
    enum RecStart  { AtOnce = 0, NextBeat, NextBar };
    enum TrackMode { StepsAside = 0, KeepsPlaying };
    enum KeysPlay  { KeysOff = 0, Keys1, Keys2, Keys3, Keys4, KeysAll, KeysInTurn };
    enum KeysMode  { KeysHeld = 0, KeysFull };

    struct SamplerParams
    {
        bool  hold = false;          // HOLD is down
        bool  loop = true;
        int   in = FromCircle;       // (sampler 1: FromTrack)
        float pitch = 0.0f;          // semitones, -12..+12: the chip's clock
        float filter = 0.0f;         // -1 low-pass .. 0 open .. +1 high-pass
        float mod = 0.0f;            // how far the partner bends the clock
        float level = 0.8f;          // knob 0..1, see levelGain in Curves.h (0.8 = 0 dB)
    };

    struct Params
    {
        Params() { s[0].in = FromTrack; }
        SamplerParams s[kSamplers];
        float wear = 0.5f;
        bool  goRound = false;
        int   length = TwoBars;
        int   recStart = NextBar;
        int   copyPlays = 0;         // menu entry: 1, 2, 4 or 8 times
        int   trackMode = StepsAside;
        float clicks = 0.4f;
        float spread = 0.0f;
        float input = 0.5f;          // knob 0..1: 0.5 = 0 dB, 1 = +12 dB
        int   snap = 0;              // see Pitch.h
        int   scale = 0;             // see Scales.h; 0 = off
        int   key = 0;
        float mix = 0.0f;            // -1 track only .. 0 both .. +1 samplers only
        float output = 0.8f;         // knob as level
        int   keysPlay = KeysOff;
        int   keysMode = KeysHeld;
        int   root = 60;             // 60 = C3 in Logic
    };

    // A note from Logic, on its exact sample of the block. note < 0: let go of all of them.
    struct NoteEvent { int at = 0, note = -1; bool on = false; };

    // The notes of the module's twelve buttons (C3 = 60, as in Logic): C1 to D#1 PLAY, E1 to G1 HOLD, G#1 to B1 REC.
    inline constexpr int kNotePlay = 36, kNoteHold = 40, kNoteRec = 44, kNoteKeys = 48;

    // The buttons that are pressed. One bit for each: REC 1 to 4, PLAY 1 to 4, UNDO.
    enum Button { BtnRec = 1, BtnPlay = 1 << 4, BtnUndo = 1 << 8 };
}

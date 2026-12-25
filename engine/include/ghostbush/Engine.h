// The Ghost Bush engine: four chips, the circle between them, the pairs that bend each other, GO ROUND, notes, the mix and
// the safety limiter. Plain C++17, no JUCE, no plugin code.
//
// What is heard: the track (once) and the samplers, each through its LEVEL and SPREAD. What a sampler records: the track,
// or what the sampler before it plays, or both. A sampler that records does not play, so nothing can howl; a limiter sits
// on every way from sampler to sampler, and a last one, which cannot be switched off, on what leaves the plugin.
//
// Recordings are never changed in place. A new one goes into a memory of its own and takes the old one's place when it is
// finished; the old one stays for UNDO, and what was there before an offline bounce comes back after it.

#pragma once

#include "Chip.h"
#include "Grid.h"
#include "Params.h"

#include <chrono>
#include <memory>
#include <mutex>
#include <vector>

namespace ghostbush
{
    // A recording on its way to or from a saved project.
    struct Recording
    {
        std::vector<int16_t> cells;                          // empty = nothing recorded
        double length = 0.0;
        float  recPitch = 0.0f;
        int    copy = 0;
        bool   round = false, goes = false;                  // goes: plays by itself when Logic starts (with LOOP on)
    };
    using Recordings = std::array<Recording, kSamplers>;

    // What a sampler is doing, for the panel. Read from any thread.
    struct SamplerView
    {
        enum State { Empty = 0, Waiting, Playing, Recording };
        std::atomic<int>   state { Empty }, copy { 0 };
        std::atomic<bool>  round { false }, pending { false }, held { false }, silent { false };    // pending: REC waits for its line; silent: records a sampler that does not play
        std::atomic<float> place { 0.0f }, seconds { 0.0f }, recPitch { 0.0f };          // place 0..1; seconds recorded so far, or in all
        std::atomic<const Bank*> bank { nullptr };                                       // whose bars to draw
    };
    struct RoundView
    {
        enum State { Off = 0, WaitsForLogic, WaitsForLine, FirstRecording, Going };
        std::atomic<int> state { Off }, plays { -1 }, records { -1 };
    };

    class Engine
    {
    public:
        Engine();

        void prepare (double sampleRate);                    // keeps the recordings, also when the rate changes
        void setParams (const Params& p) { next = p; }       // before each process call
        // In and out may be the same memory. mono: one channel in and out (outR may be null).
        void process (const float* inL, const float* inR, float* outL, float* outR, int n, Transport t = {},
                      const NoteEvent* notes = nullptr, int noteCount = 0, bool mono = false);

        // ---- from any other thread ----
        void press (int buttons) { pressed.fetch_xor (buttons & 0xf); pressed.fetch_or (buttons & ~0xf); }     // (REC twice before the next block: nothing)
        // An offline bounce begins or ends. The recordings of before come back at the end.
        void setOffline (bool);
        const SamplerView& view (int s) const { return views[(size_t) s]; }
        const RoundView& roundView() const { return roundSeen; }
        bool takeRoundStopped() { return roundStopped.exchange (false); }                // UNDO ended GO ROUND: its switch should go off
        Recordings save();                                   // the finished recordings
        void load (const Recordings&);                       // a project is being opened
        void idle (const Params&);                           // call regularly: while no audio runs, buttons are done here
        bool audioRunning() const { return nowMs() - lastAudio.load() < 250; }

    private:
        static constexpr int kBanks = 6;                     // enough for: now, UNDO, both again as before a bounce, a new recording
        struct Set { std::array<int, kSamplers> bank { -1, -1, -1, -1 }; std::array<bool, kSamplers> goes { false, false, false, false }; };
        struct Glide
        {
            double v = 0.0, t = 0.0;
            double step (double g) { if (v != t) { v += g * (t - v); if (std::fabs (t - v) < 1.0e-6) v = t; } return v; }
        };
        struct Take                                          // a recording by hand, under way
        {
            bool on = false, timed = false;
            int  into = -1;
            double units = 0.0, all = 1.0, first = 0.0;      // time gone and time in all, in quarters or seconds
            bool quarters = false;
            Glide track, circle;
        };
        static int64_t nowMs() { return std::chrono::duration_cast<std::chrono::milliseconds> (std::chrono::steady_clock::now().time_since_epoch()).count(); }

        Bank* bankOf (const Set& set, int s) { return set.bank[(size_t) s] < 0 ? nullptr : &banks[(size_t) (s * kBanks + set.bank[(size_t) s])]; }
        Bank* bankAt (int s, int b) { return &banks[(size_t) (s * kBanks + b)]; }
        int  freeBank (int s) const;
        bool rolling() const { return ! song.known || song.playing; }
        bool playsByKeys (int s) const { return prm.keysPlay == s + 1 || prm.keysPlay == KeysAll || prm.keysPlay == KeysInTurn; }

        void takeParams (bool now);
        double targetPitch (int s) const;
        void aim (int s, bool at);
        void buttons();
        void logicStarts();
        void logicStops();
        void startAgain();                                   // everything but the recordings back to the beginning

        void startPlaying (int s, int note, bool withPop);
        void stopPlaying (int s) { chip[(size_t) s].stop(); keyNote[(size_t) s] = -1; }
        void playButton (int s, bool fromNote);
        void holdButton (int s, bool on, bool fromNote);
        void recButton (int s);
        void note (const NoteEvent&);

        double lengthUnits (double clock, bool& quarters) const;
        void beginTake (int s, double past);
        void endTake (int s, bool keep, bool thenPlay);
        void undoAll();

        void roundWaits();
        void roundBegins (double past);
        void roundTurns();                                   // one LENGTH is over
        void roundRecords (double past);
        void roundEnds (bool logicStopped);
        void show();

        std::mutex guard;                                    // audio, against loading, saving, bounces and buttons without audio
        std::unique_ptr<Bank[]> banks;
        Set now, before, keptNow, keptBefore;
        bool haveBefore = false, keptHaveBefore = false, kept = false, offline = false;

        std::array<Chip, kSamplers> chip;
        std::array<Take, kSamplers> take;
        std::array<int, kSamplers> keyNote { -1, -1, -1, -1 };        // the key a sampler plays, or -1
        std::array<bool, kSamplers> waiting {}, holdKnob {}, holdNote {}, holding {};
        std::array<uint32_t, kSamplers> takes {};                     // counted from Logic's start, for repeatable chance
        int turn = 0;                                                 // KEYS PLAY In turn: who is next

        // GO ROUND
        enum RoundState { RoundOff, RoundWaits, RoundGoes };
        RoundState round = RoundOff;
        bool roundWas = false, roundBarred = false, roundNew = false;
        long copies = 0; int rest = 0, player = -1, recorder = -1, into = -1;
        double units = 0.0, all = 4.0, firstUnits = 0.0; bool inQuarters = true;      // (as in Take)

        Params next, prm;
        Transport song;
        GridWatch grid;
        double rate = 48000.0, glide = 0.01, perSample = 0.0;         // perSample: quarters in one sample
        std::array<Glide, kSamplers> level, panL, panR;
        Glide input, trackMix, samplerMix, output, aside;
        double wearNow = -1.0, wearSmooth = 0.5; Wear wear;
        Limiter last;
        unsigned count = 0;
        bool freshStart = true, wasPlaying = false, seenSong = false, monoNow = false, live = false;      // live: sound is being asked for
        int64_t expected = -1;

        std::atomic<int> pressed { 0 };
        std::atomic<int64_t> lastAudio { -100000 };
        std::atomic<bool> roundStopped { false };
        std::array<SamplerView, kSamplers> views;
        RoundView roundSeen;
    };
}

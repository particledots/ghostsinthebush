// How the sound samples were made that Bryn approved on 25 December 2026: the throwaway simulation, unchanged
// (approved_chip.h), and its scenes. Only the engine test uses this. The plugin's own chip has to sound the same.

#include "approved_chip.h"
#include "approved_scenes.h"

namespace approved
{
using namespace gb;

// GO ROUND: one sampler records while the one before it plays; the newest finished copy is heard. Pass 0 only records.
std::vector<Sound> round (const Sound& ph, double w, int passes)
{
    struct Round
    {
        Channel ch[4]; double w, T; Limiter lim[4]; long copies = 0;
        Round (double w_, double T_) : w (w_), T (T_) {}
        Sound pass (const Sound* track)
        {
            const long N = std::lround (T * FS); const int me = copies % 4, prev = (copies + 3) % 4; Sound out ((size_t) N);
            ch[me].playing = false; ch[me].startRec (T, copies > 0, (uint32_t) (1000 + copies), w);
            if (copies > 0) { ch[prev].playing = true; ch[prev].pos = 0; ch[prev].silence = 0; ch[prev].pop = copies > 1 ? -0.22 * ch[prev].clicks : 0; }
            for (long i = 0; i < N; ++i)
            {
                double fd = 0, d, o = 0;
                if (copies > 0) o = ch[prev].run (0, ch[prev ^ 1].lastOut, w, fd);
                const double in = copies > 0 ? lim[me].run (fd) : (*track)[(size_t) i % track->size()];
                ch[me].run (in, ch[me ^ 1].lastOut, w, d); out[(size_t) i] = (float) o;
            }
            ch[me].rec = false; if (ch[me].len <= 1) ch[me].len = std::min<double> (ch[me].rpos, CELLS);
            ch[prev].playing = false; ++copies; return out;
        }
    };
    Round r (w, ph.size() / FS);
    std::vector<Sound> all;
    for (int i = 0; i <= passes; ++i) all.push_back (r.pass (&ph));
    return all;
}

// Recorded at PITCH 0, played at p
Sound pitched (const Sound& ph, double p, size_t samples)
{
    Channel c; double fd; c.startRec (ph.size() / FS, false, 5, 0);
    for (float x : ph) c.run (x, 0, 0, fd);
    c.rec = false; c.pitch = p; c.playing = true;
    Sound o (samples); for (auto& x : o) x = (float) c.run (0, 0, 0, fd);
    return o;
}

double filterAt (double t) { return -1 + 2 * std::clamp ((t - 0.04) / 0.92, 0.0, 1.0); }
double modAt (double t) { return 0.6 * std::clamp ((t - 0.12) / 0.75, 0.0, 1.0); }

Sound filtered (const Sound& ph)
{
    Channel c; double fd; const double T = ph.size() / FS; c.startRec (T, false, 5, 0);
    for (float x : ph) c.run (x, 0, 0, fd);
    c.rec = false; c.playing = true; const long n = (long) (3 * T * FS); Sound o ((size_t) n);
    for (long i = 0; i < n; ++i) { c.filt = filterAt ((double) i / n); o[(size_t) i] = (float) c.run (0, 0, 0, fd); }
    return o;
}

Sound pair (const Sound& ph)
{
    Channel a, b; double fd; const double T = ph.size() / FS;
    a.startRec (T, false, 5, 0); b.startRec (T * 0.75, false, 6, 0);
    for (size_t i = 0; i < ph.size(); ++i) { a.run (ph[i], 0, 0, fd); b.run (ph[(i + (size_t) (1.6 * FS)) % ph.size()], 0, 0, fd); }
    a.rec = b.rec = false; b.pitch = -7; a.playing = b.playing = true; const long n = (long) (3 * T * FS); Sound o ((size_t) n); double la = 0, lb = 0;
    for (long i = 0; i < n; ++i) { a.mod = b.mod = modAt ((double) i / n); const double oa = a.run (0, lb, 0, fd), ob = b.run (0, la, 0, fd); la = oa; lb = ob; o[(size_t) i] = (float) (0.7 * (oa + ob)); }
    return o;
}
}

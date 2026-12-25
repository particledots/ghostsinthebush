#pragma once
#include <cstddef>
#include <vector>

namespace approved
{
    using Sound = std::vector<float>;
    std::vector<Sound> round (const Sound& phrase, double wear, int passes);
    Sound pitched (const Sound& phrase, double semitones, size_t samples);
    Sound filtered (const Sound& phrase);
    Sound pair (const Sound& phrase);
    double filterAt (double t);
    double modAt (double t);
}

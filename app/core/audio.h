// Song audio. The original Ogg Vorbis packets are copied into the game's FSB5 container, never re-encoded.
#pragma once
#include "util.h"

namespace orb {

struct SongAudio {
    Bytes fsb;
    int rate = 44100;
    int64_t frames = 0;    // At `rate`.
    int64_t samples = 0;   // The same length at 44.1 kHz, which map checks use.
    bool original = true;  // False when the song had to be stored uncompressed.
    double seconds() const { return double(frames) / rate; }
};
SongAudio storeAudio(const Bytes& ogg);

// Menu clip as 16-bit stereo WAV at 44.1 kHz.
Bytes previewWav(const Bytes& ogg, double start, double seconds);

// A preview, ready to be played: 16-bit stereo at 48 kHz. Takes BeatSaver's MP3 files and the WAV files made above.
inline constexpr int CLIP_RATE = 48000;
std::vector<int16_t> decodeClip(const Bytes& file);

}  // namespace orb

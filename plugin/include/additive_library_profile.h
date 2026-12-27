// One installed song, as decoded from library.bin.
#pragma once
#include "additive_probe_level.h"
#include "additive_menu_profile.h"
namespace BsdAdditive {
struct ReviewedSong {
 const char *id,*title,*author,*path,*asset,*sha256;
 size_t bytes;uint64_t fnv;
 float bpm,duration,preview_duration;uint32_t difficulty_mask;
 ProbeDifficulty difficulties[5];MenuFileSpec cover,preview;
 const ProbeModes* modes = NULL;
 const ProbePresentation* presentation = NULL;
 const char* environment = NULL; // Explicit reviewed v2 routing; NULL preserves stock fallback.
 const char* folder = NULL;      // With the cover and the preview.
};
} // namespace

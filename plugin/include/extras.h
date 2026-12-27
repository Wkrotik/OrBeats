// The extras next to custom songs: ScoreSaber scores, no health warning, no shop banner. Each one has a switch,
// and each checks the game's code on its own before it changes anything.
#pragma once
#include "additive_runtime_library.h"
#include "settings.h"

// Continues on its own thread. `songs` is read later, on the game's thread.
void start_extras(const OrBeatsSettings& settings, void (*log)(const char*), const BsdAdditive::RuntimeLibrary* songs);
bool stop_extras();                                                            // False when the game still uses them.

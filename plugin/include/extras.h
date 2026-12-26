// The extras next to custom songs: ScoreSaber scores, no health warning, no shop banner. Each one has a switch,
// and each checks the game's code on its own before it changes anything.
#pragma once
#include "settings.h"

void start_extras(const OrBeatsSettings& settings, void (*log)(const char*));  // Continues on its own thread.
bool stop_extras();                                                            // False when the game still uses them.

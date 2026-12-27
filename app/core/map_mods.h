// The mods that maps can ask for, and which of them are installed. Each is a mod of its own in the mod repository.
#pragma once
#include <string>

namespace orb {

struct MapMod {
    unsigned bit;    // In the song list, too.
    char letter;     // In the charts.
    const char *name, *id;
};
inline constexpr MapMod MAP_MODS[] = {{1, 'N', "Noodle Extensions", "noodle-extensions"}, {2, 'M', "Mapping Extensions", "mapping-extensions"}, {4, 'C', "Chroma", "chroma"}};
inline constexpr unsigned NEEDED_MODS = 1 | 2;  // Without these a map can't be played. Chroma only changes how it looks.

unsigned installedMapMods();             // Their bits.
std::string mapModNames(unsigned bits);  // "Noodle Extensions and Chroma"

}  // namespace orb

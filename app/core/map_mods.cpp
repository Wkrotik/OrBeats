#include "map_mods.h"

#include <include/folders.h>

#include "platform.h"
#include "util.h"

namespace orb {

unsigned installedMapMods() {
    unsigned out = 0;
    for (const MapMod& mod : MAP_MODS)
        if (platform::exists(ORB_MODS "/" + std::string(mod.id) + ".prx")) out |= mod.bit;
    return out;
}
std::string mapModNames(unsigned bits) {
    std::vector<std::string> names;
    for (const MapMod& mod : MAP_MODS)
        if (bits & mod.bit) names.push_back(mod.name);
    return join(names, " and ");
}

}  // namespace orb

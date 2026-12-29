// Songs and models are only files. A mod shows them in the game, and nobody has to have it: this asks before they are installed without one.
#pragma once
#include <set>

#include "kit.h"

namespace orb {

struct Loader {
    std::string capability, name, missing;  // "songs", the mod that is offered, and what happens without it.
};
class Loaders {
public:
    // False when there is one: go on at once. Otherwise it asks, and proceeds when the player has decided. busy: true while the mod is being installed.
    bool ask(Kit& kit, const Loader& loader, std::function<void(bool)> busy, std::function<void()> proceed);

private:
    std::set<std::string> without;  // The player wants it that way. Until the app is closed.
};

}  // namespace orb

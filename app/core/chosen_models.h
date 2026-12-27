#pragma once
#include <string>

namespace orb {

// Only the game chooses models. Uninstalling a shared model clears its references for all profiles.
void forgetModel(int kind, const std::string& file);

}  // namespace orb

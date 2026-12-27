// Up to 0.10 some of today's mods were parts of the OrBeats plugin, with switches in the settings. An update installs the ones that were on.
#pragma once
#include <string>
#include <vector>

#include "http.h"

namespace orb {

std::vector<std::string> formerParts(const std::string& pluginVersion);  // The ids of their mods. Ask before the plugin is updated.
std::string bringFormerParts(Http& http, const std::vector<std::string>& ids);  // Gives the names of those that could not be installed.

}  // namespace orb

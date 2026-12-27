// GoldHEN's plugins.ini: which plugins it loads together with Beat Saber.
#pragma once
#include <functional>

#include "util.h"

namespace orb {

inline const std::string PLUGIN_LIST = "/data/GoldHEN/plugins.ini";
// Earlier names and parts of the plugin. Beat Saber must not load them next to the current one.
inline const std::string FORMER_PLUGINS[] = {"/data/GoldHEN/plugins/beat_saber_deluxe.prx", "/data/GoldHEN/plugins/orbeats_extras.prx", "/data/GoldHEN/plugins/orbeats.prx"};

// All of these keep every other byte, and throw Refuse for a damaged file.
bool pluginEnabled(const Bytes& ini);  // OrBeats, without its former parts.
Bytes enablePlugin(const Bytes& ini);
Bytes disablePlugin(const Bytes& ini);  // With its mods.
Bytes listMod(const Bytes& ini, const std::string& path);
Bytes unlistMod(const Bytes& ini, const std::string& path);
std::vector<std::string> listedMods(const Bytes& ini);

void changePluginList(const std::function<Bytes(const Bytes&)>& change);  // Reads the file, and writes it when something changed.

}  // namespace orb

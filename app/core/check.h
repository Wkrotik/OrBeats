// Tells how well a BeatSaver map would work on the PS4, before it is downloaded.
//
// The real converter decides, on the map's real charts: only those are read from the download, which is a small part of
// it. The music is left out. All that the converter needs from it is its length.
#pragma once
#include "beatsaver.h"
#include "platform.h"

namespace orb {

enum class Fit { Unknown, Full, Changes, No };
struct Verdict {
    Fit fit = Fit::Unknown;
    std::vector<std::string> notes;  // What changes, or the reason why the map can't be installed.
};

// Nothing when the server does not offer parts of this file yet. Throws Refuse when the map can't be reached.
// `mods`: see convertMap().
std::optional<Verdict> checkMap(Http& http, const MapCard& map, unsigned mods);

// The same for files that are already here; `seconds` is BeatSaver's rounded length. `song` provides the music when the
// rounding matters. Exposed for tests.
Verdict checkFiles(const Files& files, int seconds, unsigned mods, const std::function<Bytes()>& song);

// Results on the PS4's disk, so every map is checked only once per app version.
class Verdicts {
public:
    unsigned mods = 0;  // Results with other mods are others, and only the last ones are kept.
    void load();
    void save() const;
    const Verdict* find(const std::string& mapHash) const;
    void add(const std::string& mapHash, Verdict verdict);

private:
    std::map<std::string, Verdict> known;
    std::vector<std::string> order;  // Oldest first.
};

}  // namespace orb

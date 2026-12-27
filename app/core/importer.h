// One downloaded map -> a song that is ready to be written as a game bundle.
#pragma once
#include <memory>

#include "audio.h"
#include "charts.h"

namespace orb {

// Info.dat plus charts. Cleaned or converted charts replace the originals by name.
struct MapSource {
    const Files* files;
    Value info;
    std::map<std::string, std::shared_ptr<const Value>> charts;
    Value audioData;  // Tempo regions of format 4; null otherwise.

    explicit MapSource(const Files& files);
    const Bytes& file(const Value& name) const;  // Throws when it is missing.
    std::shared_ptr<const Value> chart(const Value& name);
    Value take(const Value& name, std::shared_ptr<const Value> chart = {});  // To change it. Without a copy when nothing else needs it.
    bool isV4() const { return !startsWith(versionOf(info, "_version"), "2."); }
    std::vector<std::string> chartNames() const;  // In the order that BeatSaver hashes them.
};

struct Level {
    int mode, difficulty;
    Value chart, light;
    int64_t notes = 0, bombs = 0, walls = 0;
    double njs = 0, offset = 0;
    std::string mods;  // That the plugin has to turn on for this chart: N, M and C for Noodle Extensions, Mapping Extensions and Chroma.
    std::string name() const;
};

struct Song {
    std::string title, author;
    double bpm = 0;
    std::string stage;  // Empty for the standard stage.
    std::optional<Presentation> presentation;
    std::vector<Level> levels;  // Sorted by mode, then difficulty.
    Value audioData;            // For the bundle, at the stored sample rate.
    std::string fingerprint;    // SHA-256 over everything that is played.
    std::vector<std::string> notices;
};

struct Converted {
    Song song;
    SongAudio audio;
    std::vector<std::string> changes;  // Empty for a 1:1 conversion.
    bool endMatters = false;           // Something was cut or refused that a longer song could keep.
};

Song importExact(MapSource source, const SongAudio& audio);

// A map that can only be installed with changes comes back with those changes listed.
// The caller must show them and get the player's agreement before installing it.
// With `mods`, difficulties for the mods that the plugin has keep everything they were made with.
// Without music (`audio.fsb` is empty) it only finds out what would change: the song has no fingerprint then.
Converted convertMap(const Files& files, unsigned mods);
Converted convertMap(const MapSource& source, SongAudio audio, unsigned mods);
const Bytes& songFile(const MapSource& source);

std::string joinCharts(const std::vector<std::string>& names);  // "Expert, Lawless (Easy, Hard)"

// adapt.cpp
Converted adaptMap(const MapSource& source, SongAudio audio, const Refuse& problem, unsigned mods);

}  // namespace orb

#pragma once
#include <algorithm>
#include "library.h"
#include "map_mods.h"

namespace orb {
// BetterSongList (bsq-ports, GPLv3) SortMethods.cpp: artist falls back to
// mapper, with title as tie-breaker. Never reorder the source playlist.
struct SongList {
    inline static constexpr const char* orders[] = {"Pack order", "Title", "Artist", "Mapper", "Shortest first", "Fastest BPM"};
    inline static constexpr const char* filters[] = {"All maps", "No map mods", "Noodle Extensions", "Mapping Extensions", "Chroma", "Under 3 minutes", "5 minutes or more"};
    int order = 0, filter = 0;
    static std::string lower(std::string s) {
        for (char& c : s) if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
        return s;
    }
    std::vector<size_t> apply(const std::vector<Installed>& songs, const std::vector<size_t>& pack) const {
        std::vector<size_t> out;
        for (size_t i : pack) {
            const auto& e = songs[i].entry;
            if (filter == 1 && e.mods) continue;
            if (filter >= 2 && filter <= 4 && !(e.mods & MAP_MODS[filter - 2].bit)) continue;
            if (filter == 5 && !(e.duration > 0 && e.duration < 180)) continue;
            if (filter == 6 && !(e.duration >= 300)) continue;
            out.push_back(i);
        }
        if (order) std::stable_sort(out.begin(), out.end(), [&](size_t a, size_t b) {
            const auto& x = songs[a]; const auto& y = songs[b];
            if (order == 4 && x.entry.duration != y.entry.duration) return x.entry.duration < y.entry.duration;
            if (order == 5 && x.entry.bpm != y.entry.bpm) return x.entry.bpm > y.entry.bpm;
            if (order == 2 || order == 3) {
                auto key = [&](const Installed& s) { return lower(order == 3 || s.entry.author.empty() ? s.mapper : s.entry.author); };
                auto l = key(x), r = key(y);
                if (l != r) return l < r;
            }
            return lower(x.entry.title) < lower(y.entry.title);
        });
        return out;
    }
};
}  // namespace orb

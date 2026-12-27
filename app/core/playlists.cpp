#include "playlists.h"

#include <algorithm>
#include <set>

#include "platform.h"

namespace orb {

using namespace platform;

static const std::string LISTS = "/data/orbeats/playlists.json", FOLDER = BASE + "/packs", PICTURES = "/data/orbeats/pack-pictures.json";
constexpr size_t RECENT = 10, MOST_STYLES = 8;

std::string playlistName(const std::string& typed) {
    std::string name;
    for (char c : typed)
        if (uint8_t(c) >= 32 && c != 127) name += c;
    name = trim(clip(trim(name), 40));
    while (name.size() > 128) name = clip(name, codepoints(name) - 1);  // The plugin's limit, in bytes.
    return name;
}

std::vector<Playlist> loadPlaylists() {
    std::vector<Playlist> out;
    try {
        auto raw = readFile(LISTS, 1 << 20);
        if (!raw) return out;
        const Value file = parseJson(*raw);
        for (const Value& row : file.at("playlists").items()) {
            Playlist list{playlistName(row.at("name").str()), {}};
            for (const Value& map : row.at("maps").items())
                if (!contains(list.maps, map.str()) && list.maps.size() < MAX_SONGS) list.maps.push_back(map.str());
            bool known = std::any_of(out.begin(), out.end(), [&](const Playlist& p) { return p.name == list.name; });
            if (!list.name.empty() && !known && out.size() < MAX_PLAYLISTS) out.push_back(std::move(list));
        }
    } catch (const std::exception& e) {
        log(std::string("the playlists were not used: ") + e.what());
    }
    return out;
}
void savePlaylists(const std::vector<Playlist>& lists) {
    Array rows;
    for (const Playlist& list : lists) rows.push_back(Object{{"name", list.name}, {"maps", Array(list.maps.begin(), list.maps.end())}});
    makeFolder("/data/orbeats");
    replaceFile(LISTS, writeJson(Object{{"playlists", std::move(rows)}}));
}

// ---- Styles ------------------------------------------------------------------------------------

// BeatSaver's tags also say how a map plays, which is not a style of music: an empty name.
static std::string styleName(const std::string& tag) {
    static const std::map<std::string, const char*> NAMES = {
        {"accuracy", ""}, {"ai", ""}, {"balanced", ""}, {"challenge", ""}, {"dance-style", ""}, {"fitness", ""}, {"poodle", ""}, {"speed", ""}, {"tech", ""},
        {"classical-orchestral", "Classical"}, {"comedy-meme", "Comedy"}, {"drum-and-bass", "Drum and Bass"}, {"folk-acoustic", "Folk and Acoustic"},
        {"funk-disco", "Funk and Disco"}, {"hip-hop-rap", "Hip Hop and Rap"}, {"j-pop", "J-Pop"}, {"j-rock", "J-Rock"}, {"k-pop", "K-Pop"}, {"kids-family", "Kids and Family"},
        {"rb", "R&B"}, {"tv-movie-soundtrack", "TV and Movies"}, {"video-game-soundtrack", "Video Games"}};
    if (auto known = NAMES.find(tag); known != NAMES.end()) return known->second;
    std::string name = playlistName(tag);
    bool start = true;
    for (char& c : name) {
        if (c == '-') c = ' ';
        if (start) c = char(toupper(uint8_t(c)));
        start = c == ' ';
    }
    return name;
}

std::vector<Pack> choosePacks(const std::vector<Installed>& songs, const std::vector<Playlist>& lists, bool automatic) {
    std::vector<Pack> out;
    auto add = [&](const std::string& kind, const std::string& name, std::vector<const Installed*> chosen) {
        // The game remembers the last pack by its ID, so it depends on the name only.
        if (!chosen.empty() && out.size() < MAX_PACKS) out.push_back({"orbeats_pack_" + sha256(kind + "\n" + name).substr(0, 8), name, std::move(chosen), kind == "playlist"});
    };
    std::multimap<std::string, const Installed*> byMap;
    for (const Installed& song : songs)
        if (!song.mapId.empty()) byMap.emplace(song.mapId, &song);
    for (const Playlist& list : lists) {
        std::vector<const Installed*> chosen;
        for (const std::string& map : list.maps)
            for (auto [at, end] = byMap.equal_range(map); at != end; ++at) chosen.push_back(at->second);
        add("playlist", list.name, std::move(chosen));
    }
    if (automatic && songs.size() > RECENT) {
        std::vector<const Installed*> newest;
        for (size_t i = 0; i < RECENT; ++i) newest.push_back(&songs[songs.size() - 1 - i]);
        add("recent", "Recently added", std::move(newest));
    }
    if (automatic) {
        std::map<std::string, std::vector<const Installed*>> found;
        for (const Installed& song : songs)
            for (const std::string& tag : song.tags)
                if (std::string name = styleName(tag); !name.empty() && (found[name].empty() || found[name].back() != &song)) found[name].push_back(&song);
        std::vector<std::pair<std::string, std::vector<const Installed*>>> order(found.begin(), found.end());
        std::stable_sort(order.begin(), order.end(), [](auto& a, auto& b) { return a.second.size() > b.second.size(); });
        if (order.size() > MOST_STYLES) order.resize(MOST_STYLES);
        std::sort(order.begin(), order.end());
        for (auto& [name, chosen] : order)
            // A style that all songs have would only repeat the first pack.
            if (chosen.size() > 1 && chosen.size() < songs.size()) add("style", name, std::move(chosen));
    }
    return out;
}

// ---- For the plugin ----------------------------------------------------------------------------

void writePacks(const std::vector<Pack>& packs, const std::function<Bytes(const Pack&)>& draw) {
    if (!makeFolder(GAME) || !makeFolder(BASE) || !makeFolder(FOLDER)) throw Refuse("The PS4 could not create a folder for the playlists.");
    Value known(Object{});
    try {
        if (auto raw = readFile(PICTURES, 65536)) known = parseJson(*raw);
        if (!known.object()) known = Object{};
    } catch (const Refuse&) {  // They are drawn again.
    }
    Value drawn(Object{});
    std::set<std::string> keep;
    Bytes body;
    auto text = [&](const std::string& s) { putLe(body, uint32_t(s.size())), body += s; };
    putLe(body, uint32_t(packs.size()));
    for (const Pack& pack : packs) {
        // Everything that the picture shows.
        std::string look = "1\n" + pack.name;
        for (size_t i = 0; i < std::min<size_t>(4, pack.songs.size()); ++i) look += "\n" + std::to_string(pack.songs[i]->entry.cover.fnv);
        look = sha256(look);
        const std::string path = FOLDER + "/" + pack.id + ".png";
        const Value& before = known.get(pack.id, EMPTY_OBJECT);
        std::string sum = before.textOr("fnv", "");
        int64_t bytes = before.get("bytes", Value(0)).integer() ? before.get("bytes", Value(0)).whole() : 0;
        if (before.textOr("look", "") != look || bytes <= 0 || sum.size() != 16 || !exists(path)) {
            const Bytes png = draw(pack);
            replaceFile(path, png);
            bytes = int64_t(png.size()), sum = format("%016llx", static_cast<unsigned long long>(fnv1a(png)));
        }
        drawn.set(pack.id, Object{{"look", look}, {"bytes", bytes}, {"fnv", sum}});
        keep.insert(pack.id + ".png");
        text(pack.id), text(pack.name);
        putLe(body, uint32_t(bytes)), putLe(body, uint64_t(strtoull(sum.c_str(), nullptr, 16)));
        putLe(body, uint32_t(std::min(pack.songs.size(), MAX_SONGS)));
        for (size_t i = 0; i < std::min(pack.songs.size(), MAX_SONGS); ++i) text(pack.songs[i]->entry.id);
    }
    Bytes file = "ORBPACK1";
    putLe(file, uint32_t(body.size())), putLe(file, fnv1a(body));
    file += body;
    if (auto old = readFile(BASE + "/packs.bin", 1 << 20); !old || *old != file) replaceFile(BASE + "/packs.bin", file);
    makeFolder("/data/orbeats");
    if (const Bytes list = writeJson(drawn); list != readFile(PICTURES, 65536).value_or("")) replaceFile(PICTURES, list);
    for (const std::string& name : listFolder(FOLDER))
        if (!keep.count(name)) removeFile(FOLDER + "/" + name);
}

}  // namespace orb

#include "playlists.h"

#include <algorithm>
#include <set>

#include "platform.h"
#include "quest_catalog.h"

namespace orb {

using namespace platform;

static const std::string LISTS = HOME + "/playlists", FOLDER = BASE + "/packs", PICTURES = HOME + "/pack-pictures.json";
constexpr size_t RECENT = 10, MOST_STYLES = 8;

std::string playlistName(const std::string& typed) {
    std::string name;
    for (char c : typed)
        if (uint8_t(c) >= 32 && c != 127) name += c;
    name = trim(clip(trim(name), 40));
    while (name.size() > 128) name = clip(name, codepoints(name) - 1);  // The plugin's limit, in bytes.
    return name;
}

std::string playlistRef(const Installed& song) { return !song.mapId.empty() ? lower(song.mapId) : !song.mapHash.empty() ? lower(song.mapHash) : song.entry.id; }

// The fields of a song in a playlist, as PlaylistCore reads them: levelid, hash and key.
struct Refs {
    std::map<std::string, const Installed*> hashes, keys, ids;
    explicit Refs(const std::vector<Installed>& songs) {
        for (const Installed& song : songs) {
            if (song.mapHash.size() == 40) hashes.emplace(lower(song.mapHash), &song);
            if (!song.mapId.empty()) keys.emplace(lower(song.mapId), &song);
            ids.emplace(song.entry.id, &song);
        }
    }
    std::string of(const Value& row) const {  // Empty for a row that names no song.
        if (!row.object()) return "";
        const std::string id = row.textOr(quest::LevelID, ""), key = lower(row.textOr(quest::Key, ""));
        std::string hash = lower(row.textOr(quest::Hash, ""));
        if (hash.empty() && (startsWith(id, "custom_level_") || startsWith(id, "custom_levelpack_"))) hash = lower(id.substr(id.rfind('_') + 1));
        if (auto known = hashes.find(hash); known != hashes.end()) return playlistRef(*known->second);
        if (auto known = ids.find(id); known != ids.end()) return playlistRef(*known->second);
        return !key.empty() ? key : !hash.empty() ? hash : id;
    }
    const Installed* song(const std::string& ref) const {
        for (const auto* known : {&keys, &hashes, &ids})
            if (auto found = known->find(ref); found != known->end()) return found->second;
        return nullptr;
    }
};

struct ListFile {
    Playlist list;
    Value json;
};
static std::vector<ListFile> readPlaylists(const Refs& refs) {
    std::vector<ListFile> out;
    auto names = listFolder(LISTS);
    std::sort(names.begin(), names.end(), [](const std::string& a, const std::string& b) { return std::pair(lower(a), a) < std::pair(lower(b), b); });
    size_t budget = 32 << 20;  // Their pictures are in them.
    for (const auto& file : names) {
        if (file.empty() || file[0] == '.' || !endsWith(lower(file), ".bplist")) continue;
        if (out.size() == MAX_PLAYLISTS || !budget) break;
        try {
            const std::string path = LISTS + "/" + file;
            auto raw = readFile(path, std::min<size_t>(budget, 8 << 20));
            if (!raw) continue;
            budget -= raw->size();
            ListFile one{{"", {}, path}, parseJson(*raw)};
            one.list.name = playlistName(one.json.at(quest::PlaylistTitle).str());
            if (one.list.name.empty()) throw Refuse("it has no name");
            if (std::any_of(out.begin(), out.end(), [&](const ListFile& other) { return other.list.name == one.list.name; })) throw Refuse("another one has the same name");
            std::set<std::string> seen;
            for (const Value& row : one.json.at(quest::Songs).items())
                if (std::string ref = refs.of(row); !ref.empty() && seen.insert(ref).second) one.list.maps.push_back(ref);
            out.push_back(std::move(one));
        } catch (const std::exception& e) {
            log("the playlist " + file + " was not used: " + e.what());
        }
    }
    return out;
}
std::vector<Playlist> loadPlaylists(const std::vector<Installed>& songs) {
    std::vector<Playlist> out;
    for (ListFile& one : readPlaylists(Refs(songs))) out.push_back(std::move(one.list));
    return out;
}
static Value rowOf(const std::string& ref, const Installed* song) {
    Value row(Object{});
    const std::string hash = song ? song->mapHash : ref.size() == 40 ? ref : "";
    if (song ? !song->mapId.empty() : hash.empty()) row.set(quest::Key, song ? song->mapId : ref);
    if (!hash.empty()) row.set(quest::Hash, hash), row.set(quest::LevelID, quest::TryMakeLevelID(&hash));
    else if (song) row.set(quest::LevelID, song->entry.id);
    if (song) row.set("songName", song->entry.title);
    if (song && !song->mapper.empty()) row.set("levelAuthorName", song->mapper);
    return row;
}
static std::string freeFile(const std::string& name) {
    std::string plain;
    for (char c : name) plain += isalnum(uint8_t(c)) || c == '-' || c == ' ' ? c : '_';
    if (plain.find_first_not_of("_ ") == std::string::npos) plain = "playlist";
    std::string path = LISTS + "/" + plain + ".bplist";
    for (int i = 2; exists(path); ++i) path = LISTS + "/" + plain + " " + std::to_string(i) + ".bplist";
    return path;
}
void savePlaylists(const std::vector<Playlist>& lists, const std::vector<Installed>& songs) {
    const Refs refs(songs);
    const std::vector<ListFile> before = readPlaylists(refs);
    for (const Playlist& list : lists) {
        const auto old = std::find_if(before.begin(), before.end(), [&](const ListFile& f) { return f.list.file == list.file; });
        const bool known = old != before.end();
        if (!known && !list.file.empty()) continue;  // It is gone or damaged in the meantime.
        if (known && old->list.name == list.name && old->list.maps == list.maps) continue;
        Value json = known ? old->json : Value(Object{{quest::PlaylistTitle, list.name}, {"playlistAuthor", "OrBeats"}});
        std::map<std::string, const Value*> rows;
        if (known)
            for (const Value& row : old->json.at(quest::Songs).items()) rows.emplace(refs.of(row), &row);
        Array kept;
        for (const std::string& ref : list.maps) kept.push_back(rows.count(ref) ? *rows.at(ref) : rowOf(ref, refs.song(ref)));
        json.set(quest::PlaylistTitle, list.name), json.set(quest::Songs, std::move(kept));
        makeFolder(HOME);
        if (!makeFolder(LISTS)) throw Refuse("The PS4 could not create a folder for the playlists.");
        replaceFile(known ? list.file : freeFile(list.name), writeJson(json));
    }
    for (const ListFile& old : before)
        if (std::none_of(lists.begin(), lists.end(), [&](const Playlist& p) { return p.file == old.list.file; }) && !removeFile(old.list.file)) throw Refuse("The PS4 could not delete " + old.list.file + ".");
}

// ---- Styles ------------------------------------------------------------------------------------

// BeatSaver's tags also say how a map plays, which is not a style of music: an empty name.
static const std::map<std::string, const char*> NAMES = {
    {"accuracy", ""}, {"ai", ""}, {"balanced", ""}, {"challenge", ""}, {"dance-style", ""}, {"fitness", ""}, {"poodle", ""}, {"speed", ""}, {"tech", ""},
    {"classical-orchestral", "Classical"}, {"comedy-meme", "Comedy"}, {"drum-and-bass", "Drum and Bass"}, {"folk-acoustic", "Folk and Acoustic"},
    {"funk-disco", "Funk and Disco"}, {"hip-hop-rap", "Hip Hop and Rap"}, {"j-pop", "J-Pop"}, {"j-rock", "J-Rock"}, {"k-pop", "K-Pop"}, {"kids-family", "Kids and Family"},
    {"rb", "R&B"}, {"tv-movie-soundtrack", "TV and Movies"}, {"video-game-soundtrack", "Video Games"}};
static std::string styleName(const std::string& tag) {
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
        if (!chosen.empty() && out.size() < lists.size() + MAX_PACKS) out.push_back({"orbeats_pack_" + sha256(kind + "\n" + name).substr(0, 8), name, std::move(chosen), ""});
    };
    const Refs refs(songs);
    for (const Playlist& list : lists) {
        std::vector<const Installed*> chosen;
        for (const std::string& map : list.maps)
            if (const Installed* song = refs.song(map)) chosen.push_back(song);
        add("playlist", list.name, std::move(chosen));
        if (!out.empty() && out.back().name == list.name) out.back().file = list.file;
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

// ---- For the game ------------------------------------------------------------------------------

static std::string lookOf(const Pack& pack) {  // Everything that the picture shows.
    std::string look = "1\n" + pack.name;
    for (size_t i = 0; i < std::min<size_t>(4, pack.songs.size()); ++i) look += "\n" + std::to_string(pack.songs[i]->entry.cover.fnv);
    return sha256(look);
}
// Playlists from others have a picture. Ours is made of the first covers, and customData says so.
static void drawPlaylist(const Pack& pack, const std::function<Bytes(const Pack&)>& draw) {
    static const char OURS[] = "orbeatsCover";
    const auto raw = readFile(pack.file, 8 << 20);
    if (!raw) return;
    Value json = parseJson(*raw);
    Value custom = json.get("customData", EMPTY_OBJECT);
    if (!custom.object()) custom = Object{};
    const std::string before = custom.textOr(OURS, ""), look = lookOf(pack);
    if (before == look || (before.empty() && (!json.textOr("image", "").empty() || !json.textOr("imageString", "").empty()))) return;
    custom.set(OURS, look);
    json.set("image", "data:image/png;base64," + toBase64(draw(pack))), json.set("customData", std::move(custom));
    replaceFile(pack.file, writeJson(json));
}

void writePacks(const std::vector<Pack>& all, const std::function<Bytes(const Pack&)>& draw) {
    std::vector<Pack> packs;
    for (const Pack& pack : all) {
        if (!pack.own()) packs.push_back(pack);
        else try {
            drawPlaylist(pack, draw);
        } catch (const std::exception& e) {
            log("no picture for the playlist " + pack.name + ": " + e.what());
        }
    }
    if (!makeFolder(HOME) || !makeFolder(BASE) || !makeFolder(FOLDER)) throw Refuse("The PS4 could not create a folder for the playlists.");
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
        const std::string look = lookOf(pack), path = FOLDER + "/" + pack.id + ".png";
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
    makeFolder(HOME);
    if (const Bytes list = writeJson(drawn); list != readFile(PICTURES, 65536).value_or("")) replaceFile(PICTURES, list);
    for (const std::string& name : listFolder(FOLDER))
        if (!keep.count(name)) removeFile(FOLDER + "/" + name);
}

}  // namespace orb

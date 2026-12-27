// packs.bin: what the app writes is read, songs that are gone are left out, and damage never gives a partial list.
#include "playlists.h"
#include <assert.h>
#include <string>
#include <vector>
using namespace BsdAdditive;
static std::string id(int n) { char s[40]; snprintf(s, sizeof s, "bsd_additive_%024d", n); return s; }
static std::string pack_id(int n) { char s[24]; snprintf(s, sizeof s, "orbeats_pack_%08x", n); return s; }
struct Pack { std::string id, name; std::vector<std::string> songs; };
static void number(std::string& out, uint64_t v, int bytes) { for (int i = 0; i < bytes; ++i) out += char(v >> 8 * i); }
static void text(std::string& out, const std::string& s) { number(out, s.size(), 4), out += s; }
static std::string file(const std::vector<Pack>& packs, const std::string& extra = "") {
    std::string body;
    number(body, packs.size(), 4);
    for (const Pack& p : packs) {
        text(body, p.id), text(body, p.name), number(body, 1000, 4), number(body, 77, 8), number(body, p.songs.size(), 4);
        for (auto& s : p.songs) text(body, s);
    }
    body += extra;
    std::string out = "ORBPACK1";
    number(out, body.size(), 4);
    number(out, probe_fnv_update(UINT64_C(14695981039346656037), (const unsigned char*)body.data(), body.size()), 8);
    return out + body;
}
static RuntimeLibrary library;
static Playlists lists;
static bool read(const std::string& data) {  // From memory of exactly this size, so that reading past the end is noticed.
    std::vector<unsigned char> exact(data.begin(), data.end());
    return decode_playlists(lists, library, exact.data(), exact.size());
}
int main() {
    library.count = 5;
    for (int i = 0; i < 5; ++i) strcpy(library.ids[i], id(i).c_str()), library.songs[i].id = library.ids[i];
    const std::string good = file({{pack_id(1), "Für Partys 🎵", {id(3), id(0), id(3), id(9)}}, {pack_id(2), "Gone", {id(8)}}, {pack_id(3), "Rock", {id(4)}}});
    assert(read(good) && lists.count == 2);  // One pack holds no installed song.
    assert(!strcmp(lists.packs[0].name, "Für Partys 🎵") && lists.packs[0].count == 2 && lists.packs[0].songs[0] == 3 && lists.packs[0].songs[1] == 0 && !lists.packs[0].sprite);
    assert(!strcmp(lists.packs[1].id, pack_id(3).c_str()) && lists.packs[1].count == 1 && lists.packs[1].songs[0] == 4);
    assert(lists.pictures[1].bytes == 1000 && lists.pictures[1].fnv == 77 && std::string(lists.pictures[1].path) == "/data/GoldHEN/AFR/CUSA12878/additive/packs/" + pack_id(3) + ".png");
    assert(read(file({})) && !lists.count);
    for (size_t n = 0; n < good.size(); ++n) assert(!read(good.substr(0, n)) && !lists.count);
    for (size_t n = 0; n < good.size(); ++n) {
        std::string bad = good;
        bad[n] ^= 0x20;
        assert(!read(bad) && !lists.count);
    }
    std::vector<Pack> many;
    for (int i = 0; i < int(kMaxExtraPacks); ++i) many.push_back({pack_id(i), std::string(128, 'n'), {id(1)}});
    assert(read(file(many)) && lists.count == kMaxExtraPacks);
    many.push_back({pack_id(99), "One too many", {id(1)}});
    assert(!read(file(many)));
    // The right checksum, but content that the app never writes.
    for (const Pack& p : {Pack{"OstVol1", "x", {id(1)}}, Pack{"orbeats_pack_0000000G", "x", {id(1)}}, Pack{pack_id(1), "", {id(1)}}, Pack{pack_id(1), std::string(129, 'n'), {id(1)}},
                          Pack{pack_id(1), "tab\t", {id(1)}}, Pack{pack_id(1), "\xc0\x80", {id(1)}}, Pack{pack_id(1), "x", {std::string(81, 'i')}}, Pack{pack_id(1), "x", std::vector<std::string>(kMaxGeneratedLevels + 1, id(1))}})
        assert(!read(file({p})) && !lists.count);
    assert(!read(file({{pack_id(1), "a", {id(1)}}, {pack_id(1), "b", {id(2)}}})) && !read(file({{pack_id(1), "a", {id(1)}}}, "x")));
    // A full list, with every song in every pack.
    library.count = kMaxGeneratedLevels;
    std::vector<std::string> all;
    for (int i = 0; i < int(kMaxGeneratedLevels); ++i) strcpy(library.ids[i], id(i).c_str()), library.songs[i].id = library.ids[i], all.push_back(id(int(kMaxGeneratedLevels) - 1 - i));
    many.clear();
    for (int i = 0; i < int(kMaxExtraPacks); ++i) many.push_back({pack_id(i), std::string(128, 'n'), all});
    assert(file(many).size() <= kPacksMaxBytes && read(file(many)) && lists.count == kMaxExtraPacks);
    for (const ExtraPack& pack : lists.packs) assert(pack.count == kMaxGeneratedLevels && pack.songs[0] == kMaxGeneratedLevels - 1 && pack.songs[kMaxGeneratedLevels - 1] == 0);
    puts("pass");
}

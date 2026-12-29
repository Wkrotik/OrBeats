// Deterministic barriers: the pytest timeout also detects lost work and deadlocks.
#include <cassert>

#include "parallel.h"
#include "worker.h"
#include "quest_catalog.h"
#include "song_details.h"
#include "song_list.h"

using namespace orb;

static void customDetails() {  // The rest is compared with the original in app/quest/customjson_parity.py.
    auto read = [](const char* text, bool v4) { return writeJson(songDetails(parseJson(text), v4)); };
    assert(read(R"({"difficultyBeatmaps":[{"characteristic":"Standard","difficulty":"Expert","customData":{"difficultyLabel":"Fun","oneSaber":false,"suggestions":["Chroma"],
        "colorLeft":{"r":1,"g":0.5,"b":0}}}],"customData":{"contributors":[{"name":"A","role":"Lights"}],"characteristicData":[{"characteristic":"Standard","label":"Main"}]}})", true) ==
        R"({"characteristics":{"Standard":{"difficulties":{"Expert":{"colors":{"colorLeft":[1.0,0.5,0.0,1.0]},"label":"Fun","oneSaber":false,"suggestions":["Chroma"]}},"label":"Main"}},"contributors":[{"name":"A","role":"Lights"}]})");
    // The original stops the game for these. Each one only loses the part that is wrong.
    assert(read(R"({"_difficultyBeatmapSets":[7,{"_difficultyBeatmaps":[null,{"_difficulty":3,"_customData":{"_warnings":["x"],"_colorLeft":{"r":1e300}}}]},{"_beatmapCharacteristicName":"Lawless",
        "_customData":{"_characteristicLabel":[]}}],"_customData":{"_contributors":[5,{"_name":1,"_role":"Mapper"}]}})", false) ==
        R"({"characteristics":{"":{"difficulties":{"Easy":{"warnings":["x"]}}}},"contributors":[{"role":"Mapper"}]})");
    for (const char* odd : {"[]", "null", "{}", "{\"difficultyBeatmaps\":{},\"_difficultyBeatmapSets\":3}"}) assert(read(odd, true) == "{}" && read(odd, false) == "{}");
}

static void ordered() {
    Http http;
    std::atomic<bool> cancel{false};
    std::atomic<size_t> fetched{0}, made{0}, stored{0};
    std::atomic<int> active{0}, attempts{0};
    Pipeline::Steps steps;
    steps.fetch = [&](Http& own, size_t i) {
        assert(i < stored + Pipeline::MOST);
        if (i < 2) {
            ++fetched;
            while (fetched < 2) platform::sleepMs(1);  // Two independent connections.
        }
        if (i == 2) throw Refuse("bad file");
        if (i == 4 && ++attempts == 2) assert(&own == &http && active == 0);
    };
    steps.make = [&](size_t i) {
        assert(i != 2);
        ++active;
        if (i < 2) {
            ++made;
            while (made < 2) platform::sleepMs(1);
        }
        --active;
        if (i == 3) throw Refuse("bad map");
        if (i == 4 && attempts == 1) throw std::bad_alloc();
    };
    steps.store = [&](Http&, size_t i, std::exception_ptr failed) {
        assert(i == stored && bool(failed) == (i == 2 || i == 3));
        if (failed) {
            try {
                std::rethrow_exception(failed);
            } catch (const Refuse& e) {
                assert(std::string(e.what()) == (i == 2 ? "bad file" : "bad map"));
            }
        }
        if (++stored == 7) cancel = true;
    };
    try {
        Pipeline(12, 2, steps, cancel).run(http);
        assert(false);
    } catch (const Cancelled&) {
        assert(stored == 7 && attempts == 2 && active == 0);
    }
}

static void queuedStop() {
    std::atomic<bool> release{false}, stopped{false};
    Worker worker;
    worker.run([&](Http& http) {
        while (!release) platform::sleepMs(1);
        assert(!*http.cancel);  // It was the queued installation that was stopped, not this search.
    }, {});
    worker.run([](Http&) { assert(false); }, [&](const std::string& why) { assert(why.empty()); stopped = true; }, true);
    worker.cancel = true;
    release = true;
    while (worker.busy()) worker.collect(), platform::sleepMs(1);
    assert(stopped);
}

int main() {
    customDetails();
    {
        std::vector<Installed> songs(3);
        songs[0].entry.title = "Zoo"; songs[0].mapper = "alpha";
        songs[1].entry.title = "apple"; songs[1].entry.author = "Alpha";
        songs[2].entry.author = "Beta";
        songs[0].entry.mods = 5; songs[1].entry.mods = 2;
        songs[0].entry.duration = 300; songs[1].entry.duration = 180; songs[2].entry.duration = 179;
        songs[1].entry.bpm = 192;
        const std::vector<size_t> pack{2, 0, 1};
        auto view = [&](int order, int filter) { return SongList{order, filter}.apply(songs, pack); };
        assert(view(0, 0) == pack && view(2, 0) == std::vector<size_t>({1, 0, 2}));
        assert(view(4, 0) == std::vector<size_t>({2, 1, 0}) && view(5, 0).front() == 1);
        const size_t expected[] = {2, 0, 1, 0, 2, 0};
        for (int f = 1; f < 7; ++f) assert(view(0, f) == std::vector<size_t>{expected[f - 1]});
    }
    assert(quest::SecondsToString(65, false) == "1:05");
    assert(quest::SecondsToString(3723, true) == "1:02:03");
    assert(quest::pickSong(0, 42) == -1 && quest::pickSong(1, 42) == 0);
    unsigned mask = 0;
    for (uint32_t seed = 0; seed < 100; ++seed) {
        int i = quest::pickSong(5, seed);
        assert(i >= 0 && i < 5);
        mask |= 1u << i;
    }
    assert(mask == 31);
    std::atomic<int> finished{0};
    try {
        inParallel(10, [&](size_t i) {
            ++finished;
            if (!i) throw Refuse("first");
            if (i == 2) throw Refuse("later");
        });
        assert(false);
    } catch (const Refuse& e) {
        assert(finished == 10 && std::string(e.what()) == "first");
    }
    ordered();
    queuedStop();
}

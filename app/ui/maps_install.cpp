#include "maps_page.h"

#include <algorithm>

#include "game_files.h"
#include "map_stages.h"
#include "platform.h"

namespace orb {

using namespace look;


Converted MapsPage::convert(const MapCard& card, const Files& files, unsigned mods) {
    try {
        Converted made = convertMap(files, mods);
        checks.add(card.hash, {made.changes.empty() ? Fit::Full : Fit::Changes, made.changes});
        return made;
    } catch (const Refuse& e) {
        checks.add(card.hash, {Fit::No, {e.what()}});
        throw;
    }
}

void MapsPage::install(const MapCard& card) {
    const Installed* old = installedMap(card.id);
    if (!old && songs.size() >= MAX_SONGS) return kit.message("Your library is full", format("There is room for %d songs. Remove one first.", int(MAX_SONGS)));
    step = Step::Downloading;
    checks.pause = true;
    kit.worker.run(
        [this, card, mods = mapMods, replaces = old ? old->entry.id : ""](Http& http) {
            auto pending = std::make_shared<Pending>();
            pending->card = card, pending->replaces = replaces;
            pending->files = download(http, card, [this](size_t done, size_t total) { kit.worker.done = done, kit.worker.total = total; });
            kit.worker.post([this] { step = Step::Converting; });
            pending->made = convert(card, pending->files, mods);
            kit.worker.post([this, pending] {
                if (pending->made.changes.empty()) return save(pending);
                std::vector<std::string> changes = pending->made.changes;
                for (std::string& change : changes) change = sentence(change);
                step = Step::None, checks.pause = false;
                kit.dialog = Dialog{"This map can't be converted 1:1", {"The PS4 version of the game can't play it exactly as it was made. If you install it, OrBeats makes these changes:"}, changes,
                                {"Install with changes", "Cancel"}, [this, pending](int choice) { if (!choice) save(pending); }, true};
            });
        },
        [this](const std::string& error) {
            step = Step::None, checks.pause = false;
            if (!error.empty()) kit.message("This map can't be installed", sentence(error));
        }, true);
}

// ---- Several maps ------------------------------------------------------------------------------

void MapsPage::askInstall(const std::vector<MapCard>& cards, const std::string& list) {
    size_t mine = 0, full = 0, never = 0;
    std::vector<std::string> changed;
    for (const MapCard& card : cards) {
        const Verdict verdict = verdictOf(card);
        if (installedMap(card.id)) ++mine;
        else if (verdict.fit == Fit::Full) ++full;
        else if (verdict.fit == Fit::Changes) changed.push_back(card.title + ": " + sentence(join(verdict.notes, "; ")));
        else if (verdict.fit == Fit::No) ++never;
    }
    const size_t open = cards.size() - mine - never, room = MAX_SONGS - std::min(MAX_SONGS, songs.size());
    if (!open) return kit.message("Nothing to install", mine ? "You already have every one of these maps that works on the PS4." : "None of these maps work on the PS4.", false);
    if (!room) return kit.message("Your library is full", format("There is room for %d songs. Remove some first.", int(MAX_SONGS)));
    if (list.empty() && open == full && full == cards.size() && open <= room) return installAll(cards, list, false);  // Nothing to tell.
    std::vector<std::string> facts;
    if (mine) facts.push_back(plural(mine, "map") + (mine == 1 ? " is" : " are") + " installed already.");
    if (never) facts.push_back(plural(never, "map") + " can't be installed.");
    if (size_t unknown = open - full - changed.size()) facts.push_back(plural(unknown, "map") + (unknown == 1 ? " is" : " are") + " not checked yet. OrBeats finds out on the way and skips what doesn't work.");
    if (open > room) facts.push_back(format("There is only room for %zu more.", room));
    if (!changed.empty()) facts.push_back(plural(changed.size(), "map") + " can't be converted 1:1 and" + (changed.size() == 1 ? " plays" : " play") + " with changes:");
    facts.insert(facts.end(), changed.begin(), changed.end());
    const bool choice = open != full;
    std::vector<std::string> buttons{"Install " + plural(open, "map")};
    if (choice) buttons.push_back("Only what plays fully");
    buttons.push_back("Cancel");
    const std::string title = list.empty() ? "Install " + (open == 1 ? "this map?" : format("these %zu maps?", open)) : "Install this playlist?";
    const std::string text = list.empty() ? "You can stop at any time." : "Its songs also become a playlist of yours, which is a pack in Beat Saber. A long one takes a while, and you can stop at any time.";
    kit.dialog = Dialog{title, {text}, facts, buttons, [this, choice, cards, list](int chosen) {
                            if (chosen == 0 || (choice && chosen == 1)) installAll(cards, list, chosen == 1);
                        }, !changed.empty()};
}

void MapsPage::installAll(const std::vector<MapCard>& all, const std::string& list, bool onlyFull) {
    struct Work {
        Files files;
        Prepared song;
        bool full = false;
    };
    auto several = std::make_shared<Several>();
    auto cards = std::make_shared<std::vector<MapCard>>();
    several->list = list;
    std::vector<std::string> titles;
    const size_t room = MAX_SONGS - std::min(MAX_SONGS, songs.size());
    for (const MapCard& card : all) {
        several->maps.push_back(card.id);
        if (!canChoose(card) || (onlyFull && verdictOf(card).fit == Fit::Changes)) continue;
        if (cards->size() < room) cards->push_back(card), titles.push_back(card.title);
        else ++several->beyond;
    }
    selection.stop();
    step = Step::Batch;
    checks.pause = true;
    auto work = std::make_shared<std::vector<Work>>(cards->size());
    BatchSteps steps;
    steps.fetch = [cards, work](Http& http, size_t i, const Http::Progress& progress) { (*work)[i].files = download(http, (*cards)[i], progress); };
    steps.make = [this, cards, work, onlyFull, mods = mapMods](size_t i) {
        const MapCard& card = (*cards)[i];
        const Files files = std::move((*work)[i].files);
        const Converted made = convert(card, files, mods);
        const bool full = made.changes.empty();
        if (!full && onlyFull) throw Refuse("it would play with changes");
        (*work)[i] = {{}, prepareSong(files, made, card.details, card.hash), full};
    };
    steps.store = [work, several](Http& http, size_t i, Pipeline& pipeline) {
        Work mine = std::exchange((*work)[i], {});
        const std::string stage = parseJson(mine.song.details).textOr("orbeatsStage", "");
        try {
            installSong(mine.song, "");
        } catch (const Refuse& e) {  // The disk is full, for example.
            throw EndBatch(e.what());
        }
        several->changed += !mine.full;
        mine = {};  // A stage can need most of the heap.
        if (stage.empty() || hasStage(stage)) return;
        try {
            pipeline.alone([&] { getStage(http, stage); });
        } catch (const Cancelled&) {  // The song itself is installed.
        }
    };
    runBatch(kit, batch, titles, 2, steps, [this, several](const Batch& result) { finishAll(*several, result); });
}

void MapsPage::finishAll(const Several& several, const Batch& result) {
    step = Step::None, checks.pause = false;
    reload();
    std::vector<Playlist> lists = playlists;
    auto mine = std::find_if(lists.begin(), lists.end(), [&](const Playlist& p) { return p.name == several.list; });
    std::vector<std::string> keys;
    for (const std::string& id : several.maps)
        if (installedMap(id) && (mine == lists.end() || !contains(mine->maps, id))) keys.push_back(id);
    bool listed_ = mine != lists.end();
    if (!several.list.empty() && !keys.empty() && (listed_ || lists.size() < MAX_PLAYLISTS)) {
        if (!listed_) mine = lists.insert(lists.end(), Playlist{several.list, {}});
        mine->maps.insert(mine->maps.end(), keys.begin(), keys.end());
        listed_ = true;
        const int before_ = packShown;
        changePlaylists(lists, several.list);
        if (view != INSTALLED && before_ < int(packs.size())) showPack(before_);
    } else if (result.done) {
        kit.worker.run([](Http&) { updateGame(); }, {});
    }
    if (kit.dialog) return;  // The playlist could not be saved.
    std::vector<std::string> text;
    if (result.done) {
        const char* them = result.done == 1 ? "it" : "them";
        text.push_back(several.list.empty() ? format("You'll find %s in Beat Saber the next time you start the game.", them)
                       : listed_            ? format("You'll find %s in your playlist “%s”, which is a pack in Beat Saber the next time you start the game.", them, several.list.c_str())
                                            : format("You already have %zu playlists, so these songs are only under All songs.", MAX_PLAYLISTS));
        if (several.changed) text.push_back(plural(several.changed, "map") + (several.changed == 1 ? " plays" : " play") + " with changes. The page of a song shows which.");
    }
    if (several.beyond) text.push_back(format("Your library is full, so %zu more did not fit.", several.beyond));
    for (const std::string& remark : result.remarks(several.list.empty() ? "" : " from the same playlist")) text.push_back(remark);
    if (text.empty()) text.push_back("Nothing was changed.");
    kit.dialog = Dialog{result.title("map"), text, result.left, {"OK"}, {}, !result.stopped.empty()};
}

void MapsPage::save(std::shared_ptr<Pending> pending) {
    step = Step::Saving;
    checks.pause = true;
    kit.worker.run(
        [this, pending](Http& http) {
            Prepared song = prepareSong(pending->files, pending->made, pending->card.details, pending->card.hash);
            installSong(song, pending->replaces);
            updateGame();
            const std::string stage = parseJson(song.details).textOr("orbeatsStage", "");
            pending->files.clear(), song = {};  // Converting a stage needs the memory.
            if (!stage.empty()) getStage(http, stage);
            kit.worker.post([this] {
                step = Step::None, checks.pause = false, mapJustInstalled = true, mapFocus = 0;
                newerHash.clear();
                reload();
            });
        },
        [this](const std::string& error) {
            step = Step::None, checks.pause = false;
            reload();
            kit.message("This map can't be installed", sentence(error));
        });
}

void MapsPage::remove(const std::vector<Installed>& chosen) {
    std::vector<std::string> ids, titles, maps;
    size_t bytes = 0;
    for (const Installed& s : chosen) ids.push_back(s.entry.id), maps.push_back(s.mapId), titles.push_back(s.entry.title), bytes += songBytes(s.entry);
    const bool one = chosen.size() == 1;
    std::string what = one ? "Remove this song?" : format("Remove %zu songs?", chosen.size());
    std::string text = (one ? "“" + titles[0] + "”" : chosen.size() == songs.size() ? "All your songs" : "These songs") + " will be deleted from this PS4, which frees " + megabytes(bytes) +
                       ". You can install " + (one ? "it" : "them") + " again later.";
    kit.dialog = Dialog{what, {text}, one || chosen.size() == songs.size() ? std::vector<std::string>{} : titles, {one ? "Remove" : format("Remove %zu songs", chosen.size()), "Cancel"},
                    [this, ids, maps](int choice) {
                        if (choice) return;
                        step = Step::Removing, removing = ids.size();
                        kit.worker.run(
                            [this, ids, maps](Http&) {
                                removeSongs(ids);
                                updateGame();
                                kit.worker.post([this, maps] {
                                    step = Step::None;
                                    forget(maps);
                                    reload();
                                    if (mapFromLibrary) map.reset();
                                    mapFocus = 0, mapJustInstalled = false;
                                });
                            },
                            [this](const std::string& error) {
                                step = Step::None;
                                reload();
                                kit.message("Nothing was removed", sentence(error));
                            });
                    },
                    true};
}

}  // namespace orb

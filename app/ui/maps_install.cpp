#include "maps_page.h"

#include <algorithm>

#include "game_files.h"
#include "map_stages.h"
#include "platform.h"

namespace orb {

using namespace look;


std::shared_ptr<MapsPage::Pending> MapsPage::prepare(Http& http, const MapCard& card, bool mods) {
    auto pending = std::make_shared<Pending>();
    pending->card = card;
    pending->files = download(http, card, [this](size_t done, size_t total) { kit.worker.done = done, kit.worker.total = total; });
    kit.worker.post([this] { if (step == Step::Downloading) step = Step::Converting; });
    try {
        pending->made = convertMap(pending->files, mods);
    } catch (const Refuse& e) {
        checks.add(card.hash, {Fit::No, {e.what()}});
        throw;
    }
    checks.add(card.hash, {pending->made.changes.empty() ? Fit::Full : Fit::Changes, pending->made.changes});
    return pending;
}

void MapsPage::install(const MapCard& card) {
    const Installed* old = installedMap(card.id);
    if (!old && songs.size() >= MAX_SONGS) return kit.message("Your library is full", format("There is room for %d songs. Remove one first.", int(MAX_SONGS)));
    step = Step::Downloading;
    checks.pause = true;
    kit.worker.run(
        [this, card, mods = kit.settings.mods, replaces = old ? old->entry.id : ""](Http& http) {
            auto pending = prepare(http, card, mods);
            pending->replaces = replaces;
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
        });
}

// ---- Whole playlists ---------------------------------------------------------------------------

void MapsPage::askInstallAll() {
    const Results& results = finder().results;
    if (results.found.empty() || (!results.ended && results.found.size() < MAX_SONGS)) return;
    size_t mine = 0, full = 0, changed = 0, never = 0;
    for (const MapCard& card : results.found) {
        if (installedMap(card.id)) ++mine;
        else if (Fit fit = verdictOf(card).fit; fit == Fit::Full) ++full;
        else if (fit == Fit::Changes) ++changed;
        else if (fit == Fit::No) ++never;
    }
    const size_t open = results.found.size() - mine - never, room = MAX_SONGS - std::min(MAX_SONGS, songs.size());
    if (!open) return kit.message("Nothing to install", mine ? "You already have every map of this playlist that works on the PS4." : "None of these maps work on the PS4.", false);
    if (!room) return kit.message("Your library is full", format("There is room for %d songs. Remove some first.", int(MAX_SONGS)));
    std::vector<std::string> facts;
    if (mine) facts.push_back(plural(mine, "map") + (mine == 1 ? " is" : " are") + " installed already.");
    if (never) facts.push_back(plural(never, "map") + " can't be installed.");
    if (changed) facts.push_back(plural(changed, "map") + (changed == 1 ? " plays" : " play") + " with changes.");
    if (size_t unknown = open - full - changed) facts.push_back(plural(unknown, "map") + (unknown == 1 ? " is" : " are") + " not checked yet. OrBeats finds out on the way and skips what doesn't work.");
    if (open > room) facts.push_back(format("There is only room for %zu more.", room));
    const bool choice = open != full;
    std::vector<std::string> buttons{"Install " + plural(open, "map")};
    if (choice) buttons.push_back("Only what plays fully");
    buttons.push_back("Cancel");
    kit.dialog = Dialog{"Install this playlist?", {"Its songs also become a playlist of yours, which is a pack in Beat Saber. A long one takes a while, and you can stop at any time."}, facts, buttons,
                    [this, choice](int chosen) {
                        if (chosen == 0 || (choice && chosen == 1)) installAll(chosen == 1);
                    }};
}

void MapsPage::installAll(bool onlyFull) {
    const Finder& f = finder();
    batch = {};
    batch.name = playlistName(f.openList->name);
    auto cards = std::make_shared<std::vector<MapCard>>();
    const size_t room = MAX_SONGS - songs.size();
    for (const MapCard& card : f.results.found) {
        batch.maps.push_back(card.id);
        if (installedMap(card.id) || verdictOf(card).fit == Fit::No) continue;
        if (cards->size() < room) cards->push_back(card);
        else ++batch.beyond;
    }
    batch.total = cards->size();
    step = Step::Batch;
    checks.pause = true;
    kit.worker.run(
        [this, cards, onlyFull, mods = kit.settings.mods, result = std::make_shared<Batch>(batch)](Http& http) {
            try {
                for (const MapCard& card : *cards) {
                    if (kit.worker.cancel) throw Cancelled();
                    kit.worker.done = kit.worker.total = 0;
                    kit.worker.post([this, at = result->at, title = card.title] { batch.at = at, batch.title = title; });
                    std::string why;
                    try {
                        std::shared_ptr<Pending> pending;
                        for (int tries = 1; !pending; ++tries) {
                            try {
                                pending = prepare(http, card, mods);
                            } catch (const NoConnection& e) {
                                if (tries == 3) {
                                    result->stopped = e.what();
                                    break;
                                }
                                for (int i = 0; i < 20 && !kit.worker.cancel; ++i) platform::sleepMs(100);
                            }
                        }
                        if (!pending) break;
                        const bool full = pending->made.changes.empty();
                        if (full || !onlyFull) {
                            Prepared song = prepareSong(pending->files, pending->made, card.details, card.hash);
                            pending->files.clear();
                            const std::string stage = parseJson(song.details).textOr("orbeatsStage", "");
                            try {
                                installSong(song, "");
                            } catch (const Refuse& e) {  // The disk is full, for example: the next one would fail as well.
                                result->stopped = e.what();
                                break;
                            }
                            ++(full ? result->full : result->changed);
                            song = {};
                            if (!stage.empty()) getStage(http, stage);
                        } else {
                            why = "it would play with changes";
                        }
                    } catch (const Refuse& e) {
                        why = e.what();
                    } catch (const std::bad_alloc&) {
                        why = "it needs more memory than the PS4 has";
                    }
                    if (!why.empty()) result->left.push_back(card.title + ": " + sentence(why)), platform::log("left out " + card.id + ": " + why);
                    ++result->at;
                }
            } catch (const Cancelled&) {
                result->cancelled = true;
            }
            kit.worker.post([this, result] { finishBatch(*result); });
        },
        [this](const std::string& error) {
            step = Step::None, checks.pause = false;
            reload();
            kit.message("The playlist can't be installed", sentence(error));
        });
}

void MapsPage::finishBatch(const Batch& result) {
    step = Step::None, checks.pause = false;
    reload();
    std::vector<Playlist> lists = playlists;
    auto mine = std::find_if(lists.begin(), lists.end(), [&](const Playlist& p) { return p.name == result.name; });
    std::vector<std::string> keys;
    for (const std::string& id : result.maps)
        if (installedMap(id) && (mine == lists.end() || !contains(mine->maps, id))) keys.push_back(id);
    const size_t installed = result.full + result.changed;
    bool listed_ = mine != lists.end();
    if (!result.name.empty() && !keys.empty() && (listed_ || lists.size() < MAX_PLAYLISTS)) {
        if (!listed_) mine = lists.insert(lists.end(), Playlist{result.name, {}});
        mine->maps.insert(mine->maps.end(), keys.begin(), keys.end());
        listed_ = true;
        const int before_ = packShown;
        changePlaylists(lists, result.name);
        if (view != INSTALLED && before_ < int(packs.size())) showPack(before_);
    } else if (installed) {
        kit.worker.run([](Http&) { updateGame(); }, {});
    }
    if (kit.dialog) return;  // The playlist could not be saved.
    std::vector<std::string> text;
    if (installed) {
        text.push_back((listed_ ? "You'll find " + std::string(installed == 1 ? "it" : "them") + " in your playlist “" + result.name + "”, which is a pack in Beat Saber the next time you start the game."
                                : format("You already have %zu playlists, so these songs are only under All songs.", MAX_PLAYLISTS)));
        if (result.changed) text.push_back(plural(result.changed, "map") + (result.changed == 1 ? " plays" : " play") + " with changes. The page of a song shows which.");
    }
    if (!result.stopped.empty()) text.push_back(sentence(result.stopped) + " You can install the rest later from the same playlist.");
    if (result.beyond) text.push_back(format("Your library is full, so %zu more did not fit.", result.beyond));
    if (!result.left.empty()) text.push_back("Not installed:");
    if (text.empty()) text.push_back("Nothing was changed.");
    std::string title = installed ? plural(installed, "map") + " installed" : "No maps were installed";
    if (result.cancelled || !result.stopped.empty()) title = format("Stopped: %zu of %zu maps installed", installed, result.total);
    kit.dialog = Dialog{title, text, result.left, {"OK"}, {}, !result.stopped.empty()};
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

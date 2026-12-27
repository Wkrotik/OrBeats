#include "worker.h"

#include <algorithm>

namespace orb {

using platform::Locked;

Worker::Worker() { thread = platform::startThread("orbeats-work", start, this); }
Worker::~Worker() {
    stop = cancel = true;
    platform::waitForThread(thread);
}
void* Worker::start(void* self) {
    static_cast<Worker*>(self)->loop();
    return nullptr;
}
void Worker::run(std::function<void(Http&)> job, std::function<void(const std::string&)> failed) {
    Locked lock(mutex);
    jobs.push_back({std::move(job), std::move(failed)});
}
void Worker::post(std::function<void()> result) {
    Locked lock(mutex);
    results.push_back(std::move(result));
}
bool Worker::collect() {
    std::vector<std::function<void()>> ready;
    {
        Locked lock(mutex);
        ready.swap(results);
    }
    for (auto& result : ready) result();
    return !ready.empty();
}
bool Worker::busy() {
    Locked lock(mutex);
    return working || !jobs.empty() || !results.empty();
}
void Worker::loop() {
    Http http;
    http.cancel = &cancel;
    while (!stop) {
        Job job;
        {
            Locked lock(mutex);
            working = !jobs.empty();
            if (working) job = std::move(jobs.front()), jobs.pop_front();
        }
        if (!job.run) {
            platform::sleepMs(8);
            continue;
        }
        cancel = stop.load();
        done = total = 0;
        std::string error;
        bool cancelled = false;
        try {
            job.run(http);
        } catch (const Cancelled&) {
            cancelled = true;
        } catch (const Malformed& e) {
            error = std::string("The data could not be read: ") + e.what();
        } catch (const std::bad_alloc&) {
            error = "The PS4 ran out of memory for this map.";
        } catch (const std::exception& e) {
            error = e.what();
        }
        if (!error.empty()) platform::log("job failed: " + error);
        if (job.failed && (!error.empty() || cancelled)) post([failed = job.failed, error] { failed(error); });
    }
}

// ---- Covers ------------------------------------------------------------------------------------

Covers::Covers() { thread = platform::startThread("orbeats-covers", start, this); }
Covers::~Covers() {
    stop = true;
    platform::waitForThread(thread);
}
void* Covers::start(void* self) {
    static_cast<Covers*>(self)->loop();
    return nullptr;
}
void Covers::endFrame() {
    Locked lock(mutex);
    wanted = std::move(asked);
    asked.clear();
}
std::shared_ptr<const Picture> Covers::get(const std::string& address, int size) {
    if (address.empty()) return nullptr;
    Locked lock(mutex);
    asked.push_back({address, size});
    auto found = pictures.find({address, size});
    return found == pictures.end() ? nullptr : found->second;
}
bool Covers::changed() { return arrived.exchange(false); }
bool Covers::loading() {
    Locked lock(mutex);
    return std::any_of(wanted.begin(), wanted.end(), [&](const Key& k) { return !pictures.count(k); });
}
void Covers::loop() {
    Http http;
    http.cancel = &stop;
    while (!stop) {
        Key next;
        {
            Locked lock(mutex);
            for (const Key& k : wanted)
                if (!pictures.count(k)) {
                    next = k;
                    break;
                }
        }
        if (next.first.empty()) {
            platform::sleepMs(15);
            continue;
        }
        std::shared_ptr<const Picture> picture;
        try {
            Bytes file = startsWith(next.first, "https://") ? http.get(next.first, 12 << 20) : platform::readFile(next.first, 12 << 20).value_or("");
            picture = std::make_shared<Picture>(toPicture(squareImage(decodeImage(file), next.second)));
        } catch (const std::exception& e) {
            platform::log("no cover for " + next.first + ": " + e.what());
        }
        Locked lock(mutex);
        pictures[next] = std::move(picture);
        order.push_back(next);
        for (size_t left = order.size(); order.size() > 90 && left--;) {  // About 25 MB.
            Key old = order.front();
            order.pop_front();
            if (contains(wanted, old) || contains(asked, old)) order.push_back(old);
            else pictures.erase(old);
        }
        arrived = true;
    }
}

// ---- Checks ------------------------------------------------------------------------------------

Checks::Checks() {
    thread = platform::startThread("orbeats-checks", start, this);
}
Checks::~Checks() {
    stop = true;
    platform::waitForThread(thread);
}
void* Checks::start(void* self) {
    static_cast<Checks*>(self)->loop();
    return nullptr;
}
void Checks::useMods(bool on) {
    Locked lock(mutex);
    verdicts = Verdicts{};
    verdicts.mods = on, verdicts.load();
    troubles.clear();
    arrived = true;
}
void Checks::want(const std::vector<MapCard>& maps) {
    Locked lock(mutex);
    wanted.clear();
    for (const MapCard& m : maps)
        if (!m.hash.empty() && !verdicts.find(m.hash)) wanted.push_back({m.hash, m.downloadUrl, m.seconds});
}
std::optional<Verdict> Checks::find(const std::string& mapHash) {
    Locked lock(mutex);
    const Verdict* found = verdicts.find(mapHash);
    return found ? std::optional<Verdict>(*found) : std::nullopt;
}
void Checks::add(const std::string& mapHash, Verdict verdict) {
    Locked lock(mutex);
    verdicts.add(mapHash, std::move(verdict));
    arrived = true;
}
bool Checks::changed() { return arrived.exchange(false); }
bool Checks::working() {
    Locked lock(mutex);
    for (const Wanted& w : wanted) {
        auto trouble = troubles.find(w.hash);
        if (!verdicts.find(w.hash) && (trouble == troubles.end() || (!trouble->second.offline && trouble->second.tries < 8))) return true;
    }
    return false;
}
const Checks::Wanted* Checks::next(int64_t now) {
    const Wanted* best = nullptr;  // A map that was not tried yet comes before one that failed.
    for (const Wanted& w : wanted) {
        if (verdicts.find(w.hash)) continue;
        auto trouble = troubles.find(w.hash);
        if (trouble == troubles.end()) return &w;
        if (!best && trouble->second.tries < 8 && trouble->second.again <= now) best = &w;
    }
    return best;
}
void Checks::loop() {
    Http http;
    http.cancel = &stop;
    int unsaved = 0;
    while (!stop) {
        MapCard map;
        bool found = false, mods;
        {
            Locked lock(mutex);
            mods = verdicts.mods;
            if (const Wanted* w = pause ? nullptr : next(platform::unixTime())) map.hash = w->hash, map.downloadUrl = w->url, map.seconds = w->seconds, found = true;
        }
        if ((!found && unsaved) || unsaved >= 25) {
            std::optional<Verdicts> copy;  // Writing takes a moment, and the screen must not wait for it.
            {
                Locked lock(mutex);
                copy = verdicts;
            }
            copy->save(), unsaved = 0;
        }
        if (!found) {
            platform::sleepMs(40);
            continue;
        }
        std::optional<Verdict> verdict;
        bool offline = false;
        try {
            verdict = checkMap(http, map, mods);
        } catch (const Cancelled&) {
            break;
        } catch (const std::exception& e) {
            offline = true;
            platform::log("could not check " + map.downloadUrl + ": " + e.what());
        }
        Locked lock(mutex);
        if (mods != verdicts.mods) continue;  // The switch was used meanwhile.
        if (verdict) {
            verdicts.add(map.hash, std::move(*verdict)), troubles.erase(map.hash), ++unsaved;
            arrived = true;
        } else {  // BeatSaver's servers offer parts of a file only after someone asked for it, usually a moment later.
            Trouble& t = troubles[map.hash];
            t.offline = offline, t.again = platform::unixTime() + (offline ? 20 : ++t.tries > 2 ? 5 : 1);
            t.tries += offline;
            arrived = true;
        }
    }
}

}  // namespace orb

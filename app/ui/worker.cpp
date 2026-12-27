#include "worker.h"

#include <algorithm>

#include "audio.h"
#include "pictures.h"

namespace orb {

using platform::Locked;

Worker::Worker() { thread = platform::startThread("orbeats-work", start, this); }
Worker::~Worker() {
    {
        Locked lock(mutex);
        stop = cancel = true;
    }
    platform::waitForThread(thread);
}
void* Worker::start(void* self) {
    static_cast<Worker*>(self)->loop();
    return nullptr;
}
void Worker::run(std::function<void(Http&)> job, std::function<void(const std::string&)> failed, bool stoppable) {
    Locked lock(mutex);
    if (stoppable) cancel = false;
    jobs.push_back({std::move(job), std::move(failed), stoppable});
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
    while (!stop) {
        Job job;
        {
            Locked lock(mutex);
            if (stop) return;
            working = !jobs.empty();
            if (working) job = std::move(jobs.front()), jobs.pop_front();
        }
        if (!job.run) {
            platform::sleepMs(8);
            continue;
        }
        done = total = 0;
        std::string error;
        bool cancelled = false;
        http.cancel = job.stoppable ? &cancel : &stop;
        try {
            if (*http.cancel) throw Cancelled();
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

// If the system refuses an extra thread, keep the others. Throwing out of a partially constructed
// pool would leave its threads running against freed memory.
static void startPool(std::vector<void*>& threads, std::initializer_list<const char*> names, void* (*start)(void*), void* self) {
    threads.reserve(names.size());
    try {
        for (const char* name : names) threads.push_back(platform::startThread(name, start, self));
    } catch (const std::exception&) {
        if (threads.empty()) throw;
    }
}
Covers::Covers() {
    startPool(threads, {"orbeats-cover1", "orbeats-cover2", "orbeats-cover3", "orbeats-cover4"}, start, this);
}
Covers::~Covers() {
    stop = true;
    for (void* thread : threads) platform::waitForThread(thread);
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
                if (!pictures.count(k) && !contains(loadingNow, k)) {
                    next = k;
                    loadingNow.push_back(k);
                    break;
                }
        }
        if (next.first.empty()) {
            platform::sleepMs(15);
            continue;
        }
        std::shared_ptr<const Picture> picture;
        try {
            const bool remote = startsWith(next.first, "https://");
            std::optional<Image> image = remote ? keptPicture(next.first, next.second) : std::nullopt;
            if (!image) {
                image = squareImage(decodeImage(remote ? fetchPicture(http, next.first) : platform::readFile(next.first, 12 << 20).value_or("")), next.second);
                if (remote) keepPicture(next.first, next.second, *image);
            }
            picture = std::make_shared<Picture>(toPicture(*image));
        } catch (const Cancelled&) {
            return;
        } catch (const std::exception& e) {
            platform::log("no cover for " + next.first + ": " + e.what());
        }
        Locked lock(mutex);
        loadingNow.erase(std::find(loadingNow.begin(), loadingNow.end(), next));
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

// ---- Player ------------------------------------------------------------------------------------

Player::Player() { thread = platform::startThread("orbeats-player", start, this); }
Player::~Player() {
    {
        Locked lock(mutex);
        quit = cancel = true, ++turn;
    }
    platform::waitForThread(thread);
}
void* Player::start(void* self) {
    static_cast<Player*>(self)->loop();
    return nullptr;
}
void Player::play(const std::string& address) {
    Locked lock(mutex);
    wanted = address, cancel = true, ++turn;
    progress = 0, status = Loading;
}
void Player::stop() {
    if (status == Silent) return;
    Locked lock(mutex);
    wanted.clear(), cancel = true, ++turn;
    status = Silent;
}
void Player::loop() {
    Http http;
    http.cancel = &cancel;
    for (unsigned done = 0; !quit;) {
        std::string address;
        unsigned number;
        {
            Locked lock(mutex);
            number = turn;
            if (number != done) address = wanted, cancel = quit.load();
        }
        if (number == done) {
            platform::sleepMs(15);
            continue;
        }
        done = number;
        int result = Silent;
        try {
            if (!address.empty()) perform(http, address, number);
        } catch (const Cancelled&) {
        } catch (const std::exception& e) {
            platform::log("no preview from " + address + ": " + e.what());
            result = Failed;
        }
        Locked lock(mutex);
        if (number == turn) status = result;
    }
}
void Player::perform(Http& http, const std::string& address, unsigned number) {
    const std::vector<int16_t> clip = decodeClip(startsWith(address, "https://") ? http.get(address, 8 << 20) : platform::readFile(address, 8 << 20).value_or(""));
    if (number != turn) return;
    struct Sound {
        int handle = platform::openSound();
        ~Sound() { platform::closeSound(handle); }
    } sound;
    {
        Locked lock(mutex);
        if (number != turn) return;
        status = Playing;
    }
    int16_t block[platform::SOUND_BLOCK * 2];
    constexpr size_t SIZE = std::size(block);
    for (size_t at = 0; at < clip.size(); at += SIZE) {
        const bool last = number != turn;  // Stopped: one more block that fades out, so that it does not click.
        for (size_t i = 0; i < SIZE; ++i) block[i] = at + i < clip.size() ? int16_t(last ? clip[at + i] * int(SIZE - i) / int(SIZE) : clip[at + i]) : int16_t(0);
        if (!platform::playSound(sound.handle, block)) throw Refuse("the PS4 stopped the sound");
        if (last) return;
        progress = double(at) / double(clip.size());
    }
}

// ---- Checks ------------------------------------------------------------------------------------

static constexpr int MOST_TRIES = 10;  // About 25 seconds.

Checks::Checks() {
    startPool(threads, {"orbeats-check1", "orbeats-check2", "orbeats-check3"}, start, this);
}
Checks::~Checks() {
    stop = true;
    for (void* thread : threads) platform::waitForThread(thread);
}
void* Checks::start(void* self) {
    static_cast<Checks*>(self)->loop();
    return nullptr;
}
void Checks::useMods(unsigned installed) {
    Locked lock(mutex);
    verdicts = Verdicts{};
    verdicts.mods = installed, verdicts.load();
    unsaved = 0;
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
    troubles.erase(mapHash);
    ++unsaved;
    arrived = true;
}
bool Checks::changed() { return arrived.exchange(false); }
bool Checks::working() {
    Locked lock(mutex);
    for (const Wanted& w : wanted) {
        auto trouble = troubles.find(w.hash);
        if (!verdicts.find(w.hash) && (trouble == troubles.end() || (!trouble->second.offline && trouble->second.tries < MOST_TRIES))) return true;
    }
    return false;
}
std::optional<Checks::Wanted> Checks::next() {
    if (pause) return std::nullopt;
    const int64_t now = platform::milliseconds();
    for (const Wanted& w : wanted) {
        if (running.count(w.hash) || verdicts.find(w.hash)) continue;
        auto trouble = troubles.find(w.hash);
        if (trouble == troubles.end() || (trouble->second.tries < MOST_TRIES && trouble->second.again <= now)) return w;
    }
    return std::nullopt;
}
bool Checks::save() {  // When there is nothing left to check, or after a number of results.
    std::optional<Verdicts> copy;  // Writing takes a moment, and the screen must not wait for it.
    {
        Locked lock(mutex);
        if (saving || !unsaved || (unsaved < 25 && (!running.empty() || next()))) return false;
        copy = verdicts, saving = true, unsaved = 0;
    }
    try {
        copy->save();
    } catch (const std::exception& e) {  // A cache failure must not terminate a worker.
        platform::log(e.what());
    }
    Locked lock(mutex);
    saving = false;
    return true;
}
void Checks::loop() {
    Http http;
    http.cancel = &stop;
    while (!stop) {
        if (save()) continue;
        std::optional<Wanted> mine;
        unsigned mods;
        {
            Locked lock(mutex);
            mods = verdicts.mods;
            if ((mine = next())) running.insert(mine->hash);
        }
        if (!mine) {
            platform::sleepMs(20);
            continue;
        }
        MapCard map;
        map.hash = mine->hash, map.downloadUrl = mine->url, map.seconds = mine->seconds;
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
        running.erase(map.hash);
        // A mod changed, or a full installation already gave a more reliable answer.
        if (mods != verdicts.mods || verdicts.find(map.hash)) continue;
        if (verdict) {
            verdicts.add(map.hash, std::move(*verdict)), troubles.erase(map.hash), ++unsaved;
        } else {  // BeatSaver's servers offer parts of a file only after someone asked for it, usually a moment later.
            Trouble& t = troubles[map.hash];
            t.offline = offline, t.again = platform::milliseconds() + (offline ? 20'000 : std::min(5000, 150 << t.tries));
            ++t.tries;
        }
        arrived = true;
    }
}

}  // namespace orb

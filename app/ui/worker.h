// Background work, each kind on a thread of its own. Results return to the UI thread.
#pragma once
#include <deque>
#include <functional>
#include <set>

#include "canvas.h"
#include "check.h"
#include "http.h"
#include "platform.h"

namespace orb {

class Worker {
public:
    Worker();
    ~Worker();
    // Jobs run one after another. What they post() runs in collect(), on the UI thread.
    // Only one stoppable job can be on screen. Stop belongs to it even while it waits behind a search.
    void run(std::function<void(Http&)> job, std::function<void(const std::string& error)> failed, bool stoppable = false);
    void post(std::function<void()> result);
    bool collect();  // True when something changed.
    bool busy();

    std::atomic<bool> cancel{false};
    std::atomic<size_t> done{0}, total{0};  // Of the current download.

private:
    static void* start(void* self);
    void loop();
    struct Job {
        std::function<void(Http&)> run;
        std::function<void(const std::string&)> failed;
        bool stoppable = false;
    };
    platform::Mutex mutex;
    std::deque<Job> jobs;
    std::vector<std::function<void()>> results;
    bool working = false;
    std::atomic<bool> stop{false};
    void* thread = nullptr;
};

// Cover pictures by address ("https://..." or a file on the PS4) and size.
// Several are loaded at once, and those from the network are kept on the PS4 in the size in which they are shown.
class Covers {
public:
    Covers();
    ~Covers();
    void endFrame();                                            // Loads what this frame asked for.
    std::shared_ptr<const Picture> get(const std::string& address, int size);  // Null while it is loading or when it failed.
    bool changed();                                             // True when a picture arrived since the last call.
    bool loading();

private:
    using Key = std::pair<std::string, int>;
    static void* start(void* self);
    void loop();
    platform::Mutex mutex;
    std::vector<Key> wanted, asked, loadingNow;
    std::map<Key, std::shared_ptr<const Picture>> pictures;  // Null for failed ones.
    std::deque<Key> order;                                   // Oldest first.
    std::atomic<bool> stop{false}, arrived{false};
    std::vector<void*> threads;
};

// Plays the preview of one song at a time.
class Player {
public:
    Player();
    ~Player();
    enum State { Silent, Loading, Playing, Failed };
    void play(const std::string& address);  // "https://..." or a file on the PS4. Ends what was playing.
    void stop();
    State state() { return State(status.load()); }
    double position() { return progress; }  // From 0 to 1.

private:
    static void* start(void* self);
    void loop();
    void perform(Http& http, const std::string& address, unsigned number);
    platform::Mutex mutex;
    std::string wanted;
    std::atomic<unsigned> turn{0};  // Goes up with every play() and stop().
    std::atomic<bool> quit{false}, cancel{false};
    std::atomic<int> status{Silent};
    std::atomic<double> progress{0};
    void* thread = nullptr;
};

// Finds out how well maps work on the PS4, a few at a time, in the order in which they are wanted.
class Checks {
public:
    Checks();
    ~Checks();
    void useMods(unsigned installed);  // Has to be called once at the start. Other results count with other mods.
    void want(const std::vector<MapCard>& maps);  // Replaces the previous list.
    std::optional<Verdict> find(const std::string& mapHash);
    void add(const std::string& mapHash, Verdict verdict);  // From an installation, which knows best.
    bool changed();                                         // True when a result arrived since the last call.
    bool working();
    std::atomic<bool> pause{false};  // Leaves the processor and the network to an installation.

private:
    struct Wanted {
        std::string hash, url;
        int seconds;
    };
    struct Trouble {  // A map that could not be read yet.
        int tries = 0;
        int64_t again = 0;  // When to try it once more, in platform::milliseconds().
        bool offline = false;
    };
    static void* start(void* self);
    void loop();
    std::optional<Wanted> next();  // The caller holds the lock.
    bool save();                   // True when there was something to do.
    platform::Mutex mutex;
    std::vector<Wanted> wanted;
    std::set<std::string> running;  // Hashes of the maps that a thread is busy with.
    std::map<std::string, Trouble> troubles;
    Verdicts verdicts;
    int unsaved = 0;
    bool saving = false;
    std::atomic<bool> stop{false}, arrived{false};
    std::vector<void*> threads;
};

}  // namespace orb

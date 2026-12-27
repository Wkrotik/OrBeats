#include "parallel.h"

#include <algorithm>

namespace orb {

using platform::Locked;

// ---- Parts of one job --------------------------------------------------------------------------

static constexpr int MOST_HELPERS = 3;  // In the whole app: the PS4 has six processor cores for it, and the screen and the callers need some.
static std::atomic<int> helpers{0};

namespace {
struct Parts {
    const std::function<void(size_t)>& job;
    const size_t count;
    std::atomic<size_t> next{0};
    platform::Mutex mutex;
    std::exception_ptr failed;
    size_t failedAt = count;

    void work() {
        for (size_t i; (i = next++) < count;) {
            try {
                job(i);
            } catch (...) {
                Locked lock(mutex);
                if (i < failedAt) failedAt = i, failed = std::current_exception();
            }
        }
    }
    static void* start(void* self) {
        static_cast<Parts*>(self)->work();
        return nullptr;
    }
};
}  // namespace

void inParallel(size_t count, const std::function<void(size_t)>& job) {
    Parts parts{job, count};
    void* threads[MOST_HELPERS];
    size_t started = 0;
    while (started + 1 < count && started < MOST_HELPERS) {
        if (helpers++ >= MOST_HELPERS) {
            --helpers;
            break;
        }
        try {
            threads[started] = platform::startThread("orbeats-help", Parts::start, &parts);
            ++started;
        } catch (const std::exception&) {  // This thread does everything then.
            --helpers;
            break;
        }
    }
    parts.work();
    for (size_t i = 0; i < started; ++i) platform::waitForThread(threads[i]), --helpers;
    if (parts.failed) std::rethrow_exception(parts.failed);
}

// ---- Pipeline ----------------------------------------------------------------------------------

Pipeline::Pipeline(size_t count, size_t makeThreads, Steps all, const std::atomic<bool>& cancelled) : makers(makeThreads), steps(std::move(all)), cancel(cancelled), things(count) {}
Pipeline::~Pipeline() {
    stop = true;
    for (void* thread : threads) platform::waitForThread(thread);
}
void* Pipeline::startFetching(void* self) {
    static_cast<Pipeline*>(self)->fetchAll();
    return nullptr;
}
void* Pipeline::startMaking(void* self) {
    static_cast<Pipeline*>(self)->makeAll();
    return nullptr;
}

void Pipeline::fetchAll() {
    Http http;
    http.cancel = &stop;
    while (!stop && !cancel) {
        size_t i = things.size();
        {
            Locked lock(mutex);
            if (nextFetch == things.size()) return;
            if (!held && nextFetch < stored + MOST) i = nextFetch++;
        }
        if (i == things.size()) {
            platform::sleepMs(5);
            continue;
        }
        std::exception_ptr failed;
        try {
            steps.fetch(http, i);
        } catch (...) {
            failed = std::current_exception();
        }
        Locked lock(mutex);
        things[i] = {failed || !steps.make ? At::Ready : At::Fetched, failed};
    }
}
void Pipeline::makeAll() {
    while (!stop && !cancel) {
        size_t mine = things.size();
        {
            Locked lock(mutex);
            for (size_t i = stored; i < std::min(things.size(), stored + MOST) && !held && mine == things.size(); ++i)
                if (things[i].at == At::Fetched) mine = i, things[i].at = At::Making, ++making;
        }
        if (mine == things.size()) {
            platform::sleepMs(5);
            continue;
        }
        std::exception_ptr failed;
        try {
            steps.make(mine);
        } catch (...) {
            failed = std::current_exception();
        }
        Locked lock(mutex);
        things[mine] = {At::Ready, failed}, --making;
    }
}

bool Pipeline::canStore(size_t number) {
    Locked lock(mutex);
    if (cancel && (!steps.make || things[number].at < At::Making)) throw Cancelled();
    return things[number].at == At::Ready;
}
static bool outOfMemory(const std::exception_ptr& failed) {
    try {
        if (failed) std::rethrow_exception(failed);
    } catch (const std::bad_alloc&) {
        return true;
    } catch (...) {
    }
    return false;
}

void Pipeline::run(Http& http) {
    if (things.empty()) return;
    if (cancel) throw Cancelled();
    // Reserve before starting: a failed allocation must never lose a join handle.
    threads.reserve(MOST + 2);
    threads.push_back(platform::startThread("orbeats-fetch", startFetching, this));
    if (steps.make) threads.push_back(platform::startThread("orbeats-make", startMaking, this));
    try {  // Extra workers are optional. Don't prefetch two large models at once.
        if (things.size() > 1 && (!steps.make || makers > 1)) threads.push_back(platform::startThread("orbeats-fetch2", startFetching, this));
        if (steps.make)
            for (size_t i = 1; i < std::min({makers, things.size(), MOST}); ++i) threads.push_back(platform::startThread("orbeats-make2", startMaking, this));
    } catch (const Refuse&) {
    }
    for (size_t i = 0; i < things.size(); ++i) {
        if (cancel) throw Cancelled();
        while (!canStore(i)) platform::sleepMs(5);
        std::exception_ptr failed = things[i].failed;  // Nobody else uses it once it is ready.
        if (!cancel && outOfMemory(failed)) {  // Together with the others it was too much.
            failed = nullptr;
            alone([&] {
                try {
                    steps.fetch(http, i);
                    if (steps.make) steps.make(i);
                } catch (...) {
                    failed = std::current_exception();
                }
            });
        }
        steps.store(http, i, failed);
        Locked lock(mutex);
        things[i].failed = nullptr;
        stored = i + 1;
    }
}

void Pipeline::alone(const std::function<void()>& job) {
    struct Hold {
        Pipeline& line;
        explicit Hold(Pipeline& p) : line(p) { set(true); }
        ~Hold() { set(false); }
        void set(bool on) {
            Locked lock(line.mutex);
            line.held = on;
        }
    } hold(*this);
    const auto busy = [&] {
        Locked lock(mutex);
        return making > 0;
    };
    while (busy()) platform::sleepMs(5);
    job();
}

}  // namespace orb

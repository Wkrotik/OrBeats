// Deterministic barriers: the pytest timeout also detects lost work and deadlocks.
#include <cassert>

#include "parallel.h"
#include "worker.h"

using namespace orb;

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

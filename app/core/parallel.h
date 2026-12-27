// Work on several threads at once.
#pragma once
#include <exception>

#include "http.h"
#include "platform.h"

namespace orb {

// Does job(0) to job(count - 1), several at a time when there are threads to spare. Returns when all have ended, and then throws the first one's error.
void inParallel(size_t count, const std::function<void(size_t)>& job);

// Takes many things through three steps: `fetch` and `make` on separate threads, and `store` one after another in the given order, on the
// caller's thread. Never more than MOST things are between the first and the last step, because each can need a lot of memory.
class Pipeline {
public:
    static constexpr size_t MOST = 3;
    struct Steps {
        std::function<void(Http&, size_t)> fetch;
        std::function<void(size_t)> make;  // May be missing.
        std::function<void(Http&, size_t, std::exception_ptr failed)> store;  // `failed`: what one of the other steps threw.
    };
    Pipeline(size_t count, size_t makers, Steps steps, const std::atomic<bool>& cancel);
    ~Pipeline();
    void run(Http& http);  // Once. Throws what `store` throws, and Cancelled: the thing that is being made is still stored then, if there is one.
    void alone(const std::function<void()>& job);  // From `store`: while nothing is being made, for work that needs a lot of memory.

private:
    enum class At { Start, Fetched, Making, Ready };
    struct Thing {
        At at = At::Start;
        std::exception_ptr failed;
    };
    static void* startFetching(void* self);
    static void* startMaking(void* self);
    void fetchAll();
    void makeAll();
    bool canStore(size_t number);  // Throws Cancelled.
    const size_t makers;
    const Steps steps;
    const std::atomic<bool>& cancel;
    platform::Mutex mutex;
    std::vector<Thing> things;
    size_t nextFetch = 0, stored = 0, making = 0;
    bool held = false;
    std::atomic<bool> stop{false};
    std::vector<void*> threads;
};

}  // namespace orb

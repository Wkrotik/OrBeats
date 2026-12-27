#include "batch.h"

namespace orb {

using namespace look;

namespace {
struct Loading {  // How much of one thing is here. The next ones are loaded while the player still sees this one.
    std::atomic<size_t> done{0}, total{0};
};
}  // namespace

void runBatch(Kit& kit, Batch& shown, std::vector<std::string> titles, size_t makers, BatchSteps steps, std::function<void(const Batch&)> finished) {
    shown = {};
    shown.titles = std::move(titles);
    auto result = std::make_shared<Batch>(shown);
    auto finish = [result, finished = std::move(finished)] { finished(*result); };
    kit.worker.run(
        [&kit, &shown, result, makers, steps = std::move(steps), finish](Http& http) {
            Worker& worker = kit.worker;
            const size_t count = result->titles.size();
            std::vector<Loading> loading(count);
            std::atomic<size_t> front{0};
            const auto show = [&](size_t i) { worker.done = loading[i].done.load(), worker.total = loading[i].total.load(); };
            Pipeline::Steps line;
            line.fetch = [&](Http& own, size_t i) {
                for (int tries = 1;; ++tries) {
                    try {
                        return steps.fetch(own, i, [&](size_t done, size_t total) {
                            loading[i].done = done, loading[i].total = total;
                            if (front == i) show(i);
                        });
                    } catch (const NoConnection&) {
                        if (tries == 3) throw;
                        for (int n = 0; n < 20 && !*own.cancel; ++n) platform::sleepMs(100);
                        if (*own.cancel) throw Cancelled();
                    }
                }
            };
            line.make = steps.make;
            Pipeline* pipeline = nullptr;
            line.store = [&](Http& own, size_t i, std::exception_ptr failed) {
                std::string why;
                try {
                    if (failed) std::rethrow_exception(failed);
                    steps.store(own, i, *pipeline);
                    ++result->done;
                } catch (const NoConnection& e) {
                    throw EndBatch(e.what());
                } catch (const EndBatch&) {
                    throw;
                } catch (const Refuse& e) {
                    why = e.what();
                } catch (const std::bad_alloc&) {
                    why = "it needs more memory than the PS4 has";
                }
                if (!why.empty()) result->left.push_back(result->titles[i] + ": " + sentence(why)), platform::log("left out " + result->titles[i] + ": " + why);
                if (i + 1 == count) return;
                front = i + 1, show(i + 1);
                worker.post([&shown, at = i + 1] { shown.at = at; });
            };
            try {
                Pipeline all(count, makers, line, worker.cancel);
                pipeline = &all;
                all.run(http);
            } catch (const Cancelled&) {
                result->cancelled = true;
            } catch (const std::exception& e) {
                result->stopped = e.what();
            }
            worker.post(finish);
        },
        [result, finish](const std::string& error) { result->cancelled = error.empty(), result->stopped = error, finish(); }, true);
}

void Batch::draw(Kit& kit, Canvas& c) const {
    if (titles.empty()) return;
    const bool stopping = kit.worker.cancel;
    const size_t loaded = kit.worker.done, total = kit.worker.total;
    kit.spinner(c, MARGIN + 14, 1026, 13);
    int x = MARGIN + 46;
    x += c.text(kit.bold, 26, x, 1035, stopping ? "Stopping after this one" : format("Installing %zu of %zu", at + 1, titles.size()), INK) + 20;
    c.text(kit.medium, 26, x, 1035, titles[at], MUTED, 1240 - x);
    kit.progress(c, {1270, 1021, 360, 10}, (double(at) + (total ? 0.6 * double(loaded) / double(total) : 0)) / double(titles.size()));
    if (stopping) return;
    x = 1680 + kit.key(c, CIRCLE, 1680, 1026) + 12;
    x += c.text(kit.medium, 26, x, 1035, "Stop", MUTED);
    kit.spot({1670, 1000, x - 1660, 56}, CIRCLE);
}

std::string Batch::title(const char* word) const {
    if (cancelled || !stopped.empty()) return format("Stopped: %zu of %s installed", done, plural(titles.size(), word).c_str());
    return done ? plural(done, word) + " installed" : format("No %ss were installed", word);
}
std::vector<std::string> Batch::remarks(const char* where) const {
    std::vector<std::string> out;
    if (!stopped.empty()) out.push_back(sentence(stopped) + " You can install the rest later" + where + ".");
    if (!left.empty()) out.push_back("Not installed:");
    return out;
}

}  // namespace orb

// A small HTTPS client: certificate checks always on, one kept connection per host, only known hosts.
#pragma once
#include <atomic>
#include <functional>
#include <memory>
#include <optional>

#include "util.h"

namespace orb {

struct Cancelled : std::runtime_error {
    Cancelled() : std::runtime_error("Cancelled") {}
};

// The server can't be reached or asks for a pause, so the same request may work later.
struct NoConnection : Refuse {
    using Refuse::Refuse;
};

class Http {
public:
    Http();
    ~Http();
    // Follows redirects between allowed hosts. Throws Refuse with a readable reason.
    using Progress = std::function<void(size_t done, size_t total)>;  // total is 0 when unknown.
    Bytes get(const std::string& url, size_t limit, const Progress& progress = {});
    // A part of a file: "0-99", or "-100" for its end. Empty when the server only offers the whole file.
    struct Part {
        Bytes data;
        size_t from = 0, total = 0;  // Where it starts, and the size of the whole file.
    };
    std::optional<Part> part(const std::string& url, const std::string& range, size_t limit);
    const std::atomic<bool>* cancel = nullptr;

private:
    Bytes request(const std::string& url, size_t limit, const Progress& progress, const std::string& range, std::string& contentRange);
    struct Connection;
    struct Tls;
    std::unique_ptr<Tls> tls;
    std::unique_ptr<Connection> connection;
};

std::string urlEncode(const std::string& text);

}  // namespace orb

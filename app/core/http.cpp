#include "http.h"

#include "mbedtls/ctr_drbg.h"
#include "mbedtls/entropy.h"
#include "mbedtls/error.h"
#include "mbedtls/platform.h"
#include "mbedtls/ssl.h"
#include "platform.h"

namespace orb {

static int entropy(void*, unsigned char* out, size_t size, size_t* written) {
    if (!platform::randomBytes(out, size)) return MBEDTLS_ERR_ENTROPY_SOURCE_FAILED;
    *written = size;
    return 0;
}
static mbedtls_time_t now(mbedtls_time_t* out) {
    mbedtls_time_t t = platform::unixTime();
    if (out) *out = t;
    return t;
}

// mbedTLS without its threading layer fills these shared tables on the first call.
static const int CLOCK = [] {
    mbedtls_ssl_list_ciphersuites();
    mbedtls_ecp_grp_id_list();
    return mbedtls_platform_set_time(now);
}();
static platform::Mutex seedLock;  // First AES use also checks CPU support and caches it.

// Only the services this app needs, so no reply can send it anywhere else.
static bool allowed(const std::string& host) {
    return endsWith(host, ".beatsaver.com") || host == "api.github.com" || host == "github.com" || host == "release-assets.githubusercontent.com" ||
           host == "objects.githubusercontent.com" || host == "beatmods.com" || host == "raw.githubusercontent.com";
}

struct Http::Tls {
    mbedtls_entropy_context source;
    mbedtls_ctr_drbg_context random;
    mbedtls_x509_crt authorities;
    mbedtls_ssl_config config;
    Tls() {
        mbedtls_entropy_init(&source);
        mbedtls_ctr_drbg_init(&random);
        mbedtls_x509_crt_init(&authorities);
        mbedtls_ssl_config_init(&config);
        mbedtls_entropy_add_source(&source, entropy, nullptr, 32, MBEDTLS_ENTROPY_SOURCE_STRONG);
    }
    void prepare() {
        auto roots = platform::readFile(platform::resource("cacert.pem"), 2 << 20);
        if (!roots) throw Refuse("The app is damaged: its certificate list is missing.");
        *roots += '\0';
        {
            platform::Locked lock(seedLock);
            if (mbedtls_ctr_drbg_seed(&random, mbedtls_entropy_func, &source, nullptr, 0)) throw Refuse("Secure connections could not be started.");
        }
        if (mbedtls_x509_crt_parse(&authorities, reinterpret_cast<const unsigned char*>(roots->data()), roots->size()) < 0 || !authorities.version ||
            mbedtls_ssl_config_defaults(&config, MBEDTLS_SSL_IS_CLIENT, MBEDTLS_SSL_TRANSPORT_STREAM, MBEDTLS_SSL_PRESET_DEFAULT))
            throw Refuse("Secure connections could not be started.");
        mbedtls_ssl_conf_authmode(&config, MBEDTLS_SSL_VERIFY_REQUIRED);
        mbedtls_ssl_conf_ca_chain(&config, &authorities, nullptr);
        mbedtls_ssl_conf_rng(&config, mbedtls_ctr_drbg_random, &random);
    }
    ~Tls() {
        mbedtls_ssl_config_free(&config);
        mbedtls_x509_crt_free(&authorities);
        mbedtls_ctr_drbg_free(&random);
        mbedtls_entropy_free(&source);
    }
};

struct Http::Connection {
    std::string host;
    int socket = -1;
    mbedtls_ssl_context ssl;
    Bytes pending;  // Received but not used yet.

    Connection(Tls& tls, std::string name) : host(std::move(name)) {
        mbedtls_ssl_init(&ssl);
        try {
            socket = platform::connectTo(host, 443);
            if (socket < 0) throw NoConnection("Could not connect to " + host + ". Check the PS4's internet connection.");
            if (mbedtls_ssl_setup(&ssl, &tls.config) || mbedtls_ssl_set_hostname(&ssl, host.c_str())) throw Refuse("Secure connections could not be started.");
            mbedtls_ssl_set_bio(
                &ssl, this,
                [](void* self, const unsigned char* data, size_t size) {
                    int n = platform::sendTo(static_cast<Connection*>(self)->socket, data, size);
                    return n > 0 ? n : MBEDTLS_ERR_SSL_CONN_EOF;
                },
                [](void* self, unsigned char* data, size_t size) {
                    int n = platform::receiveFrom(static_cast<Connection*>(self)->socket, data, size);
                    return n > 0 ? n : n == 0 ? 0 : MBEDTLS_ERR_SSL_TIMEOUT;
                },
                nullptr);
            if (int error = mbedtls_ssl_handshake(&ssl)) {
                uint32_t flags = mbedtls_ssl_get_verify_result(&ssl);
                if (error == MBEDTLS_ERR_X509_CERT_VERIFY_FAILED && flags & (MBEDTLS_X509_BADCERT_EXPIRED | MBEDTLS_X509_BADCERT_FUTURE))
                    throw NoConnection("The connection to " + host + " could not be verified. Check the date and time in the PS4 settings.");
                platform::log(format("tls %s: -0x%04x flags 0x%x", host.c_str(), unsigned(-error), flags));
                throw NoConnection("The secure connection to " + host + " failed.");
            }
        } catch (...) {
            close();
            throw;
        }
    }
    void close() {
        mbedtls_ssl_free(&ssl);
        if (socket >= 0) platform::disconnect(socket);
        socket = -1;
    }
    ~Connection() { close(); }
    Connection(const Connection&) = delete;

    void send(const std::string& text) {
        for (size_t done = 0; done < text.size();) {
            int n = mbedtls_ssl_write(&ssl, reinterpret_cast<const unsigned char*>(text.data()) + done, text.size() - done);
            if (n == MBEDTLS_ERR_SSL_WANT_READ || n == MBEDTLS_ERR_SSL_WANT_WRITE) continue;
            if (n <= 0) throw NoConnection("The connection to " + host + " was lost.");
            done += size_t(n);
        }
    }
    bool more() {  // Returns false at the end of the connection.
        unsigned char buffer[16384];
        for (;;) {
            int n = mbedtls_ssl_read(&ssl, buffer, sizeof buffer);
            if (n == MBEDTLS_ERR_SSL_WANT_READ || n == MBEDTLS_ERR_SSL_WANT_WRITE) continue;
            if (n == 0 || n == MBEDTLS_ERR_SSL_PEER_CLOSE_NOTIFY || n == MBEDTLS_ERR_SSL_CONN_EOF) return false;
            if (n < 0) throw NoConnection("The connection to " + host + " was lost.");
            pending.append(reinterpret_cast<char*>(buffer), size_t(n));
            return true;
        }
    }
    std::string line() {
        size_t end;
        while ((end = pending.find("\r\n")) == pending.npos)
            if (pending.size() > 65536 || !more()) throw NoConnection(host + " sent an unreadable reply.");
        std::string out = pending.substr(0, end);
        pending.erase(0, end + 2);
        return out;
    }
};

Http::Http() = default;
Http::~Http() = default;

Bytes Http::get(const std::string& url, size_t limit, const Progress& progress) {
    std::string none;
    return request(url, limit, progress, "", none);
}

std::optional<Http::Part> Http::part(const std::string& url, const std::string& range, size_t limit) {
    std::string where;  // "bytes 100-199/5000"
    Part out;
    out.data = request(url, limit, {}, range, where);
    if (where.empty()) return std::nullopt;
    size_t to = 0;
    if (sscanf(where.c_str(), "bytes %zu-%zu/%zu", &out.from, &to, &out.total) != 3 || to < out.from || to >= out.total || out.data.size() != to - out.from + 1)
        throw Refuse("The server sent an unreadable reply.");
    return out;
}

Bytes Http::request(const std::string& first, size_t limit, const Progress& progress, const std::string& range, std::string& contentRange) {
    auto check = [&] {
        if (cancel && *cancel) throw Cancelled();
    };
#ifndef __PS4__
    // Offline host UI tests: a recorded body, with a Content-Range line for partial replies.
    if (getenv("ORBEATS_HTTP_FIXTURES")) {
        check();
        auto body = platform::readFile("/data/http/" + sha256(first + "\n" + range), limit + 128);
        if (!body) throw Refuse("No test reply for " + first);
        if (!range.empty()) {
            const auto end = body->find('\n');
            if (end == body->npos) throw Refuse("Missing test range");
            contentRange = body->substr(0, end);
            body->erase(0, end + 1);
        }
        if (body->size() > limit) throw Refuse("Test reply too large");
        if (progress) progress(body->size(), body->size());
        return std::move(*body);
    }
#endif
    std::string url = first;
    int pauses = 0;
    for (int hop = 0; hop < 6; ++hop) {
        check();
        if (!startsWith(url, "https://")) throw Refuse("An unsafe download address was refused.");
        size_t slash = url.find('/', 8);
        std::string host = url.substr(8, slash == url.npos ? url.npos : slash - 8), path = slash == url.npos ? "/" : url.substr(slash);
        if (!allowed(host) || path.find_first_of(" \r\n") != path.npos) throw Refuse("An unexpected download address was refused.");
        if (!tls) {
            auto made = std::make_unique<Tls>();
            made->prepare();
            tls = std::move(made);
        }
        std::string status;
        for (int attempt = 0; status.empty(); ++attempt) {
            bool reused = connection && connection->host == host;
            if (!reused) {
                connection.reset();
                connection = std::make_unique<Connection>(*tls, host);
            }
            try {
                connection->send("GET " + path + " HTTP/1.1\r\nHost: " + host + "\r\nUser-Agent: OrBeats-PS4/" APP_VERSION
                                 "\r\nAccept: */*\r\nConnection: keep-alive\r\n" + (range.empty() ? "" : "Range: bytes=" + range + "\r\n") + "\r\n");
                status = connection->line();
            } catch (const Refuse&) {
                connection.reset();
                if (!reused || attempt) throw;  // A kept connection may simply have expired.
            }
        }
        Connection& c = *connection;
        int code = status.size() > 11 && startsWith(status, "HTTP/1.") ? atoi(status.c_str() + 9) : 0;
        size_t length = std::string::npos;
        bool chunked = false, keep = true;
        std::string location;
        for (std::string line; !(line = c.line()).empty();) {
            size_t colon = line.find(':');
            if (colon == line.npos) continue;
            std::string key = lower(line.substr(0, colon)), value = trim(line.substr(colon + 1));
            if (key == "content-length") length = size_t(strtoull(value.c_str(), nullptr, 10));
            else if (key == "transfer-encoding") chunked = lower(value) == "chunked";
            else if (key == "connection") keep = lower(value) != "close";
            else if (key == "location") location = value;
            else if (key == "content-range") contentRange = value;
        }
        if (code == 204 || code == 304) length = 0;
        if (!range.empty() && code == 200) {  // The whole file. The caller decides what to do about that.
            connection.reset(), contentRange.clear();
            return {};
        }
        Bytes body;
        size_t total = chunked || length == std::string::npos ? 0 : length;
        if (total > limit) {
            connection.reset();
            throw Refuse("The download from " + host + " is larger than expected.");
        }
        body.reserve(total);
        auto take = [&](size_t size) {  // Moves `size` bytes from the connection to the body.
            if (size > limit - body.size()) throw Refuse("The download from " + host + " is larger than expected.");
            for (size_t left = size; left;) {
                check();
                if (c.pending.empty() && !c.more()) throw NoConnection("The download from " + host + " ended too early.");
                size_t n = std::min(left, c.pending.size());
                body.append(c.pending, 0, n);
                c.pending.erase(0, n);
                left -= n;
                if (progress && code == 200) progress(body.size(), total);
            }
        };
        try {
            if (chunked) {
                for (;;) {
                    size_t size = size_t(strtoull(c.line().c_str(), nullptr, 16));
                    if (!size) break;
                    take(size);
                    c.line();
                }
                while (!c.line().empty()) {
                }
            } else if (length != std::string::npos) {
                take(length);
            } else {
                keep = false;
                do {
                    check();
                    take(c.pending.size());
                } while (c.more());
            }
        } catch (...) {
            connection.reset();
            throw;
        }
        if (!keep) connection.reset();
        if (code == (range.empty() ? 200 : 206)) return body;
        if (code >= 301 && code <= 308 && code != 304 && !location.empty()) {
            url = location[0] == '/' ? "https://" + host + location : location;
            continue;
        }
        if ((code == 403 || code == 429) && pauses < 2) {  // Too many requests. That is usually over after a moment.
            ++pauses, --hop;
            for (int i = 0; i < 15 * pauses; ++i) check(), platform::sleepMs(100);
            continue;
        }
        if (code == 404) throw Refuse(host + " does not have this file any more.");
        if (code == 403 || code == 429) throw NoConnection(host + " is limiting requests. Try again in a few minutes.");
        throw NoConnection(format("%s answered with error %d. Try again later.", host.c_str(), code));
    }
    throw Refuse("The download was redirected too many times.");
}

std::string urlEncode(const std::string& text) {
    std::string out;
    for (unsigned char c : text) {
        if (isalnum(c) || strchr("-_.~", c)) out += char(c);
        else out += format("%%%02X", c);
    }
    return out;
}

}  // namespace orb

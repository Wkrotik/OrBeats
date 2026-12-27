#include "pictures.h"

#include <algorithm>

#include "home.h"
#include "platform.h"

namespace orb {

using namespace platform;

std::optional<Bytes> firstGifPicture(std::string_view in) {
    auto byte = [&](size_t at) { return size_t(uint8_t(in[at])); };
    auto colors = [&](size_t flags) { return flags & 0x80 ? size_t(3) << ((flags & 7) + 1) : 0; };
    if (in.size() < 13) return std::nullopt;
    if (!startsWith(in, "GIF8")) throw Refuse("the cover image is damaged");
    size_t at = 13 + colors(byte(10));
    auto blocks = [&] {  // Skips a chain of data blocks. False when it goes on after the end.
        while (at < in.size() && byte(at)) at += byte(at) + 1;
        return at++ < in.size();
    };
    while (at < in.size()) {
        const size_t kind = byte(at++);
        if (kind == 0x21) {
            ++at;
            if (!blocks()) return std::nullopt;
        } else if (kind == 0x2C) {
            if (at + 9 > in.size()) return std::nullopt;
            at += 10 + colors(byte(at + 8));  // With the size of its codes.
            if (!blocks()) return std::nullopt;
            return Bytes(in.substr(0, at)) + ";";
        } else {
            throw Refuse("the cover image is damaged");
        }
    }
    return std::nullopt;
}

Bytes fetchPicture(Http& http, const std::string& address) {
    constexpr size_t LIMIT = 12 << 20;
    size_t step = 256 << 10;
    auto first = http.part(address, format("0-%zu", step - 1), LIMIT);
    if (!first) return http.get(address, LIMIT);
    Bytes data = std::move(first->data);
    const size_t total = first->total;
    const bool gif = startsWith(data, "GIF8");
    while (data.size() < total) {
        if (gif)
            if (auto picture = firstGifPicture(data)) return *picture;
        if (data.size() >= LIMIT || (!gif && total > LIMIT)) throw Refuse("the cover image is too large");
        step = gif ? step * 3 : total - data.size();
        const size_t from = data.size(), to = std::min({from + step, total, LIMIT});
        auto next = http.part(address, format("%zu-%zu", from, to - 1), LIMIT);
        if (!next || next->from != from || next->data.empty() || next->total != total) throw Refuse("the cover image changed while it was loading");
        data += next->data;
    }
    return data;
}

// ---- Kept pictures -----------------------------------------------------------------------------

// Two folders: new pictures and those that are used go into the first. When that is full it takes the place of the second, whose pictures nobody has
// asked for in a while.
static const std::string NEW = HOME + "/cache/new", OLD = HOME + "/cache/old";
static constexpr size_t MOST = 160;  // In each folder: 100 MB altogether at the very most.
static constexpr char MARK[] = "ORBPIC1\n";

static std::string nameOf(const std::string& address, int size) { return "/" + sha256(address).substr(0, 32) + format("-%d", size); }
static Mutex& guard() {
    static Mutex mutex;
    return mutex;
}

static void store(const std::string& name, const Bytes& file) {  // The caller holds the guard.
    static size_t count = listFolder(NEW).size();
    if (count >= MOST) {
        removeTree(OLD);
        renameFile(NEW, OLD);
        count = 0;
    }
    if (!makeFolder(HOME) || !makeFolder(HOME + "/cache") || !makeFolder(NEW)) return;
    writeFile(NEW + name, file);
    ++count;
}

std::optional<Image> keptPicture(const std::string& address, int size) {
    const std::string name = nameOf(address, size);
    const size_t bytes = sizeof MARK - 1 + size_t(size) * size_t(size) * 3;
    try {
        Locked lock(guard());
        auto file = readFile(NEW + name, bytes);
        const bool old = !file;
        if (old) file = readFile(OLD + name, bytes);
        if (!file || file->size() != bytes || !startsWith(*file, MARK)) return std::nullopt;  // Also one that was cut off.
        if (old) store(name, *file);
        const auto* pixels = reinterpret_cast<const uint8_t*>(file->data()) + sizeof MARK - 1;
        Image out;
        out.width = out.height = size;
        out.rgb.assign(pixels, pixels + bytes - (sizeof MARK - 1));
        return out;
    } catch (const Refuse& e) {
        log("a kept picture was not used: " + std::string(e.what()));
        return std::nullopt;
    }
}

void keepPicture(const std::string& address, int size, const Image& image) {
    if (image.width != size || image.height != size) return;
    try {
        Locked lock(guard());
        store(nameOf(address, size), MARK + Bytes(reinterpret_cast<const char*>(image.rgb.data()), image.rgb.size()));
    } catch (const Refuse& e) {  // A full disk is no reason to show nothing.
        log("a picture was not kept: " + std::string(e.what()));
    }
}

}  // namespace orb

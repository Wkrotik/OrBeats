#include "util.h"

#include <cstdarg>
#include <cstring>

#include "mbedtls/sha256.h"
#include "miniz.h"

namespace orb {

static std::string hex(const uint8_t* data, size_t size) {
    std::string out;
    for (size_t i = 0; i < size; ++i) out += {"0123456789abcdef"[data[i] >> 4], "0123456789abcdef"[data[i] & 15]};
    return out;
}

std::string sha256(std::string_view data) {
    uint8_t digest[32];
    mbedtls_sha256(reinterpret_cast<const uint8_t*>(data.data()), data.size(), digest, 0);
    return hex(digest, 32);
}

// BeatSaver identifies map versions by SHA-1. This is not used for security.
Sha1::Sha1() : state{0x67452301, 0xEFCDAB89, 0x98BADCFE, 0x10325476, 0xC3D2E1F0} {}
void Sha1::block(const uint8_t* data) {
    uint32_t w[80];
    for (int i = 0; i < 16; ++i) w[i] = swapEnd(readLe<uint32_t>({reinterpret_cast<const char*>(data), 64}, size_t(i) * 4));
    auto roll = [](uint32_t x, int n) { return x << n | x >> (32 - n); };
    for (int i = 16; i < 80; ++i) w[i] = roll(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
    uint32_t a = state[0], b = state[1], c = state[2], d = state[3], e = state[4];
    for (int i = 0; i < 80; ++i) {
        uint32_t f = i < 20 ? ((b & c) | (~b & d)) + 0x5A827999
                   : i < 40 ? (b ^ c ^ d) + 0x6ED9EBA1
                   : i < 60 ? ((b & c) | (b & d) | (c & d)) + 0x8F1BBCDC
                            : (b ^ c ^ d) + 0xCA62C1D6;
        uint32_t next = roll(a, 5) + f + e + w[i];
        e = d, d = c, c = roll(b, 30), b = a, a = next;
    }
    state[0] += a, state[1] += b, state[2] += c, state[3] += d, state[4] += e;
}
void Sha1::add(std::string_view data) {
    length += data.size();
    if (!rest.empty()) {
        size_t take = std::min(data.size(), 64 - rest.size());
        rest.append(data.substr(0, take));
        data.remove_prefix(take);
        if (rest.size() < 64) return;
        block(reinterpret_cast<const uint8_t*>(rest.data()));
        rest.clear();
    }
    for (; data.size() >= 64; data.remove_prefix(64)) block(reinterpret_cast<const uint8_t*>(data.data()));
    rest.assign(data);
}
std::string Sha1::hex() {
    uint64_t bits = length * 8;
    std::string tail(1, char(0x80));
    tail.append((119 - length % 64) % 64, '\0');
    for (int i = 7; i >= 0; --i) tail += char(bits >> (i * 8));
    add(tail);
    uint8_t digest[20];
    for (int i = 0; i < 20; ++i) digest[i] = uint8_t(state[i / 4] >> (24 - i % 4 * 8));
    return orb::hex(digest, 20);
}
std::string sha1(std::string_view data) {
    Sha1 hash;
    hash.add(data);
    return hash.hex();
}

uint64_t fnv1a(std::string_view data) {
    uint64_t hash = 0xCBF29CE484222325ull;
    for (char c : data) hash = (hash ^ (unsigned char)c) * 0x100000001B3ull;
    return hash;
}

Bytes gzip(std::string_view data) {
    size_t size = 0;
    // Compressing cannot fail for valid input except when memory runs out.
    void* packed = tdefl_compress_mem_to_heap(data.data(), data.size(), &size,
                                              int(tdefl_create_comp_flags_from_zip_params(6, -15, MZ_DEFAULT_STRATEGY)));
    if (!packed) throw std::bad_alloc();
    Bytes out("\x1f\x8b\x08\0\0\0\0\0\0\xff", 10);
    out.append(static_cast<char*>(packed), size);
    mz_free(packed);
    putLe(out, uint32_t(mz_crc32(MZ_CRC32_INIT, reinterpret_cast<const uint8_t*>(data.data()), data.size())));
    putLe(out, uint32_t(data.size()));
    return out;
}

Bytes gunzip(std::string_view data, size_t limit) {
    if (data.size() < 18 || memcmp(data.data(), "\x1f\x8b\x08", 3)) throw Refuse("the compressed data is damaged");
    int flags = data[3];
    size_t at = 10;
    if (flags & 4) at += 2 + readLe<uint16_t>(data, at);
    for (int text = 8; text <= 16; text *= 2)
        if (flags & text) {
            at = data.find('\0', at);
            if (at == data.npos) throw Refuse("the compressed data is damaged");
            ++at;
        }
    if (flags & 2) at += 2;
    size_t size = readLe<uint32_t>(data, data.size() - 4);
    if (at + 8 > data.size() || size > limit) throw Refuse("the compressed data is damaged");
    Bytes out(size, '\0');
    if (tinfl_decompress_mem_to_mem(out.data(), size, data.data() + at, data.size() - at - 8, 0) != size ||
        mz_crc32(MZ_CRC32_INIT, reinterpret_cast<const uint8_t*>(out.data()), size) != readLe<uint32_t>(data, data.size() - 8))
        throw Refuse("the compressed data is damaged");
    return out;
}

Files unzip(std::string_view archive) {
    struct Reader {
        mz_zip_archive zip{};
        ~Reader() { mz_zip_reader_end(&zip); }
    } reader;
    if (archive.size() > 100'000'000) throw Refuse("the map download is larger than 100 MB");
    if (!mz_zip_reader_init_mem(&reader.zip, archive.data(), archive.size(), 0)) throw Refuse("the map download is not a valid zip file");
    mz_uint count = mz_zip_reader_get_num_files(&reader.zip);
    if (count > 1000) throw Refuse("the map contains too many files");
    Files out;
    uint64_t total = 0;
    for (mz_uint i = 0; i < count; ++i) {
        mz_zip_archive_file_stat stat;
        if (!mz_zip_reader_file_stat(&reader.zip, i, &stat)) throw Refuse("the map download is damaged");
        if (stat.m_is_directory) continue;
        std::string name = stat.m_filename;
        if (name.empty() || name[0] == '/' || name.find('\\') != name.npos || name.find(':') != name.npos ||
            startsWith(name, "../") || name.find("/../") != name.npos)
            throw Refuse("the map contains an unsafe file name");
        total += stat.m_uncomp_size;
        if (total > 300'000'000) throw Refuse("the unpacked map is larger than 300 MB");
        Bytes data(size_t(stat.m_uncomp_size), '\0');
        if (!mz_zip_reader_extract_to_mem(&reader.zip, i, data.data(), data.size(), 0)) throw Refuse("the map download is damaged: " + name);
        if (!out.emplace(name, std::move(data)).second) throw Refuse("the map lists the same file twice: " + name);
    }
    return out;
}

const Bytes* findFile(const Files& files, const std::string& name) {
    auto exact = files.find(name);
    if (exact != files.end()) return &exact->second;
    const Bytes* match = nullptr;
    for (auto& [other, data] : files)
        if (lower(other) == lower(name)) {
            if (match) return nullptr;
            match = &data;
        }
    return match;
}

std::string lower(std::string text) {
    for (char& c : text)
        if (c >= 'A' && c <= 'Z') c = char(c + 32);
    return text;
}
std::string trim(const std::string& text) {
    size_t from = text.find_first_not_of(" \t\r\n"), to = text.find_last_not_of(" \t\r\n");
    return from == text.npos ? "" : text.substr(from, to - from + 1);
}
bool startsWith(std::string_view text, std::string_view with) { return text.substr(0, with.size()) == with; }
bool endsWith(std::string_view text, std::string_view with) {
    return text.size() >= with.size() && text.substr(text.size() - with.size()) == with;
}
std::string withoutTags(const std::string& text) {
    std::string out;
    for (size_t at = 0; at < text.size(); ++at) {
        const size_t end = text[at] == '<' && at + 1 < text.size() && (isalpha(uint8_t(text[at + 1])) || strchr("/#", text[at + 1])) ? text.find('>', at) : text.npos;
        if (end != text.npos && end - at < 60) at = end;
        else out += text[at];
    }
    return out;
}
std::string join(const std::vector<std::string>& parts, const char* between) {
    std::string out;
    for (size_t i = 0; i < parts.size(); ++i) out += (i ? between : "") + parts[i];
    return out;
}
size_t codepoints(std::string_view text) {
    size_t n = 0;
    for (char c : text) n += (c & 0xC0) != 0x80;
    return n;
}
std::string toBase64(std::string_view data) {
    static const char DIGITS[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve((data.size() + 2) / 3 * 4);
    for (size_t i = 0; i < data.size(); i += 3) {
        const size_t left = std::min<size_t>(3, data.size() - i);
        uint32_t bits = 0;
        for (size_t k = 0; k < 3; ++k) bits = bits << 8 | (k < left ? uint8_t(data[i + k]) : 0);
        for (size_t k = 0; k < 4; ++k) out += k <= left ? DIGITS[bits >> (18 - 6 * k) & 63] : '=';
    }
    return out;
}
std::string clip(const std::string& text, size_t characters) {
    size_t at = 0;
    for (size_t n = 0; at < text.size(); ++at)
        if ((text[at] & 0xC0) != 0x80 && n++ == characters) break;
    return text.substr(0, at);
}
std::string format(const char* pattern, ...) {
    va_list args, again;
    va_start(args, pattern);
    va_copy(again, args);
    int size = vsnprintf(nullptr, 0, pattern, args);
    va_end(args);
    std::string out(size_t(std::max(size, 0)), '\0');
    vsnprintf(out.data(), out.size() + 1, pattern, again);
    va_end(again);
    return out;
}

}  // namespace orb

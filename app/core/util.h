// Hashes, little-endian buffers, compression and text helpers.
#pragma once
#include <map>

#include "json.h"

namespace orb {

std::string sha256(std::string_view data);  // Lower-case hexadecimal.
std::string sha1(std::string_view data);
uint64_t fnv1a(std::string_view data);

struct Sha1 {  // For a hash over several files.
    Sha1();
    void add(std::string_view data);
    std::string hex();

private:
    uint32_t state[5];
    uint64_t length = 0;
    std::string rest;
    void block(const uint8_t* data);
};

template <class T>
T readLe(std::string_view data, size_t at) {  // All targets are little endian.
    if (at > data.size() || data.size() - at < sizeof(T)) throw Refuse("the file ends too early");
    T out;
    __builtin_memcpy(&out, data.data() + at, sizeof out);
    return out;
}
template <class T>
void putLe(Bytes& out, T value) {
    out.append(reinterpret_cast<const char*>(&value), sizeof value);
}
template <class T>
T swapEnd(T value) {
    if constexpr (sizeof(T) == 2) return T(__builtin_bswap16(uint16_t(value)));
    else if constexpr (sizeof(T) == 4) return T(__builtin_bswap32(uint32_t(value)));
    else return T(__builtin_bswap64(uint64_t(value)));
}

Bytes gzip(std::string_view data);
Bytes gunzip(std::string_view data, size_t limit);  // Also used for "Content-Encoding: gzip" replies.

// Unpacked map: safe relative names only.
using Files = std::map<std::string, Bytes>;
Files unzip(std::string_view archive);
const Bytes* findFile(const Files& files, const std::string& name);  // Exact name, else a unique match ignoring case.

std::string toBase64(std::string_view data);
std::string lower(std::string text);  // ASCII only.
std::string trim(const std::string& text);
bool startsWith(std::string_view text, std::string_view with);
bool endsWith(std::string_view text, std::string_view with);
std::string withoutTags(const std::string& text);  // "<color=#fff>Name</color>" is "Name".
std::string join(const std::vector<std::string>& parts, const char* between);
size_t codepoints(std::string_view text);
std::string clip(const std::string& text, size_t characters);  // Never splits a character.
std::string format(const char* pattern, ...) __attribute__((format(printf, 1, 2)));

template <class T, class U>
bool contains(const T& list, const U& item) {
    for (const auto& x : list)
        if (x == item) return true;
    return false;
}

}  // namespace orb

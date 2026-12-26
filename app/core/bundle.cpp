#include "bundle.h"

#include <algorithm>

#include "rules.h"

namespace orb {

namespace {

[[noreturn]] void damaged(const char* what) { throw Refuse(std::string("the song template cannot be used: ") + what); }

struct Reader {
    std::string_view data;
    size_t at = 0;
    template <class T>
    T le() {
        T v = readLe<T>(data, at);
        at += sizeof v;
        return v;
    }
    template <class T>
    T be() { return swapEnd(le<T>()); }
    std::string_view take(size_t n) {
        if (at > data.size() || data.size() - at < n) damaged("it ends too early");
        at += n;
        return data.substr(at - n, n);
    }
    std::string zero() {
        size_t end = data.find('\0', at);
        if (end == data.npos) damaged("it ends too early");
        std::string out(data.substr(at, end - at));
        at = end + 1;
        return out;
    }
    void align(size_t n) { at = (at + n - 1) / n * n; }
    std::string text() {
        std::string out(take(le<uint32_t>()));
        align(4);
        return out;
    }
    uint32_t count(size_t limit = 100000) {
        uint32_t n = le<uint32_t>();
        if (n > limit) damaged("unexpected list size");
        return n;
    }
};

struct Writer {
    Bytes data;
    template <class T>
    void le(T v) { putLe(data, v); }
    template <class T>
    void be(T v) { putLe(data, swapEnd(v)); }
    void align(size_t n) { data.append((n - data.size() % n) % n, '\0'); }
    void text(std::string_view s) {
        le(uint32_t(s.size()));
        data += s;
        align(4);
    }
    void zero(std::string_view s) { (data += s) += '\0'; }
    void flag(bool b) { data += char(b); }
};

// ---- Container ---------------------------------------------------------------------------------

struct Entry {
    std::string name;
    uint32_t flags;
    Bytes data;
};

Bytes unpack(std::string_view data, size_t size, int method) {
    if (method == 0 && data.size() == size) return Bytes(data);
    if (method == 1) return unpackLzma(data, size);
    if (method == 2 || method == 3) return unpackLz4(data, size);
    damaged("unknown compression");
}

std::vector<Entry> readContainer(const Bytes& file) {
    Reader r{file};
    if (r.zero() != "UnityFS" || r.be<uint32_t>() != 8) damaged("it is not a Unity bundle");
    r.zero();
    if (r.zero() != "2022.3.33f1") damaged("it comes from another game version");
    if (r.be<uint64_t>() != file.size()) damaged("its size is wrong");
    uint32_t packed = r.be<uint32_t>(), size = r.be<uint32_t>(), flags = r.be<uint32_t>();
    if (size > 1 << 20 || flags & 0x80) damaged("unexpected layout");
    r.align(16);
    Bytes info = unpack(r.take(packed), size, flags & 63);
    if (flags & 0x200) r.align(16);
    Reader i{info, 16};
    Bytes content;
    for (uint32_t n = i.be<uint32_t>(); n--;) {
        uint32_t full = i.be<uint32_t>(), stored = i.be<uint32_t>();
        int method = i.be<uint16_t>() & 63;
        if (full > 300'000'000 || content.size() + full > 300'000'000) damaged("it is too large");
        content += unpack(r.take(stored), full, method);
    }
    std::vector<Entry> out;
    for (uint32_t n = i.be<uint32_t>(); n--;) {
        uint64_t offset = i.be<uint64_t>(), length = i.be<uint64_t>();
        uint32_t entryFlags = i.be<uint32_t>();
        std::string name = i.zero();
        if (offset > content.size() || length > content.size() - offset) damaged("an entry is out of range");
        out.push_back({name, entryFlags, content.substr(size_t(offset), size_t(length))});
    }
    return out;
}

Bytes writeContainer(const std::vector<Entry>& entries) {
    Writer info;
    size_t total = 0;
    for (const Entry& e : entries) total += e.data.size();
    info.data.assign(16, '\0');
    info.be(uint32_t(1)), info.be(uint32_t(total)), info.be(uint32_t(total)), info.be(uint16_t(64));
    info.be(uint32_t(entries.size()));
    uint64_t offset = 0;
    for (const Entry& e : entries) {
        info.be(offset), info.be(uint64_t(e.data.size())), info.be(e.flags), info.zero(e.name);
        offset += e.data.size();
    }
    Writer out;
    out.zero("UnityFS"), out.be(uint32_t(8)), out.zero("5.x.x"), out.zero("2022.3.33f1");
    size_t header = (out.data.size() + 20 + 15) / 16 * 16;
    out.be(uint64_t(header + info.data.size() + total));
    out.be(uint32_t(info.data.size())), out.be(uint32_t(info.data.size())), out.be(uint32_t(64));
    out.align(16);
    out.data.reserve(header + info.data.size() + total);
    out.data += info.data;
    for (const Entry& e : entries) out.data += e.data;
    return std::move(out.data);
}

// ---- Serialized file ---------------------------------------------------------------------------

struct Asset {
    int type;
    Bytes data;
};
struct Serialized {
    Bytes types;                 // Version, platform and type descriptions, copied unchanged.
    std::vector<int> classes;    // Class of each type.
    std::map<int64_t, Asset> objects;
    Bytes tail;                  // Script references and the empty lists after them.
};

Serialized readSerialized(const Bytes& file) {
    Reader r{file, 8};
    if (r.be<uint32_t>() != 22 || r.be<uint32_t>() != 0 || r.take(4)[0]) damaged("unexpected serialized version");
    r.be<uint32_t>();
    if (r.be<uint64_t>() != file.size()) damaged("its size is wrong");
    uint64_t dataAt = r.be<uint64_t>();
    r.be<uint64_t>();
    Serialized out;
    size_t from = r.at;
    r.zero(), r.le<uint32_t>();
    if (r.take(1)[0] != 1) damaged("it has no type descriptions");
    for (uint32_t n = r.count(100); n--;) {
        int kind = r.le<int32_t>();
        out.classes.push_back(kind);
        r.take(kind == 114 ? 3 + 32 : 3 + 16);
        uint32_t nodes = r.count(), strings = r.count(1 << 20);
        r.take(size_t(nodes) * 32 + strings);
        r.take(size_t(r.count()) * 4);
    }
    out.types = file.substr(from, r.at - from);
    for (uint32_t n = r.count(); n--;) {
        r.align(4);
        int64_t id = r.le<int64_t>();
        uint64_t start = r.le<uint64_t>();
        uint32_t size = r.le<uint32_t>(), type = r.le<uint32_t>();
        if (type >= out.classes.size() || start > file.size() || dataAt + start > file.size() || file.size() - dataAt - start < size)
            damaged("an object is out of range");
        out.objects[id] = {int(type), file.substr(size_t(dataAt + start), size)};
    }
    from = r.at;
    for (uint32_t n = r.count(1000); n--;) {
        r.le<uint32_t>();
        r.align(4);
        r.le<uint64_t>();
    }
    if (r.count() != 0) damaged("it depends on other files");
    if (r.count() != 0) damaged("it has reference types");
    r.zero();
    out.tail = file.substr(from, r.at - from);
    return out;
}

Bytes writeSerialized(const Serialized& s) {
    Writer meta, data;
    meta.data = s.types;
    meta.le(uint32_t(s.objects.size()));
    for (auto& [id, asset] : s.objects) {
        meta.align(4), data.align(8);  // No padding after the last object, like Unity.
        meta.le(id), meta.le(uint64_t(data.data.size())), meta.le(uint32_t(asset.data.size())), meta.le(int32_t(asset.type));
        data.data += asset.data;
    }
    meta.data += s.tail;
    size_t dataAt = (48 + meta.data.size() + 15) / 16 * 16;
    Writer out;
    out.be(uint64_t(0)), out.be(uint32_t(22)), out.be(uint32_t(0)), out.le(uint32_t(0));
    out.be(uint32_t(meta.data.size())), out.be(uint64_t(dataAt + data.data.size())), out.be(uint64_t(dataAt)), out.be(uint64_t(0));
    out.data += meta.data;
    out.align(16);
    return out.data + data.data;
}

// ---- The game's object types -------------------------------------------------------------------

struct Pointer {
    int32_t file = 0;
    int64_t id = 0;
};
Pointer readPointer(Reader& r) {
    Pointer p;
    p.file = r.le<int32_t>(), p.id = r.le<int64_t>();
    return p;
}
void writePointer(Writer& w, Pointer p) { w.le(p.file), w.le(p.id); }

void finished(const Reader& r) {
    if (r.at != r.data.size()) damaged("an object has an unexpected layout");
}

struct LevelEntry {
    int32_t difficulty;
    Pointer chart, light;
};
struct LevelData {
    Pointer gameObject, script, clip, audioData;
    uint32_t enabled;
    std::string name;
    int32_t version;
    std::vector<std::pair<std::string, std::vector<LevelEntry>>> sets;

    explicit LevelData(const Bytes& data) {
        Reader r{data};
        gameObject = readPointer(r), enabled = r.le<uint32_t>(), script = readPointer(r), name = r.text(), version = r.le<int32_t>();
        clip = readPointer(r), audioData = readPointer(r);
        for (uint32_t n = r.count(20); n--;) {
            auto& [mode, entries] = sets.emplace_back();
            mode = r.text();
            for (uint32_t m = r.count(20); m--;) {
                LevelEntry& e = entries.emplace_back();
                e.difficulty = r.le<int32_t>(), e.chart = readPointer(r), e.light = readPointer(r);
            }
        }
        finished(r);
    }
    Bytes write() const {
        Writer w;
        writePointer(w, gameObject), w.le(enabled), writePointer(w, script), w.text(name), w.le(version);
        writePointer(w, clip), writePointer(w, audioData);
        w.le(uint32_t(sets.size()));
        for (auto& [mode, entries] : sets) {
            w.text(mode), w.le(uint32_t(entries.size()));
            for (const LevelEntry& e : entries) w.le(e.difficulty), writePointer(w, e.chart), writePointer(w, e.light);
        }
        return std::move(w.data);
    }
};

struct Clip {
    std::string name, source;
    int32_t loadType, channels, frequency, bits, subsound, format;
    float length;
    bool tracker, ambisonic, preload, background, legacy3d;
    uint64_t offset, size;

    explicit Clip(const Bytes& data) {
        Reader r{data};
        name = r.text(), loadType = r.le<int32_t>(), channels = r.le<int32_t>(), frequency = r.le<int32_t>(), bits = r.le<int32_t>();
        length = r.le<float>(), tracker = r.take(1)[0], ambisonic = r.take(1)[0];
        r.align(4);
        subsound = r.le<int32_t>(), preload = r.take(1)[0], background = r.take(1)[0], legacy3d = r.take(1)[0];
        r.align(4);
        source = r.text(), offset = r.le<uint64_t>(), size = r.le<uint64_t>(), format = r.le<int32_t>();
        finished(r);
    }
    Bytes write() const {
        Writer w;
        w.text(name), w.le(loadType), w.le(channels), w.le(frequency), w.le(bits), w.le(length), w.flag(tracker), w.flag(ambisonic), w.align(4);
        w.le(subsound), w.flag(preload), w.flag(background), w.flag(legacy3d), w.align(4);
        w.text(source), w.le(offset), w.le(size), w.le(format);
        return std::move(w.data);
    }
};

struct Container {
    std::string name, bundleName, assetName;
    std::vector<Pointer> preload;
    int32_t preloadIndex, preloadSize;
    Pointer asset;
    Bytes main, rest;  // Fields that never change.
    uint32_t compatibility;

    explicit Container(const Bytes& data) {
        Reader r{data};
        name = r.text();
        for (uint32_t n = r.count(); n--;) preload.push_back(readPointer(r));
        if (r.count() != 1) damaged("it holds more than one song");
        assetName = r.text(), preloadIndex = r.le<int32_t>(), preloadSize = r.le<int32_t>(), asset = readPointer(r);
        main = r.take(20), compatibility = r.le<uint32_t>(), bundleName = r.text();
        size_t from = r.at;
        if (r.count() != 0) damaged("it depends on other files");
        rest = data.substr(from);
        r.take(4 + 4 + 4);
        if (r.count() != 0) damaged("it contains scenes");
        finished(r);
        if (preloadIndex != 0 || size_t(preloadSize) != preload.size()) damaged("unexpected preload list");
    }
    Bytes write() const {
        Writer w;
        w.text(name), w.le(uint32_t(preload.size()));
        for (Pointer p : preload) writePointer(w, p);
        w.le(uint32_t(1)), w.text(assetName), w.le(int32_t(0)), w.le(uint32_t(preload.size())), writePointer(w, asset);
        w.data += main;
        w.le(compatibility), w.text(bundleName);
        return w.data + rest;
    }
};

Bytes textAsset(const std::string& name, std::string_view content) {
    Writer w;
    w.text(name), w.text(content);
    return std::move(w.data);
}

struct Template {
    std::vector<Entry> entries;
    size_t cab = 0, resource = 0;
    Serialized file;
    int64_t level = 0, clip = 0, container = 0;
};
Template openTemplate(const Bytes& bundle) {
    Template t;
    t.entries = readContainer(bundle);
    if (t.entries.size() != 2) damaged("unexpected contents");
    t.resource = endsWith(t.entries[0].name, ".resource") ? 0 : 1;
    t.cab = 1 - t.resource;
    if (!endsWith(t.entries[t.resource].name, ".resource")) damaged("it has no music");
    t.file = readSerialized(t.entries[t.cab].data);
    int found = 0;
    for (auto& [id, asset] : t.file.objects)
        switch (t.file.classes[size_t(asset.type)]) {
            case 114: t.level = id, found += 1; break;
            case 83: t.clip = id, found += 100; break;
            case 142: t.container = id, found += 10000; break;
        }
    if (found != 10101) damaged("unexpected objects");
    return t;
}

}  // namespace

Bytes buildBundle(const Bytes& bundle, const BundleSong& song) {
    Template t = openTemplate(bundle);
    auto& objects = t.file.objects;
    LevelData level(objects[t.level].data);
    Clip clip(objects[t.clip].data);
    Container container(objects[t.container].data);
    if (container.asset.id != t.level) damaged("the level data is not linked");
    std::string cab = "CAB-" + sha256(song.id + song.cabSeed).substr(0, 32);

    clip.name = song.id, clip.channels = 2, clip.frequency = song.rate, clip.bits = 16;
    clip.length = float(double(song.frames) / song.rate), clip.format = song.vorbis ? 1 : 0;
    clip.loadType = 0, clip.preload = true, clip.background = false;
    clip.source = "archive:/" + cab + "/" + cab + ".resource", clip.offset = 0, clip.size = song.fsb->size();
    objects[t.clip].data = clip.write();

    auto text = [&](int64_t id, const std::string& name, const Value& content) {
        auto asset = objects.find(id);
        if (asset == objects.end() || t.file.classes[size_t(asset->second.type)] != 49) damaged("a chart is missing");
        asset->second.data = textAsset(name, gzip(writeJson(content)));
    };
    text(level.audioData.id, song.id + ".audio.gz", song.audioData);

    std::vector<LevelEntry> old;
    for (auto& [mode, entries] : level.sets)
        if (mode == "Standard") old = entries;
    if (old.empty()) damaged("it has no Standard charts");
    int textType = -1;
    for (size_t i = 0; i < t.file.classes.size(); ++i)
        if (t.file.classes[i] == 49) textType = int(i);
    int64_t next = objects.rbegin()->first;
    level.name = song.id + "BeatmapLevelData";
    level.sets.clear();
    for (const BundleLevel& l : song.levels) {
        std::string label = song.id + (l.mode ? std::string(MODES[l.mode]) + "-" : "") + DIFFS[l.difficulty];
        LevelEntry entry{l.difficulty, {0, ++next}, {0, next + 1}};
        ++next;
        objects[entry.chart.id].type = objects[entry.light.id].type = textType;
        text(entry.chart.id, label + ".beatmap.gz", l.chart);
        text(entry.light.id, label + ".lightshow.gz", l.light);
        container.preload.push_back(entry.chart), container.preload.push_back(entry.light);
        if (level.sets.empty() || level.sets.back().first != MODES[l.mode]) level.sets.push_back({MODES[l.mode], {}});
        level.sets.back().second.push_back(entry);
    }
    // Do not ship the template's own charts.
    const Value nothing(Object{{"version", "3.3.0"}, {"colorNotes", Array{}}});
    for (const LevelEntry& e : old)
        if (e.difficulty >= 0 && e.difficulty < 5) text(e.chart.id, song.id + DIFFS[e.difficulty] + ".unused.gz", nothing);
    objects[t.level].data = level.write();

    container.name = container.bundleName = song.id;
    container.assetName = "assets/bsd_additive/" + lower(level.name + ".asset");
    objects[t.container].data = container.write();

    std::vector<Entry> out(2);
    out[0] = {cab, t.entries[t.cab].flags, writeSerialized(t.file)};
    out[1] = {cab + ".resource", 0, *song.fsb};
    return writeContainer(out);
}

Bytes slimTemplate(const Bytes& stock) {
    Template t = openTemplate(stock);
    LevelData level(t.file.objects[t.level].data);
    Clip clip(t.file.objects[t.clip].data);
    Container container(t.file.objects[t.container].data);
    // Writing everything again proves that this layout is understood completely. Only the order of the
    // objects' data may differ: Unity puts one of them first, and the game accepts either order.
    Bytes copy = writeSerialized(t.file);
    Serialized again = readSerialized(copy);
    bool same = (copy.size() + 7) / 8 == (t.entries[t.cab].data.size() + 7) / 8 && again.types == t.file.types && again.tail == t.file.tail &&
                again.objects.size() == t.file.objects.size();
    for (auto& [id, asset] : t.file.objects) same = same && again.objects.count(id) && again.objects[id].type == asset.type && again.objects[id].data == asset.data;
    if (level.write() != t.file.objects[t.level].data || clip.write() != t.file.objects[t.clip].data || container.write() != t.file.objects[t.container].data ||
        !same)
        damaged("its layout is not the expected one");
    t.entries[t.resource].data.assign(16, '\0');
    return writeContainer(t.entries);
}

// ---- Decompression -----------------------------------------------------------------------------

Bytes unpackLz4(std::string_view in, size_t size) {
    Bytes out;
    out.reserve(size);
    size_t at = 0;
    auto byte = [&]() -> uint8_t {
        if (at >= in.size()) damaged("bad LZ4 data");
        return uint8_t(in[at++]);
    };
    auto extended = [&](size_t n) {
        if (n == 15)
            for (uint8_t more = 255; more == 255;) n += more = byte();
        return n;
    };
    while (at < in.size()) {
        uint8_t token = byte();
        size_t literals = extended(token >> 4);
        if (literals > in.size() - at || literals > size - out.size()) damaged("bad LZ4 data");
        out.append(in.substr(at, literals));
        at += literals;
        if (at == in.size()) break;
        size_t distance = byte();
        distance |= size_t(byte()) << 8;
        size_t length = extended(token & 15) + 4;
        if (!distance || distance > out.size() || length > size - out.size()) damaged("bad LZ4 data");
        while (length--) out += out[out.size() - distance];
    }
    if (out.size() != size) damaged("bad LZ4 data");
    return out;
}

// LZMA1 with a five-byte header, written after the public-domain specification by Igor Pavlov.
Bytes unpackLzma(std::string_view in, size_t size) {
    if (in.size() < 10) damaged("bad LZMA data");
    unsigned props = uint8_t(in[0]);
    if (props >= 9 * 5 * 5) damaged("bad LZMA data");
    unsigned lc = props % 9, lp = props / 9 % 5, pb = props / 45;
    size_t at = 5;
    uint32_t range = 0xFFFFFFFF, code = 0;
    auto byte = [&]() -> uint8_t { return at < in.size() ? uint8_t(in[at++]) : (at++, uint8_t(0)); };
    byte();
    for (int i = 0; i < 4; ++i) code = code << 8 | byte();
    auto normalize = [&] {
        if (range < 1u << 24) range <<= 8, code = code << 8 | byte();
    };
    using Prob = uint16_t;
    auto bit = [&](Prob& p) -> unsigned {
        uint32_t bound = (range >> 11) * p;
        unsigned out;
        if (code < bound) range = bound, p = Prob(p + ((2048 - p) >> 5)), out = 0;
        else range -= bound, code -= bound, p = Prob(p - (p >> 5)), out = 1;
        normalize();
        return out;
    };
    auto direct = [&](unsigned count) {
        uint32_t out = 0;
        while (count--) {
            range >>= 1;
            code -= range;
            uint32_t mask = 0u - (code >> 31);
            code += range & mask;
            normalize();
            out = (out << 1) + mask + 1;
        }
        return out;
    };
    auto tree = [&](Prob* probs, unsigned bits) {
        unsigned m = 1;
        for (unsigned i = 0; i < bits; ++i) m = m << 1 | bit(probs[m]);
        return m - (1u << bits);
    };
    auto reverse = [&](Prob* probs, unsigned bits) {
        unsigned m = 1, out = 0;
        for (unsigned i = 0; i < bits; ++i) {
            unsigned b = bit(probs[m]);
            m = m << 1 | b, out |= b << i;
        }
        return out;
    };
    struct Length {
        Prob choice[2], low[16][8], mid[16][8], high[256];
    };
    struct Model {
        Prob match[12][16], rep[12], rep0[12], rep1[12], rep2[12], rep0Long[12][16], slot[4][64], position[115], align[16];
        Length lengths, repLengths;
    } m;
    std::fill_n(reinterpret_cast<Prob*>(&m), sizeof m / sizeof(Prob), Prob(1024));
    std::vector<Prob> literal(size_t(0x300) << (lc + lp), 1024);
    auto length = [&](Length& l, unsigned state) {
        if (!bit(l.choice[0])) return tree(l.low[state], 3);
        if (!bit(l.choice[1])) return 8 + tree(l.mid[state], 3);
        return 16 + tree(l.high, 8);
    };
    Bytes out;
    out.reserve(size);
    uint32_t reps[4] = {};
    unsigned state = 0;
    while (out.size() < size) {
        if (at > in.size() + 8) damaged("bad LZMA data");
        unsigned place = out.size() & ((1u << pb) - 1);
        if (!bit(m.match[state][place])) {
            unsigned previous = out.empty() ? 0 : uint8_t(out.back());
            Prob* probs = &literal[size_t(0x300) * (((out.size() & ((1u << lp) - 1)) << lc) + (previous >> (8 - lc)))];
            unsigned symbol = 1;
            if (state >= 7) {
                unsigned match = uint8_t(out[out.size() - reps[0] - 1]);
                do {
                    unsigned expected = match >> 7 & 1;
                    match <<= 1;
                    unsigned b = bit(probs[((1 + expected) << 8) + symbol]);
                    symbol = symbol << 1 | b;
                    if (b != expected) break;
                } while (symbol < 0x100);
            }
            while (symbol < 0x100) symbol = symbol << 1 | bit(probs[symbol]);
            out += char(symbol);
            state = state < 4 ? 0 : state < 10 ? state - 3 : state - 6;
            continue;
        }
        unsigned count;
        if (bit(m.rep[state])) {
            if (out.empty()) damaged("bad LZMA data");
            if (!bit(m.rep0[state])) {
                if (!bit(m.rep0Long[state][place])) {
                    if (reps[0] >= out.size()) damaged("bad LZMA data");
                    state = state < 7 ? 9 : 11;
                    out += out[out.size() - reps[0] - 1];
                    continue;
                }
            } else {
                uint32_t distance;
                if (!bit(m.rep1[state])) {
                    distance = reps[1];
                } else {
                    if (!bit(m.rep2[state])) distance = reps[2];
                    else distance = reps[3], reps[3] = reps[2];
                    reps[2] = reps[1];
                }
                reps[1] = reps[0], reps[0] = distance;
            }
            count = length(m.repLengths, place);
            state = state < 7 ? 8 : 11;
        } else {
            reps[3] = reps[2], reps[2] = reps[1], reps[1] = reps[0];
            count = length(m.lengths, place);
            state = state < 7 ? 7 : 10;
            unsigned slot = tree(m.slot[std::min(count, 3u)], 6);
            if (slot < 4) {
                reps[0] = slot;
            } else {
                unsigned bits = (slot >> 1) - 1;
                uint32_t distance = (2 | (slot & 1)) << bits;
                if (slot < 14) distance += reverse(m.position + distance - slot, bits);
                else distance += (direct(bits - 4) << 4) + reverse(m.align, 4);
                reps[0] = distance;
                if (distance == 0xFFFFFFFF) break;  // End marker.
            }
        }
        count += 2;
        if (reps[0] >= out.size() || count > size - out.size()) damaged("bad LZMA data");
        while (count--) out += out[out.size() - reps[0] - 1];
    }
    if (out.size() != size) damaged("bad LZMA data");
    return out;
}

}  // namespace orb

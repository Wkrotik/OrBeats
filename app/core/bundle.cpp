#include "bundle.h"

#include <algorithm>

#include "rules.h"

namespace orb {

namespace {

const char* const UNITY = "2022.3.33f1";  // The version Beat Saber 2.04 is made with.
constexpr uint32_t PS4 = 31;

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
    void pointer(int64_t object) { le(int32_t(0)), le(object); }  // 0: in the same file.
    void hex(std::string_view digits) {
        for (size_t i = 0; i + 1 < digits.size(); i += 2) data += char(std::stoi(std::string(digits.substr(i, 2)), nullptr, 16));
    }
};

// ---- Type descriptions -------------------------------------------------------------------------

// Unity compares each description with its own and reads the objects by it. They must match the game exactly.
// One line per field: depth, type, name, size, flags. A "string" and a pointer ("PPtr") get their usual inner fields added.
struct Type {
    int kind;  // Unity's class number.
    int version;
    const char* hashes;
    const char* fields;
};
enum { SCRIPT, TEXT, LEVEL, BUNDLE, CLIP };  // Indices into TYPES.
const Type TYPES[] = {
    {115, 7, "1ef11aca485740f58970222ce928d7e9", R"(
0 MonoScript Base -1 8000
1 string m_Name -1 88001
1 int m_ExecutionOrder 4 10
1 Hash128 m_PropertiesHash 16 10
2 UInt8 bytes[0] 1 10
2 UInt8 bytes[1] 1 10
2 UInt8 bytes[2] 1 10
2 UInt8 bytes[3] 1 10
2 UInt8 bytes[4] 1 10
2 UInt8 bytes[5] 1 10
2 UInt8 bytes[6] 1 10
2 UInt8 bytes[7] 1 10
2 UInt8 bytes[8] 1 10
2 UInt8 bytes[9] 1 10
2 UInt8 bytes[10] 1 10
2 UInt8 bytes[11] 1 10
2 UInt8 bytes[12] 1 10
2 UInt8 bytes[13] 1 10
2 UInt8 bytes[14] 1 10
2 UInt8 bytes[15] 1 10
1 string m_ClassName -1 8010
1 string m_Namespace -1 8010
1 string m_AssemblyName -1 8010
)"},
    {49, 1, "486ba4e15dbd6aea8ac1a064305889c8", R"(
0 TextAsset Base -1 8000
1 string m_Name -1 88001
1 string m_Script -1 4008001
)"},
    // Beat Saber's own type for a song. The first hash names the script, the second its fields.
    {114, 1, "f98afd911f2492ee5d760a00542fc03c515bc9ef3c3929d873397dfccc934e6c", R"(
0 MonoBehaviour Base -1 8000
1 PPtr<GameObject> m_GameObject 12 41
1 UInt8 m_Enabled 1 4101
1 PPtr<MonoScript> m_Script 12 0
1 string m_Name -1 88001
1 int _version 4 0
1 PPtr<$AudioClip> _audioClip 12 0
1 PPtr<$TextAsset> _audioDataAsset 12 0
1 DifficultyBeatmapSet _difficultyBeatmapSets -1 8000
2 Array Array -1 8000
3 int size 4 0
3 DifficultyBeatmapSet data -1 8000
4 string _beatmapCharacteristicSerializedName -1 8000
4 DifficultyBeatmap _difficultyBeatmaps -1 0
5 Array Array -1 0
6 int size 4 0
6 DifficultyBeatmap data 28 0
7 int _difficulty 4 0
7 PPtr<$TextAsset> _beatmapAsset 12 0
7 PPtr<$TextAsset> _lightshowAsset 12 0
)"},
    {142, 3, "97da5f4688e45a57c8b42d4f42497297", R"(
0 AssetBundle Base -1 8000
1 string m_Name -1 88001
1 vector m_PreloadTable -1 8000
2 Array Array -1 4000
3 int size 4 0
3 PPtr<Object> data 12 0
1 map m_Container -1 8000
2 Array Array -1 8000
3 int size 4 0
3 pair data -1 8000
4 string first -1 8000
4 AssetInfo second 20 0
5 int preloadIndex 4 0
5 int preloadSize 4 0
5 PPtr<Object> asset 12 0
1 AssetInfo m_MainAsset 20 0
2 int preloadIndex 4 0
2 int preloadSize 4 0
2 PPtr<Object> asset 12 0
1 unsigned_int m_RuntimeCompatibility 4 0
1 string m_AssetBundleName -1 8000
1 vector m_Dependencies -1 8000
2 Array Array -1 c000
3 int size 4 0
3 string data -1 8000
1 bool m_IsStreamedSceneAssetBundle 1 4000
1 int m_ExplicitDataLayout 4 0
1 int m_PathFlags 4 0
1 map m_SceneHashes -1 8000
2 Array Array -1 8000
3 int size 4 0
3 pair data -1 8000
4 string first -1 8000
4 string second -1 8000
)"},
    {83, 1, "57a6370a001d5449abd37c2184ec5138", R"(
0 AudioClip Base -1 8000
1 string m_Name -1 88001
1 int m_LoadType 4 0
1 int m_Channels 4 0
1 int m_Frequency 4 0
1 int m_BitsPerSample 4 0
1 float m_Length 4 0
1 bool m_IsTrackerFormat 1 0
1 bool m_Ambisonic 1 4000
1 int m_SubsoundIndex 4 0
1 bool m_PreloadAudioData 1 0
1 bool m_LoadInBackground 1 0
1 bool m_Legacy3D 1 4000
1 StreamedResource m_Resource -1 8000
2 string m_Source -1 8001
2 FileSize m_Offset 8 1
2 UInt64 m_Size 8 1
1 int m_CompressionFormat 4 4000
)"},
};
// Names that every Unity program knows, by their place in its built-in list.
const std::pair<const char*, uint32_t> KNOWN[] = {
    {"Array", 49},      {"Base", 55},       {"bool", 76},              {"char", 81},       {"data", 106},         {"first", 155},         {"float", 161},
    {"int", 222},       {"map", 241},       {"MonoBehaviour", 263},    {"MonoScript", 277}, {"m_Enabled", 349},    {"m_GameObject", 374},  {"m_Name", 427},
    {"m_Script", 490},  {"pair", 543},      {"PPtr<GameObject>", 564}, {"PPtr<MonoScript>", 616}, {"PPtr<Object>", 633}, {"second", 778},  {"size", 795},
    {"SInt64", 814},    {"string", 840},    {"TextAsset", 847},        {"UInt64", 921},    {"UInt8", 928},        {"unsigned int", 934},  {"vector", 981},
    {"FileSize", 1152}, {"Hash128", 1161}};

std::vector<std::string> split(std::string_view text, char at) {
    std::vector<std::string> out{""};
    for (char c : text)
        if (c == at) out.emplace_back();
        else out.back() += c;
    return out;
}

Bytes describe(const Type& type) {
    Writer nodes;
    Bytes names;
    int count = 0;
    auto name = [&](const std::string& text) -> uint32_t {
        for (auto& [known, at] : KNOWN)
            if (text == known) return 0x80000000u | at;
        size_t at = 0;
        while (at < names.size() && names.compare(at, text.size() + 1, text.c_str(), text.size() + 1) != 0) at = names.find('\0', at) + 1;
        if (at == names.size()) (names += text) += '\0';
        return uint32_t(at);
    };
    auto add = [&](int depth, const std::string& kind, const std::string& field, int size, uint32_t flags) {
        nodes.le(uint16_t(depth ? 1 : type.version)), nodes.le(uint8_t(depth)), nodes.le(uint8_t(kind == "Array"));
        uint32_t kindAt = name(kind);  // The type's name comes first in the list.
        nodes.le(kindAt), nodes.le(name(field)), nodes.le(int32_t(size)), nodes.le(int32_t(count++)), nodes.le(flags), nodes.le(uint64_t(0));
    };
    for (const std::string& line : split(type.fields, '\n')) {
        if (line.empty()) continue;
        std::vector<std::string> part = split(line, ' ');
        int depth = std::stoi(part[0]);
        uint32_t flags = uint32_t(std::stoul(part[4], nullptr, 16));
        std::replace(part[1].begin(), part[1].end(), '_', ' ');  // "unsigned int"
        add(depth, part[1], part[2], std::stoi(part[3]), flags);
        if (part[1] == "string") {
            uint32_t inner = (flags & ~0x8000u) | 1;
            add(depth + 1, "Array", "Array", -1, inner | 0x4000), add(depth + 2, "int", "size", 4, inner), add(depth + 2, "char", "data", 1, inner);
        } else if (startsWith(part[1], "PPtr<")) {
            uint32_t inner = flags ? flags : 0x800001;
            add(depth + 1, "int", "m_FileID", 4, inner), add(depth + 1, "SInt64", "m_PathID", 8, inner);
        }
    }
    Writer out;
    out.le(int32_t(type.kind)), out.flag(false), out.le(int16_t(type.kind == 114 ? 0 : -1)), out.hex(type.hashes);
    out.le(uint32_t(count)), out.le(uint32_t(names.size()));
    return out.data + nodes.data + names + Bytes(4, '\0');  // No dependencies.
}

// ---- Files -------------------------------------------------------------------------------------

struct Asset {
    int64_t id;
    int type;
    Bytes data;
};
constexpr int64_t BUNDLE_ID = 1, SCRIPT_ID = 5827122357253328281;  // Unity expects the first; the second is the script's own number.

Bytes writeObjects(const std::vector<Asset>& objects) {  // Sorted by id.
    Writer meta, data;
    meta.zero(UNITY), meta.le(PS4), meta.flag(true), meta.le(uint32_t(std::size(TYPES)));
    for (const Type& type : TYPES) meta.data += describe(type);
    meta.le(uint32_t(objects.size()));
    for (const Asset& o : objects) {
        meta.align(4), data.align(8);
        meta.le(o.id), meta.le(uint64_t(data.data.size())), meta.le(uint32_t(o.data.size())), meta.le(int32_t(o.type));
        data.data += o.data;
    }
    meta.le(uint32_t(1)), meta.le(uint32_t(0)), meta.align(4), meta.le(SCRIPT_ID);  // The one script in use.
    meta.le(uint32_t(0)), meta.le(uint32_t(0)), meta.zero("");                      // No other files, no reference types, no comment.
    Writer out;
    size_t dataAt = (48 + meta.data.size() + 15) / 16 * 16;
    out.be(uint64_t(0)), out.be(uint32_t(22)), out.be(uint32_t(0)), out.le(uint32_t(0));
    out.be(uint32_t(meta.data.size())), out.be(uint64_t(dataAt + data.data.size())), out.be(uint64_t(dataAt)), out.be(uint64_t(0));
    out.data += meta.data;
    out.align(16);
    return out.data + data.data;
}

Bytes writeContainer(const std::string& name, const Bytes& objects, const Bytes& music) {
    const size_t total = objects.size() + music.size();
    Writer info;
    info.data.assign(16, '\0');
    info.be(uint32_t(1)), info.be(uint32_t(total)), info.be(uint32_t(total)), info.be(uint16_t(64));  // One uncompressed block.
    info.be(uint32_t(2));
    info.be(uint64_t(0)), info.be(uint64_t(objects.size())), info.be(uint32_t(4)), info.zero(name);
    info.be(uint64_t(objects.size())), info.be(uint64_t(music.size())), info.be(uint32_t(0)), info.zero(name + ".resource");
    Writer out;
    out.zero("UnityFS"), out.be(uint32_t(8)), out.zero("5.x.x"), out.zero(UNITY);
    size_t header = (out.data.size() + 20 + 15) / 16 * 16;
    out.be(uint64_t(header + info.data.size() + total));
    out.be(uint32_t(info.data.size())), out.be(uint32_t(info.data.size())), out.be(uint32_t(64));
    out.align(16);
    out.data.reserve(header + info.data.size() + total);
    out.data += info.data;
    out.data += objects;
    out.data += music;
    return std::move(out.data);
}

}  // namespace

Bytes bundleText(const BundleSong& song, size_t number) {
    if (!number) return gzip(writeJson(*song.audioData));
    const BundleLevel& level = song.levels[(number - 1) / 2];
    return number % 2 ? gzip(writeJson(*level.chart, !level.ordered)) : gzip(writeJson(*level.light));
}

Bytes buildBundle(const BundleSong& song, const std::vector<Bytes>& texts) {
    const std::string cab = "CAB-" + sha256(song.id + song.cabSeed).substr(0, 32), levelName = song.id + "BeatmapLevelData";
    enum : int64_t { LEVEL_ID = 2, CLIP_ID, AUDIO_ID, CHARTS };
    std::vector<Asset> objects;
    auto text = [&](int64_t id, const std::string& name) {
        Writer w;
        w.text(name), w.text(texts[size_t(id - AUDIO_ID)]);
        objects.push_back({id, TEXT, std::move(w.data)});
    };

    Writer level;  // Its game object, "enabled", script, name, version, music, tempo, charts.
    level.pointer(0), level.le(uint32_t(1)), level.pointer(SCRIPT_ID), level.text(levelName), level.le(int32_t(1)), level.pointer(CLIP_ID), level.pointer(AUDIO_ID);
    size_t modes = 0;
    for (size_t i = 0; i < song.levels.size(); ++i) modes += !i || song.levels[i].mode != song.levels[i - 1].mode;
    level.le(uint32_t(modes));
    int64_t next = CHARTS;
    for (size_t i = 0; i < song.levels.size(); ++i) {
        const BundleLevel& l = song.levels[i];
        if (!i || l.mode != song.levels[i - 1].mode) {
            size_t end = i;
            while (end < song.levels.size() && song.levels[end].mode == l.mode) ++end;
            level.text(MODES[l.mode]), level.le(uint32_t(end - i));
        }
        level.le(int32_t(l.difficulty)), level.pointer(next), level.pointer(next + 1);
        next += 2;
    }

    Writer bundle;  // Its name, everything to load for the song, the song, no main asset.
    bundle.text(song.id);
    std::vector<int64_t> parts{LEVEL_ID, CLIP_ID, AUDIO_ID, SCRIPT_ID};
    for (int64_t id = CHARTS; id < next; ++id) parts.push_back(id);
    bundle.le(uint32_t(parts.size()));
    for (int64_t id : parts) bundle.pointer(id);
    bundle.le(uint32_t(1)), bundle.text("assets/bsd_additive/" + lower(levelName + ".asset")), bundle.le(int32_t(0)), bundle.le(uint32_t(parts.size())), bundle.pointer(LEVEL_ID);
    bundle.le(int32_t(0)), bundle.le(int32_t(0)), bundle.pointer(0);
    bundle.le(uint32_t(1)), bundle.text(song.id), bundle.le(uint32_t(0)), bundle.le(uint32_t(0)), bundle.le(int32_t(0)), bundle.le(int32_t(7)), bundle.le(uint32_t(0));

    Writer clip;
    clip.text(song.id), clip.le(int32_t(0)), clip.le(int32_t(2)), clip.le(int32_t(song.rate)), clip.le(int32_t(16));  // Load type, channels, rate, bits.
    clip.le(float(double(song.frames) / song.rate)), clip.flag(false), clip.flag(false), clip.align(4);
    clip.le(int32_t(0)), clip.flag(true), clip.flag(false), clip.flag(true), clip.align(4);  // First sound, loaded at once.
    clip.text("archive:/" + cab + "/" + cab + ".resource"), clip.le(uint64_t(0)), clip.le(uint64_t(song.fsb->size())), clip.le(int32_t(song.vorbis ? 1 : 0));

    Writer script;
    script.text("BeatmapLevelDataSO"), script.le(int32_t(0)), script.hex("515bc9ef3c3929d873397dfccc934e6c");
    script.text("BeatmapLevelDataSO"), script.text(""), script.text("DataModels");

    objects.push_back({BUNDLE_ID, BUNDLE, std::move(bundle.data)});
    objects.push_back({LEVEL_ID, LEVEL, std::move(level.data)});
    objects.push_back({CLIP_ID, CLIP, std::move(clip.data)});
    text(AUDIO_ID, song.id + ".audio.gz");
    next = CHARTS;
    for (const BundleLevel& l : song.levels) {
        std::string label = song.id + (l.mode ? std::string(MODES[l.mode]) + "-" : "") + DIFFS[l.difficulty];
        text(next++, label + ".beatmap.gz"), text(next++, label + ".lightshow.gz");
    }
    objects.push_back({SCRIPT_ID, SCRIPT, std::move(script.data)});
    return writeContainer(cab, writeObjects(objects), *song.fsb);
}

}  // namespace orb

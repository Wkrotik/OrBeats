#include "song_details.h"

#include <cmath>
#include <functional>
#include <map>
#include <optional>
#include <unordered_map>

#ifdef QUEST_RAPIDJSON  // Only for app/quest/customjson_parity.py: the same source with the library it was written for.
#include "rapidjson/document.h"
#include "rapidjson/stringbuffer.h"
#include "rapidjson/writer.h"
#endif

namespace {
namespace GlobalNamespace {
struct BeatmapDifficulty {
    enum __BeatmapDifficulty_Unwrapped { Easy, Normal, Hard, Expert, ExpertPlus } value;
    constexpr BeatmapDifficulty(__BeatmapDifficulty_Unwrapped d = Easy) : value(d) {}
    constexpr operator __BeatmapDifficulty_Unwrapped() const { return value; }
};
}  // namespace GlobalNamespace
namespace UnityEngine {
struct Color {
    float r, g, b, a;
};
}  // namespace UnityEngine

#ifdef QUEST_RAPIDJSON
using ValueUTF16 = rapidjson::GenericValue<rapidjson::UTF16<char16_t>>;
namespace utf8 {
std::string utf16to8(const std::u16string& s) {
    rapidjson::GenericStringStream<rapidjson::UTF16<char16_t>> in(s.c_str());
    rapidjson::StringBuffer out;
    while (in.Peek()) rapidjson::Transcoder<rapidjson::UTF16<char16_t>, rapidjson::UTF8<>>::Transcode(in, out);
    return {out.GetString(), out.GetSize()};
}
}  // namespace utf8
#else
// The part of rapidjson's interface that SongCore uses, on our own values. Maps are not trusted: where rapidjson
// would stop the program (text wanted, something else found, or a member that is missing), this reads empty text.
class ValueUTF16 {
    const orb::Value* v;

    static std::string ascii(const char16_t* key) {  // All names in the source are plain ASCII.
        std::string out;
        while (*key) out.push_back(char(*key++));
        return out;
    }

public:
    struct Entry;
    class Member;
    class List;
    explicit ValueUTF16(const orb::Value* value = &orb::NOTHING) : v(value) {}
    bool IsObject() const { return v->object(); }
    bool IsArray() const { return v->array(); }
    bool IsString() const { return v->text(); }
    bool IsBool() const { return v->boolean(); }
    bool IsNumber() const { return v->number(); }
    bool GetBool() const { return v->flag(); }
    float GetFloat() const { return float(v->num()); }
    template <class Text>
    std::string Get() const { return v->text() ? v->str() : std::string(); }
    ValueUTF16 operator[](const char16_t* key) const { return ValueUTF16(&v->get(ascii(key), orb::NOTHING)); }
    Member FindMember(const char16_t* key) const;
    Member MemberEnd() const;
    List GetArray() const;
};
struct ValueUTF16::Entry {
    ValueUTF16 value;
};
class ValueUTF16::Member {  // Holds the value itself, because the source keeps references to it.
    const orb::Value* at;
    Entry entry;

public:
    explicit Member(const orb::Value* found) : at(found), entry{ValueUTF16(found ? found : &orb::NOTHING)} {}
    const Entry* operator->() const { return &entry; }
    bool operator==(const Member& o) const { return at == o.at; }
    bool operator!=(const Member& o) const { return at != o.at; }
};
class ValueUTF16::List {
    const orb::Array& items;

public:
    class Item {
        const orb::Value* at;
        mutable ValueUTF16 now;

    public:
        explicit Item(const orb::Value* first) : at(first) {}
        const ValueUTF16& operator*() const { return now = ValueUTF16(at); }
        Item& operator++() { return ++at, *this; }
        bool operator!=(const Item& o) const { return at != o.at; }
    };
    explicit List(const orb::Array& all) : items(all) {}
    Item begin() const { return Item(items.data()); }
    Item end() const { return Item(items.data() + items.size()); }
};
ValueUTF16::Member ValueUTF16::FindMember(const char16_t* key) const { return Member(v->find(ascii(key))); }
ValueUTF16::Member ValueUTF16::MemberEnd() const { return Member(nullptr); }
ValueUTF16::List ValueUTF16::GetArray() const { return List(v->items()); }
namespace utf8 {
std::string utf16to8(std::string s) { return s; }  // Ours is UTF-8 already.
}  // namespace utf8
#endif

#define SONGCORE_EXPORT
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wshadow"
#pragma clang diagnostic ignored "-Wunused-member-function"
#include "quest_customjson.inc"
#pragma clang diagnostic pop
#undef SONGCORE_EXPORT
#undef DESERIALIZE_OPT_COLOR

using Details = SongCore::CustomJSONData::CustomSaveDataInfo;

void put(orb::Value& out, const char* key, const std::optional<std::string>& text) {
    if (text && !text->empty()) out.set(key, *text);
}
void put(orb::Value& out, const char* key, const std::optional<bool>& flag) {
    if (flag) out.set(key, *flag);
}
void put(orb::Value& out, const char* key, const std::vector<std::string>& list) {
    if (!list.empty()) out.set(key, orb::Array(list.begin(), list.end()));
}
void put(orb::Value& out, const char* key, const std::optional<UnityEngine::Color>& c) {
    if (c && std::isfinite(c->r) && std::isfinite(c->g) && std::isfinite(c->b) && std::isfinite(c->a))
        out.set(key, orb::Array{double(c->r), double(c->g), double(c->b), double(c->a)});
}
void put(orb::Value& out, const char* key, orb::Value part) {
    if (part.truthy()) out.set(key, std::move(part));
}

orb::Value written(const Details::BasicCustomDifficultyBeatmapDetails& d) {
    orb::Value out(orb::Object{}), colors(orb::Object{});
    put(out, "label", d.customDiffLabel);
    put(out, "environmentType", d.environmentType);
    put(out, "oneSaber", d.oneSaber);
    put(out, "rotationLines", d.showRotationNoteSpawnLines);
    put(out, "requirements", d.requirements);
    put(out, "suggestions", d.suggestions);
    put(out, "warnings", d.warnings);
    put(out, "information", d.information);
    if (const auto& c = d.customColors) {
        put(colors, "colorLeft", c->colorLeft);
        put(colors, "colorRight", c->colorRight);
        put(colors, "envColorLeft", c->envColorLeft);
        put(colors, "envColorRight", c->envColorRight);
        put(colors, "envColorWhite", c->envColorWhite);
        put(colors, "envColorLeftBoost", c->envColorLeftBoost);
        put(colors, "envColorRightBoost", c->envColorRightBoost);
        put(colors, "envColorWhiteBoost", c->envColorWhiteBoost);
        put(colors, "obstacleColor", c->obstacleColor);
    }
    put(out, "colors", std::move(colors));
    return out;
}

orb::Value written(const Details::BasicCustomLevelDetails& level) {
    static const char* const NAMES[] = {"Easy", "Normal", "Hard", "Expert", "ExpertPlus"};
    orb::Value out(orb::Object{}), modes(orb::Object{});
    for (const auto& [name, set] : level.characteristicNameToBeatmapDetailsSet) {
        orb::Value mode(orb::Object{}), diffs(orb::Object{});
        put(mode, "label", set.characteristicLabel);
        put(mode, "icon", set.characteristicIconImageFileName);
        for (const auto& [diff, details] : set.difficultyToDifficultyBeatmapDetails) put(diffs, NAMES[diff], written(details));
        put(mode, "difficulties", std::move(diffs));
        put(modes, name.c_str(), std::move(mode));
    }
    put(out, "characteristics", std::move(modes));
    orb::Array people;
    for (const auto& c : level.contributors) {
        orb::Value one(orb::Object{});
        put(one, "name", std::optional(c.name)), put(one, "role", std::optional(c.role)), put(one, "icon", std::optional(c.iconPath));
        if (one.truthy()) people.push_back(std::move(one));
    }
    put(out, "contributors", orb::Value(std::move(people)));
    return out;
}
}  // namespace

namespace orb {

Value songDetails(const Value& info, bool v4) {
    Details::BasicCustomLevelDetails level;
#ifdef QUEST_RAPIDJSON
    rapidjson::GenericDocument<rapidjson::UTF16<char16_t>> value;
    value.Parse<0, rapidjson::UTF8<>>(writeJson(info).c_str());
#else
    const ValueUTF16 value(&info);
#endif
    v4 ? level.DeserializeV4(value) : level.DeserializeV3(value);
    return written(level);
}

}  // namespace orb

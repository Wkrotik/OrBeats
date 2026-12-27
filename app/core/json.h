// Ordered JSON that keeps integers and decimals apart, because the map rules depend on it.
#pragma once
#include <cstdint>
#include <cstring>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace orb {

using Bytes = std::string;  // Raw file contents.

// The map, song or server reply cannot be used. The text is shown to the player.
struct Refuse : std::runtime_error {
    using std::runtime_error::runtime_error;
};
// Same, for data that has the wrong shape altogether.
struct Malformed : Refuse {
    using Refuse::Refuse;
};

struct Value;
struct Member;
using Array = std::vector<Value>;
using Object = std::vector<Member>;

struct Value {
    std::variant<std::monostate, bool, int64_t, double, std::string, Array, Object> v;

    Value() = default;
    Value(bool b) : v(b) {}
    Value(int n) : v(int64_t(n)) {}
    Value(int64_t n) : v(n) {}
    Value(double d) : v(d) {}
    Value(const char* s) : v(std::string(s)) {}
    Value(std::string s) : v(std::move(s)) {}
    Value(Array a) : v(std::move(a)) {}
    Value(Object o);

    bool null() const { return v.index() == 0; }
    bool boolean() const { return v.index() == 1; }
    bool integer() const { return v.index() == 2; }
    bool number() const { return v.index() == 2 || v.index() == 3; }  // Never a boolean.
    bool finite() const;                                              // A number that is not NaN or infinite.
    bool text() const { return v.index() == 4; }
    bool array() const { return v.index() == 5; }
    bool object() const { return v.index() == 6; }
    bool truthy() const;                // Empty, zero, false and null are not.
    bool is(double number) const;       // Numeric equality, whatever the number type.
    bool is(std::string_view s) const;

    double num() const;  // The accessors throw Malformed for another type.
    int64_t whole() const;
    bool flag() const;
    const std::string& str() const;
    const Array& items() const;
    Array& items();
    const Object& members() const;
    Object& members();

    const Value* find(std::string_view key) const;  // Null when missing or not an object.
    Value* find(std::string_view key);
    const Value& at(std::string_view key) const;  // Throws Malformed when missing.
    const Value& get(std::string_view key, const Value& fallback) const;
    Value get(std::string_view key, Value&& fallback) const;  // A copy, so a temporary fallback cannot dangle.
    const Value& get(std::string_view key) const;  // Missing numbers count as zero, as in the game.
    std::string textOr(std::string_view key, std::string fallback) const;
    bool has(std::string_view key) const { return find(key) != nullptr; }
    bool on(std::string_view key) const;  // Present and truthy.
    size_t count(std::string_view key) const;
    Value& set(std::string_view key, Value value);
    bool erase(std::string_view key);
};

struct Member {
    std::string key;
    Value value;
};

inline Value::Value(Object o) : v(std::move(o)) {}

bool operator==(const Value& a, const Value& b);  // Key order and number type do not matter.
inline bool operator!=(const Value& a, const Value& b) { return !(a == b); }

extern const Value ZERO, NOTHING, EMPTY_LIST, EMPTY_OBJECT;

Value parseJson(std::string_view text);             // Accepts a byte order mark; throws Refuse.
std::string writeJson(const Value& value, bool sorted = true);  // Sorted keys, no spaces. Throws for NaN and infinity.
void requireFinite(const Value& value);             // Throws as writeJson does.
std::string numberText(double value);               // Shortest text that reads back as the same number.

}  // namespace orb

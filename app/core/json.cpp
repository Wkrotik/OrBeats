#include "json.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <unordered_map>

namespace orb {

const Value ZERO(0), NOTHING, EMPTY_LIST{Array{}}, EMPTY_OBJECT{Object{}};

bool Value::finite() const { return integer() || (v.index() == 3 && std::isfinite(std::get<double>(v))); }

bool Value::truthy() const {
    switch (v.index()) {
        case 1: return std::get<bool>(v);
        case 2: return std::get<int64_t>(v) != 0;
        case 3: return std::get<double>(v) != 0;
        case 4: return !std::get<std::string>(v).empty();
        case 5: return !std::get<Array>(v).empty();
        case 6: return !std::get<Object>(v).empty();
        default: return false;
    }
}

bool Value::is(double n) const {
    if (boolean()) return double(std::get<bool>(v)) == n;
    return number() && num() == n;
}

bool Value::is(std::string_view s) const { return text() && std::get<std::string>(v) == s; }

[[noreturn]] static void wrong(const char* expected) { throw Malformed(std::string("expected ") + expected); }

double Value::num() const {
    if (v.index() == 2) return double(std::get<int64_t>(v));
    if (v.index() == 3) return std::get<double>(v);
    wrong("a number");
}
int64_t Value::whole() const { return integer() ? std::get<int64_t>(v) : (wrong("a whole number"), 0); }
bool Value::flag() const { return boolean() ? std::get<bool>(v) : (wrong("true or false"), false); }
const std::string& Value::str() const {
    if (!text()) wrong("text");
    return std::get<std::string>(v);
}
const Array& Value::items() const {
    if (!array()) wrong("a list");
    return std::get<Array>(v);
}
Array& Value::items() {
    if (!array()) wrong("a list");
    return std::get<Array>(v);
}
const Object& Value::members() const {
    if (!object()) wrong("an object");
    return std::get<Object>(v);
}
Object& Value::members() {
    if (!object()) wrong("an object");
    return std::get<Object>(v);
}

const Value* Value::find(std::string_view key) const {
    if (object())
        for (const Member& m : std::get<Object>(v))
            if (m.key == key) return &m.value;
    return nullptr;
}
Value* Value::find(std::string_view key) { return const_cast<Value*>(std::as_const(*this).find(key)); }

const Value& Value::at(std::string_view key) const {
    if (const Value* found = find(key)) return *found;
    if (!object()) wrong("an object");
    throw Malformed("missing '" + std::string(key) + "'");
}
const Value& Value::get(std::string_view key, const Value& fallback) const {
    const Value* found = find(key);
    return found ? *found : fallback;
}
Value Value::get(std::string_view key, Value&& fallback) const {
    const Value* found = find(key);
    return found ? *found : std::move(fallback);
}
const Value& Value::get(std::string_view key) const { return get(key, ZERO); }
std::string Value::textOr(std::string_view key, std::string fallback) const {
    const Value* found = find(key);
    return found && found->text() ? found->str() : fallback;
}
bool Value::on(std::string_view key) const {
    const Value* found = find(key);
    return found && found->truthy();
}
size_t Value::count(std::string_view key) const {
    const Value* found = find(key);
    return found && found->array() ? found->items().size() : 0;
}
Value& Value::set(std::string_view key, Value value) {
    if (Value* found = find(key)) return *found = std::move(value);
    Object& o = members();
    o.push_back({std::string(key), std::move(value)});
    return o.back().value;
}
bool Value::erase(std::string_view key) {
    if (!object()) return false;
    Object& o = std::get<Object>(v);
    for (auto it = o.begin(); it != o.end(); ++it)
        if (it->key == key) return o.erase(it), true;
    return false;
}

bool operator==(const Value& a, const Value& b) {
    auto numeric = [](const Value& x) { return x.number() || x.boolean(); };
    if (numeric(a) && numeric(b)) {
        if (a.integer() && b.integer()) return a.whole() == b.whole();
        auto n = [](const Value& x) { return x.boolean() ? double(x.flag()) : x.num(); };
        return n(a) == n(b);
    }
    if (a.v.index() != b.v.index()) return false;
    if (a.text()) return a.str() == b.str();
    if (a.array()) return a.items() == b.items();
    if (a.object()) {
        if (a.members().size() != b.members().size()) return false;
        for (const Member& m : a.members()) {
            const Value* other = b.find(m.key);
            if (!other || !(m.value == *other)) return false;
        }
    }
    return true;
}

namespace {

constexpr double POW10[] = {1e0,  1e1,  1e2,  1e3,  1e4,  1e5,  1e6,  1e7,  1e8,  1e9,  1e10, 1e11,
                            1e12, 1e13, 1e14, 1e15, 1e16, 1e17, 1e18, 1e19, 1e20, 1e21, 1e22};

class Parser {
    const char *p, *end;
    int depth = 0;

    [[noreturn]] void bad() { throw Refuse("the file is not valid JSON"); }
    void space() {
        while (p < end && (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r')) ++p;
    }
    bool word(const char* text) {
        size_t n = strlen(text);
        if (size_t(end - p) < n || memcmp(p, text, n)) return false;
        p += n;
        return true;
    }
    unsigned hex4() {
        if (end - p < 4) bad();
        unsigned out = 0;
        for (int i = 0; i < 4; ++i) {
            char c = *p++;
            out <<= 4;
            if (c >= '0' && c <= '9') out |= unsigned(c - '0');
            else if ((c | 32) >= 'a' && (c | 32) <= 'f') out |= unsigned((c | 32) - 'a' + 10);
            else bad();
        }
        return out;
    }
    static void utf8(std::string& out, unsigned c) {
        if (c < 0x80) out += char(c);
        else if (c < 0x800) out += {char(0xC0 | c >> 6), char(0x80 | (c & 63))};
        else if (c < 0x10000) out += {char(0xE0 | c >> 12), char(0x80 | (c >> 6 & 63)), char(0x80 | (c & 63))};
        else out += {char(0xF0 | c >> 18), char(0x80 | (c >> 12 & 63)), char(0x80 | (c >> 6 & 63)), char(0x80 | (c & 63))};
    }
    // Copies one multi-byte character, refusing invalid UTF-8 before it can reach the game.
    void wide(std::string& out) {
        unsigned char c = (unsigned char)*p;
        int n = c >= 0xC2 && c < 0xE0 ? 2 : (c & 0xF0) == 0xE0 ? 3 : c >= 0xF0 && c < 0xF5 ? 4 : 0;
        if (!n || end - p < n) bad();
        unsigned code = c & (0xFF >> (n + 1));
        for (int i = 1; i < n; ++i) {
            if ((p[i] & 0xC0) != 0x80) bad();
            code = code << 6 | (p[i] & 63);
        }
        if ((n == 3 && code < 0x800) || (n == 4 && (code < 0x10000 || code > 0x10FFFF)) || (code >= 0xD800 && code < 0xE000)) bad();
        out.append(p, size_t(n));
        p += n;
    }
    std::string string() {
        std::string out;
        ++p;
        for (;;) {
            const char* from = p;
            while (p < end && *p != '"' && *p != '\\' && (unsigned char)*p >= 0x20 && (unsigned char)*p < 0x80) ++p;
            out.append(from, p);
            if (p >= end || (unsigned char)*p < 0x20) bad();
            if ((unsigned char)*p >= 0x80) {
                wide(out);
                continue;
            }
            if (*p++ == '"') return out;
            if (p >= end) bad();
            switch (char c = *p++) {
                case '"': case '\\': case '/': out += c; break;
                case 'b': out += '\b'; break;
                case 'f': out += '\f'; break;
                case 'n': out += '\n'; break;
                case 'r': out += '\r'; break;
                case 't': out += '\t'; break;
                case 'u': {
                    unsigned code = hex4();
                    if (code >= 0xD800 && code < 0xDC00 && end - p >= 6 && p[0] == '\\' && p[1] == 'u') {
                        const char* back = p;
                        p += 2;
                        unsigned low = hex4();
                        if (low >= 0xDC00 && low < 0xE000) code = 0x10000 + ((code - 0xD800) << 10) + (low - 0xDC00);
                        else p = back;
                    }
                    utf8(out, code >= 0xD800 && code < 0xE000 ? 0xFFFD : code);
                    break;
                }
                default: bad();
            }
        }
    }
    Value number() {
        const char* start = p;
        bool negative = *p == '-', decimal = false;
        if (negative) ++p;
        if (word("Infinity")) return negative ? -HUGE_VAL : HUGE_VAL;
        if (p >= end || *p < '0' || *p > '9') bad();
        uint64_t digits = 0;
        int used = 0, exponent = 0;
        auto digit = [&](bool fraction) {
            if (used < 18) {
                digits = digits * 10 + uint64_t(*p - '0');
                if (digits) ++used;
                if (fraction) --exponent;
            } else {
                used = 99;
            }
            ++p;
        };
        if (*p == '0' && p + 1 < end && p[1] >= '0' && p[1] <= '9') bad();
        while (p < end && *p >= '0' && *p <= '9') digit(false);
        if (p < end && *p == '.') {
            decimal = true;
            if (++p >= end || *p < '0' || *p > '9') bad();
            while (p < end && *p >= '0' && *p <= '9') digit(true);
        }
        if (p < end && (*p | 32) == 'e') {
            decimal = true;
            ++p;
            bool minus = p < end && *p == '-';
            if (p < end && (*p == '-' || *p == '+')) ++p;
            if (p >= end || *p < '0' || *p > '9') bad();
            int e = 0;
            for (; p < end && *p >= '0' && *p <= '9'; ++p) e = std::min(e * 10 + (*p - '0'), 100000);
            exponent += minus ? -e : e;
        }
        if (!decimal && used <= 18) return negative ? -int64_t(digits) : int64_t(digits);
        // Both operands are exact here, so one operation gives the correctly rounded result.
        if (used <= 18 && digits <= (1ull << 53) && exponent >= -22 && exponent <= 22) {
            double d = exponent < 0 ? double(digits) / POW10[-exponent] : double(digits) * POW10[exponent];
            return negative ? -d : d;
        }
        return strtod(std::string(start, p).c_str(), nullptr);
    }

public:
    explicit Parser(std::string_view text) : p(text.data()), end(text.data() + text.size()) {}

    Value value() {
        space();
        if (p >= end) bad();
        switch (*p) {
            case '{': {
                if (++depth > 200) bad();
                ++p;
                Object out;
                std::unordered_map<std::string, size_t> seen;  // Only used for unusually large objects.
                for (space(); p < end && *p == '}' && out.empty();) return ++p, --depth, Value(std::move(out));
                for (;;) {
                    space();
                    if (p >= end || *p != '"') bad();
                    std::string key = string();
                    space();
                    if (p >= end || *p++ != ':') bad();
                    Value item = value();
                    size_t at = out.size();
                    if (out.size() < 48) {
                        for (size_t i = 0; i < out.size(); ++i)
                            if (out[i].key == key) at = i;
                    } else {
                        if (seen.empty())
                            for (size_t i = 0; i < out.size(); ++i) seen[out[i].key] = i;
                        at = seen.emplace(key, out.size()).first->second;
                    }
                    if (at < out.size()) out[at].value = std::move(item);  // The last duplicate wins.
                    else out.push_back({std::move(key), std::move(item)});
                    space();
                    if (p >= end) bad();
                    if (*p == '}') return ++p, --depth, Value(std::move(out));
                    if (*p++ != ',') bad();
                }
            }
            case '[': {
                if (++depth > 200) bad();
                ++p;
                Array out;
                space();
                if (p < end && *p == ']') return ++p, --depth, Value(std::move(out));
                for (;;) {
                    out.push_back(value());
                    space();
                    if (p >= end) bad();
                    if (*p == ']') return ++p, --depth, Value(std::move(out));
                    if (*p++ != ',') bad();
                }
            }
            case '"': return string();
            case 't': return word("true") ? Value(true) : (bad(), Value());
            case 'f': return word("false") ? Value(false) : (bad(), Value());
            case 'n': return word("null") ? Value() : (bad(), Value());
            case 'N': return word("NaN") ? Value(double(NAN)) : (bad(), Value());
            case 'I': return word("Infinity") ? Value(HUGE_VAL) : (bad(), Value());
            default: return number();
        }
    }
    Value document() {
        if (end - p >= 3 && !memcmp(p, "\xEF\xBB\xBF", 3)) p += 3;
        Value out = value();
        space();
        if (p != end) bad();
        return out;
    }
};

void write(std::string& out, const Value& value, bool sorted) {
    switch (value.v.index()) {
        case 0: out += "null"; break;
        case 1: out += value.flag() ? "true" : "false"; break;
        case 2: out += std::to_string(value.whole()); break;
        case 3:
            if (!value.finite()) throw Refuse("the map contains a number that is not finite");
            out += numberText(value.num());
            break;
        case 4: {
            out += '"';
            for (char c : value.str()) {
                if (c == '"' || c == '\\') out += '\\', out += c;
                else if ((unsigned char)c < 0x20) {
                    char code[8];
                    snprintf(code, sizeof code, "\\u%04x", c);
                    out += code;
                } else out += c;
            }
            out += '"';
            break;
        }
        case 5: {
            out += '[';
            bool first = true;
            for (const Value& item : value.items()) {
                if (!first) out += ',';
                first = false;
                write(out, item, sorted);
            }
            out += ']';
            break;
        }
        case 6: {
            std::vector<const Member*> members;
            members.reserve(value.members().size());
            for (const Member& m : value.members()) members.push_back(&m);
            if (sorted) std::sort(members.begin(), members.end(), [](auto a, auto b) { return a->key < b->key; });
            out += '{';
            bool first = true;
            for (const Member* m : members) {
                if (!first) out += ',';
                first = false;
                write(out, m->key, sorted);
                out += ':';
                write(out, m->value, sorted);
            }
            out += '}';
        }
    }
}

}  // namespace

std::string numberText(double value) {
    char text[40];
    double size = std::fabs(value);
    if (size < 1e9)
        for (int places = 0; places <= 6; ++places) {
            double scaled = std::nearbyint(size * POW10[places]);
            if (scaled / POW10[places] != size) continue;
            uint64_t whole = uint64_t(scaled), unit = uint64_t(POW10[places]);
            const char* sign = std::signbit(value) ? "-" : "";
            if (!places) snprintf(text, sizeof text, "%s%llu.0", sign, (unsigned long long)whole);
            else
                snprintf(text, sizeof text, "%s%llu.%0*llu", sign, (unsigned long long)(whole / unit), places,
                         (unsigned long long)(whole % unit));
            return text;
        }
    for (int digits = 15; digits <= 17; ++digits) {
        snprintf(text, sizeof text, "%.*g", digits, value);
        if (digits == 17 || strtod(text, nullptr) == value) break;
    }
    if (!strpbrk(text, ".e")) strcat(text, ".0");
    return text;
}

Value parseJson(std::string_view text) { return Parser(text).document(); }

std::string writeJson(const Value& value, bool sorted) {
    std::string out;
    write(out, value, sorted);
    return out;
}

}  // namespace orb

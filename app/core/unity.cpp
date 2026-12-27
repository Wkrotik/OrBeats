#include "unity.h"

#include <algorithm>

namespace orb {

static constexpr size_t MOST = 400 << 20;  // Bytes that a model may unpack to.

// ---- Compression -------------------------------------------------------------------------------

void unpackLz4(std::string_view in, char* out, size_t size) {
    auto bad = [] { throw Refuse("the model is damaged"); };
    size_t at = 0, done = 0;
    auto length = [&](size_t n) {
        if (n == 15) {
            uint8_t more;
            do {
                if (at >= in.size()) bad();
                more = uint8_t(in[at++]), n += more;
            } while (more == 255);
        }
        return n;
    };
    while (at < in.size()) {
        uint8_t token = uint8_t(in[at++]);
        size_t plain = length(token >> 4);
        if (plain > in.size() - at || plain > size - done) bad();
        memcpy(out + done, in.data() + at, plain);
        at += plain, done += plain;
        if (at == in.size()) break;
        if (in.size() - at < 2) bad();
        size_t back = uint8_t(in[at]) | size_t(uint8_t(in[at + 1])) << 8;
        at += 2;
        size_t copy = length(token & 15) + 4;
        if (!back || back > done || copy > size - done) bad();
        if (back >= copy) memcpy(out + done, out + done - back, copy), done += copy;
        else
            for (; copy; --copy, ++done) out[done] = out[done - back];
    }
    if (done != size) bad();
}

namespace {
struct Lzma {
    const uint8_t *in, *end;
    uint32_t range = 0xFFFFFFFF, code = 0;

    void fill() {
        if (range < 1u << 24) {
            if (in == end) throw Refuse("the model is damaged");
            range <<= 8, code = code << 8 | *in++;
        }
    }
    unsigned bit(uint16_t& chance) {
        fill();
        uint32_t bound = (range >> 11) * chance;
        if (code < bound) {
            range = bound, chance = uint16_t(chance + ((2048 - chance) >> 5));
            return 0;
        }
        range -= bound, code -= bound, chance = uint16_t(chance - (chance >> 5));
        return 1;
    }
    unsigned tree(uint16_t* chances, int bits) {
        unsigned m = 1;
        for (int i = 0; i < bits; ++i) m = m << 1 | bit(chances[m]);
        return m - (1u << bits);
    }
    unsigned reverse(uint16_t* chances, int bits) {
        unsigned m = 1, out = 0;
        for (int i = 0; i < bits; ++i) {
            unsigned b = bit(chances[m]);
            m = m << 1 | b, out |= b << i;
        }
        return out;
    }
    unsigned plain(int bits) {
        unsigned out = 0;
        for (; bits; --bits) {
            fill();
            range >>= 1;
            unsigned b = code >= range;
            if (b) code -= range;
            out = out << 1 | b;
        }
        return out;
    }
};
struct Lengths {
    uint16_t choice[2], low[16][8], mid[16][8], high[256];
    unsigned read(Lzma& in, unsigned place) {
        if (!in.bit(choice[0])) return in.tree(low[place], 3);
        if (!in.bit(choice[1])) return 8 + in.tree(mid[place], 3);
        return 16 + in.tree(high, 8);
    }
};
template <class T>
void even(T& chances) {
    std::fill_n(reinterpret_cast<uint16_t*>(&chances), sizeof chances / 2, uint16_t(1024));
}
}  // namespace

void unpackLzma(std::string_view file, char* out, size_t size) {
    auto bad = [] { throw Refuse("the model is damaged"); };
    if (file.size() < 10 || uint8_t(file[0]) >= 9 * 5 * 5) bad();
    unsigned lc = uint8_t(file[0]) % 9, lp = uint8_t(file[0]) / 9 % 5, pb = uint8_t(file[0]) / 45;
    if (lc + lp > 8) bad();
    auto* bytes = reinterpret_cast<const uint8_t*>(file.data());
    Lzma in{bytes + 10, bytes + file.size()};
    for (int i = 6; i < 10; ++i) in.code = in.code << 8 | bytes[i];
    std::vector<uint16_t> literal(size_t(0x300) << (lc + lp), 1024);
    struct Chances {
        uint16_t match[12][16], rep[12], rep0[12], rep1[12], rep2[12], repLong[12][16], slot[4][64], far[128], align[16];
        Lengths length, repLength;
    } c;
    even(c);
    unsigned state = 0, rep0 = 0, rep1 = 0, rep2 = 0, rep3 = 0;
    size_t done = 0;
    while (done < size) {
        unsigned place = unsigned(done) & ((1u << pb) - 1);
        if (!in.bit(c.match[state][place])) {
            unsigned before = done ? uint8_t(out[done - 1]) : 0;
            uint16_t* chances = &literal[size_t(0x300) * (((done & ((1u << lp) - 1)) << lc) + (before >> (8 - lc)))];
            unsigned symbol = 1;
            if (state >= 7) {
                unsigned match = uint8_t(out[done - rep0 - 1]);
                do {
                    unsigned want = match >> 7 & 1;
                    match <<= 1;
                    unsigned b = in.bit(chances[((1 + want) << 8) + symbol]);
                    symbol = symbol << 1 | b;
                    if (want != b) break;
                } while (symbol < 0x100);
            }
            while (symbol < 0x100) symbol = symbol << 1 | in.bit(chances[symbol]);
            out[done++] = char(symbol);
            state = state < 4 ? 0 : state < 10 ? state - 3 : state - 6;
            continue;
        }
        unsigned length;
        if (in.bit(c.rep[state])) {
            if (!done) bad();
            if (!in.bit(c.rep0[state])) {
                if (!in.bit(c.repLong[state][place])) {
                    state = state < 7 ? 9 : 11;
                    out[done] = out[done - rep0 - 1], ++done;
                    continue;
                }
            } else {
                unsigned far;
                if (!in.bit(c.rep1[state])) far = rep1;
                else {
                    if (!in.bit(c.rep2[state])) far = rep2;
                    else far = rep3, rep3 = rep2;
                    rep2 = rep1;
                }
                rep1 = rep0, rep0 = far;
            }
            length = c.repLength.read(in, place);
            state = state < 7 ? 8 : 11;
        } else {
            rep3 = rep2, rep2 = rep1, rep1 = rep0;
            length = c.length.read(in, place);
            state = state < 7 ? 7 : 10;
            unsigned slot = in.tree(c.slot[std::min(length, 3u)], 6);
            rep0 = slot;
            if (slot >= 4) {
                int bits = int(slot >> 1) - 1;
                rep0 = (2 | (slot & 1)) << bits;
                if (slot < 14) rep0 += in.reverse(c.far + rep0 - slot, bits);
                else rep0 += in.plain(bits - 4) << 4, rep0 += in.reverse(c.align, 4);
            }
            if (rep0 == 0xFFFFFFFF) bad();  // The end came too early.
        }
        if (rep0 >= done) bad();
        for (size_t n = std::min<size_t>(length + 2, size - done); n; --n, ++done) out[done] = out[done - rep0 - 1];
    }
}

// ---- Reading -----------------------------------------------------------------------------------

namespace {
struct Reader {
    std::string_view data;
    size_t at = 0;
    bool big = false;

    template <class T>
    T get() {
        T v = readLe<T>(data, at);
        at += sizeof(T);
        if constexpr (sizeof(T) > 1)
            if (big) v = swapEnd(v);
        return v;
    }
    std::string_view take(size_t n) {
        if (at > data.size() || n > data.size() - at) throw Refuse("the model ends too early");
        at += n;
        return data.substr(at - n, n);
    }
    std::string word() {
        size_t end = data.find('\0', at);
        if (at > data.size() || end == data.npos) throw Refuse("the model is damaged");
        std::string out(data.substr(at, end - at));
        at = end + 1;
        return out;
    }
    void align(size_t to) { at = (at + to - 1) / to * to; }
};

// Names that Unity does not write into its files.
constexpr char NAMES[] =
    "AABB\0" "AnimationClip\0" "AnimationCurve\0" "AnimationState\0" "Array\0" "Base\0" "BitField\0" "bitset\0" "bool\0" "char\0" "ColorRGBA\0"
    "Component\0" "data\0" "deque\0" "double\0" "dynamic_array\0" "FastPropertyName\0" "first\0" "float\0" "Font\0" "GameObject\0" "Generic Mono\0"
    "GradientNEW\0" "GUID\0" "GUIStyle\0" "int\0" "list\0" "long long\0" "map\0" "Matrix4x4f\0" "MdFour\0" "MonoBehaviour\0" "MonoScript\0"
    "m_ByteSize\0" "m_Curve\0" "m_EditorClassIdentifier\0" "m_EditorHideFlags\0" "m_Enabled\0" "m_ExtensionPtr\0" "m_GameObject\0" "m_Index\0"
    "m_IsArray\0" "m_IsStatic\0" "m_MetaFlag\0" "m_Name\0" "m_ObjectHideFlags\0" "m_PrefabInternal\0" "m_PrefabParentObject\0" "m_Script\0"
    "m_StaticEditorFlags\0" "m_Type\0" "m_Version\0" "Object\0" "pair\0" "PPtr<Component>\0" "PPtr<GameObject>\0" "PPtr<Material>\0"
    "PPtr<MonoBehaviour>\0" "PPtr<MonoScript>\0" "PPtr<Object>\0" "PPtr<Prefab>\0" "PPtr<Sprite>\0" "PPtr<TextAsset>\0" "PPtr<Texture>\0"
    "PPtr<Texture2D>\0" "PPtr<Transform>\0" "Prefab\0" "Quaternionf\0" "Rectf\0" "RectInt\0" "RectOffset\0" "second\0" "set\0" "short\0" "size\0"
    "SInt16\0" "SInt32\0" "SInt64\0" "SInt8\0" "staticvector\0" "string\0" "TextAsset\0" "TextMesh\0" "Texture\0" "Texture2D\0" "Transform\0"
    "TypelessData\0" "UInt16\0" "UInt32\0" "UInt64\0" "UInt8\0" "unsigned int\0" "unsigned long long\0" "unsigned short\0" "vector\0" "Vector2f\0"
    "Vector3f\0" "Vector4f\0" "m_ScriptingClassIdentifier\0" "Gradient\0" "Type*\0" "int2_storage\0" "int3_storage\0" "BoundsInt\0"
    "m_CorrespondingSourceObject\0" "m_PrefabInstance\0" "m_PrefabAsset\0" "FileSize\0" "Hash128\0" "RenderingLayerMask\0" "fixed_array\0"
    "EntityId\0" "LoadableObjectId\0" "LoadableSceneId";

// Large and never needed.
const char* const SKIP[] = {"m_Shapes", "m_NameIndices", "progVertex", "progFragment", "progGeometry", "progHull", "progDomain", "progRayTracing", "compressedBlob",
                            "m_BoneNameHashes", "m_BonesAABB", "m_VariableBoneCountWeights", "m_PreloadTable", "m_BakedConvexCollisionMesh", "m_BakedTriangleCollisionMesh",
                            "m_CollisionMeshData", "m_ValueArrayDelta", "m_ValueArrayReferencePose", "m_DeltaPose", "m_StateMachineBehaviours", "m_CommonShaderParameters", "references"};

struct Fields {
    const std::vector<TypeNode>& nodes;
    Reader in;
    size_t made = 0;

    // How many bytes a value always has, or 0 if that depends on it.
    size_t fixed(size_t n) const {
        const TypeNode& node = nodes[n];
        if (node.next == n + 1) return node.bytes > 0 && !node.align ? size_t(node.bytes) : 0;
        if (node.type == "Array" || node.type == "string" || node.type == "TypelessData" || node.align) return 0;
        size_t sum = 0;
        for (size_t c = n + 1; c < node.next; c = nodes[c].next) {
            size_t one = fixed(c);
            if (!one) return 0;
            sum += one;
        }
        return sum;
    }
    Value plain(const TypeNode& node) {
        const std::string& t = node.type;
        if (t == "float") return double(in.get<float>());
        if (t == "double") return in.get<double>();
        if (t == "bool") return in.get<uint8_t>() != 0;
        bool sign = t[0] != 'U' && t[0] != 'u' && t[0] != 'T' && t != "char" && t != "FileSize";
        switch (node.bytes) {
        case 1: return sign ? int64_t(in.get<int8_t>()) : int64_t(in.get<uint8_t>());
        case 2: return sign ? int64_t(in.get<int16_t>()) : int64_t(in.get<uint16_t>());
        case 4: return sign ? int64_t(in.get<int32_t>()) : int64_t(in.get<uint32_t>());
        case 8: return int64_t(in.get<uint64_t>());
        case 0: return {};
        }
        throw Refuse("the model has an unknown kind of data");
    }
    size_t count() {
        int32_t n = in.get<int32_t>();
        if (n < 0) throw Refuse("the model is damaged");
        return size_t(n);
    }
    void skip(size_t n) {
        const TypeNode& node = nodes[n];
        if (node.type == "string") in.take(count()), in.align(4);
        else if (node.type == "Array" || node.type == "TypelessData") {
            size_t items = count(), child = n + 2 < node.next ? n + 2 : n, one = child == n ? 1 : fixed(child);
            if (one) {
                if (items > in.data.size() / one) throw Refuse("the model ends too early");
                in.take(items * one);
            } else
                for (size_t i = 0; i < items; ++i) {
                    size_t before = in.at;
                    skip(child);
                    if (in.at == before) throw Refuse("the model is damaged");
                }
        } else if (node.next == n + 1) in.take(size_t(std::max(0, node.bytes)));
        else
            for (size_t c = n + 1; c < node.next; c = nodes[c].next) skip(c);
        if (node.align) in.align(4);
    }
    Value read(size_t n) {
        const TypeNode& node = nodes[n];
        Value out;
        if (++made > 4'000'000) throw Refuse("the model is too large for the PS4");
        if (node.type == "string") {
            out = std::string(in.take(count()));
            in.align(4);
        } else if (node.type == "Array" || node.type == "TypelessData") {
            if (n + 2 >= node.next) throw Refuse("the model has an unknown kind of data");
            size_t items = count(), child = n + 2, one = fixed(child);
            bool raw = one && (nodes[child].next == child + 1 || (n && nodes[n - 1].name == "m_Skin"));
            if (raw) {
                if (items > in.data.size() / one) throw Refuse("the model ends too early");
                out = std::string(in.take(items * one));
            } else {
                Array values;
                bool pair = nodes[child].type == "pair";
                for (size_t i = 0; i < items; ++i) {
                    size_t before = in.at;
                    if (pair) {
                        size_t first = child + 1, second = nodes[first].next;
                        if (first >= nodes[child].next || second >= nodes[child].next) throw Refuse("the model is damaged");
                        Value a = read(first), b = read(second);
                        values.push_back(Array{std::move(a), std::move(b)});
                    } else values.push_back(read(child));
                    if (in.at == before) throw Refuse("the model is damaged");
                }
                out = std::move(values);
            }
        } else if (node.next == n + 1) out = plain(node);
        else if (nodes[n + 1].type == "Array" && nodes[n + 1].next == node.next) out = read(n + 1);
        else {
            Object members;
            for (size_t c = n + 1; c < node.next; c = nodes[c].next) {
                bool needed = true;
                for (const char* name : SKIP) needed &= nodes[c].name != name;
                if (needed) {
                    Value v = read(c);
                    members.push_back({nodes[c].name, std::move(v)});
                } else skip(c);
            }
            out = std::move(members);
        }
        if (node.align) in.align(4);
        return out;
    }
};

std::vector<TypeNode> readTree(Reader& in, uint32_t version) {
    size_t count = in.get<uint32_t>(), letters = in.get<uint32_t>(), size = version >= 19 ? 32 : 24;
    if (count == 0 || count > 200'000) throw Refuse("the model is damaged");
    Reader nodes{in.take(count * size), 0, in.big};
    std::string_view own = in.take(letters);
    auto name = [&](uint32_t at) {
        std::string_view from = at >> 31 ? std::string_view(NAMES, sizeof NAMES) : own;
        at &= 0x7FFFFFFF;
        if (at >= from.size()) return std::string("?");
        from = from.substr(at);
        return std::string(from.substr(0, from.find('\0')));
    };
    std::vector<TypeNode> out(count);
    for (size_t i = 0; i < count; ++i) {
        nodes.at = i * size + 2;
        TypeNode& n = out[i];
        n.level = nodes.get<uint8_t>(), nodes.at++;
        n.type = name(nodes.get<uint32_t>()), n.name = name(nodes.get<uint32_t>());
        n.bytes = nodes.get<int32_t>(), nodes.at += 4;
        n.align = nodes.get<uint32_t>() & 0x4000;
        if ((i == 0) != (n.level == 0) || (i && n.level > out[i - 1].level + 1) || n.level > 60) throw Refuse("the model is damaged");
    }
    std::vector<size_t> open;
    for (size_t i = 0; i <= count; ++i) {
        while (!open.empty() && (i == count || out[open.back()].level >= out[i].level)) out[open.back()].next = i, open.pop_back();
        open.push_back(i);
    }
    return out;
}

std::string_view baseName(std::string_view path) { return path.substr(path.find_last_of('/') + 1); }
}  // namespace

UnityFile::UnityFile(std::string_view file) {
    size_t start = file.substr(0, 80).find("UnityFS");  // Some files have a home-made header in front.
    if (start == file.npos) throw Refuse(startsWith(file, "UnityWeb") || startsWith(file, "UnityRaw") ? "the model was made with a version of Unity that is too old" : "this is not a model for Beat Saber");
    Reader in{file.substr(start), 8, true};
    uint32_t version = in.get<uint32_t>();
    in.word();
    in.word();
    in.at += 8;
    size_t packed = in.get<uint32_t>(), plain = in.get<uint32_t>();
    uint32_t flags = in.get<uint32_t>();
    if (version >= 7) in.align(16);
    if (plain > 64 << 20) throw Refuse("the model is damaged");
    std::string_view info;
    if (flags & 0x80) {
        if (packed > in.data.size()) throw Refuse("the model ends too early");
        info = in.data.substr(in.data.size() - packed);
    } else info = in.take(packed);
    if (flags & 0x200) in.align(16);
    auto unpack = [](std::string_view from, unsigned how, char* to, size_t size) {
        if (how == 0 && from.size() == size) memcpy(to, from.data(), size);
        else if (how == 1) unpackLzma(from, to, size);
        else if (how == 2 || how == 3) unpackLz4(from, to, size);
        else throw Refuse("the model is packed in an unknown way");
    };
    Bytes directory(plain, '\0');
    unpack(info, flags & 63, directory.data(), plain);
    Reader blocks{directory, 16, true};
    size_t count = blocks.get<uint32_t>(), total = 0;
    struct Block {
        size_t size, packed;
        unsigned how;
    };
    std::vector<Block> parts;
    for (size_t i = 0; i < count; ++i) {
        Block b{};
        b.size = blocks.get<uint32_t>(), b.packed = blocks.get<uint32_t>(), b.how = blocks.get<uint16_t>() & 63;
        total += b.size;
        if (total > MOST) throw Refuse("the model is too large for the PS4");
        parts.push_back(b);
    }
    data.resize(total);
    size_t at = 0;
    for (const Block& b : parts) unpack(in.take(b.packed), b.how, data.data() + at, b.size), at += b.size;
    std::vector<std::string_view> inner;
    for (size_t i = 0, n = blocks.get<uint32_t>(); i < n; ++i) {
        uint64_t offset = blocks.get<uint64_t>(), size = blocks.get<uint64_t>();
        blocks.at += 4;
        std::string path = blocks.word();
        if (offset > data.size() || size > data.size() - offset) throw Refuse("the model is damaged");
        std::string_view part = std::string_view(data).substr(offset, size);
        files[std::string(baseName(path))] = part;
        if (!endsWith(path, ".resS") && !endsWith(path, ".resource")) inner.push_back(part);
    }
    for (std::string_view part : inner) readObjects(part);
    for (size_t i = 0; i < list.size(); ++i) places.emplace(list[i].id, i);
}

void UnityFile::readObjects(std::string_view file) {
    Reader in{file, 8, true};
    uint32_t version = in.get<uint32_t>();
    uint64_t start = in.get<uint32_t>();
    if (version < 17 || version > 22) throw Refuse("the model was made with a version of Unity that this app does not know");
    bool big = in.get<uint8_t>();
    in.at += 3;
    if (version >= 22) in.at += 12, start = in.get<uint64_t>(), in.at += 8;
    if (big) throw Refuse("the model was not made for a PC");
    in.big = false;
    std::string made = in.word();
    major = atoi(made.c_str()), minor = made.find('.') == made.npos ? 0 : atoi(made.c_str() + made.find('.') + 1);
    in.at += 4;
    if (!in.get<uint8_t>()) throw Refuse("the model does not describe its data");
    struct Type {
        int id;
        const std::vector<TypeNode>* tree;
    };
    std::vector<Type> types;
    for (size_t i = 0, n = in.get<uint32_t>(); i < n; ++i) {
        int id = in.get<int32_t>();
        in.at += 3 + 16 + (id == SCRIPT ? 16 : 0);
        trees.push_back(readTree(in, version));
        if (version >= 21) in.take(size_t(in.get<uint32_t>()) * 4);
        types.push_back({id, &trees.back()});
    }
    for (size_t i = 0, n = in.get<uint32_t>(); i < n; ++i) {
        in.align(4);
        UnityObject o;
        o.id = in.get<int64_t>();
        uint64_t at = start + (version >= 22 ? in.get<uint64_t>() : in.get<uint32_t>());
        size_t size = in.get<uint32_t>(), type = in.get<uint32_t>();
        if (type >= types.size() || at > file.size() || size > file.size() - at) throw Refuse("the model is damaged");
        o.classId = types[type].id, o.tree = types[type].tree, o.data = file.substr(at, size);
        list.push_back(o);
    }
}

const UnityObject* UnityFile::find(int64_t id) const {
    auto at = places.find(id);
    return id && at != places.end() ? &list[at->second] : nullptr;
}
Value UnityFile::read(const UnityObject& object) const { return Fields{*object.tree, {object.data}}.read(0); }

std::string_view UnityFile::stream(const Value& where) const {
    if (where.textOr("path", "").empty()) return {};
    auto at = files.find(baseName(where.at("path").str()));
    uint64_t offset = uint64_t(where.at("offset").whole()), size = uint64_t(where.at("size").whole());
    if (at == files.end() || offset > at->second.size() || size > at->second.size() - offset) throw Refuse("the model is damaged");
    return at->second.substr(offset, size);
}

}  // namespace orb

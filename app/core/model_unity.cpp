// PC sabers, stages, notes and characters: prefabs in Unity's own files.
#include <algorithm>

#define BCDEC_STATIC
#define BCDEC_IMPLEMENTATION
#include "bcdec.h"
#include "model_parts.h"
#include "quest_notes.h"
#include "unity.h"
#include "unity_motion.h"
#include "unity_particles.h"

namespace orb {

namespace {

// ---- Unity's built-in shapes, which are not in the file ----------------------------------------

struct Corner {
    Vec at, normal;
    double u, v;
};
template <class F>
void grid(Shape& out, int nu, int nv, F f) {
    uint32_t base = uint32_t(out.pos.size()), row = uint32_t(nu) + 1;
    for (int v = 0; v <= nv; ++v)
        for (int u = 0; u <= nu; ++u) {
            Corner c = f(double(u) / nu, double(v) / nv);
            out.pos.push_back(toPoint(c.at)), out.normal.push_back(toPoint(c.normal)), out.uv.push_back({float(c.u), float(c.v)});
        }
    out.triangles.resize(1);
    for (uint32_t v = 0; v < uint32_t(nv); ++v)
        for (uint32_t u = 0; u < uint32_t(nu); ++u) {
            uint32_t a = base + v * row + u;
            for (uint32_t i : {a, a + row, a + 1, a + 1, a + row, a + row + 1}) out.triangles[0].push_back(i);
        }
}
void flat(Shape& out, const Vec& n, const Vec& a, const Vec& b, double size, double off) {
    grid(out, 1, 1, [&](double u, double v) { return Corner{plus(times(n, off), plus(times(a, 2 * u - 1), b, 2 * v - 1), size), n, u, v}; });
}
void ball(Shape& out, double stretch) {
    grid(out, 20, 13, [&](double u, double v) {  // An odd row count keeps the capsule's straight middle between two rows.
        double t = u * 2 * M_PI, p = v * M_PI;
        Vec n{std::sin(p) * std::cos(t), std::cos(p), std::sin(p) * std::sin(t)};
        return Corner{{n[0] / 2, n[1] / 2 + (v < 0.5 ? stretch : -stretch), n[2] / 2}, n, u, 1 - v};
    });
}
Shape builtIn(int64_t id) {  // By its number in "unity default resources".
    const Vec X{1, 0, 0}, Y{0, 1, 0}, Z{0, 0, 1}, mx{-1, 0, 0}, my{0, -1, 0}, mz{0, 0, -1};
    Shape s;
    if (id == 10202)
        for (auto& [n, a, b] : {std::array<Vec, 3>{X, Z, Y}, {mx, Z, Y}, {Y, X, Z}, {my, X, Z}, {Z, X, Y}, {mz, X, Y}}) flat(s, n, a, b, 0.5, 0.5);
    if (id == 10206) {
        grid(s, 20, 1, [](double u, double v) {
            double t = u * 2 * M_PI;
            return Corner{{std::cos(t) / 2, 2 * v - 1, std::sin(t) / 2}, {std::cos(t), 0, std::sin(t)}, u, v};
        });
        for (double y : {1.0, -1.0})
            grid(s, 20, 1, [y](double u, double v) {
                double c = std::cos(u * 2 * M_PI) * v / 2, d = std::sin(u * 2 * M_PI) * v / 2;
                return Corner{{c, y, d}, {0, y, 0}, 0.5 + c, 0.5 + d};
            });
    }
    if (id == 10207) ball(s, 0);
    if (id == 10208) ball(s, 0.5);
    if (id == 10209) flat(s, Y, X, Z, 5, 0);
    if (id == 10210) flat(s, mz, X, Y, 0.5, 0);
    outward(s);
    return s;
}

// ---- Shapes ------------------------------------------------------------------------------------

float half(uint16_t h) {
    float v = float(h & 0x3FF) / 1024;
    int e = h >> 10 & 31;
    v = e == 0 ? std::ldexp(v, -14) : std::ldexp(v + 1, e - 15);
    return h >> 15 ? -v : v;
}

struct Channel {
    std::string_view data;
    size_t first = 0, stride = 0, one = 0;
    int kind = 0, width = 0;  // Kinds as in Unity 2019.
    float get(size_t vertex, int c) const {
        size_t at = first + vertex * stride + size_t(c) * one;
        switch (kind) {
        case 0: return readLe<float>(data, at);
        case 1: return half(readLe<uint16_t>(data, at));
        case 2: return float(readLe<uint8_t>(data, at)) / 255;
        case 3: return std::max(-1.f, float(readLe<int8_t>(data, at)) / 127);
        case 4: return float(readLe<uint16_t>(data, at)) / 65535;
        case 5: return std::max(-1.f, float(readLe<int16_t>(data, at)) / 32767);
        case 6: return readLe<uint8_t>(data, at);
        case 7: return readLe<int8_t>(data, at);
        case 8: return readLe<uint16_t>(data, at);
        case 9: return readLe<int16_t>(data, at);
        case 10: return float(readLe<uint32_t>(data, at));
        case 11: return float(readLe<int32_t>(data, at));
        }
        throw Refuse("a shape is stored in an unknown way");
    }
};

struct Packed {  // Numbers of a compressed shape.
    std::string_view data;
    size_t count = 0;
    unsigned bits = 0;
    double from = 0, step = 0;
    explicit Packed(const Value& v) : count(size_t(v.at("m_NumItems").whole())), bits(unsigned(v.at("m_BitSize").whole())) {
        data = v.at("m_Data").str();
        if (bits > 32 || (bits && count > data.size() * 8 / bits) || count > 50'000'000) throw Refuse("a shape is damaged");
        if (v.has("m_Range")) from = v.at("m_Start").num(), step = bits ? v.at("m_Range").num() / double((uint64_t(1) << bits) - 1) : 0;
    }
    uint32_t whole(size_t i) const {
        uint64_t out = 0;
        size_t at = i * bits;
        for (unsigned done = 0; done < bits;) {
            unsigned shift = unsigned((at + done) % 8), n = std::min(bits - done, 8 - shift);
            out |= uint64_t(uint8_t(data[(at + done) / 8]) >> shift & ((1u << n) - 1)) << done;
            done += n;
        }
        return uint32_t(out);
    }
    double real(size_t i) const { return whole(i) * step + from; }
};

Shape readMesh(const UnityFile& file, const Value& mesh, std::set<std::string>& missing) {
    static constexpr size_t SIZES[] = {4, 2, 1, 1, 2, 2, 1, 1, 2, 2, 4, 4};
    Shape out;
    const Value& vertices = mesh.at("m_VertexData");
    size_t count = size_t(vertices.at("m_VertexCount").whole());
    std::string_view data = vertices.at("m_DataSize").str();
    if (const Value* where = mesh.find("m_StreamData"); where && !where->textOr("path", "").empty()) data = file.stream(*where);
    if (count > 3'000'000) throw Refuse("the model is too large for the PS4");
    if (!data.empty() && count) {
        std::vector<Channel> channels;
        std::vector<size_t> streams;
        for (const Value& c : vertices.at("m_Channels").items()) {
            Channel ch;
            int kind = int(c.at("format").whole());
            if (file.major < 2019) kind = kind < 2 ? kind : kind == 2 ? 2 : kind - 1;  // They had a colour kind of their own.
            ch.kind = kind, ch.width = int(c.at("dimension").whole()) & 15, ch.first = size_t(c.at("offset").whole());
            size_t stream = size_t(c.at("stream").whole());
            if (kind < 0 || kind > 11 || stream > 7) throw Refuse("a shape is stored in an unknown way");
            ch.one = SIZES[kind], ch.stride = stream;  // For now.
            if (streams.size() <= stream) streams.resize(stream + 1);
            streams[stream] += size_t(ch.width) * ch.one;
            channels.push_back(ch);
        }
        size_t start = 0;
        std::vector<size_t> starts;
        for (size_t s : streams) starts.push_back(start), start = (start + count * s + 15) / 16 * 16;
        for (Channel& c : channels) c.data = data, c.first += starts[c.stride], c.stride = streams[c.stride];
        auto channel = [&](size_t now, size_t before) {  // Their order changed with Unity 2018.
            size_t i = file.major >= 2018 ? now : before;
            return i < channels.size() && channels[i].width ? &channels[i] : nullptr;
        };
        auto fill = [&](auto& list, const Channel* c) {
            if (!c) return;
            list.resize(count);
            int width = std::min(c->width, int(list[0].size()));
            for (size_t v = 0; v < count; ++v)
                for (int k = 0; k < width; ++k) list[v][size_t(k)] = static_cast<std::decay_t<decltype(list[0][0])>>(c->get(v, k));
        };
        fill(out.pos, channel(0, 0)), fill(out.normal, channel(1, 1)), fill(out.uv, channel(4, 3));
        const Channel *weights = channel(12, 99), *joints = channel(13, 99);
        if (joints) {
            for (auto& j : out.joints) j.fill(0);
            fill(out.joints, joints), fill(out.weights, weights);
            if (!weights) out.weights.assign(count, {1, 0, 0, 0});
        }
    }
    if (const Value* skin = mesh.find("m_Skin"); skin && skin->text() && out.joints.empty())
        for (size_t v = 0; v < std::min(out.pos.size(), skin->str().size() / 32); ++v) {
            out.weights.push_back(readLe<std::array<float, 4>>(skin->str(), v * 32));
            out.joints.push_back(readLe<std::array<int, 4>>(skin->str(), v * 32 + 16));
        }
    // Compressed shapes.
    const Value& small = mesh.at("m_CompressedMesh");
    std::vector<uint32_t> indices;
    if (Packed p(small.at("m_Vertices")); p.count) {
        count = p.count / 3;
        if (count > 3'000'000) throw Refuse("the model is too large for the PS4");
        out.pos.resize(count);
        for (size_t v = 0; v < count; ++v)
            for (size_t k = 0; k < 3; ++k) out.pos[v][k] = float(p.real(v * 3 + k));
    }
    if (Packed p(small.at("m_UV")); p.count) {
        int64_t info = small.get("m_UVInfo").whole();
        size_t width = !info ? 2 : info & 4 ? 1 + size_t(info & 3) : 0;
        if (width && p.count >= out.pos.size() * width) {
            out.uv.assign(out.pos.size(), {});
            for (size_t v = 0; v < out.uv.size(); ++v)
                for (size_t k = 0; k < std::min<size_t>(2, width); ++k) out.uv[v][k] = float(p.real(v * width + k));
        }
    }
    if (Packed p(small.at("m_Normals")), signs(small.at("m_NormalSigns")); p.count && p.count / 2 <= signs.count) {
        out.normal.resize(p.count / 2);
        for (size_t v = 0; v < out.normal.size(); ++v) {
            double x = p.real(v * 2), y = p.real(v * 2 + 1), z = 1 - x * x - y * y;
            z = z > 0 ? std::sqrt(z) : 0;
            out.normal[v] = toPoint(unit({x, y, signs.whole(v) ? z : -z}));
        }
    }
    if (Packed w(small.at("m_Weights")), b(small.at("m_BoneIndices")); w.count) {
        out.weights.assign(out.pos.size(), {}), out.joints.assign(out.pos.size(), {});
        size_t v = 0, j = 0, next = 0;
        uint32_t sum = 0;
        for (size_t i = 0; i < w.count && v < out.pos.size() && next < b.count; ++i) {
            uint32_t weight = w.whole(i);
            out.weights[v][j] = float(weight) / 31, out.joints[v][j] = int(b.whole(next++));
            ++j, sum += weight;
            if (sum >= 31) ++v, j = 0, sum = 0;
            else if (j == 3) {  // The fourth is what is missing.
                if (next < b.count) out.weights[v][3] = float(31 - sum) / 31, out.joints[v][3] = int(b.whole(next++));
                ++v, j = 0, sum = 0;
            }
        }
    }
    const std::string& raw = mesh.at("m_IndexBuffer").str();
    size_t one = mesh.has("m_IndexFormat") && mesh.at("m_IndexFormat").whole() ? 4 : 2;
    if (Packed p(small.at("m_Triangles")); p.count) {
        indices.resize(p.count);
        for (size_t i = 0; i < p.count; ++i) indices[i] = p.whole(i);
    } else
        for (size_t i = 0; i + one <= raw.size(); i += one) indices.push_back(one == 2 ? readLe<uint16_t>(raw, i) : readLe<uint32_t>(raw, i));

    count = out.pos.size();
    for (Point& p : out.pos)
        for (float& c : p)
            if (!(std::fabs(c) < 1e6f)) throw Refuse("a shape is damaged");
    for (Uv& p : out.uv)
        for (float& c : p)
            if (!(std::fabs(c) < 1e6f)) c = 0;
    out.uv.resize(count);
    for (const Value& s : mesh.at("m_SubMeshes").items()) {
        size_t first = size_t(s.at("firstByte").whole()) / one, n = size_t(s.at("indexCount").whole());
        int64_t base = s.get("baseVertex").whole(), kind = s.at("topology").whole();
        if (first > indices.size()) first = indices.size();
        n = std::min(n, indices.size() - first);
        std::vector<uint32_t> list;
        auto add = [&](size_t i) {
            int64_t v = int64_t(indices[first + i]) + base;
            if (v < 0 || size_t(v) >= count) throw Refuse("a shape is damaged");
            list.push_back(uint32_t(v));
        };
        if (kind == 0)
            for (size_t i = 0; i < n / 3 * 3; ++i) add(i);
        else if (kind == 2)
            for (size_t i = 0; i + 3 < n; i += 4)
                for (size_t k : {0, 1, 2, 0, 2, 3}) add(i + k);
        else missing.insert("line shapes");
        out.triangles.push_back(std::move(list));
    }
    if (out.normal.size() != count) {
        std::vector<Vec> sum(count, Vec{});
        for (auto& t : out.triangles)
            for (size_t i = 0; i + 2 < t.size(); i += 3) {
                Vec a = toVec(out.pos[t[i]]), face = cross(minus(toVec(out.pos[t[i + 1]]), a), minus(toVec(out.pos[t[i + 2]]), a));
                for (size_t k = 0; k < 3; ++k) sum[t[i + k]] = plus(sum[t[i + k]], face);
            }
        out.normal.resize(count);
        for (size_t v = 0; v < count; ++v) out.normal[v] = toPoint(unit(sum[v]));
    } else
        for (Point& n : out.normal) {
            Vec v = toVec(n);
            n = toPoint(std::isfinite(dot(v, v)) ? unit(v) : Vec{0, 1, 0});
        }
    if (const Value* bind = mesh.find("m_BindPose"); bind && bind->array())
        for (const Value& b : bind->items()) {
            Mat m;
            for (size_t i = 0; i < 12; ++i) m[i] = b.members().at(i).value.num();
            out.bind.push_back(m);
        }
    return out;
}

// ---- Pictures ----------------------------------------------------------------------------------

Texture readTexture(const UnityFile& file, const Value& t, int most, size_t side = 0, size_t sides = 1) {  // `sides`: 6 for the inside of a cube.
    int w = int(t.at("m_Width").whole()), h = int(t.at("m_Height").whole()), format = int(t.at("m_TextureFormat").whole());
    int64_t levels = std::max<int64_t>(1, t.get("m_MipCount").whole());
    if (w < 1 || h < 1 || w > 16384 || h > 16384) throw Refuse("damaged");
    std::string_view data = t.at("image data").str();
    if (const Value* where = t.find("m_StreamData"); where && !where->textOr("path", "").empty()) data = file.stream(*where);
    data = data.substr(data.size() / sides * side, data.size() / sides);  // Each side has its smaller versions right behind it.
    size_t block = 0, pixel = 0;
    switch (format) {
    case 10: case 26: block = 8; break;                    // DXT1, BC4
    case 11: case 12: case 24: case 25: case 27: block = 16; break;  // DXT3, DXT5, BC6H, BC7, BC5
    case 1: case 63: pixel = 1; break;                     // Alpha8, R8
    case 2: case 7: case 13: case 62: case 9: pixel = 2; break;      // ARGB4444, RGB565, RGBA4444, RG16, R16
    case 3: pixel = 3; break;                              // RGB24
    case 4: case 5: case 14: pixel = 4; break;             // RGBA32, ARGB32, BGRA32
    case 17: pixel = 8; break;                             // RGBAHalf
    default: throw Refuse(orb::format("unknown kind %d", int(t.at("m_TextureFormat").whole())));
    }
    auto bytes = [&](int x, int y) { return block ? size_t((x + 3) / 4) * size_t((y + 3) / 4) * block : size_t(x) * size_t(y) * pixel; };
    size_t at = 0;
    for (; levels > 1 && std::max(w, h) / 2 >= most; --levels) at += bytes(w, h), w = std::max(1, w / 2), h = std::max(1, h / 2);  // Smaller versions come right after it.
    if (at > data.size() || data.size() - at < bytes(w, h) || size_t(w) * size_t(h) > 64 << 20) throw Refuse("damaged");
    auto* in = reinterpret_cast<const uint8_t*>(data.data()) + at;
    Texture out{w, h, std::vector<uint8_t>(size_t(w) * size_t(h) * 4, 255)};
    auto to = [&](int x, int y) { return &out.rgba[(size_t(h - 1 - y) * size_t(w) + size_t(x)) * 4]; };  // Unity starts at the bottom.
    if (block) {
        for (int y = 0; y < h; y += 4)
            for (int x = 0; x < w; x += 4, in += block) {
                uint8_t px[64];
                float light[48];
                memset(px, 255, sizeof px);
                int width = 4;
                if (format == 10) bcdec_bc1(in, px, 16);
                else if (format == 11) bcdec_bc2(in, px, 16);
                else if (format == 12) bcdec_bc3(in, px, 16);
                else if (format == 25) bcdec_bc7(in, px, 16);
                else if (format == 26) bcdec_bc4(in, px, 4), width = 1;
                else if (format == 27) bcdec_bc5(in, px, 8), width = 2;
                else {
                    bcdec_bc6h_float(in, light, 12, 0), width = 3;
                    for (int i = 0; i < 48; ++i) px[i] = uint8_t(std::clamp(light[i], 0.f, 1.f) * 255 + 0.5f);
                }
                for (int b = 0; b < 4 && y + b < h; ++b)
                    for (int a = 0; a < 4 && x + a < w; ++a) {
                        uint8_t* p = to(x + a, y + b);
                        if (width < 4) p[0] = p[1] = p[2] = 0;
                        memcpy(p, px + (b * 4 + a) * width, size_t(width));
                    }
            }
        return out;
    }
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x, in += pixel) {
            uint8_t* p = to(x, y);
            unsigned v = pixel == 2 ? unsigned(in[0] | in[1] << 8) : 0;
            auto nibble = [&](int shift) { return uint8_t((v >> shift & 15) * 17); };
            switch (format) {
            case 1: p[0] = p[1] = p[2] = 0, p[3] = in[0]; break;
            case 63: p[0] = in[0], p[1] = p[2] = 0; break;
            case 9: p[0] = in[1], p[1] = p[2] = 0; break;
            case 62: p[0] = in[0], p[1] = in[1], p[2] = 0; break;
            case 2: p[3] = nibble(12), p[0] = nibble(8), p[1] = nibble(4), p[2] = nibble(0); break;
            case 13: p[0] = nibble(12), p[1] = nibble(8), p[2] = nibble(4), p[3] = nibble(0); break;
            case 7: p[0] = uint8_t((v >> 11) * 255 / 31), p[1] = uint8_t((v >> 5 & 63) * 255 / 63), p[2] = uint8_t((v & 31) * 255 / 31); break;
            case 3: case 4: memcpy(p, in, pixel); break;
            case 5: p[3] = in[0], memcpy(p, in + 1, 3); break;
            case 14: p[0] = in[2], p[1] = in[1], p[2] = in[0], p[3] = in[3]; break;
            case 17:
                for (int c = 0; c < 4; ++c) p[c] = uint8_t(std::clamp(half(uint16_t(in[c * 2] | in[c * 2 + 1] << 8)), 0.f, 1.f) * 255 + 0.5f);
            }
        }
    return out;
}

// ---- Prefabs -----------------------------------------------------------------------------------

constexpr const char* HIDE[] = {"hideHighway", "hideTowers", "hideDefaultPlatform", "hideEQVisualizer", "hideSmallRings", "hideBigRings",
                                "hideBackColumns", "hideBackLasers", "hideDoubleColorLasers", "hideRotatingLasers", "hideTrackLights"};
// Names of a material's own picture, in lower case and best first. Then come pictures that are no more than a pattern.
constexpr const char* MAIN_TEXTURE[] = {"_maintex", "_tex", "_difftex", "_maintexture", "_mainimage", "_basetexture", "_basemap", "_albedo", "_albedomap", "_colortex", "_texture", "_alphatexture",
                                        "_alphatex", "_texturemap", "_backgroundtexture", "_screenspace", "_starmaptex", "_cosmicfieldtex", "_texture1", "_texture2", "_glowmap", "_glowtex"};
// Which of our bones Unity's human bones are, in the order of its avatar files.
constexpr int HUMAN[] = {HIPS, THIGH, R_THIGH, CALF, R_CALF, FOOT, R_FOOT, SPINE, CHEST, CHEST, NECK, HEAD, SHOULDER, R_SHOULDER, ARM, R_ARM, FOREARM, R_FOREARM, HAND, R_HAND};

// What the shiny shaders of notes and sabers do: their own colour in the light of one lamp, and a picture of the surroundings that they mirror.
// The PS4 has neither, so both are worked out here for every point, as the player sees them.
struct Shine {
    double ambient = 0, metal = 0;
    std::optional<Vec> lamp;                    // Where its light comes from.
    std::array<double, 3> own{1, 1, 1}, on{1, 1, 1};  // Its own colour, and about what that is multiplied with.
    int64_t around = 0;                         // The picture of the surroundings. 0: none.
    bool grey = false;                          // Only its red counts.
    double power = 1;
    std::array<double, 3> bright{1, 1, 1};      // The colour of the mirrored light.
    int layer = -1;                             // The material that adds it.
};
struct Look {
    std::optional<Shine> shine;
    Material layer;  // Of what it mirrors.
    double ambient = -1;  // A lit shader can also glow. Negative keeps the ordinary matte/unlit rule.
    Material m{BSM_MATTE, -1, 0, 0, 0, {0.5, 0.5, 0.5, 1}};
    unsigned cull = 0;
    Uv scale{1, 1}, offset{0, 0};
    double from = 1, into = 0;  // How it is mixed with what is behind it, in Unity's numbers.
    bool twice = false, bends = false;  // `bends`: it only distorts what is behind it.
    bool unknown = false;               // Nothing in the file says what it looks like.
};
using Named = std::map<std::string, const Value*, std::less<>>;
Named named(const Value& list) {
    Named out;
    for (const Value& pair : list.items()) out[pair.items()[0].str()] = &pair.items()[1];
    return out;
}
const Value* pick(const Named& from, std::string_view name) {
    auto at = from.find(name);
    return at == from.end() ? nullptr : at->second;
}

struct Prefab {
    Model& model;
    UnityFile file;
    std::unordered_map<int64_t, Value> known;
    std::unordered_map<int64_t, std::string> scripts;
    std::map<std::pair<int64_t, int64_t>, std::optional<Shape>> shapes;
    struct Used {
        int number;  // Below 0: not drawn.
        Uv scale, offset;
        double ambient;
        std::optional<Shine> shine;
    };
    std::map<std::tuple<int64_t, int64_t, bool>, Used> materials;
    // What moves: the clips by their object, what plays on which part, and every part with something moving in it.
    std::map<int64_t, std::unique_ptr<Clip>> clips;
    struct Playing {
        const Clip* clip;
        uint32_t part;
        double speed;
        bool again;
    };
    std::map<int64_t, Playing> playing;
    std::set<int64_t> movable, animated;  // `animated`: what has an Animator, whatever it plays.
    std::map<int64_t, size_t> baked;      // Parts with the same movement share their keys.
    std::vector<Movement> movements;      // `first` of a node is a place in here until the end.
    size_t steps = 0;

    Prefab(Model& m, std::string_view data) : model(m), file(data) {}

    // Fields of small objects are read only once.
    const Value* read(int64_t id) {
        const UnityObject* o = file.find(id);
        if (!o) return nullptr;
        auto [at, fresh] = known.try_emplace(id);
        if (fresh) at->second = file.read(*o);
        return &at->second;
    }
    static int64_t target(const Value* pointer) { return !pointer || pointer->get("m_FileID").whole() ? 0 : pointer->get("m_PathID").whole(); }
    const Value* get(const Value* pointer) { return read(target(pointer)); }

    using Components = std::map<int, std::vector<int64_t>>;
    Components components(const Value& object) {
        Components out;
        for (const Value& c : object.at("m_Component").items()) {
            int64_t id = target(c.object() ? c.find("component") : c.array() && c.items().size() > 1 ? &c.items()[1] : nullptr);
            if (const UnityObject* o = file.find(id)) out[o->classId].push_back(id);
        }
        return out;
    }
    int64_t transformOf(const Components& c) {
        for (int kind : {TRANSFORM, RECT_TRANSFORM})
            if (auto at = c.find(kind); at != c.end()) return at->second[0];
        throw Refuse("a part has no place");
    }
    static Mat local(const Value& t, bool placed = false) {
        auto vec = [&](const char* name) { const Value& v = t.at(name); return Vec{v.at("x").num(), v.at("y").num(), v.at("z").num()}; };
        const Value& q = t.at("m_LocalRotation");
        if (placed) return trs({0, 0, 0}, {0, 0, 0, 1}, vec("m_LocalScale"));
        return trs(vec("m_LocalPosition"), {q.at("x").num(), q.at("y").num(), q.at("z").num(), q.at("w").num()}, vec("m_LocalScale"));
    }
    std::string objectName(const Value& transform) {
        const Value* o = get(transform.find("m_GameObject"));
        return o ? o->textOr("m_Name", "") : "";
    }
    // Name of a mod's script, or empty.
    const std::string& script(int64_t id) {
        auto [at, fresh] = scripts.try_emplace(id);
        if (fresh)
            try {
                const Value* v = read(id);
                if (const Value* s = v ? get(v->find("m_Script")) : nullptr) at->second = s->textOr("m_ClassName", "");
            } catch (const Refuse&) {  // One that this app cannot read does not matter.
            }
        return at->second;
    }
    void step(int depth) {
        if (++steps > 100'000 || depth > 250) throw Refuse("the model has too many parts for the PS4");
    }

    const Shape* shape(const Value* pointer) {
        if (!pointer) return nullptr;
        std::pair key{pointer->get("m_FileID").whole(), pointer->get("m_PathID").whole()};
        auto [at, fresh] = shapes.try_emplace(key);
        if (fresh) {
            if (key.first) {
                Shape s = builtIn(key.second);
                if (!s.pos.empty()) at->second = std::move(s);
            } else if (const UnityObject* o = file.find(key.second); o && o->classId == 43) {
                Shape s = readMesh(file, file.read(*o), model.missing);
                if (!s.pos.empty()) at->second = std::move(s);
            }
        }
        return at->second ? &*at->second : nullptr;
    }

    // What a PC shader does to its picture that the game's own does not.
    struct Paint {
        bool solid = false;    // Has no clear places.
        bool pattern = false;  // How bright it is says how much there is to see.
        double gain = 1;       // How much brighter it gets.
        double glow = 0;       // The share of plain colour in it, for surfaces with glowing edges.
        bool grey = false;     // Its own colours do not count.
        int64_t mask = 0;      // A second picture that says where there is something to see.
        bool operator<(const Paint& o) const { return std::tie(solid, pattern, gain, glow, grey, mask) < std::tie(o.solid, o.pattern, o.gain, o.glow, o.grey, o.mask); }
        void operator()(Texture& t) const {
            for (size_t i = 0; grey && i + 3 < t.rgba.size(); i += 4) t.rgba[i] = t.rgba[i + 1] = t.rgba[i + 2] = std::max({t.rgba[i], t.rgba[i + 1], t.rgba[i + 2]});
            if (!pattern && gain == 1 && glow == 0) return;
            for (size_t i = 0; i + 3 < t.rgba.size(); i += 4) {
                uint8_t* p = &t.rgba[i];
                const double most = std::max({p[0], p[1], p[2]}), lit = std::min(255.0, most * gain), more = most > 0 ? (pattern ? 255 : lit) / most : 0;
                for (size_t c = 0; c < 3; ++c) p[c] = uint8_t(std::min(255.0, 255 * glow + p[c] * more * (1 - glow)));
                if (pattern) p[3] = uint8_t(lit);
            }
        }
    };
    std::map<std::pair<int64_t, Paint>, int> textures;
    int texture(int64_t id, const Paint& paint) {
        auto [at, fresh] = textures.try_emplace({id, paint}, -1);
        const UnityObject* o = file.find(id);
        if (fresh && o && o->classId == TEXTURE) try {
                Texture t = readTexture(file, file.read(*o), model.side());
                paint(t);
                if (const UnityObject* second = paint.mask ? file.find(paint.mask) : nullptr; second && second->classId == TEXTURE) {
                    const Texture mask = fitPicture(readTexture(file, file.read(*second), model.side()), t.width, t.height);
                    for (size_t i = 0; i + 3 < t.rgba.size(); i += 4)
                        t.rgba[i + 3] = uint8_t(t.rgba[i + 3] * std::max({mask.rgba[i], mask.rgba[i + 1], mask.rgba[i + 2]}) / 255 * mask.rgba[i + 3] / 255);
                }
                at->second = model.picture(std::move(t), paint.solid);
            } catch (const Refuse& e) {
                model.missing.insert(std::string("a picture (") + e.what() + ")");
            }
        return at->second;
    }

    static std::array<double, 4> rgba(const Value& c) { return {c.at("r").num(), c.at("g").num(), c.at("b").num(), c.at("a").num()}; }

    void readMaterial(int64_t id, Look& look, bool clear = false) {  // `clear`: of particles, which are never solid.
        const Value& v = *read(id);
        const Value& saved = v.at("m_SavedProperties");
        Named floats = named(saved.at("m_Floats")), colors = named(saved.at("m_Colors")), tex = named(saved.at("m_TexEnvs"));
        auto number = [&](std::string_view key, double fallback) { const Value* f = pick(floats, key); return f ? f->num() : fallback; };
        std::string shader;
        std::set<std::string, std::less<>> props;
        bool hasShader = false;
        double into = 0;
        try {
            if (const Value* s = get(v.find("m_Shader"))) {
                const Value& form = s->at("m_ParsedForm");
                shader = lower(form.at("m_Name").str());
                look.bends = shader.find("distort") != shader.npos;
                for (const Value& p : form.at("m_PropInfo").at("m_Props").items()) props.insert(p.at("m_Name").str());
                hasShader = true;
                const Array& subs = form.at("m_SubShaders").items();
                if (!subs.empty() && !subs[0].at("m_Passes").items().empty()) {
                    const Value& state = subs[0].at("m_Passes").items()[0].at("m_State");
                    auto value = [&](const Value& f) { return number(f.at("name").str(), f.at("val").num()); };
                    into = value(state.at("rtBlend0").at("destBlend")), look.from = value(state.at("rtBlend0").at("srcBlend"));
                    look.cull = unsigned(std::clamp(value(state.at("culling")), 0.0, 3.0));  // 0: both sides, 1: only the back, 2: only the front.
                }
            }
        } catch (const Malformed&) {  // A kind of shader that says nothing about itself.
        }
        auto has = [&](std::string_view key) { return !hasShader || props.count(key); };  // A file keeps values of shaders used before.
        auto on = [&](std::string_view key) { return has(key) ? number(key, 0) : 0; };
        const Value* color = has("_Color") ? pick(colors, "_Color") : nullptr;
        if (!color && (color = pick(colors, "_TintColor"))) look.twice = true;
        const bool skin = model.kind == NOTES || model.kind == SABER;
        const bool complete = shader == "beatsaber p/complete" || (skin && startsWith(shader, "beatsaber p/complete ("));
        const bool tach = skin && shader == "beatsaber tach/complete", uber = skin && shader == "beatsaber/uber";
        const char* base = complete ? "_Diff" : tach ? "_DiffCol" : uber ? "_AlbedoColor" : nullptr;
        const Value* diffuse = base && has(base) ? pick(colors, base) : nullptr;
        const bool named = diffuse || color || !hasShader;
        for (auto& [key, value] : colors)  // Such as _CloudColor or _Color0.
            if (!color && has(key) && lower(key).find("color") != key.npos) color = value;
        look.into = has("_DstBlend") && pick(floats, "_DstBlend") ? number("_DstBlend", 0) : into;
        // The colouring rule of the PC mods: _CustomColors decides. Without it, anything that glows takes the saber's colour.
        Material& m = look.m;
        if (model.kind == NOTES) m.custom = tinted && has("_Color");  // Descriptor, per-object opt-out and bombs.
        else if (pick(floats, "_CustomColors") && has("_CustomColors")) m.custom = on("_CustomColors") > 0;
        else m.custom = on("_Glow") > 0 || on("_Bloom") > 0;
        m.glow = std::clamp(on("_Glow"), 0.0, 1.0);
        m.color = color ? shown(rgba(*color)) : WHITE;
        const bool shiny = skin && (complete || tach) && diffuse && into == 0 && !clear;
        if (shiny) {
            // Their _Glow does nothing. How much they glow is in the opacity of their colours.
            auto part = [&](const char* key) { const double share = has(key) ? number(key, 1) : 1; return std::isfinite(share) ? std::clamp(share, 0.0, 1.0) : 1; };
            // How much of the player's colour, or of _Color, there is in a layer.
            auto dye = [&](Material& to, double live) {
                if (live <= 0) to.custom = 0;
                if (to.custom) to.custom |= unsigned(std::round(255 * (1 - live))) << BSM_FIXED_SHIFT;
                const auto tint = color ? shown(rgba(*color)) : WHITE;
                for (size_t i = 0; i < 3; ++i) to.color[i] = to.custom ? 1 : 1 - live + tint[i] * live;
                to.color[3] = 1;
            };
            Shine& how = look.shine.emplace();
            const auto own = rgba(*diffuse);
            const double live = part(complete ? "_CustomDiff" : "_DiffAuto"), more = tach ? 1 + live : 1;  // This one makes the colour up to twice as bright.
            const double glow = complete ? own[3] : number("_DiffAlpha", 0);
            Material layer{BSM_ADD, -1, m.custom, 0, 0, WHITE};
            dye(m, live);
            m.glow = std::isfinite(glow) && glow >= 0.05 ? std::min(glow, 1.0) : 0;
            for (size_t i = 0; i < 3; ++i) how.own[i] = std::clamp(own[i] * more, 0.0, 1.0), how.on[i] = m.custom ? 1 - 0.2 * live : m.color[i];
            how.ambient = std::clamp(on("_Ambient"), 0.0, 4.0), how.metal = tach ? std::clamp(on("_Metl"), 0.0, 0.95) : 0;
            if (const Value* lamp = has("_LightDir") ? pick(colors, "_LightDir") : nullptr) {
                const auto from = rgba(*lamp);
                if (const Vec there{-from[0], -from[1], -from[2]}; dot(there, there) > 1e-9 && std::isfinite(dot(there, there))) how.lamp = unit(there);
            }
            const char* cube = complete ? "_Cube" : "_CubeMap";
            const Value *map = has(cube) ? pick(tex, cube) : nullptr, *bright = pick(colors, complete ? "_SpecColor" : "_SpecCol");
            if (map && bright && file.find(target(map->find("m_Texture")))) {
                const auto light = rgba(*bright);
                const double mixed = part(complete ? "_CustomSpec" : "_SpecAuto"), twice = tach ? 1 + mixed : 1, shines = complete ? light[3] : number("_SpecAlpha", 0);
                how.around = target(map->find("m_Texture")), how.grey = complete, how.power = std::clamp(number("_SpecAmount", 1), 0.0, 100.0);
                for (size_t i = 0; i < 3; ++i) how.bright[i] = std::isfinite(light[i]) ? std::max(0.0, 2 * light[i] * twice) : 0;
                dye(layer, mixed);
                layer.glow = shines >= 0.5;
                look.layer = layer;
            }
        } else if (diffuse) {
            // Complete blends a fixed diffuse colour and _Color. Only _Color is replaced at play time.
            // Uber uses its albedo for fixed surfaces. The diffuse fourth component isn't opacity.
            const auto tint = shown(rgba(*diffuse));
            const char* mix = complete ? "_CustomDiff" : tach ? "_DiffAuto" : "_CustomColorsAlbedo";
            if (skin && (uber || (has(mix) && pick(floats, mix)))) {
                const double amount = has(mix) ? number(mix, 1) : 1;
                const double live = (uber && !m.custom) || !std::isfinite(amount) ? 0 : std::clamp(amount, 0.0, 1.0);
                if (!live) m.custom = 0;
                if (m.custom) m.custom |= unsigned(std::round(255 * (1 - live))) << BSM_FIXED_SHIFT;
                for (size_t i = 0; i < 3; ++i) m.color[i] = m.custom ? tint[i] : tint[i] * (1 - live) + m.color[i] * live;
            } else {
                for (size_t i = 0; i < 3; ++i) m.color[i] *= tint[i];
            }
        }
        if (into == 1) m.kind = BSM_ADD;
        else if (into != 0) m.kind = BSM_BLEND;
        else if (m.glow > 0 || shader.find("unlit") != shader.npos) m.kind = BSM_GLOW;
        const bool cutout = shader.find("cutout") != shader.npos || on("_Mode") == 1;
        bool solid = !clear && (m.kind == BSM_MATTE || m.kind == BSM_GLOW);
        if (!shiny && skin && solid && (complete || tach || shader == "beatsaber/lit glow") && has("_Ambient"))
            look.ambient = std::clamp(on("_Ambient"), 0.0, 1.0);
        if (model.kind == CHARACTER) m.custom = 0;
        for (const char* name : MAIN_TEXTURE) {
            if (shiny && strcmp(name, "_difftex")) continue;
            if ((!strcmp(name, "_starmaptex") && has("_StarMapIntensity") && number("_StarMapIntensity", 1) <= 0) ||
                (!strcmp(name, "_cosmicfieldtex") && has("_CosmicFieldIntensity") && number("_CosmicFieldIntensity", 1) <= 0) ||
                (!strcmp(name, "_maintexture") && has("_MainTextureIntensity") && number("_MainTextureIntensity", 1) <= 0)) continue;
            const Value* t = nullptr;
            for (auto& [key, value] : tex)
                if (lower(key) == name && has(key) && target(value->find("m_Texture"))) t = value;
            if (!t) continue;
            const int64_t picture = target(t->find("m_Texture"));
            // The game's shader cannot cut holes. What has some is mixed with what is behind it instead.
            if (solid && cutout && holes(picture)) m.kind = BSM_BLEND, solid = false;
            // Pictures of fire and trails are often black where there is nothing, and have no transparency of their own.
            Paint paint{solid};
            const bool diffuseMap = skin && (!strcmp(name, "_difftex") || !strcmp(name, "_basemap") || !strcmp(name, "_albedo") || !strcmp(name, "_albedomap"));
            const bool effect = !diffuseMap && strcmp(name, "_maintex") && strcmp(name, "_tex") && !holes(picture);
            paint.pattern = effect && m.kind == BSM_BLEND;
            if (effect && m.custom)
                for (const char* more : {"_ColorIntensity", "_Colorintensity", "_Colorintesity", "_ColourIntensity", "_ColorGlow", "_Brightness", "_Colorbrightness", "_OverallIntensity", "_Opacity"})
                    if (const double by = on(more); by > 0) paint.gain *= by;
            paint.gain = std::clamp(paint.gain, 1.0, 6.0);
            if (effect && solid && m.custom && (strcmp(name, "_maintexture") || shader.find("fresnel") != shader.npos)) paint.glow = 0.5;
            paint.grey = on("_DesaturateTexture") > 0;
            if (const Value* mask = effect && !solid ? pick(tex, "_FadeMask") : nullptr; mask && has("_FadeMask")) paint.mask = target(mask->find("m_Texture"));
            m.tex = texture(picture, paint);
            if (m.tex < 0) continue;
            const Value *light = pick(tex, "_EmissionMap"), *bright = pick(colors, "_EmissionColor");
            if (!light) light = pick(tex, "_EmissionMask");
            if (model.kind == CHARACTER && light && bright && target(light->find("m_Texture"))) lit(m, target(light->find("m_Texture")), rgba(*bright));
            look.scale = {float(t->at("m_Scale").at("x").num()), float(t->at("m_Scale").at("y").num())};
            look.offset = {float(t->at("m_Offset").at("x").num()), float(t->at("m_Offset").at("y").num())};
            for (float* f : {&look.scale[0], &look.scale[1], &look.offset[0], &look.offset[1]})
                if (!(std::fabs(*f) < 1e4f)) *f = 1;
            break;
        }
        for (auto& [key, value] : tex)  // The picture of a shiny ball, which is all that such a surface shows. Its middle colour comes closest.
            if (std::string name = lower(key); name.find("matcap") != name.npos && has(key))
                if (int ball = texture(target(value->find("m_Texture")), {true}); ball >= 0) {
                    const std::array<double, 3> tint = middle(model.pictures[size_t(ball)]);
                    for (size_t c = 0; c < 3; ++c) m.color[c] *= tint[c];
                    break;
                }
        if (!solid && !clear) m.color[3] *= edges(has, number, shader);
        // Names that CustomPlatforms knows. Stages use them to ask for the game's own materials.
        if (const std::string own = v.textOr("m_Name", ""); model.kind == STAGE && !clear) {
            if (own == "_dark_replace") m = {BSM_MATTE, -1, BSM_GAME_DARK, 0, 0, {0.03, 0.03, 0.035, 1}};
            if (own == "_glow_replace") m = {BSM_GLOW, -1, 0, 0, 1, m.color};
            if (own == "_transparent_glow_replace") m = {BSM_ADD, -1, 0, 0, 1, m.color};
        }
        // What a shader makes up by itself, such as a sky, would only be a plain colour here.
        look.unknown = hasShader && m.tex < 0 && !named && (solid || shader.find("raymarching/") != shader.npos) && shader.find("standard") == shader.npos;
    }
    // Colours can be brighter than white. All parts get darker together then, because the hue would change otherwise.
    static std::array<double, 4> shown(std::array<double, 4> c) {
        const double most = std::max({c[0], c[1], c[2], 1.0});
        for (size_t i = 0; i < 3; ++i) c[i] = std::clamp(c[i] / most, 0.0, 1.0);
        c[3] = std::clamp(c[3], 0.0, 1.0);
        return c;
    }
    // How much of a surface that only shows at its edges is visible on average. 1 for all others.
    template <class Has, class Number>
    static double edges(const Has& has, const Number& number, const std::string& shader) {
        if (shader.find("fresnel") == shader.npos && !(has("_FresnelPower") && number("_Fresnel", 1) > 0)) return 1;
        const double power = std::fabs(number(has("_FresnelPower") ? "_FresnelPower" : "_Power", 2)), scale = has("_FresnelScale") ? number("_FresnelScale", 1) : 1;
        const double seen = (has("_FresnelBias") ? number("_FresnelBias", 0) : 0) + scale * 2 / ((power + 1) * (power + 2));  // Of a ball.
        return std::isfinite(seen) ? std::clamp(seen, 0.35, 1.0) : 1;
    }
    static std::array<double, 3> middle(const Texture& t) {
        std::array<double, 3> sum{};
        for (size_t i = 0; i < t.rgba.size(); ++i)
            if (i % 4 < 3) sum[i % 4] += t.rgba[i];
        for (double& c : sum) c /= 255.0 * double(std::max<size_t>(1, t.rgba.size() / 4));
        return sum;
    }
    // Does this picture have clear places?
    bool holes(int64_t id) {
        auto [at, fresh] = open_.try_emplace(id, false);
        if (int n = fresh ? texture(id, {}) : -1; n >= 0) {
            const Texture& t = model.pictures[size_t(n)];
            size_t open = 0;
            for (size_t i = 3; i < t.rgba.size(); i += 4) open += t.rgba[i] < 128;
            at->second = open * 4 * 100 > t.rgba.size();
        }
        return at->second;
    }
    std::map<int64_t, bool> open_;

    // Paints the glowing parts of a character, which are a second picture, into the first.
    void lit(Material& m, int64_t id, const std::array<double, 4>& bright) {
        if (!(std::max({bright[0], bright[1], bright[2]}) > 0)) return;
        int glow = texture(id, {true});
        if (glow < 0) return;
        Texture out = model.pictures[size_t(m.tex)];
        Texture light = fitPicture(model.pictures[size_t(glow)], out.width, out.height);
        for (size_t i = 0; i < out.rgba.size(); ++i)
            if (size_t c = i % 4; c < 3) out.rgba[i] = uint8_t(std::min(255.0, out.rgba[i] * std::min(1.0, m.color[c]) + light.rgba[i] * std::clamp(bright[c], 0.0, 1.0) + 0.5));
        m.tex = model.picture(std::move(out), false);
        m.color = {1, 1, 1, m.color[3]};
    }

    // The song's light plus 1, or 0 for a light that never changes.
    static unsigned lightNumber(const Value& light) { int64_t n = light.get("lightsID").whole(); return n > 0 && n < 1000 ? unsigned(n) + 1 : 0; }
    static std::array<double, 4> bounded(std::array<double, 4> c) {
        for (double& x : c) x = std::isfinite(x) ? std::clamp(x, 0.0, 100.0) : 0;
        return c;
    }

    const Used& material(const Value& pointer, const Value* light) {
        int64_t id = target(&pointer);
        auto [at, fresh] = materials.try_emplace({id, light ? light->get("lightsID").whole() : INT64_MIN, tinted});
        if (fresh) {
            Look look;
            if (file.find(id)) readMaterial(id, look);
            if (light) {  // A mesh with a TubeLight on it is one glowing colour that follows the song's lights.
                auto c = bounded(rgba(light->at("color")));
                look.m = {BSM_GLOW, -1, 0, lightNumber(*light), 1, {c[0], c[1], c[2], 1}};
            }
            look.m.custom |= look.cull << 4;
            if (look.unknown && !light) model.missing.insert("parts that a special shader draws");
            if (light) look.shine.reset();
            if (look.shine && look.shine->around)
                if (const int picture = mirrored(*look.shine); picture >= 0) {
                    look.layer.custom |= look.cull << 4, look.layer.tex = picture;
                    look.shine->layer = model.material(look.layer);
                }
            at->second = {look.unknown && !light ? -1 : model.material(look.m), look.scale, look.offset, look.ambient, look.shine};
        }
        return at->second;
    }

    // ---- Shiny surfaces

    using Around = std::array<Texture, 6>;
    // What is to be seen in that direction, from 0 to 1.
    static std::array<double, 3> seen(const Around& sides, const Vec& way) {
        const size_t side = sideOf(way);
        const auto [across, down] = onSide(side, way);
        const Texture& t = sides[side];
        // The first row in the file is the top one, and readTexture has turned it over.
        const double x = std::clamp((across + 1) / 2 * t.width - 0.5, 0.0, t.width - 1.0), y = std::clamp((1 - down) / 2 * t.height - 0.5, 0.0, t.height - 1.0);
        const int left = int(x), top = int(y);
        std::array<double, 3> out{};
        for (int b = 0; b < 2; ++b)
            for (int a = 0; a < 2; ++a) {
                const uint8_t* p = &t.rgba[size_t(std::min(top + b, t.height - 1) * t.width + std::min(left + a, t.width - 1)) * 4];
                for (size_t i = 0; i < 3; ++i) out[i] += p[i] / 255.0 * (a ? x - left : 1 - x + left) * (b ? y - top : 1 - y + top);
            }
        return out;
    }
    // The six sides are right, left, top, bottom, front and back. A place on one goes from -1 to 1.
    static size_t sideOf(const Vec& way) {
        const Vec a{std::fabs(way[0]), std::fabs(way[1]), std::fabs(way[2])};
        const size_t axis = a[0] >= a[1] && a[0] >= a[2] ? 0 : a[1] >= a[2] ? 1 : 2;
        return axis * 2 + (way[axis] < 0);
    }
    static std::pair<double, double> onSide(size_t side, const Vec& way) {
        const double most = std::max(side % 2 ? -way[side / 2] : way[side / 2], 1e-3), turn = side % 2 ? -1 : 1;
        if (side / 2 == 0) return {-turn * way[2] / most, -way[1] / most};
        if (side / 2 == 1) return {way[0] / most, turn * way[2] / most};
        return {turn * way[0] / most, -way[1] / most};
    }
    static Vec wayOf(size_t side, double across, double down) {
        const double turn = side % 2 ? -1 : 1;
        if (side / 2 == 0) return {turn, -down, -turn * across};
        if (side / 2 == 1) return {across, turn, turn * down};
        return {turn * across, -down, turn};
    }
    // All six sides in one picture, as bright as the surface mirrors them. Each shows a bit of its neighbours, for triangles that reach over the edge.
    // The flat front of a note mirrors only what is around the middle of a side, so that gets most of the room.
    static constexpr double WIDER = 1.4, ROOM = 0.3;
    double packed(double x) const { return model.kind == NOTES ? x / (std::fabs(x) + ROOM) * (WIDER + ROOM) / WIDER : x / WIDER; }  // To between -1 and 1.
    double unpacked(double x) const { return model.kind == NOTES ? ROOM * x / ((WIDER + ROOM) / WIDER - std::fabs(x)) : x * WIDER; }
    std::map<std::tuple<int64_t, bool, double, std::array<double, 3>>, int> mirrors;
    int mirrored(const Shine& how) {
        auto [at, fresh] = mirrors.try_emplace({how.around, how.grey, how.power, how.bright}, -1);
        const UnityObject* o = file.find(how.around);
        if (!fresh || !o || o->classId != CUBE) return at->second;
        Around sides;
        try {
            const Value v = file.read(*o);
            for (size_t i = 0; i < 6; ++i) sides[i] = readTexture(file, v, 1024, i, 6);
        } catch (const Refuse& e) {
            model.missing.insert(std::string("a picture (") + e.what() + ")");
            return -1;
        }
        const int size = std::clamp(int(sides[0].width * WIDER * (model.kind == NOTES ? 2 : 1)), 16, 340);
        Texture out{size * 3, size * 2, std::vector<uint8_t>(size_t(size) * size_t(size) * 24)};
        for (size_t side = 0; side < 6; ++side)
            for (int y = 0; y < size; ++y)
                for (int x = 0; x < size; ++x) {
                    std::array<double, 3> c = seen(sides, wayOf(side, unpacked((x + 0.5) / size * 2 - 1), unpacked((y + 0.5) / size * 2 - 1)));
                    if (how.grey) c[1] = c[2] = c[0];
                    for (size_t i = 0; i < 3; ++i) c[i] = std::clamp(std::pow(c[i], how.power) * how.bright[i], 0.0, 1.0);
                    // The opacity is how much it glows, and the game multiplies the colour by it.
                    const double open = std::max({c[0], c[1], c[2]});
                    for (double& one : c) one = open > 0 ? one / open : 0;
                    const Color color = toColor(c[0], c[1], c[2], open);
                    std::copy(color.begin(), color.end(), &out.rgba[(size_t(int(side / 3) * size + y) * size_t(out.width) + size_t(int(side % 3) * size + x)) * 4]);
                }
        if (model.pictures.size() >= 400) throw Refuse("the model has too many pictures");
        model.pictures.push_back(std::move(out));
        return at->second = int(model.pictures.size()) - 1;
    }
    // Cuts long edges in half until every point is close enough to the next one to show what the surface mirrors.
    static void finer(Part& p, float most) {
        for (int round = 0; round < 6 && p.pos.size() < 6000; ++round) {
            std::map<std::pair<uint32_t, uint32_t>, uint32_t> halves;
            auto half = [&](uint32_t a, uint32_t b) {
                const Vec from = toVec(p.pos[a]), to = toVec(p.pos[b]), way = minus(to, from);
                if (dot(way, way) <= double(most) * most) return UINT32_MAX;
                auto [at, fresh] = halves.try_emplace(std::minmax(a, b), uint32_t(p.pos.size()));
                if (fresh) {
                    p.pos.push_back(toPoint(plus(from, way, 0.5))), p.normal.push_back(toPoint(unit(plus(toVec(p.normal[a]), toVec(p.normal[b])))));
                    const Uv one = p.uv[a], two = p.uv[b];
                    p.uv.push_back({(one[0] + two[0]) / 2, (one[1] + two[1]) / 2});
                }
                return at->second;
            };
            std::vector<uint32_t> out;
            for (size_t k = 0; k + 2 < p.triangles.size(); k += 3) {
                std::array<uint32_t, 3> v{p.triangles[k], p.triangles[k + 1], p.triangles[k + 2]}, h{};
                for (size_t i = 0; i < 3; ++i) h[i] = half(v[i], v[(i + 1) % 3]);
                const auto cut = std::count_if(h.begin(), h.end(), [](uint32_t x) { return x != UINT32_MAX; });
                auto put = [&](uint32_t a, uint32_t b, uint32_t c) { out.insert(out.end(), {a, b, c}); };
                for (size_t i = 0; i < 3; ++i) {  // Turned until the cut edges come first.
                    const bool ready = cut == 0 || cut == 3 || (cut == 1 && h[0] != UINT32_MAX) || (cut == 2 && h[2] == UINT32_MAX);
                    if (ready) break;
                    std::rotate(v.begin(), v.begin() + 1, v.end()), std::rotate(h.begin(), h.begin() + 1, h.end());
                }
                if (cut == 0) put(v[0], v[1], v[2]);
                else if (cut == 1) put(v[0], h[0], v[2]), put(h[0], v[1], v[2]);
                else if (cut == 2) put(v[0], h[0], v[2]), put(h[0], h[1], v[2]), put(h[0], v[1], h[1]);
                else put(v[0], h[0], h[2]), put(h[0], v[1], h[1]), put(h[2], h[1], v[2]), put(h[0], h[1], h[2]);
            }
            p.triangles = std::move(out);
            if (halves.empty()) break;
        }
    }
    void shiny(const Shape& s, const std::vector<uint32_t>& tri, const Mat& m, const NormalMatrix& turn, const Used& used, int hand, int node) {
        const Shine& how = *used.shine;
        Part piece;
        std::vector<uint32_t> places(s.pos.size(), UINT32_MAX);
        for (uint32_t v : tri)
            if (places[v] == UINT32_MAX) {
                places[v] = uint32_t(piece.pos.size());
                piece.pos.push_back(toPoint(point(m, toVec(s.pos[v])))), piece.normal.push_back(toPoint(turn(toVec(s.normal[v]))));
                piece.uv.push_back({s.uv[v][0] * used.scale[0] + used.offset[0], s.uv[v][1] * used.scale[1] + used.offset[1]});
            }
        for (size_t k = 0; k + 2 < tri.size(); k += 3) {
            const size_t one = turn.det < 0 ? 2 : 1;
            for (size_t c : {size_t(0), one, 3 - one}) piece.triangles.push_back(places[tri[k + c]]);
        }
        if (how.layer >= 0) finer(piece, 0.06f);  // Both layers, because they have to lie exactly on each other.
        model.count(piece.pos.size());
        // A note is as seen from in front of it, close enough for its flat sides to show some of the picture. A saber turns all the time, so each point is as seen from straight above it.
        const Vec eyes{0, 0.35, -1.1};
        std::vector<Vec> ways;  // Where each point looks. Those shaders have it the other way round.
        Part& under = model.parts[{hand, used.number, node}];
        const uint32_t base = uint32_t(under.pos.size());
        for (size_t v = 0; v < piece.pos.size(); ++v) {
            const Vec at = toVec(piece.pos[v]), n = unit(toVec(piece.normal[v])), eye = model.kind == NOTES ? unit(minus(eyes, at)) : n;
            const Vec way = ways.emplace_back(minus(eye, times(n, 2 * dot(eye, n))));
            double light = 0;
            if (how.lamp) {
                light = std::max(0.0, (dot(*how.lamp, n) - how.metal) / (1 - how.metal)) + 20 * how.metal * std::max(0.0, (-dot(*how.lamp, way) - 0.9) / (1 - how.metal));
                if (model.kind == SABER) light = (std::min(light, 1.0) + 0.3) / 2;  // The lamp stays where it is while the saber turns.
            }
            std::array<double, 3> c{};
            for (size_t i = 0; i < 3; ++i) c[i] = how.own[i] * std::clamp(how.own[i] * how.on[i] * how.ambient + light, 0.0, 1.0);
            under.pos.push_back(piece.pos[v]), under.normal.push_back(piece.normal[v]), under.uv.push_back(piece.uv[v]);
            under.color.push_back(toColor(c[0], c[1], c[2], 1));
        }
        for (uint32_t v : piece.triangles) under.triangles.push_back(base + v);
        if (how.layer < 0) return;
        Part& over = model.parts[{hand, how.layer, node}];
        std::map<std::pair<uint32_t, size_t>, uint32_t> put;  // Points on the edge of a side are there once for each.
        for (size_t k = 0; k + 2 < piece.triangles.size(); k += 3) {
            const uint32_t* corner = &piece.triangles[k];
            const size_t side = sideOf(plus(plus(ways[corner[0]], ways[corner[1]]), ways[corner[2]]));
            for (size_t i = 0; i < 3; ++i) {
                auto [at, fresh] = put.try_emplace({corner[i], side}, uint32_t(over.pos.size()));
                if (fresh) {
                    model.count(1);
                    auto [across, down] = onSide(side, ways[corner[i]]);
                    auto cell = [&](double x) { return (std::clamp(packed(x), -0.99, 0.99) + 1) / 2; };
                    over.pos.push_back(piece.pos[corner[i]]), over.normal.push_back(piece.normal[corner[i]]), over.color.push_back({255, 255, 255, 255});
                    over.uv.push_back({float((double(side % 3) + cell(across)) / 3), float(1 - (double(side / 3) + cell(down)) / 2)});
                }
                over.triangles.push_back(at->second);
            }
        }
    }

    void add(const Shape& s, const Mat& m, const Array& looks, int hand, int node, const Value* light) {
        NormalMatrix turn(m);
        if (looks.empty()) return;
        for (const Point& p : s.pos)
            if (Vec v = point(m, toVec(p)); !(std::max({std::fabs(v[0]), std::fabs(v[1]), std::fabs(v[2])}) < 1e5)) {
                model.missing.insert("a part that is too far away");
                return;
            }
        for (size_t i = 0; i < s.triangles.size(); ++i) {
            const auto& tri = s.triangles[i];
            if (tri.empty()) continue;
            const Used& look = material(looks[std::min(i, looks.size() - 1)], light);
            if (look.number < 0) continue;
            if (look.shine) {
                shiny(s, tri, m, turn, look, hand, node);
                continue;
            }
            bool matte = model.materials[size_t(look.number)].kind == BSM_MATTE;
            Part& part = model.parts[{hand, look.number, node}];
            std::vector<uint32_t> used(s.pos.size(), UINT32_MAX);
            for (uint32_t v : tri)
                if (used[v] == UINT32_MAX) {
                    model.count(1);
                    used[v] = uint32_t(part.pos.size());
                    Vec n = turn(toVec(s.normal[v]));
                    double c = look.ambient >= 0 ? look.ambient + (1 - look.ambient) * shade(n) : matte ? shade(n) : 1;
                    part.pos.push_back(toPoint(point(m, toVec(s.pos[v])))), part.normal.push_back(toPoint(n));
                    part.uv.push_back({s.uv[v][0] * look.scale[0] + look.offset[0], s.uv[v][1] * look.scale[1] + look.offset[1]});
                    part.color.push_back(toColor(c, c, c, 1));
                }
            for (size_t k = 0; k + 2 < tri.size(); k += 3) {
                size_t one = turn.det < 0 ? 2 : 1;
                for (size_t c : {size_t(0), one, 3 - one}) part.triangles.push_back(used[tri[k + c]]);
            }
        }
    }

    // A light without a mesh is a glowing bar along its own y axis.
    void tube(const Mat& m, const Value& light, int hand, int node) {
        double w = light.at("width").num() / 2, h = light.at("length").num(), low = -light.at("center").num() * h;
        Part& part = model.parts[{hand, model.material({BSM_ADD, -1, 0, lightNumber(light), 1, bounded(rgba(light.at("color")))}), node}];
        uint32_t base = uint32_t(part.pos.size());
        for (double y : {low, low + h})
            for (auto [x, z] : {std::pair{-w, -w}, {w, -w}, {w, w}, {-w, w}}) {
                part.pos.push_back(toPoint(point(m, {x, y, z}))), part.normal.push_back({0, 1, 0});
                part.uv.push_back({0, 0}), part.color.push_back({255, 255, 255, 255});
            }
        for (uint32_t a = 0; a < 4; ++a) {
            uint32_t b = (a + 1) % 4;
            for (uint32_t i : {a, a + 4, b, b, a + 4, b + 4}) part.triangles.push_back(base + i);
        }
    }

    bool drawn(const Components& c) {
        auto at = c.find(MESH_RENDERER);
        return c.count(MESH_FILTER) && at != c.end() && read(at->second[0])->get("m_Enabled").truthy();
    }

    // `placed`: sabers and rings are put in place by the game, so their own position and rotation do not count.
    // `node`: the nearest moving part above. `parent` is as seen from it.
    void walk(int64_t object, const Mat& parent, int hand, int node, bool top, bool placed, int depth) {
        step(depth);
        const Value* o = read(object);
        if (!o) return;
        Components c = components(*o);
        const int64_t spot = transformOf(c);
        const Value& t = *read(spot);
        const Movement* movement = movementOf(spot, t, placed);
        if (!top && !o->at("m_IsActive").truthy() && !(movement && movement->appears)) return;
        Mat m = mul(parent, local(t, placed));
        if (movable.count(spot)) {
            if (model.nodes.size() < BSM_NODES) node = addNode(spot, t, placed, hand, node, parent), m = IDENTITY;
            else model.missing.insert("some animations");
        }
        const Value* light = nullptr;
        int64_t ring = 0;
        tinted = noteTint;
        for (int64_t id : c[SCRIPT]) {
            const std::string& kind = script(id);
            if (kind == "TubeLight") light = read(id);
            if (kind == "DisableNoteColorOnGameobject") tinted = false;
            if (kind != "TrackRings") continue;
            const Value& rings = *read(id);
            ring = target(rings.find("trackLaneRingPrefab"));
            // The rings are copied in place and stand still.
            for (int64_t i = 0; file.find(ring) && i < std::min<int64_t>(rings.at("ringCount").whole(), 100); ++i)
                walk(ring, mul(m, trs({0, 0, double(i) * rings.at("ringPositionStep").num()}, {0, 0, 0, 1}, {1, 1, 1})), hand, node, true, true, depth + 1);
        }
        const Shape* s = drawn(c) ? shape(read(c[MESH_FILTER][0])->find("m_Mesh")) : nullptr;
        if (s) add(*s, m, read(c[MESH_RENDERER][0])->at("m_Materials").items(), hand, node, light);
        else if (light) tube(m, *light, hand, node);
        for (int64_t id : c[SKINNED]) bent(*read(id), hand);
        if (model.kind != NOTES)
            for (int64_t id : c[PARTICLES]) particles(id, c, m, t, hand, node);
        note(c);
        for (const Value& child : t.at("m_Children").items())
            if (const Value* k = get(&child)) {
                int64_t next = target(k->find("m_GameObject"));
                if (next && next != ring) walk(next, m, hand, node, false, false, depth + 1);
            }
    }
    void note(const Components& c) {
        if (model.kind >= CHARACTER && c.count(PARTICLES)) model.missing.insert("particles");
        if (model.kind >= CHARACTER && (c.count(ANIMATION) || c.count(ANIMATOR))) model.missing.insert("animations");
        if (c.count(CLOTH)) model.missing.insert("moving cloth");
    }

    // ---- Notes

    bool noteColor = false, tinted = false;  // Whether the player's colours are wanted at all, and by the part at hand.
    void notes(const Array& children, bool quest, const std::string& group = {}) {
        static const std::pair<const char*, int> NAMES[] = {
            {"noteleft", BSM_ARROW}, {"noteright", BSM_ARROW + 1}, {"notedotleft", BSM_DOT}, {"notedotright", BSM_DOT + 1}, {"burstsliderheadleft", BSM_CHAIN_HEAD},
            {"burstsliderheadright", BSM_CHAIN_HEAD + 1}, {"burstsliderleft", BSM_CHAIN_LINK}, {"burstsliderright", BSM_CHAIN_LINK + 1}, {"notebomb", BSM_BOMB}};
        for (const Value& child : children)
            if (const Value* t = get(&child)) {
                std::string name = lower(objectName(*t));
                if (quest) {
                    if (group.empty() && (name == "notes" || name == "chains")) {
                        notes(t->at("m_Children").items(), true, name);
                        continue;
                    }
                    const char* part = questNotePart(group, name);
                    if (!part) continue;
                    name = part;
                }
                const auto* found = std::find_if(std::begin(NAMES), std::end(NAMES), [&](const auto& one) { return name == one.first; });
                if (found == std::end(NAMES)) continue;
                // The PC mod puts it in the middle of the game's note at 0.4 of its size. Only its rotation counts.
                const Value &size = t->at("m_LocalScale"), &q = t->at("m_LocalRotation");
                Vec fit;
                size_t i = 0;
                for (const char* axis : {"x", "y", "z"}) {
                    const double own = size.at(axis).num();
                    fit[i++] = std::fabs(own) > 1e-6 ? 0.4 / own : 0;
                }
                noteTint = noteColor && found->second != BSM_BOMB;
                walk(target(t->find("m_GameObject")), trs({0, 0, 0}, {q.at("x").num(), q.at("y").num(), q.at("z").num(), q.at("w").num()}, fit), found->second, -1, true, true, 0);
            }
    }
    bool noteTint = false;

    // ---- What moves by itself

    static Key keyOf(const Value& t, bool placed) {
        auto num = [&](const char* what, const char* axis) { return float(t.at(what).at(axis).num()); };
        Key k{0, 0, 0, 0, 0, 0, 1, num("m_LocalScale", "x"), num("m_LocalScale", "y"), num("m_LocalScale", "z")};
        if (placed) return k;
        size_t i = 0;
        for (const char* axis : {"x", "y", "z"}) k[i++] = num("m_LocalPosition", axis);
        for (const char* axis : {"x", "y", "z", "w"}) k[i++] = num("m_LocalRotation", axis);
        for (float& v : k)
            if (!(std::fabs(v) < 9e5f)) v = 0;
        return k;
    }
    const Clip* clip(int64_t id) {
        auto [at, fresh] = clips.try_emplace(id);
        const UnityObject* o = file.find(id);
        if (fresh && o && o->classId == CLIP) try {
                at->second = std::make_unique<Clip>(file.read(*o));
                if (at->second->others) model.missing.insert("changing colours");
            } catch (const Refuse&) {  // The model without this animation is better than none.
                model.missing.insert("some animations");
            }
        return at->second.get();
    }
    // What a layer of an Animator plays without anything from outside: its first state, or the one that follows by itself.
    std::optional<Playing> stateOf(const Value& controller, const Value& layer) {
        const Array &machines = controller.at("m_Controller").at("m_StateMachineArray").items(), &list = controller.at("m_AnimationClips").items();
        const Value& machine = machines.at(size_t(layer.at("m_StateMachineIndex").whole())).at("data");
        const Array& states = machine.at("m_StateConstantArray").items();
        size_t now = size_t(machine.at("m_DefaultState").whole());
        std::optional<Playing> best;
        for (std::set<size_t> seen; now < states.size() && seen.insert(now).second;) {
            const Value& state = states[now].at("data");
            const Clip* found = nullptr;
            for (const Value& tree : state.at("m_BlendTreeConstantArray").items())
                for (const Value& leaf : tree.at("data").at("m_NodeArray").items())
                    if (size_t n = size_t(leaf.at("data").at("m_ClipID").whole()); !found && n < list.size()) found = clip(target(&list[n]));
            bool loops = false;
            if (found) best = Playing{found, 0, state.at("m_Speed").num(), false}, loops = found->loops();
            if (loops) break;
            now = SIZE_MAX;
            for (const Value& way : state.at("m_TransitionConstantArray").items())
                if (now == SIZE_MAX && way.at("data").at("m_ConditionConstantArray").items().empty()) now = size_t(way.at("data").at("m_DestinationState").whole());
            if (best && seen.count(now)) best->again = true;  // It goes in circles.
        }
        return best;
    }
    void play(const std::map<uint32_t, int64_t>& below, const Playing& what) {
        for (uint32_t part : what.clip->parts())
            if (auto at = below.find(part); at != below.end()) playing[at->second] = {what.clip, part, what.speed, what.again};
    }
    void findAnimations() {
        for (const UnityObject& o : file.objects()) {
            if (o.classId != ANIMATOR && o.classId != ANIMATION) continue;
            try {
                const Value& v = *read(o.id);
                const Value* object = get(v.find("m_GameObject"));
                if (!object || !v.get("m_Enabled").truthy()) continue;
                animated.insert(transformOf(components(*object)));
                std::map<uint32_t, int64_t> below;
                auto name = [&](auto& self, int64_t place, const std::string& path, int depth) -> void {
                    step(depth);
                    below.emplace(pathHash(path), place);
                    for (const Value& child : read(place)->at("m_Children").items())
                        if (const Value* t = get(&child)) self(self, target(&child), (path.empty() ? "" : path + "/") + objectName(*t), depth + 1);
                };
                name(name, transformOf(components(*object)), "", 0);
                below[0] = below[pathHash("")];
                if (o.classId == ANIMATION) {
                    if (const Clip* c = clip(target(v.find("m_Animation"))); c && v.get("m_PlayAutomatically").truthy()) play(below, {c, 0, 1, v.get("m_WrapMode").whole() == 2});
                    continue;
                }
                const UnityObject* controller = file.find(target(v.find("m_Controller")));
                if (!controller) continue;
                if (controller->classId != CONTROLLER) throw Refuse("an unknown kind of controller");
                bool first = true;
                for (const Value& one : read(controller->id)->at("m_Controller").at("m_LayerArray").items()) {
                    const Value& layer = one.at("data");
                    if (first || layer.at("(int&)m_LayerBlendingMode").whole() == 0)
                        if (first || layer.at("m_DefaultWeight").num() > 0.5)
                            if (auto state = stateOf(*read(controller->id), layer)) play(below, *state);
                    first = false;
                }
            } catch (const std::exception&) { model.missing.insert("some animations"); }
        }
        for (const auto& [place, what] : playing) {
            int depth = 0;
            for (int64_t at = place; at && movable.insert(at).second;) {
                step(depth++);
                const Value* part = read(at);  // Of a damaged file: something else, or not there.
                at = part && part->find("m_Father") ? target(part->find("m_Father")) : 0;
            }
        }
    }
    const Movement* movementOf(int64_t part, const Value& t, bool placed) {
        auto done = baked.find(part);
        if (done == baked.end()) {
            auto what = playing.find(part);
            if (what == playing.end()) return nullptr;
            try {
                movements.push_back(what->second.clip->of(what->second.part, keyOf(t, placed), what->second.speed));
                if (what->second.again) movements.back().after = BSM_AGAIN;
            } catch (const Refuse&) {
                model.missing.insert("some animations");
                playing.erase(what);
                return nullptr;
            }
            done = baked.emplace(part, movements.size() - 1).first;
        }
        return &movements[done->second];
    }
    int addNode(int64_t place, const Value& t, bool placed, int hand, int up, const Mat& parent) {
        if (parent != IDENTITY) {  // A ring stands somewhere without an object of its own.
            Movement still;
            const Quat q = quatOf(turnOf(parent));
            still.keys.push_back({float(parent[3]), float(parent[7]), float(parent[11]), float(q[0]), float(q[1]), float(q[2]), float(q[3]), 1, 1, 1});
            movements.push_back(still);
            up = putNode(movements.size() - 1, hand, up);
            if (model.nodes.size() >= BSM_NODES) return up;
        }
        if (!movementOf(place, t, placed)) {
            Movement still;
            still.keys.push_back(keyOf(t, placed));
            movements.push_back(still), baked[place] = movements.size() - 1;
        }
        return putNode(baked[place], hand, up);
    }
    int putNode(size_t movement, int hand, int up) {
        model.nodes.push_back({up, unsigned(hand), unsigned(movement), 0, 0, 1});
        return int(model.nodes.size()) - 1;
    }
    void finishMotion() {
        size_t total = 0;
        for (const Movement& m : movements) total += m.keys.size();
        while (total > BSM_KEYS) {  // Every second key of the longest one.
            auto& keys = std::max_element(movements.begin(), movements.end(), [](auto& a, auto& b) { return a.keys.size() < b.keys.size(); })->keys;
            if (keys.size() < 4) throw Refuse("the model has too many moving parts for the PS4");
            std::vector<Key> fewer;
            const size_t n = keys.size() / 2 + 1;
            for (size_t i = 0; i < n; ++i) fewer.push_back(keys[i * (keys.size() - 1) / (n - 1)]);
            total -= keys.size() - n, keys = std::move(fewer);
        }
        std::vector<unsigned> first;
        for (const Movement& m : movements) first.push_back(unsigned(model.keys.size())), model.keys.insert(model.keys.end(), m.keys.begin(), m.keys.end());
        for (bsm_node& n : model.nodes) {
            const Movement& m = movements[n.first];
            n.count = unsigned(m.keys.size()), n.length = float(m.length), n.after = m.after, n.first = first[&m - movements.data()];
        }
        if (model.nodes.empty()) model.keys.clear();
        fitParticles(model.emitters, model.kind == STAGE ? BSM_POINTS : BSM_POINTS / 2);
    }

    // A mesh with bones, in the pose that it has in the file. One that an animation bends is left out: standing still it would only look wrong.
    void bent(const Value& renderer, int hand) {
        if (!renderer.get("m_Enabled").truthy()) return;
        const Shape* mesh = shape(renderer.find("m_Mesh"));
        const Array& joints = renderer.at("m_Bones").items();
        if (!mesh) return;
        std::vector<Mat> places;
        bool moves = model.kind != STAGE;
        for (size_t i = 0; i < std::min(joints.size(), mesh->bind.size()); ++i) {
            Mat m = IDENTITY;
            int depth = 0;
            for (int64_t at = target(&joints[i]); file.find(at) && !moves; at = target(read(at)->find("m_Father"))) {
                step(depth++), m = mul(local(*read(at)), m);
                moves |= movable.count(at) || animated.count(at);
            }
            places.push_back(mul(m, mesh->bind[i]));
        }
        if (moves || places.empty() || mesh->joints.empty()) {
            model.missing.insert("bending parts");
            return;
        }
        Shape s = *mesh;
        pose(s, places);
        add(s, IDENTITY, renderer.at("m_Materials").items(), hand, -1, nullptr);
    }

    // The material of particles. They are never solid, and seen from both sides.
    int particleMaterial(const Value& pointer) {
        Look look;
        const int64_t id = target(&pointer);
        if (file.find(id)) readMaterial(id, look, true);
        // 10: what is behind shines through by the alpha. Together with 1 the picture is light that is added, and its alpha says nothing.
        if (look.bends) return -1;
        const bool light = look.into == 1 || (look.into >= 3 && look.into <= 6) || (look.into == 10 && look.from == 1);
        look.m.kind = !file.find(id) || light ? BSM_ADD : BSM_BLEND;
        if (look.twice)  // The old particle shaders are twice as bright as their colour says.
            for (double& c : look.m.color) c = std::min(1.0, c * 2);
        if (look.m.tex < 0) {  // One of Unity's own, or the shader draws it itself.
            if (dotPicture < 0) dotPicture = model.picture(softDot(), false);
            look.m.tex = dotPicture;
        }
        return model.material(look.m);
    }
    int dotPicture = -1;
    static Texture softDot() {
        Texture t;
        t.width = t.height = 64;
        for (int y = 0; y < 64; ++y)
            for (int x = 0; x < 64; ++x) {
                double r = std::hypot(x - 31.5, y - 31.5) / 32, a = std::clamp(1 - r, 0.0, 1.0);
                for (int k = 0; k < 3; ++k) t.rgba.push_back(255);
                t.rgba.push_back(uint8_t(a * a * (3 - 2 * a) * 255));
            }
        return t;
    }
    void particles(int64_t id, Components& c, const Mat& m, const Value& t, int hand, int node) {
        if (c[PARTICLE_RENDERER].empty()) return;
        try {
            const Value& renderer = *read(c[PARTICLE_RENDERER][0]);
            auto made = readParticles(*read(id), renderer);
            if (!made) return;
            if (model.emitters.size() >= BSM_EMITTERS) throw Refuse("too many");
            bsm_emitter& e = made->e;
            const Array& looks = renderer.at("m_Materials").items();
            e.mat = made->quads && !looks.empty() ? particleMaterial(looks[0]) : -1;
            e.trail = made->trails && !looks.empty() ? particleMaterial(looks[std::min<size_t>(1, looks.size() - 1)]) : -1;
            if (e.mat < 0 && e.trail < 0) throw Refuse("nothing to show");
            for (size_t i = 0; i < 12; ++i) {
                if (!(std::fabs(m[i]) < 9000)) throw Refuse("too far away");
                e.at[i] = float(m[i]);
            }
            const Value& size = t.at("m_LocalScale");
            e.own = float(std::clamp((std::fabs(size.at("x").num()) + std::fabs(size.at("y").num()) + std::fabs(size.at("z").num())) / 3, 0.0, 9000.0));
            e.hand = unsigned(hand), e.node = node;
            model.emitters.push_back(e);
        } catch (const Refuse&) { model.missing.insert("some particles"); }
    }

    // The CustomTrail scripts of a saber: a sheet between two points that move with it.
    void trails(const std::map<std::string, int>& hands) {
        auto handOf = [&](const Value& t) { auto at = hands.find(lower(objectName(t))); return at == hands.end() ? 0 : at->second; };
        auto placeOf = [&](const Value* t) {
            Mat m = IDENTITY;
            for (int depth = 0; t && target(t->find("m_Father")); t = get(t->find("m_Father"))) {
                step(depth++);
                bool held = handOf(*t);
                m = mul(local(*t, held), m);
                if (held) break;
            }
            return place(m);
        };
        for (const UnityObject& o : file.objects()) {
            if (o.classId != SCRIPT || script(o.id) != "CustomTrail") continue;
            const Value& v = *read(o.id);
            const Value *from = get(v.find("PointStart")), *to = get(v.find("PointEnd")), *go = get(v.find("m_GameObject"));
            double length = v.get("Length").num();
            if (!from || !to || !go || !(length > 0)) continue;
            int hand = 0, depth = 0;
            for (const Value* t = read(transformOf(components(*go))); t && !hand; t = get(t->find("m_Father"))) step(depth++), hand = handOf(*t);
            if (!hand) continue;
            Look look;
            look.m = {BSM_ADD, -1, 0, 0, 0, WHITE};
            if (int64_t id = target(v.find("TrailMaterial")); file.find(id)) readMaterial(id, look);
            bool mine = v.get("colorType").whole() < 2 || look.m.custom;  // 0 and 1 are the saber's colour.
            auto own = rgba(v.at("TrailColor")), factor = rgba(v.at("MultiplierColor"));
            std::array<double, 4> tint;
            for (size_t k = 0; k < 4; ++k) tint[k] = own[k] * factor[k] * (k == 3 || !mine ? look.m.color[k] : 1);
            bsm_fx fx{};
            fx.kind = BSM_BLADE, fx.hand = uint32_t(hand), fx.queue = 3000, fx.length = float(std::min(1.0, length / 90));
            fx.mat = uint32_t(model.effectMaterial(look.m.kind == BSM_BLEND ? BSM_BLEND : BSM_ADD, look.m.tex, look.m.glow));
            Vec a = placeOf(from), b = placeOf(to);
            for (size_t k = 0; k < 3; ++k) fx.from[k] = float(a[k]), fx.to[k] = float(b[k]);
            for (int r = 0; r < BSM_FX_ROWS; ++r) {
                fx.scale[r] = 1;
                for (auto& cell : fx.color[r]) {
                    std::array<double, 5> c{mine ? 0 : tint[0], mine ? 0 : tint[1], mine ? 0 : tint[2], mine ? std::max({factor[0], factor[1], factor[2]}) : 0, tint[3] * (1 - double(r) / (BSM_FX_ROWS - 1))};
                    for (size_t k = 0; k < 5; ++k) cell[k] = float(std::clamp(c[k], 0.0, 100.0));
                }
            }
            if (model.effects.size() < BSM_FX) model.effects.push_back(fx);
        }
        if (!model.effects.empty()) model.trail = 0;
    }

    // ---- Characters: a prefab with a human-shaped Animator, or only a head, a body and two hands that float.

    void character(int64_t root) {
        Body body(model);
        struct Shown {
            int64_t node;
            Components parts;
        };
        std::vector<Shown> shown;
        std::map<std::string, int64_t> targets, top;
        std::map<int64_t, std::string> names;
        int64_t figure = 0, avatar = 0;
        auto visit = [&](auto& self, int64_t object, const Mat& parent, int64_t up, bool active, int depth) -> void {
            step(depth);
            const Value* o = read(object);
            if (!o) return;
            Components c = components(*o);
            int64_t key = transformOf(c);
            if (body.nodes.count(key)) throw Refuse("the model is damaged");
            const Value& t = *read(key);
            Mat at = mul(parent, local(t));
            body.nodes[key].at = at, body.nodes[key].up = up;
            names[key] = o->textOr("m_Name", "");
            if (up) body.nodes[up].kids.push_back(key);
            if (depth == 1) top[lower(names[key])] = key;
            for (int64_t id : c[SCRIPT])
                if (const std::string& kind = script(id); startsWith(kind, "IKManager") || kind == "VRIKManager")
                    for (const Member& f : read(id)->members())
                        if (f.key.find("arget") != f.key.npos && f.value.object() && target(&f.value)) targets[f.key] = target(&f.value);
            if (auto a = c.find(ANIMATOR); a != c.end()) figure = key, avatar = target(read(a->second[0])->find("m_Avatar"));
            note(c);
            if (active) shown.push_back({key, c});
            for (const Value& child : t.at("m_Children").items())
                if (const Value* k = get(&child))
                    if (int64_t next = target(k->find("m_GameObject"))) {
                        const Value* n = read(next);
                        self(self, next, at, key, active && n && n->at("m_IsActive").truthy(), depth + 1);
                    }
        };
        visit(visit, root, IDENTITY, 0, true, 0);
        if (const Value* a = figure ? read(avatar) : nullptr) {
            std::map<std::string, int64_t> byPath;
            auto path = [&](auto& self, int64_t node, const std::string& now) -> void {
                byPath[now] = node;
                for (int64_t k : body.nodes[node].kids) self(self, k, (now.empty() ? "" : now + "/") + names[k]);
            };
            path(path, figure, "");
            std::map<int64_t, std::string> paths;
            for (const Value& pair : a->at("m_TOS").items()) paths[pair.items()[0].whole()] = pair.items()[1].str();
            const Value& human = a->at("m_Avatar").at("m_Human").at("data");
            const std::string &ids = human.at("m_Skeleton").at("data").at("m_ID").str(), &index = human.at("m_HumanBoneIndex").str();
            for (size_t i = 0; i < std::size(HUMAN) && i * 4 + 4 <= index.size(); ++i) {
                int32_t n = readLe<int32_t>(index, i * 4);
                if (n < 0 || size_t(n) * 4 + 4 > ids.size()) continue;
                auto name = paths.find(readLe<uint32_t>(ids, size_t(n) * 4));
                if (name == paths.end() || !byPath.count(name->second)) continue;
                int64_t node = byPath[name->second];
                auto had = std::find_if(body.bones.begin(), body.bones.end(), [&](auto& b) { return b.first == node; });
                if (had == body.bones.end()) body.bones.push_back({node, HUMAN[i]});
                else had->second = HUMAN[i];
            }
        }
        bool whole = true;
        for (int b : {HIPS, HEAD, ARM, FOREARM, HAND, R_ARM, R_FOREARM, R_HAND, THIGH, CALF, FOOT, R_THIGH, R_CALF, R_FOOT}) whole &= body.nodeOf(b) != 0;
        std::array<int64_t, 3> trackers{top.count("head") ? top["head"] : 0, top.count("lefthand") ? top["lefthand"] : 0, top.count("righthand") ? top["righthand"] : 0};
        if (!trackers[0] || !trackers[1] || !trackers[2]) throw Refuse("this character has no head and hands to follow yours");
        if (!whole) body.bones.clear();
        // What hangs on the trackers themselves moves with them. They come last, because the places of the bones are those of the body.
        const std::pair<int64_t, int> more[] = {{trackers[0], HEAD}, {trackers[1], HAND}, {trackers[2], R_HAND}, {top.count("body") ? top["body"] : 0, CHEST}};
        for (auto& [node, bone] : more)
            if (node && body.boneOf(node) < 0) body.bones.push_back({node, bone});
        // Older ones leave everything at one point and let the PC mod put it in place, so each part is moved to where it would be.
        auto still = [&](int64_t node) { Vec p = place(body.nodes[node].at); return dot(p, p) < 0.01; };
        if (!whole && still(trackers[0]) && still(trackers[1]) && still(trackers[2]))
            for (auto& [node, to] : {std::pair<int64_t, Vec>{trackers[0], {0, 1.65, 0}}, {trackers[1], {-0.3, 1.1, 0.25}}, {trackers[2], {0.3, 1.1, 0.25}}, {more[3].first, {0, 1.55, 0}}}) {
                std::vector<int64_t> todo;
                if (node) todo.push_back(node);
                while (!todo.empty()) {
                    Body::Node& n = body.nodes[todo.back()];
                    todo.pop_back();
                    for (size_t k = 0; k < 3; ++k) n.at[k * 4 + 3] += to[k];
                    todo.insert(todo.end(), n.kids.begin(), n.kids.end());
                }
            }
        std::array<Body::Hold, 3> hold;
        static constexpr int HELD[] = {HEAD, HAND, R_HAND};
        static constexpr const char* WORDS[][2] = {{"HeadTarget", "solver_spine_headTarget"}, {"LeftHandTarget", "solver_leftArm_target"}, {"RightHandTarget", "solver_rightArm_target"}};
        for (size_t i = 0; i < 3; ++i) {
            // The PC mod puts the bone where the target is, which hangs on the tracker.
            const Mat& tracker = body.nodes[trackers[i]].at;
            const Mat* aim = nullptr;
            for (const char* word : WORDS[i])
                if (!aim && targets.count(word) && body.nodes.count(targets[word])) aim = &body.nodes[targets[word]].at;
            hold[i] = {turnOf(tracker), place(tracker)};
            if (!whole || !aim) continue;
            const Mat& bone = body.nodes[body.nodeOf(HELD[i])].at;
            Axes b = turnOf(bone), t = turnOf(*aim), k = turnOf(tracker);
            auto move = [&](const Vec& v) { return plus(plus(times(b.x, dot(t.x, v)), b.y, dot(t.y, v)), b.z, dot(t.z, v)); };  // From the target's rotation to the bone's.
            hold[i] = {{move(k.x), move(k.y), move(k.z)}, minus(place(bone), move(minus(place(*aim), place(tracker))))};
        }
        body.finish(hold, whole);
        for (Shown& s : shown) {
            if (auto r = s.parts.find(SKINNED); r != s.parts.end() && read(r->second[0])->get("m_Enabled").truthy()) skinned(body, *read(r->second[0]), s.node);
            else if (drawn(s.parts))
                if (const Shape* mesh = shape(read(s.parts[MESH_FILTER][0])->find("m_Mesh"))) solid(body, *mesh, s.node, read(s.parts[MESH_RENDERER][0])->at("m_Materials").items());
        }
    }
    void paint(Body& body, const Shape& s, const std::vector<Skin>& skin, bool flip, const Array& looks) {
        for (size_t i = 0; i < s.triangles.size() && !looks.empty(); ++i) {
            if (s.triangles[i].empty()) continue;
            const Used& look = material(looks[std::min(i, looks.size() - 1)], nullptr);
            if (look.number < 0) continue;
            body.put(s, skin, s.triangles[i], flip, look.number, look.scale, look.offset);
        }
    }
    void solid(Body& body, const Shape& mesh, int64_t node, const Array& looks) {
        Shape s = mesh;
        const Mat& m = body.nodes[node].at;
        NormalMatrix turn(m);
        for (Point& p : s.pos) p = toPoint(point(m, toVec(p)));
        for (Point& n : s.normal) n = toPoint(turn(toVec(n)));
        paint(body, s, std::vector<Skin>(s.pos.size(), Body::pack({{body.ours(node), 1}})), turn.det < 0, looks);
    }
    void skinned(Body& body, const Value& renderer, int64_t node) {
        const Shape* mesh = shape(renderer.find("m_Mesh"));
        const Array &looks = renderer.at("m_Materials").items(), &joints = renderer.at("m_Bones").items();
        if (!mesh) return;
        if (mesh->joints.empty() || joints.empty() || mesh->bind.empty()) return solid(body, *mesh, node, looks);
        std::vector<Mat> place;
        std::vector<int> ours;
        for (size_t i = 0; i < std::min(joints.size(), mesh->bind.size()); ++i) {
            int64_t id = target(&joints[i]);
            auto at = body.nodes.find(id);
            place.push_back(mul(at == body.nodes.end() ? IDENTITY : at->second.at, mesh->bind[i]));
            ours.push_back(body.ours(at == body.nodes.end() ? 0 : id));
        }
        Shape s = *mesh;
        pose(s, place);
        std::vector<Skin> skin(s.pos.size());
        for (size_t v = 0; v < skin.size(); ++v) {
            Body::Weights w;
            for (size_t k = 0; k < 4 && v < s.joints.size(); ++k)
                if (int j = s.joints[v][k]; j >= 0 && size_t(j) < ours.size()) w.push_back({ours[size_t(j)], s.weights[v][k]});
            skin[v] = Body::pack(w);
        }
        paint(body, s, skin, NormalMatrix(place[0]).det < 0, looks);
    }

    void convert(std::string_view questRoot) {
        const Value* container = nullptr;
        for (const UnityObject& o : file.objects())
            if (o.classId == ASSET_BUNDLE) container = read(o.id);
        int64_t root = 0;
        if (container)
            for (const Value& entry : container->at("m_Container").items()) {
                int64_t id = target(entry.items()[1].find("asset"));
                const UnityObject* o = file.find(id);
                if (!o || o->classId != GAME_OBJECT) continue;
                std::string name = lower(read(id)->textOr("m_Name", ""));
                if (!questRoot.empty()) {
                    if (name != questRoot) continue;
                    root = id;
                    break;
                }
                if (!root) root = id;
                if (name == "_customsaber" || name == "_customplatform" || name == "_customnote" || name == "_customavatar") {
                    root = id;
                    break;
                }
            }
        if (!root) throw Refuse("there is no model in this file");
        const Value& object = *read(root);
        Components parts = components(object);
        std::map<std::string, int> hands;
        std::map<int, int64_t> sides;
        for (const Value& child : read(transformOf(parts))->at("m_Children").items())
            if (const Value* t = get(&child)) {
                std::string name = lower(objectName(*t));
                int hand = name == "leftsaber" ? 1 : name == "rightsaber" ? 2 : 0;
                if (hand) hands[name] = hand, sides[hand] = target(t->find("m_GameObject"));
            }
        model.kind = sides.empty() ? STAGE : SABER;
        for (int64_t id : parts[SCRIPT]) {
            const std::string& kind = script(id);
            if (kind.empty()) continue;
            const Value& v = *read(id);
            auto word = [&](std::string& to, std::initializer_list<const char*> names) {
                for (const char* name : names)
                    if (const Value* t = v.find(name); t && t->text() && !t->str().empty()) { to = t->str(); return; }
            };
            if (kind == "SaberDescriptor") word(model.name, {"SaberName"}), word(model.author, {"AuthorName"});
            if (kind == "NoteDescriptor") {
                model.kind = NOTES, word(model.name, {"NoteName"}), word(model.author, {"AuthorName"});
                model.hide = v.get("DisableBaseNoteArrows").truthy();
                noteColor = v.get("UsesNoteColor").truthy();
                if (const Value* strength = v.find("NoteColorStrength")) model.trail = std::clamp(strength->num(), 0.0, 5.0);
            }
            if (kind == "AvatarDescriptor") model.kind = CHARACTER, word(model.name, {"name", "Name", "AvatarName"}), word(model.author, {"author", "Author", "AuthorName"});
            if (kind == "CustomPlatform") {
                word(model.name, {"platName"}), word(model.author, {"platAuthor"});
                for (size_t i = 0; i < std::size(HIDE); ++i)
                    if (v.get(HIDE[i]).truthy()) model.hide |= 1u << i;
            }
        }
        if (questRoot == "_cyoob") model.kind = NOTES, noteColor = true, model.trail = 1;
        if (model.kind == CHARACTER) character(root);
        else if (model.kind == NOTES) notes(read(transformOf(parts))->at("m_Children").items(), !questRoot.empty());
        else if (model.kind == SABER) {  // The PC mods put each hand's object right on the saber and keep only its size.
            findAnimations();
            for (auto [hand, id] : sides) walk(id, IDENTITY, hand, -1, true, true, 0);
            trails(hands);
        } else findAnimations(), walk(root, IDENTITY, 0, -1, true, false, 0);
        finishMotion();
    }
};

}  // namespace

void convertUnity(Model& model, std::string_view file, std::string_view questRoot) { Prefab(model, file).convert(questRoot); }

}  // namespace orb

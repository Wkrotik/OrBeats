#include "model.h"

#include <algorithm>

#include "model_parts.h"

namespace orb {

// ---- Geometry ----------------------------------------------------------------------------------

Mat mul(const Mat& a, const Mat& b) {
    Mat out;
    for (size_t r = 0; r < 12; r += 4)
        for (size_t c = 0; c < 4; ++c) out[r + c] = a[r] * b[c] + a[r + 1] * b[4 + c] + a[r + 2] * b[8 + c] + (c == 3 ? a[r + 3] : 0);
    return out;
}
Mat trs(const Vec& p, const Quat& q, const Vec& s) {
    auto [x, y, z, w] = q;
    return {(1 - 2 * (y * y + z * z)) * s[0], 2 * (x * y - z * w) * s[1], 2 * (x * z + y * w) * s[2], p[0],
            2 * (x * y + z * w) * s[0], (1 - 2 * (x * x + z * z)) * s[1], 2 * (y * z - x * w) * s[2], p[1],
            2 * (x * z - y * w) * s[0], 2 * (y * z + x * w) * s[1], (1 - 2 * (x * x + y * y)) * s[2], p[2]};
}
Mat around(const Vec& p, const Vec& axis, double angle) {
    double s = std::sin(angle / 2);
    Mat m = trs({0, 0, 0}, {axis[0] * s, axis[1] * s, axis[2] * s, std::cos(angle / 2)}, {1, 1, 1});
    return mul(trs(p, {0, 0, 0, 1}, {1, 1, 1}), mul(m, trs(times(p, -1), {0, 0, 0, 1}, {1, 1, 1})));
}
Axes turnOf(const Mat& m) {
    Vec x = unit({m[0], m[4], m[8]}), y = aside({m[1], m[5], m[9]}, x);
    return {x, y, cross(x, y)};
}
Quat quatOf(const Axes& a) {
    const Vec &x = a.x, &y = a.y, &z = a.z;
    double t[4] = {x[0] - y[1] - z[2], y[1] - x[0] - z[2], z[2] - x[0] - y[1], x[0] + y[1] + z[2]};
    long pick = std::max_element(t, t + 4) - t;
    double n = 2 * std::sqrt(std::max(0.0, t[pick] + 1));
    if (pick == 0) return {n / 4, (y[0] + x[1]) / n, (z[0] + x[2]) / n, (y[2] - z[1]) / n};
    if (pick == 1) return {(y[0] + x[1]) / n, n / 4, (z[1] + y[2]) / n, (z[0] - x[2]) / n};
    if (pick == 2) return {(z[0] + x[2]) / n, (z[1] + y[2]) / n, n / 4, (x[1] - y[0]) / n};
    return {(y[2] - z[1]) / n, (z[0] - x[2]) / n, (x[1] - y[0]) / n, n / 4};
}
NormalMatrix::NormalMatrix(const Mat& m) {
    Vec a{m[0], m[1], m[2]}, b{m[4], m[5], m[6]}, c{m[8], m[9], m[10]};
    rows[0] = cross(b, c), rows[1] = cross(c, a), rows[2] = cross(a, b);
    det = dot(a, rows[0]);
}
Vec NormalMatrix::operator()(const Vec& n) const {
    double flip = det < 0 ? -1 : 1;
    return unit({flip * dot(rows[0], n), flip * dot(rows[1], n), flip * dot(rows[2], n)});
}
Color toColor(double r, double g, double b, double a) {
    auto one = [](double v) { return uint8_t(std::nearbyint(std::clamp(v, 0.0, 1.0) * 255)); };
    return {one(r), one(g), one(b), one(a)};
}
double shade(const Vec& n) { return std::clamp(0.70 + 0.25 * n[1] - 0.10 * n[2], 0.35, 1.0); }

void outward(Shape& shape) {
    for (auto& t : shape.triangles)
        for (size_t i = 0; i + 2 < t.size(); i += 3) {
            Vec a = toVec(shape.pos[t[i]]), face = cross(minus(toVec(shape.pos[t[i + 1]]), a), minus(toVec(shape.pos[t[i + 2]]), a));
            if (dot(face, plus(plus(toVec(shape.normal[t[i]]), toVec(shape.normal[t[i + 1]])), toVec(shape.normal[t[i + 2]]))) < 0) std::swap(t[i + 1], t[i + 2]);
        }
}

// ---- Parts -------------------------------------------------------------------------------------

int Model::material(const Material& m) {
    auto at = std::find(materials.begin(), materials.end(), m);
    if (at == materials.end()) at = materials.insert(at, m);
    return int(at - materials.begin());
}
int Model::effectMaterial(int look, int tex, double glow) {
    materials.push_back({look, tex, 8u | unsigned(materials.size()) << 8, 0, glow, WHITE});
    return int(materials.size()) - 1;
}
int Model::picture(Texture p, bool solid) {
    if (solid)  // The game's shader multiplies the colour by the opacity.
        for (size_t i = 3; i < p.rgba.size(); i += 4) p.rgba[i] = 255;
    if (pictures.size() >= 400) throw Refuse("the model has too many pictures");
    pictures.push_back(shrinkPicture(std::move(p), side()));
    return int(pictures.size()) - 1;
}
void Model::count(size_t more) {
    if ((vertices += more) > 3'000'000) throw Refuse("the model is too large for the PS4");
}

// ---- Characters --------------------------------------------------------------------------------

int Body::boneOf(int64_t node) const {
    for (auto& [n, b] : bones)
        if (n == node) return b;
    return -1;
}
int64_t Body::nodeOf(int bone) const {
    for (auto& [n, b] : bones)
        if (b == bone) return n;
    return 0;
}
int Body::ours(int64_t node) const {
    for (; node; node = nodes.count(node) ? nodes.at(node).up : 0)
        if (int b = boneOf(node); b >= 0) return b;
    return nodeOf(HIPS) ? HIPS : CHEST;
}

void Body::fist(int64_t hand, int64_t fore, const Vec& grip, bool left) {  // Closes a hand that is flat. `grip` is the way the saber points.
    auto at = [&](int64_t n) { return place(nodes[n].at); };
    Vec way = unit(minus(at(hand), at(fore))), axis = aside(left ? grip : times(grip, -1), way);
    const std::vector<int64_t> fingers = nodes[hand].kids;
    int64_t thumb = 0;
    double best = -2;
    if (fingers.size() > 3)
        for (int64_t f : fingers)
            if (double d = dot(unit(minus(at(f), at(hand))), grip); d > best) best = d, thumb = f;
    for (int64_t finger : fingers) {
        std::vector<int64_t> chain{finger};
        while (!nodes[chain.back()].kids.empty()) chain.push_back(nodes[chain.back()].kids[0]);
        if (chain.size() < 2 || finger == thumb) continue;
        auto direction = [&](size_t i) { return unit(minus(at(chain[i + 1]), at(chain[i]))); };
        if (dot(direction(0), way) < 0.6 || dot(direction(chain.size() - 2), way) < 0.7) continue;  // Already bent.
        for (size_t i = 0; i < std::min<size_t>(3, chain.size()); ++i) {
            Mat m = around(at(chain[i]), axis, (i == 0 ? 60 : i == 1 ? 80 : 40) * M_PI / 180);
            std::vector<int64_t> todo{chain[i]};
            while (!todo.empty()) {
                Node& n = nodes[todo.back()];
                todo.pop_back();
                n.at = mul(m, n.at);
                todo.insert(todo.end(), n.kids.begin(), n.kids.end());
            }
        }
    }
}

void Body::finish(const std::array<Hold, 3>& hold, bool legs) {
    if (legs) {
        fist(nodeOf(HAND), nodeOf(FOREARM), hold[1].turn.z, true);
        fist(nodeOf(R_HAND), nodeOf(R_FOREARM), hold[2].turn.z, false);
    }
    std::array<std::optional<Vec>, BONES> rest;
    for (auto& [n, b] : bones)
        if (!rest[size_t(b)]) rest[size_t(b)] = place(nodes[n].at);
    const std::pair<Bone, Bone> near[] = {{HIPS, CHEST}, {SPINE, HIPS}, {CHEST, SPINE}, {NECK, HEAD}, {SHOULDER, ARM}, {R_SHOULDER, R_ARM}};
    for (auto [b, other] : near)
        if (!rest[b]) rest[b] = rest[other].value_or(Vec{0, 0, 0});
    for (int b = 0; b < BONES; ++b)
        if (!rest[size_t(b)]) rest[size_t(b)] = rest[b >= SHOULDER && b <= HAND ? HAND : b >= R_SHOULDER && b <= R_HAND ? R_HAND : HIPS].value_or(Vec{0, 0, 0});
    model.body.legs = legs;
    for (size_t b = 0; b < BONES; ++b)
        for (size_t k = 0; k < 3; ++k) model.body.rest[b][k] = float((*rest[b])[k]);
    for (size_t i = 0; i < 3; ++i) {
        Quat q = quatOf(hold[i].turn);
        for (size_t k = 0; k < 3; ++k) model.body.at[i].p[k] = float(hold[i].at[k]);
        for (size_t k = 0; k < 4; ++k) model.body.at[i].q[k] = float(q[k]);
    }
}

Skin Body::pack(const Weights& weights) {
    std::vector<std::pair<int, double>> sums;
    for (const auto& one : weights) {
        double w = one.second;
        if (!(w > 0)) continue;
        auto at = std::find_if(sums.begin(), sums.end(), [&](auto& s) { return s.first == one.first; });
        if (at == sums.end()) sums.push_back(one);
        else at->second += w;
    }
    std::stable_sort(sums.begin(), sums.end(), [](auto& a, auto& b) { return a.second > b.second; });
    if (sums.size() > 4) sums.resize(4);
    if (sums.empty()) sums.push_back({HIPS, 1});
    double total = 0;
    for (auto& s : sums) total += s.second;
    Skin out{};
    int left = 255;
    for (size_t i = 0; i < sums.size(); ++i) {
        int w = int(std::nearbyint(255 * sums[i].second / total));
        out[i] = uint8_t(sums[i].first), out[4 + i] = uint8_t(w), left -= w;
    }
    out[4] = uint8_t(out[4] + left);
    return out;
}

void Body::put(const Shape& shape, const std::vector<Skin>& skin, const std::vector<uint32_t>& triangles, bool flip, int material, const Uv& scale, const Uv& offset) {
    int look = model.materials[size_t(material)].kind;
    bool matte = look == BSM_MATTE || look == BSM_BLEND;
    std::vector<uint32_t> used[2];
    for (size_t i = 0; i + 2 < triangles.size(); i += 3) {
        uint32_t t[3] = {triangles[i], triangles[i + (flip ? 2 : 1)], triangles[i + (flip ? 1 : 2)]};
        bool face = skin[t[0]][0] == HEAD && skin[t[1]][0] == HEAD && skin[t[2]][0] == HEAD;  // Hidden from the player's own eyes.
        Part& part = model.parts[{face, material}];
        auto& known = used[face];
        if (known.empty()) known.assign(shape.pos.size(), UINT32_MAX);
        for (uint32_t v : t) {
            if (known[v] == UINT32_MAX) {
                model.count(1);
                known[v] = uint32_t(part.pos.size());
                double light = matte ? shade(toVec(shape.normal[v])) : 1;
                part.pos.push_back(shape.pos[v]), part.normal.push_back(shape.normal[v]);
                part.uv.push_back({shape.uv[v][0] * scale[0] + offset[0], shape.uv[v][1] * scale[1] + offset[1]});
                part.color.push_back(toColor(light, light, light, 1)), part.skin.push_back(skin[v]);
            }
            part.triangles.push_back(known[v]);
        }
    }
}

void pose(Shape& shape, const std::vector<Mat>& joints) {
    for (size_t v = 0; v < shape.pos.size(); ++v) {
        Mat m{};
        double total = 0;
        for (size_t k = 0; k < 4 && v < shape.joints.size(); ++k) {
            int j = shape.joints[v][k];
            double w = shape.weights[v][k];
            if (!(w > 0) || j < 0 || size_t(j) >= joints.size()) continue;
            for (size_t i = 0; i < 12; ++i) m[i] += joints[size_t(j)][i] * w;
            total += w;
        }
        if (total > 0)
            for (double& c : m) c /= total;
        else m = IDENTITY;
        Vec n = toVec(shape.normal[v]);
        shape.pos[v] = toPoint(point(m, toVec(shape.pos[v])));
        shape.normal[v] = toPoint(unit({m[0] * n[0] + m[1] * n[1] + m[2] * n[2], m[4] * n[0] + m[5] * n[1] + m[6] * n[2], m[8] * n[0] + m[9] * n[1] + m[10] * n[2]}));
    }
}

// ---- Shrinking and writing ---------------------------------------------------------------------

namespace {
struct Cell {
    int32_t place[3], uv[2];
    uint32_t facing;  // The rough direction keeps hard edges apart, and the place in the picture keeps seams.
    bool operator==(const Cell& o) const { return !memcmp(this, &o, sizeof o); }
};
struct CellHash {
    size_t operator()(const Cell& c) const {
        uint64_t h = 1469598103934665603u;
        uint32_t words[6];
        memcpy(words, &c, sizeof words);
        for (uint32_t w : words) h = (h ^ w) * 0x9E3779B97F4A7C15u, h ^= h >> 29;
        return h;
    }
};
size_t countOf(const std::map<PartKey, Part>& parts) {
    size_t n = 0;
    for (auto& [key, p] : parts) n += p.pos.size();
    return n;
}

template <class T>
std::vector<T> chosen(const std::vector<T>& all, const std::vector<uint32_t>& which) {
    std::vector<T> out;
    if (all.empty()) return out;
    out.reserve(which.size());
    for (uint32_t i : which) out.push_back(all[i]);
    return out;
}
Part choose(const Part& p, const std::vector<uint32_t>& which, std::vector<uint32_t> triangles) {
    return {chosen(p.pos, which), chosen(p.normal, which), chosen(p.uv, which), chosen(p.color, which), chosen(p.skin, which), std::move(triangles)};
}

// Merges close vertices until the model fits. Coarser cells are tried until it does.
void shrink(Model& model, size_t limit) {
    size_t total = countOf(model.parts);
    if (total <= limit) return;
    double size = 0;
    for (size_t k = 0; k < 3; ++k) {
        float low = INFINITY, high = -INFINITY;
        for (auto& [key, p] : model.parts)
            for (const Point& v : p.pos) low = std::min(low, v[k]), high = std::max(high, v[k]);
        size = std::max(size, double(high) - low);
    }
    double step = std::max(size, 1e-6) / 2000, seams = 32;
    struct Merged {
        std::vector<uint32_t> keep, into;
    };
    std::map<PartKey, Merged> merged;
    for (int tries = 0;; ++tries) {
        if (tries > 200) throw Refuse("the model is too large for the PS4");
        size_t n = 0;
        for (auto& [key, p] : model.parts) {
            Merged& m = merged[key];
            m.keep.clear(), m.into.clear();
            std::unordered_map<Cell, uint32_t, CellHash> cells;
            for (size_t v = 0; v < p.pos.size(); ++v) {
                Cell c;
                auto whole = [](double x) { return int32_t(std::nearbyint(std::clamp(x, -2e9, 2e9))); };
                c.facing = 0;
                for (size_t k = 0; k < 3; ++k) {
                    c.place[k] = whole(p.pos[v][k] / step);
                    c.facing |= unsigned(p.normal[v][k] > 0.3f) << k | unsigned(p.normal[v][k] < -0.3f) << (k + 3);
                }
                for (size_t k = 0; k < 2; ++k) c.uv[k] = whole(double(p.uv[v][k]) * seams);
                auto [at, fresh] = cells.emplace(c, uint32_t(m.keep.size()));
                if (fresh) m.keep.push_back(uint32_t(v));
                m.into.push_back(at->second);
            }
            n += m.keep.size();
        }
        if (n <= limit) break;
        if (tries > 12) seams *= 0.7;  // Models with countless small pieces in their pictures would never fit.
        step *= std::max(1.12, std::sqrt(double(n) / double(limit)));  // A surface's vertex count falls with the square of the cell size.
    }
    for (auto& [key, p] : model.parts) {
        Merged& m = merged[key];
        std::set<std::array<uint32_t, 3>> seen;
        std::vector<uint32_t> triangles;
        for (size_t i = 0; i + 2 < p.triangles.size(); i += 3) {
            std::array<uint32_t, 3> t{m.into[p.triangles[i]], m.into[p.triangles[i + 1]], m.into[p.triangles[i + 2]]};
            if (t[0] == t[1] || t[1] == t[2] || t[0] == t[2] || !seen.insert(t).second) continue;
            triangles.insert(triangles.end(), t.begin(), t.end());
        }
        p = choose(p, m.keep, std::move(triangles));
    }
}

std::vector<Part> split(const Part& p) {  // The game's meshes have at most 65535 vertices.
    std::vector<Part> out;
    std::vector<uint32_t> known(p.pos.size(), UINT32_MAX), which, triangles;
    auto close = [&] {
        if (!triangles.empty()) out.push_back(choose(p, which, triangles));
        for (uint32_t v : which) known[v] = UINT32_MAX;
        which.clear(), triangles.clear();
    };
    for (size_t i = 0; i + 2 < p.triangles.size(); i += 3) {
        if (which.size() + 3 > 65535) close();
        for (size_t k = 0; k < 3; ++k) {
            uint32_t v = p.triangles[i + k];
            if (known[v] == UINT32_MAX) known[v] = uint32_t(which.size()), which.push_back(v);
            triangles.push_back(known[v]);
        }
    }
    close();
    return out;
}

template <class T>
void putAll(Bytes& out, const std::vector<T>& list) {
    out.append(reinterpret_cast<const char*>(list.data()), list.size() * sizeof(T));
}
void putName(Bytes& out, std::string text) {
    for (char& c : text)
        if (uint8_t(c) < 32 || c == 127) c = ' ';
    text = trim(text);
    while (text.size() > 63) text = clip(text, codepoints(text) - 1);
    text.resize(64, '\0');
    out += text;
}

void write(Model& model, ModelFile& out) {
    static constexpr size_t LIMIT[] = {40000, 90000, 40000};
    out.before = int(countOf(model.parts));
    shrink(model, LIMIT[model.kind]);
    struct Mesh {
        int hand, material, node;
        Part part;
    };
    std::vector<Mesh> meshes;
    for (auto& [key, p] : model.parts)
        for (Part& one : split(p)) meshes.push_back({key.hand, key.material, key.node, std::move(one)});
    model.parts.clear();
    if (meshes.empty() && model.effects.empty() && model.emitters.empty()) throw Refuse("there is nothing in this model that the PS4 can show");
    // Only pictures that something uses.
    std::vector<int> number(model.pictures.size(), -1);
    std::vector<Bytes> pictures;
    std::vector<bool> used(model.materials.size());
    for (const Mesh& m : meshes) used[size_t(m.material)] = true;
    for (const bsm_fx& f : model.effects) used[f.mat] = true;
    for (const bsm_emitter& e : model.emitters)
        for (int m : {e.mat, e.trail})
            if (m >= 0) used[size_t(m)] = true;
    for (size_t i = 0; i < used.size(); ++i) {
        int& tex = model.materials[i].tex;
        if (tex < 0) continue;
        if (!used[i]) { tex = -1; continue; }
        int& n = number[size_t(tex)];
        if (n < 0) n = int(pictures.size()), pictures.push_back(encodePng(model.pictures[size_t(tex)]));
        tex = n;
    }
    if (pictures.size() > BSM_TEX || model.materials.size() > BSM_MAT || meshes.size() > BSM_MESH) throw Refuse("the model has too many parts for the PS4");
    Bytes& data = out.data;
    data = "BSM2";
    for (size_t n : {size_t(model.kind), size_t(model.hide), pictures.size(), model.materials.size(), meshes.size()}) putLe(data, uint32_t(n));
    putLe(data, float(model.trail));
    putName(data, model.name), putName(data, model.author);
    for (const Bytes& p : pictures) {
        putLe(data, uint32_t(p.size()));
        data += p;
        data.append((4 - p.size() % 4) % 4, '\0');
    }
    for (const Material& m : model.materials) {
        putLe(data, uint32_t(m.kind)), putLe(data, int32_t(m.tex)), putLe(data, uint32_t(m.custom)), putLe(data, uint32_t(m.light)), putLe(data, float(m.glow));
        for (double c : m.color) putLe(data, float(c));
    }
    for (const Mesh& m : meshes) {
        for (size_t n : {size_t(m.hand), size_t(m.material), m.part.pos.size(), m.part.triangles.size()}) putLe(data, uint32_t(n));
        putAll(data, m.part.pos), putAll(data, m.part.uv), putAll(data, m.part.color), putAll(data, m.part.triangles);
        if (model.kind == CHARACTER) putAll(data, m.part.skin);
        out.vertices += int(m.part.pos.size()), out.triangles += int(m.part.triangles.size() / 3);
    }
    if (model.kind == CHARACTER) data.append(reinterpret_cast<const char*>(&model.body), sizeof model.body);
    else if (const bool moves = !model.nodes.empty() || !model.emitters.empty(); moves || !model.effects.empty()) {
        putLe(data, uint32_t(model.effects.size())), putAll(data, model.effects);
        if (!moves) return;
        for (size_t n : {model.nodes.size(), model.emitters.size(), model.keys.size()}) putLe(data, uint32_t(n));
        putAll(data, model.nodes);
        for (const Mesh& m : meshes) putLe(data, int32_t(m.node));
        putAll(data, model.emitters), putAll(data, model.keys);
    }
}
}  // namespace

// ---- For the app -------------------------------------------------------------------------------

bool isModel(const std::string& fileName) {
    std::string name = lower(fileName);
    for (const char* end : {".saber", ".plat", ".avatar", ".vrm", ".json", ".reesaber"})
        if (endsWith(name, end)) return true;
    return false;
}

ModelFile convertModel(const std::string& fileName, std::string_view data) {
    std::string ending = lower(fileName.substr(std::min(fileName.size(), fileName.find_last_of('.'))));
    Model model;
    model.name = fileName.substr(0, fileName.size() - ending.size());
    if (ending == ".vrm") convertVrm(model, data);
    else if (ending == ".json" || ending == ".reesaber") convertPreset(model, data);
    else convertUnity(model, data);
    ModelFile out;
    model.name = withoutTags(model.name), model.author = withoutTags(model.author);
    write(model, out);
    auto check = std::make_unique<bsm>();  // With the plugin's own code: what it would not load must not be installed.
    if (const char* wrong = bsm_read(check.get(), reinterpret_cast<const uint8_t*>(out.data.data()), out.data.size())) throw Refuse(std::string("the model did not convert correctly: ") + wrong);
    out.kind = model.kind, out.name = trim(model.name), out.author = trim(model.author);
    out.missing.assign(model.missing.begin(), model.missing.end());
    return out;
}

ModelInfo readModel(std::string_view bsm) {
    if (bsm.size() < 156 || !startsWith(bsm, "BSM2") || readLe<uint32_t>(bsm, 4) > CHARACTER) throw Refuse("not a model for OrBeats");
    auto text = [&](size_t at) { return std::string(bsm.substr(at, bsm.substr(at, 64).find('\0') == bsm.npos ? 64 : bsm.substr(at, 64).find('\0'))); };
    return {int(readLe<uint32_t>(bsm, 4)), text(28), text(92)};
}

}  // namespace orb

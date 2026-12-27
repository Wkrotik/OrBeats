// VRM characters, version 0 or 1: glTF files whose bones have names. They stand with their arms out, palms down.
#include <algorithm>

#include "model_parts.h"

namespace orb {

namespace {
const char* const PARTS[] = {"Shoulder", "UpperArm", "LowerArm", "Hand", "UpperLeg", "LowerLeg", "Foot"};
constexpr int LEFT[] = {SHOULDER, ARM, FOREARM, HAND, THIGH, CALF, FOOT}, RIGHT[] = {R_SHOULDER, R_ARM, R_FOREARM, R_HAND, R_THIGH, R_CALF, R_FOOT};

struct Vrm {
    Model& model;
    Value g;
    std::string_view data;
    Body body;
    std::map<std::pair<int64_t, bool>, int> images;

    Vrm(Model& m, std::string_view file) : model(m), body(m) {
        if (!startsWith(file, "glTF")) throw Refuse("this is not a VRM character");
        size_t size = readLe<uint32_t>(file, 12);
        if (size > 64 << 20 || file.size() < 28 || size > file.size() - 28) throw Refuse("the model ends too early");
        g = parseJson(file.substr(20, size));
        data = file.substr(28 + size);
    }
    // Things are named by their place in a list. Our nodes are counted from 1, because 0 means none.
    static const Value& item(const Value& list, int64_t i) {
        if (i < 0 || size_t(i) >= list.items().size()) throw Refuse("the model is damaged");
        return list.items()[size_t(i)];
    }
    template <size_t N>
    static std::array<double, N> numbers(const Value* v, std::array<double, N> out) {
        if (v)
            for (size_t i = 0; i < N; ++i) out[i] = item(*v, int64_t(i)).num();
        return out;
    }
    std::string_view view(int64_t i, size_t& stride) {
        const Value& v = item(g.at("bufferViews"), i);
        size_t from = size_t(v.get("byteOffset").whole()), size = size_t(v.at("byteLength").whole());
        stride = size_t(v.get("byteStride").whole());
        if (from > data.size() || size > data.size() - from) throw Refuse("the model ends too early");
        return data.substr(from, size);
    }
    std::vector<double> read(int64_t i, size_t width) {
        const Value& a = item(g.at("accessors"), i);
        std::string type = a.at("type").str();
        size_t has = type == "SCALAR" ? 1 : type == "MAT4" ? 16 : type.size() == 4 && startsWith(type, "VEC") ? size_t(type[3] - '0') : 0;
        int64_t kind = a.at("componentType").whole();
        size_t one = kind == 5120 || kind == 5121 ? 1 : kind == 5122 || kind == 5123 ? 2 : 4, count = size_t(a.at("count").whole());
        if (has != width) throw Refuse("the model is damaged");
        if (!a.has("bufferView") || a.has("sparse") || kind < 5120 || kind > 5126 || kind == 5124) throw Refuse("a part is stored in a way that this app cannot read");
        size_t stride = 0;
        std::string_view from = view(a.at("bufferView").whole(), stride);
        if (!stride) stride = one * width;
        size_t first = size_t(a.get("byteOffset").whole());
        if (count > 12'000'000 || count * stride > from.size() + stride) throw Refuse("the model ends too early");
        bool scaled = a.on("normalized");
        std::vector<double> out(count * width);
        for (size_t k = 0; k < count; ++k)
            for (size_t c = 0; c < width; ++c) {
                size_t at = first + k * stride + c * one;
                double v = 0, most = 1;
                switch (kind) {
                case 5120: v = readLe<int8_t>(from, at), most = 127; break;
                case 5121: v = readLe<uint8_t>(from, at), most = 255; break;
                case 5122: v = readLe<int16_t>(from, at), most = 32767; break;
                case 5123: v = readLe<uint16_t>(from, at), most = 65535; break;
                case 5125: v = readLe<uint32_t>(from, at); break;
                case 5126: v = readLe<float>(from, at); break;
                }
                if (!(std::fabs(v) < 5e9)) throw Refuse("the model is damaged");
                out[k * width + c] = scaled ? v / most : v;
            }
        return out;
    }

    int image(int64_t i, bool solid) {
        auto [at, fresh] = images.try_emplace({i, solid}, -1);
        if (fresh)
            try {
                size_t stride;
                at->second = model.picture(decodePicture(view(item(g.at("images"), i).at("bufferView").whole(), stride)), solid);
            } catch (const Refuse& e) {
                model.missing.insert(std::string("a picture (") + e.what() + ")");
            }
        return at->second;
    }
    int surface(const Value* number) {
        Material m;
        const Value& from = number ? item(g.at("materials"), number->whole()) : EMPTY_OBJECT;
        const Value& flat = from.get("pbrMetallicRoughness", EMPTY_OBJECT);
        m.color = numbers<4>(flat.find("baseColorFactor"), WHITE);
        for (size_t c = 0; c < 4; ++c) {
            double& v = m.color[c];
            v = std::clamp(v, 0.0, 1.0);
            if (c < 3) v = v < 0.0031308 ? 12.92 * v : 1.055 * std::pow(v, 1 / 2.4) - 0.055;
        }
        m.kind = from.textOr("alphaMode", "OPAQUE") == "OPAQUE" ? BSM_MATTE : BSM_BLEND;
        if (const Value* t = flat.find("baseColorTexture")) {
            const Value& texture = item(g.at("textures"), t->at("index").whole());
            if (const Value* source = texture.find("source")) m.tex = image(source->whole(), m.kind == BSM_MATTE);
        }
        m.custom = from.on("doubleSided") ? 0 : 2u << 4;
        return model.material(m);
    }

    void primitive(const Value& part, int64_t node, const Value* skin) {
        const Value& a = part.at("attributes");
        if (part.has("mode") && part.at("mode").whole() != 4) return;
        Shape s;
        std::vector<double> pos = read(a.at("POSITION").whole(), 3), normal, uv;
        size_t count = pos.size() / 3;
        if (a.has("NORMAL")) normal = read(a.at("NORMAL").whole(), 3);
        if (a.has("TEXCOORD_0")) uv = read(a.at("TEXCOORD_0").whole(), 2);
        s.pos.resize(count), s.normal.assign(count, {0, 1, 0}), s.uv.assign(count, {0, 0});
        for (size_t v = 0; v < count; ++v) {
            s.pos[v] = {float(pos[v * 3]), float(pos[v * 3 + 1]), float(pos[v * 3 + 2])};
            if (v * 3 + 2 < normal.size()) s.normal[v] = {float(normal[v * 3]), float(normal[v * 3 + 1]), float(normal[v * 3 + 2])};
            if (v * 2 + 1 < uv.size()) s.uv[v] = {float(uv[v * 2]), float(1 - uv[v * 2 + 1])};
        }
        std::vector<uint32_t> triangles;
        if (part.has("indices"))
            for (double i : read(part.at("indices").whole(), 1)) {
                if (i < 0 || i >= double(count)) throw Refuse("the model is damaged");
                triangles.push_back(uint32_t(i));
            }
        else
            for (size_t i = 0; i < count; ++i) triangles.push_back(uint32_t(i));
        std::vector<Mat> places;
        std::vector<int> ours;
        std::vector<Skin> bones;
        if (skin && a.has("JOINTS_0")) {
            const Array& joints = skin->at("joints").items();
            std::vector<double> bind;
            if (skin->has("inverseBindMatrices")) bind = read(skin->at("inverseBindMatrices").whole(), 16);
            for (size_t j = 0; j < joints.size(); ++j) {
                Mat back = IDENTITY;
                if ((j + 1) * 16 <= bind.size())
                    for (size_t r = 0; r < 3; ++r)
                        for (size_t c = 0; c < 4; ++c) back[r * 4 + c] = bind[j * 16 + c * 4 + r];
                auto at = body.nodes.find(joints[j].whole() + 1);
                if (at == body.nodes.end()) throw Refuse("the model is damaged");
                places.push_back(mul(at->second.at, back)), ours.push_back(body.ours(at->first));
            }
            std::vector<double> which = read(a.at("JOINTS_0").whole(), 4), weights = read(a.at("WEIGHTS_0").whole(), 4);
            if (which.size() < count * 4 || weights.size() < count * 4) throw Refuse("the model is damaged");
            for (size_t v = 0; v < count; ++v) {
                Body::Weights w;
                std::array<int, 4> j;
                std::array<float, 4> share;
                for (size_t k = 0; k < 4; ++k) {
                    j[k] = which[v * 4 + k] < double(ours.size()) ? int(which[v * 4 + k]) : -1, share[k] = float(weights[v * 4 + k]);
                    if (j[k] >= 0) w.push_back({ours[size_t(j[k])], share[k]});
                }
                s.joints.push_back(j), s.weights.push_back(share), bones.push_back(Body::pack(w));
            }
        } else {
            s.joints.assign(count, {0, 0, 0, 0}), s.weights.assign(count, {1, 0, 0, 0});
            places.push_back(body.nodes[node].at);
            bones.assign(count, Body::pack({{body.ours(node), 1}}));
        }
        pose(s, places);
        body.put(s, bones, triangles, true, surface(part.find("material")), {1, 1}, {0, 0});  // glTF is mirrored against Unity.
    }

    void convert() {
        model.kind = CHARACTER;
        const Value& extensions = g.at("extensions");
        const Value* info = extensions.find("VRMC_vrm");
        bool one = info;
        if (!info) info = &extensions.at("VRM");
        const Value& meta = info->get("meta", EMPTY_OBJECT);
        for (const char* key : {"title", "name"})
            if (std::string name = meta.textOr(key, ""); !name.empty()) model.name = name;
        model.author = meta.textOr("author", "");
        if (const Value* list = meta.find("authors"); list && list->array()) {
            std::vector<std::string> names;
            for (const Value& n : list->items()) names.push_back(n.str());
            model.author = join(names, ", ");
        }
        std::map<std::string, int64_t> human;
        const Value& named = info->at("humanoid").at("humanBones");
        if (one)
            for (const Member& b : named.members()) human[b.key] = b.value.at("node").whole() + 1;
        else
            for (const Value& b : named.items()) human[b.at("bone").str()] = b.at("node").whole() + 1;

        const Array& nodes = g.at("nodes").items();
        std::vector<bool> child(nodes.size() + 1);
        for (size_t i = 0; i < nodes.size(); ++i)
            for (const Value& k : nodes[i].get("children", EMPTY_LIST).items()) {
                item(g.at("nodes"), k.whole());
                child[size_t(k.whole()) + 1] = true;
            }
        auto walk = [&](auto& self, int64_t id, const Mat& parent, int64_t up, int depth) -> void {
            if (depth > 250 || body.nodes.count(id)) throw Refuse("the model is damaged");
            const Value& n = nodes[size_t(id - 1)];
            Mat local;
            if (const Value* m = n.find("matrix")) {
                auto v = numbers<16>(m, {});
                for (size_t r = 0; r < 3; ++r)
                    for (size_t c = 0; c < 4; ++c) local[r * 4 + c] = v[c * 4 + r];
            } else local = trs(numbers<3>(n.find("translation"), {0, 0, 0}), numbers<4>(n.find("rotation"), {0, 0, 0, 1}), numbers<3>(n.find("scale"), {1, 1, 1}));
            Body::Node& node = body.nodes[id];
            node.at = mul(parent, local), node.up = up;
            for (const Value& k : n.get("children", EMPTY_LIST).items()) node.kids.push_back(k.whole() + 1), self(self, k.whole() + 1, node.at, id, depth + 1);
        };
        // Version 1 looks along +z, version 0 along -z.
        Mat mirror = trs({0, 0, 0}, {0, 0, 0, 1}, one ? Vec{-1, 1, 1} : Vec{1, 1, -1});
        for (size_t i = 1; i <= nodes.size(); ++i)
            if (!child[i]) walk(walk, int64_t(i), mirror, 0, 0);
        auto bone = [&](const std::string& name) {
            auto at = human.find(name);
            if (at == human.end() || !body.nodes.count(at->second)) throw Refuse("this character lacks a bone: " + name);
            return at->second;
        };
        auto ours = [&](const std::string& name, int b) {
            if (auto at = human.find(name); at != human.end() && body.nodes.count(at->second) && body.boneOf(at->second) < 0) body.bones.push_back({at->second, b});
        };
        ours("hips", HIPS), ours("spine", SPINE), ours("chest", CHEST), ours("neck", NECK), ours("head", HEAD);
        for (size_t i = 0; i < std::size(PARTS); ++i) ours(std::string("left") + PARTS[i], LEFT[i]), ours(std::string("right") + PARTS[i], RIGHT[i]);
        ours("upperChest", CHEST);
        for (const char* name : {"hips", "head", "leftHand", "leftLowerArm", "leftUpperArm", "rightHand", "rightLowerArm", "rightUpperArm"}) bone(name);
        for (size_t i = 0; i < nodes.size(); ++i) {  // A sleeve that has to point where the arm does.
            const Value& aim = nodes[i].get("extensions", EMPTY_OBJECT).get("VRMC_node_constraint", EMPTY_OBJECT).get("constraint", EMPTY_OBJECT).get("aim", EMPTY_OBJECT);
            if (!aim.has("source")) continue;
            auto at = body.nodes.find(aim.at("source").whole() + 1);
            if (int b = at == body.nodes.end() ? -1 : body.boneOf(at->second.up); b >= 0 && body.boneOf(int64_t(i) + 1) < 0) body.bones.push_back({int64_t(i) + 1, b});
        }
        auto at = [&](const std::string& name) { return place(body.nodes[bone(name)].at); };
        Vec eye = plus(at("head"), {0, 0.07, 0.08});
        if (one && info->has("lookAt") && info->at("lookAt").has("offsetFromHeadBone")) eye[1] += numbers<3>(info->at("lookAt").find("offsetFromHeadBone"), {})[1] - 0.07;
        double y = 0, z = 0, eyes = 0;
        for (const char* name : {"leftEye", "rightEye"})
            if (human.count(name)) y += at(name)[1], z += at(name)[2], ++eyes;
        if (eyes) eye[1] = y / eyes, eye[2] = z / eyes + 0.03;
        std::array<Body::Hold, 3> hold;
        hold[0] = {{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}}, eye};
        for (size_t i = 1; i < 3; ++i) {
            std::string side = i == 1 ? "left" : "right";
            Vec hand = at(side + "Hand"), finger = human.count(side + "MiddleProximal") ? at(side + "MiddleProximal") : hand;
            Vec way = unit(minus(hand, at(side + "LowerArm"))), palm = unit(plus({0, -1, 0}, way, way[1]));
            // The saber leaves the fist on the side of the thumb, leaning towards the knuckles.
            Vec forward = unit(plus(aside({0, 0, 1}, way), way, 0.6)), high = aside(times(way, -1), forward);
            Vec reach = minus(finger, hand);
            double length = std::sqrt(dot(reach, reach));
            if (!(length > 0)) length = 0.09;
            hold[i] = {{cross(high, forward), high, forward}, plus(plus(hand, way, length * 0.95), palm, 0.3 * length)};
        }
        body.finish(hold, true);
        for (size_t i = 0; i < nodes.size(); ++i)
            if (const Value* mesh = nodes[i].find("mesh"); mesh && body.nodes.count(int64_t(i) + 1)) {
                const Value* skin = nodes[i].find("skin");
                if (skin) skin = &item(g.at("skins"), skin->whole());
                for (const Value& part : item(g.at("meshes"), mesh->whole()).at("primitives").items()) primitive(part, int64_t(i) + 1, skin);
            }
    }
};
}  // namespace

void convertVrm(Model& model, std::string_view file) { Vrm(model, file).convert(); }

}  // namespace orb

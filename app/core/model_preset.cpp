// ReeSabers presets. How their numbers are meant follows the MIT-licensed https://github.com/asdodod/saber-preset-converter
#include <algorithm>
#include <functional>

#include "model_parts.h"

namespace orb {

namespace {
using Rgba = std::array<double, 4>;
constexpr int ROWS = BSM_FX_ROWS, COLS = BSM_FX_COLS;

double real(const Value& from, std::string_view key, double fallback) {
    const Value* v = from.find(key);
    double out = !v || v->null() ? fallback : v->boolean() ? double(v->flag()) : v->num();
    if (!(std::fabs(out) < 1e9)) throw Refuse("the preset is damaged");
    return out;
}
int64_t whole(const Value& from, std::string_view key, int64_t fallback) { return int64_t(real(from, key, double(fallback))); }
const Value& part(const Value& from, std::string_view key) {
    const Value* v = from.find(key);
    return v && v->truthy() ? *v : EMPTY_OBJECT;
}
const Array& children(const Value& from) {
    const Value* v = from.find("Children");
    return (v && v->array() ? *v : EMPTY_LIST).items();
}
Rgba colorOf(const Value& v, const Rgba& fallback) { return {real(v, "r", fallback[0]), real(v, "g", fallback[1]), real(v, "b", fallback[2]), real(v, "a", fallback[3])}; }
double bound(double v) { return std::clamp(v, 0.0, 1.0); }

// Value of a preset's curve. Kinds: 0 eased, 1 straight, 2 steps, 3 smooth, drawn as eased.
Rgba curve4(const Value& c, double t, const Rgba& fallback) {
    const Value& points = part(c, "controlPoints");
    if (!points.array()) return fallback;
    const Array& list = points.items();
    auto value = [&](size_t i) {
        const Value& v = list[i].at("value");
        return v.object() ? colorOf(v, WHITE) : Rgba{v.num(), 0, 0, 0};
    };
    auto time = [&](size_t i) { return list[i].at("time").num(); };
    size_t i = 0;
    for (size_t n = 0; n < list.size(); ++n)
        if (time(n) <= t) i = n;
    if (t <= time(0) || i == list.size() - 1) return value(i);
    double a = time(i), b = time(i + 1), u = b > a ? (t - a) / (b - a) : 1;
    int64_t kind = whole(c, "interpolationType", 1);
    Rgba out = value(i), to = value(i + 1);
    if (kind == 2) return out;
    if (kind != 1) u = u * u * (3 - 2 * u);
    for (size_t k = 0; k < 4; ++k) out[k] += (to[k] - out[k]) * u;
    return out;
}
double curve(const Value& c, double t, double fallback) { return curve4(c, t, {fallback, 0, 0, 0})[0]; }
Rgba product(Rgba a, const Rgba& b) {
    for (size_t i = 0; i < 4; ++i) a[i] *= b[i];
    return a;
}

Mat localOf(const Value& t) {
    auto vec = [&](const char* key, double d) { const Value& v = part(t, key); return Vec{real(v, "x", d), real(v, "y", d), real(v, "z", d)}; };
    Vec r = times(vec("Rotation", 0), M_PI / 360);  // Unity turns by z, then x, then y.
    double a = std::sin(r[0]), b = std::cos(r[0]), c = std::sin(r[1]), d = std::cos(r[1]), e = std::sin(r[2]), f = std::cos(r[2]);
    return trs(vec("Position", 0), {a * d * f + b * c * e, b * c * f - a * d * e, b * d * e - a * c * f, b * d * f + a * c * e}, vec("Scale", 1));
}

Bytes base64(const std::string& text) {
    Bytes out;
    unsigned bits = 0, have = 0;
    for (char c : text) {
        int v = c >= 'A' && c <= 'Z' ? c - 'A' : c >= 'a' && c <= 'z' ? c - 'a' + 26 : c >= '0' && c <= '9' ? c - '0' + 52 : c == '+' || c == '-' ? 62 : c == '/' || c == '_' ? 63 : -1;
        if (v < 0) continue;
        bits = bits << 6 | unsigned(v), have += 6;
        if (have >= 8) have -= 8, out += char(bits >> have & 255);
    }
    return out;
}
std::string baseName(const std::string& path) { return path.substr(path.find_last_of("/\\") + 1); }

Texture softStreak() {  // A streak that is round and brightest near its head.
    Texture p{16, 32, {}};
    for (int y = 0; y < 32; ++y)
        for (int x = 0; x < 16; ++x) {
            double v = 1 - (y + 0.5) / 32, side = std::max(0.0, 1 - std::fabs(2 * (x + 0.5) / 16 - 1));
            p.rgba.insert(p.rgba.end(), {255, 255, 255, uint8_t(std::nearbyint(255 * std::pow(side, 1.5) * std::min(1.0, v / 0.15) * (1 - v)))});
        }
    return p;
}

struct Tint {  // A colour split into its fixed part, how much of the saber's colour is in it, and its glow.
    Vec fixed;
    double live, glow, opacity = 1;
};

struct Preset {
    Model& model;
    std::map<std::string, Bytes> assets;
    std::map<std::string, int> pictures;
    Value preset;
    double last = 0;
    size_t steps = 0;
    struct Ring {
        double z, radius, along;
        Tint look;
    };
    struct {
        double size = 0, frames = 0;
        std::vector<Ring> rings;
        Vec a, b;
    } swept;  // The blade that gets the motion blur.

    explicit Preset(Model& m) : model(m) {}

    static Tint look(Rgba c, const Value* override, double gain) {
        const Value& o = override && override->truthy() ? *override : EMPTY_OBJECT;
        Tint out{{c[0], c[1], c[2]}, 0, std::max(0.0, c[3] * gain * real(o, "fakeGlowMultiplier", 1))};
        Vec& rgb = out.fixed;
        int64_t kind = whole(o, "type", 3);
        if (kind == 3) out.live = std::max(0.0, rgb[0] - std::min(rgb[1], rgb[2])), rgb[0] -= out.live;  // Red in a preset stands for the saber's colour.
        else {
            for (double& v : rgb) v = std::max(0.0, v);
            double top = std::max({rgb[0], rgb[1], rgb[2]}), low = std::min({rgb[0], rgb[1], rgb[2]}), span = top - low, h = 0, s = top > 0 ? span / top : 0;
            if (span > 0) h = top == rgb[0] ? (rgb[1] - rgb[2]) / span : top == rgb[1] ? 2 + (rgb[2] - rgb[0]) / span : 4 + (rgb[0] - rgb[1]) / span;
            h = h / 6 - std::floor(h / 6);
            if (kind == 1) h = real(o, "hue", 0);
            if (kind == 2) h += real(o, "hue", 0);
            h = (h - std::floor(h)) * 6, s *= std::min(1.0, real(o, "saturation", 1)), top *= real(o, "value", 1);
            for (size_t i = 0; i < 3; ++i) {
                double k = std::fmod((i == 0 ? 5 : i == 1 ? 3 : 1) + h, 6);
                rgb[i] = std::max(0.0, top - top * s * std::clamp(std::min(k, 4 - k), 0.0, 1.0));
            }
        }
        for (double& v : rgb) v = std::max(0.0, v);
        double top = std::max({1.0, out.live, rgb[0], rgb[1], rgb[2]});  // Brighter than white becomes glow.
        rgb = times(rgb, 1 / top), out.live /= top, out.glow = std::min(1.0, out.glow * top);
        return out;
    }

    int image(const Value* id) {
        if (!id || !id->text() || id->str().empty() || lower(id->str()) == "none" || lower(id->str()) == "whitepixel.png") return -1;
        auto [at, fresh] = pictures.try_emplace(id->str(), -1);
        if (fresh)
            try {
                auto file = assets.find(baseName(id->str()));
                if (file == assets.end()) throw Refuse("missing");
                at->second = model.picture(decodePicture(file->second), false);
            } catch (const Refuse&) {
                model.missing.insert("the picture " + id->str());
            }
        return at->second;
    }

    using Coloring = std::function<ColorOf(double, double)>;
    bsm_fx effect(int kind, int mat, double queue, double length, double width, const Vec& a, const Vec& b, const std::function<double(double)>& size, const Coloring& color) {
        bsm_fx fx{};
        fx.kind = uint32_t(kind), fx.mat = uint32_t(mat), fx.queue = uint32_t(std::clamp(queue, 0.0, 5000.0));
        fx.length = float(std::clamp(length, 0.0, 1.0)), fx.width = float(width);
        for (size_t k = 0; k < 3; ++k) fx.from[k] = float(a[k]), fx.to[k] = float(b[k]);
        for (int r = 0; r < ROWS; ++r) {
            fx.scale[r] = float(size(double(r) / (ROWS - 1)));
            for (int c = 0; c < COLS; ++c) {
                ColorOf v = color(double(r) / (ROWS - 1), double(c) / (COLS - 1));
                for (size_t k = 0; k < 5; ++k) fx.color[r][c][k] = float(std::clamp(v[k], 0.0, 100.0));
            }
        }
        return fx;
    }
    void add(const bsm_fx& fx) {
        if (model.effects.size() < BSM_FX) model.effects.push_back(fx);
        else model.missing.insert("some of its many trails");
    }

    // What makes an effect follow the swing. ReeSabers does not publish its list of values; 2 and 4 fit the speed.
    std::vector<bsm_driver> drivers(const Value& mask) {
        std::vector<bsm_driver> out;
        const Value& list = part(mask, "drivers");
        for (size_t i = 0; list.array() && i < std::min<size_t>(BSM_DRIVERS, list.items().size()); ++i) {
            const Value &d = list.items()[i], &m = part(d, "mappings");
            bsm_driver one{};
            bool any = false;
            for (int r = 0; r < ROWS; ++r) {
                one.alpha[r] = float(curve(part(m, "alphaOverValue"), double(r) / (ROWS - 1), 1)), one.scale[r] = float(curve(part(m, "scaleOverValue"), double(r) / (ROWS - 1), 1));
                any |= one.alpha[r] != 1 || one.scale[r] != 1;
            }
            if (!any) continue;
            int64_t kind = whole(d, "valueType", 0);
            one.type = kind == 2 || kind == 4 ? BSM_SPEED : kind == 9 ? BSM_LOOP : 0;
            if (!one.type) { model.missing.insert("something that follows the swing"); continue; }
            one.from = float(real(m, "valueFrom", 0)), one.to = float(real(m, "valueTo", 1));
            one.rise = float(real(d, "increaseResistance", 0)), one.fall = float(real(d, "decreaseResistance", 0));
            out.push_back(one);
        }
        return out;
    }
    static void put(bsm_fx& fx, const std::vector<bsm_driver>& list) {
        fx.ndriver = uint32_t(list.size());
        std::copy(list.begin(), list.end(), fx.driver);
    }

    // A trail: the line behind one point of the blade (type 0) or the sheet behind the blade (type 1).
    void ribbon(const Value& c, const Mat& at, const Value* override) {
        const Value &mat = part(c, "MaterialSettings"), &general = part(mat, "generalSettings"), &mask = part(mat, "maskSettings");
        const Value &along = part(mask, "lengthMappings"), &across = part(mask, "widthMappings");
        double offset = real(mat, "offset", 1), width = real(mat, "width", 1), length = real(part(c, "MeshSettings"), "TrailLength", 0.16);
        int64_t mode = whole(general, "blendingMode", 0);
        if (length <= 0 || width <= 0) return;
        if (mat.on("materialType")) model.missing.insert("distortion");
        std::vector<Rgba> tints;  // At full speed: they do not change while playing.
        if (const Value& list = part(mask, "drivers"); list.array())
            for (const Value& d : list.items())
                if (d.on("valueType")) tints.push_back(curve4(part(part(d, "mappings"), "colorOverValue"), 1, WHITE));
        double glow = 0;
        auto color = [&](double t, double u) -> ColorOf {  // The columns run from the hilt to the tip, the preset's width from the tip down.
            u = 1 - u;
            Rgba c4 = product(curve4(part(along, "colorOverValue"), t, {1, 0, 0, 1}), curve4(part(across, "colorOverValue"), u, WHITE));
            for (const Rgba& tint : tints) c4 = product(c4, tint);
            double clear = bound(curve(part(along, "alphaOverValue"), t, 1) * curve(part(across, "alphaOverValue"), u, 1));
            Tint l = look(c4, override, 1);
            if (mode == 2) return {0, 0, 0, 0, clear * (1 - std::max({l.live, l.fixed[0], l.fixed[1], l.fixed[2]}))};  // Darkening: black where the colour is dark.
            glow = std::max(glow, l.glow * clear);
            return {l.fixed[0], l.fixed[1], l.fixed[2], l.live, clear};
        };
        bool blade = whole(mat, "trailType", 1) == 1;
        Vec tip = point(at, {0, 0, offset});
        bsm_fx fx = effect(blade ? BSM_BLADE : BSM_TIP, 0, real(general, "renderQueue", 3000), length, width, blade ? point(at, {0, 0, offset - width}) : tip, tip,
                           [&](double t) { return curve(part(along, "scaleOverValue"), t, 1); }, color);
        put(fx, drivers(mask));
        fx.mat = uint32_t(model.effectMaterial(mode == 0 ? BSM_ADD : BSM_BLEND, image(general.find("customTextureId")), glow >= 0.08 ? glow : 0));
        add(fx);
    }

    // Sparks: all the time, or a burst when a note is cut.
    void spray(const Value& c, const Mat& at, const Value* override) {
        const Value &mat = part(c, "MaterialSettings"), &spawn = part(c, "SpawnSettings"), &physics = part(c, "PhysicsSettings"), &trigger = part(c, "TriggerSettings");
        const Value &mask = part(mat, "maskSettings"), &along = part(mask, "lengthMappings"), &life = part(mask, "lifetimeMappings");
        auto color = [&](double t, double u) -> ColorOf {
            Tint l = look(product(curve4(part(along, "colorOverValue"), u, {1, 0, 0, 1}), curve4(part(life, "colorOverValue"), t, WHITE)), override, 1);
            return {l.fixed[0], l.fixed[1], l.fixed[2], l.live, bound(curve(part(along, "alphaOverValue"), u, 1) * curve(part(life, "alphaOverValue"), t, 1))};
        };
        // The preset's layers of light become one soft streak as wide as the brightest layer.
        double brightest = -INFINITY, wide = 1;
        if (const Value& layers = part(part(mat, "textureSettings"), "layers"); layers.array())
            for (const Value& l : layers.items())
                if (double i = real(l, "intensity", 1); i > brightest) brightest = i, wide = real(part(l, "scale"), "x", 1);
        double width = real(mat, "trailWidth", 0.02) * std::clamp(wide, 0.05, 1.0);
        auto [streak, fresh] = pictures.try_emplace("/soft streak", -1);
        if (fresh) streak->second = model.picture(softStreak(), false);
        auto end = [&](const char* key) { return point(at, {0, 0, real(spawn, key, 1)}); };
        bsm_fx fx = effect(BSM_SPARKS, model.effectMaterial(BSM_ADD, streak->second, 1), real(part(mat, "generalSettings"), "renderQueue", 3000), real(part(c, "TrailSettings"), "Length", 0.1), width,
                           end("MinBladeOffset"), end("MaxBladeOffset"), [&](double t) { return curve(part(life, "scaleOverValue"), t, 1); }, color);
        const Value& d = part(spawn, "SpawnDriver");
        bsm_driver rate{};
        rate.type = BSM_SPEED, rate.from = float(real(d, "valueFrom", 0)), rate.to = float(real(d, "valueTo", 1));
        rate.rise = float(real(d, "increaseResistance", 0)), rate.fall = float(real(d, "decreaseResistance", 0));
        for (int r = 0; r < ROWS; ++r) rate.alpha[r] = float(std::max(0.0, curve(part(d, "multiplierOverValue"), double(r) / (ROWS - 1), 1))), rate.scale[r] = 1;
        if (*std::min_element(rate.alpha, rate.alpha + ROWS) != *std::max_element(rate.alpha, rate.alpha + ROWS)) put(fx, {rate});
        const Value& gravity = part(physics, "Gravity");
        fx.count = float(real(part(c, "MeshSettings"), "ParticlesCount", 100)), fx.share = float(real(trigger, "percentage", 1)), fx.period = float(real(trigger, "period", 0.05));
        fx.spread = float(real(trigger, "burstSpread", 0)), fx.life[0] = float(real(spawn, "MinLifetime", 0.1)), fx.life[1] = float(real(spawn, "MaxLifetime", 0.5));
        fx.mass[0] = float(real(spawn, "MinParticleMass", 1)), fx.mass[1] = float(real(spawn, "MaxParticleMass", 1));
        fx.random = float(real(spawn, "RandomSpawnVelocity", 0)), fx.inertia = float(real(spawn, "BladeInertiaMultiplier", 0)), fx.damping = float(real(physics, "DampingCoefficient", 0));
        fx.gravity[0] = float(real(gravity, "x", 0)), fx.gravity[1] = float(real(gravity, "y", 0)), fx.gravity[2] = float(real(gravity, "z", 0));
        fx.trigger = uint32_t(std::clamp<int64_t>(whole(trigger, "type", 0), 0, 2));
        if (fx.trigger == BSM_MISS) model.missing.insert("sparks after a miss");
        add(fx);
    }

    // Adds triangles in the colours of `looks`, one for each vertex.
    void surface(Shape& s, const Mat& at, const std::vector<Tint>& looks, unsigned cull, int tex) {
        NormalMatrix turn(at);
        for (Point& p : s.pos) p = toPoint(point(at, toVec(p)));
        for (Point& n : s.normal) n = toPoint(turn(toVec(n)));
        std::map<int, std::vector<uint32_t>> used;
        const auto& tri = s.triangles[0];
        for (size_t i = 0; i + 2 < tri.size(); i += 3) {
            uint32_t t[3] = {tri[i], tri[i + (turn.det < 0 ? 2 : 1)], tri[i + (turn.det < 0 ? 1 : 2)]};
            double fixed = 0, live = 0, glow = 0, opacity = 0;
            for (uint32_t v : t) {
                const Tint& l = looks[v];
                fixed = std::max({fixed, l.fixed[0], l.fixed[1], l.fixed[2]}), live = std::max(live, l.live), glow += l.glow / 3, opacity += l.opacity / 3;
            }
            if (opacity < 0.02) continue;
            bool solid = opacity > 0.97, glows = glow >= 0.08;
            double level = 0;
            if (glows)
                for (double x : {0.1, 0.25, 0.5, 0.75, 1.0})
                    if (!level || std::fabs(x - glow) < std::fabs(level - glow)) level = x;
            int first = !solid ? BSM_BLEND : glows ? BSM_GLOW : BSM_MATTE;
            // A material is one colour, so a mix of fixed and saber colour is drawn twice, the second time added on top.
            auto layer = [&](int kind, unsigned custom) {
                int mat = model.material({kind, tex, custom | cull << 4, 0, kind == BSM_ADD ? 0 : level, WHITE});
                Part& p = model.parts[{0, mat}];
                auto& known = used[mat];
                if (known.empty()) known.assign(s.pos.size(), UINT32_MAX);
                for (uint32_t v : t) {
                    if (known[v] == UINT32_MAX) {
                        model.count(1);
                        known[v] = uint32_t(p.pos.size());
                        double light = glows ? 1 : shade(toVec(s.normal[v]));
                        Vec c = custom ? Vec{looks[v].live, looks[v].live, looks[v].live} : looks[v].fixed;
                        p.pos.push_back(s.pos[v]), p.normal.push_back(s.normal[v]), p.uv.push_back(s.uv[v]);
                        p.color.push_back(toColor(c[0] * light, c[1] * light, c[2] * light, solid ? 1 : looks[v].opacity));
                    }
                    p.triangles.push_back(known[v]);
                }
            };
            if (live > 0.02) layer(first, 1);
            if (fixed > 0.02 || live <= 0.02) layer(live > 0.02 ? BSM_ADD : first, 0);
        }
    }

    // A tube along the saber whose width, colour, opacity and glow follow curves from base to tip.
    void blade(const Value& c, bool old, const Mat& at, const Value* override) {
        const Value &mesh = part(c, old ? "SaberSettings" : "MeshSettings"), &mat = old ? mesh : part(c, "MaterialSettings"), &mask = part(mat, "maskSettings");
        const Value &map = part(mask, "bladeMappings"), &side = part(mask, "surfaceAngleMappings"), &profile = part(mesh, "saberProfile"), &grip = old ? part(mask, "handleMask") : EMPTY_OBJECT;
        double z0 = real(mesh, "zOffsetFrom", 0), z1 = real(mesh, "zOffsetTo", 1);
        double radius = mesh.has("radius") ? real(mesh, "radius", 0) : real(mesh, "thickness", 1) * 0.0112;
        std::set<double> marks;
        for (int i = 0; i < 25; ++i) marks.insert(i / 24.0);
        for (const Value* v : {&profile, &part(map, "colorOverValue"), &part(map, "alphaOverValue"), &part(map, "scaleOverValue"), &grip})
            if (const Value& points = part(*v, "controlPoints"); points.array())
                for (const Value& p : points.items()) {
                    double t = p.at("time").num();
                    marks.insert(bound(t - 1e-5)), marks.insert(bound(t));
                }
        if (marks.size() > 2000) throw Refuse("the preset is too large");
        // A colour that depends on the viewing angle becomes its average.
        Rgba tint{};
        double clear = 0;
        for (int i = 0; i < 33; ++i) {
            Rgba one = curve4(part(side, "colorOverValue"), i / 32.0, WHITE);
            for (size_t k = 0; k < 4; ++k) tint[k] += one[k] / 33;
            clear += curve(part(side, "alphaOverValue"), i / 32.0, 1) / 33;
        }
        const Value* own = mat.find("handleColor");
        Rgba handle = own && own->truthy() ? colorOf(*own, {0, 0, 0, 0}) : Rgba{0.1, 0.1, 0.1, 0};
        handle[3] = 0;
        std::vector<Ring> rings;
        for (double t : marks) {
            Rgba col = curve4(part(map, "colorOverValue"), t, {1, 0, 0, 1});
            if (old) {  // The older kind paints its handle over the blade.
                double h = bound(curve(grip, t, 0));
                for (size_t k = 0; k < 4; ++k) col[k] += (handle[k] - col[k]) * h;
            }
            Tint l = look(product(col, tint), override, real(mat, "glowMultiplier", 1));
            l.opacity = bound(curve(part(map, "alphaOverValue"), t, 1) * clear);
            rings.push_back({z0 + (z1 - z0) * t, std::fabs(radius * curve(profile, t, 1) * curve(part(map, "scaleOverValue"), t, 1)), t, l});
        }
        if (!drivers(mask).empty()) model.missing.insert("a blade that changes with the swing");
        double frames = real(mat, "blurFrames", 0), light = 0;
        Vec a = point(at, {0, 0, z0}), b = point(at, {0, 0, z1}), way = minus(b, a);
        double far = std::sqrt(dot(way, way));
        for (const Ring& r : rings) light += std::max({r.look.live, r.look.fixed[0], r.look.fixed[1], r.look.fixed[2]}) * r.look.opacity / double(rings.size());
        if (frames > 0 && far > 0.3 && light > 0.15 && far * light > swept.size) swept = {far * light, std::min(frames, 10.0), rings, a, b};
        int n = int(std::clamp<int64_t>(whole(mesh, "verticalResolution", 12), 2, 24));  // 2 is a flat strip.
        Shape s;
        std::vector<Tint> looks;
        auto ring = [&](double z, double r, double v, const Tint& l, double cap) {
            for (int i = 0; i <= n; ++i) {
                double angle = 2 * M_PI * i / n;
                s.pos.push_back(toPoint({r * std::sin(angle), r * std::cos(angle), z})), s.uv.push_back({float(double(i) / n), float(v)}), looks.push_back(l);
                s.normal.push_back(cap != 0 ? Point{0, 0, float(cap)} : toPoint({std::sin(angle), std::cos(angle), 0}));
            }
        };
        for (const Ring& r : rings) ring(r.z, r.radius, r.along, r.look, 0);
        auto cap = [&](const Ring& end, const char* key, double facing) {
            const Value* on = mesh.find(key);
            if ((on && !on->truthy()) || end.radius <= 1e-6 || n <= 2) return;
            for (double r : {0.0, end.radius}) ring(end.z, r, end.along, end.look, z1 >= z0 ? facing : -facing);
        };
        cap(rings.front(), "startCap", -1), cap(rings.back(), "endCap", 1);
        s.triangles.resize(1);
        uint32_t row = uint32_t(n) + 1, all = uint32_t(s.pos.size()) / row, tube = uint32_t(rings.size());
        auto band = [&](uint32_t j) {  // Between one ring and the next.
            for (uint32_t k = 0; k < uint32_t(n); ++k) {
                uint32_t p = j * row + k;
                const uint32_t six[] = {p, p + row, p + 1, p + 1, p + row, p + row + 1};
                for (size_t t = 0; t < 6; t += 3)
                    if (s.pos[six[t]] != s.pos[six[t + 1]] && s.pos[six[t + 1]] != s.pos[six[t + 2]] && s.pos[six[t]] != s.pos[six[t + 2]]) s.triangles[0].insert(s.triangles[0].end(), six + t, six + t + 3);
            }
        };
        for (uint32_t j = 0; j + 1 < tube; ++j) band(j);
        for (uint32_t j = tube; j + 1 < all; j += 2) band(j);
        unsigned cull = unsigned(whole(mat, "cullMode", 0)) & 3;
        // A shell drawn before the rest and without depth lies behind everything, so only its far side may show.
        const Value* depth = mat.find("depthWrite");
        if (!cull && depth && depth->boolean() && !depth->flag() && real(mat, "renderQueue", 0) < last) cull = 1;
        outward(s);
        surface(s, at, looks, cull, image(part(c, "TexturesSettings").find("mainTextureId")));
    }

    void object(const Value& c, const Mat& at, const Value* override) {
        const Value &mesh = part(c, "MeshSettings"), &mat = part(c, "MaterialSettings");
        const Value* id = mesh.find("modelId");
        std::string name = id && id->text() ? baseName(id->str()) : "";
        auto file = assets.find(name);
        if (!endsWith(lower(name), ".obj") || file == assets.end()) {
            model.missing.insert("the shape " + (name.empty() ? "of a part" : name));
            return;
        }
        double scale = real(mesh, "scale", 1);
        Vec size{scale, scale, scale};
        for (size_t k = 0; k < 3; ++k)
            if (mesh.on(std::string("mirror") + "XYZ"[k])) size[k] = -scale;
        std::vector<Point> v;
        std::vector<Uv> vt;
        Shape s;
        s.triangles.resize(1);
        const Bytes& text = file->second;
        for (size_t from = 0; from < text.size();) {
            size_t to = std::min(text.find('\n', from), text.size());
            std::vector<std::string> w(1);
            for (size_t i = from; i < to; ++i) {
                if (strchr(" \t\r", text[i])) { if (!w.back().empty()) w.emplace_back(); }
                else w.back() += text[i];
            }
            if (w.back().empty()) w.pop_back();
            from = to + 1;
            if (w.empty()) continue;
            auto number = [&](size_t i) { return i < w.size() ? strtod(w[i].c_str(), nullptr) : 0; };
            if (w[0] == "v") v.push_back(toPoint({number(1) * size[0], number(2) * size[1], number(3) * size[2]}));
            else if (w[0] == "vt") vt.push_back({float(number(1)), float(number(2))});
            else if (w[0] == "f") {
                auto corner = [&](size_t i) {  // Numbered from 1, or backwards from the end.
                    auto index = [](long n, size_t count) {
                        long n0 = n > 0 ? n - 1 : long(count) + n;
                        if (n0 < 0 || size_t(n0) >= count) throw Refuse("a shape is damaged");
                        return size_t(n0);
                    };
                    size_t slash = w[i].find('/');
                    s.triangles[0].push_back(uint32_t(s.pos.size()));
                    s.pos.push_back(v.empty() ? throw Refuse("a shape is damaged") : v[index(atol(w[i].c_str()), v.size())]);
                    long t = slash == w[i].npos ? 0 : atol(w[i].c_str() + slash + 1);
                    s.uv.push_back(t && !vt.empty() ? vt[index(t, vt.size())] : Uv{0, 0});
                };
                for (size_t i = 2; i + 1 < w.size(); ++i) corner(1), corner(i), corner(i + 1);
                model.count(0);
                if (s.pos.size() > 2'000'000) throw Refuse("the model is too large for the PS4");
            }
        }
        for (size_t i = 0; i + 2 < s.pos.size(); i += 3) {
            Vec a = toVec(s.pos[i]);
            s.normal.insert(s.normal.end(), 3, toPoint(unit(cross(minus(toVec(s.pos[i + 1]), a), minus(toVec(s.pos[i + 2]), a)))));
        }
        const Value* own = mat.find("color");
        Tint l = look(own && own->truthy() ? colorOf(*own, {0, 0, 0, 0}) : Rgba{1, 0, 0, 1}, override, 1);
        l.opacity = bound(real(mat, "opacity", 1));
        surface(s, at, std::vector<Tint>(s.pos.size(), l), unsigned(whole(mat, "cullMode", 0)) & 3, image(part(c, "TexturesSettings").find("mainTextureId")));
    }

    void module(const Value& m, const Mat& parent, const Value* override, int depth) {
        if (depth > 16 || ++steps > 5000) throw Refuse("the preset has too many parts, or one that repeats itself");
        const Value &c = part(m, "Config"), *on = c.find("Enabled");
        std::string kind = m.textOr("ModuleId", "");
        kind = kind.substr(kind.find_last_of('.') + 1);
        if (on && on->boolean() && !on->flag()) return;
        Mat at = mul(parent, localOf(part(c, "LocalTransform")));
        if (c.on("ForceColorOverride")) override = c.find("ColorOverride");
        if (kind == "blur-saber") blade(c, whole(m, "Version", 0) == 1, at, override);
        else if (kind == "custom-model") object(c, at, override);
        else if (kind == "simple-trail") ribbon(c, at, override);
        else if (kind == "sparks-vfx") spray(c, at, override);
        else if (kind == "clone") {  // Points at another part by its place in the lists, like 0/2/1.
            const Value* path = part(c, "Reference").find("Absolute");
            const Array* list = &preset.at("Modules").items();
            const Value* found = nullptr;
            for (const char* p = path && path->text() ? path->str().c_str() : ""; *p;) {
                char* end;
                long i = strtol(p, &end, 10);
                if (end == p || i < 0 || size_t(i) >= list->size()) { found = nullptr; break; }
                found = &(*list)[size_t(i)], list = &children(*found), p = *end ? end + 1 : end;
            }
            if (found) module(*found, at, override, depth + 1);
            else model.missing.insert("a copied part");
        } else if (kind != "empty" && kind != "dynamic-joint") model.missing.insert("a part of the kind " + kind);
        if (const Value& speed = part(c, "RotationSpeed"); speed.object())
            for (const Member& v : speed.members())
                if (v.value.truthy()) model.missing.insert("turning parts");
        for (const Value& child : children(m)) module(child, at, override, depth + 1);
    }

    void queues(const Array& list, int depth) {
        if (depth > 16) return;
        for (const Value& m : list) {
            const Value &c = part(m, "Config"), &s = part(c, "MaterialSettings");
            last = std::max(last, real(&s == &EMPTY_OBJECT ? part(c, "SaberSettings") : s, "renderQueue", 0));
            queues(children(m), depth + 1);
        }
    }

    void convert(std::string_view data) {
        Bytes text(data);
        if (startsWith(data, "PK")) {
            text.clear();
            for (auto& [name, file] : unzip(data)) {
                if (name == "preset.json") text = file;
                else if (startsWith(name, "textures/") || startsWith(name, "geometry/")) assets[baseName(name)] = file;
            }
        }
        preset = parseJson(text);
        const Value* modules = preset.find("Modules");
        if (!modules || !modules->array() || modules->items().empty()) throw Refuse("this is not a ReeSabers preset");
        for (const char* kind : {"Textures", "Geometry"})
            if (const Value& list = part(part(preset, "BinaryAssets"), kind); list.array())
                for (const Value& a : list.items()) {
                    std::string content = a.textOr("Data", "");
                    assets[baseName(a.textOr("AssetName", ""))] = base64(content.substr(content.find_last_of(',') + 1));
                }
        model.kind = SABER, model.trail = 0, model.author = "ReeSabers preset";
        queues(modules->items(), 0);
        Mat at = localOf(part(preset, "LocalTransform"));
        for (const Value& m : modules->items()) module(m, at, nullptr, 0);
        if (swept.size > 0) {  // One sheet behind the longest bright blade stands for the blur of all of them.
            double glow = 0;
            for (const Ring& r : swept.rings) glow = std::max(glow, r.look.glow);
            add(effect(BSM_BLADE, model.effectMaterial(BSM_ADD, -1, glow >= 0.08 ? glow : 0), 2999, swept.frames / 60, 0, swept.a, swept.b, [](double) { return 1.0; }, [&](double t, double u) -> ColorOf {
                const Ring& r = *std::min_element(swept.rings.begin(), swept.rings.end(), [&](const Ring& a, const Ring& b) { return std::fabs(a.along - u) < std::fabs(b.along - u); });
                return {r.look.fixed[0], r.look.fixed[1], r.look.fixed[2], r.look.live, r.radius > 0 ? 0.6 * (1 - t) * r.look.opacity : 0};
            }));
        }
    }
};
}  // namespace

void convertPreset(Model& model, std::string_view file) { Preset(model).convert(file); }

}  // namespace orb

#include "unity_particles.h"

#include <algorithm>

#include "unity_motion.h"

namespace orb {

namespace {
enum { CONSTANT, CURVE, TWO_CURVES, TWO_CONSTANTS };         // Of a number.
enum { COLOR, GRADIENT, TWO_COLORS, TWO_GRADIENTS, RANDOM };  // Of a colour.

double along(const Value& curve, double t) {
    const Array& keys = curve.at("m_Curve").items();
    if (keys.empty()) return 1;
    auto num = [](const Value& k, const char* name) { return k.at(name).num(); };
    if (t <= num(keys[0], "time")) return num(keys[0], "value");
    for (size_t i = 0; i + 1 < keys.size(); ++i)
        if (t < num(keys[i + 1], "time")) return smooth(num(keys[i], "time"), num(keys[i], "value"), num(keys[i], "outSlope"), num(keys[i + 1], "time"), num(keys[i + 1], "value"), num(keys[i + 1], "inSlope"), t);
    return num(keys.back(), "value");
}
// The smallest and largest value at `t`. A particle takes one in between.
std::pair<double, double> span(const Value& v, double t) {
    double top = v.at("scalar").num(), low = v.at("minScalar").num();
    switch (v.at("minMaxState").whole()) {
    case CURVE: top *= along(v.at("maxCurve"), t), low = top; break;
    case TWO_CURVES: low = top * along(v.at("minCurve"), t), top *= along(v.at("maxCurve"), t); break;
    case TWO_CONSTANTS: break;
    default: low = top;
    }
    return {low, top};
}
double mean(const Value& v, double t) { auto [a, b] = span(v, t); return (a + b) / 2; }
float bounded(double v, double most = 9000) { return std::isfinite(v) ? float(std::clamp(v, -most, most)) : 0; }
// For a value that a particle gets when it is made: everything that it can be while the system runs.
void range(float out[2], const Value& v, double low = -9000, double high = 9000) {
    double a = INFINITY, b = -INFINITY;
    for (int i = 0; i <= 8; ++i) {
        auto [x, y] = span(v, i / 8.0);
        a = std::min({a, x, y}), b = std::max({b, x, y});
    }
    out[0] = bounded(std::clamp(a, low, high)), out[1] = bounded(std::clamp(b, low, high));
}
const Value* module(const Value& system, const char* name) {
    const Value* m = system.find(name);
    return m && m->get("enabled").truthy() ? m : nullptr;
}

std::array<double, 4> rgba(const Value& c) { return {c.at("r").num(), c.at("g").num(), c.at("b").num(), c.at("a").num()}; }
std::array<double, 4> gradient(const Value& g, double t) {
    std::array<double, 4> out{};
    auto part = [&](const char* time, int count, auto take) {
        count = std::clamp(count, 1, 8);
        double before = 0;
        for (int i = 0; i < count; ++i) {
            const double at = g.at(format("%s%d", time, i)).num() / 65535.0;
            if (t <= at || i == count - 1) {
                double u = i && at > before && t < at ? (t - before) / (at - before) : 1;
                if (g.get("m_Mode").whole() == 1) u = 1;  // Steps instead of a flow.
                take(std::max(0, i - 1), i, u);
                return;
            }
            before = at;
        }
    };
    auto key = [&](int i) { return rgba(g.at(format("key%d", i))); };
    part("ctime", int(g.at("m_NumColorKeys").whole()), [&](int a, int b, double u) { auto x = key(a), y = key(b); for (size_t k = 0; k < 3; ++k) out[k] = x[k] + (y[k] - x[k]) * u; });
    part("atime", int(g.at("m_NumAlphaKeys").whole()), [&](int a, int b, double u) { out[3] = key(a)[3] + (key(b)[3] - key(a)[3]) * u; });
    return out;
}
std::pair<std::array<double, 4>, std::array<double, 4>> colors(const Value& v, double t) {
    switch (v.at("minMaxState").whole()) {
    case GRADIENT: case RANDOM: { auto c = gradient(v.at("maxGradient"), t); return {c, c}; }
    case TWO_COLORS: return {rgba(v.at("minColor")), rgba(v.at("maxColor"))};
    case TWO_GRADIENTS: return {gradient(v.at("minGradient"), t), gradient(v.at("maxGradient"), t)};
    default: { auto c = rgba(v.at("maxColor")); return {c, c}; }
    }
}
template <size_t N>
void put(float (&out)[N], const std::array<double, N>& c) { for (size_t k = 0; k < N; ++k) out[k] = bounded(c[k], 100); }

void shape(bsm_emitter& e, const Value& s) {
    // Unity's numbers. Those after a comma are a surface or an edge of the same kind.
    static constexpr struct { unsigned kind; bool hollow, tall; } KINDS[] = {
        {BSM_BALL, false, false}, {BSM_BALL, true, false}, {BSM_HALF_BALL, false, false}, {BSM_HALF_BALL, true, false}, {BSM_CONE, false, false}, {BSM_BOX, false, false}, {BSM_BALL, true, false},
        {BSM_CONE, true, false}, {BSM_CONE, false, true}, {BSM_CONE, true, true}, {BSM_CIRCLE, false, false}, {BSM_CIRCLE, true, false}, {BSM_LINE, false, false}, {BSM_BALL, true, false},
        {BSM_BALL, true, false}, {BSM_BOX, false, false}, {BSM_BOX, false, false}, {BSM_DONUT, false, false}, {BSM_BOX, false, false}};
    const int64_t type = s.at("type").whole();
    const auto& kind = KINDS[type >= 0 && type < int64_t(std::size(KINDS)) ? type : 6];
    e.shape = kind.kind;
    if (kind.tall || s.get("placementMode").whole() == 1) e.flags |= BSM_VOLUME;
    const Value* radius = s.find("radius");
    e.radius = bounded(radius && radius->object() ? radius->at("value").num() : radius ? radius->num() : 1);
    e.shell = kind.hollow ? 0 : bounded(std::clamp(s.get("radiusThickness", Value(1.0)).num(), 0.0, 1.0));
    const Value* arc = s.find("arc");
    e.arc = bounded((arc && arc->object() ? arc->at("value").num() : arc ? arc->num() : 360) * M_PI / 180);
    e.angle = bounded(s.at("angle").num() * M_PI / 180), e.height = bounded(s.at("length").num()), e.ring = bounded(s.get("donutRadius", Value(0.2)).num());
    auto vec = [&](const char* name, double other) {
        const Value* v = s.find(name);
        return v ? Vec{v->at("x").num(), v->at("y").num(), v->at("z").num()} : Vec{other, other, other};
    };
    Vec turn = vec("m_Rotation", 0), size = vec("m_Scale", 1);
    if (type == 18) size[2] = 0;  // A rectangle.
    Mat m = trs(vec("m_Position", 0), fromAngles(turn[0], turn[1], turn[2]), size);
    for (size_t i = 0; i < 12; ++i) e.spot[i] = bounded(m[i]);
}
}  // namespace

std::optional<Particles> readParticles(const Value& system, const Value& renderer) {
    Particles out;
    bsm_emitter& e = out.e;
    const Value& start = system.at("InitialModule");
    const Value *emission = module(system, "EmissionModule"), *trail = module(system, "TrailModule");
    static constexpr int LOOKS[] = {BSM_FACING, BSM_STRETCHED, BSM_LYING, BSM_STANDING, -1, BSM_UNSEEN};
    const int64_t mode = renderer.at("m_RenderMode").whole(), align = renderer.get("m_RenderAlignment").whole();
    const int look = mode >= 0 && mode < 6 ? LOOKS[mode] : -1;
    out.quads = look >= 0 && look != BSM_UNSEEN, out.trails = trail && trail->get("mode").whole() == 0;
    if (!emission || !renderer.get("m_Enabled").truthy()) return std::nullopt;
    if (!system.get("playOnAwake").truthy()) throw Refuse("particles that wait for something");
    if (!(out.quads || out.trails)) throw Refuse("particles of an unknown kind");
    e.look = unsigned(out.quads ? look : BSM_UNSEEN);
    if (e.look == BSM_FACING && align == 2) e.look = BSM_TURNED;
    if (system.get("looping").truthy()) e.flags |= BSM_LOOPS | (system.get("prewarm").truthy() ? BSM_WARM : 0);
    if (const int64_t space = system.get("moveWithTransform").boolean() ? !system.get("moveWithTransform").truthy() : system.get("moveWithTransform").whole(); space == 1) e.flags |= BSM_IN_WORLD;
    e.sizes = unsigned(std::clamp<int64_t>(system.get("scalingMode").whole(), 0, 2)), e.own = 1;
    // A faster system is the same one with shorter times.
    const double pace = std::clamp(system.get("simulationSpeed", Value(1.0)).num(), 0.01, 100.0);
    e.duration = bounded(std::max(0.05, system.at("lengthInSec").num() / pace)), e.delay = bounded(std::max(0.0, mean(system.at("startDelay"), 0) / pace));
    range(e.life, start.at("startLifetime"), 0.01, 9000);
    for (float& v : e.life) v = bounded(std::max(0.01, v / pace));
    range(e.speed, start.at("startSpeed")), range(e.size, start.at("startSize"), 0), range(e.turn, start.at("startRotation"));
    for (float& v : e.speed) v = bounded(v * pace);
    if (const Value* fall = start.find("gravityModifier")) {
        if (fall->object()) range(e.fall, *fall);
        else e.fall[0] = e.fall[1] = bounded(fall->num());
        for (float& v : e.fall) v = bounded(v * pace * pace);
    }
    auto [low, high] = colors(start.at("startColor"), 0);
    if (start.at("startColor").at("minMaxState").whole() == RANDOM) high = gradient(start.at("startColor").at("maxGradient"), 1);
    put(e.tint[0], low), put(e.tint[1], high);

    double most = 0;
    for (int i = 0; i <= 8; ++i) most = std::max(most, span(emission->at("rateOverTime"), i / 8.0).second);
    e.rate = bounded(std::max(0.0, (most + mean(emission->at("rateOverTime"), 0.5)) / 2 * pace)), e.by_way = bounded(std::max(0.0, mean(emission->at("rateOverDistance"), 0)));
    double at = std::min(9000.0, double(e.rate + e.by_way * 3) * e.life[1]);  // How many live at once.
    for (const Value& b : emission->get("m_Bursts", EMPTY_LIST).items()) {
        if (e.nburst == BSM_BURSTS) break;
        const double count = mean(b.at("countCurve"), 0) * b.get("probability", Value(1.0)).num(), every = std::max(0.01, b.at("repeatInterval").num() / pace);
        int64_t cycles = b.at("cycleCount").whole();
        if (cycles <= 0) cycles = 64;
        if (!(count > 0)) continue;
        e.burst[e.nburst++] = {bounded(std::max(0.0, b.at("time").num() / pace)), bounded(std::min(count, double(BSM_ALIVE))), float(std::min<int64_t>(cycles, 64)), bounded(every)};
        const double rounds = e.flags & BSM_LOOPS ? std::ceil(e.life[1] / e.duration) : 1;
        at += count * std::min(double(cycles), std::ceil(e.life[1] / every)) * std::min(rounds, 1000.0);
    }
    if (!(at > 0)) return std::nullopt;
    e.alive = unsigned(std::clamp(std::min(std::ceil(at) + 1, double(start.at("maxNumParticles").whole())), 1.0, double(BSM_ALIVE)));

    shape(e, system.at("ShapeModule"));
    if (!module(system, "ShapeModule")) {
        e.shape = BSM_POINT;
        for (size_t i = 0; i < 12; ++i) e.spot[i] = float(IDENTITY[i]);
    }
    const Value *size = module(system, "SizeModule"), *color = module(system, "ColorModule"), *push = module(system, "VelocityModule");
    for (int r = 0; r < BSM_FX_ROWS; ++r) {
        const double t = double(r) / (BSM_FX_ROWS - 1);
        e.grow[r] = size ? bounded(std::max(0.0, mean(size->at("curve"), t))) : 1;
        std::array<double, 4> c = WHITE;
        if (color) {
            auto [a, b] = colors(color->at("gradient"), t);
            for (size_t k = 0; k < 4; ++k) c[k] = (a[k] + b[k]) / 2;
        }
        put(e.color[r], c);
        if (push) {
            int k = 0;
            for (const char* axis : {"x", "y", "z"}) e.push[r][k++] = bounded(mean(push->at(axis), t) * pace);
        }
    }
    if (push) {
        int k = 0;
        for (const char* axis : {"orbitalX", "orbitalY", "orbitalZ"}) e.orbit[k++] = push->find(axis) ? bounded(mean(push->at(axis), 0.5) * pace, 100) : 0;
        e.outward = push->find("radial") ? bounded(mean(push->at("radial"), 0.5) * pace) : 0;
    }
    if (const Value* spin = module(system, "RotationModule")) range(e.spin, spin->at("curve"));
    for (float& v : e.spin) v = bounded(v * pace);
    if (const Value* force = module(system, "ForceModule")) {
        int k = 0;
        for (const char* axis : {"x", "y", "z"}) e.force[k++] = bounded(mean(force->at(axis), 0.5) * pace * pace);
    }
    e.limit = -1;
    if (const Value* clamp = module(system, "ClampVelocityModule")) e.limit = bounded(std::max(0.0, mean(clamp->at("magnitude"), 0.5) * pace)), e.brake = bounded(clamp->at("dampen").num());
    if (const Value* noise = module(system, "NoiseModule")) {
        e.noise = bounded(mean(noise->at("strength"), 0.5) * pace), e.noise_size = bounded(noise->at("frequency").num(), 50);
        e.noise_speed = bounded(mean(noise->at("scrollSpeed"), 0.5) * pace + 0.1, 50);
    }
    e.tiles[0] = e.tiles[1] = e.rounds = 1;
    if (const Value* sheet = module(system, "UVModule"); sheet && sheet->get("mode").whole() == 0) {
        const double x = std::clamp<double>(double(sheet->at("tilesX").whole()), 1, 64), y = std::clamp<double>(double(sheet->at("tilesY").whole()), 1, 64), first = mean(sheet->at("startFrame"), 0);
        e.tiles[0] = float(x), e.tiles[1] = float(y);
        const bool row = sheet->get("animationType").whole() == 1;
        const double count = row ? x : x * y, from = row ? x * double(std::max<int64_t>(0, sheet->get("rowIndex").whole())) : 0;
        for (int k : {0, 1}) e.frames[k] = bounded(from + std::floor((mean(sheet->at("frameOverTime"), k) + first) * count), 4096);
        e.rounds = bounded(std::max(0.01, sheet->get("cycles", Value(1.0)).num()), 1000);
    }
    e.stretch = bounded(renderer.get("m_LengthScale", Value(1.0)).num()), e.stretch_speed = bounded(renderer.get("m_VelocityScale").num() / pace);
    if (out.trails) {
        e.lasts = bounded(std::clamp(mean(trail->at("lifetime"), 0.5), 0.0, 1.0));
        e.wide_as_size = trail->get("sizeAffectsWidth", Value(true)).truthy();
        for (int k = 0; k < BSM_PAST; ++k) {
            const double t = double(k) / (BSM_PAST - 1);
            e.wide[k] = bounded(std::max(0.0, mean(trail->at("widthOverTrail"), t)));
            auto [a, b] = colors(trail->at("colorOverTrail"), t);
            for (size_t c = 0; c < 4; ++c) a[c] = (a[c] + b[c]) / 2;
            put(e.shine[k], a);
        }
    }
    return out;
}

void fitParticles(std::vector<bsm_emitter>& all, size_t limit) {
    for (unsigned hand = 0; hand < 3; ++hand) {
        size_t sum = 0;
        for (const bsm_emitter& e : all) sum += e.hand == hand ? bsm_points(&e) : 0;
        if (sum <= limit) continue;
        const double share = double(limit) / double(sum);
        for (bsm_emitter& e : all) {
            if (e.hand != hand) continue;
            e.alive = std::max(1u, unsigned(double(e.alive) * share)), e.rate = float(e.rate * share), e.by_way = float(e.by_way * share);
            for (bsm_burst& b : e.burst) b.count = b.count > 0 ? std::max(1.0f, float(b.count * share)) : 0;
        }
    }
}

}  // namespace orb

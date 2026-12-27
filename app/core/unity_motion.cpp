#include "unity_motion.h"

#include <algorithm>

#include "miniz.h"

namespace orb {

static constexpr double FRAMES = 30, LONGEST = 600;  // Keys per second, and in one clip.

uint32_t pathHash(const std::string& path) { return uint32_t(mz_crc32(MZ_CRC32_INIT, reinterpret_cast<const unsigned char*>(path.data()), path.size())); }

static Quat turned(const Quat& a, const Quat& b) {
    return {a[3] * b[0] + a[0] * b[3] + a[1] * b[2] - a[2] * b[1], a[3] * b[1] - a[0] * b[2] + a[1] * b[3] + a[2] * b[0],
            a[3] * b[2] + a[0] * b[1] - a[1] * b[0] + a[2] * b[3], a[3] * b[3] - a[0] * b[0] - a[1] * b[1] - a[2] * b[2]};
}
Quat fromAngles(double x, double y, double z) {  // Around z first, then x, then y.
    auto half = [](double degrees) { return degrees * M_PI / 360; };
    return turned(turned({0, std::sin(half(y)), 0, std::cos(half(y))}, {std::sin(half(x)), 0, 0, std::cos(half(x))}), {0, 0, std::sin(half(z)), std::cos(half(z))});
}

double smooth(double t0, double v0, double out, double t1, double v1, double in, double t) {
    double span = t1 - t0;
    if (!(span > 0) || !std::isfinite(out) || !std::isfinite(in)) return v0;  // An endless slope is a step.
    double u = std::clamp((t - t0) / span, 0.0, 1.0), a = out * span, b = in * span;
    return v0 + u * (a + u * (3 * (v1 - v0) - 2 * a - b + u * (2 * (v0 - v1) + a + b)));
}

double Clip::Curve::at(double time) const {
    if (points.empty()) return 0;
    auto next = std::upper_bound(points.begin(), points.end(), time, [](double t, const Point& p) { return t < p.time; });
    const Point& p = next == points.begin() ? *next : *(next - 1);
    double t = std::max(0.0, time - p.time);
    return p.c[3] + t * (p.c[2] + t * (p.c[1] + t * p.c[0]));
}

Clip::Clip(const Value& clip) {
    if (const Value* legacyClip = clip.find("m_Legacy"); legacyClip && legacyClip->truthy()) legacy(clip);
    else packed(clip);
}

// What the Animator plays: every curve is a number in one long list, in the order of the bindings.
void Clip::packed(const Value& clip) {
    const Value& muscle = clip.at("m_MuscleClip");
    const Value* data = &muscle.at("m_Clip");
    if (const Value* inside = data->find("data")) data = inside;
    start = muscle.at("m_StartTime").num(), stop = muscle.at("m_StopTime").num();
    after = muscle.get("m_LoopTime").truthy() ? BSM_AGAIN : BSM_ONCE;
    // Which curve is what.
    std::vector<Curve*> curves;
    for (const Value& b : clip.at("m_ClipBindingConstant").at("genericBindings").items()) {
        const uint32_t path = uint32_t(b.at("path").whole()), attribute = uint32_t(b.at("attribute").whole());
        const int64_t type = b.get("typeID").whole();
        auto add = [&](auto& list) { for (Curve& c : list) curves.push_back(&c); };
        if (type == TRANSFORM && attribute >= 1 && attribute <= 4) {
            Part& p = all[path];
            p.has |= attribute == 1 ? PLACE : attribute == 2 ? TURN : attribute == 3 ? SIZE : ANGLES;
            attribute == 1 ? add(p.place) : attribute == 2 ? add(p.turn) : attribute == 3 ? add(p.size) : add(p.angles);
        } else if (type == GAME_OBJECT) {
            Part& p = all[path];
            p.has |= SHOWN, curves.push_back(&p.shown);
        } else others = true, curves.push_back(nullptr);
        if (curves.size() > 100'000) throw Refuse("an animation is too large for the PS4");
    }
    auto put = [&](size_t index, const Point& p) { if (index < curves.size() && curves[index]) curves[index]->points.push_back(p); };
    // First the curves with keys of their own.
    const Value& streamed = data->at("m_StreamedClip");
    const std::string& words = streamed.at("data").str();
    size_t at = 0, first = size_t(std::max<int64_t>(0, streamed.at("curveCount").whole()));
    while (at + 8 <= words.size()) {
        float time = readLe<float>(words, at);
        uint32_t count = readLe<uint32_t>(words, at + 4);
        at += 8;
        if (count > (words.size() - at) / 20) throw Refuse("an animation is damaged");
        for (uint32_t i = 0; i < count; ++i, at += 20) {
            Point p{time, {}};
            for (size_t k = 0; k < 4; ++k) p.c[k] = readLe<float>(words, at + 4 + k * 4);
            if (!std::isfinite(p.time)) p.time = p.time < 0 ? -1e9 : 1e9;
            if (std::isfinite(p.c[0] + p.c[1] + p.c[2] + p.c[3]) && !(p.time >= 1e9)) put(readLe<uint32_t>(words, at), p);
        }
    }
    // Then those with a value for each frame, and those that never change.
    const Value& dense = data->at("m_DenseClip");
    const std::string& samples = dense.at("m_SampleArray").str();
    const size_t count = size_t(std::max<int64_t>(0, dense.at("m_CurveCount").whole())), frames = count ? samples.size() / 4 / count : 0;
    const double rate = dense.at("m_SampleRate").num(), begin = dense.at("m_BeginTime").num();
    if (rate > 0)
        for (size_t f = 0; f < frames; ++f)
            for (size_t c = 0; c < count; ++c) {
                double v = readLe<float>(samples, (f * count + c) * 4), next = f + 1 < frames ? readLe<float>(samples, ((f + 1) * count + c) * 4) : v;
                put(first + c, {begin + double(f) / rate, {0, 0, (next - v) * rate, v}});
            }
    if (const Value* constant = data->find("m_ConstantClip")) {
        const std::string& values = constant->at("data").str();
        for (size_t c = 0; c * 4 + 4 <= values.size(); ++c) put(first + count + c, {-1e9, {0, 0, 0, readLe<float>(values, c * 4)}});
    }
}

// What the older Animation plays: lists of curves with the path in words.
void Clip::legacy(const Value& clip) {
    static constexpr const char* AXES[] = {"x", "y", "z", "w"};
    stop = 0;
    auto read = [&](const Value& keys, auto value) {
        Curve out;
        const Array& list = keys.items();
        for (size_t i = 0; i < list.size(); ++i) {
            const Value &k = list[i], &n = list[std::min(i + 1, list.size() - 1)];
            double t0 = k.at("time").num(), t1 = n.at("time").num(), span = t1 - t0, v0 = value(k.at("value")), v1 = value(n.at("value")), a = value(k.at("outSlope")), b = value(n.at("inSlope"));
            Point p{t0, {0, 0, 0, v0}};
            if (span > 0 && std::isfinite(a) && std::isfinite(b)) p.c = {(a + b - 2 * (v1 - v0) / span) / (span * span), (3 * (v1 - v0) / span - 2 * a - b) / span, a, v0};
            stop = std::max(stop, t0);
            if (std::isfinite(p.c[0] + p.c[1] + p.c[2] + v0 + t0)) out.points.push_back(p);
        }
        return out;
    };
    auto all3 = [&](const char* name, unsigned has, auto member, size_t axes) {
        for (const Value& one : clip.get(name, EMPTY_LIST).items()) {
            Part& p = all[pathHash(one.at("path").str())];
            p.has |= has;
            for (size_t a = 0; a < axes; ++a) member(p, a) = read(one.at("curve").at("m_Curve"), [&](const Value& v) { return v.at(AXES[a]).num(); });
        }
    };
    all3("m_PositionCurves", PLACE, [](Part& p, size_t a) -> Curve& { return p.place[a]; }, 3);
    all3("m_RotationCurves", TURN, [](Part& p, size_t a) -> Curve& { return p.turn[a]; }, 4);
    all3("m_EulerCurves", ANGLES, [](Part& p, size_t a) -> Curve& { return p.angles[a]; }, 3);
    all3("m_ScaleCurves", SIZE, [](Part& p, size_t a) -> Curve& { return p.size[a]; }, 3);
    for (const Value& one : clip.get("m_FloatCurves", EMPTY_LIST).items()) {
        if (one.textOr("attribute", "") != "m_IsActive") { others = true; continue; }
        Part& p = all[pathHash(one.at("path").str())];
        p.has |= SHOWN, p.shown = read(one.at("curve").at("m_Curve"), [](const Value& v) { return v.num(); });
    }
    const int64_t wrap = clip.get("m_WrapMode").whole();
    after = wrap == 2 ? BSM_AGAIN : wrap == 4 ? BSM_BACK : BSM_ONCE;
}

std::set<uint32_t> Clip::parts() const {
    std::set<uint32_t> out;
    for (const auto& [path, part] : all) out.insert(path);
    return out;
}

Movement Clip::of(uint32_t part, const Key& rest, double speed) const {
    Movement out;
    const Part& p = all.at(part);
    double length = stop - start;
    if (!(length > 0) || !(length < 3600) || !(std::fabs(speed) > 1e-4)) length = 0;
    const size_t count = length > 0 ? size_t(std::clamp(std::ceil(length * FRAMES), 1.0, LONGEST)) + 1 : 1;
    out.length = length > 0 ? std::clamp(length / std::fabs(speed), 0.001, 9999.0) : 1, out.after = after, out.appears = p.has & SHOWN;
    for (size_t i = 0; i < count; ++i) {
        double along = count > 1 ? double(i) / double(count - 1) : 0, t = start + length * (speed < 0 ? 1 - along : along);
        Key k = rest;
        for (size_t a = 0; a < 3; ++a) {
            if (p.has & PLACE) k[a] = float(p.place[a].at(t));
            if (p.has & SIZE) k[7 + a] = float(p.size[a].at(t));
        }
        Quat q{k[3], k[4], k[5], k[6]};
        if (p.has & TURN) q = {p.turn[0].at(t), p.turn[1].at(t), p.turn[2].at(t), p.turn[3].at(t)};
        else if (p.has & ANGLES) q = fromAngles(p.angles[0].at(t), p.angles[1].at(t), p.angles[2].at(t));
        double n = std::sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
        for (size_t a = 0; a < 4; ++a) k[3 + a] = float(n > 1e-6 ? q[a] / n : a == 3);
        if ((p.has & SHOWN) && p.shown.at(t) < 0.5) k[7] = k[8] = k[9] = 0;
        for (float& v : k)
            if (!(std::fabs(v) < 9e5)) throw Refuse("an animation goes too far away");
        out.keys.push_back(k);
    }
    if (std::all_of(out.keys.begin(), out.keys.end(), [&](const Key& k) { return k == out.keys[0]; })) out.keys.resize(1);
    return out;
}

}  // namespace orb

// The body of a custom character: where all its bones are when only the headset and both sabers are known.
// The converter gives every bone a rest pose without a rotation, so a bone's rotation here is how far it turned from there.
// Plain C without game calls, so it can be tested without a PS4 and used in other plugins.
// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "fx.h"

enum { HIPS, SPINE, CHEST, NECK, HEAD, SHOULDER, ARM, FOREARM, HAND, R_SHOULDER, R_ARM, R_FOREARM, R_HAND,
       THIGH, CALF, FOOT, R_THIGH, R_CALF, R_FOOT };  // the right side is 4 on for arms and 3 on for legs
_Static_assert(R_FOOT + 1 == BSM_BONES, "bones");

struct quat4 { float x, y, z, w; };
struct body_bone { struct v3 p; struct quat4 q; };
struct body_foot { struct v3 at, from; float yaw, from_yaw, t; };  // t: how far the step is, 1 is standing
struct body_state { bool ready; float yaw, eye; struct body_foot foot[2]; };

static struct v3 v3_of(const float *p) { return (struct v3){ p[0], p[1], p[2] }; }
static float v3_dot(struct v3 a, struct v3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static float body_clamp(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }

static struct quat4 q_unit(struct quat4 q) {
    float n = sqrtf(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
    return n > 1e-6f ? (struct quat4){ q.x / n, q.y / n, q.z / n, q.w / n } : (struct quat4){ 0, 0, 0, 1 };
}
static struct quat4 q_mul(struct quat4 a, struct quat4 b) {
    return (struct quat4){ a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y, a.w * b.y + a.y * b.w + a.z * b.x - a.x * b.z,
                           a.w * b.z + a.z * b.w + a.x * b.y - a.y * b.x, a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z };
}
static struct quat4 q_back(struct quat4 q) { return (struct quat4){ -q.x, -q.y, -q.z, q.w }; }
static struct v3 q_turn(struct quat4 q, struct v3 v) {
    struct v3 u = { q.x, q.y, q.z }, t = v3_cross(u, v);
    return v3_add(v3_add(v, t, 2 * q.w), v3_cross(u, t), 2);
}
static struct quat4 q_mix(struct quat4 a, struct quat4 b, float t) {
    float s = a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w < 0 ? -t : t;
    return q_unit((struct quat4){ a.x * (1 - t) + b.x * s, a.y * (1 - t) + b.y * s, a.z * (1 - t) + b.z * s, a.w * (1 - t) + b.w * s });
}
static struct quat4 q_yaw(float a) { return (struct quat4){ 0, sinf(a / 2), 0, cosf(a / 2) }; }

// The shortest turn from one direction to another. Both have length 1.
static struct quat4 q_between(struct v3 a, struct v3 b) {
    struct v3 c = v3_cross(a, b);
    float w = 1 + v3_dot(a, b);
    if (w < 1e-4f) { c = v3_cross(a, fabsf(a.x) < 0.7f ? (struct v3){ 1, 0, 0 } : (struct v3){ 0, 1, 0 }); w = 0; }
    return q_unit((struct quat4){ c.x, c.y, c.z, w });
}

// The turn that brings direction `a` to `b`, and `na`, at right angles to it, to `nb`.
static struct quat4 q_frame(struct v3 a, struct v3 na, struct v3 b, struct v3 nb) {
    struct quat4 q = q_between(a, b);
    struct v3 n = q_turn(q, na);
    float angle = atan2f(v3_dot(v3_cross(n, nb), b), v3_dot(n, nb));
    return q_mul((struct quat4){ b.x * sinf(angle / 2), b.y * sinf(angle / 2), b.z * sinf(angle / 2), cosf(angle / 2) }, q);
}

static float angle_wrap(float a) { return remainderf(a, 6.2831853f); }

// Two bones that have to reach `target`. `pole` is the side the elbow or knee points to, `rest_pole` the same in the rest pose.
static void body_limb(const struct bsm_body *b, struct body_bone *out, int first, float s, struct v3 target, struct v3 pole, struct v3 rest_pole, bool stretch) {
    struct body_bone *a = &out[first], *m = a + 1, *e = a + 2;
    struct v3 r1 = v3_sub(v3_of(b->rest[first + 1]), v3_of(b->rest[first])), r2 = v3_sub(v3_of(b->rest[first + 2]), v3_of(b->rest[first + 1]));
    float l1 = fmaxf(v3_len(r1) * s, 1e-3f), l2 = fmaxf(v3_len(r2) * s, 1e-3f);
    struct v3 way = v3_sub(target, a->p);
    float far = fmaxf(v3_len(way), 1e-3f), reach = (l1 + l2) * 0.998f;
    struct v3 dir = v3_unit(way);
    if (v3_len(dir) < 0.5f) dir = (struct v3){ 0, -1, 0 };
    if (far > reach && stretch) { l1 *= far / reach; l2 *= far / reach; }  // the hand has to hold the saber, whatever the arm is like
    if (far > reach && !stretch) far = reach;
    float along = body_clamp((l1 * l1 + far * far - l2 * l2) / (2 * l1 * far), -1, 1);
    pole = v3_unit(v3_add(pole, dir, -v3_dot(pole, dir)));
    if (v3_len(pole) < 0.5f) pole = q_turn(q_between((struct v3){ 0, -1, 0 }, dir), rest_pole);
    m->p = v3_add(v3_add(a->p, dir, l1 * along), pole, l1 * sqrtf(1 - along * along));
    e->p = v3_add(a->p, dir, far);
    struct v3 n = v3_unit(v3_cross(dir, pole)), d1 = v3_unit(r1), d2 = v3_unit(r2);
    struct v3 n1 = v3_unit(v3_cross(d1, rest_pole)), n2 = v3_unit(v3_cross(d2, rest_pole));
    a->q = q_frame(d1, n1, v3_unit(v3_sub(m->p, a->p)), n);
    m->q = q_frame(d2, n2, v3_unit(v3_sub(e->p, m->p)), n);
}

static void body_step(struct body_foot *f, const struct body_foot *other, struct v3 want, float yaw, float s, float dt) {
    if (f->t >= 1) {
        float off = hypotf(want.x - f->at.x, want.z - f->at.z);
        if (other->t < 1 || (off < 0.14f * s && fabsf(angle_wrap(yaw - f->yaw)) < 0.5f)) return;
        f->from = f->at;
        f->from_yaw = f->yaw;
        f->t = 0;
    }
    f->t = fminf(1, f->t + dt / 0.25f);
    float u = f->t * f->t * (3 - 2 * f->t);
    f->at = v3_mix(f->from, want, u);
    f->at.y += 0.07f * s * sinf(3.1415927f * f->t);
    f->yaw = f->from_yaw + angle_wrap(yaw - f->from_yaw) * u;
}

// `in` is the headset, the left and the right saber in the world. Returns the size of the character, which every bone gets.
static float body_solve(const struct bsm_body *b, struct body_state *st, const struct bsm_pose in[3], float dt, struct body_bone out[BSM_BONES]) {
    const struct v3 up = { 0, 1, 0 }, ahead = { 0, 0, 1 };
    struct v3 eye = v3_of(in[0].p);
    struct quat4 look = q_unit((struct quat4){ in[0].q[0], in[0].q[1], in[0].q[2], in[0].q[3] });
    dt = body_clamp(dt, 0, 0.1f);

    // How tall the player is: the highest the headset goes for a while. Ducking hardly changes it, sitting down slowly does.
    if (!st->ready) st->eye = eye.y > 1 ? eye.y : 1.6f;
    st->eye += body_clamp(eye.y - st->eye, -0.003f * dt, 0.5f * dt);
    st->eye = body_clamp(st->eye, 0.9f, 2.2f);
    float s = st->eye / b->at[0].p[1];

    // The body faces where the head does, with a delay and not for small looks to the side. Looking down, the top of the head tells.
    struct v3 fwd = q_turn(look, ahead), top = q_turn(look, up);
    float yaw = atan2f(fwd.x - top.x * fwd.y, fwd.z - top.z * fwd.y);
    if (!st->ready) st->yaw = yaw;
    float turn = angle_wrap(yaw - st->yaw), slack = 0.35f;
    if (fabsf(turn) > slack) st->yaw = angle_wrap(st->yaw + (turn - copysignf(slack, turn)) * fminf(1, 8 * dt));
    st->yaw = angle_wrap(st->yaw + turn * fminf(1, 0.5f * dt));
    struct quat4 face = q_yaw(st->yaw);

#define REST(i) v3_of(b->rest[i])
#define FROM(i, j) v3_sub(REST(i), REST(j))  // from bone j to bone i in the rest pose
    struct quat4 tilt = q_mul(look, q_back((struct quat4){ b->at[0].q[0], b->at[0].q[1], b->at[0].q[2], b->at[0].q[3] }));
    out[HEAD].q = tilt;
    out[HEAD].p = v3_add(eye, q_turn(tilt, v3_sub(REST(HEAD), v3_of(b->at[0].p))), s);
    out[NECK].q = q_mix(face, tilt, 0.5f);
    out[NECK].p = v3_add(out[HEAD].p, q_turn(out[NECK].q, FROM(NECK, HEAD)), s);

    // The hips stay over the feet a little, and go back when the player ducks, so that the knees and the back share the way down.
    struct v3 neck = out[NECK].p, spine = FROM(NECK, HIPS), hips;
    float torso = fmaxf(v3_len(spine) * s, 1e-3f), low = body_clamp(b->rest[NECK][1] * s - neck.y, 0, 1);
    struct v3 off = v3_add((struct v3){ 0, 0, 0 }, q_turn(face, (struct v3){ -spine.x, 0, -spine.z - low * 0.7f / s }), s);
    if (st->ready && b->legs) {
        struct v3 mid = v3_mix(st->foot[0].at, st->foot[1].at, 0.5f);
        off.x += body_clamp(0.35f * (mid.x - neck.x), -0.25f * s, 0.25f * s);
        off.z += body_clamp(0.35f * (mid.z - neck.z), -0.25f * s, 0.25f * s);
    }
    float side = hypotf(off.x, off.z), most = torso * 0.75f;
    if (side > most) { off.x *= most / side; off.z *= most / side; side = most; }
    hips = (struct v3){ neck.x + off.x, neck.y - sqrtf(torso * torso - side * side), neck.z + off.z };
    struct quat4 lean = q_mul(q_between(v3_unit(q_turn(face, spine)), v3_unit(v3_sub(neck, hips))), face);
    if (v3_len(spine) < 1e-3f) lean = face;
    out[HIPS] = (struct body_bone){ hips, q_mix(face, lean, 0.6f) };
    out[SPINE] = (struct body_bone){ v3_add(hips, q_turn(lean, FROM(SPINE, HIPS)), s), lean };
    out[CHEST] = (struct body_bone){ v3_add(hips, q_turn(lean, FROM(CHEST, HIPS)), s), lean };

    for (int i = 0; i < 2; i++) {
        const struct bsm_pose *hold = &b->at[1 + i];
        const struct bsm_pose *saber = &in[1 + i];
        struct body_bone *arm = &out[SHOULDER + 4 * i];
        const int shoulder = SHOULDER + 4 * i;
        float outward = i ? 1 : -1;
        struct quat4 hand = q_mul(q_unit((struct quat4){ saber->q[0], saber->q[1], saber->q[2], saber->q[3] }), q_back((struct quat4){ hold->q[0], hold->q[1], hold->q[2], hold->q[3] }));
        struct v3 target = v3_add(v3_of(saber->p), q_turn(hand, v3_sub(REST(shoulder + 3), v3_of(hold->p))), s);
        arm[0].p = v3_add(neck, q_turn(lean, FROM(shoulder, NECK)), s);
        struct v3 collar = FROM(shoulder + 1, shoulder);
        arm[0].q = v3_len(collar) < 1e-3f ? lean : q_mul(q_mix((struct quat4){ 0, 0, 0, 1 },
            q_between(v3_unit(q_turn(lean, collar)), v3_unit(v3_sub(target, arm[0].p))), 0.2f), lean);
        arm[1].p = v3_add(arm[0].p, q_turn(arm[0].q, collar), s);
        struct v3 fore = v3_unit(FROM(shoulder + 3, shoulder + 2));
        // The elbow hangs down and out, and lies behind the wrist the way the hand points.
        struct v3 pole = v3_add(q_turn(lean, (struct v3){ outward * 0.5f, -1, -0.4f }), q_turn(hand, fore), -0.6f);
        body_limb(b, out, shoulder + 1, s, target, pole, (struct v3){ 0, 0, -1 }, true);
        arm[3] = (struct body_bone){ target, hand };
        // Half of the hand's twist happens in the forearm, or the wrist would look wrung out.
        struct quat4 rest = q_mul(q_back(arm[2].q), hand);
        float along = v3_dot((struct v3){ rest.x, rest.y, rest.z }, fore);
        if (rest.w < 0) { along = -along; rest.w = -rest.w; }
        struct quat4 twist = q_unit((struct quat4){ fore.x * along, fore.y * along, fore.z * along, rest.w });
        arm[2].q = q_mul(arm[2].q, q_mix((struct quat4){ 0, 0, 0, 1 }, twist, 0.5f));
    }

    struct v3 want[2];
    for (int i = 0; i < 2; i++) {
        int foot = FOOT + 3 * i;
        want[i] = v3_add(hips, q_turn(face, (struct v3){ b->rest[foot][0] - b->rest[HIPS][0], 0, b->rest[foot][2] - b->rest[HIPS][2] + 0.5f * low / s }), s);
        want[i].y = b->rest[foot][1] * s;
        struct v3 gone = v3_sub(want[i], st->foot[i].at);
        if (!st->ready || v3_len(gone) > 1.5f) st->foot[i] = (struct body_foot){ .at = want[i], .yaw = st->yaw, .t = 1 };
    }
    int late = hypotf(want[1].x - st->foot[1].at.x, want[1].z - st->foot[1].at.z) > hypotf(want[0].x - st->foot[0].at.x, want[0].z - st->foot[0].at.z);
    for (int k = 0; k < 2; k++) {  // the foot that is further off goes first
        int i = late ^ k, thigh = THIGH + 3 * i;
        body_step(&st->foot[i], &st->foot[!i], want[i], st->yaw, s, dt);
        out[thigh].p = v3_add(hips, q_turn(out[HIPS].q, FROM(thigh, HIPS)), s);
        struct quat4 toes = q_yaw(st->foot[i].yaw);
        body_limb(b, out, thigh, s, st->foot[i].at, q_turn(q_mix(face, toes, 0.5f), (struct v3){ i ? 0.15f : -0.15f, 0, 1 }), ahead, false);
        out[thigh + 2].q = toes;
    }
#undef REST
#undef FROM
    st->ready = true;
    return s;
}

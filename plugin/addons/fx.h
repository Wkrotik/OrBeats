// Saber effects: trails, motion blur and sparks, all made from where the saber was a moment ago.
// Plain C without game calls, so it can be tested without a PS4 and used in other plugins.
// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "bsm.h"
#include <math.h>

enum { FX_TRACK = 128, FX_ROWS = 32, FX_SPARKS = 256 };  // remembered frames, rows of a trail, sparks per effect
enum { FX_VERTS = FX_ROWS * BSM_FX_COLS > FX_SPARKS * 4 ? FX_ROWS * BSM_FX_COLS : FX_SPARKS * 4 };

struct v3 { float x, y, z; };
static struct v3 v3_mix(struct v3 a, struct v3 b, float t) { return (struct v3){ a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t }; }
static struct v3 v3_sub(struct v3 a, struct v3 b) { return (struct v3){ a.x - b.x, a.y - b.y, a.z - b.z }; }
static struct v3 v3_add(struct v3 a, struct v3 b, float s) { return (struct v3){ a.x + b.x * s, a.y + b.y * s, a.z + b.z * s }; }
static struct v3 v3_cross(struct v3 a, struct v3 b) { return (struct v3){ a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x }; }
static float v3_len(struct v3 a) { return sqrtf(a.x * a.x + a.y * a.y + a.z * a.z); }
static struct v3 v3_unit(struct v3 a) { float n = v3_len(a); return n > 1e-6f ? (struct v3){ a.x / n, a.y / n, a.z / n } : (struct v3){ 0, 0, 0 }; }

// A Unity matrix: columns one after another.
struct m44 { float m[16]; };
static struct v3 m44_point(const struct m44 *a, struct v3 p) {
    const float *m = a->m;
    return (struct v3){ m[0] * p.x + m[4] * p.y + m[8] * p.z + m[12], m[1] * p.x + m[5] * p.y + m[9] * p.z + m[13], m[2] * p.x + m[6] * p.y + m[10] * p.z + m[14] };
}

// ---------------------------------------------------------------- where the saber was

struct track { double t[FX_TRACK]; struct m44 m[FX_TRACK]; int newest, count; };

static void track_add(struct track *k, double now, const struct m44 *m) {
    double gap = k->count ? now - k->t[k->newest] : 0;
    if (gap > 0.1 || gap < 0) k->count = 0;  // it was hidden meanwhile: do not draw a line to where it is now
    if (k->count) k->newest = (k->newest + 1) % FX_TRACK;
    k->t[k->newest] = now;
    k->m[k->newest] = *m;
    if (k->count < FX_TRACK) k->count++;
}

static int track_at(const struct track *k, int back) {
    back = back < 0 ? 0 : back >= k->count ? k->count - 1 : back;
    return (k->newest + FX_TRACK - back) % FX_TRACK;
}

// Where the point `p` of the saber was `ago` seconds before the newest frame, on a smooth curve through the frames.
static struct v3 track_point(const struct track *k, float ago, struct v3 p) {
    double when = k->t[k->newest] - ago;
    int i = 0;
    while (i < k->count - 1 && k->t[track_at(k, i + 1)] > when) i++;
    int b = track_at(k, i), c = track_at(k, i + 1);
    double step = k->t[b] - k->t[c];
    float u = step > 0 ? (float)((k->t[b] - when) / step) : 0;
    u = u < 0 ? 0 : u > 1 ? 1 : u;
    struct v3 q[4] = { m44_point(&k->m[track_at(k, i - 1)], p), m44_point(&k->m[b], p), m44_point(&k->m[c], p), m44_point(&k->m[track_at(k, i + 2)], p) };
    if (!i) q[0] = v3_add(q[1], v3_sub(q[1], q[2]), 1);  // nothing is known after the newest frame: go on straight
    float w[4] = { u * (u * (2 - u) - 1) / 2, (u * u * (3 * u - 5) + 2) / 2, u * (u * (4 - 3 * u) + 1) / 2, u * u * (u - 1) / 2 };
    struct v3 r = { 0, 0, 0 };
    for (int j = 0; j < 4; j++) r = v3_add(r, q[j], w[j]);
    return r;
}

// ---------------------------------------------------------------- drivers: effects that follow the swing

static float fx_table(const float *v, int n, float u) {
    u = (u < 0 ? 0 : u > 1 ? 1 : u) * (n - 1);
    int i = u >= n - 1 ? n - 2 : (int)u;
    return v[i] + (v[i + 1] - v[i]) * (u - i);
}

struct fx_input { float speed; double time; float dt; };  // of the saber's tip, metres per second

// Follows a driver's value and multiplies its opacity and size into *alpha and *scale.
static void fx_drive(const struct bsm_driver *d, float *state, const struct fx_input *in, float *alpha, float *scale) {
    float span = d->to - d->from;
    float want = d->type == BSM_LOOP ? (span > 0 ? (float)fmod(in->time, span) : 0) : in->speed;
    // shortcut: ReeSabers does not publish how "resistance" works, this takes it as frames of delay at 90 per second
    float slow = d->type == BSM_LOOP ? 0 : want > *state ? d->rise : d->fall;
    *state += (want - *state) * (slow > 0 ? 1 - expf(-in->dt * 90 / slow) : 1);
    float u = fabsf(span) > 1e-9f ? (*state - (d->type == BSM_LOOP ? 0 : d->from)) / span : 1;
    *alpha *= fx_table(d->alpha, BSM_FX_ROWS, u);
    *scale *= fx_table(d->scale, BSM_FX_ROWS, u);
}

// ---------------------------------------------------------------- drawing

static uint8_t fx_byte(float v) { return (uint8_t)(!(v > 0) ? 0 : v >= 1 ? 255 : v * 255 + 0.5f); }

// The colour at `row` (0..1 along the effect) and column `col`; `hand` is the saber's own colour.
static void fx_color(const struct bsm_fx *f, float row, int col, const float hand[3], float alpha, uint8_t out[4]) {
    row = (row < 0 ? 0 : row > 1 ? 1 : row) * (BSM_FX_ROWS - 1);
    int i = row >= BSM_FX_ROWS - 1 ? BSM_FX_ROWS - 2 : (int)row;
    float c[5];
    for (int k = 0; k < 5; k++) c[k] = f->color[i][col][k] + (f->color[i + 1][col][k] - f->color[i][col][k]) * (row - i);
    for (int k = 0; k < 3; k++) out[k] = fx_byte(c[k] + c[3] * hand[k]);
    out[3] = fx_byte(c[4] * alpha);
}

static struct v3 fx_v(const float *p) { return (struct v3){ p[0], p[1], p[2] }; }

// Writes FX_ROWS * BSM_FX_COLS vertices, seen from the saber (`local` turns world into saber space).
static void fx_trail(const struct bsm_fx *f, const struct track *k, const struct m44 *local, struct v3 eye,
                     const float hand[3], float alpha, float scale, struct v3 *pos, uint8_t (*color)[4]) {
    struct v3 from = fx_v(f->from), to = fx_v(f->to), side = { 0, 0, 0 };
    for (int r = 0; r < FX_ROWS; r++) {
        float u = (float)r / (FX_ROWS - 1), size = fx_table(f->scale, BSM_FX_ROWS, u) * scale;
        struct v3 a, b = track_point(k, f->length * u, to);
        if (f->kind == BSM_TIP) {  // a line behind one point, always turned to the eye
            struct v3 way = v3_sub(track_point(k, f->length * (u - 0.02f), to), track_point(k, f->length * (u + 0.02f), to));
            struct v3 s = v3_unit(v3_cross(way, v3_sub(eye, b)));
            if (v3_len(s) > 0) side = s;  // where it stands still, keep the direction of the row before
            a = v3_add(b, side, -f->width * size / 2);
            b = v3_add(b, side, f->width * size / 2);
        } else {
            a = track_point(k, f->length * u, from);
            a = v3_mix(b, a, size);
        }
        for (int c = 0; c < BSM_FX_COLS; c++) {
            int i = r * BSM_FX_COLS + c;
            pos[i] = m44_point(local, v3_mix(a, b, (float)c / (BSM_FX_COLS - 1)));
            fx_color(f, u, c, hand, alpha, color[i]);
        }
    }
}

// ---------------------------------------------------------------- sparks

struct spark { struct v3 at, way; float age, life, mass; };
struct sparks { struct spark s[FX_SPARKS]; int next; float owed, burst; uint32_t seed; };

static float fx_random(uint32_t *seed) {  // 0..1
    *seed = *seed * 1664525u + 1013904223u;
    return (*seed >> 8) / 16777216.0f;
}

// Moves the sparks and makes new ones. `cut`: the saber has just cut a note.
static void sparks_step(const struct bsm_fx *f, struct sparks *p, const struct track *k, const struct fx_input *in, float more, bool cut) {
    float dt = in->dt;
    for (int i = 0; i < FX_SPARKS; i++) {
        struct spark *s = &p->s[i];
        if (s->age >= s->life) continue;
        s->age += dt;
        s->way = v3_add(s->way, fx_v(f->gravity), dt);
        float keep = expf(-f->damping * dt / (s->mass > 0.05f ? s->mass : 0.05f));
        s->way = (struct v3){ s->way.x * keep, s->way.y * keep, s->way.z * keep };
        s->at = v3_add(s->at, s->way, dt);
    }
    if (k->count < 2 || dt <= 0) return;
    float rate = 0;  // per second
    if (f->trigger == BSM_ALWAYS) rate = f->count / fmaxf((f->life[0] + f->life[1]) / 2, 0.02f) * more;
    else {
        float period = fmaxf(f->period, dt);
        if (cut) p->burst = period;
        if (p->burst > 0) rate = f->count * f->share / period * more;
        p->burst -= dt;
    }
    p->owed = fminf(p->owed + rate * dt, FX_SPARKS);
    for (; p->owed >= 1; p->owed--) {
        struct spark *s = &p->s[p->next];
        p->next = (p->next + 1) % FX_SPARKS;
        float ago = dt * fx_random(&p->seed);
        struct v3 where = v3_mix(fx_v(f->from), fx_v(f->to), fx_random(&p->seed));
        s->at = track_point(k, ago, where);
        struct v3 before = track_point(k, ago + 0.01f, where), r;
        struct v3 swing = v3_sub(s->at, before);
        do r = (struct v3){ fx_random(&p->seed) * 2 - 1, fx_random(&p->seed) * 2 - 1, fx_random(&p->seed) * 2 - 1 }; while (v3_len(r) > 1);
        float push = f->inertia * 100, spread = f->random + (f->trigger == BSM_ALWAYS ? 0 : f->spread * v3_len(swing) * push);
        s->way = v3_add((struct v3){ swing.x * push, swing.y * push, swing.z * push }, r, spread);
        s->life = f->life[0] + (f->life[1] - f->life[0]) * fx_random(&p->seed);
        s->mass = f->mass[0] + (f->mass[1] - f->mass[0]) * fx_random(&p->seed);
        s->age = 0;
    }
}

// Writes FX_SPARKS * 4 vertices: one streak for each spark. Dead sparks have no size.
static void sparks_draw(const struct bsm_fx *f, const struct sparks *p, const struct m44 *local, struct v3 eye,
                        const float hand[3], struct v3 *pos, uint8_t (*color)[4]) {
    for (int i = 0; i < FX_SPARKS; i++) {
        const struct spark *s = &p->s[i];
        struct v3 head = s->at, tail = head, side = { 0, 0, 0 };
        bool lives = s->age < s->life;
        float u = lives ? s->age / s->life : 0;
        if (lives) {
            tail = v3_add(head, s->way, -fminf(f->length, s->age));
            float w = f->width * fx_table(f->scale, BSM_FX_ROWS, u) / 2;
            if (v3_len(v3_sub(head, tail)) < w) tail = v3_add(head, (struct v3){ 0, 1, 0 }, -w);  // a slow spark is a dot
            side = v3_unit(v3_cross(v3_sub(head, tail), v3_sub(eye, head)));
            side = (struct v3){ side.x * w, side.y * w, side.z * w };
        }
        for (int c = 0; c < 4; c++) {
            pos[i * 4 + c] = m44_point(local, v3_add(c < 2 ? head : tail, side, c & 1 ? 1 : -1));
            fx_color(f, u, c < 2 ? 0 : BSM_FX_COLS - 1, hand, lives, color[i * 4 + c]);
        }
    }
}

// The triangles and texture places never change. Returns the number of indices; room for FX_ROWS * BSM_FX_COLS * 6 or FX_SPARKS * 6.
static int fx_shape(const struct bsm_fx *f, int32_t *idx, float (*uv)[2]) {
    int n = 0;
    if (f->kind == BSM_SPARKS) {
        for (int i = 0; i < FX_SPARKS * 4; i++) { uv[i][0] = i & 1; uv[i][1] = (i & 2) / 2; }
        for (int i = 0; i < FX_SPARKS; i++) for (int j = 0; j < 6; j++) idx[n++] = i * 4 + (int[]){ 0, 1, 2, 2, 1, 3 }[j];
        return n;
    }
    for (int i = 0; i < FX_ROWS * BSM_FX_COLS; i++) { uv[i][0] = (float)(i % BSM_FX_COLS) / (BSM_FX_COLS - 1); uv[i][1] = (float)(i / BSM_FX_COLS) / (FX_ROWS - 1); }
    for (int r = 0; r < FX_ROWS - 1; r++) for (int c = 0; c < BSM_FX_COLS - 1; c++) for (int j = 0; j < 6; j++)
        idx[n++] = r * BSM_FX_COLS + c + (int[]){ 0, 1, BSM_FX_COLS, BSM_FX_COLS, 1, BSM_FX_COLS + 1 }[j];
    return n;
}

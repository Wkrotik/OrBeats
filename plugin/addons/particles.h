// Particles as Unity's particle systems make them, for models whose systems the app has put into the file.
// Plain C without game calls, so it can be tested without a PS4.
// shortcut: no collisions, no particles that make others, and noise that only looks similar to Unity's.
// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "fx.h"

struct particle {
    struct v3 at, way, moved;     // `way`: the speed it has by itself, `moved`: how fast it really goes
    float age, life, size, turn, spin, fall, pick, since;
    float tint[4];
    int npast;
};
struct cloud {  // the particles of one emitter
    struct particle *p;           // e->alive of them
    struct v3 (*past)[BSM_PAST];  // where they were, newest first; NULL without a trail
    struct m44 frame;             // the emitter without its size
    float size;                   // of the emitter in the world
    float clock, owed;
    uint32_t seed;
    int next;
    bool started;
};

static float cloud_between(struct cloud *c, const float v[2]) { return v[0] + (v[1] - v[0]) * fx_random(&c->seed); }
static struct v3 m44_way(const struct m44 *a, struct v3 p) { return v3_sub(m44_point(a, p), (struct v3){ a->m[12], a->m[13], a->m[14] }); }
static struct v3 m44_way_back(const struct m44 *a, struct v3 p) {  // only for a frame, whose axes have length 1
    const float *m = a->m;
    return (struct v3){ m[0] * p.x + m[1] * p.y + m[2] * p.z, m[4] * p.x + m[5] * p.y + m[6] * p.z, m[8] * p.x + m[9] * p.y + m[10] * p.z };
}
static struct v3 v3_times(struct v3 a, float s) { return (struct v3){ a.x * s, a.y * s, a.z * s }; }
static struct v3 row_point(const float m[12], struct v3 p) {
    return (struct v3){ m[0] * p.x + m[1] * p.y + m[2] * p.z + m[3], m[4] * p.x + m[5] * p.y + m[6] * p.z + m[7], m[8] * p.x + m[9] * p.y + m[10] * p.z + m[11] };
}

// Puts the emitter where its node is now. `node` turns the node's space into the world.
static void cloud_place(const struct bsm_emitter *e, struct cloud *c, const struct m44 *node) {
    struct v3 o = m44_point(node, row_point(e->at, (struct v3){ 0, 0, 0 })), axis[3];
    float total = 0;
    for (int i = 0; i < 3; i++) {
        struct v3 one = { i == 0, i == 1, i == 2 };
        axis[i] = v3_sub(m44_point(node, row_point(e->at, one)), o);
        total += v3_len(axis[i]);
    }
    c->size = total / 3;
    struct v3 z = v3_unit(axis[2]), y = v3_unit(v3_cross(z, axis[0]));
    if (v3_len(z) < 0.5f || v3_len(y) < 0.5f) { z = (struct v3){ 0, 0, 1 }; y = (struct v3){ 0, 1, 0 }; }  // it has no size right now
    struct v3 x = v3_cross(y, z);
    c->frame = (struct m44){ { x.x, x.y, x.z, 0, y.x, y.y, y.z, 0, z.x, z.y, z.z, 0, o.x, o.y, o.z, 1 } };
}

// A place and direction in the shape, before the shape's own place.
static void cloud_spot(const struct bsm_emitter *e, struct cloud *c, struct v3 *at, struct v3 *way) {
    float turn = e->arc * fx_random(&c->seed), full = fx_random(&c->seed), up = fx_random(&c->seed);
    float ca = cosf(turn), sa = sinf(turn), hollow = 1 - e->shell;
    float flat = e->radius * sqrtf(hollow * hollow + (1 - hollow * hollow) * full);  // evenly over a disc
    *at = (struct v3){ 0, 0, 0 };
    *way = (struct v3){ 0, 0, 1 };
    switch (e->shape) {
    case BSM_CONE: {
        float lean = e->radius > 1e-4f ? e->angle * flat / e->radius : e->angle * sqrtf(full);
        *at = (struct v3){ ca * flat, sa * flat, 0 };
        *way = (struct v3){ ca * sinf(lean), sa * sinf(lean), cosf(lean) };
        if (e->flags & BSM_VOLUME) *at = v3_add(*at, *way, up * e->height);
        break;
    }
    case BSM_BALL: case BSM_HALF_BALL: {
        float z = e->shape == BSM_BALL ? up * 2 - 1 : up, r = sqrtf(1 - z * z), deep = hollow * hollow * hollow;
        *way = (struct v3){ ca * r, sa * r, z };
        *at = v3_times(*way, e->radius * cbrtf(deep + (1 - deep) * full));
        break;
    }
    case BSM_BOX: *at = (struct v3){ fx_random(&c->seed) - 0.5f, full - 0.5f, up - 0.5f }; break;
    case BSM_CIRCLE:
        *way = (struct v3){ ca, sa, 0 };
        *at = v3_times(*way, flat);
        break;
    case BSM_LINE:
        *at = (struct v3){ (full * 2 - 1) * e->radius, 0, 0 };
        *way = (struct v3){ 0, 1, 0 };
        break;
    case BSM_DONUT: {
        float around = up * 2 * (float)M_PI, r = e->ring * sqrtf(hollow * hollow + (1 - hollow * hollow) * full);
        *way = (struct v3){ ca * cosf(around), sa * cosf(around), sinf(around) };
        *at = v3_add((struct v3){ ca * e->radius, sa * e->radius, 0 }, *way, r);
        break;
    }
    }
}

static void cloud_birth(const struct bsm_emitter *e, struct cloud *c, float ago) {
    struct particle *p = NULL;
    int which = 0;
    for (uint32_t i = 0; i < e->alive && !p; i++) {
        which = (c->next + (int)i) % (int)e->alive;
        if (c->p[which].age >= c->p[which].life) p = &c->p[which];
    }
    if (!p) return;  // as in Unity, a full system makes no more
    c->next = (which + 1) % (int)e->alive;
    memset(p, 0, sizeof(*p));
    float shape = e->sizes == BSM_OWN_SIZE ? e->own : c->size, all = e->sizes == BSM_SHAPE_SIZE ? 1 : shape;
    struct v3 at, way, zero = row_point(e->spot, (struct v3){ 0, 0, 0 });
    cloud_spot(e, c, &at, &way);
    way = v3_unit(v3_sub(row_point(e->spot, way), zero));
    at = v3_times(row_point(e->spot, at), shape);
    way = v3_times(way, cloud_between(c, e->speed) * all);
    p->life = cloud_between(c, e->life);
    p->size = cloud_between(c, e->size) * all;
    p->turn = cloud_between(c, e->turn);
    p->spin = cloud_between(c, e->spin);
    p->fall = cloud_between(c, e->fall);
    p->pick = fx_random(&c->seed);
    float mix = fx_random(&c->seed);
    for (int k = 0; k < 4; k++) p->tint[k] = e->tint[0][k] + (e->tint[1][k] - e->tint[0][k]) * mix;
    if (e->flags & BSM_IN_WORLD) { at = m44_point(&c->frame, at); way = m44_way(&c->frame, way); }
    p->way = p->moved = way;
    p->at = v3_add(at, way, ago);
    p->age = ago;
    if (c->past) { c->past[which][0] = p->at; p->npast = 1; }
}

static void cloud_move(const struct bsm_emitter *e, struct cloud *c, float dt) {
    bool world = e->flags & BSM_IN_WORLD;
    float all = e->sizes == BSM_SHAPE_SIZE ? 1 : e->sizes == BSM_OWN_SIZE ? e->own : c->size;
    struct v3 down = { 0, -9.81f, 0 }, force = v3_times(fx_v(e->force), all), centre = { 0, 0, 0 }, orbit = fx_v(e->orbit);
    if (world) { force = m44_way(&c->frame, force); orbit = m44_way(&c->frame, orbit); centre = (struct v3){ c->frame.m[12], c->frame.m[13], c->frame.m[14] }; }
    else down = m44_way_back(&c->frame, down);
    float slow = e->limit >= 0 ? powf(1 - (e->brake > 1 ? 1 : e->brake < 0 ? 0 : e->brake), dt * 30) : 1, limit = e->limit * all;
    for (uint32_t i = 0; i < e->alive; i++) {
        struct particle *p = &c->p[i];
        if (p->age >= p->life) continue;
        p->age += dt;
        if (p->age >= p->life) continue;
        p->way = v3_add(v3_add(p->way, down, p->fall * dt), force, dt);
        float speed = v3_len(p->way), u = p->age / p->life;
        if (e->limit >= 0 && speed > limit) p->way = v3_times(p->way, (limit + (speed - limit) * slow) / speed);
        float at = u * (BSM_FX_ROWS - 1);
        int r = at >= BSM_FX_ROWS - 1 ? BSM_FX_ROWS - 2 : (int)at;
        struct v3 push = v3_times(v3_mix(fx_v(e->push[r]), fx_v(e->push[r + 1]), at - r), all), out = v3_sub(p->at, centre);
        if (world) push = m44_way(&c->frame, push);
        struct v3 v = v3_add(p->way, push, 1);
        if (e->outward != 0) v = v3_add(v, v3_unit(out), e->outward * all);
        if (e->noise != 0) {
            float f = e->noise_size * 6, t = c->clock * e->noise_speed * 6 + p->pick * 3;
            struct v3 q = v3_times(p->at, f);
            v = v3_add(v, (struct v3){ sinf(q.y + t) + sinf(q.z * 1.7f - t), sinf(q.z + t) + sinf(q.x * 1.7f - t), sinf(q.x + t) + sinf(q.y * 1.7f - t) }, e->noise * all / 2);
        }
        p->at = v3_add(p->at, v, dt);
        float rounds = v3_len(orbit);
        if (rounds > 0) {  // turned around the axis, because straight steps would drift outwards
            struct v3 axis = v3_unit(orbit), from = v3_sub(p->at, centre), k = v3_cross(axis, from);
            float s = sinf(rounds * dt), h = cosf(rounds * dt), along = (axis.x * from.x + axis.y * from.y + axis.z * from.z) * (1 - h);
            p->at = v3_add(centre, v3_add(v3_add(v3_times(from, h), k, s), axis, along), 1);
            v = v3_add(v, k, rounds);
        }
        p->moved = v;
        p->turn += p->spin * dt;
        if (!c->past) continue;
        float gap = e->lasts * p->life / (BSM_PAST - 1);
        p->since += dt;
        if (p->since >= gap) {
            memmove(&c->past[i][1], &c->past[i][0], sizeof(struct v3) * (BSM_PAST - 1));
            if (p->npast < BSM_PAST) p->npast++;
            p->since = gap > 0 ? fmodf(p->since, gap) : 0;
        }
        c->past[i][0] = p->at;
    }
}

static void cloud_emit(const struct bsm_emitter *e, struct cloud *c, float dt, float way) {
    float before = c->clock - e->delay;
    c->clock += dt;
    float now = c->clock - e->delay;
    if (now < 0) return;
    bool first = !c->started;
    c->started = true;
    if (!(e->flags & BSM_LOOPS) && before >= e->duration) return;
    c->owed = fminf(c->owed + e->rate * dt + e->by_way * way, (float)e->alive);
    for (; c->owed >= 1; c->owed--) cloud_birth(e, c, dt * fx_random(&c->seed));
    if (before < 0) before = 0;
    float round = e->flags & BSM_LOOPS ? floorf(before / e->duration) * e->duration : 0;
    for (uint32_t i = 0; i < e->nburst; i++) {
        const struct bsm_burst *b = &e->burst[i];
        for (int again = 0; again < 2; again++) {  // this round and the next
            if (again && !(e->flags & BSM_LOOPS)) break;
            for (int k = 0; k < (int)b->cycles && k < 64; k++) {
                float when = round + again * e->duration + b->time + k * b->every;
                if (b->time + k * b->every > e->duration || when > now || (when <= before && !(first && when <= 0))) continue;
                for (int j = 0; j < (int)b->count && j < BSM_ALIVE; j++) cloud_birth(e, c, 0);
            }
        }
    }
}

// Once per frame. `node` turns the emitter's node into the world.
static void cloud_step(const struct bsm_emitter *e, struct cloud *c, const struct m44 *node, float dt) {
    struct v3 was = { c->frame.m[12], c->frame.m[13], c->frame.m[14] };
    bool first = !c->started && c->clock == 0;
    cloud_place(e, c, node);
    if (first && e->flags & BSM_WARM)  // as if it had been running for a while
        for (int i = 0; i < 40; i++) { cloud_move(e, c, e->life[1] / 40); cloud_emit(e, c, e->life[1] / 40, 0); }
    if (!(dt > 0)) return;
    if (dt > 0.1f) dt = 0.1f;
    float way = first ? 0 : v3_len(v3_sub((struct v3){ c->frame.m[12], c->frame.m[13], c->frame.m[14] }, was));
    cloud_move(e, c, dt);
    cloud_emit(e, c, dt, way < 5 ? way : 0);
}

static void cloud_color(const struct bsm_emitter *e, const struct particle *p, const float *more, uint8_t out[4]) {
    float u = p->age / p->life * (BSM_FX_ROWS - 1);
    int r = u >= BSM_FX_ROWS - 1 ? BSM_FX_ROWS - 2 : (int)u;
    for (int k = 0; k < 4; k++) out[k] = fx_byte((e->color[r][k] + (e->color[r + 1][k] - e->color[r][k]) * (u - r)) * p->tint[k] * (more ? more[k] : 1));
}

// Writes e->alive * 4 vertices. `local` turns the world into the space of the mesh.
static void cloud_draw(const struct bsm_emitter *e, const struct cloud *c, const struct m44 *local, struct v3 eye, struct v3 *pos, float (*uv)[2], uint8_t (*color)[4]) {
    bool world = e->flags & BSM_IN_WORLD;
    int tiles = (int)(e->tiles[0] * e->tiles[1]);
    for (uint32_t i = 0; i < e->alive; i++, pos += 4, uv += 4, color += 4) {
        const struct particle *p = &c->p[i];
        if (p->age >= p->life) { memset(pos, 0, 4 * sizeof(*pos)); memset(color, 0, 4 * sizeof(*color)); continue; }
        struct v3 at = world ? p->at : m44_point(&c->frame, p->at), x, y, to = v3_unit(v3_sub(eye, at)), top = { 0, 1, 0 };
        float size = p->size * fx_table(e->grow, BSM_FX_ROWS, p->age / p->life), wide = size / 2, high = size / 2;
        if (e->look == BSM_STRETCHED) {
            struct v3 moved = world ? p->moved : m44_way(&c->frame, p->moved);
            high = (size * fabsf(e->stretch) + v3_len(moved) * fabsf(e->stretch_speed)) / 2;
            y = v3_unit(moved);
            x = v3_unit(v3_cross(y, to));
            at = v3_add(at, y, -high);  // the particle is at the head of it
        } else {
            if (e->look == BSM_LYING) { x = (struct v3){ 1, 0, 0 }; y = (struct v3){ 0, 0, 1 }; }
            else if (e->look == BSM_TURNED) { x = m44_way(&c->frame, (struct v3){ 1, 0, 0 }); y = m44_way(&c->frame, top); }
            else {
                x = v3_unit(v3_cross(to, top));
                if (v3_len(x) < 0.5f) x = (struct v3){ 1, 0, 0 };
                y = e->look == BSM_STANDING ? top : v3_cross(x, to);
            }
            float s = sinf(p->turn), k = cosf(p->turn);
            struct v3 a = v3_add(v3_times(x, k), y, s);
            y = v3_add(v3_times(y, k), x, -s);
            x = a;
        }
        uint8_t look[4];
        cloud_color(e, p, NULL, look);
        float left = 0, low = 0, w = 1, h = 1;
        if (tiles > 1) {
            float u = p->age / p->life * e->rounds;
            u -= floorf(u);
            int one = (int)(e->frames[0] + (e->frames[1] - e->frames[0]) * u + (e->frames[0] == e->frames[1] ? 0 : 1e-3f));
            one = one < 0 ? 0 : one % tiles;
            w = 1 / e->tiles[0]; h = 1 / e->tiles[1];
            left = (float)(one % (int)e->tiles[0]) * w;
            low = 1 - (float)(one / (int)e->tiles[0] + 1) * h;
        }
        for (int k = 0; k < 4; k++) {
            pos[k] = m44_point(local, v3_add(v3_add(at, x, k & 1 ? wide : -wide), y, k & 2 ? high : -high));
            bool right = k & 1, up = k & 2;
            if (e->look == BSM_STRETCHED) { right = !(k & 2); up = k & 1; }  // As in Unity, the picture lies along the way: its left side is the head.
            uv[k][0] = left + (right ? w : 0);
            uv[k][1] = low + (up ? h : 0);
            memcpy(color[k], look, 4);
        }
    }
}

// Writes e->alive * BSM_PAST * 2 vertices: a band behind every particle, turned to the eye.
static void cloud_draw_trails(const struct bsm_emitter *e, const struct cloud *c, const struct m44 *local, struct v3 eye, struct v3 *pos, uint8_t (*color)[4]) {
    bool world = e->flags & BSM_IN_WORLD;
    for (uint32_t i = 0; i < e->alive; i++, pos += BSM_PAST * 2, color += BSM_PAST * 2) {
        const struct particle *p = &c->p[i];
        if (p->age >= p->life || p->npast < 2) { memset(pos, 0, BSM_PAST * 2 * sizeof(*pos)); memset(color, 0, BSM_PAST * 2 * sizeof(*color)); continue; }
        float size = e->wide_as_size ? p->size * fx_table(e->grow, BSM_FX_ROWS, p->age / p->life) : 1;
        struct v3 at[BSM_PAST], side = { 0, 0, 0 };
        for (int k = 0; k < BSM_PAST; k++) { struct v3 q = c->past[i][k < p->npast ? k : p->npast - 1]; at[k] = world ? q : m44_point(&c->frame, q); }
        for (int k = 0; k < BSM_PAST; k++) {
            struct v3 way = v3_sub(at[k ? k - 1 : 0], at[k + 1 < BSM_PAST ? k + 1 : k]), s = v3_unit(v3_cross(way, v3_sub(eye, at[k])));
            if (v3_len(s) > 0) side = s;
            float w = e->wide[k] * size / 2;
            uint8_t look[4];
            cloud_color(e, p, e->shine[k], look);
            for (int j = 0; j < 2; j++) { pos[k * 2 + j] = m44_point(local, v3_add(at[k], side, j ? w : -w)); memcpy(color[k * 2 + j], look, 4); }
        }
    }
}

// The triangles, which never change. Return the number of indices: alive * 6, and alive * (BSM_PAST - 1) * 6.
static int cloud_shape(uint32_t alive, int32_t *idx) {
    int n = 0;
    for (uint32_t i = 0; i < alive; i++) for (int j = 0; j < 6; j++) idx[n++] = (int32_t)i * 4 + (int[]){ 0, 2, 1, 1, 2, 3 }[j];
    return n;
}
static int cloud_trail_shape(uint32_t alive, int32_t *idx, float (*uv)[2]) {
    int n = 0;
    for (uint32_t i = 0; i < alive; i++)
        for (int k = 0; k < BSM_PAST; k++) {
            int at = ((int)i * BSM_PAST + k) * 2;
            for (int j = 0; j < 2; j++) { uv[at + j][0] = (float)k / (BSM_PAST - 1); uv[at + j][1] = (float)j; }
            for (int j = 0; k + 1 < BSM_PAST && j < 6; j++) idx[n++] = at + (int[]){ 0, 2, 1, 1, 2, 3 }[j];
        }
    return n;
}

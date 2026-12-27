// Reads the .bsm model files that the app writes (app/core/model.h). Plain C that C++ accepts too: the plugin, the app and the tests use it.
// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

enum { BSM_MATTE, BSM_GLOW, BSM_ADD, BSM_BLEND };
enum { BSM_TEX = 64, BSM_MAT = 256, BSM_MESH = 512 };  // the app refuses to write more

struct bsm_tex { const uint8_t *png; uint32_t size; };
struct bsm_mat { uint32_t kind; int32_t tex; uint32_t custom, light; float glow, color[4]; };  // as in the file
struct bsm_mesh { uint32_t hand, mat, nvert, nidx; const float *pos, *uv; const uint8_t *color; const int32_t *idx; const uint8_t (*skin)[8]; };

// Characters (kind 2) also have four bones and their weights for every vertex, and a body at the end. body.h names the bones.
// Their `hand` is 1 for what covers the player's own eyes.
enum { BSM_BONES = 19 };
struct bsm_pose { float p[3], q[4]; };
struct bsm_body {  // as in the file
    uint32_t legs;                       // 0: a head and hands without a body
    float rest[BSM_BONES][3];            // where the bones are in the rest pose
    struct bsm_pose at[3];               // where the headset and the left and right saber are in the rest pose
};

// Effects come last in the file and older files have none. See fx.h for what the numbers do.
enum { BSM_FX = 12, BSM_FX_ROWS = 16, BSM_FX_COLS = 8, BSM_DRIVERS = 4 };
enum { BSM_TIP, BSM_BLADE, BSM_SPARKS };       // kind: line behind a point, sheet behind the blade, sparks
enum { BSM_ALWAYS, BSM_CUT, BSM_MISS };        // trigger of sparks
enum { BSM_SPEED = 1, BSM_LOOP = 2 };          // type of a driver: the tip's speed, or a clock
struct bsm_driver { uint32_t type; float from, to, rise, fall, alpha[BSM_FX_ROWS], scale[BSM_FX_ROWS]; };
struct bsm_fx {  // as in the file
    uint32_t kind, hand, mat, queue, trigger, ndriver;
    float length, width, from[3], to[3], scale[BSM_FX_ROWS];
    float color[BSM_FX_ROWS][BSM_FX_COLS][5];  // red, green, blue, share of the saber's colour, opacity
    struct bsm_driver driver[BSM_DRIVERS];
    float count, share, period, spread, life[2], mass[2], random, inertia, damping, gravity[3];
};

struct bsm {
    uint32_t kind, hide, ntex, nmat, nmesh;
    float trail;  // seconds, below 0: the game's own
    struct bsm_tex tex[BSM_TEX];
    struct bsm_mat mat[BSM_MAT];
    struct bsm_mesh mesh[BSM_MESH];
    uint32_t nfx;
    struct bsm_fx fx[BSM_FX];
    struct bsm_body body;
};

// The next `count` items of `size` bytes, or NULL when the file is too short for them.
static const void *bsm_take(const uint8_t *data, size_t len, size_t *at, size_t count, size_t size) {
    if (count > (len - *at) / size) return NULL;
    const void *p = data + *at;
    *at += count * size;
    return p;
}

// Fills `b` with pointers into `data` (4-byte aligned). Returns what is wrong with the file, or NULL.
static const char *bsm_read(struct bsm *b, const uint8_t *data, size_t len) {
    size_t at = 0;
    const uint32_t *h = (const uint32_t *)bsm_take(data, len, &at, 1, 28 + 128);  // the two names are only for people
    if (!h || memcmp(h, "BSM2", 4)) return "not a .bsm file";
    float trail;
    memcpy(&trail, h + 6, 4);
    b->trail = trail;
    b->kind = h[1]; b->hide = h[2]; b->ntex = h[3]; b->nmat = h[4]; b->nmesh = h[5];
    if (b->kind > 2 || b->ntex > BSM_TEX || b->nmat > BSM_MAT || b->nmesh > BSM_MESH || !(trail >= -1 && trail <= 5)) return "made by another version of the converter";
    for (uint32_t i = 0; i < b->ntex; i++) {
        const uint32_t *size = (const uint32_t *)bsm_take(data, len, &at, 1, 4);
        if (!size || *size > len) return "cut off in a texture";
        b->tex[i].size = *size;
        if (!(b->tex[i].png = (const uint8_t *)bsm_take(data, len, &at, (*size + 3) / 4, 4))) return "cut off in a texture";
    }
    const void *mats = bsm_take(data, len, &at, b->nmat, sizeof(struct bsm_mat));
    if (!mats) return "cut off in the materials";
    memcpy(b->mat, mats, b->nmat * sizeof(struct bsm_mat));
    for (uint32_t i = 0; i < b->nmat; i++) {
        if (b->mat[i].kind > BSM_BLEND || b->mat[i].tex < -1 || b->mat[i].tex >= (int32_t)b->ntex) return "a wrong material";
        for (const float *v = &b->mat[i].glow; v < (const float *)(&b->mat[i] + 1); v++) if (!(fabsf(*v) < 1e4f)) return "a wrong material";
    }
    for (uint32_t i = 0; i < b->nmesh; i++) {
        struct bsm_mesh *m = &b->mesh[i];
        const uint32_t *n = (const uint32_t *)bsm_take(data, len, &at, 4, 4);
        if (!n) return "cut off in a mesh";
        memcpy(m, n, 16);
        if (m->hand > 2 || m->mat >= b->nmat || m->nvert > 65535 || m->nidx % 3) return "a wrong mesh";
        m->pos = (const float *)bsm_take(data, len, &at, m->nvert, 12);
        m->uv = m->pos ? (const float *)bsm_take(data, len, &at, m->nvert, 8) : NULL;
        m->color = m->uv ? (const uint8_t *)bsm_take(data, len, &at, m->nvert, 4) : NULL;
        m->idx = m->color ? (const int32_t *)bsm_take(data, len, &at, m->nidx, 4) : NULL;
        if (!m->idx) return "cut off in a mesh";
        m->skin = b->kind == 2 ? (const uint8_t (*)[8])bsm_take(data, len, &at, m->nvert, 8) : NULL;
        if (b->kind == 2 && !m->skin) return "cut off in a mesh";
        for (uint32_t j = 0; m->skin && j < m->nvert * 4; j++) if (m->skin[j / 4][j % 4] >= BSM_BONES) return "a wrong bone";
        for (uint32_t j = 0; j < m->nidx; j++) if ((uint32_t)m->idx[j] >= m->nvert) return "a wrong triangle";
        for (uint32_t j = 0; j < m->nvert * 3; j++) if (!(fabsf(m->pos[j]) < 1e6f)) return "a wrong point";
    }
    b->nfx = 0;
    if (b->kind == 2) {
        const void *body = bsm_take(data, len, &at, 1, sizeof(struct bsm_body));
        if (!body || at != len) return "a wrong body";
        memcpy(&b->body, body, sizeof(b->body));
        for (const float *v = b->body.rest[0]; v < (const float *)(&b->body + 1); v++) if (!(fabsf(*v) < 100)) return "a wrong body";
        for (int i = 0; i < 3; i++) {  // Rotations have length 1.
            const float *q = b->body.at[i].q;
            if (!(fabsf(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3] - 1) < 0.01f)) return "a wrong body";
        }
        return b->body.at[0].p[1] > 0.05f ? NULL : "a wrong body";
    }
    if (at == len) return NULL;
    const uint32_t *nfx = (const uint32_t *)bsm_take(data, len, &at, 1, 4);
    if (!nfx || *nfx > BSM_FX) return "wrong effects";
    const void *fx = bsm_take(data, len, &at, *nfx, sizeof(struct bsm_fx));
    if (!fx || at != len) return "wrong effects";
    memcpy(b->fx, fx, *nfx * sizeof(struct bsm_fx));
    for (uint32_t i = 0; i < *nfx; i++) {
        const struct bsm_fx *f = &b->fx[i];
        if (f->kind > BSM_SPARKS || f->hand > 2 || f->mat >= b->nmat || f->queue > 5000 || f->trigger > BSM_MISS || f->ndriver > BSM_DRIVERS) return "a wrong effect";
        for (const float *v = &f->length; v < (const float *)f->driver; v++) if (!(fabsf(*v) < 1e4f)) return "a wrong effect";
        for (const float *v = &f->count; v < (const float *)(f + 1); v++) if (!(fabsf(*v) < 1e4f)) return "a wrong effect";
        for (uint32_t j = 0; j < f->ndriver; j++)
            for (const float *v = &f->driver[j].from; v < (const float *)(&f->driver[j] + 1); v++) if (!(fabsf(*v) < 1e4f)) return "a wrong effect";
    }
    b->nfx = *nfx;
    return NULL;
}

// Which part of a stage an object belongs to, by its name. The number is its bit in `hide`.
enum { PART_HIGHWAY, PART_TOWERS, PART_PLATFORM, PART_BARS, PART_SMALL_RINGS, PART_BIG_RINGS, PART_BACK_COLUMNS,
       PART_BACK_LASERS, PART_DOUBLE_LASERS, PART_ROTATING_LASERS, PART_TRACK_LIGHTS, PART_KEEP };
static int stage_part(const char *name) {
    static const struct { const char *word; int part; } words[] = {  // the first word found decides
        { "HUD", PART_KEEP }, { "PlayersPlace", PART_PLATFORM }, { "Spectrogram", PART_BARS },
        { "BigTrack", PART_BIG_RINGS }, { "BigLights", PART_BIG_RINGS }, { "BigCenter", PART_BIG_RINGS },
        { "DistantRings", PART_BIG_RINGS }, { "TrackLaneRings2", PART_BIG_RINGS }, { "Ring", PART_SMALL_RINGS },
        { "BackColumn", PART_BACK_COLUMNS }, { "DoubleColorLaser", PART_DOUBLE_LASERS }, { "RotatingLaser", PART_ROTATING_LASERS },
        { "FrontLight", PART_BACK_LASERS }, { "BackLaser", PART_BACK_LASERS },
        { "NeonTube", PART_TRACK_LIGHTS }, { "Light", PART_TRACK_LIGHTS }, { "Laser", PART_TRACK_LIGHTS }, { "Glow", PART_TRACK_LIGHTS },
        { "Building", PART_TOWERS }, { "Tower", PART_TOWERS }, { "Pillar", PART_TOWERS }, { "Hall", PART_TOWERS }, { "Tentacle", PART_TOWERS },
        { "Cones", PART_TOWERS }, { "City", PART_TOWERS }, { "Mountain", PART_TOWERS }, { "Arena", PART_TOWERS }, { "Structure", PART_TOWERS },
    };
    for (unsigned i = 0; i < sizeof(words) / sizeof(*words); i++) if (strstr(name, words[i].word)) return words[i].part;
    return PART_HIGHWAY;
}

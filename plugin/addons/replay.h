// Replay files: where the head and both sabers were at every frame of a song. Plain C, so it can be tested without a PS4.
// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

struct pose { float p[3], q[4]; };                        // position and rotation in the world
struct frame {
    float t;                       // song time in seconds
    struct pose head, saber[2];
    float local[4];                // the head as the notes see it: position inside the play area, and its depth alone
};
struct replay {  // the start of a file; the frames follow
    char mark[4];             // "BSR1"
    uint32_t frames;
    uint8_t modifiers[28];    // the game's GameplayModifiers as it is in memory
    float height, jump_duration, jump_offset;
    int32_t jump_type;
    uint8_t left_handed, auto_height, cleared, unused;
};

// "level-1a2b3c4d-Standard-4": readable, safe as a file name, and different for every level.
static void replay_name(char *out, size_t size, const uint16_t *level, int len, const char *characteristic, int difficulty) {
    uint32_t crc = ~0u;
    size_t n = 0;
    for (int i = 0; i < len * 2; i++) {
        crc ^= ((const uint8_t *)level)[i];
        for (int k = 0; k < 8; k++) crc = crc >> 1 ^ (crc & 1 ? 0xEDB88320u : 0);
    }
    char name[64];
    for (int i = 0; i < len && n < sizeof(name) - 1; i++) {
        uint16_t c = level[i];
        bool plain = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
        name[n++] = plain ? (char)c : '_';
    }
    name[n] = 0;
    snprintf(out, size, "%s-%08x-%s-%d", name, ~crc, characteristic, difficulty);
}

static const char *replay_wrong(const struct replay *r, const struct frame *f, size_t size) {
    if (size < sizeof(*r) || memcmp(r->mark, "BSR1", 4)) return "not a replay of this version";
    if (r->frames < 2 || (size - sizeof(*r)) / sizeof(*f) != r->frames || (size - sizeof(*r)) % sizeof(*f)) return "cut off";
    // The game gets these as they are: energy type, obstacles and song speed are lists of a few choices, the rest are switches.
    for (int i = 0; i < 28; i++) if (r->modifiers[i] > (i == 8 ? 2 : i == 20 ? 3 : 1)) return "a wrong modifier";
    if (!(fabsf(r->height) < 10) || !(fabsf(r->jump_duration) < 100) || !(fabsf(r->jump_offset) < 100) || r->jump_type < 0 || r->jump_type > 1 || r->left_handed > 1 || r->auto_height > 1) return "a wrong setting";
    for (uint32_t i = 0; i < r->frames; i++) {
        const float *v = &f[i].t;
        if (i && !(f[i].t > f[i - 1].t)) return "its times are out of order";
        for (unsigned k = 0; k < sizeof(*f) / 4; k++) if (!(fabsf(v[k]) < 1e5f)) return "a wrong number";
        const float *turns[] = { f[i].head.q, f[i].saber[0].q, f[i].saber[1].q };
        for (int k = 0; k < 3; k++) {  // The game always has rotations of length 1. Any other one bends what it is given to.
            const float *q = turns[k];
            if (!(fabsf(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3] - 1) < 0.01f)) return "a wrong rotation";
        }
    }
    return NULL;
}

// Moves a pose by an offset in its own directions.
static void pose_offset(struct pose *a, const float at[3]) {
    const float *q = a->q;
    float t[3];
    for (int i = 0; i < 3; i++) t[i] = 2 * (q[(i + 1) % 3] * at[(i + 2) % 3] - q[(i + 2) % 3] * at[(i + 1) % 3]);
    for (int i = 0; i < 3; i++) a->p[i] += at[i] + q[3] * t[i] + q[(i + 1) % 3] * t[(i + 2) % 3] - q[(i + 2) % 3] * t[(i + 1) % 3];
}

static struct pose pose_mix(const struct pose *a, const struct pose *b, float u) {
    struct pose r;
    float dot = 0, len = 0;
    for (int i = 0; i < 4; i++) dot += a->q[i] * b->q[i];
    for (int i = 0; i < 3; i++) r.p[i] = a->p[i] + (b->p[i] - a->p[i]) * u;
    for (int i = 0; i < 4; i++) { r.q[i] = a->q[i] + ((dot < 0 ? -b->q[i] : b->q[i]) - a->q[i]) * u; len += r.q[i] * r.q[i]; }
    len = sqrtf(len);
    if (!(len > 1e-6f)) return *a;
    for (int i = 0; i < 4; i++) r.q[i] /= len;
    return r;
}

// Everything at song time `t`, between two recorded frames. `at` remembers the place, because time mostly goes on.
static struct frame replay_at(const struct frame *f, uint32_t count, uint32_t *at, float t) {
    if (*at >= count || t < f[*at].t) *at = 0;
    while (*at + 1 < count && f[*at + 1].t <= t) ++*at;
    const struct frame *a = &f[*at], *b = *at + 1 < count ? a + 1 : a;
    float u = b->t > a->t ? (t - a->t) / (b->t - a->t) : 0;
    u = u < 0 ? 0 : u > 1 ? 1 : u;
    struct frame r = { .t = t, .head = pose_mix(&a->head, &b->head, u) };
    for (int i = 0; i < 2; i++) r.saber[i] = pose_mix(&a->saber[i], &b->saber[i], u);
    for (int i = 0; i < 4; i++) r.local[i] = a->local[i] + (b->local[i] - a->local[i]) * u;
    return r;
}

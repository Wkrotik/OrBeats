// Parts of a model that move by themselves, along keys that the app has made from the model's animations.
// Plain C without game calls, so it can be tested without a PS4.
// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "fx.h"

struct motion { float place[3], turn[4], size[3]; };  // as one key

// Where the node is `time` seconds after the model has appeared.
static struct motion motion_at(const struct bsm_node *n, const float *keys, double time) {
    double u = n->count > 1 && time > 0 ? time / n->length : 0;  // in rounds
    if (n->after == BSM_AGAIN) u -= floor(u);
    else if (n->after == BSM_BACK) { u = fmod(u, 2); if (u > 1) u = 2 - u; }
    else if (u > 1) u = 1;
    double where = u * (n->count - 1);
    uint32_t i = (uint32_t)where;
    if (i + 1 >= n->count) i = n->count > 1 ? n->count - 2 : 0;
    float t = (float)(where - i), out[BSM_KEY];
    const float *a = keys + (size_t)(n->first + i) * BSM_KEY, *b = n->count > 1 ? a + BSM_KEY : a;
    float same = a[3] * b[3] + a[4] * b[4] + a[5] * b[5] + a[6] * b[6] < 0 ? -1 : 1;  // the shorter way around
    for (int k = 0; k < BSM_KEY; k++) out[k] = a[k] + (b[k] * (k >= 3 && k < 7 ? same : 1) - a[k]) * t;
    float len = sqrtf(out[3] * out[3] + out[4] * out[4] + out[5] * out[5] + out[6] * out[6]);
    struct motion m = { { out[0], out[1], out[2] }, { 0, 0, 0, 1 }, { out[7], out[8], out[9] } };
    if (len > 1e-6f) for (int k = 0; k < 4; k++) m.turn[k] = out[3 + k] / len;
    return m;
}

// Colour inputs to the game's particle shader, shared by notes and sabers.
// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "bsm.h"

struct color { float r, g, b, a; };

static struct color note_tint(struct color c, float strength) {
    // Some notes ask for 4x. Keep the hue instead of clipping channels separately.
    float peak = fmaxf(c.r, fmaxf(c.g, c.b));
    if (strength < 0) strength = 1;
    if (strength * peak > 1) strength = 1 / peak;
    return (struct color){ c.r * strength, c.g * strength, c.b * strength, c.a };
}

static struct color hand_tint(const struct bsm_mat *m, struct color c) {
    float fixed = ((m->custom >> BSM_FIXED_SHIFT) & 255) / 255.0f;
    return (struct color){ c.r * (1 - fixed) + m->color[0] * fixed, c.g * (1 - fixed) + m->color[1] * fixed,
                           c.b * (1 - fixed) + m->color[2] * fixed, m->color[3] };
}

static struct color shader_tint(const struct bsm_mat *m, struct color c) {
    if (m->kind == BSM_MATTE) c.a = 1;
    if (m->kind == BSM_GLOW) {
        // Alpha carries bloom but also multiplies RGB. Limit RGB compensation without turning a faint glow into full bloom.
        c.a = m->glow > 0 ? fmaxf(0.05f, m->glow) : 1;
        c.r /= c.a; c.g /= c.a; c.b /= c.a;
    }
    return c;
}

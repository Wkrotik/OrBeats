// A mod for the tests. NUMBER makes several different ones that share a method. SPDX-License-Identifier: GPL-3.0-only
#include <stdio.h>
#define TEXT_(x) #x
#define TEXT(x) TEXT_(x)
#define MOD_ID "sample-" TEXT(NUMBER)
#include "orbeats_mod.h"
ORB_SWITCH(loud, "Loud", false)
ORB_CHOICE(size, "Size", 1, "Small", "Medium", "Large")
static void (*o_explosion)(void *, struct vec3, const void *);
static void hk_explosion(void *self, struct vec3 at, const void *method) {
    char line[80];
    snprintf(line, sizeof(line), "explosion at %.0f %.0f %.0f, loud %d, size %s", (double)at.x, (double)at.y, (double)at.z, loud.now, size_values[size.now]);
    orb_log(line);
    o_explosion(self, at, method);
}
static bool start(void) {
    if (orb->size < sizeof(struct orb_api) || orb->runtime("open") || !orb->runtime("il2cpp_string_new")) return false;
    if (!orb->hook("BombExplosionEffect", "SpawnExplosion", 1, (void *)hk_explosion, (void **)&o_explosion)) return false;
    return NUMBER != 3 || orb->hook("Not", "There", 0, (void *)hk_explosion, (void **)&o_explosion);  // The third one does not fit this game.
}
ORB_MOD("Sample " TEXT(NUMBER), start, &loud, &size)

// A mod for the tests. NUMBER makes several different ones that share a method. SPDX-License-Identifier: GPL-3.0-only
#include <stdio.h>
#define TEXT_(x) #x
#define TEXT(x) TEXT_(x)
#define MOD_ID "sample-" TEXT(NUMBER)
#include "orbeats_mod.h"
#if NUMBER == 4  // Custom rows, opening their own file through libkernel instead of using ORB_SWITCH.
#include <orbis/libkernel.h>
#include "folders.h"
#include "../../addons/settings.h"
#define FILE_NAME ORB_CHOSEN "/mod-" MOD_ID ".txt"
static void value(char *out, size_t size) {
    int fd = sceKernelOpen(FILE_NAME, 0, 0);
    int n = fd >= 0 ? (int)sceKernelRead(fd, out, size - 1) : 0;
    if (fd >= 0) sceKernelClose(fd);
    out[n > 0 ? n : 0] = 0;
}
static void step(int direction) {
    (void)direction;
    int fd = sceKernelOpen(FILE_NAME, 0x601, 0666);
    if (fd >= 0) sceKernelWrite(fd, "new", 3), sceKernelClose(fd);
}
__attribute__((visibility("default"))) BS_SETTINGS(bsmod_settings_v3, "Sample 4", { .name = "View", .value = value, .step = step });
static bool start(void) {
    char text[32];
    value(text, sizeof(text)); orb_log(text);
    step(1); value(text, sizeof(text));
    return !strcmp(text, "new");
}
ORB_MOD("Sample 4", start)
#else
ORB_SWITCH(loud, "Loud", false)
ORB_CHOICE(size, "Size", 1, "Small", "Medium", "Large")
#if NUMBER < 3  // The kinds since 0.25.0, in a list of their own.
ORB_NUMBER(shift, "Shift", 0, -200, 200, 5, 1, " cm")
ORB_COLOR(paint, "Paint", 0xFF8800)
ORB_MORE(&shift.option, &paint)
#endif
static void (*o_explosion)(void *, struct vec3, const void *);
static void hk_explosion(void *self, struct vec3 at, const void *method) {
    char line[80];
    snprintf(line, sizeof(line), "explosion at %.0f %.0f %.0f, loud %d, size %s", (double)at.x, (double)at.y, (double)at.z, loud.now, size_values[size.now]);
    orb_log(line);
    o_explosion(self, at, method);
}
static bool start(void) {
#if NUMBER < 3
    char line[80];
    snprintf(line, sizeof(line), "shift %.1f, paint %06X", (double)orb_number(&shift), (unsigned)paint.now);
    orb_log(line);
#endif
    if (orb->size < sizeof(struct orb_api) || orb->runtime("open") || !orb->runtime("il2cpp_string_new")) return false;
    if (!orb->hook("BombExplosionEffect", "SpawnExplosion", 1, (void *)hk_explosion, (void **)&o_explosion)) return false;
    return NUMBER != 3 || orb->hook("Not", "There", 0, (void *)hk_explosion, (void **)&o_explosion);  // The third one does not fit this game.
}
ORB_MOD("Sample " TEXT(NUMBER), start, &loud, &size)
#endif

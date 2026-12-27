// Small text files, and picking one file out of a folder.
// SPDX-License-Identifier: GPL-3.0-only
#define ADDON "FILES"
#include "addons.h"
#include "base.h"

int bs_create(const char *path) {
    int fd = sceKernelOpen(path, 0x0001 | 0x0200 | 0x0400, 0666);  // write, create, start empty
    if (fd >= 0) sceKernelFchmod(fd, 0666);  // The game's umask removes every permission.
    return fd;
}

bool bs_folder(const char *path) {
    if (sceKernelMkdir(path, 0777) < 0) return false;
    sceKernelChmod(path, 0777);
    return true;
}

bool bs_read_text(const char *path, char *out, size_t size) {
    size_t len = 0;
    int64_t n;
    int fd = sceKernelOpen(path, 0, 0);
    out[0] = 0;
    if (fd < 0) return false;
    while (len < size - 1 && (n = (int64_t)sceKernelRead(fd, out + len, size - 1 - len)) > 0) len += (size_t)n;
    sceKernelClose(fd);
    out[len] = 0;
    if (len == size - 1) { bs_log("%s: too large", path); return false; }
    return len > 0;
}

void bs_write_text(const char *path, const char *text) {
    int fd = bs_create(path);
    if (fd < 0) { bs_log("cannot write %s", path); return; }
    sceKernelWrite(fd, text, strlen(text));
    sceKernelClose(fd);
}

// shortcut: 512 files per folder and names up to 63 characters, the rest is left out; raise when someone has more
static void add(struct bs_pick *p, const char *name, size_t len) {
    if (p->count == BS_FILES) return;
    char item[BS_NAME] = { 0 };
    memcpy(item, name, len);
    int i = p->count++;
    for (; i > 0 && strcmp(p->file[i - 1], item) > 0; i--) memcpy(p->file[i], p->file[i - 1], BS_NAME);
    memcpy(p->file[i], item, BS_NAME);
}
static void list(struct bs_pick *p) {
    p->count = 0;
    for (int i = 0; i < 2 && p->more[i]; i++) add(p, p->more[i], strlen(p->more[i]));
    int fd = sceKernelOpen(p->folder, 0x20000, 0);  // read a directory
    if (fd < 0) return;
    static char buf[4096];
    int got, end = (int)strlen(p->ending);
    while ((got = sceKernelGetdents(fd, buf, sizeof(buf))) > 0) {
        for (int at = 0; at + 8 < got;) {
            int reclen = *(uint16_t *)(buf + at + 4), len = *(uint8_t *)(buf + at + 7);
            const char *name = buf + at + 8;
            at += reclen ? reclen : got;
            if (len <= end || len - end >= BS_NAME || name[0] == '.' || memcmp(name + len - end, p->ending, (size_t)end) ) continue;
            add(p, name, (size_t)(len - end));
        }
    }
    sceKernelClose(fd);
}

bool addons_mods(void) {
    static struct bs_pick mods = { .folder = ORB_MODS, .ending = ".prx" };
    list(&mods);
    return mods.count > 0;
}

// The order is: none, then the files by name, then none again. Works too when the picked file is gone.
void bs_pick_step(struct bs_pick *p, int direction) {
    list(p);  // files sent while the game runs count too
    int i = direction > 0 ? 0 : p->count - 1;
    if (p->now[0] && direction > 0) while (i < p->count && strcmp(p->file[i], p->now) <= 0) i++;
    if (p->now[0] && direction < 0) while (i >= 0 && strcmp(p->file[i], p->now) >= 0) i--;
    if (i >= 0 && i < p->count) memcpy(p->now, p->file[i], BS_NAME); else memset(p->now, 0, BS_NAME);
}

bool bs_pick_any(struct bs_pick *p, char out[BS_NAME]) {
    list(p);
    const int more = !p->more[0] ? 0 : p->more[1] ? 2 : 1;
    if (p->count <= more) return false;
    static uint64_t state;
    state = (state ^ sceKernelGetProcessTime()) * 0x9E3779B97F4A7C15u + 1;  // Frames come at even times, so the clock alone would repeat itself.
    for (uint64_t i = state >> 33;; i++) {
        const char *one = p->file[i % (uint64_t)p->count];
        if ((more > 0 && !strcmp(one, p->more[0])) || (more > 1 && !strcmp(one, p->more[1]))) continue;
        memcpy(out, one, BS_NAME);
        return true;
    }
}

void bs_pick_value(const struct bs_pick *p, char *out, size_t size) { snprintf(out, size, "%s", p->now[0] ? p->now : p->none); }

bool bs_picks_load(const char *name, struct bs_pick *a, struct bs_pick *b) {
    char text[2 * BS_NAME + 2];
    if (!bs_option_read(name, text, sizeof(text))) return false;
    char *second = strchr(text, '\n');
    if (!second) return false;
    *second++ = 0;
    second[strcspn(second, "\n")] = 0;
    if (strlen(text) < BS_NAME) strcpy(a->now, text);
    if (strlen(second) < BS_NAME) strcpy(b->now, second);
    return true;
}
void bs_picks_save(const char *name, const struct bs_pick *a, const struct bs_pick *b) {
    char text[2 * BS_NAME + 3];
    snprintf(text, sizeof(text), "%s\n%s\n", a->now, b->now);
    bs_option_write(name, text);
}

// Small text files, and whether there are any mods.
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

bool addons_mods(void) {
    static char buf[4096];
    int got, fd = sceKernelOpen(ORB_MODS, 0x20000, 0);  // read a directory
    bool any = false;
    while (fd >= 0 && !any && (got = sceKernelGetdents(fd, buf, sizeof(buf))) > 0)
        for (int at = 0; at + 8 < got && !any;) {
            const int reclen = *(uint16_t *)(buf + at + 4), len = *(uint8_t *)(buf + at + 7);
            any = len > 4 && buf[at + 8] != '.' && !memcmp(buf + at + 8 + len - 4, ".prx", 4);
            at += reclen ? reclen : got;
        }
    if (fd >= 0) sceKernelClose(fd);
    return any;
}

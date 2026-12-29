// The PS4's files, in an empty folder on this computer, and who plays.
#pragma once
static char folder[256];
static const char *at(const char *path) { return strncmp(path, "/data/orbeats/", 14) ? path : path + 14; }  // In the empty folder.
static int player, answer;  // What the user service says.
static int initial_user(int *out) { return *out = player, answer; }
static int service;  // Its module, or -1.
int sceKernelDlsym(OrbisKernelModule module, const char *name, void **out) {
    if (module != service || strcmp(name, "sceUserServiceGetInitialUser")) return -1;
    return *out = (void *)initial_user, 0;
}
int sceKernelUnlink(const char *path) { return unlink(at(path)); }
int sceKernelOpen(const char *path, int flags, int mode) {
    if (flags & 0x20000) snprintf(folder, sizeof(folder), "%s", at(path));
    return open(at(path), flags & 1 ? O_WRONLY | O_CREAT | O_TRUNC : O_RDONLY, mode);
}
int64_t sceKernelRead(int fd, void *out, size_t n) { return read(fd, out, n); }
int64_t sceKernelWrite(int fd, const void *data, size_t n) { return write(fd, data, n); }
int sceKernelClose(int fd) { return close(fd); }
uint64_t sceKernelGetProcessTime(void) { static uint64_t t; return t += 7; }
int sceKernelFchmod(int fd, int mode) { return fchmod(fd, (mode_t)mode); }
int sceKernelChmod(const char *path, int mode) { return chmod(at(path), (mode_t)mode); }
int sceKernelMkdir(const char *path, int mode) { return mkdir(at(path), (mode_t)mode); }
int sceKernelGetdents(int fd, char *out, int size) {  // In two calls' worth.
    static DIR *d;
    (void)fd;
    if (!d) d = opendir(folder);
    int at = 0;
    struct dirent *e = NULL;
    for (int i = 0; i < 3 && (e = readdir(d)); i++) {
        int len = (int)strlen(e->d_name), room = (8 + len + 1 + 3) & ~3;
        assert(at + room <= size);
        memset(out + at, 0xEE, (size_t)room);
        out[at + 4] = (char)room, out[at + 5] = (char)(room >> 8), out[at + 7] = (char)len;
        memcpy(out + at + 8, e->d_name, (size_t)len + 1);
        at += room;
    }
    if (!at) { closedir(d); d = NULL; }
    return at;
}

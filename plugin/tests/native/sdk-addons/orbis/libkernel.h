// For the test of addons/: what they use of the system, in C and C++. addons_game.cpp has the functions.
#pragma once
#include <pthread.h>
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef int32_t OrbisKernelModule;
typedef struct { void *address; uint32_t size; int32_t prot; } OrbisKernelModuleSegmentInfo;
typedef struct { size_t size; char name[256]; OrbisKernelModuleSegmentInfo segmentInfo[4]; uint32_t segmentCount; uint8_t fingerprint[20]; } OrbisKernelModuleInfo;
int sceKernelOpen(const char *path, int flags, int mode);
int64_t sceKernelRead(int fd, void *out, size_t n);
int64_t sceKernelWrite(int fd, const void *data, size_t n);
int64_t sceKernelLseek(int fd, int64_t to, int from);
int sceKernelClose(int fd);
int sceKernelGetdents(int fd, char *out, int size);
int sceKernelMkdir(const char *path, int mode);
int sceKernelChmod(const char *path, int mode);
int sceKernelFchmod(int fd, int mode);
int sceKernelRename(const char *from, const char *to);
int sceKernelUnlink(const char *path);
int sceKernelMmap(void *at, size_t n, int protection, int flags, int fd, int64_t offset, void **out);
int sceKernelMunmap(void *at, size_t n);
int sceKernelMprotect(const void *at, size_t n, int protection);
int sceKernelGetModuleList(OrbisKernelModule *out, size_t room, size_t *count);
int sceKernelGetModuleInfo(OrbisKernelModule module, OrbisKernelModuleInfo *out);
int sceKernelDlsym(OrbisKernelModule module, const char *name, void **out);
uint64_t sceKernelGetProcessTime(void);
typedef pthread_t OrbisPthread;
typedef void *OrbisPthreadMutex;
int scePthreadMutexInit(OrbisPthreadMutex *mutex, const void *attributes, const char *name);
int scePthreadMutexLock(OrbisPthreadMutex *mutex);
int scePthreadMutexUnlock(OrbisPthreadMutex *mutex);
int scePthreadCreate(OrbisPthread *thread, const void *attributes, void *(*run)(void *), void *argument, const char *name);
OrbisPthread scePthreadSelf(void);
int32_t sceKernelIsStack(void *at, void **from, void **to);
int scePthreadDetach(OrbisPthread thread);
int scePthreadJoin(OrbisPthread thread, void **result);
int sceKernelUsleep(uint32_t microseconds);
#ifdef __cplusplus
}
#endif

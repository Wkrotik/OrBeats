// For the C test of mods/. The C++ tests have a folder of their own.
#pragma once
#include <pthread.h>
#include <stddef.h>
#include <stdint.h>
#define VM_PROT_ALL 7
typedef pthread_mutex_t OrbisPthreadMutex;
static uint64_t sceKernelGetProcessTime(void) { static uint64_t t; return t += 16667; }
static int sceKernelOpen(const char *p, int f, int m);
static int sceKernelRename(const char *from, const char *to);
static int64_t sceKernelWrite(int f, const void *p, size_t n);
static int sceKernelMmap(void *a, size_t n, int p, int f, int d, int64_t o, void **out);
static int sceKernelMunmap(void *p, size_t n);
static int sceKernelMprotect(const void *p, size_t n, int m) { (void)p, (void)n, (void)m; return 0; }
static void *scePthreadSelf(void) { return (void *)8; }
#define scePthreadMutexInit(m, a, n) pthread_mutex_init(m, a)
#define scePthreadMutexLock pthread_mutex_lock
#define scePthreadMutexUnlock pthread_mutex_unlock
static size_t sceKernelGetDirectMemorySize(void) { return 0; }
static int sceKernelAvailableDirectMemorySize(int64_t a, int64_t b, size_t c, int64_t *d, size_t *e) { (void)a, (void)b, (void)c, (void)d, (void)e; return 0; }
static int sceKernelAvailableFlexibleMemorySize(size_t *a) { (void)a; return 0; }
static int sceKernelIsNeoMode(void) { return 0; }

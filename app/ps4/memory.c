/* malloc for the PS4: Doug Lea's allocator over one large block of the console's main memory.
   The toolkit's own malloc draws from a much smaller pool and cannot be used from several threads. */
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <errno.h>

#include <orbis/libkernel.h>

static void die(const char* what) {
    sceKernelDebugOutText(0, what);
    __builtin_trap();
}

#define ONLY_MSPACES 1
#define USE_LOCKS 0
#define HAVE_MMAP 0
#define HAVE_MREMAP 0
#define HAVE_MORECORE 0
#define NO_MALLINFO 1
#define NO_MALLOC_STATS 1
#define LACKS_TIME_H 1
#define LACKS_UNISTD_H 1
#define LACKS_FCNTL_H 1
#define LACKS_SYS_PARAM_H 1
#define LACKS_SYS_MMAN_H 1
#define LACKS_SCHED_H 1
#define malloc_getpagesize ((size_t)16384)
#define MALLOC_FAILURE_ACTION errno = ENOMEM;
#define ABORT die("[OrBeats] damaged memory block\n")
#include "dlmalloc.c"

static mspace heap;
static OrbisPthreadMutex guard;

/* The first call comes from a static constructor, before any other thread exists. */
static void enter(void) {
    if (!heap) {
        const size_t MB = 1024 * 1024;
        size_t size = 1536 * MB;
        void* base = NULL;
        for (; size >= 256 * MB; size -= 256 * MB) {
            off_t at = 0;
            if (sceKernelAllocateDirectMemory(0, sceKernelGetDirectMemorySize(), size, 2 * MB, 0, &at) >= 0) {  /* Type 0: normal cached memory. */
                if (sceKernelMapDirectMemory(&base, size, 3, 0, at, 2 * MB) >= 0 && base) break;
                base = NULL;
            }
        }
        if (!base) die("[OrBeats] no memory\n");
        heap = create_mspace_with_base(base, size, 0);
        if (scePthreadMutexInit(&guard, NULL, "orbeats-heap") < 0) die("[OrBeats] no heap lock\n");
    }
    scePthreadMutexLock(&guard);
}
static void leave(void) { scePthreadMutexUnlock(&guard); }

void* malloc(size_t n) { enter(); void* p = mspace_malloc(heap, n); leave(); return p; }
void free(void* p) { if (!p) return; enter(); mspace_free(heap, p); leave(); }
void* calloc(size_t n, size_t size) { enter(); void* p = mspace_calloc(heap, n, size); leave(); return p; }
void* realloc(void* p, size_t n) { enter(); void* q = mspace_realloc(heap, p, n); leave(); return q; }
void* memalign(size_t align, size_t n) { enter(); void* p = mspace_memalign(heap, align, n); leave(); return p; }
void* aligned_alloc(size_t align, size_t n) { return memalign(align, n); }
int posix_memalign(void** out, size_t align, size_t n) {
    if (align < sizeof(void*) || (align & (align - 1))) return EINVAL;
    void* p = memalign(align, n);
    if (!p) return ENOMEM;
    *out = p;
    return 0;
}
size_t malloc_usable_size(void* p) { return mspace_usable_size(p); }

#pragma once
#include <stdint.h>
enum { F_ERROR = 1, F_MODRM = 2, F_RELATIVE = 4 };
typedef struct { uint32_t flags; uint8_t modrm_mod, modrm_rm; } hde64s;
static unsigned hde64_disasm(const void *p, hde64s *h) { (void)p, (void)h; return 0; }

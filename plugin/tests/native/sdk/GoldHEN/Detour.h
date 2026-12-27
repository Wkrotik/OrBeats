#pragma once
#include <stdint.h>
struct Detour { void* StubPtr; };
enum DetourMode { DetourMode_x64 };
inline void Detour_Construct(Detour* d,DetourMode){d->StubPtr=nullptr;}
#ifdef ORBEATS_TEST_DETOUR_IMPL
void* Detour_DetourFunction(Detour*,uint64_t,void*);
#else
inline void* Detour_DetourFunction(Detour* d,uint64_t,void*){return d;}  // Hooked.
#endif
inline void Detour_RestoreFunction(Detour*){}
#define Detour_Stub(d,type,...) (((type)((d)->StubPtr))(__VA_ARGS__))

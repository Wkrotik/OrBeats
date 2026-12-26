#pragma once
#include "Detour.h"
#define HOOK_CONTINUE(name,type,...) Detour_Stub(&Detour_##name,type,__VA_ARGS__)

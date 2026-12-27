// Light id tables of the Chroma mod (Aeroluna/Heck, Chroma/LightIDTables, MIT licence), turned into C data.
// One row: environment name, light group id (LightSwitchEventEffect._lightsID), and for light id n (counted from 1)
// the index of the light in LightWithIdManager._lights[group]; -1: the table has no such id.
// GENERATED from the JSON files; do not edit by hand.
struct lid_row { const char *env; uint8_t group; uint8_t n; const int16_t *map; };
static const int16_t lid_BTSEnvironment_1[] = { 5, 1, 4 };
static const int16_t lid_BTSEnvironment_2[] = { 15, 8, 0, 13, 17, 6, 3, 9, 18, 5, 2, 10, 16, 4, 1, 11, 25, 23, 24, 22 };
static const int16_t lid_BTSEnvironment_3[] = { 8, 13, 11, 18, 4, 26, 19, 1, 22, 15, 6, 28, 17, 3, 25, 16, 7, 29, 21, 2, 24, 14, 5, 27, 20, 0, 23 };
static const int16_t lid_BTSEnvironment_4[] = { 0, 21, 11, 20, 5, 22, 17, 8, 25, 13, 2, 28, 19, 6, 23, 14, 1, 27, 18, 7, 24, 12, 3, 29, 16, 9, 26 };
static const int16_t lid_BTSEnvironment_5[] = { 8, 9, 11, 10, 13 };
static const int16_t lid_BigMirrorEnvironment_1[] = { 7, 9, 6, 3, 2, 0, 5, 1, 8, 4 };
static const int16_t lid_BigMirrorEnvironment_2[] = { 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32, 33, 34, 35, 36, 37, 38, 39, 40, 41, 42, 43, 44, 45, 46, 47, 48, 49, 50, 51, 52, 53, 54, 55, 56, 57, 58, 59, 60, 61, 62, 63, 64, 65 };
static const int16_t lid_BigMirrorEnvironment_3[] = { 7, 5, 4, 6, 9, 3, 0, 10 };
static const int16_t lid_BigMirrorEnvironment_4[] = { 6, 5, 4, 7, 9, 11, 0, 2 };
static const int16_t lid_BigMirrorEnvironment_5[] = { 20, 18, 11, 15, 14, 16, 12, 17, 19, 13, 4, 2, 6, 8, 9, 10 };
static const int16_t lid_BillieEnvironment_1[] = { 9, 5, 10, 16 };
static const int16_t lid_BillieEnvironment_2[] = { 9, 5, 10, 16 };
static const int16_t lid_BillieEnvironment_3[] = { 9, 5, 10, 16 };
static const int16_t lid_BillieEnvironment_4[] = { 9, 5, 10, 16 };
static const int16_t lid_BillieEnvironment_5[] = { 4, 13, 19, 8, 12 };
static const int16_t lid_BillieEnvironment_6[] = { 1, 11, 9, 4, 3, 7, 5, 8, 10, 6, 2 };
static const int16_t lid_BillieEnvironment_7[] = { 3, 5, 8, 0, 2, 6, 10, 7, 4, 9, 1 };
static const int16_t lid_BillieEnvironment_8[] = { 0, 8, 5, 2, 3, 9, 6, 4, 7 };
static const int16_t lid_BillieEnvironment_9[] = { 12, 4, 8, 7, 6, 5, 2, 9, 3 };
static const int16_t lid_CrabRaveEnvironment_1[] = { 4, 6, 12, 10, 13, 9, 11, 5 };
static const int16_t lid_CrabRaveEnvironment_2[] = { 4, 12, 9, 11, 7, 5, 10 };
static const int16_t lid_CrabRaveEnvironment_3[] = { 4, 2, 3, 5, 6 };
static const int16_t lid_CrabRaveEnvironment_4[] = { 6, 5, 3, 2, 4 };
static const int16_t lid_CrabRaveEnvironment_5[] = { 17, 19, 11, 10, 1, 12, 8, 0, 14, 20, 21, 18, 6, 4 };
static const int16_t lid_DefaultEnvironment_1[] = { 9, 10, 13, 11, 14, 12, 7, 6, 8, 15 };
static const int16_t lid_DefaultEnvironment_2[] = { 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32, 33, 34, 35, 36, 37, 38, 39, 40, 41, 42, 43, 44, 45, 46, 47, 48, 49, 50, 51, 52, 53, 54, 55, 56, 57, 58, 59, 60, 61, 62, 63, 64, 65 };
static const int16_t lid_DefaultEnvironment_3[] = { 6, 8, 7, 14, 5, 11, 0, 15, 12, 1, 16 };
static const int16_t lid_DefaultEnvironment_4[] = { 6, 7, 8, 14, 5, 16, 2, 9, 15, 3, 10 };
static const int16_t lid_DefaultEnvironment_5[] = { 6, 5, 11, 13, 9, 12, 8, 0, 7, 10, 16, 15, 19, 21 };
static const int16_t lid_DragonsEnvironment_1[] = { 4, 7 };
static const int16_t lid_DragonsEnvironment_2[] = { 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32, 33, 34, 35, 36, 37, 38, 39, 40, 41, 42, 43, 44, 45, 46, 47, 48, 49, 50, 51, 52, 53, 54, 55, 56, 57, 58, 59, 60, 61, 62, 63, 64, 65, 66, 67, 7, 4 };
static const int16_t lid_DragonsEnvironment_3[] = { 5, 2, 3, 6, 4 };
static const int16_t lid_DragonsEnvironment_4[] = { 4, 2, 3, 6, 5 };
static const int16_t lid_DragonsEnvironment_5[] = { 8, 11, 4, 2 };
static const int16_t lid_FitBeatEnvironment_1[] = { 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32, 33, 34, 35 };
static const int16_t lid_FitBeatEnvironment_2[] = { 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32, 33, 34, 35 };
static const int16_t lid_FitBeatEnvironment_3[] = { 6, 2, 3, 5, 4, 1, 7, 9 };
static const int16_t lid_FitBeatEnvironment_4[] = { 7, 1, 3, 5, 4, 2, 6, 9 };
static const int16_t lid_FitBeatEnvironment_5[] = { 4, 2 };
static const int16_t lid_GlassDesertEnvironment_1[] = { 8, 5, 3, 7, 4, 6 };
static const int16_t lid_GlassDesertEnvironment_2[] = { 7, 3, 10, 4, 9, 8, 5, 6 };
static const int16_t lid_GlassDesertEnvironment_3[] = { 1, 9, 3, 11, 6, 10, 4, 5, 7, 8 };
static const int16_t lid_GlassDesertEnvironment_4[] = { 1, 11, 5, 9, 6, 10, 3, 4, 7, 8 };
static const int16_t lid_GreenDayEnvironment_1[] = { 9, 7, 11, 14, 18, 16, 17, 10, 13, 3, 5, 8, 15, 6, 12, 4 };
static const int16_t lid_GreenDayEnvironment_2[] = { 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32, 33, 34, 35, 36, 37, 38, 39, 40, 41, 42, 43, 44, 45, 46, 47, 48, 49, 50, 51, 52, 53, 54, 55, 56, 57, 58, 59, 60, 61, 62, 63, 64, 65 };
static const int16_t lid_GreenDayEnvironment_3[] = { 7, 10, 6, 4, 8, 3 };
static const int16_t lid_GreenDayEnvironment_4[] = { 3, 8, 4, 6, 10, 7 };
static const int16_t lid_GreenDayEnvironment_5[] = { 4, 3, 5 };
static const int16_t lid_GreenDayGrenadeEnvironment_1[] = { 10, 11, 6, 20, 16, 18, 17, 8, 21, 15, 13, 9, 19, 12, 7, 14 };
static const int16_t lid_GreenDayGrenadeEnvironment_2[] = { 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32, 33, 34, 35, 36, 37, 38, 39, 40, 41, 42, 43, 44, 45, 46, 47, 48, 49, 50, 51, 52, 53, 54, 55, 56, 57, 58, 59, 60, 61, 62, 63, 64, 65 };
static const int16_t lid_GreenDayGrenadeEnvironment_3[] = { 5, 3, 4, 7, 1, 6 };
static const int16_t lid_GreenDayGrenadeEnvironment_4[] = { 6, 1, 7, 4, 3, 5 };
static const int16_t lid_GreenDayGrenadeEnvironment_5[] = { -1, 11, 12, 5, 7 };
static const int16_t lid_HalloweenEnvironment_1[] = { 8, 7, 6, 3 };
static const int16_t lid_HalloweenEnvironment_2[] = { 5, 6, 7 };
static const int16_t lid_HalloweenEnvironment_3[] = { 1, 19, 18, 15, 10, 6, 8, 4, 7, 14, 16, 5, 17, 3, 13, 12, 11, 9 };
static const int16_t lid_HalloweenEnvironment_4[] = { 1, 15, 16, 19, 12, 5, 9, 3, 7, 13, 17, 6, 18, 4, 14, 10, 11, 8 };
static const int16_t lid_HalloweenEnvironment_5[] = { 3, 2, 6 };
static const int16_t lid_InterscopeEnvironment_1[] = { 1, 0, 7 };
static const int16_t lid_InterscopeEnvironment_2[] = { 7, 6, 5 };
static const int16_t lid_InterscopeEnvironment_3[] = { 1, 7, 0 };
static const int16_t lid_InterscopeEnvironment_4[] = { 1, 7, 0 };
static const int16_t lid_InterscopeEnvironment_5[] = { 4, 10, 3 };
static const int16_t lid_InterscopeEnvironment_6[] = { 0, 1, 2, 3, 4, 5, 6 };
static const int16_t lid_InterscopeEnvironment_7[] = { 0, 1, 2, 3, 4, 5, 6 };
static const int16_t lid_KDAEnvironment_1[] = { 5, 4, 8, 11, 10, 9 };
static const int16_t lid_KDAEnvironment_2[] = { 4, 10, 5, 9, 7 };
static const int16_t lid_KDAEnvironment_3[] = { 8, 3, 2, 1, 0, 4, 5 };
static const int16_t lid_KDAEnvironment_4[] = { 9, 3, 2, 1, 0, 5, 4, 13, 7 };
static const int16_t lid_KDAEnvironment_5[] = { 53, 83, 4, 2, 15, 36, 80, 38, 55, 31, 41, 20, 72, 88, 48, 27, 85, 77, 23, 62, 37, 60, 24, 33, 70, 73, 18, 13, 81, 12, 8, 28, 74, 69, 65, 43, 35, 29, 19, 64, 63, 84, 52, 44, 54, 14, 47, 32, 10, 78, 30, 82, 22, 34, 16, 61, 21, 45, 58, 51, 49, 57, 56, 79, 50, 66, 59, 87, 75, 71, 17, 11, 40, 89, 26, 86, 67, 46, 76, 68 };
static const int16_t lid_KaleidoscopeEnvironment_1[] = { 6, 8, 10, 12, 14, 16, 18, 20, 22, 24, 26, 28, 30, 32, 34, 36, 38, 40, 42, 44, 46, 48, 50, 52, 54, 56, 58, 60, 62, 64, 66, 68, 70, 72, 74, 76, 78, 80, 82, 84 };
static const int16_t lid_KaleidoscopeEnvironment_2[] = { 6, 9, 12, 15, 18, 21, 24, 27, 30, 33, 36, 39, 42, 45, 48, 51, 54, 57, 60, 63, 66, 69, 72, 75, 78, 81, 84, 87, 90, 93, 96, 99, 102, 105, 108, 111, 114, 117, 120, 123 };
static const int16_t lid_KaleidoscopeEnvironment_3[] = { 6, 9, 12, 15, 18, 21, 24, 27, 30, 33, 36, 39, 42, 45, 48, 51, 54, 57, 60, 63 };
static const int16_t lid_KaleidoscopeEnvironment_4[] = { 6, 9, 12, 15, 18, 21, 24, 27, 30, 33, 36, 39, 42, 45, 48, 51, 54, 57, 60, 63 };
static const int16_t lid_KaleidoscopeEnvironment_5[] = { 8, 11, 14, 17, 20, 23, 26, 29, 32, 35, 38, 41, 44, 47, 50, 53, 56, 59, 62, 65, 68, 71, 74, 77, 80, 83, 86, 89, 92, 95, 98, 101, 104, 107, 110, 113, 116, 119, 122, 125, 128, 130, 132, 134, 136, 138, 140, 142, 144, 146, 148, 150, 152, 154, 156, 158, 160, 162, 164, 166, 168, 170, 172, 174, 176, 178, 180, 182, 184, 186, 188, 190, 192, 194, 196, 198, 200, 202, 204, 206 };
static const int16_t lid_LinkinParkEnvironment_1[] = { 1, 3 };
static const int16_t lid_LinkinParkEnvironment_2[] = { 6, 6, 8, 8, 2, 2, 1, 1, 3, 3, 7, 7, 5, 5, 4, 4 };
static const int16_t lid_LinkinParkEnvironment_3[] = { 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 20, 19 };
static const int16_t lid_LinkinParkEnvironment_4[] = { 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 20, 19 };
static const int16_t lid_LinkinParkEnvironment_5[] = { 4 };
static const int16_t lid_MonstercatEnvironment_1[] = { 5, 9, 11, 13, 10, 8, 12, 7 };
static const int16_t lid_MonstercatEnvironment_2[] = { 8, 4, 5, 10, 12, 9, 11 };
static const int16_t lid_MonstercatEnvironment_3[] = { 2, 3, 4, 5, 6 };
static const int16_t lid_MonstercatEnvironment_4[] = { 6, 4, 5, 2, 3 };
static const int16_t lid_MonstercatEnvironment_5[] = { -1, 14, 11, 10, 1, 12, 8, 0, 20, 18, 19, 21, 6, 4, 17 };
static const int16_t lid_NiceEnvironment_1[] = { 6, 5, 8, 7, 2, 4, 3, 9 };
static const int16_t lid_NiceEnvironment_2[] = { 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32, 33, 34, 35, 36, 37, 38, 39, 40, 41, 42, 43, 44 };
static const int16_t lid_NiceEnvironment_3[] = { 1, 2, 3, 4, 15, 10, 5, 9, 7, 0, 11 };
static const int16_t lid_NiceEnvironment_4[] = { 2, 3, 4, 5, 13, 0, 8, 10, 12, 1, 7 };
static const int16_t lid_NiceEnvironment_5[] = { 11, 12, 9, 10, 6, 8, 0, 7, 18, 17, 5, 3, 13, 15 };
static const int16_t lid_OriginsEnvironment_1[] = { 1, 3, 2, 4 };
static const int16_t lid_OriginsEnvironment_2[] = { 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32, 33, 34, 35, 36, 37, 38, 39, 40, 41, 42, 43, 44, 45, 46, 47, 48, 49, 50, 51, 52, 53, 54, 55, 56, 57, 58, 59, 60, 61, 62, 63, 64, 65 };
static const int16_t lid_OriginsEnvironment_3[] = { 3, 7, 6, 8, 5, 0 };
static const int16_t lid_OriginsEnvironment_4[] = { 4, 9, 7, 8, 6, 0 };
static const int16_t lid_OriginsEnvironment_5[] = { 4, 2 };
static const int16_t lid_PanicEnvironment_1[] = { 6, 7 };
static const int16_t lid_PanicEnvironment_2[] = { 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32, 33, 34, 35, 36, 37, 38, 39, 40, 41, 42, 43, 44, 45, 46, 47, 48, 49, 50, 51, 52, 53, 54, 55, 56, 57, 58, 59, 60, 61, 62, 63, 64, 65, 66, 67, 6, 7 };
static const int16_t lid_PanicEnvironment_3[] = { 2, 3, 5, 4, 6, 7, 8 };
static const int16_t lid_PanicEnvironment_4[] = { 3, 2, 5, 4, 6, 7, 8 };
static const int16_t lid_PanicEnvironment_5[] = { 15, 11, 1, 2, 13, 16, 6, 8 };
static const int16_t lid_RocketEnvironment_1[] = { 8, 17, 9, 6, 18, 16, 15, 13, 10, 7, 14, 12, 11 };
static const int16_t lid_RocketEnvironment_2[] = { 5, 8, 9, 4 };
static const int16_t lid_RocketEnvironment_3[] = { 6, 2, 4, 3, 8, 7, 5 };
static const int16_t lid_RocketEnvironment_4[] = { 6, 3, 4, 2, 8, 7, 5 };
static const int16_t lid_RocketEnvironment_5[] = { 10, 14, 17, 4, 2, 6, 8 };
static const int16_t lid_SkrillexEnvironment_1[] = { 6, 7, 0, 2, 1, 4, 5, 3 };
static const int16_t lid_SkrillexEnvironment_2[] = { 1, 6, 4, 0, 5, 3, 18, 16, 17, 15, 13, 14, 8, 7, 9, 11, 10, 12, 30, 28, 29, 27, 25, 26, 20, 19, 21, 23, 22, 24, 42, 40, 41, 39, 37, 38, 32, 31, 33, 35, 34, 36, 54, 52, 53, 51, 49, 50, 44, 43, 45, 47, 46, 48, 66, 64, 65, 63, 61, 62, 56, 55, 57, 59, 58, 60 };
static const int16_t lid_SkrillexEnvironment_3[] = { -1, 22, 10, 20, 12, 5, 19, 2, 21, 15, 9, 1, 18, 7, 8, 17, 0, 13, 14, 11, 4, 16, 3 };
static const int16_t lid_SkrillexEnvironment_4[] = { 22, 23, 9, 14, 10, 4, 16, 5, 21, 15, 20, 0, 17, 1, 8, 18, 7, 12, 13, 11, 3, 19, 2 };
static const int16_t lid_SkrillexEnvironment_5[] = { 6, 8, 1, 5, 7, 3, 20, 18, 19, 17, 15, 16, 10, 9, 11, 13, 12, 14, 32, 30, 31, 29, 27, 28, 22, 21, 23, 25, 24, 26, 44, 42, 43, 41, 39, 40, 34, 33, 35, 37, 36, 38, 56, 54, 55, 53, 51, 52, 46, 45, 47, 49, 48, 50, 68, 66, 67, 65, 63, 64, 58, 57, 59, 61, 60, 62 };
static const int16_t lid_SkrillexEnvironment_6[] = { 23, 1, 2, 0, 14, 13, 22, 16, 11, 3, 18, 6, 7, 5, 12, 20, 8, 9, 4, 19, 21, 10, 17, 15 };
static const int16_t lid_SkrillexEnvironment_7[] = { 1, 22, 0, 23, 16, 21, 12, 18, 19, 8, 14, 7, 3, 6, 20, 10, 4, 5, 9, 11, 13, 2, 15, 17 };
static const int16_t lid_TimbalandEnvironment_1[] = { 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25 };
static const int16_t lid_TimbalandEnvironment_2[] = { 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25 };
static const int16_t lid_TimbalandEnvironment_3[] = { 6, 7, 8, 9, 10, 11, 12, 13, 14, 15 };
static const int16_t lid_TimbalandEnvironment_4[] = { 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 4, 5, 9, 8 };
static const int16_t lid_TimbalandEnvironment_5[] = { 15, 9, 11, 10, 8, 14, 4, 6 };
static const int16_t lid_TriangleEnvironment_1[] = { 3, 8, 5, 2, 7, 4, 1, 6, 0, 12 };
static const int16_t lid_TriangleEnvironment_2[] = { 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32, 33, 34, 35, 36, 37, 38, 39, 40, 41, 42, 43, 44, 45, 46, 47, 48, 49, 50, 51, 52, 53, 54, 55, 56, 57, 58, 59, 60, 61, 62, 63, 64, 65 };
static const int16_t lid_TriangleEnvironment_3[] = { 10, 3, 2, 6, 7, 4, 5, 12, 9, 0, 13 };
static const int16_t lid_TriangleEnvironment_4[] = { 10, 4, 3, 7, 8, 5, 6, 12, 14, 0, 2 };
static const int16_t lid_TriangleEnvironment_5[] = { 6, 10, 13, 5, 9, 12, 7, 11, 8, 0, 14, 16 };
static const struct lid_row g_lid_rows[] = {
    { "BTSEnvironment", 1, 3, lid_BTSEnvironment_1 },
    { "BTSEnvironment", 2, 20, lid_BTSEnvironment_2 },
    { "BTSEnvironment", 3, 27, lid_BTSEnvironment_3 },
    { "BTSEnvironment", 4, 27, lid_BTSEnvironment_4 },
    { "BTSEnvironment", 5, 5, lid_BTSEnvironment_5 },
    { "BigMirrorEnvironment", 1, 10, lid_BigMirrorEnvironment_1 },
    { "BigMirrorEnvironment", 2, 60, lid_BigMirrorEnvironment_2 },
    { "BigMirrorEnvironment", 3, 8, lid_BigMirrorEnvironment_3 },
    { "BigMirrorEnvironment", 4, 8, lid_BigMirrorEnvironment_4 },
    { "BigMirrorEnvironment", 5, 16, lid_BigMirrorEnvironment_5 },
    { "BillieEnvironment", 1, 4, lid_BillieEnvironment_1 },
    { "BillieEnvironment", 2, 4, lid_BillieEnvironment_2 },
    { "BillieEnvironment", 3, 4, lid_BillieEnvironment_3 },
    { "BillieEnvironment", 4, 4, lid_BillieEnvironment_4 },
    { "BillieEnvironment", 5, 5, lid_BillieEnvironment_5 },
    { "BillieEnvironment", 6, 11, lid_BillieEnvironment_6 },
    { "BillieEnvironment", 7, 11, lid_BillieEnvironment_7 },
    { "BillieEnvironment", 8, 9, lid_BillieEnvironment_8 },
    { "BillieEnvironment", 9, 9, lid_BillieEnvironment_9 },
    { "CrabRaveEnvironment", 1, 8, lid_CrabRaveEnvironment_1 },
    { "CrabRaveEnvironment", 2, 7, lid_CrabRaveEnvironment_2 },
    { "CrabRaveEnvironment", 3, 5, lid_CrabRaveEnvironment_3 },
    { "CrabRaveEnvironment", 4, 5, lid_CrabRaveEnvironment_4 },
    { "CrabRaveEnvironment", 5, 14, lid_CrabRaveEnvironment_5 },
    { "DefaultEnvironment", 1, 10, lid_DefaultEnvironment_1 },
    { "DefaultEnvironment", 2, 60, lid_DefaultEnvironment_2 },
    { "DefaultEnvironment", 3, 11, lid_DefaultEnvironment_3 },
    { "DefaultEnvironment", 4, 11, lid_DefaultEnvironment_4 },
    { "DefaultEnvironment", 5, 14, lid_DefaultEnvironment_5 },
    { "DragonsEnvironment", 1, 2, lid_DragonsEnvironment_1 },
    { "DragonsEnvironment", 2, 62, lid_DragonsEnvironment_2 },
    { "DragonsEnvironment", 3, 5, lid_DragonsEnvironment_3 },
    { "DragonsEnvironment", 4, 5, lid_DragonsEnvironment_4 },
    { "DragonsEnvironment", 5, 4, lid_DragonsEnvironment_5 },
    { "FitBeatEnvironment", 1, 30, lid_FitBeatEnvironment_1 },
    { "FitBeatEnvironment", 2, 30, lid_FitBeatEnvironment_2 },
    { "FitBeatEnvironment", 3, 8, lid_FitBeatEnvironment_3 },
    { "FitBeatEnvironment", 4, 8, lid_FitBeatEnvironment_4 },
    { "FitBeatEnvironment", 5, 2, lid_FitBeatEnvironment_5 },
    { "GlassDesertEnvironment", 1, 6, lid_GlassDesertEnvironment_1 },
    { "GlassDesertEnvironment", 2, 8, lid_GlassDesertEnvironment_2 },
    { "GlassDesertEnvironment", 3, 10, lid_GlassDesertEnvironment_3 },
    { "GlassDesertEnvironment", 4, 10, lid_GlassDesertEnvironment_4 },
    { "GreenDayEnvironment", 1, 16, lid_GreenDayEnvironment_1 },
    { "GreenDayEnvironment", 2, 60, lid_GreenDayEnvironment_2 },
    { "GreenDayEnvironment", 3, 6, lid_GreenDayEnvironment_3 },
    { "GreenDayEnvironment", 4, 6, lid_GreenDayEnvironment_4 },
    { "GreenDayEnvironment", 5, 3, lid_GreenDayEnvironment_5 },
    { "GreenDayGrenadeEnvironment", 1, 16, lid_GreenDayGrenadeEnvironment_1 },
    { "GreenDayGrenadeEnvironment", 2, 60, lid_GreenDayGrenadeEnvironment_2 },
    { "GreenDayGrenadeEnvironment", 3, 6, lid_GreenDayGrenadeEnvironment_3 },
    { "GreenDayGrenadeEnvironment", 4, 6, lid_GreenDayGrenadeEnvironment_4 },
    { "GreenDayGrenadeEnvironment", 5, 5, lid_GreenDayGrenadeEnvironment_5 },
    { "HalloweenEnvironment", 1, 4, lid_HalloweenEnvironment_1 },
    { "HalloweenEnvironment", 2, 3, lid_HalloweenEnvironment_2 },
    { "HalloweenEnvironment", 3, 18, lid_HalloweenEnvironment_3 },
    { "HalloweenEnvironment", 4, 18, lid_HalloweenEnvironment_4 },
    { "HalloweenEnvironment", 5, 3, lid_HalloweenEnvironment_5 },
    { "InterscopeEnvironment", 1, 3, lid_InterscopeEnvironment_1 },
    { "InterscopeEnvironment", 2, 3, lid_InterscopeEnvironment_2 },
    { "InterscopeEnvironment", 3, 3, lid_InterscopeEnvironment_3 },
    { "InterscopeEnvironment", 4, 3, lid_InterscopeEnvironment_4 },
    { "InterscopeEnvironment", 5, 3, lid_InterscopeEnvironment_5 },
    { "InterscopeEnvironment", 6, 7, lid_InterscopeEnvironment_6 },
    { "InterscopeEnvironment", 7, 7, lid_InterscopeEnvironment_7 },
    { "KDAEnvironment", 1, 6, lid_KDAEnvironment_1 },
    { "KDAEnvironment", 2, 5, lid_KDAEnvironment_2 },
    { "KDAEnvironment", 3, 7, lid_KDAEnvironment_3 },
    { "KDAEnvironment", 4, 9, lid_KDAEnvironment_4 },
    { "KDAEnvironment", 5, 80, lid_KDAEnvironment_5 },
    { "KaleidoscopeEnvironment", 1, 40, lid_KaleidoscopeEnvironment_1 },
    { "KaleidoscopeEnvironment", 2, 40, lid_KaleidoscopeEnvironment_2 },
    { "KaleidoscopeEnvironment", 3, 20, lid_KaleidoscopeEnvironment_3 },
    { "KaleidoscopeEnvironment", 4, 20, lid_KaleidoscopeEnvironment_4 },
    { "KaleidoscopeEnvironment", 5, 80, lid_KaleidoscopeEnvironment_5 },
    { "LinkinParkEnvironment", 1, 2, lid_LinkinParkEnvironment_1 },
    { "LinkinParkEnvironment", 2, 16, lid_LinkinParkEnvironment_2 },
    { "LinkinParkEnvironment", 3, 20, lid_LinkinParkEnvironment_3 },
    { "LinkinParkEnvironment", 4, 20, lid_LinkinParkEnvironment_4 },
    { "LinkinParkEnvironment", 5, 1, lid_LinkinParkEnvironment_5 },
    { "MonstercatEnvironment", 1, 8, lid_MonstercatEnvironment_1 },
    { "MonstercatEnvironment", 2, 7, lid_MonstercatEnvironment_2 },
    { "MonstercatEnvironment", 3, 5, lid_MonstercatEnvironment_3 },
    { "MonstercatEnvironment", 4, 5, lid_MonstercatEnvironment_4 },
    { "MonstercatEnvironment", 5, 15, lid_MonstercatEnvironment_5 },
    { "NiceEnvironment", 1, 8, lid_NiceEnvironment_1 },
    { "NiceEnvironment", 2, 40, lid_NiceEnvironment_2 },
    { "NiceEnvironment", 3, 11, lid_NiceEnvironment_3 },
    { "NiceEnvironment", 4, 11, lid_NiceEnvironment_4 },
    { "NiceEnvironment", 5, 14, lid_NiceEnvironment_5 },
    { "OriginsEnvironment", 1, 4, lid_OriginsEnvironment_1 },
    { "OriginsEnvironment", 2, 60, lid_OriginsEnvironment_2 },
    { "OriginsEnvironment", 3, 6, lid_OriginsEnvironment_3 },
    { "OriginsEnvironment", 4, 6, lid_OriginsEnvironment_4 },
    { "OriginsEnvironment", 5, 2, lid_OriginsEnvironment_5 },
    { "PanicEnvironment", 1, 2, lid_PanicEnvironment_1 },
    { "PanicEnvironment", 2, 62, lid_PanicEnvironment_2 },
    { "PanicEnvironment", 3, 7, lid_PanicEnvironment_3 },
    { "PanicEnvironment", 4, 7, lid_PanicEnvironment_4 },
    { "PanicEnvironment", 5, 8, lid_PanicEnvironment_5 },
    { "RocketEnvironment", 1, 13, lid_RocketEnvironment_1 },
    { "RocketEnvironment", 2, 4, lid_RocketEnvironment_2 },
    { "RocketEnvironment", 3, 7, lid_RocketEnvironment_3 },
    { "RocketEnvironment", 4, 7, lid_RocketEnvironment_4 },
    { "RocketEnvironment", 5, 7, lid_RocketEnvironment_5 },
    { "SkrillexEnvironment", 1, 8, lid_SkrillexEnvironment_1 },
    { "SkrillexEnvironment", 2, 66, lid_SkrillexEnvironment_2 },
    { "SkrillexEnvironment", 3, 23, lid_SkrillexEnvironment_3 },
    { "SkrillexEnvironment", 4, 23, lid_SkrillexEnvironment_4 },
    { "SkrillexEnvironment", 5, 66, lid_SkrillexEnvironment_5 },
    { "SkrillexEnvironment", 6, 24, lid_SkrillexEnvironment_6 },
    { "SkrillexEnvironment", 7, 24, lid_SkrillexEnvironment_7 },
    { "TimbalandEnvironment", 1, 20, lid_TimbalandEnvironment_1 },
    { "TimbalandEnvironment", 2, 20, lid_TimbalandEnvironment_2 },
    { "TimbalandEnvironment", 3, 10, lid_TimbalandEnvironment_3 },
    { "TimbalandEnvironment", 4, 14, lid_TimbalandEnvironment_4 },
    { "TimbalandEnvironment", 5, 8, lid_TimbalandEnvironment_5 },
    { "TriangleEnvironment", 1, 10, lid_TriangleEnvironment_1 },
    { "TriangleEnvironment", 2, 60, lid_TriangleEnvironment_2 },
    { "TriangleEnvironment", 3, 11, lid_TriangleEnvironment_3 },
    { "TriangleEnvironment", 4, 11, lid_TriangleEnvironment_4 },
    { "TriangleEnvironment", 5, 12, lid_TriangleEnvironment_5 },
};

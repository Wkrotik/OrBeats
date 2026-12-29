// Moves the first instructions of an x86-64 function so a jump fits in their place.
// GoldHEN's own Detour copies them unchanged, which breaks code that uses addresses relative to itself.
// Adapted from Custom4Saber (GPL-3.0): https://github.com/Mateusz-Dera/Custom4Saber
// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <stdint.h>
#include <string.h>
#include <GoldHEN/HDE64.h>

#define BS_JUMP 14        // bytes of `jmp [rip+0]` with its address
#define BS_MOVED_MAX 256  // 14 one-byte steps at most, and no instruction grows past 16 bytes

static inline void bs_write_jump(uint8_t *at, uint64_t to) {
    memcpy(at, "\xFF\x25\0\0\0\0", 6);
    memcpy(at + 6, &to, 8);
}

static inline int bs_is_jump(const uint8_t *at) { return !memcmp(at, "\xFF\x25\0\0\0\0", 6); }

// Length of an AVX instruction (the disassembler does not know them), or 0 if it cannot be moved.
static inline int bs_avx_length(const uint8_t *ip) {
    int prefix = ip[0] == 0xC5 ? 2 : 3, map = ip[0] == 0xC5 ? 1 : ip[1] & 0x1F;
    uint8_t op = ip[prefix], modrm = ip[prefix + 1];
    if (map == 1 && op == 0x77) return prefix + 1;  // vzeroupper
    int len = prefix + 2, mod = modrm >> 6, rm = modrm & 7;
    if (mod == 0 && rm == 5) return 0;
    if (mod != 3 && rm == 4) { if (mod == 0 && (ip[len] & 7) == 5) len += 4; len++; }
    if (mod == 1) len += 1; else if (mod == 2) len += 4;
    if (map == 3 || (map == 1 && ((op >= 0x70 && op <= 0x73) || op == 0xC2 || (op >= 0xC4 && op <= 0xC6)))) len++;
    return len;
}

// Length of an instruction that does nothing, which fills the room between two functions, or 0.
static inline int bs_padding(const uint8_t *ip) {
    int len = 0;
    while (len < 8 && (ip[len] == 0x66 || ip[len] == 0x2E)) len++;
    if (ip[len] == 0x90 || ip[len] == 0xCC) return len + 1;
    if (ip[len] != 0x0F || ip[len + 1] != 0x1F) return 0;
    const int mod = ip[len + 2] >> 6, rm = ip[len + 2] & 7;
    return mod == 3 ? 0 : len + 3 + (rm == 4) + (mod == 1 ? 1 : mod == 2 || rm == 5 ? 4 : 0);
}
// How many bytes the jump takes away: whole instructions, with what is between this function and the next one if it ends before. 0 when it does not fit.
static inline int bs_entry(const uint8_t *code, const char **why) {
    for (int at = 0, ended = 0; ; ) {
        const uint8_t *ip = code + at;
        if (at >= BS_JUMP) return at;
        hde64s hs;
        int len = ended ? bs_padding(ip) : ip[0] == 0xC5 || ip[0] == 0xC4 ? bs_avx_length(ip) : (int)hde64_disasm(ip, &hs);
        if (!len) { *why = ended ? "function too short" : ip[0] == 0xC5 || ip[0] == 0xC4 ? "AVX with a relative address" : "unknown instruction"; return 0; }
        ended |= ip[0] == 0xC3 || ip[0] == 0xC2 || ip[0] == 0xCC || ip[0] == 0xE9 || ip[0] == 0xEB;
        at += len;
    }
}

// Writes the moved start of the function `code` (which runs at `address`), then a jump to the rest of it.
// Returns the bytes written and sets *stolen to the bytes the new jump may overwrite. Returns 0 and sets *why
// when the code cannot be moved safely.
static inline int bs_relocate(const uint8_t *code, uint64_t address, uint8_t *out, int *stolen, const char **why) {
    const int end = bs_entry(code, why);
    int n = 0, at = 0;
    bool ended = false;
    while (at < end && !ended) {
        const uint8_t *ip = code + at;
        int32_t rel;
        if (ip[0] == 0xC5 || ip[0] == 0xC4) {
            int len = bs_avx_length(ip);
            memcpy(out + n, ip, len); n += len; at += len;
            continue;
        }
        hde64s hs;
        int len = hde64_disasm(ip, &hs);
        if (!len || hs.flags & F_ERROR) { *why = "unknown instruction"; return 0; }
        uint64_t next = address + at + len;
        if (hs.flags & F_MODRM && hs.modrm_mod == 0 && hs.modrm_rm == 5) {
            // A 64-bit load or LEA can use its destination as scratch. No stack,
            // flag or other register changes; refuse RSP and unsupported encodings.
            if (len == 7 && (ip[0] == 0x48 || ip[0] == 0x4c) && (ip[1] == 0x8b || ip[1] == 0x8d) && hs.modrm_reg != 4) {
                unsigned reg = hs.modrm_reg, high = ip[0] == 0x4c;
                memcpy(&rel, ip + 3, 4);
                uint64_t target = next + (int64_t)rel;
                if (target - address < (uint64_t)end) { *why = "address inside entry"; return 0; }
                out[n++] = 0x48 | high; out[n++] = 0xb8 | reg;
                memcpy(out + n, &target, 8); n += 8;
                if (ip[1] == 0x8b) {
                    out[n++] = high ? 0x4d : 0x48; out[n++] = 0x8b;
                    out[n++] = 0x40 | (reg << 3) | reg; out[n++] = 0;
                }
                at += len;
                continue;
            }
            if (len != 7 || ip[0] != 0x80 || ip[1] != 0x3D) { *why = "relative address"; return 0; }
            // cmp byte [rip+d], imm8  ->  push rax; movabs rax, address; cmp byte [rax], imm8; pop rax
            memcpy(&rel, ip + 2, 4);
            uint64_t target = next + (int64_t)rel;
            memcpy(out + n, "\x50\x48\xB8", 3); memcpy(out + n + 3, &target, 8);
            memcpy(out + n + 11, "\x80\x38", 2); out[n + 13] = ip[6]; out[n + 14] = 0x58;
            n += 15;
        } else if (len == 5 && ip[0] == 0xe8) {
            memcpy(&rel, ip + 1, 4);
            uint64_t target = next + (int64_t)rel;
            if (!rel || target - address < (uint64_t)end) { *why = "call inside entry"; return 0; }
            // Indirect call; on return skip the inline address.
            memcpy(out + n, "\xff\x15\x02\0\0\0\xeb\x08", 8);
            memcpy(out + n + 8, &target, 8); n += 16;
        } else if ((len == 6 && ip[0] == 0x0F && (ip[1] & 0xF0) == 0x80) || (len == 2 && (ip[0] & 0xf0) == 0x70)) {
            // Invert the condition over an absolute jump. Never branch back into patched bytes.
            if (len == 2) rel = (int8_t)ip[1]; else memcpy(&rel, ip + 2, 4);
            if (next + (int64_t)rel - address < (uint64_t)end) { *why = "branch inside entry"; return 0; }
            out[n] = 0x70 | ((ip[len == 2 ? 0 : 1] & 0x0F) ^ 1); out[n + 1] = BS_JUMP;
            bs_write_jump(out + n + 2, next + (int64_t)rel);
            n += 2 + BS_JUMP;
        } else if (ip[0] == 0xE9 || ip[0] == 0xEB) {  // The function ends by going on in another one.
            if (len == 2) rel = (int8_t)ip[1]; else memcpy(&rel, ip + 1, 4);
            if (next + (int64_t)rel - address < (uint64_t)end) { *why = "branch inside entry"; return 0; }
            bs_write_jump(out + n, next + (int64_t)rel);
            n += BS_JUMP, ended = true;
        } else if (hs.flags & F_RELATIVE) {
            *why = "relative branch"; return 0;
        } else {
            memcpy(out + n, ip, len); n += len;
            ended = ip[0] == 0xC3 || ip[0] == 0xC2 || ip[0] == 0xCC;
        }
        at += len;
    }
    if (!end) return 0;
    *stolen = end;
    if (ended) return n;
    bs_write_jump(out + n, address + end);
    return n + BS_JUMP;
}

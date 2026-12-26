# SPDX-License-Identifier: GPL-3.0-or-later
# From the author's homebrew starter and OrbisFox (OpenOrbis-derived packaging checks).
import struct

def verify_oelf(path):
    """Catch linker layouts the ELF-to-Orbis converter cannot safely map."""
    data = path.read_bytes()
    header = struct.unpack_from('<16sHHIQQQIHHHHHH', data)
    if header[0][:6] != b'\x7fELF\x02\x01' or header[1] != 0xfe10 or header[2] != 62:
        raise ValueError('Expected a converted little-endian x86-64 Orbis ELF')
    if header[9] != 56 or header[11] != 64:
        raise ValueError('Unexpected ELF table entry size')
    programs = [struct.unpack_from('<IIQQQQQQ', data, header[5] + i * header[9])
                for i in range(header[10])]
    mapped = [p for p in programs if p[0] in (1, 0x61000010)]  # LOAD / SCE_RELRO
    if not mapped or any(p[7] != 0x4000 or p[2] % 0x4000 or p[3] % 0x4000 for p in mapped):
        raise ValueError('Orbis load segments must have 16 KiB alignment')
    for p in mapped:
        if p[5] > p[6] or p[2] + p[5] > len(data):
            raise ValueError('Invalid Orbis segment size')
    ordered = sorted(mapped, key=lambda p: p[3])
    for left, right in zip(ordered, ordered[1:]):
        # The loader maps whole 16 KiB pages, not just the declared bytes.
        end = (left[3] + left[6] + 0x3fff) & ~0x3fff
        if end > right[3]:
            raise ValueError('Overlapping Orbis load segments (including RELRO)')
    if len([p for p in mapped if p[0] == 1 and p[1] & 2]) != 1:
        raise ValueError('Expected one writable Orbis load segment')
    for p in programs:
        if p[0] == 7:  # PT_TLS, whose alignment the converter sets to 32 bytes.
            if not p[7] or p[7] & (p[7] - 1) or p[3] % p[7] or p[5] > p[6]:
                raise ValueError('Invalid Orbis TLS alignment or size')
            if not any(q[3] <= p[3] and p[3] + p[6] <= q[3] + q[6] for q in mapped):
                raise ValueError('TLS outside mapped memory')
    if not any(p[1] & 1 and p[3] <= header[4] < p[3] + p[6] for p in mapped):
        raise ValueError('Entry point outside executable segments')
    checked = 0
    for i in range(header[12]):
        section = struct.unpack_from('<IIQQQQIIQQ', data, header[6] + i * header[11])
        _, kind, flags, address, offset, size, *_ = section
        # DYNAMIC is consumed via a special Orbis header after conversion.
        if not flags & 2 or not size or kind == 6:
            continue
        if kind == 8:  # NOBITS still needs valid memory coverage (BSS / TLS).
            if not any(p[3] <= address and address + size <= p[3] + p[6] for p in mapped):
                raise ValueError(f'Allocated NOBITS section {i} outside Orbis memory mapping')
            continue
        if not any(p[3] <= address and address + size <= p[3] + p[5]
                   and offset == p[2] + address - p[3] for p in mapped):
            raise ValueError(f'Allocated section {i} does not match its Orbis load mapping')
        checked += 1
    if not checked:
        raise ValueError('No mapped payload sections')
    return checked



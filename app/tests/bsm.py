"""Reads .bsm files (plugin/addons/bsm.h) and says how two of them differ."""
import array, struct, zlib


def read(path):
    data = path.read_bytes()
    kind, hide, textures, materials, meshes, trail = struct.unpack_from("<5If", data, 4)
    text = lambda at: data[at:at + 64].split(b"\0")[0].decode()
    out = {"kind": kind, "hide": hide, "trail": trail, "name": text(28), "author": text(92), "pictures": [], "materials": [], "meshes": []}
    at = 156
    for _ in range(textures):
        size, = struct.unpack_from("<I", data, at)
        out["pictures"].append(pixels(data[at + 4:at + 4 + size]))
        at += 4 + (size + 3) // 4 * 4
    for _ in range(materials):
        out["materials"].append(struct.unpack_from("<IiII5f", data, at))
        at += 36
    for _ in range(meshes):
        hand, material, points, corners = struct.unpack_from("<4I", data, at)
        at += 16
        mesh = {"hand": hand, "material": material}
        for name, code, count in (("position", "f", points * 3), ("uv", "f", points * 2), ("color", "B", points * 4), ("triangles", "i", corners), ("skin", "B", points * 8 if kind == 2 else 0)):
            size = count * array.array(code).itemsize
            mesh[name] = array.array(code, data[at:at + size])
            at += size
        out["meshes"].append(mesh)
    out["rest"] = array.array("f", data[at:])
    return out


def pixels(png):
    """Width, height and plain bytes of an 8-bit PNG, whatever its compression."""
    at, packed = 8, b""
    while at < len(png):
        size, = struct.unpack_from(">I", png, at)
        if png[at + 4:at + 8] == b"IHDR":
            width, height, depth, color = struct.unpack_from(">IIBB", png, at + 8)
        elif png[at + 4:at + 8] == b"IDAT":
            packed += png[at + 8:at + 8 + size]
        at += size + 12
    channels, lines, before = {0: 1, 2: 3, 4: 2, 6: 4}[color], bytearray(), bytearray(width * 4)
    raw = zlib.decompress(packed)
    assert depth == 8 and len(raw) == height * (width * channels + 1)
    for y in range(height):
        start = y * (width * channels + 1)
        kind, line = raw[start], bytearray(raw[start + 1:start + 1 + width * channels])
        for i in range(len(line)):
            left, up, corner = (line[i - channels], before[i], before[i - channels]) if i >= channels else (0, before[i], 0)
            nearest = min((left, up, corner), key=lambda x: abs(left + up - corner - x))
            line[i] = (line[i] + (0, left, up, (left + up) // 2, nearest)[kind]) & 255
        lines += line if channels == 4 else b"".join(line[i:i + 3] + b"\xff" for i in range(0, len(line), 3)) if channels == 3 else line
        before = line
    return width, height, bytes(lines)


def differences(a, b):
    near = lambda x, y, by: len(x) == len(y) and all(abs(p - q) <= by * (1 + abs(q)) or p != p and q != q for p, q in zip(x, y))
    out = [key for key in ("kind", "hide", "author") if a[key] != b[key]]
    out += ["trail"] * (not near([a["trail"]], [b["trail"]], 1e-6))
    out += ["materials"] * (len(a["materials"]) != len(b["materials"]) or not all(near(x, y, 1e-5) for x, y in zip(a["materials"], b["materials"])))
    out += ["pictures"] * (len(a["pictures"]) != len(b["pictures"]) or not all(x[:2] == y[:2] and near(x[2], y[2], 1) for x, y in zip(a["pictures"], b["pictures"])))
    if len(a["meshes"]) != len(b["meshes"]):
        return out + ["meshes"]
    for x, y in zip(a["meshes"], b["meshes"]):
        out += ["hand or material"] * ((x["hand"], x["material"]) != (y["hand"], y["material"]))
        out += [key for key, by in (("position", 1e-5), ("uv", 1e-5)) if not near(x[key], y[key], by)]
        out += ["color"] * (len(x["color"]) != len(y["color"]) or any(abs(p - q) > 1 for p, q in zip(x["color"], y["color"])))
        out += [key for key in ("triangles", "skin") if x[key] != y[key]]
    rest = near(a["rest"], b["rest"], 1e-4)
    if not rest and a["kind"] == 2 and len(a["rest"]) == len(b["rest"]) == 79:  # A turn and its negative are the same turn.
        rest = near(a["rest"][:58], b["rest"][:58], 1e-4) and all(
            near(a["rest"][i:i + 3], b["rest"][i:i + 3], 1e-4) and (near(a["rest"][i + 3:i + 7], b["rest"][i + 3:i + 7], 1e-4) or near([-v for v in a["rest"][i + 3:i + 7]], b["rest"][i + 3:i + 7], 1e-4))
            for i in range(58, 79, 7))
    return out + ["body or effects"] * (not rest)

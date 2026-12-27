#!/usr/bin/env python3
"""Turns PC Beat Saber models (.saber, .plat, .avatar), VRM characters (.vrm) and ReeSabers presets (.json, .reesaber) into .bsm files
for the OrBeats plugin (plugin/addons/README.md).

Usage: convert-model.py model.saber [more.plat ...] [-o folder]     (needs: pip install UnityPy; for .vrm only Pillow, for presets nothing)
Kept: shapes, colours, glow, one texture per material, tube lights, rings (standing still), trails, a preset's motion blur and sparks.
Dropped: PC shaders (the PS4 cannot run them), Unity's particles, animations, sounds, scripts.
"""
# SPDX-License-Identifier: GPL-3.0-only
import argparse, base64, colorsys, io, json, math, os, struct, sys, types, zipfile, zlib

for name in ('fmod_toolkit', 'astc_encoder'):    # UnityPy loads these before any texture, but PC textures need neither
    try: __import__(name)
    except ImportError: sys.modules[name] = types.ModuleType(name)

LIMIT = {0: 40000, 1: 90000, 2: 40000}    # vertices per file. shortcut: a guess until measured, raise it if the frame rate allows
TEXTURE = {0: 512, 1: 1024, 2: 512}    # largest texture side
MESH_MAX = 65535                # vertices per mesh: the game's meshes use 16-bit indices
HIDE = ['hideHighway', 'hideTowers', 'hideDefaultPlatform', 'hideEQVisualizer', 'hideSmallRings', 'hideBigRings',
        'hideBackColumns', 'hideBackLasers', 'hideDoubleColorLasers', 'hideRotatingLasers', 'hideTrackLights']
MAIN_TEX = ['_MainTex', '_Tex', '_DiffTex', '_MainTexture', '_MainImage', '_BaseTexture', '_ColorTex', '_AlphaTexture', '_AlphaTex']
MATTE, GLOW, ADD, BLEND = range(4)
# The bones of a character, as in body.h, and which of them Unity's human bones are, in the order of its avatar files.
(HIPS, SPINE, CHEST, NECK, HEAD, SHOULDER, ARM, FOREARM, HAND, R_SHOULDER, R_ARM, R_FOREARM, R_HAND, THIGH, CALF, FOOT, R_THIGH, R_CALF, R_FOOT) = range(19)
HUMAN = [HIPS, THIGH, R_THIGH, CALF, R_CALF, FOOT, R_FOOT, SPINE, CHEST, CHEST, NECK, HEAD, SHOULDER, R_SHOULDER, ARM, R_ARM, FOREARM, R_FOREARM, HAND, R_HAND]
VRM = {'hips': HIPS, 'spine': SPINE, 'chest': CHEST, 'neck': NECK, 'head': HEAD, **{side + name: bone + i * step for i, side in enumerate(('left', 'right'))
       for name, bone, step in (('Shoulder', SHOULDER, 4), ('UpperArm', ARM, 4), ('LowerArm', FOREARM, 4), ('Hand', HAND, 4), ('UpperLeg', THIGH, 3), ('LowerLeg', CALF, 3), ('Foot', FOOT, 3))}}
TIP, BLADE, SPARKS = range(3)    # kinds of effects, as in bsm.h
FX, ROWS, COLS, SPEED, LOOP = 12, 16, 8, 1, 2

# ---------------------------------------------------------------- 3x4 matrices, rows

WHITE = (1.0, 1.0, 1.0, 1.0)
IDENTITY = (1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0)

def mul(a, b):
    return tuple(sum(a[r * 4 + k] * b[k * 4 + c] for k in range(3)) + (a[r * 4 + 3] if c == 3 else 0) for r in range(3) for c in range(4))

def trs(p, q, s):
    x, y, z, w = q
    r = (1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w),
         2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w),
         2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y))
    return tuple(v for i in range(3) for v in (r[i * 3] * s[0], r[i * 3 + 1] * s[1], r[i * 3 + 2] * s[2], p[i]))

def point(m, v):
    return tuple(m[r] * v[0] + m[r + 1] * v[1] + m[r + 2] * v[2] + m[r + 3] for r in (0, 4, 8))

def cross(a, b):
    return (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])

def unit(v):
    n = math.sqrt(sum(c * c for c in v))
    return tuple(c / n for c in v) if n > 1e-12 else (0.0, 1.0, 0.0)

def shade(n):
    """The game does not light the models, so shapes that do not glow get light from above in their colours."""
    v = max(0.35, min(1.0, 0.70 + 0.25 * n[1] - 0.10 * n[2]))
    return v, v, v, 1.0

def normal_matrix(m):
    """Cofactors: right for uneven scale, and the determinant says whether the shape is mirrored."""
    a, b, c = m[0:3], m[4:7], m[8:11]
    rows = cross(b, c), cross(c, a), cross(a, b)
    return rows, sum(a[i] * rows[0][i] for i in range(3))

def place(m): return m[3], m[7], m[11]
def minus(a, b): return tuple(x - y for x, y in zip(a, b))
def plus(a, b, s=1.0): return tuple(x + y * s for x, y in zip(a, b))
def dot(a, b): return sum(x * y for x, y in zip(a, b))
def aside(a, b): return unit(minus(a, tuple(dot(a, b) * c for c in b)))    # what of `a` is at right angles to `b`

def turn(m):
    """Only the rotation of a matrix, as its three directions."""
    x = unit((m[0], m[4], m[8])); y = aside((m[1], m[5], m[9]), x); z = cross(x, y)
    return x, y, z

def quat(axes):
    x, y, z = axes
    pick = max((x[0] + y[1] + z[2], 3), (x[0] - y[1] - z[2], 0), (y[1] - x[0] - z[2], 1), (z[2] - x[0] - y[1], 2))
    n = 2 * math.sqrt(max(0.0, pick[0] + 1))
    return {3: ((y[2] - z[1]) / n, (z[0] - x[2]) / n, (x[1] - y[0]) / n, n / 4), 0: (n / 4, (y[0] + x[1]) / n, (z[0] + x[2]) / n, (y[2] - z[1]) / n),
            1: ((y[0] + x[1]) / n, n / 4, (z[1] + y[2]) / n, (z[0] - x[2]) / n), 2: ((z[0] + x[2]) / n, (z[1] + y[2]) / n, n / 4, (x[1] - y[0]) / n)}[pick[1]]

def around(p, axis, angle):
    """Turns around a line through `p`."""
    s = math.sin(angle / 2)
    m = trs((0, 0, 0), (axis[0] * s, axis[1] * s, axis[2] * s, math.cos(angle / 2)), (1, 1, 1))
    return mul(trs(p, (0, 0, 0, 1), (1, 1, 1)), mul(m, trs(tuple(-c for c in p), (0, 0, 0, 1), (1, 1, 1))))

# ---------------------------------------------------------------- Unity's built-in shapes, which are not in the file

def grid(f, nu, nv):
    v = [f(u / nu, w / nv) for w in range(nv + 1) for u in range(nu + 1)]
    t = [i for w in range(nv) for u in range(nu) for a in [w * (nu + 1) + u] for i in (a, a + nu + 1, a + 1, a + 1, a + nu + 1, a + nu + 2)]
    return [x[0] for x in v], [x[1] for x in v], [x[2] for x in v], t

def join(parts):
    P, N, U, T = [], [], [], []
    for p, n, u, t in parts:
        T += [i + len(P) for i in t]; P += p; N += n; U += u
    return P, N, U, T

def outward(shape):
    """Turns every triangle to face the way its normals do (Unity: clockwise is the front)."""
    P, N, U, T = shape
    for i in range(0, len(T), 3):
        a, b, c = T[i:i + 3]
        face = cross([P[b][k] - P[a][k] for k in range(3)], [P[c][k] - P[a][k] for k in range(3)])
        if sum(face[k] * (N[a][k] + N[b][k] + N[c][k]) for k in range(3)) < 0: T[i + 1], T[i + 2] = c, b
    return shape

def flat(n, a, b, size=0.5, off=0.5):
    return grid(lambda u, v: (tuple(n[k] * off + (a[k] * (2 * u - 1) + b[k] * (2 * v - 1)) * size for k in range(3)), n, (u, v)), 1, 1)

def ball(stretch):
    def f(u, v):
        t, p = u * 2 * math.pi, v * math.pi
        n = (math.sin(p) * math.cos(t), math.cos(p), math.sin(p) * math.sin(t))
        return (n[0] / 2, n[1] / 2 + (stretch if v < 0.5 else -stretch), n[2] / 2), n, (u, 1 - v)
    return grid(f, 20, 13)    # an odd row count keeps the capsule's straight middle between two rows

def cylinder():
    def side(u, v):
        t = u * 2 * math.pi
        return (math.cos(t) / 2, 2 * v - 1, math.sin(t) / 2), (math.cos(t), 0, math.sin(t)), (u, v)
    def cap(y):
        return lambda u, v: ((math.cos(u * 2 * math.pi) * v / 2, y, math.sin(u * 2 * math.pi) * v / 2), (0, y, 0),
                             (0.5 + math.cos(u * 2 * math.pi) * v / 2, 0.5 + math.sin(u * 2 * math.pi) * v / 2))
    return join([grid(side, 20, 1), grid(cap(1), 20, 1), grid(cap(-1), 20, 1)])

X, Y, Z = (1, 0, 0), (0, 1, 0), (0, 0, 1)
neg = lambda v: tuple(-c for c in v)
BUILTIN = {    # by path id in "unity default resources"
    10202: lambda: join([flat(n, a, b) for n, a, b in ((X, Z, Y), (neg(X), Z, Y), (Y, X, Z), (neg(Y), X, Z), (Z, X, Y), (neg(Z), X, Y))]),
    10206: cylinder, 10207: lambda: ball(0), 10208: lambda: ball(0.5),
    10209: lambda: flat(Y, X, Z, 5, 0), 10210: lambda: flat(neg(Z), X, Y, 0.5, 0),
}

# ---------------------------------------------------------------- effects

def effect(kind, hand, mat, queue, length, width, a, b, size, color, drivers=(), sparks=None, trigger=0):
    """One effect as fx.h reads it. `color(row, column)` gives red, green, blue, share of the saber's colour, opacity."""
    out = [struct.pack('<6I2f6f', kind, hand, mat, queue, trigger, len(drivers), min(1.0, length), width, *a, *b), struct.pack('<16f', *(size(i / (ROWS - 1)) for i in range(ROWS)))]
    out += [struct.pack('<5f', *(max(0.0, min(100.0, x)) for x in color(i / (ROWS - 1), j / (COLS - 1)))) for i in range(ROWS) for j in range(COLS)]
    for d in range(4): out.append(struct.pack('<I36f', *(drivers[d] if d < len(drivers) else [0] * 37)))
    return b''.join(out + [struct.pack('<14f', *(sparks or [0] * 14))])

def soft_streak():
    """A small picture of a streak that is round and brightest near its head."""
    w, h = 16, 32
    alpha = lambda x, v: max(0.0, 1 - abs(2 * x - 1)) ** 1.5 * min(1.0, v / 0.15) * (1 - v)
    rows = b''.join(b'\0' + b''.join(bytes((255, 255, 255, round(255 * alpha((x + 0.5) / w, 1 - (y + 0.5) / h)))) for x in range(w)) for y in range(h))
    chunk = lambda name, data: struct.pack('>I', len(data)) + name + data + struct.pack('>I', zlib.crc32(name + data))
    return b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>2I5B', w, h, 8, 6, 0, 0, 0)) + chunk(b'IDAT', zlib.compress(rows, 9)) + chunk(b'IEND', b'')

# ---------------------------------------------------------------- reading the Unity file

def light_number(light):
    """The song's light plus 1, or 0 for a light that never changes."""
    return light['lightsID'] + 1 if light['lightsID'] > 0 else 0

class Model:
    trail = -1.0    # seconds the game's own trail lasts, -1: as in the game, 0: none
    effects = ()
    def __init__(self, path):
        import UnityPy
        data = open(path, 'rb').read()
        start = data.find(b'UnityFS', 0, 64)    # some files have a home-made header in front
        env = UnityPy.load(data[start:] if start > 0 else data)
        self.objects = {o.path_id: o for o in env.objects}
        roots = [o for name, o in env.container.items() if o.type.name == 'GameObject']
        if not roots: raise ValueError('no model in this file')
        named = [o for o in roots if o.read().m_Name.lower() in ('_customsaber', '_customplatform', '_customavatar')]
        self.root = (named or roots)[0].read()
        self.path, self.warn = path, set()
        self.textures, self.tex_ids, self.materials, self.mat_ids = [], {}, [], {}
        self.parts, self.cache = {}, {}    # parts: (hand, material) -> [positions, normals, uvs, triangles, colours]
        self.name, self.author, self.hide = os.path.splitext(os.path.basename(path))[0], '', 0
        sides = {self.game_object(t).m_Name.lower(): t for t in self.children(self.root)}
        self.kind = 0 if 'leftsaber' in sides or 'rightsaber' in sides else 1
        self.descriptor()
        self.res = TEXTURE[self.kind]
        if self.kind == 2: Unity(self)
        elif self.kind == 0:    # the PC mods put each hand's object right on the saber and keep only its size
            for hand, name in ((1, 'leftsaber'), (2, 'rightsaber')):
                if name in sides: self.walk(self.game_object(sides[name]), IDENTITY, hand, True, True)
            self.trails(sides)
        else:
            self.walk(self.root, IDENTITY, 0, True)

    def get(self, ptr):
        o = self.objects.get(ptr.m_PathID) if ptr.m_FileID == 0 and ptr.m_PathID else None
        return o.read() if o else None

    def components(self, go):
        for c in go.m_Component:
            o = self.objects.get(c.component.m_PathID)
            if o: yield o.type.name, o

    def transform(self, go):
        return next(o.read() for name, o in self.components(go) if name in ('Transform', 'RectTransform'))

    def children(self, go):
        return [t for t in (self.get(c) for c in self.transform(go).m_Children) if t]

    def game_object(self, transform):
        return self.get(transform.m_GameObject)

    def script(self, o):
        """Name and values of a mod script, or (None, None)."""
        try:
            values = o.read_typetree()
            s = self.objects.get(values['m_Script']['m_PathID'])
            return (s.read().m_ClassName, values) if s else (None, None)
        except Exception: return None, None

    def descriptor(self):
        for kind, o in self.components(self.root):
            if kind != 'MonoBehaviour': continue
            cls, v = self.script(o)
            if cls == 'SaberDescriptor': self.name, self.author = v.get('SaberName') or self.name, v.get('AuthorName') or ''
            if cls == 'AvatarDescriptor':
                word = lambda *names: next((v[k] for k in names if v.get(k)), None)
                self.kind, self.name, self.author = 2, word('name', 'Name', 'AvatarName') or self.name, word('author', 'Author', 'AuthorName') or ''
            if cls == 'CustomPlatform':
                self.name, self.author = v.get('platName') or self.name, v.get('platAuthor') or ''
                self.hide = sum(1 << i for i, k in enumerate(HIDE) if v.get(k))

    def walk(self, go, parent, hand, top=False, placed=False):
        if not go.m_IsActive and not top: return
        t = self.transform(go)
        p, q, s = t.m_LocalPosition, t.m_LocalRotation, t.m_LocalScale
        # sabers and rings are put in place by the game, so their own position and rotation do not count
        m = mul(parent, trs((0, 0, 0) if placed else (p.x, p.y, p.z), (0, 0, 0, 1) if placed else (q.x, q.y, q.z, q.w), (s.x, s.y, s.z)))
        comp = {}
        for kind, o in self.components(go): comp.setdefault(kind, []).append(o)
        light, ring_prefab = None, 0
        for o in comp.get('MonoBehaviour', []):
            cls, v = self.script(o)
            if cls == 'TubeLight': light = v
            if cls == 'TrackRings':
                ring_prefab = v['trackLaneRingPrefab']['m_PathID']
                prefab = self.objects.get(ring_prefab)
                # shortcut: rings are copied in place and do not turn, use the game's TrackLaneRingsManager when that is wanted
                for i in range(max(0, min(v['ringCount'], 100)) if prefab else 0):
                    self.walk(prefab.read(), mul(m, trs((0, 0, i * v['ringPositionStep']), (0, 0, 0, 1), (1, 1, 1))), hand, True, True)
        shape = None
        if 'MeshFilter' in comp and 'MeshRenderer' in comp and comp['MeshRenderer'][0].read().m_Enabled:
            shape = self.shape(comp['MeshFilter'][0].read().m_Mesh)
            if shape: self.add(shape, m, comp['MeshRenderer'][0].read().m_Materials, hand, light)
        if light and not shape: self.tube(m, light, hand)
        for name in ('ParticleSystem', 'Animator', 'SkinnedMeshRenderer', 'Animation'):
            if name in comp: self.warn.add(name)
        for c in t.m_Children:
            child = self.get(c)
            if child and child.m_GameObject.m_PathID != ring_prefab: self.walk(self.game_object(child), m, hand)

    def trails(self, sides):
        """The CustomTrail scripts of a saber: a sheet between two points that move with it."""
        hands = {self.game_object(sides[n]).m_Name: h for h, n in ((1, 'leftsaber'), (2, 'rightsaber')) if n in sides}
        def up(t):
            while t: yield t; t = self.get(t.m_Father)
        def place(t):
            m = IDENTITY
            for t in up(t):
                p, q, s, held = t.m_LocalPosition, t.m_LocalRotation, t.m_LocalScale, self.game_object(t).m_Name in hands
                if t.m_Father.m_PathID == 0: break
                m = mul(trs((0, 0, 0) if held else (p.x, p.y, p.z), (0, 0, 0, 1) if held else (q.x, q.y, q.z, q.w), (s.x, s.y, s.z)), m)
                if held: break
            return point(m, (0, 0, 0))
        self.effects = []
        for o in [o for o in self.objects.values() if o.type.name == 'MonoBehaviour']:
            cls, v = self.script(o)
            if cls != 'CustomTrail': continue
            go = self.objects[v['m_GameObject']['m_PathID']].read()
            hand = next((hands[n] for t in up(self.transform(go)) for n in [self.game_object(t).m_Name] if n in hands), 0)
            ends, mat = [self.objects.get(v[k]['m_PathID']) for k in ('PointStart', 'PointEnd')], self.objects.get(v['TrailMaterial']['m_PathID'])
            if not hand or not all(ends) or v['Length'] <= 0: continue
            look = dict(kind=ADD, tex=-1, custom=0, cull=0, glow=0.0, color=WHITE, light=0)
            if mat: self.read_material(mat, look)
            mine = v['colorType'] < 2 or look['custom']    # 0 and 1 are the saber's colour
            tint = [v['TrailColor'][k] * v['MultiplierColor'][k] * (c if k == 'a' or not mine else 1) for k, c in zip('rgba', look['color'])]
            kind = look['kind'] if look['kind'] in (ADD, BLEND) else ADD
            share = max(v['MultiplierColor'][k] for k in 'rgb') if mine else 0.0
            self.effects.append(effect(BLADE, hand, self.fx_material(kind, look['tex'], look['glow']), 3000, v['Length'] / 90, 0, *(place(e.read()) for e in ends),
                                       lambda t: 1.0, lambda t, u: (*([0.0] * 3 if mine else tint[:3]), share, tint[3] * (1 - t))))
        if self.effects: self.trail = 0.0

    def fx_material(self, kind, tex, glow):
        """A material of its own, white, because an effect brings its colours itself. The high bits keep it apart from others."""
        self.materials.append((kind, tex, 8 | len(self.materials) << 8, 0, glow, 1.0, 1.0, 1.0, 1.0))
        return len(self.materials) - 1

    def shape(self, ptr):
        """[(positions, normals, uvs, triangles)] with one entry per submesh, or None."""
        key = (ptr.m_FileID, ptr.m_PathID)
        if key not in self.cache:
            self.cache[key] = None
            if ptr.m_FileID and ptr.m_PathID in BUILTIN: self.cache[key] = [outward(BUILTIN[ptr.m_PathID]())]
            elif ptr.m_FileID == 0 and ptr.m_PathID in self.objects: self.cache[key] = self.mesh(self.objects[ptr.m_PathID].read())
        return self.cache[key]

    def mesh(self, mesh):
        from UnityPy.helpers.MeshHelper import MeshHandler
        h = MeshHandler(mesh)
        h.process()
        if not h.m_VertexCount or not h.m_Vertices: return None
        P = [tuple(v[:3]) for v in h.m_Vertices]
        U = [tuple(v[:2]) for v in h.m_UV0] if h.m_UV0 else [(0.0, 0.0)] * len(P)
        size, out = 2 if h.m_Use16BitIndices else 4, []
        for s in mesh.m_SubMeshes:
            first = s.firstByte // size
            idx = [i + (getattr(s, 'baseVertex', 0) or 0) for i in h.m_IndexBuffer[first:first + s.indexCount]]
            if s.topology == 0: tri = idx[:len(idx) // 3 * 3]
            elif s.topology == 2: tri = [i for q in range(0, len(idx) - 3, 4) for a, b, c, d in [idx[q:q + 4]] for i in (a, b, c, a, c, d)]
            else: self.warn.add('line shapes'); tri = []
            if tri and max(tri) >= len(P): raise ValueError('broken mesh ' + mesh.m_Name)
            out.append([P, None, U, tri])
        if h.m_Normals: N = [unit(v[:3]) for v in h.m_Normals]
        else:
            acc = [[0.0] * 3 for _ in P]
            for _, _, _, tri in out:
                for i in range(0, len(tri), 3):
                    a, b, c = tri[i:i + 3]
                    face = cross([P[b][k] - P[a][k] for k in range(3)], [P[c][k] - P[a][k] for k in range(3)])
                    for v in (a, b, c):
                        for k in range(3): acc[v][k] += face[k]
            N = [unit(v) for v in acc]
        for s in out: s[1] = N
        return out

    def add(self, shape, m, material_ptrs, hand, light):
        rows, det = normal_matrix(m)
        flip = -1.0 if det < 0 else 1.0
        for i, (P, N, U, tri) in enumerate(shape):
            if not tri or not material_ptrs: continue
            mat, scale, offset = self.material(material_ptrs[min(i, len(material_ptrs) - 1)], light)
            part = self.parts.setdefault((hand, mat), [[], [], [], [], []])
            used = {}
            for v in tri:
                if v not in used:
                    used[v] = len(part[0])
                    n = N[v]
                    part[0].append(point(m, P[v]))
                    part[1].append(unit([flip * sum(rows[r][k] * n[k] for k in range(3)) for r in range(3)]))
                    part[2].append((U[v][0] * scale[0] + offset[0], U[v][1] * scale[1] + offset[1]))
                    part[4].append(shade(part[1][-1]) if self.materials[mat][0] == MATTE else WHITE)
            order = tri if det >= 0 else [tri[j + k] for j in range(0, len(tri), 3) for k in (0, 2, 1)]
            part[3] += [used[v] for v in order]

    def tube(self, m, light, hand):
        """A light without a mesh is a glowing bar along its own y axis."""
        c, w, h = light['color'], light['width'] / 2, light['length']
        row = (ADD, -1, 0, light_number(light), 1.0, c['r'], c['g'], c['b'], c['a'])
        if row not in self.materials: self.materials.append(row)
        part = self.parts.setdefault((hand, self.materials.index(row)), [[], [], [], [], []])
        base, low = len(part[0]), -light['center'] * h
        for y in (low, low + h):
            for x, z in ((-w, -w), (w, -w), (w, w), (-w, w)):
                part[0].append(point(m, (x, y, z))); part[1].append((0.0, 1.0, 0.0)); part[2].append((0.0, 0.0)); part[4].append(WHITE)
        part[3] += [base + i for a in range(4) for b in [(a + 1) % 4] for i in (a, a + 4, b, b, a + 4, b + 4)]

    def material(self, ptr, light):
        """Number of our material, and how the texture is tiled."""
        key = (ptr.m_PathID, light and light['lightsID'])
        if key not in self.mat_ids:
            o = self.objects.get(ptr.m_PathID) if ptr.m_FileID == 0 else None
            look = dict(kind=MATTE, tex=-1, custom=0, cull=0, glow=0.0, color=(0.5, 0.5, 0.5, 1.0), light=0, scale=(1, 1), offset=(0, 0))
            if o: self.read_material(o, look)
            if light:    # a mesh with a TubeLight on it is one glowing colour that follows the song's lights
                c = light['color']
                look.update(kind=GLOW, tex=-1, custom=0, glow=1.0, color=(c['r'], c['g'], c['b'], 1.0), light=light_number(light))
            row = (look['kind'], look['tex'], look['custom'] | look['cull'] << 4, look['light'], look['glow'], *look['color'])
            if row not in self.materials: self.materials.append(row)
            self.mat_ids[key] = self.materials.index(row), look['scale'], look['offset']
        return self.mat_ids[key]

    def read_material(self, o, look):
        v = o.read_typetree()
        saved = v['m_SavedProperties']
        floats, colors, tex = dict(saved['m_Floats']), dict(saved['m_Colors']), dict(saved['m_TexEnvs'])
        shader, name, known, blend = self.get(o.read().m_Shader), '', None, (1.0, 0.0)
        try:
            form = shader.m_ParsedForm
            name, known = form.m_Name, {p.m_Name for p in form.m_PropInfo.m_Props}
            state = form.m_SubShaders[0].m_Passes[0].m_State.rtBlend0
            blend = [floats.get(b.name, b.val) for b in (state.srcBlend, state.destBlend)]
            cull = form.m_SubShaders[0].m_Passes[0].m_State.culling
            look['cull'] = int(floats.get(cull.name, cull.val)) & 3    # 0 both sides, 1 only the back, 2 only the front
        except (AttributeError, IndexError): pass
        has = lambda k: k in floats and (known is None or k in known)    # a file keeps values of shaders used before
        color = colors.get('_Color') if known is None or '_Color' in known else None
        color = color or colors.get('_TintColor') or dict(r=1, g=1, b=1, a=1)
        # The colouring rule of the PC mods: _CustomColors decides; without it, anything that glows takes the saber colour.
        if has('_CustomColors'): look['custom'] = int(floats['_CustomColors'] > 0)
        else: look['custom'] = int(any(has(k) and floats[k] > 0 for k in ('_Glow', '_Bloom')))
        look['glow'] = max(0.0, min(1.0, floats['_Glow'] if has('_Glow') else 0.0))
        look['color'] = tuple(max(0.0, min(1.0, color[k])) for k in 'rgba')
        lower = name.lower()
        if blend[1] == 1: look['kind'] = ADD
        elif blend[1] != 0: look['kind'] = BLEND
        elif look['glow'] > 0 or 'unlit' in lower: look['kind'] = GLOW
        if self.kind == 2:    # the game's shader cannot cut holes, so what has some is mixed instead
            look['custom'] = 0
            if look['kind'] in (MATTE, GLOW) and ('cutout' in lower or (has('_Mode') and floats['_Mode'] == 1)): look['kind'] = BLEND
        for k in MAIN_TEX:
            t = tex.get(k)
            if t and t['m_Texture']['m_PathID'] and (known is None or k in known):
                look['tex'] = self.texture(t['m_Texture']['m_PathID'], look['kind'] in (MATTE, GLOW))
                light, bright = tex.get('_EmissionMap') or tex.get('_EmissionMask'), colors.get('_EmissionColor')
                if self.kind == 2 and light and light['m_Texture']['m_PathID'] and bright and max(bright[k] for k in 'rgb') > 0 and look['tex'] >= 0:
                    self.lit(look, light['m_Texture']['m_PathID'], bright)
                look['scale'], look['offset'] = (t['m_Scale']['x'], t['m_Scale']['y']), (t['m_Offset']['x'], t['m_Offset']['y'])
                break

    def lit(self, look, path_id, bright):
        """Paints the glowing parts of a character, which are a second texture, into the first."""
        from PIL import Image, ImageChops
        glow = self.texture(path_id, True)
        if glow < 0: return
        base, glow = (Image.open(io.BytesIO(self.textures[i])).convert('RGBA') for i in (look['tex'], glow))
        tint = lambda img, c: Image.merge('RGB', [b.point(lambda v, k=k: round(v * min(1.0, k))) for b, k in zip(img.split(), c)])
        out = ImageChops.add(tint(base, look['color'][:3]), tint(glow.resize(base.size), [bright[k] for k in 'rgb'])).convert('RGBA')
        out.putalpha(base.getchannel('A'))
        look['tex'], look['color'] = self.picture(out, False), (1.0, 1.0, 1.0, look['color'][3])

    def picture(self, img, solid):
        if solid: img.putalpha(255)    # the game's shader multiplies the colour by alpha
        img.thumbnail((self.res, self.res))
        out = io.BytesIO()
        img.save(out, 'PNG', optimize=True)
        self.textures.append(out.getvalue())
        return len(self.textures) - 1

    def texture(self, path_id, solid):
        key = path_id, solid
        if key not in self.tex_ids:
            self.tex_ids[key] = -1
            o = self.objects.get(path_id)
            if o and o.type.name == 'Texture2D':
                try:
                    self.tex_ids[key] = self.picture(o.read().image.convert('RGBA'), solid)
                except Exception as e: self.warn.add('a texture (%s)' % e)
        return self.tex_ids[key]

# ---------------------------------------------------------------- characters

class Body:
    """What both kinds of characters share. Every bone's own rotation is dropped: the mod turns bones from the rest pose.
    `at` says where every bone of the file is, `kids` what hangs on it, `bones` which of them are ours."""
    def finish(self, model, at, kids, bones, hold, legs):
        self.model, self.at, self.kids, self.bones, self.up = model, at, kids, bones, {k: n for n, ks in kids.items() for k in ks}
        for hand in (HAND, R_HAND) if legs else ():
            node = {b: n for n, b in reversed(bones.items())}    # the first one is the bone itself
            self.fist(node[hand], node[hand - 1], hold[1 + (hand == R_HAND)][0][2], hand == HAND)
        rest = {}
        for n, b in bones.items(): rest.setdefault(b, place(at[n]))
        for b, other in ((HIPS, CHEST), (SPINE, HIPS), (CHEST, SPINE), (NECK, HEAD), (SHOULDER, ARM), (R_SHOULDER, R_ARM)): rest.setdefault(b, rest.get(other, (0.0, 0.0, 0.0)))
        for b in range(19): rest.setdefault(b, rest[HAND if SHOULDER <= b <= HAND else R_HAND if R_SHOULDER <= b <= R_HAND else HIPS])
        model.body = struct.pack('<I57f21f', legs, *(c for b in range(19) for c in rest[b]), *(c for axes, p in hold for c in (*p, *quat(axes))))

    def fist(self, hand, fore, grip, left):
        """Closes a hand that is flat. `grip` is the way the saber points."""
        way = unit(minus(place(self.at[hand]), place(self.at[fore])))
        axis = aside(grip if left else neg(grip), way)
        fingers = self.kids.get(hand, [])
        thumb = max(fingers, key=lambda f: dot(unit(minus(place(self.at[f]), place(self.at[hand]))), grip)) if len(fingers) > 3 else None
        for finger in fingers:
            chain = [finger]
            while self.kids.get(chain[-1]): chain.append(self.kids[chain[-1]][0])
            if len(chain) < 2 or finger == thumb: continue
            dirs = [unit(minus(place(self.at[b]), place(self.at[a]))) for a, b in zip(chain, chain[1:])]
            if dot(dirs[0], way) < 0.6 or dot(dirs[-1], way) < 0.7: continue    # already bent
            for joint, angle in zip(chain, (60, 80, 40)):
                m, todo = around(place(self.at[joint]), axis, math.radians(angle)), [joint]
                while todo:
                    n = todo.pop()
                    self.at[n] = mul(m, self.at[n])
                    todo += self.kids.get(n, [])

    def ours(self, n):
        while n is not None and n not in self.bones: n = self.up.get(n)
        return self.bones.get(n, HIPS if HIPS in self.bones.values() else CHEST)

    def put(self, P, N, U, parts, skin):
        """Adds a shape that is in its rest pose. `skin` has [(node, weight)] for every vertex, `parts` (triangles, material, scale, offset)."""
        packed, known = [], {}
        for v in skin:
            sums = {}
            for n, w in v:
                if n not in known: known[n] = self.ours(n)
                if w > 0: sums[known[n]] = sums.get(known[n], 0) + w
            best = sorted(sums.items(), key=lambda x: -x[1])[:4] or [(HIPS, 1.0)]
            total = sum(w for _, w in best)
            w = [round(255 * w / total) for _, w in best]
            w[0] += 255 - sum(w)
            packed.append(tuple([b for b, _ in best] + [0] * (4 - len(best)) + w + [0] * (4 - len(best))))
        for tri, mat, scale, offset in parts:
            matte = self.model.materials[mat][0] in (MATTE, BLEND)
            used = {}
            for i in range(0, len(tri), 3):
                t = tri[i:i + 3]
                face = int(all(packed[v][0] == HEAD for v in t))    # hidden from the player's own eyes
                part = self.model.parts.setdefault((face, mat), [[], [], [], [], []])
                for v in t:
                    if (face, v) not in used:
                        used[face, v] = len(part[0])
                        part[0].append(P[v]); part[1].append(N[v]); part[2].append((U[v][0] * scale[0] + offset[0], U[v][1] * scale[1] + offset[1]))
                        part[4].append((shade(N[v]) if matte else WHITE) + packed[v])
                    part[3].append(used[face, v])

class Unity(Body):
    """A PC avatar: a prefab with a human-shaped Animator, or only a head, a body and two hands that float."""
    def __init__(self, model):
        get, at, kids, shown = model.get, {}, {}, []
        def walk(go, parent, active, path):
            t = model.transform(go)
            p, q, s = t.m_LocalPosition, t.m_LocalRotation, t.m_LocalScale
            key = t.object_reader.path_id
            at[key] = mul(parent, trs((p.x, p.y, p.z), (q.x, q.y, q.z, q.w), (s.x, s.y, s.z)))
            comp = dict(model.components(go))
            for kind, o in model.components(go):
                if kind == 'MonoBehaviour':
                    cls, v = model.script(o)
                    if cls and (cls.startswith('IKManager') or cls == 'VRIKManager'): self.targets.update({k: v[k]['m_PathID'] for k in v if isinstance(v[k], dict) and v[k].get('m_PathID') and 'arget' in k})
            if 'Animator' in comp: self.animator = key, get(comp['Animator'].read().m_Avatar)
            if active: shown.append((key, comp))
            for name in ('ParticleSystem', 'Cloth', 'Animation'):
                if name in comp: model.warn.add(name)
            kids[key] = []
            for c in t.m_Children:
                child = get(c)
                if child:
                    kids[key].append(child.object_reader.path_id)
                    name = model.game_object(child).m_Name
                    if parent is IDENTITY: self.top[name.lower()] = child.object_reader.path_id
                    walk(model.game_object(child), at[key], active and model.game_object(child).m_IsActive, name)
        self.targets, self.top, self.animator = {}, {}, None
        walk(model.root, IDENTITY, True, '')
        names = {k: get(types.SimpleNamespace(m_FileID=0, m_PathID=k)) for k in at}
        names = {k: model.game_object(t).m_Name for k, t in names.items()}
        bones = {}
        if self.animator and self.animator[1]:
            root, avatar = self.animator
            by_path, todo = {}, [(root, '')]
            while todo:
                k, path = todo.pop()
                by_path[path] = k
                todo += [(c, (path + '/' if path else '') + names[c]) for c in kids[k]]
            human = avatar.object_reader.read_typetree()
            paths, human = dict(human['m_TOS']), human['m_Avatar']['m_Human']['data']
            nodes = human['m_Skeleton']['data']['m_ID']
            for i, b in zip(human['m_HumanBoneIndex'], HUMAN):
                if i >= 0 and paths.get(nodes[i]) in by_path: bones[by_path[paths[nodes[i]]]] = b
        whole = {HIPS, HEAD, ARM, FOREARM, HAND, R_ARM, R_FOREARM, R_HAND, THIGH, CALF, FOOT, R_THIGH, R_CALF, R_FOOT} <= set(bones.values())
        trackers = [self.top.get(n) for n in ('head', 'lefthand', 'righthand')]
        if not all(trackers): raise ValueError('no Head, LeftHand and RightHand in this character')
        if not whole: bones = {}
        # What hangs on the trackers themselves moves with them.
        bones.update({k: b for k, b in zip(trackers + [self.top.get('body')], (HEAD, HAND, R_HAND, CHEST)) if k and (whole is False or k not in bones)})
        if whole:    # but the places of the bones are those of the body
            bones = dict(sorted(bones.items(), key=lambda x: x[0] in trackers or x[0] == self.top.get('body')))
        node = {}
        for k, b in bones.items(): node.setdefault(b, k)
        hold = []
        for tracker, bone, words in zip(trackers, (HEAD, HAND, R_HAND), (('HeadTarget', 'solver_spine_headTarget'), ('LeftHandTarget', 'solver_leftArm_target'), ('RightHandTarget', 'solver_rightArm_target'))):
            # The PC mod puts the bone where the target is, which hangs on the tracker.
            target = next((self.targets[w] for w in words if self.targets.get(w) in at), None)
            if not whole or target is None: hold.append((turn(at[tracker]), place(at[tracker]))); continue
            b, t, k = turn(at[node[bone]]), turn(at[target]), turn(at[tracker])
            move = lambda v: tuple(sum(b[i][c] * dot(t[i], v) for i in range(3)) for c in range(3))    # from the target's rotation to the bone's
            hold.append((tuple(move(a) for a in k), minus(place(at[node[bone]]), move(minus(place(at[target]), place(at[tracker]))))))
        self.finish(model, at, kids, bones, hold, int(whole))
        for key, comp in shown:
            o = comp.get('SkinnedMeshRenderer')
            if o and o.read().m_Enabled: self.skinned(o.read(), key)
            elif 'MeshFilter' in comp and 'MeshRenderer' in comp and comp['MeshRenderer'].read().m_Enabled:
                shape = model.shape(comp['MeshFilter'].read().m_Mesh)
                if shape: self.solid(shape, at[key], comp['MeshRenderer'].read().m_Materials, [[(key, 1.0)]] * len(shape[0][0]))

    def solid(self, shape, m, mats, skin, P=None, N=None):
        rows, det = normal_matrix(m)
        flip = -1.0 if det < 0 else 1.0
        P = P or [point(m, p) for p in shape[0][0]]
        N = N or [unit([flip * dot(rows[r], [n[k] for k in range(3)]) for r in range(3)]) for n in shape[0][1]]
        parts = []
        for i, (_, _, U, tri) in enumerate(shape):
            if tri and mats: parts.append((tri if det >= 0 else [tri[j + k] for j in range(0, len(tri), 3) for k in (0, 2, 1)], *self.model.material(mats[min(i, len(mats) - 1)], None)))
        self.put(P, N, shape[0][2], parts, skin)

    def skinned(self, r, key):
        from UnityPy.helpers.MeshHelper import MeshHandler
        mesh = self.model.get(r.m_Mesh)
        shape = mesh and self.model.shape(r.m_Mesh)
        if not shape: return
        h = MeshHandler(mesh)
        h.process()
        nodes = [b.m_PathID for b in r.m_Bones]
        if not h.m_BoneIndices or not nodes or not mesh.m_BindPose:
            return self.solid(shape, self.at[key], r.m_Materials, [[(key, 1.0)]] * len(shape[0][0]))
        bind = [tuple(getattr(b, 'e%d%d' % (i, j)) for i in range(3) for j in range(4)) for b in mesh.m_BindPose]
        joint = [mul(self.at.get(n, IDENTITY), b) for n, b in zip(nodes, bind)]
        weights = h.m_BoneWeights or [(1.0,)] * len(h.m_BoneIndices)
        P, N, skin = pose(shape[0][0], shape[0][1], joint, [[(i, w) for i, w in zip(I, W) if w > 0 and i < len(joint)] for I, W in zip(h.m_BoneIndices, weights)])
        self.solid(shape, joint[0], r.m_Materials, [[(nodes[i], w) for i, w in v] for v in skin], P, N)

def pose(P, N, joint, skin):
    """Moves every vertex the way its bones are."""
    out, normals = [], []
    for p, n, v in zip(P, N, skin):
        m = joint[v[0][0]] if len(v) == 1 else tuple(sum(joint[i][k] * w for i, w in v) for k in range(12)) if v else IDENTITY
        total = sum(w for _, w in v) if len(v) > 1 else 1.0
        if total != 1.0: m = tuple(c / total for c in m)
        out.append(point(m, p))
        normals.append(unit((m[0] * n[0] + m[1] * n[1] + m[2] * n[2], m[4] * n[0] + m[5] * n[1] + m[6] * n[2], m[8] * n[0] + m[9] * n[1] + m[10] * n[2])))
    return out, normals, skin

class Vrm(Model, Body):
    """A VRM character, version 0 or 1: a glTF file whose bones have names. It stands with its arms out, palms down."""
    def __init__(self, path):
        data = open(path, 'rb').read()
        if data[:4] != b'glTF': raise ValueError('not a VRM file')
        size, = struct.unpack_from('<I', data, 12)
        g = self.g = json.loads(data[20:20 + size])
        self.bin = data[28 + size:]
        self.path, self.warn, self.kind, self.hide, self.res = path, set(), 2, 0, TEXTURE[2]
        self.textures, self.tex_ids, self.materials, self.parts = [], {}, [], {}
        ext = g['extensions']
        one = 'VRMC_vrm' in ext
        info = ext['VRMC_vrm' if one else 'VRM']
        meta = info.get('meta') or {}
        self.name = meta.get('name') or meta.get('title') or os.path.splitext(os.path.basename(path))[0]
        self.author = ', '.join(meta.get('authors') or [meta.get('author') or ''])
        human = info['humanoid']['humanBones']
        human = {k: v['node'] for k, v in human.items()} if one else {b['bone']: b['node'] for b in human}
        # glTF is mirrored against Unity. Version 1 looks along +z, version 0 along -z.
        self.flip = (-1, 1, 1) if one else (1, 1, -1)
        at, kids = {}, {i: n.get('children', []) for i, n in enumerate(g['nodes'])}
        def walk(i, parent):
            n = g['nodes'][i]
            m = n.get('matrix')
            local = tuple(m[c * 4 + r] for r in range(3) for c in range(4)) if m else trs(n.get('translation', (0, 0, 0)), n.get('rotation', (0, 0, 0, 1)), n.get('scale', (1, 1, 1)))
            at[i] = mul(parent, local)
            for c in kids[i]: walk(c, at[i])
        mirror = trs((0, 0, 0), (0, 0, 0, 1), self.flip)
        for i in set(kids) - {c for k in kids.values() for c in k}: walk(i, mirror)
        bones = {human[k]: b for k, b in VRM.items() if k in human}
        if 'upperChest' in human: bones[human['upperChest']] = CHEST
        for i, n in enumerate(g['nodes']):    # a sleeve that has to point where the arm does
            aim = n.get('extensions', {}).get('VRMC_node_constraint', {}).get('constraint', {}).get('aim')
            to = aim and next((j for j, k in kids.items() if aim['source'] in k), None)
            if to in bones: bones[i] = bones[to]
        head, look = place(at[human['head']]), info.get('lookAt', {}).get('offsetFromHeadBone') if one else None
        eyes = [place(at[human[k]]) for k in ('leftEye', 'rightEye') if k in human]
        eye = (head[0], sum(e[1] for e in eyes) / len(eyes), sum(e[2] for e in eyes) / len(eyes) + 0.03) if eyes else (head[0], head[1] + (look[1] if look else 0.07), head[2] + 0.08)
        hold = [(((1, 0, 0), (0, 1, 0), (0, 0, 1)), eye)]
        for side, sign in (('left', -1), ('right', 1)):
            hand, fore, finger = (place(at[human[side + k]]) for k in ('Hand', 'LowerArm', 'MiddleProximal' if side + 'MiddleProximal' in human else 'Hand'))
            way = unit(minus(hand, fore))
            palm = unit(minus((0, -1, 0), tuple(way[k] * -way[1] for k in range(3))))
            # The saber leaves the fist on the side of the thumb, leaning towards the knuckles.
            z = unit(plus(aside((0, 0, 1), way), way, 0.6))
            y = aside(neg(way), z)
            length = math.dist(hand, finger) or 0.09
            hold.append(((cross(y, z), y, z), plus(plus(hand, way, length * 0.95), palm, 0.3 * length)))
        self.finish(self, at, kids, bones, hold, 1)
        for i, n in enumerate(g['nodes']):
            if 'mesh' in n and i in at:
                for part in g['meshes'][n['mesh']]['primitives']: self.primitive(part, at[i], i, g['skins'][n['skin']] if 'skin' in n else None)

    def read(self, i):
        a = self.g['accessors'][i]
        width = {'SCALAR': 1, 'VEC2': 2, 'VEC3': 3, 'VEC4': 4, 'MAT4': 16}[a['type']]
        code, most = {5120: ('b', 127), 5121: ('B', 255), 5122: ('h', 32767), 5123: ('H', 65535), 5125: ('I', 1), 5126: ('f', 1)}[a['componentType']]
        if 'bufferView' not in a or 'sparse' in a: raise ValueError('a part is stored in a way this does not read')
        view = self.g['bufferViews'][a['bufferView']]
        one = struct.Struct('<%d%s' % (width, code))
        step, first = view.get('byteStride') or one.size, view.get('byteOffset', 0) + a.get('byteOffset', 0)
        out = [one.unpack_from(self.bin, first + k * step) for k in range(a['count'])]
        return [tuple(c / most for c in v) for v in out] if a.get('normalized') else out

    def primitive(self, part, m, node, skin):
        a = part['attributes']
        if part.get('mode', 4) != 4: return
        P = self.read(a['POSITION'])
        N = self.read(a['NORMAL']) if 'NORMAL' in a else [(0.0, 1.0, 0.0)] * len(P)
        U = [(u, 1 - v) for u, v in self.read(a['TEXCOORD_0'])] if 'TEXCOORD_0' in a else [(0.0, 0.0)] * len(P)
        tri = [v[0] for v in self.read(part['indices'])] if 'indices' in part else list(range(len(P)))
        if skin and 'JOINTS_0' in a:
            back = [tuple(v[c * 4 + r] for r in range(3) for c in range(4)) for v in self.read(skin['inverseBindMatrices'])]
            joint = [mul(self.at[n], b) for n, b in zip(skin['joints'], back)]
            P, N, bones = pose(P, N, joint, [[(i, w) for i, w in zip(I, W) if w > 0] for I, W in zip(self.read(a['JOINTS_0']), self.read(a['WEIGHTS_0']))])
            bones = [[(skin['joints'][i], w) for i, w in v] for v in bones]
        else: P, N, bones = pose(P, N, [m], [[(0, 1.0)]] * len(P))[:2] + ([[(node, 1.0)]] * len(P),)
        tri = [tri[j + k] for j in range(0, len(tri) // 3 * 3, 3) for k in (0, 2, 1)]    # mirrored
        self.put(P, N, U, [(tri, self.surface(part.get('material')), (1, 1), (0, 0))], bones)

    def surface(self, i):
        m = self.g['materials'][i] if i is not None else {}
        flat = m.get('pbrMetallicRoughness', {})
        color = [max(0.0, min(1.0, c)) for c in flat.get('baseColorFactor', WHITE)]
        color = [12.92 * c if c < 0.0031308 else 1.055 * c ** (1 / 2.4) - 0.055 for c in color[:3]] + color[3:]
        kind = MATTE if m.get('alphaMode', 'OPAQUE') == 'OPAQUE' else BLEND
        tex = flat.get('baseColorTexture')
        row = (kind, self.image(self.g['textures'][tex['index']]['source'], kind == MATTE) if tex else -1, (0 if m.get('doubleSided') else 2) << 4, 0, 0.0, *color)
        if row not in self.materials: self.materials.append(row)
        return self.materials.index(row)

    def image(self, i, solid):
        if (i, solid) not in self.tex_ids:
            from PIL import Image
            view = self.g['bufferViews'][self.g['images'][i]['bufferView']]
            first = view.get('byteOffset', 0)
            self.tex_ids[i, solid] = self.picture(Image.open(io.BytesIO(self.bin[first:first + view['byteLength']])).convert('RGBA'), solid)
        return self.tex_ids[i, solid]

# ---------------------------------------------------------------- ReeSabers presets
# How the numbers are meant follows the MIT-licensed https://github.com/asdodod/saber-preset-converter

def curve(c, t, default):
    """Value of a preset's curve. Kinds: 0 eased, 1 straight, 2 steps, 3 smooth (drawn as eased)."""
    pts = [(float(p['time']), p['value']) for p in (c or {}).get('controlPoints') or []] or [(0.0, default)]
    if isinstance(pts[0][1], dict): pts = [(at, tuple(float(v.get(k, 1)) for k in 'rgba')) for at, v in pts]
    else: pts = [(at, float(v) if not isinstance(v, tuple) else v) for at, v in pts]
    i = max([n for n, p in enumerate(pts) if p[0] <= t], default=0)
    if t <= pts[0][0] or i == len(pts) - 1: return pts[i][1]
    (a, va), (b, vb) = pts[i], pts[i + 1]
    kind, u = c.get('interpolationType', 1), (t - a) / (b - a) if b > a else 1.0
    if kind == 2: return va
    if kind != 1: u = u * u * (3 - 2 * u)
    mix = lambda x, y: x + (y - x) * u
    return tuple(map(mix, va, vb)) if isinstance(va, tuple) else mix(va, vb)

def euler(r):
    x, y, z = (math.radians(float(r.get(k, 0))) / 2 for k in 'xyz')    # Unity turns by z, then x, then y
    a, b, c, d, e, f = math.sin(x), math.cos(x), math.sin(y), math.cos(y), math.sin(z), math.cos(z)
    return a * d * f + b * c * e, b * c * f - a * d * e, b * d * e - a * c * f, b * d * f + a * c * e

def local(t):
    v = lambda k, d: tuple(float((t.get(k) or {}).get(c, d)) for c in 'xyz')
    return trs(v('Position', 0), euler(t.get('Rotation') or {}), v('Scale', 1))

class Preset(Model):
    def __init__(self, path):
        data = open(path, 'rb').read()
        self.assets = {}
        if data[:2] == b'PK':
            with zipfile.ZipFile(io.BytesIO(data)) as z:
                if sum(i.file_size for i in z.infolist()) > 128 << 20: raise ValueError('it unpacks to more than 128 MB')
                self.assets = {os.path.basename(n): z.read(n) for n in z.namelist() if n.startswith(('textures/', 'geometry/')) and n[-1] != '/'}
                data = z.read('preset.json')
        d = json.loads(data.decode('utf-8-sig'))
        if not isinstance(d, dict) or not d.get('Modules'): raise ValueError('not a ReeSabers preset')
        for a in [a for k in ('Textures', 'Geometry') for a in (d.get('BinaryAssets') or {}).get(k) or []]:
            self.assets[os.path.basename(a.get('AssetName') or '')] = base64.b64decode((a.get('Data') or '').split(',')[-1])
        self.kind, self.hide, self.warn, self.res = 0, 0, set(), TEXTURE[0]
        self.name, self.author = os.path.splitext(os.path.basename(path))[0], 'ReeSabers preset'
        self.textures, self.tex_ids, self.materials, self.parts, self.trail = [], {}, [], {}, 0.0
        self.effects, self.swept = [], None    # swept: the blade that gets the motion blur
        self.root = d['Modules']
        def queues(ms): return [q for m in ms for c in [m.get('Config') or {}] for q in [(c.get('MaterialSettings') or c.get('SaberSettings') or {}).get('renderQueue', 0)] + queues(m.get('Children') or [])]
        self.last = max(queues(self.root))
        for m in self.root: self.module(m, local(d.get('LocalTransform') or {}), None)
        if self.swept:
            _, frames, rings, a, b = self.swept
            near = lambda u: min(rings, key=lambda g: abs(g[2] - u))
            glow = max(g[3][2] for g in rings)
            # shortcut: one sheet behind the longest bright blade stands for the blur of all of them
            self.effects.append(effect(BLADE, 0, self.fx_material(ADD, -1, glow if glow >= 0.08 else 0.0), 2999, frames / 60, 0, a, b, lambda t: 1.0,
                                       lambda t, u: (*near(u)[3][0], near(u)[3][1], 0.6 * (1 - t) * near(u)[3][3] * (near(u)[1] > 0))))
        if len(self.effects) > FX: self.warn.add('%d effects' % (len(self.effects) - FX)); del self.effects[FX:]

    def module(self, m, parent, override, depth=0):
        if depth > 16: raise ValueError('its parts are nested too deep, or a clone repeats itself')
        c, kind = m.get('Config') or {}, m.get('ModuleId', '').rpartition('.')[2]
        if c.get('Enabled') is False: return
        at = mul(parent, local(c.get('LocalTransform') or {}))
        if c.get('ForceColorOverride'): override = c.get('ColorOverride')
        if kind == 'blur-saber': self.blade(c, m.get('Version') == 1, at, override)
        elif kind == 'custom-model': self.obj(c, at, override)
        elif kind == 'simple-trail': self.ribbon(c, at, override)
        elif kind == 'sparks-vfx': self.spray(c, at, override)
        elif kind == 'clone':    # points at another part by its place in the lists, like 0/2/1
            path, found = str((c.get('Reference') or {}).get('Absolute') or ''), {'Children': self.root}
            try:
                for i in path.split('/'): found = found['Children'][int(i)]
                self.module(found, at, override, depth + 1)
            except (ValueError, IndexError, KeyError) as e:
                if 'repeats' in str(e): raise
                self.warn.add('clone')
        elif kind not in ('empty', 'dynamic-joint'): self.warn.add(kind)
        if any((c.get('RotationSpeed') or {}).values()): self.warn.add('turning parts')
        for child in m.get('Children') or []: self.module(child, at, override, depth + 1)

    def look(self, rgba, override, gain):
        """Splits a colour into its fixed part, how much saber colour is in it, and its glow."""
        rgb, o = list(rgba[:3]), override or {'type': 3}
        glow = max(0.0, rgba[3] * gain * float(o.get('fakeGlowMultiplier', 1)))
        live = 0.0
        if o.get('type', 3) == 3:    # red in a preset stands for the saber's colour
            live = max(0.0, rgb[0] - min(rgb[1:]))
            rgb[0] -= live
        else:
            h, s, v = colorsys.rgb_to_hsv(*(max(0.0, x) for x in rgb))
            h = {1: float(o.get('hue', 0)), 2: h + float(o.get('hue', 0))}.get(o['type'], h)
            rgb = list(colorsys.hsv_to_rgb(h % 1, s * min(1.0, float(o.get('saturation', 1))), v * float(o.get('value', 1))))
        rgb = [max(0.0, x) for x in rgb]
        top = max(1.0, live, *rgb)    # brighter than white becomes glow
        return [x / top for x in rgb], live / top, min(1.0, glow * top)

    def drivers(self, mask):
        """What makes an effect follow the swing. ReeSabers does not publish its list of values; 2 and 4 fit the speed."""
        out = []
        for d in (mask.get('drivers') or [])[:4]:
            m = d.get('mappings') or {}
            tables = [[curve(m.get(k), i / (ROWS - 1), 1.0) for i in range(ROWS)] for k in ('alphaOverValue', 'scaleOverValue')]
            if all(x == 1 for t in tables for x in t): continue
            kind = {2: SPEED, 4: SPEED, 9: LOOP}.get(d.get('valueType'))
            if not kind: self.warn.add('driver %s' % d.get('valueType')); continue
            out.append((kind, *(float(x) for x in (m.get('valueFrom', 0), m.get('valueTo', 1), d.get('increaseResistance', 0), d.get('decreaseResistance', 0))), *tables[0], *tables[1]))
        return out

    def ribbon(self, c, at, override):
        """A trail: the line behind one point of the blade (type 0) or the sheet behind the blade (type 1)."""
        mat = c.get('MaterialSettings') or {}
        general, mask = mat.get('generalSettings') or {}, mat.get('maskSettings') or {}
        along, across = mask.get('lengthMappings') or {}, mask.get('widthMappings') or {}
        offset, width, mode = float(mat.get('offset', 1)), float(mat.get('width', 1)), general.get('blendingMode', 0)
        length = float((c.get('MeshSettings') or {}).get('TrailLength', 0.16))
        if length <= 0 or width <= 0: return
        if mat.get('materialType'): self.warn.add('distortion')
        glows = []
        # shortcut: a driver's colour is taken at full speed, it does not change while playing
        tints = [curve((d.get('mappings') or {}).get('colorOverValue'), 1.0, WHITE) for d in mask.get('drivers') or [] if d.get('valueType')]
        def color(t, u):    # the columns run from the hilt to the tip, the preset's width from the tip down
            u = 1 - u
            rgba = [x * y for x, y in zip(curve(along.get('colorOverValue'), t, (1.0, 0.0, 0.0, 1.0)), curve(across.get('colorOverValue'), u, WHITE))]
            for tint in tints: rgba = [x * y for x, y in zip(rgba, tint)]
            clear = max(0.0, min(1.0, curve(along.get('alphaOverValue'), t, 1.0) * curve(across.get('alphaOverValue'), u, 1.0)))
            rgb, live, glow = self.look(rgba, override, 1.0)
            if mode == 2: return 0.0, 0.0, 0.0, 0.0, clear * (1 - max(live, *rgb))    # darkening: black where the colour is dark
            glows.append(glow * clear)
            return *rgb, live, clear
        blade = mat.get('trailType', 1) == 1
        tip = point(at, (0, 0, offset))
        fx = effect(BLADE if blade else TIP, 0, len(self.materials), max(0, min(5000, int(general.get('renderQueue', 3000)))), length, width,
                    point(at, (0, 0, offset - width)) if blade else tip, tip, lambda t: curve(along.get('scaleOverValue'), t, 1.0), color, self.drivers(mask))
        self.fx_material(ADD if mode == 0 else BLEND, self.image(general.get('customTextureId')), max(glows, default=0) if max(glows, default=0) >= 0.08 else 0.0)
        self.effects.append(fx)

    def spray(self, c, at, override):
        """Sparks: all the time, or a burst when a note is cut."""
        mat, spawn, physics, trigger = (c.get(k) or {} for k in ('MaterialSettings', 'SpawnSettings', 'PhysicsSettings', 'TriggerSettings'))
        mask = mat.get('maskSettings') or {}
        along, life = mask.get('lengthMappings') or {}, mask.get('lifetimeMappings') or {}
        def color(t, u):
            rgba = [x * y for x, y in zip(curve(along.get('colorOverValue'), u, (1.0, 0.0, 0.0, 1.0)), curve(life.get('colorOverValue'), t, WHITE))]
            rgb, live, _ = self.look(rgba, override, 1.0)
            return *rgb, live, max(0.0, min(1.0, curve(along.get('alphaOverValue'), u, 1.0) * curve(life.get('alphaOverValue'), t, 1.0)))
        # shortcut: the preset's layers of light become one soft streak as wide as the brightest layer
        layers = (mat.get('textureSettings') or {}).get('layers') or [{}]
        bright = max(layers, key=lambda l: l.get('intensity', 1))
        width = float(mat.get('trailWidth', 0.02)) * max(0.05, min(1.0, float((bright.get('scale') or {}).get('x', 1))))
        d, drivers = spawn.get('SpawnDriver') or {}, []
        rate = [max(0.0, curve(d.get('multiplierOverValue'), i / (ROWS - 1), 1.0)) for i in range(ROWS)]
        if min(rate) != max(rate):
            drivers = [(SPEED, float(d.get('valueFrom', 0)), float(d.get('valueTo', 1)), float(d.get('increaseResistance', 0)), float(d.get('decreaseResistance', 0)), *rate, *[1.0] * ROWS)]
        if 'soft streak' not in self.tex_ids:
            self.tex_ids['soft streak'] = len(self.textures)
            self.textures.append(soft_streak())
        num = lambda src, k, default: float(src.get(k, default))
        gravity = physics.get('Gravity') or {}
        numbers = (num(c.get('MeshSettings') or {}, 'ParticlesCount', 100), num(trigger, 'percentage', 1), num(trigger, 'period', 0.05), num(trigger, 'burstSpread', 0),
                   num(spawn, 'MinLifetime', 0.1), num(spawn, 'MaxLifetime', 0.5), num(spawn, 'MinParticleMass', 1), num(spawn, 'MaxParticleMass', 1),
                   num(spawn, 'RandomSpawnVelocity', 0), num(spawn, 'BladeInertiaMultiplier', 0), num(physics, 'DampingCoefficient', 0), *(num(gravity, k, 0) for k in 'xyz'))
        ends = [point(at, (0, 0, num(spawn, k, 1))) for k in ('MinBladeOffset', 'MaxBladeOffset')]
        queue = max(0, min(5000, int((mat.get('generalSettings') or {}).get('renderQueue', 3000))))
        self.effects.append(effect(SPARKS, 0, self.fx_material(ADD, self.tex_ids['soft streak'], 1.0), queue, num(c.get('TrailSettings') or {}, 'Length', 0.1), width, *ends,
                                   lambda t: curve(life.get('scaleOverValue'), t, 1.0), color, drivers, numbers, max(0, min(2, int(trigger.get('type', 0))))))
        if trigger.get('type') == 2: self.warn.add('sparks after a miss')

    def surface(self, shape, at, looks, cull, tex):
        """Adds triangles; `looks` has (fixed colour, saber colour, glow, opacity) for each vertex."""
        P, N, U, T = shape
        rows, det = normal_matrix(at)
        flip = -1.0 if det < 0 else 1.0
        pos = [point(at, p) for p in P]
        nor = [unit([flip * sum(rows[r][k] * n[k] for k in range(3)) for r in range(3)]) for n in N]
        used = {}
        for i in range(0, len(T), 3):
            tri = T[i:i + 3] if det >= 0 else (T[i], T[i + 2], T[i + 1])
            fixed, live, glow, opacity = (max(looks[v][1] for v in tri) if k == 1 else sum(looks[v][k] for v in tri) / 3 if k > 1 else
                                          max(max(looks[v][0]) for v in tri) for k in range(4))
            if opacity < 0.02: continue
            solid, glows = opacity > 0.97, glow >= 0.08
            level = min((0.1, 0.25, 0.5, 0.75, 1.0), key=lambda x: abs(x - glow)) if glows else 0.0
            first = BLEND if not solid else GLOW if glows else MATTE
            # A material is one colour, so a mix of fixed and saber colour is drawn twice, the second time added on top.
            layers = ([(first, 1)] if live > 0.02 else []) + ([(ADD if live > 0.02 else first, 0)] if fixed > 0.02 or live <= 0.02 else [])
            for kind, custom in layers:
                row = (kind, tex, custom | cull << 4, 0, level if kind != ADD else 0.0, 1.0, 1.0, 1.0, 1.0)
                if row not in self.materials: self.materials.append(row)
                mat = self.materials.index(row)
                part = self.parts.setdefault((0, mat), [[], [], [], [], []])
                for v in tri:
                    if (v, mat) not in used:
                        used[v, mat] = len(part[0])
                        s = 1.0 if glows else shade(nor[v])[0]
                        rgb = [looks[v][1] * s] * 3 if custom else [x * s for x in looks[v][0]]
                        part[0].append(pos[v]); part[1].append(nor[v]); part[2].append(U[v])
                        part[4].append((*rgb, 1.0 if solid else looks[v][3]))
                    part[3].append(used[v, mat])

    def image(self, name):
        if not name or name.lower() in ('none', 'whitepixel.png'): return -1
        if name not in self.tex_ids:
            self.tex_ids[name] = -1
            try:
                from PIL import Image
                img = Image.open(io.BytesIO(self.assets[os.path.basename(name)])).convert('RGBA')
                img.thumbnail((self.res, self.res))
                out = io.BytesIO()
                img.save(out, 'PNG', optimize=True)
                self.tex_ids[name] = len(self.textures)
                self.textures.append(out.getvalue())
            except Exception as e: self.warn.add('texture %s (%s)' % (name, type(e).__name__))
        return self.tex_ids[name]

    def blade(self, c, old, at, override):
        """A tube along the saber whose width, colour, opacity and glow follow curves from base to tip."""
        mesh = c.get('SaberSettings' if old else 'MeshSettings') or {}
        mat = mesh if old else c.get('MaterialSettings') or {}
        mask = mat.get('maskSettings') or {}
        blade, side = mask.get('bladeMappings') or {}, mask.get('surfaceAngleMappings') or {}
        z0, z1 = float(mesh.get('zOffsetFrom', 0)), float(mesh.get('zOffsetTo', 1))
        radius = float(mesh['radius']) if 'radius' in mesh else float(mesh.get('thickness', 1)) * 0.0112
        curves = [mesh.get('saberProfile'), *(blade.get(k) for k in ('colorOverValue', 'alphaOverValue', 'scaleOverValue')), mask.get('handleMask') if old else None]
        times = {i / 24 for i in range(25)}
        for k in [p['time'] for v in curves if v for p in v.get('controlPoints') or []]: times |= {max(0.0, k - 1e-5), min(1.0, max(0.0, k))}
        times = sorted(t for t in times if t <= 1)
        # shortcut: a colour that depends on the viewing angle becomes its average, it needs a shader of its own to be exact
        mean = lambda name, d: [curve(side.get(name), i / 32, d) for i in range(33)]
        tint = [sum(v[k] for v in mean('colorOverValue', WHITE)) / 33 for k in range(4)]
        clear = sum(mean('alphaOverValue', 1.0)) / 33
        handle = mat.get('handleColor') or dict(r=0.1, g=0.1, b=0.1, a=0)
        rings = []
        for t in times:
            col = curve(blade.get('colorOverValue'), t, (1.0, 0.0, 0.0, 1.0))
            if old:    # the older kind paints its handle over the blade
                h = max(0.0, min(1.0, curve(mask.get('handleMask'), t, 0.0)))
                col = [x + (float(handle.get(k, 0)) * (k != 'a') - x) * h for x, k in zip(col, 'rgba')]
            rgb, live, glow = self.look([x * y for x, y in zip(col, tint)], override, float(mat.get('glowMultiplier', 1)))
            r = radius * curve(mesh.get('saberProfile'), t, 1.0) * curve(blade.get('scaleOverValue'), t, 1.0)
            rings.append((z0 + (z1 - z0) * t, abs(r), t, (rgb, live, glow, max(0.0, min(1.0, curve(blade.get('alphaOverValue'), t, 1.0) * clear)))))
        if self.drivers(mask): self.warn.add('blade drivers')
        frames = float(mat.get('blurFrames', 0) or 0)
        a, b = point(at, (0, 0, z0)), point(at, (0, 0, z1))
        far, light = math.dist(a, b), sum(max(g[3][1], *g[3][0]) * g[3][3] for g in rings) / len(rings)
        if frames > 0 and far > 0.3 and light > 0.15 and (not self.swept or far * light > self.swept[0]): self.swept = far * light, min(frames, 10.0), rings, a, b
        n = max(2, min(24, int(mesh.get('verticalResolution', 12))))    # 2 is a flat strip
        P, N, U, looks = [], [], [], []
        def ring(z, r, v, look, normal=None):
            for i in range(n + 1):
                a = 2 * math.pi * i / n
                P.append((r * math.sin(a), r * math.cos(a), z)); U.append((i / n, v)); looks.append(look)
                N.append(normal or (math.sin(a), math.cos(a), 0.0))
        for z, r, v, look in rings: ring(z, r, v, look)
        for end, on, nz in ((rings[0], 'startCap', -1), (rings[-1], 'endCap', 1)):
            if mesh.get(on, True) and end[1] > 1e-6 and n > 2:
                for r in (0.0, end[1]): ring(end[0], r, end[2], end[3], (0.0, 0.0, nz * (1 if z1 >= z0 else -1)))
        rows = list(range(len(rings) - 1)) + list(range(len(rings), len(P) // (n + 1), 2))
        T = [i for j in rows for k in range(n) for a in [j * (n + 1) + k] for i in (a, a + n + 1, a + 1, a + 1, a + n + 1, a + n + 2)]
        T = [i for k in range(0, len(T), 3) for tri in [T[k:k + 3]] if len({P[v] for v in tri}) == 3 for i in tri]
        cull = int(mat.get('cullMode', 0)) & 3
        # A shell drawn before the rest and without depth lies behind everything, so only its far side may show.
        if not cull and mat.get('depthWrite') is False and mat.get('renderQueue', 0) < self.last: cull = 1
        self.surface(outward((P, N, U, T)), at, looks, cull, self.image((c.get('TexturesSettings') or {}).get('mainTextureId')))

    def obj(self, c, at, override):
        mesh, mat = c.get('MeshSettings') or {}, c.get('MaterialSettings') or {}
        name = os.path.basename(mesh.get('modelId') or '')
        if not name.lower().endswith('.obj') or name not in self.assets: self.warn.add('model ' + (name or '?')); return
        v, vt, P, U = [], [], [], []
        size = [float(mesh.get('scale', 1)) * (-1 if mesh.get('mirror' + k) else 1) for k in 'XYZ']
        for line in self.assets[name].decode('utf-8', 'replace').splitlines():
            w = line.split()
            if w[:1] == ['v']: v.append(tuple(float(x) * s for x, s in zip(w[1:4], size)))
            elif w[:1] == ['vt']: vt.append((float(w[1]), float(w[2])))
            elif w[:1] == ['f']:
                corner = [[int(x or 0) for x in f.split('/')] for f in w[1:]]
                for a in range(1, len(corner) - 1):
                    for f in (corner[0], corner[a], corner[a + 1]):    # numbered from 1, or backwards from the end
                        P.append(v[f[0] - 1 if f[0] > 0 else f[0]])
                        U.append(vt[f[1] - 1 if f[1] > 0 else f[1]] if len(f) > 1 and f[1] and vt else (0.0, 0.0))
        N = []
        for i in range(0, len(P), 3): N += [unit(cross([P[i + 1][k] - P[i][k] for k in range(3)], [P[i + 2][k] - P[i][k] for k in range(3)]))] * 3
        col = mat.get('color') or dict(r=1, g=0, b=0, a=1)
        rgb, live, glow = self.look([float(col.get(k, 0)) for k in 'rgba'], override, 1.0)
        looks = [(rgb, live, glow, max(0.0, min(1.0, float(mat.get('opacity', 1)))))] * len(P)
        self.surface((P, N, U, list(range(len(P)))), at, looks, int(mat.get('cullMode', 0)) & 3, self.image((c.get('TexturesSettings') or {}).get('mainTextureId')))

# ---------------------------------------------------------------- shrinking and writing

def shrink(parts, limit):
    """Merges close vertices until the model fits. Coarser cells are tried until it does."""
    total = sum(len(p[0]) for p in parts.values())
    if total <= limit: return parts, total
    size = max(max(v[k] for p in parts.values() for v in p[0]) - min(v[k] for p in parts.values() for v in p[0]) for k in range(3))
    step = size / 2000
    while True:
        out = {}
        for key, (P, N, U, T, C) in parts.items():
            cell, new, part = {}, [], [[], [], [], [], []]
            for p, n, u, col in zip(P, N, U, C):
                # the normal's octant and the rough texture place keep hard edges and seams apart
                k = (*(round(c / step) for c in p), *(c > 0.3 for c in n), *(c < -0.3 for c in n), round(u[0] * 32), round(u[1] * 32))
                if k not in cell:
                    cell[k] = len(part[0])
                    part[0].append(p); part[1].append(n); part[2].append(u); part[4].append(col)
                new.append(cell[k])
            seen = set()
            for i in range(0, len(T), 3):
                a, b, c = (new[v] for v in T[i:i + 3])
                if a != b and b != c and a != c and (a, b, c) not in seen:
                    seen.add((a, b, c)); part[3] += [a, b, c]
            out[key] = part
        n = sum(len(p[0]) for p in out.values())
        if n <= limit: return out, n
        step *= max(1.12, math.sqrt(n / limit))    # a surface's vertex count falls with the square of the cell size

def split(part):
    """Cuts a part into meshes of at most MESH_MAX vertices."""
    P, N, U, T, C = part
    cur, used = [[], [], [], [], []], {}
    for i in range(0, len(T), 3):
        tri = T[i:i + 3]
        if len(used) + 3 > MESH_MAX:
            yield cur
            cur, used = [[], [], [], [], []], {}
        for v in tri:
            if v not in used:
                used[v] = len(cur[0])
                cur[0].append(P[v]); cur[1].append(N[v]); cur[2].append(U[v]); cur[4].append(C[v])
            cur[3].append(used[v])
    if cur[3]: yield cur

def write(model, path):
    parts, count = shrink(model.parts, LIMIT[model.kind])
    meshes = [(hand, mat, m) for (hand, mat), p in sorted(parts.items()) for m in split(p)]
    if not meshes: raise ValueError('nothing in it that can be shown')
    if len(model.textures) > 64 or len(model.materials) > 256 or len(meshes) > 512: raise ValueError('too many parts')    # as in bsm.h
    text = lambda s: s.encode('utf-8', 'replace')[:63].decode('utf-8', 'ignore').encode().ljust(64, b'\0')
    out = [b'BSM2', struct.pack('<5If', model.kind, model.hide, len(model.textures), len(model.materials), len(meshes), model.trail),
           text(model.name), text(model.author)]
    for t in model.textures: out += [struct.pack('<I', len(t)), t.ljust((len(t) + 3) // 4 * 4, b'\0')]
    for m in model.materials: out.append(struct.pack('<IiII5f', *m))
    for hand, mat, (P, N, U, T, C) in meshes:
        out.append(struct.pack('<4I', hand, mat, len(P), len(T)))
        for rows in (P, U): out.append(struct.pack('<%df' % sum(map(len, rows)), *(c for r in rows for c in r)))
        out.append(bytes(max(0, min(255, round(c * 255))) for col in C for c in col[:4]))
        out.append(struct.pack('<%di' % len(T), *T))
        if model.kind == 2: out.append(bytes(b for col in C for b in col[4:]))
    if model.kind == 2: out.append(model.body)
    if model.effects: out += [struct.pack('<I', len(model.effects)), *model.effects]
    data = b''.join(out)
    with open(path, 'wb') as f: f.write(data)
    return count, sum(len(m[2][3]) for m in meshes) // 3, len(data)

def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('files', nargs='+')
    ap.add_argument('-o', '--out', default='.', help='folder for the .bsm files')
    a = ap.parse_args()
    failed = 0
    for f in a.files:
        try:
            model = (Preset if f.lower().endswith(('.json', '.reesaber')) else Vrm if f.lower().endswith('.vrm') else Model)(f)
            path = os.path.join(a.out, os.path.splitext(os.path.basename(f))[0] + '.bsm')
            before = sum(len(p[0]) for p in model.parts.values())
            verts, tris, size = write(model, path)
            print('%s: %s "%s" by %s, %d triangles, %d vertices%s, %d textures, %d effects, %d KB%s' % (
                path, ('sabers', 'platform', 'character')[model.kind], model.name, model.author or '?', tris, verts,
                ' (was %d)' % before if verts != before else '', len(model.textures), len(model.effects), size // 1024,
                '; left out: ' + ', '.join(sorted(model.warn)) if model.warn else ''))
        except Exception as e:
            failed = 1
            print('%s: FAILED, %s: %s' % (f, type(e).__name__, e), file=sys.stderr)
    return failed

if __name__ == '__main__': sys.exit(main())

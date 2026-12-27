"""convert_model.py <stage.bsm> <saber.bsm> <character.bsm>: small models, made by the converter's own code without UnityPy. The plugin's tests read them."""
import base64, importlib.util, json, math, os, struct, sys, tempfile, zipfile
here = os.path.dirname(os.path.abspath(__file__))
spec = importlib.util.spec_from_file_location('convert', os.path.join(here, '..', '..', 'tools', 'convert-model.py'))
c = importlib.util.module_from_spec(spec); spec.loader.exec_module(c)

m = c.Model.__new__(c.Model)
m.trail, m.kind, m.hide, m.name, m.author = -1.0, 1, 5, 'test', 'é' * 40
m.textures, m.materials, m.parts, m.mat_ids = [b'12345'], [(c.MATTE, 0, 1 | 2 << 4, 0, 0.0, 1, 1, 1, 1)], {}, {}
m.material = lambda ptr, light: (0, (1, 1), (0, 0))
cube = [([(0, 0, 0), (0, 1, 0), (1, 0, 0)], [(0, 0, -1)] * 3, [(0, 0)] * 3, [0, 1, 2])]
m.add(cube, c.IDENTITY, [None], 0, None)
m.add(cube, c.trs((0, 0, 0), (0, 0, 0, 1), (-1, 1, 1)), [None], 0, None)    # a mirrored shape must be turned round
P, N, U, T, C = m.parts[0, 0]
def facing(t):
    a, b, d = (P[i] for i in t)
    return c.cross([b[k] - a[k] for k in range(3)], [d[k] - a[k] for k in range(3)])[2]
assert facing(T[:3]) * facing(T[3:]) > 0, 'a mirrored shape is inside out'
light = dict(color=dict(r=1, g=0, b=0, a=1), width=2, length=10, center=0.5, lightsID=3)
m.tube(c.IDENTITY, light, 0)
m.tube(c.IDENTITY, light, 0)
assert len(m.materials) == 2 and m.materials[1][3] == 4, 'equal lights share a material, numbered one up'
P, N, U, T, C = m.parts[0, 1]
assert min(p[1] for p in P) == -5 and max(p[1] for p in P) == 5 and max(p[0] for p in P) == 1 and len(T) == 48
big = {(0, 0): ([(i % 300, i // 300, 0) for i in range(90000)], [(0, 1, 0)] * 90000, [(0, 0)] * 90000, [j for i in range(0, 89997, 3) for j in (i, i + 1, i + 2)], [c.WHITE] * 90000)}
assert c.shrink(big, 40000)[1] <= 40000
parts = list(c.split(big[0, 0]))
assert len(parts) == 2 and sum(len(p[3]) for p in parts) == len(big[0, 0][3]) and all(len(p[0]) <= 65535 for p in parts)
c.write(m, sys.argv[1])

# ReeSabers presets
key = lambda t, v: {'time': t, 'value': v}
near = lambda a, b: all(abs(x - y) < 1e-6 for x, y in zip(a, b, strict=True))
assert [c.curve({'interpolationType': k, 'controlPoints': [key(0.5, 1), key(1, 3)]}, 0.625, 0) for k in (0, 1, 2)] == [1.3125, 1.5, 1]
assert c.curve({'interpolationType': 1, 'controlPoints': [key(0.5, 1), key(1, 3)]}, 0, 0) == 1 and c.curve(None, 0.3, 7) == 7
turned = c.point(c.trs((0, 0, 0), c.euler(dict(x=30, y=50, z=70)), (1, 1, 1)), (1, 0, 0))
x, y, z = (math.radians(v) for v in (30, 50, 70))
a = (math.cos(z), math.sin(z) * math.cos(x), math.sin(z) * math.sin(x))
assert near(turned, (a[0] * math.cos(y) + a[2] * math.sin(y), a[1], a[2] * math.cos(y) - a[0] * math.sin(y))), 'turned in the wrong order'
color = lambda r, g, b, a: {'maskSettings': {'bladeMappings': {'colorOverValue': {'interpolationType': 1, 'controlPoints': [key(0, dict(r=r, g=g, b=b, a=a))]}}}}
def blade(mat, **config): return {'ModuleId': 'reezonate.blur-saber', 'Version': 2, 'Config': {'MeshSettings': dict(radius=0.01, zOffsetFrom=0, zOffsetTo=1), 'MaterialSettings': mat, **config}}
fixed = {'ForceColorOverride': True, 'ColorOverride': dict(type=0, saturation=0, value=0.5)}
clone = {'ModuleId': 'reezonate.clone', 'Config': {'Reference': {'Absolute': '0'}, 'LocalTransform': {'Position': dict(x=0, y=0, z=5)}}}
model = {'ModuleId': 'reezonate.custom-model', 'Config': {'MeshSettings': dict(modelId='a.obj', scale=2), 'MaterialSettings': dict(color=dict(r=0, g=1, b=0, a=0))}}
preset = {'Modules': [blade(color(1, 0.25, 0.25, 1)), clone, blade({}, Enabled=False), blade(color(1, 0, 0, 1), **fixed), model],
          'BinaryAssets': {'Geometry': [{'AssetName': 'a.obj', 'Data': base64.b64encode(b'v 0 0 0\nv 0 1 0\nv 1 0 0\nf 1 2 -1').decode()}]}}
with tempfile.TemporaryDirectory() as d:
    path = os.path.join(d, 'p.reesaber')
    with zipfile.ZipFile(path, 'w') as z: z.writestr('preset.json', json.dumps(preset))
    p = c.Preset(path)
    c.write(p, os.path.join(d, 'p.bsm'))
    preset['Modules'][0]['Children'] = [clone]
    json.dump(preset, open(path, 'w'))
    try: c.Preset(path)
    except ValueError: pass
    else: raise AssertionError('a clone of its own parent must be refused')
found = {(mat[0], mat[2]): part for (hand, i), part in p.parts.items() for mat in [p.materials[i]]}
assert set(found) == {(c.GLOW, 1), (c.ADD, 0), (c.GLOW, 0), (c.MATTE, 0)}, found.keys()
assert near(found[c.GLOW, 1][4][0], (0.75, 0.75, 0.75, 1)) and near(found[c.ADD, 0][4][0], (0.25, 0.25, 0.25, 1)), 'saber colour with white in it'
assert near(found[c.GLOW, 0][4][0], (0.5, 0.5, 0.5, 1)), 'a fixed colour'
assert {q[2] for q in found[c.GLOW, 1][0]} >= {0, 1, 5, 6} and max(q[0] for q in found[c.MATTE, 0][0]) == 2 and not p.warn, 'clone, embedded model'
assert p.trail == 0

# effects
flat = lambda v: {'interpolationType': 1, 'controlPoints': [key(0, v)]}
trail = {'ModuleId': 'reezonate.simple-trail', 'Config': {'MeshSettings': {'TrailLength': 0.2}, 'LocalTransform': {'Position': dict(x=0, y=0, z=1)}, 'MaterialSettings': dict(
    trailType=1, offset=1, width=0.25, generalSettings=dict(blendingMode=0, renderQueue=2999), maskSettings=dict(
        lengthMappings=dict(colorOverValue=flat(dict(r=0, g=1, b=0, a=1)), alphaOverValue={'interpolationType': 1, 'controlPoints': [key(0, 1), key(1, 0)]}),
        drivers=[dict(valueType=4, increaseResistance=3, mappings=dict(valueTo=8, alphaOverValue={'interpolationType': 1, 'controlPoints': [key(0, 0), key(1, 1)]})), dict(valueType=0)]))}}
sparks = {'ModuleId': 'reezonate.sparks-vfx', 'Config': {'MeshSettings': dict(ParticlesCount=50), 'TriggerSettings': dict(type=1, percentage=0.5, period=0.1), 'SpawnSettings': dict(MinLifetime=0.25)}}
blurred = blade({**color(1, 0, 0, 1), 'blurFrames': 3})
with tempfile.TemporaryDirectory() as d:
    path = os.path.join(d, 'p.json')
    json.dump({'Modules': [trail, sparks, blurred]}, open(path, 'w'))
    p = c.Preset(path)
c.write(p, sys.argv[2])
got = [struct.unpack('<6I2f6f16f640f', f[:24 + 4 * 664]) for f in p.effects]
assert [g[0] for g in got] == [c.BLADE, c.SPARKS, c.BLADE] and [g[3] for g in got] == [2999, 3000, 2999] and got[1][4] == 1
assert near(got[0][6:14], (0.2, 0.25, 0, 0, 1.75, 0, 0, 2)) and near(got[0][30:35], (0, 1, 0, 0, 1)) and got[0][-1] == 0, 'trail'
assert near(got[2][6:14], (0.05, 0, 0, 0, 0, 0, 0, 1)) and near(got[2][30:35], (0, 0, 0, 1, 0.6)), 'blur'
assert struct.unpack('<I4f', p.effects[0][24 + 4 * 664:][:20]) == (c.SPEED, 0, 8, 3, 0) and got[0][5] == 1, 'driver'
assert near(struct.unpack('<14f', p.effects[1][-56:])[:5], (50, 0.5, 0.1, 0, 0.25)) and len({m[2] for m in p.materials[:3]}) == 3
# a VRM character: one triangle on every bone, arms out, palms down
names = ['hips', 'spine', 'chest', 'neck', 'head', 'leftShoulder', 'leftUpperArm', 'leftLowerArm', 'leftHand', 'rightShoulder', 'rightUpperArm', 'rightLowerArm', 'rightHand',
         'leftUpperLeg', 'leftLowerLeg', 'leftFoot', 'rightUpperLeg', 'rightLowerLeg', 'rightFoot']
parent = [None, 0, 1, 2, 3, 2, 5, 6, 7, 2, 9, 10, 11, 0, 13, 14, 0, 16, 17]
where = [(0, 1, 0), (0, 1.1, 0), (0, 1.25, 0), (0, 1.45, 0), (0, 1.55, 0)] + [(s * x, 1.4, 0) for s in (1, -1) for x in (0.05, 0.15, 0.42, 0.68)] + [(s * 0.1, y, 0) for s in (1, -1) for y in (0.92, 0.5, 0.08)]
nodes = [{'translation': [a - b for a, b in zip(where[i], where[parent[i]] if parent[i] is not None else (0, 0, 0))], 'children': [k for k, p in enumerate(parent) if p == i]} for i in range(19)]
n, views, blob = 57, [], b''
for data in (b''.join(struct.pack('<3f', w[0] + 0.01 * j, w[1] + 0.02 * (j == 1), w[2]) for w in where for j in range(3)), b''.join(bytes((i, 0, 0, 0)) for i in range(19) for _ in range(3)),
             struct.pack('<4f', 1, 0, 0, 0) * n, b''.join(struct.pack('<16f', 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, -w[0], -w[1], -w[2], 1) for w in where)):
    views.append({'buffer': 0, 'byteOffset': len(blob), 'byteLength': len(data)}); blob += data
kinds = ((5126, 'VEC3', n), (5121, 'VEC4', n), (5126, 'VEC4', n), (5126, 'MAT4', 19))
g = {'nodes': nodes + [{'mesh': 0, 'skin': 0}], 'accessors': [dict(bufferView=i, componentType=a, type=b, count=k) for i, (a, b, k) in enumerate(kinds)], 'bufferViews': views,
     'skins': [{'joints': list(range(19)), 'inverseBindMatrices': 3}], 'meshes': [{'primitives': [{'attributes': dict(POSITION=0, JOINTS_0=1, WEIGHTS_0=2)}]}],
     'extensions': {'VRMC_vrm': {'meta': {'name': 'test'}, 'humanoid': {'humanBones': {k: {'node': i} for i, k in enumerate(names)}}}}}
text = json.dumps(g).encode()
text += b' ' * (-len(text) % 4)
with tempfile.TemporaryDirectory() as d:
    path = os.path.join(d, 'p.vrm')
    open(path, 'wb').write(b'glTF' + struct.pack('<4I', 2, 0, len(text), 0x4E4F534A) + text + struct.pack('<2I', len(blob), 0x004E4942) + blob)
    p = c.Vrm(path)
rest = struct.unpack('<I57f21f', p.body)
assert rest[0] == 1 and near(rest[1 + 3 * c.HAND:4 + 3 * c.HAND], (-0.68, 1.4, 0)) and near(rest[1 + 3 * c.R_FOOT:4 + 3 * c.R_FOOT], (0.1, 0.08, 0)), 'the left hand is at -x in Unity'
assert sorted((hand, len(q[0])) for (hand, _), q in p.parts.items()) == [(0, 54), (1, 3)], 'only the head is hidden from the player'
assert {q[4:6] for q in p.parts[0, 0][4]} == {(b, 0) for b in range(19) if b != c.HEAD}
for turn in ((0, 0, 0, 1), (0.5, 0.5, 0.5, 0.5), (0.8, 0, 0.6, 0), (0, 0.6, 0, -0.8)):
    got = c.quat(c.turn(c.trs((0, 0, 0), turn, (2, 3, 4))))
    assert near(got, turn) or near(got, tuple(-x for x in turn)), turn
c.write(p, sys.argv[3])
print('convert: all good')

"""Small uncompressed UnityFS bundle made from scratch. No Unity installation or downloaded assets."""
from struct import pack


def serialize(fields):
    """Write a version 17 type tree and its object. Lists are homogeneous, tuples are map entries."""
    nodes, names, data = bytearray(), bytearray(), bytearray()

    def word(text):
        at = len(names)
        names.extend(text.encode() + b'\0')
        return at

    def put(name, value, level=0, describe=True):
        kind = {dict: 'Object', list: 'Array', tuple: 'pair', int: 'int', float: 'float', str: 'string', bytes: 'string'}[type(value)]
        if describe:
            size = 4 if kind in ('int', 'float') else -1
            nodes.extend(pack('<HBBIIiII', 1, level, 0, word(kind), word(name), size, 0, 0))
        if isinstance(value, list):
            put('size', len(value), level + 1, describe)
            for i, item in enumerate(value):
                put('data', item, level + 1, describe and i == 0)
        elif isinstance(value, (tuple, dict)):
            for key, item in (zip(('first', 'second'), value) if isinstance(value, tuple) else value.items()):
                put(key, item, level + 1, describe)
        elif isinstance(value, (str, bytes)):
            raw = value.encode() if isinstance(value, str) else value
            data.extend(pack('<I', len(raw)) + raw + bytes(-len(raw) % 4))
        else:
            data.extend(pack('<f' if kind == 'float' else '<i', value))

    put('Base', fields)
    return pack('<II', len(nodes) // 24, len(names)) + nodes + names, data


def bundle(objects):
    types, table, body = bytearray(), bytearray(), bytearray()
    for index, (path, (kind, fields)) in enumerate(objects.items()):
        tree, data = serialize(fields)
        types.extend(pack('<i', kind) + bytes(35 if kind == 114 else 19) + tree)
        table.extend(pack('<qIII', path, len(body), len(data), index))
        body.extend(data)
    meta = b'2019.4\0' + pack('<IBI', 5, 1, len(objects)) + types + pack('<I', len(objects))
    meta += bytes(-len(meta) % 4) + table
    start = 20 + len(meta)
    file = pack('>5I', len(meta), start + len(body), 17, start, 0) + meta + body
    info = bytes(16) + pack('>IIIHIQQI', 1, len(file), len(file), 0, 1, 0, len(file), 4) + b'CAB-test\0'
    head = b'UnityFS\0' + pack('>I', 6) + b'5.x.x\0' + b'2019.4\0'
    return head + pack('>QIII', len(head) + 20 + len(info) + len(file), len(info), len(info), 64) + info + file


def notes(shader=None, intensity=0., *, saber=False, quest=False, floats=(), diffuse='_Diff', colors=(), around=None, stage=None):
    def ref(path):
        return {'m_PathID': path}

    def game_object(name, *parts):
        return 1, {'m_Name': name, 'm_Component': [{'component': ref(p)} for p in parts]}

    names = ['NoteLeft', 'NoteRight', 'NoteDotLeft', 'NoteDotRight', 'BurstSliderHeadLeft', 'BurstSliderHeadRight',
             'BurstSliderLeft', 'BurstSliderRight', 'NoteBomb', 'Preview']
    if saber:
        names = ['LeftSaber', 'RightSaber']
    objects = {
        1: (142, {'m_Container': [('test', {'asset': ref(2)})], 'm_Name': 'test'}),
        2: game_object('_CustomNote', 3, 4),
        3: (4, {'m_Children': [ref(101 + 2 * i) for i in range(len(names))], 'm_GameObject': ref(2)}),
        4: (114, {'m_Script': ref(5), 'NoteName': 'Nine cubes', 'AuthorName': 'OrBeats', 'DisableBaseNoteArrows': 1,
                  'UsesNoteColor': 1, 'NoteColorStrength': 0.75}),
        5: (115, {'m_ClassName': 'NoteDescriptor'}),
        6: (33, {'m_Mesh': {'m_FileID': 1, 'm_PathID': 10202}}),  # Built-in cube.
        7: (23, {'m_Enabled': 1, 'm_Materials': [ref(8)]}),
        8: (21, {'m_SavedProperties': {'m_Floats': [('_Mode', 1.)], 'm_Colors': [('_Color', dict(r=1., g=1., b=1., a=1.))],
                                       'm_TexEnvs': [('_BaseMap', {'m_Texture': ref(9), 'm_Scale': dict(x=1., y=1.), 'm_Offset': dict(x=0., y=0.)})]}}),
        9: (28, {'m_Width': 2, 'm_Height': 1, 'm_TextureFormat': 4, 'image data': bytes([50, 60, 70, 255, 0, 0, 0, 0])}),
    }
    if saber:
        objects[2] = game_object('_CustomSaber', 3)
    if quest:
        objects[2] = game_object('_Whacker' if saber else '_Cyoob', 3)
        if not saber:
            names = ['LeftArrow', 'RightArrow', 'LeftDot', 'RightDot', 'LeftHead', 'RightHead', 'LeftLink', 'RightLink', 'Bomb']
            objects[3][1]['m_Children'] = [ref(21), ref(23), ref(117)]
            for path, group, first in [(20, 'Notes', 101), (22, 'Chains', 109)]:
                objects[path] = game_object(group, path + 1)
                objects[path + 1] = 4, {'m_GameObject': ref(path), 'm_Children': [ref(first + i * 2) for i in range(4)]}
    if shader:
        material = objects[8][1]
        material['m_Shader'] = ref(10)
        saved = material['m_SavedProperties']
        saved['m_Colors'].append((diffuse, dict(r=0.25, g=0.5, b=0.125, a=0.)))
        saved['m_Floats'].extend(floats)
        saved['m_Floats'].append(('_StarMapIntensity', intensity))
        saved['m_TexEnvs'][0] = ('_StarMapTex', saved['m_TexEnvs'][0][1])
        props = ['_Color', diffuse, '_StarMapIntensity', '_StarMapTex', '_Mode', *(name for name, _ in floats)]
        objects[10] = 48, {'m_ParsedForm': {'m_Name': shader, 'm_PropInfo': {'m_Props': [{'m_Name': p} for p in props]},
                                            'm_SubShaders': [{'m_Passes': [{'m_State': {'culling': {'val': 2.}}}]}]}}
    if around:  # A picture of the surroundings: six colours, one for each side.
        saved = objects[8][1]['m_SavedProperties']
        saved['m_Colors'].extend((name, dict(zip('rgba', value))) for name, value in colors)
        key = '_Cube' if diffuse == '_Diff' else '_CubeMap'
        saved['m_TexEnvs'].append((key, {'m_Texture': ref(11), 'm_Scale': dict(x=1., y=1.), 'm_Offset': dict(x=0., y=0.)}))
        objects[10][1]['m_ParsedForm']['m_PropInfo']['m_Props'].extend({'m_Name': n} for n in (key, *(name for name, _ in colors)))
        objects[11] = 89, {'m_Width': 1, 'm_Height': 1, 'm_TextureFormat': 4, 'image data': b''.join(bytes([*side, 255]) for side in around)}
    if stage:  # One cube with a material of this name.
        names = ['Floor']
        objects[2] = game_object('_CustomPlatform', 3)
        objects[3][1].update({'m_Children': [ref(101)], 'm_LocalRotation': dict(x=0., y=0., z=0., w=1.), 'm_LocalScale': dict(x=1., y=1., z=1.),
                          'm_LocalPosition': dict(x=0., y=0., z=0.)})
        objects[8][1]['m_Name'] = stage
    for i, name in enumerate(names):
        path = 100 + 2 * i
        objects[path] = game_object(name, path + 1, 6, 7)
        objects[path + 1] = 4, {'m_GameObject': ref(path), 'm_Children': [ref(0)], 'm_LocalRotation': dict(x=0., y=0., z=0., w=1.),
                                'm_LocalScale': dict(x=2., y=1., z=0.5), 'm_LocalPosition': dict(x=42., y=0., z=0.)}
    if stage:
        objects[100][1]['m_IsActive'] = 1
    return bundle(objects)

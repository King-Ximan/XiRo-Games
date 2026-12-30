"""Convert the rigged XiRo character (XiRo.glb) into the games' runtime file Assets/xiro.bin.

Usage: python tools/glb_to_xiro_bin.py Shared/Models/XiRo.glb XiWorld/Assets/xiro.bin

The GLB is Xi's approved "Guardian of Light" XiRo (Dec 30, 2026): skinned mesh "XiRo" on the
rig "XiRo_Rig" (bones Pelvis, Torso, Neck, Head, Shoulder_L/R, UpperArm_L/R, Forearm_L/R, Hand_L/R,
finger and thumb bones, Thigh_L/R, Shin_L/R, Foot_L/R, Toe_L/R). The mesh "Lantern" is left out:
the games put their own props in XiRo's hand.

Each triangle goes to one of the five parts the games move (body, left arm, right arm, left leg,
right leg) by the bone that moves it most. Pivots are the Pelvis, UpperArm and Thigh joints; the
hand points are the palms. Colours come from the GLB's materials, packed as flat tiles into one
small texture. Model space: metres, standing on y = 0, facing +Z, XiRo's left at +X.

Output (little endian), version 2, as read by Renderer::LoadRobot and the games' LoadRobot:
  char[4] 'XIRO', u32 version, u32 vertexCount, u32 indexCount,
  5 x (u32 start, u32 count)  index ranges: body, left arm, right arm, left leg, right leg
  5 x float3 pivots, 2 x float3 hands (left, right), u32 texWidth, u32 texHeight,
  vertexCount x (float3 pos, float3 normal, float2 uv), indexCount x u32, texWidth*texHeight x RGBA8
"""
import json, struct, sys
import numpy as np

COMP = {5120: np.int8, 5121: np.uint8, 5122: np.int16, 5123: np.uint16, 5125: np.uint32, 5126: np.float32}
NCOMP = {'SCALAR': 1, 'VEC2': 2, 'VEC3': 3, 'VEC4': 4, 'MAT4': 16}
TILE, GRID = 32, 4         # 4 x 4 tiles of 32 x 32 pixels: a 128 x 128 texture (mips stay clean)


def load_glb(path):
    d = open(path, 'rb').read()
    if d[:4] != b'glTF':
        raise ValueError('not a GLB file')
    off, chunks = 12, []
    while off + 8 <= len(d):
        l, t = struct.unpack('<II', d[off:off + 8])
        chunks.append(d[off + 8:off + 8 + l])
        off += 8 + l
    return json.loads(chunks[0]), (chunks[1] if len(chunks) > 1 else b'')


def accessor(j, b, i):
    a = j['accessors'][i]
    n = NCOMP[a['type']]
    dt = np.dtype(COMP[a['componentType']])
    bv = j['bufferViews'][a['bufferView']]
    base = bv.get('byteOffset', 0) + a.get('byteOffset', 0)
    stride = bv.get('byteStride', 0) or dt.itemsize * n
    raw = np.frombuffer(b, np.uint8, stride * (a['count'] - 1) + dt.itemsize * n, base)
    rows = np.lib.stride_tricks.as_strided(raw, (a['count'], dt.itemsize * n), (stride, 1)).copy()
    arr = rows.view(dt).reshape(a['count'], n)
    if a.get('normalized'):
        arr = arr.astype(np.float32) / np.iinfo(dt).max
    return arr


def to_srgb(c):
    c = np.clip(np.asarray(c, np.float64), 0, 1)
    return np.where(c <= 0.0031308, c * 12.92, 1.055 * c ** (1 / 2.4) - 0.055)


def bone_part(name):
    if name.endswith('_L') and not name.startswith(('Thigh', 'Shin', 'Foot', 'Toe')): return 1
    if name.endswith('_R') and not name.startswith(('Thigh', 'Shin', 'Foot', 'Toe')): return 2
    if name.endswith('_L'): return 3
    if name.endswith('_R'): return 4
    return 0


def main(src, dst):
    j, b = load_glb(src)
    nodes = j['nodes']
    skin = j['skins'][0]
    jnames = [nodes[n]['name'] for n in skin['joints']]
    ibm = accessor(j, b, skin['inverseBindMatrices']).reshape(-1, 4, 4).transpose(0, 2, 1)
    joint_pos = {jnames[k]: np.linalg.inv(ibm[k])[:3, 3] for k in range(len(jnames))}
    mesh_node = next(n for n in nodes if n.get('name') == 'XiRo' and 'mesh' in n)
    mesh = j['meshes'][mesh_node['mesh']]

    mats = j.get('materials', [])
    tex = np.zeros((GRID * TILE, GRID * TILE, 4), np.uint8)
    for mi, m in enumerate(mats[:GRID * GRID]):
        pbr = m.get('pbrMetallicRoughness', {})
        col = np.array(pbr.get('baseColorFactor', [1, 1, 1, 1])[:3])
        emit = np.array(m.get('emissiveFactor', [0, 0, 0]))
        strength = m.get('extensions', {}).get('KHR_materials_emissive_strength', {}).get('emissiveStrength', 1.0)
        if emit.max() > 0:   # glowing parts: brighter, as the games have no emission channel for XiRo
            col = np.clip(col + emit * min(strength, 2.0) * 0.35, 0, 1)
        r, c = divmod(mi, GRID)
        tex[r * TILE:(r + 1) * TILE, c * TILE:(c + 1) * TILE, :3] = np.round(to_srgb(col) * 255)
        tex[r * TILE:(r + 1) * TILE, c * TILE:(c + 1) * TILE, 3] = 255

    verts, parts = [], [[] for _ in range(5)]
    base = 0
    for prim in mesh['primitives']:
        at = prim['attributes']
        pos = accessor(j, b, at['POSITION']).astype(np.float32)
        nrm = accessor(j, b, at['NORMAL']).astype(np.float32)
        jt = accessor(j, b, at['JOINTS_0']).astype(np.int64)
        wt = accessor(j, b, at['WEIGHTS_0']).astype(np.float32)
        idx = accessor(j, b, prim['indices'])[:, 0].astype(np.int64).reshape(-1, 3)
        mi = prim.get('material', 0)
        r, c = divmod(mi, GRID)
        uv = np.tile([(c + 0.5) / GRID, (r + 0.5) / GRID], (len(pos), 1)).astype(np.float32)
        # which part each vertex belongs to: sum the weights per part
        pw = np.zeros((len(pos), 5), np.float32)
        for k in range(4):
            p = np.array([bone_part(jnames[x]) for x in jt[:, k]])
            np.add.at(pw, (np.arange(len(pos)), p), wt[:, k])
        vpart = pw.argmax(1)
        tri_part = np.array([np.bincount(vpart[t], minlength=5).argmax() for t in idx])
        for p in range(5):
            parts[p].append(idx[tri_part == p] + base)
        verts.append(np.hstack([pos, nrm, uv]))
        base += len(pos)

    V = np.vstack(verts).astype('<f4')
    ranges, I = [], []
    for p in range(5):
        a = np.concatenate(parts[p]).reshape(-1) if parts[p] else np.zeros(0, np.int64)
        ranges.append((sum(len(x) for x in I), len(a)))
        I.append(a)
    I = np.concatenate(I).astype('<u4')
    pivots = [joint_pos['Pelvis'], joint_pos['UpperArm_L'], joint_pos['UpperArm_R'], joint_pos['Thigh_L'], joint_pos['Thigh_R']]
    hands = []
    for s in ('L', 'R'):
        h = joint_pos[f'Hand_{s}'].copy(); h[1] -= 0.06   # the palm, below the wrist
        hands.append(h)

    out = bytearray(b'XIRO')
    out += struct.pack('<III', 2, len(V), len(I))
    for s0, n in ranges: out += struct.pack('<II', s0, n)
    for p in pivots + hands: out += struct.pack('<3f', *map(float, p))
    out += struct.pack('<II', tex.shape[1], tex.shape[0])
    out += V.tobytes() + I.tobytes() + tex.tobytes()
    open(dst, 'wb').write(out)
    print(f'{dst}: {len(V)} vertices, {len(I) // 3} triangles, parts {ranges}')
    print('pivots', np.round(pivots, 3).tolist(), 'hands', np.round(hands, 3).tolist())
    print('bounds', V[:, :3].min(0).round(3).tolist(), V[:, :3].max(0).round(3).tolist())


if __name__ == '__main__':
    main(sys.argv[1], sys.argv[2])

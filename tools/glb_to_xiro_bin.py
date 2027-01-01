"""Convert the rigged XiRo character (XiRo.glb) into the games' runtime file Assets/xiro.bin.

Usage: python tools/glb_to_xiro_bin.py Shared/Models/XiRo.glb XiWorld/Assets/xiro.bin [--skin]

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
TEX_TILE = 256             # with any textured material (the Guardian v2 cape and tabards): 4 x 4 tiles of 256 px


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


SKIN_DOC = """
With --skin, a SKIN chunk follows the texture, in the layout tools/rig_xiro.py writes for the older model:
  char[4] 'SKIN', u32 version 1, u32 boneCount 46, u32 vertexCount,
  46 x (i32 parent, float3 pivot, float3 axis, float fist, float open), 2 x float3 grip,
  vertexCount x (u8 bone0, u8 bone1, u8 0, u8 0, float weight of bone1)
The games' 46 bones: 0 pelvis, 1 torso, 2-3 left upper arm and forearm, 4-5 right, 6-7 left thigh and shin,
8-9 right, 10-11 hands, 12-13 feet, 14-15 toes, 16 + side*15 + finger*3 + segment (finger 0 the thumb).
The GLB's fingers have two segments, so the third is a short tip bone that moves nothing.
"""
FINGERS = ('Thumb', 'Index', 'Middle', 'Ring', 'Pinky')


def unit(v):
    v = np.asarray(v, np.float64); n = np.linalg.norm(v); return v / n if n > 1e-9 else v


def game_bone(name):
    """The games' bone for a GLB bone."""
    if name in ('Pelvis',): return 0
    if name in ('Torso', 'Neck', 'Head'): return 1
    s = 0 if name.endswith('_L') else 1
    base = name[:-2]
    table = {'Shoulder': 2 + 2 * s, 'UpperArm': 2 + 2 * s, 'Forearm': 3 + 2 * s, 'Thigh': 6 + 2 * s, 'Shin': 7 + 2 * s,
             'Hand': 10 + s, 'Foot': 12 + s, 'Toe': 14 + s}
    if base in table: return table[base]
    f = FINGERS.index(base[:-1]); k = int(base[-1]) - 1
    return 16 + s * 15 + f * 3 + k


ARM_ROOT = {1: 2, 2: 4, 3: 6, 4: 8}   # part -> its root bone


def game_part(bone):
    if bone in (2, 3, 10) or 16 <= bone < 31: return 1
    if bone in (4, 5, 11) or 31 <= bone < 46: return 2
    if bone in (6, 7, 12, 14): return 3
    if bone in (8, 9, 13, 15): return 4
    return 0


def skin_chunk(joint_pos, jnames, all_jt, all_wt, vpart_all):
    P = np.zeros((46, 3)); A = np.zeros((46, 3)); A[:, 0] = 1; F = np.zeros(46); O = np.zeros(46); par = np.full(46, -1)
    jp = joint_pos
    P[0], P[1] = jp['Pelvis'], jp['Torso']; par[1] = 0
    grip = np.zeros((2, 3))
    for s, sx, t in ((0, 1.0, 'L'), (1, -1.0, 'R')):
        up, fo, ha = 2 + 2 * s, 3 + 2 * s, 10 + s
        th, sh, ft, to = 6 + 2 * s, 7 + 2 * s, 12 + s, 14 + s
        P[up], P[fo], P[ha] = jp['UpperArm_' + t], jp['Forearm_' + t], jp['Hand_' + t]
        par[up], par[fo], par[ha] = 1, up, fo
        P[th], P[sh], P[ft], P[to] = jp['Thigh_' + t], jp['Shin_' + t], jp['Foot_' + t], jp['Toe_' + t]
        par[th], par[sh], par[ft], par[to] = 0, th, sh, ft
        palm = np.array([-sx, 0.0, 0.0])                  # the palms face the thighs
        A[ha] = unit(np.cross([0, -1, 0], palm))
        for f, fn in enumerate(FINGERS):
            j1, j2 = jp[f'{fn}1_{t}'], jp[f'{fn}2_{t}']
            d1 = unit(j2 - j1); tip = j2 + d1 * (0.03 if f == 0 else 0.035)
            joints = [j1, j2, j2 + d1 * 0.022]
            dirs = [d1, d1, d1]
            n = palm if f else unit(palm + np.array([0, 0, -1.0]))   # the thumb folds back across the palm
            fist = (0.9, 0.7, 0.4) if f == 0 else (1.45, 1.75, 0.9)
            for k in range(3):
                b = 16 + s * 15 + f * 3 + k
                P[b] = joints[k]; A[b] = unit(np.cross(dirs[k], n)); F[b] = fist[k]; O[b] = 0.15
                par[b] = ha if k == 0 else b - 1
        mcp = np.mean([jp[f'{fn}1_{t}'] for fn in FINGERS[1:]], 0)
        pip = np.mean([jp[f'{fn}2_{t}'] for fn in FINGERS[1:]], 0)
        grip[s] = mcp + 0.5 * (pip - mcp) + palm * 0.012 + np.array([0, 0.012, 0])
    out = bytearray(b'SKIN') + struct.pack('<III', 1, 46, len(all_jt))
    for b in range(46):
        out += struct.pack('<i', int(par[b])) + P[b].astype('<f4').tobytes() + unit(A[b]).astype('<f4').tobytes()
        out += struct.pack('<ff', float(F[b]), float(O[b]))
    out += grip.astype('<f4').tobytes()
    rec = np.zeros(len(all_jt), dtype=[('b', 'u1', 4), ('w', '<f4')])
    gmap = np.array([game_bone(n) for n in jnames])
    for v in range(len(all_jt)):
        part = int(vpart_all[v])
        acc = {}
        for k in range(4):
            w = float(all_wt[v, k])
            if w <= 0: continue
            g = int(gmap[all_jt[v, k]])
            if part and game_part(g) != part: g = ARM_ROOT[part]   # keep a limb's weights inside its part
            acc[g] = acc.get(g, 0.0) + w
        top = sorted(acc.items(), key=lambda kv: -kv[1])[:2] or [(ARM_ROOT.get(part, 0), 1.0)]
        if len(top) == 1: top.append(top[0])
        (b0, w0), (b1, w1) = top
        rec['b'][v, 0], rec['b'][v, 1] = b0, b1
        rec['w'][v] = w1 / (w0 + w1) if b1 != b0 else 0.0
    out += rec.tobytes()
    return bytes(out), P, grip


def main(src, dst, with_skin=False):
    j, b = load_glb(src)
    nodes = j['nodes']
    skin = j['skins'][0]
    jnames = [nodes[n]['name'] for n in skin['joints']]
    ibm = accessor(j, b, skin['inverseBindMatrices']).reshape(-1, 4, 4).transpose(0, 2, 1)
    joint_pos = {jnames[k]: np.linalg.inv(ibm[k])[:3, 3] for k in range(len(jnames))}
    mesh_node = next(n for n in nodes if n.get('name') == 'XiRo' and 'mesh' in n)
    mesh = j['meshes'][mesh_node['mesh']]

    mats = j.get('materials', [])
    # Jan 2027: a material with a base-colour texture (Guardian v2's embroidered cape and tabards) keeps it,
    # in a bigger atlas; every other material stays a flat colour tile as before.
    def mat_image(m):
        t = m.get('pbrMetallicRoughness', {}).get('baseColorTexture')
        if not t: return None
        src = j['textures'][t['index']].get('source')
        img = j['images'][src]
        if 'bufferView' not in img: return None
        bv = j['bufferViews'][img['bufferView']]
        from PIL import Image
        import io
        data = b[bv.get('byteOffset', 0):bv.get('byteOffset', 0) + bv['byteLength']]
        return Image.open(io.BytesIO(data)).convert('RGBA')
    images = {mi: mat_image(m) for mi, m in enumerate(mats[:GRID * GRID])}
    tile = TEX_TILE if any(v is not None for v in images.values()) else TILE
    tex = np.zeros((GRID * tile, GRID * tile, 4), np.uint8)
    for mi, m in enumerate(mats[:GRID * GRID]):
        r, c = divmod(mi, GRID)
        if images[mi] is not None:
            im = images[mi].resize((tile, tile))
            tex[r * tile:(r + 1) * tile, c * tile:(c + 1) * tile] = np.asarray(im)
            continue
        pbr = m.get('pbrMetallicRoughness', {})
        col = np.array(pbr.get('baseColorFactor', [1, 1, 1, 1])[:3])
        emit = np.array(m.get('emissiveFactor', [0, 0, 0]))
        strength = m.get('extensions', {}).get('KHR_materials_emissive_strength', {}).get('emissiveStrength', 1.0)
        if emit.max() > 0:   # glowing parts: brighter, as the games have no emission channel for XiRo
            col = np.clip(col + emit * min(strength, 2.0) * 0.35, 0, 1)
        tex[r * tile:(r + 1) * tile, c * tile:(c + 1) * tile, :3] = np.round(to_srgb(col) * 255)
        tex[r * tile:(r + 1) * tile, c * tile:(c + 1) * tile, 3] = 255

    verts, parts = [], [[] for _ in range(5)]
    all_jt, all_wt, all_vp = [], [], []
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
        if images.get(mi) is not None and 'TEXCOORD_0' in at:
            # the material's own texture, squeezed into its tile (a pixel's margin so mips don't bleed)
            src_uv = np.clip(accessor(j, b, at['TEXCOORD_0']).astype(np.float32), 0.0, 1.0)
            inset = 2.0 / tile
            uv = np.stack([(c + inset + src_uv[:, 0] * (1 - 2 * inset)) / GRID,
                           (r + inset + src_uv[:, 1] * (1 - 2 * inset)) / GRID], 1).astype(np.float32)
        else:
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
        all_jt.append(jt); all_wt.append(wt); all_vp.append(vpart)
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
    if with_skin:
        chunk, P, grip = skin_chunk(joint_pos, jnames, np.vstack(all_jt), np.vstack(all_wt), np.concatenate(all_vp))
        out += chunk
        print('skin: 46 joints, grip', np.round(grip, 3).tolist())
    open(dst, 'wb').write(out)
    print(f'{dst}: {len(V)} vertices, {len(I) // 3} triangles, parts {ranges}')
    print('pivots', np.round(pivots, 3).tolist(), 'hands', np.round(hands, 3).tolist())
    print('bounds', V[:, :3].min(0).round(3).tolist(), V[:, :3].max(0).round(3).tolist())


if __name__ == '__main__':
    main(sys.argv[1], sys.argv[2], '--skin' in sys.argv[3:])

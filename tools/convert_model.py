"""Convert Xi's Tripo (or any) GLB models into XiRo: Sentinel's runtime format (.xmdl).

Usage: python tools/convert_model.py Sentinel/Models Sentinel/Assets/Models

Each GLB in the input folder is matched to a game model by its file name (case, spaces, dashes
and underscores ignored):
    armblaster, energyrifle, sword, ninjastar, drone, sentry, crusher, warden, relay
(a few other spellings work too, see NAMES). Unknown names are skipped with a note.

Optional: Sentinel/Models/turn.txt with lines like "drone 90" turns a model about the vertical
axis (degrees) before it is saved, for models that don't face +Z.

What is kept: every triangle mesh in the scene (node transforms applied), normals (computed if
missing), the first UV set and the base-colour textures (packed into one texture; colour-only
materials become flat tiles). Draco-compressed meshes can't be read; such a file is skipped and
the game keeps its placeholder for that model.

Output (little endian):
  char[4] 'XMDL', u32 version (1), u32 vertexCount, u32 indexCount,
  float3 boundsMin, float3 boundsMax, u32 texWidth, u32 texHeight,
  vertexCount x (float3 pos, float3 normal, float2 uv), indexCount x u32, texWidth*texHeight x RGBA8
Model space: metres as authored, standing on y = 0, centred on x and z, facing +Z.
"""
import io, json, math, os, re, struct, sys
import numpy as np
from PIL import Image

NAMES = {
    'armblaster': 'armblaster', 'blaster': 'armblaster', 'armcannon': 'armblaster',
    'energyrifle': 'energyrifle', 'rifle': 'energyrifle',
    'sword': 'sword', 'katana': 'sword', 'blade': 'sword',
    'ninjastar': 'ninjastar', 'star': 'ninjastar', 'shuriken': 'ninjastar', 'ninjastars': 'ninjastar',
    'drone': 'drone', 'hoverdrone': 'drone', 'enemydrone': 'drone',
    'sentry': 'sentry', 'sentryrobot': 'sentry', 'robot': 'sentry', 'sentrywalker': 'sentry',
    'crusher': 'crusher', 'brute': 'crusher',
    'warden': 'warden', 'boss': 'warden', 'mech': 'warden',
    'relay': 'relay', 'jammer': 'relay', 'jammerrelay': 'relay',
}

MAX_TEX = 2048
COMP = {5120: np.int8, 5121: np.uint8, 5122: np.int16, 5123: np.uint16, 5125: np.uint32, 5126: np.float32}
NCOMP = {'SCALAR': 1, 'VEC2': 2, 'VEC3': 3, 'VEC4': 4, 'MAT4': 16}


def load_glb(path):
    d = open(path, 'rb').read()
    if d[:4] != b'glTF':
        raise ValueError('not a GLB file')
    off, chunks = 12, []
    while off + 8 <= len(d):
        l, t = struct.unpack('<II', d[off:off + 8])
        chunks.append((t, d[off + 8:off + 8 + l]))
        off += 8 + l
    j = json.loads(chunks[0][1])
    b = chunks[1][1] if len(chunks) > 1 else b''
    return j, b


def accessor(j, b, i):
    a = j['accessors'][i]
    n = NCOMP[a['type']]
    dt = np.dtype(COMP[a['componentType']])
    count = a['count']
    if 'bufferView' not in a:
        return np.zeros((count, n) if n > 1 else count, np.float32)
    bv = j['bufferViews'][a['bufferView']]
    base = bv.get('byteOffset', 0) + a.get('byteOffset', 0)
    stride = bv.get('byteStride', 0) or dt.itemsize * n
    raw = np.frombuffer(b, dtype=np.uint8, count=stride * (count - 1) + dt.itemsize * n, offset=base)
    rows = np.lib.stride_tricks.as_strided(raw, shape=(count, dt.itemsize * n), strides=(stride, 1)).copy()
    arr = rows.view(dt).reshape(count, n)
    if a.get('normalized'):
        info = np.iinfo(dt)
        arr = np.maximum(arr.astype(np.float32) / info.max, -1.0)
    return arr if n > 1 else arr[:, 0]


def node_matrix(n):
    if 'matrix' in n:
        return np.array(n['matrix'], np.float64).reshape(4, 4).T
    t = n.get('translation', [0, 0, 0])
    r = n.get('rotation', [0, 0, 0, 1])
    s = n.get('scale', [1, 1, 1])
    x, y, z, w = r
    rot = np.array([
        [1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)],
        [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
        [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]])
    m = np.eye(4)
    m[:3, :3] = rot * np.array(s)[None, :]
    m[:3, 3] = t
    return m


def image_of(j, b, tex_index):
    tex = j['textures'][tex_index]
    src = tex.get('source')
    ext = tex.get('extensions', {})
    for k in ('EXT_texture_webp', 'KHR_texture_basisu', 'MSFT_texture_dds'):
        if k in ext and src is None:
            src = ext[k].get('source')
    if src is None:
        return None
    img = j['images'][src]
    if 'bufferView' not in img:
        return None
    bv = j['bufferViews'][img['bufferView']]
    o = bv.get('byteOffset', 0)
    try:
        return Image.open(io.BytesIO(b[o:o + bv['byteLength']])).convert('RGBA')
    except Exception:
        return None


def convert(src, dst, turn_deg=0.0):
    j, b = load_glb(src)
    if 'KHR_draco_mesh_compression' in j.get('extensionsRequired', []) + j.get('extensionsUsed', []):
        raise ValueError('Draco-compressed (export without Draco compression)')
    scene = j.get('scenes', [{}])[j.get('scene', 0)] if j.get('scenes') else {'nodes': list(range(len(j.get('nodes', []))))}

    prims = []   # (P, N, UV, I, material index)
    def walk(ni, parent):
        n = j['nodes'][ni]
        m = parent @ node_matrix(n)
        if 'mesh' in n:
            for p in j['meshes'][n['mesh']]['primitives']:
                if p.get('mode', 4) != 4 or 'POSITION' not in p['attributes']:
                    continue
                P = accessor(j, b, p['attributes']['POSITION']).astype(np.float64)
                P = (np.c_[P, np.ones(len(P))] @ m.T)[:, :3]
                nm = np.linalg.inv(m[:3, :3]).T
                if 'NORMAL' in p['attributes']:
                    N = accessor(j, b, p['attributes']['NORMAL']).astype(np.float64) @ nm.T
                else:
                    N = None
                UV = accessor(j, b, p['attributes']['TEXCOORD_0']).astype(np.float32) if 'TEXCOORD_0' in p['attributes'] else np.zeros((len(P), 2), np.float32)
                I = accessor(j, b, p['indices']).astype(np.uint32) if 'indices' in p else np.arange(len(P), dtype=np.uint32)
                if np.linalg.det(m[:3, :3]) < 0:
                    I = I.reshape(-1, 3)[:, ::-1].reshape(-1)
                prims.append([P, N, UV, I, p.get('material')])
        for c in n.get('children', []):
            walk(c, m)
    for ni in scene.get('nodes', []):
        walk(ni, np.eye(4))
    if not prims:
        raise ValueError('no triangle meshes found')

    # Textures: one tile per material, stacked into one texture.
    tiles, tile_of = [], {}
    for pr in prims:
        mi = pr[4]
        if mi in tile_of:
            continue
        mat = j['materials'][mi] if mi is not None and 'materials' in j else {}
        pbr = mat.get('pbrMetallicRoughness', {})
        factor = pbr.get('baseColorFactor', [1, 1, 1, 1])
        img = None
        if 'baseColorTexture' in pbr:
            img = image_of(j, b, pbr['baseColorTexture']['index'])
        if img is None:
            img = Image.new('RGBA', (16, 16), tuple(int(max(0, min(1, c)) * 255) for c in factor))
        elif any(abs(c - 1.0) > 1e-3 for c in factor[:3]):
            a = np.asarray(img).astype(np.float32)
            a[..., :3] *= np.array(factor[:3], np.float32)
            img = Image.fromarray(np.clip(a, 0, 255).astype(np.uint8), 'RGBA')
        tile_of[mi] = len(tiles)
        tiles.append(img)
    if len(tiles) == 1:
        tex = tiles[0]
        if max(tex.size) > MAX_TEX:
            k = MAX_TEX / max(tex.size)
            tex = tex.resize((max(1, int(tex.size[0] * k)), max(1, int(tex.size[1] * k))), Image.LANCZOS)
        rects = [(0.0, 0.0, 1.0, 1.0)]
    else:
        width = 1024 if len(tiles) <= 4 else 512
        heights = [max(16, int(t.size[1] * width / t.size[0])) for t in tiles]
        total = sum(heights)
        if total > 4096:
            k = 4096 / total
            heights = [max(8, int(h * k)) for h in heights]
            total = sum(heights)
        tex = Image.new('RGBA', (width, total))
        rects, y = [], 0
        for t, h in zip(tiles, heights):
            tex.paste(t.resize((width, h), Image.LANCZOS), (0, y))
            rects.append((0.0, y / total, 1.0, h / total))
            y += h

    Ps, Ns, UVs, Is, base = [], [], [], [], 0
    for P, N, UV, I, mi in prims:
        if N is None:
            N = np.zeros_like(P)
            tri = I.reshape(-1, 3)
            fn = np.cross(P[tri[:, 1]] - P[tri[:, 0]], P[tri[:, 2]] - P[tri[:, 0]])
            for k in range(3):
                np.add.at(N, tri[:, k], fn)
        N = N / np.maximum(np.linalg.norm(N, axis=1, keepdims=True), 1e-9)
        x0, y0, w, h = rects[tile_of[mi]]
        uv = UV.copy()
        if len(tiles) > 1:
            uv = np.clip(uv, 0.0, 1.0)
            uv[:, 0] = x0 + uv[:, 0] * w
            uv[:, 1] = y0 + uv[:, 1] * h
        Ps.append(P); Ns.append(N); UVs.append(uv); Is.append(I + base)
        base += len(P)
    P = np.concatenate(Ps); N = np.concatenate(Ns); UV = np.concatenate(UVs); I = np.concatenate(Is)

    if turn_deg:
        a = math.radians(turn_deg)
        r = np.array([[math.cos(a), 0, math.sin(a)], [0, 1, 0], [-math.sin(a), 0, math.cos(a)]])
        P = P @ r.T
        N = N @ r.T
    lo, hi = P.min(0), P.max(0)
    P = P - np.array([(lo[0] + hi[0]) / 2, lo[1], (lo[2] + hi[2]) / 2])
    lo, hi = P.min(0), P.max(0)

    pix = np.asarray(tex.convert('RGBA'), np.uint8)
    os.makedirs(os.path.dirname(dst) or '.', exist_ok=True)
    with open(dst, 'wb') as f:
        f.write(b'XMDL')
        f.write(struct.pack('<III', 1, len(P), len(I)))
        f.write(struct.pack('<6f', *lo.tolist(), *hi.tolist()))
        f.write(struct.pack('<II', pix.shape[1], pix.shape[0]))
        v = np.zeros((len(P), 8), np.float32)
        v[:, 0:3] = P; v[:, 3:6] = N; v[:, 6:8] = UV
        f.write(v.tobytes())
        f.write(I.astype(np.uint32).tobytes())
        f.write(pix.tobytes())
    return len(I) // 3, pix.shape[1], pix.shape[0], hi - lo


def main():
    src_dir, dst_dir = sys.argv[1], sys.argv[2]
    turns = {}
    tp = os.path.join(src_dir, 'turn.txt')
    if os.path.exists(tp):
        for line in open(tp, encoding='utf-8'):
            parts = line.split()
            if len(parts) == 2:
                key = NAMES.get(re.sub(r'[^a-z0-9]', '', parts[0].lower()))
                if key:
                    turns[key] = float(parts[1])
    done = 0
    for name in sorted(os.listdir(src_dir)):
        if not name.lower().endswith('.glb'):
            continue
        key = NAMES.get(re.sub(r'[^a-z0-9]', '', os.path.splitext(name)[0].lower()))
        if not key:
            print(f'skipped {name}: the name does not match a game model (see tools/convert_model.py)')
            continue
        try:
            tris, tw, th, size = convert(os.path.join(src_dir, name), os.path.join(dst_dir, key + '.xmdl'), turns.get(key, 0.0))
            print(f'{name} -> {key}.xmdl: {tris} triangles, texture {tw}x{th}, size {size[0]:.2f} x {size[1]:.2f} x {size[2]:.2f}')
            done += 1
        except Exception as e:
            print(f'skipped {name}: {e}')
    print(f'{done} model(s) converted')


if __name__ == '__main__':
    main()

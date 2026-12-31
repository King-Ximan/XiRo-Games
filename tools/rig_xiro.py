"""Rig XiRo's hands, fingers and feet (XiWorld 1.42).

Usage: python tools/rig_xiro.py XiWorld/Assets/xiro.bin [out_dir]

Reads the XiRo model (Assets/xiro.bin, version 2, see convert_glb.py), works out a full skeleton
from its shape and writes the skin back into the same file:

  * Arm and leg parts are fixed first: small pieces of the thigh that the original converter put
    in the arm parts go back to the legs (the same fix Lantern makes when it loads the model).
  * Joints are measured on the model: elbow, wrist, knee, ankle and the ball of the foot, and on
    each hand a thumb and four fingers with three segments each.
  * Every arm and leg vertex gets one or two bones and a blend weight, blended over a short band
    at each joint so the shells bend cleanly.

The file keeps its version-2 layout (Lantern, Sentinel and Redline read it unchanged). The skin
is appended after the texture as one extra chunk, which older readers ignore:

  char[4] 'SKIN', u32 version (1), u32 boneCount, u32 vertexCount
  boneCount x (i32 parent, float3 pivot, float3 axis, float fist, float open)
                                                         pivot = joint in model space (metres),
                                                         axis = bend axis (unit), positive angle curls
                                                         fingers toward the palm, flexes the wrist toward
                                                         the palm, tips the foot's toes down;
                                                         fist / open = a finger joint's angle (radians) at
                                                         curl 1 (closed fist) and curl -1 (straight)
  2 x float3 grip                                        left and right grip point (inside the closed fist)
  vertexCount x (u8 bone0, u8 bone1, u8 0, u8 0, float weight of bone1)
                                                         limb vertices; 255,255 = body vertex (no record)

Bone order: 0 pelvis, 1 torso, 2 upper arm L, 3 forearm L, 4 upper arm R, 5 forearm R, 6 thigh L,
7 shin L, 8 thigh R, 9 shin R, 10 hand L, 11 hand R, 12 foot L, 13 foot R, 14 toes L, 15 toes R,
16 + side*15 + finger*3 + segment for the fingers (finger 0 thumb, 1 index, 2 middle, 3 ring,
4 little; segment 0 nearest the palm).

When out_dir is given it also writes previews (rig-*.png) and the rigged model XiRo-rigged.glb
(skeleton, skin and a few poses as animations: Fist, Grip, Open hand, Walk) for Blender or the
key art. Needs numpy, scipy and Pillow.
"""
import io, json, os, struct, sys
import numpy as np
import scipy.sparse as sp
from scipy.sparse.csgraph import connected_components, dijkstra, shortest_path
from PIL import Image

PART_BODY, PART_LARM, PART_RARM, PART_LLEG, PART_RLEG = range(5)
BONE_PELVIS, BONE_TORSO = 0, 1
BONE_UPPER = (2, 4); BONE_FORE = (3, 5); BONE_THIGH = (6, 8); BONE_SHIN = (7, 9)
BONE_HAND = (10, 11); BONE_FOOT = (12, 13); BONE_TOES = (14, 15)
def BONE_FINGER(side, finger, seg): return 16 + side * 15 + finger * 3 + seg
BONE_COUNT = 46
FINGER_NAMES = ('Thumb', 'Index', 'Middle', 'Ring', 'Little')
FIST_FINGER = (1.45, 1.65, 1.1)   # a closed fist: knuckle, middle and end joints, from straight (radians)
FIST_THUMB = (0.45, 0.65, 0.8)    # the thumb folding over the fingers


# ------------------------------------------------------------------ file
def read_bin(path):
    d = open(path, 'rb').read()
    assert d[:4] == b'XIRO', 'not a XiRo model'
    ver, vc, ic = struct.unpack_from('<III', d, 4); o = 16
    assert ver == 2, 'expected version 2'
    parts = [list(struct.unpack_from('<II', d, o + 8 * i)) for i in range(5)]; o += 40
    piv = np.frombuffer(d, np.float32, 15, o).reshape(5, 3).copy(); o += 60
    hands = np.frombuffer(d, np.float32, 6, o).reshape(2, 3).copy(); o += 24
    tw, th = struct.unpack_from('<II', d, o); o += 8
    V = np.frombuffer(d, np.float32, vc * 8, o).reshape(vc, 8).copy(); o += vc * 32
    I = np.frombuffer(d, np.uint32, ic, o).copy(); o += ic * 4
    tex = np.frombuffer(d, np.uint8, tw * th * 4, o).reshape(th, tw, 4).copy(); o += tw * th * 4
    return dict(parts=parts, piv=piv, hands=hands, V=V, I=I, tex=tex, tail=d[o:])


def write_bin(path, m, skin_chunk):
    V, I, tex = m['V'], m['I'], m['tex']
    with open(path, 'wb') as f:
        f.write(b'XIRO'); f.write(struct.pack('<III', 2, len(V), len(I)))
        for s, c in m['parts']: f.write(struct.pack('<II', s, c))
        f.write(m['piv'].astype(np.float32).tobytes()); f.write(m['hands'].astype(np.float32).tobytes())
        f.write(struct.pack('<II', tex.shape[1], tex.shape[0]))
        f.write(V.astype(np.float32).tobytes()); f.write(I.astype(np.uint32).tobytes()); f.write(tex.tobytes())
        f.write(skin_chunk)


# ------------------------------------------------------------------ helpers
def smooth(a, b, x):
    t = np.clip((x - a) / (b - a), 0.0, 1.0)
    return t * t * (3.0 - 2.0 * t)


def unit(v):
    v = np.asarray(v, np.float64); n = np.linalg.norm(v)
    return v / n if n > 1e-12 else v


def rot(axis, angle):
    """Right-handed rotation matrix (column vectors), the same as XMMatrixRotationAxis."""
    a = unit(axis); x, y, z = a; c, s = np.cos(angle), np.sin(angle); C = 1 - c
    return np.array([[c + x * x * C, x * y * C - z * s, x * z * C + y * s],
                     [y * x * C + z * s, c + y * y * C, y * z * C - x * s],
                     [z * x * C - y * s, z * y * C + x * s, c + z * z * C]])


def about(p, R):
    """4x4 (column vectors) rotating by R about point p."""
    M = np.eye(4); M[:3, :3] = R; M[:3, 3] = p - R @ p
    return M


# ------------------------------------------------------------------ the mesh
class Mesh:
    def __init__(self, m):
        self.m = m
        P = m['V'][:, :3].astype(np.float64)
        key = np.round(P * 1e4).astype(np.int64)
        _, first, inv = np.unique(key, axis=0, return_index=True, return_inverse=True)
        self.P, self.inv, self.WP = P, inv.ravel(), P[first]
        self.W = len(first)
        I = m['I'].astype(np.int64)
        self.T = self.inv[I.reshape(-1, 3)]
        E = np.vstack([self.T[:, [0, 1]], self.T[:, [1, 2]], self.T[:, [2, 0]]])
        E = np.unique(np.sort(E, 1), axis=0); E = E[E[:, 0] != E[:, 1]]
        self.E = E
        G = sp.coo_matrix((np.ones(len(E)), (E[:, 0], E[:, 1])), shape=(self.W, self.W)).tocsr()
        n, self.comp = connected_components(G, directed=False)
        self.main = np.argmax(np.bincount(self.comp))

    def graph(self, mask):
        e = self.E[mask[self.E[:, 0]] & mask[self.E[:, 1]]]
        L = np.linalg.norm(self.WP[e[:, 0]] - self.WP[e[:, 1]], axis=1) + 1e-9
        G = sp.coo_matrix((L, (e[:, 0], e[:, 1])), shape=(self.W, self.W)).tocsr()
        return G + G.T


def fix_parts(m, mesh):
    """Small pieces of an arm part joined to the body only through a leg go back to that leg."""
    I = m['I'].astype(np.int64); inv = mesh.inv
    tris = [I[s:s + c].reshape(-1, 3) for s, c in m['parts']]
    used = np.zeros((mesh.W, 5), bool)
    for p in range(5): used[inv[tris[p]].ravel(), p] = True
    for side in range(2):
        arm, leg = PART_LARM + side, PART_LLEG + side
        at = inv[tris[arm]]
        e = np.vstack([at[:, [0, 1]], at[:, [1, 2]]])
        G = sp.coo_matrix((np.ones(len(e)), (e[:, 0], e[:, 1])), shape=(mesh.W, mesh.W))
        _, lab = connected_components(G, directed=False)
        tl = lab[at[:, 0]]
        size = np.bincount(tl, minlength=lab.max() + 1)
        touches = np.zeros(lab.max() + 1, bool)
        for j in range(3): np.logical_or.at(touches, tl, used[at[:, j], leg])
        patch = touches[tl] & (size[tl] * 20 < len(at))
        if patch.any():
            print(f'  {patch.sum()} thigh triangles moved from arm {side} to leg {side}')
            tris[leg] = np.vstack([tris[leg], tris[arm][patch]]); tris[arm] = tris[arm][~patch]
    idx, start = [], 0
    for p in range(5):
        m['parts'][p] = [start * 3, len(tris[p]) * 3]; start += len(tris[p]); idx.append(tris[p].ravel())
    m['I'] = np.concatenate(idx).astype(np.uint32)
    I = m['I'].astype(np.int64)
    mesh.T = inv[I.reshape(-1, 3)]


# ------------------------------------------------------------------ joints
def slice_centre(Q, y0, y1):
    s = Q[(Q[:, 1] >= y0) & (Q[:, 1] < y1)]
    return np.array([(s[:, 0].min() + s[:, 0].max()) / 2, (y0 + y1) / 2, (s[:, 2].min() + s[:, 2].max()) / 2])


def disc_centre(Q, sx, y0, y1):
    """Centre of the round joint cover on the outside of a knee or ankle."""
    s = Q[(Q[:, 1] >= y0) & (Q[:, 1] < y1)]
    out = s[s[:, 0] * sx > (s[:, 0] * sx).max() - 0.012]
    return np.array([(s[:, 0].min() + s[:, 0].max()) / 2, (out[:, 1].min() + out[:, 1].max()) / 2,
                     (out[:, 2].min() + out[:, 2].max()) / 2])


class Rig:
    def __init__(self, m, mesh):
        self.m, self.mesh = m, mesh
        W = mesh.W
        # Which limb part each welded vertex belongs to.
        self.limb = np.full(W, -1)
        inv, I = mesh.inv, m['I'].astype(np.int64)
        for p in range(1, 5):
            s, c = m['parts'][p]
            self.limb[inv[I[s:s + c]]] = p
        self.bone0 = np.full(W, 255); self.bone1 = np.full(W, 255); self.w = np.zeros(W)
        self.pivot = np.zeros((BONE_COUNT, 3)); self.axis = np.zeros((BONE_COUNT, 3)); self.axis[:, 0] = 1
        self.parent = np.full(BONE_COUNT, -1)
        self.grip = np.zeros((2, 3))
        self.fist = np.zeros(BONE_COUNT); self.open = np.zeros(BONE_COUNT)   # finger angles at curl 1 and -1
        self.labels = {}

    def set(self, mask, b0, b1=None, w=None):
        self.bone0[mask] = b0
        self.bone1[mask] = b0 if b1 is None else b1
        self.w[mask] = 0.0 if w is None else w

    def build(self):
        m, mesh = self.m, self.mesh
        WP = mesh.WP
        piv = m['piv'].astype(np.float64)
        self.pivot[BONE_PELVIS] = 0; self.pivot[BONE_TORSO] = piv[PART_BODY] + [0, 0.1, 0]
        self.parent[BONE_TORSO] = BONE_PELVIS
        for side in range(2):
            sx = 1.0 if side == 0 else -1.0
            self.arm(side, sx, piv[PART_LARM + side])
            self.leg(side, sx, piv[PART_LLEG + side])
        self.floaters()

    # ---------------------------------------------------------- arm, hand and fingers
    def arm(self, side, sx, shoulder):
        mesh, WP = self.mesh, self.mesh.WP
        part = PART_LARM + side
        A = self.limb == part
        Q = WP[A & (mesh.comp == mesh.main)]
        elbow = slice_centre(Q, 1.245, 1.275)
        wrist = slice_centre(Q, 0.935, 0.955)
        up, fo, ha = BONE_UPPER[side], BONE_FORE[side], BONE_HAND[side]
        self.pivot[up], self.pivot[fo], self.pivot[ha] = shoulder, elbow, wrist
        self.parent[up], self.parent[fo], self.parent[ha] = BONE_TORSO, up, fo
        palm = np.array([-sx, 0.0, 0.0])                       # the palms face the thighs
        self.axis[ha] = unit(np.cross([0, -1, 0], palm))       # flexes the hand toward the palm
        print(f'  arm {side}: shoulder {shoulder.round(3)} elbow {elbow.round(3)} wrist {wrist.round(3)}')

        y = WP[:, 1]
        # Upper arm / forearm by height, blended over 5 cm around the elbow.
        wf = smooth(elbow[1] + 0.025, elbow[1] - 0.025, y)
        self.set(A, up, fo, wf[A])
        # Forearm / hand at the wrist, blended over 2 cm.
        H = A & (y < wrist[1] + 0.01)
        self.set(H, fo, ha, smooth(wrist[1] + 0.01, wrist[1] - 0.01, y[H]))

        # ----- the fingers
        main = mesh.comp == mesh.main
        hand = A & main & (y < wrist[1] + 0.004) & (y > 0.70)
        G = mesh.graph(hand)
        src = np.nonzero(hand & (y > wrist[1] - 0.004))[0]
        d = dijkstra(G, indices=src, min_only=True)
        hand &= np.isfinite(d)
        tips, pers, region = self.persistence(d, hand)
        # The thumb: the finger that leaves the hand first (nearest the wrist).
        cand = [t for t in tips[:8] if t in region]
        thumb = min(cand[:6], key=lambda t: region[t][0])
        knuckle_y = 0.826
        # Fingertips: curled toward the palm, below the knuckles, one per finger, front to back.
        ftips = []
        for t in tips:
            if t == thumb or WP[t, 1] > knuckle_y - 0.03: continue
            if WP[t, 0] * sx > 0.345: continue                      # bumps on the back of the fingers
            if any(abs(WP[t, 2] - WP[u, 2]) < 0.012 for u in ftips): continue
            ftips.append(t)
            if len(ftips) == 4: break
        assert len(ftips) == 4, 'expected four fingertips'
        ftips.sort(key=lambda t: -WP[t, 2])                         # index at the front, little finger at the back
        print(f'  hand {side}: thumb tip {WP[thumb].round(3)}, finger tips', [WP[t].round(3).tolist() for t in ftips])

        # Four fingers: below the knuckles, each vertex to the nearest finger centre line, refined twice.
        F = hand & (y < knuckle_y)
        thumbset = np.zeros(mesh.W, bool); thumbset[region[thumb][1]] = True
        F &= ~thumbset
        paths = []
        for t in ftips:
            dist_t, pred = dijkstra(G, indices=int(t), return_predecessors=True)
            ring = np.nonzero(hand & (y > knuckle_y) & (y < knuckle_y + 0.012) & np.isfinite(dist_t))[0]
            v = ring[np.argmin(dist_t[ring])]
            path = [v]
            while pred[v] >= 0:
                v = pred[v]; path.append(v)
            paths.append(np.array(path))    # from the knuckles to the tip
        # Each vertex goes to the finger whose tip path is nearest over the surface (fingers only touch
        # at small welds), then each finger's centre line is the middle of rings of equal distance from its tip.
        GF = mesh.graph(F)
        fv = np.nonzero(F)[0]
        dist = np.stack([dijkstra(GF, indices=[int(v) for v in pth if F[v]] or [int(t)], min_only=True)[fv]
                         for pth, t in zip(paths, ftips)], 1)
        lab = np.argmin(dist, 1)
        lines = []
        for k in range(4):
            mem = fv[lab == k]
            sub = np.zeros(mesh.W, bool); sub[mem] = True
            g = dijkstra(mesh.graph(sub), indices=int(ftips[k]), min_only=True)[mem]
            ok = np.isfinite(g); mem, g = mem[ok], g[ok]
            lines.append(centre_line_geo(WP[mem], g, WP[ftips[k]], knuckle_y))
        n_palm = palm
        for k in range(4):
            mem = fv[lab == k]
            self.finger(side, k + 1, mem, lines[k], WP[ftips[k]], n_palm, wrist)
        # The thumb: its own region, centre line from its base to its tip.
        mem = region[thumb][1]
        mem = mem[hand[mem]]
        line = centre_line_by(WP[mem], d[mem], WP[thumb])
        # The thumb folds over the middle of the curled fingers, on the palm side.
        pips = np.mean([self.pivot[BONE_FINGER(side, f, 1)] for f in range(1, 5)], 0)
        fold_to = pips + n_palm * 0.012 + np.array([0, 0.01, 0])
        n_thumb = unit(fold_to - line[0])
        self.finger(side, 0, mem, line, WP[thumb], n_thumb, wrist)
        rest_dir = unit(WP[thumb] - line[0])
        fold = np.arccos(np.clip(np.dot(rest_dir, n_thumb), -1, 1))
        b = BONE_FINGER(side, 0, 0)
        self.fist[b], self.fist[b + 1], self.fist[b + 2] = 0.8 * fold, 0.35, 0.55
        print(f'    thumb folds {np.degrees(fold):.0f} degrees at its base for a fist')

        # The grip point: inside the closed fist, between the palm and the middle segments.
        mcp = np.mean([self.pivot[BONE_FINGER(side, f, 0)] for f in range(1, 5)], 0)
        pip = np.mean([self.pivot[BONE_FINGER(side, f, 1)] for f in range(1, 5)], 0)
        self.grip[side] = mcp + 0.5 * (pip - mcp) + n_palm * 0.012 + np.array([0, 0.012, 0])

    def finger(self, side, f, mem, line, tip, n, wrist):
        WP = self.mesh.WP
        t, _ = polyline_param(WP[mem], line)
        length = np.linalg.norm(np.diff(line, axis=0), axis=1).sum()
        t = np.clip(t / max(length, 1e-6), 0.0, 1.0)
        cuts = (0.40, 0.70) if f == 0 else (0.45, 0.74)
        joints = [line_point(line, 0.0)] + [line_point(line, c) for c in cuts]
        if f != 0: joints[0] = joints[0] + np.array([0, 0.006, 0])    # the knuckle sits just inside the hand
        segdir = [unit(joints[1] - joints[0]), unit(joints[2] - joints[1]), unit(tip - joints[2])]
        ha = BONE_HAND[side]
        before = [unit(joints[0] - wrist)] + segdir[:2]
        target = FIST_THUMB if f == 0 else FIST_FINGER
        rest = []
        for k in range(3):
            b = BONE_FINGER(side, f, k)
            self.pivot[b] = joints[k]
            self.parent[b] = ha if k == 0 else BONE_FINGER(side, f, k - 1)
            a = unit(np.cross(segdir[k], n))
            self.axis[b] = a
            # How far this joint is already bent at rest, about its own axis.
            r = np.arctan2(np.dot(a, np.cross(before[k], segdir[k])), np.dot(before[k], segdir[k]))
            r = float(np.clip(r, 0.0, 1.4)) if f != 0 else 0.0
            rest.append(r)
            self.fist[b] = max(0.15, target[k] - r)
            self.open[b] = max(0.0, r - 0.05) if f != 0 else 0.3
        # Weights: one segment each, blended over a short band at each joint, and into the hand at the base.
        band = 0.05
        b0 = np.where(t < cuts[0], 0, np.where(t < cuts[1], 1, 2))
        bone = np.array([BONE_FINGER(side, f, k) for k in range(3)])
        B0 = bone[b0].copy(); B1 = B0.copy(); w = np.zeros(len(mem))
        for k, c in enumerate(cuts):
            near = np.abs(t - c) < band
            B0[near] = bone[k]; B1[near] = bone[k + 1]; w[near] = smooth(c - band, c + band, t[near])
        base = t < 0.08
        B0[base] = ha; B1[base] = bone[0]; w[base] = smooth(-0.02, 0.08, t[base])
        self.bone0[mem] = B0; self.bone1[mem] = B1; self.w[mem] = w
        self.labels[(side, f)] = mem
        print(f'    {FINGER_NAMES[f]:6s} {len(mem):5d} vertices, length {length * 100:.1f} cm, bent at rest',
              [round(float(np.degrees(r))) for r in rest], 'joints', [j.round(3).tolist() for j in joints])

    def persistence(self, d, mask):
        """Fingertips as the most lasting peaks of distance from the wrist, and each peak's own region."""
        mesh = self.mesh
        vs = np.nonzero(mask)[0]
        order = vs[np.argsort(-d[vs])]
        e = mesh.E[mask[mesh.E[:, 0]] & mask[mesh.E[:, 1]]]
        nb = [[] for _ in range(mesh.W)]
        for a, b in e: nb[a].append(b); nb[b].append(a)
        parent, top, members, pers = {}, {}, {}, {}
        def find(x):
            while parent[x] != x: parent[x] = parent[parent[x]]; x = parent[x]
            return x
        merged_at = {}
        for v in order:
            parent[v] = v; top[v] = v; members[v] = [v]
            for u in nb[v]:
                if u not in parent: continue
                a, b = find(u), find(v)
                if a == b: continue
                if d[top[a]] < d[top[b]]: a, b = b, a
                if top[b] != v:
                    pers[top[b]] = d[top[b]] - d[v]
                    merged_at[top[b]] = (d[v], np.array(members[b]))
                if len(members[a]) < len(members[b]):
                    members[b] += members[a]; members[a] = members[b]
                else:
                    members[a] += members[b]
                del members[b]
                parent[b] = a
        g = top[find(order[0])]; pers[g] = 1e9
        tips = sorted(pers, key=lambda k: -pers[k])
        return tips, pers, merged_at

    # ---------------------------------------------------------- legs and feet
    def leg(self, side, sx, hip):
        mesh, WP = self.mesh, self.mesh.WP
        part = PART_LLEG + side
        L = self.limb == part
        Q = WP[L & (mesh.comp == mesh.main)]
        knee = disc_centre(Q, sx, 0.43, 0.53)
        ankle = disc_centre(Q, sx, 0.07, 0.13)
        foot = Q[Q[:, 1] < 0.04]
        ball = np.array([ankle[0], 0.028, foot[:, 2].min() + 0.66 * (foot[:, 2].max() - foot[:, 2].min())])
        th, sh, fo, to = BONE_THIGH[side], BONE_SHIN[side], BONE_FOOT[side], BONE_TOES[side]
        self.pivot[th], self.pivot[sh], self.pivot[fo], self.pivot[to] = hip, knee, ankle, ball
        self.parent[th], self.parent[sh], self.parent[fo], self.parent[to] = BONE_PELVIS, th, sh, fo
        self.axis[fo] = self.axis[to] = np.array([1.0, 0, 0])
        print(f'  leg {side}: hip {hip.round(3)} knee {knee.round(3)} ankle {ankle.round(3)} ball {ball.round(3)}')
        y, z = WP[:, 1], WP[:, 2]
        self.set(L, th, sh, smooth(knee[1] + 0.025, knee[1] - 0.025, y[L]))
        top = 0.135   # the shoe's top edge
        Fm = L & (y < top + 0.015)
        self.set(Fm, sh, fo, smooth(top + 0.015, top - 0.015, y[Fm]))
        Tm = L & (y < 0.075) & (z > ball[2] - 0.012)
        self.set(Tm, fo, to, smooth(ball[2] - 0.012, ball[2] + 0.012, z[Tm]))

    # ---------------------------------------------------------- loose pieces
    def floaters(self):
        """Pieces not joined to the main skin (rings, caps) move whole with the nearest main vertex's bone."""
        mesh, WP = self.mesh, self.mesh.WP
        main = mesh.comp == mesh.main
        mv = np.nonzero(main & (self.limb > 0))[0]
        from scipy.spatial import cKDTree
        tree = cKDTree(WP[mv])
        for c in np.unique(mesh.comp):
            if c == mesh.main: continue
            vs = np.nonzero((mesh.comp == c) & (self.limb > 0))[0]
            if len(vs) == 0: continue
            cen = WP[vs].mean(0)
            _, j = tree.query(cen)
            v = mv[j]
            b = self.bone1[v] if self.w[v] > 0.5 else self.bone0[v]
            self.set(vs, b)

    # ---------------------------------------------------------- output
    def chunk(self):
        out = bytearray(b'SKIN')
        out += struct.pack('<III', 1, BONE_COUNT, len(self.m['V']))
        for b in range(BONE_COUNT):
            out += struct.pack('<i', int(self.parent[b]))
            out += self.pivot[b].astype(np.float32).tobytes() + unit(self.axis[b]).astype(np.float32).tobytes()
            out += struct.pack('<ff', self.fist[b], self.open[b])
        out += self.grip.astype(np.float32).tobytes()
        inv = self.mesh.inv
        rec = np.zeros(len(self.m['V']), dtype=[('b', 'u1', 4), ('w', '<f4')])
        rec['b'][:, 0] = self.bone0[inv]; rec['b'][:, 1] = self.bone1[inv]; rec['w'] = self.w[inv]
        out += rec.tobytes()
        return bytes(out)


# ------------------------------------------------------------------ centre lines
def polyline_param(X, L):
    """Arc-length parameter of each point's nearest place on polyline L, and the distance to it."""
    seg = L[1:] - L[:-1]; sl = np.linalg.norm(seg, axis=1) + 1e-12
    cum = np.concatenate([[0], np.cumsum(sl)])
    best = np.full(len(X), 1e9); par = np.zeros(len(X))
    for i in range(len(seg)):
        u = np.clip(((X - L[i]) @ seg[i]) / sl[i] ** 2, 0, 1)
        q = L[i] + u[:, None] * seg[i]
        dd = np.linalg.norm(X - q, axis=1)
        better = dd < best
        best[better] = dd[better]; par[better] = cum[i] + u[better] * sl[i]
    return par, best


def polyline_dist(X, L):
    p, d = polyline_param(X, L)
    return d, p


def line_point(L, f):
    sl = np.linalg.norm(np.diff(L, axis=0), axis=1); cum = np.concatenate([[0], np.cumsum(sl)])
    s = f * cum[-1]; i = min(np.searchsorted(cum, s, side='right') - 1, len(sl) - 1)
    u = (s - cum[i]) / max(sl[i], 1e-12)
    return L[i] + u * (L[i + 1] - L[i])


def centre_line(X, tip, knuckle_y, bins=9):
    """A finger's centre line: centroids along it from the knuckles to the tip."""
    if len(X) < 20: return np.array([X.mean(0) + [0, 0.02, 0], tip])
    order = np.linalg.norm(X - tip, axis=1)
    # Walk from the knuckles: the distance from the tip, in bins.
    q = np.quantile(order, np.linspace(0, 1, bins + 1))
    pts = []
    for i in range(bins - 1, -1, -1):
        sel = (order >= q[i]) & (order <= q[i + 1])
        if sel.sum() > 3: pts.append(X[sel].mean(0))
    pts = np.array(pts)
    pts[0, 1] = max(pts[0, 1], knuckle_y - 0.004)
    return np.vstack([pts, tip])


def centre_line_geo(X, g, tip, knuckle_y, bins=10):
    """Centre line from the knuckles to the tip: middles of rings of equal surface distance from the tip."""
    q = np.quantile(g, np.linspace(0, 1, bins + 1))
    pts = []
    for i in range(bins - 1, -1, -1):
        sel = (g >= q[i]) & (g <= q[i + 1])
        if sel.sum() > 3: pts.append(X[sel].mean(0))
    pts = np.array(pts)
    pts[0, 1] = max(pts[0, 1], knuckle_y - 0.004)
    return np.vstack([pts, tip])


def centre_line_by(X, d, tip, bins=8):
    q = np.quantile(d, np.linspace(0, 1, bins + 1))
    pts = []
    for i in range(bins):
        sel = (d >= q[i]) & (d <= q[i + 1])
        if sel.sum() > 3: pts.append(X[sel].mean(0))
    return np.vstack([np.array(pts), tip])


# ------------------------------------------------------------------ posing (the same maths as RobotPose.cpp)
def bone_mats(rig, pose):
    """4x4 model-space matrices (column vectors) for a pose: dict of extra angles by bone index."""
    M = [None] * BONE_COUNT
    for b in range(BONE_COUNT):
        R = np.eye(3)
        if b in pose: R = rot(pose[b][0], pose[b][1]) if isinstance(pose[b], tuple) else rot(rig.axis[b], pose[b])
        local = about(rig.pivot[b], R)
        M[b] = local if rig.parent[b] < 0 else M[rig.parent[b]] @ local
    return M


def skin(rig, mats, verts):
    """Posed welded vertices."""
    WP = rig.mesh.WP
    out = WP.copy()
    lim = rig.bone0 != 255
    b0, b1, w = rig.bone0[lim], rig.bone1[lim], rig.w[lim]
    Mb = np.stack(mats)
    X = np.hstack([WP[lim], np.ones((lim.sum(), 1))])
    p0 = np.einsum('nij,nj->ni', Mb[b0], X)[:, :3]
    p1 = np.einsum('nij,nj->ni', Mb[b1], X)[:, :3]
    out[lim] = p0 * (1 - w)[:, None] + p1 * w[:, None]
    return out


def hand_pose(rig, curl, thumb=None, wrist=0.0, sides=(0, 1)):
    """Bone angles for a hand shape: curl 1 = fist, 0 = as modelled, -1 = straight (as RobotPose.cpp)."""
    out = {}
    for s in sides:
        out[BONE_HAND[s]] = wrist
        for f in range(5):
            c = (thumb if thumb is not None else curl) if f == 0 else curl
            for k in range(3):
                b = BONE_FINGER(s, f, k)
                out[b] = c * (rig.fist[b] if c >= 0 else rig.open[b])
    return out


# ------------------------------------------------------------------ previews and the GLB
def previews(rig, out_dir):
    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
    from rig_preview import render, grid
    mesh = rig.mesh
    pal = np.array([[150, 150, 160], [255, 70, 70], [70, 200, 255], [255, 220, 40], [120, 255, 90], [255, 100, 255]])
    cols = np.full((mesh.W, 3), 170.0)
    for (s, f), mem in rig.labels.items(): cols[mem] = pal[1 + f]
    hand = (rig.bone0 == BONE_HAND[0]) & (rig.bone1 == BONE_HAND[0])
    cols[hand] = [90, 90, 255]
    T = mesh.T
    for name, side in (('left', 0),):
        sx = 1 if side == 0 else -1
        reg = (mesh.WP[:, 0] * sx > 0.24) & (mesh.WP[:, 1] < 1.0) & (mesh.WP[:, 1] > 0.68)
        Ts = T[reg[T].all(1)]
        c = np.array([0.33 * sx, 0.83, 0.04])
        ims = []
        for title, pose in (('rest', {}), ('fist', hand_pose(rig, 1.0, 1.0)), ('grip', hand_pose(rig, 0.75, 0.6)),
                            ('open', hand_pose(rig, -0.4, -0.4)), ('wrist', hand_pose(rig, 0.3, 0.3, wrist=0.6))):
            P2 = skin(rig, bone_mats(rig, pose), None)
            for yaw in (0.0, np.pi / 2):
                ims.append(render(P2, Ts, cols, c, 0.24, yaw=yaw * sx, S=300))
        grid(ims, os.path.join(out_dir, 'rig-hands.png'), cols=4)
    # Feet
    reg = mesh.WP[:, 1] < 0.6
    Ts = T[reg[T].all(1)]
    ims = []
    for title, a, t in (('rest', 0, 0), ('toes up', -0.45, 0), ('toes down', 0.6, 0), ('push off', 0.35, -0.6)):
        pose = {BONE_FOOT[0]: a, BONE_TOES[0]: t, BONE_FOOT[1]: a, BONE_TOES[1]: t}
        P2 = skin(rig, bone_mats(rig, pose), None)
        ims.append(render(P2, Ts, cols, np.array([0.0, 0.25, 0.0]), 0.7, yaw=np.pi / 2, S=300))
    grid(ims, os.path.join(out_dir, 'rig-feet.png'), cols=4)


def export_glb(rig, m, path):
    """XiRo with its skeleton and skin, plus Fist, Grip, Open hand and Walk animations."""
    mesh = rig.mesh
    V, I = m['V'], m['I'].astype(np.int64)
    # Body vertices: pelvis/torso blended at the waist, as in the game.
    waist = rig.pivot[BONE_TORSO][1]
    # Give each part its own copy of the vertices it uses (as the game does) so shells crack, not stretch.
    verts, joints, weights, idx = [], [], [], []
    for p, (s, c) in enumerate(m['parts']):
        tri = I[s:s + c]
        uniq, loc = np.unique(tri, return_inverse=True)
        base = sum(len(v) for v in verts)
        verts.append(V[uniq])
        wv = mesh.inv[uniq]
        if p == PART_BODY:
            wt = smooth(waist - 0.1, waist + 0.1, V[uniq, 1])
            j = np.stack([np.full(len(uniq), BONE_PELVIS), np.full(len(uniq), BONE_TORSO)], 1)
            w = np.stack([1 - wt, wt], 1)
        else:
            j = np.stack([rig.bone0[wv], rig.bone1[wv]], 1)
            w = np.stack([1 - rig.w[wv], rig.w[wv]], 1)
        joints.append(j); weights.append(w); idx.append(loc + base)
    V2 = np.vstack(verts).astype(np.float32); J = np.vstack(joints); Wt = np.vstack(weights)
    J = np.hstack([J, np.zeros((len(J), 2), int)]).astype(np.uint8)
    Wt = np.hstack([Wt, np.zeros((len(Wt), 2))]).astype(np.float32)
    same = J[:, 0] == J[:, 1]; Wt[same, 0] = 1.0; Wt[same, 1] = 0.0
    Wt /= Wt.sum(1, keepdims=True)
    J[Wt == 0] = 0                                         # unused joint slots point at joint 0
    n = V2[:, 3:6]; ln = np.linalg.norm(n, axis=1)
    n[ln < 1e-6] = [0, 1, 0]; V2[:, 3:6] = n / np.linalg.norm(n, axis=1, keepdims=True)   # a few normals in the model are zero
    IDX = np.concatenate(idx).astype(np.uint32)

    names = ['Pelvis', 'Torso', 'UpperArm.L', 'Forearm.L', 'UpperArm.R', 'Forearm.R', 'Thigh.L', 'Shin.L',
             'Thigh.R', 'Shin.R', 'Hand.L', 'Hand.R', 'Foot.L', 'Foot.R', 'Toes.L', 'Toes.R']
    for s in 'LR':
        for f in FINGER_NAMES:
            for k in range(3): names.append(f'{f}{k + 1}.{s}')
    buf = bytearray(); views = []; accs = []
    def add(arr, target=None, comp=None, typ=None, minmax=False):
        nonlocal buf
        while len(buf) % 4: buf.append(0)
        off = len(buf); data = arr.tobytes(); buf += data
        v = {'buffer': 0, 'byteOffset': off, 'byteLength': len(data)}
        if target: v['target'] = target
        views.append(v)
        a = {'bufferView': len(views) - 1, 'componentType': comp, 'count': int(arr.shape[0]), 'type': typ}
        if minmax: a['min'] = arr.min(0).tolist(); a['max'] = arr.max(0).tolist()
        accs.append(a); return len(accs) - 1
    pos = add(V2[:, :3].copy(), 34962, 5126, 'VEC3', True)
    nor = add(V2[:, 3:6].copy(), 34962, 5126, 'VEC3')
    uv = add(V2[:, 6:8].copy(), 34962, 5126, 'VEC2')
    jo = add(J, 34962, 5121, 'VEC4')
    we = add(Wt, 34962, 5126, 'VEC4')
    ind = add(IDX, 34963, 5125, 'SCALAR')
    ibm = np.zeros((BONE_COUNT, 16), np.float32)
    for b in range(BONE_COUNT):
        M = np.eye(4); M[:3, 3] = -rig.pivot[b]; ibm[b] = M.T.ravel()   # column-major
    ibma = add(ibm, None, 5126, 'MAT4')
    tex = Image.fromarray(m['tex']); bio = io.BytesIO(); tex.convert('RGB').save(bio, 'JPEG', quality=92)
    while len(buf) % 4: buf.append(0)
    img_off = len(buf); buf += bio.getvalue()
    views.append({'buffer': 0, 'byteOffset': img_off, 'byteLength': len(bio.getvalue())})
    img_view = len(views) - 1
    nodes = []
    for b in range(BONE_COUNT):
        par = rig.parent[b]
        t = rig.pivot[b] - (rig.pivot[par] if par >= 0 else 0)
        nodes.append({'name': names[b], 'translation': t.tolist()})
    for b in range(BONE_COUNT):
        kids = [c for c in range(BONE_COUNT) if rig.parent[c] == b]
        if kids: nodes[b]['children'] = kids
    nodes.append({'name': 'XiRo', 'mesh': 0, 'skin': 0})   # a skinned mesh sits at the root of the scene

    # Animations: hand poses held for one second; a walk cycle with the feet rolling heel to toe.
    def q_of(axis, ang):
        a = unit(axis); return np.concatenate([a * np.sin(ang / 2), [np.cos(ang / 2)]])
    anims = []
    def anim(name, frames):
        """frames: list of (time, {bone: (axis, angle)})"""
        ts = np.array([f[0] for f in frames], np.float32)[:, None]
        ta = add(ts, None, 5126, 'SCALAR', True)
        bones = sorted(set(b for _, p in frames for b in p))
        ch, sa = [], []
        for b in bones:
            q = np.array([q_of(*p.get(b, (rig.axis[b], 0.0))) for _, p in frames], np.float32)
            oa = add(q, None, 5126, 'VEC4')
            sa.append({'input': ta, 'output': oa, 'interpolation': 'LINEAR'})
            ch.append({'sampler': len(sa) - 1, 'target': {'node': int(b), 'path': 'rotation'}})
        anims.append({'name': name, 'samplers': sa, 'channels': ch})
    def hp(curl, thumb, wrist=0.0):
        return {b: (rig.axis[b], a) for b, a in hand_pose(rig, curl, thumb, wrist).items()}
    anim('Fist', [(0.0, hp(0, 0)), (0.4, hp(1.0, 1.0)), (1.0, hp(1.0, 1.0))])
    anim('Grip', [(0.0, hp(0, 0)), (0.4, hp(0.75, 0.6)), (1.0, hp(0.75, 0.6))])
    anim('Open hand', [(0.0, hp(0, 0)), (0.4, hp(-0.4, -0.4)), (1.0, hp(-0.4, -0.4))])
    X = np.array([1.0, 0, 0])
    frames = []
    for k in range(9):
        ph = 2 * np.pi * k / 8; s, c = np.sin(ph), np.cos(ph)
        p = {}
        for i in range(2):
            hip = (-s if i == 0 else s) * 0.5
            knee = 0.08 + 0.75 * max(0.0, c if i == 0 else -c)
            sh = (s if i == 0 else -s) * 0.4
            p[BONE_THIGH[i]] = (X, hip); p[BONE_SHIN[i]] = (X, knee)
            ank, toe = foot_roll(hip, knee, ph + (0 if i == 0 else np.pi))
            p[BONE_FOOT[i]] = (X, ank); p[BONE_TOES[i]] = (X, toe)
            p[BONE_UPPER[i]] = (X, sh); p[BONE_FORE[i]] = (X, -0.45)
        p.update({b: (rig.axis[b], a) for b, a in hand_pose(rig, 0.15, 0.1).items()})
        frames.append((k / 8 * 1.0, p))
    anim('Walk', frames)

    gl = {'asset': {'version': '2.0', 'generator': 'XiWorld rig_xiro.py'},
          'scene': 0, 'scenes': [{'name': 'XiRo', 'nodes': [0, BONE_COUNT]}], 'nodes': nodes,
          'meshes': [{'name': 'XiRo', 'primitives': [{'attributes': {'POSITION': pos, 'NORMAL': nor, 'TEXCOORD_0': uv,
                      'JOINTS_0': jo, 'WEIGHTS_0': we}, 'indices': ind, 'material': 0}]}],
          'skins': [{'name': 'XiRo skeleton', 'joints': list(range(BONE_COUNT)), 'inverseBindMatrices': ibma, 'skeleton': 0}],
          'materials': [{'name': 'XiRo shell', 'pbrMetallicRoughness': {'baseColorTexture': {'index': 0},
                         'metallicFactor': 0.3, 'roughnessFactor': 0.5}}],
          'textures': [{'source': 0}], 'images': [{'bufferView': img_view, 'mimeType': 'image/jpeg'}],
          'bufferViews': views, 'accessors': accs, 'buffers': [{'byteLength': len(buf)}], 'animations': anims}
    js = json.dumps(gl).encode()
    while len(js) % 4: js += b' '
    while len(buf) % 4: buf.append(0)
    with open(path, 'wb') as f:
        f.write(struct.pack('<III', 0x46546C67, 2, 12 + 8 + len(js) + 8 + len(buf)))
        f.write(struct.pack('<II', len(js), 0x4E4F534A)); f.write(js)
        f.write(struct.pack('<II', len(buf), 0x004E4942)); f.write(buf)
    print('  wrote', path, f'{os.path.getsize(path) / 1e6:.1f} MB')


def foot_roll(hip, knee, phase):
    """Ankle and toe angles through a step (the same as RobotPose.cpp): flat while planted,
    toes up at heel strike, rolling onto the toes at push off."""
    flat = -(hip + knee)
    strike = max(0.0, np.cos(phase)) * -0.25
    push = max(0.0, -np.sin(phase)) * max(0.0, -np.cos(phase)) * 2 * 0.45
    return flat * 0.85 + strike + push, -push * 1.2


def main():
    src = sys.argv[1]
    out_dir = sys.argv[2] if len(sys.argv) > 2 else None
    m = read_bin(src)
    if m['tail'][:4] == b'SKIN': print('  replacing the old skin chunk')
    mesh = Mesh(m)
    fix_parts(m, mesh)
    rig = Rig(m, mesh)
    rig.build()
    lim = rig.limb > 0
    missing = lim & (rig.bone0 == 255)
    print(f'  limb vertices {lim.sum()}, without bones {missing.sum()}')
    assert missing.sum() == 0
    write_bin(src, m, rig.chunk())
    print('  wrote', src)
    if out_dir:
        os.makedirs(out_dir, exist_ok=True)
        previews(rig, out_dir)
        export_glb(rig, m, os.path.join(out_dir, 'XiRo-rigged.glb'))
    return rig


if __name__ == '__main__':
    main()

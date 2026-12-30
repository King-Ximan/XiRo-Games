# Builds the approved XiRo "Guardian of Light" character (final plain-head design) in Blender,
# rigs it, and exports XiRo.glb. Run: python3 build_xiro.py OUT_DIR
# Blender axes: Z up, character faces -Y (glTF export turns this into Y up, facing +Z).
# Character's left side is +X, as in the games' xiro.bin.
import bpy, bmesh, math, sys, os
from mathutils import Vector, Matrix

OUT = sys.argv[-1]
os.makedirs(OUT, exist_ok=True)
bpy.ops.wm.read_factory_settings(use_empty=True)

# ---------------- materials ----------------
def mat(name, rgb, metal=0.0, rough=0.35, emit=0.0):
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    b = m.node_tree.nodes['Principled BSDF']
    b.inputs['Base Color'].default_value = (*rgb, 1)
    b.inputs['Metallic'].default_value = metal
    b.inputs['Roughness'].default_value = rough
    if emit:
        b.inputs['Emission Color'].default_value = (*rgb, 1)
        b.inputs['Emission Strength'].default_value = emit
    return m

M = {
    'white':  mat('XiRo_White',  (0.90, 0.91, 0.93), 0.05, 0.28),
    'gold':   mat('XiRo_Gold',   (0.80, 0.52, 0.16), 0.9, 0.3),
    'cyan':   mat('XiRo_CyanGlow', (0.05, 0.75, 1.0), 0.0, 0.2, 2.2),
    'dark':   mat('XiRo_Joint',  (0.07, 0.08, 0.10), 0.4, 0.45),
    'navy':   mat('XiRo_Navy',   (0.04, 0.17, 0.32), 0.1, 0.5),
    'screen': mat('XiRo_Screen', (0.02, 0.03, 0.05), 0.2, 0.1),
    'cape':   mat('XiRo_Cape',   (0.74, 0.90, 0.94), 0.0, 0.6),
    'lamp':   mat('XiRo_LanternGlow', (1.0, 0.74, 0.38), 0.0, 0.4, 5.0),
}

pieces = []   # (object, weights) ; weights: dict bone->w or callable(co)->dict

def finish(o, m, bone):
    o.data.materials.append(M[m])
    for p in o.data.polygons: p.use_smooth = True
    pieces.append((o, bone))
    return o

def sphere(loc, r, m, bone, seg=32, ring=16):
    bpy.ops.mesh.primitive_uv_sphere_add(segments=seg, ring_count=ring, radius=1, location=loc)
    o = bpy.context.object
    o.scale = r if isinstance(r, tuple) else (r, r, r)
    bpy.ops.object.transform_apply(scale=True)
    return finish(o, m, bone)

def tube(p1, p2, r1, r2, m, bone, verts=28, caps=True):
    p1, p2 = Vector(p1), Vector(p2)
    d = p2 - p1
    bpy.ops.mesh.primitive_cone_add(vertices=verts, radius1=r1, radius2=r2, depth=d.length,
                                    end_fill_type='NGON' if caps else 'NOTHING', location=(p1 + p2) / 2)
    o = bpy.context.object
    o.rotation_mode = 'QUATERNION'
    o.rotation_quaternion = Vector((0, 0, 1)).rotation_difference(d.normalized())
    bpy.ops.object.transform_apply(rotation=True)
    return finish(o, m, bone)

def box(loc, size, m, bone, bevel=0.0, rot=None):
    bpy.ops.mesh.primitive_cube_add(size=1, location=loc)
    o = bpy.context.object
    o.scale = size
    if rot: o.rotation_euler = rot
    bpy.ops.object.transform_apply(scale=True, rotation=True)
    if bevel:
        mod = o.modifiers.new('b', 'BEVEL'); mod.width = bevel; mod.segments = 3
        bpy.ops.object.modifier_apply(modifier='b')
    return finish(o, m, bone)

def ring(loc, R, r, m, bone, axis='Z', scale=(1, 1, 1), keep=None, seg=48):
    # torus built at the origin, turned so its hole faces `axis`, scaled in world axes, then moved
    bpy.ops.mesh.primitive_torus_add(major_radius=R, minor_radius=r, major_segments=seg, minor_segments=10,
                                     location=(0, 0, 0), rotation=(0, 0, 0))
    o = bpy.context.object
    turn = {'Z': Matrix.Identity(4), 'X': Matrix.Rotation(math.pi / 2, 4, 'Y'), 'Y': Matrix.Rotation(math.pi / 2, 4, 'X')}[axis]
    sc = Matrix.Diagonal((*scale, 1))
    o.data.transform(Matrix.Translation(loc) @ sc @ turn)
    o.data.update()
    if keep:
        bm = bmesh.new(); bm.from_mesh(o.data)
        bmesh.ops.delete(bm, geom=[v for v in bm.verts if not keep(v.co)], context='VERTS')
        bm.to_mesh(o.data); bm.free()
    return finish(o, m, bone)

def capsule(p1, p2, r1, r2, m, bone):
    tube(p1, p2, r1, r2, m, bone, caps=False)
    sphere(p1, r1, m, bone, 24, 12)
    sphere(p2, r2, m, bone, 24, 12)

# ---------------- key points (metres) ----------------
H = 1.80
SH = 1.439; SX = 0.206          # shoulders (match the games' pivots)
HIP = 0.864; HX = 0.099          # hips
KNEE = 0.45; ANK = 0.095
WR = 0.715                       # wrist height
FWD = -1                         # forward is -Y in Blender

# ---------------- armature ----------------
bpy.ops.object.armature_add(enter_editmode=True, location=(0, 0, 0))
arm = bpy.context.object; arm.name = 'XiRo_Rig'; arm.data.name = 'XiRo_Rig'
eb = arm.data.edit_bones
eb.remove(eb[0])
def bone(name, head, tail, parent=None):
    b = eb.new(name); b.head = head; b.tail = tail
    if parent: b.parent = eb[parent]; b.use_connect = False
    return b
bone('Pelvis', (0, 0, 0.90), (0, 0, 1.02))
bone('Torso', (0, 0, 1.02), (0, 0, 1.40), 'Pelvis')
bone('Neck', (0, 0, 1.40), (0, 0, 1.48), 'Torso')
bone('Head', (0, 0, 1.48), (0, 0, 1.78), 'Neck')
for s, X in (('L', 1), ('R', -1)):
    sx = SX * X; hx = 0.225 * X
    ex = (sx + hx) / 2; EL = (SH + WR) / 2 + 0.012
    bone(f'Shoulder_{s}', (0.06 * X, 0, 1.40), (sx, 0, SH), 'Torso')
    bone(f'UpperArm_{s}', (sx, 0, SH), (ex, 0, EL), f'Shoulder_{s}')
    bone(f'Forearm_{s}', (ex, 0, EL), (hx, 0, WR), f'UpperArm_{s}')
    bone(f'Hand_{s}', (hx, 0, WR), (hx, 0, 0.625), f'Forearm_{s}')
    # fingers hang down from the palm, spread front (-Y) to back (+Y)
    for i, f in enumerate(('Index', 'Middle', 'Ring', 'Pinky')):
        y = -0.027 + i * 0.018
        bone(f'{f}1_{s}', (hx, y, 0.625), (hx, y, 0.590), f'Hand_{s}')
        bone(f'{f}2_{s}', (hx, y, 0.590), (hx, y, 0.555), f'{f}1_{s}')
    bone(f'Thumb1_{s}', (hx - 0.012 * X, -0.035, 0.690), (hx - 0.012 * X, -0.050, 0.655), f'Hand_{s}')
    bone(f'Thumb2_{s}', (hx - 0.012 * X, -0.050, 0.655), (hx - 0.012 * X, -0.058, 0.625), f'Thumb1_{s}')
    kx = HX * X
    bone(f'Thigh_{s}', (kx, 0, HIP), (kx, 0, KNEE), 'Pelvis')
    bone(f'Shin_{s}', (kx, 0, KNEE), (kx, 0, ANK), f'Thigh_{s}')
    bone(f'Foot_{s}', (kx, 0, ANK), (kx, -0.09, 0.035), f'Shin_{s}')
    bone(f'Toe_{s}', (kx, -0.09, 0.035), (kx, -0.17, 0.03), f'Foot_{s}')
bpy.ops.object.mode_set(mode='OBJECT')

# ---------------- body ----------------
# head: slim, tall, smooth white; plain (no charm, no fin, no screen face)
HC = (0, 0, 1.618)
sphere(HC, (0.130, 0.140, 0.182), 'white', 'Head', 48, 24)
# visor band: slim glowing cyan band across the front, on a dark inset
vis = lambda c: c.y < 0.035
ring((0, 0, 1.605), 1.0, 0.020, 'dark', 'Head', 'Z', (0.131, 0.141, 1.25), vis, 64)
ring((0, 0, 1.605), 1.0, 0.0125, 'cyan', 'Head', 'Z', (0.137, 0.147, 1.2), lambda c: c.y < -0.01, 64)
# ear pods: gold rim, cyan ring, dark centre
for X in (1, -1):
    tube((0.115 * X, 0.005, 1.615), (0.152 * X, 0.005, 1.615), 0.056, 0.050, 'white', 'Head', 32)
    ring((0.153 * X, 0.005, 1.615), 0.046, 0.008, 'gold', 'Head', 'X')
    ring((0.155 * X, 0.005, 1.615), 0.032, 0.005, 'cyan', 'Head', 'X')
    tube((0.150 * X, 0.005, 1.615), (0.159 * X, 0.005, 1.615), 0.026, 0.024, 'dark', 'Head', 24)
# gold seam line over the crown, front to back
ring((0, 0.004, 1.618), 1.0, 0.0035, 'gold', 'Head', 'X', (1, 0.142, 0.184), lambda c: c.z > 1.69, 64)
# neck
tube((0, 0.01, 1.38), (0, 0.01, 1.50), 0.042, 0.038, 'dark', 'Neck', 24)
# mandarin collar + scarf
ring((0, 0.008, 1.425), 0.062, 0.016, 'white', 'Torso', 'Z', (1, 1, 1.6))
ring((0, 0.008, 1.405), 0.085, 0.024, 'cape', 'Torso', 'Z', (1.15, 1.05, 1.0))
# torso: slim chest, narrower waist
sphere((0, 0.005, 1.27), (0.172, 0.115, 0.178), 'white', 'Torso', 40, 20)
sphere((0, 0.005, 1.07), (0.125, 0.092, 0.135), 'white', 'Torso', 32, 16)
# cyan line down the side ribs
for X in (1, -1):
    ring((0, 0.005, 1.27), 1.0, 0.004, 'cyan', 'Torso', 'Y', (0.174, 1, 0.180),
         lambda c, X=X: c.x * X > 0.11 and 1.17 < c.z < 1.36, 48)
# chest tablet with glowing X
TY = -0.108
box((0, TY - 0.008, 1.285), (0.155, 0.020, 0.200), 'gold', 'Torso', 0.006)
box((0, TY - 0.019, 1.285), (0.135, 0.004, 0.178), 'screen', 'Torso', 0.003)
for a in (0.62, -0.62):
    box((0, TY - 0.022, 1.285), (0.020, 0.004, 0.130), 'cyan', 'Torso', 0.0, (0, a, 0))
# gold medallion on the scarf (right side of chest)
sphere((-0.098, -0.090, 1.365), 0.018, 'gold', 'Torso', 20, 10)
sphere((-0.098, -0.103, 1.365), 0.010, 'cyan', 'Torso', 16, 8)
# sash and belt
ring((0, 0.0, 0.955), 0.118, 0.026, 'navy', 'Pelvis', 'Z', (1, 0.80, 1.0))
ring((0, 0.0, 0.985), 0.118, 0.010, 'cyan', 'Pelvis', 'Z', (1.02, 0.82, 1.0))
ring((0, 0.0, 0.928), 0.118, 0.008, 'gold', 'Pelvis', 'Z', (1.02, 0.82, 1.0))
box((0.02, -0.098, 0.955), (0.040, 0.018, 0.040), 'gold', 'Pelvis', 0.008)   # knot buckle
# hips
sphere((0, 0.005, 0.89), (0.122, 0.090, 0.090), 'white', 'Pelvis', 32, 16)
# short tabard front and back (navy with gold trim)
for Y, s in ((-1, 0.094), (1, 0.088)):
    o = tube((0, s * Y, 0.94), (0, s * Y, 0.70), 0.075, 0.050, 'navy', 'Pelvis', 4)
    o.rotation_euler = (0, 0, math.pi / 4); o.scale = (1, 0.12, 1)
    bpy.ops.object.select_all(action='DESELECT'); o.select_set(True); bpy.context.view_layer.objects.active = o
    bpy.ops.object.transform_apply(rotation=True, scale=True)
    tube((0, (s + 0.004) * Y, 0.712), (0, (s + 0.004) * Y, 0.700), 0.052, 0.050, 'gold', 'Pelvis', 4)
# tassel at the left hip
tube((0.08, -0.105, 0.93), (0.08, -0.108, 0.78), 0.004, 0.004, 'gold', 'Pelvis', 8)
tube((0.08, -0.108, 0.78), (0.08, -0.108, 0.70), 0.006, 0.016, 'cape', 'Pelvis', 16)

# cape: a light curved sheet from the shoulders down the back, gold edge
def cape():
    bm = bmesh.new()
    rows, cols = 14, 16
    vs = []
    for i in range(rows + 1):
        t = i / rows
        z = 1.42 - t * 0.70
        half = 0.15 + 0.12 * t
        row = []
        for j in range(cols + 1):
            u = j / cols * 2 - 1
            x = u * half
            y = 0.118 + 0.07 * t * t + 0.05 * (1 - u * u) * (0.4 + t) + 0.018 * math.sin(u * 7 + t * 3) * t
            row.append(bm.verts.new((x, y, z)))
        vs.append(row)
    for i in range(rows):
        for j in range(cols):
            bm.faces.new((vs[i][j], vs[i + 1][j], vs[i + 1][j + 1], vs[i][j + 1]))
    me = bpy.data.meshes.new('cape'); bm.to_mesh(me); bm.free()
    o = bpy.data.objects.new('cape', me); bpy.context.collection.objects.link(o)
    bpy.context.view_layer.objects.active = o; o.select_set(True)
    sol = o.modifiers.new('s', 'SOLIDIFY'); sol.thickness = 0.008
    bpy.ops.object.modifier_apply(modifier='s')
    finish(o, 'cape', 'Torso')
cape()
tube((-0.27, 0.19, 0.72), (0.27, 0.19, 0.72), 0.006, 0.006, 'gold', 'Torso', 8)

# ---------------- arms ----------------
for s, X in (('L', 1), ('R', -1)):
    sx = SX * X; hx = 0.225 * X
    ex = (sx + hx) / 2; EL = (SH + WR) / 2 + 0.012
    sphere((sx, 0, SH - 0.025), 0.050, 'dark', f'Shoulder_{s}', 24, 12)
    # pauldron with gold ring and cyan line
    sphere((sx + 0.010 * X, 0.0, SH - 0.005), (0.086, 0.084, 0.068), 'white', f'UpperArm_{s}', 32, 16)
    ring((sx + 0.010 * X, 0.0, SH - 0.032), 0.080, 0.007, 'gold', f'UpperArm_{s}', 'Z', (1, 1, 1))
    ring((sx + 0.075 * X, 0.0, SH - 0.008), 0.040, 0.005, 'cyan', f'UpperArm_{s}', 'X')
    capsule((sx, 0, SH - 0.04), (ex, 0, EL + 0.03), 0.055, 0.048, 'white', f'UpperArm_{s}')
    sphere((ex, 0, EL), 0.040, 'dark', {f'UpperArm_{s}': 0.5, f'Forearm_{s}': 0.5}, 20, 10)
    capsule((ex, 0, EL - 0.035), (hx, 0, WR + 0.03), 0.054, 0.042, 'white', f'Forearm_{s}')
    ring((hx, 0, WR + 0.035), 0.043, 0.009, 'gold', f'Forearm_{s}')
    ring((hx, 0, WR + 0.052), 0.043, 0.005, 'cyan', f'Forearm_{s}')
    tube((ex + 0.0 * X, -0.044, EL - 0.06), (hx, -0.040, WR + 0.08), 0.004, 0.004, 'cyan', f'Forearm_{s}', 8)
    sphere((hx, 0, WR), 0.026, 'dark', {f'Forearm_{s}': 0.5, f'Hand_{s}': 0.5}, 16, 8)
    # palm (faces the thigh)
    box((hx, -0.002, 0.668), (0.034, 0.072, 0.082), 'white', f'Hand_{s}', 0.012)
    for i, f in enumerate(('Index', 'Middle', 'Ring', 'Pinky')):
        y = -0.027 + i * 0.018
        r = 0.0105 if f != 'Pinky' else 0.009
        capsule((hx, y, 0.622), (hx, y, 0.592), r, r, 'white', f'{f}1_{s}')
        sphere((hx, y, 0.591), r * 0.9, 'dark', {f'{f}1_{s}': 0.5, f'{f}2_{s}': 0.5}, 12, 6)
        capsule((hx, y, 0.588), (hx, y, 0.560), r * 0.95, r * 0.85, 'white', f'{f}2_{s}')
    tx = hx - 0.012 * X
    capsule((tx, -0.035, 0.688), (tx, -0.050, 0.657), 0.012, 0.011, 'white', f'Thumb1_{s}')
    capsule((tx, -0.051, 0.653), (tx, -0.058, 0.628), 0.011, 0.010, 'white', f'Thumb2_{s}')

# ---------------- legs ----------------
for s, X in (('L', 1), ('R', -1)):
    kx = HX * X
    sphere((kx, 0, HIP), 0.072, 'white', {f'Thigh_{s}': 0.7, 'Pelvis': 0.3}, 24, 12)
    capsule((kx, 0, HIP - 0.03), (kx, 0, KNEE + 0.06), 0.072, 0.058, 'white', f'Thigh_{s}')
    # knee: dark joint with cyan arc and a gold-edged white kneecap
    sphere((kx, 0.005, KNEE), 0.052, 'dark', {f'Thigh_{s}': 0.5, f'Shin_{s}': 0.5}, 20, 10)
    ring((kx + 0.050 * X, 0.005, KNEE), 0.030, 0.005, 'cyan', {f'Thigh_{s}': 0.5, f'Shin_{s}': 0.5}, 'X')
    sphere((kx, -0.045, KNEE + 0.035), (0.050, 0.022, 0.060), 'white', f'Thigh_{s}', 20, 10)
    ring((kx, -0.048, KNEE + 0.035), 1.0, 0.0035, 'gold', f'Thigh_{s}', 'Y', (0.052, 1, 0.062))
    # shin armour: wider at the calf, cyan lines, gold edge
    capsule((kx, 0.004, KNEE - 0.05), (kx, 0.004, 0.19), 0.066, 0.056, 'white', f'Shin_{s}')
    tube((kx, -0.066, 0.36), (kx, -0.060, 0.22), 0.0045, 0.0045, 'cyan', f'Shin_{s}', 8)
    tube((kx + 0.064 * X, 0.004, 0.37), (kx + 0.055 * X, 0.004, 0.21), 0.004, 0.004, 'cyan', f'Shin_{s}', 8)
    ring((kx, 0.004, 0.395), 0.066, 0.005, 'gold', f'Shin_{s}')
    # boot cuff and ankle disc
    ring((kx, 0.004, 0.175), 0.060, 0.012, 'white', f'Shin_{s}')
    ring((kx, 0.004, 0.160), 0.060, 0.005, 'gold', f'Shin_{s}')
    sphere((kx, 0.01, ANK), 0.045, 'dark', {f'Shin_{s}': 0.5, f'Foot_{s}': 0.5}, 20, 10)
    for X2 in (1, -1):
        tube((kx + 0.046 * X2, 0.01, ANK), (kx + 0.054 * X2, 0.01, ANK), 0.026, 0.024, 'white', f'Foot_{s}', 20)
        ring((kx + 0.055 * X2, 0.01, ANK), 0.022, 0.004, 'gold', f'Foot_{s}', 'X')
    # boot
    box((kx, -0.030, 0.060), (0.105, 0.150, 0.100), 'white', f'Foot_{s}', 0.035)
    box((kx, -0.128, 0.042), (0.100, 0.080, 0.075), 'white', f'Toe_{s}', 0.030)
    box((kx, -0.045, 0.010), (0.112, 0.270, 0.020), 'gold', {f'Foot_{s}': 0.6, f'Toe_{s}': 0.4}, 0.008)
    box((kx, -0.050, 0.026), (0.108, 0.262, 0.008), 'cyan', {f'Foot_{s}': 0.6, f'Toe_{s}': 0.4}, 0.003)

# ---------------- join body, weight, parent ----------------
def weigh(o, w):
    w = w if isinstance(w, dict) else {w: 1.0}
    for name, val in w.items():
        g = o.vertex_groups.get(name) or o.vertex_groups.new(name=name)
        g.add(list(range(len(o.data.vertices))), val, 'REPLACE')

for o, w in pieces: weigh(o, w)
bpy.ops.object.select_all(action='DESELECT')
for o, _ in pieces: o.select_set(True)
bpy.context.view_layer.objects.active = pieces[0][0]
bpy.ops.object.join()
body = bpy.context.object; body.name = 'XiRo'; body.data.name = 'XiRo'
pieces.clear()

# ---------------- lantern (right hand) ----------------
LX = -0.225; LZ = 0.36
tube((LX, -0.02, 0.62), (LX, -0.02, 0.56), 0.0035, 0.0035, 'gold', 'Hand_R', 8)   # hanging rod
ring((LX, -0.02, 0.545), 0.014, 0.003, 'gold', 'Hand_R', 'Y')
tube((LX, -0.02, 0.53), (LX, -0.02, 0.50), 0.022, 0.022, 'gold', 'Hand_R', 12)
tube((LX, -0.02, 0.50), (LX, -0.02, 0.475), 0.040, 0.078, 'gold', 'Hand_R', 6)        # roof
tube((LX, -0.02, 0.475), (LX, -0.02, 0.29), 0.068, 0.068, 'lamp', 'Hand_R', 6)         # glowing body
for k in range(6):
    a = k * math.pi / 3
    px, py = LX + 0.069 * math.cos(a), -0.02 + 0.069 * math.sin(a)
    tube((px, py, 0.475), (px, py, 0.29), 0.004, 0.004, 'gold', 'Hand_R', 6)          # frame posts
tube((LX, -0.02, 0.29), (LX, -0.02, 0.27), 0.078, 0.060, 'gold', 'Hand_R', 6)          # base
sphere((LX, -0.02, 0.255), 0.012, 'gold', 'Hand_R', 12, 6)
tube((LX, -0.02, 0.245), (LX, -0.02, 0.17), 0.006, 0.020, 'cyan', 'Hand_R', 16)        # tassel
for o, w in pieces: weigh(o, w)
bpy.ops.object.select_all(action='DESELECT')
for o, _ in pieces: o.select_set(True)
bpy.context.view_layer.objects.active = pieces[0][0]
bpy.ops.object.join()
lantern = bpy.context.object; lantern.name = 'Lantern'; lantern.data.name = 'Lantern'

for o in (body, lantern):
    o.parent = arm
    mod = o.modifiers.new('Armature', 'ARMATURE'); mod.object = arm

# a UV map (flat; games use per-material colour) so every exporter has TEXCOORD_0
for o in (body, lantern):
    o.data.uv_layers.new(name='UVMap')

bpy.ops.object.select_all(action='DESELECT')
bpy.ops.wm.save_as_mainfile(filepath=os.path.join(OUT, 'XiRo.blend'))
bpy.ops.export_scene.gltf(filepath=os.path.join(OUT, 'XiRo.glb'), export_format='GLB',
                          export_skins=True, export_animations=False, export_yup=True, export_apply=False)
print('verts', len(body.data.vertices), len(lantern.data.vertices))

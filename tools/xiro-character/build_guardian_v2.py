# XiRo, Guardian of Light, version 2 (Jan 1, 2027): the improved in-game Guardian, built closer to Xi's approved
# render (xiro-approved-character-final-v2): a big round helmet with a wrap-around cyan visor and headphone ear
# rings, a scarf and a long flowing cape with gold cloud embroidery, a chest tablet with a glowing X, a navy
# sash with a gold knot and tassels, cloud-trimmed tabards, rounded pauldrons, chunky gauntlets, pointed knee
# guards, shin guards with cyan lines and heavy boots with gold soles. Smooth (subdivided) shells throughout.
#
# Run: python build_guardian_v2.py OUT_DIR     (needs Blender's Python module: pip install bpy, and Pillow)
# Writes OUT_DIR/XiRo.blend, OUT_DIR/XiRo.glb and the embroidery textures.
# Same rig as version 1 (XiRo_Rig, 40 bones, same joint positions), so tools/glb_to_xiro_bin.py and every game
# read it unchanged. Blender axes: Z up, facing -Y; glTF export turns it into Y up, facing +Z. Left side is +X.
import bpy, bmesh, math, sys, os
from mathutils import Vector, Matrix
from PIL import Image, ImageDraw, ImageFilter

OUT = os.path.abspath(sys.argv[-1])
os.makedirs(OUT, exist_ok=True)
bpy.ops.wm.read_factory_settings(use_empty=True)

# ---------------- textures (cloud embroidery, drawn here) ----------------
def cloud(d, cx, cy, s, col, w):
    # a Chinese auspicious cloud: three curls and a swirl tail
    for dx, dy, r in ((-0.55, 0.1, 0.45), (0.0, -0.25, 0.55), (0.55, 0.1, 0.45)):
        x, y, rr = cx + dx * s, cy + dy * s, r * s
        d.arc((x - rr, y - rr, x + rr, y + rr), 180, 360, fill=col, width=w)
        d.arc((x - rr * 0.45, y - rr * 0.6, x + rr * 0.45, y + rr * 0.3), 0, 300, fill=col, width=max(1, w - 1))
    d.line((cx - 1.0 * s, cy + 0.1 * s, cx + 1.0 * s, cy + 0.1 * s), fill=col, width=w)
    d.arc((cx + 0.6 * s, cy + 0.1 * s, cx + 1.4 * s, cy + 0.9 * s), 270, 90, fill=col, width=w)

def cape_texture(path):
    W, H = 512, 1024
    im = Image.new('RGBA', (W, H), (206, 236, 240, 255))
    d = ImageDraw.Draw(im)
    for y in range(H):   # a soft fade to a deeper aqua toward the hem
        t = y / H
        d.line((0, y, W, y), fill=(int(214 - 60 * t * t), int(240 - 30 * t * t), int(244 - 14 * t), 255))
    gold = (196, 150, 62, 255)
    for x0 in (0, W - 18): d.rectangle((x0, 0, x0 + 17, H), fill=gold)          # gold side borders
    d.rectangle((0, H - 30, W, H), fill=gold)                                       # gold hem
    d.rectangle((0, H - 44, W, H - 38), fill=gold)
    for k, (cx, cy, s) in enumerate(((150, 700, 70), (360, 840, 90), (330, 520, 55), (120, 900, 60), (400, 330, 40))):
        cloud(d, cx, cy, s, gold, 7 if s > 50 else 5)
    im = im.filter(ImageFilter.SMOOTH)
    im.save(path)

def tabard_texture(path):
    W, H = 256, 512
    im = Image.new('RGBA', (W, H), (238, 240, 242, 255))
    d = ImageDraw.Draw(im)
    gold = (196, 150, 62, 255)
    d.rectangle((70, 0, W - 70, H), fill=(18, 52, 86, 255))                     # navy centre panel
    for x0 in (62, W - 70): d.rectangle((x0, 0, x0 + 8, H), fill=gold)
    d.rectangle((0, H - 22, W, H), fill=gold)
    cloud(d, 128, 380, 44, gold, 5)
    cloud(d, 128, 200, 30, (120, 200, 220, 255), 4)
    im.filter(ImageFilter.SMOOTH).save(path)

CAPE_PNG = os.path.join(OUT, 'guardian-cape.png'); cape_texture(CAPE_PNG)
TABARD_PNG = os.path.join(OUT, 'guardian-tabard.png'); tabard_texture(TABARD_PNG)

# ---------------- materials ----------------
def mat(name, rgb, metal=0.0, rough=0.35, emit=0.0, image=None):
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    b = m.node_tree.nodes['Principled BSDF']
    b.inputs['Base Color'].default_value = (*rgb, 1)
    b.inputs['Metallic'].default_value = metal
    b.inputs['Roughness'].default_value = rough
    if emit:
        b.inputs['Emission Color'].default_value = (*rgb, 1)
        b.inputs['Emission Strength'].default_value = emit
    if image:
        t = m.node_tree.nodes.new('ShaderNodeTexImage')
        t.image = bpy.data.images.load(image)
        m.node_tree.links.new(t.outputs['Color'], b.inputs['Base Color'])
    return m

M = {
    'white':  mat('XiRo_White',  (0.92, 0.93, 0.95), 0.05, 0.22),
    'pearl':  mat('XiRo_Pearl',  (0.80, 0.82, 0.86), 0.10, 0.30),
    'gold':   mat('XiRo_Gold',   (0.82, 0.56, 0.18), 0.9, 0.28),
    'cyan':   mat('XiRo_CyanGlow', (0.10, 0.82, 1.0), 0.0, 0.2, 2.4),
    'dark':   mat('XiRo_Joint',  (0.06, 0.07, 0.09), 0.4, 0.45),
    'navy':   mat('XiRo_Navy',   (0.05, 0.20, 0.36), 0.1, 0.5),
    'screen': mat('XiRo_Screen', (0.02, 0.03, 0.05), 0.2, 0.1),
    'cape':   mat('XiRo_Cape',   (0.82, 0.93, 0.95), 0.0, 0.6, 0.0, CAPE_PNG),
    'tabard': mat('XiRo_Tabard', (0.92, 0.93, 0.95), 0.0, 0.55, 0.0, TABARD_PNG),
    'tassel': mat('XiRo_Tassel', (0.70, 0.90, 0.95), 0.0, 0.6),
    'lamp':   mat('XiRo_LanternGlow', (1.0, 0.74, 0.38), 0.0, 0.4, 5.0),
}

pieces = []

def finish(o, m, bone, subd=0):
    if subd:
        mod = o.modifiers.new('sub', 'SUBSURF'); mod.levels = subd; mod.render_levels = subd
        bpy.context.view_layer.objects.active = o
        bpy.ops.object.modifier_apply(modifier='sub')
    o.data.materials.append(M[m])
    for p in o.data.polygons: p.use_smooth = True
    pieces.append((o, bone))
    return o

def sphere(loc, r, m, bone, seg=32, ring=16, subd=0):
    bpy.ops.mesh.primitive_uv_sphere_add(segments=seg, ring_count=ring, radius=1, location=loc)
    o = bpy.context.object
    o.scale = r if isinstance(r, tuple) else (r, r, r)
    bpy.ops.object.transform_apply(scale=True)
    return finish(o, m, bone, subd)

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

def rbox(loc, size, m, bone, bevel=0.01, rot=None, segs=4):
    bpy.ops.mesh.primitive_cube_add(size=1, location=loc)
    o = bpy.context.object
    o.scale = size
    if rot: o.rotation_euler = rot
    bpy.ops.object.transform_apply(scale=True, rotation=True)
    if bevel:
        mod = o.modifiers.new('b', 'BEVEL'); mod.width = bevel; mod.segments = segs
        bpy.ops.object.modifier_apply(modifier='b')
    return finish(o, m, bone)

def ring(loc, R, r, m, bone, axis='Z', scale=(1, 1, 1), keep=None, seg=48):
    bpy.ops.mesh.primitive_torus_add(major_radius=R, minor_radius=r, major_segments=seg, minor_segments=10,
                                     location=(0, 0, 0), rotation=(0, 0, 0))
    o = bpy.context.object
    turn = {'Z': Matrix.Identity(4), 'X': Matrix.Rotation(math.pi / 2, 4, 'Y'), 'Y': Matrix.Rotation(math.pi / 2, 4, 'X')}[axis]
    o.data.transform(Matrix.Translation(loc) @ Matrix.Diagonal((*scale, 1)) @ turn)
    o.data.update()
    if keep:
        bm = bmesh.new(); bm.from_mesh(o.data)
        bmesh.ops.delete(bm, geom=[v for v in bm.verts if not keep(v.co)], context='VERTS')
        bm.to_mesh(o.data); bm.free()
    return finish(o, m, bone)

def capsule(p1, p2, r1, r2, m, bone, verts=32):
    tube(p1, p2, r1, r2, m, bone, verts, caps=False)
    sphere(p1, r1, m, bone, 28, 14)
    sphere(p2, r2, m, bone, 28, 14)

def loft(name, prof, m, bone, seg=40, subd=1):
    """A smooth closed shell through elliptical rings: prof = [(z, rx, ry, x_offset, y_offset), ...] bottom to top."""
    bm = bmesh.new()
    rings = []
    for z, rx, ry, ox, oy in prof:
        rings.append([bm.verts.new((ox + rx * math.cos(2 * math.pi * k / seg), oy + ry * math.sin(2 * math.pi * k / seg), z))
                      for k in range(seg)])
    for a, b in zip(rings, rings[1:]):
        for k in range(seg):
            bm.faces.new((a[k], a[(k + 1) % seg], b[(k + 1) % seg], b[k]))
    bm.faces.new(list(reversed(rings[0]))); bm.faces.new(rings[-1])
    me = bpy.data.meshes.new(name); bm.to_mesh(me); bm.free()
    o = bpy.data.objects.new(name, me); bpy.context.collection.objects.link(o)
    bpy.context.view_layer.objects.active = o; o.select_set(True)
    return finish(o, m, bone, subd)

def sheet(name, rows, cols, fn, m, bone, thick=0.008):
    """A cloth sheet: fn(u, v) -> (x, y, z), u across 0..1, v down 0..1, with UVs for its texture."""
    bm = bmesh.new()
    uvl = bm.loops.layers.uv.new('UVMap')
    vs = [[bm.verts.new(fn(j / cols, i / rows)) for j in range(cols + 1)] for i in range(rows + 1)]
    for i in range(rows):
        for j in range(cols):
            f = bm.faces.new((vs[i][j], vs[i + 1][j], vs[i + 1][j + 1], vs[i][j + 1]))
            for lp, (a, b) in zip(f.loops, ((j, i), (j, i + 1), (j + 1, i + 1), (j + 1, i))):
                lp[uvl].uv = (a / cols, 1 - b / rows)
    me = bpy.data.meshes.new(name); bm.to_mesh(me); bm.free()
    o = bpy.data.objects.new(name, me); bpy.context.collection.objects.link(o)
    bpy.context.view_layer.objects.active = o; o.select_set(True)
    sol = o.modifiers.new('s', 'SOLIDIFY'); sol.thickness = thick
    bpy.ops.object.modifier_apply(modifier='s')
    return finish(o, m, bone)

# ---------------- key points (metres): the same joints as version 1 ----------------
SH = 1.439; SX = 0.206
HIP = 0.864; HX = 0.099
KNEE = 0.45; ANK = 0.095
WR = 0.715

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
    for i, f in enumerate(('Index', 'Middle', 'Ring', 'Pinky')):
        y = -0.030 + i * 0.020
        bone(f'{f}1_{s}', (hx, y, 0.625), (hx, y, 0.588), f'Hand_{s}')
        bone(f'{f}2_{s}', (hx, y, 0.588), (hx, y, 0.552), f'{f}1_{s}')
    bone(f'Thumb1_{s}', (hx - 0.014 * X, -0.038, 0.690), (hx - 0.014 * X, -0.054, 0.655), f'Hand_{s}')
    bone(f'Thumb2_{s}', (hx - 0.014 * X, -0.054, 0.655), (hx - 0.014 * X, -0.062, 0.625), f'Thumb1_{s}')
    kx = HX * X
    bone(f'Thigh_{s}', (kx, 0, HIP), (kx, 0, KNEE), 'Pelvis')
    bone(f'Shin_{s}', (kx, 0, KNEE), (kx, 0, ANK), f'Thigh_{s}')
    bone(f'Foot_{s}', (kx, 0, ANK), (kx, -0.09, 0.035), f'Shin_{s}')
    bone(f'Toe_{s}', (kx, -0.09, 0.035), (kx, -0.17, 0.03), f'Foot_{s}')
bpy.ops.object.mode_set(mode='OBJECT')

# ---------------- head: big, round, smooth helmet ----------------
HC = (0, 0.004, 1.632)
sphere(HC, (0.150, 0.158, 0.168), 'white', 'Head', 64, 32)
# faint panel seams (pearl) over the crown, like the render's helmet lines
for X in (0.055, -0.055):
    k = math.sqrt(1 - (X / 0.150) ** 2)   # the helmet's section at this x
    ring((X, 0.004, 1.632), 1.0, 0.0022, 'pearl', 'Head', 'X', (1, 0.158 * k + 0.001, 0.168 * k + 0.001), lambda c: c.z > 1.66 and c.y > -0.12, 64)
ring((0, 0.004, 1.632), 1.0, 0.0022, 'pearl', 'Head', 'Z', (0.1505, 0.1585, 1), lambda c: c.y > 0.02, 64)
# wrap-around visor: a dark recessed band with a glowing cyan strip, from ear to ear across the face
vis = lambda c: c.y < 0.05
ring((0, 0.004, 1.612), 1.0, 0.026, 'dark', 'Head', 'Z', (0.146, 0.154, 1.0), vis, 96)
ring((0, 0.004, 1.612), 1.0, 0.0115, 'cyan', 'Head', 'Z', (0.163, 0.171, 1.0), lambda c: c.y < 0.03, 96)
# ear pods: headphone rings (gold rim, cyan ring, white cap), as in the render
for X in (1, -1):
    tube((0.130 * X, 0.012, 1.620), (0.168 * X, 0.012, 1.620), 0.066, 0.060, 'white', 'Head', 40)
    ring((0.169 * X, 0.012, 1.620), 0.058, 0.010, 'gold', 'Head', 'X')
    ring((0.171 * X, 0.012, 1.620), 0.040, 0.006, 'cyan', 'Head', 'X')
    tube((0.166 * X, 0.012, 1.620), (0.176 * X, 0.012, 1.620), 0.034, 0.030, 'white', 'Head', 28)
    ring((0.150 * X, 0.012, 1.620), 0.066, 0.006, 'gold', 'Head', 'X')

# ---------------- neck and scarf ----------------
for k in range(5):   # ribbed dark neck
    ring((0, 0.012, 1.405 + k * 0.022), 0.040, 0.010, 'dark', 'Neck', 'Z')
tube((0, 0.012, 1.39), (0, 0.012, 1.50), 0.036, 0.034, 'dark', 'Neck', 24)
ring((0, 0.010, 1.415), 0.070, 0.022, 'white', 'Torso', 'Z', (1.05, 1, 1.5))       # mandarin collar
ring((0, 0.010, 1.440), 0.078, 0.005, 'gold', 'Torso', 'Z', (1.05, 1, 1))
ring((0, 0.010, 1.405), 0.086, 0.026, 'tassel', 'Torso', 'Z', (1.15, 1.05, 1.0))   # scarf round the neck
# frog button and medallion with a cyan gem on the collar (wearer's right)
sphere((-0.040, -0.082, 1.405), 0.013, 'gold', 'Torso', 16, 8)
sphere((-0.098, -0.092, 1.372), 0.020, 'gold', 'Torso', 24, 12)
sphere((-0.098, -0.108, 1.372), 0.011, 'cyan', 'Torso', 16, 8)
tube((-0.098, -0.100, 1.352), (-0.102, -0.104, 1.300), 0.004, 0.004, 'gold', 'Torso', 8)
tube((-0.102, -0.104, 1.300), (-0.102, -0.106, 1.265), 0.006, 0.012, 'tassel', 'Torso', 12)

# ---------------- torso: chest armour, waist ----------------
loft('torso', [(1.00, 0.118, 0.088, 0, 0.004), (1.06, 0.112, 0.084, 0, 0.004), (1.13, 0.124, 0.090, 0, 0.002),
               (1.21, 0.160, 0.108, 0, -0.004), (1.30, 0.180, 0.118, 0, -0.008), (1.37, 0.178, 0.112, 0, -0.004),
               (1.42, 0.140, 0.092, 0, 0.004), (1.445, 0.080, 0.066, 0, 0.008)], 'white', 'Torso', 48, 2)
sphere((0, -0.040, 1.300), (0.140, 0.085, 0.115), 'white', 'Torso', 40, 20)          # chest plate
ring((0, 0.002, 1.150), 1.0, 0.006, 'dark', 'Torso', 'Z', (0.130, 0.094, 1))         # plate gap
for X in (1, -1):   # cyan piping down the flanks and under the chest plate
    ring((0, 0.006, 1.275), 1.0, 0.0045, 'cyan', 'Torso', 'Y', (0.184, 1, 0.182),
         lambda c, X=X: c.x * X > 0.12 and 1.16 < c.z < 1.38, 64)
    ring((0, -0.040, 1.300), 1.0, 0.004, 'gold', 'Torso', 'Y', (0.141, 1, 0.116),
         lambda c, X=X: c.x * X > 0.07 and c.z < 1.30, 64)
# chest tablet with a glowing X (gold frame, rounded)
TY = -0.122
rbox((0, TY, 1.290), (0.160, 0.024, 0.205), 'gold', 'Torso', 0.010)
rbox((0, TY - 0.011, 1.290), (0.140, 0.006, 0.183), 'screen', 'Torso', 0.006)
for a in (0.64, -0.64):
    rbox((0, TY - 0.016, 1.290), (0.022, 0.005, 0.135), 'cyan', 'Torso', 0.002, (0, a, 0))
# back: a slim power pack behind the cape
rbox((0, 0.118, 1.270), (0.180, 0.050, 0.200), 'white', 'Torso', 0.02)

# ---------------- sash, knot, tassels, tabards ----------------
ring((0, 0.0, 0.965), 0.118, 0.030, 'navy', 'Pelvis', 'Z', (1, 0.80, 1.0))
ring((0, 0.0, 1.000), 0.124, 0.009, 'gold', 'Pelvis', 'Z', (1.02, 0.82, 1.0))
ring((0, 0.0, 0.932), 0.124, 0.008, 'gold', 'Pelvis', 'Z', (1.02, 0.82, 1.0))
ring((0, 0.0, 0.985), 0.125, 0.006, 'cyan', 'Pelvis', 'Z', (1.03, 0.83, 1.0), lambda c: c.y < 0)
# the knot: gold loops and a gem, hanging cords with gold beads and white tassels (left hip)
KX = 0.035
for a in (0, 1.3, -1.3):
    ring((KX + 0.02 * math.sin(a), -0.108, 0.965 + 0.02 * math.cos(a)), 0.014, 0.004, 'gold', 'Pelvis', 'Y')
sphere((KX, -0.112, 0.965), 0.010, 'cyan', 'Pelvis', 16, 8)
for dx, length in ((0.0, 0.19), (0.028, 0.24)):
    x = KX + dx
    tube((x, -0.112, 0.950), (x, -0.116, 0.950 - length), 0.0035, 0.0035, 'gold', 'Pelvis', 8)
    sphere((x, -0.116, 0.950 - length * 0.5), 0.010, 'gold', 'Pelvis', 16, 8)
    rbox((x, -0.118, 0.950 - length * 0.72), (0.016, 0.006, 0.036), 'cyan', 'Pelvis', 0.002)
    tube((x, -0.116, 0.950 - length), (x, -0.117, 0.950 - length - 0.085), 0.006, 0.022, 'tassel', 'Pelvis', 20)
loft('hips', [(0.80, 0.090, 0.070, 0, 0.006), (0.84, 0.122, 0.088, 0, 0.006), (0.90, 0.128, 0.092, 0, 0.006),
              (0.96, 0.118, 0.088, 0, 0.004), (1.01, 0.112, 0.084, 0, 0.004)], 'white', 'Pelvis', 40, 2)
# tabards front and back: cloth panels with the cloud-trim texture
for side, yb in ((-1, -0.092), (1, 0.094)):
    sheet('tabard', 8, 6, lambda u, v, side=side, yb=yb: (
        (u - 0.5) * (0.17 + 0.05 * v), yb * (1 + 0.5 * v * v) + side * 0.02 * math.sin(u * math.pi), 0.945 - v * 0.34),
        'tabard', 'Pelvis', 0.006)

# ---------------- cape: long, flowing to his left, gold edges and clouds ----------------
def cape_pt(u, v):
    x0 = (u * 2 - 1)
    half = 0.17 + 0.22 * v
    sway = 0.16 * v * v                                   # sweeps toward his left (+X) and back, as in the render
    x = x0 * half + sway
    y = 0.135 + 0.10 * v * v + 0.06 * (1 - x0 * x0) * (0.3 + v) + 0.03 * math.sin(x0 * 5.0 + v * 4.0) * v
    z = 1.43 - v * 0.92
    return (x, y, z)
sheet('cape', 28, 22, cape_pt, 'cape', 'Torso', 0.007)
# scarf tail over the left shoulder, falling behind
sheet('scarf', 14, 4, lambda u, v: (0.11 + 0.10 * v + (u - 0.5) * 0.09, 0.04 + 0.16 * v, 1.42 - v * 0.55), 'cape', 'Torso', 0.006)

# ---------------- arms ----------------
for s, X in (('L', 1), ('R', -1)):
    sx = SX * X; hx = 0.225 * X
    ex = (sx + hx) / 2; EL = (SH + WR) / 2 + 0.012
    sphere((sx, 0, SH - 0.025), 0.052, 'dark', f'Shoulder_{s}', 24, 12)
    # rounded pauldron, gold rim, cyan cloud-ring emblem
    sphere((sx + 0.014 * X, 0.0, SH - 0.002), (0.094, 0.090, 0.074), 'white', f'UpperArm_{s}', 40, 20)
    ring((sx + 0.014 * X, 0.0, SH - 0.034), 0.088, 0.008, 'gold', f'UpperArm_{s}', 'Z')
    ring((sx + 0.090 * X, 0.0, SH - 0.010), 0.036, 0.006, 'cyan', f'UpperArm_{s}', 'X')
    ring((sx + 0.092 * X, 0.0, SH - 0.010), 0.022, 0.004, 'gold', f'UpperArm_{s}', 'X')
    loft('upperarm', [(EL + 0.02, 0.046, 0.046, ex, 0), (EL + 0.12, 0.054, 0.052, (ex * 0.6 + sx * 0.4), 0),
                      (SH - 0.06, 0.056, 0.054, sx, 0), (SH - 0.03, 0.050, 0.048, sx, 0)], 'white', f'UpperArm_{s}', 32, 1)
    ring((ex, 0, EL + 0.045), 0.050, 0.005, 'cyan', f'UpperArm_{s}')
    sphere((ex, 0, EL), 0.042, 'dark', {f'UpperArm_{s}': 0.5, f'Forearm_{s}': 0.5}, 20, 10)
    # gauntlet: wider toward the wrist, gold cuff and cyan ring
    loft('forearm', [(WR + 0.02, 0.054, 0.052, hx, 0), (WR + 0.08, 0.064, 0.060, hx, 0), (EL - 0.08, 0.058, 0.056, (hx + ex) / 2, 0),
                     (EL - 0.025, 0.046, 0.046, ex, 0)], 'white', f'Forearm_{s}', 32, 1)
    ring((hx, 0, WR + 0.030), 0.062, 0.011, 'gold', f'Forearm_{s}')
    ring((hx, 0, WR + 0.052), 0.060, 0.006, 'cyan', f'Forearm_{s}')
    ring((hx, 0, WR + 0.012), 0.050, 0.010, 'dark', f'Forearm_{s}')
    sphere((hx, 0, WR), 0.028, 'dark', {f'Forearm_{s}': 0.5, f'Hand_{s}': 0.5}, 16, 8)
    # hand: a chunky armoured palm, segmented fingers with dark knuckles
    rbox((hx, -0.002, 0.668), (0.040, 0.082, 0.088), 'white', f'Hand_{s}', 0.016)
    rbox((hx + 0.021 * X, -0.002, 0.672), (0.006, 0.070, 0.060), 'pearl', f'Hand_{s}', 0.003)
    for i, f in enumerate(('Index', 'Middle', 'Ring', 'Pinky')):
        y = -0.030 + i * 0.020
        r = 0.0118 if f != 'Pinky' else 0.0100
        capsule((hx, y, 0.621), (hx, y, 0.590), r, r, 'white', f'{f}1_{s}', 20)
        sphere((hx, y, 0.589), r * 0.92, 'dark', {f'{f}1_{s}': 0.5, f'{f}2_{s}': 0.5}, 12, 6)
        capsule((hx, y, 0.586), (hx, y, 0.556), r * 0.96, r * 0.86, 'white', f'{f}2_{s}', 20)
    tx = hx - 0.014 * X
    capsule((tx, -0.038, 0.688), (tx, -0.054, 0.657), 0.0135, 0.0125, 'white', f'Thumb1_{s}', 20)
    capsule((tx, -0.055, 0.653), (tx, -0.062, 0.628), 0.0125, 0.011, 'white', f'Thumb2_{s}', 20)

# ---------------- legs ----------------
for s, X in (('L', 1), ('R', -1)):
    kx = HX * X
    sphere((kx, 0, HIP), 0.075, 'white', {f'Thigh_{s}': 0.7, 'Pelvis': 0.3}, 28, 14)
    loft('thigh', [(KNEE + 0.05, 0.052, 0.054, kx, 0.004), (KNEE + 0.14, 0.066, 0.068, kx, -0.002), (HIP - 0.10, 0.078, 0.078, kx, -0.004),
                   (HIP - 0.01, 0.074, 0.074, kx, 0.0)], 'white', f'Thigh_{s}', 36, 1)
    ring((kx, 0, KNEE + 0.11), 0.062, 0.005, 'gold', f'Thigh_{s}')
    # knee: dark joint with a cyan disc, a pointed white knee guard with a gold edge
    sphere((kx, 0.006, KNEE), 0.054, 'dark', {f'Thigh_{s}': 0.5, f'Shin_{s}': 0.5}, 20, 10)
    ring((kx + 0.052 * X, 0.006, KNEE), 0.032, 0.006, 'cyan', {f'Thigh_{s}': 0.5, f'Shin_{s}': 0.5}, 'X')
    ring((kx - 0.052 * X, 0.006, KNEE), 0.028, 0.005, 'cyan', {f'Thigh_{s}': 0.5, f'Shin_{s}': 0.5}, 'X')
    o = sphere((kx, -0.050, KNEE + 0.020), (0.055, 0.026, 0.080), 'white', f'Thigh_{s}', 28, 14)
    ring((kx, -0.054, KNEE + 0.020), 1.0, 0.0045, 'gold', f'Thigh_{s}', 'Y', (0.057, 1, 0.082))
    # shin guard: flares at the calf, cyan lines front and side, gold top edge
    loft('shin', [(0.17, 0.056, 0.060, kx, 0.004), (0.24, 0.062, 0.068, kx, -0.004), (0.32, 0.070, 0.080, kx, -0.012),
                  (0.39, 0.066, 0.074, kx, -0.006), (KNEE - 0.035, 0.054, 0.056, kx, 0.004)], 'white', f'Shin_{s}', 36, 1)
    tube((kx, -0.078, 0.37), (kx, -0.070, 0.21), 0.0055, 0.0045, 'cyan', f'Shin_{s}', 8)
    tube((kx + 0.067 * X, 0.004, 0.38), (kx + 0.058 * X, 0.004, 0.21), 0.0045, 0.0045, 'cyan', f'Shin_{s}', 8)
    ring((kx, 0.004, 0.400), 0.068, 0.006, 'gold', f'Shin_{s}')
    # boot cuff, ankle discs
    ring((kx, 0.004, 0.180), 0.064, 0.014, 'white', f'Shin_{s}')
    ring((kx, 0.004, 0.164), 0.064, 0.006, 'gold', f'Shin_{s}')
    sphere((kx, 0.01, ANK), 0.048, 'dark', {f'Shin_{s}': 0.5, f'Foot_{s}': 0.5}, 20, 10)
    for X2 in (1, -1):
        tube((kx + 0.048 * X2, 0.01, ANK), (kx + 0.058 * X2, 0.01, ANK), 0.030, 0.027, 'white', f'Foot_{s}', 24)
        ring((kx + 0.059 * X2, 0.01, ANK), 0.024, 0.005, 'gold', f'Foot_{s}', 'X')
        ring((kx + 0.060 * X2, 0.01, ANK), 0.012, 0.003, 'cyan', f'Foot_{s}', 'X')
    # heavy boot: rounded shell, gold sole rim, cyan glow strip
    rbox((kx, -0.028, 0.064), (0.115, 0.160, 0.110), 'white', f'Foot_{s}', 0.045, segs=6)
    rbox((kx, -0.132, 0.045), (0.110, 0.090, 0.082), 'white', f'Toe_{s}', 0.038, segs=6)
    rbox((kx, -0.048, 0.012), (0.124, 0.290, 0.024), 'gold', {f'Foot_{s}': 0.6, f'Toe_{s}': 0.4}, 0.010)
    rbox((kx, -0.052, 0.030), (0.120, 0.282, 0.008), 'cyan', {f'Foot_{s}': 0.6, f'Toe_{s}': 0.4}, 0.003)
    rbox((kx, -0.110, 0.095), (0.070, 0.050, 0.010), 'gold', f'Foot_{s}', 0.004)

# ---------------- join, weight, parent ----------------
def weigh(o, w):
    w = w if isinstance(w, dict) else {w: 1.0}
    for name, val in w.items():
        g = o.vertex_groups.get(name) or o.vertex_groups.new(name=name)
        g.add(list(range(len(o.data.vertices))), val, 'REPLACE')

def join(name):
    for o, w in pieces: weigh(o, w)
    bpy.ops.object.select_all(action='DESELECT')
    for o, _ in pieces:
        o.select_set(True)
        if not o.data.uv_layers: o.data.uv_layers.new(name='UVMap')   # flat parts: any UV, their colour is flat
    bpy.context.view_layer.objects.active = pieces[0][0]
    bpy.ops.object.join()
    o = bpy.context.object; o.name = name; o.data.name = name
    pieces.clear()
    return o

body = join('XiRo')

# ---------------- lantern (right hand; only the game Lantern shows one, XiWorld leaves it out) ----------------
LX = -0.225
tube((LX, -0.02, 0.62), (LX, -0.02, 0.56), 0.0035, 0.0035, 'gold', 'Hand_R', 8)
ring((LX, -0.02, 0.545), 0.014, 0.003, 'gold', 'Hand_R', 'Y')
tube((LX, -0.02, 0.53), (LX, -0.02, 0.50), 0.022, 0.022, 'gold', 'Hand_R', 12)
tube((LX, -0.02, 0.50), (LX, -0.02, 0.475), 0.040, 0.078, 'gold', 'Hand_R', 6)
tube((LX, -0.02, 0.475), (LX, -0.02, 0.29), 0.068, 0.068, 'lamp', 'Hand_R', 6)
for k in range(6):
    a = k * math.pi / 3
    tube((LX + 0.069 * math.cos(a), -0.02 + 0.069 * math.sin(a), 0.475), (LX + 0.069 * math.cos(a), -0.02 + 0.069 * math.sin(a), 0.29), 0.004, 0.004, 'gold', 'Hand_R', 6)
tube((LX, -0.02, 0.29), (LX, -0.02, 0.27), 0.078, 0.060, 'gold', 'Hand_R', 6)
tube((LX, -0.02, 0.245), (LX, -0.02, 0.17), 0.006, 0.020, 'tassel', 'Hand_R', 16)
lantern = join('Lantern')

for o in (body, lantern):
    o.parent = arm
    mod = o.modifiers.new('Armature', 'ARMATURE'); mod.object = arm

bpy.ops.object.select_all(action='DESELECT')
bpy.ops.wm.save_as_mainfile(filepath=os.path.join(OUT, 'XiRo.blend'))
bpy.ops.export_scene.gltf(filepath=os.path.join(OUT, 'XiRo.glb'), export_format='GLB',
                          export_skins=True, export_animations=False, export_yup=True, export_apply=False)
print('verts', len(body.data.vertices), len(lantern.data.vertices), 'materials', len(body.data.materials))

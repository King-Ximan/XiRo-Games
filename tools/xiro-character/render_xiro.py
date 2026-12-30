# Renders preview pictures of XiRo.blend. Run: python3 render_xiro.py OUT_DIR
import bpy, math, sys, os
from mathutils import Vector, Euler
OUT = sys.argv[-1]
bpy.ops.wm.open_mainfile(filepath=os.path.join(OUT, 'XiRo.blend'))
sc = bpy.context.scene
sc.render.engine = 'CYCLES'
sc.cycles.device = 'CPU'
sc.cycles.samples = 40
try: sc.cycles.use_denoising = True
except Exception: pass
sc.render.resolution_x, sc.render.resolution_y = 640, 960
sc.view_settings.view_transform = 'Standard'; sc.view_settings.look = 'None'
sc.view_settings.exposure = -1.6
w = bpy.data.worlds.new('w'); sc.world = w; w.use_nodes = True
w.node_tree.nodes['Background'].inputs[0].default_value = (0.93, 0.95, 0.97, 1)
w.node_tree.nodes['Background'].inputs[1].default_value = 0.6
bpy.ops.mesh.primitive_plane_add(size=6)
fl = bpy.context.object; m = bpy.data.materials.new('floor'); m.use_nodes = True
m.node_tree.nodes['Principled BSDF'].inputs['Base Color'].default_value = (0.9, 0.92, 0.95, 1)
fl.data.materials.append(m)
for loc, e in (((-2, -3, 3), 600), ((3, -1, 2.5), 250), ((0, 3, 3), 300)):
    bpy.ops.object.light_add(type='AREA', location=loc); L = bpy.context.object
    L.data.energy = e; L.data.size = 2
    L.rotation_euler = (Vector((0, 0, 1.0)) - Vector(loc)).to_track_quat('-Z', 'Y').to_euler()
bpy.ops.object.camera_add(); cam = bpy.context.object; sc.camera = cam
cam.data.lens = 58
def shoot(name, ang, dist=3.9, tz=0.92, h=1.15):
    a = math.radians(ang)
    cam.location = (dist * math.sin(a), -dist * math.cos(a), h)
    cam.rotation_euler = (Vector((0, 0, tz)) - cam.location).to_track_quat('-Z', 'Y').to_euler()
    sc.render.filepath = os.path.join(OUT, name)
    bpy.ops.render.render(write_still=True)
rig = bpy.data.objects['XiRo_Rig']
shoot('xiro-preview-front.png', 0)
shoot('xiro-preview-three-quarter.png', 35)
shoot('xiro-preview-back.png', 160)
# a pose that bends the elbows, wrist, fingers, knee and ankle
pb = rig.pose.bones
def rot(n, x=0, y=0, z=0):
    b = pb[n]; b.rotation_mode = 'XYZ'; b.rotation_euler = (math.radians(x), math.radians(y), math.radians(z))
rot('UpperArm_R', -40, 0, -15); rot('Forearm_R', -45); rot('Hand_R', 20)
rot('UpperArm_L', 20, 0, 0); rot('Forearm_L', -95); rot('Hand_L', -25)
for f in ('Index', 'Middle', 'Ring', 'Pinky'):
    rot(f'{f}1_L', -70); rot(f'{f}2_L', -80)
rot('Thumb1_L', -30); rot('Thumb2_L', -40)
rot('Thigh_L', -50); rot('Shin_L', 70); rot('Foot_L', -20)
rot('Torso', 0, 0, 12); rot('Head', 8, 0, -10)
shoot('xiro-preview-joints-pose.png', 12)

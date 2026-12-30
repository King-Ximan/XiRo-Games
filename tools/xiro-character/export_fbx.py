# Exports XiRo.blend as XiRo.fbx for Unity (Unity imports FBX with no extra package).
import bpy, sys, os
OUT = sys.argv[-1]
bpy.ops.wm.open_mainfile(filepath=os.path.join(OUT, 'XiRo.blend'))
bpy.ops.export_scene.fbx(filepath=os.path.join(OUT, 'XiRo.fbx'), use_selection=False,
    object_types={'ARMATURE', 'MESH'}, add_leaf_bones=False, bake_anim=False,
    apply_scale_options='FBX_SCALE_ALL', axis_forward='-Z', axis_up='Y', primary_bone_axis='Y', secondary_bone_axis='X')

# XiRo character model

`XiRo.glb` is Xi's approved XiRo, "Guardian of Light" (final design, Dec 30, 2026): a slim, tall
white robot with gold and cyan accents, a plain slim head with a glowing cyan visor band (no screen
face, no fin, no charm), a chest tablet with a glowing X, and a lantern in the right hand. It is the
character for all XiRo games and game art from now on.

- Units: metres, 1.80 m tall, standing on the ground, facing +Z, XiRo's left at +X (glTF Y up).
- Meshes: `XiRo` (the body, skinned) and `Lantern` (skinned to `Hand_R`, so it can be hidden).
- Rig `XiRo_Rig`, 40 bones: Pelvis, Torso, Neck, Head; per side (`_L`, `_R`) Shoulder, UpperArm,
  Forearm, Hand (wrist), Thumb1-2, Index1-2, Middle1-2, Ring1-2, Pinky1-2, Thigh, Shin, Foot (ankle), Toe.
- Materials: XiRo_White, XiRo_Gold, XiRo_CyanGlow, XiRo_Joint, XiRo_Navy, XiRo_Screen, XiRo_Cape,
  XiRo_LanternGlow (glowing ones carry emission).

The games' `Assets/xiro.bin` (XiWorld, Lantern; Redline and Sentinel use Lantern's copy) is made
from it:

    python tools/glb_to_xiro_bin.py Shared/Models/XiRo.glb XiWorld/Assets/xiro.bin
    copy XiWorld\Assets\xiro.bin Lantern\Assets\xiro.bin

The model itself is built in code with Blender (`pip install bpy`):
`python tools/xiro-character/build_xiro.py OUT_DIR` writes XiRo.blend and XiRo.glb, and
`python tools/xiro-character/render_xiro.py OUT_DIR` renders preview pictures.
`python tools/xiro-character/export_fbx.py OUT_DIR` writes XiRo.fbx (for Unity, which imports FBX with no extra package).

Lantern 1.9 uses the same model with its joints for the games' skinned drawing:

    python tools/glb_to_xiro_bin.py Shared/Models/XiRo.glb Lantern/Assets/xiro-guardian.bin --skin

The SKIN chunk maps the 40 bones onto the games' 46 (shoulders move with the upper arms, the neck and
head with the torso; each finger's third joint is a short tip that moves nothing).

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

## Guardian, version 2 (Jan 1, 2027: the XiRo of Lantern 1.9.1, Redline 0.1.2 and Sentinel 0.2.2)

Xi, after playing XiWorld 1.43.2: the in-game Guardian should look like the render, with better graphics, in
every XiRo game. `XiRo-Guardian-v2.glb` is built closer to the approved render: a big round helmet with a
wrap-around cyan visor and headphone ear rings, a scarf and a long cape with gold cloud embroidery, the chest
tablet with the glowing X, a navy sash with a gold knot and tassels, cloud-trimmed tabards, rounded pauldrons,
chunky gauntlets, pointed knee guards, shin guards with cyan lines and heavy boots with gold soles. Pictures:
`docs/art/guardian-v2/`. Same 40-bone rig and joint positions as version 1.

XiWorld (Xi, Jan 1): the roaming world keeps the older, lifelike XiRo robot with his bending fingers, wrists and
ankles (`XiWorld/Assets/xiro.bin`, as in XiWorld 1.43.0 and 1.43.1, restored in 1.43.3). Going into a XiRo game
from the Gamebar switches to the anime Guardian. Lantern, Redline and Sentinel package `xiro-guardian-v2.bin`
through their `.vcxproj`. It has no SKIN chunk: Xi's call (Jan 1) is that the finger, wrist and
ankle bending stays with the old XiRo, so the Guardian moves his arms and legs as whole parts. The other files
are kept: `Lantern/Assets/xiro-guardian.bin` (Guardian version 1 with the joints) and `Lantern/Assets/xiro.bin`
(the older XiRo without the joint chunk).

    python tools/xiro-character/build_guardian_v2.py OUT_DIR           (pip install bpy pillow)
    python tools/glb_to_xiro_bin.py OUT_DIR/XiRo.glb Shared/Models/xiro-guardian-v2.bin

The converter now keeps a material's base-colour texture (the embroidered cape and tabards) in a 1024 x 1024
atlas; plain materials stay flat colours. The lantern mesh is left out of the runtime file, as before.

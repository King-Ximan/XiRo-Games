# Xi's Tripo models for XiRo: Sentinel

Drop GLB files here (exported from Tripo 3D / hyper3d.ai) and push. The build converts them
(`tools/convert_model.py`) and the game draws them in place of its placeholder shapes. Any model
that isn't here yet keeps its placeholder, so they can arrive one at a time.

| File name | What it is | Size in game |
|---|---|---|
| `arm-blaster.glb` | XiRo's arm blaster (forearm cannon) | 0.5 m long |
| `energy-rifle.glb` | XiRo's energy rifle | 0.9 m long |
| `sword.glb` | XiRo's sword (optional: the white sword robot's sword is used now) | 0.9 m long |
| `ninja-star.glb` | a ninja star | 0.28 m across |
| `drone.glb` | rogue hover drone | 0.6 m tall |
| `sentry.glb` | sentry walker robot | 2.2 m tall |
| `crusher.glb` | crusher, the heavy melee robot | 3.1 m tall |
| `warden.glb` | the Warden, the four-legged boss walker | 9 m tall |
| `relay.glb` | jammer relay pylon (mission 2) | 5.5 m tall |

Names are matched loosely (case, spaces, dashes and underscores don't matter; `blaster`, `rifle`,
`shuriken`, `boss`, `jammer` work too).

How to export them:
- GLB, one file per model, with its base-colour texture inside. Turn **Draco compression off**
  (Draco files are skipped).
- Machines standing upright and facing forward (+Z, Tripo's default front). Weapons pointing
  forward along +Z, barrel or blade first. If one comes out turned, add a line to `turn.txt`
  here, for example `drone 90` (degrees, around the vertical axis).
- Real-world size doesn't matter; the game scales each one to the size above.
- Very dense meshes work, but under about 150,000 triangles each keeps the Xbox Series S at 60 fps.

XiRo himself still uses Xi's XiRo.glb (already in the game as `Lantern/Assets/xiro.bin`).

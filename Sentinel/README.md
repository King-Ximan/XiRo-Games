# XiRo: Sentinel

A XiRo-VR first-person shooter for Xbox Developer Mode and Windows 10 / 11 PCs, with VR on a PC
headset. Xi World at night: XiRo, the city's Sentinel, guards the streets from rogue drones and
robots that a hijacking signal (the Static) has turned against the city. Machines only.

It is its own package (`XiRo.Sentinel`) with its own tile, built by
`.github/workflows/build-sentinel.yml` and released as `sentinel-v<version>`. Code is C++ and
DirectX 11 (UWP), built on XiRo: Lantern Over Victoria's renderer (HDR, shadows, reflections in the
wet streets, bloom, rain, dynamic resolution) and its PC headset mode (OpenXR).

PS4 / PSVR: not built here. That needs Sony's licensed tools through PlayStation Partners; the game
is written so a port can follow.

## Ways to play

| Mode | What happens |
|---|---|
| Campaign 1 · Night Watch | Clear the drones over the plaza, switch the spire's beacon back on, hold the plaza, bring down a crusher |
| Campaign 2 · Static Relays | Follow the marker to three jammer relays in the streets and destroy them, then survive an ambush |
| Campaign 3 · The Warden | Hold the plaza, then fight the Warden: shoot its core when it opens after each attack |
| Wave defense | Endless waves in the plaza, harder each time; the Warden comes every tenth wave. Best wave is kept |
| Target range | Sixty seconds of holographic targets; quick hits build a combo. Best score is kept |

## Weapons

| Weapon | Use |
|---|---|
| Arm blaster | Strong single shots, never runs dry, overheats if you fire too fast |
| Energy rifle | Full auto, 36-cell clip; wrecks drop energy cells |
| Sword | Cuts anything close, and knocks bolts back at the machines |
| Ninja stars | Curve toward the machine nearest the crosshair; ten, and they grow back |

Sentry and crusher heads take double damage; the Warden's core takes triple when it vents.

## Controls

| Xbox controller | Keyboard and mouse | Action |
|---|---|---|
| Left stick / click | WASD / Shift | Move / sprint |
| Right stick | Mouse | Look (aim assist on a controller, in Settings) |
| RT | Left click | Fire (hold for the rifle) |
| LT | Right click or V | Aim down the sights |
| RB | C, mouse wheel, 1 to 4 | Next weapon |
| LB | Z | Throw a ninja star |
| X | E | Sword |
| D-pad right | R | Reload |
| D-pad down | G | Visor pulse: marks every machine for a few seconds |
| A (twice: super jump) | Space | Jump |
| B | Q | Dodge |
| Y | F | Fly (A up, B down) |
| D-pad up | B | Dirt bike |
| View | Tab | First / third person |
| Menu | Enter or P | Pause |
| | H / Home | VR headset on or off / recenter (PC) |

Voice: say "reload", "rifle", "blaster", "sword", "stars", "throw", "scan", "fire", "fly",
"bike", "status", "hint", "start", "headset on", "recenter" and more. XiRo answers out loud, and
the mission lines are voiced; subtitles are off unless turned on in Settings.

## Screen, 3D and VR

Full screen by default. Settings > Screen turns on 3D for 3D glasses or a 3D TV. On a PC with a
headset, "headset on" (or H) shows the game in the headset: your head aims, the HUD floats in front
of you, and the monitor shows your left eye for streaming. The Xbox has no headset support in
Developer Mode.

## Xi's Tripo models

See [Models/README.md](Models/README.md): drop GLB files into `Sentinel/Models` and push.

## Files

`Game.h` (everything), `GameSetup.cpp` (device, quality), `GameWorld.cpp` (Xi World),
`GameLogic.cpp` (frame, input, moves, settings), `GameCombat.cpp` (weapons, machines, bolts),
`GameModes.cpp` (campaign, waves, range), `GameRender.cpp` (passes), `GameActors.cpp`
(weapons, machines and shots drawn), `GameHud.cpp`, `GameVoice.cpp`, `GameHeadset.cpp`,
`Models.cpp` (Tripo models), `tools/convert_model.py` (GLB to `.xmdl`).

## VR controllers and the gun stock (0.2)

With VR controllers in a PC headset, the weapons follow your hands: guns aim where the trigger hand
points (a gun stock's front grip steadies the aim through both hands), the sword cuts when you swing
it, and stars fly where you point or the way you throw. "calibrate gun", "switch gun hand".
See `docs/VR_CONTROLLERS.md`. Untested on real hardware; the PSVR Aim controller itself is not supported.

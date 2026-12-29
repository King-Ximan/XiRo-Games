# XiRo: Redline

A XiRo VR racing game for Xbox Developer Mode and Windows 10 / 11 PCs, made for racing wheels,
pedals and sim rigs. C++ / DirectX 11, a CoreApplication UWP app like XiWorld and Lantern.
PS4 / PSVR comes later, once the PlayStation Partners application goes through.

Status: 0.1, the first playable build. Not yet tested on an Xbox, a PC, a racing wheel or a headset.

## The game

- **Vehicles:** XiRo's dirt bike, the Redline GT street car (560 Nm, rear-wheel drive) and the
  XiRo hover racer (thrust and air brakes, no wheels).
- **Tracks:** Victoria Harbour at night (wet waterfront streets, a flyover, the skyline across the
  water), Xi World Streets at dusk (hard corners and a hill street) and Ridge Run, an off-road
  dirt course over the hillside with a jump on the crest.
- **Modes:** quick race against up to 7 computer drivers (Easy, Normal, Hard), time trial against
  a ghost of your best lap, and a three-race championship (10-8-6-5-4-3-2-1 points).
- **Views:** chase, close chase, cockpit and bumper. The cockpit view is the one for sim rigs and VR.

## Controls

| | Racing wheel | Controller | Keyboard |
|---|---|---|---|
| Steer / throttle / brake | wheel, pedals | left stick, RT, LT | arrows or WASD |
| Gears (manual) | paddles or H shifter | RB / LB | E / Q |
| Handbrake | handbrake lever or button 4 | A | Space |
| Camera / look back | buttons 1 / 2 | Y / B | C / B |
| Back on the track | button 3 | X | R |
| Pause | Menu | Menu | Esc or P |

Racing wheels work through Windows' racing wheel support on Xbox and PC, with force feedback
(strength and direction in Settings) and the clutch. A PC wheel or pedal set that Windows shows
only as a plain game controller can be set up once in Settings > Wheel setup.

## Screens and headsets

Full screen is the default. Settings > Screen also has 3D glasses (side by side) and 3D TVs
(top and bottom). On a PC, H or Settings > VR headset starts an OpenXR headset (a runtime that
serves store apps, such as Windows Mixed Reality); you sit in the cockpit and Home recenters.

## Tripo 3D models

The built-in vehicles are placeholders made in code. Xi's Tripo models replace them:

| File | Replaces |
|---|---|
| `car.glb` | Redline GT street car |
| `bike.glb` | XiRo's dirt bike |
| `hover.glb` | XiRo hover racer |
| `rider.glb` (optional) | XiRo seated in the car |

Format: GLB (glTF binary) with its textures inside (PNG or JPEG), no Draco or meshopt
compression, front facing +Z (or set a turn in `Assets/Models/models.txt`). The game scales
each model to its vehicle, so real-world size isn't needed. Keep each under about 300,000
triangles for the Series S.

Put them in `Redline/Assets/Models/` to build them into the next release, or in the game's
`LocalState\Models` folder (PC: `%LOCALAPPDATA%\Packages\XiRo.Redline_919nkqycvqytm\LocalState\Models`;
Xbox: Device Portal > File explorer) and choose Tripo models > Reload in the game.

## Files

- `GameSetup.cpp` device, render targets, settings, records and ghost files
- `GameWorld.cpp` tracks onto the GPU; `Track.cpp` the three tracks
- `Vehicle.cpp` driving physics and computer drivers
- `GameModels.cpp` vehicle shapes, XiRo, Tripo models; `GlbModel.cpp` the GLB loader
- `GameRace.cpp` menus, races, camera, sound and force feedback
- `GameRender.cpp`, `GameHud.cpp`, `GameHeadset.cpp` drawing
- `Input.cpp` wheels, controllers, keyboard; `Audio.cpp` sound made in code

Builds come from `.github/workflows/build-redline.yml`; releases are tagged `redline-v<version>`.
Install steps are the same as Lantern's (see `DEPLOY.md`), with `Install-Redline-on-PC.cmd`.

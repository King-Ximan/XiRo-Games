# XiRo: Lantern Over Victoria

A first-person, story-led action game for Xbox Developer Mode, built from Xi's script
"XiRo: Lanterns Over Victoria Harbour". Hong Kong, 2187. XiRo, a ninja-class android, stands
inside the holographic Command Table: the desk projects Victoria Harbour in the rain as a giant
hologram city, and the Vesh open the sky from the projector pod above it.

It is its own package (`XiRo.LanternOverVictoria`) with its own tile, built by
`.github/workflows/build-lantern.yml` and released as `lantern-v<version>`. XiWorld's Gamebar
(hold View in XiWorld) lists it and opens it through its `xiro-lantern:` protocol.

## How it plays

The playstyle follows story-led first-person VR games: you look through XiRo's eyes, see his
own arms and the Kinetic Tanto, travel by grapple between marked anchor points, investigate
scenes with a visor scan, scrub a reconstruction to find the exact moment something happened,
then fight in short set pieces. It is paced for playing seated.

| Chapter | From the script | What you do |
|---|---|---|
| 1 The Sky Opens | Act One, Scene 1 | Shadowline across the harbour cranes, take down a scout hanging like a wet lantern, scan three clues on the Star Ferry, reconstruct the strike, survive an ambush |
| Scene | Act One, Scene 2 | Mei Ling's basement; her notes unlock the Resonance Scan |
| 2 The Choir | Act Two, Scenes 3 and 4 | Cut the threads on the sleepwalkers, scan the Resonance Tower, beat a Cantor, solve the pylon chord |
| Scene | Act Two, Scene 5 | The truth in the core |
| 3 Lantern on the Peak | Act Three | Sovereign Omen in three phases (Lances, Mirror Chorus, Overclock), then the choice of ending |

Spoken lines are the script's own words. The tram run of Scene 3 is played in Central's plaza
rather than on a moving tram.

## Controls (Xbox controller)

| Input | Action |
|---|---|
| Left stick / click | Move / sprint |
| Right stick | Look |
| View (or click the right stick) | Switch between first person and third person. In first person you see XiRo's own arms, and his hips and legs when you look down or kick |
| A | Jump (drop onto a drone from above for a takedown) |
| A twice, quickly | Super jump: XiRo's foot thrusters launch him about 20 m up and catch him on the way down |
| Y | Fly with XiRo's thrusters (press again to land). Left stick flies where you look, hold A to climb, hold B to dive, click the left stick to boost |
| D-pad up | Call XiRo's dirt bike, or get off it. Left stick rides, click it for full throttle, A hops, X still slashes |
| B | Dodge (on foot) |
| X | Kinetic Tanto |
| RT | Shadowline to the marked anchor |
| LB | Foresight: three seconds of slowed time with each enemy's next moves drawn as light |
| Hold LT, stand still | Mirror Veil: nearly invisible |
| D-pad down | Visor scan on/off, later the Resonance Scan: clues, threads, pylon pitches, the true Omen (D-pad down since 1.6; the dirt bike took D-pad up to match XiWorld) |
| LT / RT, A | During a reconstruction: scrub time, mark the moment |
| RB | High front kick (hits like a Tanto strike); in the final fight, Overclock once the Lantern Core is full |
| Menu | Pause, settings and accessibility |

## Voices instead of subtitles

Subtitles are off by default: every line of the story, the scenes between chapters, the endings and
the epilogue are spoken by Windows speech, each character with their own voice, pitch and pace
(XiRo low and quick, Omen deep and slow). Settings > Subtitles turns them back on (on or large).

## Talking to XiRo

XiRo listens through the microphone (headset or Kinect-style mic; the Xbox asks once) and
answers out loud with Windows speech (with subtitles on, what you said and his answer show top right).
Starting a phrase with "XiRo" is optional. Settings has "XiRo talks back" to turn his voice off.

| Say | XiRo |
|---|---|
| "hello", "who are you" | introduces himself |
| "what now", "objective" | reads the objective |
| "hint", "help", "I'm stuck" | a tip for the moment you're in |
| "status", "how are you" | hull and Foresight report |
| "guide me", "take me there" | walks and grapples to the next objective by himself; at a clue he scans it |
| "scan the area", "find clues" | holds the scan and turns toward nearby traces, then says how many are left |
| "take them out", "clear the area", "cut the threads", "solve the puzzle" | fights on his own: drones, sleepers' threads, the pylon chord, the Cantor, the Omen |
| "stop", "I've got it" | ends a job; moving the stick or pressing A, B, X or RT also takes over |
| "grapple", "jump", "dodge", "strike", "foresight", "veil", "overclock" | does that move |
| "super jump", "fly", "land", "bike", "get off the bike", "kick" | super jump, thruster flight, the dirt bike, a high kick |
| "pause", "resume", "next", "skip" | menus and scenes |
| "first person", "third person", "full screen" | camera, and back to full screen from 3D |
| "be quiet" / "talk to me" | his voice off / on |

Voice commands need speech recognition allowed in the Xbox privacy settings; the setting line
says when it is off. Recognition ignores XiRo's own voice while he speaks.

## Graphics and consoles

Since 1.2 the renderer follows the film-style approach of modern engines such as Unreal:
physically based materials (GGX microfacet specular with Fresnel and image-based light from the
sky, so XiRo's metal shell, the cranes and wet glass reflect the storm), soft shadows from a
rotated 16-tap Poisson filter, screen-space ambient occlusion in creases and contact points,
screen-space light shafts from the projector and the opening sky, a filmic tone curve with a
neon-noir grade, and FXAA-style edge smoothing with a light sharpen after upscaling.

The game runs full screen. 3D is an option under Settings > Screen, set up for what you
watch on: 3D glasses (side-by-side), or a 3D TV in its side-by-side or top/bottom format.
The choice is kept until you change it back; no button or voice command switches to split
screen (saying "full screen" goes back from 3D).

Direct3D 11 (feature level 10 and up, shader model 4) so it runs as a UWP app in Dev Mode:
HDR rendering, bloom, ACES tone mapping, a shadow map from the projector light, planar
reflections of the city in the harbour and the puddles, 30,000 GPU-driven rain streaks
that hang like beads in Foresight, instanced city towers with lit windows and neon, Vesh
tissue shading, volumetric light from the projector, and dynamic resolution driven by GPU
timing.

| Console | Output | Render |
|---|---|---|
| Xbox Series X | follows the TV, up to 2160p | dynamic, up to native output (supersampled at 1080p) |
| Xbox Series S | follows the TV, up to 1440p | dynamic, 60 to 100 percent of output |
| Older Xbox | 1080p | dynamic, reflections off |

On Xbox the swap chain is created larger than the 1080p app window to output 1440p or 4K.
Set the app type to **Game** in Dev Home so it gets the full GPU.

## Playing on a Windows PC (1.6)

The game also runs on Windows 10 (version 1809 or later) and Windows 11 x64 PCs, the way XiWorld does.

1. Download the newest **XiRo Lantern Over Victoria** release zip (`XiRo-Lantern-v<version>-xbox-and-pc.zip`) and unzip all of it.
2. Double-click **Install-Lantern-on-PC.cmd**. Windows asks to allow the test certificate (`CN=Xi4D`, the same one XiWorld uses); allow it once with an administrator account and wait for **Success**.
3. Open **XiRo: Lantern Over Victoria** from the Start menu. It opens full screen; **F11** or **Alt+Enter** switches to a window.

If Windows says sideloading is off: Settings > Privacy & security > For developers > Developer Mode on, then run the `.cmd` again.
An Xbox controller works as on the console. With keyboard and mouse (click the window so the mouse looks around; Esc or Alt frees it):

| Key | Does | Key | Does |
|---|---|---|---|
| W A S D | Move (fly in flight) | Mouse | Look |
| Space or left click | Jump (twice: super jump; in flight: climb) | Q | Dodge (in flight: dive) |
| E | Kinetic Tanto | F | Fly / land |
| C | Kick (Overclock in the finale) | R or wheel up | Shadowline |
| Z or right button | Foresight | Hold V (or wheel down) | Mirror Veil |
| B or Up arrow | Dirt bike | G or Down arrow | Scan on/off |
| Shift | Sprint, boost, full throttle | Tab | First / third person |
| Enter or P | Pause | T or middle button | Right stick click |
| Arrow keys | D-pad (menus) | F11 or Alt+Enter | Full screen or window |
| H | VR headset on / off (1.8) | Home or Left arrow | Recenter the headset |

The microphone works for voice commands (Windows asks the first time; voice needs a speech language under Settings > Time & language > Speech).

## VR headset on a Windows PC (1.8)

On a PC, Lantern plays in first person in a VR headset through OpenXR, like XiWorld's headset mode (1.31).
It needs a headset whose OpenXR runtime serves store apps, such as Windows Mixed Reality. Runtimes that only
serve desktop programs (SteamVR or the Meta Quest app, for many setups) may report "no headset". The Xbox in
Developer Mode has no headset support, so there full screen and the 3D glasses / 3D TV modes stay as they are.

1. Start the headset's own software and put the headset where it can see you.
2. In the game, say **"headset on"**, press **H**, or pick **Settings > VR headset** and press A.
   If it can't start, XiRo says why (no OpenXR runtime, no headset found, the headset is on another graphics card).
3. Face forward and say **"recenter"**, press **Home**, the **Left arrow** or **D-pad left**. Do this whenever forward drifts.
4. Say **"headset off"**, press **H** again, or use Settings to stop. Full screen is still the default; the headset is only on when you turn it on.

In the headset:
- Each eye gets the full HDR scene with bloom and tone mapping; the eyes drop resolution on their own to keep about 90 frames a second.
- While playing, your head aims: where you look is where XiRo strikes, scans and fires the Shadowline. The right stick or the mouse still turns XiRo left and right; looking up and down is your head only.
- First person is the default with the headset on; View or Tab still switches to third person, with the camera behind XiRo's body.
- Head bob and camera shake are off in the headset.
- The HUD (objective, health, menus, settings, XiRo's answers) floats as a panel in front of you, so you can start and pause the game without taking the headset off.
- The monitor shows what your left eye sees, with the normal HUD, for streaming in OBS.

Voice words: "headset on", "VR headset", "VR mode", "start VR"; "headset off", "stop VR", "exit VR"; "recenter", "center the view", "reset view", "face forward".
The OpenXR loader (Khronos OpenXR.Loader, Apache 2.0) loads only when you turn the headset on (`Lantern/XrHeadset.cpp`, `Lantern/GameHeadset.cpp`).
Not yet tested in a real headset.

## Toward ID@Xbox

What is already in the code: pause on suspend, focus loss and controller disconnect;
progress and settings saved; HUD inside the title-safe area and scaled to the output;
subtitles with a large size; look speed and invert; an option to reduce flashing and
camera shake; holding instead of mashing for grab escapes; device-lost recovery.

Shipping through ID@Xbox goes through Microsoft's acceptance into the program, and titles
normally ship on the Microsoft GDK rather than as a Dev Mode UWP package. The engine code
(`Game*.cpp`) talks to Windows only through Direct3D 11, DXGI, Direct2D, XAudio2 and a few
small WinRT calls (window, gamepad, saved settings), so a GDK move mostly swaps `App.cpp`,
gamepad input (GameInput) and save data (XGameSave).

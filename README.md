# XiRo Games

![XiWorld, Adventure Awaits: XiRo, Guardian of Light, with his lantern beside the jaguar cub](docs/art/xiro-games-cover.webp)

The XiRo VR games, made by Xi. C++ / DirectX 11 UWP apps for Windows 10 / 11 PCs (keyboard and
mouse, an Xbox controller or a PC VR headset through OpenXR) and Xbox in Developer Mode.

| Game | Folder | Builds | Releases |
| --- | --- | --- | --- |
| XiWorld (PC) | `XiWorld/`, `XiWorldPC/` | `.github/workflows/build-xiworld.yml` | `xiworld-v<version>` |
| XiRo: Lantern Over Victoria | `Lantern/` | `.github/workflows/build-lantern.yml` | `lantern-v<version>` |
| XiRo: Redline | `Redline/` | `.github/workflows/build-redline.yml` | `redline-v<version>` |
| XiRo: Sentinel | `Sentinel/` | `.github/workflows/build-sentinel.yml` | `sentinel-v<version>` |

XiWorld is the hub: hold Tab (View on a controller) for its Gamebar, which opens the other three games.
XiWorld 1.43 adds richer quest places with animals that move on real bending legs, a web browser on the theatre's
extra-large wall (with a small search and control bar, and a keyboard on the screen for controllers), and
multiplayer: the shared main world, private rooms, the shared theatre and player voice. Its room server is
`server/xiworld-rooms` (a Cloudflare Worker, online since Dec 31, 2026), see [docs/MULTIPLAYER.md](docs/MULTIPLAYER.md).
XiWorld 1.43.1 points the game at the room server's workers.dev address, which every PC can reach.
XiWorld 1.43.2 and Lantern 1.9 bring in XiRo, Guardian of Light (`Shared/Models/XiRo.glb`), with hands, fingers, wrists
and ankles that bend; in XiWorld he carries no lantern.
`Shared/` holds the crash log and VR controller code the games share. Each game's README says how
to install it on a PC (`tools/Install-<Game>-on-PC.cmd`) or an Xbox, and how to play.

Every build of `main` publishes a test release (pre-release) named after the version in the game's
`Package.appxmanifest` (XiWorld: `XiWorldPC/XiVersion.h`). Bump that version for a new release.

© 2026 King Ximan. All rights reserved. The code is public to read; it is not open source.

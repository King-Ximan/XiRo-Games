# XiRo Games

The XiRo VR games, made by Xi. C++ / DirectX 11 UWP apps for Windows 10 / 11 PCs (keyboard and
mouse, an Xbox controller or a PC VR headset through OpenXR) and Xbox in Developer Mode.

| Game | Folder | Builds | Releases |
| --- | --- | --- | --- |
| XiRo: Lantern Over Victoria | `Lantern/` | `.github/workflows/build-lantern.yml` | `lantern-v<version>` |
| XiRo: Redline | `Redline/` | `.github/workflows/build-redline.yml` | `redline-v<version>` |
| XiRo: Sentinel | `Sentinel/` | `.github/workflows/build-sentinel.yml` | `sentinel-v<version>` |

`Shared/` holds the crash log and VR controller code the games share. Each game's README says how
to install it on a PC (`tools/Install-<Game>-on-PC.cmd`) or an Xbox, and how to play.

Every build of `main` publishes a release named after the version in the game's
`Package.appxmanifest`. Bump that version for a new release.

© 2026 King Ximan. All rights reserved. The code is public to read; it is not open source.

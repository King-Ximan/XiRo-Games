# XiWorld on the Microsoft Store

Partner Center product XiWorld, Store ID 9NMB9QCR3JWJ.

| Product identity | Value |
|---|---|
| Package/Identity/Name | KingXiman.XiWorld |
| Package/Identity/Publisher | CN=DADE99DC-76AE-4A76-8F5F-C9388931F5B1 |
| PublisherDisplayName | King Ximan |
| Package Family Name | KingXiman.XiWorld_dsz79m158j518 |

`.github/workflows/build-xiworld-store.yml` packages the public `XiWorld.exe` as a full-trust desktop MSIX
(`store/AppxManifest.template.xml`), with `openxr_loader.dll` beside it, builds the exe with `XI_STORE`
(Gamebar wording for PC), checks the identity inside the package, and keeps `XiWorld_<version>_x64_Store.msix`
with its SHA-256 as a build artifact. It is unsigned: the Store signs it after certification. No release, no tag.

The version comes from `XiWorldPC/XiVersion.h` and must end in `.0`. Each Store upload needs a higher version.

Partner Center asks why the package uses the restricted capability `runFullTrust`: XiWorld is a Win32 desktop
game (Direct3D 11) packaged as MSIX, so it runs as a full-trust desktop app.

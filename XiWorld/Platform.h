// © 2026 King Ximan. All rights reserved.
// XiWorld - where the game keeps its files, the same code on both builds:
//   Xbox / Windows store package: the package's LocalState folder and install folder.
//   Windows PC desktop build, XiWorld.exe (XiWorldPC/XiWorldPC.vcxproj, XI_DESKTOP): saves under
//   %LOCALAPPDATA%\XiWorld, and the game's files (robot, sword, avatar, ...) are built into the exe.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace XiWorld
{
    // The folder for saves, settings, models, pictures and logs (LocalState on the package build).
    std::wstring LocalFolder();
    // Reads one of the game's own files, such as L"Assets\\xiro.bin".
    bool ReadInstalledAsset(const wchar_t* relativePath, std::vector<uint8_t>& out);
    // Loads a DLL that ships with the game (openxr_loader.dll). Null when it is missing.
    HMODULE LoadBundledLibrary(const wchar_t* name);

#ifdef XI_DESKTOP
    // The desktop build's window, set by AppDesktop.cpp.
    void SetMainWindow(HWND hwnd);
    HWND MainWindow();
    // Borderless full screen on the monitor the window is on (F11 or Alt+Enter switches).
    void ToggleFullScreen();
    bool IsFullScreen();
    // The desktop build's version (from the exe's version resource), e.g. L"1.38.0.0".
    std::wstring DesktopVersion();
#endif
}

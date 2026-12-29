// © 2026 King Ximan. All rights reserved.
// XiWorld - files and the window on each build (see Platform.h).
#include "pch.h"
#include "Platform.h"
#ifdef XI_DESKTOP
#include <shlobj.h>
#include <shellapi.h>
#pragma comment(lib, "version.lib")
#endif

namespace XiWorld
{
    namespace
    {
        bool ReadWholeFile(std::wstring const& path, std::vector<uint8_t>& out)
        {
            FILE* f = nullptr;
            if (_wfopen_s(&f, path.c_str(), L"rb") != 0 || !f) return false;
            fseek(f, 0, SEEK_END);
            long size = ftell(f);
            fseek(f, 0, SEEK_SET);
            if (size <= 0) { fclose(f); return false; }
            out.resize(static_cast<size_t>(size));
            size_t got = fread(out.data(), 1, out.size(), f);
            fclose(f);
            return got == out.size();
        }

#ifdef XI_DESKTOP
        // Built-in files are RCDATA resources named after the file: Assets\xiro.bin -> XIRO_BIN.
        std::wstring ResourceName(const wchar_t* relativePath)
        {
            std::wstring p(relativePath);
            size_t slash = p.find_last_of(L"\\/");
            if (slash != std::wstring::npos) p = p.substr(slash + 1);
            for (auto& c : p) c = (c == L'.') ? L'_' : static_cast<wchar_t>(towupper(c));
            return p;
        }

        bool ReadResource(std::wstring const& name, uint8_t const*& data, size_t& size)
        {
            HRSRC res = FindResourceW(nullptr, name.c_str(), MAKEINTRESOURCEW(10) /* RT_RCDATA */);
            if (!res) return false;
            HGLOBAL h = LoadResource(nullptr, res);
            if (!h) return false;
            data = static_cast<uint8_t const*>(LockResource(h));
            size = SizeofResource(nullptr, res);
            return data && size > 0;
        }

        std::wstring ExeFolder()
        {
            wchar_t buf[MAX_PATH]{};
            GetModuleFileNameW(nullptr, buf, MAX_PATH);
            std::wstring p(buf);
            size_t slash = p.find_last_of(L"\\/");
            return slash == std::wstring::npos ? std::wstring(L".") : p.substr(0, slash);
        }

        HWND g_window = nullptr;
        bool g_fullScreen = false;
        WINDOWPLACEMENT g_placement{ sizeof(WINDOWPLACEMENT) };
#endif
    }

    std::wstring LocalFolder()
    {
#ifdef XI_DESKTOP
        static std::wstring folder;
        if (folder.empty())
        {
            // 1.42: XIWORLD_DATA gives a copy of the game its own folder (two copies on one PC in the multiplayer self-test).
            wchar_t custom[MAX_PATH]{};
            if (GetEnvironmentVariableW(L"XIWORLD_DATA", custom, MAX_PATH) > 0 && custom[0])
            {
                folder = custom;
                CreateDirectoryW(folder.c_str(), nullptr);
                return folder;
            }
            PWSTR base = nullptr;
            if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, KF_FLAG_CREATE, nullptr, &base)) && base)
            {
                folder = std::wstring(base) + L"\\XiWorld";
                CoTaskMemFree(base);
            }
            else folder = ExeFolder() + L"\\XiWorld-data";
            CreateDirectoryW(folder.c_str(), nullptr);
        }
        return folder;
#else
        return std::wstring(winrt::Windows::Storage::ApplicationData::Current().LocalFolder().Path().c_str());
#endif
    }

    bool ReadInstalledAsset(const wchar_t* relativePath, std::vector<uint8_t>& out)
    {
        try
        {
#ifdef XI_DESKTOP
            // A loose file beside XiWorld.exe wins (handy for testing a new model), then the built-in one.
            if (ReadWholeFile(ExeFolder() + L"\\" + relativePath, out)) return true;
            uint8_t const* data = nullptr;
            size_t size = 0;
            if (!ReadResource(ResourceName(relativePath), data, size)) return false;
            out.assign(data, data + size);
            return true;
#else
            std::wstring path(winrt::Windows::ApplicationModel::Package::Current().InstalledLocation().Path().c_str());
            return ReadWholeFile(path + L"\\" + relativePath, out);
#endif
        }
        catch (...)
        {
            return false;
        }
    }

    HMODULE LoadBundledLibrary(const wchar_t* name)
    {
#ifdef XI_DESKTOP
        // Beside the exe first; otherwise the copy built into the exe is written out once and loaded.
        std::wstring beside = ExeFolder() + L"\\" + name;
        if (HMODULE m = LoadLibraryExW(beside.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH)) return m;
        uint8_t const* data = nullptr;
        size_t size = 0;
        if (!ReadResource(ResourceName(name), data, size)) return nullptr;
        std::wstring folder = LocalFolder() + L"\\bin";
        CreateDirectoryW(folder.c_str(), nullptr);
        folder += L"\\" + DesktopVersion();
        CreateDirectoryW(folder.c_str(), nullptr);
        std::wstring path = folder + L"\\" + name;
        WIN32_FILE_ATTRIBUTE_DATA info{};
        bool have = GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &info) && info.nFileSizeHigh == 0 && info.nFileSizeLow == size;
        if (!have)
        {
            std::wstring temp = path + L".part";
            FILE* f = nullptr;
            if (_wfopen_s(&f, temp.c_str(), L"wb") != 0 || !f) return nullptr;
            bool ok = fwrite(data, 1, size, f) == size;
            fclose(f);
            if (!ok || !MoveFileExW(temp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING)) { DeleteFileW(temp.c_str()); return nullptr; }
        }
        return LoadLibraryExW(path.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
#else
        return LoadPackagedLibrary(name, 0);
#endif
    }

#ifdef XI_DESKTOP
    void SetMainWindow(HWND hwnd) { g_window = hwnd; }
    HWND MainWindow() { return g_window; }
    bool IsFullScreen() { return g_fullScreen; }

    void ToggleFullScreen()
    {
        HWND w = g_window;
        if (!w) return;
        if (!g_fullScreen)
        {
            MONITORINFO mi{ sizeof(mi) };
            if (!GetWindowPlacement(w, &g_placement) || !GetMonitorInfoW(MonitorFromWindow(w, MONITOR_DEFAULTTONEAREST), &mi)) return;
            SetWindowLongPtrW(w, GWL_STYLE, WS_POPUP | WS_VISIBLE);
            SetWindowPos(w, HWND_TOP, mi.rcMonitor.left, mi.rcMonitor.top,
                mi.rcMonitor.right - mi.rcMonitor.left, mi.rcMonitor.bottom - mi.rcMonitor.top,
                SWP_FRAMECHANGED | SWP_NOOWNERZORDER);
            g_fullScreen = true;
        }
        else
        {
            SetWindowLongPtrW(w, GWL_STYLE, WS_OVERLAPPEDWINDOW | WS_VISIBLE);
            SetWindowPlacement(w, &g_placement);
            SetWindowPos(w, nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
            g_fullScreen = false;
        }
    }

    std::wstring DesktopVersion()
    {
        static std::wstring version;
        if (!version.empty()) return version;
        version = L"1.0.0.0";
        wchar_t exe[MAX_PATH]{};
        GetModuleFileNameW(nullptr, exe, MAX_PATH);
        DWORD handle = 0, bytes = GetFileVersionInfoSizeW(exe, &handle);
        if (bytes)
        {
            std::vector<uint8_t> block(bytes);
            VS_FIXEDFILEINFO* info = nullptr;
            UINT len = 0;
            if (GetFileVersionInfoW(exe, 0, bytes, block.data()) &&
                VerQueryValueW(block.data(), L"\\", reinterpret_cast<void**>(&info), &len) && info)
            {
                wchar_t buf[64];
                swprintf_s(buf, L"%u.%u.%u.%u", HIWORD(info->dwFileVersionMS), LOWORD(info->dwFileVersionMS),
                    HIWORD(info->dwFileVersionLS), LOWORD(info->dwFileVersionLS));
                version = buf;
            }
        }
        return version;
    }
#endif
}

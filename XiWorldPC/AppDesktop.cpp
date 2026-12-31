// © 2026 King Ximan. All rights reserved.
// XiWorld for Windows PC - the desktop entry point (XiWorld.exe).
//
// The same game as the Xbox / store-package build (XiWorld/App.cpp), built as a plain Windows program:
// one exe that runs by double-click with no install and no certificate. The game draws straight into
// this window; keyboard, mouse and Xbox controllers work as on the package build. It opens full screen
// like a game (F11 or Alt+Enter switches to a window). Saves, settings, models and logs live in
// %LOCALAPPDATA%\XiWorld.
//
// Voice commands (1.41.2): off at every start; the player presses F3 to turn them (and the microphone) on or off.
//
// Start options (for testing): --windowed  start in a window;  --quit-after <seconds>  close by itself;
//   --quest-selftest  plays the seven quests by itself and writes PASS or FAIL to the log (1.41).
//   --rig-selftest    checks XiRo's finger, wrist and ankle joints and every jaguar joint, writes PASS or FAIL to
//                     the log, and shows XiRo in four poses beside the walking jaguar.
//   --mp-selftest host|guest --mp-server http://127.0.0.1:8787 --mp-room TESTXY [--mp-host-key KEY] [--mp-admin-key KEY]
//                     joins a room on a local room server and checks the other copy (1.42). Set XIWORLD_DATA to give
//                     each copy its own folder.
#include "pch.h"
#include "Renderer.h"
#include "CrashLog.h"
#include "resource.h"
#include <shellapi.h>

namespace
{
    std::unique_ptr<XiWorld::Renderer> g_renderer;
    bool g_ready = false;
    bool g_visible = true;
    bool g_saved = false;

    void SaveOnce()
    {
        if (g_saved || !g_renderer || !g_ready) return;
        g_saved = true;
        try { g_renderer->SaveOnSuspend(); } catch (...) {}
    }

    LRESULT CALLBACK WindowProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
    {
        if (g_ready && g_renderer)
        {
            // 1.41.2 (King Ximan): voice commands are opt-in. F3 is the only thing that turns the speech
            // recognizer and the microphone on (and off again); they are off at every start.
            if (msg == WM_KEYDOWN && wp == VK_F3 && !(lp & (1 << 30)))
            {
                g_renderer->SetVoiceControl(!g_renderer->VoiceControlOn());
                return 0;
            }
            bool used = g_renderer->OnWindowMessage(msg, wp, lp);
            // Alt+F4 and the other system keys still go to Windows.
            if (used && msg != WM_SYSKEYDOWN) return 0;
        }
        switch (msg)
        {
        case WM_SIZE:
        {
            bool visible = wp != SIZE_MINIMIZED;
            if (visible != g_visible)
            {
                g_visible = visible;
                XiCrash::SetPaused(!g_visible);
                XiCrash::Event("Window %s.", g_visible ? "shown" : "minimized");
            }
            if (g_visible && g_ready && g_renderer && LOWORD(lp) > 0 && HIWORD(lp) > 0) g_renderer->OnResize();
            return 0;
        }
        case WM_SYSCOMMAND:
            if ((wp & 0xFFF0) == SC_KEYMENU) return 0;   // a lone Alt frees the mouse; it must not open the window menu
            break;
        case WM_GETMINMAXINFO:
        {
            auto* info = reinterpret_cast<MINMAXINFO*>(lp);
            info->ptMinTrackSize.x = 640;
            info->ptMinTrackSize.y = 360;
            return 0;
        }
        case WM_DPICHANGED:
        {
            if (!XiWorld::IsFullScreen())
            {
                auto* r = reinterpret_cast<RECT*>(lp);
                SetWindowPos(hwnd, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
            }
            return 0;
        }
        case WM_ERASEBKGND:
            return 1;
        case WM_QUERYENDSESSION:
            SaveOnce();
            return TRUE;
        case WM_CLOSE:
            XiCrash::Step("closing");
            SaveOnce();
            DestroyWindow(hwnd);
            return 0;
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
        default:
            break;
        }
        return DefWindowProcW(hwnd, msg, wp, lp);
    }

    bool HasArg(int argc, wchar_t** argv, const wchar_t* name, double* value = nullptr)
    {
        for (int i = 1; i < argc; ++i)
        {
            if (_wcsicmp(argv[i], name) != 0) continue;
            if (value && i + 1 < argc) *value = _wtof(argv[i + 1]);
            return true;
        }
        return false;
    }

    std::wstring ArgText(int argc, wchar_t** argv, const wchar_t* name)
    {
        for (int i = 1; i + 1 < argc; ++i) if (_wcsicmp(argv[i], name) == 0) return argv[i + 1];
        return {};
    }
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int show)
{
    winrt::init_apartment(winrt::apartment_type::single_threaded);
    XiCrash::Start(L"XiWorld", L"XiWorld.exe",
        L"On this PC: paste %LOCALAPPDATA%\\XiWorld\\Logs into File Explorer's address bar, then send last-crash.txt.",
        L"On this PC: paste %LOCALAPPDATA%\\XiWorld\\Logs into File Explorer's address bar, then send last-crash.txt.");
    XiCrash::Event("Windows PC desktop build (XiWorld.exe) %ls.", XiWorld::DesktopVersion().c_str());

    int argc = 0;
    wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    bool windowed = HasArg(argc, argv, L"--windowed");
    double quitAfter = 0.0;
    HasArg(argc, argv, L"--quit-after", &quitAfter);

    WNDCLASSEXW wc{ sizeof(wc) };
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = WindowProc;
    wc.hInstance = instance;
    wc.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(IDI_XIWORLD));
    wc.hIconSm = wc.hIcon;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = CreateSolidBrush(RGB(0x0B, 0x1A, 0x40));   // dark blue while the game starts
    wc.lpszClassName = L"XiWorldWindow";
    RegisterClassExW(&wc);

    // 1280 x 720 inside, centred on the main monitor.
    UINT dpi = GetDpiForSystem();
    RECT rc{ 0, 0, MulDiv(1280, static_cast<int>(dpi), 96), MulDiv(720, static_cast<int>(dpi), 96) };
    AdjustWindowRectExForDpi(&rc, WS_OVERLAPPEDWINDOW, FALSE, 0, dpi);
    int w = rc.right - rc.left, h = rc.bottom - rc.top;
    int x = std::max(0, (GetSystemMetrics(SM_CXSCREEN) - w) / 2), y = std::max(0, (GetSystemMetrics(SM_CYSCREEN) - h) / 2);
    HWND hwnd = CreateWindowExW(0, wc.lpszClassName, L"XiWorld", WS_OVERLAPPEDWINDOW, x, y, w, h,
                                nullptr, nullptr, instance, nullptr);
    if (!hwnd)
    {
        XiCrash::ReportError("startup (window)", HRESULT_FROM_WIN32(GetLastError()), L"The game window could not be made.");
        return 1;
    }
    XiWorld::SetMainWindow(hwnd);
    ShowWindow(hwnd, show == SW_HIDE ? SW_SHOWNORMAL : show);
    UpdateWindow(hwnd);

    XiCrash::Step("startup");
    g_renderer = std::make_unique<XiWorld::Renderer>();
    try
    {
        g_renderer->Initialize(hwnd);
    }
    catch (winrt::hresult_error const& e)
    {
        XiCrash::ReportError("startup", e.code().value, e.message().c_str());
        std::wstring text = L"XiWorld could not start.\n\n" + std::wstring(e.message().c_str()) +
            L"\n\nThe log is in %LOCALAPPDATA%\\XiWorld\\Logs.";
        MessageBoxW(hwnd, text.c_str(), L"XiWorld", MB_OK | MB_ICONERROR);
        return 2;
    }
    catch (std::exception const& e)
    {
        XiCrash::ReportError("startup", E_FAIL, winrt::to_hstring(e.what()).c_str());
        MessageBoxW(hwnd, L"XiWorld could not start. The log is in %LOCALAPPDATA%\\XiWorld\\Logs.", L"XiWorld", MB_OK | MB_ICONERROR);
        return 2;
    }
    g_ready = true;
    XiCrash::Event("Startup finished (%ls).", g_renderer->GpuKind());
    if (HasArg(argc, argv, L"--quest-selftest")) g_renderer->StartQuestSelfTest();
    if (HasArg(argc, argv, L"--rig-selftest")) g_renderer->StartRigSelfTest();       // XiRo's hand and foot joints and the jaguar's
    if (HasArg(argc, argv, L"--places-gallery")) g_renderer->StartPlacesGallery();
    if (HasArg(argc, argv, L"--wall-web-test")) g_renderer->StartWallWebTest();   // 1.43: the browser on the theatre wall (build check)   // 1.43: a picture of every quest place and the animals (build check)
    // 1.42: two copies join a room on a local room server and check each other (build check).
    std::wstring mpRole = ArgText(argc, argv, L"--mp-selftest");
    if (!mpRole.empty())
        g_renderer->StartMpSelfTest(mpRole, ArgText(argc, argv, L"--mp-server"), ArgText(argc, argv, L"--mp-room"), ArgText(argc, argv, L"--mp-host-key"),
                                   ArgText(argc, argv, L"--mp-admin-key"));
    if (HasArg(argc, argv, L"--open-controls")) g_renderer->OpenControlsCardForTest();   // 1.41.3: start test of the controls card   // 1.41: plays the seven quests by itself (build check)

    if (!windowed) XiWorld::ToggleFullScreen();   // full screen like a game; F11 or Alt+Enter for a window

    ULONGLONG started = GetTickCount64();
    MSG msg{};
    for (;;)
    {
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE))
        {
            if (msg.message == WM_QUIT) break;
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        if (msg.message == WM_QUIT) break;

        if (quitAfter > 0.0 && g_ready && g_renderer && g_renderer->MpSelfTestDone())
        {
            XiCrash::Event("Closing by itself: the multiplayer self-test is done.");
            PostMessageW(hwnd, WM_CLOSE, 0, 0);
            quitAfter = 0.0;
        }
        if (quitAfter > 0.0 && (GetTickCount64() - started) / 1000.0 >= quitAfter)
        {
            XiCrash::Event("Closing by itself after %.0f seconds (--quit-after).", quitAfter);
            PostMessageW(hwnd, WM_CLOSE, 0, 0);
            quitAfter = 0.0;
        }
        if (!g_visible) { WaitMessage(); continue; }

        try
        {
            XiCrash::Step("update");
            g_renderer->Update();
            XiCrash::Step("render");
            g_renderer->Render();
            XiCrash::Step("present");
            g_renderer->Present();
            XiCrash::Step("between frames");
            XiCrash::Frame();
        }
        catch (winrt::hresult_error const& e)
        {
            XiCrash::ReportError("game frame", e.code().value, e.message().c_str());
            throw;
        }
        catch (std::exception const& e)
        {
            XiCrash::ReportError("game frame", E_FAIL, winrt::to_hstring(e.what()).c_str());
            throw;
        }
    }

    XiCrash::Closed();
    // The game's helpers (voice, camera, sound) may still be finishing; Windows tidies them up on exit.
    g_renderer.release();
    if (argv) LocalFree(argv);
    return static_cast<int>(msg.wParam);
}

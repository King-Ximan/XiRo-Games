// XiCrash - a small crash log shared by XiWorld and Lantern.
//
// Every run writes LocalState\Logs\this-run.txt: what started, the console or PC, the graphics
// chip, what the player did (voice commands, menus) and, if the game dies, why and where
// (error code, the game's step, and the code addresses on the stack as module+offset, which
// can be matched to the release's symbols zip). At the next start the file becomes
// previous-run.txt, and a run that crashed or froze is also kept as last-crash.txt until the
// next crash, so one try is enough even if the game is started again before the log is sent.
//
// Cheap on purpose: a line is written only for rare events, Step() and Frame() only store a
// number, and nothing here throws.
#pragma once

#include <windows.h>

struct ID3D11Device;
struct ID2D1DeviceContext;
struct ID2D1Brush;
struct IDWriteTextFormat;

namespace XiCrash
{
    // Call once, as early as possible on the UI thread (needs package identity / WinRT).
    // appName is shown in the log and in the notice ("XiWorld"); exeName labels addresses in the app's own code.
    void Start(const wchar_t* appName, const wchar_t* exeName, const wchar_t* pcLogHint, const wchar_t* xboxLogHint);

    // One line in the log (printf style, UTF-8). For rare events only, never per frame.
    void Event(const char* format, ...);
    void EventW(const wchar_t* format, ...);

    // What the game is doing right now ("update", "render"...). A string literal; only a pointer is stored.
    void Step(const char* literal);

    // Once per drawn frame: feeds the freeze watch and the once-a-minute "still running" line.
    void Frame();

    // Hidden, suspended or in the background: the freeze watch stays quiet.
    void SetPaused(bool paused);
    void Suspended();
    void Resumed();
    void Closed();

    // Graphics device facts, after D3D11CreateDevice.
    void Gpu(ID3D11Device* device, int featureLevel);
    // The graphics device was lost (Present / ResizeBuffers said so). Logs the reason.
    void DeviceLost(const char* where, HRESULT hr, ID3D11Device* device);

    // An error that is about to close the game (XAML / CoreApplication unhandled error, game loop catch).
    void ReportError(const char* source, HRESULT hr, const wchar_t* message);
    // Stop recording new C++ throws, so the stack of the error being reported is kept
    // (call before rethrowing it, for example with UnhandledError().Propagate()).
    void KeepLastThrow();

    // A short message to draw on screen for the first seconds after a start that follows a crash
    // or freeze, or nullptr.
    const wchar_t* Notice();
    // Draws Notice() (if any) in a box at the top of the screen. Safe to call every frame.
    void DrawNotice(ID2D1DeviceContext* d2d, IDWriteTextFormat* format, ID2D1Brush* panel,
                    ID2D1Brush* text, ID2D1Brush* accent, float width, float height);
}

// © 2026 King Ximan. All rights reserved.
// XiWorld 1.43 (PC) - the web browser on the theatre's extra-large wall (Xi, Dec 29).
//
// A real browser engine (Microsoft Edge WebView2, part of Windows 10 and 11) runs in a small window kept
// off the screen. Several times a second a picture of its page is taken and drawn on the theatre wall
// (TheatreWorld.cpp). Clicks on the wall, the wheel and typing go back to the page; the small search
// and control bar (back, forward, reload, the address or search box, play / pause) sits under the wall.
//
// If the WebView2 runtime is missing (very old Windows 10), the wall says so and a search opens in the
// PC's own browser, as before. Nothing here is on the Quest / VR versions.
#pragma once

#ifdef XI_DESKTOP
#include <cstdint>
#include <string>
#include <vector>

struct ICoreWebView2;
struct ICoreWebView2Controller;
struct IWICImagingFactory;

namespace XiWorld
{
    class WallBrowser
    {
    public:
        static constexpr int PageW = 1280;   // the page's size in its own (CSS) pixels: 16:9
        static constexpr int PageH = 720;

        ~WallBrowser();
        void Start(HWND owner);                    // starts the engine once (it takes a moment)
        void Shutdown();
        bool Started() const { return m_started; }
        bool Ready() const { return m_view != nullptr; }
        bool Failed() const { return m_failed; }
        std::wstring const& Status() const { return m_status; }

        void Navigate(std::wstring const& text);   // an address, or words to search for
        void NavigateHtml(std::wstring const& html);   // a page from text (the build check)
        void Back();
        void Forward();
        void Reload();
        void PlayPause();                          // the page's video
        void PauseVideo();                         // when the wall goes back to the video or the theatre closes
        void ClickAt(double x, double y);          // page pixels; a click on a text box starts typing into it
        void ScrollBy(double dy);
        void TypeText(std::wstring const& text);   // into the page's text box
        void TypeEnter();
        void TypeBackspace();
        bool PageTyping() const { return m_pageTyping; }
        void StopPageTyping() { m_pageTyping = false; }

        bool Loading() const { return m_loading; }
        bool CanGoBack() const { return m_canBack; }
        bool CanGoForward() const { return m_canForward; }
        std::wstring const& Address() const { return m_address; }
        std::wstring const& Title() const { return m_title; }

        // Pictures of the page (BGRA, premultiplied). Pump once a frame.
        void Pump();
        uint32_t ShotSerial() const { return m_shotSerial; }
        uint32_t ShotWidth() const { return m_shotW; }
        uint32_t ShotHeight() const { return m_shotH; }
        uint8_t const* ShotPixels() const { return m_shot.empty() ? nullptr : m_shot.data(); }

    private:
        void Script(std::wstring const& js, bool watchTyping = false);
        void OnShot(void* stream);
        void UpdateNav();

        bool m_started = false, m_failed = false, m_loading = false, m_canBack = false, m_canForward = false;
        bool m_pageTyping = false, m_capturing = false;
        std::wstring m_status, m_address, m_title, m_pending;
        bool m_pendingHtml = false;
        HWND m_host = nullptr;
        ICoreWebView2Controller* m_controller = nullptr;
        ICoreWebView2* m_view = nullptr;
        IWICImagingFactory* m_wic = nullptr;
        unsigned long long m_lastShotTick = 0;
        std::vector<uint8_t> m_shot;
        uint32_t m_shotW = 0, m_shotH = 0, m_shotSerial = 0;
    };
}
#endif

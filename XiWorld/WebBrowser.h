// XiWorld - the web browser (1.32). The app now runs on a XAML base (App.cpp), so a real web view
// (the system's UWP WebView, on the Xbox and on a PC) can float over the game: an address bar, back,
// close, and the page. Say "browser" or "YouTube", or pick Web browser on the Gamebar.
//
// In the 3D TV and glasses modes the page is drawn in each half of the picture, so it shows to both
// eyes (flat, like a screen in front of you).
//
// 1.38: inside a PC headset the page shows on a panel in front of you (BrowserXr.cpp). The web view
// stays on the monitor, and a picture of it is taken several times a second (SetCapture) for the
// headset; the hand controllers click, scroll and type into the page through small scripts
// (ClickAt, ScrollAt, TypeText, TypeKey).
#pragma once

#include <chrono>
#include <cstdint>
#include <string>
#include <vector>

namespace XiWorld
{
    class WebBrowser
    {
    public:
#ifdef XI_DESKTOP
        // Windows PC desktop build: pages open in the PC's own web browser (WebBrowser.cpp).
        void Create();
#else
        // Builds the browser (hidden) on top of the game, inside the app's root grid.
        void Create(winrt::Windows::UI::Xaml::Controls::Grid const& root);
#endif
        void Open(std::wstring const& address);           // empty: the start page
        void Close();
        bool IsOpen() const { return m_open; }
        bool Back();                                      // a page back; false when there is none
        bool Forward();                                   // a page forward; false when there is none
        void Reload();
        bool Loading() const { return m_loading; }
        std::wstring Address() const;                     // the page's address as shown in the bar
        // How the picture is split: 0 full screen, 1 side by side, 2 top and bottom.
        void Layout(int split);
        std::wstring const& Title() const { return m_title; }
        bool TakeClosed() { bool v = m_closedByUser; m_closedByUser = false; return v; }

        static std::wstring Normalize(std::wstring const& text);   // adds https://, or makes a search

        // ---- 1.38: the page in a PC headset
        // While on (and the browser is open), a picture of the page is taken about eight times a second.
        void SetCapture(bool on);
        void PumpCapture();                               // call once a frame
        uint32_t ShotSerial() const { return m_shotSerial; }   // goes up with each new picture
        uint32_t ShotWidth() const { return m_shotW; }
        uint32_t ShotHeight() const { return m_shotH; }
        uint8_t const* ShotPixels() const { return m_shot.empty() ? nullptr : m_shot.data(); }   // BGRA, premultiplied
        // The page's size in its own (CSS) pixels: the web view's size on the monitor.
        double PageWidth() const;
        double PageHeight() const;
        // x, y in page pixels. A click on a text box makes TakeTextFocus() true once.
        void ClickAt(double x, double y);
        void ScrollAt(double x, double y, double dx, double dy);
        void TypeText(std::wstring const& text);          // into the box the page has focused
        enum class Key { Enter, Backspace, Tab };
        void TypeKey(Key key);
        bool TakeTextFocus() { bool v = m_textFocus; m_textFocus = false; return v; }

        static std::wstring JsQuote(std::wstring const& text);   // a JavaScript string literal

    private:
#ifndef XI_DESKTOP
        void Arrange();
        winrt::fire_and_forget CaptureOnce();
        winrt::fire_and_forget RunScript(std::wstring script, bool watchFocus);

        winrt::Windows::UI::Xaml::Controls::Grid m_root{ nullptr };
        winrt::Windows::UI::Xaml::Controls::Border m_frame{ nullptr };
        winrt::Windows::UI::Xaml::Controls::WebView m_web{ nullptr };
        winrt::Windows::UI::Xaml::Controls::TextBox m_address{ nullptr };
        winrt::Windows::UI::Xaml::Shapes::Rectangle m_mirror{ nullptr };
        winrt::Windows::UI::Xaml::Controls::WebViewBrush m_mirrorBrush{ nullptr };
        winrt::Windows::UI::Xaml::DispatcherTimer m_mirrorTimer{ nullptr };
#endif
        bool m_open = false, m_closedByUser = false;
        int m_split = 0;
        std::wstring m_title;
        bool m_loading = false;

        bool m_captureOn = false, m_capturing = false, m_textFocus = false;
        std::chrono::steady_clock::time_point m_lastCapture{};
        std::vector<uint8_t> m_shot;
        uint32_t m_shotW = 0, m_shotH = 0, m_shotSerial = 0;
    };
}

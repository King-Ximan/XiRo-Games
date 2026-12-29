// XiWorld - the web browser over the game (see WebBrowser.h).
#include "pch.h"
#include "WebBrowser.h"
#ifdef XI_DESKTOP
#include <shellapi.h>
#endif

using namespace winrt;
#ifndef XI_DESKTOP
using namespace winrt::Windows::UI::Xaml;
using namespace winrt::Windows::UI::Xaml::Controls;
using namespace winrt::Windows::UI::Xaml::Media;
#endif

namespace XiWorld
{
#ifndef XI_DESKTOP
    namespace
    {
        Button MakeButton(wchar_t const* text)
        {
            Button b;
            b.Content(box_value(hstring(text)));
            b.Margin(ThicknessHelper::FromLengths(4, 0, 4, 0));
            b.MinWidth(64);
            return b;
        }
    }

#endif

    std::wstring WebBrowser::Normalize(std::wstring const& input)
    {
        std::wstring t = input;
        while (!t.empty() && iswspace(t.front())) t.erase(t.begin());
        while (!t.empty() && iswspace(t.back())) t.pop_back();
        if (t.empty()) return L"https://www.bing.com/";
        std::wstring lower;
        for (wchar_t c : t) lower += static_cast<wchar_t>(towlower(c));
        if (lower.rfind(L"http://", 0) == 0 || lower.rfind(L"https://", 0) == 0) return t;
        if (t.find(L' ') == std::wstring::npos && t.find(L'.') != std::wstring::npos) return L"https://" + t;
        // Anything else is a search.
        return L"https://www.bing.com/search?q=" + std::wstring(winrt::Windows::Foundation::Uri::EscapeComponent(hstring(t)).c_str());
    }

#ifdef XI_DESKTOP
    // ---- Windows PC desktop build (XiWorld.exe): the page opens in the PC's own web browser, beside the
    // game. The browser inside the game (and on the PC headset panel) is on the Xbox / store-package build.
    void WebBrowser::Create() {}

    void WebBrowser::Open(std::wstring const& address)
    {
        std::wstring url = Normalize(address.empty() ? std::wstring(L"https://www.bing.com/") : address);
        m_title = url;
        HINSTANCE r = ShellExecuteW(nullptr, L"open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        XiCrash::Event("Browser: opened in the PC's web browser (%s).", reinterpret_cast<INT_PTR>(r) > 32 ? "ok" : "failed");
        m_open = false;   // nothing floats over the game, so the game keeps the keys and mouse
    }
    void WebBrowser::Close() { m_open = false; }
    bool WebBrowser::Back() { return false; }
    bool WebBrowser::Forward() { return false; }
    void WebBrowser::Reload() {}
    std::wstring WebBrowser::Address() const { return m_title; }
    void WebBrowser::Layout(int split) { m_split = split; }
    void WebBrowser::SetCapture(bool on) { m_captureOn = on; }
    void WebBrowser::PumpCapture() {}
    double WebBrowser::PageWidth() const { return 0.0; }
    double WebBrowser::PageHeight() const { return 0.0; }
    void WebBrowser::ClickAt(double, double) {}
    void WebBrowser::ScrollAt(double, double, double, double) {}
    void WebBrowser::TypeText(std::wstring const&) {}
    void WebBrowser::TypeKey(Key) {}
#else
    void WebBrowser::Create(Grid const& root)
    {
        m_root = root;

        Grid inner;
        RowDefinition barRow, pageRow;
        barRow.Height(GridLengthHelper::Auto());
        pageRow.Height(GridLengthHelper::FromValueAndType(1.0, GridUnitType::Star));
        inner.RowDefinitions().Append(barRow);
        inner.RowDefinitions().Append(pageRow);

        // The bar: back, the address, go, close.
        Grid bar;
        bar.Margin(ThicknessHelper::FromLengths(0, 0, 0, 8));
        for (int k = 0; k < 4; ++k)
        {
            ColumnDefinition c;
            c.Width(k == 1 ? GridLengthHelper::FromValueAndType(1.0, GridUnitType::Star) : GridLengthHelper::Auto());
            bar.ColumnDefinitions().Append(c);
        }
        Button back = MakeButton(L"Back");
        back.Click([this](auto&&, auto&&) { if (!Back()) { Close(); m_closedByUser = true; } });
        m_address = TextBox();
        m_address.PlaceholderText(L"Type an address or a search, then Enter");
        m_address.IsSpellCheckEnabled(false);
        m_address.KeyDown([this](auto&&, Input::KeyRoutedEventArgs const& e)
        {
            if (e.Key() == winrt::Windows::System::VirtualKey::Enter) { Open(std::wstring(m_address.Text().c_str())); e.Handled(true); }
        });
        Button go = MakeButton(L"Go");
        go.Click([this](auto&&, auto&&) { Open(std::wstring(m_address.Text().c_str())); });
        Button close = MakeButton(L"Close");
        close.Click([this](auto&&, auto&&) { Close(); m_closedByUser = true; });
        Grid::SetColumn(back, 0);
        Grid::SetColumn(m_address, 1);
        Grid::SetColumn(go, 2);
        Grid::SetColumn(close, 3);
        bar.Children().Append(back);
        bar.Children().Append(m_address);
        bar.Children().Append(go);
        bar.Children().Append(close);
        Grid::SetRow(bar, 0);
        inner.Children().Append(bar);

        m_web = WebView();
        m_web.NavigationStarting([this](auto&&, auto&&) { m_loading = true; });
        m_web.NavigationCompleted([this](auto&&, WebViewNavigationCompletedEventArgs const& e)
        {
            m_loading = false;
            m_title = std::wstring(m_web.DocumentTitle().c_str());
            if (e.Uri()) m_address.Text(e.Uri().AbsoluteUri());
        });
        Grid::SetRow(m_web, 1);
        inner.Children().Append(m_web);

        m_frame = Border();
        m_frame.Background(SolidColorBrush(winrt::Windows::UI::ColorHelper::FromArgb(240, 6, 12, 20)));
        m_frame.BorderBrush(SolidColorBrush(winrt::Windows::UI::ColorHelper::FromArgb(255, 56, 232, 255)));
        m_frame.BorderThickness(ThicknessHelper::FromUniformLength(2));
        m_frame.CornerRadius(CornerRadiusHelper::FromUniformRadius(12));
        m_frame.Padding(ThicknessHelper::FromUniformLength(8));
        m_frame.Child(inner);
        m_frame.Visibility(Visibility::Collapsed);
        m_frame.KeyDown([this](auto&&, Input::KeyRoutedEventArgs const& e)
        {
            if (e.Key() == winrt::Windows::System::VirtualKey::Escape) { Close(); m_closedByUser = true; e.Handled(true); }
        });
        root.Children().Append(m_frame);

        // The other eye's copy in the 3D modes: a picture of the page, refreshed ten times a second.
        m_mirrorBrush = WebViewBrush();
        m_mirrorBrush.Stretch(Stretch::Fill);
        m_mirror = Shapes::Rectangle();
        m_mirror.Fill(m_mirrorBrush);
        m_mirror.IsHitTestVisible(false);
        m_mirror.Visibility(Visibility::Collapsed);
        root.Children().Append(m_mirror);
        m_mirrorTimer = DispatcherTimer();
        m_mirrorTimer.Interval(std::chrono::milliseconds(100));
        m_mirrorTimer.Tick([this](auto&&, auto&&) { if (m_open && m_split != 0) m_mirrorBrush.Redraw(); });

        root.SizeChanged([this](auto&&, auto&&) { Arrange(); });
    }

    void WebBrowser::Open(std::wstring const& address)
    {
        if (!m_web) return;
        std::wstring url = Normalize(address);
        try { m_web.Navigate(winrt::Windows::Foundation::Uri(hstring(url))); }
        catch (...) { return; }
        m_address.Text(hstring(url));
        if (!m_open)
        {
            m_open = true;
            m_frame.Visibility(Visibility::Visible);
            if (m_split != 0) { m_mirrorBrush.SetSource(m_web); m_mirror.Visibility(Visibility::Visible); m_mirrorTimer.Start(); }
        }
        Arrange();
        m_web.Focus(FocusState::Programmatic);   // on the Xbox the controller becomes a pointer in the page
    }

    void WebBrowser::Close()
    {
        if (!m_open) return;
        m_open = false;
        m_frame.Visibility(Visibility::Collapsed);
        m_mirror.Visibility(Visibility::Collapsed);
        m_mirrorTimer.Stop();
        m_shot.clear();
        m_shotW = m_shotH = 0;
        ++m_shotSerial;
        m_loading = false;
        try { m_web.NavigateToString(L"<html><body style='background:#06101a'></body></html>"); } catch (...) {}   // stops sound and video
    }

    bool WebBrowser::Back()
    {
        if (m_web && m_web.CanGoBack()) { m_web.GoBack(); return true; }
        return false;
    }

    bool WebBrowser::Forward()
    {
        if (m_web && m_web.CanGoForward()) { m_web.GoForward(); return true; }
        return false;
    }

    void WebBrowser::Reload()
    {
        if (m_web && m_open) { try { m_web.Refresh(); } catch (...) {} }
    }

    std::wstring WebBrowser::Address() const
    {
        return m_address ? std::wstring(m_address.Text().c_str()) : std::wstring();
    }

    void WebBrowser::Layout(int split)
    {
        if (split == m_split) return;
        m_split = split;
        if (m_open)
        {
            if (m_split != 0) { m_mirrorBrush.SetSource(m_web); m_mirror.Visibility(Visibility::Visible); m_mirrorTimer.Start(); }
            else { m_mirror.Visibility(Visibility::Collapsed); m_mirrorTimer.Stop(); }
        }
        Arrange();
    }

    void WebBrowser::Arrange()
    {
        if (!m_root || !m_frame) return;
        double w = m_root.ActualWidth(), h = m_root.ActualHeight();
        if (w <= 0 || h <= 0) return;
        m_frame.HorizontalAlignment(HorizontalAlignment::Stretch);
        m_frame.VerticalAlignment(VerticalAlignment::Stretch);
        m_mirror.HorizontalAlignment(HorizontalAlignment::Stretch);
        m_mirror.VerticalAlignment(VerticalAlignment::Stretch);
        switch (m_split)
        {
        case 1:   // side by side: the page in the left half, its copy in the right half
            m_frame.Margin(ThicknessHelper::FromLengths(w * 0.03, h * 0.06, w * 0.53, h * 0.06));
            m_mirror.Margin(ThicknessHelper::FromLengths(w * 0.53, h * 0.06, w * 0.03, h * 0.06));
            break;
        case 2:   // top and bottom
            m_frame.Margin(ThicknessHelper::FromLengths(w * 0.06, h * 0.02, w * 0.06, h * 0.52));
            m_mirror.Margin(ThicknessHelper::FromLengths(w * 0.06, h * 0.52, w * 0.06, h * 0.02));
            break;
        default:  // full screen: a big window in front of the game
            m_frame.Margin(ThicknessHelper::FromLengths(w * 0.05, h * 0.05, w * 0.05, h * 0.05));
            break;
        }
    }

    // ------------------------------------------------------------------ 1.38: the page in a PC headset
    using namespace winrt::Windows::Graphics::Imaging;
    using namespace winrt::Windows::Storage::Streams;

    namespace
    {
        constexpr uint32_t ShotMaxWidth = 1600;                              // the headset panel's own width
        constexpr auto ShotInterval = std::chrono::milliseconds(120);       // about eight pictures a second
    }

    void WebBrowser::SetCapture(bool on)
    {
        if (on == m_captureOn) return;
        m_captureOn = on;
        if (!on) { m_shot.clear(); m_shotW = m_shotH = 0; ++m_shotSerial; }
    }

    void WebBrowser::PumpCapture()
    {
        if (!m_captureOn || !m_open || m_capturing || !m_web) return;
        auto now = std::chrono::steady_clock::now();
        if (now - m_lastCapture < ShotInterval) return;
        m_lastCapture = now;
        CaptureOnce();
    }

    winrt::fire_and_forget WebBrowser::CaptureOnce()
    {
        // The web view draws itself on the monitor; this asks it for a picture of the page as shown.
        m_capturing = true;
        WebView web = m_web;
        winrt::apartment_context ui;
        std::vector<uint8_t> pixels;
        uint32_t w = 0, h = 0;
        try
        {
            InMemoryRandomAccessStream stream;
            co_await web.CapturePreviewToStreamAsync(stream);
            stream.Seek(0);
            BitmapDecoder decoder = co_await BitmapDecoder::CreateAsync(stream);
            w = decoder.PixelWidth();
            h = decoder.PixelHeight();
            BitmapTransform transform;
            if (w > ShotMaxWidth && w > 0)
            {
                h = std::max<uint32_t>(1, static_cast<uint32_t>(static_cast<uint64_t>(h) * ShotMaxWidth / w));
                w = ShotMaxWidth;
                transform.ScaledWidth(w);
                transform.ScaledHeight(h);
                transform.InterpolationMode(BitmapInterpolationMode::Linear);
            }
            PixelDataProvider data = co_await decoder.GetPixelDataAsync(BitmapPixelFormat::Bgra8, BitmapAlphaMode::Premultiplied,
                transform, ExifOrientationMode::IgnoreExifOrientation, ColorManagementMode::DoNotColorManage);
            winrt::com_array<uint8_t> raw = data.DetachPixelData();
            if (w > 0 && h > 0 && raw.size() >= static_cast<size_t>(w) * h * 4)
                pixels.assign(raw.begin(), raw.begin() + static_cast<size_t>(w) * h * 4);
        }
        catch (...)
        {
            pixels.clear();   // a page that can't be pictured yet (still loading): try again next time
        }
        co_await ui;
        m_capturing = false;
        if (!pixels.empty() && m_open && m_captureOn)
        {
            m_shot.swap(pixels);
            m_shotW = w;
            m_shotH = h;
            ++m_shotSerial;
        }
    }

    double WebBrowser::PageWidth() const { return m_web ? m_web.ActualWidth() : 0.0; }
    double WebBrowser::PageHeight() const { return m_web ? m_web.ActualHeight() : 0.0; }

#endif

    std::wstring WebBrowser::JsQuote(std::wstring const& text)
    {
        std::wstring out = L"\"";
        for (wchar_t c : text)
        {
            switch (c)
            {
            case L'\\': out += L"\\\\"; break;
            case L'"':  out += L"\\\""; break;
            case L'\n': out += L"\\n"; break;
            case L'\r': out += L"\\r"; break;
            case L'\t': out += L"\\t"; break;
            default:
                if (c < 0x20 || c > 0x7E)
                {
                    wchar_t buf[8];
                    swprintf_s(buf, L"\\u%04x", static_cast<unsigned>(c));
                    out += buf;
                }
                else out += c;
            }
        }
        return out + L"\"";
    }

#ifndef XI_DESKTOP
    winrt::fire_and_forget WebBrowser::RunScript(std::wstring script, bool watchFocus)
    {
        if (!m_web || !m_open) co_return;
        WebView web = m_web;
        winrt::apartment_context ui;
        hstring result;
        try
        {
            result = co_await web.InvokeScriptAsync(L"eval", std::vector<hstring>{ hstring(script) });
        }
        catch (...)
        {
            result = L"";   // pages can refuse scripts while they load; the next press tries again
        }
        co_await ui;
        if (watchFocus && result == L"text") m_textFocus = true;
    }

    namespace
    {
        std::wstring Num(double v)
        {
            wchar_t buf[32];
            swprintf_s(buf, L"%.1f", v);
            return buf;
        }
    }

    void WebBrowser::ClickAt(double x, double y)
    {
        // What a mouse click does: press and release on the element under the point, then click it.
        // Text boxes take the focus, so the keyboard types into them.
        std::wstring js =
            L"(function(x,y){var e=document.elementFromPoint(x,y);if(!e)return '';"
            L"var o={bubbles:true,cancelable:true,view:window,clientX:x,clientY:y,button:0,buttons:1};"
            L"var P=window.PointerEvent;"
            L"try{if(P)e.dispatchEvent(new P('pointerdown',o));}catch(_){}"
            L"try{e.dispatchEvent(new MouseEvent('mousedown',o));}catch(_){}"
            L"o.buttons=0;"
            L"try{if(P)e.dispatchEvent(new P('pointerup',o));}catch(_){}"
            L"try{e.dispatchEvent(new MouseEvent('mouseup',o));}catch(_){}"
            L"var t=(e.tagName||'').toUpperCase();"
            L"var typed=e.isContentEditable||t=='TEXTAREA'||(t=='INPUT'&&!/^(button|submit|reset|checkbox|radio|file|image|range|color)$/i.test(e.type||''));"
            L"try{if(e.focus)e.focus();}catch(_){}"
            L"try{if(e.click)e.click();else e.dispatchEvent(new MouseEvent('click',o));}catch(_){}"
            L"return typed?'text':'';})(" + Num(x) + L"," + Num(y) + L")";
        RunScript(js, true);
    }

    void WebBrowser::ScrollAt(double x, double y, double dx, double dy)
    {
        // Scrolls the box under the point if it scrolls on its own (a list, a chat), else the page.
        std::wstring js =
            L"(function(x,y,dx,dy){var e=document.elementFromPoint(x,y);"
            L"while(e&&e!==document.body&&e!==document.documentElement){var s=getComputedStyle(e);"
            L"if(/(auto|scroll)/.test(s.overflowY+s.overflowX)&&(e.scrollHeight>e.clientHeight+1||e.scrollWidth>e.clientWidth+1)){"
            L"var top=e.scrollTop,left=e.scrollLeft;e.scrollTop+=dy;e.scrollLeft+=dx;"
            L"if(e.scrollTop!=top||e.scrollLeft!=left)return;}e=e.parentElement;}"
            L"window.scrollBy(dx,dy);})(" + Num(x) + L"," + Num(y) + L"," + Num(dx) + L"," + Num(dy) + L")";
        RunScript(js, false);
    }

    void WebBrowser::TypeText(std::wstring const& text)
    {
        if (text.empty()) return;
        std::wstring js =
            L"(function(s){var e=document.activeElement;if(!e)return;"
            L"if(e.isContentEditable){document.execCommand('insertText',false,s);return;}"
            L"if(!('value' in e))return;"
            L"var v=e.value||'',a=v.length,b=v.length;"
            L"try{if(typeof e.selectionStart=='number'){a=e.selectionStart;b=e.selectionEnd;}}catch(_){}"
            L"e.value=v.slice(0,a)+s+v.slice(b);"
            L"try{e.selectionStart=e.selectionEnd=a+s.length;}catch(_){}"
            L"try{e.dispatchEvent(new Event('input',{bubbles:true}));}catch(_){}"
            L"})(" + JsQuote(text) + L")";
        RunScript(js, false);
    }

    void WebBrowser::TypeKey(Key key)
    {
        std::wstring js;
        switch (key)
        {
        case Key::Backspace:
            js =
                L"(function(){var e=document.activeElement;if(!e)return;"
                L"if(e.isContentEditable){document.execCommand('delete');return;}"
                L"if(!('value' in e))return;var v=e.value||'',a=v.length,b=v.length;"
                L"try{if(typeof e.selectionStart=='number'){a=e.selectionStart;b=e.selectionEnd;}}catch(_){}"
                L"if(a==b&&a>0)a--;e.value=v.slice(0,a)+v.slice(b);"
                L"try{e.selectionStart=e.selectionEnd=a;}catch(_){}"
                L"try{e.dispatchEvent(new Event('input',{bubbles:true}));}catch(_){}})()";
            break;
        case Key::Enter:
            // Enter in a search box sends it: the page hears the key, then its form's submit button is
            // pressed (so the page's own search code runs), or the form is sent.
            js =
                L"(function(){var e=document.activeElement;if(!e)return;"
                L"var k={key:'Enter',code:'Enter',keyCode:13,which:13,bubbles:true,cancelable:true};var go=true;"
                L"try{go=e.dispatchEvent(new KeyboardEvent('keydown',k));e.dispatchEvent(new KeyboardEvent('keypress',k));e.dispatchEvent(new KeyboardEvent('keyup',k));}catch(_){}"
                L"if(!go)return;"
                L"if((e.tagName||'').toUpperCase()=='TEXTAREA'||e.isContentEditable){if(e.isContentEditable)document.execCommand('insertText',false,'\\n');"
                L"else{e.value+='\\n';try{e.dispatchEvent(new Event('input',{bubbles:true}));}catch(_){}}return;}"
                L"var f=e.form;if(!f)return;"
                L"var b=f.querySelector('button[type=submit],input[type=submit],button:not([type])');"
                L"if(b)b.click();else f.submit();})()";
            break;
        case Key::Tab:
            js =
                L"(function(){var a=Array.prototype.slice.call(document.querySelectorAll('input,textarea,select,button,a[href],[tabindex]'))"
                L".filter(function(e){return !e.disabled&&e.tabIndex>=0&&e.offsetParent!==null;});"
                L"var i=a.indexOf(document.activeElement);var n=a[(i+1)%a.length];if(n)n.focus();})()";
            break;
        }
        RunScript(js, false);
    }
#endif
}

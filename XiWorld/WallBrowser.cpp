// © 2026 King Ximan. All rights reserved.
// XiWorld 1.43 (PC) - the web browser on the theatre's extra-large wall. See WallBrowser.h.
#include "pch.h"
#include "WallBrowser.h"

#ifdef XI_DESKTOP
#include <wrl.h>
#include <wincodec.h>
#include <objidl.h>
#include <shlobj.h>
#include <WebView2.h>
#include <WebView2EnvironmentOptions.h>

using Microsoft::WRL::Callback;
using Microsoft::WRL::ComPtr;

namespace XiWorld
{
    namespace
    {
        std::wstring Normalize(std::wstring t)
        {
            while (!t.empty() && iswspace(t.front())) t.erase(t.begin());
            while (!t.empty() && iswspace(t.back())) t.pop_back();
            if (t.empty()) return L"https://www.bing.com/";
            std::wstring lower;
            for (wchar_t c : t) lower += static_cast<wchar_t>(towlower(c));
            if (lower.rfind(L"http://", 0) == 0 || lower.rfind(L"https://", 0) == 0) return t;
            if (t.find(L' ') == std::wstring::npos && t.find(L'.') != std::wstring::npos) return L"https://" + t;
            // Anything else is a search.
            std::wstring q;
            wchar_t buf[8];
            std::string utf8;
            int n = WideCharToMultiByte(CP_UTF8, 0, t.c_str(), static_cast<int>(t.size()), nullptr, 0, nullptr, nullptr);
            utf8.resize(n > 0 ? n : 0);
            if (n > 0) WideCharToMultiByte(CP_UTF8, 0, t.c_str(), static_cast<int>(t.size()), utf8.data(), n, nullptr, nullptr);
            for (unsigned char c : utf8)
            {
                if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') q += static_cast<wchar_t>(c);
                else if (c == ' ') q += L'+';
                else { swprintf_s(buf, L"%%%02X", c); q += buf; }
            }
            return L"https://www.bing.com/search?q=" + q;
        }

        std::wstring JsQuote(std::wstring const& text)
        {
            std::wstring s = L"\"";
            for (wchar_t c : text)
            {
                if (c == L'"' || c == L'\\') { s += L'\\'; s += c; }
                else if (c == L'\n') s += L"\\n";
                else if (c == L'\r') s += L"\\r";
                else if (c < 32) { wchar_t b[8]; swprintf_s(b, L"\\u%04x", c); s += b; }
                else s += c;
            }
            return s + L"\"";
        }

        LRESULT CALLBACK HostProc(HWND h, UINT m, WPARAM w, LPARAM l) { return DefWindowProcW(h, m, w, l); }
    }

    WallBrowser::~WallBrowser() { Shutdown(); }

    void WallBrowser::Start(HWND owner)
    {
        if (m_started) return;
        m_started = true;
        m_status = L"Starting the browser...";
        XiCrash::Event("Wall browser: starting.");

        // The engine's own window, kept off the screen; only pictures of it are shown on the wall.
        WNDCLASSW wc{};
        wc.lpfnWndProc = HostProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.lpszClassName = L"XiWorldWallBrowser";
        RegisterClassW(&wc);
        m_host = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, wc.lpszClassName, L"", WS_POPUP,
                                 -32000, -32000, PageW, PageH, owner, nullptr, wc.hInstance, nullptr);
        if (!m_host) { m_failed = true; m_status = L"The browser couldn't start."; return; }
        ShowWindow(m_host, SW_SHOWNOACTIVATE);

        CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&m_wic));

        // Its files (cookies, cache) live with XiWorld's own: %LOCALAPPDATA%\XiWorld\WallBrowser.
        std::wstring folder;
        PWSTR local = nullptr;
        if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &local)) && local)
        {
            folder = std::wstring(local) + L"\\XiWorld\\WallBrowser";
            CoTaskMemFree(local);
        }

        auto options = Microsoft::WRL::Make<CoreWebView2EnvironmentOptions>();
        // Keep drawing while the window is off the screen, and let videos start with a click on the wall.
        options->put_AdditionalBrowserArguments(
            L"--disable-features=CalculateNativeWinOcclusion --disable-backgrounding-occluded-windows "
            L"--disable-renderer-backgrounding --autoplay-policy=no-user-gesture-required");

        HRESULT hr = CreateCoreWebView2EnvironmentWithOptions(nullptr, folder.empty() ? nullptr : folder.c_str(), options.Get(),
            Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>(
                [this](HRESULT result, ICoreWebView2Environment* env) -> HRESULT
                {
                    if (FAILED(result) || !env)
                    {
                        m_failed = true;
                        m_status = L"This PC needs Microsoft Edge WebView2 for the wall browser.";
                        XiCrash::Event("Wall browser: no WebView2 runtime (0x%08X).", static_cast<unsigned>(result));
                        return S_OK;
                    }
                    env->CreateCoreWebView2Controller(m_host, Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(
                        [this](HRESULT r2, ICoreWebView2Controller* controller) -> HRESULT
                        {
                            if (FAILED(r2) || !controller)
                            {
                                m_failed = true;
                                m_status = L"The browser couldn't start.";
                                XiCrash::Event("Wall browser: controller failed (0x%08X).", static_cast<unsigned>(r2));
                                return S_OK;
                            }
                            m_controller = controller;
                            m_controller->AddRef();
                            ComPtr<ICoreWebView2Controller3> c3;
                            if (SUCCEEDED(m_controller->QueryInterface(IID_PPV_ARGS(&c3))))
                            {
                                c3->put_ShouldDetectMonitorScaleChanges(FALSE);
                                c3->put_RasterizationScale(1.0);   // page pixels = picture pixels
                            }
                            RECT bounds{ 0, 0, PageW, PageH };
                            m_controller->put_Bounds(bounds);
                            m_controller->put_IsVisible(TRUE);
                            m_controller->get_CoreWebView2(&m_view);
                            if (!m_view) { m_failed = true; m_status = L"The browser couldn't start."; return S_OK; }

                            ComPtr<ICoreWebView2Settings> settings;
                            if (SUCCEEDED(m_view->get_Settings(&settings)))
                            {
                                settings->put_AreDevToolsEnabled(FALSE);
                                settings->put_AreDefaultContextMenusEnabled(FALSE);
                                settings->put_IsStatusBarEnabled(FALSE);
                            }
                            EventRegistrationToken t{};
                            m_view->add_NavigationStarting(Callback<ICoreWebView2NavigationStartingEventHandler>(
                                [this](ICoreWebView2*, ICoreWebView2NavigationStartingEventArgs*) -> HRESULT
                                { m_loading = true; m_pageTyping = false; return S_OK; }).Get(), &t);
                            m_view->add_NavigationCompleted(Callback<ICoreWebView2NavigationCompletedEventHandler>(
                                [this](ICoreWebView2*, ICoreWebView2NavigationCompletedEventArgs* a) -> HRESULT
                                {
                                    m_loading = false;
                                    BOOL ok = TRUE;
                                    if (a) a->get_IsSuccess(&ok);
                                    XiCrash::Event("Wall browser: page %s.", ok ? "loaded" : "did not load");
                                    UpdateNav();
                                    return S_OK;
                                }).Get(), &t);
                            m_view->add_SourceChanged(Callback<ICoreWebView2SourceChangedEventHandler>(
                                [this](ICoreWebView2*, ICoreWebView2SourceChangedEventArgs*) -> HRESULT { UpdateNav(); return S_OK; }).Get(), &t);
                            m_view->add_DocumentTitleChanged(Callback<ICoreWebView2DocumentTitleChangedEventHandler>(
                                [this](ICoreWebView2* v, IUnknown*) -> HRESULT
                                {
                                    LPWSTR s = nullptr;
                                    if (SUCCEEDED(v->get_DocumentTitle(&s)) && s) { m_title = s; CoTaskMemFree(s); }
                                    return S_OK;
                                }).Get(), &t);
                            // A link that opens a new window opens on the wall instead.
                            m_view->add_NewWindowRequested(Callback<ICoreWebView2NewWindowRequestedEventHandler>(
                                [this](ICoreWebView2* v, ICoreWebView2NewWindowRequestedEventArgs* a) -> HRESULT
                                {
                                    LPWSTR uri = nullptr;
                                    if (a && SUCCEEDED(a->get_Uri(&uri)) && uri)
                                    {
                                        a->put_Handled(TRUE);
                                        v->Navigate(uri);
                                        CoTaskMemFree(uri);
                                    }
                                    return S_OK;
                                }).Get(), &t);

                            m_status.clear();
                            XiCrash::Event("Wall browser: ready.");
                            if (!m_pending.empty())
                            {
                                std::wstring p = m_pending;
                                m_pending.clear();
                                if (m_pendingHtml) NavigateHtml(p); else Navigate(p);
                            }
                            return S_OK;
                        }).Get());
                    return S_OK;
                }).Get());
        if (FAILED(hr))
        {
            m_failed = true;
            m_status = L"This PC needs Microsoft Edge WebView2 for the wall browser.";
            XiCrash::Event("Wall browser: no WebView2 runtime (0x%08X).", static_cast<unsigned>(hr));
        }
    }

    void WallBrowser::Shutdown()
    {
        if (m_view) { m_view->Release(); m_view = nullptr; }
        if (m_controller) { m_controller->Close(); m_controller->Release(); m_controller = nullptr; }
        if (m_wic) { m_wic->Release(); m_wic = nullptr; }
        if (m_host) { DestroyWindow(m_host); m_host = nullptr; }
    }

    void WallBrowser::UpdateNav()
    {
        if (!m_view) return;
        LPWSTR s = nullptr;
        if (SUCCEEDED(m_view->get_Source(&s)) && s)
        {
            m_address = s;
            if (m_address.rfind(L"data:", 0) == 0) m_address.clear();
            CoTaskMemFree(s);
        }
        BOOL b = FALSE;
        if (SUCCEEDED(m_view->get_CanGoBack(&b))) m_canBack = b != FALSE;
        if (SUCCEEDED(m_view->get_CanGoForward(&b))) m_canForward = b != FALSE;
    }

    void WallBrowser::Navigate(std::wstring const& text)
    {
        std::wstring url = Normalize(text);
        if (!m_view)
        {
            m_pending = url;
            m_pendingHtml = false;
            return;
        }
        m_loading = true;
        m_address = url;
        m_view->Navigate(url.c_str());
    }

    void WallBrowser::NavigateHtml(std::wstring const& html)
    {
        if (!m_view) { m_pending = html; m_pendingHtml = true; return; }
        m_loading = true;
        m_view->NavigateToString(html.c_str());
    }

    void WallBrowser::Back() { if (m_view) m_view->GoBack(); }
    void WallBrowser::Forward() { if (m_view) m_view->GoForward(); }
    void WallBrowser::Reload() { if (m_view) { m_loading = true; m_view->Reload(); } }

    void WallBrowser::Script(std::wstring const& js, bool watchTyping)
    {
        if (!m_view) return;
        m_view->ExecuteScript(js.c_str(), Callback<ICoreWebView2ExecuteScriptCompletedHandler>(
            [this, watchTyping](HRESULT hr, LPCWSTR result) -> HRESULT
            {
                if (watchTyping) m_pageTyping = SUCCEEDED(hr) && result && wcscmp(result, L"true") == 0;
                return S_OK;
            }).Get());
    }

    void WallBrowser::PlayPause()
    {
        Script(L"(function(){var v=document.querySelector('video');if(!v)return;if(v.paused)v.play();else v.pause();})()");
    }

    void WallBrowser::PauseVideo()
    {
        Script(L"document.querySelectorAll('video,audio').forEach(function(v){v.pause();})");
    }

    void WallBrowser::ClickAt(double x, double y)
    {
        wchar_t js[1024];
        swprintf_s(js,
            L"(function(x,y){var e=document.elementFromPoint(x,y);if(!e)return false;"
            L"['pointerdown','mousedown','pointerup','mouseup'].forEach(function(t){e.dispatchEvent(new MouseEvent(t,{bubbles:true,cancelable:true,clientX:x,clientY:y,view:window}));});"
            L"if(e.focus)e.focus();e.click();var a=document.activeElement;"
            L"return !!a&&(a.isContentEditable||a.tagName=='TEXTAREA'||(a.tagName=='INPUT'&&!/^(button|submit|checkbox|radio|range|color|file|image|reset)$/i.test(a.type)));})(%.1f,%.1f)",
            x, y);
        Script(js, true);
    }

    void WallBrowser::ScrollBy(double dy)
    {
        wchar_t js[256];
        swprintf_s(js, L"window.scrollBy({top:%.0f,left:0,behavior:'auto'})", dy);
        Script(js);
    }

    void WallBrowser::TypeText(std::wstring const& text)
    {
        Script(L"document.execCommand('insertText',false," + JsQuote(text) + L")");
    }

    void WallBrowser::TypeBackspace() { Script(L"document.execCommand('delete',false,null)"); }

    void WallBrowser::TypeEnter()
    {
        Script(L"(function(){var a=document.activeElement;if(!a)return;"
               L"var o={key:'Enter',code:'Enter',keyCode:13,which:13,bubbles:true,cancelable:true};"
               L"var go=a.dispatchEvent(new KeyboardEvent('keydown',o));a.dispatchEvent(new KeyboardEvent('keypress',o));a.dispatchEvent(new KeyboardEvent('keyup',o));"
               L"if(a.tagName=='TEXTAREA'||a.isContentEditable){if(go)document.execCommand('insertText',false,'\\n');return;}"
               L"if(go&&a.form){if(a.form.requestSubmit)a.form.requestSubmit();else a.form.submit();}})()");
    }

    // A picture of the page about eight times a second (JPEG from the engine, turned into BGRA here).
    void WallBrowser::Pump()
    {
        if (!m_view || m_capturing || !m_wic) return;
        unsigned long long now = GetTickCount64();
        if (now - m_lastShotTick < 125) return;
        m_lastShotTick = now;
        IStream* stream = nullptr;
        if (FAILED(CreateStreamOnHGlobal(nullptr, TRUE, &stream)) || !stream) return;
        m_capturing = true;
        HRESULT hr = m_view->CapturePreview(COREWEBVIEW2_CAPTURE_PREVIEW_IMAGE_FORMAT_JPEG, stream,
            Callback<ICoreWebView2CapturePreviewCompletedHandler>(
                [this, stream](HRESULT r) -> HRESULT
                {
                    if (SUCCEEDED(r)) OnShot(stream);
                    stream->Release();
                    m_capturing = false;
                    return S_OK;
                }).Get());
        if (FAILED(hr)) { stream->Release(); m_capturing = false; }
    }

    void WallBrowser::OnShot(void* p)
    {
        IStream* stream = static_cast<IStream*>(p);
        LARGE_INTEGER zero{};
        stream->Seek(zero, STREAM_SEEK_SET, nullptr);
        ComPtr<IWICBitmapDecoder> decoder;
        ComPtr<IWICBitmapFrameDecode> frame;
        ComPtr<IWICFormatConverter> conv;
        if (FAILED(m_wic->CreateDecoderFromStream(stream, nullptr, WICDecodeMetadataCacheOnDemand, &decoder))) return;
        if (FAILED(decoder->GetFrame(0, &frame))) return;
        if (FAILED(m_wic->CreateFormatConverter(&conv))) return;
        if (FAILED(conv->Initialize(frame.Get(), GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom))) return;
        UINT w = 0, h = 0;
        conv->GetSize(&w, &h);
        if (w == 0 || h == 0 || w > 4096 || h > 4096) return;
        std::vector<uint8_t> pixels(static_cast<size_t>(w) * h * 4);
        if (FAILED(conv->CopyPixels(nullptr, w * 4, static_cast<UINT>(pixels.size()), pixels.data()))) return;
        m_shot.swap(pixels);
        m_shotW = w;
        m_shotH = h;
        ++m_shotSerial;
    }
}
#endif

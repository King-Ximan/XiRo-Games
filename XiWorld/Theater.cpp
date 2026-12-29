// XiWorld - the theatre's video player (see Theater.h).
#include "pch.h"
#include "Theater.h"

#include <inspectable.h>
#include <windows.graphics.directx.direct3d11.interop.h>   // CreateDirect3D11SurfaceFromDXGISurface
#include <cwctype>

using namespace DirectX;
using namespace winrt;
using namespace winrt::Windows::Media::Playback;
using namespace winrt::Windows::Media::Core;
using namespace winrt::Windows::Gaming::Input;

namespace XiWorld
{
    namespace
    {
        struct SphereVertex
        {
            XMFLOAT3 position;
            XMFLOAT3 normal;
            XMFLOAT2 uv;
        };
        static_assert(sizeof(SphereVertex) == 32, "must match the renderer's input layout");

        bool Has(GamepadButtons state, GamepadButtons button) { return (state & button) == button; }

#ifdef XI_DESKTOP
        const wchar_t* NoVideosText = L"No videos yet. Put .mp4 files in %LOCALAPPDATA%\\XiWorld\\Videos";
#else
        const wchar_t* NoVideosText = L"No videos yet. Put .mp4 files in LocalState\\Videos with Device Portal";
#endif

        bool Contains(std::wstring const& s, const wchar_t* part) { return s.find(part) != std::wstring::npos; }

        const wchar_t* Extensions[] = { L".mp4", L".m4v", L".mov", L".mkv", L".webm", L".wmv", L".avi" };
    }

    void Theater::CreateDeviceResources(ID3D11Device* device)
    {
        m_device.copy_from(device);
        m_texture = nullptr;
        m_srv = nullptr;
        m_surface = nullptr;
        m_texW = m_texH = 0;
        m_hasFrame = false;

        // Inside of a unit sphere with equirectangular texture coordinates (360), and the front half (180).
        const int nu = 96, nv = 48;
        std::vector<uint16_t> idx;
        for (int b = 0; b < nv; ++b)
            for (int a = 0; a < nu; ++a)
            {
                uint16_t p0 = static_cast<uint16_t>(b * (nu + 1) + a), p1 = static_cast<uint16_t>(p0 + 1);
                uint16_t p2 = static_cast<uint16_t>(p0 + nu + 1), p3 = static_cast<uint16_t>(p2 + 1);
                for (uint16_t q : { p0, p1, p3, p0, p3, p2 }) idx.push_back(q);
            }
        m_sphereIndexCount = static_cast<UINT>(idx.size());
        for (int half = 0; half < 2; ++half)
        {
            std::vector<SphereVertex> v;
            for (int b = 0; b <= nv; ++b)
                for (int a = 0; a <= nu; ++a)
                {
                    float u = static_cast<float>(a) / nu, t = static_cast<float>(b) / nv;
                    float lon = (u - 0.5f) * (half ? XM_PI : XM_2PI), lat = (0.5f - t) * XM_PI;
                    XMFLOAT3 d(std::sin(lon) * std::cos(lat), std::sin(lat), -std::cos(lon) * std::cos(lat));
                    v.push_back(SphereVertex{ d, XMFLOAT3(-d.x, -d.y, -d.z), XMFLOAT2(u, t) });
                }
            D3D11_BUFFER_DESC desc{};
            desc.ByteWidth = static_cast<UINT>(v.size() * sizeof(SphereVertex));
            desc.Usage = D3D11_USAGE_DEFAULT;
            desc.BindFlags = D3D11_BIND_VERTEX_BUFFER;
            D3D11_SUBRESOURCE_DATA init{ v.data(), 0, 0 };
            auto& out = half ? m_halfVB : m_fullVB;
            out = nullptr;
            check_hresult(device->CreateBuffer(&desc, &init, out.put()));
        }
        D3D11_BUFFER_DESC desc{};
        desc.ByteWidth = static_cast<UINT>(idx.size() * sizeof(uint16_t));
        desc.Usage = D3D11_USAGE_DEFAULT;
        desc.BindFlags = D3D11_BIND_INDEX_BUFFER;
        D3D11_SUBRESOURCE_DATA init{ idx.data(), 0, 0 };
        m_sphereIB = nullptr;
        check_hresult(device->CreateBuffer(&desc, &init, m_sphereIB.put()));

        D3D11_DEPTH_STENCIL_DESC dd{};
        dd.DepthEnable = FALSE;
        dd.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
        dd.DepthFunc = D3D11_COMPARISON_ALWAYS;
        m_noDepth = nullptr;
        check_hresult(device->CreateDepthStencilState(&dd, m_noDepth.put()));

        D3D11_RASTERIZER_DESC rd{};
        rd.FillMode = D3D11_FILL_SOLID;
        rd.CullMode = D3D11_CULL_NONE;
        rd.DepthClipEnable = TRUE;
        m_noCull = nullptr;
        check_hresult(device->CreateRasterizerState(&rd, m_noCull.put()));
    }

    void Theater::Scan()
    {
        m_files.clear();
        try
        {
            std::wstring folder(XiWorld::LocalFolder().c_str());
            folder += L"\\Videos";
            CreateDirectoryW(folder.c_str(), nullptr);
            WIN32_FIND_DATAW fd{};
            HANDLE h = FindFirstFileExW((folder + L"\\*").c_str(), FindExInfoBasic, &fd, FindExSearchNameMatch, nullptr, 0);
            if (h == INVALID_HANDLE_VALUE) return;
            do
            {
                if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
                std::wstring name(fd.cFileName), lower(name);
                for (auto& c : lower) c = static_cast<wchar_t>(towlower(c));
                for (auto ext : Extensions)
                {
                    size_t n = wcslen(ext);
                    if (lower.size() > n && lower.compare(lower.size() - n, n, ext) == 0) { m_files.push_back(name); break; }
                }
            } while (FindNextFileW(h, &fd));
            FindClose(h);
            std::sort(m_files.begin(), m_files.end());
        }
        catch (...) {}
    }

    void Theater::Open()
    {
        m_open = true;
        Scan();
        try
        {
            if (!m_player)
            {
                m_player = MediaPlayer();
                m_player.IsVideoFrameServerEnabled(true);
                m_player.AutoPlay(true);
                m_player.IsLoopingEnabled(true);
                m_player.Volume(m_volume);
                m_frameToken = m_player.VideoFrameAvailable([this](MediaPlayer const&, winrt::Windows::Foundation::IInspectable const&) { m_frameReady = true; });
            }
        }
        catch (...)
        {
            m_message = L"Video playback isn't available on this console";
            return;
        }
        if (m_files.empty())
        {
            m_message = NoVideosText;
            return;
        }
        if (m_index < 0 || m_index >= static_cast<int>(m_files.size())) Load(0);
        else
        {
            try { if (!Playing()) m_player.Play(); } catch (...) {}
            m_message.clear();
        }
    }

    void Theater::PlayUrl(std::wstring const& url)
    {
        m_open = true;
        m_immersive = false;
        m_formatChosen = true;
        m_format = VideoFormat::Flat;
        m_name = L"Live stream";
        m_hasFrame = false;
        m_videoW = m_videoH = 0;
        try
        {
            if (!m_player)
            {
                m_player = MediaPlayer();
                m_player.IsVideoFrameServerEnabled(true);
                m_player.AutoPlay(true);
                m_player.Volume(m_volume);
                m_frameToken = m_player.VideoFrameAvailable([this](MediaPlayer const&, winrt::Windows::Foundation::IInspectable const&) { m_frameReady = true; });
            }
            m_player.IsLoopingEnabled(false);
            m_player.Source(MediaSource::CreateFromUri(winrt::Windows::Foundation::Uri(hstring(url))));
            m_player.Play();
            m_message.clear();
        }
        catch (...)
        {
            m_message = L"Could not open the stream address";
        }
    }

    void Theater::OpenShared(std::wstring const& uri)
    {
        m_open = true;
        m_immersive = false;
        m_formatChosen = true;
        m_format = VideoFormat::Flat;
        m_name = L"XiWorld Theatre";
        m_hasFrame = false;
        m_videoW = m_videoH = 0;
        m_rate = 1.0;
        try
        {
            if (!m_player)
            {
                m_player = MediaPlayer();
                m_player.IsVideoFrameServerEnabled(true);
                m_player.Volume(m_volume);
                m_frameToken = m_player.VideoFrameAvailable([this](MediaPlayer const&, winrt::Windows::Foundation::IInspectable const&) { m_frameReady = true; });
            }
            m_player.AutoPlay(false);
            m_player.IsLoopingEnabled(false);
            m_player.Source(MediaSource::CreateFromUri(winrt::Windows::Foundation::Uri(hstring(uri))));
            m_message.clear();
        }
        catch (...)
        {
            m_message = L"Could not open the theatre's video";
        }
    }

    bool Theater::Loaded() const
    {
        try
        {
            if (!m_player) return false;
            auto state = m_player.PlaybackSession().PlaybackState();
            return state == MediaPlaybackState::Playing || state == MediaPlaybackState::Paused;
        }
        catch (...) { return false; }
    }

    void Theater::SetPlaying(bool on)
    {
        try { if (m_player) { if (on) m_player.Play(); else m_player.Pause(); } } catch (...) {}
    }

    void Theater::SetPosition(double seconds)
    {
        try
        {
            if (!m_player) return;
            auto session = m_player.PlaybackSession();
            if (!session.CanSeek()) return;
            session.Position(std::chrono::duration_cast<winrt::Windows::Foundation::TimeSpan>(std::chrono::duration<double>(std::max(0.0, seconds))));
        }
        catch (...) {}
    }

    void Theater::SetRate(double rate)
    {
        if (std::fabs(rate - m_rate) < 0.001) return;
        m_rate = rate;
        try { if (m_player) m_player.PlaybackSession().PlaybackRate(rate); } catch (...) {}
    }

    void Theater::SetVolume(double volume)
    {
        volume = std::clamp(volume, 0.0, 1.0);
        if (std::fabs(volume - m_volume) < 0.02) return;
        m_volume = volume;
        try { if (m_player) m_player.Volume(volume); } catch (...) {}
    }

    void Theater::Close()
    {
        m_open = false;
        m_immersive = false;
        try { if (m_player) m_player.Pause(); } catch (...) {}
    }

    void Theater::Load(int index)
    {
        if (m_files.empty() || !m_player) return;
        m_index = (index % static_cast<int>(m_files.size()) + static_cast<int>(m_files.size())) % static_cast<int>(m_files.size());
        m_name = m_files[m_index];
        m_formatChosen = false;
        m_format = Guess(m_name, 0, 0);
        m_immersive = IsSphere();
        m_hasFrame = false;
        m_videoW = m_videoH = 0;
        try
        {
#ifdef XI_DESKTOP
            // XiWorld.exe has no package, so the video is opened by its path in %LOCALAPPDATA%\XiWorld\Videos.
            std::wstring path(XiWorld::LocalFolder().c_str());
            path += L"\\Videos\\" + m_name;
            std::wstring url = L"file:///";
            for (wchar_t c : path)
            {
                if (c == L'\\') url += L'/';
                else if (c == L' ') url += L"%20";
                else if (c == L'#') url += L"%23";
                else if (c == L'%') url += L"%25";
                else url += c;
            }
            winrt::Windows::Foundation::Uri uri{ hstring(url) };
#else
            hstring escaped = winrt::Windows::Foundation::Uri::EscapeComponent(m_name);
            winrt::Windows::Foundation::Uri uri(hstring(L"ms-appdata:///local/Videos/") + escaped);
#endif
            m_player.Source(MediaSource::CreateFromUri(uri));
            m_player.Play();
            m_message.clear();
        }
        catch (...)
        {
            m_message = L"Could not open " + m_name;
        }
    }

    VideoFormat Theater::Guess(std::wstring const& name, UINT w, UINT h)
    {
        std::wstring s(name);
        for (auto& c : s) c = static_cast<wchar_t>(towlower(c));
        bool stereo = Contains(s, L"3d") || Contains(s, L"stereo");
        bool sbs = Contains(s, L"sbs") || Contains(s, L"_lr") || Contains(s, L"-lr");
        bool tb = Contains(s, L"_tb") || Contains(s, L"-tb") || Contains(s, L"_ou") || Contains(s, L"-ou") || Contains(s, L"overunder");
        if (Contains(s, L"360")) return (stereo || tb) && !sbs ? VideoFormat::Full360TB : VideoFormat::Full360;
        if (Contains(s, L"180")) return (stereo || sbs) && !tb ? VideoFormat::Half180SBS : VideoFormat::Half180;
        if (tb) return VideoFormat::TopBottom3D;
        if (sbs || stereo) return VideoFormat::SideBySide3D;
        if (w && h)
        {
            float r = static_cast<float>(w) / h;
            if (r > 1.96f && r < 2.04f) return VideoFormat::Full360;     // equirectangular 2:1
            if (r > 3.4f) return VideoFormat::SideBySide3D;               // full side-by-side
        }
        return VideoFormat::Flat;
    }

    void Theater::Update()
    {
        if (!m_player || !m_device) return;
        try
        {
            auto session = m_player.PlaybackSession();
            UINT w = session.NaturalVideoWidth(), h = session.NaturalVideoHeight();
            if (w && h && (w != m_videoW || h != m_videoH))
            {
                m_videoW = w;
                m_videoH = h;
                if (!m_formatChosen)
                {
                    m_format = Guess(m_name, w, h);
                    if (IsSphere()) m_immersive = true;   // 360 and 180 videos open all around XiRo
                }
            }
            if (!m_videoW || !m_videoH) return;

            // A texture the size of the video (at most 4096 wide or high) that the player copies frames into.
            UINT tw = std::min<UINT>(m_videoW, 4096), th = static_cast<UINT>(static_cast<uint64_t>(m_videoH) * tw / m_videoW);
            if (th > 4096) { tw = static_cast<UINT>(static_cast<uint64_t>(tw) * 4096 / th); th = 4096; }
            if (tw != m_texW || th != m_texH || !m_surface)
            {
                D3D11_TEXTURE2D_DESC td{};
                td.Width = tw;
                td.Height = th;
                td.MipLevels = 1;
                td.ArraySize = 1;
                td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
                td.SampleDesc.Count = 1;
                td.Usage = D3D11_USAGE_DEFAULT;
                td.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
                td.MiscFlags = D3D11_RESOURCE_MISC_SHARED;
                m_texture = nullptr;
                m_srv = nullptr;
                m_surface = nullptr;
                check_hresult(m_device->CreateTexture2D(&td, nullptr, m_texture.put()));
                check_hresult(m_device->CreateShaderResourceView(m_texture.get(), nullptr, m_srv.put()));
                auto dxgi = m_texture.as<IDXGISurface>();
                com_ptr<::IInspectable> inspectable;
                check_hresult(CreateDirect3D11SurfaceFromDXGISurface(dxgi.get(), inspectable.put()));
                m_surface = inspectable.as<winrt::Windows::Graphics::DirectX::Direct3D11::IDirect3DSurface>();
                m_texW = tw;
                m_texH = th;
                m_hasFrame = false;
            }
            if (m_frameReady.exchange(false) && m_surface)
            {
                m_player.CopyFrameToVideoSurface(m_surface);
                m_hasFrame = true;
            }
        }
        catch (hresult_error const& e)
        {
            wchar_t buf[96];
            swprintf_s(buf, L"Video error 0x%08X", static_cast<unsigned>(e.code().value));
            m_message = buf;
        }
        catch (...)
        {
            m_message = L"Video error";
        }
    }

    bool Theater::HandleInput(GamepadReading const& r, GamepadButtons previous)
    {
        auto pressed = [&](GamepadButtons b) { return Has(r.Buttons, b) && !Has(previous, b); };
        if (pressed(GamepadButtons::A)) PlayPause();
        if (pressed(GamepadButtons::RightShoulder)) Next(1);
        if (pressed(GamepadButtons::LeftShoulder)) Next(-1);
        if (pressed(GamepadButtons::DPadLeft)) Seek(-10.0);
        if (pressed(GamepadButtons::DPadRight)) Seek(10.0);
        if (pressed(GamepadButtons::DPadUp) || pressed(GamepadButtons::DPadDown))
        {
            m_volume = std::clamp(m_volume + (pressed(GamepadButtons::DPadUp) ? 0.1 : -0.1), 0.0, 1.0);
            try { if (m_player) m_player.Volume(m_volume); } catch (...) {}
        }
        if (pressed(GamepadButtons::Y)) NextFormat();
        if (pressed(GamepadButtons::X)) m_immersive = !m_immersive;
        return pressed(GamepadButtons::B) || pressed(GamepadButtons::Menu);
    }

    void Theater::PlayPause()
    {
        if (!m_player) return;
        try
        {
            if (Playing()) m_player.Pause();
            else if (m_index < 0) Open();
            else m_player.Play();
        }
        catch (...) {}
    }

    void Theater::Next(int step)
    {
        Scan();
        if (m_files.empty()) { m_message = NoVideosText; return; }
        Load(m_index + step);
    }

    void Theater::Seek(double seconds)
    {
        if (!m_player) return;
        try
        {
            auto session = m_player.PlaybackSession();
            if (!session.CanSeek()) return;
            auto span = std::chrono::duration_cast<winrt::Windows::Foundation::TimeSpan>(std::chrono::duration<double>(seconds));
            auto target = session.Position() + span;
            if (target < winrt::Windows::Foundation::TimeSpan{ 0 }) target = winrt::Windows::Foundation::TimeSpan{ 0 };
            session.Position(target);
        }
        catch (...) {}
    }

    void Theater::NextFormat()
    {
        m_format = static_cast<VideoFormat>((static_cast<int>(m_format) + 1) % static_cast<int>(VideoFormat::Count));
        m_formatChosen = true;
        if (IsSphere()) m_immersive = true;
    }

    float Theater::EyeHalf(float eye) const
    {
        switch (m_format)
        {
        case VideoFormat::SideBySide3D:
        case VideoFormat::Half180SBS:  return eye > 0.0f ? 2.0f : 1.0f;
        case VideoFormat::TopBottom3D:
        case VideoFormat::Full360TB:   return eye > 0.0f ? 4.0f : 3.0f;
        default:                       return 0.0f;
        }
    }

    float Theater::ScreenAspect() const
    {
        if (!m_videoW || !m_videoH) return 16.0f / 9.0f;
        float r = static_cast<float>(m_videoW) / m_videoH;
        if (m_format == VideoFormat::SideBySide3D && r > 2.5f) return r * 0.5f;     // full side-by-side
        if (m_format == VideoFormat::TopBottom3D && r < 1.25f) return r * 2.0f;     // full top/bottom
        return r;
    }

    const wchar_t* Theater::FormatName() const
    {
        switch (m_format)
        {
        case VideoFormat::SideBySide3D: return L"3D side-by-side";
        case VideoFormat::TopBottom3D:  return L"3D top/bottom";
        case VideoFormat::Half180:      return L"180°";
        case VideoFormat::Half180SBS:   return L"180° 3D";
        case VideoFormat::Full360:      return L"360°";
        case VideoFormat::Full360TB:    return L"360° 3D";
        default:                        return L"Flat";
        }
    }

    bool Theater::Playing() const
    {
        try { return m_player && m_player.PlaybackSession().PlaybackState() == MediaPlaybackState::Playing; }
        catch (...) { return false; }
    }

    double Theater::Position() const
    {
        try { return m_player ? std::chrono::duration<double>(m_player.PlaybackSession().Position()).count() : 0.0; }
        catch (...) { return 0.0; }
    }

    double Theater::Duration() const
    {
        try { return m_player ? std::chrono::duration<double>(m_player.PlaybackSession().NaturalDuration()).count() : 0.0; }
        catch (...) { return 0.0; }
    }
}

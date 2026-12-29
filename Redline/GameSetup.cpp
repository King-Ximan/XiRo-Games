// XiRo: Redline - device, render targets, quality scaling, and the settings, records and ghost files.
#include "pch.h"
#include "Game.h"
#include "GpuTypes.h"

// Compiled shader bytecode, generated at build time by FxCompile.
#include "SceneVS.h"
#include "SceneBendVS.h"
#include "ScenePS.h"
#include "PostVS.h"
#include "BloomPS.h"
#include "CompositePS.h"
#include "FxaaPS.h"
#include "XrCopyPS.h"

using namespace DirectX;
using namespace winrt;
using namespace winrt::Windows::UI::Core;
using namespace winrt::Windows::Graphics::Display;

namespace Redline
{
    std::wstring LocalFolder()
    {
        try { return std::wstring(winrt::Windows::Storage::ApplicationData::Current().LocalFolder().Path().c_str()); }
        catch (...) { return std::wstring(); }
    }

    bool ReadAnyFile(std::wstring const& path, std::vector<uint8_t>& out)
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

    bool ReadPackageFile(const wchar_t* relativePath, std::vector<uint8_t>& out)
    {
        try
        {
            std::wstring path(winrt::Windows::ApplicationModel::Package::Current().InstalledLocation().Path().c_str());
            path += L"\\";
            path += relativePath;
            return ReadAnyFile(path, out);
        }
        catch (...)
        {
            return false;
        }
    }

    void Game::Initialize(CoreWindow const& window)
    {
        m_window = window;
        m_input.Attach(window);
        QueryPerformanceFrequency(&m_freq);
        QueryPerformanceCounter(&m_lastTick);

        DetectTier();
        XiCrash::EventW(L"Startup: %s.", m_deviceName);
        LoadSettings();
        LoadRecords();
        XiCrash::Event("Startup: graphics device.");
        CreateDevice();
        XiCrash::Gpu(m_device.get(), static_cast<int>(m_featureLevel));
        XiCrash::Event("Startup: shaders and states.");
        CreateShaders();
        CreateStates();
        CreateShadowMap();
        XiCrash::Event("Startup: vehicles, XiRo and Tripo models.");
        BuildVehicleShapes();
        LoadRobot();
        LoadTripoModels();
        BuildSky();
        XiCrash::Event("Startup: the first track.");
        LoadTrack(m_trackChoice);
        XiCrash::Event("Startup: screen buffers.");
        CreateSizeDependentResources();
        XiCrash::Event("Startup: screen %u x %u.", m_width, m_height);
        XiCrash::Event("Startup: sound.");
        m_audio.Initialize();
        m_audio.master = m_volume / 10.0f;
        m_screen = Screen::Title;
        m_fade = 1.0f;

        // A car on the grid for the title screen to look at.
        m_cars.assign(1, Vehicle{});
        GridSlot g = m_track.Grid(0);
        m_cars[0].Reset(m_vehicle, g.pos, g.heading);
        m_cars[0].player = true;
    }

    void Game::DetectTier()
    {
        m_tier = Tier::SeriesX;
        m_deviceName = L"PC";
        try
        {
            std::wstring form(winrt::Windows::System::Profile::AnalyticsInfo::DeviceForm().c_str());
            std::wstring family(winrt::Windows::System::Profile::AnalyticsInfo::VersionInfo().DeviceFamily().c_str());
            if (form.find(L"Series X") != std::wstring::npos) { m_tier = Tier::SeriesX; m_deviceName = L"Xbox Series X"; }
            else if (form.find(L"Series S") != std::wstring::npos) { m_tier = Tier::SeriesS; m_deviceName = L"Xbox Series S"; }
            else if (family.find(L"Xbox") != std::wstring::npos)
            {
                bool oneX = form.find(L"One X") != std::wstring::npos;
                m_tier = oneX ? Tier::SeriesS : Tier::One;
                m_deviceName = oneX ? L"Xbox One X" : L"Xbox";
            }
        }
        catch (...) {}
        switch (m_tier)
        {
        case Tier::SeriesX: m_maxScale = 1.4f; m_minScale = 0.75f; m_shadowSize = 4096; break;
        case Tier::SeriesS: m_maxScale = 1.0f; m_minScale = 0.6f; m_shadowSize = 2048; break;
        default: m_maxScale = 0.8f; m_minScale = 0.55f; m_shadowSize = 1024; m_shadowsOn = true; break;
        }
    }

    void Game::CreateDevice()
    {
        UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
        D3D_FEATURE_LEVEL levels[] = { D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_1, D3D_FEATURE_LEVEL_10_0 };
        m_device = nullptr;
        m_context = nullptr;
        check_hresult(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, flags, levels, ARRAYSIZE(levels),
            D3D11_SDK_VERSION, m_device.put(), &m_featureLevel, m_context.put()));

        D2D1_FACTORY_OPTIONS options{};
        m_d2dFactory = nullptr;
        check_hresult(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, __uuidof(ID2D1Factory1), &options, m_d2dFactory.put_void()));
        auto dxgiDevice = m_device.as<IDXGIDevice>();
        m_d2dDevice = nullptr;
        m_d2d = nullptr;
        check_hresult(m_d2dFactory->CreateDevice(dxgiDevice.get(), m_d2dDevice.put()));
        check_hresult(m_d2dDevice->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, m_d2d.put()));

        if (!m_dw)
        {
            check_hresult(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), reinterpret_cast<::IUnknown**>(m_dw.put())));
            auto font = [&](float size, DWRITE_FONT_WEIGHT weight, DWRITE_FONT_STYLE style, com_ptr<IDWriteTextFormat>& out)
            {
                check_hresult(m_dw->CreateTextFormat(L"Segoe UI", nullptr, weight, style, DWRITE_FONT_STRETCH_NORMAL, size, L"en-us", out.put()));
            };
            font(96.0f, DWRITE_FONT_WEIGHT_BLACK, DWRITE_FONT_STYLE_ITALIC, m_fontHuge);
            font(54.0f, DWRITE_FONT_WEIGHT_BOLD, DWRITE_FONT_STYLE_ITALIC, m_fontBig);
            font(34.0f, DWRITE_FONT_WEIGHT_BOLD, DWRITE_FONT_STYLE_NORMAL, m_fontTitle);
            font(24.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_FONT_STYLE_NORMAL, m_fontText);
            font(19.0f, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL, m_fontSmall);
            font(28.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_FONT_STYLE_NORMAL, m_fontCentre);
            font(72.0f, DWRITE_FONT_WEIGHT_BLACK, DWRITE_FONT_STYLE_ITALIC, m_fontSpeed);
            m_fontHuge->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
            m_fontBig->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
            m_fontCentre->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
            m_fontCentre->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP);
            m_fontText->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP);
            m_fontSmall->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP);
            m_fontSpeed->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_TRAILING);
        }
        auto brush = [&](float r, float g, float b, float a, com_ptr<ID2D1SolidColorBrush>& out)
        {
            out = nullptr;
            check_hresult(m_d2d->CreateSolidColorBrush(D2D1::ColorF(r, g, b, a), out.put()));
        };
        brush(0.93f, 0.95f, 1.0f, 1.0f, m_brushText);
        brush(1.0f, 0.16f, 0.12f, 1.0f, m_brushAccent);    // redline red
        brush(1.0f, 0.3f, 0.25f, 1.0f, m_brushRed);
        brush(1.0f, 0.76f, 0.24f, 1.0f, m_brushGold);
        brush(0.02f, 0.02f, 0.04f, 0.66f, m_brushPanel);
        brush(0.62f, 0.66f, 0.74f, 1.0f, m_brushDim);
        brush(0.35f, 1.0f, 0.55f, 1.0f, m_brushGreen);
        brush(0.0f, 0.0f, 0.0f, 0.85f, m_brushBlack);
        brush(1.0f, 1.0f, 1.0f, 1.0f, m_brushWhite);

        for (auto& t : m_timers)
        {
            D3D11_QUERY_DESC qd{};
            qd.Query = D3D11_QUERY_TIMESTAMP_DISJOINT;
            t.disjoint = nullptr; t.begin = nullptr; t.end = nullptr; t.pending = false;
            m_device->CreateQuery(&qd, t.disjoint.put());
            qd.Query = D3D11_QUERY_TIMESTAMP;
            m_device->CreateQuery(&qd, t.begin.put());
            m_device->CreateQuery(&qd, t.end.put());
        }
    }

    void Game::CreateShaders()
    {
        m_sceneVS = nullptr; m_bendVS = nullptr; m_postVS = nullptr;
        m_scenePS = nullptr; m_bloomPS = nullptr; m_compositePS = nullptr; m_fxaaPS = nullptr; m_xrCopyPS = nullptr;
        m_layout = nullptr;
        check_hresult(m_device->CreateVertexShader(g_SceneVS, sizeof(g_SceneVS), nullptr, m_sceneVS.put()));
        check_hresult(m_device->CreateVertexShader(g_SceneBendVS, sizeof(g_SceneBendVS), nullptr, m_bendVS.put()));
        check_hresult(m_device->CreateVertexShader(g_PostVS, sizeof(g_PostVS), nullptr, m_postVS.put()));
        check_hresult(m_device->CreatePixelShader(g_ScenePS, sizeof(g_ScenePS), nullptr, m_scenePS.put()));
        check_hresult(m_device->CreatePixelShader(g_BloomPS, sizeof(g_BloomPS), nullptr, m_bloomPS.put()));
        check_hresult(m_device->CreatePixelShader(g_CompositePS, sizeof(g_CompositePS), nullptr, m_compositePS.put()));
        check_hresult(m_device->CreatePixelShader(g_FxaaPS, sizeof(g_FxaaPS), nullptr, m_fxaaPS.put()));
        check_hresult(m_device->CreatePixelShader(g_XrCopyPS, sizeof(g_XrCopyPS), nullptr, m_xrCopyPS.put()));
        D3D11_INPUT_ELEMENT_DESC layout[] = {
            { "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0 },
            { "NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0 },
            { "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 24, D3D11_INPUT_PER_VERTEX_DATA, 0 },
            { "COLOR", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 32, D3D11_INPUT_PER_VERTEX_DATA, 0 },
        };
        check_hresult(m_device->CreateInputLayout(layout, ARRAYSIZE(layout), g_SceneVS, sizeof(g_SceneVS), m_layout.put()));
    }

    void Game::CreateStates()
    {
        auto cb = [&](UINT bytes, com_ptr<ID3D11Buffer>& out)
        {
            D3D11_BUFFER_DESC d{};
            d.ByteWidth = bytes;
            d.Usage = D3D11_USAGE_DEFAULT;
            d.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
            out = nullptr;
            check_hresult(m_device->CreateBuffer(&d, nullptr, out.put()));
        };
        cb(sizeof(FrameConstants), m_frameCB);
        cb(sizeof(ObjectConstants), m_objectCB);
        cb(sizeof(PostConstants), m_postCB);
        cb(sizeof(BendConstants), m_bendCB);
        {
            D3D11_BUFFER_DESC d{};
            d.ByteWidth = m_particleCapacity * 6 * sizeof(Vertex);
            d.Usage = D3D11_USAGE_DYNAMIC;
            d.BindFlags = D3D11_BIND_VERTEX_BUFFER;
            d.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
            m_particleVB = nullptr;
            check_hresult(m_device->CreateBuffer(&d, nullptr, m_particleVB.put()));
        }

        D3D11_BLEND_DESC bd{};
        bd.RenderTarget[0].BlendEnable = TRUE;
        bd.RenderTarget[0].SrcBlend = D3D11_BLEND_SRC_ALPHA;
        bd.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
        bd.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
        bd.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;
        bd.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_ZERO;
        bd.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
        bd.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
        m_alphaBlend = nullptr;
        check_hresult(m_device->CreateBlendState(&bd, m_alphaBlend.put()));
        bd.RenderTarget[0].SrcBlend = D3D11_BLEND_SRC_ALPHA;
        bd.RenderTarget[0].DestBlend = D3D11_BLEND_ONE;
        m_addBlend = nullptr;
        check_hresult(m_device->CreateBlendState(&bd, m_addBlend.put()));

        // Reversed depth (near = 1, far = 0) for precision from the cockpit to the skyline.
        D3D11_DEPTH_STENCIL_DESC dd{};
        dd.DepthEnable = TRUE;
        dd.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL;
        dd.DepthFunc = D3D11_COMPARISON_GREATER_EQUAL;
        m_depthOn = nullptr;
        check_hresult(m_device->CreateDepthStencilState(&dd, m_depthOn.put()));
        dd.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
        m_depthReadOnly = nullptr;
        check_hresult(m_device->CreateDepthStencilState(&dd, m_depthReadOnly.put()));
        dd.DepthEnable = FALSE;
        m_depthOff = nullptr;
        check_hresult(m_device->CreateDepthStencilState(&dd, m_depthOff.put()));
        dd.DepthEnable = TRUE;
        dd.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL;
        dd.DepthFunc = D3D11_COMPARISON_LESS_EQUAL;
        m_depthShadow = nullptr;
        check_hresult(m_device->CreateDepthStencilState(&dd, m_depthShadow.put()));

        D3D11_RASTERIZER_DESC rs{};
        rs.FillMode = D3D11_FILL_SOLID;
        rs.CullMode = D3D11_CULL_NONE;
        rs.DepthClipEnable = TRUE;
        m_rasterNoCull = nullptr;
        check_hresult(m_device->CreateRasterizerState(&rs, m_rasterNoCull.put()));
        rs.DepthBias = 1500;
        rs.SlopeScaledDepthBias = 2.5f;
        rs.DepthBiasClamp = 0.01f;
        m_rasterShadow = nullptr;
        check_hresult(m_device->CreateRasterizerState(&rs, m_rasterShadow.put()));

        D3D11_SAMPLER_DESC sd{};
        sd.Filter = m_featureLevel >= D3D_FEATURE_LEVEL_11_0 ? D3D11_FILTER_ANISOTROPIC : D3D11_FILTER_MIN_MAG_MIP_LINEAR;
        sd.MaxAnisotropy = 8;
        sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_WRAP;
        sd.MaxLOD = FLT_MAX;
        sd.ComparisonFunc = D3D11_COMPARISON_NEVER;
        m_linearWrap = nullptr;
        check_hresult(m_device->CreateSamplerState(&sd, m_linearWrap.put()));
        sd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
        sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
        m_linearClamp = nullptr;
        check_hresult(m_device->CreateSamplerState(&sd, m_linearClamp.put()));
        sd.Filter = D3D11_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT;
        sd.ComparisonFunc = D3D11_COMPARISON_LESS_EQUAL;
        sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_BORDER;
        sd.BorderColor[0] = sd.BorderColor[1] = sd.BorderColor[2] = sd.BorderColor[3] = 1.0f;
        m_shadowCmp = nullptr;
        check_hresult(m_device->CreateSamplerState(&sd, m_shadowCmp.put()));

        const uint32_t white = 0xFFFFFFFFu;
        m_whiteTex = MakeTexture(reinterpret_cast<const uint8_t*>(&white), 1, 1);
    }

    void Game::CreateShadowMap()
    {
        m_shadowDsv = nullptr;
        m_shadowSrv = nullptr;
        D3D11_TEXTURE2D_DESC td{};
        td.Width = td.Height = m_shadowSize;
        td.MipLevels = td.ArraySize = 1;
        td.Format = DXGI_FORMAT_R32_TYPELESS;
        td.SampleDesc.Count = 1;
        td.Usage = D3D11_USAGE_DEFAULT;
        td.BindFlags = D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE;
        com_ptr<ID3D11Texture2D> tex;
        check_hresult(m_device->CreateTexture2D(&td, nullptr, tex.put()));
        D3D11_DEPTH_STENCIL_VIEW_DESC dv{};
        dv.Format = DXGI_FORMAT_D32_FLOAT;
        dv.ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D;
        check_hresult(m_device->CreateDepthStencilView(tex.get(), &dv, m_shadowDsv.put()));
        D3D11_SHADER_RESOURCE_VIEW_DESC sv{};
        sv.Format = DXGI_FORMAT_R32_FLOAT;
        sv.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
        sv.Texture2D.MipLevels = 1;
        check_hresult(m_device->CreateShaderResourceView(tex.get(), &sv, m_shadowSrv.put()));
    }

    void Game::ReleaseSizeDependentResources()
    {
        if (m_d2d) m_d2d->SetTarget(nullptr);
        m_d2dTarget = nullptr;
        if (m_context) m_context->OMSetRenderTargets(0, nullptr, nullptr);
        m_backRtv = nullptr;
        m_hdrRtv = nullptr; m_hdrSrv = nullptr; m_depthDsv = nullptr; m_ldrRtv = nullptr; m_ldrSrv = nullptr;
        for (int i = 0; i < 4; ++i) { m_bloomRtv[i] = nullptr; m_bloomSrv[i] = nullptr; }
        if (m_context) m_context->Flush();
    }

    void Game::CreateSizeDependentResources()
    {
        auto bounds = m_window.Bounds();
        float dpi = DisplayInformation::GetForCurrentView().LogicalDpi();
        UINT winW = std::max<UINT>(1, static_cast<UINT>(std::lround(bounds.Width * dpi / 96.0f)));
        UINT winH = std::max<UINT>(1, static_cast<UINT>(std::lround(bounds.Height * dpi / 96.0f)));
        ChooseOutputSize(winW, winH, m_width, m_height);
        m_hudScale = static_cast<float>(m_height) / 1080.0f;

        ReleaseSizeDependentResources();
        if (m_swapChain)
        {
            HRESULT hr = m_swapChain->ResizeBuffers(2, m_width, m_height, DXGI_FORMAT_B8G8R8A8_UNORM, 0);
            if (hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET)
            {
                XiCrash::DeviceLost("resizing the screen", hr, m_device.get());
                HandleDeviceLost();
                return;
            }
            check_hresult(hr);
        }
        else
        {
            auto dxgiDevice = m_device.as<IDXGIDevice1>();
            com_ptr<IDXGIAdapter> adapter;
            check_hresult(dxgiDevice->GetAdapter(adapter.put()));
            com_ptr<IDXGIFactory2> factory;
            check_hresult(adapter->GetParent(__uuidof(IDXGIFactory2), factory.put_void()));
            DXGI_SWAP_CHAIN_DESC1 desc{};
            desc.Width = m_width;
            desc.Height = m_height;
            desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
            desc.SampleDesc.Count = 1;
            desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
            desc.BufferCount = 2;
            desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
            desc.Scaling = DXGI_SCALING_STRETCH;
            desc.AlphaMode = DXGI_ALPHA_MODE_IGNORE;
            check_hresult(factory->CreateSwapChainForCoreWindow(m_device.get(), winrt::get_unknown(m_window), &desc, nullptr, m_swapChain.put()));
            dxgiDevice->SetMaximumFrameLatency(1);
        }

        com_ptr<ID3D11Texture2D> back;
        check_hresult(m_swapChain->GetBuffer(0, __uuidof(ID3D11Texture2D), back.put_void()));
        check_hresult(m_device->CreateRenderTargetView(back.get(), nullptr, m_backRtv.put()));
        com_ptr<IDXGISurface> surface;
        check_hresult(m_swapChain->GetBuffer(0, __uuidof(IDXGISurface), surface.put_void()));
        D2D1_BITMAP_PROPERTIES1 props = D2D1::BitmapProperties1(
            D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW,
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE), 96.0f, 96.0f);
        check_hresult(m_d2d->CreateBitmapFromDxgiSurface(surface.get(), &props, m_d2dTarget.put()));
        m_d2d->SetTarget(m_d2dTarget.get());
        CreateRenderTargets();
    }

    void Game::CreateRenderTargets()
    {
        float capW = m_tier == Tier::SeriesX ? 3840.0f : (m_tier == Tier::SeriesS ? 2560.0f : 1920.0f);
        float maxScale = std::min(m_maxScale, capW / static_cast<float>(m_width));
        maxScale = std::max(maxScale, 0.5f);
        m_maxScale = maxScale;
        m_renderScale = std::clamp(m_renderScale, m_minScale, m_maxScale);
        m_maxW = std::max<UINT>(1, static_cast<UINT>(m_width * m_maxScale + 0.5f));
        m_maxH = std::max<UINT>(1, static_cast<UINT>(m_height * m_maxScale + 0.5f));
        m_renderW = std::min(m_maxW, std::max<UINT>(64, static_cast<UINT>(m_width * m_renderScale)));
        m_renderH = std::min(m_maxH, std::max<UINT>(64, static_cast<UINT>(m_height * m_renderScale)));

        auto colour = [&](UINT w, UINT h, DXGI_FORMAT fmt, com_ptr<ID3D11RenderTargetView>& rtv, com_ptr<ID3D11ShaderResourceView>& srv)
        {
            D3D11_TEXTURE2D_DESC td{};
            td.Width = w; td.Height = h;
            td.MipLevels = td.ArraySize = 1;
            td.Format = fmt;
            td.SampleDesc.Count = 1;
            td.Usage = D3D11_USAGE_DEFAULT;
            td.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
            com_ptr<ID3D11Texture2D> tex;
            check_hresult(m_device->CreateTexture2D(&td, nullptr, tex.put()));
            rtv = nullptr; srv = nullptr;
            check_hresult(m_device->CreateRenderTargetView(tex.get(), nullptr, rtv.put()));
            check_hresult(m_device->CreateShaderResourceView(tex.get(), nullptr, srv.put()));
        };
        colour(m_maxW, m_maxH, DXGI_FORMAT_R16G16B16A16_FLOAT, m_hdrRtv, m_hdrSrv);
        {
            D3D11_TEXTURE2D_DESC td{};
            td.Width = m_maxW; td.Height = m_maxH;
            td.MipLevels = td.ArraySize = 1;
            td.Format = DXGI_FORMAT_D32_FLOAT;
            td.SampleDesc.Count = 1;
            td.Usage = D3D11_USAGE_DEFAULT;
            td.BindFlags = D3D11_BIND_DEPTH_STENCIL;
            com_ptr<ID3D11Texture2D> tex;
            check_hresult(m_device->CreateTexture2D(&td, nullptr, tex.put()));
            m_depthDsv = nullptr;
            check_hresult(m_device->CreateDepthStencilView(tex.get(), nullptr, m_depthDsv.put()));
        }
        colour(m_width, m_height, DXGI_FORMAT_R8G8B8A8_UNORM, m_ldrRtv, m_ldrSrv);
        for (int level = 0; level < 2; ++level)
        {
            UINT div = level == 0 ? 2u : 4u;
            m_bloomW[level] = std::max<UINT>(8, m_width / div);
            m_bloomH[level] = std::max<UINT>(8, m_height / div);
            colour(m_bloomW[level], m_bloomH[level], DXGI_FORMAT_R16G16B16A16_FLOAT, m_bloomRtv[level * 2], m_bloomSrv[level * 2]);
            colour(m_bloomW[level], m_bloomH[level], DXGI_FORMAT_R16G16B16A16_FLOAT, m_bloomRtv[level * 2 + 1], m_bloomSrv[level * 2 + 1]);
        }
    }

    void Game::ChooseOutputSize(UINT windowW, UINT windowH, UINT& outW, UINT& outH)
    {
        // 1440p on a Series S, 4K on a Series X when the TV runs at it; on a PC the window size.
        m_displayW = windowW;
        m_displayH = windowH;
        try
        {
            auto hdmi = winrt::Windows::Graphics::Display::Core::HdmiDisplayInformation::GetForCurrentView();
            if (hdmi)
            {
                auto mode = hdmi.GetCurrentDisplayMode();
                if (mode && mode.ResolutionHeightInRawPixels() > 0)
                {
                    m_displayW = mode.ResolutionWidthInRawPixels();
                    m_displayH = mode.ResolutionHeightInRawPixels();
                }
            }
        }
        catch (...) {}
        UINT tierCap = m_tier == Tier::SeriesX ? 2160u : (m_tier == Tier::SeriesS ? 1440u : 1080u);
        UINT want = std::min(tierCap, std::max(m_displayH, windowH));
        want = std::min(want, std::max<UINT>(1080, std::max(m_displayH, windowH)));
        if (want <= windowH) { outW = windowW; outH = windowH; return; }
        outH = want;
        outW = want * 16 / 9;
    }

    void Game::OnResize()
    {
        if (m_device) CreateSizeDependentResources();
    }

    void Game::HandleDeviceLost()
    {
        if (m_xr.Active()) XiCrash::Event("PC headset: off (graphics device lost).");
        m_xr.Stop();
        ReleaseHeadsetTargets();
        ReleaseSizeDependentResources();
        m_swapChain = nullptr;
        m_shadowDsv = nullptr; m_shadowSrv = nullptr;
        m_chunks.clear();
        m_sky = GpuMesh{};
        m_robotMesh = GpuMesh{};
        m_robotTex = nullptr;
        for (auto& s : m_shapes) s = VehicleShape{};
        for (auto& t : m_tripo) t = ModelGpu{};
        m_tripoRider = ModelGpu{};
        m_brushText = nullptr; m_brushAccent = nullptr; m_brushRed = nullptr; m_brushGold = nullptr; m_brushPanel = nullptr;
        m_brushDim = nullptr; m_brushGreen = nullptr; m_brushBlack = nullptr; m_brushWhite = nullptr;
        m_d2d = nullptr; m_d2dDevice = nullptr;
        if (m_context) m_context->ClearState();

        CreateDevice();
        CreateShaders();
        CreateStates();
        CreateShadowMap();
        BuildVehicleShapes();
        LoadRobot();
        LoadTripoModels();
        BuildSky();
        TrackId id = m_loadedTrack;
        m_loadedTrack = TrackId::Count;
        LoadTrack(id == TrackId::Count ? TrackId::Harbour : id);
        CreateSizeDependentResources();
        XiCrash::Event("Graphics rebuilt after the device was lost.");
    }

    GpuMesh Game::MakeMesh(MeshBuilder const& m)
    {
        GpuMesh g;
        if (m.Empty() || m.verts.empty()) return g;
        D3D11_BUFFER_DESC vb{};
        vb.ByteWidth = static_cast<UINT>(m.verts.size() * sizeof(Vertex));
        vb.Usage = D3D11_USAGE_IMMUTABLE;
        vb.BindFlags = D3D11_BIND_VERTEX_BUFFER;
        D3D11_SUBRESOURCE_DATA vd{ m.verts.data(), 0, 0 };
        if (FAILED(m_device->CreateBuffer(&vb, &vd, g.vb.put()))) return GpuMesh{};
        D3D11_BUFFER_DESC ib{};
        ib.ByteWidth = static_cast<UINT>(m.indices.size() * sizeof(uint32_t));
        ib.Usage = D3D11_USAGE_IMMUTABLE;
        ib.BindFlags = D3D11_BIND_INDEX_BUFFER;
        D3D11_SUBRESOURCE_DATA id{ m.indices.data(), 0, 0 };
        if (FAILED(m_device->CreateBuffer(&ib, &id, g.ib.put()))) return GpuMesh{};
        g.count = static_cast<UINT>(m.indices.size());
        m.Bounds(g.bmin, g.bmax);
        return g;
    }

    com_ptr<ID3D11ShaderResourceView> Game::MakeTexture(const uint8_t* rgba, uint32_t w, uint32_t h)
    {
        D3D11_TEXTURE2D_DESC td{};
        td.Width = w;
        td.Height = h;
        td.MipLevels = (w > 1 || h > 1) ? 0 : 1;
        td.ArraySize = 1;
        td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        td.SampleDesc.Count = 1;
        td.Usage = D3D11_USAGE_DEFAULT;
        td.BindFlags = D3D11_BIND_SHADER_RESOURCE | (td.MipLevels == 0 ? D3D11_BIND_RENDER_TARGET : 0);
        td.MiscFlags = td.MipLevels == 0 ? D3D11_RESOURCE_MISC_GENERATE_MIPS : 0;
        com_ptr<ID3D11Texture2D> tex;
        if (FAILED(m_device->CreateTexture2D(&td, nullptr, tex.put()))) return nullptr;
        m_context->UpdateSubresource(tex.get(), 0, nullptr, rgba, w * 4, 0);
        com_ptr<ID3D11ShaderResourceView> srv;
        if (FAILED(m_device->CreateShaderResourceView(tex.get(), nullptr, srv.put()))) return nullptr;
        if (td.MipLevels == 0) m_context->GenerateMips(srv.get());
        return srv;
    }

    // ---- GPU timing and dynamic resolution

    void Game::BeginGpuTimer()
    {
        Timer& t = m_timers[m_timerIndex];
        if (!t.disjoint || t.pending) return;
        m_context->Begin(t.disjoint.get());
        m_context->End(t.begin.get());
    }

    void Game::EndGpuTimer()
    {
        Timer& t = m_timers[m_timerIndex];
        if (t.disjoint && !t.pending)
        {
            m_context->End(t.end.get());
            m_context->End(t.disjoint.get());
            t.pending = true;
        }
        m_timerIndex = (m_timerIndex + 1) % 4;
        for (auto& old : m_timers)
        {
            if (!old.pending) continue;
            D3D11_QUERY_DATA_TIMESTAMP_DISJOINT dj{};
            if (m_context->GetData(old.disjoint.get(), &dj, sizeof(dj), D3D11_ASYNC_GETDATA_DONOTFLUSH) != S_OK) continue;
            UINT64 a = 0, b = 0;
            if (m_context->GetData(old.begin.get(), &a, sizeof(a), D3D11_ASYNC_GETDATA_DONOTFLUSH) != S_OK) continue;
            if (m_context->GetData(old.end.get(), &b, sizeof(b), D3D11_ASYNC_GETDATA_DONOTFLUSH) != S_OK) continue;
            old.pending = false;
            if (!dj.Disjoint && dj.Frequency > 0 && b > a)
            {
                float ms = static_cast<float>(static_cast<double>(b - a) / static_cast<double>(dj.Frequency) * 1000.0);
                m_gpuMs = m_gpuMs * 0.85f + ms * 0.15f;
            }
        }
    }

    void Game::UpdateDynamicResolution()
    {
        if (m_xr.Running())
        {
            const float xrTarget = 10.0f;
            if (m_gpuMs > xrTarget + 0.6f) m_xrScale -= std::min(0.06f, 0.01f * (m_gpuMs - xrTarget));
            else if (m_gpuMs < xrTarget - 2.5f) m_xrScale += 0.01f;
            m_xrScale = std::clamp(m_xrScale, 0.6f, 1.0f);
            return;
        }
        const float target = 14.0f;
        if (m_gpuMs > target + 0.8f) { m_renderScale -= std::min(0.08f, 0.01f * (m_gpuMs - target)); m_scaleCalm = 0; }
        else if (m_gpuMs < target - 3.0f) { if (++m_scaleCalm > 45) { m_renderScale += 0.02f; m_scaleCalm = 30; } }
        else m_scaleCalm = 0;
        m_renderScale = std::clamp(m_renderScale, m_minScale, m_maxScale);
        m_renderW = std::min(m_maxW, std::max<UINT>(64, static_cast<UINT>(m_width * m_renderScale)));
        m_renderH = std::min(m_maxH, std::max<UINT>(64, static_cast<UINT>(m_height * m_renderScale)));
    }

    void Game::Present()
    {
        if (!m_swapChain) return;
        HRESULT hr = m_swapChain->Present(m_xr.Running() ? 0 : 1, 0);
        if (hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET)
        {
            XiCrash::DeviceLost("showing a frame", hr, m_device.get());
            HandleDeviceLost();
        }
        else check_hresult(hr);
    }

    void Game::Suspend()
    {
        if (m_screen == Screen::Racing || m_screen == Screen::Countdown) { m_screen = Screen::Paused; m_menu = 0; }
        SaveSettings();
        m_input.StopFeedback();
        m_audio.Suspend();
        if (!m_device) return;
        m_context->ClearState();
        m_device.as<IDXGIDevice3>()->Trim();
    }

    void Game::OnVisibilityChanged(bool visible)
    {
        if (!visible && (m_screen == Screen::Racing || m_screen == Screen::Countdown)) { m_screen = Screen::Paused; m_menu = 0; }
        if (!visible) m_input.StopFeedback();
    }

    void Game::Resume()
    {
        m_audio.Resume();
        QueryPerformanceCounter(&m_lastTick);
    }

    // ---- settings, records and ghosts (plain text in LocalState)

    namespace
    {
        std::map<std::string, std::string> ReadKeys(std::wstring const& path)
        {
            std::map<std::string, std::string> keys;
            std::vector<uint8_t> data;
            if (!ReadAnyFile(path, data)) return keys;
            std::string text(data.begin(), data.end());
            size_t pos = 0;
            while (pos < text.size())
            {
                size_t end = text.find('\n', pos);
                if (end == std::string::npos) end = text.size();
                std::string line = text.substr(pos, end - pos);
                pos = end + 1;
                if (!line.empty() && line.back() == '\r') line.pop_back();
                size_t eq = line.find('=');
                if (eq == std::string::npos || line[0] == '#') continue;
                keys[line.substr(0, eq)] = line.substr(eq + 1);
            }
            return keys;
        }

        void WriteKeys(std::wstring const& path, std::map<std::string, std::string> const& keys)
        {
            FILE* f = nullptr;
            if (_wfopen_s(&f, path.c_str(), L"wb") != 0 || !f) return;
            for (auto const& kv : keys) fprintf(f, "%s=%s\n", kv.first.c_str(), kv.second.c_str());
            fclose(f);
        }

        int GetInt(std::map<std::string, std::string> const& k, const char* key, int fallback)
        {
            auto it = k.find(key);
            if (it == k.end()) return fallback;
            return atoi(it->second.c_str());
        }

        float GetFloat(std::map<std::string, std::string> const& k, const char* key, float fallback)
        {
            auto it = k.find(key);
            if (it == k.end()) return fallback;
            return static_cast<float>(atof(it->second.c_str()));
        }
    }

    void Game::LoadSettings()
    {
        auto k = ReadKeys(LocalFolder() + L"\\redline-settings.txt");
        m_units = std::clamp(GetInt(k, "units", 0), 0, 1);
        m_assist = std::clamp(GetInt(k, "assist", 2), 0, 2);
        m_wheelRotation = std::clamp(GetInt(k, "wheel_rotation", 900), 180, 1080);
        m_screenSetup = std::clamp(GetInt(k, "screen", 0), 0, 2);
        m_volume = std::clamp(GetInt(k, "volume", 9), 0, 10);
        m_showMap = GetInt(k, "map", 1) != 0;
        m_cameraMode = std::clamp(GetInt(k, "camera", CamChase), 0, CamCount - 1);
        m_manual = GetInt(k, "manual", 0) != 0;
        m_vehicle = static_cast<VehicleType>(std::clamp(GetInt(k, "vehicle", 1), 0, 2));
        m_trackChoice = static_cast<TrackId>(std::clamp(GetInt(k, "track", 0), 0, 2));
        m_laps = std::clamp(GetInt(k, "laps", 3), 1, 10);
        m_opponents = std::clamp(GetInt(k, "opponents", 7), 0, 7);
        m_difficulty = std::clamp(GetInt(k, "difficulty", 1), 0, 2);
        m_input.ffbStrength = std::clamp(GetFloat(k, "ffb", 0.7f), 0.0f, 1.0f);
        m_input.ffbInvert = GetInt(k, "ffb_invert", 0) != 0;
        m_input.padSensitivity = std::clamp(GetFloat(k, "pad_sensitivity", 1.0f), 0.3f, 2.0f);
        PlainWheelSetup& p = m_input.plain;
        p.valid = GetInt(k, "plain_valid", 0) != 0;
        p.steerAxis = GetInt(k, "plain_steer", 0);
        p.throttleAxis = GetInt(k, "plain_throttle", 1);
        p.brakeAxis = GetInt(k, "plain_brake", 2);
        p.clutchAxis = GetInt(k, "plain_clutch", -1);
        p.steerMin = GetFloat(k, "plain_steer_min", 0.0f);
        p.steerMax = GetFloat(k, "plain_steer_max", 1.0f);
        p.throttleRest = GetFloat(k, "plain_throttle_rest", 0.0f);
        p.throttleFull = GetFloat(k, "plain_throttle_full", 1.0f);
        p.brakeRest = GetFloat(k, "plain_brake_rest", 0.0f);
        p.brakeFull = GetFloat(k, "plain_brake_full", 1.0f);
        p.clutchRest = GetFloat(k, "plain_clutch_rest", 0.0f);
        p.clutchFull = GetFloat(k, "plain_clutch_full", 1.0f);
        p.upButton = GetInt(k, "plain_up", -1);
        p.downButton = GetInt(k, "plain_down", -1);
        m_stereo = static_cast<StereoMode>(m_screenSetup);
    }

    void Game::SaveSettings()
    {
        std::map<std::string, std::string> k;
        auto i = [&](const char* key, int v) { k[key] = std::to_string(v); };
        auto f = [&](const char* key, float v) { char b[32]; snprintf(b, sizeof(b), "%.4f", v); k[key] = b; };
        i("units", m_units); i("assist", m_assist); i("wheel_rotation", m_wheelRotation); i("screen", m_screenSetup);
        i("volume", m_volume); i("map", m_showMap ? 1 : 0); i("camera", m_cameraMode); i("manual", m_manual ? 1 : 0);
        i("vehicle", static_cast<int>(m_vehicle)); i("track", static_cast<int>(m_trackChoice)); i("laps", m_laps);
        i("opponents", m_opponents); i("difficulty", m_difficulty);
        f("ffb", m_input.ffbStrength); i("ffb_invert", m_input.ffbInvert ? 1 : 0); f("pad_sensitivity", m_input.padSensitivity);
        PlainWheelSetup const& p = m_input.plain;
        i("plain_valid", p.valid ? 1 : 0); i("plain_steer", p.steerAxis); i("plain_throttle", p.throttleAxis); i("plain_brake", p.brakeAxis);
        i("plain_clutch", p.clutchAxis); f("plain_steer_min", p.steerMin); f("plain_steer_max", p.steerMax);
        f("plain_throttle_rest", p.throttleRest); f("plain_throttle_full", p.throttleFull); f("plain_brake_rest", p.brakeRest);
        f("plain_brake_full", p.brakeFull); f("plain_clutch_rest", p.clutchRest); f("plain_clutch_full", p.clutchFull);
        i("plain_up", p.upButton); i("plain_down", p.downButton);
        WriteKeys(LocalFolder() + L"\\redline-settings.txt", k);
    }

    void Game::LoadRecords()
    {
        m_records.clear();
        for (auto const& kv : ReadKeys(LocalFolder() + L"\\redline-records.txt"))
            m_records[winrt::to_hstring(kv.first).c_str()] = static_cast<float>(atof(kv.second.c_str()));
    }

    void Game::SaveRecords()
    {
        std::map<std::string, std::string> k;
        for (auto const& kv : m_records)
        {
            char b[32];
            snprintf(b, sizeof(b), "%.3f", kv.second);
            k[winrt::to_string(kv.first)] = b;
        }
        WriteKeys(LocalFolder() + L"\\redline-records.txt", k);
    }

    bool Game::LoadGhost()
    {
        m_ghostBest.clear();
        m_ghostBestTime = 0.0f;
        std::vector<uint8_t> data;
        if (!ReadAnyFile(LocalFolder() + L"\\Ghosts\\" + RecordKey() + L".ghost", data)) return false;
        if (data.size() < 12 || memcmp(data.data(), "RGHO", 4) != 0) return false;
        uint32_t count;
        memcpy(&count, data.data() + 4, 4);
        memcpy(&m_ghostBestTime, data.data() + 8, 4);
        if (data.size() < 12 + static_cast<size_t>(count) * sizeof(GhostFrame)) return false;
        m_ghostBest.resize(count);
        memcpy(m_ghostBest.data(), data.data() + 12, count * sizeof(GhostFrame));
        return true;
    }

    void Game::SaveGhost()
    {
        std::wstring dir = LocalFolder() + L"\\Ghosts";
        CreateDirectoryW(dir.c_str(), nullptr);
        FILE* f = nullptr;
        if (_wfopen_s(&f, (dir + L"\\" + RecordKey() + L".ghost").c_str(), L"wb") != 0 || !f) return;
        uint32_t count = static_cast<uint32_t>(m_ghostBest.size());
        fwrite("RGHO", 1, 4, f);
        fwrite(&count, 4, 1, f);
        fwrite(&m_ghostBestTime, 4, 1, f);
        if (count) fwrite(m_ghostBest.data(), sizeof(GhostFrame), count, f);
        fclose(f);
    }
}

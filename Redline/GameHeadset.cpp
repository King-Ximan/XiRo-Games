// XiRo: Redline - VR headset on a Windows PC (from Lantern 1.8).
//
// "Headset" (H, or Settings > VR headset) starts OpenXR (XrHeadset.h). You sit in the cockpit: the
// play space rides with the vehicle (turning with it, not rolling or pitching, which is easier on
// the stomach), and your head adds its real position and turn, so you can look into a corner or
// over your shoulder. Each eye gets the game's own HDR scene, bloom and tone mapping. The monitor
// shows your left eye with the normal HUD (for the stream), and the HUD also floats in front of you
// in the headset. Recenter (Home, or D-pad left) makes where you face now the cockpit's forward.
#include "pch.h"
#include "Game.h"
#include "GpuTypes.h"

using namespace DirectX;
using namespace winrt;

namespace
{
    constexpr float NearZ = 0.05f, FarZ = 5000.0f;   // as GameRender.cpp

    XMMATRIX ReverseZ()
    {
        return XMMATRIX(1, 0, 0, 0,
                        0, 1, 0, 0,
                        0, 0, -1, 0,
                        0, 0, 1, 1);
    }

    XMMATRIX PoseMatrix(XrPosef const& p)
    {
        XMVECTOR q = XMVectorSet(p.orientation.x, p.orientation.y, p.orientation.z, p.orientation.w);
        return XMMatrixRotationQuaternion(q) * XMMatrixTranslation(p.position.x, p.position.y, p.position.z);
    }
}

namespace Redline
{
    std::wstring Game::SetHeadset(bool on)
    {
        if (!on)
        {
            if (!m_xr.Active()) return L"The headset is already off.";
            m_xr.Stop();
            ReleaseHeadsetTargets();
            XiCrash::Event("PC headset: turned off.");
            return L"Headset off. Back to the screen.";
        }
        if (IsXboxConsole()) return L"The Xbox has no headset support in Developer Mode. Use 3D glasses or a 3D TV in Settings.";
        if (m_xr.Active()) return L"The headset is already on. Press Home or D-pad left to face forward.";
        if (!m_xr.Start(m_device.get(), HudPixelsW, HudPixelsH)) return L"I couldn't start the headset: " + m_xr.Status() + L".";
        try
        {
            CreateHeadsetTargets();
        }
        catch (winrt::hresult_error const& e)
        {
            XiCrash::ReportError("headset pictures", e.code().value, e.message().c_str());
            m_xr.Stop();
            ReleaseHeadsetTargets();
            return L"I couldn't start the headset: the graphics card couldn't make its pictures.";
        }
        m_xrScale = 1.0f;
        return L"Put on your headset and sit as you drive. Press Home or D-pad left to face forward.";
    }

    std::wstring Game::RecenterHeadset()
    {
        if (!m_xr.Active()) return IsXboxConsole() ? L"Recenter is for a VR headset on a PC." : L"The headset is off. Press H to turn it on.";
        m_xr.Recenter();
        return L"Recentered. Forward is where you face now.";
    }

    void Game::ReleaseHeadsetTargets()
    {
        if (m_d2d && m_hudBitmap) m_d2d->SetTarget(m_d2dTarget.get());
        m_hudBitmap = nullptr;
        m_hudSrv = nullptr;
        m_xrHdrRtv = nullptr; m_xrHdrSrv = nullptr;
        m_xrLdrRtv = nullptr; m_xrLdrSrv = nullptr;
        m_xrDsv = nullptr;
        m_xrW = m_xrH = 0;
    }

    void Game::CreateHeadsetTargets()
    {
        ReleaseHeadsetTargets();
        m_xrW = std::max<UINT>(64, m_xr.EyeWidth());
        m_xrH = std::max<UINT>(64, m_xr.EyeHeight());

        auto colour = [&](UINT w, UINT h, DXGI_FORMAT fmt, com_ptr<ID3D11RenderTargetView>& rtv, com_ptr<ID3D11ShaderResourceView>& srv, com_ptr<ID3D11Texture2D>* keep)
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
            if (keep) *keep = tex;
        };

        colour(m_xrW, m_xrH, DXGI_FORMAT_R16G16B16A16_FLOAT, m_xrHdrRtv, m_xrHdrSrv, nullptr);
        {
            D3D11_TEXTURE2D_DESC td{};
            td.Width = m_xrW; td.Height = m_xrH;
            td.MipLevels = td.ArraySize = 1;
            td.Format = DXGI_FORMAT_D32_FLOAT;
            td.SampleDesc.Count = 1;
            td.Usage = D3D11_USAGE_DEFAULT;
            td.BindFlags = D3D11_BIND_DEPTH_STENCIL;
            com_ptr<ID3D11Texture2D> tex;
            check_hresult(m_device->CreateTexture2D(&td, nullptr, tex.put()));
            check_hresult(m_device->CreateDepthStencilView(tex.get(), nullptr, m_xrDsv.put()));
        }
        colour(m_xrW, m_xrH, DXGI_FORMAT_R16G16B16A16_FLOAT, m_xrLdrRtv, m_xrLdrSrv, nullptr);

        com_ptr<ID3D11RenderTargetView> hudRtv;
        com_ptr<ID3D11Texture2D> hudTex;
        colour(HudPixelsW, HudPixelsH, DXGI_FORMAT_B8G8R8A8_UNORM, hudRtv, m_hudSrv, &hudTex);
        com_ptr<IDXGISurface> surface = hudTex.as<IDXGISurface>();
        D2D1_BITMAP_PROPERTIES1 props = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_TARGET,
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96.0f, 96.0f);
        check_hresult(m_d2d->CreateBitmapFromDxgiSurface(surface.get(), &props, m_hudBitmap.put()));
    }

    void Game::RenderHeadset()
    {
        // The play space sits at the cockpit camera, facing the way the vehicle points (OpenXR looks
        // down -Z; the vehicle's forward is (sin h, 0, cos h)).
        float heading = m_cars.empty() ? 0.0f : m_cars[0].heading;
        if (m_screen != Screen::Racing && m_screen != Screen::Countdown && m_screen != Screen::Paused)
        {
            XMFLOAT3 d(m_camTarget.x - m_camPos.x, 0.0f, m_camTarget.z - m_camPos.z);
            heading = std::atan2(d.x, d.z);
        }
        XMMATRIX base = XMMatrixRotationY(heading + XM_PI) * XMMatrixTranslation(m_camPos.x, m_camPos.y, m_camPos.z);

        float black[4] = { 0, 0, 0, 1 };
        m_context->ClearRenderTargetView(m_backRtv.get(), black);

        UINT rw = std::clamp<UINT>(static_cast<UINT>(m_xrW * m_xrScale), 64, m_xrW);
        UINT rh = std::clamp<UINT>(static_cast<UINT>(m_xrH * m_xrScale), 64, m_xrH);
        float uvx = static_cast<float>(rw) / static_cast<float>(m_xrW);
        float uvy = static_cast<float>(rh) / static_cast<float>(m_xrH);
        bool racing = m_screen == Screen::Racing || m_screen == Screen::Countdown;
        float dim = (m_screen == Screen::Paused || m_screen == Screen::Results || m_screen == Screen::Standings) ? 1.0f : (racing ? 0.0f : 0.55f);
        ID3D11ShaderResourceView* nullSrv[4] = { nullptr, nullptr, nullptr, nullptr };

        for (int i = 0; i < m_xr.EyeCount(); ++i)
        {
            XrHeadset::Eye e;
            if (!m_xr.AcquireEye(i, e)) continue;

            XMMATRIX eyeWorld = PoseMatrix(e.pose) * base;
            XMMATRIX view = XMMatrixInverse(nullptr, eyeWorld);
            XMMATRIX proj = XMMatrixPerspectiveOffCenterRH(NearZ * std::tan(e.fov.angleLeft), NearZ * std::tan(e.fov.angleRight),
                                                           NearZ * std::tan(e.fov.angleDown), NearZ * std::tan(e.fov.angleUp), NearZ, FarZ) * ReverseZ();
            XMFLOAT3 eyePos;
            XMStoreFloat3(&eyePos, eyeWorld.r[3]);

            m_context->PSSetShaderResources(0, 4, nullSrv);
            ID3D11RenderTargetView* hdr = m_xrHdrRtv.get();
            m_context->OMSetRenderTargets(1, &hdr, m_xrDsv.get());
            float clear[4] = { 0.02f, 0.025f, 0.05f, 1.0f };
            m_context->ClearRenderTargetView(hdr, clear);
            m_context->ClearDepthStencilView(m_xrDsv.get(), D3D11_CLEAR_DEPTH, 0.0f, 0);
            ID3D11Buffer* cbs[2] = { m_frameCB.get(), m_objectCB.get() };
            m_context->VSSetConstantBuffers(0, 2, cbs);
            m_context->PSSetConstantBuffers(0, 2, cbs);
            if (i == 0) XMStoreFloat4x4(&m_centreViewProj, view * proj);
            DrawEyeWith({ 0, 0, static_cast<float>(rw), static_cast<float>(rh), 0, 1 }, view, proj, eyePos);

            BeginPost();
            RenderBloom(m_xrHdrSrv.get(), static_cast<float>(m_xrW), static_cast<float>(m_xrH), uvx, uvy);
            PostConstants c{};
            c.a = XMFLOAT4(uvx, uvy, 0.0f, m_time);
            c.b = XMFLOAT4(m_track.env.exposure, 0.8f, std::clamp(m_fade, 0.0f, 1.0f), dim);
            c.c = XMFLOAT4(0.0f, 0.0f, 1.04f, m_impactFlash * 0.25f);
            m_context->PSSetShaderResources(0, 4, nullSrv);
            ID3D11RenderTargetView* ldr = m_xrLdrRtv.get();
            m_context->OMSetRenderTargets(1, &ldr, nullptr);
            D3D11_VIEWPORT full{ 0, 0, static_cast<float>(m_xrW), static_cast<float>(m_xrH), 0, 1 };
            m_context->RSSetViewports(1, &full);
            m_context->UpdateSubresource(m_postCB.get(), 0, nullptr, &c, 0, 0);
            m_context->PSSetShader(m_compositePS.get(), nullptr, 0);
            ID3D11ShaderResourceView* srvs[3] = { m_xrHdrSrv.get(), m_bloomSrv[0].get(), m_bloomSrv[2].get() };
            m_context->PSSetShaderResources(0, 3, srvs);
            m_context->Draw(3, 0);
            m_context->PSSetShaderResources(0, 4, nullSrv);

            // The left eye onto the monitor, with edge smoothing, filling its width.
            if (i == 0)
            {
                ID3D11RenderTargetView* back = m_backRtv.get();
                m_context->OMSetRenderTargets(1, &back, nullptr);
                float vw = static_cast<float>(m_width);
                float vh = vw * static_cast<float>(m_xrH) / static_cast<float>(m_xrW);
                D3D11_VIEWPORT mirror{ 0.0f, (static_cast<float>(m_height) - vh) * 0.5f, vw, vh, 0, 1 };
                m_context->RSSetViewports(1, &mirror);
                PostConstants f{};
                f.a = XMFLOAT4(1.0f / m_xrW, 1.0f / m_xrH, 0, 0);
                f.b = XMFLOAT4(1.0f, 0.2f, 0, 0);
                m_context->UpdateSubresource(m_postCB.get(), 0, nullptr, &f, 0, 0);
                m_context->PSSetShader(m_fxaaPS.get(), nullptr, 0);
                ID3D11ShaderResourceView* eyeSrv = m_xrLdrSrv.get();
                m_context->PSSetShaderResources(0, 1, &eyeSrv);
                m_context->Draw(3, 0);
                m_context->PSSetShaderResources(0, 4, nullSrv);
            }

            PostConstants k{};
            k.a = XMFLOAT4(m_xr.SrgbTargets() ? 1.0f : 0.0f, 0.0f, 0.0f, 0.0f);
            PostPass(e.rtv, static_cast<UINT>(e.viewport.Width), static_cast<UINT>(e.viewport.Height), m_xrLdrSrv.get(), k, m_xrCopyPS.get());
            m_context->PSSetShaderResources(0, 4, nullSrv);
            m_xr.ReleaseEye(i);
        }
        m_context->OMSetDepthStencilState(nullptr, 0);
    }

    void Game::DrawHeadsetHud()
    {
        if (!m_hudBitmap || !m_hudSrv || !m_d2d || !m_d2dTarget) return;
        XrHeadset::Eye hud;
        if (!m_xr.AcquireHud(hud)) return;

        float k = m_hudScale;
        float w = static_cast<float>(m_width) / k, h = static_cast<float>(m_height) / k;
        m_hudForHeadset = true;
        m_d2d->SetTarget(m_hudBitmap.get());
        m_d2d->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
        m_d2d->BeginDraw();
        m_d2d->Clear(D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f));
        m_d2d->SetTransform(D2D1::Matrix3x2F::Scale(D2D1::SizeF(static_cast<float>(HudPixelsW) / w, static_cast<float>(HudPixelsH) / h)));
        DrawHudPanel(w, h);
        m_d2d->SetTransform(D2D1::Matrix3x2F::Identity());
        HRESULT hr = m_d2d->EndDraw();
        m_d2d->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_DEFAULT);
        m_d2d->SetTarget(m_d2dTarget.get());
        m_hudForHeadset = false;
        if (FAILED(hr)) { m_xr.ReleaseHud(false); return; }

        BeginPost();
        PostConstants pc{};
        pc.a = XMFLOAT4(m_xr.SrgbTargets() ? 1.0f : 0.0f, 1.0f, 0.0f, 0.0f);
        PostPass(hud.rtv, static_cast<UINT>(hud.viewport.Width), static_cast<UINT>(hud.viewport.Height), m_hudSrv.get(), pc, m_xrCopyPS.get());
        ID3D11ShaderResourceView* nullSrv[1] = { nullptr };
        m_context->PSSetShaderResources(0, 1, nullSrv);
        m_context->OMSetDepthStencilState(nullptr, 0);
        m_xr.ReleaseHud(true);
    }
}

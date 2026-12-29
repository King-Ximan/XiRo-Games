// XiRo: Sentinel - VR headset on a Windows PC (1.8).
//
// "Headset on" (voice, H, or Settings > VR headset) starts OpenXR (XrHeadset.h). Each eye is drawn
// with the game's own HDR scene, bloom and tone mapping, from the game's camera turned by where
// XiRo faces, plus your head's real position and turn. While playing, your head aims: where you
// look is where XiRo strikes, scans and fires the Shadowline; the sticks or mouse still turn XiRo.
// The monitor shows your left eye with the normal HUD (for the stream), and the HUD also floats in
// front of you in the headset, so menus and settings work without taking it off.
// Recenter (voice, Home, Left arrow or D-pad left) makes where you face now the game's forward.
#include "pch.h"
#include "Game.h"
#include "GpuTypes.h"

using namespace DirectX;
using namespace winrt;

namespace
{
    constexpr float NearZ = 0.08f, FarZ = 1600.0f;   // as GameRender.cpp

    XMMATRIX PoseMatrix(XrPosef const& p)
    {
        XMVECTOR q = XMVectorSet(p.orientation.x, p.orientation.y, p.orientation.z, p.orientation.w);
        return XMMatrixRotationQuaternion(q) * XMMatrixTranslation(p.position.x, p.position.y, p.position.z);
    }
}

namespace Sentinel
{
    std::wstring Game::SetHeadset(bool on)
    {
        if (!on)
        {
            if (!m_xr.Active()) return L"The headset is already off.";
            m_xr.Stop();
            m_xrBaseOk = false;
            ReleaseHeadsetTargets();
            m_xrLook = false;
            XiCrash::Event("PC headset: turned off.");
            return L"Headset off. Back to the screen.";
        }
        if (IsXboxConsole()) return L"The Xbox has no headset support in Developer Mode. Use 3D glasses or a 3D TV in Settings.";
        if (m_xr.Active()) return L"The headset is already on. Say recenter to face forward.";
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
        m_thirdPerson = false;   // first person in the headset (View still switches)
        return L"Put on your headset. Say recenter, or press D-pad left, to face forward.";
    }

    std::wstring Game::RecenterHeadset()
    {
        if (!m_xr.Active()) return IsXboxConsole() ? L"Recenter is for a VR headset on a PC." : L"The headset is off. Say headset on first.";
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

        // An eye's HDR scene and its depth, then the tone-mapped eye (display colour, kept at 16 bits
        // so turning it back to linear for an sRGB headset doesn't band).
        colour(m_xrW, m_xrH, DXGI_FORMAT_R16G16B16A16_FLOAT, m_xrHdrRtv, m_xrHdrSrv, nullptr);
        {
            D3D11_TEXTURE2D_DESC td{};
            td.Width = m_xrW; td.Height = m_xrH;
            td.MipLevels = td.ArraySize = 1;
            td.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
            td.SampleDesc.Count = 1;
            td.Usage = D3D11_USAGE_DEFAULT;
            td.BindFlags = D3D11_BIND_DEPTH_STENCIL;
            com_ptr<ID3D11Texture2D> tex;
            check_hresult(m_device->CreateTexture2D(&td, nullptr, tex.put()));
            check_hresult(m_device->CreateDepthStencilView(tex.get(), nullptr, m_xrDsv.put()));
        }
        colour(m_xrW, m_xrH, DXGI_FORMAT_R16G16B16A16_FLOAT, m_xrLdrRtv, m_xrLdrSrv, nullptr);

        // The HUD panel: Direct2D draws the same HUD as the screen into it, on a see-through background.
        com_ptr<ID3D11RenderTargetView> hudRtv;
        com_ptr<ID3D11Texture2D> hudTex;
        colour(HudPixelsW, HudPixelsH, DXGI_FORMAT_B8G8R8A8_UNORM, hudRtv, m_hudSrv, &hudTex);
        com_ptr<IDXGISurface> surface = hudTex.as<IDXGISurface>();
        D2D1_BITMAP_PROPERTIES1 props = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_TARGET,
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96.0f, 96.0f);
        check_hresult(m_d2d->CreateBitmapFromDxgiSurface(surface.get(), &props, m_hudBitmap.put()));
    }

    void Game::UpdateHeadLook()
    {
        XrPosef head{};
        m_xrLook = m_xr.Running() && m_xr.HeadPose(head);
        if (!m_xrLook) return;
        // The head's forward (-Z) in the recentered play space, as the game's turn and tilt.
        XrQuaternionf q = head.orientation;
        float fx = -2.0f * (q.x * q.z + q.w * q.y);
        float fy = -2.0f * (q.y * q.z - q.w * q.x);
        float fz = -(1.0f - 2.0f * (q.x * q.x + q.y * q.y));
        m_headYaw = std::atan2(fx, -fz);
        m_headPitch = std::asin(std::clamp(fy, -1.0f, 1.0f));
    }

    void Game::RenderHeadset()
    {
        // The play space sits on the game's camera, turned to where XiRo faces (the sticks still turn
        // you); your head adds its real position and turn on top.
        XMMATRIX base = XMMatrixRotationY(-m_viewYaw) * XMMatrixTranslation(m_camPos.x, m_camPos.y, m_camPos.z);
        XMStoreFloat4x4(&m_xrBase, base);
        m_xrBaseOk = true;

        XrPosef head{};
        head.orientation.w = 1.0f;
        m_xr.HeadPose(head);

        // The planar reflection, once for both eyes: from the centre of the head, wide enough for both.
        {
            XrFovf wide{ -0.9f, 0.9f, 0.9f, -0.9f };
            bool first = true;
            for (int i = 0; i < m_xr.EyeCount(); ++i)
            {
                XrFovf f{};
                if (!m_xr.ViewFov(i, f)) continue;
                if (first) { wide = f; first = false; continue; }
                wide.angleLeft = std::min(wide.angleLeft, f.angleLeft);
                wide.angleRight = std::max(wide.angleRight, f.angleRight);
                wide.angleUp = std::max(wide.angleUp, f.angleUp);
                wide.angleDown = std::min(wide.angleDown, f.angleDown);
            }
            const float margin = 0.08f, limit = 1.45f;
            float l = std::max(wide.angleLeft - margin, -limit), r = std::min(wide.angleRight + margin, limit);
            float d = std::max(wide.angleDown - margin, -limit), u = std::min(wide.angleUp + margin, limit);
            XMMATRIX headWorld = PoseMatrix(head) * base;
            XMMATRIX view = XMMatrixInverse(nullptr, headWorld);
            XMMATRIX proj = XMMatrixPerspectiveOffCenterRH(NearZ * std::tan(l), NearZ * std::tan(r), NearZ * std::tan(d), NearZ * std::tan(u), NearZ, FarZ);
            XMFLOAT3 headPos;
            XMStoreFloat3(&headPos, headWorld.r[3]);
            RenderReflectionWith(view, proj, headPos);
        }

        // The monitor starts black, in case the left eye isn't drawn this frame.
        float black[4] = { 0, 0, 0, 1 };
        m_context->ClearRenderTargetView(m_backRtv.get(), black);

        UINT rw = std::clamp<UINT>(static_cast<UINT>(m_xrW * m_xrScale), 64, m_xrW);
        UINT rh = std::clamp<UINT>(static_cast<UINT>(m_xrH * m_xrScale), 64, m_xrH);
        float uvx = static_cast<float>(rw) / static_cast<float>(m_xrW);
        float uvy = static_cast<float>(rh) / static_cast<float>(m_xrH);
        bool dim = m_state == State::Title || m_state == State::Paused || m_state == State::Briefing || m_state == State::Result || m_state == State::Credits || m_state == State::Settings;
        ID3D11ShaderResourceView* nullSrv[4] = { nullptr, nullptr, nullptr, nullptr };

        for (int i = 0; i < m_xr.EyeCount(); ++i)
        {
            XrHeadset::Eye e;
            if (!m_xr.AcquireEye(i, e)) continue;

            XMMATRIX eyeWorld = PoseMatrix(e.pose) * base;
            XMMATRIX view = XMMatrixInverse(nullptr, eyeWorld);
            XMMATRIX proj = XMMatrixPerspectiveOffCenterRH(NearZ * std::tan(e.fov.angleLeft), NearZ * std::tan(e.fov.angleRight),
                                                           NearZ * std::tan(e.fov.angleDown), NearZ * std::tan(e.fov.angleUp), NearZ, FarZ);
            XMFLOAT3 eyePos;
            XMStoreFloat3(&eyePos, eyeWorld.r[3]);

            // The scene in HDR, at the eye's (dynamic) resolution.
            m_context->PSSetShaderResources(0, 4, nullSrv);
            ID3D11RenderTargetView* hdr = m_xrHdrRtv.get();
            m_context->OMSetRenderTargets(1, &hdr, m_xrDsv.get());
            float clear[4] = { 0.02f, 0.025f, 0.05f, 1.0f };
            m_context->ClearRenderTargetView(hdr, clear);
            m_context->ClearDepthStencilView(m_xrDsv.get(), D3D11_CLEAR_DEPTH | D3D11_CLEAR_STENCIL, 1.0f, 0);
            ID3D11Buffer* cbs[2] = { m_frameCB.get(), m_objectCB.get() };
            m_context->VSSetConstantBuffers(0, 2, cbs);
            m_context->PSSetConstantBuffers(0, 2, cbs);
            m_context->RSSetState(m_rasterNoCull.get());
            DrawEyeWith({ 0, 0, static_cast<float>(rw), static_cast<float>(rh), 0, 1 }, view, proj, eyePos);

            // Bloom, then tone mapping and grade (no light shafts, lens fringes or grain in the headset).
            BeginPost();
            RenderBloom(m_xrHdrSrv.get(), static_cast<float>(m_xrW), static_cast<float>(m_xrH), uvx, uvy);
            PostConstants c{};
            c.a = XMFLOAT4(uvx, uvy, 0.0f, m_time);
            float scan = m_state == State::Playing ? m_scan : 0.0f;
            c.b = XMFLOAT4(m_foresightLook, m_state == State::Playing ? m_veil : 0.0f, m_overclockLook, scan);
            c.c = XMFLOAT4(1.15f + 0.3f * m_skyClear, 0.9f, std::clamp(m_fade, 0.0f, 1.0f), m_damageFlash);
            c.d = XMFLOAT4(m_lightning, 0.0f, 0.0f, dim ? 1.0f : 0.0f);
            c.e = XMFLOAT4(0.5f, 0.0f, 0.0f, 0.0f);
            c.f = XMFLOAT4(0.0f, 0.0f, 0.0f, 0.0f);
            m_context->PSSetShaderResources(0, 4, nullSrv);
            ID3D11RenderTargetView* ldr = m_xrLdrRtv.get();
            m_context->OMSetRenderTargets(1, &ldr, nullptr);
            D3D11_VIEWPORT full{ 0, 0, static_cast<float>(m_xrW), static_cast<float>(m_xrH), 0, 1 };
            m_context->RSSetViewports(1, &full);
            m_context->UpdateSubresource(m_postCB.get(), 0, nullptr, &c, 0, 0);
            m_context->PSSetShader(m_compositePS.get(), nullptr, 0);
            ID3D11ShaderResourceView* srvs[4] = { m_xrHdrSrv.get(), m_bloomSrv[0].get(), m_bloomSrv[2].get(), m_whiteTex.get() };
            m_context->PSSetShaderResources(0, 4, srvs);
            m_context->Draw(3, 0);
            m_context->PSSetShaderResources(0, 4, nullSrv);

            // The left eye onto the monitor, with edge smoothing, filling its width (top and bottom cut).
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

            // Into the headset's picture (back to linear colour when the headset takes sRGB).
            PostConstants k{};
            k.a = XMFLOAT4(m_xr.SrgbTargets() ? 1.0f : 0.0f, 0.0f, 0.0f, 0.0f);
            PostPass(e.rtv, static_cast<UINT>(e.viewport.Width), static_cast<UINT>(e.viewport.Height), m_xrLdrSrv.get(), k, m_xrCopyPS.get());
            m_context->PSSetShaderResources(0, 4, nullSrv);
            m_xr.ReleaseEye(i);
        }
        m_context->OMSetDepthStencilState(nullptr, 0);

        // The game world onto the HUD panel, seen from the head: an off-centre camera whose picture
        // is exactly the panel, so the HUD's markers (aim, Shadowline anchors) sit over what they mark.
        {
            float W = XrHeadset::HudWidth, H = m_xr.HudHeight();
            float dist = head.position.z - XrHeadset::HudZ;
            if (dist < 0.2f) dist = 0.2f;
            float l = XrHeadset::HudX - W * 0.5f - head.position.x, r = XrHeadset::HudX + W * 0.5f - head.position.x;
            float b = XrHeadset::HudY - H * 0.5f - head.position.y, t = XrHeadset::HudY + H * 0.5f - head.position.y;
            XMMATRIX from = XMMatrixTranslation(head.position.x, head.position.y, head.position.z) * base;
            XMMATRIX view = XMMatrixInverse(nullptr, from);
            XMStoreFloat4x4(&m_xrHudViewProj, view * XMMatrixPerspectiveOffCenterRH(l, r, b, t, dist, dist + FarZ));
        }
    }

    void Game::DrawHeadsetHud()
    {
        if (!m_hudBitmap || !m_hudSrv || !m_d2d || !m_d2dTarget) return;
        XrHeadset::Eye hud;
        if (!m_xr.AcquireHud(hud)) return;

        // The same HUD as the screen (laid out for 1080 lines), on a see-through panel.
        float k = m_hudScale;
        float w = static_cast<float>(m_width) / k, h = static_cast<float>(m_height) / k;
        XMFLOAT4X4 saved = m_centreViewProj;
        m_centreViewProj = m_xrHudViewProj;   // ProjectToScreen now places markers on the panel
        m_hudForHeadset = true;
        m_d2d->SetTarget(m_hudBitmap.get());
        m_d2d->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);   // ClearType needs a solid background
        m_d2d->BeginDraw();
        m_d2d->Clear(D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f));
        m_d2d->SetTransform(D2D1::Matrix3x2F::Scale(D2D1::SizeF(static_cast<float>(HudPixelsW) / w, static_cast<float>(HudPixelsH) / h)));
        DrawHudPanel(w, h, 0.0f);
        m_d2d->SetTransform(D2D1::Matrix3x2F::Identity());
        HRESULT hr = m_d2d->EndDraw();
        m_d2d->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_DEFAULT);
        m_d2d->SetTarget(m_d2dTarget.get());
        m_hudForHeadset = false;
        m_centreViewProj = saved;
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

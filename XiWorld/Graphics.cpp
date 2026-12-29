// XiWorld - modern rendering: an HDR scene with 4x MSAA, a low sun with a shadow map,
// a sky dome, bloom on everything that glows, and a filmic tone curve with a light grade.
// The lighting itself (physically based, in linear colour) is in PixelShader.hlsl.
// Tuned for Xbox Series S: one 2048 shadow map, bloom at half and quarter size.
#include "pch.h"
#include "Renderer.h"
#include "PostVS.h"
#include "BloomPS.h"
#include "CompositePS.h"

using namespace DirectX;
using namespace winrt;

namespace
{
    struct PostConstants
    {
        XMFLOAT4 texel;   // xy 1 / source size, z mode (bloom) or stereo layout (composite), w threshold
        XMFLOAT4 extra;   // x bloom strength, y exposure, z vignette, w time
    };

    constexpr UINT ShadowSize = 2048;
    constexpr float ShadowExtent = 46.0f;       // metres covered by the shadow map
    constexpr DXGI_FORMAT HdrFormat = DXGI_FORMAT_R16G16B16A16_FLOAT;
}

namespace XiWorld
{
    XMFLOAT3 Renderer::SunDirection()
    {
        // Toward a low golden sun, front right of where XiRo starts: long shadows across the street.
        XMFLOAT3 d;
        XMStoreFloat3(&d, XMVector3Normalize(XMVectorSet(0.62f, 0.40f, -0.66f, 0.0f)));
        return d;
    }

    // ------------------------------------------------------------------ device resources
    void Renderer::CreateGraphicsResources()
    {
        m_shadowDsv = nullptr;
        m_shadowSrv = nullptr;
        D3D11_TEXTURE2D_DESC td{};
        td.Width = td.Height = ShadowSize;
        td.MipLevels = td.ArraySize = 1;
        td.Format = DXGI_FORMAT_R32_TYPELESS;
        td.SampleDesc.Count = 1;
        td.Usage = D3D11_USAGE_DEFAULT;
        td.BindFlags = D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE;
        com_ptr<ID3D11Texture2D> shadow;
        if (SUCCEEDED(m_device->CreateTexture2D(&td, nullptr, shadow.put())))
        {
            D3D11_DEPTH_STENCIL_VIEW_DESC dv{};
            dv.Format = DXGI_FORMAT_D32_FLOAT;
            dv.ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D;
            D3D11_SHADER_RESOURCE_VIEW_DESC sv{};
            sv.Format = DXGI_FORMAT_R32_FLOAT;
            sv.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
            sv.Texture2D.MipLevels = 1;
            if (FAILED(m_device->CreateDepthStencilView(shadow.get(), &dv, m_shadowDsv.put())) ||
                FAILED(m_device->CreateShaderResourceView(shadow.get(), &sv, m_shadowSrv.put())))
            {
                m_shadowDsv = nullptr;
                m_shadowSrv = nullptr;
            }
        }

        D3D11_SAMPLER_DESC cmp{};
        cmp.Filter = D3D11_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT;
        cmp.AddressU = cmp.AddressV = cmp.AddressW = D3D11_TEXTURE_ADDRESS_BORDER;
        cmp.BorderColor[0] = cmp.BorderColor[1] = cmp.BorderColor[2] = cmp.BorderColor[3] = 1.0f;
        cmp.ComparisonFunc = D3D11_COMPARISON_LESS_EQUAL;
        cmp.MaxLOD = D3D11_FLOAT32_MAX;
        m_shadowSampler = nullptr;
        check_hresult(m_device->CreateSamplerState(&cmp, m_shadowSampler.put()));

        D3D11_SAMPLER_DESC lc{};
        lc.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
        lc.AddressU = lc.AddressV = lc.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
        lc.ComparisonFunc = D3D11_COMPARISON_NEVER;
        lc.MaxLOD = D3D11_FLOAT32_MAX;
        m_linearClamp = nullptr;
        check_hresult(m_device->CreateSamplerState(&lc, m_linearClamp.put()));

        D3D11_RASTERIZER_DESC rs{};
        rs.FillMode = D3D11_FILL_SOLID;
        rs.CullMode = D3D11_CULL_NONE;
        rs.DepthClipEnable = TRUE;
        rs.SlopeScaledDepthBias = 1.5f;
        m_shadowRaster = nullptr;
        check_hresult(m_device->CreateRasterizerState(&rs, m_shadowRaster.put()));

        m_postVS = nullptr;
        m_bloomPS = nullptr;
        m_compositePS = nullptr;
        check_hresult(m_device->CreateVertexShader(g_PostVS, sizeof(g_PostVS), nullptr, m_postVS.put()));
        check_hresult(m_device->CreatePixelShader(g_BloomPS, sizeof(g_BloomPS), nullptr, m_bloomPS.put()));
        check_hresult(m_device->CreatePixelShader(g_CompositePS, sizeof(g_CompositePS), nullptr, m_compositePS.put()));
        D3D11_BUFFER_DESC cb{};
        cb.ByteWidth = sizeof(PostConstants);
        cb.Usage = D3D11_USAGE_DEFAULT;
        cb.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        m_postCB = nullptr;
        check_hresult(m_device->CreateBuffer(&cb, nullptr, m_postCB.put()));
    }

    // ------------------------------------------------------------------ size-dependent targets
    void Renderer::CreateHdrTargets()
    {
        ReleaseHdrTargets();
        // 4x MSAA when the console supports it for both the colour and depth formats.
        m_msaa = 1;
        UINT q1 = 0, q2 = 0;
        if (SUCCEEDED(m_device->CheckMultisampleQualityLevels(HdrFormat, 4, &q1)) && q1 > 0 &&
            SUCCEEDED(m_device->CheckMultisampleQualityLevels(DXGI_FORMAT_D24_UNORM_S8_UINT, 4, &q2)) && q2 > 0)
            m_msaa = 4;

        auto target = [&](UINT w, UINT h, UINT samples, com_ptr<ID3D11Texture2D>& tex, com_ptr<ID3D11RenderTargetView>* rtv,
                          com_ptr<ID3D11ShaderResourceView>* srv) -> bool
        {
            D3D11_TEXTURE2D_DESC td{};
            td.Width = std::max<UINT>(1, w);
            td.Height = std::max<UINT>(1, h);
            td.MipLevels = td.ArraySize = 1;
            td.Format = HdrFormat;
            td.SampleDesc.Count = samples;
            td.Usage = D3D11_USAGE_DEFAULT;
            td.BindFlags = (rtv ? D3D11_BIND_RENDER_TARGET : 0) | (srv ? D3D11_BIND_SHADER_RESOURCE : 0);
            if (FAILED(m_device->CreateTexture2D(&td, nullptr, tex.put()))) return false;
            if (rtv && FAILED(m_device->CreateRenderTargetView(tex.get(), nullptr, rtv->put()))) return false;
            if (srv && FAILED(m_device->CreateShaderResourceView(tex.get(), nullptr, srv->put()))) return false;
            return true;
        };

        bool ok = target(m_width, m_height, m_msaa, m_hdrTex, &m_hdrRtv, m_msaa == 1 ? &m_hdrSrv : nullptr);
        if (ok && m_msaa > 1) ok = target(m_width, m_height, 1, m_hdrResolved, nullptr, &m_hdrSrv);
        UINT hw = m_width / 2, hh = m_height / 2, qw = m_width / 4, qh = m_height / 4;
        if (ok) ok = target(hw, hh, 1, m_bloomHalf, &m_bloomHalfRtv, &m_bloomHalfSrv);
        if (ok) ok = target(qw, qh, 1, m_bloomA, &m_bloomARtv, &m_bloomASrv);
        if (ok) ok = target(qw, qh, 1, m_bloomB, &m_bloomBRtv, &m_bloomBSrv);
        if (!ok)
        {
            // Fall back to drawing straight to the screen, as before.
            ReleaseHdrTargets();
            m_msaa = 1;
        }
    }

    void Renderer::ReleaseHdrTargets()
    {
        m_hdrTex = nullptr; m_hdrRtv = nullptr; m_hdrSrv = nullptr; m_hdrResolved = nullptr;
        m_bloomHalf = nullptr; m_bloomHalfRtv = nullptr; m_bloomHalfSrv = nullptr;
        m_bloomA = nullptr; m_bloomARtv = nullptr; m_bloomASrv = nullptr;
        m_bloomB = nullptr; m_bloomBRtv = nullptr; m_bloomBSrv = nullptr;
    }

    // ------------------------------------------------------------------ shadows
    void Renderer::RenderShadows()
    {
        m_shadowsOn = false;
        if (!m_shadowDsv || !m_shadowSrv) return;

        // An orthographic sun view over the area in front of the camera, snapped to whole
        // shadow-map texels so the edges don't crawl as XiRo moves.
        XMFLOAT3 sun = SunDirection();
        XMVECTOR L = XMLoadFloat3(&sun);
        XMVECTOR fwd = XMVector3Normalize(XMVectorSet(m_camForward.x, 0.0f, m_camForward.z + 1e-4f, 0.0f));
        XMVECTOR center = XMVectorAdd(XMVectorSet(m_camPos.x, 0.0f, m_camPos.z, 1.0f), XMVectorScale(fwd, ShadowExtent * 0.3f));
        XMMATRIX view = XMMatrixLookToRH(XMVectorScale(L, 100.0f), XMVectorNegate(L), XMVectorSet(0, 1, 0, 0));
        XMFLOAT3 c;
        XMStoreFloat3(&c, XMVector3TransformCoord(center, view));
        float texel = ShadowExtent / ShadowSize;
        c.x = std::floor(c.x / texel) * texel;
        c.y = std::floor(c.y / texel) * texel;
        float h = ShadowExtent * 0.5f;
        float dist = -c.z;
        XMMATRIX proj = XMMatrixOrthographicOffCenterRH(c.x - h, c.x + h, c.y - h, c.y + h, std::max(1.0f, dist - 70.0f), dist + 70.0f);
        XMStoreFloat4x4(&m_lightViewProj, view * proj);

        ID3D11ShaderResourceView* none = nullptr;
        m_context->PSSetShaderResources(1, 1, &none);
        m_context->OMSetRenderTargets(0, nullptr, m_shadowDsv.get());
        m_context->ClearDepthStencilView(m_shadowDsv.get(), D3D11_CLEAR_DEPTH, 1.0f, 0);
        D3D11_VIEWPORT vp{ 0, 0, static_cast<float>(ShadowSize), static_cast<float>(ShadowSize), 0, 1 };
        m_context->RSSetViewports(1, &vp);
        m_context->RSSetState(m_shadowRaster.get());
        m_context->PSSetShader(nullptr, nullptr, 0);

        XMFLOAT4X4 savedViewProj = m_viewProj;
        XMFLOAT3 savedEye = m_eyePos;
        m_viewProj = m_lightViewProj;
        m_shadowPass = true;
        for (int i = 0; i < static_cast<int>(m_objects.size()); ++i)
            if (!m_objects[i].hologram) DrawObject(i);
        DrawRobot();   // XiRo casts a shadow in first person too
        m_shadowPass = false;
        m_viewProj = savedViewProj;
        m_eyePos = savedEye;

        m_context->PSSetShader(m_pixelShader.get(), nullptr, 0);
        m_context->RSSetState(m_rasterizer.get());
        ID3D11ShaderResourceView* srv = m_shadowSrv.get();
        ID3D11SamplerState* cmp = m_shadowSampler.get();
        m_context->PSSetShaderResources(1, 1, &srv);
        m_context->PSSetSamplers(1, 1, &cmp);
        m_shadowsOn = true;
    }

    // ------------------------------------------------------------------ sky
    void Renderer::DrawSky()
    {
        m_context->OMSetDepthStencilState(m_depthReadOnly.get(), 0);
        DrawMesh(m_sphereVB.get(), m_sphereIB.get(), DXGI_FORMAT_R16_UINT, 0, m_sphereIndexCount,
                 XMMatrixScaling(300.0f, 300.0f, 300.0f) * XMMatrixTranslation(m_eyePos.x, m_eyePos.y, m_eyePos.z),
                 XMFLOAT3(1, 1, 1), 0.0f, 6.0f, m_whiteTexture.get());
        m_context->OMSetDepthStencilState(nullptr, 0);
    }

    // ------------------------------------------------------------------ post-processing
    void Renderer::PostProcess()
    {
        if (!m_hdrTex || !m_hdrSrv) return;
        if (m_msaa > 1) m_context->ResolveSubresource(m_hdrResolved.get(), 0, m_hdrTex.get(), 0, HdrFormat);

        m_context->IASetInputLayout(nullptr);
        m_context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        m_context->VSSetShader(m_postVS.get(), nullptr, 0);
        m_context->RSSetState(m_rasterizer.get());
        float blendFactor[4] = { 0, 0, 0, 0 };
        m_context->OMSetBlendState(nullptr, blendFactor, 0xFFFFFFFF);
        m_context->OMSetDepthStencilState(nullptr, 0);
        ID3D11SamplerState* clamp = m_linearClamp.get();
        m_context->PSSetSamplers(0, 1, &clamp);
        ID3D11Buffer* cb = m_postCB.get();
        m_context->PSSetConstantBuffers(0, 1, &cb);

        auto pass = [&](ID3D11RenderTargetView* rtv, UINT w, UINT h, ID3D11PixelShader* ps,
                        ID3D11ShaderResourceView* a, ID3D11ShaderResourceView* b, PostConstants const& pc)
        {
            ID3D11ShaderResourceView* none[2] = { nullptr, nullptr };
            m_context->PSSetShaderResources(0, 2, none);
            m_context->OMSetRenderTargets(1, &rtv, nullptr);
            D3D11_VIEWPORT vp{ 0, 0, static_cast<float>(std::max<UINT>(1, w)), static_cast<float>(std::max<UINT>(1, h)), 0, 1 };
            m_context->RSSetViewports(1, &vp);
            m_context->UpdateSubresource(m_postCB.get(), 0, nullptr, &pc, 0, 0);
            m_context->PSSetShader(ps, nullptr, 0);
            ID3D11ShaderResourceView* srvs[2] = { a, b };
            m_context->PSSetShaderResources(0, 2, srvs);
            m_context->Draw(3, 0);
        };

        UINT w = m_width, h = m_height, hw = std::max<UINT>(1, w / 2), hh = std::max<UINT>(1, h / 2);
        UINT qw = std::max<UINT>(1, w / 4), qh = std::max<UINT>(1, h / 4);
        pass(m_bloomHalfRtv.get(), hw, hh, m_bloomPS.get(), m_hdrSrv.get(), nullptr,
             PostConstants{ XMFLOAT4(1.0f / w, 1.0f / h, 0.0f, 1.0f), XMFLOAT4(0, 0, 0, 0) });
        pass(m_bloomARtv.get(), qw, qh, m_bloomPS.get(), m_bloomHalfSrv.get(), nullptr,
             PostConstants{ XMFLOAT4(1.0f / hw, 1.0f / hh, 1.0f, 0.0f), XMFLOAT4(0, 0, 0, 0) });
        pass(m_bloomBRtv.get(), qw, qh, m_bloomPS.get(), m_bloomASrv.get(), nullptr,
             PostConstants{ XMFLOAT4(1.0f / qw, 1.0f / qh, 2.0f, 0.0f), XMFLOAT4(0, 0, 0, 0) });
        pass(m_bloomARtv.get(), qw, qh, m_bloomPS.get(), m_bloomBSrv.get(), nullptr,
             PostConstants{ XMFLOAT4(1.0f / qw, 1.0f / qh, 3.0f, 0.0f), XMFLOAT4(0, 0, 0, 0) });

        float layout = m_mode == StereoMode::SideBySide ? 1.0f : m_mode == StereoMode::TopBottom ? 2.0f : 0.0f;
        pass(m_rtv.get(), w, h, m_compositePS.get(), m_hdrSrv.get(), m_bloomASrv.get(),
             PostConstants{ XMFLOAT4(1.0f / w, 1.0f / h, layout, GreenScreenOn() ? 1.0f : 0.0f), XMFLOAT4(0.55f, 1.0f, 0.22f, std::fmod(m_time, 100.0f)) });

        ID3D11ShaderResourceView* none[2] = { nullptr, nullptr };
        m_context->PSSetShaderResources(0, 2, none);
        m_context->IASetInputLayout(m_inputLayout.get());
        m_context->VSSetShader(m_vertexShader.get(), nullptr, 0);
    }
}

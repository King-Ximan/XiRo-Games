// XiRo: Redline - rendering.
// Per frame: a shadow map from the sun (or moon) around the player, the HDR scene per eye (full
// screen, or side-by-side / top-and-bottom 3D when chosen in Settings), see-through parts and
// particles, then bloom, tone mapping with a speed blur, and edge smoothing into the back buffer.
// Depth is reversed (near = 1, far = 0) in a 32-bit float buffer, so the cockpit a few centimetres
// away and the skyline kilometres away both stay crisp.
#include "pch.h"
#include "Game.h"
#include "GpuTypes.h"

using namespace DirectX;
using namespace winrt;

namespace
{
    constexpr float NearZ = 0.05f, FarZ = 5000.0f;

    // Turns a normal projection (depth 0 near .. 1 far) into a reversed one (1 near .. 0 far).
    XMMATRIX ReverseZ()
    {
        return XMMATRIX(1, 0, 0, 0,
                        0, 1, 0, 0,
                        0, 0, -1, 0,
                        0, 0, 1, 1);
    }

    XMFLOAT4 Plane(XMVECTOR p)
    {
        XMVECTOR n = XMPlaneNormalize(p);
        XMFLOAT4 out;
        XMStoreFloat4(&out, n);
        return out;
    }
}

namespace Redline
{
    // ------------------------------------------------------------------ cameras

    XMMATRIX Game::ViewMatrix(float eyeShift) const
    {
        XMVECTOR pos = XMLoadFloat3(&m_camPos);
        XMVECTOR fwd = XMVector3Normalize(XMVectorSubtract(XMLoadFloat3(&m_camTarget), pos));
        XMVECTOR up = XMVector3Normalize(XMLoadFloat3(&m_camUp));
        XMVECTOR right = XMVector3Normalize(XMVector3Cross(fwd, up));
        if (XMVector3Equal(right, XMVectorZero())) right = XMVectorSet(1, 0, 0, 0);
        pos = XMVectorAdd(pos, XMVectorScale(right, eyeShift));
        return XMMatrixLookToRH(pos, fwd, up);
    }

    XMMATRIX Game::ProjMatrix(float aspect, float eyeShift) const
    {
        float top = NearZ * std::tan(m_fov * 0.5f);
        float halfW = top * aspect;
        float shift = eyeShift * NearZ / std::max(m_convergence, 0.5f);   // parallel cameras, off-axis frustum
        return XMMatrixPerspectiveOffCenterRH(-halfW - shift, halfW - shift, -top, top, NearZ, FarZ) * ReverseZ();
    }

    bool Game::Visible(XMFLOAT3 mn, XMFLOAT3 mx) const
    {
        for (int i = 0; i < 4; ++i)
        {
            XMFLOAT4 const& p = m_frustum[i];
            // The corner of the box furthest along the plane's normal.
            float x = p.x >= 0.0f ? mx.x : mn.x;
            float y = p.y >= 0.0f ? mx.y : mn.y;
            float z = p.z >= 0.0f ? mx.z : mn.z;
            if (p.x * x + p.y * y + p.z * z + p.w < 0.0f) return false;
        }
        return true;
    }

    // ------------------------------------------------------------------ lights and constants

    void Game::GatherLights(XMFLOAT3 eye)
    {
        // The street lamps nearest the camera (and every lamp when there are few).
        m_lights.clear();
        struct Near { float d; size_t i; };
        std::vector<Near> nearest;
        nearest.reserve(m_track.lamps.size());
        for (size_t i = 0; i < m_track.lamps.size(); ++i)
        {
            Lamp const& l = m_track.lamps[i];
            float dx = l.pos.x - eye.x, dy = l.pos.y - eye.y, dz = l.pos.z - eye.z;
            float d = std::sqrt(dx * dx + dy * dy + dz * dz) - l.radius;
            if (d > 260.0f) continue;
            nearest.push_back({ d, i });
        }
        size_t keep = std::min<size_t>(nearest.size(), 16);
        std::partial_sort(nearest.begin(), nearest.begin() + static_cast<std::ptrdiff_t>(keep), nearest.end(),
                          [](Near const& a, Near const& b) { return a.d < b.d; });
        for (size_t k = 0; k < keep; ++k)
        {
            Lamp const& l = m_track.lamps[nearest[k].i];
            m_lights.push_back({ l.pos, l.radius, l.color });
        }
    }

    void Game::SetFrame(FXMMATRIX viewProj, XMFLOAT3 eye, bool shadowPass)
    {
        Environment const& e = m_track.env;
        FrameConstants f{};
        XMStoreFloat4x4(&f.viewProj, XMMatrixTranspose(viewProj));
        XMStoreFloat4x4(&f.shadowViewProj, XMMatrixTranspose(XMLoadFloat4x4(&m_shadowViewProj)));
        f.camPos = XMFLOAT4(eye.x, eye.y, eye.z, m_time);
        f.sunDir = XMFLOAT4(e.sunDir.x, e.sunDir.y, e.sunDir.z, 1.0f / static_cast<float>(m_shadowSize));
        f.sunColor = XMFLOAT4(e.sunColor.x, e.sunColor.y, e.sunColor.z, e.ambient);
        f.skyTop = XMFLOAT4(e.skyTop.x, e.skyTop.y, e.skyTop.z, e.night);
        f.skyHorizon = XMFLOAT4(e.skyHorizon.x, e.skyHorizon.y, e.skyHorizon.z, e.fogDensity);
        f.fogColor = XMFLOAT4(e.fogColor.x, e.fogColor.y, e.fogColor.z, e.wetness);
        f.groundColor = XMFLOAT4(e.groundColor.x, e.groundColor.y, e.groundColor.z, e.waterLevel);

        // The player's headlights (stronger at night).
        f.headlight = XMFLOAT4(0, 0, 0, 0);
        bool racing = m_screen != Screen::Title && m_screen != Screen::Main;
        if (!m_cars.empty() && (racing || e.night > 0.3f))
        {
            Vehicle const& v = m_cars[0];
            XMFLOAT3 fw = v.Forward();
            float ahead = v.S().length * 0.5f;
            f.headlight = XMFLOAT4(v.pos.x + fw.x * ahead, v.pos.y + 0.75f, v.pos.z + fw.z * ahead, 1.0f + 14.0f * e.night);
            XMVECTOR dir = XMVector3Normalize(XMVectorSet(fw.x, -0.06f, fw.z, 0));
            XMFLOAT3 d;
            XMStoreFloat3(&d, dir);
            f.headDir = XMFLOAT4(d.x, d.y, d.z, 0.86f);
        }

        int count = static_cast<int>(std::min<size_t>(m_lights.size(), 16));
        for (int i = 0; i < count; ++i)
        {
            Light const& l = m_lights[static_cast<size_t>(i)];
            f.lightPos[i] = XMFLOAT4(l.pos.x, l.pos.y, l.pos.z, l.radius);
            f.lightColor[i] = XMFLOAT4(l.color.x, l.color.y, l.color.z, 0);
        }
        f.params = XMFLOAT4(static_cast<float>(count), m_shadowsOn ? 1.0f : 0.0f, shadowPass ? 1.0f : 0.0f, 0.0f);
        m_context->UpdateSubresource(m_frameCB.get(), 0, nullptr, &f, 0, 0);

        // Planes to skip what's out of view (left, right, bottom, top).
        XMFLOAT4X4 m;
        XMStoreFloat4x4(&m, viewProj);
        XMVECTOR c0 = XMVectorSet(m._11, m._21, m._31, m._41);
        XMVECTOR c1 = XMVectorSet(m._12, m._22, m._32, m._42);
        XMVECTOR c3 = XMVectorSet(m._14, m._24, m._34, m._44);
        m_frustum[0] = Plane(XMVectorAdd(c3, c0));
        m_frustum[1] = Plane(XMVectorSubtract(c3, c0));
        m_frustum[2] = Plane(XMVectorAdd(c3, c1));
        m_frustum[3] = Plane(XMVectorSubtract(c3, c1));
        m_eye = eye;
    }

    // ------------------------------------------------------------------ drawing

    void Game::DrawMesh(GpuMesh const& m, FXMMATRIX world, int material, XMFLOAT4 tint, float rough, float metal,
                        float emissive, XMFLOAT4 extra, ID3D11ShaderResourceView* tex)
    {
        if (!m.Ok()) return;
        if (m_shadowPass && (material == MatEmissive || material == MatGlass || material == MatGhost || material == MatParticle || material == MatSky)) return;
        ObjectConstants oc{};
        XMStoreFloat4x4(&oc.world, XMMatrixTranspose(world));
        oc.tint = tint;
        oc.material = XMFLOAT4(static_cast<float>(material), rough, metal, emissive);
        oc.extra = extra;
        m_context->UpdateSubresource(m_objectCB.get(), 0, nullptr, &oc, 0, 0);
        if (!m_shadowPass)
        {
            ID3D11ShaderResourceView* t = tex ? tex : m_whiteTex.get();
            m_context->PSSetShaderResources(0, 1, &t);
        }
        UINT stride = sizeof(Vertex), offset = 0;
        ID3D11Buffer* vb = m.vb.get();
        m_context->IASetVertexBuffers(0, 1, &vb, &stride, &offset);
        m_context->IASetIndexBuffer(m.ib.get(), DXGI_FORMAT_R32_UINT, 0);
        m_context->DrawIndexed(m.count, 0, 0);
    }

    void Game::DrawScene(bool shadowPass, FXMMATRIX viewProj, XMFLOAT3 eye)
    {
        (void)viewProj;
        m_shadowPass = shadowPass;
        m_deferred.clear();
        m_context->IASetInputLayout(m_layout.get());
        m_context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        m_context->VSSetShader(m_sceneVS.get(), nullptr, 0);
        float bf[4] = { 0, 0, 0, 0 };
        m_context->OMSetBlendState(nullptr, bf, 0xFFFFFFFF);

        // The sky, behind everything.
        if (!shadowPass && m_sky.Ok())
        {
            m_context->OMSetDepthStencilState(m_depthOff.get(), 0);
            float r = FarZ * 0.4f;
            DrawMesh(m_sky, XMMatrixScaling(r, r, r) * XMMatrixTranslation(eye.x, eye.y, eye.z), MatSky, XMFLOAT4(1, 1, 1, 1), 1.0f, 0.0f);
        }
        m_context->OMSetDepthStencilState(shadowPass ? m_depthShadow.get() : m_depthOn.get(), 0);

        // The track's scenery.
        for (SceneChunk const& ch : m_chunks)
        {
            if (shadowPass && (!ch.shadow || ch.transparent)) continue;
            if (!Visible(ch.mesh.bmin, ch.mesh.bmax)) continue;
            if (ch.transparent)
            {
                DeferredDraw d;
                d.mesh = &ch.mesh;
                XMStoreFloat4x4(&d.world, XMMatrixIdentity());
                d.material = ch.material;
                d.roughness = ch.roughness;
                d.metalness = ch.metalness;
                d.tint = XMFLOAT4(1, 1, 1, 1);
                m_deferred.push_back(d);
                continue;
            }
            DrawMesh(ch.mesh, XMMatrixIdentity(), ch.material, XMFLOAT4(1, 1, 1, 1), ch.roughness, ch.metalness,
                     ch.material == MatEmissive ? 1.0f : 0.0f);
        }

        // The vehicles.
        for (size_t i = 0; i < m_cars.size(); ++i)
        {
            Vehicle const& v = m_cars[i];
            float r = v.S().length;
            if (!Visible(XMFLOAT3(v.pos.x - r, v.pos.y - 1.0f, v.pos.z - r), XMFLOAT3(v.pos.x + r, v.pos.y + 3.0f, v.pos.z + r))) continue;
            bool inside = i == 0 && m_cockpitNow && !shadowPass;
            DrawVehicle(v, shadowPass, inside);
        }

        // The time trial's ghost: the best lap, see-through.
        if (!shadowPass && m_mode == Mode::TimeTrial && !m_cars.empty() && m_ghostBest.size() > 2 &&
            (m_screen == Screen::Racing || m_screen == Screen::Paused) && m_cars[0].lap >= 1)
        {
            float t = m_cars[0].lapTime;
            auto it = std::lower_bound(m_ghostBest.begin(), m_ghostBest.end(), t, [](GhostFrame const& g, float time) { return g.t < time; });
            if (it != m_ghostBest.end())
            {
                GhostFrame a = it == m_ghostBest.begin() ? *it : *(it - 1);
                GhostFrame b = *it;
                float k = b.t > a.t ? std::clamp((t - a.t) / (b.t - a.t), 0.0f, 1.0f) : 0.0f;
                Vehicle g = m_cars[0];
                g.pos = XMFLOAT3(a.pos.x + (b.pos.x - a.pos.x) * k, a.pos.y + (b.pos.y - a.pos.y) * k, a.pos.z + (b.pos.z - a.pos.z) * k);
                float dh = b.heading - a.heading;
                while (dh > XM_PI) dh -= XM_2PI;
                while (dh < -XM_PI) dh += XM_2PI;
                g.heading = a.heading + dh * k;
                g.roll = a.roll + (b.roll - a.roll) * k;
                g.lean = 0.0f;
                g.pitch = a.pitch + (b.pitch - a.pitch) * k;
                g.up = XMFLOAT3(0, 1, 0);
                float dx = g.pos.x - m_cars[0].pos.x, dz = g.pos.z - m_cars[0].pos.z;
                float gap = std::sqrt(dx * dx + dz * dz);
                float alpha = std::clamp(gap / 8.0f, 0.15f, 0.55f);   // fades when you're inside it
                DrawVehicle(g, false, false, true, XMFLOAT4(0.35f, 0.85f, 1.4f, alpha));
            }
        }

        if (shadowPass) return;

        // See-through parts last, furthest first.
        if (!m_deferred.empty())
        {
            std::vector<std::pair<float, size_t>> order;
            order.reserve(m_deferred.size());
            for (size_t i = 0; i < m_deferred.size(); ++i)
            {
                XMFLOAT4X4 const& w = m_deferred[i].world;
                GpuMesh const* mesh = m_deferred[i].mesh;
                float cx = w._41 + (mesh ? (mesh->bmin.x + mesh->bmax.x) * 0.5f : 0.0f);
                float cy = w._42 + (mesh ? (mesh->bmin.y + mesh->bmax.y) * 0.5f : 0.0f);
                float cz = w._43 + (mesh ? (mesh->bmin.z + mesh->bmax.z) * 0.5f : 0.0f);
                float dx = cx - eye.x, dy = cy - eye.y, dz = cz - eye.z;
                order.push_back({ dx * dx + dy * dy + dz * dz, i });
            }
            std::sort(order.begin(), order.end(), [](auto const& a, auto const& b) { return a.first > b.first; });
            m_context->OMSetBlendState(m_alphaBlend.get(), bf, 0xFFFFFFFF);
            m_context->OMSetDepthStencilState(m_depthReadOnly.get(), 0);
            for (auto const& o : order)
            {
                DeferredDraw const& d = m_deferred[o.second];
                if (!d.mesh) continue;
                XMFLOAT4 extra(std::sin(m_time * 3.0f) * 0.5f + 0.5f, 0, 0, 0);
                DrawMesh(*d.mesh, XMLoadFloat4x4(&d.world), d.material, d.tint, d.roughness, d.metalness, 0.0f, extra);
            }
            m_context->OMSetBlendState(nullptr, bf, 0xFFFFFFFF);
            m_context->OMSetDepthStencilState(m_depthOn.get(), 0);
        }
        m_deferred.clear();

        // Dust, smoke and sparks, facing the camera.
        XMVECTOR fwd = XMVector3Normalize(XMVectorSubtract(XMLoadFloat3(&m_camTarget), XMLoadFloat3(&m_camPos)));
        XMVECTOR right = XMVector3Normalize(XMVector3Cross(fwd, XMVectorSet(0, 1, 0, 0)));
        XMVECTOR up = XMVector3Cross(right, fwd);
        XMFLOAT3 r3, u3;
        XMStoreFloat3(&r3, right);
        XMStoreFloat3(&u3, up);
        DrawParticles(eye, r3, u3);
    }

    void Game::DrawParticles(XMFLOAT3 eye, XMFLOAT3 right, XMFLOAT3 up)
    {
        (void)eye;
        if (m_particles.empty() || !m_particleVB) return;
        float bf[4] = { 0, 0, 0, 0 };
        m_context->OMSetDepthStencilState(m_depthReadOnly.get(), 0);
        for (int pass = 0; pass < 2; ++pass)
        {
            bool glow = pass == 1;
            m_particleVerts.clear();
            for (Particle const& p : m_particles)
            {
                if (p.glow != glow) continue;
                float life = std::clamp(p.life / std::max(p.maxLife, 0.01f), 0.0f, 1.0f);
                XMFLOAT4 c = p.color;
                c.w *= glow ? life : life * std::min(1.0f, (1.0f - life) * 6.0f + 0.2f);
                float s = p.size * 0.5f;
                XMFLOAT3 corner[4] = {
                    { p.pos.x + (-right.x - up.x) * s, p.pos.y + (-right.y - up.y) * s, p.pos.z + (-right.z - up.z) * s },
                    { p.pos.x + ( right.x - up.x) * s, p.pos.y + ( right.y - up.y) * s, p.pos.z + ( right.z - up.z) * s },
                    { p.pos.x + ( right.x + up.x) * s, p.pos.y + ( right.y + up.y) * s, p.pos.z + ( right.z + up.z) * s },
                    { p.pos.x + (-right.x + up.x) * s, p.pos.y + (-right.y + up.y) * s, p.pos.z + (-right.z + up.z) * s },
                };
                XMFLOAT2 uv[4] = { { 0, 1 }, { 1, 1 }, { 1, 0 }, { 0, 0 } };
                int tri[6] = { 0, 1, 2, 0, 2, 3 };
                for (int k : tri)
                    m_particleVerts.push_back({ corner[k], XMFLOAT3(0, 1, 0), uv[k], c });
                if (m_particleVerts.size() + 6 > static_cast<size_t>(m_particleCapacity) * 6) break;
            }
            if (m_particleVerts.empty()) continue;
            D3D11_MAPPED_SUBRESOURCE map{};
            if (FAILED(m_context->Map(m_particleVB.get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &map))) return;
            memcpy(map.pData, m_particleVerts.data(), m_particleVerts.size() * sizeof(Vertex));
            m_context->Unmap(m_particleVB.get(), 0);

            ObjectConstants oc{};
            XMStoreFloat4x4(&oc.world, XMMatrixIdentity());
            oc.tint = XMFLOAT4(1, 1, 1, 1);
            oc.material = XMFLOAT4(static_cast<float>(MatParticle), 1.0f, 0.0f, glow ? 4.0f : 0.0f);
            m_context->UpdateSubresource(m_objectCB.get(), 0, nullptr, &oc, 0, 0);
            ID3D11ShaderResourceView* t = m_whiteTex.get();
            m_context->PSSetShaderResources(0, 1, &t);
            m_context->OMSetBlendState(glow ? m_addBlend.get() : m_alphaBlend.get(), bf, 0xFFFFFFFF);
            UINT stride = sizeof(Vertex), offset = 0;
            ID3D11Buffer* vb = m_particleVB.get();
            m_context->IASetVertexBuffers(0, 1, &vb, &stride, &offset);
            m_context->Draw(static_cast<UINT>(m_particleVerts.size()), 0);
        }
        m_context->OMSetBlendState(nullptr, bf, 0xFFFFFFFF);
        m_context->OMSetDepthStencilState(m_depthOn.get(), 0);
    }

    // ------------------------------------------------------------------ passes

    void Game::RenderShadows()
    {
        if (!m_shadowsOn || !m_shadowDsv) return;
        // An orthographic shadow map around the player (looking a little ahead), snapped to whole
        // texels so edges don't shimmer as you drive.
        XMFLOAT3 focus = m_camTarget;
        if (!m_cars.empty())
        {
            Vehicle const& v = m_cars[0];
            XMFLOAT3 fw = v.Forward();
            float ahead = std::min(v.Speed() * 0.6f, 30.0f);
            focus = XMFLOAT3(v.pos.x + fw.x * ahead, v.pos.y, v.pos.z + fw.z * ahead);
        }
        float extent = m_tier == Tier::SeriesX ? 85.0f : 70.0f;
        XMFLOAT3 sd = m_track.env.sunDir;
        XMVECTOR l = XMVector3Normalize(XMLoadFloat3(&sd));
        XMVECTOR upHint = std::fabs(sd.y) > 0.95f ? XMVectorSet(0, 0, -1, 0) : XMVectorSet(0, 1, 0, 0);
        XMMATRIX view = XMMatrixLookToRH(XMVectorZero(), XMVectorNegate(l), upHint);
        XMVECTOR f = XMVector3TransformCoord(XMLoadFloat3(&focus), view);
        float texel = extent * 2.0f / static_cast<float>(m_shadowSize);
        float fx = std::floor(XMVectorGetX(f) / texel) * texel;
        float fy = std::floor(XMVectorGetY(f) / texel) * texel;
        float fz = XMVectorGetZ(f);
        XMMATRIX proj = XMMatrixOrthographicOffCenterRH(fx - extent, fx + extent, fy - extent, fy + extent, -(fz + 500.0f), 300.0f - fz);
        XMMATRIX vp = view * proj;
        XMStoreFloat4x4(&m_shadowViewProj, vp);

        ID3D11ShaderResourceView* nullSrv[2] = { nullptr, nullptr };
        m_context->PSSetShaderResources(0, 2, nullSrv);
        m_context->OMSetRenderTargets(0, nullptr, m_shadowDsv.get());
        m_context->ClearDepthStencilView(m_shadowDsv.get(), D3D11_CLEAR_DEPTH, 1.0f, 0);
        D3D11_VIEWPORT vpt{ 0, 0, static_cast<float>(m_shadowSize), static_cast<float>(m_shadowSize), 0, 1 };
        m_context->RSSetViewports(1, &vpt);
        m_context->RSSetState(m_rasterShadow.get());
        SetFrame(vp, focus, true);
        m_context->PSSetShader(nullptr, nullptr, 0);
        DrawScene(true, vp, focus);
        m_context->RSSetState(m_rasterNoCull.get());
        m_context->PSSetShader(m_scenePS.get(), nullptr, 0);
        m_shadowPass = false;
    }

    void Game::DrawEye(D3D11_VIEWPORT const& vp, float eyeShift, float aspect)
    {
        float offset = 0.5f * m_eyeSeparation * eyeShift;
        XMMATRIX view = ViewMatrix(offset);
        XMMATRIX proj = ProjMatrix(aspect, offset);
        XMVECTOR pos = XMLoadFloat3(&m_camPos);
        XMVECTOR fwd = XMVector3Normalize(XMVectorSubtract(XMLoadFloat3(&m_camTarget), pos));
        XMVECTOR right = XMVector3Normalize(XMVector3Cross(fwd, XMLoadFloat3(&m_camUp)));
        XMFLOAT3 eyePos;
        XMStoreFloat3(&eyePos, XMVectorAdd(pos, XMVectorScale(right, offset)));
        if (eyeShift == 0.0f) XMStoreFloat4x4(&m_centreViewProj, view * proj);
        DrawEyeWith(vp, view, proj, eyePos);
    }

    // One eye's picture of the world, from any camera (the screen's or a headset eye's).
    void Game::DrawEyeWith(D3D11_VIEWPORT const& vp, FXMMATRIX view, CXMMATRIX proj, XMFLOAT3 eyePos)
    {
        m_context->RSSetViewports(1, &vp);
        m_context->RSSetState(m_rasterNoCull.get());
        XMMATRIX viewProj = view * proj;
        XMStoreFloat4x4(&m_viewProj, viewProj);
        SetFrame(viewProj, eyePos, false);

        ID3D11ShaderResourceView* srvs[2] = { m_whiteTex.get(), m_shadowSrv.get() };
        m_context->PSSetShaderResources(0, 2, srvs);
        ID3D11SamplerState* samplers[2] = { m_linearWrap.get(), m_shadowCmp.get() };
        m_context->PSSetSamplers(0, 2, samplers);
        ID3D11Buffer* cbs[2] = { m_frameCB.get(), m_objectCB.get() };
        m_context->VSSetConstantBuffers(0, 2, cbs);
        m_context->PSSetConstantBuffers(0, 2, cbs);
        m_context->PSSetShader(m_scenePS.get(), nullptr, 0);
        DrawScene(false, viewProj, eyePos);
    }

    void Game::BeginPost()
    {
        m_context->IASetInputLayout(nullptr);
        m_context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        m_context->VSSetShader(m_postVS.get(), nullptr, 0);
        m_context->OMSetDepthStencilState(m_depthOff.get(), 0);
        float bf[4] = { 0, 0, 0, 0 };
        m_context->OMSetBlendState(nullptr, bf, 0xFFFFFFFF);
        ID3D11Buffer* pcb = m_postCB.get();
        m_context->PSSetConstantBuffers(2, 1, &pcb);
        ID3D11SamplerState* clamp = m_linearClamp.get();
        m_context->PSSetSamplers(0, 1, &clamp);
    }

    void Game::PostPass(ID3D11RenderTargetView* target, UINT w, UINT h, ID3D11ShaderResourceView* src, PostConstants const& pc, ID3D11PixelShader* ps)
    {
        ID3D11ShaderResourceView* nullSrv[4] = { nullptr, nullptr, nullptr, nullptr };
        m_context->PSSetShaderResources(0, 4, nullSrv);
        m_context->OMSetRenderTargets(1, &target, nullptr);
        D3D11_VIEWPORT v{ 0, 0, static_cast<float>(w), static_cast<float>(h), 0, 1 };
        m_context->RSSetViewports(1, &v);
        m_context->UpdateSubresource(m_postCB.get(), 0, nullptr, &pc, 0, 0);
        m_context->PSSetShader(ps, nullptr, 0);
        m_context->PSSetShaderResources(0, 1, &src);
        m_context->Draw(3, 0);
    }

    // Bloom from an HDR picture (srcTexW x srcTexH allocated, the part uvx x uvy in use) into the
    // half and quarter resolution chains.
    void Game::RenderBloom(ID3D11ShaderResourceView* src, float srcTexW, float srcTexH, float uvx, float uvy)
    {
        PostConstants pc{};
        pc.a = XMFLOAT4(1.0f / srcTexW, 1.0f / srcTexH, 0, 0);
        pc.b = XMFLOAT4(1.2f, 0.6f, uvx, 1.0f);
        pc.c = XMFLOAT4(uvy, 0, 0, 0);
        PostPass(m_bloomRtv[0].get(), m_bloomW[0], m_bloomH[0], src, pc, m_bloomPS.get());
        auto blur = [&](int level, float dx, float dy, int from, int to)
        {
            PostConstants b{};
            b.a = XMFLOAT4(1.0f / m_bloomW[level], 1.0f / m_bloomH[level], dx, dy);
            b.b = XMFLOAT4(0, 0, 1, 0);
            b.c = XMFLOAT4(1, 0, 0, 0);
            PostPass(m_bloomRtv[to].get(), m_bloomW[level], m_bloomH[level], m_bloomSrv[from].get(), b, m_bloomPS.get());
        };
        blur(0, 1, 0, 0, 1);
        blur(0, 0, 1, 1, 0);
        {
            PostConstants d{};
            d.a = XMFLOAT4(1.0f / m_bloomW[0], 1.0f / m_bloomH[0], 0, 0);
            d.b = XMFLOAT4(0, 0, 1, 0);
            d.c = XMFLOAT4(1, 0, 0, 0);
            PostPass(m_bloomRtv[2].get(), m_bloomW[1], m_bloomH[1], m_bloomSrv[0].get(), d, m_bloomPS.get());
        }
        blur(1, 1, 0, 2, 3);
        blur(1, 0, 1, 3, 2);
        blur(1, 2, 0, 2, 3);
        blur(1, 0, 2, 3, 2);
    }

    void Game::RenderPost()
    {
        ID3D11ShaderResourceView* nullSrv[4] = { nullptr, nullptr, nullptr, nullptr };
        BeginPost();
        float uvx = static_cast<float>(m_renderW) / static_cast<float>(m_maxW);
        float uvy = static_cast<float>(m_renderH) / static_cast<float>(m_maxH);
        RenderBloom(m_hdrSrv.get(), static_cast<float>(m_maxW), static_cast<float>(m_maxH), uvx, uvy);

        // Composite (tone map, grade, speed blur) into the image that edge smoothing reads.
        m_context->PSSetShaderResources(0, 4, nullSrv);
        ID3D11RenderTargetView* ldr = m_ldrRtv.get();
        m_context->OMSetRenderTargets(1, &ldr, nullptr);
        D3D11_VIEWPORT v{ 0, 0, static_cast<float>(m_width), static_cast<float>(m_height), 0, 1 };
        m_context->RSSetViewports(1, &v);
        bool racing = m_screen == Screen::Racing || m_screen == Screen::Countdown;
        float dim = 0.0f;
        if (m_screen == Screen::Paused || m_screen == Screen::Results || m_screen == Screen::Standings) dim = 1.0f;
        else if (!racing && m_screen != Screen::Title) dim = 0.55f;
        PostConstants c{};
        c.a = XMFLOAT4(uvx, uvy, static_cast<float>(m_stereo), m_time);
        c.b = XMFLOAT4(m_track.env.exposure, 0.9f, std::clamp(m_fade, 0.0f, 1.0f), dim);
        c.c = XMFLOAT4(racing ? m_speedBlur : 0.0f, 0.38f, 1.06f, m_impactFlash * 0.5f);
        m_context->UpdateSubresource(m_postCB.get(), 0, nullptr, &c, 0, 0);
        m_context->PSSetShader(m_compositePS.get(), nullptr, 0);
        ID3D11ShaderResourceView* srvs[3] = { m_hdrSrv.get(), m_bloomSrv[0].get(), m_bloomSrv[2].get() };
        m_context->PSSetShaderResources(0, 3, srvs);
        m_context->Draw(3, 0);

        // Edge smoothing and a light sharpen into the back buffer.
        m_context->PSSetShaderResources(0, 4, nullSrv);
        ID3D11RenderTargetView* back = m_backRtv.get();
        m_context->OMSetRenderTargets(1, &back, nullptr);
        m_context->RSSetViewports(1, &v);
        PostConstants f{};
        f.a = XMFLOAT4(1.0f / m_width, 1.0f / m_height, 0, 0);
        f.b = XMFLOAT4(1.0f, m_renderScale < 0.95f ? 0.35f : 0.2f, 0, 0);
        m_context->UpdateSubresource(m_postCB.get(), 0, nullptr, &f, 0, 0);
        m_context->PSSetShader(m_fxaaPS.get(), nullptr, 0);
        ID3D11ShaderResourceView* ldrSrv = m_ldrSrv.get();
        m_context->PSSetShaderResources(0, 1, &ldrSrv);
        m_context->Draw(3, 0);
        m_context->PSSetShaderResources(0, 4, nullSrv);
        m_context->OMSetDepthStencilState(nullptr, 0);
    }

    void Game::Render()
    {
        if (!m_backRtv || !m_hdrRtv) return;
        BeginGpuTimer();
        GatherLights(m_camPos);

        ID3D11SamplerState* samplers[2] = { m_linearWrap.get(), m_shadowCmp.get() };
        m_context->PSSetSamplers(0, 2, samplers);
        ID3D11Buffer* cbs[2] = { m_frameCB.get(), m_objectCB.get() };
        m_context->VSSetConstantBuffers(0, 2, cbs);
        m_context->PSSetConstantBuffers(0, 2, cbs);
        m_context->RSSetState(m_rasterNoCull.get());

        RenderShadows();

        // PC headset: when it wants a picture, both eyes go to the headset, the monitor shows the left
        // eye (for streaming) with the HUD, and the HUD also floats in front of you.
        m_xrFrame = m_xr.Active() && m_xr.BeginFrame();
        if (m_xrFrame)
        {
            RenderHeadset();
            EndGpuTimer();
            DrawHud();
            DrawHeadsetHud();
            m_xr.EndFrame();
            m_xrFrame = false;
            return;
        }

        ID3D11RenderTargetView* hdr = m_hdrRtv.get();
        m_context->OMSetRenderTargets(1, &hdr, m_depthDsv.get());
        float clear[4] = { 0.02f, 0.025f, 0.05f, 1.0f };
        m_context->ClearRenderTargetView(hdr, clear);
        m_context->ClearDepthStencilView(m_depthDsv.get(), D3D11_CLEAR_DEPTH, 0.0f, 0);   // reversed depth

        float w = static_cast<float>(m_renderW), h = static_cast<float>(m_renderH);
        float aspect = static_cast<float>(m_width) / static_cast<float>(m_height);
        switch (m_stereo)
        {
        case StereoMode::SideBySide:
            DrawEye({ 0, 0, w * 0.5f, h, 0, 1 }, -1.0f, aspect);
            DrawEye({ w * 0.5f, 0, w * 0.5f, h, 0, 1 }, 1.0f, aspect);
            break;
        case StereoMode::TopBottom:
            DrawEye({ 0, 0, w, h * 0.5f, 0, 1 }, -1.0f, aspect);
            DrawEye({ 0, h * 0.5f, w, h * 0.5f, 0, 1 }, 1.0f, aspect);
            break;
        default:
            DrawEye({ 0, 0, w, h, 0, 1 }, 0.0f, aspect);
            break;
        }
        if (m_stereo != StereoMode::Mono)
        {
            // Markers on the HUD (positions, the map) use the centre camera.
            float aspectC = aspect;
            XMStoreFloat4x4(&m_centreViewProj, ViewMatrix(0.0f) * ProjMatrix(aspectC, 0.0f));
        }

        RenderPost();
        EndGpuTimer();
        DrawHud();
    }
}

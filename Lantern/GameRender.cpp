// XiRo: Lantern Over Victoria - rendering.
// Per frame: shadow map from the projector light, a planar reflection of the city in the
// harbour and the puddles, the HDR scene per eye (mono, side-by-side or top/bottom 3D),
// GPU rain, particles, then bloom and ACES tone mapping into the back buffer.
#include "pch.h"
#include "Game.h"
#include "GpuTypes.h"

using namespace DirectX;
using namespace winrt;

namespace
{
    XMFLOAT3 Add(XMFLOAT3 a, XMFLOAT3 b) { return XMFLOAT3(a.x + b.x, a.y + b.y, a.z + b.z); }
    XMFLOAT3 Sub(XMFLOAT3 a, XMFLOAT3 b) { return XMFLOAT3(a.x - b.x, a.y - b.y, a.z - b.z); }
    XMFLOAT3 Mul(XMFLOAT3 a, float s) { return XMFLOAT3(a.x * s, a.y * s, a.z * s); }
    float Len(XMFLOAT3 a) { return std::sqrt(a.x * a.x + a.y * a.y + a.z * a.z); }
    XMFLOAT3 Lerp(XMFLOAT3 a, XMFLOAT3 b, float t) { return XMFLOAT3(a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t); }

    constexpr float WaterY = -1.2f;
    constexpr float NearZ = 0.08f, FarZ = 1600.0f;
    constexpr float FovY = 1.31f;   // 75 degrees: comfortable first person with the hands in view
    const XMFLOAT3 LightToward(0.32f, 1.0f, 0.42f);

    const XMFLOAT3 Gold(1.0f, 0.72f, 0.25f);
    const XMFLOAT3 VeshAmber(0.95f, 0.6f, 0.18f);
    const XMFLOAT3 Shell(0.22f, 0.17f, 0.11f);
}

namespace Lantern
{
    // ------------------------------------------------------------------ cameras

    XMMATRIX Game::ViewMatrix(float eyeOffset) const
    {
        XMVECTOR fwd = XMVector3Normalize(XMLoadFloat3(&m_camFwd));
        XMVECTOR up = XMVectorSet(0, 1, 0, 0);
        XMVECTOR right = XMVector3Normalize(XMVector3Cross(fwd, up));
        XMVECTOR eye = XMVectorAdd(XMLoadFloat3(&m_camPos), XMVectorScale(right, eyeOffset));
        return XMMatrixLookToRH(eye, fwd, up);
    }

    XMMATRIX Game::ProjMatrix(float aspect, float eyeOffset) const
    {
        float top = NearZ * std::tan(FovY * 0.5f);
        float halfW = top * aspect;
        float shift = eyeOffset * NearZ / m_convergence;   // parallel cameras, off-axis frustum
        return XMMatrixPerspectiveOffCenterRH(-halfW - shift, halfW - shift, -top, top, NearZ, FarZ);
    }

    void Game::GatherLights()
    {
        m_lights.clear();
        auto add = [&](XMFLOAT3 p, float r, XMFLOAT3 c) { m_lights.push_back({ p, r, c }); };

        // XiRo's Lantern Core: dim cyan, gold in Overclock.
        XMFLOAT3 core = Lerp(XMFLOAT3(0.1f, 0.6f, 0.8f), XMFLOAT3(2.2f, 1.4f, 0.4f), m_overclockLook);
        add(Add(m_pos, XMFLOAT3(0, 1.3f, 0)), 4.0f + 6.0f * m_overclockLook, core);
        for (auto const& d : m_drones)
            if (d.alive)
            {
                float charge = (d.state == DroneState::Windup || d.state == DroneState::SpitWindup) ? 2.5f : 1.0f;
                add(d.pos, 7.0f, XMFLOAT3(1.2f * charge, 0.7f * charge, 0.15f * charge));
            }
        for (auto const& p : m_projectiles)
        {
            if (p.kind == ProjKind::Lance) add(p.delay > 0.0f ? p.target : p.pos, 12.0f, XMFLOAT3(2.0f, 1.3f, 0.4f));
            else add(p.pos, 3.5f, p.kind == ProjKind::Orb ? XMFLOAT3(0.6f, 0.9f, 1.4f) : XMFLOAT3(0.5f, 1.2f, 0.2f));
        }
        for (auto const& p : m_pylons)
        {
            const XMFLOAT3 cols[4] = { {0.3f,0.5f,1.5f}, {0.3f,1.3f,0.9f}, {1.4f,1.0f,0.3f}, {1.5f,0.3f,0.9f} };
            XMFLOAT3 c = p.locked ? XMFLOAT3(1.6f, 1.1f, 0.4f) : cols[p.freq];
            add(Add(p.pos, XMFLOAT3(0, 7.0f, 0)), 9.0f, Mul(c, 0.6f + p.pulse));
        }
        if (m_cantor.alive && m_cantor.open > 0.1f)
            add(Add(m_cantor.pos, XMFLOAT3(0, 3.2f + m_cantor.y, 0)), 9.0f, Mul(XMFLOAT3(1.6f, 0.9f, 0.2f), m_cantor.open));
        if (m_chapter == 2 && m_omen.phase >= 1 && m_omen.phase <= 4)
        {
            float beat = 0.6f + 0.4f * std::sin(m_worldTime * 6.0f);
            add(Add(m_peakTop, XMFLOAT3(0, m_omen.phase == 3 && m_omen.overclocked ? 3.2f : m_omen.height, 0)), 40.0f, Mul(XMFLOAT3(2.0f, 0.9f, 0.4f), beat));
        }
        // Fixed lights near the camera: plaza lamps, crane warnings, the ferry, Mei Ling's monitors.
        for (int i = 0; i < 8; ++i)
        {
            float a = i * XM_2PI / 8.0f + 0.2f;
            add(XMFLOAT3(std::cos(a) * 22.0f, 8.0f, 44.0f + std::sin(a) * 22.0f), 16.0f, XMFLOAT3(1.4f, 0.95f, 0.55f));
        }
        const float cranes[4] = { -104.0f, -86.0f, -68.0f, -50.0f };
        for (float x : cranes) add(XMFLOAT3(x, 37.0f, -30.0f), 12.0f, XMFLOAT3(1.5f, 0.15f, 0.1f));
        add(Add(m_ferryPos, XMFLOAT3(0, 4.0f, 0)), 16.0f, XMFLOAT3(1.3f, 1.0f, 0.6f));
        add(Add(m_tankPos, XMFLOAT3(-7.0f, 2.5f, 3.0f)), 12.0f, XMFLOAT3(0.4f, 1.0f, 1.3f));
        add(Add(m_tankPos, XMFLOAT3(4.0f, 2.2f, -1.0f)), 8.0f, XMFLOAT3(1.2f, 0.7f, 0.2f));

        XMFLOAT3 cam = m_camPos;
        std::sort(m_lights.begin(), m_lights.end(), [&](PointLight const& a, PointLight const& b)
        {
            float da = Len(Sub(a.pos, cam)) - a.radius, db = Len(Sub(b.pos, cam)) - b.radius;
            return da < db;
        });
        if (m_lights.size() > 8) m_lights.resize(8);
    }

    void Game::SetFrameConstants(FXMMATRIX viewProj, XMFLOAT3 eye, bool reflection)
    {
        FrameConstants f{};
        XMStoreFloat4x4(&f.viewProj, XMMatrixTranspose(viewProj));
        XMStoreFloat4x4(&f.shadowViewProj, XMMatrixTranspose(XMLoadFloat4x4(&m_shadowViewProj)));
        XMStoreFloat4x4(&f.reflViewProj, XMMatrixTranspose(XMLoadFloat4x4(&m_centreViewProj)));
        f.camPos = XMFLOAT4(eye.x, eye.y, eye.z, m_worldTime);
        XMVECTOR l = XMVector3Normalize(XMLoadFloat3(&LightToward));
        XMFLOAT3 ld;
        XMStoreFloat3(&ld, l);
        f.sunDir = XMFLOAT4(ld.x, ld.y, ld.z, 1.0f / static_cast<float>(m_shadowSize));
        float flash = m_lightning * m_lightning;
        float clear = m_skyClear;
        f.sunColor = XMFLOAT4(0.55f + 0.9f * flash + 0.3f * clear, 0.5f + 0.9f * flash + 0.3f * clear, 0.55f + 1.0f * flash + 0.2f * clear, 1.0f + clear * 0.5f);
        f.fogColor = XMFLOAT4(0.035f + 0.03f * clear, 0.04f + 0.03f * clear, 0.07f + 0.05f * clear, 0.0045f * (1.0f - 0.4f * clear));
        f.frameParams = XMFLOAT4(reflection ? 1.0f : 0.0f, WaterY, flash, m_wetness);
        float scan = m_state == State::Playing ? m_scan : 0.0f;
        f.effects = XMFLOAT4(m_foresightLook, m_veil, m_overclockLook, scan);
        int count = std::min<int>(8, static_cast<int>(m_lights.size()));
        for (int i = 0; i < count; ++i)
        {
            f.lightPos[i] = XMFLOAT4(m_lights[i].pos.x, m_lights[i].pos.y, m_lights[i].pos.z, m_lights[i].radius);
            f.lightColor[i] = XMFLOAT4(m_lights[i].color.x, m_lights[i].color.y, m_lights[i].color.z, 0.0f);
        }
        XMVECTOR fwd = XMVector3Normalize(XMLoadFloat3(&m_camFwd));
        XMVECTOR right = XMVector3Normalize(XMVector3Cross(fwd, XMVectorSet(0, 1, 0, 0)));
        XMVECTOR up = XMVector3Cross(right, fwd);
        XMFLOAT3 r, u;
        XMStoreFloat3(&r, right);
        XMStoreFloat3(&u, up);
        f.camRight = XMFLOAT4(r.x, r.y, r.z, static_cast<float>(count));
        f.camUp = XMFLOAT4(u.x, u.y, u.z, m_latticeOpen * (1.0f - m_skyClear));
        float ws = m_state == State::Playing ? WorldScale() : 1.0f;
        f.rainParams = XMFLOAT4(60.0f, 44.0f, 24.0f, ws);
        m_context->UpdateSubresource(m_frameCB.get(), 0, nullptr, &f, 0, 0);
        XMStoreFloat4x4(&m_viewProj, viewProj);
        m_eye = eye;
    }

    // ------------------------------------------------------------------ draw helpers

    void Game::DrawRaw(ID3D11Buffer* vb, ID3D11Buffer* ib, DXGI_FORMAT fmt, UINT start, UINT count, FXMMATRIX world,
                       XMFLOAT3 color, float emissive, int surface, float spec, float shininess, float alpha, XMFLOAT4 extra,
                       ID3D11ShaderResourceView* tex)
    {
        if (!vb || !ib || count == 0) return;
        ObjectConstants o{};
        XMStoreFloat4x4(&o.world, XMMatrixTranspose(world));
        o.tint = XMFLOAT4(color.x, color.y, color.z, emissive);
        o.material = XMFLOAT4(static_cast<float>(surface), spec, shininess, alpha);
        o.extra = extra;
        m_context->UpdateSubresource(m_objectCB.get(), 0, nullptr, &o, 0, 0);
        UINT stride = 32, offset = 0;
        m_context->IASetVertexBuffers(0, 1, &vb, &stride, &offset);
        m_context->IASetIndexBuffer(ib, fmt, 0);
        m_context->PSSetShaderResources(0, 1, &tex);
        m_context->DrawIndexed(count, start, 0);
    }

    void Game::DrawMesh(MeshKind mesh, FXMMATRIX world, XMFLOAT3 color, float emissive, int surface,
                        float spec, float shininess, float alpha, XMFLOAT4 extra)
    {
        Mesh const& m = m_meshes[static_cast<int>(mesh)];
        DrawRaw(m.vb.get(), m.ib.get(), DXGI_FORMAT_R16_UINT, 0, m.count, world, color, emissive, surface,
                spec, shininess, alpha, extra, m_whiteTex.get());
    }

    void Game::DrawPiece(Piece const& p, FXMMATRIX parent, float extraEmissive)
    {
        XMMATRIX w = XMMatrixScaling(p.scale.x, p.scale.y, p.scale.z) *
                     XMMatrixRotationRollPitchYaw(p.rot.x, p.rot.y, p.rot.z) *
                     XMMatrixTranslation(p.pos.x, p.pos.y, p.pos.z) * parent;
        DrawMesh(p.mesh, w, p.color, p.emissive + extraEmissive, p.surface, p.spec, p.shininess, p.alpha);
    }

    // A glowing beam between two points (a thin cylinder).
    void Game::DrawLine(XMFLOAT3 a, XMFLOAT3 b, float width, XMFLOAT3 color, float emissive)
    {
        XMVECTOR va = XMLoadFloat3(&a), vb = XMLoadFloat3(&b);
        XMVECTOR d = XMVectorSubtract(vb, va);
        float len = XMVectorGetX(XMVector3Length(d));
        if (len < 1e-4f) return;
        XMVECTOR dir = XMVectorScale(d, 1.0f / len);
        XMVECTOR yAxis = XMVectorSet(0, 1, 0, 0);
        XMVECTOR axis = XMVector3Cross(yAxis, dir);
        float axisLen = XMVectorGetX(XMVector3Length(axis));
        XMMATRIX rot = XMMatrixIdentity();
        if (axisLen > 1e-5f)
        {
            float angle = std::acos(std::clamp(XMVectorGetX(XMVector3Dot(yAxis, dir)), -1.0f, 1.0f));
            rot = XMMatrixRotationAxis(XMVectorScale(axis, 1.0f / axisLen), angle);
        }
        else if (XMVectorGetY(dir) < 0.0f)
        {
            rot = XMMatrixRotationX(XM_PI);
        }
        XMFLOAT3 mid = Lerp(a, b, 0.5f);
        XMMATRIX w = XMMatrixScaling(width, len, width) * rot * XMMatrixTranslation(mid.x, mid.y, mid.z);
        DrawMesh(MeshKind::Cylinder, w, color, emissive, SurfEmissive);
    }

    // ------------------------------------------------------------------ XiRo

    // XiRo's joints in model space (from Xi's XiRo.glb): knees, elbows and the waist.
    namespace
    {
        constexpr float KneeY = 0.46f, KneeBand = 0.05f;
        constexpr float ElbowY = 1.11f, ElbowBand = 0.05f;
        constexpr float WaistY = 1.02f, WaistBand = 0.07f;
    }

    void Game::DrawBent(int part, FXMMATRIX upper, CXMMATRIX lower, float jointY, float band, bool bendAbove, float veil, float clipAboveY)
    {
        BendConstants b{};
        XMStoreFloat4x4(&b.bendWorld, XMMatrixTranspose(lower));
        b.bend = XMFLOAT4(jointY, band, bendAbove ? -1.0f : 1.0f, 0.0f);
        m_context->UpdateSubresource(m_bendCB.get(), 0, nullptr, &b, 0, 0);
        ID3D11Buffer* cb = m_bendCB.get();
        m_context->VSSetConstantBuffers(3, 1, &cb);
        m_context->VSSetShader(m_sceneBendVS.get(), nullptr, 0);
        DrawRaw(m_robotVB.get(), m_robotIB.get(), DXGI_FORMAT_R32_UINT, m_robotParts[part].start, m_robotParts[part].count,
                upper, XMFLOAT3(1, 1, 1), 0.0f, SurfRobot, 0.9f, 70.0f, 1.0f, XMFLOAT4(0, veil, clipAboveY, 0), m_robotTex.get());
        m_context->VSSetShader(m_sceneVS.get(), nullptr, 0);
    }

    void Game::DrawRobot(bool shadowPass, bool firstPerson)
    {
        if (firstPerson && !m_robotLoaded) return;
        // A walk cycle with bending knees and elbows, a waist that leans and twists, and hips that bob.
        float amount = std::min(1.0f, m_moveAmount);
        float ph = m_walkPhase;
        float speed = std::sqrt(m_vel.x * m_vel.x + m_vel.z * m_vel.z);
        bool riding = m_onBike, flying = m_flying;
        float sprint = (riding || flying) ? 0.0f : std::clamp((speed - 4.6f) / 3.0f, 0.0f, 1.0f);
        float slash = m_slash >= 0.0f ? std::sin(XM_PI * m_slash) : 0.0f;
        float slashDir = m_slashSide == 0 ? 1.0f : -1.0f;
        bool air = !m_grounded && !m_grappling && !riding && !flying;
        float dodge = m_dodge >= 0.0f ? std::sin(XM_PI * m_dodge) : 0.0f;
        float breathe = std::sin(m_time * 1.7f) * 0.012f;

        // Hips: dip twice per stride, crouch in a dodge.
        float hipDrop = (0.035f + 0.02f * sprint) * amount * (0.5f + 0.5f * std::cos(2.0f * ph)) + 0.14f * dodge;
        XMMATRIX base = XMMatrixTranslation(0.0f, -hipDrop, 0.0f) * XMMatrixRotationY(XM_PI - m_yaw) * XMMatrixTranslation(m_pos.x, m_pos.y, m_pos.z);
        float glide = 0.0f;
        // In first person the body sits a little behind the eyes, so looking down shows the legs.
        if (firstPerson && !riding && !flying) base = XMMatrixTranslation(0.0f, 0.0f, -0.12f) * base;
        if (riding)
        {
            // Seated on the dirt bike, leaning with it.
            base = XMMatrixTranslation(0.0f, -0.02f, -0.12f) * XMMatrixRotationZ(m_bikeLean) * XMMatrixRotationY(XM_PI - m_bikeYaw) *
                   XMMatrixTranslation(m_pos.x, m_pos.y, m_pos.z);
        }
        else if (flying)
        {
            // Flying: the body tips forward into the direction of travel, like a jet.
            float along = m_vel.x * std::sin(m_yaw) - m_vel.z * std::cos(m_yaw);
            glide = std::clamp(along / 26.0f, -0.25f, 1.0f);
            base = XMMatrixTranslation(0.0f, -1.0f, 0.0f) * XMMatrixRotationX(1.15f * glide) * XMMatrixTranslation(0.0f, 1.0f, 0.0f) *
                   XMMatrixRotationY(XM_PI - m_yaw) * XMMatrixTranslation(m_pos.x, m_pos.y, m_pos.z);
        }

        // Waist: lean into a run, sit back in the air, twist through a slash, sway with the stride.
        float lean = 0.10f * amount + 0.16f * sprint + 0.25f * dodge - (air ? 0.12f : 0.0f) + breathe + 0.15f * slash;
        float twist = 0.12f * amount * std::sin(ph) + 0.45f * slashDir * (m_slash >= 0.0f ? (m_slash - 0.5f) * 2.0f : 0.0f);
        float sway = 0.04f * amount * std::sin(ph);
        if (riding) { lean = 0.32f + 0.15f * slash; twist = 0.3f * slashDir * (m_slash >= 0.0f ? (m_slash - 0.5f) * 2.0f : 0.0f); sway = -0.3f * m_bikeLean; }
        else if (flying) { lean = 0.08f + breathe; twist = 0.0f; sway = 0.0f; }
        float kick = m_kick >= 0.0f ? std::sin(XM_PI * m_kick) : 0.0f;
        lean -= 0.22f * kick;   // lean back into a high kick
        XMMATRIX torso = XMMatrixTranslation(0.0f, -WaistY, 0.0f) * XMMatrixRotationRollPitchYaw(lean, twist, sway) *
                         XMMatrixTranslation(0.0f, WaistY, 0.0f) * base;

        // Legs: hip swing and knee bend, offset half a stride.
        auto leg = [&](float phase, float& hip, float& knee)
        {
            hip = -0.55f * amount * std::sin(phase) * (1.0f + 0.35f * sprint);
            knee = amount * (0.15f + (0.85f + 0.4f * sprint) * std::max(0.0f, std::sin(phase + 1.3f)));
            knee += 0.5f * dodge + 0.12f;
            if (air) { hip = -0.55f; knee = 1.1f; }
        };
        float lHip, lKnee, rHip, rKnee;
        leg(ph, lHip, lKnee);
        leg(ph + XM_PI, rHip, rKnee);
        if (air) { rHip = -0.2f; rKnee = 0.6f; }

        // Arms: swing against the legs, elbows bent; the right arm slashes, the left fires the Shadowline.
        float lShoulder = m_grappling ? -2.6f : 0.6f * amount * std::sin(ph) * (1.0f + 0.5f * sprint);
        float lElbow = m_grappling ? -0.05f : -(0.35f + 0.5f * amount + 0.5f * sprint);
        float rShoulder = m_slash >= 0.0f ? -2.0f * slash : (-0.6f * amount * std::sin(ph) * (1.0f + 0.5f * sprint) - 0.2f);
        float rElbow = m_slash >= 0.0f ? -(1.1f - 0.9f * slash) : -(0.45f + 0.45f * amount + 0.5f * sprint);
        if (air && !m_grappling) { lShoulder = -0.9f; lElbow = -1.0f; }
        float armOutExtra = 0.0f;
        if (riding)
        {
            // Feet on the pegs, hands on the bars (the right hand leaves them to slash).
            lHip = rHip = -1.35f;
            lKnee = rKnee = 1.75f;
            lShoulder = -1.0f; lElbow = -0.55f;
            if (m_slash < 0.0f) { rShoulder = -1.0f; rElbow = -0.55f; }
            armOutExtra = 0.1f;
        }
        else if (flying)
        {
            // Legs together and trailing, arms swept back, a slow hover sway.
            float drift = 0.08f * std::sin(m_time * 2.0f);
            lHip = 0.08f + drift; rHip = 0.16f - drift;
            lKnee = 0.12f; rKnee = 0.3f;
            lShoulder = 0.3f + 0.5f * glide; lElbow = -0.15f;
            if (m_slash < 0.0f) { rShoulder = 0.3f + 0.5f * glide; rElbow = -0.15f; }
            armOutExtra = 0.18f;
        }

        auto limb = [&](int part, XMMATRIX parent, float swing, float sweep)
        {
            XMFLOAT3 const& p = m_pivots[part];
            return XMMatrixTranslation(-p.x, -p.y, -p.z) * XMMatrixRotationX(swing) * XMMatrixRotationZ(sweep) *
                   XMMatrixTranslation(p.x, p.y, p.z) * parent;
        };
        auto joint = [&](XMMATRIX upper, float jointY, float jointZ, float angle)
        {
            return XMMatrixTranslation(0.0f, -jointY, -jointZ) * XMMatrixRotationX(angle) * XMMatrixTranslation(0.0f, jointY, jointZ) * upper;
        };

        if (m_kick >= 0.0f)
        {
            // High front kick with the right leg: chamber, snap out to head height, chamber, down.
            float chamber = std::sin(2.0f * XM_PI * m_kick);
            rHip = rHip * (1.0f - kick) - 2.0f * kick;
            rKnee = rKnee * (1.0f - kick) + 1.25f * chamber * chamber + 0.08f;
            if (!riding) { lKnee = std::max(lKnee, 0.18f * kick); }
            if (m_slash < 0.0f) { lShoulder = lShoulder * (1.0f - kick) - 0.9f * kick; lElbow = lElbow * (1.0f - kick) - 1.4f * kick; }
        }
        XMMATRIX lLegUp = limb(PartLeftLeg, base, lHip, 0.0f), rLegUp = limb(PartRightLeg, base, rHip, 0.0f);
        float armOut = 0.06f + 0.08f * sprint + armOutExtra;
        XMMATRIX lArmUp = limb(PartLeftArm, torso, lShoulder, armOut), rArmUp = limb(PartRightArm, torso, rShoulder, -armOut);
        // 1.9: the elbows and knees measured on the model when it carries its rig.
        XMMATRIX lLegLow = RigLower(BoneShinL, lLegUp, lKnee, KneeY), rLegLow = RigLower(BoneShinR, rLegUp, rKnee, KneeY);
        XMMATRIX lArmLow = RigLower(BoneForearmL, lArmUp, lElbow, ElbowY), rArmLow = RigLower(BoneForearmR, rArmUp, rElbow, ElbowY);
        (void)joint;

        // 1.9: hands and feet. The right hand holds the tanto; the left is loose, a fist in a sprint or a kick,
        // open to fire the Shadowline; both grip the bars on the bike and lie flat in flight. Planted feet
        // stay flat and roll from heel to toe; in the air and in a kick the toes point.
        HandFootPose hf{};
        float lHipF = lHip, rHipF = rHip;
        for (int i = 0; i < 2; ++i)
        {
            hf.curl[i] = 0.15f + 0.1f * amount + 0.4f * sprint;
            hf.thumb[i] = 0.1f + 0.3f * sprint;
            hf.wrist[i] = 0.05f;
            float hip = i == 0 ? lHipF : rHipF, knee = i == 0 ? lKnee : rKnee;
            float fwd = amount * std::sin(ph + (i == 0 ? 0.0f : XM_PI));
            float push = std::max(0.0f, -fwd) * (0.4f + 0.25f * sprint);
            hf.ankle[i] = -0.9f * (hip + knee) - 0.3f * std::max(0.0f, fwd) + push;
            hf.toe[i] = -1.1f * push;
            if (air) { hf.ankle[i] = 0.4f; hf.toe[i] = 0.0f; hf.curl[i] = -0.15f; hf.thumb[i] = -0.1f; }
            if (flying) { hf.ankle[i] = 0.2f; hf.toe[i] = 0.0f; hf.curl[i] = -0.45f; hf.thumb[i] = -0.3f; hf.wrist[i] = -0.15f; }
            if (riding) { hf.ankle[i] = -0.7f * (hip + knee); hf.toe[i] = 0.0f; hf.curl[i] = 0.85f; hf.thumb[i] = 0.75f; hf.wrist[i] = 0.15f; }
        }
        hf.curl[1] = 0.95f; hf.thumb[1] = 0.85f; hf.wrist[1] = -0.35f * slash;            // the tanto
        if (m_grappling) { hf.curl[0] = -0.7f; hf.thumb[0] = -0.5f; hf.wrist[0] = -0.3f; }  // firing the Shadowline
        else if (m_kick >= 0.0f) { hf.curl[0] = hf.curl[0] * (1.0f - kick) + 0.9f * kick; hf.thumb[0] = hf.thumb[0] * (1.0f - kick) + 0.8f * kick; }
        if (m_kick >= 0.0f) { hf.ankle[1] = hf.ankle[1] * (1.0f - kick) + 0.55f * kick; hf.toe[1] *= 1.0f - kick; }

        XMMATRIX bones[RigBoneCount];
        bones[BonePelvis] = base; bones[BoneTorso] = torso;
        bones[BoneUpperArmL] = lArmUp; bones[BoneForearmL] = lArmLow; bones[BoneUpperArmR] = rArmUp; bones[BoneForearmR] = rArmLow;
        bones[BoneThighL] = lLegUp; bones[BoneShinL] = lLegLow; bones[BoneThighR] = rLegUp; bones[BoneShinR] = rLegLow;
        RigHandsFeet(hf, bones);

        float veil = shadowPass ? 0.0f : m_veil;
        if (m_robotLoaded && m_skinVB)
        {
            // First person: hips and legs only (the arms follow the camera, the chest and head would sit around the eyes).
            unsigned parts = firstPerson ? ((1u << PartBody) | (1u << PartLeftLeg) | (1u << PartRightLeg)) : 0x1Fu;
            DrawSkinned(bones, parts, veil, firstPerson ? 1.2f : 0.0f);
            if (firstPerson) return;
        }
        else if (m_robotLoaded)
        {
            // First person: hips and legs only (the arms follow the camera, the chest and head would sit around the eyes).
            DrawBent(PartBody, base, torso, WaistY, WaistBand, true, veil, firstPerson ? 1.2f : 0.0f);
            DrawBent(PartLeftLeg, lLegUp, lLegLow, KneeY, KneeBand, false, veil);
            DrawBent(PartRightLeg, rLegUp, rLegLow, KneeY, KneeBand, false, veil);
            if (firstPerson) return;
            DrawBent(PartLeftArm, lArmUp, lArmLow, ElbowY, ElbowBand, false, veil);
            DrawBent(PartRightArm, rArmUp, rArmLow, ElbowY, ElbowBand, false, veil);
        }
        else
        {
            DrawMesh(MeshKind::Cube, XMMatrixScaling(0.4f, 1.6f, 0.3f) * XMMatrixTranslation(0, 0.9f, 0) * base, XMFLOAT3(0.2f, 0.2f, 0.22f), 0.0f, SurfSolid, 0.8f, 60.0f);
        }
        if (m_swordLoaded)
        {
            // The tanto rides in the right hand, on the forearm.
            XMFLOAT3 hand = m_hands[1];
            XMMATRIX swordLocal = XMMatrixTranslation(0.0f, 0.12f, 0.0f) * XMMatrixRotationX(XMConvertToRadians(110.0f)) *
                                  XMMatrixTranslation(hand.x, hand.y + 0.07f, hand.z + 0.02f);
            XMMATRIX w = m_rigLoaded ? XMMatrixTranslation(0.0f, 0.12f, 0.0f) * XMMatrixRotationX(XMConvertToRadians(110.0f)) * RigGripRight(bones)
                                     : swordLocal * rArmLow;   // 1.9: in the right fist
            DrawRaw(m_swordVB.get(), m_swordIB.get(), DXGI_FORMAT_R32_UINT, m_swordParts[0].start, m_swordParts[0].count, w,
                    XMFLOAT3(0.8f, 0.86f, 0.95f), 0.3f + slash * 1.5f, SurfSolid, 1.0f, 140.0f, 1.0f, XMFLOAT4(0, 0, 0, 0), m_whiteTex.get());
            DrawRaw(m_swordVB.get(), m_swordIB.get(), DXGI_FORMAT_R32_UINT, m_swordParts[1].start, m_swordParts[1].count, w,
                    XMFLOAT3(0.08f, 0.08f, 0.09f), 0.0f, SurfSolid, 0.6f, 60.0f, 1.0f, XMFLOAT4(0, 0, 0, 0), m_whiteTex.get());
        }
        if (!shadowPass)
        {
            // The Lantern Core in the chest.
            XMFLOAT3 core = Lerp(XMFLOAT3(0.2f, 0.85f, 1.0f), XMFLOAT3(1.0f, 0.75f, 0.25f), m_overclockLook);
            DrawMesh(MeshKind::Sphere, XMMatrixScaling(0.09f, 0.09f, 0.05f) * XMMatrixTranslation(0, 1.3f, 0.165f) * torso, core, 3.0f + 8.0f * m_overclockLook, SurfEmissive);
        }
    }

    // XiRo's dirt bike: built out of hard light when he calls it, in his blue and gold, with glowing rims.
    void Game::DrawBike(bool shadowPass)
    {
        XMMATRIX w = XMMatrixRotationZ(m_bikeLean) * XMMatrixRotationY(XM_PI - m_bikeYaw) * XMMatrixTranslation(m_pos.x, m_pos.y, m_pos.z);
        const XMFLOAT3 metal(0.12f, 0.13f, 0.15f), blue(0.05f, 0.22f, 0.58f), gold(1.0f, 0.74f, 0.3f), rubber(0.03f, 0.03f, 0.035f);
        const XMFLOAT3 chrome(0.75f, 0.78f, 0.82f), glow(0.2f, 0.85f, 1.0f);

        // A tube between two points of the bike (along the cylinder's Y axis).
        auto tube = [&](XMFLOAT3 a, XMFLOAT3 b, float width, XMFLOAT3 col, float spec, float shininess)
        {
            XMVECTOR va = XMLoadFloat3(&a), vb = XMLoadFloat3(&b);
            XMVECTOR d = XMVectorSubtract(vb, va);
            float len = XMVectorGetX(XMVector3Length(d));
            if (len < 1e-4f) return;
            XMVECTOR dir = XMVectorScale(d, 1.0f / len);
            XMVECTOR axis = XMVector3Cross(XMVectorSet(0, 1, 0, 0), dir);
            XMMATRIX rot = XMMatrixIdentity();
            float axisLen = XMVectorGetX(XMVector3Length(axis));
            float c = XMVectorGetY(dir);
            if (axisLen > 1e-5f) rot = XMMatrixRotationAxis(XMVectorScale(axis, 1.0f / axisLen), std::acos(std::clamp(c, -1.0f, 1.0f)));
            else if (c < 0.0f) rot = XMMatrixRotationX(XM_PI);
            XMVECTOR mid = XMVectorScale(XMVectorAdd(va, vb), 0.5f);
            DrawMesh(MeshKind::Cylinder, XMMatrixScaling(width, len, width) * rot * XMMatrixTranslationFromVector(mid) * w, col, 0.0f, SurfSolid, spec, shininess);
        };
        auto box = [&](XMFLOAT3 size, XMFLOAT3 at, float pitch, XMFLOAT3 col, float emissive, float spec, float shininess)
        {
            DrawMesh(MeshKind::Cube, XMMatrixScaling(size.x, size.y, size.z) * XMMatrixRotationX(pitch) * XMMatrixTranslation(at.x, at.y, at.z) * w,
                     col, emissive, emissive > 0.0f ? SurfEmissive : SurfSolid, spec, shininess);
        };

        // Wheels: tyre, rim, a ring of light and spokes that turn with the ride.
        for (int i = 0; i < 2; ++i)
        {
            XMMATRIX axle = XMMatrixTranslation(0.0f, 0.33f, i == 0 ? -0.62f : 0.68f) * w;
            XMMATRIX side = XMMatrixRotationZ(XM_PIDIV2);
            DrawMesh(MeshKind::Cylinder, XMMatrixScaling(0.66f, 0.11f, 0.66f) * side * axle, rubber, 0.0f, SurfSolid, 0.1f, 8.0f);
            DrawMesh(MeshKind::Cylinder, XMMatrixScaling(0.5f, 0.12f, 0.5f) * side * axle, chrome, 0.0f, SurfSolid, 1.0f, 140.0f);
            if (!shadowPass) DrawMesh(MeshKind::Cylinder, XMMatrixScaling(0.44f, 0.125f, 0.44f) * side * axle, glow, 1.6f, SurfEmissive);
            for (int k = 0; k < 3; ++k)
                DrawMesh(MeshKind::Cube, XMMatrixScaling(0.02f, 0.42f, 0.03f) * XMMatrixRotationX(m_bikeWheel + k * XM_PI / 3.0f) * axle,
                         metal, 0.0f, SurfSolid, 0.9f, 90.0f);
            DrawMesh(MeshKind::Cylinder, XMMatrixScaling(0.09f, 0.16f, 0.09f) * side * axle, gold, 0.0f, SurfSolid, 1.0f, 120.0f);
        }

        // Frame, swingarm, shock and forks.
        for (float sx : { -0.07f, 0.07f }) tube(XMFLOAT3(sx, 0.33f, -0.62f), XMFLOAT3(sx, 0.48f, -0.05f), 0.05f, metal, 0.9f, 90.0f);
        tube(XMFLOAT3(0, 0.5f, -0.3f), XMFLOAT3(0, 0.82f, -0.1f), 0.06f, gold, 1.0f, 120.0f);
        tube(XMFLOAT3(0, 0.98f, 0.4f), XMFLOAT3(0, 0.86f, -0.05f), 0.06f, metal, 0.9f, 90.0f);
        tube(XMFLOAT3(0, 0.98f, 0.4f), XMFLOAT3(0, 0.42f, 0.12f), 0.06f, metal, 0.9f, 90.0f);
        tube(XMFLOAT3(0, 0.42f, 0.12f), XMFLOAT3(0, 0.48f, -0.08f), 0.06f, metal, 0.9f, 90.0f);
        for (float sx : { -0.08f, 0.08f })
        {
            tube(XMFLOAT3(sx, 0.33f, 0.68f), XMFLOAT3(sx, 1.02f, 0.42f), 0.045f, chrome, 1.0f, 140.0f);
            tube(XMFLOAT3(sx, 0.33f, 0.68f), XMFLOAT3(sx, 0.6f, 0.58f), 0.065f, gold, 1.0f, 120.0f);
        }

        // Bars and grips.
        tube(XMFLOAT3(0, 1.0f, 0.42f), XMFLOAT3(0, 1.08f, 0.4f), 0.04f, metal, 0.9f, 90.0f);
        tube(XMFLOAT3(-0.38f, 1.08f, 0.4f), XMFLOAT3(0.38f, 1.08f, 0.4f), 0.03f, metal, 0.9f, 90.0f);
        for (float sx : { -1.0f, 1.0f }) tube(XMFLOAT3(sx * 0.27f, 1.08f, 0.4f), XMFLOAT3(sx * 0.39f, 1.08f, 0.4f), 0.042f, rubber, 0.1f, 8.0f);

        // Engine and exhaust.
        box(XMFLOAT3(0.24f, 0.3f, 0.36f), XMFLOAT3(0, 0.5f, 0.06f), 0.0f, metal, 0.0f, 0.9f, 80.0f);
        box(XMFLOAT3(0.2f, 0.16f, 0.2f), XMFLOAT3(0, 0.68f, 0.16f), -0.3f, metal, 0.0f, 0.9f, 80.0f);
        tube(XMFLOAT3(0.13f, 0.45f, 0.25f), XMFLOAT3(0.16f, 0.7f, -0.1f), 0.055f, chrome, 1.0f, 140.0f);
        tube(XMFLOAT3(0.16f, 0.7f, -0.1f), XMFLOAT3(0.16f, 0.78f, -0.45f), 0.055f, chrome, 1.0f, 140.0f);
        tube(XMFLOAT3(0.165f, 0.76f, -0.35f), XMFLOAT3(0.17f, 0.81f, -0.78f), 0.1f, chrome, 1.0f, 140.0f);

        // Bodywork: tank with a light strip, seat, side panels, fenders, number plate and lights.
        box(XMFLOAT3(0.3f, 0.18f, 0.42f), XMFLOAT3(0, 0.92f, 0.2f), 0.15f, blue, 0.0f, 0.8f, 70.0f);
        if (!shadowPass) box(XMFLOAT3(0.31f, 0.025f, 0.3f), XMFLOAT3(0, 0.955f, 0.2f), 0.15f, glow, 2.0f, 0.0f, 0.0f);
        box(XMFLOAT3(0.24f, 0.08f, 0.62f), XMFLOAT3(0, 0.86f, -0.28f), -0.06f, rubber, 0.0f, 0.2f, 12.0f);
        box(XMFLOAT3(0.3f, 0.16f, 0.25f), XMFLOAT3(0, 0.76f, -0.3f), 0.0f, blue, 0.0f, 0.8f, 70.0f);
        box(XMFLOAT3(0.16f, 0.03f, 0.55f), XMFLOAT3(0, 0.86f, -0.72f), -0.25f, blue, 0.0f, 0.8f, 70.0f);
        box(XMFLOAT3(0.15f, 0.03f, 0.42f), XMFLOAT3(0, 0.74f, 0.78f), 0.15f, blue, 0.0f, 0.8f, 70.0f);
        box(XMFLOAT3(0.24f, 0.24f, 0.04f), XMFLOAT3(0, 1.0f, 0.56f), -0.35f, gold, 0.0f, 0.9f, 90.0f);
        for (float sx : { -0.17f, 0.17f }) box(XMFLOAT3(0.12f, 0.025f, 0.04f), XMFLOAT3(sx, 0.4f, 0.05f), 0.0f, metal, 0.0f, 0.9f, 80.0f);
        if (!shadowPass)
        {
            DrawMesh(MeshKind::Sphere, XMMatrixScaling(0.1f, 0.1f, 0.05f) * XMMatrixTranslation(0, 1.0f, 0.59f) * w, XMFLOAT3(1.0f, 0.95f, 0.85f), 4.0f, SurfEmissive);
            box(XMFLOAT3(0.1f, 0.04f, 0.03f), XMFLOAT3(0, 0.83f, -0.99f), 0.0f, XMFLOAT3(1.0f, 0.15f, 0.1f), 3.0f, 0.0f, 0.0f);
        }
    }

    // First person: XiRo's own arms and the Kinetic Tanto, attached to the camera, bending at the elbows.
    void Game::DrawArms()
    {
        if (!m_robotLoaded) return;
        XMVECTOR fwd = XMVector3Normalize(XMLoadFloat3(&m_camFwd));
        XMVECTOR right = XMVector3Normalize(XMVector3Cross(fwd, XMVectorSet(0, 1, 0, 0)));
        XMVECTOR up = XMVector3Cross(right, fwd);
        XMMATRIX camWorld;
        camWorld.r[0] = XMVectorSetW(right, 0.0f);
        camWorld.r[1] = XMVectorSetW(up, 0.0f);
        camWorld.r[2] = XMVectorSetW(XMVectorNegate(fwd), 0.0f);
        camWorld.r[3] = XMVectorSetW(XMLoadFloat3(&m_camPos), 1.0f);

        float bob = std::sin(m_walkPhase) * 0.02f * m_moveAmount;
        float s = m_slash >= 0.0f ? m_slash : -1.0f;
        float swing = s >= 0.0f ? std::sin(XM_PI * s) : 0.0f;

        auto arm = [&](int part, XMFLOAT3 shoulder, float pitch, float sweep)
        {
            XMFLOAT3 const& p = m_pivots[part];
            XMMATRIX local = XMMatrixTranslation(-p.x, -p.y, -p.z) * XMMatrixRotationX(pitch) * XMMatrixRotationY(sweep) *
                             XMMatrixTranslation(p.x, p.y, p.z) * XMMatrixRotationY(XM_PI) *
                             XMMatrixTranslation(shoulder.x + p.x, shoulder.y - p.y, shoulder.z + p.z);
            return local;
        };
        // 1.9: the elbow measured on the model, and the hands drawn with their fingers.
        bool skinned = m_skinVB && m_rigLoaded;
        XMMATRIX local[RigBoneCount];
        for (auto& m : local) m = XMMatrixIdentity();
        HandFootPose hf{};
        auto drawArm = [&](int part, XMMATRIX upper, XMMATRIX fore)
        {
            bool left = part == PartLeftArm;
            local[left ? BoneUpperArmL : BoneUpperArmR] = upper;
            local[left ? BoneForearmL : BoneForearmR] = fore;
            RigHandsFeet(hf, local);
            if (skinned)
            {
                XMMATRIX world[RigBoneCount];
                for (int i = 0; i < RigBoneCount; ++i) world[i] = local[i] * camWorld;
                DrawSkinned(world, 1u << part, m_veil);
            }
            else DrawBent(part, upper * camWorld, fore * camWorld, ElbowY, ElbowBand, false, m_veil);
        };

        // Right arm: holds the tanto; the elbow cocks back and snaps straight through a slash.
        float rPitch = -1.5f + bob;
        float rSweep = -0.12f;
        float rElbow = -0.45f + std::sin(m_walkPhase * 2.0f) * 0.04f * m_moveAmount;
        if (s >= 0.0f)
        {
            float dirSign = m_slashSide == 0 ? 1.0f : -1.0f;
            rSweep = dirSign * (-0.75f + 1.9f * s);
            rPitch = -1.6f - 0.3f * swing;
            rElbow = -0.95f * (1.0f - swing) - 0.05f;
        }
        XMFLOAT3 rShoulder(0.24f, -0.25f + bob, 0.32f);
        XMMATRIX rLocal = arm(PartRightArm, rShoulder, rPitch, rSweep);
        XMMATRIX rFore = RigLower(BoneForearmR, rLocal, rElbow, ElbowY);
        hf.curl[1] = 0.95f; hf.thumb[1] = 0.85f; hf.wrist[1] = -0.35f * swing;   // the tanto
        drawArm(PartRightArm, rLocal, rFore);

        if (m_swordLoaded)
        {
            XMVECTOR handLocal = skinned ? XMVector3TransformCoord(XMLoadFloat3(&m_rigGrip[1]), local[BoneHandR])
                                         : XMVector3TransformCoord(XMLoadFloat3(&m_hands[1]), rFore);
            XMFLOAT3 h;
            XMStoreFloat3(&h, handLocal);
            float bladeSweep = s >= 0.0f ? rSweep * 0.9f : 0.0f;
            XMMATRIX sword = XMMatrixTranslation(0.0f, 0.12f, 0.0f) * XMMatrixRotationX(-1.0f - 0.4f * swing) * XMMatrixRotationZ(0.35f) *
                             XMMatrixRotationY(bladeSweep) * XMMatrixTranslation(h.x, h.y, h.z) * camWorld;
            DrawRaw(m_swordVB.get(), m_swordIB.get(), DXGI_FORMAT_R32_UINT, m_swordParts[0].start, m_swordParts[0].count, sword,
                    XMFLOAT3(0.8f, 0.86f, 0.95f), 0.4f + swing * 2.5f, SurfSolid, 1.0f, 140.0f, 1.0f, XMFLOAT4(0, 0, 0, 0), m_whiteTex.get());
            DrawRaw(m_swordVB.get(), m_swordIB.get(), DXGI_FORMAT_R32_UINT, m_swordParts[1].start, m_swordParts[1].count, sword,
                    XMFLOAT3(0.08f, 0.08f, 0.09f), 0.0f, SurfSolid, 0.6f, 60.0f, 1.0f, XMFLOAT4(0, 0, 0, 0), m_whiteTex.get());
        }

        // Left arm: straight out to fire the Shadowline, raised and bent to scan, low and loose otherwise.
        float lPitch = m_grappling ? -1.9f : (m_scan > 0.5f ? -1.45f : -1.05f) - bob;
        float lSweep = m_grappling ? 0.05f : 0.3f;
        float lElbow = m_grappling ? -0.02f : (m_scan > 0.5f ? -0.9f : -0.55f);
        XMFLOAT3 lShoulder(-0.26f, -0.27f - bob, 0.34f);
        XMMATRIX lLocal = arm(PartLeftArm, lShoulder, lPitch, lSweep);
        XMMATRIX lFore = RigLower(BoneForearmL, lLocal, lElbow, ElbowY);
        // The left hand opens to fire the Shadowline, spreads to scan, and is loose otherwise.
        hf.curl[0] = m_grappling ? -0.7f : (m_scan > 0.5f ? -0.5f : 0.3f);
        hf.thumb[0] = m_grappling ? -0.5f : (m_scan > 0.5f ? -0.4f : 0.2f);
        hf.wrist[0] = m_grappling ? -0.3f : 0.0f;
        drawArm(PartLeftArm, lLocal, lFore);

        // Shadowline cable from the left wrist.
        if (m_grappling && m_anchorTarget >= 0)
        {
            XMVECTOR wrist = XMVector3TransformCoord(XMVector3TransformCoord(XMLoadFloat3(&m_hands[0]), lFore), camWorld);
            XMFLOAT3 w;
            XMStoreFloat3(&w, wrist);
            DrawLine(w, m_anchors[m_anchorTarget].pos, 0.03f, XMFLOAT3(0.4f, 0.9f, 1.0f), 4.0f);
        }
    }

    // ------------------------------------------------------------------ the Vesh

    void Game::DrawDrone(Drone const& d)
    {
        float charge = (d.state == DroneState::Windup || d.state == DroneState::SpitWindup) ? 1.0f : 0.0f;
        float shake = charge * 0.05f * std::sin(m_worldTime * 60.0f);
        XMMATRIX at = XMMatrixRotationY(d.phase * 0.6f) * XMMatrixTranslation(d.pos.x + shake, d.pos.y, d.pos.z);
        float pulse = d.phase * 0.7f;
        // Gelatinous body.
        DrawMesh(MeshKind::Sphere, XMMatrixScaling(1.1f, 0.95f, 1.1f) * at, VeshAmber, 0.3f + charge * 1.5f + d.hitFlash * 2.0f, SurfVesh, 0.9f, 90.0f, 0.95f, XMFLOAT4(pulse, 0, 0, 0));
        // Glowing core.
        DrawMesh(MeshKind::Sphere, XMMatrixScaling(0.35f, 0.35f, 0.35f) * at, XMFLOAT3(1.5f, 0.85f, 0.25f), 3.0f + charge * 5.0f, SurfEmissive);
        // Tendrils, swaying.
        for (int i = 0; i < 6; ++i)
        {
            float a = i * XM_2PI / 6.0f;
            float sway = std::sin(d.phase * 3.0f + i) * 0.3f;
            XMFLOAT3 top(d.pos.x + std::cos(a) * 0.35f, d.pos.y - 0.3f, d.pos.z + std::sin(a) * 0.35f);
            XMFLOAT3 tip(top.x + std::cos(a) * 0.3f + sway, top.y - 1.0f - 0.2f * std::sin(d.phase + i), top.z + std::sin(a) * 0.3f + sway * 0.5f);
            DrawLine(top, tip, 0.06f, XMFLOAT3(0.8f, 0.5f, 0.15f), 0.6f);
        }
        if (d.state == DroneState::Hanging)
            DrawLine(Add(d.pos, XMFLOAT3(0, 0.5f, 0)), XMFLOAT3(d.pos.x, d.cableTop, d.pos.z), 0.04f, XMFLOAT3(0.6f, 0.45f, 0.2f), 0.4f);
    }

    void Game::DrawVeshActors(bool shadowPass)
    {
        // Shell plates are drawn here in both passes; translucent tissue only in the colour pass.
        for (auto const& d : m_drones)
        {
            if (!d.alive) continue;
            XMMATRIX at = XMMatrixRotationY(d.phase * 0.6f) * XMMatrixTranslation(d.pos.x, d.pos.y, d.pos.z);
            for (int i = 0; i < 3; ++i)
            {
                XMMATRIX plate = XMMatrixScaling(0.9f, 0.25f, 0.6f) * XMMatrixRotationRollPitchYaw(0.5f, i * 2.09f, 0.3f) *
                                 XMMatrixTranslation(std::cos(i * 2.09f) * 0.2f, 0.45f, std::sin(i * 2.09f) * 0.2f) * at;
                DrawMesh(MeshKind::Sphere, plate, Shell, d.hitFlash, SurfSolid, 0.9f, 110.0f);
            }
            if (!shadowPass) DrawDrone(d);
        }

        // Cantor: hulking shell on short legs, its face a flower of petals around a glowing throat.
        if (m_cantor.alive)
        {
            Cantor const& c = m_cantor;
            XMMATRIX at = XMMatrixRotationY(XM_PI - c.yaw) * XMMatrixTranslation(c.pos.x, c.pos.y + c.y, c.pos.z);
            for (int i = 0; i < 4; ++i)
            {
                float lx = (i & 1) ? 1.4f : -1.4f, lz = (i & 2) ? 1.0f : -1.0f;
                DrawMesh(MeshKind::Cylinder, XMMatrixScaling(0.6f, 1.6f, 0.6f) * XMMatrixTranslation(lx, 0.8f, lz) * at, Shell, 0.0f, SurfSolid, 0.6f, 50.0f);
            }
            DrawMesh(MeshKind::Sphere, XMMatrixScaling(4.6f, 3.4f, 4.2f) * XMMatrixTranslation(0, 3.0f, -0.4f) * at, XMFLOAT3(0.28f, 0.2f, 0.13f), c.hitFlash, SurfSolid, 0.9f, 100.0f);
            for (int i = 0; i < 6; ++i)
            {
                XMMATRIX plate = XMMatrixScaling(2.2f, 0.5f, 1.6f) * XMMatrixRotationRollPitchYaw(0.6f, i * 1.05f, 0.2f) *
                                 XMMatrixTranslation(std::cos(i * 1.05f) * 1.2f, 4.4f, std::sin(i * 1.05f) * 1.2f - 0.4f) * at;
                DrawMesh(MeshKind::Sphere, plate, Shell, 0.0f, SurfSolid, 0.9f, 110.0f);
            }
            for (int i = 0; i < 5; ++i)
            {
                float a = i * XM_2PI / 5.0f;
                float open = c.open * 1.1f;
                XMMATRIX petal = XMMatrixScaling(0.5f, 1.6f, 0.25f) * XMMatrixTranslation(0, 0.8f, 0) *
                                 XMMatrixRotationX(-open) * XMMatrixRotationZ(a) * XMMatrixTranslation(0, 3.2f, 2.1f) * at;
                DrawMesh(MeshKind::Cube, petal, XMFLOAT3(0.5f, 0.3f, 0.2f), 0.2f * c.open, SurfSolid, 0.7f, 60.0f);
            }
            if (!shadowPass)
            {
                DrawMesh(MeshKind::Sphere, XMMatrixScaling(1.2f, 1.2f, 0.6f) * XMMatrixTranslation(0, 3.2f, 2.0f) * at, XMFLOAT3(1.5f, 0.8f, 0.2f), 1.0f + 6.0f * c.open, SurfEmissive);
                DrawMesh(MeshKind::Sphere, XMMatrixScaling(5.0f, 3.8f, 4.6f) * XMMatrixTranslation(0, 3.0f, -0.4f) * at, VeshAmber, 0.1f + c.hitFlash, SurfVesh, 0.9f, 80.0f, 0.55f, XMFLOAT4(m_worldTime * 0.3f, 0, 0, 0));
            }
        }

        // Sleepers walking to the harbour (holograms of light) and the threads in their necks.
        for (auto const& w : m_walkers)
        {
            float k = 1.0f - 0.45f * w.kneel;
            XMMATRIX at = XMMatrixRotationY(w.yaw * 0.1f) * XMMatrixTranslation(w.pos.x, w.pos.y, w.pos.z);
            XMFLOAT3 col = w.freed ? XMFLOAT3(1.0f, 0.85f, 0.65f) : XMFLOAT3(0.35f, 0.6f, 1.0f);
            float step = w.freed ? 0.0f : std::sin(w.phase * 4.0f) * 0.35f;
            if (shadowPass)
            {
                DrawMesh(MeshKind::Cylinder, XMMatrixScaling(0.5f, 1.0f * k, 0.32f) * XMMatrixTranslation(0, 1.15f * k, 0) * at, col, 0.0f, SurfSolid);
                continue;
            }
            DrawMesh(MeshKind::Cylinder, XMMatrixScaling(0.5f, 1.0f * k, 0.32f) * XMMatrixTranslation(0, 1.15f * k, 0) * at, col, 0.2f, SurfHologram, 0.3f, 24.0f, 1.0f);
            DrawMesh(MeshKind::Sphere, XMMatrixScaling(0.26f, 0.3f, 0.26f) * XMMatrixTranslation(0, 1.8f * k, 0) * at, col, 0.3f, SurfHologram, 0.3f, 24.0f, 1.0f);
            for (int l = -1; l <= 1; l += 2)
            {
                XMMATRIX leg = XMMatrixScaling(0.14f, 0.7f * k, 0.14f) * XMMatrixTranslation(0, -0.35f * k, 0) * XMMatrixRotationX(step * l) *
                               XMMatrixTranslation(l * 0.13f, 0.68f * k, 0) * at;
                DrawMesh(MeshKind::Cylinder, leg, col, 0.2f, SurfHologram, 0.3f, 24.0f, 1.0f);
            }
        }

        // Resonance Tower: a shaft of living tissue, and its pylons with grinding rings.
        if (m_chapter == 1)
        {
            bool dead = m_step >= 5;
            XMFLOAT3 b = m_towerBase;
            for (auto const& p : m_pylons)
            {
                float squash = 1.0f - 0.25f * p.clench;
                XMMATRIX at = XMMatrixTranslation(p.pos.x, p.pos.y, p.pos.z);
                DrawMesh(MeshKind::Cylinder, XMMatrixScaling(3.0f, 9.0f * squash, 3.0f) * XMMatrixTranslation(0, 4.5f * squash, 0) * at, XMFLOAT3(0.3f, 0.22f, 0.15f), 0.0f, SurfSolid, 0.8f, 70.0f);
                for (int r = 0; r < 3; ++r)
                {
                    float spin = m_worldTime * (0.8f + r * 0.3f) * (r % 2 ? -1.0f : 1.0f);
                    XMMATRIX ring = XMMatrixScaling(4.2f - r * 0.4f, 0.5f, 4.2f - r * 0.4f) * XMMatrixRotationY(spin) * XMMatrixTranslation(0, (2.0f + r * 2.6f) * squash, 0) * at;
                    DrawMesh(MeshKind::Cylinder, ring, Shell, 0.2f, SurfSolid, 0.9f, 100.0f);
                }
            }
            if (!shadowPass)
            {
                const XMFLOAT3 cols[4] = { {0.3f,0.5f,1.5f}, {0.3f,1.3f,0.9f}, {1.4f,1.0f,0.3f}, {1.5f,0.3f,0.9f} };
                for (auto const& p : m_pylons)
                {
                    XMFLOAT3 c = p.locked ? XMFLOAT3(1.6f, 1.1f, 0.4f) : cols[p.freq];
                    if (dead) c = XMFLOAT3(0.05f, 0.05f, 0.05f);
                    XMMATRIX at = XMMatrixTranslation(p.pos.x, p.pos.y, p.pos.z);
                    DrawMesh(MeshKind::Sphere, XMMatrixScaling(1.4f, 1.4f, 1.4f) * XMMatrixTranslation(0, 9.6f, 0) * at, c, 2.0f + 4.0f * p.pulse, SurfEmissive);
                    // The pitch as rings, plain under the Resonance Scan.
                    float vis = 0.15f + 0.85f * m_scan;
                    for (int r = 0; r <= p.freq; ++r)
                        DrawMesh(MeshKind::Cylinder, XMMatrixScaling(5.2f, 0.12f, 5.2f) * XMMatrixTranslation(0, 10.8f + r * 0.7f + 0.2f * std::sin(m_worldTime * 3.0f + r), 0) * at, c, 3.0f * vis, SurfEmissive);
                }
                XMFLOAT3 tissue = dead ? XMFLOAT3(0.12f, 0.1f, 0.08f) : VeshAmber;
                DrawMesh(MeshKind::Cylinder, XMMatrixScaling(6.0f, 70.0f, 6.0f) * XMMatrixTranslation(b.x, 35.0f, b.z), tissue, dead ? 0.0f : 0.3f, SurfVesh, 0.9f, 80.0f, 0.95f, XMFLOAT4(m_worldTime * 0.2f, 0, 0, 0));
                // Web threads from the tower top over the plaza.
                if (!dead)
                    for (int i = 0; i < 12; ++i)
                    {
                        float a = i * XM_2PI / 12.0f;
                        XMFLOAT3 end(b.x + std::cos(a) * 40.0f, 34.0f, b.z + std::sin(a) * 40.0f);
                        DrawLine(XMFLOAT3(b.x, 66.0f, b.z), end, 0.08f, XMFLOAT3(1.0f, 0.75f, 0.3f), 0.6f + 1.4f * m_scan);
                    }
            }
        }

        // Sovereign Omen.
        if (m_chapter == 2 && m_omen.phase >= 0 && m_omen.phase < 5)
        {
            Omen const& o = m_omen;
            XMFLOAT3 c = m_peakTop;
            float sway = std::sin(m_worldTime * 0.7f) * 0.8f;
            XMFLOAT3 body(c.x + sway, c.y + o.height, c.z);
            float fade = o.phase == 2 ? 0.15f : (o.phase == 4 ? std::max(0.0f, 1.0f - o.deathTime * 0.15f) : 1.0f);
            float shell = o.shell;
            XMMATRIX at = XMMatrixRotationY(m_worldTime * 0.1f) * XMMatrixTranslation(body.x, body.y, body.z);

            // Ribs of the cage.
            if (shell > 0.05f && fade > 0.2f)
            {
                for (int i = 0; i < 12; ++i)
                {
                    float a = i * XM_2PI / 12.0f;
                    XMMATRIX rib = XMMatrixScaling(0.7f * shell, 15.0f, 0.7f * shell) * XMMatrixRotationZ(0.35f) * XMMatrixRotationY(a) *
                                   XMMatrixTranslation(std::cos(a) * 6.0f, 0.0f, std::sin(a) * 6.0f) * at;
                    DrawMesh(MeshKind::Sphere, rib, XMFLOAT3(0.75f, 0.72f, 0.65f), o.hitFlash * 2.0f, SurfSolid, 0.8f, 80.0f);
                }
                DrawMesh(MeshKind::Cylinder, XMMatrixScaling(1.6f, 22.0f, 1.6f) * at, XMFLOAT3(0.7f, 0.66f, 0.6f), 0.0f, SurfSolid, 0.7f, 60.0f);
                for (int i = 0; i < 7; ++i)
                {
                    float a = i * XM_2PI / 7.0f;
                    XMMATRIX spike = XMMatrixScaling(1.2f, 6.0f, 1.2f) * XMMatrixRotationZ(-0.5f) * XMMatrixRotationY(-a) *
                                     XMMatrixTranslation(std::cos(a) * 3.5f, 12.5f, std::sin(a) * 3.5f) * at;
                    DrawMesh(MeshKind::Cone, spike, XMFLOAT3(0.8f, 0.75f, 0.68f), 0.0f, SurfSolid, 0.7f, 60.0f);
                }
            }
            // Arms reaching down, and a hand on the spire when the song falters or it grabs.
            bool handVisible = (o.phase == 1 && o.handDown > 0.0f) || o.grabWindup > 0.0f || o.grabbing;
            for (int side = -1; side <= 1; side += 2)
            {
                XMFLOAT3 shoulder = Add(body, XMFLOAT3(side * 6.5f, 5.0f, 0.0f));
                XMFLOAT3 handPos = Add(body, XMFLOAT3(side * 10.0f, -8.0f + std::sin(m_worldTime + side) * 2.0f, 3.0f));
                if (handVisible && side == 1)
                {
                    handPos = o.grabbing ? Add(m_pos, XMFLOAT3(0, 1.2f, 0)) : o.handPos;
                    if (o.grabWindup > 0.0f) handPos.y += o.grabWindup * 8.0f;
                }
                XMFLOAT3 elbow = Lerp(shoulder, handPos, 0.5f);
                elbow.x += side * 4.0f;
                elbow.y += 3.0f;
                DrawLine(shoulder, elbow, 1.4f, XMFLOAT3(0.72f, 0.68f, 0.62f), 0.0f);
                DrawLine(elbow, handPos, 1.1f, XMFLOAT3(0.72f, 0.68f, 0.62f), 0.0f);
                for (int f = 0; f < 12; ++f)
                {
                    float a = f * XM_2PI / 12.0f;
                    XMFLOAT3 tip = Add(handPos, XMFLOAT3(std::cos(a) * 2.2f, -1.2f - 0.4f * std::sin(m_worldTime * 4.0f + f), std::sin(a) * 2.2f));
                    DrawLine(handPos, tip, 0.25f, VeshAmber, 0.5f + (handVisible && side == 1 ? 1.5f : 0.0f));
                }
            }
            if (!shadowPass)
            {
                // Stained-glass panes between the ribs.
                if (shell > 0.05f)
                {
                    const XMFLOAT3 glass[3] = { {1.0f,0.35f,0.8f}, {1.0f,0.75f,0.25f}, {0.3f,0.85f,1.0f} };
                    for (int i = 0; i < 12; ++i)
                    {
                        float a = (i + 0.5f) * XM_2PI / 12.0f;
                        XMMATRIX pane = XMMatrixScaling(3.0f * shell, 12.0f * shell, 0.2f) * XMMatrixRotationZ(0.35f) * XMMatrixRotationY(-a + XM_PIDIV2) *
                                        XMMatrixTranslation(std::cos(a) * 5.8f, 0.0f, std::sin(a) * 5.8f) * at;
                        DrawMesh(MeshKind::Cube, pane, glass[i % 3], 1.2f + o.hitFlash * 2.0f, SurfHologram, 0.3f, 24.0f, 0.7f * fade);
                    }
                }
                // The heart in its translucent sac.
                float beat = 1.0f + 0.12f * std::pow(std::max(0.0f, std::sin(m_worldTime * 5.0f)), 6.0f);
                XMFLOAT3 hp = (o.phase == 3 && o.overclocked) ? XMFLOAT3(c.x, c.y + 3.2f + 0.5f * std::sin(m_worldTime), c.z) : body;
                if (o.phase == 3 && o.overclocked)
                {
                    XMFLOAT3 hb = hp;
                    DrawLine(body, hb, 0.9f, VeshAmber, 1.0f);
                }
                float heartSize = (o.phase == 3 && o.overclocked) ? 4.2f : 3.0f;
                XMMATRIX ht = XMMatrixScaling(heartSize * beat, heartSize * beat * 1.15f, heartSize * beat) * XMMatrixTranslation(hp.x, hp.y, hp.z);
                DrawMesh(MeshKind::Sphere, XMMatrixScaling(0.55f, 0.55f, 0.55f) * ht, XMFLOAT3(1.6f, 0.4f, 0.2f), 4.0f + o.hitFlash * 6.0f, SurfEmissive);
                DrawMesh(MeshKind::Sphere, ht, XMFLOAT3(1.0f, 0.55f, 0.3f), 0.4f, SurfVesh, 1.0f, 120.0f, 0.65f * std::max(0.3f, fade), XMFLOAT4(m_worldTime, 0, 0, 0));

                // Mirror Chorus.
                if (o.phase == 2)
                {
                    for (int i = 0; i < 5; ++i)
                    {
                        Mirror const& mr = o.mirrors[i];
                        if (!mr.alive) continue;
                        XMFLOAT3 mp(c.x + std::cos(mr.angle) * 9.0f, c.y, c.z + std::sin(mr.angle) * 9.0f);
                        XMMATRIX mat = XMMatrixRotationY(m_worldTime * 0.4f + i) * XMMatrixTranslation(mp.x, mp.y, mp.z);
                        bool isTrue = i == o.trueIndex;
                        float falter = isTrue && std::fmod(o.timer, 5.0f) < 0.6f ? 1.0f : 0.0f;
                        float goldGlow = isTrue ? m_scan * 3.0f + falter * 2.0f : 0.0f;
                        for (int r = 0; r < 8; ++r)
                        {
                            float a = r * XM_2PI / 8.0f;
                            XMMATRIX rib = XMMatrixScaling(0.25f, 5.0f, 0.25f) * XMMatrixRotationZ(0.3f) * XMMatrixRotationY(a) *
                                           XMMatrixTranslation(std::cos(a) * 1.6f, 2.6f, std::sin(a) * 1.6f) * mat;
                            DrawMesh(MeshKind::Sphere, rib, XMFLOAT3(0.75f, 0.85f, 0.95f), 0.3f + goldGlow * 0.3f, SurfHologram, 0.3f, 24.0f, 0.9f);
                        }
                        DrawMesh(MeshKind::Sphere, XMMatrixScaling(1.2f, 1.4f, 1.2f) * XMMatrixTranslation(0, 2.6f, 0) * mat,
                                 isTrue && goldGlow > 0.5f ? XMFLOAT3(1.6f, 1.0f, 0.3f) : XMFLOAT3(0.6f, 0.8f, 1.0f), 1.5f + goldGlow, SurfEmissive);
                    }
                }
                // Grab warning: a shadow on the deck where the hand will land.
                if (o.grabWindup > 0.0f)
                    DrawMesh(MeshKind::Cylinder, XMMatrixScaling(5.2f, 0.05f, 5.2f) * XMMatrixTranslation(o.handPos.x, c.y + 0.06f, o.handPos.z), XMFLOAT3(1.0f, 0.3f, 0.1f), 1.5f + 2.0f * std::sin(m_worldTime * 20.0f), SurfEmissive);
            }
        }
    }

    // ------------------------------------------------------------------ passes

    void Game::DrawOpaque(bool shadowPass, bool reflectionPass)
    {
        ID3D11Buffer* cbs[2] = { m_frameCB.get(), m_objectCB.get() };
        m_context->IASetInputLayout(m_sceneLayout.get());
        m_context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        m_context->VSSetShader(m_sceneVS.get(), nullptr, 0);
        m_context->VSSetConstantBuffers(0, 2, cbs);

        for (auto const& p : m_props)
        {
            if (shadowPass && !p.castShadow) continue;
            if (reflectionPass && p.surface == SurfWater) continue;
            DrawPiece(p, XMMatrixIdentity());
        }

        // City towers, one instanced draw.
        if (m_towerBuffer && !m_towers.empty())
        {
            Mesh const& cube = m_meshes[static_cast<int>(MeshKind::Cube)];
            ObjectConstants o{};
            XMStoreFloat4x4(&o.world, XMMatrixIdentity());
            o.tint = XMFLOAT4(1, 1, 1, 0);
            o.material = XMFLOAT4(static_cast<float>(SurfTower), 0.5f, 60.0f, 1.0f);
            m_context->UpdateSubresource(m_objectCB.get(), 0, nullptr, &o, 0, 0);
            ID3D11Buffer* vbs[2] = { cube.vb.get(), m_towerBuffer.get() };
            UINT strides[2] = { 32, sizeof(TowerInstance) };
            UINT offsets[2] = { 0, 0 };
            m_context->IASetInputLayout(m_instLayout.get());
            m_context->IASetVertexBuffers(0, 2, vbs, strides, offsets);
            m_context->IASetIndexBuffer(cube.ib.get(), DXGI_FORMAT_R16_UINT, 0);
            m_context->VSSetShader(m_sceneInstVS.get(), nullptr, 0);
            ID3D11ShaderResourceView* white = m_whiteTex.get();
            m_context->PSSetShaderResources(0, 1, &white);
            m_context->DrawIndexedInstanced(cube.count, static_cast<UINT>(m_towers.size()), 0, 0, 0);
            m_context->IASetInputLayout(m_sceneLayout.get());
            m_context->VSSetShader(m_sceneVS.get(), nullptr, 0);
        }

        // Broken shells and tendrils.
        for (auto const& d : m_debris)
        {
            if (shadowPass && d.surface == SurfVesh) continue;
            XMMATRIX w = XMMatrixScaling(d.scale.x, d.scale.y, d.scale.z) * XMMatrixRotationRollPitchYaw(d.rot.x, d.rot.y, d.rot.z) * XMMatrixTranslation(d.pos.x, d.pos.y, d.pos.z);
            if (d.surface == SurfVesh) continue;   // drawn with the see-through pass
            DrawMesh(d.mesh, w, d.color, d.emissive, d.surface, 0.9f, 100.0f);
        }

        bool showBody = shadowPass || reflectionPass || m_camBlend > 0.3f;
        if (showBody && m_state == State::Playing && m_veil < 0.5f) DrawRobot(shadowPass);
        else if (!showBody && m_state == State::Playing && m_veil < 0.5f) DrawRobot(false, true);   // first person: XiRo's own legs
        if (m_state == State::Playing && m_onBike && m_veil < 0.5f) DrawBike(shadowPass);
        DrawVeshActors(shadowPass);
    }

    void Game::DrawTransparent()
    {
        float bf[4] = { 0, 0, 0, 0 };
        m_context->OMSetBlendState(m_alphaBlend.get(), bf, 0xFFFFFFFF);
        m_context->OMSetDepthStencilState(m_depthReadOnly.get(), 0);

        // XiRo under Mirror Veil (third person).
        if (m_state == State::Playing && m_veil >= 0.5f && m_camBlend > 0.3f) DrawRobot(false);

        // Ichor pools.
        // (drawn with the particles below)

        // Glass and tissue props, far to near.
        std::vector<std::pair<float, Piece const*>> order;
        order.reserve(m_glass.size());
        for (auto const& p : m_glass)
            if (p.surface != SurfVolume) order.emplace_back(Len(Sub(p.pos, m_eye)), &p);
        std::sort(order.begin(), order.end(), [](auto const& a, auto const& b) { return a.first > b.first; });
        for (auto const& o : order) DrawPiece(*o.second, XMMatrixIdentity());

        for (auto const& d : m_debris)
        {
            if (d.surface != SurfVesh) continue;
            XMMATRIX w = XMMatrixScaling(d.scale.x, d.scale.y, d.scale.z) * XMMatrixRotationRollPitchYaw(d.rot.x, d.rot.y, d.rot.z) * XMMatrixTranslation(d.pos.x, d.pos.y, d.pos.z);
            DrawMesh(d.mesh, w, d.color, 0.4f, SurfVesh, 0.9f, 80.0f, 0.9f, XMFLOAT4(d.life, 0, 0, 0));
        }

        // Hazard pools.
        for (auto const& h : m_hazards)
            DrawMesh(MeshKind::Cylinder, XMMatrixScaling(h.radius * 2.0f, 0.06f, h.radius * 2.0f) * XMMatrixTranslation(h.pos.x, h.pos.y + 0.04f, h.pos.z),
                     h.color, 0.8f, SurfVesh, 1.0f, 120.0f, std::min(1.0f, h.life), XMFLOAT4(m_worldTime, 0, 0, 0));

        // Threads in the sleepers' necks: faint, plain under the Resonance Scan.
        for (auto const& w : m_walkers)
        {
            if (w.freed) continue;
            XMFLOAT3 head = Add(w.pos, XMFLOAT3(0, 1.75f, 0));
            DrawLine(head, XMFLOAT3(head.x + std::sin(m_worldTime + w.phase) * 0.6f, 34.0f, head.z), 0.03f + 0.04f * m_scan, XMFLOAT3(1.0f, 0.8f, 0.4f), 0.3f + 3.0f * m_scan);
        }

        m_context->OMSetBlendState(m_addBlend.get(), bf, 0xFFFFFFFF);

        // Light volumes.
        for (auto const& p : m_glass)
            if (p.surface == SurfVolume) DrawPiece(p, XMMatrixIdentity());
        // The Vesh lattice pouring light down from the projector when it is open.
        if (m_latticeOpen > 0.05f)
        {
            XMMATRIX shaft = XMMatrixScaling(70.0f * m_latticeOpen, 200.0f, 70.0f * m_latticeOpen) * XMMatrixTranslation(0, 98.0f, 0);
            DrawMesh(MeshKind::Cone, shaft, XMFLOAT3(1.0f, 0.7f, 0.3f), 0.05f * m_latticeOpen * (1.0f - m_skyClear), SurfVolume);
        }
        // Projectiles.
        for (auto const& p : m_projectiles)
        {
            if (p.kind == ProjKind::Lance)
            {
                // Telegraph: a ring where it will land, and the lance itself.
                float t = p.delay > 0.0f ? 1.0f - p.delay / 1.1f : 1.0f;
                DrawMesh(MeshKind::Cylinder, XMMatrixScaling(p.radius * 2.0f, 0.04f, p.radius * 2.0f) * XMMatrixTranslation(p.target.x, p.target.y + 0.08f, p.target.z),
                         XMFLOAT3(1.0f, 0.4f, 0.1f), 0.6f + 2.0f * t, SurfEmissive);
                XMFLOAT3 dir = Sub(p.target, p.pos);
                float l = Len(dir);
                XMFLOAT3 tail = l > 0.01f ? Sub(p.pos, Mul(dir, 5.0f / l)) : p.pos;
                DrawLine(tail, p.pos, 0.35f, XMFLOAT3(1.0f, 0.8f, 0.4f), 6.0f);
                if (m_foresight > 0.0f) DrawLine(p.pos, p.target, 0.06f, XMFLOAT3(0.3f, 0.9f, 1.0f), 4.0f);
            }
            else
            {
                XMFLOAT3 c = p.kind == ProjKind::Orb ? XMFLOAT3(0.6f, 0.85f, 1.0f) : XMFLOAT3(0.55f, 1.0f, 0.2f);
                DrawMesh(MeshKind::Sphere, XMMatrixScaling(0.4f, 0.4f, 0.4f) * XMMatrixTranslation(p.pos.x, p.pos.y, p.pos.z), c, 4.0f, SurfEmissive);
            }
        }

        // Foresight: each enemy's next moves painted as threads of light.
        if (m_foresight > 0.0f)
        {
            XMFLOAT3 chest = Add(m_pos, XMFLOAT3(0, 1.2f, 0));
            for (auto const& d : m_drones)
            {
                if (!d.alive || d.state == DroneState::Hanging) continue;
                XMFLOAT3 a = d.pos;
                XMFLOAT3 b = Add(Lerp(d.pos, chest, 0.35f), XMFLOAT3(0, 1.5f, 0));
                XMFLOAT3 c2 = d.state == DroneState::Lunge || d.state == DroneState::Windup ? d.lungeTarget : chest;
                XMFLOAT3 c3 = Add(c2, Mul(Sub(c2, a), 0.3f));
                DrawLine(a, b, 0.05f, XMFLOAT3(0.3f, 0.9f, 1.0f), 3.0f);
                DrawLine(b, c2, 0.05f, XMFLOAT3(0.5f, 1.0f, 0.9f), 3.0f);
                DrawLine(c2, c3, 0.05f, XMFLOAT3(1.0f, 0.6f, 0.2f), 3.0f);
            }
            if (m_cantor.alive && (m_cantor.state == 3 || m_cantor.state == 2))
            {
                XMFLOAT3 from = Add(m_cantor.pos, XMFLOAT3(0, 3.2f, 0));
                XMFLOAT3 to(from.x + std::sin(m_cantor.yaw) * 14.0f, 0.2f, from.z - std::cos(m_cantor.yaw) * 14.0f);
                DrawLine(from, to, 0.08f, XMFLOAT3(0.6f, 1.0f, 0.3f), 3.0f);
            }
        }

        // Shadowline anchor in view.
        if (m_state == State::Playing && m_anchorTarget >= 0 && !m_grappling)
        {
            XMFLOAT3 a = m_anchors[m_anchorTarget].pos;
            float pulse = 1.0f + 0.25f * std::sin(m_time * 8.0f);
            float s = 0.5f + Len(Sub(a, m_eye)) * 0.012f;
            DrawMesh(MeshKind::Sphere, XMMatrixScaling(s * pulse, s * pulse, s * pulse) * XMMatrixTranslation(a.x, a.y, a.z), XMFLOAT3(0.3f, 0.9f, 1.0f), 3.0f, SurfEmissive);
        }
        if (m_state == State::Playing && m_camBlend > 0.3f && m_grappling && m_anchorTarget >= 0)
            DrawLine(Add(m_pos, XMFLOAT3(0, 1.3f, 0)), m_anchors[m_anchorTarget].pos, 0.03f, XMFLOAT3(0.4f, 0.9f, 1.0f), 4.0f);

        // Clues under the visor.
        if (m_state == State::Playing && m_scan > 0.05f)
        {
            for (int i = 0; i < static_cast<int>(m_clues.size()); ++i)
            {
                auto const& c = m_clues[i];
                if (c.chapter != m_chapter) continue;
                float s = 0.6f + (i == m_clueTarget ? 0.3f * std::sin(m_time * 10.0f) : 0.0f);
                XMFLOAT3 col = c.found ? XMFLOAT3(0.3f, 1.0f, 0.5f) : XMFLOAT3(0.3f, 0.85f, 1.0f);
                DrawMesh(MeshKind::Sphere, XMMatrixScaling(s, s, s) * XMMatrixTranslation(c.pos.x, c.pos.y, c.pos.z), col, 2.5f * m_scan, SurfEmissive);
                DrawLine(c.pos, Add(c.pos, XMFLOAT3(0, 3.0f, 0)), 0.04f, col, 2.0f * m_scan);
            }
        }

        // Reconstruction: a ghost replay of the strand falling onto the ferry.
        if (m_reconstructing)
        {
            XMFLOAT3 top(m_ferryPos.x + 6.0f, 90.0f, m_ferryPos.z - 12.0f);
            XMFLOAT3 hull(m_ferryPos.x - 3.0f, m_ferryPos.y + 1.2f, m_ferryPos.z - 4.1f);
            float t = std::min(1.0f, m_reconT / 0.82f);
            XMFLOAT3 tip = Lerp(top, hull, t);
            tip.x += std::sin(m_reconT * 20.0f) * (1.0f - t) * 2.0f;
            DrawLine(top, tip, 0.18f, XMFLOAT3(1.0f, 0.75f, 0.3f), 4.0f);
            DrawMesh(MeshKind::Sphere, XMMatrixScaling(0.6f, 0.6f, 0.6f) * XMMatrixTranslation(tip.x, tip.y, tip.z), XMFLOAT3(1.0f, 0.8f, 0.3f), 6.0f, SurfEmissive);
            if (m_reconT > 0.82f)
            {
                float grow = std::min(1.0f, (m_reconT - 0.82f) * 8.0f);
                for (int i = 0; i < 6; ++i)
                {
                    XMFLOAT3 b(hull.x - 2.0f + i * 0.8f, hull.y - 0.4f + 0.3f * std::sin(i * 2.0f), hull.z - 0.1f);
                    float s = 0.5f * grow;
                    DrawMesh(MeshKind::Sphere, XMMatrixScaling(s, s, s * 0.5f) * XMMatrixTranslation(b.x, b.y, b.z), XMFLOAT3(1.0f, 0.6f, 0.15f), 3.0f, SurfEmissive);
                }
            }
        }

        m_context->OMSetBlendState(nullptr, bf, 0xFFFFFFFF);
        m_context->OMSetDepthStencilState(nullptr, 0);
    }

    void Game::DrawParticles()
    {
        m_gpuParticles.clear();
        auto push = [&](Particle const& p)
        {
            if (m_gpuParticles.size() >= m_particleCapacity) return;
            float a = p.fade ? std::clamp(p.life / std::max(0.001f, p.maxLife) * 1.5f, 0.0f, 1.0f) : 1.0f;
            ParticleGpu g;
            g.pos = p.pos;
            g.size = p.size;
            g.vel = p.vel;
            g.kind = static_cast<float>(p.kind);
            g.color = p.kind == PDecal || p.kind == PLarva || p.kind == PLantern ? p.color : XMFLOAT4(p.color.x, p.color.y, p.color.z, p.color.w * a);
            m_gpuParticles.push_back(g);
        };
        for (auto const& p : m_pools) push(p);
        for (auto const& p : m_particles) if (p.kind == PLarva) push(p);
        UINT alphaCount = static_cast<UINT>(m_gpuParticles.size());
        for (auto const& p : m_particles) if (p.kind != PLarva) push(p);
        UINT total = static_cast<UINT>(m_gpuParticles.size());
        if (total == 0) return;

        D3D11_MAPPED_SUBRESOURCE mapped{};
        if (FAILED(m_context->Map(m_particleBuffer.get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) return;
        memcpy(mapped.pData, m_gpuParticles.data(), total * sizeof(ParticleGpu));
        m_context->Unmap(m_particleBuffer.get(), 0);

        ID3D11Buffer* vb = m_particleBuffer.get();
        UINT stride = sizeof(ParticleGpu), offset = 0;
        m_context->IASetInputLayout(m_particleLayout.get());
        m_context->IASetVertexBuffers(0, 1, &vb, &stride, &offset);
        m_context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        m_context->VSSetShader(m_particleVS.get(), nullptr, 0);
        m_context->PSSetShader(m_particlePS.get(), nullptr, 0);
        float bf[4] = { 0, 0, 0, 0 };
        m_context->OMSetDepthStencilState(m_depthReadOnly.get(), 0);
        if (alphaCount > 0)
        {
            m_context->OMSetBlendState(m_alphaBlend.get(), bf, 0xFFFFFFFF);
            m_context->DrawInstanced(6, alphaCount, 0, 0);
        }
        if (total > alphaCount)
        {
            m_context->OMSetBlendState(m_addBlend.get(), bf, 0xFFFFFFFF);
            m_context->DrawInstanced(6, total - alphaCount, 0, alphaCount);
        }
        m_context->OMSetBlendState(nullptr, bf, 0xFFFFFFFF);
        m_context->OMSetDepthStencilState(nullptr, 0);
        m_context->IASetInputLayout(m_sceneLayout.get());
        m_context->VSSetShader(m_sceneVS.get(), nullptr, 0);
        m_context->PSSetShader(m_scenePS.get(), nullptr, 0);
    }

    void Game::DrawRain()
    {
        if (m_wetness < 0.05f) return;
        UINT count = static_cast<UINT>(m_rainCount * m_wetness);
        m_context->IASetInputLayout(nullptr);
        m_context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        m_context->VSSetShader(m_rainVS.get(), nullptr, 0);
        m_context->PSSetShader(m_rainPS.get(), nullptr, 0);
        float bf[4] = { 0, 0, 0, 0 };
        m_context->OMSetBlendState(m_addBlend.get(), bf, 0xFFFFFFFF);
        m_context->OMSetDepthStencilState(m_depthReadOnly.get(), 0);
        m_context->DrawInstanced(6, count, 0, 0);
        m_context->OMSetBlendState(nullptr, bf, 0xFFFFFFFF);
        m_context->OMSetDepthStencilState(nullptr, 0);
        m_context->IASetInputLayout(m_sceneLayout.get());
        m_context->VSSetShader(m_sceneVS.get(), nullptr, 0);
        m_context->PSSetShader(m_scenePS.get(), nullptr, 0);
    }

    void Game::DrawScene(bool shadowPass, bool reflectionPass)
    {
        if (!shadowPass)
        {
            // Sky dome around the eye, behind everything.
            m_context->OMSetDepthStencilState(m_depthOff.get(), 0);
            ID3D11Buffer* cbs[2] = { m_frameCB.get(), m_objectCB.get() };
            m_context->IASetInputLayout(m_sceneLayout.get());
            m_context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
            m_context->VSSetShader(m_sceneVS.get(), nullptr, 0);
            m_context->VSSetConstantBuffers(0, 2, cbs);
            DrawMesh(MeshKind::Sphere, XMMatrixScaling(2400.0f, 2400.0f, 2400.0f) * XMMatrixTranslation(m_eye.x, m_eye.y, m_eye.z), XMFLOAT3(1, 1, 1), 0.0f, SurfSky);
            m_context->OMSetDepthStencilState(nullptr, 0);
        }
        DrawOpaque(shadowPass, reflectionPass);
    }

    void Game::RenderShadows()
    {
        // Orthographic shadow map from the projector light, centred on XiRo (or the camera
        // in cut scenes) and snapped to whole texels so edges do not shimmer.
        XMFLOAT3 focus = m_state == State::Playing ? m_pos : Add(m_camPos, Mul(m_camFwd, 40.0f));
        float extent = m_tier == Tier::SeriesX ? 95.0f : 80.0f;
        XMVECTOR l = XMVector3Normalize(XMLoadFloat3(&LightToward));
        XMMATRIX view = XMMatrixLookToRH(XMVectorZero(), XMVectorNegate(l), XMVectorSet(0, 0, -1, 0));
        XMVECTOR f = XMVector3TransformCoord(XMLoadFloat3(&focus), view);
        float texel = extent * 2.0f / static_cast<float>(m_shadowSize);
        float fx = std::floor(XMVectorGetX(f) / texel) * texel;
        float fy = std::floor(XMVectorGetY(f) / texel) * texel;
        float fz = XMVectorGetZ(f);
        XMMATRIX proj = XMMatrixOrthographicOffCenterRH(fx - extent, fx + extent, fy - extent, fy + extent, -(fz + 400.0f), 250.0f - fz);
        XMMATRIX vp = view * proj;
        XMStoreFloat4x4(&m_shadowViewProj, vp);

        ID3D11ShaderResourceView* nullSrv[3] = { nullptr, nullptr, nullptr };
        m_context->PSSetShaderResources(0, 3, nullSrv);
        m_context->OMSetRenderTargets(0, nullptr, m_shadowDsv.get());
        m_context->ClearDepthStencilView(m_shadowDsv.get(), D3D11_CLEAR_DEPTH, 1.0f, 0);
        D3D11_VIEWPORT vpt{ 0, 0, static_cast<float>(m_shadowSize), static_cast<float>(m_shadowSize), 0, 1 };
        m_context->RSSetViewports(1, &vpt);
        m_context->RSSetState(m_rasterShadow.get());
        SetFrameConstants(vp, focus, false);
        m_context->PSSetShader(nullptr, nullptr, 0);
        DrawScene(true, false);
        m_context->RSSetState(m_rasterNoCull.get());
        m_context->PSSetShader(m_scenePS.get(), nullptr, 0);
    }

    void Game::RenderReflection()
    {
        // The city mirrored in the harbour (and the puddles), at half resolution.
        float aspect = static_cast<float>(m_width) / static_cast<float>(m_height);
        RenderReflectionWith(ViewMatrix(0.0f), ProjMatrix(aspect, 0.0f), m_camPos);
    }

    // The reflection is drawn for one camera (the screen's, or the headset's centre) and looked up
    // through the same camera, so it lines up for any picture drawn near it.
    void Game::RenderReflectionWith(FXMMATRIX view, CXMMATRIX proj, XMFLOAT3 eyePos)
    {
        XMStoreFloat4x4(&m_centreViewProj, view * proj);
        if (!m_reflections)
        {
            float clear[4] = { 0.05f, 0.05f, 0.08f, 1.0f };
            m_context->ClearRenderTargetView(m_reflRtv.get(), clear);
            return;
        }
        XMMATRIX mirror = XMMatrixReflect(XMVectorSet(0, 1, 0, -WaterY));
        XMFLOAT3 eye = eyePos;
        eye.y = 2.0f * WaterY - eye.y;

        ID3D11ShaderResourceView* nullSrv[3] = { nullptr, nullptr, nullptr };
        m_context->PSSetShaderResources(0, 3, nullSrv);
        ID3D11RenderTargetView* rtv = m_reflRtv.get();
        m_context->OMSetRenderTargets(1, &rtv, m_reflDsv.get());
        float clear[4] = { 0.03f, 0.035f, 0.06f, 1.0f };
        m_context->ClearRenderTargetView(rtv, clear);
        m_context->ClearDepthStencilView(m_reflDsv.get(), D3D11_CLEAR_DEPTH, 1.0f, 0);
        D3D11_VIEWPORT vpt{ 0, 0, static_cast<float>(m_reflW), static_cast<float>(m_reflH), 0, 1 };
        m_context->RSSetViewports(1, &vpt);
        SetFrameConstants(mirror * view * proj, eye, true);
        ID3D11ShaderResourceView* srvs[3] = { m_whiteTex.get(), m_whiteTex.get(), m_shadowSrv.get() };
        m_context->PSSetShaderResources(0, 3, srvs);
        DrawScene(false, true);
        m_context->PSSetShaderResources(0, 3, nullSrv);
    }

    void Game::DrawEye(D3D11_VIEWPORT const& vp, float eye, float aspect)
    {
        float offset = 0.5f * m_eyeSeparation * eye;
        XMMATRIX view = ViewMatrix(offset);
        XMMATRIX proj = ProjMatrix(aspect, offset);
        XMVECTOR fwd = XMVector3Normalize(XMLoadFloat3(&m_camFwd));
        XMVECTOR right = XMVector3Normalize(XMVector3Cross(fwd, XMVectorSet(0, 1, 0, 0)));
        XMFLOAT3 eyePos;
        XMStoreFloat3(&eyePos, XMVectorAdd(XMLoadFloat3(&m_camPos), XMVectorScale(right, offset)));
        DrawEyeWith(vp, view, proj, eyePos);
    }

    // One eye's picture of the world, from any camera (the screen's or a headset eye's).
    void Game::DrawEyeWith(D3D11_VIEWPORT const& vp, FXMMATRIX view, CXMMATRIX proj, XMFLOAT3 eyePos)
    {
        // The world uses depth 0.02..1; XiRo's hands use 0..0.02 so they never sink into walls.
        D3D11_VIEWPORT world = vp;
        world.MinDepth = 0.02f;
        world.MaxDepth = 1.0f;
        m_context->RSSetViewports(1, &world);
        SetFrameConstants(view * proj, eyePos, false);

        ID3D11ShaderResourceView* srvs[3] = { m_whiteTex.get(), m_reflSrv.get(), m_shadowSrv.get() };
        m_context->PSSetShaderResources(0, 3, srvs);
        ID3D11SamplerState* samplers[2] = { m_linearWrap.get(), m_shadowCmp.get() };
        m_context->PSSetSamplers(0, 2, samplers);
        ID3D11Buffer* cbs[2] = { m_frameCB.get(), m_objectCB.get() };
        m_context->PSSetConstantBuffers(0, 2, cbs);
        m_context->PSSetShader(m_scenePS.get(), nullptr, 0);

        DrawScene(false, false);
        DrawTransparent();
        DrawParticles();
        DrawRain();

        if (m_state == State::Playing && m_camBlend < 0.3f)
        {
            D3D11_VIEWPORT hands = vp;
            hands.MinDepth = 0.0f;
            hands.MaxDepth = 0.02f;
            m_context->RSSetViewports(1, &hands);
            m_context->PSSetShaderResources(0, 3, srvs);
            if (m_veil >= 0.5f)
            {
                float bf[4] = { 0, 0, 0, 0 };
                m_context->OMSetBlendState(m_alphaBlend.get(), bf, 0xFFFFFFFF);
                DrawArms();
                m_context->OMSetBlendState(nullptr, bf, 0xFFFFFFFF);
            }
            else DrawArms();
        }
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
        // Bright pass at half resolution.
        PostConstants pc{};
        pc.a = XMFLOAT4(1.0f / srcTexW, 1.0f / srcTexH, 0, 0);
        pc.b = XMFLOAT4(1.1f, 0.6f, uvx, 1.0f);
        pc.c = XMFLOAT4(uvy, 0, 0, 0);
        PostPass(m_bloomRtv[0].get(), m_bloomW[0], m_bloomH[0], src, pc, m_bloomPS.get());
        // Blur at half resolution.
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
        // Down to quarter resolution and blur twice for the wide glow.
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
        auto pass = [&](ID3D11RenderTargetView* target, UINT w, UINT h, ID3D11ShaderResourceView* src, PostConstants const& pc, ID3D11PixelShader* ps)
        {
            PostPass(target, w, h, src, pc, ps);
        };

        float uvx = static_cast<float>(m_renderW) / static_cast<float>(m_maxW);
        float uvy = static_cast<float>(m_renderH) / static_cast<float>(m_maxH);
        RenderBloom(m_hdrSrv.get(), static_cast<float>(m_maxW), static_cast<float>(m_maxH), uvx, uvy);

        // Ambient occlusion from the depth buffer (not on the oldest consoles).
        bool ao = m_tier != Tier::One && m_depthSrv && m_aoRtv;
        if (ao)
        {
            PostConstants a{};
            a.a = XMFLOAT4(static_cast<float>(m_renderW), static_cast<float>(m_renderH), 1.0f / m_renderW, 1.0f / m_renderH);
            float aspect = static_cast<float>(m_width) / static_cast<float>(m_height);
            float tanY = std::tan(FovY * 0.5f);
            a.b = XMFLOAT4(NearZ, FarZ, tanY * aspect, tanY);
            a.c = XMFLOAT4(0.9f, 1.6f, m_time, static_cast<float>(m_mode));
            pass(m_aoRtv.get(), m_aoW, m_aoH, m_depthSrv.get(), a, m_aoPS.get());
        }

        // Composite (tone map and grade) into the image that edge smoothing reads.
        m_context->PSSetShaderResources(0, 4, nullSrv);
        ID3D11RenderTargetView* ldr = m_ldrRtv.get();
        m_context->OMSetRenderTargets(1, &ldr, nullptr);
        D3D11_VIEWPORT v{ 0, 0, static_cast<float>(m_width), static_cast<float>(m_height), 0, 1 };
        m_context->RSSetViewports(1, &v);
        PostConstants c{};
        c.a = XMFLOAT4(uvx, uvy, static_cast<float>(m_mode), m_time);
        float scan = m_state == State::Playing ? m_scan : 0.0f;
        c.b = XMFLOAT4(m_foresightLook, m_state == State::Playing ? m_veil : 0.0f, m_overclockLook, scan);
        bool dim = m_state == State::Title || m_state == State::Paused || m_state == State::Interlude || m_state == State::Choice || m_state == State::Credits || m_state == State::Settings;
        c.c = XMFLOAT4(1.15f + 0.3f * m_skyClear, 0.9f, std::clamp(m_fade, 0.0f, 1.0f), m_damageFlash);
        c.d = XMFLOAT4(m_lightning, 0.0025f, 0.025f, dim ? 1.0f : 0.0f);

        // Light shafts from the projector light (and the open sky behind it), where it is on screen.
        c.e = XMFLOAT4(0.5f, 0.0f, 0.0f, 0.0f);
        {
            XMVECTOR l = XMVector3Normalize(XMLoadFloat3(&LightToward));
            XMVECTOR src = XMVectorAdd(XMLoadFloat3(&m_camPos), XMVectorScale(l, 800.0f));
            XMVECTOR clip = XMVector4Transform(XMVectorSetW(src, 1.0f), XMLoadFloat4x4(&m_centreViewProj));
            float cw = XMVectorGetW(clip);
            if (cw > 0.01f && m_state != State::Title)
            {
                float sx = XMVectorGetX(clip) / cw, sy = XMVectorGetY(clip) / cw;
                float edge = std::max(std::fabs(sx), std::fabs(sy));
                float onScreen = std::clamp(1.0f - (edge - 0.9f) * 2.0f, 0.0f, 1.0f);
                float strength = (0.55f + 0.5f * m_latticeOpen + 0.4f * m_lightning) * onScreen * (m_reduceFlashes ? 0.6f : 1.0f);
                c.e = XMFLOAT4(sx * 0.5f + 0.5f, -sy * 0.5f + 0.5f, strength, onScreen > 0.0f ? 1.0f : 0.0f);
            }
        }
        c.f = XMFLOAT4(ao ? 0.85f : 0.0f, 1.0f / m_aoW, 1.0f / m_aoH, ao ? 1.0f : 0.0f);
        m_context->UpdateSubresource(m_postCB.get(), 0, nullptr, &c, 0, 0);
        m_context->PSSetShader(m_compositePS.get(), nullptr, 0);
        ID3D11ShaderResourceView* srvs[4] = { m_hdrSrv.get(), m_bloomSrv[0].get(), m_bloomSrv[2].get(), ao ? m_aoSrv.get() : m_whiteTex.get() };
        m_context->PSSetShaderResources(0, 4, srvs);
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
        UpdateTowerBuffer();
        BeginGpuTimer();
        GatherLights();

        ID3D11SamplerState* samplers[2] = { m_linearWrap.get(), m_shadowCmp.get() };
        m_context->PSSetSamplers(0, 2, samplers);
        ID3D11Buffer* cbs[2] = { m_frameCB.get(), m_objectCB.get() };
        m_context->VSSetConstantBuffers(0, 2, cbs);
        m_context->PSSetConstantBuffers(0, 2, cbs);
        m_context->RSSetState(m_rasterNoCull.get());

        RenderShadows();

        // PC headset (1.8): when it wants a picture, both eyes go to the headset, the monitor shows
        // the left eye (for streaming) with the HUD, and the HUD also floats in front of you.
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

        RenderReflection();

        ID3D11RenderTargetView* hdr = m_hdrRtv.get();
        m_context->OMSetRenderTargets(1, &hdr, m_depthDsv.get());
        float clear[4] = { 0.02f, 0.025f, 0.05f, 1.0f };
        m_context->ClearRenderTargetView(hdr, clear);
        m_context->ClearDepthStencilView(m_depthDsv.get(), D3D11_CLEAR_DEPTH | D3D11_CLEAR_STENCIL, 1.0f, 0);

        float w = static_cast<float>(m_renderW), h = static_cast<float>(m_renderH);
        float aspect = static_cast<float>(m_width) / static_cast<float>(m_height);
        switch (m_mode)
        {
        case StereoMode::Mono:
            DrawEye({ 0, 0, w, h, 0, 1 }, 0.0f, aspect);
            break;
        case StereoMode::SideBySide:
            DrawEye({ 0, 0, w * 0.5f, h, 0, 1 }, -1.0f, aspect);
            DrawEye({ w * 0.5f, 0, w * 0.5f, h, 0, 1 }, 1.0f, aspect);
            break;
        case StereoMode::TopBottom:
            DrawEye({ 0, 0, w, h * 0.5f, 0, 1 }, -1.0f, aspect);
            DrawEye({ 0, h * 0.5f, w, h * 0.5f, 0, 1 }, 1.0f, aspect);
            break;
        }

        RenderPost();
        EndGpuTimer();
        DrawHud();
    }
}

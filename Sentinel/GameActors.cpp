// XiRo: Sentinel - drawing XiRo's weapons, the machines, shots, targets and the lights they give.
// Every machine and weapon has a placeholder built from boxes, spheres and cylinders; when Xi's
// Tripo model for it is in Sentinel/Models (converted at build time), that model is drawn instead.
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
    float LenXZ(XMFLOAT3 a) { return std::sqrt(a.x * a.x + a.z * a.z); }
    XMFLOAT3 Lerp(XMFLOAT3 a, XMFLOAT3 b, float t) { return XMFLOAT3(a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t); }

    const XMFLOAT3 Gunmetal(0.08f, 0.085f, 0.1f);
    const XMFLOAT3 Steel(0.5f, 0.53f, 0.58f);
    const XMFLOAT3 Hazard(1.0f, 0.55f, 0.1f);
    const XMFLOAT3 EyeRed(1.0f, 0.12f, 0.06f);
    const XMFLOAT3 Cyan(0.25f, 0.85f, 1.0f);

    // XiRo's joints (from Xi's XiRo.glb).
    constexpr float ElbowY = 1.11f, ElbowBand = 0.05f;
}

namespace Sentinel
{
    // ------------------------------------------------------------------ lights

    void Game::GatherLights()
    {
        m_lights.clear();
        auto add = [&](XMFLOAT3 p, float r, XMFLOAT3 c) { m_lights.push_back({ p, r, c }); };

        if (m_state == State::Playing)
        {
            // XiRo's core, and the muzzle flash.
            add(Add(m_pos, XMFLOAT3(0, 1.3f, 0)), 4.0f, XMFLOAT3(0.1f, 0.6f, 0.8f));
            if (m_muzzle > 0.05f)
            {
                XMFLOAT3 c = m_weapon == Weapon::Blaster ? XMFLOAT3(0.6f, 1.6f, 2.2f) : XMFLOAT3(0.9f, 2.0f, 1.4f);
                add(MuzzlePosition(), 7.0f, Mul(c, m_muzzle));
            }
        }
        // The spire's rings light the plaza.
        add(Add(m_spire, XMFLOAT3(0, 8.0f, 0)), 24.0f, XMFLOAT3(0.2f, 0.9f, 1.2f));
        for (auto const& e : m_enemies)
        {
            if (!e.alive) continue;
            float k = 0.6f + 2.5f * e.charge;
            if (e.kind == EnemyKind::Warden) add(Add(e.pos, XMFLOAT3(0, 5.0f, 2.0f)), 16.0f, XMFLOAT3(1.5f * k, 0.4f * k + 1.2f * e.coreOpen, 0.2f * k));
            else add(EnemyCentre(e), e.kind == EnemyKind::Crusher ? 7.0f : 5.0f, XMFLOAT3(1.2f * k, 0.18f * k, 0.08f * k));
        }
        for (auto const& b : m_bolts)
            add(b.pos, b.kind == BoltKind::Missile ? 6.0f : 4.0f, b.deflected ? XMFLOAT3(0.3f, 1.0f, 1.4f) : XMFLOAT3(1.8f, 0.35f, 0.15f));
        // Fireballs.
        for (auto const& p : m_particles)
            if (p.kind == PGlow && p.size > 2.0f && p.life > 0.0f) add(p.pos, p.size * 4.0f, XMFLOAT3(p.color.x, p.color.y, p.color.z));
        for (auto const& r : m_relays)
            if (r.alive) add(Add(r.pos, XMFLOAT3(0, 5.0f, 0)), 14.0f, XMFLOAT3(1.4f, 0.2f, 1.1f));
        if (m_hasMarker && m_state == State::Playing) add(m_marker, 8.0f, XMFLOAT3(1.4f, 1.0f, 0.4f));
        for (auto const& l : m_lamps) add(l, 15.0f, XMFLOAT3(1.4f, 1.0f, 0.65f));

        XMFLOAT3 cam = m_camPos;
        std::sort(m_lights.begin(), m_lights.end(), [&](PointLight const& a, PointLight const& b)
        {
            float da = Len(Sub(a.pos, cam)) - a.radius, db = Len(Sub(b.pos, cam)) - b.radius;
            return da < db;
        });
        if (m_lights.size() > 8) m_lights.resize(8);
    }

    // ------------------------------------------------------------------ XiRo's weapons

    void Game::DrawWeapon(Weapon w, FXMMATRIX grip, float glow)
    {
        ModelKind kinds[4] = { ModelKind::ArmBlaster, ModelKind::EnergyRifle, ModelKind::Sword, ModelKind::NinjaStar };
        ModelKind kind = kinds[static_cast<int>(w)];
        const float lengths[4] = { 0.5f, 0.9f, 0.9f, 0.3f };
        if (HasModel(kind))
        {
            DrawModel(kind, XMMatrixTranslation(0.0f, 0.0f, lengths[static_cast<int>(w)] * 0.35f) * grip, lengths[static_cast<int>(w)], 0.0f);
            return;
        }
        auto box = [&](XMFLOAT3 size, XMFLOAT3 at, XMFLOAT3 col, float emissive, float spec = 0.9f)
        {
            DrawMesh(MeshKind::Cube, XMMatrixScaling(size.x, size.y, size.z) * XMMatrixTranslation(at.x, at.y, at.z) * grip,
                     col, emissive, emissive > 0.0f ? SurfEmissive : SurfSolid, spec, 90.0f);
        };
        auto tube = [&](float dia, float len, XMFLOAT3 at, XMFLOAT3 col, float emissive, float spec = 0.95f)
        {
            DrawMesh(MeshKind::Cylinder, XMMatrixScaling(dia, len, dia) * XMMatrixRotationX(XM_PIDIV2) * XMMatrixTranslation(at.x, at.y, at.z) * grip,
                     col, emissive, emissive > 0.0f ? SurfEmissive : SurfSolid, spec, 120.0f);
        };
        if (w == Weapon::Blaster)
        {
            // The arm blaster: a forearm housing with heat coils that glow from cyan to orange.
            XMFLOAT3 hot = Lerp(XMFLOAT3(0.2f, 0.8f, 1.0f), XMFLOAT3(1.0f, 0.45f, 0.1f), glow);
            box(XMFLOAT3(0.11f, 0.11f, 0.34f), XMFLOAT3(0, 0, 0.12f), Gunmetal, 0.0f);
            box(XMFLOAT3(0.045f, 0.03f, 0.3f), XMFLOAT3(0, 0.07f, 0.12f), Steel, 0.0f);
            tube(0.075f, 0.2f, XMFLOAT3(0, 0, 0.36f), Steel, 0.0f);
            for (int i = 0; i < 3; ++i) tube(0.09f, 0.018f, XMFLOAT3(0, 0, 0.3f + i * 0.045f), hot, 0.6f + 3.0f * glow);
            tube(0.06f, 0.012f, XMFLOAT3(0, 0, 0.465f), Cyan, 2.0f);
            box(XMFLOAT3(0.012f, 0.05f, 0.2f), XMFLOAT3(0.058f, 0.0f, 0.1f), hot, 0.8f + 2.0f * glow);
        }
        else if (w == Weapon::Rifle)
        {
            // The energy rifle: receiver, barrel shroud, stock, cell magazine and a short scope.
            box(XMFLOAT3(0.08f, 0.13f, 0.5f), XMFLOAT3(0, 0, 0.1f), Gunmetal, 0.0f);
            box(XMFLOAT3(0.095f, 0.095f, 0.26f), XMFLOAT3(0, 0.005f, 0.44f), XMFLOAT3(0.16f, 0.17f, 0.2f), 0.0f);
            tube(0.05f, 0.4f, XMFLOAT3(0, 0.01f, 0.62f), Steel, 0.0f);
            tube(0.065f, 0.02f, XMFLOAT3(0, 0.01f, 0.82f), XMFLOAT3(0.4f, 1.0f, 0.75f), 2.0f);
            box(XMFLOAT3(0.06f, 0.1f, 0.26f), XMFLOAT3(0, -0.02f, -0.24f), Gunmetal, 0.0f);
            box(XMFLOAT3(0.065f, 0.17f, 0.1f), XMFLOAT3(0, -0.13f, 0.14f), XMFLOAT3(0.12f, 0.12f, 0.14f), 0.0f);
            float cells = static_cast<float>(m_clip) / ClipSize;
            box(XMFLOAT3(0.067f, 0.14f * cells + 0.001f, 0.03f), XMFLOAT3(0, -0.13f - 0.07f * (1.0f - cells), 0.19f), XMFLOAT3(0.4f, 1.0f, 0.75f), 1.8f);
            tube(0.045f, 0.18f, XMFLOAT3(0, 0.1f, 0.1f), Gunmetal, 0.0f);
            tube(0.035f, 0.01f, XMFLOAT3(0, 0.1f, 0.19f), XMFLOAT3(0.4f, 1.0f, 0.75f), 1.2f);
            box(XMFLOAT3(0.006f, 0.02f, 0.4f), XMFLOAT3(0.043f, 0.02f, 0.15f), XMFLOAT3(0.4f, 1.0f, 0.75f), 1.6f);
            box(XMFLOAT3(0.006f, 0.02f, 0.4f), XMFLOAT3(-0.043f, 0.02f, 0.15f), XMFLOAT3(0.4f, 1.0f, 0.75f), 1.6f);
        }
    }

    void Game::DrawStarShape(FXMMATRIX at, float glow)
    {
        if (HasModel(ModelKind::NinjaStar)) { DrawModel(ModelKind::NinjaStar, at, 0.28f, glow); return; }
        // Four blades round a hub, flat in the XZ plane.
        for (int i = 0; i < 2; ++i)
            DrawMesh(MeshKind::Cube, XMMatrixScaling(0.3f, 0.012f, 0.06f) * XMMatrixRotationY(XM_PIDIV4 + i * XM_PIDIV2) * at,
                     Steel, 0.2f + glow, SurfSolid, 1.0f, 140.0f);
        for (int i = 0; i < 2; ++i)
            DrawMesh(MeshKind::Cube, XMMatrixScaling(0.2f, 0.014f, 0.035f) * XMMatrixRotationY(i * XM_PIDIV2) * at,
                     Cyan, 1.0f + 2.0f * glow, SurfEmissive);
        DrawMesh(MeshKind::Cylinder, XMMatrixScaling(0.07f, 0.02f, 0.07f) * at, Gunmetal, 0.0f, SurfSolid, 0.9f, 90.0f);
    }

    // First person: XiRo's arms, the weapon in the right hand (or the sword mid-swing).
    void Game::DrawArms()
    {
        if (XrHandsInPlay()) { DrawXrHands(); return; }   // 0.2: your VR controllers hold the weapons
        m_gunMuzzleOk = false;
        XMVECTOR fwd = XMVector3Normalize(XMLoadFloat3(&m_camFwd));
        XMVECTOR right = XMVector3Normalize(XMVector3Cross(fwd, XMVectorSet(0, 1, 0, 0)));
        XMVECTOR up = XMVector3Cross(right, fwd);
        XMMATRIX camWorld;
        camWorld.r[0] = XMVectorSetW(right, 0.0f);
        camWorld.r[1] = XMVectorSetW(up, 0.0f);
        camWorld.r[2] = XMVectorSetW(XMVectorNegate(fwd), 0.0f);
        camWorld.r[3] = XMVectorSetW(XMLoadFloat3(&m_camPos), 1.0f);

        float bob = std::sin(m_walkPhase) * 0.02f * m_moveAmount * (1.0f - 0.8f * m_aim);
        float s = m_slash >= 0.0f ? m_slash : -1.0f;
        float swing = s >= 0.0f ? std::sin(XM_PI * s) : 0.0f;
        bool gun = m_weapon != Weapon::Sword && s < 0.0f;
        // Camera space: +X right, +Y up, -Z forward. Aiming brings the gun to the middle; a swap lowers it.
        XMMATRIX shift = XMMatrixTranslation(gun ? -0.235f * m_aim : 0.0f, gun ? 0.09f * m_aim - 0.35f * m_weaponSwap : 0.0f, gun ? 0.06f * m_recoil : 0.0f);

        auto arm = [&](int part, XMFLOAT3 shoulder, float pitch, float sweep)
        {
            XMFLOAT3 const& p = m_pivots[part];
            return XMMatrixTranslation(-p.x, -p.y, -p.z) * XMMatrixRotationX(pitch) * XMMatrixRotationY(sweep) *
                   XMMatrixTranslation(p.x, p.y, p.z) * XMMatrixRotationY(XM_PI) *
                   XMMatrixTranslation(shoulder.x + p.x, shoulder.y - p.y, shoulder.z + p.z);
        };
        auto elbow = [&](XMMATRIX upper, float angle)
        {
            return XMMatrixTranslation(0.0f, -ElbowY, 0.0f) * XMMatrixRotationX(angle) * XMMatrixTranslation(0.0f, ElbowY, 0.0f) * upper;
        };

        XMFLOAT3 hand(0.22f - 0.22f * m_aim, -0.2f + 0.08f * m_aim - 0.35f * m_weaponSwap, -0.45f + 0.06f * m_recoil);
        XMMATRIX rFore = XMMatrixIdentity();
        if (m_robotLoaded)
        {
            // Right arm: forward with the gun (recoil bends the elbow); cocked and swinging with the sword.
            float rPitch = -1.5f + bob + 0.12f * m_recoil;
            float rSweep = -0.12f;
            float rElbow = gun ? -0.2f - 0.25f * m_recoil : -0.45f + std::sin(m_walkPhase * 2.0f) * 0.04f * m_moveAmount;
            if (s >= 0.0f)
            {
                float dirSign = m_slashSide == 0 ? 1.0f : -1.0f;
                rSweep = dirSign * (-0.75f + 1.9f * s);
                rPitch = -1.6f - 0.3f * swing;
                rElbow = -0.95f * (1.0f - swing) - 0.05f;
            }
            XMFLOAT3 rShoulder(0.24f, -0.25f + bob, 0.32f);
            XMMATRIX rLocal = arm(PartRightArm, rShoulder, rPitch, rSweep) * shift;
            rFore = elbow(arm(PartRightArm, rShoulder, rPitch, rSweep), rElbow) * shift;
            DrawBent(PartRightArm, rLocal * camWorld, rFore * camWorld, ElbowY, ElbowBand, false, 0.0f);
            XMVECTOR handLocal = XMVector3TransformCoord(XMLoadFloat3(&m_hands[1]), rFore);
            XMStoreFloat3(&hand, handLocal);

            // Left arm: steadies the rifle, raised for the visor pulse, low and loose otherwise.
            bool support = gun && m_weapon == Weapon::Rifle;
            float lPitch = support ? -1.45f : (m_scan > 0.5f ? -1.45f : -1.05f) - bob;
            float lSweep = support ? -0.35f : 0.3f;
            float lElbow = support ? -0.95f : (m_scan > 0.5f ? -0.9f : -0.55f);
            XMFLOAT3 lShoulder(-0.26f, -0.27f - bob, 0.34f);
            XMMATRIX lShift = support ? shift : XMMatrixIdentity();
            XMMATRIX lLocal = arm(PartLeftArm, lShoulder, lPitch, lSweep) * lShift;
            XMMATRIX lFore = elbow(arm(PartLeftArm, lShoulder, lPitch, lSweep), lElbow) * lShift;
            DrawBent(PartLeftArm, lLocal * camWorld, lFore * camWorld, ElbowY, ElbowBand, false, 0.0f);
        }

        if (gun)
        {
            // The weapon points where the camera looks (+Z of the grip to -Z of the camera).
            XMMATRIX grip = XMMatrixRotationY(XM_PI) * XMMatrixTranslation(hand.x, hand.y + 0.03f, hand.z) * camWorld;
            if (m_weapon == Weapon::Stars)
            {
                DrawStarShape(XMMatrixRotationX(-0.4f) * XMMatrixTranslation(0, 0.05f, 0.08f) * grip, 0.4f);
            }
            else
            {
                DrawWeapon(m_weapon, grip, m_weapon == Weapon::Blaster ? m_heat : 0.4f);
                float len = m_weapon == Weapon::Blaster ? 0.47f : 0.84f;
                XMVECTOR muzzle = XMVector3TransformCoord(XMVectorSet(0, 0, len, 1), grip);
                XMStoreFloat3(&m_gunMuzzle, muzzle);
                m_gunMuzzleOk = true;
            }
        }
        else if (m_robotLoaded && m_swordLoaded)
        {
            float rSweep = 0.0f;
            if (s >= 0.0f) rSweep = (m_slashSide == 0 ? 1.0f : -1.0f) * (-0.75f + 1.9f * s);
            float bladeSweep = s >= 0.0f ? rSweep * 0.9f : 0.0f;
            XMMATRIX sword = XMMatrixTranslation(0.0f, 0.12f, 0.0f) * XMMatrixRotationX(-1.0f - 0.4f * swing) * XMMatrixRotationZ(0.35f) *
                             XMMatrixRotationY(bladeSweep) * XMMatrixTranslation(hand.x, hand.y, hand.z) * camWorld;
            if (HasModel(ModelKind::Sword))
                DrawModel(ModelKind::Sword, XMMatrixRotationX(-XM_PIDIV2) * XMMatrixTranslation(0, 0.4f, 0) * sword, 0.9f, swing * 2.0f);
            else
            {
                DrawRaw(m_swordVB.get(), m_swordIB.get(), DXGI_FORMAT_R32_UINT, m_swordParts[0].start, m_swordParts[0].count, sword,
                        XMFLOAT3(0.8f, 0.86f, 0.95f), 0.4f + swing * 2.5f, SurfSolid, 1.0f, 140.0f, 1.0f, XMFLOAT4(0, 0, 0, 0), m_whiteTex.get());
                DrawRaw(m_swordVB.get(), m_swordIB.get(), DXGI_FORMAT_R32_UINT, m_swordParts[1].start, m_swordParts[1].count, sword,
                        XMFLOAT3(0.08f, 0.08f, 0.09f), 0.0f, SurfSolid, 0.6f, 60.0f, 1.0f, XMFLOAT4(0, 0, 0, 0), m_whiteTex.get());
            }
        }
    }

    // ------------------------------------------------------------------ the machines

    void Game::DrawEnemies(bool shadowPass)
    {
        for (auto const& e : m_enemies)
        {
            if (!e.alive) continue;
            if (shadowPass && Len(Sub(e.pos, m_pos)) > 90.0f) continue;
            DrawEnemy(e, shadowPass);
        }
    }

    void Game::DrawEnemy(Enemy const& e, bool shadowPass)
    {
        // Machines face +Z in their own space; yaw 0 faces -Z in the world (like XiRo).
        XMMATRIX at = XMMatrixRotationY(XM_PI - e.yaw) * XMMatrixTranslation(e.pos.x, e.pos.y, e.pos.z);
        ModelKind kinds[4] = { ModelKind::Drone, ModelKind::Sentry, ModelKind::Crusher, ModelKind::Warden };
        const float heights[4] = { 0.6f, 2.2f, 3.1f, 9.0f };
        int k = static_cast<int>(e.kind);
        if (HasModel(kinds[k]))
        {
            XMMATRIX place = e.kind == EnemyKind::Drone ? XMMatrixTranslation(0, -0.3f, 0) * at : at;
            DrawModel(kinds[k], place, heights[k], e.hitFlash * 1.5f + e.charge * 0.6f);
            if (!shadowPass && e.kind == EnemyKind::Warden && e.coreOpen > 0.05f)
                DrawMesh(MeshKind::Sphere, XMMatrixScaling(1.8f * e.coreOpen, 1.8f * e.coreOpen, 1.8f * e.coreOpen) * XMMatrixTranslation(0, 5.0f, 2.6f) * at,
                         XMFLOAT3(1.0f, 0.5f, 0.15f), 6.0f, SurfEmissive);
            return;
        }
        switch (e.kind)
        {
        case EnemyKind::Drone: DrawDrone(e, at, shadowPass); break;
        case EnemyKind::Sentry: DrawSentry(e, at, shadowPass); break;
        case EnemyKind::Crusher: DrawCrusher(e, at, shadowPass); break;
        default: DrawWarden(e, at, shadowPass); break;
        }
    }

    void Game::DrawDrone(Enemy const& e, FXMMATRIX base, bool shadowPass)
    {
        // Tilt into its motion, a slight hover bob.
        float fwdSpeed = e.vel.x * std::sin(e.yaw) - e.vel.z * std::cos(e.yaw);
        float sideSpeed = e.vel.x * std::cos(e.yaw) + e.vel.z * std::sin(e.yaw);
        XMMATRIX at = XMMatrixRotationX(std::clamp(fwdSpeed * 0.05f, -0.4f, 0.4f)) * XMMatrixRotationZ(std::clamp(-sideSpeed * 0.05f, -0.4f, 0.4f)) *
                      XMMatrixTranslation(0, 0.06f * std::sin(e.phase * 3.0f), 0) * base;
        float flash = e.hitFlash * 1.5f;
        DrawMesh(MeshKind::Sphere, XMMatrixScaling(0.9f, 0.42f, 1.1f) * at, Gunmetal, flash, SurfSolid, 0.9f, 100.0f);
        DrawMesh(MeshKind::Cube, XMMatrixScaling(0.55f, 0.08f, 0.7f) * XMMatrixTranslation(0, 0.2f, -0.05f) * at, Steel, flash, SurfSolid, 0.9f, 110.0f);
        for (int i = 0; i < 4; ++i)
        {
            float a = XM_PIDIV4 + i * XM_PIDIV2;
            float cx = std::cos(a) * 0.62f, cz = std::sin(a) * 0.62f;
            DrawMesh(MeshKind::Cube, XMMatrixScaling(0.86f, 0.06f, 0.09f) * XMMatrixRotationY(-a) * XMMatrixTranslation(cx * 0.5f, 0.05f, cz * 0.5f) * at, Gunmetal, 0.0f, SurfSolid, 0.9f, 90.0f);
            XMMATRIX hub = XMMatrixTranslation(cx, 0.1f, cz) * at;
            DrawMesh(MeshKind::Cylinder, XMMatrixScaling(0.13f, 0.12f, 0.13f) * hub, Steel, 0.0f, SurfSolid, 0.9f, 110.0f);
            // Rotor blades spinning fast.
            float spin = e.phase * 45.0f + i;
            for (int b = 0; b < 2; ++b)
                DrawMesh(MeshKind::Cube, XMMatrixScaling(0.62f, 0.012f, 0.05f) * XMMatrixRotationY(spin + b * XM_PIDIV2) * XMMatrixTranslation(0, 0.08f, 0) * hub,
                         XMFLOAT3(0.05f, 0.05f, 0.06f), 0.0f, SurfSolid, 0.6f, 40.0f);
            if (!shadowPass)
                DrawMesh(MeshKind::Sphere, XMMatrixScaling(0.06f, 0.06f, 0.06f) * XMMatrixTranslation(0, -0.06f, 0) * hub,
                         i < 2 ? EyeRed : XMFLOAT3(1, 1, 1), 2.0f + 2.0f * (std::fmod(e.phase * 2.0f + i * 0.25f, 1.0f) < 0.15f ? 1.0f : 0.0f), SurfEmissive);
        }
        // Gun pod and the red eye (brighter as it charges).
        DrawMesh(MeshKind::Cylinder, XMMatrixScaling(0.09f, 0.34f, 0.09f) * XMMatrixRotationX(XM_PIDIV2) * XMMatrixTranslation(0, -0.2f, 0.32f) * at, Steel, 0.0f, SurfSolid, 0.95f, 120.0f);
        if (!shadowPass)
        {
            DrawMesh(MeshKind::Sphere, XMMatrixScaling(0.22f, 0.16f, 0.12f) * XMMatrixTranslation(0, 0.02f, 0.52f) * at, EyeRed, 2.5f + 6.0f * e.charge + flash, SurfEmissive);
            if (e.charge > 0.05f)
                DrawMesh(MeshKind::Sphere, XMMatrixScaling(0.12f * e.charge, 0.12f * e.charge, 0.12f * e.charge) * XMMatrixTranslation(0, -0.2f, 0.52f) * at, XMFLOAT3(1.0f, 0.35f, 0.15f), 8.0f, SurfEmissive);
        }
    }

    void Game::DrawSentry(Enemy const& e, FXMMATRIX at, bool shadowPass)
    {
        float speed = LenXZ(e.vel);
        float walk = std::min(1.0f, speed / 2.6f);
        float ph = e.phase * 5.5f;
        float flash = e.hitFlash * 1.5f;
        const XMFLOAT3 shell(0.62f, 0.64f, 0.68f), dark(0.1f, 0.105f, 0.12f);
        float stagger = e.state == EnemyState::Stagger ? 0.25f : 0.0f;

        // Legs: hip and knee bend with the walk.
        for (int side = 0; side < 2; ++side)
        {
            float sx = side == 0 ? -0.2f : 0.2f;
            float phase = ph + (side == 0 ? 0.0f : XM_PI);
            float hip = -0.5f * walk * std::sin(phase);
            float knee = walk * (0.15f + 0.8f * std::max(0.0f, std::sin(phase + 1.2f))) + 0.1f;
            XMMATRIX hipM = XMMatrixRotationX(hip) * XMMatrixTranslation(sx, 1.0f, 0) * at;
            DrawMesh(MeshKind::Cube, XMMatrixScaling(0.17f, 0.5f, 0.2f) * XMMatrixTranslation(0, -0.25f, 0) * hipM, dark, flash, SurfSolid, 0.85f, 90.0f);
            XMMATRIX kneeM = XMMatrixRotationX(knee) * XMMatrixTranslation(0, -0.5f, 0) * hipM;
            DrawMesh(MeshKind::Sphere, XMMatrixScaling(0.17f, 0.17f, 0.17f) * kneeM, Steel, 0.0f, SurfSolid, 0.9f, 110.0f);
            DrawMesh(MeshKind::Cube, XMMatrixScaling(0.15f, 0.5f, 0.17f) * XMMatrixTranslation(0, -0.25f, 0) * kneeM, shell, flash, SurfSolid, 0.8f, 80.0f);
            DrawMesh(MeshKind::Cube, XMMatrixScaling(0.22f, 0.08f, 0.36f) * XMMatrixTranslation(0, -0.5f, 0.05f) * kneeM, dark, 0.0f, SurfSolid, 0.8f, 80.0f);
        }
        XMMATRIX torso = XMMatrixRotationX(0.08f * walk + stagger) * XMMatrixTranslation(0, 1.05f + 0.03f * std::sin(ph * 2.0f) * walk, 0) * at;
        DrawMesh(MeshKind::Cube, XMMatrixScaling(0.48f, 0.24f, 0.34f) * torso, dark, flash, SurfSolid, 0.85f, 90.0f);
        DrawMesh(MeshKind::Cube, XMMatrixScaling(0.7f, 0.62f, 0.44f) * XMMatrixTranslation(0, 0.45f, 0) * torso, shell, flash, SurfSolid, 0.8f, 80.0f);
        DrawMesh(MeshKind::Cube, XMMatrixScaling(0.5f, 0.06f, 0.02f) * XMMatrixTranslation(0, 0.5f, 0.225f) * torso, Hazard, shadowPass ? 0.0f : 1.6f, SurfEmissive);
        for (int side = 0; side < 2; ++side)
            DrawMesh(MeshKind::Cube, XMMatrixScaling(0.28f, 0.16f, 0.4f) * XMMatrixTranslation(side == 0 ? -0.44f : 0.44f, 0.72f, 0) * torso, dark, 0.0f, SurfSolid, 0.85f, 90.0f);
        // Head with a red visor (the weak spot).
        XMMATRIX head = XMMatrixTranslation(0, 1.0f, 0.02f) * torso;
        DrawMesh(MeshKind::Cube, XMMatrixScaling(0.34f, 0.25f, 0.32f) * head, shell, flash, SurfSolid, 0.85f, 90.0f);
        if (!shadowPass) DrawMesh(MeshKind::Cube, XMMatrixScaling(0.28f, 0.06f, 0.02f) * XMMatrixTranslation(0, 0.02f, 0.165f) * head, EyeRed, 3.0f + 4.0f * e.charge, SurfEmissive);
        // Right arm: the cannon, raised to aim; left arm hangs.
        float raise = (e.state == EnemyState::Aim || e.state == EnemyState::Fire) ? 1.0f : 0.4f;
        XMMATRIX gunArm = XMMatrixRotationX(-raise * 0.2f) * XMMatrixTranslation(0.48f, 0.55f, 0.1f) * torso;
        DrawMesh(MeshKind::Cylinder, XMMatrixScaling(0.22f, 0.8f, 0.22f) * XMMatrixRotationX(XM_PIDIV2 * raise) * XMMatrixTranslation(0, -0.15f * (1.0f - raise), 0.25f * raise) * gunArm,
                 dark, flash, SurfSolid, 0.9f, 110.0f);
        if (!shadowPass)
            DrawMesh(MeshKind::Sphere, XMMatrixScaling(0.14f + 0.12f * e.charge, 0.14f + 0.12f * e.charge, 0.1f) * XMMatrixTranslation(0, -0.15f * (1.0f - raise), 0.25f * raise + 0.4f * raise) * gunArm,
                     XMFLOAT3(1.0f, 0.35f, 0.1f), 1.0f + 7.0f * e.charge, SurfEmissive);
        DrawMesh(MeshKind::Cube, XMMatrixScaling(0.13f, 0.6f, 0.15f) * XMMatrixTranslation(-0.48f, 0.2f, 0) * torso, shell, flash, SurfSolid, 0.8f, 80.0f);
    }

    void Game::DrawCrusher(Enemy const& e, FXMMATRIX at, bool shadowPass)
    {
        float speed = LenXZ(e.vel);
        float walk = std::min(1.0f, speed / 4.0f);
        float ph = e.phase * (e.state == EnemyState::Charge ? 8.0f : 4.0f);
        float flash = e.hitFlash * 1.5f;
        const XMFLOAT3 plate(0.3f, 0.29f, 0.26f), dark(0.08f, 0.08f, 0.09f);
        for (int side = 0; side < 2; ++side)
        {
            float sx = side == 0 ? -0.55f : 0.55f;
            float phase = ph + (side == 0 ? 0.0f : XM_PI);
            float lift = std::max(0.0f, std::sin(phase)) * 0.25f * walk;
            XMMATRIX leg = XMMatrixTranslation(sx, lift, 0.15f * std::cos(phase) * walk) * at;
            DrawMesh(MeshKind::Cube, XMMatrixScaling(0.5f, 1.0f, 0.6f) * XMMatrixTranslation(0, 0.6f, 0) * leg, dark, flash, SurfSolid, 0.85f, 90.0f);
            DrawMesh(MeshKind::Cube, XMMatrixScaling(0.65f, 0.2f, 0.85f) * XMMatrixTranslation(0, 0.1f, 0.08f) * leg, plate, 0.0f, SurfSolid, 0.7f, 60.0f);
        }
        float lean = e.state == EnemyState::Charge ? 0.35f : 0.12f;
        XMMATRIX body = XMMatrixRotationX(lean) * XMMatrixTranslation(0, 1.25f, 0) * at;
        DrawMesh(MeshKind::Cube, XMMatrixScaling(1.6f, 1.2f, 1.1f) * XMMatrixTranslation(0, 0.55f, 0) * body, plate, flash, SurfSolid, 0.75f, 70.0f);
        DrawMesh(MeshKind::Cube, XMMatrixScaling(1.3f, 0.5f, 0.9f) * XMMatrixTranslation(0, 1.25f, -0.1f) * body, plate, flash, SurfSolid, 0.75f, 70.0f);
        if (!shadowPass)
        {
            for (int i = 0; i < 3; ++i)
                DrawMesh(MeshKind::Cube, XMMatrixScaling(0.9f, 0.05f, 0.02f) * XMMatrixTranslation(0, 0.3f + i * 0.14f, 0.56f) * body, Hazard, 1.2f + 2.0f * e.charge, SurfEmissive);
            for (int side = 0; side < 2; ++side)
            {
                XMMATRIX stack = XMMatrixTranslation(side == 0 ? -0.45f : 0.45f, 1.6f, -0.45f) * body;
                DrawMesh(MeshKind::Cylinder, XMMatrixScaling(0.22f, 0.6f, 0.22f) * stack, dark, 0.0f, SurfSolid, 0.9f, 100.0f);
                DrawMesh(MeshKind::Cylinder, XMMatrixScaling(0.16f, 0.04f, 0.16f) * XMMatrixTranslation(0, 0.31f, 0) * stack, Hazard, 3.0f, SurfEmissive);
            }
        }
        // Small head low at the front (the weak spot), orange eye slit.
        XMMATRIX head = XMMatrixTranslation(0, 1.55f, 0.45f) * body;
        DrawMesh(MeshKind::Cube, XMMatrixScaling(0.55f, 0.38f, 0.5f) * head, dark, flash, SurfSolid, 0.9f, 100.0f);
        if (!shadowPass) DrawMesh(MeshKind::Cube, XMMatrixScaling(0.42f, 0.07f, 0.02f) * XMMatrixTranslation(0, 0.02f, 0.26f) * head, Hazard, 4.0f + 4.0f * e.charge, SurfEmissive);
        // Huge fists: they rise for the slam.
        float raise = e.state == EnemyState::Slam ? std::sin(std::min(1.0f, e.charge) * XM_PIDIV2) : 0.0f;
        for (int side = 0; side < 2; ++side)
        {
            float sx = side == 0 ? -1.08f : 1.08f;
            float swing = (side == 0 ? 1.0f : -1.0f) * 0.4f * walk * std::sin(ph);
            XMMATRIX shoulder = XMMatrixRotationX(swing - 2.3f * raise) * XMMatrixTranslation(sx, 1.0f, 0.1f) * body;
            DrawMesh(MeshKind::Cube, XMMatrixScaling(0.45f, 1.1f, 0.45f) * XMMatrixTranslation(0, -0.5f, 0) * shoulder, dark, flash, SurfSolid, 0.85f, 90.0f);
            DrawMesh(MeshKind::Cube, XMMatrixScaling(0.72f, 0.62f, 0.72f) * XMMatrixTranslation(0, -1.25f, 0.05f) * shoulder, plate, flash, SurfSolid, 0.75f, 70.0f);
        }
    }

    void Game::DrawWarden(Enemy const& e, FXMMATRIX at, bool shadowPass)
    {
        float flash = e.hitFlash * 1.2f;
        const XMFLOAT3 hull(0.2f, 0.21f, 0.24f), dark(0.07f, 0.07f, 0.08f);
        float walk = std::min(1.0f, LenXZ(e.vel) / 2.0f);
        float bob = 0.15f * std::sin(e.phase * 3.0f) * walk;
        XMMATRIX body = XMMatrixTranslation(0, 5.0f + bob, 0) * at;

        // Four legs: hip on the hull, knee up and out, foot on the ground (lifting in turn as it walks).
        for (int i = 0; i < 4; ++i)
        {
            float sx = (i & 1) ? 1.0f : -1.0f, sz = (i & 2) ? 1.0f : -1.0f;
            float phase = e.phase * 3.0f + (i == 0 || i == 3 ? 0.0f : XM_PI);
            float lift = std::max(0.0f, std::sin(phase)) * 0.7f * walk;
            XMFLOAT3 hip(sx * 2.0f, 5.0f + bob, sz * 2.0f);
            XMFLOAT3 knee(sx * 4.3f, 6.4f + lift * 0.5f, sz * 4.0f);
            XMFLOAT3 foot(sx * 5.0f, lift, sz * 4.6f);
            XMMATRIX m = XMMatrixRotationY(XM_PI - e.yaw) * XMMatrixTranslation(e.pos.x, e.pos.y, e.pos.z);
            XMFLOAT3 hw, kw, fw;
            XMStoreFloat3(&hw, XMVector3TransformCoord(XMLoadFloat3(&hip), m));
            XMStoreFloat3(&kw, XMVector3TransformCoord(XMLoadFloat3(&knee), m));
            XMStoreFloat3(&fw, XMVector3TransformCoord(XMLoadFloat3(&foot), m));
            auto strut = [&](XMFLOAT3 a, XMFLOAT3 b, float w, XMFLOAT3 col)
            {
                XMVECTOR va = XMLoadFloat3(&a), vb = XMLoadFloat3(&b);
                XMVECTOR d = XMVectorSubtract(vb, va);
                float len = XMVectorGetX(XMVector3Length(d));
                if (len < 1e-3f) return;
                XMVECTOR dir = XMVectorScale(d, 1.0f / len);
                XMVECTOR axis = XMVector3Cross(XMVectorSet(0, 1, 0, 0), dir);
                float al = XMVectorGetX(XMVector3Length(axis));
                XMMATRIX rot = al > 1e-5f ? XMMatrixRotationAxis(XMVectorScale(axis, 1.0f / al), std::acos(std::clamp(XMVectorGetY(dir), -1.0f, 1.0f))) : XMMatrixIdentity();
                XMVECTOR mid = XMVectorScale(XMVectorAdd(va, vb), 0.5f);
                DrawMesh(MeshKind::Cube, XMMatrixScaling(w, len, w) * rot * XMMatrixTranslationFromVector(mid), col, flash, SurfSolid, 0.85f, 90.0f);
            };
            strut(hw, kw, 0.75f, hull);
            strut(kw, fw, 0.55f, dark);
            DrawMesh(MeshKind::Sphere, XMMatrixScaling(0.9f, 0.9f, 0.9f) * XMMatrixTranslation(kw.x, kw.y, kw.z), Steel, 0.0f, SurfSolid, 0.9f, 110.0f);
            DrawMesh(MeshKind::Cylinder, XMMatrixScaling(1.3f, 0.35f, 1.3f) * XMMatrixTranslation(fw.x, fw.y + 0.17f, fw.z), dark, 0.0f, SurfSolid, 0.8f, 80.0f);
        }

        // Hull: a wide armoured body with a raised spine and side cannons.
        DrawMesh(MeshKind::Cube, XMMatrixScaling(5.0f, 2.2f, 5.6f) * body, hull, flash, SurfSolid, 0.8f, 80.0f);
        DrawMesh(MeshKind::Cube, XMMatrixScaling(3.2f, 1.0f, 4.6f) * XMMatrixTranslation(0, 1.5f, -0.3f) * body, dark, flash, SurfSolid, 0.85f, 90.0f);
        DrawMesh(MeshKind::Cube, XMMatrixScaling(5.2f, 0.4f, 1.0f) * XMMatrixTranslation(0, -1.2f, 2.4f) * body, dark, 0.0f, SurfSolid, 0.85f, 90.0f);
        for (int side = 0; side < 2; ++side)
        {
            float sx = side == 0 ? -3.0f : 3.0f;
            XMMATRIX mount = XMMatrixTranslation(sx, 0.6f, 1.2f) * body;
            DrawMesh(MeshKind::Cube, XMMatrixScaling(1.0f, 1.0f, 1.6f) * mount, hull, flash, SurfSolid, 0.85f, 90.0f);
            DrawMesh(MeshKind::Cylinder, XMMatrixScaling(0.5f, 3.0f, 0.5f) * XMMatrixRotationX(XM_PIDIV2) * XMMatrixTranslation(0, 0, 1.6f) * mount, Steel, 0.0f, SurfSolid, 0.95f, 120.0f);
            if (!shadowPass)
                DrawMesh(MeshKind::Cylinder, XMMatrixScaling(0.4f, 0.05f, 0.4f) * XMMatrixRotationX(XM_PIDIV2) * XMMatrixTranslation(0, 0, 3.12f) * mount, XMFLOAT3(1.0f, 0.3f, 0.1f), 2.0f + 8.0f * e.charge, SurfEmissive);
            // Missile pods on top.
            XMMATRIX pod = XMMatrixTranslation(side == 0 ? -1.4f : 1.4f, 2.3f, -0.6f) * body;
            DrawMesh(MeshKind::Cube, XMMatrixScaling(1.1f, 0.7f, 1.4f) * pod, dark, flash, SurfSolid, 0.85f, 90.0f);
            if (!shadowPass)
                for (int m = 0; m < 4; ++m)
                    DrawMesh(MeshKind::Cylinder, XMMatrixScaling(0.2f, 0.05f, 0.2f) * XMMatrixTranslation(-0.3f + (m & 1) * 0.6f, 0.36f, -0.35f + (m >> 1) * 0.7f) * pod, Hazard, 2.0f, SurfEmissive);
        }
        // The sensor bar.
        if (!shadowPass) DrawMesh(MeshKind::Cube, XMMatrixScaling(2.4f, 0.18f, 0.05f) * XMMatrixTranslation(0, 0.7f, 2.82f) * body, EyeRed, 3.0f + 5.0f * e.charge, SurfEmissive);
        // The core: two armour shutters slide apart when it vents.
        float open = std::clamp(e.coreOpen, 0.0f, 1.0f);
        for (int side = 0; side < 2; ++side)
        {
            float sx = (side == 0 ? -1.0f : 1.0f) * (0.62f + 1.1f * open);
            DrawMesh(MeshKind::Cube, XMMatrixScaling(1.25f, 1.9f, 0.35f) * XMMatrixTranslation(sx, -0.1f, 2.95f) * body, Steel, flash, SurfSolid, 0.9f, 110.0f);
        }
        if (!shadowPass)
        {
            float pulse = 0.7f + 0.3f * std::sin(e.phase * 9.0f);
            DrawMesh(MeshKind::Sphere, XMMatrixScaling(1.7f, 1.7f, 1.2f) * XMMatrixTranslation(0, -0.1f, 2.6f) * body,
                     XMFLOAT3(1.0f, 0.5f + 0.3f * open, 0.15f), (1.0f + 7.0f * open) * pulse + flash, SurfEmissive);
        }
    }

    void Game::DrawRelays(bool shadowPass)
    {
        for (auto const& r : m_relays)
        {
            if (!r.alive) continue;
            XMMATRIX at = XMMatrixTranslation(r.pos.x, r.pos.y, r.pos.z);
            float flash = r.hitFlash * 1.5f;
            if (HasModel(ModelKind::Relay)) { DrawModel(ModelKind::Relay, at, 5.5f, flash); continue; }
            DrawMesh(MeshKind::Cube, XMMatrixScaling(2.2f, 1.0f, 2.2f) * XMMatrixTranslation(0, 0.5f, 0) * at, Gunmetal, flash, SurfSolid, 0.85f, 90.0f);
            DrawMesh(MeshKind::Cylinder, XMMatrixScaling(0.55f, 4.2f, 0.55f) * XMMatrixTranslation(0, 3.0f, 0) * at, Steel, flash, SurfSolid, 0.9f, 110.0f);
            for (int i = 0; i < 4; ++i)
            {
                float a = i * XM_PIDIV2 + m_worldTime * 0.6f;
                DrawMesh(MeshKind::Cube, XMMatrixScaling(0.15f, 2.4f, 0.15f) * XMMatrixRotationZ(0.35f) * XMMatrixRotationY(a) *
                         XMMatrixTranslation(std::cos(a) * 0.9f, 2.2f, std::sin(a) * 0.9f) * at, Gunmetal, 0.0f, SurfSolid, 0.85f, 90.0f);
            }
            if (!shadowPass)
            {
                for (int i = 0; i < 3; ++i)
                {
                    float y = 2.0f + i * 1.2f + 0.2f * std::sin(m_worldTime * 3.0f + i);
                    DrawMesh(MeshKind::Cylinder, XMMatrixScaling(1.3f, 0.08f, 1.3f) * XMMatrixRotationY(m_worldTime * (i + 1)) * XMMatrixTranslation(0, y, 0) * at,
                             XMFLOAT3(1.0f, 0.15f, 0.8f), 3.0f + flash, SurfEmissive);
                }
                DrawMesh(MeshKind::Sphere, XMMatrixScaling(0.8f, 0.8f, 0.8f) * XMMatrixTranslation(0, 5.4f, 0) * at, XMFLOAT3(1.0f, 0.2f, 0.85f), 5.0f + flash, SurfEmissive);
            }
        }
    }

    // ------------------------------------------------------------------ see-through pass (additive)

    void Game::DrawShots()
    {
        if (m_state != State::Playing && m_state != State::Paused && m_state != State::Result) return;
        for (auto const& t : m_tracers)
            DrawLine(t.from, t.to, t.width, t.color, 6.0f * std::min(1.0f, t.life / 0.05f));
        if (m_muzzle > 0.05f && m_state == State::Playing)
        {
            XMFLOAT3 m = MuzzlePosition();
            float sz = 0.15f + 0.12f * m_muzzle;
            XMFLOAT3 c = m_weapon == Weapon::Blaster ? XMFLOAT3(0.4f, 0.9f, 1.0f) : XMFLOAT3(0.5f, 1.0f, 0.75f);
            DrawMesh(MeshKind::Sphere, XMMatrixScaling(sz, sz, sz) * XMMatrixTranslation(m.x, m.y, m.z), c, 6.0f * m_muzzle, SurfEmissive);
        }
        for (auto const& b : m_bolts)
        {
            XMFLOAT3 c = b.deflected ? XMFLOAT3(0.3f, 0.9f, 1.0f) : (b.kind == BoltKind::Heavy ? XMFLOAT3(1.0f, 0.45f, 0.1f) : XMFLOAT3(1.0f, 0.18f, 0.1f));
            float speed = Len(b.vel);
            XMFLOAT3 tail = speed > 0.1f ? Sub(b.pos, Mul(b.vel, (b.kind == BoltKind::Heavy ? 0.05f : 0.035f))) : b.pos;
            if (b.kind == BoltKind::Missile)
            {
                // A ring on the ground where it will land.
                float pulse = 0.6f + 0.4f * std::sin(m_time * 14.0f);
                DrawMesh(MeshKind::Cylinder, XMMatrixScaling(7.0f, 0.03f, 7.0f) * XMMatrixTranslation(b.target.x, b.target.y + 0.06f, b.target.z), XMFLOAT3(1.0f, 0.2f, 0.08f), 0.6f * pulse, SurfEmissive);
                DrawMesh(MeshKind::Cylinder, XMMatrixScaling(1.0f, 0.04f, 1.0f) * XMMatrixTranslation(b.target.x, b.target.y + 0.07f, b.target.z), XMFLOAT3(1.0f, 0.3f, 0.1f), 2.5f * pulse, SurfEmissive);
                DrawLine(tail, b.pos, 0.22f, XMFLOAT3(0.25f, 0.25f, 0.28f), 0.6f);
                DrawMesh(MeshKind::Sphere, XMMatrixScaling(0.35f, 0.35f, 0.35f) * XMMatrixTranslation(b.pos.x, b.pos.y, b.pos.z), XMFLOAT3(1.0f, 0.55f, 0.2f), 6.0f, SurfEmissive);
                continue;
            }
            DrawLine(tail, b.pos, b.radius * 0.6f, c, 5.0f);
            float r = b.radius * 0.9f;
            DrawMesh(MeshKind::Sphere, XMMatrixScaling(r, r, r) * XMMatrixTranslation(b.pos.x, b.pos.y, b.pos.z), c, 7.0f, SurfEmissive);
        }
        for (auto const& s : m_stars)
        {
            XMFLOAT3 v = s.vel;
            float yaw = std::atan2(v.x, v.z);
            DrawStarShape(XMMatrixRotationY(s.spin) * XMMatrixRotationZ(0.3f) * XMMatrixRotationY(yaw) * XMMatrixTranslation(s.pos.x, s.pos.y, s.pos.z), s.stuck ? 0.2f : 1.0f);
        }
        for (auto const& p : m_pickups)
        {
            float bob = 0.15f * std::sin(p.spin * 1.5f);
            float fade = std::min(1.0f, p.life / 3.0f);
            XMMATRIX at = XMMatrixRotationY(p.spin) * XMMatrixTranslation(p.pos.x, p.pos.y + bob, p.pos.z);
            if (p.kind == 0)
            {
                // Energy cells: a glowing canister.
                DrawMesh(MeshKind::Cylinder, XMMatrixScaling(0.22f, 0.45f, 0.22f) * at, XMFLOAT3(0.4f, 1.0f, 0.75f), 2.5f * fade, SurfEmissive);
                DrawMesh(MeshKind::Cylinder, XMMatrixScaling(0.32f, 0.06f, 0.32f) * XMMatrixTranslation(0, 0.25f, 0) * at, Steel, 0.6f * fade, SurfEmissive);
            }
            else
            {
                // Repair kit: a green cross.
                DrawMesh(MeshKind::Cube, XMMatrixScaling(0.5f, 0.15f, 0.15f) * at, XMFLOAT3(0.3f, 1.0f, 0.4f), 2.5f * fade, SurfEmissive);
                DrawMesh(MeshKind::Cube, XMMatrixScaling(0.15f, 0.5f, 0.15f) * at, XMFLOAT3(0.3f, 1.0f, 0.4f), 2.5f * fade, SurfEmissive);
            }
            DrawMesh(MeshKind::Cylinder, XMMatrixScaling(1.1f, 0.02f, 1.1f) * XMMatrixTranslation(p.pos.x, SupportHeight(p.pos, 0.2f) + 0.03f, p.pos.z),
                     p.kind == 0 ? XMFLOAT3(0.4f, 1.0f, 0.75f) : XMFLOAT3(0.3f, 1.0f, 0.4f), 0.8f * fade, SurfEmissive);
        }
        for (auto const& t : m_targets)
        {
            if (!t.alive) continue;
            // A holographic disc on a light post, turned to face XiRo.
            XMFLOAT3 to = Sub(m_camPos, t.pos);
            float yaw = std::atan2(to.x, to.z);
            float pop = t.pop * t.pop * (3.0f - 2.0f * t.pop);
            float warn = t.life < 0.8f ? (std::fmod(m_time, 0.2f) < 0.1f ? 0.4f : 1.0f) : 1.0f;
            XMMATRIX face = XMMatrixRotationX(XM_PIDIV2) * XMMatrixRotationY(yaw) * XMMatrixTranslation(t.pos.x, t.pos.y + 1.6f * pop, t.pos.z);
            DrawMesh(MeshKind::Cylinder, XMMatrixScaling(1.1f * pop, 0.03f, 1.1f * pop) * face, XMFLOAT3(0.2f, 0.85f, 1.0f), 1.6f * warn, SurfEmissive);
            DrawMesh(MeshKind::Cylinder, XMMatrixScaling(0.75f * pop, 0.04f, 0.75f * pop) * face, XMFLOAT3(1.0f, 0.3f, 0.2f), 1.4f * warn, SurfEmissive);
            DrawMesh(MeshKind::Cylinder, XMMatrixScaling(0.32f * pop, 0.05f, 0.32f * pop) * face, XMFLOAT3(1.0f, 1.0f, 1.0f), 2.5f * warn, SurfEmissive);
            DrawLine(t.pos, Add(t.pos, XMFLOAT3(0, 1.6f * pop - 0.55f, 0)), 0.05f, XMFLOAT3(0.2f, 0.85f, 1.0f), 1.2f);
            if (t.speed > 0.0f) DrawLine(Add(t.from, XMFLOAT3(0, 0.05f, 0)), Add(t.to, XMFLOAT3(0, 0.05f, 0)), 0.04f, XMFLOAT3(0.2f, 0.6f, 1.0f), 0.8f);
        }
        // Static fields round the relays.
        for (auto const& r : m_relays)
        {
            if (!r.alive) continue;
            float s = 4.4f + 0.3f * std::sin(m_worldTime * 5.0f);
            DrawMesh(MeshKind::Sphere, XMMatrixScaling(s, s * 1.3f, s) * XMMatrixTranslation(r.pos.x, r.pos.y + 3.2f, r.pos.z), XMFLOAT3(1.0f, 0.15f, 0.8f), 0.12f, SurfEmissive);
        }
        // The objective marker: a gold beam into the sky.
        if (m_hasMarker && m_state == State::Playing)
        {
            float pulse = 0.7f + 0.3f * std::sin(m_time * 4.0f);
            DrawLine(m_marker, Add(m_marker, XMFLOAT3(0, 40.0f, 0)), 0.25f, XMFLOAT3(1.0f, 0.75f, 0.3f), 1.2f * pulse);
            DrawMesh(MeshKind::Sphere, XMMatrixScaling(0.6f, 0.6f, 0.6f) * XMMatrixTranslation(m_marker.x, m_marker.y, m_marker.z), XMFLOAT3(1.0f, 0.8f, 0.35f), 4.0f * pulse, SurfEmissive);
        }
    }
}

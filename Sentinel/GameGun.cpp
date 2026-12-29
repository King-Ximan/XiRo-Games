// XiRo: Sentinel 0.2 - hand controllers and the gun stock in the PC VR headset (Shared/XrControllers).
//
// With VR controllers in your hands (Windows Mixed Reality and other OpenXR controllers), each weapon
// follows them instead of your head:
//  - arm blaster and energy rifle: aim where the trigger hand points. In a gun stock (two controllers
//    held as one rifle, like the PSVR Aim controller's shape), hold the front hand's grip button and
//    the barrel runs from the rear hand through the front hand, steady as a real rifle. The trigger
//    fires (held for the rifle's full auto). A laser sight shows where shots go.
//  - XiRo's sword: the blade is in your trigger hand. Swing it: a fast swing cuts machines and knocks
//    bolts back the way they came. The trigger still does a full swing.
//  - ninja stars: the trigger throws one where the hand points, or hold the grip button and throw
//    with your arm: the star flies the way your hand moved.
// Buttons: trigger hand A jump, B dodge, stick click reload; other hand X next weapon, Y fly, trigger
// a quick ninja star, stick click dirt bike; menu pauses; left stick moves, right stick snap-turns.
// "Calibrate gun" (aim the stock where you look) fixes the angle a stock holds the controller at;
// "switch gun hand" puts the trigger in the other hand. Both are kept in LocalState\gun.txt.
//
// The PSVR Aim controller itself is a PlayStation accessory tracked by the PlayStation Camera; it is
// not used here. Xbox: Developer Mode has no headset runtime, so there the controller works as before.
#include "pch.h"
#include "Game.h"

using namespace DirectX;
using namespace winrt;
using namespace winrt::Windows::Gaming::Input;

namespace
{
    XMFLOAT3 Add(XMFLOAT3 a, XMFLOAT3 b) { return XMFLOAT3(a.x + b.x, a.y + b.y, a.z + b.z); }
    XMFLOAT3 Sub(XMFLOAT3 a, XMFLOAT3 b) { return XMFLOAT3(a.x - b.x, a.y - b.y, a.z - b.z); }
    XMFLOAT3 Mul(XMFLOAT3 a, float s) { return XMFLOAT3(a.x * s, a.y * s, a.z * s); }
    float Len(XMFLOAT3 a) { return std::sqrt(a.x * a.x + a.y * a.y + a.z * a.z); }
    XMFLOAT3 Norm(XMFLOAT3 a) { float l = Len(a); return l > 1e-5f ? Mul(a, 1.0f / l) : XMFLOAT3(0, 0, -1); }
    float Dot(XMFLOAT3 a, XMFLOAT3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

    // Distance from p to the segment a-b, and where on it (0..1).
    float SegmentDistance(XMFLOAT3 p, XMFLOAT3 a, XMFLOAT3 b, float& t)
    {
        XMFLOAT3 ab = Sub(b, a);
        float l2 = Dot(ab, ab);
        t = l2 > 1e-8f ? std::clamp(Dot(Sub(p, a), ab) / l2, 0.0f, 1.0f) : 0.0f;
        return Len(Sub(p, Add(a, Mul(ab, t))));
    }

    XMMATRIX PoseMatrix(XrPosef const& p)
    {
        XMVECTOR q = XMVectorSet(p.orientation.x, p.orientation.y, p.orientation.z, p.orientation.w);
        return XMMatrixRotationQuaternion(q) * XMMatrixTranslation(p.position.x, p.position.y, p.position.z);
    }

    // A frame at 'from' whose +Z runs along 'dir' (DrawWeapon's grip: +Z down the barrel).
    XMMATRIX BarrelFrame(XMFLOAT3 from, XMFLOAT3 dir)
    {
        XMVECTOR d = XMVector3Normalize(XMLoadFloat3(&dir));
        XMVECTOR up = std::fabs(XMVectorGetY(d)) > 0.97f ? XMVectorSet(0, 0, 1, 0) : XMVectorSet(0, 1, 0, 0);
        return XMMatrixRotationY(XM_PI) * XMMatrixInverse(nullptr, XMMatrixLookToRH(XMLoadFloat3(&from), d, up));
    }

    constexpr float BladeLength = 0.95f;
    constexpr float SwingSpeed = 2.4f;    // m/s at the hand that counts as a cut
    constexpr float SnapTurn = 0.5236f;   // 30 degrees
}

namespace Sentinel
{
    bool Game::XrHandsInPlay() const
    {
        return m_xr.Running() && m_xrBaseOk && m_xr.Input().Ready() && m_xr.Input().Any() && m_state == State::Playing;
    }

    // ------------------------------------------------------------------ each frame, before the buttons are read
    void Game::UpdateXrHands(float dt)
    {
        m_gunAimOk = false;
        m_bladeOk = false;
        m_handOn[0] = m_handOn[1] = false;
        m_swordCooldown = std::max(0.0f, m_swordCooldown - dt);
        if (!m_xr.Running() || !m_xrBaseOk || !m_xr.Input().Ready() || !m_xr.Input().Any()) { m_starHeld = false; return; }
        LoadGun();
        auto& in = m_xr.Input();
        const int T = m_gunSetup.trigger, O = T == XiXr::Right ? XiXr::Left : XiXr::Right;
        XiXr::HandState const& t = in.Hand(T);
        XiXr::HandState const& o = in.Hand(O);
        XMMATRIX base = XMLoadFloat4x4(&m_xrBase);
        for (int h = 0; h < 2; ++h)
        {
            XiXr::HandState const& s = in.Hand(h);
            m_handOn[h] = s.active && s.gripValid;
            if (!m_handOn[h]) continue;
            XMStoreFloat4x4(&m_handWorld[h], PoseMatrix(s.grip) * base);
            XMStoreFloat3(&m_handVel[h], XMVector3TransformNormal(XMVectorSet(s.gripVelocity.x, s.gripVelocity.y, s.gripVelocity.z, 0), base));
        }

        // The controllers are a game controller too, so every menu and move works.
        m_hasController = true;
        auto add = [&](bool on, GamepadButtons b) { if (on) m_pad.Buttons = m_pad.Buttons | b; };
        auto stick = [&](double& x, double& y, XrVector2f s) { if (s.x * s.x + s.y * s.y > x * x + y * y) { x = s.x; y = s.y; } };
        if (m_state != State::Playing)
        {
            add(t.triggerOn || o.triggerOn || t.primary || o.primary, GamepadButtons::A);
            add(t.secondary || o.secondary || t.squeezeOn || o.squeezeOn, GamepadButtons::B);
            add(t.menu || o.menu, GamepadButtons::Menu);
            XrVector2f s = std::fabs(o.stick.x) + std::fabs(o.stick.y) > std::fabs(t.stick.x) + std::fabs(t.stick.y) ? o.stick : t.stick;
            stick(m_pad.LeftThumbstickX, m_pad.LeftThumbstickY, s);
            m_starHeld = false;
            return;
        }
        add(t.primary, GamepadButtons::A);
        add(t.secondary, GamepadButtons::B);
        add(t.stickClick, GamepadButtons::DPadRight);       // reload
        add(o.primary, GamepadButtons::RightShoulder);      // next weapon
        add(o.secondary, GamepadButtons::Y);                // fly
        add(o.stickClick, GamepadButtons::DPadUp);          // dirt bike
        add(o.triggerOn && !o.squeezeOn, GamepadButtons::LeftShoulder);   // a quick ninja star (not while steadying the stock)
        add(o.menu, GamepadButtons::Menu);
        add(t.menu, GamepadButtons::DPadDown);              // visor pulse (controllers with a second menu button)
        m_pad.RightTrigger = std::max<double>(m_pad.RightTrigger, t.trigger);
        XiXr::HandState const& leftHand = in.Hand(XiXr::Left);
        XiXr::HandState const& rightHand = in.Hand(XiXr::Right);
        stick(m_pad.LeftThumbstickX, m_pad.LeftThumbstickY, leftHand.stick);

        // Snap turn on the right stick (smooth turning makes many people feel sick in a headset).
        float rx = rightHand.stick.x;
        if (std::fabs(rx) < 0.35f) m_xrSnapReady = true;
        else if (m_xrSnapReady && std::fabs(rx) > 0.7f) { m_yaw += rx > 0.0f ? SnapTurn : -SnapTurn; m_xrSnapReady = false; }

        if (!m_handOn[T]) return;
        XMMATRIX tWorld = XMLoadFloat4x4(&m_handWorld[T]);

        if (m_weapon == Weapon::Sword)
        {
            // The blade along the hand (-Z of the grip). A fast swing cuts.
            XMStoreFloat3(&m_bladeHilt, XMVector3TransformCoord(XMVectorSet(0, 0, -0.08f, 1), tWorld));
            XMStoreFloat3(&m_bladeTip, XMVector3TransformCoord(XMVectorSet(0, 0, -0.08f - BladeLength, 1), tWorld));
            m_bladeOk = true;
            float speed = Len(m_handVel[T]);
            if (speed > SwingSpeed && m_swordCooldown <= 0.0f)
            {
                if (!m_swingSound) { m_audio.Play(Sfx::Slash, 0.6f, 0.9f + 0.2f * Rand()); m_swingSound = true; }
                if (SwordSweep(m_bladeHilt, m_bladeTip, m_handVel[T]))
                {
                    m_swordCooldown = 0.3f;
                    in.Buzz(T, 0.9f, 0.08f);
                }
            }
            else if (speed < SwingSpeed * 0.5f) m_swingSound = false;
            m_starHeld = false;
            m_shotsSeen = m_shotsFired;
            return;
        }

        // Guns and stars: the stock's aim line (or the trigger hand's pointer), into the world.
        XiXr::GunRay ray = XiXr::GunAim(in, m_gunSetup);
        if (ray.valid)
        {
            XMStoreFloat3(&m_gunFrom, XMVector3TransformCoord(XMVectorSet(ray.origin.x, ray.origin.y, ray.origin.z, 1), base));
            XMStoreFloat3(&m_gunDir, XMVector3Normalize(XMVector3TransformNormal(XMVectorSet(ray.dir.x, ray.dir.y, ray.dir.z, 0), base)));
            m_gunAimOk = true;
            m_twoHanded = ray.twoHanded;
        }

        // Ninja stars: hold the grip button and throw with your arm.
        if (m_weapon == Weapon::Stars)
        {
            if (t.squeezePressed && m_starCount > 0) { m_starHeld = true; in.Buzz(T, 0.3f, 0.03f); }
            if (t.squeezeReleased && m_starHeld)
            {
                m_starHeld = false;
                XMFLOAT3 v = m_handVel[T];
                if (Len(v) > 1.8f)
                {
                    bool saved = m_gunAimOk;
                    XMFLOAT3 from = m_gunFrom, dir = m_gunDir;
                    XMStoreFloat3(&m_gunFrom, tWorld.r[3]);
                    m_gunDir = Norm(Add(Norm(v), XMFLOAT3(0, 0.05f, 0)));
                    m_gunAimOk = true;
                    m_fireCooldown = 0.0f;
                    ThrowStar();
                    m_gunAimOk = saved;
                    m_gunFrom = from;
                    m_gunDir = dir;
                }
            }
        }
        else m_starHeld = false;

        // Rumble with every shot: the trigger hand, and the front hand on the stock.
        if (m_shotsFired > m_shotsSeen)
        {
            float k = m_weapon == Weapon::Rifle ? 0.35f : 0.6f;
            in.Buzz(T, k, 0.03f);
            if (m_twoHanded) in.Buzz(O, k * 0.6f, 0.03f);
        }
        m_shotsSeen = m_shotsFired;
    }

    // A swing of the VR sword: what the blade passes through is cut; bolts near it go back.
    bool Game::SwordSweep(XMFLOAT3 hilt, XMFLOAT3 tip, XMFLOAT3 velocity)
    {
        bool hit = false;
        XMFLOAT3 push = Norm(XMFLOAT3(velocity.x, 0.0f, velocity.z));
        for (int i = 0; i < static_cast<int>(m_enemies.size()); ++i)
        {
            Enemy const& e = m_enemies[i];
            if (!e.alive) continue;
            float tt;
            XMFLOAT3 c = EnemyCentre(e);
            float d = std::min(SegmentDistance(c, hilt, tip, tt), SegmentDistance(e.pos, hilt, tip, tt));
            if (d > EnemyRadius(e) + 0.35f) continue;
            bool core = e.kind == EnemyKind::Warden && e.coreOpen > 0.3f;
            float dmg = e.kind == EnemyKind::Warden ? (core ? 180.0f : 60.0f) : 95.0f;
            DamageEnemy(i, dmg, Add(hilt, Mul(Sub(tip, hilt), tt)), core);
            if (i < static_cast<int>(m_enemies.size()) && m_enemies[i].alive && m_enemies[i].kind != EnemyKind::Warden)
                m_enemies[i].vel = Add(m_enemies[i].vel, Mul(push, 5.0f));
            hit = true;
        }
        for (auto& b : m_bolts)
        {
            if (b.deflected || b.kind == BoltKind::Missile) continue;
            float tt;
            if (SegmentDistance(b.pos, hilt, tip, tt) > 0.6f) continue;
            b.deflected = true;
            b.vel = Mul(Norm(Mul(b.vel, -1.0f)), Len(b.vel) * 1.4f);   // back the way it came
            b.damage = 45.0f;
            b.life = 3.0f;
            Sparks(b.pos, XMFLOAT3(0.4f, 0.9f, 1.0f), 12, 4.0f);
            m_audio.Play(Sfx::Deflect, 0.8f, Rand(0.9f, 1.2f));
            hit = true;
        }
        for (auto& tg : m_targets)
        {
            float tt;
            if (!tg.alive || tg.pop < 0.5f || SegmentDistance(Add(tg.pos, XMFLOAT3(0, 1.6f, 0)), hilt, tip, tt) > 0.6f) continue;
            tg.alive = false;
            tg.hitTime = 0.0f;
            ++m_combo;
            m_comboTime = 2.5f;
            m_score += tg.points * 2;   // blade hits count double on the range
            Shards(Add(tg.pos, XMFLOAT3(0, 1.6f, 0)), 10, 4.0f, XMFLOAT3(0.3f, 0.9f, 1.0f));
            m_audio.Play(Sfx::TargetHit, 0.8f, 1.1f);
            hit = true;
        }
        for (auto& r : m_relays)
        {
            float tt;
            if (!r.alive || SegmentDistance(Add(r.pos, XMFLOAT3(0, 1.5f, 0)), hilt, tip, tt) > 1.6f) continue;
            r.hp -= 80.0f;
            r.hitFlash = 1.0f;
            hit = true;
            if (r.hp <= 0.0f)
            {
                r.alive = false;
                Explosion(Add(r.pos, XMFLOAT3(0, 2.5f, 0)), 1.8f);
            }
        }
        if (hit) { m_shake = std::max(m_shake, 0.2f); m_audio.Play(Sfx::Hit, 0.9f); }
        return hit;
    }

    // ------------------------------------------------------------------ drawing (inside DrawArms)
    void Game::DrawXrHands()
    {
        m_gunMuzzleOk = false;
        const int T = m_gunSetup.trigger;
        for (int h = 0; h < 2; ++h)
        {
            if (!m_handOn[h]) continue;
            XMMATRIX w = XMLoadFloat4x4(&m_handWorld[h]);
            // Your controller: a dark grip with a glowing ring.
            DrawMesh(MeshKind::Cube, XMMatrixScaling(0.045f, 0.05f, 0.13f) * w, XMFLOAT3(0.08f, 0.085f, 0.1f), 0.0f, SurfSolid, 0.6f, 60.0f);
            DrawMesh(MeshKind::Cylinder, XMMatrixScaling(0.07f, 0.012f, 0.07f) * XMMatrixRotationX(XM_PIDIV2) * XMMatrixTranslation(0, 0, -0.08f) * w,
                     h == T ? XMFLOAT3(0.25f, 0.85f, 1.0f) : XMFLOAT3(0.4f, 1.0f, 0.75f), 1.5f, SurfEmissive);
        }
        if (!m_handOn[T]) return;
        XMMATRIX tWorld = XMLoadFloat4x4(&m_handWorld[T]);

        if (m_weapon == Weapon::Sword)
        {
            if (!m_swordLoaded && !HasModel(ModelKind::Sword)) return;
            // The blade runs along your hand.
            XMMATRIX sword = XMMatrixRotationX(-XM_PIDIV2) * XMMatrixTranslation(0, 0, -0.08f) * tWorld;
            float glow = std::min(1.0f, Len(m_handVel[T]) / 5.0f);
            if (HasModel(ModelKind::Sword))
                DrawModel(ModelKind::Sword, XMMatrixRotationX(-XM_PIDIV2) * XMMatrixTranslation(0, 0.4f, 0) * sword, 0.9f, glow * 2.0f);
            else
            {
                DrawRaw(m_swordVB.get(), m_swordIB.get(), DXGI_FORMAT_R32_UINT, m_swordParts[0].start, m_swordParts[0].count, sword,
                        XMFLOAT3(0.8f, 0.86f, 0.95f), 0.4f + glow * 2.5f, SurfSolid, 1.0f, 140.0f, 1.0f, XMFLOAT4(0, 0, 0, 0), m_whiteTex.get());
                DrawRaw(m_swordVB.get(), m_swordIB.get(), DXGI_FORMAT_R32_UINT, m_swordParts[1].start, m_swordParts[1].count, sword,
                        XMFLOAT3(0.08f, 0.08f, 0.09f), 0.0f, SurfSolid, 0.6f, 60.0f, 1.0f, XMFLOAT4(0, 0, 0, 0), m_whiteTex.get());
            }
            return;
        }
        if (m_weapon == Weapon::Stars)
        {
            if (m_starCount > 0) DrawStarShape(XMMatrixTranslation(0, 0.02f, -0.06f) * tWorld, m_starHeld ? 1.0f : 0.4f);
            return;
        }
        if (!m_gunAimOk) return;
        // The gun lies along the aim line, from the rear hand.
        XMMATRIX grip = BarrelFrame(m_gunFrom, m_gunDir);
        DrawWeapon(m_weapon, grip, m_weapon == Weapon::Blaster ? m_heat : 0.4f);
        float len = m_weapon == Weapon::Blaster ? 0.47f : 0.84f;
        XMStoreFloat3(&m_gunMuzzle, XMVector3TransformCoord(XMVectorSet(0, 0, len, 1), grip));
        m_gunMuzzleOk = true;
        // Laser sight: a thin beam to where the shot would land.
        float dist = RayWorld(m_gunMuzzle, m_gunDir, 60.0f);
        XMFLOAT3 color = m_weapon == Weapon::Blaster ? XMFLOAT3(0.25f, 0.8f, 1.0f) : XMFLOAT3(0.45f, 1.0f, 0.75f);
        DrawLine(m_gunMuzzle, Add(m_gunMuzzle, Mul(m_gunDir, dist)), 0.004f, color, 2.0f);
    }

    // ------------------------------------------------------------------ calibration
    void Game::LoadGun()
    {
        if (m_gunLoaded) return;
        m_gunLoaded = true;
        try
        {
            std::wstring folder(winrt::Windows::Storage::ApplicationData::Current().LocalFolder().Path().c_str());
            bool on = true;
            XiXr::LoadGun(m_gunSetup, on, folder + L"\\gun.txt");
        }
        catch (...) {}
    }

    void Game::SaveGun()
    {
        try
        {
            std::wstring folder(winrt::Windows::Storage::ApplicationData::Current().LocalFolder().Path().c_str());
            XiXr::SaveGun(m_gunSetup, true, folder + L"\\gun.txt");
        }
        catch (...) {}
    }

    std::wstring Game::CalibrateGunAim()
    {
        LoadGun();
        if (IsXboxConsole()) return L"The gun stock needs VR controllers in a headset on a PC.";
        XrPosef head{};
        if (!m_xr.Running() || !m_xr.HeadPose(head)) return L"Put the headset on first, then aim the gun where you look and say calibrate gun.";
        XrVector3f before = m_gunSetup.localAim;
        m_gunSetup.localAim = XiXr::CalibrateGun(m_xr.Input(), m_gunSetup, XiXr::Forward(head));
        if (before.x == m_gunSetup.localAim.x && before.y == m_gunSetup.localAim.y && before.z == m_gunSetup.localAim.z)
            return L"I couldn't calibrate. Hold the gun up, aim it where you look, and say calibrate gun again.";
        SaveGun();
        return L"Gun calibrated. It shoots where it points.";
    }

    std::wstring Game::SwapGunHand()
    {
        LoadGun();
        m_gunSetup.trigger = m_gunSetup.trigger == XiXr::Right ? XiXr::Left : XiXr::Right;
        m_gunSetup.localAim = XrVector3f{ 0.0f, 0.0f, -1.0f };   // the other controller needs its own calibration
        SaveGun();
        return m_gunSetup.trigger == XiXr::Right ? L"Trigger in your right hand. Say calibrate gun to aim it." : L"Trigger in your left hand. Say calibrate gun to aim it.";
    }
}

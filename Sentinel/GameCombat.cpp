// XiRo: Sentinel - XiRo's weapons and the machines.
//
// Weapons: the arm blaster (built into XiRo's forearm, never runs dry, overheats), the energy rifle
// (full auto, 36-cell clip, picks up cells from wrecks), XiRo's sword (cuts and knocks bolts back)
// and the ninja stars from XiWorld (curve toward a machine, grow back over time).
// Machines: hover drones, sentry walkers, crushers and the Warden. All original designs.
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
    float LenXZ(XMFLOAT3 a) { return std::sqrt(a.x * a.x + a.z * a.z); }
    XMFLOAT3 Norm(XMFLOAT3 a) { float l = Len(a); return l > 1e-5f ? Mul(a, 1.0f / l) : XMFLOAT3(0, 0, -1); }
    float Dot(XMFLOAT3 a, XMFLOAT3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
    XMFLOAT3 Cross(XMFLOAT3 a, XMFLOAT3 b) { return XMFLOAT3(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x); }
    XMFLOAT3 Lerp(XMFLOAT3 a, XMFLOAT3 b, float t) { return XMFLOAT3(a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t); }

    float WrapAngle(float a)
    {
        while (a > XM_PI) a -= XM_2PI;
        while (a < -XM_PI) a += XM_2PI;
        return a;
    }

    // Distance along a ray (unit dir) to a sphere, or -1.
    float RaySphere(XMFLOAT3 o, XMFLOAT3 d, XMFLOAT3 c, float r)
    {
        XMFLOAT3 oc = Sub(o, c);
        float b = Dot(oc, d);
        float cc = Dot(oc, oc) - r * r;
        float h = b * b - cc;
        if (h < 0.0f) return -1.0f;
        h = std::sqrt(h);
        float t = -b - h;
        if (t < 0.0f) t = -b + h;
        return t >= 0.0f ? t : -1.0f;
    }

    const XMFLOAT3 BlasterColor(0.25f, 0.8f, 1.0f);
    const XMFLOAT3 RifleColor(0.45f, 1.0f, 0.75f);
    const XMFLOAT3 BoltColor(1.0f, 0.25f, 0.12f);

    constexpr float SlashTime = 0.32f;
}

namespace Sentinel
{
    // ------------------------------------------------------------------ helpers

    XMFLOAT3 Game::EnemyCentre(Enemy const& e) const
    {
        switch (e.kind)
        {
        case EnemyKind::Drone: return e.pos;
        case EnemyKind::Sentry: return Add(e.pos, XMFLOAT3(0, 1.2f, 0));
        case EnemyKind::Crusher: return Add(e.pos, XMFLOAT3(0, 1.6f, 0));
        default: return Add(e.pos, XMFLOAT3(0, 5.0f, 0));
        }
    }

    float Game::EnemyRadius(Enemy const& e) const
    {
        switch (e.kind)
        {
        case EnemyKind::Drone: return 0.6f;
        case EnemyKind::Sentry: return 0.65f;
        case EnemyKind::Crusher: return 1.15f;
        default: return 3.0f;
        }
    }

    int Game::AliveEnemies() const
    {
        int n = 0;
        for (auto const& e : m_enemies) if (e.alive) ++n;
        return n;
    }

    int Game::RayEnemies(XMFLOAT3 from, XMFLOAT3 dir, float maxDist, float& dist, bool& weak) const
    {
        int best = -1;
        dist = maxDist;
        weak = false;
        for (int i = 0; i < static_cast<int>(m_enemies.size()); ++i)
        {
            Enemy const& e = m_enemies[i];
            if (!e.alive) continue;
            // Weak spots first: sentry and crusher heads, the Warden's core when it is open.
            float fwdX = std::sin(e.yaw), fwdZ = -std::cos(e.yaw);
            if (e.kind == EnemyKind::Sentry || e.kind == EnemyKind::Crusher)
            {
                XMFLOAT3 head = Add(e.pos, e.kind == EnemyKind::Sentry ? XMFLOAT3(0, 2.05f, 0) : XMFLOAT3(fwdX * 0.3f, 2.95f, fwdZ * 0.3f));
                float t = RaySphere(from, dir, head, e.kind == EnemyKind::Sentry ? 0.3f : 0.38f);
                if (t >= 0.0f && t < dist) { dist = t; best = i; weak = true; }
            }
            if (e.kind == EnemyKind::Warden && e.coreOpen > 0.3f)
            {
                XMFLOAT3 core = Add(e.pos, XMFLOAT3(fwdX * 2.4f, 5.0f, fwdZ * 2.4f));
                float t = RaySphere(from, dir, core, 1.0f);
                if (t >= 0.0f && t < dist) { dist = t; best = i; weak = true; }
            }
            float t = RaySphere(from, dir, EnemyCentre(e), EnemyRadius(e));
            if (e.kind == EnemyKind::Sentry || e.kind == EnemyKind::Crusher)
            {
                // Tall bodies: a second sphere for the legs.
                float t2 = RaySphere(from, dir, Add(e.pos, XMFLOAT3(0, 0.5f, 0)), EnemyRadius(e) * 0.8f);
                if (t2 >= 0.0f && (t < 0.0f || t2 < t)) t = t2;
            }
            if (e.kind == EnemyKind::Warden)
            {
                float t2 = RaySphere(from, dir, Add(e.pos, XMFLOAT3(0, 1.8f, 0)), 2.4f);
                if (t2 >= 0.0f && (t < 0.0f || t2 < t)) t = t2;
            }
            if (t >= 0.0f && t < dist) { dist = t; best = i; weak = false; }
        }
        return best;
    }

    int Game::RayTargets(XMFLOAT3 from, XMFLOAT3 dir, float maxDist, float& dist) const
    {
        int best = -1;
        dist = maxDist;
        for (int i = 0; i < static_cast<int>(m_targets.size()); ++i)
        {
            Target const& t = m_targets[i];
            if (!t.alive || t.pop < 0.5f) continue;
            float d = RaySphere(from, dir, Add(t.pos, XMFLOAT3(0, 1.6f, 0)), 0.55f);
            if (d >= 0.0f && d < dist) { dist = d; best = i; }
        }
        return best;
    }

    int Game::RayRelays(XMFLOAT3 from, XMFLOAT3 dir, float maxDist, float& dist) const
    {
        int best = -1;
        dist = maxDist;
        for (int i = 0; i < static_cast<int>(m_relays.size()); ++i)
        {
            Relay const& r = m_relays[i];
            if (!r.alive) continue;
            float d = RaySphere(from, dir, Add(r.pos, XMFLOAT3(0, 2.5f, 0)), 1.6f);
            if (d >= 0.0f && d < dist) { dist = d; best = i; }
        }
        return best;
    }

    // Where XiRo aims: the head in the headset, else the camera; aim assist bends it a little
    // toward a machine just off the crosshair (controller only).
    XMFLOAT3 Game::AimDirection() const
    {
        if (m_gunAimOk) return m_gunDir;   // 0.2: VR controllers / gun stock aim themselves
        XMFLOAT3 dir = m_camFwd;
        if (!m_aimAssist || m_keys.Captured()) return dir;
        float bestDot = std::cos(m_aim > 0.5f ? 0.035f : 0.055f);
        XMFLOAT3 best = dir;
        bool found = false;
        for (auto const& e : m_enemies)
        {
            if (!e.alive) continue;
            XMFLOAT3 d = Sub(EnemyCentre(e), m_camPos);
            float l = Len(d);
            if (l > 70.0f || l < 1.0f) continue;
            XMFLOAT3 n = Mul(d, 1.0f / l);
            float dot = Dot(n, dir);
            if (dot > bestDot && LineOfSight(m_camPos, EnemyCentre(e))) { bestDot = dot; best = n; found = true; }
        }
        return found ? Norm(Lerp(dir, best, 0.6f)) : dir;
    }

    XMFLOAT3 Game::MuzzlePosition() const
    {
        XMFLOAT3 fwd = m_camFwd;
        XMFLOAT3 right = Norm(Cross(fwd, XMFLOAT3(0, 1, 0)));
        XMFLOAT3 up = Cross(right, fwd);
        if (m_camBlend > 0.5f)
        {
            // Third person: from XiRo's right hand.
            XMFLOAT3 body(std::sin(m_yaw), 0.0f, -std::cos(m_yaw));
            XMFLOAT3 side = Norm(Cross(body, XMFLOAT3(0, 1, 0)));
            return Add(Add(m_pos, XMFLOAT3(0, 1.35f, 0)), Add(Mul(side, 0.32f), Mul(body, 0.75f)));
        }
        if (m_gunMuzzleOk) return m_gunMuzzle;
        float side = 0.2f * (1.0f - m_aim);
        return Add(m_camPos, Add(Add(Mul(fwd, 0.7f), Mul(right, side)), Mul(up, -0.16f + 0.08f * m_aim)));
    }

    // ------------------------------------------------------------------ weapons

    void Game::SelectWeapon(Weapon w, bool announce)
    {
        if (w == m_weapon) return;
        m_weapon = w;
        m_weaponSwap = 1.0f;
        m_reload = -1.0f;
        m_audio.Play(Sfx::Swap, 0.6f);
        if (announce)
        {
            const wchar_t* names[4] = { L"Arm blaster.", L"Energy rifle.", L"Sword.", L"Ninja stars." };
            Reply(names[static_cast<int>(w)]);
        }
    }

    void Game::NextWeapon(int dir)
    {
        int n = static_cast<int>(Weapon::Count);
        SelectWeapon(static_cast<Weapon>((static_cast<int>(m_weapon) + n + dir) % n), false);
    }

    void Game::Reload()
    {
        if (m_weapon != Weapon::Rifle || m_reload >= 0.0f || m_clip >= ClipSize) return;
        if (m_cells <= 0) { m_audio.Play(Sfx::Empty, 0.6f); return; }
        m_reload = 0.0f;
        m_audio.Play(Sfx::Reload, 0.8f);
    }

    void Game::VisorPulse()
    {
        if (m_visorCooldown > 0.0f) { m_audio.Play(Sfx::Empty, 0.4f, 1.4f); return; }
        m_visor = 5.0f;
        m_visorCooldown = 12.0f;
        int n = 0;
        for (auto& e : m_enemies)
            if (e.alive && Len(Sub(e.pos, m_pos)) < 140.0f) { e.marked = 6.0f; ++n; }
        m_audio.Play(Sfx::Scan, 0.8f);
        Shockwave(m_pos, 6.0f, XMFLOAT3(0.2f, 0.8f, 1.0f));
        (void)n;
    }

    void Game::Fire()
    {
        if (m_respawnTimer > 0.0f || m_weaponSwap > 0.35f) return;
        switch (m_weapon)
        {
        case Weapon::Blaster:
        {
            if (m_overheated || m_fireCooldown > 0.0f) { if (m_overheated) m_audio.Play(Sfx::Empty, 0.4f, 0.8f); return; }
            m_fireCooldown = 0.16f;
            m_heat = std::min(1.0f, m_heat + 0.11f);
            if (m_heat >= 1.0f) { m_overheated = true; m_audio.Play(Sfx::Overheat, 0.9f); Sparks(MuzzlePosition(), XMFLOAT3(1.0f, 0.5f, 0.2f), 20, 3.0f); }
            FireHitscan(26.0f, 0.004f, BlasterColor, 0.05f);
            m_audio.Play(Sfx::Blaster, 0.75f, Rand(0.95f, 1.06f) + m_heat * 0.15f);
            m_recoil = std::min(1.0f, m_recoil + 0.55f);
            break;
        }
        case Weapon::Rifle:
        {
            if (m_reload >= 0.0f || m_fireCooldown > 0.0f) return;
            if (m_clip <= 0) { Reload(); if (m_reload < 0.0f) m_audio.Play(Sfx::Empty, 0.5f); return; }
            m_fireCooldown = 0.085f;
            --m_clip;
            FireHitscan(11.0f, 0.01f + m_spread, RifleColor, 0.03f);
            m_spread = std::min(0.04f, m_spread + 0.0035f);
            m_audio.Play(Sfx::Rifle, 0.55f, Rand(0.95f, 1.08f));
            m_recoil = std::min(1.0f, m_recoil + 0.3f);
            if (!m_xr.Running()) m_pitch = std::min(1.35f, m_pitch + 0.0035f * (1.0f - 0.5f * m_aim));
            if (m_clip == 0) Reload();
            break;
        }
        case Weapon::Sword: Slash(); break;
        case Weapon::Stars: ThrowStar(); break;
        default: break;
        }
    }

    void Game::FireHitscan(float damage, float spread, XMFLOAT3 color, float width)
    {
        ++m_shotsFired;
        m_muzzle = 1.0f;
        XMFLOAT3 dir = AimDirection();
        float s = spread * (1.0f - 0.7f * m_aim);
        if (s > 0.0f)
        {
            XMFLOAT3 right = Norm(Cross(dir, XMFLOAT3(0, 1, 0)));
            XMFLOAT3 up = Cross(right, dir);
            float a = Rand(0.0f, XM_2PI), r = s * std::sqrt(Rand());
            dir = Norm(Add(dir, Add(Mul(right, std::cos(a) * r), Mul(up, std::sin(a) * r))));
        }
        XMFLOAT3 origin = m_gunAimOk ? m_gunFrom : m_camPos;   // from the gun in your hands (0.2)
        const float range = 220.0f;
        float worldDist = RayWorld(origin, dir, range);
        float eDist, tDist, rDist;
        bool weak = false;
        int enemy = RayEnemies(origin, dir, worldDist, eDist, weak);
        int target = RayTargets(origin, dir, worldDist, tDist);
        int relay = RayRelays(origin, dir, worldDist, rDist);
        float hitDist = worldDist;
        int hitKind = 0;   // 0 world, 1 enemy, 2 target, 3 relay
        if (enemy >= 0 && eDist < hitDist) { hitDist = eDist; hitKind = 1; }
        if (target >= 0 && tDist < hitDist) { hitDist = tDist; hitKind = 2; }
        if (relay >= 0 && rDist < hitDist) { hitDist = rDist; hitKind = 3; }
        XMFLOAT3 hit = Add(origin, Mul(dir, hitDist));

        Tracer t;
        t.from = MuzzlePosition();
        t.to = hit;
        t.color = color;
        t.width = width;
        t.life = 0.07f;
        m_tracers.push_back(t);

        switch (hitKind)
        {
        case 1:
            DamageEnemy(enemy, damage * (weak ? 2.0f : 1.0f), hit, weak);
            ++m_shotsHit;
            break;
        case 2:
        {
            Target& tg = m_targets[target];
            tg.alive = false;
            tg.hitTime = 0.0f;
            ++m_combo;
            m_comboTime = 2.5f;
            int pts = static_cast<int>(tg.points * (1.0f + 0.1f * std::min(m_combo - 1, 10)));
            m_score += pts;
            ++m_shotsHit;
            m_hitMarker = 0.25f;
            m_hitWeak = false;
            Shards(Add(tg.pos, XMFLOAT3(0, 1.6f, 0)), 10, 4.0f, XMFLOAT3(0.3f, 0.9f, 1.0f));
            Sparks(Add(tg.pos, XMFLOAT3(0, 1.6f, 0)), XMFLOAT3(0.3f, 0.9f, 1.0f), 25, 5.0f);
            m_audio.Play(Sfx::TargetHit, 0.8f, 1.0f + 0.04f * std::min(m_combo, 10));
            break;
        }
        case 3:
        {
            Relay& r = m_relays[relay];
            r.hp -= damage;
            r.hitFlash = 1.0f;
            ++m_shotsHit;
            m_hitMarker = 0.2f;
            m_hitWeak = false;
            Sparks(hit, XMFLOAT3(1.0f, 0.4f, 0.8f), 8, 4.0f);
            m_audio.Play(Sfx::Clank, 0.5f, Rand(0.9f, 1.1f));
            if (r.hp <= 0.0f && r.alive)
            {
                r.alive = false;
                Explosion(Add(r.pos, XMFLOAT3(0, 2.5f, 0)), 1.8f);
                Shards(Add(r.pos, XMFLOAT3(0, 2.5f, 0)), 24, 9.0f, XMFLOAT3(0.18f, 0.16f, 0.2f));
            }
            break;
        }
        default:
            if (hitDist < range - 0.1f)
            {
                Sparks(hit, color, 6, 3.0f);
                Particle scorch;
                scorch.pos = hit;
                scorch.size = 0.25f;
                scorch.color = XMFLOAT4(color.x * 2.0f, color.y * 2.0f, color.z * 2.0f, 1.0f);
                scorch.life = scorch.maxLife = 0.12f;
                m_particles.push_back(scorch);
            }
            break;
        }
    }

    void Game::ThrowStar()
    {
        if (m_starCount <= 0 || m_respawnTimer > 0.0f) { m_audio.Play(Sfx::Empty, 0.4f, 1.3f); return; }
        if (m_fireCooldown > 0.0f && m_weapon == Weapon::Stars) return;
        if (m_weapon == Weapon::Stars) m_fireCooldown = 0.22f;
        --m_starCount;
        XMFLOAT3 dir = AimDirection();
        Star s;
        XMFLOAT3 right = Norm(Cross(m_camFwd, XMFLOAT3(0, 1, 0)));
        s.pos = Add(Add(m_camPos, Mul(m_camFwd, 0.6f)), Add(Mul(right, m_weapon == Weapon::Stars ? 0.15f : -0.25f), XMFLOAT3(0, -0.15f, 0)));
        if (m_camBlend > 0.5f) s.pos = Add(m_pos, XMFLOAT3(0, 1.4f, 0));
        if (m_gunAimOk) s.pos = Add(m_gunFrom, Mul(dir, 0.15f));   // from your hand (0.2)
        s.vel = Mul(dir, 40.0f);
        // Curve toward the machine nearest the crosshair.
        float bestDot = 0.96f;
        for (int i = 0; i < static_cast<int>(m_enemies.size()); ++i)
        {
            Enemy const& e = m_enemies[i];
            if (!e.alive) continue;
            XMFLOAT3 d = Sub(EnemyCentre(e), s.pos);
            float l = Len(d);
            if (l > 70.0f) continue;
            float dot = Dot(Mul(d, 1.0f / l), dir);
            if (dot > bestDot) { bestDot = dot; s.target = i; }
        }
        m_stars.push_back(s);
        ++m_shotsFired;
        m_recoil = std::min(1.0f, m_recoil + 0.4f);
        m_audio.Play(Sfx::StarThrow, 0.7f, Rand(0.95f, 1.1f));
    }

    void Game::Slash()
    {
        if (m_slash >= 0.0f && m_slash < 0.65f) return;
        m_slash = 0.0f;
        m_slashSide ^= 1;
        m_slashHit = false;
        m_audio.Play(Sfx::Slash, 0.9f, 0.9f + 0.2f * Rand());
    }

    void Game::SlashHit()
    {
        XMFLOAT3 chest = Add(m_pos, XMFLOAT3(0, 1.2f, 0));
        XMFLOAT3 fwd = Norm(XMFLOAT3(m_camFwd.x, 0.0f, m_camFwd.z));
        auto inArc = [&](XMFLOAT3 p, float reach)
        {
            XMFLOAT3 d = Sub(p, chest);
            float l = Len(d);
            if (l > reach) return false;
            if (l < 1.2f) return true;
            XMFLOAT3 flat = Norm(XMFLOAT3(d.x, 0.0f, d.z));
            return Dot(flat, fwd) > 0.3f;
        };
        bool hit = false;
        for (int i = 0; i < static_cast<int>(m_enemies.size()); ++i)
        {
            Enemy const& e = m_enemies[i];
            if (!e.alive) continue;
            float reach = 3.4f + EnemyRadius(e);
            if (!inArc(EnemyCentre(e), reach) && !inArc(e.pos, reach)) continue;
            float dmg = e.kind == EnemyKind::Warden ? (e.coreOpen > 0.3f ? 180.0f : 60.0f) : 95.0f;
            DamageEnemy(i, dmg, Lerp(chest, EnemyCentre(e), 0.7f), e.kind == EnemyKind::Warden && e.coreOpen > 0.3f);
            if (i < static_cast<int>(m_enemies.size()) && m_enemies[i].alive && m_enemies[i].kind != EnemyKind::Warden)
                m_enemies[i].vel = Add(m_enemies[i].vel, Mul(fwd, 5.0f));
            hit = true;
        }
        // The blade knocks bolts back the way they came.
        for (auto& b : m_bolts)
        {
            if (b.deflected || b.kind == BoltKind::Missile) continue;
            if (!inArc(b.pos, 3.0f)) continue;
            b.deflected = true;
            b.vel = Mul(AimDirection(), Len(b.vel) * 1.4f);
            b.damage = 45.0f;
            b.life = 3.0f;
            Sparks(b.pos, XMFLOAT3(0.4f, 0.9f, 1.0f), 12, 4.0f);
            m_audio.Play(Sfx::Deflect, 0.8f, Rand(0.9f, 1.2f));
            hit = true;
        }
        for (auto& t : m_targets)
        {
            if (!t.alive || t.pop < 0.5f || !inArc(Add(t.pos, XMFLOAT3(0, 1.6f, 0)), 3.6f)) continue;
            t.alive = false;
            t.hitTime = 0.0f;
            ++m_combo;
            m_comboTime = 2.5f;
            m_score += t.points * 2;   // blade hits count double on the range
            Shards(Add(t.pos, XMFLOAT3(0, 1.6f, 0)), 10, 4.0f, XMFLOAT3(0.3f, 0.9f, 1.0f));
            m_audio.Play(Sfx::TargetHit, 0.8f, 1.1f);
            hit = true;
        }
        for (auto& r : m_relays)
        {
            if (!r.alive || !inArc(Add(r.pos, XMFLOAT3(0, 1.5f, 0)), 4.2f)) continue;
            r.hp -= 80.0f;
            r.hitFlash = 1.0f;
            hit = true;
            if (r.hp <= 0.0f)
            {
                r.alive = false;
                Explosion(Add(r.pos, XMFLOAT3(0, 2.5f, 0)), 1.8f);
            }
        }
        if (hit) { m_shake = std::max(m_shake, 0.25f); m_audio.Play(Sfx::Hit, 0.9f); }
    }

    void Game::UpdateWeapons(float dt)
    {
        m_fireCooldown = std::max(0.0f, m_fireCooldown - dt);
        m_recoil = std::max(0.0f, m_recoil - dt * 6.0f);
        m_muzzle = std::max(0.0f, m_muzzle - dt * 14.0f);
        m_hitMarker = std::max(0.0f, m_hitMarker - dt);
        m_weaponSwap = std::max(0.0f, m_weaponSwap - dt * 3.0f);
        m_spread = std::max(0.0f, m_spread - dt * 0.08f);
        m_visor = std::max(0.0f, m_visor - dt);
        m_visorCooldown = std::max(0.0f, m_visorCooldown - dt);
        m_comboTime = std::max(0.0f, m_comboTime - dt);
        if (m_comboTime <= 0.0f) m_combo = 0;
        m_voiceFireTime = std::max(0.0f, m_voiceFireTime - dt);
        if (m_voiceFireTime <= 0.0f) m_voiceFire = false;

        // The blaster cools all the time; an overheat locks it until it is a third down.
        m_heat = std::max(0.0f, m_heat - dt * (m_overheated ? 0.45f : 0.38f));
        if (m_overheated && m_heat < 0.35f) { m_overheated = false; m_audio.Play(Sfx::Swap, 0.4f, 1.3f); }

        // Rifle: full auto while RT is held; reload.
        if (m_fireHeld && m_weapon == Weapon::Rifle && m_state == State::Playing) Fire();
        if (m_reload >= 0.0f)
        {
            m_reload += dt / 1.5f;
            if (m_reload >= 1.0f)
            {
                int take = std::min(ClipSize - m_clip, m_cells);
                m_clip += take;
                m_cells -= take;
                m_reload = -1.0f;
                m_audio.Play(Sfx::Swap, 0.5f, 1.2f);
            }
        }

        // Ninja stars grow back.
        if (m_starCount < MaxStars)
        {
            m_starRegen += dt;
            if (m_starRegen > 2.5f) { m_starRegen = 0.0f; ++m_starCount; }
        }
        else m_starRegen = 0.0f;

        // Sword swing.
        if (m_slash >= 0.0f)
        {
            float before = m_slash;
            m_slash += dt / SlashTime;
            if (before < 0.45f && m_slash >= 0.45f && !m_slashHit) { m_slashHit = true; SlashHit(); }
            if (m_slash >= 1.0f) m_slash = -1.0f;
        }
    }

    // ------------------------------------------------------------------ the machines

    void Game::SpawnEnemy(EnemyKind kind, XMFLOAT3 pos)
    {
        Enemy e;
        e.kind = kind;
        e.pos = pos;
        e.goal = pos;
        e.phase = Rand(0.0f, 10.0f);
        e.timer = Rand(0.8f, 1.6f);
        e.strafe = Rand() < 0.5f ? -1.0f : 1.0f;
        e.state = EnemyState::Arrive;
        float scale = m_playMode == Mode::Waves ? 1.0f + 0.07f * std::max(0, m_wave - 1) : 1.0f;
        switch (kind)
        {
        case EnemyKind::Drone: e.maxHp = 34.0f; break;
        case EnemyKind::Sentry: e.maxHp = 95.0f; break;
        case EnemyKind::Crusher: e.maxHp = 280.0f; break;
        case EnemyKind::Warden: e.maxHp = 2600.0f; scale = m_playMode == Mode::Waves ? 0.8f + 0.04f * m_wave : 1.0f; break;
        }
        e.maxHp *= scale;
        e.hp = e.maxHp;
        XMFLOAT3 d = Sub(m_pos, pos);
        e.yaw = std::atan2(d.x, -d.z);
        m_enemies.push_back(e);
        // Machines materialise in a flicker of red static.
        Sparks(kind == EnemyKind::Drone ? pos : Add(pos, XMFLOAT3(0, 1.0f, 0)), XMFLOAT3(1.0f, 0.2f, 0.15f), kind == EnemyKind::Warden ? 80 : 20, 4.0f);
    }

    void Game::DamageEnemy(int index, float amount, XMFLOAT3 at, bool weak)
    {
        Enemy& e = m_enemies[index];
        if (!e.alive) return;
        if (e.kind == EnemyKind::Warden && !weak && e.coreOpen < 0.3f) amount *= 0.35f;   // armour
        e.hp -= amount;
        e.hitFlash = 1.0f;
        e.marked = std::max(e.marked, 1.5f);
        m_hitMarker = 0.22f;
        m_hitWeak = weak;
        Sparks(at, weak ? XMFLOAT3(1.0f, 0.9f, 0.3f) : XMFLOAT3(1.0f, 0.55f, 0.25f), weak ? 14 : 7, 4.0f);
        m_audio.Play(weak ? Sfx::Crit : Sfx::Clank, weak ? 0.7f : 0.45f, Rand(0.9f, 1.15f));
        // Big hits stagger the walkers.
        if (amount >= 60.0f && (e.kind == EnemyKind::Sentry || e.kind == EnemyKind::Drone)) { e.state = EnemyState::Stagger; e.timer = 0.5f; e.charge = 0.0f; }
        if (e.hp <= 0.0f) KillEnemy(index);
    }

    void Game::KillEnemy(int index)
    {
        Enemy& e = m_enemies[index];
        e.alive = false;
        ++m_kills;
        XMFLOAT3 c = EnemyCentre(e);
        int points = 100;
        switch (e.kind)
        {
        case EnemyKind::Drone:
            Explosion(c, 0.8f);
            Shards(c, 10, 6.0f, XMFLOAT3(0.12f, 0.12f, 0.14f));
            points = 100;
            break;
        case EnemyKind::Sentry:
            Explosion(c, 1.1f);
            Shards(c, 16, 7.0f, XMFLOAT3(0.55f, 0.57f, 0.6f));
            points = 250;
            break;
        case EnemyKind::Crusher:
            Explosion(c, 1.6f);
            Shards(c, 26, 8.0f, XMFLOAT3(0.25f, 0.24f, 0.22f));
            points = 600;
            break;
        default:
            for (int i = 0; i < 6; ++i)
                Explosion(Add(c, XMFLOAT3(Rand(-3, 3), Rand(-3, 3), Rand(-3, 3))), 2.2f);
            Shards(c, 60, 12.0f, XMFLOAT3(0.2f, 0.2f, 0.22f));
            Shockwave(e.pos, 16.0f, XMFLOAT3(1.0f, 0.6f, 0.2f));
            m_overclockLook = 1.0f;   // a gold flash over the city
            points = 5000;
            break;
        }
        m_score += points;
        // Wrecks drop energy cells and repair kits.
        float roll = Rand();
        if (e.kind != EnemyKind::Drone || roll < 0.35f)
        {
            Pickup p;
            p.pos = XMFLOAT3(c.x, SupportHeight(c, 0.2f) + 0.5f, c.z);
            p.kind = (roll < 0.22f || e.kind == EnemyKind::Crusher) ? 1 : 0;
            m_pickups.push_back(p);
        }
    }

    void Game::EnemyFire(Enemy& e, BoltKind kind, XMFLOAT3 target)
    {
        Bolt b;
        b.kind = kind;
        XMFLOAT3 fwd(std::sin(e.yaw), 0.0f, -std::cos(e.yaw));
        switch (e.kind)
        {
        case EnemyKind::Drone: b.pos = Add(e.pos, XMFLOAT3(fwd.x * 0.5f, -0.25f, fwd.z * 0.5f)); break;
        case EnemyKind::Sentry: b.pos = Add(e.pos, XMFLOAT3(fwd.x * 0.7f + fwd.z * 0.45f, 1.45f, fwd.z * 0.7f - fwd.x * 0.45f)); break;
        case EnemyKind::Crusher: b.pos = Add(e.pos, XMFLOAT3(fwd.x * 1.3f, 2.2f, fwd.z * 1.3f)); break;
        default: b.pos = Add(e.pos, XMFLOAT3(fwd.x * 2.8f, 6.0f, fwd.z * 2.8f)); break;
        }
        if (kind == BoltKind::Missile)
        {
            // Lobbed: lands on 'target' after a flight of about 1.6 s (rings mark where).
            float t = 1.6f;
            b.target = target;
            b.vel = XMFLOAT3((target.x - b.pos.x) / t, (target.y - b.pos.y) / t + 0.5f * 14.0f * t, (target.z - b.pos.z) / t);
            b.damage = 24.0f;
            b.radius = 0.5f;
            b.life = 4.0f;
        }
        else
        {
            // A little lead and a little miss, so moving keeps you alive.
            XMFLOAT3 lead = Add(target, Mul(XMFLOAT3(m_vel.x, 0.0f, m_vel.z), Rand(0.0f, 0.35f)));
            lead = Add(lead, XMFLOAT3(Rand(-0.6f, 0.6f), Rand(-0.4f, 0.4f), Rand(-0.6f, 0.6f)));
            float speed = kind == BoltKind::Heavy ? 22.0f : 30.0f;
            b.vel = Mul(Norm(Sub(lead, b.pos)), speed);
            b.damage = kind == BoltKind::Heavy ? 18.0f : (e.kind == EnemyKind::Drone ? 6.0f : 8.0f);
            if (m_playMode == Mode::Waves) b.damage *= 1.0f + 0.03f * std::max(0, m_wave - 1);
            b.radius = kind == BoltKind::Heavy ? 0.55f : 0.3f;
        }
        m_bolts.push_back(b);
        m_audio.Play(kind == BoltKind::Missile ? Sfx::Missile : Sfx::EnemyShot, 0.45f, Rand(0.9f, 1.1f) * (kind == BoltKind::Heavy ? 0.7f : 1.0f));
    }

    void Game::UpdateEnemies(float dt)
    {
        XMFLOAT3 chest = Add(m_pos, XMFLOAT3(0, 1.2f, 0));
        bool canShoot = m_respawnTimer <= 0.0f && m_playMode != Mode::Range;
        for (size_t i = 0; i < m_enemies.size(); ++i)
        {
            Enemy& e = m_enemies[i];
            if (!e.alive) continue;
            e.phase += dt;
            e.hitFlash = std::max(0.0f, e.hitFlash - dt * 6.0f);
            e.marked = std::max(0.0f, e.marked - dt);
            e.timer -= dt;
            XMFLOAT3 toPlayer = Sub(m_pos, e.pos);
            float dist = LenXZ(toPlayer);
            float wantYaw = std::atan2(toPlayer.x, -toPlayer.z);

            if (e.kind == EnemyKind::Warden) { UpdateWarden(e, dt); continue; }

            if (e.kind == EnemyKind::Drone)
            {
                // Hover drones circle XiRo at range, pause to charge, then fire.
                float ground = SupportHeight(e.pos, 0.3f);
                if (e.state == EnemyState::Arrive || e.state == EnemyState::Move)
                {
                    float radius = 14.0f + 5.0f * std::sin(e.phase * 0.3f + e.strafe);
                    float ang = std::atan2(e.pos.z - m_pos.z, e.pos.x - m_pos.x) + e.strafe * 0.45f;
                    XMFLOAT3 goal(m_pos.x + std::cos(ang) * radius, std::max(m_pos.y, 0.0f) + 6.0f + 2.5f * std::sin(e.phase * 0.7f), m_pos.z + std::sin(ang) * radius);
                    XMFLOAT3 to = Sub(goal, e.pos);
                    float speed = e.state == EnemyState::Arrive ? 11.0f : 7.0f;
                    e.vel = Lerp(e.vel, Mul(Norm(to), std::min(speed, Len(to) * 2.0f)), std::min(1.0f, dt * 2.0f));
                    if (e.state == EnemyState::Arrive && Len(to) < 6.0f) { e.state = EnemyState::Move; e.timer = Rand(0.8f, 2.0f); }
                    if (e.state == EnemyState::Move && e.timer <= 0.0f && canShoot && LineOfSight(e.pos, chest)) { e.state = EnemyState::Aim; e.timer = 0.75f; }
                    if (e.state == EnemyState::Move && e.timer <= -3.0f) e.strafe = -e.strafe, e.timer = Rand(0.5f, 1.5f);
                }
                else if (e.state == EnemyState::Aim)
                {
                    e.vel = Mul(e.vel, std::exp(-4.0f * dt));
                    e.charge = std::min(1.0f, e.charge + dt / 0.75f);
                    if (e.timer <= 0.0f)
                    {
                        if (canShoot) EnemyFire(e, BoltKind::Bolt, chest);
                        e.charge = 0.0f;
                        e.state = EnemyState::Move;
                        e.timer = Rand(1.4f, 3.0f);
                    }
                }
                else if (e.state == EnemyState::Stagger)
                {
                    e.vel = Mul(e.vel, std::exp(-2.0f * dt));
                    e.vel.y -= 4.0f * dt;
                    if (e.timer <= 0.0f) { e.state = EnemyState::Move; e.timer = Rand(0.5f, 1.5f); }
                }
                e.pos = Add(e.pos, Mul(e.vel, dt));
                if (e.pos.y < ground + 1.5f) { e.pos.y = ground + 1.5f; e.vel.y = std::max(0.0f, e.vel.y); }
                // Out of the towers.
                XMFLOAT3 feet = Sub(e.pos, XMFLOAT3(0, 0.6f, 0));
                PushOut(feet, 0.6f);
                e.pos.x = feet.x; e.pos.z = feet.z;
                e.yaw += WrapAngle(wantYaw - e.yaw) * std::min(1.0f, dt * 5.0f);
                continue;
            }

            // ---- walkers: sentries and crushers
            bool crusher = e.kind == EnemyKind::Crusher;
            float speed = crusher ? 4.2f : 2.6f;
            XMFLOAT3 move(0, 0, 0);
            switch (e.state)
            {
            case EnemyState::Arrive:
            case EnemyState::Move:
            {
                // Sentries keep a firing distance; crushers close in.
                float want = crusher ? 2.0f : 16.0f + 5.0f * std::sin(e.phase * 0.2f + e.strafe);
                XMFLOAT3 dir = Norm(XMFLOAT3(toPlayer.x, 0.0f, toPlayer.z));
                XMFLOAT3 side(-dir.z * e.strafe, 0.0f, dir.x * e.strafe);
                if (dist > want + 2.0f) move = Add(dir, Mul(side, 0.35f));
                else if (dist < want - 3.0f && !crusher) move = Add(Mul(dir, -0.7f), Mul(side, 0.6f));
                else move = Mul(side, 0.8f);
                if (e.state == EnemyState::Arrive && dist < 45.0f) e.state = EnemyState::Move;
                if (e.timer <= 0.0f && canShoot)
                {
                    if (crusher && dist < 14.0f) { e.state = EnemyState::Charge; e.timer = 1.6f; e.goal = m_pos; m_audio.Play(Sfx::Roar, 0.6f); }
                    else if (crusher && dist > 18.0f && LineOfSight(Add(e.pos, XMFLOAT3(0, 2.2f, 0)), chest)) { e.state = EnemyState::Aim; e.timer = 0.9f; }
                    else if (!crusher && LineOfSight(Add(e.pos, XMFLOAT3(0, 1.5f, 0)), chest)) { e.state = EnemyState::Aim; e.timer = 0.8f; }
                    else e.timer = 0.6f;
                }
                if (e.timer <= -4.0f) { e.strafe = -e.strafe; e.timer = 0.5f; }
                break;
            }
            case EnemyState::Aim:
                e.charge = std::min(1.0f, e.charge + dt / 0.8f);
                if (e.timer <= 0.0f) { e.state = EnemyState::Fire; e.burst = crusher ? 1 : 3; e.timer = 0.0f; e.charge = 0.0f; }
                break;
            case EnemyState::Fire:
                if (e.timer <= 0.0f)
                {
                    if (canShoot) EnemyFire(e, crusher ? BoltKind::Heavy : BoltKind::Bolt, chest);
                    e.timer = 0.16f;
                    if (--e.burst <= 0) { e.state = EnemyState::Move; e.timer = Rand(1.6f, 3.2f); }
                }
                break;
            case EnemyState::Charge:
            {
                // A crusher's run: straight at where XiRo was, then a slam if it is close.
                XMFLOAT3 to = Sub(e.goal, e.pos);
                to.y = 0.0f;
                move = Mul(Norm(to), 2.7f);
                if (dist < 2.8f || e.timer <= 0.0f || LenXZ(to) < 1.0f) { e.state = EnemyState::Slam; e.timer = 0.55f; }
                if ((int)(e.phase * 6.0f) % 2 == 0) Sparks(e.pos, XMFLOAT3(1.0f, 0.5f, 0.2f), 1, 2.0f);
                break;
            }
            case EnemyState::Slam:
                e.charge = std::min(1.0f, e.charge + dt / 0.55f);
                if (e.timer <= 0.0f)
                {
                    XMFLOAT3 fwd(std::sin(e.yaw), 0.0f, -std::cos(e.yaw));
                    XMFLOAT3 at = Add(e.pos, Mul(fwd, 1.8f));
                    Shockwave(at, 4.0f, XMFLOAT3(1.0f, 0.55f, 0.2f));
                    m_audio.Play(Sfx::Slam, 0.9f);
                    if (LenXZ(Sub(m_pos, at)) < 3.6f && m_pos.y - e.pos.y < 2.0f && canShoot)
                    {
                        DamagePlayer(28.0f, at);
                        XMFLOAT3 push = Norm(XMFLOAT3(m_pos.x - at.x, 0.0f, m_pos.z - at.z));
                        m_vel = Add(m_vel, XMFLOAT3(push.x * 10.0f, 5.0f, push.z * 10.0f));
                        m_grounded = false;
                    }
                    e.charge = 0.0f;
                    e.state = EnemyState::Move;
                    e.timer = Rand(1.8f, 3.0f);
                }
                break;
            case EnemyState::Stagger:
                if (e.timer <= 0.0f) { e.state = EnemyState::Move; e.timer = Rand(0.4f, 1.0f); }
                break;
            default:
                e.state = EnemyState::Move;
                break;
            }

            float l = LenXZ(move);
            XMFLOAT3 targetVel = l > 0.01f ? Mul(move, speed / std::max(1.0f, l) * std::min(l, 1.0f)) : XMFLOAT3(0, 0, 0);
            if (e.state == EnemyState::Charge) targetVel = Mul(move, speed);
            e.vel.x += (targetVel.x - e.vel.x) * std::min(1.0f, dt * 5.0f);
            e.vel.z += (targetVel.z - e.vel.z) * std::min(1.0f, dt * 5.0f);
            e.pos.x += e.vel.x * dt;
            e.pos.z += e.vel.z * dt;
            PushOut(e.pos, crusher ? 1.0f : 0.5f);
            e.pos.y = SupportHeight(Add(e.pos, XMFLOAT3(0, 0.5f, 0)), 0.4f);
            if (e.state != EnemyState::Charge) e.yaw += WrapAngle(wantYaw - e.yaw) * std::min(1.0f, dt * (crusher ? 3.0f : 5.0f));
            else { XMFLOAT3 to = Sub(e.goal, e.pos); e.yaw += WrapAngle(std::atan2(to.x, -to.z) - e.yaw) * std::min(1.0f, dt * 6.0f); }
        }

        // Keep the machines from standing in one another (and in XiRo).
        for (size_t i = 0; i < m_enemies.size(); ++i)
        {
            Enemy& a = m_enemies[i];
            if (!a.alive) continue;
            for (size_t j = i + 1; j < m_enemies.size(); ++j)
            {
                Enemy& b = m_enemies[j];
                if (!b.alive) continue;
                XMFLOAT3 d = Sub(EnemyCentre(b), EnemyCentre(a));
                float min = EnemyRadius(a) + EnemyRadius(b) + 0.3f;
                float l = Len(d);
                if (l < min && l > 1e-3f)
                {
                    XMFLOAT3 push = Mul(d, (min - l) * 0.5f / l);
                    if (a.kind != EnemyKind::Warden) { a.pos.x -= push.x; a.pos.z -= push.z; if (a.kind == EnemyKind::Drone) a.pos.y -= push.y; }
                    if (b.kind != EnemyKind::Warden) { b.pos.x += push.x; b.pos.z += push.z; if (b.kind == EnemyKind::Drone) b.pos.y += push.y; }
                }
            }
            XMFLOAT3 d = Sub(m_pos, a.pos);
            float min = EnemyRadius(a) + 0.5f;
            if (a.kind != EnemyKind::Drone && LenXZ(d) < min && LenXZ(d) > 1e-3f && std::fabs(m_pos.y - a.pos.y) < 2.0f)
            {
                float k = (min - LenXZ(d)) / LenXZ(d);
                m_pos.x += d.x * k;
                m_pos.z += d.z * k;
            }
        }
        m_enemies.erase(std::remove_if(m_enemies.begin(), m_enemies.end(), [](Enemy const& e) { return !e.alive; }), m_enemies.end());
    }

    // The Warden: a four-legged siege machine. It walks the edge of the plaza and cycles through
    // a fan of bolts, a missile volley and calling drones; after each, its core opens for a few
    // seconds (aim for it: triple damage). Faster at two thirds and one third of its armour.
    void Game::UpdateWarden(Enemy& e, float dt)
    {
        XMFLOAT3 chest = Add(m_pos, XMFLOAT3(0, 1.2f, 0));
        XMFLOAT3 toPlayer = Sub(m_pos, e.pos);
        float dist = LenXZ(toPlayer);
        float wantYaw = std::atan2(toPlayer.x, -toPlayer.z);
        float hpFrac = e.hp / e.maxHp;
        int phase = hpFrac > 0.66f ? 0 : (hpFrac > 0.33f ? 1 : 2);
        if (phase > e.bossPhase)
        {
            e.bossPhase = phase;
            e.state = EnemyState::Stagger;
            e.timer = 2.0f;
            e.coreOpen = 1.0f;
            Explosion(Add(e.pos, XMFLOAT3(Rand(-2, 2), 6.0f, Rand(-2, 2))), 1.6f);
            Say(L"Warden", phase == 1 ? L"Damage noted. Recalculating." : L"Override. All limits removed.", 3.0f);
        }
        float pace = 1.0f + 0.3f * e.bossPhase;
        bool canShoot = m_respawnTimer <= 0.0f;

        // Walk a slow circle at 22 to 30 m.
        float ring = 26.0f;
        float ang = std::atan2(e.pos.z - m_pos.z, e.pos.x - m_pos.x) + e.strafe * 0.12f;
        XMFLOAT3 goal(m_pos.x + std::cos(ang) * ring, 0.0f, m_pos.z + std::sin(ang) * ring);
        XMFLOAT3 to = Sub(goal, e.pos);
        to.y = 0.0f;
        float walk = (e.state == EnemyState::Move || e.state == EnemyState::Arrive) ? 2.2f * pace : 0.4f;
        XMFLOAT3 v = Mul(Norm(to), std::min(walk, LenXZ(to)));
        e.vel = Lerp(e.vel, v, std::min(1.0f, dt * 1.5f));
        e.pos.x += e.vel.x * dt;
        e.pos.z += e.vel.z * dt;
        PushOut(e.pos, 2.6f);
        e.pos.y = SupportHeight(Add(e.pos, XMFLOAT3(0, 1.0f, 0)), 1.5f);
        e.yaw += WrapAngle(wantYaw - e.yaw) * std::min(1.0f, dt * 1.5f);
        e.coreOpen = std::max(0.0f, e.coreOpen - dt * (e.state == EnemyState::Stagger ? 0.2f : 0.0f));

        switch (e.state)
        {
        case EnemyState::Arrive:
            if (dist < 40.0f || e.timer <= -6.0f) { e.state = EnemyState::Move; e.timer = 2.0f; }
            break;
        case EnemyState::Move:
            e.coreOpen = std::max(0.0f, e.coreOpen - dt * 1.5f);
            if (e.timer <= 0.0f)
            {
                // Next attack: 0 fan, 1 missiles, 2 drones.
                int pick = e.burst % 3;
                int drones = 0;
                for (auto const& o : m_enemies) if (o.alive && o.kind == EnemyKind::Drone) ++drones;
                if (pick == 2 && drones >= 4) pick = 0;
                e.goal.x = static_cast<float>(pick);
                e.state = EnemyState::Aim;
                e.timer = 1.0f / pace;
                e.charge = 0.0f;
                m_audio.Play(Sfx::Charge, 0.7f, 0.7f);
            }
            break;
        case EnemyState::Aim:
            e.charge = std::min(1.0f, e.charge + dt * pace);
            if (e.timer <= 0.0f) { e.state = EnemyState::Fire; e.timer = 0.0f; e.phase = 0.0f; e.charge = 0.0f; }
            break;
        case EnemyState::Fire:
        {
            int pick = static_cast<int>(e.goal.x);
            if (pick == 0)
            {
                // Three fans of seven bolts.
                if (e.timer <= 0.0f && canShoot)
                {
                    for (int k = -3; k <= 3; ++k)
                    {
                        float a = wantYaw + k * 0.09f;
                        XMFLOAT3 aim(e.pos.x + std::sin(a) * dist, chest.y, e.pos.z - std::cos(a) * dist);
                        EnemyFire(e, BoltKind::Bolt, aim);
                        m_bolts.back().damage = 9.0f;
                    }
                    e.timer = 0.55f / pace;
                    e.phase += 1.0f;
                }
                if (e.phase >= 3.0f) { e.state = EnemyState::Stagger; e.timer = 3.5f; e.coreOpen = 1.0f; ++e.burst; }
            }
            else if (pick == 1)
            {
                // Missiles on rings around XiRo.
                if (e.timer <= 0.0f && canShoot)
                {
                    XMFLOAT3 at(m_pos.x + Rand(-4.0f, 4.0f) + m_vel.x * 0.8f, 0.0f, m_pos.z + Rand(-4.0f, 4.0f) + m_vel.z * 0.8f);
                    at.y = SupportHeight(Add(at, XMFLOAT3(0, 50.0f, 0)), 0.2f);
                    if (e.phase < 0.5f) at = XMFLOAT3(m_pos.x, m_pos.y, m_pos.z);
                    EnemyFire(e, BoltKind::Missile, at);
                    e.timer = 0.22f / pace;
                    e.phase += 1.0f;
                }
                if (e.phase >= 6.0f + 2.0f * e.bossPhase) { e.state = EnemyState::Stagger; e.timer = 3.5f; e.coreOpen = 1.0f; ++e.burst; }
            }
            else
            {
                e.state = EnemyState::Stagger;
                e.timer = 3.0f;
                e.coreOpen = 1.0f;
                ++e.burst;
                XMFLOAT3 at = e.pos;
                int count = 2 + e.bossPhase;
                m_audio.Play(Sfx::Charge, 0.8f, 1.3f);
                // SpawnEnemy grows the list, so 'e' must not be touched after this.
                for (int k = 0; k < count; ++k)
                    SpawnEnemy(EnemyKind::Drone, Add(at, XMFLOAT3(Rand(-3, 3), 8.0f, Rand(-3, 3))));
                return;
            }
            break;
        }
        case EnemyState::Stagger:
            // The core vents: open, glowing, vulnerable.
            if (e.timer <= 0.0f) { e.state = EnemyState::Move; e.timer = 2.5f / pace; e.strafe = Rand() < 0.5f ? -1.0f : 1.0f; }
            if (e.timer < 0.6f) e.coreOpen = std::max(0.0f, e.coreOpen - dt * 2.0f);
            break;
        default:
            e.state = EnemyState::Move;
            break;
        }
    }

    void Game::UpdateBolts(float dt)
    {
        XMFLOAT3 chest = Add(m_pos, XMFLOAT3(0, 1.1f, 0));
        for (auto& b : m_bolts)
        {
            if (b.life <= 0.0f) continue;
            b.life -= dt;
            XMFLOAT3 from = b.pos;
            if (b.kind == BoltKind::Missile)
            {
                b.vel.y -= 14.0f * dt;
                // Smoke trail.
                Particle s;
                s.pos = b.pos;
                s.vel = XMFLOAT3(Rand(-0.3f, 0.3f), Rand(0.2f, 0.6f), Rand(-0.3f, 0.3f));
                s.drag = 1.0f;
                s.size = Rand(0.25f, 0.45f);
                bool fire = Rand() < 0.3f;
                s.kind = fire ? PGlow : PSmoke;
                s.color = fire ? XMFLOAT4(2.0f, 0.8f, 0.2f, 1.0f) : XMFLOAT4(0.06f, 0.06f, 0.07f, 0.5f);
                s.life = s.maxLife = Rand(0.4f, 0.9f);
                m_particles.push_back(s);
            }
            b.pos = Add(b.pos, Mul(b.vel, dt));
            XMFLOAT3 step = Sub(b.pos, from);
            float stepLen = Len(step);

            if (b.deflected)
            {
                // Knocked back by the sword: it hits the machines now.
                for (int i = 0; i < static_cast<int>(m_enemies.size()); ++i)
                {
                    Enemy const& e = m_enemies[i];
                    if (!e.alive || Len(Sub(EnemyCentre(e), b.pos)) > EnemyRadius(e) + 0.4f) continue;
                    DamageEnemy(i, b.damage, b.pos, false);
                    b.life = 0.0f;
                    break;
                }
                if (b.life <= 0.0f) continue;
            }
            else if (b.kind != BoltKind::Missile)
            {
                // Hits XiRo: a capsule from the knees to the head.
                XMFLOAT3 lo = Add(m_pos, XMFLOAT3(0, 0.4f, 0)), hi = Add(m_pos, XMFLOAT3(0, 1.7f, 0));
                float y = std::clamp(b.pos.y, lo.y, hi.y);
                if (LenXZ(Sub(b.pos, m_pos)) < 0.45f + b.radius && std::fabs(b.pos.y - y) < b.radius + 0.1f && m_respawnTimer <= 0.0f)
                {
                    DamagePlayer(b.damage, from);
                    Sparks(b.pos, BoltColor, 10, 3.0f);
                    b.life = 0.0f;
                    continue;
                }
            }

            // The ground and the buildings.
            if (stepLen > 1e-4f)
            {
                float hit = RayWorld(from, Mul(step, 1.0f / stepLen), stepLen);
                if (hit < stepLen)
                {
                    XMFLOAT3 at = Add(from, Mul(step, hit / stepLen));
                    if (b.kind == BoltKind::Missile)
                    {
                        Explosion(at, 1.0f);
                        if (Len(Sub(at, chest)) < 3.8f) DamagePlayer(b.damage * (1.0f - Len(Sub(at, chest)) / 5.0f), at);
                    }
                    else Sparks(at, b.deflected ? XMFLOAT3(0.3f, 0.9f, 1.0f) : BoltColor, 6, 3.0f);
                    b.life = 0.0f;
                }
            }
        }
        m_bolts.erase(std::remove_if(m_bolts.begin(), m_bolts.end(), [](Bolt const& b) { return b.life <= 0.0f; }), m_bolts.end());
        (void)chest;
    }

    void Game::UpdateStars(float dt)
    {
        for (auto& s : m_stars)
        {
            if (s.life <= 0.0f) continue;
            s.life -= dt;
            s.spin += dt * 40.0f;
            if (s.stuck) continue;
            if (s.target >= 0 && s.target < static_cast<int>(m_enemies.size()) && m_enemies[s.target].alive)
            {
                XMFLOAT3 to = Norm(Sub(EnemyCentre(m_enemies[s.target]), s.pos));
                float speed = Len(s.vel);
                s.vel = Mul(Norm(Lerp(Norm(s.vel), to, std::min(1.0f, dt * 7.0f))), speed);
            }
            XMFLOAT3 from = s.pos;
            s.vel.y -= 2.0f * dt;
            s.pos = Add(s.pos, Mul(s.vel, dt));
            XMFLOAT3 step = Sub(s.pos, from);
            float stepLen = Len(step);
            bool done = false;
            for (int i = 0; i < static_cast<int>(m_enemies.size()) && !done; ++i)
            {
                Enemy const& e = m_enemies[i];
                if (!e.alive) continue;
                if (Len(Sub(EnemyCentre(e), s.pos)) < EnemyRadius(e) + 0.25f)
                {
                    bool weak = e.kind == EnemyKind::Warden && e.coreOpen > 0.3f;
                    DamageEnemy(i, weak ? 120.0f : 55.0f, s.pos, weak);
                    ++m_shotsHit;
                    s.life = 0.0f;
                    done = true;
                }
            }
            if (done) continue;
            for (auto& t : m_targets)
            {
                if (!t.alive || t.pop < 0.5f || Len(Sub(Add(t.pos, XMFLOAT3(0, 1.6f, 0)), s.pos)) > 0.7f) continue;
                t.alive = false;
                t.hitTime = 0.0f;
                ++m_combo;
                m_comboTime = 2.5f;
                m_score += t.points + 50;   // stars earn a bonus on the range
                ++m_shotsHit;
                Shards(Add(t.pos, XMFLOAT3(0, 1.6f, 0)), 10, 4.0f, XMFLOAT3(0.3f, 0.9f, 1.0f));
                m_audio.Play(Sfx::TargetHit, 0.8f, 1.15f);
                s.life = 0.0f;
                done = true;
                break;
            }
            if (done) continue;
            for (auto& r : m_relays)
            {
                if (!r.alive || Len(Sub(Add(r.pos, XMFLOAT3(0, 2.5f, 0)), s.pos)) > 1.8f) continue;
                r.hp -= 55.0f;
                r.hitFlash = 1.0f;
                if (r.hp <= 0.0f) { r.alive = false; Explosion(Add(r.pos, XMFLOAT3(0, 2.5f, 0)), 1.8f); }
                s.life = 0.0f;
                done = true;
                break;
            }
            if (done) continue;
            if (stepLen > 1e-4f && RayWorld(from, Mul(step, 1.0f / stepLen), stepLen) < stepLen)
            {
                s.stuck = true;
                s.life = std::min(s.life, 1.5f);
                Sparks(s.pos, XMFLOAT3(0.8f, 0.85f, 1.0f), 5, 2.0f);
                m_audio.Play(Sfx::Clank, 0.25f, 1.6f);
            }
        }
        m_stars.erase(std::remove_if(m_stars.begin(), m_stars.end(), [](Star const& s) { return s.life <= 0.0f; }), m_stars.end());
    }

    void Game::UpdatePickups(float dt)
    {
        for (auto& p : m_pickups)
        {
            p.life -= dt;
            p.spin += dt * 2.0f;
            XMFLOAT3 d = Sub(p.pos, Add(m_pos, XMFLOAT3(0, 0.8f, 0)));
            if (Len(d) < 1.8f && m_respawnTimer <= 0.0f)
            {
                if (p.kind == 0)
                {
                    if (m_cells >= MaxCells) continue;
                    m_cells = std::min(MaxCells, m_cells + 36);
                }
                else
                {
                    if (m_health >= 100.0f) continue;
                    m_health = std::min(100.0f, m_health + 35.0f);
                }
                p.life = 0.0f;
                m_audio.Play(Sfx::Pickup, 0.7f, p.kind == 0 ? 1.0f : 1.25f);
                Sparks(p.pos, p.kind == 0 ? XMFLOAT3(0.4f, 1.0f, 0.7f) : XMFLOAT3(0.4f, 1.0f, 0.4f), 12, 2.5f);
            }
        }
        m_pickups.erase(std::remove_if(m_pickups.begin(), m_pickups.end(), [](Pickup const& p) { return p.life <= 0.0f; }), m_pickups.end());
        for (auto& r : m_relays) r.hitFlash = std::max(0.0f, r.hitFlash - dt * 5.0f);
    }

    void Game::UpdateTargets(float dt)
    {
        for (auto& t : m_targets)
        {
            if (t.hitTime >= 0.0f) { t.hitTime += dt; continue; }
            if (!t.alive) continue;
            t.pop = std::min(1.0f, t.pop + dt * 4.0f);
            t.life -= dt;
            if (t.speed > 0.0f)
            {
                t.t += dt * t.speed;
                float k = 0.5f - 0.5f * std::cos(t.t);
                t.pos = Lerp(t.from, t.to, k);
            }
            if (t.life <= 0.0f)
            {
                t.alive = false;
                t.hitTime = 10.0f;   // gone without a hit
                m_combo = 0;
            }
        }
        m_targets.erase(std::remove_if(m_targets.begin(), m_targets.end(), [](Target const& t) { return !t.alive && t.hitTime > 0.6f; }), m_targets.end());
    }
}

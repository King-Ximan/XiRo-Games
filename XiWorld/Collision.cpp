// © 2026 King Ximan. All rights reserved.
// XiWorld 1.43.3 - the ground and solid things (Xi, Jan 1 2027, after playing 1.43.2: "XiRo walks into the hill
// and not on top of it" and "objects go through his body").
//
// Before this, the ground was a flat floor at height 0 everywhere, and nothing stopped XiRo walking through
// trees, cars, the store, the Peak or the quest places' buildings.
//
// How it works: while the screen draws the world (not the headset eyes, not XiRo himself, not the sky), every
// cube, sphere and cylinder that is drawn solid goes into a list of colliders, with its exact world matrix. So
// the landing world, the quest places (Places.cpp), the quest pieces, the theatre, placed city pieces and the
// animals are all solid exactly where they are drawn, tilted, scaled or moving. The list is used by the next
// frame's movement.
//
//   The ground under XiRo is the highest top he can step onto at his feet: the floor, the Peak and other hills
//   (their real curved surface), ramps, steps, a crate, a seat. A hill (a sphere much wider than tall, sitting on
//   the ground) is never a wall: he walks up and over it.
//   Walking: XiRo is a column (radius 0.34 m, 1.7 m tall). A step that would put that column into something
//   taller than a stair (0.55 m) is stopped; he slides along walls, steps up stairs and follows slopes up and
//   down. Walking off an edge, he falls.
//   If something moves into him (an animal, a knocked crate, another player), he is pushed out to the nearest
//   free spot. If he ever ends up inside a hill (a quest teleport), he is lifted onto it.
//   Jumping into something overhead stops the jump.
//
// Left out on purpose: glowing beams, rings, beacons and lights (the Guardian's and the gauntlet's beams must
// still sweep through you), tiny things (fruit, pips), the thing you are carrying, the dirt bike, and XiRo himself.
#include "pch.h"
#include "Renderer.h"

using namespace DirectX;

namespace
{
    constexpr float BodyRadius = 0.34f;
    constexpr float BodyTall   = 1.7f;
    constexpr float StepUp     = 0.55f;   // a stair XiRo walks up without jumping
    constexpr float StepDown   = 0.6f;    // follows a slope or a step down this far before he falls
    constexpr size_t MaxColliders = 8000;
}

namespace XiWorld
{
    float Renderer::BodyHeight() const
    {
        float h = BodyTall * (1.0f - 0.4f * m_crouch);
        return AnimalBody() ? std::min(h, 1.2f) : h;
    }

    void Renderer::CaptureCollider(ID3D11Buffer* vb, FXMMATRIX world, float emissive, float mode)
    {
        if (m_colliderBuild.size() >= MaxColliders) return;
        // Solid and hologram parts only (not the floor, video, pictures or particles).
        if (!(std::fabs(mode) < 0.01f || std::fabs(mode - 2.0f) < 0.01f)) return;
        uint8_t shape;
        if (vb == m_cubeVB.get()) shape = 0;
        else if (vb == m_sphereVB.get()) shape = 1;
        else if (vb == m_cylVB.get()) shape = 2;
        else return;
        if (emissive >= 0.75f) return;   // lights, beams, beacons, glowing signs

        Collider c;
        c.shape = shape;
        XMFLOAT3 lo(1e9f, 1e9f, 1e9f), hi(-1e9f, -1e9f, -1e9f);
        for (int k = 0; k < 8; ++k)
        {
            XMVECTOR p = XMVector3TransformCoord(XMVectorSet((k & 1) ? 0.5f : -0.5f, (k & 2) ? 0.5f : -0.5f, (k & 4) ? 0.5f : -0.5f, 1.0f), world);
            XMFLOAT3 q; XMStoreFloat3(&q, p);
            lo.x = std::min(lo.x, q.x); lo.y = std::min(lo.y, q.y); lo.z = std::min(lo.z, q.z);
            hi.x = std::max(hi.x, q.x); hi.y = std::max(hi.y, q.y); hi.z = std::max(hi.z, q.z);
        }
        float sx = hi.x - lo.x, sy = hi.y - lo.y, sz = hi.z - lo.z;
        float largest = std::max(sx, std::max(sy, sz)), thinnest = std::min(sx, std::min(sy, sz));
        if (largest < 0.12f) return;                          // fruit, pips, bolts
        if (thinnest < 0.25f && emissive > 0.3f) return;     // thin glowing lines (a beam while it flashes)
        XMVECTOR det;
        XMMATRIX inv = XMMatrixInverse(&det, world);
        if (std::fabs(XMVectorGetX(det)) < 1e-9f) return;
        XMStoreFloat4x4(&c.inv, inv);
        c.lo = lo; c.hi = hi;
        // A hill: a sphere much wider than it is tall, sitting on the ground. XiRo walks up its curved surface.
        c.terrain = shape == 1 && lo.y <= 0.35f && std::min(sx, sz) >= 2.0f * (hi.y - std::max(lo.y, 0.0f));
        m_colliderBuild.push_back(c);
    }

    void Renderer::AddBodyCollider(XMFLOAT3 feet, float radius, float height)
    {
        if (!m_colCapture || m_colliderBuild.size() >= MaxColliders) return;
        XMMATRIX world = XMMatrixScaling(radius * 2.0f, height, radius * 2.0f) * XMMatrixTranslation(feet.x, feet.y + height * 0.5f, feet.z);
        Collider c;
        c.shape = 2;
        XMStoreFloat4x4(&c.inv, XMMatrixInverse(nullptr, world));
        c.lo = XMFLOAT3(feet.x - radius, feet.y, feet.z - radius);
        c.hi = XMFLOAT3(feet.x + radius, feet.y + height, feet.z + radius);
        m_colliderBuild.push_back(c);
    }

    // Where the vertical line through (x, z) is inside the shape, as world heights.
    bool Renderer::ColumnHit(Collider const& c, float x, float z, float& yBot, float& yTop) const
    {
        if (x < c.lo.x || x > c.hi.x || z < c.lo.z || z > c.hi.z) return false;
        XMMATRIX inv = XMLoadFloat4x4(&c.inv);
        XMFLOAT3 o, d;
        XMStoreFloat3(&o, XMVector3TransformCoord(XMVectorSet(x, 0.0f, z, 1.0f), inv));
        XMStoreFloat3(&d, XMVector3TransformNormal(XMVectorSet(0.0f, 1.0f, 0.0f, 0.0f), inv));
        float t0 = -1e9f, t1 = 1e9f;
        auto slab = [&](float oi, float di) -> bool
        {
            if (std::fabs(di) < 1e-8f) return std::fabs(oi) <= 0.5f;
            float a = (-0.5f - oi) / di, b = (0.5f - oi) / di;
            if (a > b) std::swap(a, b);
            t0 = std::max(t0, a); t1 = std::min(t1, b);
            return t0 <= t1;
        };
        auto circle = [&](float ox, float dx, float oz, float dz, float oy, float dy, bool withY) -> bool
        {
            float A = dx * dx + dz * dz + (withY ? dy * dy : 0.0f);
            float B = 2.0f * (ox * dx + oz * dz + (withY ? oy * dy : 0.0f));
            float C = ox * ox + oz * oz + (withY ? oy * oy : 0.0f) - 0.25f;
            if (A < 1e-12f) return C <= 0.0f;   // the line runs along the axis: inside or not
            float disc = B * B - 4.0f * A * C;
            if (disc < 0.0f) return false;
            float s = std::sqrt(disc);
            t0 = std::max(t0, (-B - s) / (2.0f * A));
            t1 = std::min(t1, (-B + s) / (2.0f * A));
            return t0 <= t1;
        };
        bool hit = false;
        switch (c.shape)
        {
        case 0: hit = slab(o.x, d.x) && slab(o.y, d.y) && slab(o.z, d.z); break;
        case 1: hit = circle(o.x, d.x, o.z, d.z, o.y, d.y, true); break;
        default: hit = circle(o.x, d.x, o.z, d.z, 0.0f, 0.0f, false) && slab(o.y, d.y); break;
        }
        if (!hit) return false;
        yBot = t0; yTop = t1;   // the line is (x, t, z), so t is the world height
        return true;
    }

    float Renderer::SupportAt(float x, float z, float feet, float stepUp) const
    {
        float best = GroundAt(x, z);   // the floor and the dirt bike ramps
        float reach = feet + stepUp;
        for (auto const& c : m_colliders)
        {
            if (c.hi.y < best || c.lo.y > reach) continue;
            float b, t;
            if (ColumnHit(c, x, z, b, t) && t <= reach && t > best) best = t;
        }
        return best;
    }

    bool Renderer::BodyBlocked(float x, float z, float feet, float height, int* hits) const
    {
        const float r = AnimalBody() ? BodyRadius * 1.3f : BodyRadius;
        const float sx[9] = { 0, r, -r, 0, 0, r * 0.707f, -r * 0.707f, r * 0.707f, -r * 0.707f };
        const float sz[9] = { 0, 0, 0, r, -r, r * 0.707f, r * 0.707f, -r * 0.707f, -r * 0.707f };
        float low = feet + StepUp, head = feet + height - 0.05f;
        int n = 0;
        for (auto const& c : m_colliders)
        {
            if (c.terrain || c.hi.y <= low || c.lo.y >= head) continue;
            if (c.hi.x < x - r || c.lo.x > x + r || c.hi.z < z - r || c.lo.z > z + r) continue;
            for (int s = 0; s < 9; ++s)
            {
                float b, t;
                if (ColumnHit(c, x + sx[s], z + sz[s], b, t) && t > low && b < head)
                {
                    ++n;
                    if (!hits) return true;
                }
            }
        }
        if (hits) *hits = n;
        return n > 0;
    }

    float Renderer::CeilingAbove(float x, float z, float feet, float head) const
    {
        float ceiling = 1e9f;
        for (auto const& c : m_colliders)
        {
            if (c.terrain || c.lo.y < feet + StepUp || c.lo.y > head + 0.5f) continue;
            float b, t;
            if (ColumnHit(c, x, z, b, t) && b > feet + StepUp && b < ceiling) ceiling = b;
        }
        return ceiling;
    }

    // Walk to (nx, nz) unless that puts XiRo inside something; then slide along it.
    void Renderer::MovePlayerXZ(float nx, float nz)
    {
        float x = m_playerPos.x, z = m_playerPos.z, feet = m_playerPos.y, h = BodyHeight();
        if (m_colliders.empty() || (nx == x && nz == z)) { m_playerPos.x = nx; m_playerPos.z = nz; return; }
        int before = 0;
        BodyBlocked(x, z, feet, h, &before);
        auto ok = [&](float px, float pz)
        {
            if (before == 0) return !BodyBlocked(px, pz, feet, h);
            int after = 0;
            BodyBlocked(px, pz, feet, h, &after);
            return after <= before;   // already stuck: any step that isn't deeper in is allowed
        };
        if (ok(nx, nz)) { m_playerPos.x = nx; m_playerPos.z = nz; }
        else if (ok(nx, z)) m_playerPos.x = nx;
        else if (ok(x, nz)) m_playerPos.z = nz;
    }

    // After walking: push out of anything that moved into him, then stand on the ground, fall, or fly.
    void Renderer::SettlePlayer(float dt)
    {
        float h = BodyHeight();
        // Something moved into him (or he was put inside it): nearest free spot within a metre.
        if (!m_riding && !m_colliders.empty() && BodyBlocked(m_playerPos.x, m_playerPos.z, m_playerPos.y, h))
        {
            bool freed = false;
            for (float d : { 0.06f, 0.15f, 0.3f, 0.6f, 1.0f })
            {
                for (int k = 0; k < 8 && !freed; ++k)
                {
                    float a = XM_2PI * k / 8.0f;
                    float px = std::clamp(m_playerPos.x + std::sin(a) * d, -60.0f, 60.0f);
                    float pz = std::clamp(m_playerPos.z + std::cos(a) * d, -60.0f, 60.0f);
                    if (!BodyBlocked(px, pz, m_playerPos.y, h)) { m_playerPos.x = px; m_playerPos.z = pz; freed = true; }
                }
                if (freed) break;
            }
            if (!freed)
            {
                // Inside a hill or a low block: stand on top of it if that is within reach.
                float top = SupportAt(m_playerPos.x, m_playerPos.z, m_playerPos.y, 2.5f);
                if (top > m_playerPos.y) { m_playerPos.y = top; m_velY = 0.0f; m_grounded = true; }
            }
        }

        if (m_riding) { m_groundY = m_playerPos.y; return; }

        if (m_flying)
        {
            float ground = SupportAt(m_playerPos.x, m_playerPos.z, m_playerPos.y, 0.3f);
            float ceiling = CeilingAbove(m_playerPos.x, m_playerPos.z, m_playerPos.y, m_playerPos.y + h);
            m_playerPos.y = std::clamp(m_playerPos.y, ground, std::max(ground, std::min(60.0f, ceiling - h - 0.01f)));
            m_groundY = ground;
            m_grounded = m_playerPos.y <= ground + 0.001f;
            return;
        }

        if (m_grounded)
        {
            float ground = SupportAt(m_playerPos.x, m_playerPos.z, m_playerPos.y, StepUp);
            if (ground >= m_playerPos.y - StepDown)
            {
                m_playerPos.y = ground;   // up and down slopes, onto steps
                m_velY = 0.0f;
                m_groundY = ground;
                return;
            }
            m_grounded = false;   // walked off an edge
            m_velY = 0.0f;
        }

        float before = m_playerPos.y;
        m_velY -= 18.0f * dt;   // Gravity (Renderer.cpp)
        m_playerPos.y += m_velY * dt;
        if (m_velY > 0.0f)
        {
            float ceiling = CeilingAbove(m_playerPos.x, m_playerPos.z, before, m_playerPos.y + h);
            if (m_playerPos.y + h > ceiling) { m_playerPos.y = std::max(before, ceiling - h - 0.01f); m_velY = 0.0f; }
        }
        float ground = SupportAt(m_playerPos.x, m_playerPos.z, std::max(before, m_playerPos.y), 0.05f);
        m_groundY = ground;
        if (m_playerPos.y <= ground)
        {
            m_playerPos.y = ground;
            m_velY = 0.0f;
            m_grounded = true;
            m_audio.Play(Sound::Land, 0.6f);
        }
    }
}

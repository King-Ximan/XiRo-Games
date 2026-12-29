// XiRo: Sentinel - Xi World at night.
//
// A city grid on a 14 m pitch: streets run along x = 7 + 14k and z = 7 + 14k (the ground shader paints
// them), towers stand on the blocks between. The central plaza (about 63 x 63 m) is kept open, with the
// Sentinel spire in the middle, cover (barriers, planters, a bus shelter, parked cars), lamps and holo
// signs. Machines come in through the street mouths around the plaza.
#include "pch.h"
#include "Game.h"

using namespace DirectX;

namespace
{
    constexpr float Pitch = 14.0f;
    constexpr int   Blocks = 9;                  // blocks each way from the centre
    constexpr float Edge = Pitch * Blocks + 4.0f;

    const XMFLOAT3 Concrete(0.32f, 0.32f, 0.34f);
    const XMFLOAT3 Graphite(0.09f, 0.095f, 0.11f);
    const XMFLOAT3 Steel(0.42f, 0.46f, 0.52f);
    const XMFLOAT3 Cyan(0.15f, 0.85f, 1.0f);
    const XMFLOAT3 Gold(0.95f, 0.7f, 0.3f);

    bool PlazaBlock(int i, int j) { return std::abs(i) <= 2 && std::abs(j) <= 2; }

    // Slab test of a ray against a box; distance or -1.
    float RayBox(XMFLOAT3 o, XMFLOAT3 d, float x0, float x1, float y0, float y1, float z0, float z1)
    {
        float tmin = 0.0f, tmax = 1e9f;
        const float lo[3] = { x0, y0, z0 }, hi[3] = { x1, y1, z1 };
        const float oo[3] = { o.x, o.y, o.z }, dd[3] = { d.x, d.y, d.z };
        for (int a = 0; a < 3; ++a)
        {
            if (std::fabs(dd[a]) < 1e-8f)
            {
                if (oo[a] < lo[a] || oo[a] > hi[a]) return -1.0f;
                continue;
            }
            float inv = 1.0f / dd[a];
            float t0 = (lo[a] - oo[a]) * inv, t1 = (hi[a] - oo[a]) * inv;
            if (t0 > t1) std::swap(t0, t1);
            tmin = std::max(tmin, t0);
            tmax = std::min(tmax, t1);
            if (tmin > tmax) return -1.0f;
        }
        return tmin;
    }
}

namespace Sentinel
{
    void Game::AddProp(Piece const& p, bool transparent)
    {
        if (transparent) m_glass.push_back(p);
        else m_props.push_back(p);
    }

    void Game::AddBox(XMFLOAT3 c, XMFLOAT3 s, XMFLOAT3 color, int surface, float spec, float emissive, bool collide)
    {
        Piece p;
        p.pos = c; p.scale = s; p.color = color; p.surface = surface; p.spec = spec; p.emissive = emissive;
        p.shininess = spec > 0.5f ? 90.0f : 24.0f;
        if (emissive > 0.5f) p.castShadow = false;
        AddProp(p);
        if (collide)
            m_colliders.push_back({ c.x - s.x * 0.5f, c.x + s.x * 0.5f, c.z - s.z * 0.5f, c.z + s.z * 0.5f, c.y - s.y * 0.5f, c.y + s.y * 0.5f, false });
    }

    void Game::AddCylinder(XMFLOAT3 c, float r, float h, XMFLOAT3 color, int surface, float spec, float emissive, bool collide)
    {
        Piece p;
        p.pos = c; p.scale = XMFLOAT3(r * 2.0f, h, r * 2.0f); p.color = color; p.surface = surface;
        p.spec = spec; p.emissive = emissive; p.mesh = MeshKind::Cylinder; p.shininess = spec > 0.5f ? 90.0f : 24.0f;
        if (emissive > 0.5f) p.castShadow = false;
        AddProp(p);
        if (collide)
        {
            float k = r * 0.85f;
            m_colliders.push_back({ c.x - k, c.x + k, c.z - k, c.z + k, c.y - h * 0.5f, c.y + h * 0.5f, false });
        }
    }

    void Game::BuildWorld()
    {
        m_props.clear();
        m_glass.clear();
        m_colliders.clear();
        m_towers.clear();
        m_spawns.clear();
        m_relaySpots.clear();
        m_lamps.clear();
        m_rng = 0x51E7A1u;

        // The ground: wet asphalt with the street grid painted by the shader.
        Piece ground;
        ground.pos = XMFLOAT3(0, -0.5f, 0);
        ground.scale = XMFLOAT3(Edge * 2.0f + 40.0f, 1.0f, Edge * 2.0f + 40.0f);
        ground.surface = SurfGround;
        ground.color = XMFLOAT3(1, 1, 1);
        ground.castShadow = false;
        AddProp(ground);

        BuildPlaza();
        BuildCity();

        // Invisible walls at the edge of the city.
        m_colliders.push_back({ -Edge - 10.0f, -Edge, -Edge - 10.0f, Edge + 10.0f, -5.0f, 200.0f, false });
        m_colliders.push_back({ Edge, Edge + 10.0f, -Edge - 10.0f, Edge + 10.0f, -5.0f, 200.0f, false });
        m_colliders.push_back({ -Edge, Edge, -Edge - 10.0f, -Edge, -5.0f, 200.0f, false });
        m_colliders.push_back({ -Edge, Edge, Edge, Edge + 10.0f, -5.0f, 200.0f, false });

        // Street mouths around the plaza, where the machines come in.
        const float s[8][2] = { { 7, -60 }, { -7, 60 }, { 60, -7 }, { -60, 7 }, { 35, -60 }, { -35, 60 }, { 60, 35 }, { -60, -35 } };
        for (auto const& p : s) m_spawns.push_back(XMFLOAT3(p[0], 0.0f, p[1]));
        // Jammer relays (mission 2) on three street corners beyond the plaza.
        m_relaySpots.push_back(XMFLOAT3(49.0f, 0.0f, -49.0f));
        m_relaySpots.push_back(XMFLOAT3(-49.0f, 0.0f, -21.0f));
        m_relaySpots.push_back(XMFLOAT3(21.0f, 0.0f, 63.0f));
        m_towersDirty = true;
    }

    void Game::BuildPlaza()
    {
        // The Sentinel spire: a tapering pillar of dark glass and steel with cyan rings, a beacon on top.
        m_spire = XMFLOAT3(0.0f, 0.0f, 0.0f);
        AddCylinder(XMFLOAT3(0, 0.4f, 0), 4.2f, 0.8f, Concrete, SurfSolid, 0.3f);
        AddCylinder(XMFLOAT3(0, 0.95f, 0), 3.4f, 0.3f, Graphite, SurfSolid, 0.8f);
        AddCylinder(XMFLOAT3(0, 14.0f, 0), 2.2f, 26.0f, Graphite, SurfSolid, 0.9f);
        AddCylinder(XMFLOAT3(0, 33.0f, 0), 1.5f, 12.0f, Steel, SurfSolid, 0.95f, 0.0f, false);
        AddCylinder(XMFLOAT3(0, 42.0f, 0), 0.6f, 6.0f, Steel, SurfSolid, 0.95f, 0.0f, false);
        for (int i = 0; i < 6; ++i)
        {
            float y = 4.0f + i * 5.0f;
            Piece ring; ring.pos = XMFLOAT3(0, y, 0); ring.scale = XMFLOAT3(4.7f, 0.18f, 4.7f); ring.mesh = MeshKind::Cylinder;
            ring.color = Cyan; ring.emissive = 3.0f; ring.surface = SurfEmissive; ring.castShadow = false;
            AddProp(ring);
        }
        Piece beacon; beacon.pos = XMFLOAT3(0, 46.0f, 0); beacon.scale = XMFLOAT3(1.6f, 1.6f, 1.6f); beacon.mesh = MeshKind::Sphere;
        beacon.color = XMFLOAT3(0.4f, 0.95f, 1.0f); beacon.emissive = 6.0f; beacon.surface = SurfEmissive; beacon.castShadow = false;
        AddProp(beacon);
        // The beacon switch plate at the spire's foot (south side).
        AddBox(XMFLOAT3(0, 0.9f, 3.9f), XMFLOAT3(1.6f, 1.8f, 0.4f), Graphite, SurfSolid, 0.8f);
        AddBox(XMFLOAT3(0, 1.2f, 4.12f), XMFLOAT3(1.0f, 0.5f, 0.06f), Cyan, SurfEmissive, 0.0f, 2.5f, false);

        // Cover: concrete barriers, planters, low walls, a bus shelter, parked cars, crates.
        auto barrier = [&](float x, float z, float yaw)
        {
            Piece b; b.pos = XMFLOAT3(x, 0.55f, z); b.scale = XMFLOAT3(3.2f, 1.1f, 0.7f); b.rot = XMFLOAT3(0, yaw, 0);
            b.color = Concrete; b.spec = 0.25f;
            AddProp(b);
            Piece stripe = b; stripe.pos.y = 0.95f; stripe.scale = XMFLOAT3(3.22f, 0.08f, 0.72f); stripe.color = XMFLOAT3(1.0f, 0.55f, 0.1f);
            stripe.emissive = 1.5f; stripe.surface = SurfEmissive; stripe.castShadow = false;
            AddProp(stripe);
            float c = std::fabs(std::cos(yaw)), s = std::fabs(std::sin(yaw));
            float hx = 1.6f * c + 0.35f * s, hz = 1.6f * s + 0.35f * c;
            m_colliders.push_back({ x - hx, x + hx, z - hz, z + hz, 0.0f, 1.1f, false });
        };
        barrier(-12.0f, 10.0f, 0.3f);
        barrier(12.0f, 10.0f, -0.3f);
        barrier(-16.0f, -12.0f, -0.4f);
        barrier(16.0f, -12.0f, 0.4f);
        barrier(0.0f, -20.0f, 0.0f);
        barrier(-24.0f, 0.0f, XM_PIDIV2);
        barrier(24.0f, 0.0f, XM_PIDIV2);
        barrier(-8.0f, 26.0f, 0.0f);
        barrier(8.0f, 26.0f, 0.0f);

        // Planters with glowing trees (holographic leaves).
        auto planter = [&](float x, float z)
        {
            AddBox(XMFLOAT3(x, 0.45f, z), XMFLOAT3(2.6f, 0.9f, 2.6f), XMFLOAT3(0.22f, 0.22f, 0.24f), SurfSolid, 0.3f);
            AddCylinder(XMFLOAT3(x, 2.4f, z), 0.15f, 3.2f, XMFLOAT3(0.18f, 0.12f, 0.08f), SurfSolid, 0.2f, 0.0f, false);
            Piece crown; crown.pos = XMFLOAT3(x, 4.4f, z); crown.scale = XMFLOAT3(2.6f, 2.0f, 2.6f); crown.mesh = MeshKind::Sphere;
            crown.color = XMFLOAT3(0.1f, 0.9f, 0.6f); crown.surface = SurfHologram; crown.alpha = 0.55f; crown.castShadow = false;
            AddProp(crown, true);
        };
        planter(-20.0f, 20.0f);
        planter(20.0f, 20.0f);
        planter(-20.0f, -22.0f);
        planter(20.0f, -22.0f);

        // Low walls on the plaza corners, a step up (good for super-jump lines).
        AddBox(XMFLOAT3(-28.0f, 1.0f, 28.0f), XMFLOAT3(6.0f, 2.0f, 1.0f), Concrete, SurfSolid, 0.25f);
        AddBox(XMFLOAT3(28.0f, 1.0f, -28.0f), XMFLOAT3(6.0f, 2.0f, 1.0f), Concrete, SurfSolid, 0.25f);
        AddBox(XMFLOAT3(28.0f, 1.5f, 28.0f), XMFLOAT3(4.0f, 3.0f, 4.0f), Concrete, SurfSolid, 0.25f);
        AddBox(XMFLOAT3(-28.0f, 1.5f, -28.0f), XMFLOAT3(4.0f, 3.0f, 4.0f), Concrete, SurfSolid, 0.25f);

        // Bus shelter with a glowing ad panel.
        AddBox(XMFLOAT3(-14.0f, 2.6f, 30.0f), XMFLOAT3(6.0f, 0.15f, 2.2f), Steel, SurfSolid, 0.8f);
        AddBox(XMFLOAT3(-16.8f, 1.3f, 30.0f), XMFLOAT3(0.15f, 2.6f, 2.0f), Steel, SurfSolid, 0.8f);
        AddBox(XMFLOAT3(-11.2f, 1.3f, 30.0f), XMFLOAT3(0.15f, 2.6f, 2.0f), Steel, SurfSolid, 0.8f);
        AddBox(XMFLOAT3(-14.0f, 1.4f, 31.0f), XMFLOAT3(5.6f, 2.2f, 0.1f), XMFLOAT3(1.0f, 0.2f, 0.7f), SurfEmissive, 0.0f, 1.6f);

        // Parked cars (boxy, with head and tail lights).
        auto car = [&](float x, float z, float yaw, XMFLOAT3 paint)
        {
            Piece body; body.pos = XMFLOAT3(x, 0.6f, z); body.scale = XMFLOAT3(1.9f, 0.8f, 4.4f); body.rot = XMFLOAT3(0, yaw, 0);
            body.color = paint; body.spec = 0.85f; body.shininess = 120.0f;
            AddProp(body);
            Piece cab = body; cab.pos.y = 1.25f; cab.scale = XMFLOAT3(1.7f, 0.6f, 2.2f); cab.color = XMFLOAT3(0.03f, 0.04f, 0.06f); cab.spec = 0.95f;
            AddProp(cab);
            float sx = std::sin(yaw), cz = std::cos(yaw);
            for (int k = 0; k < 2; ++k)
            {
                float along = k == 0 ? 2.21f : -2.21f;
                for (float side : { -0.65f, 0.65f })
                {
                    Piece l; l.pos = XMFLOAT3(x + sx * along + cz * side, 0.7f, z + cz * along - sx * side); l.scale = XMFLOAT3(0.3f, 0.12f, 0.05f);
                    l.rot = XMFLOAT3(0, yaw, 0);
                    l.color = k == 0 ? XMFLOAT3(1.0f, 0.95f, 0.85f) : XMFLOAT3(1.0f, 0.1f, 0.08f);
                    l.emissive = 3.0f; l.surface = SurfEmissive; l.castShadow = false;
                    AddProp(l);
                }
            }
            float c = std::fabs(cz), s = std::fabs(sx);
            float hx = 0.95f * c + 2.2f * s, hz = 0.95f * s + 2.2f * c;
            m_colliders.push_back({ x - hx, x + hx, z - hz, z + hz, 0.0f, 1.55f, false });
        };
        car(5.0f, 33.5f, XM_PIDIV2, XMFLOAT3(0.6f, 0.05f, 0.05f));
        car(-30.5f, -9.0f, 0.0f, XMFLOAT3(0.05f, 0.15f, 0.45f));
        car(31.0f, 12.0f, 0.05f, XMFLOAT3(0.85f, 0.85f, 0.88f));
        car(-4.0f, -32.0f, XM_PIDIV2 + 0.1f, XMFLOAT3(0.12f, 0.12f, 0.13f));

        // Crates by the spire.
        AddBox(XMFLOAT3(7.0f, 0.6f, -6.0f), XMFLOAT3(1.2f, 1.2f, 1.2f), XMFLOAT3(0.35f, 0.28f, 0.18f), SurfSolid, 0.2f);
        AddBox(XMFLOAT3(8.3f, 0.6f, -6.2f), XMFLOAT3(1.2f, 1.2f, 1.2f), XMFLOAT3(0.35f, 0.28f, 0.18f), SurfSolid, 0.2f);
        AddBox(XMFLOAT3(7.6f, 1.8f, -6.1f), XMFLOAT3(1.2f, 1.2f, 1.2f), XMFLOAT3(0.35f, 0.28f, 0.18f), SurfSolid, 0.2f);
        AddBox(XMFLOAT3(-7.5f, 0.6f, 7.0f), XMFLOAT3(1.2f, 1.2f, 1.2f), XMFLOAT3(0.2f, 0.32f, 0.3f), SurfSolid, 0.2f);

        // Street lamps around the plaza (they also light it).
        for (int i = 0; i < 12; ++i)
        {
            float a = i * XM_2PI / 12.0f + 0.13f;
            float x = std::cos(a) * 33.0f, z = std::sin(a) * 33.0f;
            AddCylinder(XMFLOAT3(x, 3.0f, z), 0.1f, 6.0f, Graphite, SurfSolid, 0.8f);
            Piece head; head.pos = XMFLOAT3(x, 6.1f, z); head.scale = XMFLOAT3(0.9f, 0.18f, 0.9f); head.mesh = MeshKind::Cylinder;
            head.color = XMFLOAT3(1.0f, 0.85f, 0.6f); head.emissive = 4.0f; head.surface = SurfEmissive; head.castShadow = false;
            AddProp(head);
            m_lamps.push_back(XMFLOAT3(x, 5.6f, z));
        }

        // Holo signs at the plaza edges.
        const XMFLOAT3 neon[4] = { { 1.0f, 0.15f, 0.6f }, { 0.1f, 0.9f, 1.0f }, { 1.0f, 0.55f, 0.1f }, { 0.6f, 1.0f, 0.2f } };
        for (int i = 0; i < 4; ++i)
        {
            float a = i * XM_PIDIV2 + XM_PIDIV4;
            Piece sign; sign.pos = XMFLOAT3(std::cos(a) * 40.0f, 12.0f, std::sin(a) * 40.0f); sign.scale = XMFLOAT3(6.0f, 3.0f, 0.2f);
            sign.rot = XMFLOAT3(0, -a + XM_PIDIV2, 0);
            sign.color = neon[i]; sign.surface = SurfHologram; sign.alpha = 0.7f; sign.castShadow = false;
            AddProp(sign, true);
        }
    }

    void Game::BuildCity()
    {
        auto addTower = [&](float x, float z, float w, float d, float h, float seed)
        {
            TowerInstance t;
            float shade = 0.05f + 0.07f * Rand();
            float tintR = shade * (0.9f + 0.3f * Rand()), tintB = shade * (1.0f + 0.4f * Rand());
            t.row0 = XMFLOAT4(w, 0, 0, x);
            t.row1 = XMFLOAT4(0, h, 0, h * 0.5f);
            t.row2 = XMFLOAT4(0, 0, d, z);
            t.color = XMFLOAT4(tintR, shade, tintB, seed);
            m_towers.push_back(t);
            m_colliders.push_back({ x - w * 0.5f, x + w * 0.5f, z - d * 0.5f, z + d * 0.5f, 0.0f, h, false });
        };

        for (int i = -Blocks; i <= Blocks; ++i)
            for (int j = -Blocks; j <= Blocks; ++j)
            {
                if (PlazaBlock(i, j)) continue;
                float cx = i * Pitch, cz = j * Pitch;
                // Relay corners stay open around the relays.
                bool nearRelay = false;
                for (auto const& r : { XMFLOAT3(49.0f, 0, -49.0f), XMFLOAT3(-49.0f, 0, -21.0f), XMFLOAT3(21.0f, 0, 63.0f) })
                    if (std::fabs(cx - r.x) < 8.0f && std::fabs(cz - r.z) < 8.0f) nearRelay = true;
                if (nearRelay) continue;
                float ring = static_cast<float>(std::max(std::abs(i), std::abs(j)));
                if (ring <= 3.0f && Rand() < 0.25f)
                {
                    // Low buildings near the plaza: shops with lit fronts (roofs to land on).
                    float h = Rand(4.0f, 8.0f);
                    addTower(cx, cz, Rand(7.5f, 8.6f), Rand(7.5f, 8.6f), h, Rand() * 100.0f);
                    continue;
                }
                float h = 14.0f + Rand() * 22.0f + (ring - 3.0f) * Rand(2.0f, 7.0f);
                if (Rand() < 0.08f) h *= 1.7f;
                float w = Rand(7.0f, 8.6f), d = Rand(7.0f, 8.6f);
                float seed = Rand() * 100.0f;
                addTower(cx, cz, w, d, h, seed);
                if (h > 40.0f && Rand() < 0.4f)
                {
                    TowerInstance crown = m_towers.back();
                    float ch = h * Rand(0.12f, 0.25f);
                    crown.row0.x *= 0.6f; crown.row2.z *= 0.6f;
                    crown.row1.y = ch; crown.row1.w = h + ch * 0.5f;
                    crown.color.w = seed + 13.0f;
                    m_towers.push_back(crown);
                }
                // Rooftop beacons.
                if (Rand() < 0.2f)
                {
                    Piece light; light.pos = XMFLOAT3(cx, h + 0.6f, cz); light.scale = XMFLOAT3(0.5f, 0.5f, 0.5f); light.mesh = MeshKind::Sphere;
                    light.color = XMFLOAT3(1.0f, 0.1f, 0.08f); light.emissive = 4.0f; light.surface = SurfEmissive; light.castShadow = false;
                    AddProp(light);
                }
            }

        // Neon signs over the streets.
        const XMFLOAT3 neon[4] = { { 1.0f, 0.15f, 0.6f }, { 0.1f, 0.9f, 1.0f }, { 1.0f, 0.55f, 0.1f }, { 0.6f, 1.0f, 0.2f } };
        for (int i = 0; i < 70; ++i)
        {
            int bi = static_cast<int>(Rand(-Blocks, Blocks + 0.99f)), bj = static_cast<int>(Rand(-Blocks, Blocks + 0.99f));
            if (PlazaBlock(bi, bj)) continue;
            bool alongX = Rand() < 0.5f;
            float x = bi * Pitch + (alongX ? Rand(-3.0f, 3.0f) : 4.6f * (Rand() < 0.5f ? -1.0f : 1.0f));
            float z = bj * Pitch + (alongX ? 4.6f * (Rand() < 0.5f ? -1.0f : 1.0f) : Rand(-3.0f, 3.0f));
            Piece sign; sign.pos = XMFLOAT3(x, Rand(4.0f, 11.0f), z);
            sign.scale = alongX ? XMFLOAT3(Rand(1.2f, 2.4f), Rand(2.5f, 4.5f), 0.3f) : XMFLOAT3(0.3f, Rand(2.5f, 4.5f), Rand(1.2f, 2.4f));
            sign.color = neon[i % 4]; sign.emissive = 3.0f; sign.surface = SurfEmissive; sign.castShadow = false;
            AddProp(sign);
        }

        // Jammer relay pads (the relays themselves are drawn while they stand).
        for (auto const& r : { XMFLOAT3(49.0f, 0, -49.0f), XMFLOAT3(-49.0f, 0, -21.0f), XMFLOAT3(21.0f, 0, 63.0f) })
            AddCylinder(XMFLOAT3(r.x, 0.1f, r.z), 2.4f, 0.2f, Graphite, SurfSolid, 0.6f, 0.0f, false);
    }

    // ---- collision

    float Game::SupportHeight(XMFLOAT3 p, float radius) const
    {
        float best = 0.0f;   // the street
        for (auto const& c : m_colliders)
        {
            if (p.x + radius < c.x0 || p.x - radius > c.x1 || p.z + radius < c.z0 || p.z - radius > c.z1) continue;
            float reach = c.stepUp ? 2.3f : 0.6f;
            if (p.y >= c.top - reach && c.top > best) best = c.top;
        }
        return best;
    }

    void Game::PushOut(XMFLOAT3& p, float radius) const
    {
        for (auto const& c : m_colliders)
        {
            if (c.stepUp) continue;
            if (p.y >= c.top - 0.6f || p.y + 1.7f <= c.bottom) continue;
            float x0 = c.x0 - radius, x1 = c.x1 + radius, z0 = c.z0 - radius, z1 = c.z1 + radius;
            if (p.x <= x0 || p.x >= x1 || p.z <= z0 || p.z >= z1) continue;
            float dl = p.x - x0, dr = x1 - p.x, dn = p.z - z0, df = z1 - p.z;
            float m = std::min(std::min(dl, dr), std::min(dn, df));
            if (m == dl) p.x = x0;
            else if (m == dr) p.x = x1;
            else if (m == dn) p.z = z0;
            else p.z = z1;
        }
    }

    float Game::RayWorld(XMFLOAT3 from, XMFLOAT3 dir, float maxDist) const
    {
        float best = maxDist;
        // The ground.
        if (dir.y < -1e-5f && from.y > 0.0f)
        {
            float t = -from.y / dir.y;
            if (t < best) best = t;
        }
        for (auto const& c : m_colliders)
        {
            float t = RayBox(from, dir, c.x0, c.x1, c.bottom, c.top, c.z0, c.z1);
            if (t >= 0.0f && t < best) best = t;
        }
        return best;
    }

    bool Game::LineOfSight(XMFLOAT3 a, XMFLOAT3 b) const
    {
        XMFLOAT3 d(b.x - a.x, b.y - a.y, b.z - a.z);
        float l = std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
        if (l < 0.01f) return true;
        XMFLOAT3 n(d.x / l, d.y / l, d.z / l);
        return RayWorld(a, n, l) >= l - 0.3f;
    }
}

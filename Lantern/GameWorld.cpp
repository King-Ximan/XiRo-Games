// XiRo: Lantern Over Victoria - the world: the holographic Command Table at giant scale, with
// Victoria Harbour projected on its field as a hologram city.
//
// Scale: the Command Table (2,000 x 1,200 mm) is 300 x 180 m here. Its projection field
// holds Kowloon (north, far side), the harbour, and Hong Kong Island with the Peak (near side).
// The rear spine tower, the boom and the projector pod rise over it; the Front camera stands
// at the far edge, the Left and Right cameras on low posts at the table ends, and the two
// glass tabs on their T-rail. The Vesh open the sky from the projector pod.
#include "pch.h"
#include "Game.h"

using namespace DirectX;

namespace
{
    constexpr float TableX = 150.0f, TableZ = 90.0f, DeskY = -2.0f;
    constexpr float FieldX = 135.0f, FieldZ = 76.0f, HarbourZ = 15.0f;
    constexpr float WaterY = -1.2f;

    const XMFLOAT3 Graphite(0.09f, 0.095f, 0.11f);
    const XMFLOAT3 Gold(0.85f, 0.62f, 0.25f);
    const XMFLOAT3 Steel(0.42f, 0.46f, 0.52f);
    const XMFLOAT3 Cyan(0.15f, 0.85f, 1.0f);

    bool Reserved(float x, float z, float m)
    {
        auto in = [&](float x0, float x1, float z0, float z1) { return x > x0 - m && x < x1 + m && z > z0 - m && z < z1 + m; };
        if (in(-118.0f, -36.0f, -40.0f, -15.0f)) return true;   // container terminal and cranes
        if (in(-40.0f, -20.0f, -20.0f, -15.0f)) return true;    // ferry pier
        if (in(96.0f, 126.0f, -66.0f, -44.0f)) return true;     // Mei Ling's workshop, Kwun Tong
        if (in(-26.0f, 26.0f, 18.0f, 70.0f)) return true;       // Central plaza and the Resonance Tower
        float dx = x - 95.0f, dz = z - 50.0f;
        if (dx * dx + dz * dz < (33.0f + m) * (33.0f + m)) return true;   // Victoria Peak
        return false;
    }
}

namespace Lantern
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
        AddProp(p);
        if (collide)
            m_colliders.push_back({ c.x - s.x * 0.5f, c.x + s.x * 0.5f, c.z - s.z * 0.5f, c.z + s.z * 0.5f, c.y - s.y * 0.5f, c.y + s.y * 0.5f, false });
    }

    void Game::AddCylinder(XMFLOAT3 c, float r, float h, XMFLOAT3 color, int surface, float spec, float emissive, bool collide)
    {
        Piece p;
        p.pos = c; p.scale = XMFLOAT3(r * 2.0f, h, r * 2.0f); p.color = color; p.surface = surface;
        p.spec = spec; p.emissive = emissive; p.mesh = MeshKind::Cylinder; p.shininess = spec > 0.5f ? 90.0f : 24.0f;
        AddProp(p);
        if (collide)
        {
            float k = r * 0.8f;
            m_colliders.push_back({ c.x - k, c.x + k, c.z - k, c.z + k, c.y - h * 0.5f, c.y + h * 0.5f, false });
        }
    }

    void Game::BuildWorld()
    {
        m_props.clear();
        m_glass.clear();
        m_colliders.clear();
        m_anchors.clear();
        m_towers.clear();
        m_rng = 0x2545F491u;
        BuildDesk();
        BuildHarbour();
        BuildCentral();
        BuildPeak();
        BuildCity();
        m_towersDirty = true;
    }

    void Game::BuildDesk()
    {
        // The table: matte grey top, graphite edge band with a gold accent, four legs into the dark room.
        AddBox(XMFLOAT3(0, DeskY - 5.0f, 0), XMFLOAT3(TableX * 2, 10.0f, TableZ * 2), XMFLOAT3(1, 1, 1), SurfDesk, 0.2f, 0.0f, false);
        AddBox(XMFLOAT3(0, DeskY - 1.0f, TableZ + 0.6f), XMFLOAT3(TableX * 2 + 2.4f, 2.2f, 1.2f), Graphite, SurfSolid, 0.7f, 0.0f, false);
        AddBox(XMFLOAT3(0, DeskY - 1.0f, -TableZ - 0.6f), XMFLOAT3(TableX * 2 + 2.4f, 2.2f, 1.2f), Graphite, SurfSolid, 0.7f, 0.0f, false);
        AddBox(XMFLOAT3(TableX + 0.6f, DeskY - 1.0f, 0), XMFLOAT3(1.2f, 2.2f, TableZ * 2), Graphite, SurfSolid, 0.7f, 0.0f, false);
        AddBox(XMFLOAT3(-TableX - 0.6f, DeskY - 1.0f, 0), XMFLOAT3(1.2f, 2.2f, TableZ * 2), Graphite, SurfSolid, 0.7f, 0.0f, false);
        AddBox(XMFLOAT3(0, DeskY - 2.3f, TableZ + 1.25f), XMFLOAT3(TableX * 2 + 2.4f, 0.3f, 0.12f), Gold, SurfSolid, 0.9f, 0.4f, false);
        for (int i = 0; i < 4; ++i)
        {
            float x = (i & 1) ? TableX - 10.0f : -TableX + 10.0f;
            float z = (i & 2) ? TableZ - 10.0f : -TableZ + 10.0f;
            AddBox(XMFLOAT3(x, -55.0f, z), XMFLOAT3(8.0f, 86.0f, 8.0f), Graphite, SurfSolid, 0.5f, 0.0f, false);
        }
        AddBox(XMFLOAT3(0, -98.5f, 0), XMFLOAT3(1400.0f, 1.0f, 1400.0f), XMFLOAT3(0.03f, 0.03f, 0.035f), SurfSolid, 0.1f, 0.0f, false);

        // The projection field: Kowloon and Island plates of light, the harbour between them.
        Piece kowloon;
        kowloon.pos = XMFLOAT3(0, -1.0f, -(HarbourZ + FieldZ) * 0.5f);
        kowloon.scale = XMFLOAT3(FieldX * 2, 2.0f, FieldZ - HarbourZ);
        kowloon.surface = SurfGround;
        AddProp(kowloon);
        Piece island = kowloon;
        island.pos.z = (HarbourZ + FieldZ) * 0.5f;
        AddProp(island);
        m_colliders.push_back({ -FieldX, FieldX, -FieldZ, -HarbourZ, DeskY, 0.0f, true });
        m_colliders.push_back({ -FieldX, FieldX, HarbourZ, FieldZ, DeskY, 0.0f, true });

        Piece water;
        water.pos = XMFLOAT3(0, WaterY - 0.05f, 0);
        water.scale = XMFLOAT3(FieldX * 2, 0.1f, HarbourZ * 2);
        water.surface = SurfWater;
        water.castShadow = false;
        AddProp(water);

        // Glowing field border and waterfront edges (the hologram's limits).
        auto strip = [&](XMFLOAT3 c, XMFLOAT3 s)
        {
            Piece p; p.pos = c; p.scale = s; p.color = Cyan; p.emissive = 2.2f; p.surface = SurfEmissive; p.castShadow = false;
            AddProp(p);
        };
        strip(XMFLOAT3(0, DeskY + 0.05f, -FieldZ - 0.3f), XMFLOAT3(FieldX * 2, 0.1f, 0.25f));
        strip(XMFLOAT3(0, DeskY + 0.05f, FieldZ + 0.3f), XMFLOAT3(FieldX * 2, 0.1f, 0.25f));
        strip(XMFLOAT3(-FieldX - 0.3f, DeskY + 0.05f, 0), XMFLOAT3(0.25f, 0.1f, FieldZ * 2));
        strip(XMFLOAT3(FieldX + 0.3f, DeskY + 0.05f, 0), XMFLOAT3(0.25f, 0.1f, FieldZ * 2));
        strip(XMFLOAT3(0, 0.02f, -HarbourZ + 0.1f), XMFLOAT3(FieldX * 2, 0.06f, 0.2f));
        strip(XMFLOAT3(0, 0.02f, HarbourZ - 0.1f), XMFLOAT3(FieldX * 2, 0.06f, 0.2f));
        strip(XMFLOAT3(0, -1.0f, -FieldZ), XMFLOAT3(FieldX * 2, 2.0f, 0.05f));
        strip(XMFLOAT3(0, -1.0f, FieldZ), XMFLOAT3(FieldX * 2, 2.0f, 0.05f));

        // Rear spine tower behind the far edge, the boom and the projector pod overhead.
        const float podY = 205.0f;
        AddBox(XMFLOAT3(0, podY * 0.5f - 6.0f, -TableZ - 9.0f), XMFLOAT3(18.0f, podY + 8.0f, 10.0f), Graphite, SurfSolid, 0.6f);
        AddBox(XMFLOAT3(0, podY * 0.5f - 6.0f, -TableZ - 3.8f), XMFLOAT3(1.0f, podY, 0.4f), Gold, SurfSolid, 0.9f, 0.5f, false);
        for (int i = 0; i < 6; ++i)
        {
            float t0 = i / 6.0f, t1 = (i + 1) / 6.0f;
            auto boom = [&](float t) { return XMFLOAT3(0.0f, podY + 6.0f + std::sin(t * XM_PI) * 16.0f, -TableZ - 9.0f + (TableZ + 9.0f) * t); };
            XMFLOAT3 a = boom(t0), b = boom(t1);
            Piece p;
            p.pos = XMFLOAT3((a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f, (a.z + b.z) * 0.5f);
            float len = std::sqrt((b.y - a.y) * (b.y - a.y) + (b.z - a.z) * (b.z - a.z));
            p.scale = XMFLOAT3(7.0f, 5.0f, len + 1.0f);
            p.rot = XMFLOAT3(-std::atan2(b.y - a.y, b.z - a.z), 0, 0);
            p.color = Graphite; p.spec = 0.6f; p.shininess = 80.0f;
            AddProp(p);
        }
        AddBox(XMFLOAT3(0, podY, 0), XMFLOAT3(34.0f, 14.0f, 26.0f), Graphite, SurfSolid, 0.7f, 0.0f, false);
        AddBox(XMFLOAT3(0, podY + 7.2f, 0), XMFLOAT3(34.4f, 0.5f, 26.4f), Gold, SurfSolid, 0.9f, 0.3f, false);
        {
            Piece lens; lens.pos = XMFLOAT3(0, podY - 7.5f, 2.0f); lens.scale = XMFLOAT3(9.0f, 1.5f, 9.0f);
            lens.mesh = MeshKind::Cylinder; lens.color = XMFLOAT3(1.0f, 0.85f, 0.55f); lens.emissive = 6.0f; lens.surface = SurfEmissive; lens.castShadow = false;
            AddProp(lens);
            // Overhead camera under the pod's front edge, with its hood and an IR flood.
            Piece cam; cam.pos = XMFLOAT3(0, podY - 8.0f, 11.5f); cam.scale = XMFLOAT3(3.0f, 2.5f, 3.0f); cam.color = Graphite; cam.spec = 0.7f;
            AddProp(cam);
            Piece ir = cam; ir.pos.y -= 1.4f; ir.scale = XMFLOAT3(1.2f, 0.3f, 1.2f); ir.mesh = MeshKind::Cylinder;
            ir.color = XMFLOAT3(0.6f, 0.05f, 0.05f); ir.emissive = 2.0f; ir.surface = SurfEmissive; ir.castShadow = false;
            AddProp(ir);
            // The projector's beam: a faint volume of light over the whole field.
            Piece beam; beam.pos = XMFLOAT3(0, (podY - 8.0f) * 0.5f, 0); beam.scale = XMFLOAT3(FieldX * 2.3f, podY - 8.0f, FieldZ * 2.6f);
            beam.mesh = MeshKind::Cone; beam.color = XMFLOAT3(0.55f, 0.6f, 0.75f); beam.emissive = 0.06f; beam.surface = SurfVolume; beam.castShadow = false;
            AddProp(beam, true);
        }

        // Front camera on a low stub at the far edge, facing the player.
        AddBox(XMFLOAT3(0, 6.0f, -TableZ + 4.0f), XMFLOAT3(3.0f, 16.0f, 3.0f), Graphite, SurfSolid, 0.6f);
        AddBox(XMFLOAT3(0, 15.0f, -TableZ + 4.5f), XMFLOAT3(6.0f, 4.0f, 5.0f), Graphite, SurfSolid, 0.8f);
        {
            Piece lens; lens.pos = XMFLOAT3(0, 15.0f, -TableZ + 7.1f); lens.scale = XMFLOAT3(2.4f, 0.4f, 2.4f);
            lens.rot = XMFLOAT3(XM_PIDIV2, 0, 0); lens.mesh = MeshKind::Cylinder; lens.color = XMFLOAT3(0.6f, 0.04f, 0.04f);
            lens.emissive = 2.5f; lens.surface = SurfEmissive; lens.castShadow = false;
            AddProp(lens);
        }
        // Left and Right cameras on low posts at the table ends, just above hand height.
        for (int side = -1; side <= 1; side += 2)
        {
            float x = side * (TableX - 4.0f);
            AddBox(XMFLOAT3(x, 9.0f, 0), XMFLOAT3(3.0f, 22.0f, 3.0f), Graphite, SurfSolid, 0.6f);
            AddBox(XMFLOAT3(x - side * 0.5f, 21.0f, 0), XMFLOAT3(5.0f, 4.0f, 6.0f), Graphite, SurfSolid, 0.8f);
            Piece lens; lens.pos = XMFLOAT3(x - side * 3.1f, 21.0f, 0); lens.scale = XMFLOAT3(2.4f, 0.4f, 2.4f);
            lens.rot = XMFLOAT3(0, 0, XM_PIDIV2); lens.mesh = MeshKind::Cylinder; lens.color = XMFLOAT3(0.6f, 0.04f, 0.04f);
            lens.emissive = 2.5f; lens.surface = SurfEmissive; lens.castShadow = false;
            AddProp(lens);
            m_anchors.push_back({ XMFLOAT3(x - side * 1.0f, 24.0f, 0), 3 });
        }
        // Two glass tabs on a T-rail at the far edge, leaving the Front camera's view clear.
        AddBox(XMFLOAT3(0, 44.0f, -TableZ + 2.0f), XMFLOAT3(240.0f, 2.0f, 2.0f), Graphite, SurfSolid, 0.7f, 0.0f, false);
        for (int side = -1; side <= 1; side += 2)
        {
            AddBox(XMFLOAT3(side * 118.0f, 21.0f, -TableZ + 2.0f), XMFLOAT3(2.0f, 46.0f, 2.0f), Graphite, SurfSolid, 0.7f);
            Piece glass; glass.pos = XMFLOAT3(side * 62.0f, 23.0f, -TableZ + 2.0f); glass.scale = XMFLOAT3(88.0f, 38.0f, 0.5f);
            glass.color = XMFLOAT3(0.35f, 0.75f, 1.0f); glass.surface = SurfHologram; glass.alpha = 0.55f; glass.emissive = 0.05f; glass.castShadow = false;
            AddProp(glass, true);
            Piece frame; frame.pos = XMFLOAT3(side * 62.0f, 42.3f, -TableZ + 2.0f); frame.scale = XMFLOAT3(88.0f, 0.6f, 0.8f);
            frame.color = Gold; frame.spec = 0.9f; frame.emissive = 0.3f;
            AddProp(frame);
        }

        // Master key and the red stop on the near edge.
        AddCylinder(XMFLOAT3(118.0f, DeskY + 3.0f, 82.0f), 4.0f, 6.0f, Graphite, SurfSolid, 0.8f);
        AddBox(XMFLOAT3(118.0f, DeskY + 7.5f, 82.0f), XMFLOAT3(1.2f, 3.0f, 4.0f), Gold, SurfSolid, 0.9f, 0.4f, false);
        AddCylinder(XMFLOAT3(100.0f, DeskY + 1.5f, 82.0f), 5.0f, 3.0f, XMFLOAT3(0.9f, 0.8f, 0.1f), SurfSolid, 0.4f);
        {
            Piece dome; dome.pos = XMFLOAT3(100.0f, DeskY + 4.0f, 82.0f); dome.scale = XMFLOAT3(8.0f, 6.0f, 8.0f); dome.mesh = MeshKind::Sphere;
            dome.color = XMFLOAT3(0.85f, 0.05f, 0.04f); dome.spec = 0.9f; dome.shininess = 120.0f; dome.emissive = 0.25f;
            AddProp(dome);
        }

        // A pair of 3D glasses (graphite + gold) left on the near-left corner.
        {
            const XMFLOAT3 o(-110.0f, DeskY, 70.0f);
            const float yaw = 0.35f;
            auto at = [&](float lx, float ly, float lz)
            {
                float c = std::cos(yaw), s = std::sin(yaw);
                return XMFLOAT3(o.x + lx * c + lz * s, o.y + ly, o.z - lx * s + lz * c);
            };
            for (int side = -1; side <= 1; side += 2)
            {
                Piece lens; lens.pos = at(side * 4.2f, 2.6f, 0.0f); lens.scale = XMFLOAT3(7.0f, 4.6f, 0.8f); lens.rot = XMFLOAT3(0, yaw, 0);
                lens.color = XMFLOAT3(0.04f, 0.045f, 0.05f); lens.spec = 1.0f; lens.shininess = 160.0f;
                AddProp(lens);
                Piece temple; temple.pos = at(side * 8.1f, 3.6f, 7.0f); temple.scale = XMFLOAT3(0.7f, 1.0f, 14.0f); temple.rot = XMFLOAT3(0, yaw, 0);
                temple.color = Graphite; temple.spec = 0.8f; temple.shininess = 90.0f;
                AddProp(temple);
                Piece accent = temple; accent.pos = at(side * 8.5f, 3.6f, 7.0f); accent.scale = XMFLOAT3(0.1f, 0.25f, 13.0f); accent.color = Gold; accent.emissive = 0.4f;
                AddProp(accent);
            }
            Piece bridge; bridge.pos = at(0.0f, 4.4f, 0.0f); bridge.scale = XMFLOAT3(16.6f, 1.2f, 1.0f); bridge.rot = XMFLOAT3(0, yaw, 0);
            bridge.color = Graphite; bridge.spec = 0.8f; bridge.shininess = 90.0f;
            AddProp(bridge);
            for (int i = 0; i < 4; ++i)
            {
                Piece led; led.pos = at(-6.0f + i * 4.0f, 4.9f, -0.5f); led.scale = XMFLOAT3(0.5f, 0.5f, 0.3f); led.color = XMFLOAT3(0.7f, 0.1f, 0.1f);
                led.emissive = 1.5f; led.surface = SurfEmissive; led.castShadow = false;
                AddProp(led);
            }
            m_colliders.push_back({ o.x - 10.0f, o.x + 10.0f, o.z - 3.0f, o.z + 3.0f, DeskY, DeskY + 5.0f, false });
        }
    }

    void Game::BuildHarbour()
    {
        // Container terminal with four gantry cranes reaching over the water.
        const XMFLOAT3 crane(0.95f, 0.45f, 0.12f);
        const float cranes[4] = { -104.0f, -86.0f, -68.0f, -50.0f };
        for (float x : cranes)
        {
            for (int s = -1; s <= 1; s += 2)
            {
                AddBox(XMFLOAT3(x + s * 5.0f, 15.0f, -34.0f), XMFLOAT3(1.4f, 30.0f, 1.4f), crane, SurfSolid, 0.5f);
                AddBox(XMFLOAT3(x + s * 5.0f, 15.0f, -18.0f), XMFLOAT3(1.4f, 30.0f, 1.4f), crane, SurfSolid, 0.5f);
                AddBox(XMFLOAT3(x + s * 5.0f, 30.8f, -16.0f), XMFLOAT3(1.2f, 1.6f, 44.0f), crane, SurfSolid, 0.5f, 0.0f, false);
                // Diagonal braces.
                Piece brace; brace.pos = XMFLOAT3(x + s * 5.0f, 16.0f, -26.0f); brace.scale = XMFLOAT3(0.6f, 0.6f, 24.0f);
                brace.rot = XMFLOAT3(-std::atan2(26.0f, 16.0f) + XM_PIDIV2 * 0.0f, 0, 0); brace.color = crane;
                AddProp(brace);
            }
            AddBox(XMFLOAT3(x, 30.2f, -16.0f), XMFLOAT3(9.0f, 0.4f, 44.0f), XMFLOAT3(0.25f, 0.27f, 0.3f), SurfSolid, 0.4f);   // walkway deck
            AddBox(XMFLOAT3(x, 6.0f, -34.0f), XMFLOAT3(11.4f, 1.0f, 1.2f), crane, SurfSolid, 0.4f, 0.0f, false);
            AddBox(XMFLOAT3(x, 6.0f, -18.0f), XMFLOAT3(11.4f, 1.0f, 1.2f), crane, SurfSolid, 0.4f, 0.0f, false);
            AddBox(XMFLOAT3(x, 33.5f, -30.0f), XMFLOAT3(8.0f, 6.0f, 8.0f), XMFLOAT3(0.85f, 0.85f, 0.82f), SurfSolid, 0.4f);   // machinery house
            AddBox(XMFLOAT3(x, 31.0f, 6.5f), XMFLOAT3(4.0f, 2.0f, 1.0f), crane, SurfSolid, 0.4f, 0.0f, false);
            Piece warn; warn.pos = XMFLOAT3(x, 37.0f, -30.0f); warn.scale = XMFLOAT3(0.8f, 0.8f, 0.8f); warn.mesh = MeshKind::Sphere;
            warn.color = XMFLOAT3(1.0f, 0.15f, 0.1f); warn.emissive = 4.0f; warn.surface = SurfEmissive; warn.castShadow = false;
            AddProp(warn);
            m_anchors.push_back({ XMFLOAT3(x, 33.0f, 5.0f), 0 });
            m_anchors.push_back({ XMFLOAT3(x, 37.5f, -30.0f), 0 });
        }

        // Container stacks.
        const XMFLOAT3 boxColours[6] = { {0.65f,0.12f,0.1f}, {0.1f,0.3f,0.6f}, {0.15f,0.45f,0.25f}, {0.75f,0.55f,0.12f}, {0.45f,0.45f,0.48f}, {0.55f,0.2f,0.45f} };
        for (int i = 0; i < 26; ++i)
        {
            float x = -114.0f + (i % 13) * 6.4f;
            float z = (i < 13) ? -38.0f : -25.5f;
            if (std::fabs(x - -104.0f) < 3.0f || std::fabs(x - -86.0f) < 3.0f || std::fabs(x - -68.0f) < 3.0f || std::fabs(x - -50.0f) < 3.0f) continue;
            int stack = 1 + static_cast<int>(Rand() * 3.99f);
            for (int k = 0; k < stack; ++k)
                AddBox(XMFLOAT3(x, 1.3f + k * 2.6f, z), XMFLOAT3(6.0f, 2.6f, 2.4f), boxColours[static_cast<int>(Rand() * 5.99f)], SurfSolid, 0.35f);
        }

        // Ferry pier and the Star Ferry, green and white, its hull blistered where the strands touched.
        AddBox(XMFLOAT3(-30.0f, -0.3f, -16.5f), XMFLOAT3(12.0f, 0.6f, 7.0f), XMFLOAT3(0.3f, 0.28f, 0.26f), SurfSolid, 0.3f);
        const XMFLOAT3 f = m_ferryPos;
        AddBox(XMFLOAT3(f.x, f.y + 0.85f, f.z), XMFLOAT3(26.0f, 2.4f, 8.0f), XMFLOAT3(0.08f, 0.32f, 0.18f), SurfSolid, 0.5f);
        AddBox(XMFLOAT3(f.x, f.y + 3.35f, f.z), XMFLOAT3(22.0f, 2.6f, 7.0f), XMFLOAT3(0.92f, 0.92f, 0.88f), SurfSolid, 0.4f);
        AddBox(XMFLOAT3(f.x, f.y + 4.9f, f.z), XMFLOAT3(23.0f, 0.5f, 7.6f), XMFLOAT3(0.08f, 0.32f, 0.18f), SurfSolid, 0.5f);
        for (int i = 0; i < 9; ++i)
        {
            Piece w; w.pos = XMFLOAT3(f.x - 9.0f + i * 2.25f, f.y + 3.55f, f.z + 3.52f); w.scale = XMFLOAT3(1.4f, 1.1f, 0.05f);
            w.color = XMFLOAT3(1.0f, 0.85f, 0.55f); w.emissive = 1.6f; w.surface = SurfEmissive; w.castShadow = false;
            AddProp(w);
            w.pos.z = f.z - 3.52f;
            AddProp(w);
        }
        for (int i = 0; i < 7; ++i)
        {
            Piece b; b.pos = XMFLOAT3(f.x - 6.0f + i * 1.9f + Rand(-0.4f, 0.4f), f.y + 0.5f + Rand(0.0f, 1.0f), f.z - 4.05f);
            float r = Rand(0.4f, 0.9f);
            b.scale = XMFLOAT3(r, r, r * 0.5f); b.mesh = MeshKind::Sphere; b.color = XMFLOAT3(0.9f, 0.55f, 0.12f);
            b.surface = SurfVesh; b.alpha = 0.95f; b.castShadow = false;
            AddProp(b, true);
        }

        // Lantern FM antennas on a few Kowloon rooftops are placed with the towers (BuildCity).
    }

    void Game::BuildCentral()
    {
        // Central plaza: lighter paving, lamp posts, the Resonance Tower and its four pylons.
        Piece plaza; plaza.pos = XMFLOAT3(0, 0.03f, 44.0f); plaza.scale = XMFLOAT3(48.0f, 0.06f, 48.0f);
        plaza.color = XMFLOAT3(0.12f, 0.12f, 0.13f); plaza.spec = 0.6f; plaza.shininess = 60.0f;
        AddProp(plaza);
        for (int i = 0; i < 8; ++i)
        {
            float a = i * XM_2PI / 8.0f + 0.2f;
            XMFLOAT3 p(std::cos(a) * 22.0f, 0.0f, 44.0f + std::sin(a) * 22.0f);
            AddCylinder(XMFLOAT3(p.x, 4.0f, p.z), 0.18f, 8.0f, Steel, SurfSolid, 0.6f);
            Piece lamp; lamp.pos = XMFLOAT3(p.x, 8.2f, p.z); lamp.scale = XMFLOAT3(0.7f, 0.7f, 0.7f); lamp.mesh = MeshKind::Sphere;
            lamp.color = XMFLOAT3(1.0f, 0.8f, 0.5f); lamp.emissive = 5.0f; lamp.surface = SurfEmissive; lamp.castShadow = false;
            AddProp(lamp);
            m_anchors.push_back({ XMFLOAT3(p.x, 8.6f, p.z), 1 });
        }
        // Benches around the plaza.
        for (int i = 0; i < 6; ++i)
        {
            float a = i * XM_2PI / 6.0f;
            AddBox(XMFLOAT3(std::cos(a) * 17.0f, 0.45f, 44.0f + std::sin(a) * 17.0f), XMFLOAT3(3.0f, 0.9f, 1.0f), XMFLOAT3(0.3f, 0.22f, 0.15f), SurfSolid, 0.2f);
        }
        // The tower's shaft is living Vesh tissue (drawn with the actors); its base and rings are solid.
        AddCylinder(XMFLOAT3(0, 1.0f, 44.0f), 7.0f, 2.0f, XMFLOAT3(0.18f, 0.16f, 0.14f), SurfSolid, 0.5f);
        m_colliders.push_back({ -3.0f, 3.0f, 41.0f, 47.0f, 0.0f, 70.0f, false });
        for (int k = 1; k <= 4; ++k) m_anchors.push_back({ XMFLOAT3(0.0f, 12.0f * k + 4.0f, 44.0f + 4.5f), 1 });
    }

    void Game::BuildPeak()
    {
        // Victoria Peak: terraced slopes up to the launch spire's deck.
        const XMFLOAT3 c(95.0f, 0.0f, 50.0f);
        const XMFLOAT3 rock(0.13f, 0.15f, 0.12f);
        const float radii[4] = { 32.0f, 26.0f, 21.0f, 17.0f };
        const float tops[4] = { 8.0f, 16.0f, 24.0f, 31.0f };
        for (int i = 0; i < 4; ++i)
        {
            float bottom = i == 0 ? 0.0f : tops[i - 1];
            AddCylinder(XMFLOAT3(c.x, (bottom + tops[i]) * 0.5f, c.z), radii[i], tops[i] - bottom, i == 3 ? XMFLOAT3(0.2f, 0.2f, 0.22f) : rock, SurfSolid, 0.25f);
        }
        // Spire deck: steel grating ring with posts for the Shadowline.
        Piece deck; deck.pos = XMFLOAT3(c.x, 31.5f, c.z); deck.scale = XMFLOAT3(34.0f, 1.0f, 34.0f); deck.mesh = MeshKind::Cylinder;
        deck.color = XMFLOAT3(0.32f, 0.34f, 0.38f); deck.spec = 0.8f; deck.shininess = 70.0f;
        AddProp(deck);
        Piece rim = deck; rim.pos.y = 32.05f; rim.scale = XMFLOAT3(34.4f, 0.12f, 34.4f); rim.color = Gold; rim.emissive = 0.6f; rim.spec = 0.9f;
        AddProp(rim);
        for (int i = 0; i < 6; ++i)
        {
            float a = i * XM_2PI / 6.0f + 0.5f;
            XMFLOAT3 p(c.x + std::cos(a) * 15.0f, 32.0f, c.z + std::sin(a) * 15.0f);
            AddCylinder(XMFLOAT3(p.x, 36.0f, p.z), 0.35f, 8.0f, Steel, SurfSolid, 0.7f);
            Piece top; top.pos = XMFLOAT3(p.x, 40.2f, p.z); top.scale = XMFLOAT3(0.8f, 0.8f, 0.8f); top.mesh = MeshKind::Sphere;
            top.color = XMFLOAT3(0.3f, 0.9f, 1.0f); top.emissive = 3.0f; top.surface = SurfEmissive; top.castShadow = false;
            AddProp(top);
            m_anchors.push_back({ XMFLOAT3(p.x, 40.6f, p.z), 2 });
        }
        // The launch spire, wrapped in a living lattice of gold.
        AddCylinder(XMFLOAT3(c.x, 32.0f + 30.0f, c.z), 1.8f, 60.0f, XMFLOAT3(0.25f, 0.26f, 0.3f), SurfSolid, 0.8f);
        for (int i = 0; i < 14; ++i)
        {
            Piece ring; ring.pos = XMFLOAT3(c.x, 36.0f + i * 4.0f, c.z); float r = 2.6f + 0.6f * std::sin(i * 0.9f);
            ring.scale = XMFLOAT3(r * 2.0f, 0.3f, r * 2.0f); ring.mesh = MeshKind::Cylinder;
            ring.color = XMFLOAT3(1.0f, 0.7f, 0.2f); ring.emissive = 2.5f; ring.surface = SurfEmissive; ring.castShadow = false;
            AddProp(ring);
        }

        // Mei Ling's basement workshop in Kwun Tong: a hologram vignette with the specimen tank.
        const XMFLOAT3 t = m_tankPos;
        AddBox(XMFLOAT3(t.x, 0.06f, t.z), XMFLOAT3(24.0f, 0.12f, 18.0f), XMFLOAT3(0.1f, 0.1f, 0.11f), SurfSolid, 0.4f);
        AddBox(XMFLOAT3(t.x - 6.0f, 0.5f, t.z + 4.0f), XMFLOAT3(8.0f, 1.0f, 3.0f), XMFLOAT3(0.25f, 0.2f, 0.15f), SurfSolid, 0.3f);
        for (int i = 0; i < 3; ++i)
        {
            Piece mon; mon.pos = XMFLOAT3(t.x - 8.5f + i * 2.5f, 1.9f, t.z + 5.0f); mon.scale = XMFLOAT3(2.2f, 1.4f, 0.1f);
            mon.color = XMFLOAT3(0.3f, 0.8f, 1.0f); mon.emissive = 2.0f; mon.surface = SurfEmissive; mon.castShadow = false;
            AddProp(mon);
        }
        Piece tank; tank.pos = XMFLOAT3(t.x + 4.0f, 2.2f, t.z - 1.0f); tank.scale = XMFLOAT3(3.6f, 4.4f, 3.6f); tank.mesh = MeshKind::Cylinder;
        tank.color = XMFLOAT3(0.5f, 0.9f, 0.8f); tank.surface = SurfHologram; tank.alpha = 0.5f; tank.castShadow = false;
        AddProp(tank, true);
        Piece spec; spec.pos = XMFLOAT3(t.x + 4.0f, 2.2f, t.z - 1.0f); spec.scale = XMFLOAT3(1.6f, 1.2f, 1.4f); spec.mesh = MeshKind::Sphere;
        spec.color = XMFLOAT3(0.9f, 0.6f, 0.15f); spec.surface = SurfVesh; spec.alpha = 0.9f; spec.castShadow = false;
        AddProp(spec, true);
    }

    void Game::BuildCity()
    {
        // Dense towers on both shores. Taller on the Island waterfront (Central), lower in
        // Kowloon. Streets every fourth lot; plazas and the set-piece areas stay clear.
        const float pitch = 7.0f;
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

        int antennas = 0;
        for (int side = 0; side < 2; ++side)
        {
            float z0 = side == 0 ? -FieldZ + 4.0f : HarbourZ + 5.0f;
            float z1 = side == 0 ? -HarbourZ - 5.0f : FieldZ - 4.0f;
            int row = 0;
            for (float z = z0; z <= z1; z += pitch, ++row)
            {
                if (row % 4 == 3) continue;   // cross street
                int col = 0;
                for (float x = -FieldX + 4.0f; x <= FieldX - 4.0f; x += pitch, ++col)
                {
                    if (col % 5 == 4) continue;   // avenue
                    if (Reserved(x, z, 4.0f)) continue;
                    if (Rand() < 0.08f) continue;  // small gaps and courtyards
                    float waterDist = side == 0 ? (-HarbourZ - z) : (z - HarbourZ);
                    float h;
                    if (side == 0) h = 10.0f + Rand() * 26.0f + std::max(0.0f, 14.0f - waterDist * 0.3f);
                    else h = 18.0f + Rand() * 30.0f + std::max(0.0f, 70.0f - waterDist * 1.4f) * (0.5f + 0.5f * Rand());
                    if (Rand() < 0.06f) h *= 1.6f;
                    float w = pitch * Rand(0.62f, 0.86f);
                    float d = pitch * Rand(0.62f, 0.86f);
                    float seed = Rand() * 100.0f;
                    addTower(x + Rand(-0.4f, 0.4f), z + Rand(-0.4f, 0.4f), w, d, h, seed);
                    // Some towers get a slimmer crown on top.
                    if (h > 40.0f && Rand() < 0.35f)
                    {
                        TowerInstance crown = m_towers.back();
                        float ch = h * Rand(0.12f, 0.25f);
                        crown.row0.x *= 0.6f; crown.row2.z *= 0.6f;
                        crown.row1.y = ch; crown.row1.w = h + ch * 0.5f;
                        crown.color.w = seed + 13.0f;
                        m_towers.push_back(crown);
                    }
                    // Rooftop antennas: Lantern FM broadcasts from these. They also take the Shadowline.
                    bool nearSetPiece = (side == 0 && x > -125.0f && x < -20.0f) || (side == 1 && std::fabs(x) < 50.0f && z < 72.0f);
                    if (nearSetPiece && antennas < 40 && Rand() < 0.3f)
                    {
                        ++antennas;
                        Piece mast; mast.pos = XMFLOAT3(x, h + 3.0f, z); mast.scale = XMFLOAT3(0.25f, 6.0f, 0.25f); mast.mesh = MeshKind::Cylinder;
                        mast.color = Steel; mast.spec = 0.7f;
                        AddProp(mast);
                        Piece light; light.pos = XMFLOAT3(x, h + 6.2f, z); light.scale = XMFLOAT3(0.5f, 0.5f, 0.5f); light.mesh = MeshKind::Sphere;
                        light.color = XMFLOAT3(1.0f, 0.1f, 0.08f); light.emissive = 4.0f; light.surface = SurfEmissive; light.castShadow = false;
                        AddProp(light);
                        m_anchors.push_back({ XMFLOAT3(x, h + 6.5f, z), side == 0 ? 0 : 1 });
                    }
                }
            }
        }

        // Neon signs hanging over Kowloon streets.
        for (int i = 0; i < 40; ++i)
        {
            float x = Rand(-120.0f, 120.0f);
            float z = Rand(-70.0f, -22.0f);
            if (Reserved(x, z, 2.0f)) continue;
            Piece sign; sign.pos = XMFLOAT3(x, Rand(5.0f, 14.0f), z); sign.scale = XMFLOAT3(Rand(0.3f, 0.5f), Rand(2.5f, 5.0f), Rand(1.2f, 2.4f));
            const XMFLOAT3 neon[4] = { {1.0f,0.15f,0.6f}, {0.1f,0.9f,1.0f}, {1.0f,0.55f,0.1f}, {0.6f,1.0f,0.2f} };
            sign.color = neon[i % 4]; sign.emissive = 3.0f; sign.surface = SurfEmissive; sign.castShadow = false;
            AddProp(sign);
        }
    }

    // ---- collision

    float Game::SupportHeight(XMFLOAT3 p, float radius) const
    {
        float best = -1000.0f;
        if (std::fabs(p.x) <= TableX && std::fabs(p.z) <= TableZ) best = DeskY;
        for (auto const& c : m_colliders)
        {
            if (p.x + radius < c.x0 || p.x - radius > c.x1 || p.z + radius < c.z0 || p.z - radius > c.z1) continue;
            float reach = c.stepUp ? 2.3f : 0.6f;
            if (p.y >= c.top - reach && c.top > best) best = c.top;
        }
        // The spire deck is round.
        float dx = p.x - m_peakTop.x, dz = p.z - m_peakTop.z;
        if (dx * dx + dz * dz < 17.0f * 17.0f && p.y >= m_peakTop.y - 2.5f) best = std::max(best, m_peakTop.y);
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

    bool Game::InWater(XMFLOAT3 p) const
    {
        return std::fabs(p.x) <= FieldX && std::fabs(p.z) < HarbourZ && p.y < WaterY + 0.2f;
    }
}

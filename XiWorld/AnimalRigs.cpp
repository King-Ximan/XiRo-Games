// © 2026 King Ximan. All rights reserved.
// XiWorld 1.43 - drawing the four-legged rigs (Quadruped.h): the player's jaguar or XiRo Perro, and the deer,
// bear, lions and tigers on the range. The range animals keep their hologram look (the landing world doesn't
// change); only how they move is new: real bending legs, planted paws, walk, trot and gallop.
#include "pch.h"
#include "Renderer.h"

using namespace DirectX;

namespace
{
    constexpr float RigModeSolid = 0.0f;
    constexpr float RigModeHologram = 2.0f;

    XMFLOAT3 F3(XiWorld::Quad::V3 v) { return XMFLOAT3(v.x, v.y, v.z); }

    // A unit cylinder (radius 0.5, height 1 along Y) stretched from a to b with radius r.
    XMMATRIX LimbMatrix(XiWorld::Quad::V3 a, XiWorld::Quad::V3 b, float r)
    {
        using namespace XiWorld::Quad;
        V3 d = b - a;
        float len = std::max(1e-4f, Len(d));
        V3 y = d * (1.0f / len);
        V3 x = Norm(Cross(y, std::fabs(y.y) < 0.95f ? V3(0, 1, 0) : V3(1, 0, 0)));
        V3 z = Cross(x, y);
        V3 m = (a + b) * 0.5f;
        float w = 2.0f * r;
        return XMMATRIX(x.x * w, x.y * w, x.z * w, 0.0f,
                        y.x * len, y.y * len, y.z * len, 0.0f,
                        z.x * w, z.y * w, z.z * w, 0.0f,
                        m.x, m.y, m.z, 1.0f);
    }

    // A unit sphere or cube (half size 0.5) stretched along three half-size axes.
    XMMATRIX AxesMatrix(XiWorld::Quad::V3 c, XiWorld::Quad::V3 ax, XiWorld::Quad::V3 ay, XiWorld::Quad::V3 az)
    {
        return XMMATRIX(ax.x * 2.0f, ax.y * 2.0f, ax.z * 2.0f, 0.0f,
                        ay.x * 2.0f, ay.y * 2.0f, ay.z * 2.0f, 0.0f,
                        az.x * 2.0f, az.y * 2.0f, az.z * 2.0f, 0.0f,
                        c.x, c.y, c.z, 1.0f);
    }

    XMMATRIX FrameMatrix(XiWorld::Quad::Frame const& f)
    {
        return XMMATRIX(f.right.x, f.right.y, f.right.z, 0.0f,
                        f.up.x, f.up.y, f.up.z, 0.0f,
                        f.fwd.x, f.fwd.y, f.fwd.z, 0.0f,
                        f.pos.x, f.pos.y, f.pos.z, 1.0f);
    }
}

namespace XiWorld
{
    // tint: draw every part in shades of one colour (the range animals' hologram colour); null = the rig's own palette.
    void Renderer::DrawQuadShapes(Quad::Rig const& rig, float mode, float glow, XMFLOAT3 const* tint)
    {
        ID3D11ShaderResourceView* white = m_whiteTexture.get();
        auto const& pal = rig.P().palette;
        for (auto const& s : rig.Shapes())
        {
            XMFLOAT3 colour(pal[s.colour][0], pal[s.colour][1], pal[s.colour][2]);
            if (tint)
            {
                float shade = s.colour == Quad::Light ? 1.25f : s.colour == Quad::Dark ? 0.55f : 1.0f;
                colour = XMFLOAT3(std::min(1.0f, tint->x * shade), std::min(1.0f, tint->y * shade), std::min(1.0f, tint->z * shade));
            }
            float emissive = s.emissive + glow;
            // In a place: fur, painted armour, metal and glowing lights instead of the plain look.
            if (m_drawPlace != 0)
            {
                bool robot = rig.P().robot;
                switch (s.colour)
                {
                case Quad::Coat:   m_drawMat = robot ? 7.0f : 9.0f; break;
                case Quad::Light:  m_drawMat = robot ? 11.0f : 9.0f; break;
                case Quad::Dark:   m_drawMat = robot ? 11.0f : 9.0f; break;
                case Quad::Accent: m_drawMat = 10.0f; break;
                case Quad::Metal:  m_drawMat = 3.0f; break;
                default:           m_drawMat = 11.0f; break;
                }
            }
            if (s.kind == Quad::Shape::Limb)
                DrawMesh(m_cylVB.get(), m_cylIB.get(), DXGI_FORMAT_R16_UINT, 0, m_cylIndexCount, LimbMatrix(s.a, s.b, s.radius), colour, emissive, mode, white);
            else if (s.kind == Quad::Shape::Box)
                DrawMesh(m_cubeVB.get(), m_cubeIB.get(), DXGI_FORMAT_R16_UINT, 0, m_cubeIndexCount, AxesMatrix(s.centre, s.ax, s.ay, s.az), colour, emissive, mode, white);
            else
                DrawMesh(m_sphereVB.get(), m_sphereIB.get(), DXGI_FORMAT_R16_UINT, 0, m_sphereIndexCount, AxesMatrix(s.centre, s.ax, s.ay, s.az), colour, emissive, mode, white);
        }
        m_drawMat = 0.0f;
    }

    // The player's own four-legged body. The rig is moved once a frame (the shadow pass and both 3D eyes share it).
    void Renderer::DrawAnimalAvatar()
    {
        int species = static_cast<int>(JaguarBody() ? Quad::Species::Jaguar : Quad::Species::Perro);
        if (m_playerRigSpecies != species)
        {
            m_playerRig.Setup(static_cast<Quad::Species>(species));
            m_playerRigSpecies = species;
            m_playerRigTime = -1.0f;
        }
        if (m_playerRigTime != m_time)
        {
            float dt = m_playerRigTime < 0.0f ? 0.0f : m_time - m_playerRigTime;
            Quad::V3 root(m_playerPos.x, m_playerPos.y, m_playerPos.z);
            if (m_playerRigTime < 0.0f) m_playerRig.Reset(root, m_bodyYaw);
            else m_playerRig.Update(dt, root, m_bodyYaw, m_time);
            m_playerRigTime = m_time;
        }
        DrawQuadShapes(m_playerRig, RigModeSolid, 0.0f, nullptr);
        if (!JaguarBody()) return;

        // Destiny's jaguar: her face on the moving head, rosettes on the moving body.
        if (m_jaguarFace.empty()) m_jaguarFace = JaguarFacePieces();
        Quad::Params const& p = m_playerRig.P();
        if (m_jaguarSpots.empty())
            m_jaguarSpots = JaguarSpotPieces(XMFLOAT3(p.chestR * 0.93f, p.chestR * 0.96f, p.halfLength * 0.96f));
        ID3D11ShaderResourceView* white = m_whiteTexture.get();
        auto drawPieces = [&](std::vector<Piece> const& pieces, XMMATRIX base)
        {
            for (auto const& pc : pieces)
            {
                ID3D11Buffer* vb = m_sphereVB.get(); ID3D11Buffer* ib = m_sphereIB.get(); UINT count = m_sphereIndexCount;
                if (pc.mesh == MeshKind::Cube)     { vb = m_cubeVB.get(); ib = m_cubeIB.get(); count = m_cubeIndexCount; }
                if (pc.mesh == MeshKind::Cylinder) { vb = m_cylVB.get();  ib = m_cylIB.get();  count = m_cylIndexCount; }
                XMMATRIX local = XMMatrixScaling(pc.scale.x, pc.scale.y, pc.scale.z) *
                                 XMMatrixRotationRollPitchYaw(pc.localRot.x, pc.localRot.y, pc.localRot.z) *
                                 XMMatrixTranslation(pc.localPos.x, pc.localPos.y, pc.localPos.z);
                DrawMesh(vb, ib, DXGI_FORMAT_R16_UINT, 0, count, local * base, pc.color, pc.emissive, RigModeSolid, white);
            }
        };
        drawPieces(m_jaguarFace, FrameMatrix(m_playerRig.Head()));
        drawPieces(m_jaguarSpots, FrameMatrix(m_playerRig.Torso()));
    }

    // Range animals: their wander code moves them; the rig follows with real steps.
    void Renderer::UpdateAnimalRig(SceneObject& o, float dt)
    {
        if (o.rigSpecies < 0) return;
        if (o.rig < 0 || o.rig >= static_cast<int>(m_animalRigs.size()))
        {
            o.rig = static_cast<int>(m_animalRigs.size());
            m_animalRigs.emplace_back();
            m_animalRigs.back().Setup(static_cast<Quad::Species>(o.rigSpecies));
            o.bobAmount = 0.0f;
        }
        Quad::Rig& rig = m_animalRigs[static_cast<size_t>(o.rig)];
        // Range animals face along (sin yaw, cos yaw); the rig's forward for a yaw is (sin yaw, -cos yaw).
        float yaw = XM_PI - o.yaw;
        Quad::V3 root(o.position.x, 0.0f, o.position.z);
        float dx = o.position.x - m_eyePos.x, dz = o.position.z - m_eyePos.z;
        rig.isFar = dx * dx + dz * dz > 30.0f * 30.0f;
        if (!rig.Ready()) rig.Reset(root, yaw);
        else rig.Update(dt, root, yaw, m_time);
    }

    bool Renderer::DrawAnimalRig(SceneObject const& o, float mode, float glowBoost)
    {
        if (o.rigSpecies < 0 || o.rig < 0 || o.rig >= static_cast<int>(m_animalRigs.size())) return false;
        Quad::Rig const& rig = m_animalRigs[static_cast<size_t>(o.rig)];
        if (!rig.Ready()) return false;
        // Keep the hologram colour each animal had (the landing world's look doesn't change).
        XMFLOAT3 coat = o.pieces.empty() ? XMFLOAT3(0.1f, 0.9f, 1.0f) : o.pieces.front().color;
        float emissive = o.pieces.empty() ? 0.0f : o.pieces.front().emissive;
        // In a quest's place the animals look real: their own colours and fur.
        bool real = m_drawPlace != 0;
        DrawQuadShapes(rig, real ? RigModeSolid : mode, real ? glowBoost : emissive + glowBoost, (!real && (mode == RigModeHologram || o.hologram)) ? &coat : nullptr);
        return true;
    }
}

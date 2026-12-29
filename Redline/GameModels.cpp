// XiRo: Redline - the vehicles' built-in shapes, XiRo (from Xi's XiRo.glb, as in XiWorld and
// Lantern) riding or driving, and Tripo 3D models that replace the built-in shapes.
//
// Tripo models go in Assets\Models (built into the game) or, without a new build, in the game's
// LocalState\Models folder (Device Portal on the Xbox, %LOCALAPPDATA%\Packages\XiRo.Redline_...
// on a PC). File names: car.glb, bike.glb, hover.glb, rider.glb. Optional models.txt lines adjust
// them, for example:  car yaw=180 length=4.5 lift=0      bike rider=0      rider height=1.3
#include "pch.h"
#include "Game.h"
#include "GpuTypes.h"

#include <unordered_map>

using namespace DirectX;
using namespace winrt;

namespace
{
    struct RobotVertex
    {
        XMFLOAT3 position;
        XMFLOAT3 normal;
        XMFLOAT2 uv;
    };
    static_assert(sizeof(RobotVertex) == 32, "vertex layout must match the asset file");

    enum RobotPart { PartBody = 0, PartLeftArm, PartRightArm, PartLeftLeg, PartRightLeg };
    constexpr float KneeY = 0.46f, KneeBand = 0.05f;
    constexpr float ElbowY = 1.11f, ElbowBand = 0.05f;
    constexpr float WaistY = 1.02f, WaistBand = 0.07f;

    // From Lantern: patches of thigh that came out in the arm parts of XiRo.glb go back to the legs.
    void ReturnThighPatches(const RobotVertex* verts, uint32_t vertexCount, std::vector<uint32_t>& indices,
                            uint32_t (&start)[5], uint32_t (&count)[5])
    {
        constexpr int LeftArm = 1, LeftLeg = 3;
        for (int p = 0; p < 5; ++p)
            if (count[p] % 3 != 0 || static_cast<uint64_t>(start[p]) + count[p] > indices.size()) return;
        for (uint32_t i : indices)
            if (i >= vertexCount) return;
        std::vector<uint32_t> weld(vertexCount);
        std::unordered_map<uint64_t, uint32_t> byPosition;
        byPosition.reserve(vertexCount);
        for (uint32_t v = 0; v < vertexCount; ++v)
        {
            auto q = [](float f) { return static_cast<uint64_t>(std::lround(f * 10000.0f) + (1 << 20)) & 0x1FFFFF; };
            uint64_t key = (q(verts[v].position.x) << 42) | (q(verts[v].position.y) << 21) | q(verts[v].position.z);
            weld[v] = byPosition.emplace(key, static_cast<uint32_t>(byPosition.size())).first->second;
        }
        size_t weldCount = byPosition.size();
        std::vector<uint8_t> usedBy(weldCount, 0);
        for (int p = 0; p < 5; ++p)
            for (uint32_t k = start[p]; k < start[p] + count[p]; ++k) usedBy[weld[indices[k]]] |= static_cast<uint8_t>(1u << p);
        std::vector<std::vector<uint32_t>> tris(5);
        for (int p = 0; p < 5; ++p) tris[p].assign(indices.begin() + start[p], indices.begin() + start[p] + count[p]);
        std::vector<uint32_t> parent(weldCount);
        auto find = [&](uint32_t x)
        {
            while (parent[x] != x) { parent[x] = parent[parent[x]]; x = parent[x]; }
            return x;
        };
        bool changed = false;
        for (int side = 0; side < 2; ++side)
        {
            int arm = LeftArm + side, leg = LeftLeg + side;
            auto& armTris = tris[arm];
            for (uint32_t w = 0; w < weldCount; ++w) parent[w] = w;
            for (size_t k = 0; k < armTris.size(); k += 3)
            {
                uint32_t a = find(weld[armTris[k]]), b = find(weld[armTris[k + 1]]);
                parent[b] = a;
                parent[find(weld[armTris[k + 2]])] = find(a);
            }
            std::vector<uint32_t> pieceTris(weldCount, 0);
            std::vector<uint8_t> touchesLeg(weldCount, 0);
            for (size_t k = 0; k < armTris.size(); k += 3)
            {
                uint32_t root = find(weld[armTris[k]]);
                ++pieceTris[root];
                for (int j = 0; j < 3; ++j)
                    if (usedBy[weld[armTris[k + j]]] & (1u << leg)) touchesLeg[root] = 1;
            }
            size_t armTriCount = armTris.size() / 3;
            std::vector<uint32_t> keep, give;
            for (size_t k = 0; k < armTris.size(); k += 3)
            {
                uint32_t root = find(weld[armTris[k]]);
                bool patch = touchesLeg[root] && pieceTris[root] * 20 < armTriCount;
                auto& to = patch ? give : keep;
                to.insert(to.end(), armTris.begin() + k, armTris.begin() + k + 3);
            }
            if (give.empty()) continue;
            armTris = std::move(keep);
            tris[leg].insert(tris[leg].end(), give.begin(), give.end());
            changed = true;
        }
        if (!changed) return;
        indices.clear();
        for (int p = 0; p < 5; ++p)
        {
            start[p] = static_cast<uint32_t>(indices.size());
            count[p] = static_cast<uint32_t>(tris[p].size());
            indices.insert(indices.end(), tris[p].begin(), tris[p].end());
        }
    }

    struct ModelSettings
    {
        float yaw = 0.0f;
        bool yawSet = false;
        float length = 0.0f;
        float height = 0.0f;
        float lift = 0.0f;
        int rider = -1;
    };

    std::map<std::wstring, ModelSettings> ReadModelSettings(std::vector<uint8_t> const& data)
    {
        std::map<std::wstring, ModelSettings> out;
        std::string text(data.begin(), data.end());
        size_t pos = 0;
        while (pos < text.size())
        {
            size_t end = text.find('\n', pos);
            if (end == std::string::npos) end = text.size();
            std::string line = text.substr(pos, end - pos);
            pos = end + 1;
            if (line.empty() || line[0] == '#') continue;
            char name[32] = {};
            if (sscanf_s(line.c_str(), "%31s", name, static_cast<unsigned>(sizeof(name))) != 1) continue;
            ModelSettings& s = out[winrt::to_hstring(name).c_str()];
            auto value = [&](const char* key, float& v)
            {
                size_t k = line.find(key);
                if (k == std::string::npos) return false;
                v = static_cast<float>(atof(line.c_str() + k + strlen(key)));
                return true;
            };
            float r = 0.0f;
            if (value("yaw=", s.yaw)) s.yawSet = true;
            value("length=", s.length);
            value("height=", s.height);
            value("lift=", s.lift);
            if (value("rider=", r)) s.rider = r > 0.5f ? 1 : 0;
        }
        return out;
    }
}

namespace Redline
{
    XMFLOAT4 Game::PaintColor(int paint) const
    {
        static const XMFLOAT4 colours[8] = {
            { 0.82f, 0.86f, 0.92f, 1 },   // XiRo pearl white
            { 0.62f, 0.03f, 0.02f, 1 },   // redline red
            { 0.85f, 0.55f, 0.02f, 1 },   // yellow
            { 0.02f, 0.022f, 0.028f, 1 }, // black
            { 0.02f, 0.18f, 0.62f, 1 },   // blue
            { 0.85f, 0.22f, 0.02f, 1 },   // orange
            { 0.05f, 0.34f, 0.12f, 1 },   // green
            { 0.30f, 0.05f, 0.42f, 1 },   // purple
        };
        return colours[((paint % 8) + 8) % 8];
    }

    void Game::BuildVehicleShapes()
    {
        const XMFLOAT4 white(1, 1, 1, 1);
        auto tyreProfile = [](float r, float w)
        {
            std::vector<XMFLOAT2> p;
            float hw = w * 0.5f;
            p.push_back({ r * 0.66f, -hw });
            p.push_back({ r * 0.88f, -hw * 1.02f });
            p.push_back({ r * 0.97f, -hw * 0.85f });
            p.push_back({ r, -hw * 0.4f });
            p.push_back({ r, hw * 0.4f });
            p.push_back({ r * 0.97f, hw * 0.85f });
            p.push_back({ r * 0.88f, hw * 1.02f });
            p.push_back({ r * 0.66f, hw });
            return p;
        };
        auto wheelMeshes = [&](VehicleShape& s, float r, float w, int spokes)
        {
            MeshBuilder tyre, rim;
            // Built around Y, then turned so the axle is X.
            XMMATRIX axle = XMMatrixRotationZ(XM_PIDIV2);
            tyre.Lathe(axle, tyreProfile(r, w), white, 28);
            rim.Cylinder(XMMatrixScaling(r * 1.32f, w * 0.82f, r * 1.32f) * axle, white, 20, true);
            for (int i = 0; i < spokes; ++i)
            {
                float a = XM_2PI * i / spokes;
                rim.Box(XMMatrixScaling(w * 0.86f, r * 1.2f, r * 0.16f) * XMMatrixTranslation(0, r * 0.3f, 0) * XMMatrixRotationX(a), white);
            }
            s.tyre = MakeMesh(tyre);
            s.rim = MakeMesh(rim);
            s.wheelRadius = r;
            s.wheelWidth = w;
        };

        // ---- Redline GT
        {
            VehicleShape& s = m_shapes[static_cast<int>(VehicleType::Car)];
            MeshBuilder paint, trim, chrome, glass, glow, lf, lr, cockpit, steering;
            std::vector<LoftSection> body = {
                { -2.25f, 0.54f, 0.78f, 0.24f, 3.0f, 0 }, { -2.10f, 0.54f, 0.86f, 0.36f, 4.0f, 0 }, { -1.70f, 0.54f, 0.90f, 0.41f, 4.5f, 0 },
                { -1.00f, 0.535f, 0.90f, 0.405f, 4.5f, 0 }, { -0.20f, 0.515f, 0.88f, 0.385f, 4.5f, 0 }, { 0.60f, 0.495f, 0.87f, 0.365f, 4.5f, 0 },
                { 1.30f, 0.465f, 0.88f, 0.335f, 4.0f, 0 }, { 1.90f, 0.425f, 0.84f, 0.275f, 3.5f, 0 }, { 2.20f, 0.38f, 0.74f, 0.20f, 3.0f, 0 },
                { 2.28f, 0.34f, 0.58f, 0.12f, 2.5f, 0 } };
            paint.Loft(XMMatrixIdentity(), body, white, 32, true);
            std::vector<LoftSection> cabin = {
                { -1.45f, 0.92f, 0.62f, 0.03f, 3.0f, 0 }, { -1.10f, 1.02f, 0.70f, 0.14f, 3.0f, 0 }, { -0.40f, 1.10f, 0.72f, 0.20f, 3.0f, 0 },
                { 0.20f, 1.07f, 0.73f, 0.18f, 3.0f, 0 }, { 0.75f, 0.93f, 0.76f, 0.06f, 3.0f, 0 }, { 0.95f, 0.86f, 0.78f, 0.02f, 3.0f, 0 } };
            glass.Loft(XMMatrixIdentity(), cabin, white, 28, true);
            std::vector<LoftSection> roof = {
                { -1.05f, 1.20f, 0.54f, 0.02f, 4.0f, 0 }, { -0.40f, 1.29f, 0.60f, 0.03f, 4.0f, 0 }, { 0.15f, 1.265f, 0.60f, 0.03f, 4.0f, 0 },
                { 0.45f, 1.20f, 0.56f, 0.02f, 4.0f, 0 } };
            paint.Loft(XMMatrixIdentity(), roof, white, 24, true);
            XMFLOAT4 dark(0.03f, 0.03f, 0.035f, 1), carbon(0.06f, 0.06f, 0.07f, 1);
            trim.Box(XMMatrixScaling(1.72f, 0.05f, 0.45f) * XMMatrixTranslation(0, 0.12f, 2.05f), carbon);      // splitter
            trim.Box(XMMatrixScaling(1.5f, 0.18f, 0.35f) * XMMatrixTranslation(0, 0.22f, -2.12f), carbon);      // diffuser
            trim.Box(XMMatrixScaling(1.1f, 0.14f, 0.06f) * XMMatrixTranslation(0, 0.42f, 2.25f), dark);         // grille
            for (int side = -1; side <= 1; side += 2)
            {
                trim.Box(XMMatrixScaling(0.06f, 0.1f, 2.3f) * XMMatrixTranslation(side * 0.9f, 0.17f, -0.05f), carbon);   // skirts
                trim.Box(XMMatrixScaling(0.12f, 0.09f, 0.16f) * XMMatrixTranslation(side * 0.83f, 0.98f, 0.72f), dark);   // mirrors
                trim.Box(XMMatrixScaling(0.05f, 0.24f, 0.36f) * XMMatrixTranslation(side * 0.89f, 0.5f, -0.55f), dark);   // side intakes
                trim.Box(XMMatrixScaling(0.05f, 0.35f, 0.25f) * XMMatrixTranslation(side * 0.55f, 0.98f, -1.98f), carbon); // wing posts
                // Dark wheel arches around each wheel.
                for (float z : { 1.25f, -1.40f })
                    trim.Cylinder(XMMatrixScaling(0.82f, 0.08f, 0.82f) * XMMatrixRotationZ(XM_PIDIV2) * XMMatrixTranslation(side * 0.86f, 0.36f, z), dark, 20, true);
                glow.Box(XMMatrixScaling(0.02f, 0.03f, 2.0f) * XMMatrixTranslation(side * 0.915f, 0.3f, -0.05f), white);   // accent strips
                lf.Box(XMMatrixScaling(0.38f, 0.06f, 0.08f) * XMMatrixRotationY(side * 0.25f) * XMMatrixTranslation(side * 0.58f, 0.52f, 2.12f), white);
                lr.Box(XMMatrixScaling(0.34f, 0.07f, 0.05f) * XMMatrixTranslation(side * 0.55f, 0.8f, -2.2f), white);
            }
            trim.Box(XMMatrixScaling(1.8f, 0.035f, 0.34f) * XMMatrixRotationX(-0.08f) * XMMatrixTranslation(0, 1.17f, -2.02f), carbon);   // wing
            lr.Box(XMMatrixScaling(1.3f, 0.025f, 0.04f) * XMMatrixTranslation(0, 0.82f, -2.22f), white);
            glow.Box(XMMatrixScaling(1.2f, 0.02f, 0.04f) * XMMatrixTranslation(0, 0.58f, 2.18f), white);
            chrome.Cylinder(XMMatrixScaling(0.1f, 0.1f, 0.1f) * XMMatrixRotationX(XM_PIDIV2) * XMMatrixTranslation(0.35f, 0.24f, -2.27f), white, 12, true);
            chrome.Cylinder(XMMatrixScaling(0.1f, 0.1f, 0.1f) * XMMatrixRotationX(XM_PIDIV2) * XMMatrixTranslation(-0.35f, 0.24f, -2.27f), white, 12, true);
            // Cockpit: dash, gauges, seats; the steering wheel turns with your wheel.
            cockpit.Box(XMMatrixScaling(1.45f, 0.14f, 0.4f) * XMMatrixTranslation(0, 0.88f, 0.5f), carbon);
            cockpit.Box(XMMatrixScaling(0.3f, 0.4f, 0.9f) * XMMatrixTranslation(0, 0.5f, 0.05f), carbon);
            for (int side = -1; side <= 1; side += 2)
            {
                cockpit.Box(XMMatrixScaling(0.46f, 0.1f, 0.5f) * XMMatrixTranslation(side * 0.37f, 0.32f, -0.35f), dark);
                cockpit.Box(XMMatrixScaling(0.46f, 0.7f, 0.1f) * XMMatrixRotationX(-0.2f) * XMMatrixTranslation(side * 0.37f, 0.65f, -0.65f), dark);
            }
            std::vector<XMFLOAT2> ring;
            for (int i = 0; i <= 12; ++i)
            {
                float a = XM_2PI * i / 12.0f;
                ring.push_back({ 0.17f + 0.022f * std::cos(a), 0.022f * std::sin(a) });
            }
            steering.Lathe(XMMatrixRotationX(XM_PIDIV2), ring, dark, 24);
            for (int i = 0; i < 3; ++i)
                steering.Box(XMMatrixScaling(0.025f, 0.16f, 0.02f) * XMMatrixTranslation(0, -0.08f, 0) * XMMatrixRotationZ(XM_PI + (i - 1) * 2.2f), dark);
            steering.Box(XMMatrixScaling(0.07f, 0.05f, 0.04f), XMFLOAT4(0.9f, 0.1f, 0.05f, 1));   // centre mark
            s.paint = MakeMesh(paint); s.trim = MakeMesh(trim); s.chrome = MakeMesh(chrome); s.glass = MakeMesh(glass);
            s.glow = MakeMesh(glow); s.lightFront = MakeMesh(lf); s.lightRear = MakeMesh(lr); s.cockpit = MakeMesh(cockpit); s.steering = MakeMesh(steering);
            wheelMeshes(s, 0.335f, 0.3f, 5);
            s.wheelCount = 4;
            s.wheels[0] = { 0.87f, 0.335f, 1.25f }; s.wheels[1] = { -0.87f, 0.335f, 1.25f };
            s.wheels[2] = { 0.87f, 0.335f, -1.40f }; s.wheels[3] = { -0.87f, 0.335f, -1.40f };
            s.steerPos = { 0.37f, 0.93f, 0.28f };
            s.steerTilt = 0.35f;
            s.seat = { 0.37f, 0.36f, -0.32f };
            s.eye = { 0.37f, 1.06f, -0.3f };
            s.chase = { 0.0f, 2.0f, 6.2f };
        }

        // ---- XiRo Dirt Bike
        {
            VehicleShape& s = m_shapes[static_cast<int>(VehicleType::Bike)];
            MeshBuilder paint, trim, chrome, glow, lf, lr, steering;
            XMFLOAT4 dark(0.04f, 0.04f, 0.045f, 1);
            auto tube = [&](MeshBuilder& m, XMFLOAT3 a, XMFLOAT3 b, float width, XMFLOAT4 col)
            {
                XMVECTOR va = XMLoadFloat3(&a), vb = XMLoadFloat3(&b);
                XMVECTOR d = vb - va;
                float len = XMVectorGetX(XMVector3Length(d));
                XMVECTOR y = XMVector3Normalize(d);
                XMVECTOR helper = std::fabs(XMVectorGetY(y)) > 0.9f ? XMVectorSet(1, 0, 0, 0) : XMVectorSet(0, 1, 0, 0);
                XMVECTOR x = XMVector3Normalize(XMVector3Cross(helper, y));
                XMVECTOR z = XMVector3Cross(x, y);
                XMMATRIX basis(x, y, z, XMVectorSetW((va + vb) * 0.5f, 1.0f));
                m.Cylinder(XMMatrixScaling(width, len, width) * basis, col, 10, true);
            };
            // Frame, swingarm, engine.
            tube(trim, { 0, 1.0f, 0.5f }, { 0, 0.5f, -0.05f }, 0.07f, dark);
            tube(trim, { 0, 1.0f, 0.5f }, { 0, 0.95f, -0.2f }, 0.06f, dark);
            tube(trim, { 0, 0.95f, -0.2f }, { 0, 0.5f, -0.05f }, 0.06f, dark);
            tube(trim, { 0.08f, 0.45f, -0.05f }, { 0.08f, 0.31f, -0.70f }, 0.05f, dark);
            tube(trim, { -0.08f, 0.45f, -0.05f }, { -0.08f, 0.31f, -0.70f }, 0.05f, dark);
            trim.Box(XMMatrixScaling(0.28f, 0.32f, 0.38f) * XMMatrixTranslation(0, 0.52f, 0.12f), dark);
            chrome.Box(XMMatrixScaling(0.2f, 0.26f, 0.3f) * XMMatrixTranslation(0, 0.5f, 0.14f), XMFLOAT4(0.5f, 0.5f, 0.52f, 1));
            tube(chrome, { -0.12f, 0.55f, 0.25f }, { -0.16f, 0.72f, -0.55f }, 0.07f, XMFLOAT4(0.7f, 0.7f, 0.72f, 1));
            // Tank, side panels, seat, fenders.
            std::vector<LoftSection> tank = { { -0.12f, 0.92f, 0.12f, 0.06f, 2.5f, 0 }, { 0.05f, 0.98f, 0.17f, 0.12f, 3.0f, 0 },
                                              { 0.32f, 1.0f, 0.16f, 0.12f, 3.0f, 0 }, { 0.48f, 0.98f, 0.11f, 0.08f, 2.5f, 0 } };
            paint.Loft(XMMatrixIdentity(), tank, XMFLOAT4(1, 1, 1, 1), 20, true);
            std::vector<LoftSection> tail = { { -0.85f, 0.95f, 0.05f, 0.02f, 3.0f, 0 }, { -0.55f, 0.9f, 0.14f, 0.07f, 3.0f, 0 }, { -0.2f, 0.86f, 0.16f, 0.1f, 3.0f, 0 } };
            paint.Loft(XMMatrixIdentity(), tail, XMFLOAT4(1, 1, 1, 1), 18, true);
            trim.Box(XMMatrixScaling(0.22f, 0.07f, 0.72f) * XMMatrixTranslation(0, 0.96f, -0.33f), XMFLOAT4(0.05f, 0.05f, 0.05f, 1));   // seat
            paint.Box(XMMatrixScaling(0.16f, 0.025f, 0.5f) * XMMatrixRotationX(0.25f) * XMMatrixTranslation(0, 0.72f, -0.82f), XMFLOAT4(1, 1, 1, 1));
            glow.Box(XMMatrixScaling(0.02f, 0.05f, 0.34f) * XMMatrixTranslation(0.175f, 0.97f, 0.2f), XMFLOAT4(1, 1, 1, 1));
            glow.Box(XMMatrixScaling(0.02f, 0.05f, 0.34f) * XMMatrixTranslation(-0.175f, 0.97f, 0.2f), XMFLOAT4(1, 1, 1, 1));
            lr.Box(XMMatrixScaling(0.1f, 0.04f, 0.03f) * XMMatrixTranslation(0, 0.92f, -0.86f), XMFLOAT4(1, 1, 1, 1));
            // Steering: forks, front fender, number plate, light and bars (turn together).
            tube(steering, { 0.09f, 0.0f, 0.0f }, { 0.09f, -0.72f, 0.2f }, 0.05f, XMFLOAT4(0.75f, 0.75f, 0.78f, 1));
            tube(steering, { -0.09f, 0.0f, 0.0f }, { -0.09f, -0.72f, 0.2f }, 0.05f, XMFLOAT4(0.75f, 0.75f, 0.78f, 1));
            steering.Box(XMMatrixScaling(0.15f, 0.025f, 0.5f) * XMMatrixRotationX(-0.15f) * XMMatrixTranslation(0, -0.33f, 0.18f), XMFLOAT4(1, 1, 1, 1));
            steering.Box(XMMatrixScaling(0.26f, 0.22f, 0.03f) * XMMatrixRotationX(-0.3f) * XMMatrixTranslation(0, 0.02f, 0.1f), XMFLOAT4(0.95f, 0.95f, 0.95f, 1));
            tube(steering, { 0.39f, 0.12f, -0.06f }, { -0.39f, 0.12f, -0.06f }, 0.028f, XMFLOAT4(0.15f, 0.15f, 0.16f, 1));
            tube(steering, { 0, 0.0f, 0.0f }, { 0, 0.12f, -0.06f }, 0.04f, XMFLOAT4(0.15f, 0.15f, 0.16f, 1));
            lf.Box(XMMatrixScaling(0.12f, 0.06f, 0.04f) * XMMatrixRotationX(-0.3f) * XMMatrixTranslation(0, -0.05f, 0.13f), XMFLOAT4(1, 1, 1, 1));
            s.paint = MakeMesh(paint); s.trim = MakeMesh(trim); s.chrome = MakeMesh(chrome); s.glow = MakeMesh(glow);
            s.lightFront = MakeMesh(lf); s.lightRear = MakeMesh(lr); s.steering = MakeMesh(steering);
            wheelMeshes(s, 0.31f, 0.11f, 0);
            s.wheelCount = 2;
            s.wheels[0] = { 0, 0.31f, 0.72f };
            s.wheels[1] = { 0, 0.31f, -0.70f };
            s.steerPos = { 0, 1.03f, 0.52f };     // the top of the forks
            s.steerTilt = 0.42f;
            s.seat = { 0, 0.98f, -0.25f };
            s.eye = { 0, 1.62f, 0.02f };
            s.chase = { 0.0f, 1.7f, 4.6f };
        }

        // ---- XiRo Hover Racer
        {
            VehicleShape& s = m_shapes[static_cast<int>(VehicleType::Hover)];
            MeshBuilder paint, trim, glass, glow, lf, lr, thruster, cockpit;
            XMFLOAT4 white(1, 1, 1, 1), dark(0.04f, 0.045f, 0.05f, 1);
            std::vector<LoftSection> body = {
                { -2.5f, 0.55f, 0.95f, 0.2f, 3.0f, 0 }, { -1.8f, 0.60f, 1.15f, 0.3f, 3.5f, 0 }, { -0.5f, 0.62f, 1.2f, 0.32f, 3.5f, 0 },
                { 0.8f, 0.55f, 1.0f, 0.26f, 3.0f, 0 }, { 1.8f, 0.45f, 0.7f, 0.17f, 2.5f, 0 }, { 2.5f, 0.38f, 0.35f, 0.08f, 2.2f, 0 } };
            paint.Loft(XMMatrixIdentity(), body, white, 32, true);
            std::vector<LoftSection> canopy = { { -0.7f, 0.85f, 0.38f, 0.05f, 2.5f, 0 }, { -0.2f, 1.05f, 0.5f, 0.24f, 2.5f, 0 },
                                                { 0.5f, 1.0f, 0.48f, 0.2f, 2.5f, 0 }, { 1.1f, 0.85f, 0.36f, 0.05f, 2.5f, 0 } };
            glass.Loft(XMMatrixIdentity(), canopy, white, 24, true);
            for (int side = -1; side <= 1; side += 2)
            {
                paint.Box(XMMatrixScaling(0.06f, 0.7f, 0.9f) * XMMatrixRotationX(-0.35f) * XMMatrixTranslation(side * 1.05f, 1.0f, -2.05f), white);
                trim.Box(XMMatrixScaling(0.5f, 0.12f, 2.2f) * XMMatrixTranslation(side * 0.95f, 0.32f, -0.3f), dark);
                trim.Cylinder(XMMatrixScaling(0.42f, 0.5f, 0.42f) * XMMatrixRotationX(XM_PIDIV2) * XMMatrixTranslation(side * 0.5f, 0.6f, -2.55f), dark, 16, true);
                thruster.Cylinder(XMMatrixScaling(0.32f, 0.05f, 0.32f) * XMMatrixRotationX(XM_PIDIV2) * XMMatrixTranslation(side * 0.5f, 0.6f, -2.81f), white, 16, true);
                for (float z : { 1.4f, -1.5f })
                    glow.Cylinder(XMMatrixScaling(0.8f, 0.06f, 0.8f) * XMMatrixTranslation(side * 0.8f, 0.24f, z), white, 18, true);
                glow.Box(XMMatrixScaling(0.02f, 0.04f, 3.0f) * XMMatrixTranslation(side * 1.2f, 0.62f, -0.4f), white);
                lf.Box(XMMatrixScaling(0.3f, 0.04f, 0.05f) * XMMatrixRotationY(side * 0.5f) * XMMatrixTranslation(side * 0.42f, 0.44f, 2.0f), white);
                lr.Box(XMMatrixScaling(0.6f, 0.05f, 0.04f) * XMMatrixTranslation(side * 0.55f, 0.78f, -2.5f), white);
            }
            cockpit.Box(XMMatrixScaling(0.9f, 0.1f, 0.3f) * XMMatrixTranslation(0, 0.86f, 0.75f), dark);
            s.paint = MakeMesh(paint); s.trim = MakeMesh(trim); s.glass = MakeMesh(glass); s.glow = MakeMesh(glow);
            s.lightFront = MakeMesh(lf); s.lightRear = MakeMesh(lr); s.thruster = MakeMesh(thruster); s.cockpit = MakeMesh(cockpit);
            s.wheelCount = 0;
            s.seat = { 0, 0.58f, -0.15f };
            s.eye = { 0, 1.2f, 0.1f };
            s.steerPos = { 0, 0.9f, 0.5f };
            s.chase = { 0.0f, 2.1f, 6.8f };
        }
    }

    void Game::LoadRobot()
    {
        m_robotLoaded = false;
        std::vector<uint8_t> file;
        if (!ReadPackageFile(L"Assets\\xiro.bin", file)) { XiCrash::Event("XiRo model missing (Assets\\xiro.bin)."); return; }
        size_t pos = 0;
        auto get = [&](void* dst, size_t n) { if (pos + n > file.size()) return false; memcpy(dst, file.data() + pos, n); pos += n; return true; };
        char magic[4];
        uint32_t version = 0, vertexCount = 0, indexCount = 0;
        if (!get(magic, 4) || memcmp(magic, "XIRO", 4) != 0) return;
        if (!get(&version, 4) || !get(&vertexCount, 4) || !get(&indexCount, 4) || version != 2) return;
        uint32_t start[5], count[5];
        for (int p = 0; p < 5; ++p) { get(&start[p], 4); get(&count[p], 4); }
        for (int p = 0; p < 5; ++p) get(&m_pivots[p], sizeof(XMFLOAT3));
        XMFLOAT3 hands[2];
        get(hands, sizeof(hands));
        uint32_t texW = 0, texH = 0;
        get(&texW, 4);
        get(&texH, 4);
        if (pos + static_cast<size_t>(vertexCount) * sizeof(RobotVertex) + static_cast<size_t>(indexCount) * 4 + static_cast<size_t>(texW) * texH * 4 > file.size()) return;
        const RobotVertex* rv = reinterpret_cast<const RobotVertex*>(file.data() + pos);
        pos += static_cast<size_t>(vertexCount) * sizeof(RobotVertex);
        std::vector<uint32_t> indices(indexCount);
        memcpy(indices.data(), file.data() + pos, static_cast<size_t>(indexCount) * 4);
        pos += static_cast<size_t>(indexCount) * 4;
        const uint8_t* pixels = file.data() + pos;
        ReturnThighPatches(rv, vertexCount, indices, start, count);

        MeshBuilder m;
        m.verts.resize(vertexCount);
        for (uint32_t i = 0; i < vertexCount; ++i)
            m.verts[i] = { rv[i].position, rv[i].normal, rv[i].uv, XMFLOAT4(1, 1, 1, 1) };
        m.indices = std::move(indices);
        m_robotMesh = MakeMesh(m);
        for (int p = 0; p < 5; ++p) { m_robotParts[p].start = start[p]; m_robotParts[p].count = count[p]; }
        if (texW && texH) m_robotTex = MakeTexture(pixels, texW, texH);
        m_robotLoaded = m_robotMesh.Ok();
    }

    void Game::LoadTripoModels()
    {
        std::wstring local = LocalFolder() + L"\\Models\\";
        std::vector<uint8_t> cfgData;
        std::map<std::wstring, ModelSettings> cfg;
        if (ReadPackageFile(L"Assets\\Models\\models.txt", cfgData)) cfg = ReadModelSettings(cfgData);
        if (ReadAnyFile(local + L"models.txt", cfgData))
            for (auto const& kv : ReadModelSettings(cfgData)) cfg[kv.first] = kv.second;

        struct Slot { const wchar_t* name; ModelGpu* target; float length, height; int rider; };
        Slot slots[] = {
            { L"car", &m_tripo[static_cast<int>(VehicleType::Car)], 4.5f, 0.0f, 0 },
            { L"bike", &m_tripo[static_cast<int>(VehicleType::Bike)], 2.15f, 0.0f, 1 },
            { L"hover", &m_tripo[static_cast<int>(VehicleType::Hover)], 5.0f, 0.0f, 0 },
            { L"rider", &m_tripoRider, 0.0f, 1.3f, 0 },
        };
        for (Slot const& slot : slots)
        {
            ModelGpu& gpu = *slot.target;
            gpu = ModelGpu{};
            std::wstring file = std::wstring(slot.name) + L".glb";
            std::vector<uint8_t> data;
            std::wstring where;
            if (ReadAnyFile(local + file, data)) where = L"LocalState\\Models";
            else if (ReadPackageFile((L"Assets\\Models\\" + file).c_str(), data)) where = L"the game";
            else { gpu.status = file + L": not added yet"; continue; }
            GlbModel model;
            if (!LoadGlb(data, model))
            {
                gpu.status = file + L": " + model.error;
                XiCrash::EventW(L"Tripo model %s not loaded: %s", file.c_str(), model.error.c_str());
                continue;
            }
            ModelSettings s;
            auto it = cfg.find(slot.name);
            if (it != cfg.end()) s = it->second;
            float yaw = s.yaw;
            // A model lying along X is turned so its length runs along Z (front assumed at +X).
            if (!s.yawSet && slot.length > 0.0f && (model.bmax.x - model.bmin.x) > 1.2f * (model.bmax.z - model.bmin.z)) yaw = -90.0f;
            FitGlb(model, yaw, s.length > 0.0f ? s.length : (s.height > 0.0f ? 0.0f : slot.length), s.height > 0.0f ? s.height : slot.height, s.lift);
            for (auto const& t : model.textures) gpu.textures.push_back(MakeTexture(t.rgba.data(), t.width, t.height));
            for (auto const& p : model.prims)
            {
                ModelGpu::Part part;
                part.mesh = MakeMesh(p.mesh);
                if (!part.mesh.Ok()) continue;
                part.texture = p.texture;
                part.baseColor = p.baseColor;
                part.metallic = p.metallic;
                part.roughness = p.roughness;
                part.emissive = p.emissive;
                part.blend = p.blend;
                gpu.parts.push_back(std::move(part));
            }
            gpu.loaded = !gpu.parts.empty();
            gpu.rider = s.rider >= 0 ? s.rider == 1 : slot.rider == 1;
            gpu.bmin = model.bmin;
            gpu.bmax = model.bmax;
            wchar_t buf[200];
            swprintf_s(buf, L"%s: loaded from %s, %zu triangles, %zu textures", file.c_str(), where.c_str(), model.triangles, model.textures.size());
            gpu.status = buf;
            XiCrash::EventW(L"Tripo model %s", buf);
        }
    }

    void Game::DrawBent(int part, FXMMATRIX upper, CXMMATRIX lower, float jointY, float band, bool bendAbove)
    {
        BendConstants b{};
        XMStoreFloat4x4(&b.bendWorld, XMMatrixTranspose(lower));
        b.bend = XMFLOAT4(jointY, band, bendAbove ? -1.0f : 1.0f, 0.0f);
        m_context->UpdateSubresource(m_bendCB.get(), 0, nullptr, &b, 0, 0);
        ID3D11Buffer* cb = m_bendCB.get();
        m_context->VSSetConstantBuffers(3, 1, &cb);
        m_context->VSSetShader(m_bendVS.get(), nullptr, 0);
        ObjectConstants oc{};
        XMStoreFloat4x4(&oc.world, XMMatrixTranspose(upper));
        oc.tint = XMFLOAT4(1, 1, 1, 1);
        oc.material = XMFLOAT4(static_cast<float>(MatTextured), 0.35f, 0.5f, 0.0f);
        m_context->UpdateSubresource(m_objectCB.get(), 0, nullptr, &oc, 0, 0);
        ID3D11ShaderResourceView* tex = m_robotTex ? m_robotTex.get() : m_whiteTex.get();
        m_context->PSSetShaderResources(0, 1, &tex);
        UINT stride = sizeof(Vertex), offset = 0;
        ID3D11Buffer* vb = m_robotMesh.vb.get();
        m_context->IASetVertexBuffers(0, 1, &vb, &stride, &offset);
        m_context->IASetIndexBuffer(m_robotMesh.ib.get(), DXGI_FORMAT_R32_UINT, 0);
        m_context->DrawIndexed(m_robotParts[part].count, m_robotParts[part].start, 0);
        m_context->VSSetShader(m_sceneVS.get(), nullptr, 0);
    }

    void Game::DrawRider(FXMMATRIX seat, VehicleType type, bool shadowPass, bool armsOnly, float steer)
    {
        (void)shadowPass;
        if (m_tripoRider.loaded && type != VehicleType::Bike)
        {
            if (!armsOnly) DrawModel(m_tripoRider, XMMatrixTranslation(0, -0.3f, 0) * seat, false, XMFLOAT4(0, 0, 0, 0));
            return;
        }
        if (!m_robotLoaded) return;
        bool bike = type == VehicleType::Bike;
        float scale = bike ? 1.0f : 0.9f;
        // XiRo's hips (the waist joint, model height WaistY) sit on the seat.
        XMMATRIX base = XMMatrixTranslation(0, -WaistY, 0) * XMMatrixScaling(scale, scale, scale) * seat;
        float lean = bike ? 0.42f : -0.28f;
        float twist = 0.0f, sway = bike ? 0.0f : 0.0f;
        XMMATRIX torso = XMMatrixTranslation(0.0f, -WaistY, 0.0f) * XMMatrixRotationRollPitchYaw(lean, twist, sway) * XMMatrixTranslation(0.0f, WaistY, 0.0f) * base;
        float hip = bike ? -1.35f : -1.45f, knee = bike ? 1.75f : 0.45f;
        float shoulder = bike ? -1.0f : -0.95f, elbow = bike ? -0.55f : -0.55f;
        // Hands follow the bars or the wheel a little.
        float lShoulder = shoulder + steer * 0.18f, rShoulder = shoulder - steer * 0.18f;
        auto limb = [&](int part, XMMATRIX parent, float swing, float sweep)
        {
            XMFLOAT3 const& p = m_pivots[part];
            return XMMatrixTranslation(-p.x, -p.y, -p.z) * XMMatrixRotationX(swing) * XMMatrixRotationZ(sweep) * XMMatrixTranslation(p.x, p.y, p.z) * parent;
        };
        auto joint = [&](XMMATRIX upper, float jointY, float angle)
        {
            return XMMatrixTranslation(0.0f, -jointY, 0.0f) * XMMatrixRotationX(angle) * XMMatrixTranslation(0.0f, jointY, 0.0f) * upper;
        };
        XMMATRIX lLegUp = limb(PartLeftLeg, base, hip, 0.06f), rLegUp = limb(PartRightLeg, base, hip, -0.06f);
        XMMATRIX lArmUp = limb(PartLeftArm, torso, lShoulder, 0.1f), rArmUp = limb(PartRightArm, torso, rShoulder, -0.1f);
        XMMATRIX lLegLow = joint(lLegUp, KneeY, knee), rLegLow = joint(rLegUp, KneeY, knee);
        XMMATRIX lArmLow = joint(lArmUp, ElbowY, elbow), rArmLow = joint(rArmUp, ElbowY, elbow);
        if (!armsOnly) DrawBent(PartBody, base, torso, WaistY, WaistBand, true);
        DrawBent(PartLeftArm, lArmUp, lArmLow, ElbowY, ElbowBand, false);
        DrawBent(PartRightArm, rArmUp, rArmLow, ElbowY, ElbowBand, false);
        if (!armsOnly || bike)
        {
            DrawBent(PartLeftLeg, lLegUp, lLegLow, KneeY, KneeBand, false);
            DrawBent(PartRightLeg, rLegUp, rLegLow, KneeY, KneeBand, false);
        }
    }

    void Game::DrawModel(ModelGpu const& model, FXMMATRIX world, bool ghost, XMFLOAT4 ghostColor)
    {
        for (auto const& p : model.parts)
        {
            if (ghost)
            {
                DeferredDraw d;
                d.mesh = &p.mesh;
                XMStoreFloat4x4(&d.world, world);
                d.material = MatGhost;
                d.tint = ghostColor;
                m_deferred.push_back(d);
                continue;
            }
            ID3D11ShaderResourceView* tex = (p.texture >= 0 && p.texture < static_cast<int>(model.textures.size()) && model.textures[static_cast<size_t>(p.texture)])
                ? model.textures[static_cast<size_t>(p.texture)].get() : nullptr;
            float emissive = std::max(p.emissive.x, std::max(p.emissive.y, p.emissive.z));
            DrawMesh(p.mesh, world, MatTextured, p.baseColor, p.roughness, p.metallic, emissive * 2.0f, XMFLOAT4(0, 0, 0, 0), tex);
        }
    }

    void Game::DrawVehicle(Vehicle const& v, bool shadowPass, bool hideDriver, bool ghost, XMFLOAT4 ghostColor)
    {
        int ti = static_cast<int>(v.type);
        VehicleShape const& s = m_shapes[ti];
        ModelGpu const& tripo = m_tripo[ti];
        XMMATRIX w = v.World();
        XMFLOAT4 paint = PaintColor(v.paint);
        float night = m_track.env.night;
        auto deferred = [&](GpuMesh const& m, XMMATRIX world, int mat, XMFLOAT4 tint, float rough)
        {
            if (!m.Ok() || shadowPass) return;
            DeferredDraw d;
            d.mesh = &m;
            XMStoreFloat4x4(&d.world, world);
            d.material = mat;
            d.tint = tint;
            d.roughness = rough;
            m_deferred.push_back(d);
        };
        auto part = [&](GpuMesh const& m, XMMATRIX world, int mat, XMFLOAT4 tint, float rough, float metal, float emissive = 0.0f, XMFLOAT4 extra = XMFLOAT4(0, 0, 0, 0))
        {
            if (!m.Ok()) return;
            if (ghost) { deferred(m, world, MatGhost, ghostColor, 0.2f); return; }
            if (shadowPass && mat == MatEmissive) return;
            DrawMesh(m, world, mat, tint, rough, metal, emissive, extra);
        };

        if (tripo.loaded)
        {
            DrawModel(tripo, w, ghost, ghostColor);
            if (tripo.rider && !ghost && v.type != VehicleType::Car)
            {
                // Seat height from the model's size: about 45% of its height.
                XMFLOAT3 seat = s.seat;
                seat.y = std::max(0.4f, tripo.bmax.y * 0.62f);
                DrawRider(XMMatrixTranslation(seat.x, seat.y, seat.z) * w, v.type, shadowPass, hideDriver, v.steerInput);
            }
            return;
        }

        bool braking = v.brake > 0.2f;
        part(s.paint, w, MatPaint, paint, 0.3f, 0.0f, 0.0f, XMFLOAT4(0.55f, 0, 0, 0));
        part(s.trim, w, MatLit, XMFLOAT4(1, 1, 1, 1), 0.55f, 0.1f);
        part(s.chrome, w, MatLit, XMFLOAT4(0.9f, 0.9f, 0.92f, 1), 0.18f, 1.0f);
        part(s.cockpit, w, MatLit, XMFLOAT4(1, 1, 1, 1), 0.6f, 0.0f);
        part(s.glow, w, MatEmissive, XMFLOAT4(0.15f, 1.6f, 2.6f, 1), 1.0f, 0.0f, 1.0f);
        part(s.lightFront, w, MatEmissive, XMFLOAT4(2.5f + 3.0f * night, 2.4f + 3.0f * night, 2.2f + 2.6f * night, 1), 1.0f, 0.0f, 1.0f);
        part(s.lightRear, w, MatEmissive, braking ? XMFLOAT4(6.0f, 0.2f, 0.1f, 1) : XMFLOAT4(1.6f + 1.2f * night, 0.06f, 0.04f, 1), 1.0f, 0.0f, 1.0f);
        if (s.thruster.Ok())
        {
            float t = 0.6f + 5.0f * v.throttle;
            part(s.thruster, w, MatEmissive, XMFLOAT4(t * 1.0f, t * 0.45f, t * 0.12f, 1), 1.0f, 0.0f, 1.0f);
            // Hover pads glow, and the thrusters stream light at full power.
        }
        // Wheels: rolling, the front ones steered.
        for (int i = 0; i < s.wheelCount; ++i)
        {
            XMFLOAT3 p = s.wheels[i];
            bool front = p.z > 0.0f;
            XMMATRIX wm = XMMatrixRotationX(v.wheelSpin) * (front && v.type == VehicleType::Car ? XMMatrixRotationY(-v.steerAngle) : XMMatrixIdentity()) *
                          XMMatrixTranslation(p.x, p.y, p.z);
            if (v.type == VehicleType::Bike && front)
                wm = XMMatrixRotationX(v.wheelSpin) * XMMatrixRotationY(-v.steerAngle * 0.8f) * XMMatrixTranslation(p.x, p.y, p.z);
            part(s.tyre, wm * w, MatLit, XMFLOAT4(0.035f, 0.035f, 0.038f, 1), 0.85f, 0.0f);
            part(s.rim, wm * w, MatLit, v.type == VehicleType::Bike ? XMFLOAT4(0.6f, 0.6f, 0.62f, 1) : XMFLOAT4(0.12f, 0.12f, 0.13f, 1), 0.25f, 1.0f);
        }
        // Steering wheel or handlebars.
        if (s.steering.Ok())
        {
            XMMATRIX sm;
            if (v.type == VehicleType::Bike)
                sm = XMMatrixRotationY(-v.steerAngle * 0.8f) * XMMatrixRotationX(s.steerTilt) * XMMatrixTranslation(s.steerPos.x, s.steerPos.y, s.steerPos.z);
            else
            {
                float turn = v.steerInput * XMConvertToRadians(static_cast<float>(m_wheelRotation) * 0.5f);
                sm = XMMatrixRotationZ(turn) * XMMatrixRotationX(s.steerTilt) * XMMatrixTranslation(s.steerPos.x, s.steerPos.y, s.steerPos.z);
            }
            part(s.steering, sm * w, MatLit, XMFLOAT4(1, 1, 1, 1), 0.5f, 0.1f);
        }
        if (!ghost)
            DrawRider(XMMatrixTranslation(s.seat.x, s.seat.y, s.seat.z) * w, v.type, shadowPass, hideDriver, v.steerInput);
        // Glass last, see-through.
        if (s.glass.Ok())
        {
            if (ghost) deferred(s.glass, w, MatGhost, ghostColor, 0.1f);
            else if (!hideDriver) deferred(s.glass, w, MatGlass, XMFLOAT4(1, 1, 1, 0.38f), 0.05f);
            else deferred(s.glass, w, MatGlass, XMFLOAT4(1, 1, 1, 0.12f), 0.05f);
        }
    }
}

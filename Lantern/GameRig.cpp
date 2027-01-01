// XiRo: Lantern Over Victoria - 1.9: the Guardian of Light XiRo, with hands, fingers and feet that bend.
//
// Assets\xiro.bin (packaged from Assets\xiro-guardian.bin) carries a SKIN chunk after the texture, made from
// the rigged Shared\Models\XiRo.glb by tools\glb_to_xiro_bin.py --skin: elbows, knees, wrists, a thumb and
// four fingers on each hand, ankles and toes, and two bones and a weight for every arm and leg vertex. XiRo is drawn with one skinned shader:
// his right hand closes on the tanto, the left opens to fire the Shadowline or scan, both grip the bike's
// bars, the hands lie flat in flight, and his feet stay flat and roll from heel to toe as he runs.
// Without the chunk he is drawn as before (parts bending at the knees, elbows and waist).
#include "pch.h"
#include "Game.h"
#include "SceneSkinVS.h"
#include <unordered_map>

using namespace DirectX;
using namespace winrt;

namespace
{
    using namespace Lantern;
    constexpr float WaistY = 1.02f, WaistBand = 0.07f;   // as in GameRender.cpp
    constexpr float KneeY = 0.46f, ElbowY = 1.11f, LimbBand = 0.05f;

    struct SkinVertex
    {
        uint8_t bone[4];
        float weight;
    };
    static_assert(sizeof(SkinVertex) == 8, "matches the skinned input layout");

    float Smooth(float a, float b, float x)
    {
        float t = std::clamp((x - a) / (b - a), 0.0f, 1.0f);
        return t * t * (3.0f - 2.0f * t);
    }

    XMMATRIX About(XMFLOAT3 p, FXMMATRIX rotation)
    {
        return XMMatrixTranslation(-p.x, -p.y, -p.z) * rotation * XMMatrixTranslation(p.x, p.y, p.z);
    }

    int PartOfBone(int b)
    {
        switch (b)
        {
        case BoneUpperArmL: case BoneForearmL: case BoneHandL: return PartLeftArm;
        case BoneUpperArmR: case BoneForearmR: case BoneHandR: return PartRightArm;
        case BoneThighL: case BoneShinL: case BoneFootL: case BoneToesL: return PartLeftLeg;
        case BoneThighR: case BoneShinR: case BoneFootR: case BoneToesR: return PartRightLeg;
        default:
            if (b >= BoneFingers && b < RigBoneCount) return (b - BoneFingers) < 15 ? PartLeftArm : PartRightArm;
            return PartBody;
        }
    }

    // A little more curl toward the little finger, so a hand closes in a natural cascade.
    constexpr float FingerCascade[5] = { 0.0f, 0.0f, 0.04f, 0.08f, 0.12f };
}

namespace Lantern
{
    // The SKIN chunk: each bone's joint, bend axis and finger angles, the grip points, and per-vertex weights.
    const uint8_t* Game::ReadRig(const uint8_t* at, const uint8_t* end, uint32_t vertexCount)
    {
        m_rigLoaded = false;
        auto left = [&]() { return static_cast<size_t>(end - at); };
        if (left() < 16 || memcmp(at, "SKIN", 4) != 0) { XiCrash::Event("XiRo: no hand and foot joints in the model file."); return nullptr; }
        uint32_t head[3];
        memcpy(head, at + 4, sizeof(head));
        if (head[0] != 1 || head[1] != static_cast<uint32_t>(RigBoneCount) || head[2] != vertexCount)
        {
            XiCrash::Event("XiRo: the model's joints don't match this version (v%u, %u bones, %u vertices).", head[0], head[1], head[2]);
            return nullptr;
        }
        at += 16;
        constexpr size_t BoneBytes = 4 + 12 + 12 + 4 + 4;
        if (left() < RigBoneCount * BoneBytes + 24 + static_cast<size_t>(vertexCount) * 8) { XiCrash::Event("XiRo: the model's joints are cut short."); return nullptr; }
        for (int b = 0; b < RigBoneCount; ++b)
        {
            const uint8_t* q = at + b * BoneBytes + 4;
            memcpy(&m_rigPivot[b], q, 12);
            memcpy(&m_rigAxis[b], q + 12, 12);
            memcpy(&m_rigFist[b], q + 24, 4);
            memcpy(&m_rigOpen[b], q + 28, 4);
            XMVECTOR a = XMLoadFloat3(&m_rigAxis[b]);
            if (XMVectorGetX(XMVector3Length(a)) < 0.5f) a = XMVectorSet(1.0f, 0.0f, 0.0f, 0.0f);
            XMStoreFloat3(&m_rigAxis[b], XMVector3Normalize(a));
            m_rigFist[b] = std::clamp(m_rigFist[b], 0.0f, 2.5f);
            m_rigOpen[b] = std::clamp(m_rigOpen[b], 0.0f, 1.5f);
        }
        at += RigBoneCount * BoneBytes;
        memcpy(m_rigGrip, at, 24);
        at += 24;
        m_rigLoaded = true;
        XiCrash::Event("XiRo: %d joints loaded (hands, fingers, feet).", static_cast<int>(RigBoneCount));
        return at;
    }

    // Each part gets its own copy of the vertices it uses (shared seam vertices would otherwise stretch one
    // part's triangles across the body), skinned for that part: the hips and chest blended at the waist, the
    // arms and legs from the rig.
    void Game::BuildRobotSkin(const uint8_t* vertices, uint32_t vertexCount, std::vector<uint32_t> const& indices, const uint8_t* rig)
    {
        m_skinVB = nullptr; m_skinPosVB = nullptr; m_skinIB = nullptr;
        if (!rig || !m_rigLoaded) return;
        auto yOf = [&](uint32_t v) { float f; memcpy(&f, vertices + static_cast<size_t>(v) * 32 + 4, 4); return f; };
        std::unordered_map<uint64_t, uint32_t> copies;
        copies.reserve(static_cast<size_t>(vertexCount) + 4096);
        std::vector<uint8_t> verts;
        verts.reserve(static_cast<size_t>(vertexCount) * 32 + 65536);
        std::vector<SkinVertex> skin;
        std::vector<uint32_t> skinIndices;
        skinIndices.reserve(indices.size());
        for (int p = 0; p < PartCount; ++p)
        {
            m_skinRange[p].start = static_cast<UINT>(skinIndices.size());
            for (UINT k = m_robotParts[p].start; k < m_robotParts[p].start + m_robotParts[p].count && k < indices.size(); ++k)
            {
                uint32_t v = indices[k];
                if (v >= vertexCount) v = 0;
                uint64_t key = (static_cast<uint64_t>(v) << 3) | static_cast<uint64_t>(p);
                auto found = copies.find(key);
                if (found == copies.end())
                {
                    float vy = yOf(v);
                    SkinVertex sv{};
                    if (p == PartBody)
                    {
                        sv.bone[0] = BonePelvis; sv.bone[1] = BoneTorso;
                        sv.weight = Smooth(WaistY - WaistBand, WaistY + WaistBand, vy);
                    }
                    else
                    {
                        memcpy(&sv, rig + static_cast<size_t>(v) * 8, 8);
                        bool ok = sv.bone[0] < RigBoneCount && sv.bone[1] < RigBoneCount && PartOfBone(sv.bone[0]) == p &&
                                  PartOfBone(sv.bone[1]) == p && sv.weight >= 0.0f && sv.weight <= 1.0f;
                        if (!ok)
                        {
                            bool arm = p == PartLeftArm || p == PartRightArm;
                            int side = (p == PartLeftArm || p == PartLeftLeg) ? 0 : 1;
                            uint8_t upper = static_cast<uint8_t>(arm ? (side ? BoneUpperArmR : BoneUpperArmL) : (side ? BoneThighR : BoneThighL));
                            float j = arm ? m_rigPivot[side ? BoneForearmR : BoneForearmL].y : m_rigPivot[side ? BoneShinR : BoneShinL].y;
                            sv.bone[0] = upper; sv.bone[1] = static_cast<uint8_t>(upper + 1);
                            sv.weight = 1.0f - Smooth(j - LimbBand, j + LimbBand, vy);
                        }
                    }
                    sv.bone[2] = sv.bone[3] = 0;
                    uint32_t n = static_cast<uint32_t>(skin.size());
                    verts.insert(verts.end(), vertices + static_cast<size_t>(v) * 32, vertices + static_cast<size_t>(v) * 32 + 32);
                    skin.push_back(sv);
                    found = copies.emplace(key, n).first;
                }
                skinIndices.push_back(found->second);
            }
            m_skinRange[p].count = static_cast<UINT>(skinIndices.size()) - m_skinRange[p].start;
        }
        if (skin.empty()) return;

        D3D11_BUFFER_DESC vd{};
        vd.ByteWidth = static_cast<UINT>(verts.size());
        vd.Usage = D3D11_USAGE_IMMUTABLE;
        vd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
        D3D11_SUBRESOURCE_DATA vi{ verts.data(), 0, 0 };
        if (FAILED(m_device->CreateBuffer(&vd, &vi, m_skinPosVB.put()))) { m_skinPosVB = nullptr; return; }
        D3D11_BUFFER_DESC sd{};
        sd.ByteWidth = static_cast<UINT>(skin.size() * sizeof(SkinVertex));
        sd.Usage = D3D11_USAGE_IMMUTABLE;
        sd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
        D3D11_SUBRESOURCE_DATA si{ skin.data(), 0, 0 };
        if (FAILED(m_device->CreateBuffer(&sd, &si, m_skinVB.put()))) { m_skinVB = nullptr; m_skinPosVB = nullptr; return; }
        D3D11_BUFFER_DESC id{};
        id.ByteWidth = static_cast<UINT>(skinIndices.size() * sizeof(uint32_t));
        id.Usage = D3D11_USAGE_IMMUTABLE;
        id.BindFlags = D3D11_BIND_INDEX_BUFFER;
        D3D11_SUBRESOURCE_DATA ii{ skinIndices.data(), 0, 0 };
        if (FAILED(m_device->CreateBuffer(&id, &ii, m_skinIB.put()))) { m_skinVB = nullptr; m_skinPosVB = nullptr; m_skinIB = nullptr; return; }

        m_sceneSkinVS = nullptr; m_skinLayout = nullptr; m_boneCB = nullptr;
        check_hresult(m_device->CreateVertexShader(g_SceneSkinVS, sizeof(g_SceneSkinVS), nullptr, m_sceneSkinVS.put()));
        D3D11_INPUT_ELEMENT_DESC layout[] =
        {
            { "POSITION",     0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0,  D3D11_INPUT_PER_VERTEX_DATA, 0 },
            { "NORMAL",       0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0 },
            { "TEXCOORD",     0, DXGI_FORMAT_R32G32_FLOAT,    0, 24, D3D11_INPUT_PER_VERTEX_DATA, 0 },
            { "BLENDINDICES", 0, DXGI_FORMAT_R8G8B8A8_UINT,   1, 0,  D3D11_INPUT_PER_VERTEX_DATA, 0 },
            { "BLENDWEIGHT",  0, DXGI_FORMAT_R32_FLOAT,       1, 4,  D3D11_INPUT_PER_VERTEX_DATA, 0 },
        };
        check_hresult(m_device->CreateInputLayout(layout, ARRAYSIZE(layout), g_SceneSkinVS, sizeof(g_SceneSkinVS), m_skinLayout.put()));
        D3D11_BUFFER_DESC cb{};
        cb.ByteWidth = sizeof(XMFLOAT4X4) * RigBoneCount;
        cb.Usage = D3D11_USAGE_DEFAULT;
        cb.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        check_hresult(m_device->CreateBuffer(&cb, nullptr, m_boneCB.put()));
        XiCrash::Event("XiRo: skinned with %u vertices.", static_cast<unsigned>(skin.size()));
    }

    // The elbow and knee measured on the model (before 1.9 they were fixed heights on the centre line).
    XMMATRIX Game::RigLower(int bone, FXMMATRIX upper, float angle, float fallbackY) const
    {
        if (m_rigLoaded) return About(m_rigPivot[bone], XMMatrixRotationX(angle)) * upper;
        return XMMatrixTranslation(0.0f, -fallbackY, 0.0f) * XMMatrixRotationX(angle) * XMMatrixTranslation(0.0f, fallbackY, 0.0f) * upper;
    }

    // Wrists, fingers, ankles and toes from the forearms and shins already in 'bones'.
    void Game::RigHandsFeet(HandFootPose const& p, XMMATRIX* bones) const
    {
        for (int i = 0; i < 2; ++i)
        {
            int hb = i == 0 ? BoneHandL : BoneHandR, fb = i == 0 ? BoneFootL : BoneFootR, tb = i == 0 ? BoneToesL : BoneToesR;
            XMMATRIX fore = bones[i == 0 ? BoneForearmL : BoneForearmR], shin = bones[i == 0 ? BoneShinL : BoneShinR];
            if (!m_rigLoaded)
            {
                bones[hb] = fore; bones[fb] = shin; bones[tb] = shin;
                for (int k = 0; k < 15; ++k) bones[BoneFingers + i * 15 + k] = fore;
                continue;
            }
            auto turn = [&](int b, float angle) { return About(m_rigPivot[b], XMMatrixRotationAxis(XMLoadFloat3(&m_rigAxis[b]), angle)); };
            XMMATRIX hand = turn(hb, std::clamp(p.wrist[i], -0.9f, 0.9f)) * fore;
            bones[hb] = hand;
            for (int f = 0; f < 5; ++f)
            {
                float c = f == 0 ? p.thumb[i] : p.curl[i] + FingerCascade[f] * std::max(0.0f, p.curl[i]);
                c = std::clamp(c, -1.0f, 1.0f);
                XMMATRIX parent = hand;
                for (int k = 0; k < 3; ++k)
                {
                    int b = BoneFingers + i * 15 + f * 3 + k;
                    parent = turn(b, c >= 0.0f ? c * m_rigFist[b] : c * m_rigOpen[b]) * parent;
                    bones[b] = parent;
                }
            }
            XMMATRIX foot = About(m_rigPivot[fb], XMMatrixRotationX(std::clamp(p.ankle[i], -0.8f, 0.9f))) * shin;
            bones[fb] = foot;
            bones[tb] = About(m_rigPivot[tb], XMMatrixRotationX(std::clamp(p.toe[i], -0.9f, 0.3f))) * foot;
        }
    }

    // The sword's grip in XiRo's right fist (world), blade forward and tipped down.
    XMMATRIX Game::RigGripRight(XMMATRIX const* bones) const
    {
        XMFLOAT3 g = m_rigGrip[1];
        return XMMatrixTranslation(g.x, g.y, g.z) * bones[BoneHandR];
    }

    void Game::DrawSkinned(XMMATRIX const* bones, unsigned partMask, float veil, float clipAboveY)
    {
        XMFLOAT4X4 data[RigBoneCount];
        for (int i = 0; i < RigBoneCount; ++i) XMStoreFloat4x4(&data[i], XMMatrixTranspose(bones[i]));
        m_context->UpdateSubresource(m_boneCB.get(), 0, nullptr, data, 0, 0);
        ID3D11Buffer* cb = m_boneCB.get();
        ID3D11Buffer* skin = m_skinVB.get();
        UINT stride = sizeof(SkinVertex), offset = 0;
        m_context->VSSetConstantBuffers(4, 1, &cb);
        m_context->VSSetShader(m_sceneSkinVS.get(), nullptr, 0);
        m_context->IASetInputLayout(m_skinLayout.get());
        m_context->IASetVertexBuffers(1, 1, &skin, &stride, &offset);
        for (int p = 0; p < PartCount; ++p)
        {
            if (!(partMask & (1u << p))) continue;
            DrawRaw(m_skinPosVB.get(), m_skinIB.get(), DXGI_FORMAT_R32_UINT, m_skinRange[p].start, m_skinRange[p].count, XMMatrixIdentity(),
                    XMFLOAT3(1, 1, 1), 0.0f, SurfRobot, 0.9f, 70.0f, 1.0f, XMFLOAT4(0, veil, p == PartBody ? clipAboveY : 0.0f, 0), m_robotTex.get());
        }
        ID3D11Buffer* none = nullptr;
        UINT zero = 0;
        m_context->IASetVertexBuffers(1, 1, &none, &zero, &zero);
        m_context->IASetInputLayout(m_sceneLayout.get());
        m_context->VSSetShader(m_sceneVS.get(), nullptr, 0);
    }
}

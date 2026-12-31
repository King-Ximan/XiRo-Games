// XiWorld - XiRo's body: a skeleton (pelvis, torso, upper arms, forearms, thighs, shins, hands with a
// thumb and four fingers of three segments each, feet and toes) skinned onto the XiRo model on the GPU,
// so the knees, elbows, waist, wrists, fingers and ankles really bend.
// Each frame a target pose is worked out from what XiRo is doing (standing, walking, running,
// jumping, crouching, swinging, kicking, throwing, carrying, holding the sword), and the shown
// pose eases toward it, so one move flows into the next. The legs work out how far the hips
// drop, so the feet stay on the ground when the knees bend.
#include "pch.h"
#include "Renderer.h"
#include "SkinnedVertexShader.h"
#include <unordered_map>

using namespace DirectX;
using namespace winrt;

namespace { constexpr float MaxRideSpeed = 20.0f; }

namespace
{
    constexpr float ArmPeak  = XMConvertToRadians(115.0f);
    constexpr float KickPeak = XMConvertToRadians(80.0f);
    constexpr float HeldArm  = XMConvertToRadians(70.0f);
    constexpr float ModeSolid = 0.0f;   // as in Renderer.cpp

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

    float Bell(float t) { return std::sin(XM_PI * std::clamp(t, 0.0f, 1.0f)); }

    XMMATRIX About(XMFLOAT3 p, FXMMATRIX rotation)
    {
        return XMMatrixTranslation(-p.x, -p.y, -p.z) * rotation * XMMatrixTranslation(p.x, p.y, p.z);
    }

    int FingerBone(int side, int finger, int segment) { return XiWorld::BoneFingers + side * 15 + finger * 3 + segment; }

    // Which limb part each bone belongs to (a rig weight is only used on its own limb).
    int PartOfBone(int b)
    {
        using namespace XiWorld;
        switch (b)
        {
        case BoneUpperArmL: case BoneForearmL: case BoneHandL: return PartLeftArm;
        case BoneUpperArmR: case BoneForearmR: case BoneHandR: return PartRightArm;
        case BoneThighL: case BoneShinL: case BoneFootL: case BoneToesL: return PartLeftLeg;
        case BoneThighR: case BoneShinR: case BoneFootR: case BoneToesR: return PartRightLeg;
        default:
            if (b >= BoneFingers && b < RobotBoneCount) return (b - BoneFingers) < 15 ? PartLeftArm : PartRightArm;
            return PartBody;
        }
    }

    // A little more curl toward the little finger, so a hand closes in a natural cascade.
    constexpr float FingerCascade[5] = { 0.0f, 0.0f, 0.04f, 0.08f, 0.12f };
}

namespace XiWorld
{
    // 1.42: the SKIN chunk after the texture in Assets\xiro.bin (tools\rig_xiro.py): each bone's joint,
    // bend axis and finger angles, the grip points, and two bones and a weight for every arm and leg vertex.
    // Returns those per-vertex weights, or nullptr when the file has none (XiRo then bends as before 1.42).
    const uint8_t* Renderer::ReadRobotRig(const uint8_t* at, const uint8_t* end, uint32_t vertexCount)
    {
        m_rigLoaded = false;
        auto left = [&]() { return static_cast<size_t>(end - at); };
        if (left() < 16 || memcmp(at, "SKIN", 4) != 0) { XiCrash::Event("XiRo: no hand and foot joints in the model file."); return nullptr; }
        uint32_t head[3];
        memcpy(head, at + 4, sizeof(head));
        if (head[0] != 1 || head[1] != static_cast<uint32_t>(RobotBoneCount) || head[2] != vertexCount)
        {
            XiCrash::Event("XiRo: the model's joints don't match this version (v%u, %u bones, %u vertices).", head[0], head[1], head[2]);
            return nullptr;
        }
        at += 16;
        constexpr size_t BoneBytes = 4 + 12 + 12 + 4 + 4;
        if (left() < RobotBoneCount * BoneBytes + 24 + static_cast<size_t>(vertexCount) * 8) { XiCrash::Event("XiRo: the model's joints are cut short."); return nullptr; }
        for (int b = 0; b < RobotBoneCount; ++b)
        {
            const uint8_t* q = at + b * BoneBytes + 4;   // the parent is fixed in RobotBones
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
        at += RobotBoneCount * BoneBytes;
        memcpy(m_rigGrip, at, 24);
        at += 24;
        m_rigLoaded = true;
        XiCrash::Event("XiRo: %d joints loaded (hands, fingers, feet).", static_cast<int>(RobotBoneCount));
        return at;
    }

    // Joint positions on the model, from the pivots stored with it.
    void Renderer::ComputeJoints()
    {
        XMFLOAT3 body = m_pivots[PartBody];
        m_joints.waist = XMFLOAT3(body.x, body.y + 0.1f, body.z);
        for (int s = 0; s < 2; ++s)
        {
            XMFLOAT3 shoulder = m_pivots[PartLeftArm + s];
            XMFLOAT3 hand = m_hands[s];
            m_joints.shoulder[s] = shoulder;
            m_joints.elbow[s] = XMFLOAT3((shoulder.x + hand.x) * 0.5f, (shoulder.y + hand.y) * 0.5f, (shoulder.z + hand.z) * 0.5f);
            XMFLOAT3 hip = m_pivots[PartLeftLeg + s];
            m_joints.hip[s] = hip;
            m_joints.knee[s] = XMFLOAT3(hip.x, hip.y * 0.52f, hip.z);
        }
        if (m_rigLoaded)
        {
            // 1.42: the elbows and knees measured on the model (the old elbow sat at the middle of the arm).
            m_joints.elbow[0] = m_rigPivot[BoneForearmL]; m_joints.elbow[1] = m_rigPivot[BoneForearmR];
            m_joints.knee[0] = m_rigPivot[BoneShinL];     m_joints.knee[1] = m_rigPivot[BoneShinR];
        }
        m_joints.thigh = m_joints.hip[0].y - m_joints.knee[0].y;
        m_joints.shin = m_joints.knee[0].y;
    }

    // Which bones move each vertex: blended over a few centimetres around each joint.
    void Renderer::BuildRobotSkin(const uint8_t* vertices, uint32_t vertexCount, const uint32_t* indices, const uint8_t* rigWeights)
    {
        m_robotSkinVB = nullptr;
        m_robotSkinPosVB = nullptr;
        m_robotSkinIB = nullptr;
        m_robotLimbIB = nullptr;
        m_robotLimbIndexCount = 0;
        ComputeJoints();
        auto y = [&](uint32_t v) { float f; memcpy(&f, vertices + static_cast<size_t>(v) * 32 + 4, 4); return f; };
        const float band = 0.06f;
        auto weightsFor = [&](int p, uint32_t v, float vy) -> SkinVertex
        {
            // 1.42: arm and leg vertices take their bones from the rig (wrists, fingers, ankles, toes too).
            if (rigWeights && m_rigLoaded && p != PartBody)
            {
                SkinVertex rv;
                memcpy(&rv, rigWeights + static_cast<size_t>(v) * 8, 8);
                if (rv.bone[0] < RobotBoneCount && rv.bone[1] < RobotBoneCount &&
                    PartOfBone(rv.bone[0]) == p && PartOfBone(rv.bone[1]) == p && rv.weight >= 0.0f && rv.weight <= 1.0f)
                {
                    rv.bone[2] = rv.bone[3] = 0;
                    return rv;
                }
            }
            switch (p)
            {
            case PartBody:
                return { { BonePelvis, BoneTorso, 0, 0 }, Smooth(m_joints.waist.y - 0.1f, m_joints.waist.y + 0.1f, vy) };
            case PartLeftArm:
            case PartRightArm:
            {
                int side = p - PartLeftArm;
                uint8_t upper = static_cast<uint8_t>(side ? BoneUpperArmR : BoneUpperArmL);
                float e = m_joints.elbow[side].y;
                return { { upper, static_cast<uint8_t>(upper + 1), 0, 0 }, 1.0f - Smooth(e - band, e + band, vy) };
            }
            default:
            {
                int side = p - PartLeftLeg;
                uint8_t thigh = static_cast<uint8_t>(side ? BoneThighR : BoneThighL);
                float kn = m_joints.knee[side].y;
                return { { thigh, static_cast<uint8_t>(thigh + 1), 0, 0 }, 1.0f - Smooth(kn - band, kn + band, vy) };
            }
            }
        };

        // Some vertices are shared by two parts (body and leg, body and arm, arm and leg). Giving such a
        // vertex one part's bones stretched the other part's triangles across the body when XiRo moved,
        // drawing long lines from his thighs to his arms. So the skinned copy gives each part its own
        // copy of every vertex it uses, skinned for that part alone.
        UINT total = 0;
        for (int p = 0; p < PartCount; ++p) total = std::max(total, m_robotParts[p].start + m_robotParts[p].count);
        std::vector<int8_t> partOf(total, static_cast<int8_t>(PartBody));
        for (int p = 0; p < PartCount; ++p)
            for (UINT k = 0; k < m_robotParts[p].count; ++k) partOf[m_robotParts[p].start + k] = static_cast<int8_t>(p);

        std::unordered_map<uint64_t, uint32_t> copies;
        copies.reserve(static_cast<size_t>(vertexCount) + 4096);
        std::vector<uint8_t> verts;
        verts.reserve(static_cast<size_t>(vertexCount) * 32 + 65536);
        std::vector<SkinVertex> skin;
        skin.reserve(static_cast<size_t>(vertexCount) + 2048);
        std::vector<uint32_t> skinIndices(total, 0);
        for (UINT k = 0; k < total; ++k)
        {
            uint32_t v = indices[k];
            if (v >= vertexCount) v = 0;
            int p = partOf[k];
            uint64_t key = (static_cast<uint64_t>(v) << 3) | static_cast<uint64_t>(p);
            auto found = copies.find(key);
            if (found == copies.end())
            {
                uint32_t n = static_cast<uint32_t>(skin.size());
                verts.insert(verts.end(), vertices + static_cast<size_t>(v) * 32, vertices + static_cast<size_t>(v) * 32 + 32);
                skin.push_back(weightsFor(p, v, y(v)));
                found = copies.emplace(key, n).first;
            }
            skinIndices[k] = found->second;
        }

        {
            D3D11_BUFFER_DESC vd{};
            vd.ByteWidth = static_cast<UINT>(verts.size());
            vd.Usage = D3D11_USAGE_IMMUTABLE;
            vd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
            D3D11_SUBRESOURCE_DATA vi{ verts.data(), 0, 0 };
            if (FAILED(m_device->CreateBuffer(&vd, &vi, m_robotSkinPosVB.put()))) { m_robotSkinPosVB = nullptr; return; }
            D3D11_BUFFER_DESC id{};
            id.ByteWidth = static_cast<UINT>(skinIndices.size() * sizeof(uint32_t));
            id.Usage = D3D11_USAGE_IMMUTABLE;
            id.BindFlags = D3D11_BIND_INDEX_BUFFER;
            D3D11_SUBRESOURCE_DATA ii{ skinIndices.data(), 0, 0 };
            if (FAILED(m_device->CreateBuffer(&id, &ii, m_robotSkinIB.put()))) { m_robotSkinPosVB = nullptr; m_robotSkinIB = nullptr; return; }
            m_robotSkinIndexCount = total;

            // First person (1.30): the arms and legs alone, so XiRo's own limbs can swing into view
            // without its head and body around the camera.
            std::vector<uint32_t> limbs;
            for (UINT k = 0; k < total; ++k)
                if (partOf[k] != PartBody) limbs.push_back(skinIndices[k]);
            if (!limbs.empty())
            {
                D3D11_BUFFER_DESC ld{};
                ld.ByteWidth = static_cast<UINT>(limbs.size() * sizeof(uint32_t));
                ld.Usage = D3D11_USAGE_IMMUTABLE;
                ld.BindFlags = D3D11_BIND_INDEX_BUFFER;
                D3D11_SUBRESOURCE_DATA li{ limbs.data(), 0, 0 };
                if (SUCCEEDED(m_device->CreateBuffer(&ld, &li, m_robotLimbIB.put()))) m_robotLimbIndexCount = static_cast<UINT>(limbs.size());
                else m_robotLimbIB = nullptr;
            }
        }

        D3D11_BUFFER_DESC desc{};
        desc.ByteWidth = static_cast<UINT>(skin.size() * sizeof(SkinVertex));
        desc.Usage = D3D11_USAGE_IMMUTABLE;
        desc.BindFlags = D3D11_BIND_VERTEX_BUFFER;
        D3D11_SUBRESOURCE_DATA init{ skin.data(), 0, 0 };
        if (FAILED(m_device->CreateBuffer(&desc, &init, m_robotSkinVB.put()))) { m_robotSkinVB = nullptr; m_robotSkinPosVB = nullptr; m_robotSkinIB = nullptr; return; }

        // Made with the current device (a new one after a device loss).
        m_skinnedVS = nullptr;
        m_skinnedLayout = nullptr;
        m_boneCB = nullptr;
        {
            check_hresult(m_device->CreateVertexShader(g_SkinnedVertexShader, sizeof(g_SkinnedVertexShader), nullptr, m_skinnedVS.put()));
            D3D11_INPUT_ELEMENT_DESC layout[] =
            {
                { "POSITION",     0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0,  D3D11_INPUT_PER_VERTEX_DATA, 0 },
                { "NORMAL",       0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0 },
                { "TEXCOORD",     0, DXGI_FORMAT_R32G32_FLOAT,    0, 24, D3D11_INPUT_PER_VERTEX_DATA, 0 },
                { "BLENDINDICES", 0, DXGI_FORMAT_R8G8B8A8_UINT,   1, 0,  D3D11_INPUT_PER_VERTEX_DATA, 0 },
                { "BLENDWEIGHT",  0, DXGI_FORMAT_R32_FLOAT,       1, 4,  D3D11_INPUT_PER_VERTEX_DATA, 0 },
            };
            check_hresult(m_device->CreateInputLayout(layout, ARRAYSIZE(layout), g_SkinnedVertexShader, sizeof(g_SkinnedVertexShader), m_skinnedLayout.put()));
            D3D11_BUFFER_DESC cb{};
            cb.ByteWidth = sizeof(XMFLOAT4X4) * RobotBoneCount;
            cb.Usage = D3D11_USAGE_DEFAULT;
            cb.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
            check_hresult(m_device->CreateBuffer(&cb, nullptr, m_boneCB.put()));
        }
    }

    // ------------------------------------------------------------------ the pose
    void Renderer::UpdatePose(float dt)
    {
        RobotPose t{};   // target
        float amt = std::min(1.3f, m_moveAmount);
        float run = std::clamp(m_moveAmount - 1.0f, 0.0f, 0.3f) / 0.3f;   // sprinting
        float s = std::sin(m_walkPhase), c = std::cos(m_walkPhase);
        float walk = std::min(1.0f, amt);
        float idle = 1.0f - walk;

        // Walking and running: legs swing from the hips, knees bend as each leg comes forward,
        // arms swing the other way with soft elbows, the torso counter-turns and leans in.
        t.hip[0] = -s * (0.5f + 0.2f * run) * walk;
        t.hip[1] = s * (0.5f + 0.2f * run) * walk;
        t.knee[0] = walk * (0.08f + (0.75f + 0.5f * run) * std::max(0.0f, c));
        t.knee[1] = walk * (0.08f + (0.75f + 0.5f * run) * std::max(0.0f, -c));
        t.shoulder[0] = s * (0.4f + 0.25f * run) * walk;
        t.shoulder[1] = -s * (0.4f + 0.25f * run) * walk;
        t.elbow[0] = 0.25f + walk * (0.25f + 0.6f * run) + 0.35f * std::max(0.0f, -t.shoulder[0]);
        t.elbow[1] = 0.25f + walk * (0.25f + 0.6f * run) + 0.35f * std::max(0.0f, -t.shoulder[1]);
        t.twist = s * (0.12f + 0.08f * run) * walk;
        t.pitch = walk * (0.05f + 0.12f * run);
        t.armOut[0] = 0.06f;
        t.armOut[1] = 0.06f;

        // Standing: a slow breath through the waist and soft knees.
        t.pitch += idle * 0.025f * std::sin(m_time * 1.6f);
        t.knee[0] += idle * 0.05f;
        t.knee[1] += idle * 0.05f;

        // Crouching: real knee and hip bend, leaning forward to stay balanced.
        float cr = m_crouch;
        for (int i = 0; i < 2; ++i)
        {
            t.hip[i] = t.hip[i] * (1.0f - cr) - 0.95f * cr;
            t.knee[i] = t.knee[i] * (1.0f - cr) + 1.7f * cr;
            t.elbow[i] += 0.3f * cr;
        }
        t.pitch += 0.4f * cr;

        // In the air: knees tuck, arms rise.
        if (!m_grounded)
        {
            float rising = m_velY > 0.0f ? 1.0f : 0.6f;
            for (int i = 0; i < 2; ++i)
            {
                t.hip[i] = -0.45f * rising;
                t.knee[i] = 0.9f * rising;
                t.shoulder[i] = -0.6f * rising;
                t.elbow[i] = 0.5f;
                t.armOut[i] = 0.3f;
            }
            t.pitch = 0.08f;
        }

        // Flying: body straight, legs together pointing down, arms back along the sides.
        if (m_flying && !m_grounded)
        {
            for (int i = 0; i < 2; ++i)
            {
                t.hip[i] = 0.12f + 0.04f * std::sin(m_time * 2.0f + i);
                t.knee[i] = 0.12f;
                t.legOut[i] = 0.02f;
                t.shoulder[i] = 0.35f;
                t.elbow[i] = 0.25f;
                t.armOut[i] = 0.22f;
            }
            t.pitch = 0.0f;
        }
        // On the dirt bike: seated, knees up around the tank, hands on the bars, leaning in.
        if (m_riding)
        {
            for (int i = 0; i < 2; ++i)
            {
                t.hip[i] = -1.35f;
                t.knee[i] = 1.45f;
                t.legOut[i] = 0.14f;
                t.shoulder[i] = -1.0f;
                t.elbow[i] = 0.5f;
                t.armOut[i] = 0.1f;
            }
            t.twist = 0.0f;
            t.pitch = 0.3f + 0.15f * std::clamp(m_bike.speed / MaxRideSpeed, 0.0f, 1.0f);
        }

        // Carrying something: both arms forward, elbows bent around it.
        if (m_held >= 0)
            for (int i = 0; i < 2; ++i) { t.shoulder[i] = -HeldArm; t.elbow[i] = 0.55f; t.armOut[i] = 0.12f; }
        // The sword: right forearm up, holding the blade ready.
        else if (m_swordEquipped)
        {
            t.shoulder[1] += -0.15f;
            t.elbow[1] = std::max(t.elbow[1], 0.75f);
        }

        // Arm swings: wind up with the elbow bent, then strike with the arm straight and the
        // torso turning into it.
        for (int i = 0; i < 2; ++i)
        {
            float a = m_action[i == 0 ? ActLeftArm : ActRightArm];
            bool throwing = m_throwAnim >= 0.0f && (m_throwLeft == (i == 0));
            if (throwing) a = m_throwAnim;
            if (a < 0.0f) continue;
            float b = Bell(a);
            t.shoulder[i] = -ArmPeak * b;
            t.elbow[i] = 1.1f * (1.0f - b) * (a < 0.5f ? 1.0f : 0.4f) + 0.1f;
            t.armOut[i] = 0.15f + 0.25f * b;
            float turn = (throwing ? 0.45f : 0.35f) * b;
            t.twist += i == 1 ? turn : -turn;
            t.pitch += 0.12f * b;
        }

        // Kicks: lift the knee first, snap the leg straight at the peak, then pull it back,
        // leaning back with the arms out for balance.
        for (int i = 0; i < 2; ++i)
        {
            float a = m_action[i == 0 ? ActLeftKick : ActRightKick];
            if (a < 0.0f) continue;
            float b = Bell(a);
            t.hip[i] = -KickPeak * b;
            t.knee[i] = a < 0.5f ? 1.3f * std::sin(XM_PI * a * 2.0f) : 0.5f * std::sin(XM_PI * (a - 0.5f) * 2.0f);
            t.pitch -= 0.18f * b;
            t.shoulder[0] = std::min(t.shoulder[0], -0.25f * b);
            t.shoulder[1] = std::min(t.shoulder[1], -0.25f * b);
            t.armOut[0] = std::max(t.armOut[0], 0.35f * b);
            t.armOut[1] = std::max(t.armOut[1], 0.35f * b);
            t.legOut[i] = 0.08f * b;
        }

        // ---- 1.42: hands. Relaxed and slightly curled; loose fists when running; open in the air and
        // flying; gripping the handlebars, the sword and anything carried; tight fists for punches.
        float breathe = 0.04f * std::sin(m_time * 0.9f);
        for (int i = 0; i < 2; ++i)
        {
            t.curl[i] = 0.12f + breathe + 0.1f * walk + 0.35f * run;
            t.thumb[i] = 0.1f + 0.25f * run;
            t.wrist[i] = 0.05f;
            t.curl[i] += 0.1f * cr;
        }
        if (!m_grounded)
            for (int i = 0; i < 2; ++i) { t.curl[i] = -0.15f; t.thumb[i] = -0.1f; t.wrist[i] = -0.1f; }
        if (m_flying && !m_grounded)
            for (int i = 0; i < 2; ++i) { t.curl[i] = -0.45f; t.thumb[i] = -0.3f; t.wrist[i] = -0.15f; }   // flat hands, gliding
        if (m_riding)
            for (int i = 0; i < 2; ++i) { t.curl[i] = 0.85f; t.thumb[i] = 0.75f; t.wrist[i] = 0.15f; }     // on the bars
        if (m_held >= 0)
            for (int i = 0; i < 2; ++i) { t.curl[i] = 0.4f; t.thumb[i] = 0.3f; t.wrist[i] = -0.25f; }     // around what it carries
        else if (m_swordEquipped) { t.curl[1] = 0.95f; t.thumb[1] = 0.85f; t.wrist[1] = 0.0f; }               // the hilt
        // Picking up or putting down: the hands open wide as they reach, then close on it.
        if (m_grabAnim >= 0.0f)
        {
            m_grabAnim += dt / 0.45f;
            if (m_grabAnim >= 1.0f) m_grabAnim = -1.0f;
            else
            {
                float open = Bell(std::min(1.0f, m_grabAnim * 1.6f));
                for (int i = 0; i < 2; ++i)
                {
                    t.curl[i] = t.curl[i] * (1.0f - open) - 0.6f * open;
                    t.thumb[i] = t.thumb[i] * (1.0f - open) - 0.5f * open;
                    t.wrist[i] -= 0.25f * open;
                }
            }
        }
        // Punches make a tight fist; the other hand closes into a guard. A throw holds the star in a fist,
        // then the fingers spring open as it leaves the hand.
        for (int i = 0; i < 2; ++i)
        {
            float a = m_action[i == 0 ? ActLeftArm : ActRightArm];
            bool throwing = m_throwAnim >= 0.0f && (m_throwLeft == (i == 0));
            if (throwing)
            {
                float release = Smooth(0.45f, 0.6f, m_throwAnim);
                t.curl[i] = 0.9f * (1.0f - release) - 0.55f * release;
                t.thumb[i] = 0.8f * (1.0f - release) - 0.4f * release;
                t.wrist[i] = -0.35f * (1.0f - release) + 0.55f * release;   // the wrist snaps forward
                continue;
            }
            if (a < 0.0f) continue;
            if (!(i == 1 && m_swordEquipped))
            {
                t.curl[i] = 1.0f; t.thumb[i] = 1.0f; t.wrist[i] = 0.0f;
                t.curl[1 - i] = std::max(t.curl[1 - i], 0.8f); t.thumb[1 - i] = std::max(t.thumb[1 - i], 0.7f);
            }
            else t.wrist[1] = -0.4f * Bell(a);   // the sword: the wrist leads the cut
        }

        // ---- 1.42: feet. A planted foot stays flat on the ground however the leg bends; walking rolls it
        // from the heel to the toes, the toes bending as it pushes off; in the air the toes point.
        for (int i = 0; i < 2; ++i)
        {
            float flat = -(t.hip[i] + t.knee[i]);
            float fwd = std::clamp(-t.hip[i] / 0.55f, -1.0f, 1.0f);   // + leg in front, - behind
            float strike = walk * std::max(0.0f, fwd) * 0.3f;          // toes up as the heel comes down
            float push = walk * std::max(0.0f, -fwd) * (0.4f + 0.25f * run);
            t.ankle[i] = 0.9f * flat - strike + push;
            t.toe[i] = -1.1f * push;
        }
        if (!m_grounded)
            for (int i = 0; i < 2; ++i) { t.ankle[i] = 0.4f; t.toe[i] = 0.0f; }
        if (m_flying && !m_grounded)
            for (int i = 0; i < 2; ++i) { t.ankle[i] = 0.2f; t.toe[i] = 0.0f; }
        if (m_riding)
            for (int i = 0; i < 2; ++i) { t.ankle[i] = -(t.hip[i] + t.knee[i]) * 0.7f; t.toe[i] = 0.0f; }   // on the pegs
        for (int i = 0; i < 2; ++i)
        {
            float a = m_action[i == 0 ? ActLeftKick : ActRightKick];
            if (a < 0.0f) continue;
            t.ankle[i] = 0.55f * Bell(a);   // a pointed foot leads the kick
            t.toe[i] = 0.0f;
            t.ankle[1 - i] = -(t.hip[1 - i] + t.knee[1 - i]);   // the standing foot stays flat
        }

        // The hips drop by however much the bent legs are shorter, so the feet stay down.
        if (m_grounded && !m_riding)
        {
            float full = m_joints.thigh + m_joints.shin;
            float reach = 0.0f;
            for (int i = 0; i < 2; ++i)
                reach = std::max(reach, m_joints.thigh * std::cos(t.hip[i]) + m_joints.shin * std::cos(t.hip[i] + t.knee[i]));
            t.drop = std::max(0.0f, full - reach);
        }

        // Ease toward the target: quick enough for a punch, smooth between moves.
        bool fast = m_action[ActLeftArm] >= 0.0f || m_action[ActRightArm] >= 0.0f || m_action[ActLeftKick] >= 0.0f ||
                    m_action[ActRightKick] >= 0.0f || m_throwAnim >= 0.0f;
        float k = 1.0f - std::exp(-(fast ? 26.0f : 12.0f) * dt);
        auto ease = [&](float& v, float target) { v += (target - v) * k; };
        ease(m_pose.twist, t.twist);
        ease(m_pose.pitch, t.pitch);
        ease(m_pose.drop, t.drop);
        for (int i = 0; i < 2; ++i)
        {
            ease(m_pose.shoulder[i], t.shoulder[i]);
            ease(m_pose.armOut[i], t.armOut[i]);
            ease(m_pose.elbow[i], t.elbow[i]);
            ease(m_pose.hip[i], t.hip[i]);
            ease(m_pose.legOut[i], t.legOut[i]);
            ease(m_pose.knee[i], t.knee[i]);
            ease(m_pose.curl[i], t.curl[i]);
            ease(m_pose.thumb[i], t.thumb[i]);
            ease(m_pose.wrist[i], t.wrist[i]);
            ease(m_pose.ankle[i], t.ankle[i]);
            ease(m_pose.toe[i], t.toe[i]);
        }
    }

    // Model-space bone matrices for the current pose (row vectors: local * parent).
    void Renderer::RobotBones(XMMATRIX* out) const
    {
        RobotPose const& p = m_pose;
        XMMATRIX pelvis = XMMatrixTranslation(0.0f, -p.drop, 0.0f);
        XMMATRIX torso = About(m_joints.waist, XMMatrixRotationY(p.twist) * XMMatrixRotationX(p.pitch)) * pelvis;
        out[BonePelvis] = pelvis;
        out[BoneTorso] = torso;
        for (int i = 0; i < 2; ++i)
        {
            float outSign = i == 0 ? 1.0f : -1.0f;   // the left arm and leg are on +x
            XMMATRIX upper = About(m_joints.shoulder[i], XMMatrixRotationZ(outSign * p.armOut[i]) * XMMatrixRotationX(p.shoulder[i])) * torso;
            XMMATRIX fore = About(m_joints.elbow[i], XMMatrixRotationX(-p.elbow[i])) * upper;
            XMMATRIX thigh = About(m_joints.hip[i], XMMatrixRotationZ(outSign * p.legOut[i]) * XMMatrixRotationX(p.hip[i])) * pelvis;
            XMMATRIX shin = About(m_joints.knee[i], XMMatrixRotationX(p.knee[i])) * thigh;
            out[i == 0 ? BoneUpperArmL : BoneUpperArmR] = upper;
            out[i == 0 ? BoneForearmL : BoneForearmR] = fore;
            out[i == 0 ? BoneThighL : BoneThighR] = thigh;
            out[i == 0 ? BoneShinL : BoneShinR] = shin;

            // 1.42: the wrist, each finger's three joints, the ankle and the toes.
            int hb = i == 0 ? BoneHandL : BoneHandR, fb = i == 0 ? BoneFootL : BoneFootR, tb = i == 0 ? BoneToesL : BoneToesR;
            if (!m_rigLoaded)
            {
                out[hb] = fore; out[fb] = shin; out[tb] = shin;
                for (int f = 0; f < 5; ++f)
                    for (int k = 0; k < 3; ++k) out[FingerBone(i, f, k)] = fore;
                continue;
            }
            auto turn = [&](int b, float angle) { return About(m_rigPivot[b], XMMatrixRotationAxis(XMLoadFloat3(&m_rigAxis[b]), angle)); };
            XMMATRIX hand = turn(hb, std::clamp(p.wrist[i], -0.9f, 0.9f)) * fore;
            out[hb] = hand;
            for (int f = 0; f < 5; ++f)
            {
                float c = f == 0 ? p.thumb[i] : p.curl[i] + FingerCascade[f] * std::max(0.0f, p.curl[i]);
                c = std::clamp(c, -1.0f, 1.0f);
                XMMATRIX parent = hand;
                for (int k = 0; k < 3; ++k)
                {
                    int b = FingerBone(i, f, k);
                    parent = turn(b, c >= 0.0f ? c * m_rigFist[b] : c * m_rigOpen[b]) * parent;
                    out[b] = parent;
                }
            }
            XMMATRIX foot = About(m_rigPivot[fb], XMMatrixRotationX(std::clamp(p.ankle[i], -0.8f, 0.9f))) * shin;
            out[fb] = foot;
            out[tb] = About(m_rigPivot[tb], XMMatrixRotationX(std::clamp(p.toe[i], -0.9f, 0.3f))) * foot;
        }
    }

    XMMATRIX Renderer::RobotRoot() const
    {
        // The model faces +Z; turn it to face along the body yaw. The skeleton does the crouching.
        if (m_riding) return RidingRoot();
        if (m_fpView)
        {
            // First person: the limbs sit a little ahead of the eye, so a swing or a kick comes into view.
            const float ahead = 0.12f;
            return XMMatrixRotationY(XM_PI - m_bodyYaw) *
                   XMMatrixTranslation(m_playerPos.x + std::sin(m_bodyYaw) * ahead, m_playerPos.y, m_playerPos.z - std::cos(m_bodyYaw) * ahead);
        }
        XMMATRIX tilt = XMMatrixIdentity();
        if (std::fabs(m_flyTilt) > 1e-3f)   // leaning into the flight, about the middle of the body
            tilt = XMMatrixTranslation(0.0f, -1.0f, 0.0f) * XMMatrixRotationX(m_flyTilt) * XMMatrixTranslation(0.0f, 1.0f, 0.0f);
        return tilt * XMMatrixRotationY(XM_PI - m_bodyYaw) * XMMatrixTranslation(m_playerPos.x, m_playerPos.y, m_playerPos.z);
    }

    XMMATRIX Renderer::RightForearmWorld() const
    {
        XMMATRIX bones[RobotBoneCount];
        RobotBones(bones);
        return bones[BoneForearmR] * RobotRoot();
    }

    // The sword's grip, blade forward and tipped down. 1.42: held in the right fist (the grip point measured
    // inside the closed hand), so it turns with the wrist; before the rig it hung from the forearm.
    XMMATRIX Renderer::SwordWorld() const
    {
        XMMATRIX bones[RobotBoneCount];
        RobotBones(bones);
        XMMATRIX tilt = XMMatrixTranslation(0.0f, 0.12f, 0.0f) * XMMatrixRotationX(XMConvertToRadians(110.0f));
        if (m_rigLoaded)
        {
            XMFLOAT3 g = m_rigGrip[1];
            return tilt * XMMatrixTranslation(g.x, g.y, g.z) * bones[BoneHandR] * RobotRoot();
        }
        XMFLOAT3 hand = m_hands[1];
        return tilt * XMMatrixTranslation(hand.x, hand.y + 0.07f, hand.z + 0.02f) * bones[BoneForearmR] * RobotRoot();
    }

    bool Renderer::DrawRobotSkinned(XMFLOAT3 tint, float glow, bool limbsOnly)
    {
        if (!m_robotSkinVB || !m_robotSkinPosVB || !m_robotSkinIB || !m_skinnedVS || !m_boneCB) return false;
        if (limbsOnly && (!m_robotLimbIB || m_robotLimbIndexCount == 0)) return false;
        XMMATRIX bones[RobotBoneCount];
        RobotBones(bones);
        XMFLOAT4X4 data[RobotBoneCount];
        for (int i = 0; i < RobotBoneCount; ++i) XMStoreFloat4x4(&data[i], XMMatrixTranspose(bones[i]));
        m_context->UpdateSubresource(m_boneCB.get(), 0, nullptr, data, 0, 0);

        ID3D11Buffer* cb = m_boneCB.get();
        ID3D11Buffer* skin = m_robotSkinVB.get();
        UINT stride = sizeof(SkinVertex), offset = 0;
        m_context->VSSetShader(m_skinnedVS.get(), nullptr, 0);
        m_context->VSSetConstantBuffers(1, 1, &cb);
        m_context->IASetInputLayout(m_skinnedLayout.get());
        m_context->IASetVertexBuffers(1, 1, &skin, &stride, &offset);

        if (limbsOnly) DrawMesh(m_robotSkinPosVB.get(), m_robotLimbIB.get(), DXGI_FORMAT_R32_UINT, 0, m_robotLimbIndexCount, RobotRoot(), tint, glow, 0.0f, m_robotTexture.get());
        else DrawMesh(m_robotSkinPosVB.get(), m_robotSkinIB.get(), DXGI_FORMAT_R32_UINT, 0, m_robotSkinIndexCount, RobotRoot(), tint, glow, 0.0f, m_robotTexture.get());

        ID3D11Buffer* none = nullptr;
        UINT zero = 0;
        m_context->IASetVertexBuffers(1, 1, &none, &zero, &zero);
        m_context->IASetInputLayout(m_inputLayout.get());
        m_context->VSSetShader(m_vertexShader.get(), nullptr, 0);
        return true;
    }

    // ------------------------------------------------------------------ first person (1.30)
    float Renderer::FirstPersonDip() const
    {
        // A kick tips the view down a little so you see your own leg come up.
        float dip = 0.0f;
        for (int a : { static_cast<int>(ActLeftKick), static_cast<int>(ActRightKick) })
            if (m_action[a] >= 0.0f) dip = std::max(dip, 0.32f * Bell(m_action[a]));
        return dip;
    }

    void Renderer::DrawFirstPersonLimbs()
    {
        if (!m_robotLoaded || m_riding || m_fpLimbTime <= 0.0f) return;
        float voice = m_audio.MicLevel();
        float talk = m_xiroVoice.Pulse(m_time);
        XMFLOAT3 tint(1.0f - 0.25f * voice - 0.35f * talk, 1.0f, 1.0f);
        float glow = 0.6f * voice + 0.9f * talk;
        m_fpView = true;
        bool drawn = DrawRobotSkinned(tint, glow, true);
        if (drawn && m_swordEquipped && m_swordLoaded)
        {
            // The sword in the right hand swings with the arm (as in DrawRobot).
            XMMATRIX world = SwordWorld();
            ID3D11ShaderResourceView* white = m_whiteTexture.get();
            float swing = m_action[ActRightArm] >= 0.0f ? std::sin(XM_PI * m_action[ActRightArm]) : 0.0f;
            DrawMesh(m_swordVB.get(), m_swordIB.get(), DXGI_FORMAT_R32_UINT, m_swordParts[0].start, m_swordParts[0].count, world,
                     XMFLOAT3(0.78f, 0.86f, 0.95f), 0.25f + 0.8f * swing, ModeSolid, white);
            DrawMesh(m_swordVB.get(), m_swordIB.get(), DXGI_FORMAT_R32_UINT, m_swordParts[1].start, m_swordParts[1].count, world,
                     XMFLOAT3(0.08f, 0.08f, 0.09f), 0.0f, ModeSolid, white);
        }
        m_fpView = false;
    }
}

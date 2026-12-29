// XiWorld - getting around Xi World: a dirt bike XiRo can ride, a super high jump and flying.
//   Dirt bike - parked near the start. Walk up to it and press D-pad up (or say "ride the bike";
//               if it's far away it comes to you). RT or the left stick forward is the throttle,
//               LT brakes and reverses, the left stick steers, A jumps (press A again in the air
//               for a super jump), B or D-pad up gets off. Ramps around the street launch it.
//   Super jump - press A twice: the second press in the air sends XiRo up about seven metres.
//   Flying     - tap Y: thrusters in XiRo's feet. The left stick flies, A climbs, B descends,
//                click the left stick for a boost. Tap Y again to switch the thrusters off and drop.
//                (Hold Y for the sword.)
#include "pch.h"
#include "Renderer.h"

using namespace DirectX;

namespace
{
    constexpr float ModeSolid = 0.0f;
    constexpr float ModeGlow = 3.0f;
    constexpr float Gravity = 18.0f;
    constexpr float WheelRadius = 0.33f;
    constexpr float WheelBase = 1.4f;
    constexpr float SeatY = 0.9f, SeatZ = 0.2f;     // bike space: front is -z
    constexpr float MaxSpeed = 20.0f, MaxReverse = 4.0f, Accel = 9.0f, BrakeDecel = 14.0f, Drag = 0.6f;
    constexpr float BikeJump = 6.0f, BikeSuperJump = 14.0f;
    constexpr float JumpSpeed = 6.2f, SuperJump = 16.0f;   // a super jump reaches about seven metres
    constexpr float WorldLimit = 60.0f;
    const XMFLOAT3 BikeHome(4.5f, 0.0f, 4.0f);
    enum Bone { BonePelvis = 0, BoneTorso, BoneUpperArmL, BoneForearmL, BoneUpperArmR, BoneForearmR,
                BoneThighL, BoneShinL, BoneThighR, BoneShinR, BoneCount };   // same order as RobotPose.cpp

    float WrapAngle(float a)
    {
        while (a > XM_PI) a -= XM_2PI;
        while (a < -XM_PI) a += XM_2PI;
        return a;
    }

    struct Ramp { float x, z, yaw, length, height, width; };
    const Ramp Ramps[] = {
        { -8.0f, -3.0f, 0.0f, 4.0f, 1.2f, 3.0f },          // rising away from the start
        { -8.0f, -19.0f, XM_PI, 4.0f, 1.2f, 3.0f },        // rising back toward it
        { -22.0f, -8.0f, XM_PIDIV2, 6.0f, 2.2f, 3.5f },    // the big one
    };

    float RampHeight(Ramp const& r, float x, float z)
    {
        float dx = x - r.x, dz = z - r.z;
        float along = dx * std::sin(r.yaw) - dz * std::cos(r.yaw);
        float across = dx * std::cos(r.yaw) + dz * std::sin(r.yaw);
        if (along < 0.0f || along > r.length || std::fabs(across) > r.width * 0.5f) return 0.0f;
        return r.height * along / r.length;
    }
}

namespace XiWorld
{
    float Renderer::GroundAt(float x, float z) const
    {
        float h = 0.0f;
        for (auto const& r : Ramps) h = std::max(h, RampHeight(r, x, z));
        return h;
    }

    XMMATRIX Renderer::BikeWorld() const
    {
        return XMMatrixRotationX(m_bike.pitch) * XMMatrixRotationZ(m_bike.lean) * XMMatrixRotationY(-m_bike.yaw) *
               XMMatrixTranslation(m_bike.pos.x, m_bike.pos.y, m_bike.pos.z);
    }

    XMMATRIX Renderer::RidingRoot() const
    {
        // The model faces +z; on the bike it faces the bike's front (-z), seated on the saddle.
        return XMMatrixRotationY(XM_PI) * XMMatrixTranslation(0.0f, SeatY - m_joints.hip[0].y, SeatZ) * BikeWorld();
    }

    void Renderer::ResetBike()
    {
        m_riding = false;
        m_bike = Bike{};
        m_bike.pos = BikeHome;
        m_bike.yaw = 0.3f;
    }

    bool Renderer::NearBike() const
    {
        float dx = m_bike.pos.x - m_playerPos.x, dz = m_bike.pos.z - m_playerPos.z;
        return dx * dx + dz * dz < 2.6f * 2.6f && std::fabs(m_bike.pos.y - m_playerPos.y) < 1.5f;
    }

    void Renderer::MountBike()
    {
        if (m_held >= 0) DoPickUpOrDrop();
        if (TaskActive()) CancelTask();
        m_autoWalk = false;
        m_fetchTarget = -1;
        m_flying = false;
        m_riding = true;
        m_bike.speed = 0.0f;
        m_bodyYaw = m_bike.yaw;
        m_playerPos = m_bike.pos;
        m_grounded = true;
        m_velY = 0.0f;
        m_actionLabel = L"Dirt bike";
        m_actionLabelTime = 1.2f;
        m_audio.Play(Sound::Pickup, 0.6f);
    }

    void Renderer::DismountBike()
    {
        if (!m_riding) return;
        m_riding = false;
        // Step off to the left side.
        float s = std::sin(m_bike.yaw), c = std::cos(m_bike.yaw);
        m_playerPos = XMFLOAT3(m_bike.pos.x - c * 0.9f, GroundAt(m_bike.pos.x - c * 0.9f, m_bike.pos.z - s * 0.9f), m_bike.pos.z - s * 0.9f);
        m_grounded = m_playerPos.y <= 0.001f;
        m_velY = 0.0f;
        m_bike.speed = 0.0f;
        m_bike.lean = 0.0f;
        m_bike.air = false;
        m_bike.velY = 0.0f;
        m_bike.pos.y = GroundAt(m_bike.pos.x, m_bike.pos.z);
        m_actionLabel = L"Off the bike";
        m_actionLabelTime = 1.0f;
    }

    void Renderer::SummonBike()
    {
        // Parks it just beside XiRo, facing the same way.
        float s = std::sin(m_bodyYaw), c = std::cos(m_bodyYaw);
        m_bike = Bike{};
        m_bike.yaw = m_bodyYaw;
        m_bike.pos = XMFLOAT3(m_playerPos.x + c * 1.2f, 0.0f, m_playerPos.z + s * 1.2f);
        m_bike.pos.y = GroundAt(m_bike.pos.x, m_bike.pos.z);
    }

    // A: jump. A second press while still rising (or in the air from the first) is a super jump.
    void Renderer::PressJump()
    {
        bool second = m_time - m_lastJumpPress < 0.45f;
        m_lastJumpPress = m_time;
        if (m_riding)
        {
            if (!m_bike.air) { m_bike.velY = BikeJump; m_bike.air = true; m_superJumped = false; m_audio.Play(Sound::Jump); }
            else if (second && !m_superJumped)
            {
                m_bike.velY = std::max(m_bike.velY, BikeSuperJump);
                m_superJumped = true;
                m_actionLabel = L"Super jump!";
                m_actionLabelTime = 1.0f;
                m_audio.Play(Sound::Jump);
            }
            return;
        }
        if (m_flying) return;   // A climbs while flying
        if (m_grounded)
        {
            m_velY = JumpSpeed;
            m_grounded = false;
            m_superJumped = false;
            m_actionLabel = L"Jump";
            m_actionLabelTime = 0.8f;
            m_audio.Play(Sound::Jump);
        }
        else if (second && !m_superJumped)
        {
            m_velY = std::max(m_velY, SuperJump);
            m_superJumped = true;
            m_actionLabel = L"Super jump!";
            m_actionLabelTime = 1.0f;
            m_audio.Play(Sound::Jump);
        }
    }

    void Renderer::SetFlying(bool on)
    {
        if (on == m_flying) return;
        if (on && m_riding) DismountBike();
        m_flying = on;
        m_velY = 0.0f;
        if (on)
        {
            if (m_grounded) m_playerPos.y = std::max(m_playerPos.y, 0.6f);   // lift off
            m_grounded = false;
            m_actionLabel = L"Thrusters on";
        }
        else
        {
            m_grounded = m_playerPos.y <= 0.001f;
            m_actionLabel = L"Thrusters off";
        }
        m_actionLabelTime = 1.0f;
        m_audio.Play(on ? Sound::SwordOn : Sound::SwordOff, 0.5f);
    }

    void Renderer::UpdateBike(float dt, float steer, float gas, float brake)
    {
        Bike& b = m_bike;
        // Throttle, brakes (reverse when stopped), rolling drag.
        if (gas > 0.02f) b.speed += gas * Accel * dt;
        if (brake > 0.02f)
        {
            if (b.speed > 0.2f) b.speed = std::max(0.0f, b.speed - brake * BrakeDecel * dt);
            else b.speed = std::max(-MaxReverse, b.speed - brake * 3.0f * dt);
        }
        b.speed -= b.speed * Drag * dt * (b.air ? 0.2f : 1.0f);
        b.speed = std::clamp(b.speed, -MaxReverse, MaxSpeed);

        // Steering: tighter when slow, leaning into the turn when fast.
        if (!b.air)
        {
            float grip = std::clamp(std::fabs(b.speed) / 3.0f, 0.0f, 1.0f);
            b.yaw = WrapAngle(b.yaw + steer * 2.2f * grip * (b.speed >= 0.0f ? 1.0f : -1.0f) / (1.0f + std::fabs(b.speed) * 0.06f) * dt);
        }
        float leanTarget = -steer * std::clamp(b.speed / 10.0f, 0.0f, 1.0f) * 0.5f;
        b.lean += (leanTarget - b.lean) * std::min(1.0f, 6.0f * dt);

        // Move, keeping to Xi World.
        float s = std::sin(b.yaw), c = std::cos(b.yaw);
        b.pos.x = std::clamp(b.pos.x + s * b.speed * dt, -WorldLimit, WorldLimit);
        b.pos.z = std::clamp(b.pos.z - c * b.speed * dt, -WorldLimit, WorldLimit);
        b.wheelSpin += b.speed / WheelRadius * dt;

        // Ground and ramps: follow the slope; leaving the top of a ramp launches it.
        float front = GroundAt(b.pos.x + s * WheelBase * 0.5f, b.pos.z - c * WheelBase * 0.5f);
        float rear = GroundAt(b.pos.x - s * WheelBase * 0.5f, b.pos.z + c * WheelBase * 0.5f);
        float ground = std::max(front, rear);
        if (b.air)
        {
            b.velY -= Gravity * dt;
            b.pos.y += b.velY * dt;
            b.pitch += (std::atan2(b.velY, std::max(4.0f, std::fabs(b.speed))) * 0.5f - b.pitch) * std::min(1.0f, 2.0f * dt);
            if (b.pos.y <= ground && b.velY <= 0.0f)
            {
                b.pos.y = ground;
                b.velY = 0.0f;
                b.air = false;
                m_audio.Play(Sound::Land, 0.7f);
            }
        }
        else
        {
            float slopeVel = dt > 0.0f ? (ground - b.pos.y) / dt : 0.0f;
            if (ground < b.pos.y - 0.05f)
            {
                b.air = true;                                   // off the end of a ramp
                b.velY = std::max(0.0f, b.lastClimb);
            }
            else
            {
                b.pos.y = ground;
                b.lastClimb = slopeVel;
            }
            b.pitch += (std::atan2(front - rear, WheelBase) - b.pitch) * std::min(1.0f, 10.0f * dt);
        }

        // XiRo rides along.
        m_playerPos = b.pos;
        m_bodyYaw = b.yaw;
        m_grounded = !b.air;
        m_velY = b.velY;
        m_moveAmount += (0.0f - m_moveAmount) * std::min(1.0f, 8.0f * dt);
        // The camera settles in behind the bike.
        m_yaw = WrapAngle(m_yaw + WrapAngle(b.yaw - m_yaw) * std::min(1.0f, 1.5f * dt) * std::clamp(std::fabs(b.speed) / 4.0f, 0.0f, 1.0f));
    }

    void Renderer::DrawBike()
    {
        ID3D11ShaderResourceView* white = m_whiteTexture.get();
        XMMATRIX world = BikeWorld();
        const XMFLOAT3 paint(0.95f, 0.25f, 0.6f), dark(0.08f, 0.09f, 0.12f), steel(0.6f, 0.65f, 0.72f), neon(0.1f, 0.9f, 1.0f);
        auto box = [&](XMFLOAT3 p, XMFLOAT3 s, XMFLOAT3 col, float glow, XMMATRIX rot = XMMatrixIdentity())
        {
            DrawMesh(m_cubeVB.get(), m_cubeIB.get(), DXGI_FORMAT_R16_UINT, 0, m_cubeIndexCount,
                     XMMatrixScaling(s.x, s.y, s.z) * rot * XMMatrixTranslation(p.x, p.y, p.z) * world, col, glow, ModeSolid, white);
        };
        auto cyl = [&](XMMATRIX local, XMFLOAT3 col, float glow)
        {
            DrawMesh(m_cylVB.get(), m_cylIB.get(), DXGI_FORMAT_R16_UINT, 0, m_cylIndexCount, local * world, col, glow, ModeSolid, white);
        };
        // Wheels: knobbly dark tyres with a neon rim, spinning on their axles.
        for (int w = 0; w < 2; ++w)
        {
            float z = w ? WheelBase * 0.5f : -WheelBase * 0.5f;
            XMMATRIX spin = XMMatrixRotationZ(XM_PIDIV2) * XMMatrixRotationX(-m_bike.wheelSpin) * XMMatrixTranslation(0.0f, WheelRadius, z);
            cyl(XMMatrixScaling(WheelRadius * 2.0f, 0.13f, WheelRadius * 2.0f) * spin, dark, 0.0f);
            cyl(XMMatrixScaling(WheelRadius * 1.3f, 0.14f, WheelRadius * 1.3f) * spin, neon, 0.6f);
            box(XMFLOAT3(0, 0, 0), XMFLOAT3(0.03f, WheelRadius * 1.9f, 0.04f), steel, 0.0f, spin);   // a spoke so the spin shows
        }
        box(XMFLOAT3(0, 0.6f, 0.05f), XMFLOAT3(0.1f, 0.1f, 1.05f), steel, 0.0f, XMMatrixRotationX(-0.12f));      // frame
        box(XMFLOAT3(0, 0.45f, 0.05f), XMFLOAT3(0.28f, 0.28f, 0.36f), steel, 0.0f);                               // engine
        box(XMFLOAT3(0, 0.82f, -0.18f), XMFLOAT3(0.3f, 0.22f, 0.48f), paint, 0.15f);                              // tank
        box(XMFLOAT3(0, SeatY - 0.02f, SeatZ + 0.05f), XMFLOAT3(0.26f, 0.08f, 0.62f), dark, 0.0f);                // seat
        box(XMFLOAT3(0.0f, 0.75f, 0.75f), XMFLOAT3(0.22f, 0.04f, 0.5f), paint, 0.15f, XMMatrixRotationX(0.25f));  // rear fender
        box(XMFLOAT3(0.0f, 0.72f, -0.72f), XMFLOAT3(0.2f, 0.04f, 0.45f), paint, 0.15f, XMMatrixRotationX(-0.2f)); // front fender
        for (int f = 0; f < 2; ++f)                                                                                // forks
            box(XMFLOAT3(f ? 0.11f : -0.11f, 0.72f, -0.6f), XMFLOAT3(0.05f, 0.75f, 0.05f), steel, 0.0f, XMMatrixRotationX(0.35f));
        cyl(XMMatrixScaling(0.04f, 0.72f, 0.04f) * XMMatrixRotationZ(XM_PIDIV2) * XMMatrixTranslation(0.0f, 1.08f, -0.5f), dark, 0.0f);   // handlebar
        cyl(XMMatrixScaling(0.08f, 0.55f, 0.08f) * XMMatrixRotationX(XM_PIDIV2 - 0.2f) * XMMatrixTranslation(0.17f, 0.55f, 0.55f), steel, 0.0f);   // exhaust
        box(XMFLOAT3(0, 0.95f, -0.72f), XMFLOAT3(0.16f, 0.12f, 0.06f), XMFLOAT3(1.0f, 0.95f, 0.7f), 1.4f);        // headlight
        box(XMFLOAT3(0, 0.82f, 1.0f), XMFLOAT3(0.14f, 0.06f, 0.03f), XMFLOAT3(1.0f, 0.2f, 0.2f), 1.2f);           // tail light
        box(XMFLOAT3(0.16f, 0.82f, -0.18f), XMFLOAT3(0.01f, 0.05f, 0.4f), neon, 1.0f);                            // neon stripes
        box(XMFLOAT3(-0.16f, 0.82f, -0.18f), XMFLOAT3(0.01f, 0.05f, 0.4f), neon, 1.0f);
    }

    void Renderer::DrawRamps()
    {
        ID3D11ShaderResourceView* white = m_whiteTexture.get();
        for (auto const& r : Ramps)
        {
            float angle = std::atan2(r.height, r.length), slope = std::sqrt(r.length * r.length + r.height * r.height);
            XMMATRIX place = XMMatrixRotationY(-r.yaw) * XMMatrixTranslation(r.x, 0.0f, r.z);
            DrawMesh(m_cubeVB.get(), m_cubeIB.get(), DXGI_FORMAT_R16_UINT, 0, m_cubeIndexCount,
                     XMMatrixScaling(r.width, 0.14f, slope) * XMMatrixRotationX(angle) * XMMatrixTranslation(0.0f, r.height * 0.5f - 0.05f, -r.length * 0.5f) * place,
                     XMFLOAT3(0.55f, 0.38f, 0.22f), 0.0f, ModeSolid, white);
            DrawMesh(m_cubeVB.get(), m_cubeIB.get(), DXGI_FORMAT_R16_UINT, 0, m_cubeIndexCount,
                     XMMatrixScaling(r.width, r.height, 0.2f) * XMMatrixTranslation(0.0f, r.height * 0.5f, -r.length + 0.1f) * place,
                     XMFLOAT3(0.45f, 0.3f, 0.18f), 0.0f, ModeSolid, white);
            DrawMesh(m_cubeVB.get(), m_cubeIB.get(), DXGI_FORMAT_R16_UINT, 0, m_cubeIndexCount,
                     XMMatrixScaling(r.width + 0.1f, 0.04f, 0.1f) * XMMatrixTranslation(0.0f, r.height + 0.03f, -r.length + 0.05f) * place,
                     XMFLOAT3(1.0f, 0.75f, 0.2f), 1.0f, ModeSolid, white);   // glowing lip
        }
    }

    // Thrusters in XiRo's feet while flying: a hot core inside a cyan flame, flickering.
    void Renderer::DrawThrusters()
    {
        if (!m_flying || !m_robotLoaded) return;
        XMMATRIX bones[BoneCount];
        RobotBones(bones);
        XMMATRIX root = RobotRoot();
        ID3D11ShaderResourceView* white = m_whiteTexture.get();
        float blendFactor[4] = { 0, 0, 0, 0 };
        m_context->OMSetBlendState(m_additiveBlend.get(), blendFactor, 0xFFFFFFFF);
        m_context->OMSetDepthStencilState(m_depthReadOnly.get(), 0);
        m_drawRim = 0.0f;
        float power = 0.6f + 0.4f * std::min(1.0f, m_moveAmount + std::fabs(m_flyLift));
        for (int i = 0; i < 2; ++i)
        {
            XMFLOAT3 knee = m_joints.knee[i];
            XMFLOAT3 foot(knee.x, knee.y - m_joints.shin, knee.z);
            XMMATRIX shin = bones[i == 0 ? BoneShinL : BoneShinR] * root;
            float flick = 0.85f + 0.15f * std::sin(m_time * 47.0f + i * 2.0f) + 0.08f * std::sin(m_time * 91.0f);
            float len = (0.35f + 0.35f * power) * flick;
            m_drawAlpha = 0.55f;
            DrawMesh(m_sphereVB.get(), m_sphereIB.get(), DXGI_FORMAT_R16_UINT, 0, m_sphereIndexCount,
                     XMMatrixScaling(0.16f, len, 0.16f) * XMMatrixTranslation(foot.x, foot.y - len * 0.45f, foot.z) * shin,
                     XMFLOAT3(0.2f, 0.85f, 1.0f), 0.0f, ModeGlow, white);
            m_drawAlpha = 0.9f;
            DrawMesh(m_sphereVB.get(), m_sphereIB.get(), DXGI_FORMAT_R16_UINT, 0, m_sphereIndexCount,
                     XMMatrixScaling(0.07f, len * 0.5f, 0.07f) * XMMatrixTranslation(foot.x, foot.y - len * 0.2f, foot.z) * shin,
                     XMFLOAT3(1.0f, 1.0f, 1.0f), 0.0f, ModeGlow, white);
        }
        m_drawAlpha = 0.0f;
        m_context->OMSetBlendState(nullptr, blendFactor, 0xFFFFFFFF);
        m_context->OMSetDepthStencilState(nullptr, 0);
    }
}

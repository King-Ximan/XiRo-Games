// XiWorld - 1.43: Destiny's jaguar with a full skeleton, and a check of both rigs.
//
// The jaguar (the player's body when the profile is Destiny's) is built from the same coat, rosettes
// and face as before, now hung on 23 joints: hips, chest, neck, head, jaw, four tail segments, both ears,
// and on each leg the shoulder or hip, the elbow or knee and the paw. It walks with a cat's lateral
// gait (back leg, then the front leg on the same side), bounds when sprinting, swishes its tail, looks
// around and breathes while standing, twitches its ears, opens its jaw while you talk or when it swipes,
// crouches with all four legs, stretches out in a jump or in flight, swipes with a front paw (punch
// buttons) and kicks back with a hind leg (kick buttons). The paws stay flat on the ground.
//
// --rig-selftest (XiWorld.exe) checks XiRo's hand, finger and foot joints and every jaguar joint, writes
// PASS or FAIL to the log, and shows XiRo in four poses beside the walking jaguar for a screenshot.
#include "pch.h"
#include "Renderer.h"
#include <chrono>

using namespace DirectX;

namespace
{
    using XiWorld::Piece;
    using XiWorld::MeshKind;
    using namespace XiWorld;

    // Jaguar joints.
    enum JagBone
    {
        JHips = 0, JChest, JNeck, JHead, JJaw, JTail0, JTail1, JTail2, JTail3, JLegs,   // legs: JLegs + leg * 3 + k
        JEarL = JLegs + 12, JEarR, JagBoneCount
    };
    static_assert(JagBoneCount == XiWorld::JaguarBoneCount, "jaguar joint count");
    // Legs: 0 front left, 1 front right, 2 back left, 3 back right. Left is +x (the model faces +z).
    constexpr float LegX[4] = { 0.15f, -0.15f, 0.16f, -0.16f };
    constexpr float LegZ[4] = { 0.31f, 0.31f, -0.43f, -0.43f };
    constexpr float UpperY = 0.56f, LowerY = 0.31f, PawY = 0.075f;   // shoulder/hip, elbow/knee, wrist/ankle heights
    constexpr float HeadScale = 0.9f;
    const XMFLOAT3 HeadAt(0.0f, 0.98f, 0.62f);

    const XMFLOAT3 Gold(0.96f, 0.72f, 0.33f);
    const XMFLOAT3 GoldLight(1.0f, 0.82f, 0.48f);
    const XMFLOAT3 Cream(0.97f, 0.91f, 0.78f);
    const XMFLOAT3 Rosette(0.16f, 0.10f, 0.06f);
    const XMFLOAT3 Nose(0.62f, 0.36f, 0.30f);
    const XMFLOAT3 Eye(0.80f, 0.60f, 0.18f);
    const XMFLOAT3 Pupil(0.08f, 0.06f, 0.05f);
    const XMFLOAT3 Mouth(0.42f, 0.12f, 0.14f);
    const XMFLOAT3 Fang(0.98f, 0.97f, 0.92f);

    float Bell(float t) { return std::sin(XM_PI * std::clamp(t, 0.0f, 1.0f)); }

    // The showcase runs on the wall clock: the game's own clock waits until a key is pressed.
    float ShowSeconds()
    {
        static const auto start = std::chrono::steady_clock::now();
        return std::chrono::duration<float>(std::chrono::steady_clock::now() - start).count();
    }

    XMMATRIX About(XMFLOAT3 p, FXMMATRIX rotation)
    {
        return XMMatrixTranslation(-p.x, -p.y, -p.z) * rotation * XMMatrixTranslation(p.x, p.y, p.z);
    }

    struct JagBuilder
    {
        std::vector<Piece>& pieces;
        std::vector<uint8_t>& bones;
        void Add(int bone, XMFLOAT3 pos, XMFLOAT3 scale, XMFLOAT3 color, MeshKind mesh = MeshKind::Sphere, XMFLOAT3 rot = XMFLOAT3(0, 0, 0))
        {
            Piece p;
            p.localPos = pos; p.scale = scale; p.color = color; p.mesh = mesh; p.localRot = rot;
            pieces.push_back(p);
            bones.push_back(static_cast<uint8_t>(bone));
        }
        // A cylinder from a to b (radius r), for legs, neck and tail.
        void Limb(int bone, XMFLOAT3 a, XMFLOAT3 b, float r, XMFLOAT3 color)
        {
            float dx = b.x - a.x, dy = b.y - a.y, dz = b.z - a.z;
            float len = std::sqrt(dx * dx + dy * dy + dz * dz);
            if (dy < 0.0f) { dx = -dx; dy = -dy; dz = -dz; }
            // The unit cylinder runs along +y; roll it toward x, then pitch it toward z.
            float roll = -std::asin(std::clamp(dx / std::max(len, 1e-6f), -1.0f, 1.0f));
            float pitch = std::atan2(dz, dy);
            Add(bone, XMFLOAT3((a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f, (a.z + b.z) * 0.5f), XMFLOAT3(r * 2.0f, len, r * 2.0f), color,
                MeshKind::Cylinder, XMFLOAT3(pitch, 0.0f, roll));
        }
        // Rosettes on an ellipsoid: dark rings with gold inside, seen as spots on the coat.
        void Rosettes(int bone, XMFLOAT3 c, XMFLOAT3 r, int rings, int perRing, float latFrom, float latTo, bool skipChest, uint32_t seed,
                      float zMin = -10.0f, float zMax = 10.0f)
        {
            for (int i = 0; i < rings; ++i)
            {
                float lat = latFrom + (latTo - latFrom) * (rings == 1 ? 0.5f : static_cast<float>(i) / (rings - 1));
                for (int j = 0; j < perRing; ++j)
                {
                    seed = seed * 1664525u + 1013904223u;
                    float jitter = ((seed >> 8) & 0xFF) / 255.0f - 0.5f;
                    float lon = XM_2PI * (j + 0.5f * (i & 1) + 0.3f * jitter) / perRing;
                    float cl = std::cos(lat);
                    XMFLOAT3 n(cl * std::sin(lon), std::sin(lat), cl * std::cos(lon));
                    if (skipChest && n.z > 0.55f && n.y < 0.4f) continue;
                    float size = 0.055f + 0.025f * (((seed >> 16) & 0xFF) / 255.0f);
                    XMFLOAT3 at(c.x + n.x * r.x * 0.985f, c.y + n.y * r.y * 0.985f, c.z + n.z * r.z * 0.985f);
                    if (at.z < zMin || at.z > zMax) continue;
                    Add(bone, at, XMFLOAT3(size, size, size), Rosette);
                    XMFLOAT3 in(c.x + n.x * r.x, c.y + n.y * r.y, c.z + n.z * r.z);
                    Add(bone, in, XMFLOAT3(size * 0.5f, size * 0.5f, size * 0.5f), GoldLight);
                }
            }
        }
    };

    XMFLOAT3 HeadPoint(float x, float y, float z) { return XMFLOAT3(HeadAt.x + x * HeadScale, HeadAt.y + y * HeadScale, HeadAt.z + z * HeadScale); }
    XMFLOAT3 HeadSize(float x, float y, float z) { return XMFLOAT3(x * HeadScale, y * HeadScale, z * HeadScale); }
}

namespace XiWorld
{
    // ------------------------------------------------------------------ the jaguar's body
    void Renderer::BuildJaguarRig()
    {
        m_jagPieces.clear();
        m_jagBone.clear();
        JagBuilder b{ m_jagPieces, m_jagBone };

        // Joints.
        m_jagPivot[JHips]  = XMFLOAT3(0, 0.62f, -0.30f);
        m_jagPivot[JChest] = XMFLOAT3(0, 0.62f, -0.06f);
        m_jagPivot[JNeck]  = XMFLOAT3(0, 0.74f, 0.38f);
        m_jagPivot[JHead]  = HeadPoint(0, -0.05f, -0.12f);
        m_jagPivot[JJaw]   = HeadPoint(0, -0.10f, 0.02f);
        const XMFLOAT3 tail[5] = { XMFLOAT3(0, 0.68f, -0.66f), XMFLOAT3(0, 0.60f, -0.84f), XMFLOAT3(0, 0.50f, -0.99f),
                                   XMFLOAT3(0, 0.43f, -1.12f), XMFLOAT3(0, 0.40f, -1.25f) };
        for (int k = 0; k < 4; ++k) m_jagPivot[JTail0 + k] = tail[k];
        for (int leg = 0; leg < 4; ++leg)
        {
            m_jagPivot[JLegs + leg * 3 + 0] = XMFLOAT3(LegX[leg], UpperY, LegZ[leg]);
            m_jagPivot[JLegs + leg * 3 + 1] = XMFLOAT3(LegX[leg], LowerY, LegZ[leg] + (leg < 2 ? -0.01f : 0.02f));
            m_jagPivot[JLegs + leg * 3 + 2] = XMFLOAT3(LegX[leg], PawY, LegZ[leg]);
        }
        m_jagPivot[JEarL] = HeadPoint(0.19f, 0.17f, -0.02f);
        m_jagPivot[JEarR] = HeadPoint(-0.19f, 0.17f, -0.02f);

        // Body: the hindquarters and the chest, overlapping so the back bends between them.
        b.Add(JHips, XMFLOAT3(0, 0.62f, -0.36f), XMFLOAT3(0.50f, 0.48f, 0.72f), Gold);
        b.Rosettes(JHips, XMFLOAT3(0, 0.62f, -0.36f), XMFLOAT3(0.25f, 0.24f, 0.36f), 3, 9, -0.2f, 1.0f, false, 37u, -10.0f, -0.12f);
        b.Add(JChest, XMFLOAT3(0, 0.63f, 0.12f), XMFLOAT3(0.53f, 0.52f, 0.74f), Gold);
        b.Add(JChest, XMFLOAT3(0, 0.56f, 0.30f), XMFLOAT3(0.34f, 0.36f, 0.40f), Cream);
        b.Rosettes(JChest, XMFLOAT3(0, 0.63f, 0.12f), XMFLOAT3(0.265f, 0.26f, 0.37f), 3, 9, -0.2f, 1.0f, true, 41u, -0.12f, 10.0f);

        // Neck.
        b.Add(JNeck, XMFLOAT3(0, 0.80f, 0.46f), XMFLOAT3(0.32f, 0.36f, 0.32f), Gold);
        b.Add(JNeck, XMFLOAT3(0, 0.76f, 0.54f), XMFLOAT3(0.24f, 0.26f, 0.2f), Cream);

        // Head (as before), with the chin, the mouth and the fangs on the jaw and the ears on their own joints.
        b.Add(JHead, HeadAt, HeadSize(0.56f, 0.50f, 0.50f), Gold);
        b.Add(JHead, HeadPoint(0, -0.07f, 0.20f), HeadSize(0.30f, 0.16f, 0.22f), Cream);      // muzzle
        b.Add(JHead, HeadPoint(0, -0.02f, 0.31f), HeadSize(0.10f, 0.07f, 0.06f), Nose);
        b.Add(JJaw, HeadPoint(0, -0.17f, 0.17f), HeadSize(0.22f, 0.10f, 0.18f), Cream);      // chin
        b.Add(JJaw, HeadPoint(0, -0.135f, 0.19f), HeadSize(0.19f, 0.05f, 0.16f), Mouth);     // inside the mouth (shows when it opens)
        b.Add(JJaw, HeadPoint(0, -0.15f, 0.285f), HeadSize(0.10f, 0.025f, 0.03f), Rosette, MeshKind::Cube);   // smile
        for (int side = -1; side <= 1; side += 2)
        {
            float x = 0.12f * side;
            b.Add(JHead, HeadPoint(x, 0.05f, 0.22f), HeadSize(0.11f, 0.08f, 0.06f), Cream);          // eye patch
            b.Add(JHead, HeadPoint(x, 0.055f, 0.245f), HeadSize(0.075f, 0.06f, 0.04f), Eye);
            b.Add(JHead, HeadPoint(x, 0.055f, 0.262f), HeadSize(0.03f, 0.045f, 0.02f), Pupil);
            b.Add(JHead, HeadPoint(0.16f * side, -0.07f, 0.24f), HeadSize(0.12f, 0.1f, 0.08f), Cream);   // cheek
            b.Add(JHead, HeadPoint(0.05f * side, -0.11f, 0.28f), HeadSize(0.025f, 0.05f, 0.025f), Fang);  // fangs, on the upper jaw
            int ear = side > 0 ? JEarL : JEarR;
            b.Add(ear, HeadPoint(0.21f * side, 0.24f, -0.02f), HeadSize(0.15f, 0.15f, 0.07f), Gold);
            b.Add(ear, HeadPoint(0.21f * side, 0.235f, 0.015f), HeadSize(0.09f, 0.09f, 0.03f), Cream);
            b.Add(ear, HeadPoint(0.21f * side, 0.30f, -0.03f), HeadSize(0.07f, 0.05f, 0.05f), Rosette);
        }
        const float spots[][3] = { {0, 0.2f, 0.17f}, {-0.07f, 0.17f, 0.19f}, {0.07f, 0.17f, 0.19f}, {-0.15f, 0.13f, 0.17f},
                                   {0.15f, 0.13f, 0.17f}, {-0.22f, 0.02f, 0.12f}, {0.22f, 0.02f, 0.12f}, {0, 0.24f, 0.1f} };
        for (auto const& sp : spots) b.Add(JHead, HeadPoint(sp[0], sp[1], sp[2]), HeadSize(0.04f, 0.04f, 0.04f), Rosette);

        // Legs: upper leg, lower leg and paw, with spots; the hind legs have full haunches.
        for (int leg = 0; leg < 4; ++leg)
        {
            XMFLOAT3 up = m_jagPivot[JLegs + leg * 3], lo = m_jagPivot[JLegs + leg * 3 + 1], paw = m_jagPivot[JLegs + leg * 3 + 2];
            bool back = leg >= 2;
            float sx = LegX[leg] > 0 ? 1.0f : -1.0f;
            if (back) b.Add(JLegs + leg * 3, XMFLOAT3(up.x * 1.05f, 0.50f, up.z - 0.02f), XMFLOAT3(0.20f, 0.34f, 0.28f), Gold);   // haunch
            else      b.Add(JLegs + leg * 3, XMFLOAT3(up.x, 0.55f, up.z), XMFLOAT3(0.19f, 0.22f, 0.21f), Gold);                     // shoulder
            b.Limb(JLegs + leg * 3, XMFLOAT3(up.x, up.y + 0.02f, up.z), lo, back ? 0.075f : 0.065f, Gold);
            b.Add(JLegs + leg * 3, XMFLOAT3(up.x + 0.06f * sx, 0.44f, up.z + 0.04f), XMFLOAT3(0.05f, 0.05f, 0.05f), Rosette);
            b.Add(JLegs + leg * 3 + 1, lo, XMFLOAT3(0.12f, 0.12f, 0.12f), Gold);                                                   // elbow / knee
            b.Limb(JLegs + leg * 3 + 1, lo, paw, 0.055f, Gold);
            b.Add(JLegs + leg * 3 + 1, XMFLOAT3(lo.x + 0.05f * sx, 0.20f, lo.z + 0.02f), XMFLOAT3(0.045f, 0.045f, 0.045f), Rosette);
            b.Add(JLegs + leg * 3 + 2, paw, XMFLOAT3(0.11f, 0.10f, 0.11f), Gold);                                                  // wrist / ankle
            b.Add(JLegs + leg * 3 + 2, XMFLOAT3(paw.x, 0.035f, paw.z + 0.035f), XMFLOAT3(0.15f, 0.07f, 0.18f), Cream);             // paw
            for (int toe = -1; toe <= 1; ++toe)
                b.Add(JLegs + leg * 3 + 2, XMFLOAT3(paw.x + toe * 0.035f, 0.03f, paw.z + 0.11f), XMFLOAT3(0.04f, 0.04f, 0.04f), GoldLight);
        }

        // Tail: four segments to a dark tip.
        for (int k = 0; k < 4; ++k)
        {
            XMFLOAT3 a = tail[k], c = tail[k + 1];
            b.Limb(JTail0 + k, a, c, 0.045f - 0.004f * k, Gold);
            b.Add(JTail0 + k, a, XMFLOAT3(0.09f - 0.008f * k, 0.09f - 0.008f * k, 0.09f - 0.008f * k), k % 2 ? Rosette : Gold);
        }
        b.Add(JTail3, XMFLOAT3(0, 0.40f, -1.26f), XMFLOAT3(0.10f, 0.10f, 0.12f), Rosette);
    }

    // ------------------------------------------------------------------ how it moves
    void Renderer::UpdateJaguarPose(float dt)
    {
        JaguarPose t{};
        float amt = std::min(1.3f, m_moveAmount);
        float walk = std::min(1.0f, amt);
        float run = std::clamp(m_moveAmount - 1.0f, 0.0f, 0.3f) / 0.3f;
        float idle = 1.0f - walk;
        float ph = m_walkPhase;
        float cr = m_crouch;

        // Lateral walk: back left, front left, back right, front right. Sprinting turns it into a bound,
        // both front paws then both back paws.
        const float walkOff[4] = { XM_PIDIV2, XM_PIDIV2 + XM_PI, 0.0f, XM_PI };
        const float boundOff[4] = { XM_PI, XM_PI + 0.5f, 0.0f, 0.5f };
        for (int leg = 0; leg < 4; ++leg)
        {
            float off = run > 0.5f ? boundOff[leg] : walkOff[leg];
            float s = std::sin(ph + off), c = std::cos(ph + off);
            float amp = 0.42f + 0.35f * run;
            t.upper[leg] = -amp * s * walk;                            // negative swings the leg forward
            float lift = std::max(0.0f, c) * walk;                     // swinging forward: the paw is off the ground
            t.lower[leg] = (leg < 2 ? 0.25f : 0.35f) + (0.9f + 0.4f * run) * lift;
            if (leg >= 2) t.upper[leg] -= 0.15f;                       // hind legs sit a little under the body
            t.paw[leg] = 0.0f;                                         // set flat below
            t.flick[leg] = 0.7f * lift;                                // the paw curls under as it lifts
        }
        // Standing: the legs straight under it.
        for (int leg = 0; leg < 4; ++leg) t.lower[leg] *= std::max(walk, 0.35f);

        // Back and head: the spine sways with the steps and flexes in a bound; the head stays level,
        // and looks around while standing.
        t.spineYaw = 0.07f * std::sin(ph) * walk;
        t.spinePitch = 0.02f * std::sin(m_time * 1.6f) * idle + 0.18f * std::sin(ph * 1.0f) * run;
        t.neckPitch = -0.15f * walk + 0.1f * idle;
        t.headYaw = idle * (0.45f * std::sin(m_time * 0.31f) + 0.12f * std::sin(m_time * 1.13f));
        t.headPitch = idle * 0.12f * std::sin(m_time * 0.47f) + 0.08f * walk;
        t.neckYaw = 0.5f * t.headYaw;

        // Tail: up and curving while it walks, a slow swish standing, a quicker one running.
        float swish = 0.28f * idle + 0.18f * walk;
        float speed = 1.6f + 2.4f * walk;
        for (int k = 0; k < 4; ++k)
        {
            t.tailYaw[k] = swish * std::sin(m_time * speed - k * 0.8f);
            t.tailPitch[k] = (k == 0 ? 0.25f + 0.3f * walk : -0.12f + 0.08f * walk) + 0.06f * std::sin(m_time * 1.1f - k);
        }

        // Ears twitch now and then; the jaw opens while you talk into the mic and yawns once in a while.
        for (int e = 0; e < 2; ++e) t.ear[e] = 0.45f * std::pow(std::max(0.0f, std::sin(m_time * 0.7f + e * 2.3f)), 24.0f);
        float yawn = std::pow(std::max(0.0f, std::sin(m_time * 0.13f)), 60.0f) * idle;
        t.jaw = std::max(0.55f * std::min(1.0f, m_audio.MicLevel() * 2.5f), 0.5f * yawn);
        t.breathe = std::sin(m_time * 1.6f);

        // Crouching: all four legs fold, the head lowers.
        for (int leg = 0; leg < 4; ++leg)
        {
            t.upper[leg] = t.upper[leg] * (1.0f - cr) + (leg < 2 ? -0.75f : -0.85f) * cr;
            t.lower[leg] = t.lower[leg] * (1.0f - cr) + (leg < 2 ? 1.5f : 1.7f) * cr;
        }
        t.neckPitch += 0.3f * cr;

        // In the air: front paws reach forward, hind legs stretch back, tail streams out behind.
        if (!m_grounded)
        {
            float st = (m_flying ? 1.0f : 0.7f);
            for (int leg = 0; leg < 4; ++leg)
            {
                t.upper[leg] = leg < 2 ? -1.1f * st : 1.0f * st;
                t.lower[leg] = leg < 2 ? 0.25f : 0.2f;
                t.flick[leg] = 0.3f;
            }
            for (int k = 0; k < 4; ++k) t.tailPitch[k] = k == 0 ? 0.15f : 0.0f;
            t.neckPitch = -0.2f;
        }

        // Punch buttons: a swipe with that front paw, rearing up a little, jaw open in a snarl.
        // Kick buttons: a hind leg kicks back.
        for (int i = 0; i < 2; ++i)
        {
            float a = m_action[i == 0 ? ActLeftArm : ActRightArm];
            bool throwing = m_throwAnim >= 0.0f && (m_throwLeft == (i == 0));
            if (throwing) a = m_throwAnim;
            if (a >= 0.0f)
            {
                float b = Bell(a);
                int leg = i;   // 0 front left, 1 front right
                t.upper[leg] = -1.7f * b;
                t.lower[leg] = 0.9f * (1.0f - b) * (a < 0.5f ? 1.0f : 0.3f);
                t.out[leg] = 0.35f * b;
                t.flick[leg] = 0.9f * b;                               // claws out
                t.spinePitch -= 0.22f * b;
                t.jaw = std::max(t.jaw, 0.5f * b);
                t.neckPitch -= 0.15f * b;
            }
            float k = m_action[i == 0 ? ActLeftKick : ActRightKick];
            if (k >= 0.0f)
            {
                float b = Bell(k);
                int leg = 2 + i;
                t.upper[leg] = 1.35f * b;
                t.lower[leg] = 0.2f + 0.8f * (1.0f - b);
                t.spinePitch += 0.12f * b;
            }
        }

        // The body drops by however much the bent legs are shorter, so the paws stay down.
        if (m_grounded)
        {
            float l1 = UpperY - LowerY, l2 = LowerY - PawY + 0.07f;
            float front = 0.0f, back = 0.0f;
            for (int leg = 0; leg < 4; ++leg)
            {
                float reach = l1 * std::cos(t.upper[leg]) + l2 * std::cos(t.upper[leg] + t.lower[leg]);
                (leg < 2 ? front : back) = std::max(leg < 2 ? front : back, reach);
            }
            float full = l1 + l2;
            t.drop = std::max(0.0f, full - std::max(front, back));
            // Lean so both ends stay down when the front and back legs bend differently.
            t.hipsPitch = std::atan2(back - front, std::fabs(LegZ[0] - LegZ[2])) * 0.8f;
        }

        // Paws flat on the ground: each paw undoes the turn of everything above it.
        for (int leg = 0; leg < 4; ++leg)
        {
            float above = t.upper[leg] + t.lower[leg] + t.hipsPitch + (leg < 2 ? t.spinePitch : 0.0f);
            t.paw[leg] = m_grounded ? -above + t.flick[leg] : t.flick[leg];
        }

        // Ease toward the target, quick for swipes and kicks.
        bool fast = m_action[ActLeftArm] >= 0.0f || m_action[ActRightArm] >= 0.0f || m_action[ActLeftKick] >= 0.0f ||
                    m_action[ActRightKick] >= 0.0f || m_throwAnim >= 0.0f;
        float k = 1.0f - std::exp(-(fast ? 22.0f : 10.0f) * dt);
        JaguarPose& p = m_jagPose;
        auto ease = [&](float& v, float target) { v += (target - v) * k; };
        ease(p.drop, t.drop); ease(p.hipsPitch, t.hipsPitch); ease(p.spinePitch, t.spinePitch); ease(p.spineYaw, t.spineYaw);
        ease(p.neckPitch, t.neckPitch); ease(p.neckYaw, t.neckYaw); ease(p.headPitch, t.headPitch); ease(p.headYaw, t.headYaw);
        ease(p.jaw, t.jaw); ease(p.breathe, t.breathe);
        for (int i = 0; i < 4; ++i)
        {
            ease(p.upper[i], t.upper[i]); ease(p.lower[i], t.lower[i]); ease(p.paw[i], t.paw[i]);
            ease(p.out[i], t.out[i]); ease(p.flick[i], t.flick[i]);
            ease(p.tailYaw[i], t.tailYaw[i]); ease(p.tailPitch[i], t.tailPitch[i]);
        }
        ease(p.ear[0], t.ear[0]); ease(p.ear[1], t.ear[1]);
    }

    void Renderer::JaguarBones(JaguarPose const& p, XMMATRIX* out) const
    {
        XMMATRIX hips = About(m_jagPivot[JHips], XMMatrixRotationX(p.hipsPitch)) * XMMatrixTranslation(0.0f, -p.drop, 0.0f);
        XMMATRIX chest = About(m_jagPivot[JChest], XMMatrixRotationY(p.spineYaw) * XMMatrixRotationX(p.spinePitch)) * hips;
        XMMATRIX neck = About(m_jagPivot[JNeck], XMMatrixRotationY(p.neckYaw) * XMMatrixRotationX(p.neckPitch)) * chest;
        XMMATRIX head = About(m_jagPivot[JHead], XMMatrixRotationY(p.headYaw - p.neckYaw * 0.5f) * XMMatrixRotationX(p.headPitch - p.neckPitch * 0.6f)) * neck;
        out[JHips] = hips; out[JChest] = chest; out[JNeck] = neck; out[JHead] = head;
        out[JJaw] = About(m_jagPivot[JJaw], XMMatrixRotationX(std::clamp(p.jaw, 0.0f, 0.7f))) * head;
        out[JEarL] = About(m_jagPivot[JEarL], XMMatrixRotationZ(-p.ear[0]) * XMMatrixRotationX(-0.3f * p.ear[0])) * head;
        out[JEarR] = About(m_jagPivot[JEarR], XMMatrixRotationZ(p.ear[1]) * XMMatrixRotationX(-0.3f * p.ear[1])) * head;
        XMMATRIX parent = hips;
        for (int k = 0; k < 4; ++k)
        {
            parent = About(m_jagPivot[JTail0 + k], XMMatrixRotationX(p.tailPitch[k]) * XMMatrixRotationY(p.tailYaw[k])) * parent;
            out[JTail0 + k] = parent;
        }
        for (int leg = 0; leg < 4; ++leg)
        {
            float sx = LegX[leg] > 0 ? 1.0f : -1.0f;
            int j = JLegs + leg * 3;
            XMMATRIX upper = About(m_jagPivot[j], XMMatrixRotationZ(sx * p.out[leg]) * XMMatrixRotationX(p.upper[leg])) * (leg < 2 ? chest : hips);
            XMMATRIX lower = About(m_jagPivot[j + 1], XMMatrixRotationX(p.lower[leg])) * upper;
            out[j] = upper;
            out[j + 1] = lower;
            out[j + 2] = About(m_jagPivot[j + 2], XMMatrixRotationX(p.paw[leg])) * lower;
        }
    }

    void Renderer::DrawJaguarBody(XMFLOAT3 at, float yaw, JaguarPose const& pose)
    {
        if (m_jagPieces.empty()) BuildJaguarRig();
        XMMATRIX bones[JaguarBoneCount];
        JaguarBones(pose, bones);
        XMMATRIX base = XMMatrixRotationY(XM_PI - yaw) * XMMatrixTranslation(at.x, at.y, at.z);
        // The chest rises and falls a little with each breath.
        float breath = 1.0f + 0.015f * pose.breathe;
        ID3D11ShaderResourceView* white = m_whiteTexture.get();
        for (size_t i = 0; i < m_jagPieces.size(); ++i)
        {
            Piece const& p = m_jagPieces[i];
            ID3D11Buffer* vb = m_cubeVB.get();
            ID3D11Buffer* ib = m_cubeIB.get();
            UINT count = m_cubeIndexCount;
            if (p.mesh == MeshKind::Sphere)   { vb = m_sphereVB.get(); ib = m_sphereIB.get(); count = m_sphereIndexCount; }
            if (p.mesh == MeshKind::Cylinder) { vb = m_cylVB.get();    ib = m_cylIB.get();    count = m_cylIndexCount; }
            XMMATRIX local = XMMatrixScaling(p.scale.x, p.scale.y, p.scale.z) *
                             XMMatrixRotationRollPitchYaw(p.localRot.x, p.localRot.y, p.localRot.z) *
                             XMMatrixTranslation(p.localPos.x, p.localPos.y, p.localPos.z);
            if (m_jagBone[i] == JChest) local = local * About(m_jagPivot[JChest], XMMatrixScaling(breath, breath, 1.0f));
            DrawMesh(vb, ib, DXGI_FORMAT_R16_UINT, 0, count, local * bones[m_jagBone[i]] * base, p.color, p.emissive, 0.0f, white);
        }
    }

    // ------------------------------------------------------------------ --rig-selftest
    void Renderer::StartRigSelfTest()
    {
        m_rigShowcase = true;
        XiCrash::Event("Rig self-test: starting.");
    }

    // Runs once the model is loaded: checks the joints by posing them, without drawing.
    void Renderer::RigSelfTestCheck()
    {
        std::string fail;
        auto check = [&](bool ok, const char* what) { if (!ok && fail.empty()) fail = what; };
        check(m_robotLoaded, "XiRo's model didn't load");
        // 1.43.3 (Xi, Jan 1): the improved Guardian comes without the finger, wrist and ankle joints; that work stays
        // with the old XiRo model. A model file with joints is still checked in full.
        const bool guardianNoJoints = m_robotLoaded && !m_rigLoaded;
        if (!guardianNoJoints) check(m_rigLoaded, "XiRo's model has no hand and foot joints");
        if (!guardianNoJoints) check(m_robotSkinVB != nullptr, "XiRo's skin weights weren't built");
        int movedFingers = 0;
        float footMove = 0.0f, wristMove = 0.0f;
        if (m_rigLoaded)
        {
            RobotPose saved = m_pose;
            auto tipOf = [&](XMMATRIX const* bones, int side, int f)
            {
                int b = BoneFingers + side * 15 + f * 3 + 2;
                XMFLOAT3 a = m_rigPivot[b], pa = m_rigPivot[b - 1];
                XMFLOAT3 tip(2 * a.x - pa.x, 2 * a.y - pa.y, 2 * a.z - pa.z);   // one segment past the last joint
                XMFLOAT3 r;
                XMStoreFloat3(&r, XMVector3TransformCoord(XMLoadFloat3(&tip), bones[b]));
                return r;
            };
            auto gripOf = [&](XMMATRIX const* bones, int side)
            {
                XMFLOAT3 r;
                XMStoreFloat3(&r, XMVector3TransformCoord(XMLoadFloat3(&m_rigGrip[side]), bones[side == 0 ? BoneHandL : BoneHandR]));
                return r;
            };
            auto dist = [](XMFLOAT3 a, XMFLOAT3 b) { float x = a.x - b.x, y = a.y - b.y, z = a.z - b.z; return std::sqrt(x * x + y * y + z * z); };
            XMMATRIX opened[RobotBoneCount], fist[RobotBoneCount], flex[RobotBoneCount];
            m_pose = RobotPose{};
            for (int i = 0; i < 2; ++i) { m_pose.curl[i] = -1.0f; m_pose.thumb[i] = -1.0f; }
            RobotBones(opened);
            for (int i = 0; i < 2; ++i) { m_pose.curl[i] = 1.0f; m_pose.thumb[i] = 1.0f; }
            RobotBones(fist);
            m_pose = RobotPose{};
            for (int i = 0; i < 2; ++i) { m_pose.ankle[i] = -0.5f; m_pose.toe[i] = -0.6f; m_pose.wrist[i] = 0.6f; }
            RobotBones(flex);
            XMMATRIX rest[RobotBoneCount];
            m_pose = RobotPose{};
            RobotBones(rest);
            for (int side = 0; side < 2; ++side)
                for (int f = 0; f < 5; ++f)
                {
                    float d0 = dist(tipOf(opened, side, f), gripOf(opened, side)), d1 = dist(tipOf(fist, side, f), gripOf(fist, side));
                    if (d0 - d1 > (f == 0 ? 0.008f : 0.02f)) ++movedFingers;   // the tip comes in toward the fist
                    else XiCrash::Event("Rig self-test: finger %d on side %d moved %.3f m.", f, side, d0 - d1);
                }
            for (int side = 0; side < 2; ++side)
            {
                int toes = side == 0 ? BoneToesL : BoneToesR;
                XMFLOAT3 ball = m_rigPivot[toes];
                XMFLOAT3 a, b;
                XMStoreFloat3(&a, XMVector3TransformCoord(XMLoadFloat3(&ball), rest[toes]));
                XMStoreFloat3(&b, XMVector3TransformCoord(XMLoadFloat3(&ball), flex[toes]));
                footMove = std::max(footMove, b.y - a.y);   // toes up: the ball of the foot rises
                wristMove = std::max(wristMove, dist(gripOf(rest, side), gripOf(flex, side)));
            }
            m_pose = saved;
        }
        if (!guardianNoJoints) check(movedFingers == 10, "a finger or thumb doesn't close into the fist");
        if (!guardianNoJoints) check(footMove > 0.02f, "the ankles don't flex");
        if (!guardianNoJoints) check(wristMove > 0.02f, "the wrists don't bend");

        // Every jaguar joint moves through walking, a swipe, a kick, a crouch, a jump and standing still.
        if (m_jagPieces.empty()) BuildJaguarRig();
        JaguarPose savedJag = m_jagPose;
        float savedMove = m_moveAmount, savedPhase = m_walkPhase, savedTime = m_time, savedCrouch = m_crouch;
        bool savedGround = m_grounded;
        float savedAct[ActCount];
        for (int a = 0; a < ActCount; ++a) savedAct[a] = m_action[a];
        XMMATRIX first[JaguarBoneCount], now[JaguarBoneCount];
        float moved[JaguarBoneCount]{};
        m_jagPose = JaguarPose{};
        JaguarBones(m_jagPose, first);
        const float dt = 1.0f / 60.0f;
        for (int step = 0; step < 60 * 40; ++step)
        {
            float sec = step * dt;
            m_time = savedTime + sec;
            m_moveAmount = (sec < 6.0f) ? 1.0f : (sec < 9.0f ? 1.3f : 0.0f);
            m_walkPhase += dt * 6.0f * m_moveAmount;
            for (int a = 0; a < ActCount; ++a) m_action[a] = -1.0f;
            if (sec > 12.0f && sec < 13.0f) m_action[ActLeftArm] = sec - 12.0f;
            if (sec > 13.0f && sec < 14.0f) m_action[ActRightArm] = sec - 13.0f;
            if (sec > 14.0f && sec < 15.0f) m_action[ActLeftKick] = sec - 14.0f;
            if (sec > 15.0f && sec < 16.0f) m_action[ActRightKick] = sec - 15.0f;
            m_crouch = (sec > 17.0f && sec < 19.0f) ? 1.0f : 0.0f;
            m_grounded = !(sec > 20.0f && sec < 21.0f);
            UpdateJaguarPose(dt);
            JaguarBones(m_jagPose, now);
            for (int j = 0; j < JaguarBoneCount; ++j)
            {
                // How far a point one metre along each axis has moved, relative to the hips.
                XMMATRIX rel0 = first[j] * XMMatrixInverse(nullptr, first[JHips]);
                XMMATRIX rel1 = now[j] * XMMatrixInverse(nullptr, now[JHips]);
                float m = 0.0f;
                for (XMVECTOR v : { XMVectorSet(1, 0, 0, 0), XMVectorSet(0, 1, 0, 0), XMVectorSet(0, 0, 1, 0) })
                    m = std::max(m, XMVectorGetX(XMVector3Length(XMVector3TransformNormal(v, rel1) - XMVector3TransformNormal(v, rel0))));
                if (j == JHips)   // the hips themselves: against the world
                    for (XMVECTOR v : { XMVectorSet(1, 0, 0, 0), XMVectorSet(0, 1, 0, 0), XMVectorSet(0, 0, 1, 0) })
                        m = std::max(m, XMVectorGetX(XMVector3Length(XMVector3TransformNormal(v, now[j]) - XMVector3TransformNormal(v, first[j]))));
                moved[j] = std::max(moved[j], m);
            }
        }
        int jagMoving = 0;
        for (int j = 0; j < JaguarBoneCount; ++j)
        {
            if (moved[j] > 0.05f) ++jagMoving;
            else XiCrash::Event("Rig self-test: jaguar joint %d hardly moved (%.3f).", j, moved[j]);
        }
        m_jagPose = savedJag; m_moveAmount = savedMove; m_walkPhase = savedPhase; m_time = savedTime; m_crouch = savedCrouch;
        m_grounded = savedGround;
        for (int a = 0; a < ActCount; ++a) m_action[a] = savedAct[a];
        check(jagMoving == JaguarBoneCount, "a jaguar joint doesn't move");

        if (fail.empty() && guardianNoJoints)
            XiCrash::Event("Rig self-test: PASS (XiRo: the Guardian without finger, wrist and ankle joints; jaguar: all %d joints move).", jagMoving);
        else if (fail.empty())
            XiCrash::Event("Rig self-test: PASS (XiRo: %d joints, 10 fingers and thumbs close into fists, wrists and ankles bend; jaguar: all %d joints move).",
                           static_cast<int>(RobotBoneCount), jagMoving);
        else
            XiCrash::Event("Rig self-test: FAIL (%s).", fail.c_str());
    }

    // The showcase for the screenshot: XiRo four times (hands open, fists, gripping with a bent wrist and
    // toes up, mid-stride) beside Destiny's jaguar walking, seen from the front.
    void Renderer::DrawRigShowcase()
    {
        if (m_rigShownAt < 0.0f) { m_rigShownAt = ShowSeconds(); RigSelfTestCheck(); }
        float now = ShowSeconds();
        XMFLOAT3 savedPos = m_playerPos;
        float savedYaw = m_bodyYaw;
        RobotPose savedPose = m_pose;
        bool savedSword = m_swordEquipped;
        m_swordEquipped = false;
        std::wstring savedAvatar = m_profileAvatar;
        m_profileAvatar = L"xiro";   // whoever the player is, the four figures are XiRo
        m_rigShowcase = false;   // DrawRobot draws XiRo itself while this runs
        const float facing = 0.0f;   // toward the camera (-z)
        for (int k = 0; k < 4; ++k)
        {
            RobotPose p{};
            for (int i = 0; i < 2; ++i) { p.knee[i] = 0.05f; p.elbow[i] = 0.25f; p.armOut[i] = 0.06f; }
            switch (k)
            {
            case 0: for (int i = 0; i < 2; ++i) { p.curl[i] = -1.0f; p.thumb[i] = -1.0f; p.shoulder[i] = -0.6f; p.elbow[i] = 0.9f; } break;
            case 1: for (int i = 0; i < 2; ++i) { p.curl[i] = 1.0f; p.thumb[i] = 1.0f; p.shoulder[i] = -0.7f; p.elbow[i] = 1.4f; p.armOut[i] = 0.25f; } break;
            case 2: for (int i = 0; i < 2; ++i) { p.curl[i] = 0.75f; p.thumb[i] = 0.6f; p.wrist[i] = 0.6f; p.shoulder[i] = -0.9f; p.elbow[i] = 0.4f;
                                                   p.ankle[i] = -0.45f; } break;
            default:
            {
                float s = std::sin(now * 5.0f), c = std::cos(now * 5.0f);
                for (int i = 0; i < 2; ++i)
                {
                    float sign = i == 0 ? -1.0f : 1.0f;
                    p.hip[i] = sign * s * 0.5f;
                    p.knee[i] = 0.08f + 0.75f * std::max(0.0f, i == 0 ? c : -c);
                    p.shoulder[i] = -sign * s * 0.4f;
                    p.curl[i] = 0.2f;
                    float fwd = std::clamp(-p.hip[i] / 0.55f, -1.0f, 1.0f);
                    float push = std::max(0.0f, -fwd) * 0.4f;
                    p.ankle[i] = -0.9f * (p.hip[i] + p.knee[i]) - std::max(0.0f, fwd) * 0.3f + push;
                    p.toe[i] = -1.1f * push;
                }
                float full = m_joints.thigh + m_joints.shin, reach = 0.0f;
                for (int i = 0; i < 2; ++i) reach = std::max(reach, m_joints.thigh * std::cos(p.hip[i]) + m_joints.shin * std::cos(p.hip[i] + p.knee[i]));
                p.drop = std::max(0.0f, full - reach);
            }
            }
            m_pose = p;
            m_playerPos = XMFLOAT3(savedPos.x + 1.35f - k * 0.9f, 0.0f, savedPos.z);   // left to right as seen: open, fist, grip, stride
            m_bodyYaw = facing;
            DrawRobot();
        }
        m_pose = savedPose; m_playerPos = savedPos; m_bodyYaw = savedYaw; m_swordEquipped = savedSword;
        m_profileAvatar = savedAvatar;
        m_rigShowcase = true;
        // The jaguar, walking in place, turned three-quarters so its legs show.
        float savedMove = m_moveAmount, savedPhase = m_walkPhase, savedTime = m_time;
        m_moveAmount = 1.0f;
        m_walkPhase = now * 6.0f;
        m_time = now;
        UpdateJaguarPose(1.0f / 30.0f);
        m_moveAmount = savedMove; m_walkPhase = savedPhase; m_time = savedTime;
        DrawJaguarBody(XMFLOAT3(savedPos.x - 2.6f, 0.0f, savedPos.z + 0.4f), 0.9f, m_jagPose);
    }

    void Renderer::RigShowcaseCamera()
    {
        // Eight seconds of everything, then eight seconds close on the open hands and the fists, in turn.
        float t = m_rigShownAt < 0.0f ? 0.0f : std::fmod(ShowSeconds() - m_rigShownAt, 16.0f);
        bool close = t >= 8.0f;
        if (close != m_rigCloseUp) { m_rigCloseUp = close; XiCrash::Event(close ? "Rig self-test: showing the hands." : "Rig self-test: showing XiRo and the jaguar."); }
        XMFLOAT3 target = close ? XMFLOAT3(m_playerPos.x + 0.9f, 1.15f, m_playerPos.z) : XMFLOAT3(m_playerPos.x - 0.6f, 1.9f, m_playerPos.z);
        m_camPos = close ? XMFLOAT3(target.x, 0.95f, target.z - 1.5f) : XMFLOAT3(target.x, 1.5f, target.z - 4.2f);
        XMVECTOR f = XMVector3Normalize(XMVectorSet(target.x - m_camPos.x, target.y - m_camPos.y, target.z - m_camPos.z, 0));
        XMStoreFloat3(&m_camForward, f);
    }
}

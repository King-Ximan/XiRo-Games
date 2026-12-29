// © 2026 King Ximan. All rights reserved.
// XiWorld 1.43 - four-legged movement that looks alive (Xi, Dec 29): XiRo Perro, Destiny's jaguar and the range
// animals walk, trot and run like real animals. Legs bend at real joints (shoulder, elbow, wrist in front; hip,
// knee, hock behind, the hock bending backward), each paw stays planted on the ground while it carries weight and
// swings forward in an arc, the gait blends from walk to trot to gallop with speed, the spine flexes when running,
// the head stays steady, the tail follows with a little lag, and a standing animal breathes and shifts its weight.
//
// This file is plain maths with no Windows or Direct3D in it (tested on its own: tools/quadruped-test). Each frame
// the game gives the rig where the animal's body is and which way it faces; the rig works out its feet and joints
// and returns a list of shapes (limbs, rounded body parts, boxes) in world space for the renderer to draw.
#pragma once
#include <cmath>
#include <vector>

namespace XiWorld
{
namespace Quad
{
    struct V3
    {
        float x = 0, y = 0, z = 0;
        V3() = default;
        V3(float ax, float ay, float az) : x(ax), y(ay), z(az) {}
        V3 operator+(V3 o) const { return { x + o.x, y + o.y, z + o.z }; }
        V3 operator-(V3 o) const { return { x - o.x, y - o.y, z - o.z }; }
        V3 operator*(float s) const { return { x * s, y * s, z * s }; }
        V3& operator+=(V3 o) { x += o.x; y += o.y; z += o.z; return *this; }
    };
    inline float Dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
    inline V3 Cross(V3 a, V3 b) { return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x }; }
    inline float Len(V3 a) { return std::sqrt(Dot(a, a)); }
    inline V3 Norm(V3 a, V3 fallback = V3(0, 1, 0)) { float l = Len(a); return l > 1e-6f ? a * (1.0f / l) : fallback; }
    inline V3 Lerp(V3 a, V3 b, float t) { return a + (b - a) * t; }

    enum class Species { Jaguar = 0, Perro, Lion, Lioness, Tiger, Deer, Bear, Count };

    // Colour slots in Params::palette.
    enum Colour { Coat = 0, Light, Dark, Accent, Metal, Joint, ColourCount };

    struct Shape
    {
        enum Kind { Limb = 0, Blob, Box } kind = Limb;
        V3 a, b;                 // Limb: a round limb from a to b
        float radius = 0.05f;
        V3 centre, ax, ay, az;   // Blob (ellipsoid) and Box: centre and half-size axes
        int colour = Coat;
        float emissive = 0.0f;
    };

    // A position and its axes, for hanging extra detail (spots, a face) on the body or the head.
    struct Frame { V3 pos, right{ 1, 0, 0 }, up{ 0, 1, 0 }, fwd{ 0, 0, 1 }; };

    struct Params
    {
        float shoulderH = 0.55f, hipH = 0.55f;     // joint heights above the ground, standing
        float halfLength = 0.42f;                  // hip to shoulder, halved
        float halfWidth = 0.13f;                   // legs out from the spine
        float upperArm = 0.22f, foreArm = 0.24f, pawF = 0.09f;   // front leg
        float thigh = 0.24f, shin = 0.24f, meta = 0.14f;         // hind leg (meta: hock to paw)
        float limbF = 0.055f, limbH = 0.065f;      // limb radii
        float chestR = 0.22f, hipR = 0.20f, bellyDrop = 0.0f;    // body
        float neckLen = 0.22f, neckUp = 0.9f;      // neck from the chest, up-and-forward slope
        V3    headSize{ 0.15f, 0.13f, 0.17f };
        int   tailSegs = 6;
        float tailLen = 0.75f, tailR = 0.04f, tailLift = -0.2f, tailStiff = 9.0f;
        float stepHeight = 0.08f;
        float flex = 1.0f;                          // spine flex when galloping (0 for a stiff robot body)
        bool  robot = false;                        // Perro: boxes, metal limbs, glowing joints
        float palette[ColourCount][3] = { { 0.9f, 0.7f, 0.3f }, { 0.95f, 0.9f, 0.8f }, { 0.15f, 0.1f, 0.08f },
                                          { 0.8f, 0.6f, 0.2f }, { 0.6f, 0.62f, 0.66f }, { 0.25f, 0.27f, 0.3f } };
    };

    Params SpeciesParams(Species s, float scale = 1.0f);

    class Rig
    {
    public:
        enum { LF = 0, RF, LH, RH, LegCount };

        void Setup(Species s, float scale = 1.0f) { Setup(SpeciesParams(s, scale)); m_species = s; }
        void Setup(Params const& p);
        Params const& P() const { return m_p; }
        Species Kind() const { return m_species; }

        // Puts the animal standing still at rootPos (the ground under its middle), facing yaw.
        // The game's forward direction for a yaw is (sin yaw, 0, -cos yaw).
        void Reset(V3 rootPos, float yaw);
        // Each frame: where the body is now and which way it faces. Speed and turning come from the change.
        void Update(float dt, V3 rootPos, float yaw, float time);

        // The animal as shapes in world space, rebuilt by Update. far = true gives fewer shapes (far away).
        std::vector<Shape> const& Shapes() const { return m_shapes; }
        Frame Torso() const { return m_torso; }
        Frame Head() const { return m_head; }

        // For tests and the debug readout.
        float Speed() const { return m_speed; }
        float Weight(int gait) const { return m_w[gait]; }   // 0 walk, 1 trot, 2 gallop
        V3    Foot(int leg) const { return m_leg[leg].foot; }
        bool  Planted(int leg) const { return !m_leg[leg].swinging; }
        V3    Knee(int leg) const { return m_leg[leg].mid; }      // elbow (front) or knee (hind)
        V3    Ankle(int leg) const { return m_leg[leg].low; }     // wrist (front) or hock (hind)
        V3    Root(int leg) const { return m_leg[leg].root; }     // shoulder or hip
        V3    Forward() const { return m_fwd; }
        bool  Ready() const { return m_ready; }
        bool  isFar = false;   // far away: fewer shapes

    private:
        struct Leg
        {
            V3 foot, from, to, root, mid, low;
            bool swinging = false;
            float t = 0.0f, dur = 0.2f;
            float curl = 0.0f;               // paw folding during a swing, 0..1
        };
        V3 Home(int leg) const;              // where this paw rests under the body
        void StartSwing(int leg, V3 to, float dur);
        void Solve(int leg, V3 root);
        void Build(float time);

        Params m_p;
        Species m_species = Species::Jaguar;
        bool  m_ready = false;
        V3    m_root, m_fwd{ 0, 0, -1 }, m_right{ 1, 0, 0 }, m_vel;
        float m_yaw = 0.0f, m_speed = 0.0f, m_turn = 0.0f, m_phase = 0.0f, m_freq = 1.0f, m_duty = 0.65f;
        float m_w[3] = { 1, 0, 0 };
        float m_offset[LegCount] = { 0.25f, 0.75f, 0.0f, 0.5f };
        float m_prevLegPhase[LegCount] = {};
        float m_idleTimer = 0.0f, m_bodyY = 0.0f, m_bodyYVel = 0.0f, m_headY = 0.0f, m_roll = 0.0f, m_pitch = 0.0f;
        float m_headYaw = 0.0f, m_time = 0.0f, m_flex = 0.0f;
        Leg   m_leg[LegCount];
        std::vector<V3> m_tail, m_tailVel;
        Frame m_torso, m_head;
        std::vector<Shape> m_shapes;
    };
}
}

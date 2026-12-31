// © 2026 King Ximan. All rights reserved.
// XiWorld 1.43 - four-legged movement (see Quadruped.h). No Windows headers: this file also builds on its own for
// tools/quadruped-test, which walks, trots, gallops and turns each animal and checks the paws never slide.
// Built without the precompiled header (see the project files), so it needs nothing from Windows.
#include "Quadruped.h"
#include <algorithm>

namespace XiWorld
{
namespace Quad
{
    namespace
    {
        constexpr float Pi = 3.14159265f;
        float Clamp01(float v) { return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v); }
        float Smooth(float t) { t = Clamp01(t); return t * t * (3.0f - 2.0f * t); }
        float Frac(float v) { return v - std::floor(v); }
        float WrapPi(float a) { while (a > Pi) a -= 2.0f * Pi; while (a < -Pi) a += 2.0f * Pi; return a; }
        // Phase offsets lerp the short way round the cycle.
        float LerpPhase(float a, float b, float t) { float d = b - a; d -= std::floor(d + 0.5f); return Frac(a + d * t); }
        void SetColour(Params& p, int slot, float r, float g, float b) { p.palette[slot][0] = r; p.palette[slot][1] = g; p.palette[slot][2] = b; }

        // Gaits: when each paw starts carrying weight in the cycle [LF, RF, LH, RH], and how long it stays down.
        const float WalkOffsets[4]   = { 0.25f, 0.75f, 0.00f, 0.50f };   // lateral-sequence walk: LH, LF, RH, RF
        const float TrotOffsets[4]   = { 0.00f, 0.50f, 0.50f, 0.00f };   // diagonal pairs
        const float GallopOffsets[4] = { 0.50f, 0.60f, 0.00f, 0.10f };   // hind pair, then fore pair
        const float Duty[3] = { 0.68f, 0.50f, 0.36f };

        // Two-bone reach: from root toward target with lengths a and b, bending toward pole.
        V3 Bend(V3 root, V3 target, float a, float b, V3 pole)
        {
            V3 d = target - root;
            float len = Len(d);
            float minL = std::fabs(a - b) + 1e-3f, maxL = a + b - 1e-3f;
            float dl = std::min(std::max(len, minL), maxL);
            V3 dir = Norm(d, V3(0, -1, 0));
            float along = (a * a - b * b + dl * dl) / (2.0f * dl);
            float h = std::sqrt(std::max(0.0f, a * a - along * along));
            V3 side = pole - dir * Dot(pole, dir);
            side = Norm(side, Cross(dir, V3(1, 0, 0)));
            return root + dir * along + side * h;
        }
    }

    Params SpeciesParams(Species s, float k)
    {
        Params p;
        switch (s)
        {
        case Species::Jaguar:   // Destiny's jaguar: a long, low, heavy-set cat
            p.shoulderH = 0.50f; p.hipH = 0.52f; p.halfLength = 0.42f; p.halfWidth = 0.12f;
            p.upperArm = 0.21f; p.foreArm = 0.22f; p.pawF = 0.08f; p.thigh = 0.24f; p.shin = 0.23f; p.meta = 0.13f;
            p.limbF = 0.06f; p.limbH = 0.07f; p.chestR = 0.23f; p.hipR = 0.21f;
            p.neckLen = 0.22f; p.neckUp = 0.55f; p.headSize = V3(0.0f, 0.0f, 0.0f);   // the face is hung on Head()
            p.tailSegs = 7; p.tailLen = 0.8f; p.tailR = 0.045f; p.tailLift = -0.15f; p.tailStiff = 7.0f;
            p.stepHeight = 0.07f; p.flex = 1.0f;
            SetColour(p, Coat, 0.96f, 0.72f, 0.33f); SetColour(p, Light, 0.97f, 0.91f, 0.78f);
            SetColour(p, Dark, 0.16f, 0.10f, 0.06f); SetColour(p, Accent, 0.80f, 0.60f, 0.18f);
            break;
        case Species::Perro:   // XiRo Perro: Xi's four-legged farm robot. Boxy body, metal legs, glowing joints.
            p.shoulderH = 0.46f; p.hipH = 0.46f; p.halfLength = 0.33f; p.halfWidth = 0.15f;
            p.upperArm = 0.21f; p.foreArm = 0.21f; p.pawF = 0.05f; p.thigh = 0.21f; p.shin = 0.21f; p.meta = 0.06f;
            p.limbF = 0.04f; p.limbH = 0.045f; p.chestR = 0.17f; p.hipR = 0.17f;
            p.neckLen = 0.12f; p.neckUp = 0.6f; p.headSize = V3(0.10f, 0.08f, 0.13f);
            p.tailSegs = 0; p.stepHeight = 0.09f; p.flex = 0.0f; p.robot = true;
            SetColour(p, Coat, 0.88f, 0.90f, 0.93f); SetColour(p, Light, 0.10f, 0.12f, 0.15f);
            SetColour(p, Dark, 0.08f, 0.09f, 0.10f); SetColour(p, Accent, 0.10f, 0.85f, 1.0f);
            SetColour(p, Metal, 0.55f, 0.58f, 0.62f); SetColour(p, Joint, 0.20f, 0.22f, 0.25f);
            break;
        case Species::Lion: case Species::Lioness: case Species::Tiger:
            p.shoulderH = 0.72f; p.hipH = 0.70f; p.halfLength = 0.52f; p.halfWidth = 0.16f;
            p.upperArm = 0.30f; p.foreArm = 0.32f; p.pawF = 0.10f; p.thigh = 0.33f; p.shin = 0.31f; p.meta = 0.17f;
            p.limbF = 0.075f; p.limbH = 0.085f; p.chestR = 0.30f; p.hipR = 0.26f;
            p.neckLen = 0.28f; p.neckUp = 0.6f; p.headSize = V3(0.20f, 0.19f, 0.23f);
            p.tailSegs = 7; p.tailLen = 0.9f; p.tailR = 0.04f; p.tailLift = -0.35f; p.tailStiff = 8.0f;
            p.stepHeight = 0.09f;
            if (s == Species::Tiger) { SetColour(p, Coat, 1.0f, 0.55f, 0.15f); SetColour(p, Dark, 0.1f, 0.06f, 0.04f); }
            else { SetColour(p, Coat, 0.86f, 0.66f, 0.36f); SetColour(p, Dark, 0.45f, 0.28f, 0.12f); }
            SetColour(p, Light, 0.95f, 0.88f, 0.72f); SetColour(p, Accent, 0.9f, 0.55f, 0.15f);
            break;
        case Species::Deer:   // tall and light, long thin legs
            p.shoulderH = 0.95f; p.hipH = 0.98f; p.halfLength = 0.45f; p.halfWidth = 0.13f;
            p.upperArm = 0.36f; p.foreArm = 0.40f; p.pawF = 0.17f; p.thigh = 0.40f; p.shin = 0.42f; p.meta = 0.30f;
            p.limbF = 0.04f; p.limbH = 0.05f; p.chestR = 0.24f; p.hipR = 0.22f;
            p.neckLen = 0.42f; p.neckUp = 1.6f; p.headSize = V3(0.11f, 0.11f, 0.20f);
            p.tailSegs = 2; p.tailLen = 0.15f; p.tailR = 0.05f; p.tailLift = 0.6f; p.tailStiff = 14.0f;
            p.stepHeight = 0.12f;
            SetColour(p, Coat, 0.62f, 0.42f, 0.24f); SetColour(p, Light, 0.92f, 0.86f, 0.76f); SetColour(p, Dark, 0.18f, 0.12f, 0.08f);
            break;
        case Species::Bear:   // heavy, walks on flat feet, rolling gait
            p.shoulderH = 0.78f; p.hipH = 0.74f; p.halfLength = 0.50f; p.halfWidth = 0.22f;
            p.upperArm = 0.34f; p.foreArm = 0.33f; p.pawF = 0.08f; p.thigh = 0.36f; p.shin = 0.30f; p.meta = 0.10f;
            p.limbF = 0.12f; p.limbH = 0.13f; p.chestR = 0.40f; p.hipR = 0.38f;
            p.neckLen = 0.25f; p.neckUp = 0.3f; p.headSize = V3(0.22f, 0.21f, 0.26f);
            p.tailSegs = 0; p.stepHeight = 0.08f; p.flex = 0.6f;
            SetColour(p, Coat, 0.36f, 0.24f, 0.15f); SetColour(p, Light, 0.50f, 0.36f, 0.24f); SetColour(p, Dark, 0.12f, 0.08f, 0.06f);
            break;
        default: break;
        }
        // Standing heights from the leg lengths, so every leg stands with a natural bend (never locked straight).
        p.shoulderH = 0.84f * (p.upperArm + p.foreArm + p.pawF);
        p.hipH = 0.80f * (p.thigh + p.shin + p.meta);
        if (k != 1.0f)
        {
            float* lengths[] = { &p.shoulderH, &p.hipH, &p.halfLength, &p.halfWidth, &p.upperArm, &p.foreArm, &p.pawF, &p.thigh,
                                 &p.shin, &p.meta, &p.limbF, &p.limbH, &p.chestR, &p.hipR, &p.neckLen, &p.tailLen, &p.tailR, &p.stepHeight };
            for (float* v : lengths) *v *= k;
            p.headSize = p.headSize * k;
        }
        return p;
    }

    void Rig::Setup(Params const& p)
    {
        m_p = p;
        m_ready = false;
        m_tail.assign(static_cast<size_t>(std::max(0, p.tailSegs)) + (p.tailSegs > 0 ? 1 : 0), V3());
        m_tailVel.assign(m_tail.size(), V3());
    }

    V3 Rig::Home(int leg) const
    {
        bool front = leg == LF || leg == RF;
        float side = (leg == LF || leg == LH) ? -1.0f : 1.0f;   // left paws on the animal's left (-right)
        float along = front ? m_p.halfLength * 0.98f : -m_p.halfLength * 1.02f;
        V3 h = m_root + m_fwd * along + m_right * (side * m_p.halfWidth * 1.05f);
        h.y = m_root.y;
        return h;
    }

    void Rig::Reset(V3 rootPos, float yaw)
    {
        m_root = rootPos;
        m_yaw = yaw;
        m_fwd = V3(std::sin(yaw), 0.0f, -std::cos(yaw));
        m_right = V3(std::cos(yaw), 0.0f, std::sin(yaw));
        m_vel = V3();
        m_speed = m_turn = 0.0f;
        m_phase = 0.0f;
        for (int i = 0; i < LegCount; ++i)
        {
            m_leg[i] = Leg();
            m_leg[i].foot = Home(i);
            m_offset[i] = WalkOffsets[i];
            m_prevLegPhase[i] = Frac(-m_offset[i]);
        }
        m_bodyY = m_headY = 0.0f;
        m_bodyYVel = 0.0f;
        V3 tailBase = rootPos + m_fwd * (-m_p.halfLength - m_p.hipR * 0.6f) + V3(0, m_p.hipH + m_p.hipR * 0.3f, 0);
        for (size_t i = 0; i < m_tail.size(); ++i)
        {
            m_tail[i] = tailBase + (m_fwd * -1.0f) * (m_p.tailLen * i / std::max<size_t>(1, m_tail.size() - 1));
            m_tailVel[i] = V3();
        }
        m_ready = true;
        Build(0.0f);
    }

    void Rig::StartSwing(int leg, V3 to, float dur)
    {
        Leg& l = m_leg[leg];
        l.swinging = true;
        l.from = l.foot;
        l.to = to;
        l.t = 0.0f;
        l.dur = std::max(0.08f, dur);
    }

    void Rig::Update(float dt, V3 rootPos, float yaw, float time)
    {
        if (!m_ready) Reset(rootPos, yaw);
        dt = std::min(std::max(dt, 0.0f), 0.1f);
        m_time = time;
        if (dt <= 0.0f) { Build(time); return; }

        // How fast the body moves and turns, smoothed so a stop or a start never snaps.
        V3 move = rootPos - m_root;
        move.y = 0.0f;
        V3 vel = move * (1.0f / dt);
        if (Len(vel) > 30.0f) { Reset(rootPos, yaw); return; }   // a teleport (respawn, entering a place): stand there
        float turn = WrapPi(yaw - m_yaw) / dt;
        float k = 1.0f - std::exp(-dt * 8.0f);
        m_vel = Lerp(m_vel, vel, k);
        m_turn += (turn - m_turn) * k;
        m_root = rootPos;
        m_yaw = yaw;
        m_fwd = V3(std::sin(yaw), 0.0f, -std::cos(yaw));
        m_right = V3(std::cos(yaw), 0.0f, std::sin(yaw));
        m_speed = Len(m_vel);

        // Pick the gait by speed for the animal's size (a big cat trots where a small one still walks).
        float legH = 0.5f * (m_p.shoulderH + m_p.hipH);
        float vn = m_speed / std::sqrt(9.81f * legH);   // Froude-style speed
        float trot = Smooth((vn - 0.35f) / 0.25f);
        float gallop = Smooth((vn - 1.05f) / 0.35f);
        if (m_p.robot) gallop *= 0.0f;                   // Perro trots fast rather than gallops
        float want[3] = { (1.0f - trot), trot * (1.0f - gallop), gallop };
        for (int g = 0; g < 3; ++g) m_w[g] += (want[g] - m_w[g]) * (1.0f - std::exp(-dt * 4.0f));
        float wsum = m_w[0] + m_w[1] + m_w[2];
        for (float& w : m_w) w /= std::max(1e-4f, wsum);
        for (int i = 0; i < LegCount; ++i)
        {
            float a = LerpPhase(WalkOffsets[i], TrotOffsets[i], m_w[1] + m_w[2]);
            m_offset[i] = LerpPhase(a, GallopOffsets[i], m_w[2] / std::max(1e-4f, m_w[1] + m_w[2]) * Clamp01((m_w[1] + m_w[2]) * 2.0f));
        }
        m_duty = Duty[0] * m_w[0] + Duty[1] * m_w[1] + Duty[2] * m_w[2];

        // Strides get longer and quicker with speed.
        float baseFreq = 0.85f * std::sqrt(0.55f / legH);
        m_freq = baseFreq * (0.75f + 0.55f * std::min(vn, 3.0f));
        bool moving = m_speed > 0.08f * std::sqrt(legH / 0.55f) || std::fabs(m_turn) > 0.6f;
        float reachF = std::sqrt(std::max(0.01f, std::pow(0.97f * (m_p.upperArm + m_p.foreArm + m_p.pawF), 2.0f) - m_p.shoulderH * m_p.shoulderH));
        float reachH = std::sqrt(std::max(0.01f, std::pow(0.97f * (m_p.thigh + m_p.shin + m_p.meta), 2.0f) - m_p.hipH * m_p.hipH));
        float reach = std::min(reachF, reachH);   // how far a paw can sit ahead of or behind its resting spot

        if (moving)
        {
            m_idleTimer = 0.0f;
            float turnSpeed = std::fabs(m_turn) * m_p.halfLength;   // turning on the spot still needs steps
            float cycleSpeed = std::max(m_speed, turnSpeed);
            m_freq = baseFreq * (0.75f + 0.55f * std::min(cycleSpeed / std::sqrt(9.81f * legH), 3.0f));
            // Quicker steps rather than longer ones once a stride would be longer than the legs allow.
            m_freq = std::max(m_freq, cycleSpeed * m_duty / (1.4f * reach));
            m_phase = Frac(m_phase + m_freq * dt);
            for (int i = 0; i < LegCount; ++i)
            {
                float lp = Frac(m_phase - m_offset[i]);
                bool wasStance = m_prevLegPhase[i] < m_duty;
                bool nowSwing = lp >= m_duty;
                m_prevLegPhase[i] = lp;
                if (m_leg[i].swinging || !(wasStance && nowSwing)) continue;
                // Lift off: aim to land ahead of the resting spot by half the ground the body covers while it's down.
                float swingTime = (1.0f - m_duty) / m_freq;
                float stanceTime = m_duty / m_freq;
                V3 ahead = m_vel * (swingTime + stanceTime * 0.5f);
                float al = Len(ahead);
                if (al > reach * 0.7f) ahead = ahead * (reach * 0.7f / al);
                StartSwing(i, Home(i) + ahead, swingTime);
            }
        }
        else
        {
            // Standing: a paw that's out of place takes one quick step home, one paw at a time, hind first.
            m_idleTimer += dt;
            bool anySwing = false;
            for (auto const& l : m_leg) anySwing = anySwing || l.swinging;
            if (!anySwing)
            {
                static const int order[4] = { LH, LF, RH, RF };
                float worst = 0.0f; int pick = -1;
                for (int o = 0; o < LegCount; ++o)
                {
                    int i = order[o];
                    V3 e = Home(i) - m_leg[i].foot; e.y = 0.0f;
                    float err = Len(e);
                    if (err > 0.10f * legH && err > worst + 0.02f) { worst = err; pick = i; }
                }
                if (pick >= 0) StartSwing(pick, Home(pick), 0.22f * std::sqrt(legH / 0.55f));
            }
            for (int i = 0; i < LegCount; ++i) m_prevLegPhase[i] = Frac(m_phase - m_offset[i]);
        }

        // Move the paws: planted paws stay exactly where they are; swinging paws arc forward.
        for (int i = 0; i < LegCount; ++i)
        {
            Leg& l = m_leg[i];
            if (l.swinging)
            {
                // Keep steering the landing spot while the body keeps moving.
                if (moving)
                {
                    float swingLeft = (1.0f - l.t) * l.dur;
                    float stanceTime = m_duty / std::max(0.1f, m_freq);
                    V3 ahead = m_vel * (swingLeft + stanceTime * 0.5f);
                    float al = Len(ahead);
                    if (al > reach * 0.7f) ahead = ahead * (reach * 0.7f / al);
                    l.to = Lerp(l.to, Home(i) + ahead, 1.0f - std::exp(-dt * 10.0f));
                }
                l.t = std::min(1.0f, l.t + dt / l.dur);
                float s = Smooth(l.t);
                V3 p = Lerp(l.from, l.to, s);
                float lift = m_p.stepHeight * (0.7f + 0.6f * std::min(1.0f, m_speed / 3.0f));
                p.y = m_root.y + lift * std::sin(Pi * l.t);
                l.foot = p;
                l.curl = std::sin(Pi * l.t);
                if (l.t >= 1.0f) { l.swinging = false; l.foot = l.to; l.foot.y = m_root.y; l.curl = 0.0f; }
            }
            else
            {
                l.curl = 0.0f;
                // A planted paw only lets go if the body has gone too far from it (a sudden stop or a hard turn).
                V3 e = l.foot - Home(i); e.y = 0.0f;
                if (Len(e) > reach * 1.05f) StartSwing(i, Home(i), 0.18f);
            }
        }

        // Body bob, pitch, roll and spine flex.
        float cyc = 2.0f * Pi * m_phase;
        float bobAmp = legH * (0.012f * m_w[0] + 0.03f * m_w[1] + 0.05f * m_w[2]) * std::min(1.0f, m_speed * 2.0f);
        float bobTarget = -bobAmp * std::cos(2.0f * cyc) * (1.0f - m_w[2]) - bobAmp * std::cos(cyc) * m_w[2];
        // A spring under the body, so landings settle softly instead of snapping.
        float acc = (bobTarget - m_bodyY) * 120.0f - m_bodyYVel * 18.0f;
        m_bodyYVel += acc * dt;
        m_bodyY += m_bodyYVel * dt;
        float frontY = 0.5f * (m_leg[LF].foot.y + m_leg[RF].foot.y), hindY = 0.5f * (m_leg[LH].foot.y + m_leg[RH].foot.y);
        float pitchTarget = std::atan2(frontY - hindY, 2.0f * m_p.halfLength) * 0.5f
                          + 0.06f * std::sin(cyc) * m_w[2] * m_p.flex;
        m_pitch += (pitchTarget - m_pitch) * (1.0f - std::exp(-dt * 10.0f));
        float rollTarget = -m_turn * std::min(m_speed, 4.0f) * 0.035f + 0.03f * std::sin(cyc) * m_w[0] * std::min(1.0f, m_speed);
        m_roll += (rollTarget - m_roll) * (1.0f - std::exp(-dt * 6.0f));
        m_flex = std::sin(cyc + 0.6f) * m_w[2] * m_p.flex;
        m_headYaw += (std::max(-0.5f, std::min(0.5f, m_turn * 0.25f)) - m_headYaw) * (1.0f - std::exp(-dt * 6.0f));
        // The head rides on the body but the neck soaks up most of the bob.
        m_headY += (m_bodyY * 0.3f - m_headY) * (1.0f - std::exp(-dt * 12.0f));

        Build(time);

        // Tail: each point follows the one before with a springy lag, and swings a little with the stride.
        if (m_tail.size() >= 2)
        {
            V3 base = m_torso.pos + m_torso.fwd * (-m_p.halfLength - m_p.hipR * 0.55f) + m_torso.up * (m_p.hipR * 0.35f);
            m_tail[0] = base;
            float seg = m_p.tailLen / static_cast<float>(m_tail.size() - 1);
            float sway = (0.35f * std::sin(time * 1.7f) * (1.0f - std::min(1.0f, m_speed)) + 0.25f * std::sin(cyc) * std::min(1.0f, m_speed));
            for (size_t i = 1; i < m_tail.size(); ++i)
            {
                float u = static_cast<float>(i) / static_cast<float>(m_tail.size() - 1);
                V3 restDir = Norm(m_torso.fwd * -1.0f + m_torso.up * (m_p.tailLift + 0.6f * u * u * (m_p.tailLift < 0 ? -0.5f : 0.5f))
                                  + m_torso.right * (sway * u));
                V3 target = m_tail[i - 1] + restDir * seg;
                V3 a = (target - m_tail[i]) * (m_p.tailStiff * m_p.tailStiff) - m_tailVel[i] * (2.0f * m_p.tailStiff * 0.7f);
                m_tailVel[i] += a * dt;
                m_tail[i] += m_tailVel[i] * dt;
                // Keep each segment its own length.
                m_tail[i] = m_tail[i - 1] + Norm(m_tail[i] - m_tail[i - 1], restDir) * seg;
                if (m_tail[i].y < m_root.y + m_p.tailR) m_tail[i].y = m_root.y + m_p.tailR;
            }
            for (size_t i = 1; i < m_tail.size(); ++i)
            {
                Shape s; s.kind = Shape::Limb; s.a = m_tail[i - 1]; s.b = m_tail[i];
                float u = static_cast<float>(i) / static_cast<float>(m_tail.size() - 1);
                s.radius = m_p.tailR * (1.0f - 0.35f * u);
                s.colour = (i + 1 == m_tail.size() && m_species != Species::Deer) ? Dark : (m_species == Species::Deer ? Light : Coat);
                m_shapes.push_back(s);
                if (!isFar) { Shape j; j.kind = Shape::Blob; j.centre = m_tail[i]; j.ax = V3(1, 0, 0) * s.radius; j.ay = V3(0, 1, 0) * s.radius; j.az = V3(0, 0, 1) * s.radius; j.colour = s.colour; m_shapes.push_back(j); }
            }
        }
    }

    void Rig::Solve(int leg, V3 root)
    {
        Leg& l = m_leg[leg];
        bool front = leg == LF || leg == RF;
        l.root = root;
        V3 up(0, 1, 0);
        if (front)
        {
            // Wrist above the paw; the paw flicks back as it lifts. The elbow points backward.
            float c = 1.1f * l.curl;
            l.low = l.foot + up * (m_p.pawF * std::cos(c)) + m_fwd * (-m_p.pawF * std::sin(c));
            l.mid = Bend(root, l.low, m_p.upperArm, m_p.foreArm, m_fwd * -1.0f + up * -0.2f);
        }
        else
        {
            // Hock behind and above the paw (it bends backward); the knee points forward.
            float a = (m_p.robot ? 0.15f : 0.42f) + 0.7f * l.curl;
            l.low = l.foot + up * (m_p.meta * std::cos(a)) + m_fwd * (-m_p.meta * std::sin(a));
            l.mid = Bend(root, l.low, m_p.thigh, m_p.shin, m_fwd + up * -0.2f);
        }
    }

    void Rig::Build(float time)
    {
        m_shapes.clear();
        V3 up(0, 1, 0);
        float breathe = 1.0f + 0.018f * std::sin(time * 1.9f) * (1.0f - std::min(1.0f, m_speed));
        // The spine: rolled and pitched with the gait, shortened at the gather of a gallop.
        float cr = std::cos(m_roll), sr = std::sin(m_roll);
        V3 rightR = m_right * cr + up * sr;
        V3 upR = up * cr - m_right * sr;
        float cp = std::cos(m_pitch), sp = std::sin(m_pitch);
        V3 fwdP = m_fwd * cp + upR * sp;
        V3 upP = upR * cp - m_fwd * sp;
        float halfL = m_p.halfLength * (1.0f - 0.07f * m_flex);
        float bodyH = 0.5f * (m_p.shoulderH + m_p.hipH) + m_bodyY;
        V3 mid = m_root + up * bodyH;
        V3 chest = mid + fwdP * halfL + upP * (0.5f * (m_p.shoulderH - m_p.hipH));
        V3 pelvis = mid - fwdP * halfL - upP * (0.5f * (m_p.shoulderH - m_p.hipH));
        mid = mid + upP * (0.04f * m_flex * m_p.halfLength);
        m_torso.pos = mid; m_torso.fwd = fwdP; m_torso.up = upP; m_torso.right = Cross(fwdP, upP);

        // Legs hang from the shoulders and hips.
        for (int i = 0; i < LegCount; ++i)
        {
            bool front = i == LF || i == RF;
            float side = (i == LF || i == LH) ? -1.0f : 1.0f;
            V3 root = (front ? chest : pelvis) + rightR * (side * m_p.halfWidth) + upP * (front ? 0.0f : 0.0f);
            Solve(i, root);
        }

        auto blob = [&](V3 c, V3 ax, V3 ay, V3 az, int colour, float emissive = 0.0f, Shape::Kind kind = Shape::Blob)
        {
            Shape s; s.kind = kind; s.centre = c; s.ax = ax; s.ay = ay; s.az = az; s.colour = colour; s.emissive = emissive;
            m_shapes.push_back(s);
        };
        auto limb = [&](V3 a, V3 b, float r, int colour, float emissive = 0.0f)
        {
            Shape s; s.kind = Shape::Limb; s.a = a; s.b = b; s.radius = r; s.colour = colour; s.emissive = emissive;
            m_shapes.push_back(s);
        };
        V3 right = m_torso.right;

        if (m_p.robot)
        {
            // Perro: a white armoured body on a dark chassis, light strips down the sides, a sensor head.
            V3 c = mid;
            blob(c, right * (m_p.halfWidth + 0.05f), upP * (m_p.chestR * 0.75f * breathe), fwdP * (m_p.halfLength + 0.10f), Coat, 0.0f, Shape::Box);
            blob(c - upP * (m_p.chestR * 0.55f), right * (m_p.halfWidth * 0.8f), upP * (m_p.chestR * 0.25f), fwdP * (m_p.halfLength * 0.9f), Light, 0.0f, Shape::Box);
            for (int side = -1; side <= 1; side += 2)
                blob(c + right * (side * (m_p.halfWidth + 0.052f)), right * 0.004f, upP * 0.012f, fwdP * (m_p.halfLength * 0.8f), Accent, 1.4f, Shape::Box);
            V3 neck = chest + fwdP * 0.10f + upP * (m_p.chestR * 0.5f);
            V3 headC = neck + Norm(fwdP + upP * m_p.neckUp) * m_p.neckLen + up * m_headY;
            float hy = m_headYaw;
            V3 hf = Norm(fwdP * std::cos(hy) + right * std::sin(hy));
            V3 hr = Cross(hf, upP);
            m_head.pos = headC; m_head.fwd = hf; m_head.up = upP; m_head.right = hr;
            limb(chest + upP * (m_p.chestR * 0.3f), headC, 0.035f, Joint);
            blob(headC, hr * m_p.headSize.x, upP * m_p.headSize.y, hf * m_p.headSize.z, Coat, 0.0f, Shape::Box);
            blob(headC + hf * (m_p.headSize.z * 0.98f), hr * (m_p.headSize.x * 0.8f), upP * (m_p.headSize.y * 0.35f), hf * 0.01f, Accent, 2.0f, Shape::Box);   // visor
            for (int side = -1; side <= 1; side += 2)
                blob(headC + hr * (side * m_p.headSize.x * 0.6f) + upP * m_p.headSize.y * 1.05f, hr * 0.012f, upP * 0.04f, hf * 0.012f, Metal);   // antennae
        }
        else
        {
            // A furred body: haunch, ribcage and chest blend into one shape; the belly hangs a little.
            blob(pelvis + upP * 0.01f, right * (m_p.hipR * 0.95f), upP * (m_p.hipR * breathe), fwdP * (m_p.hipR * 1.15f), Coat);
            blob(mid, right * (m_p.chestR * 0.92f), upP * (m_p.chestR * 0.95f * breathe), fwdP * (halfL * 0.95f), Coat);
            blob(chest, right * (m_p.chestR * 0.95f), upP * (m_p.chestR * 1.02f * breathe), fwdP * (m_p.chestR * 1.1f), Coat);
            blob(chest + fwdP * (m_p.chestR * 0.45f) - upP * (m_p.chestR * 0.25f), right * (m_p.chestR * 0.6f), upP * (m_p.chestR * 0.7f), fwdP * (m_p.chestR * 0.6f), Light);
            blob(mid - upP * (m_p.chestR * 0.35f), right * (m_p.chestR * 0.75f), upP * (m_p.chestR * 0.6f), fwdP * (halfL * 0.85f), Light);
            // Neck and head: the neck leans up and forward; the head turns a little into turns and stays steady.
            V3 neckBase = chest + fwdP * (m_p.chestR * 0.6f) + upP * (m_p.chestR * 0.45f);
            V3 neckDir = Norm(fwdP + upP * m_p.neckUp);
            V3 headC = neckBase + neckDir * m_p.neckLen + up * (m_headY - m_bodyY * 0.7f);
            float hy = m_headYaw;
            V3 hf = Norm(fwdP * std::cos(hy) + right * std::sin(hy));
            hf = Norm(hf - up * Dot(hf, up) * 0.6f);
            V3 hr = Norm(Cross(hf, up), right);
            V3 hu = Cross(hr, hf);
            m_head.pos = headC; m_head.fwd = hf; m_head.up = hu; m_head.right = hr;
            float nr = m_p.chestR * 0.55f;
            limb(neckBase, headC, nr, Coat);
            blob(neckBase, right * nr, upP * nr, fwdP * nr, Coat);
            if (m_p.headSize.x > 0.0f)
            {
                blob(headC, hr * m_p.headSize.x, hu * m_p.headSize.y, hf * m_p.headSize.z, Coat);
                blob(headC + hf * (m_p.headSize.z * 0.85f) - hu * (m_p.headSize.y * 0.3f), hr * (m_p.headSize.x * 0.55f),
                     hu * (m_p.headSize.y * 0.45f), hf * (m_p.headSize.z * 0.45f), Light);
                for (int side = -1; side <= 1; side += 2)
                {
                    blob(headC + hr * (side * m_p.headSize.x * 0.55f) + hu * (m_p.headSize.y * 0.9f), hr * (m_p.headSize.x * 0.28f),
                         hu * (m_p.headSize.y * 0.32f), hf * (m_p.headSize.x * 0.12f), Coat);   // ears
                    blob(headC + hr * (side * m_p.headSize.x * 0.42f) + hf * (m_p.headSize.z * 0.62f) + hu * (m_p.headSize.y * 0.18f),
                         hr * 0.022f, hu * 0.022f, hf * 0.015f, Dark);                           // eyes
                }
                if (m_species == Species::Lion)
                    blob(headC - hf * (m_p.headSize.z * 0.35f), hr * (m_p.headSize.x * 1.55f), hu * (m_p.headSize.y * 1.55f), hf * (m_p.headSize.z * 0.9f), Dark);   // mane
                if (m_species == Species::Deer)
                    for (int side = -1; side <= 1; side += 2)
                    {
                        V3 b0 = headC + hr * (side * m_p.headSize.x * 0.4f) + hu * (m_p.headSize.y * 0.8f);
                        V3 b1 = b0 + hu * 0.28f + hr * (side * 0.12f) - hf * 0.06f;
                        limb(b0, b1, 0.014f, Dark);
                        limb(b1 - hu * 0.1f, b1 - hu * 0.1f + hf * 0.12f + hu * 0.06f, 0.011f, Dark);   // antlers
                    }
            }
        }

        // Legs: thick at the top, thinner toward the paw, with rounded joints.
        for (int i = 0; i < LegCount; ++i)
        {
            Leg const& l = m_leg[i];
            bool front = i == LF || i == RF;
            float r = front ? m_p.limbF : m_p.limbH;
            int coat = m_p.robot ? Metal : Coat;
            int jointCol = m_p.robot ? Joint : Coat;
            if (!m_p.robot)
            {
                // The top of the leg is wrapped in the body: a shoulder blade or a thigh muscle.
                V3 top = l.root;
                V3 dir = Norm(l.mid - top);
                blob(Lerp(top, l.mid, 0.35f), right * (r * 1.6f), Norm(Cross(dir, right), upP) * (r * 1.3f), dir * (Len(l.mid - top) * 0.45f), Coat);
            }
            limb(l.root, l.mid, r * 1.05f, coat);
            limb(l.mid, l.low, r * 0.8f, coat);
            limb(l.low, l.foot + V3(0, r * 0.5f, 0), r * 0.62f, m_p.robot ? Dark : coat);
            if (!isFar)
            {
                float jr = r * (m_p.robot ? 1.25f : 0.95f);
                blob(l.mid, right * jr, upP * jr, fwdP * jr, jointCol, m_p.robot ? 0.0f : 0.0f);
                blob(l.low, right * (r * 0.75f), upP * (r * 0.75f), fwdP * (r * 0.75f), jointCol);
                if (m_p.robot)
                {
                    blob(l.root, right * (r * 1.4f), upP * (r * 1.4f), fwdP * (r * 1.4f), Joint);
                    blob(l.root + right * ((i == LF || i == LH) ? -r * 1.3f : r * 1.3f), right * 0.006f, upP * (r * 0.6f), fwdP * (r * 0.6f), Accent, 1.8f, Shape::Box);   // joint light
                }
            }
            // The paw: a soft pad for the animals, a rubber foot for Perro.
            V3 pf = Norm(fwdP - up * Dot(fwdP, up));
            float pr = r * (m_p.robot ? 1.0f : 1.15f);
            blob(l.foot + V3(0, pr * 0.55f, 0) + pf * (pr * 0.35f), right * pr, V3(0, pr * 0.55f, 0), pf * (pr * 1.3f),
                 m_p.robot ? Dark : (m_species == Species::Deer ? Dark : Light));
        }
    }
}
}

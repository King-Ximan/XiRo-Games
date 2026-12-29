// XiRo: Redline - driving physics, computer drivers and contact (see Vehicle.h).
#include "pch.h"
#include "Vehicle.h"

using namespace DirectX;

namespace
{
    constexpr float G = 9.81f;

    // Side force for a slip angle, 0..1 of the grip: rises, peaks, then holds most of it as the tyre
    // slides ('shape' near 1.2 keeps the slide catchable; higher drops off harder).
    float TyreCurve(float alpha, float stiff, float shape = 1.2f)
    {
        return std::sin(shape * std::atan(stiff * alpha));
    }

    // Engine torque, 0..1 of the peak, over the rev range.
    float TorqueCurve(float x)
    {
        if (x < 0.75f) return 0.55f + 0.45f * std::sin(std::min(x / 0.75f, 1.0f) * XM_PIDIV2);
        return 1.0f - 0.72f * (x - 0.75f);
    }

    float Sign(float x) { return x < 0.0f ? -1.0f : 1.0f; }
}

namespace Redline
{
    VehicleSpec const& Spec(VehicleType type)
    {
        static const VehicleSpec bike = {
            L"XiRo Dirt Bike", L"Light and quick to turn, with XiRo in the saddle.",
            245.0f, 95.0f, 0.72f, 0.70f, 0.62f, 0.62f, 0.0011f, 1.18f, 8.0f, 10.0f,
            118.0f, 12500.0f, 1500.0f, { 2.6f, 1.95f, 1.55f, 1.28f, 1.1f, 0.97f }, 6, 6.0f, 0.31f,
            0.40f, 6.0f, 4600.0f, 0.0f, 0.0f, 0.0f, 2.15f, 0.85f, 1.2f, false, true };
        static const VehicleSpec car = {
            L"Redline GT", L"A street car with 560 Nm, rear-wheel drive and real downforce.",
            1320.0f, 1900.0f, 1.25f, 1.40f, 0.48f, 0.58f, 0.00055f, 1.12f, 9.0f, 11.5f,
            560.0f, 8200.0f, 900.0f, { 3.15f, 2.18f, 1.66f, 1.31f, 1.07f, 0.88f }, 6, 3.55f, 0.335f,
            0.62f, 14.0f, 15500.0f, 0.9f, 0.0f, 0.0f, 4.5f, 1.95f, 1.25f, false, false };
        static const VehicleSpec hover = {
            L"XiRo Hover Racer", L"No wheels: thrust, air brakes and a long slide.",
            900.0f, 1100.0f, 1.6f, 1.6f, 0.4f, 0.62f, 0.0007f, 0.98f, 4.0f, 4.8f,
            0.0f, 16000.0f, 4000.0f, { 1, 1, 1, 1, 1, 1 }, 1, 1.0f, 0.4f,
            2.3f, 25.0f, 12500.0f, 0.4f, 17500.0f, 0.55f, 5.0f, 2.4f, 1.1f, true, false };
        switch (type)
        {
        case VehicleType::Bike: return bike;
        case VehicleType::Hover: return hover;
        default: return car;
        }
    }

    void Vehicle::Reset(VehicleType t, XMFLOAT3 p, float h)
    {
        type = t;
        pos = p;
        heading = h;
        vx = vy = yawRate = vSpeedY = 0.0f;
        prevGround = p.y;
        steerAngle = steerInput = 0.0f;
        gear = 1;
        rpm = S().idle;
        shiftTimer = 0.0f;
        reverseHold = 0.0f;
        airborne = false;
        airTime = 0.0f;
        landing = 0.0f;
        up = XMFLOAT3(0, 1, 0);
        roll = pitch = lean = ax = ay = 0.0f;
        hint = -1;
        lap = 0;
        lapTime = lastLap = bestLap = raceTime = 0.0f;
        finished = false;
        finishTime = 0.0f;
        wrongWay = false;
        aiStuck = aiReverse = aiAvoid = 0.0f;
    }

    XMFLOAT3 Vehicle::Velocity() const
    {
        XMFLOAT3 f = Forward(), r = Right();
        return { f.x * vx + r.x * vy, vSpeedY, f.z * vx + r.z * vy };
    }

    void Vehicle::SetVelocity(XMFLOAT3 v)
    {
        XMFLOAT3 f = Forward(), r = Right();
        vx = v.x * f.x + v.z * f.z;
        vy = v.x * r.x + v.z * r.z;
    }

    XMMATRIX Vehicle::World() const
    {
        // Heading, then tilt to the ground under the car, then the body's own roll and pitch.
        XMVECTOR upv = XMVector3Normalize(XMLoadFloat3(&up));
        XMVECTOR f = XMVectorSet(std::sin(heading), 0, std::cos(heading), 0);
        XMVECTOR r = XMVector3Normalize(XMVector3Cross(f, upv));
        f = XMVector3Normalize(XMVector3Cross(upv, r));
        // Rows: local X = left (so +Z forward and +Y up stay right-handed: X = Y x Z).
        XMVECTOR left = XMVectorNegate(r);
        XMMATRIX basis;
        basis.r[0] = XMVectorSetW(left, 0);
        basis.r[1] = XMVectorSetW(upv, 0);
        basis.r[2] = XMVectorSetW(f, 0);
        basis.r[3] = XMVectorSet(pos.x, pos.y, pos.z, 1);
        // Roll positive leans to the right side down (body roll in a left turn, bike lean in a right turn).
        XMMATRIX body = XMMatrixRotationX(pitch) * XMMatrixRotationZ(roll + lean);   // pitch > 0: nose down
        return body * basis;
    }

    void Vehicle::PlaceOnTrack(Track const& track, float atS, float lat)
    {
        XMFLOAT3 p = track.PointAt(atS, lat);
        XMFLOAT3 f, r;
        track.FrameAt(atS, f, r);
        pos = p;
        heading = std::atan2(f.x, f.z);
        vx = vy = yawRate = vSpeedY = 0.0f;
        prevGround = p.y;
        airborne = false;
        hint = -1;
        if (gear < 1) gear = 1;
    }

    void Vehicle::Step(float dt, VehicleInput const& in, Track const& track)
    {
        VehicleSpec const& sp = S();
        float L = sp.a + sp.b;
        throttle = std::clamp(in.throttle, 0.0f, 1.0f);
        brake = std::clamp(in.brake, 0.0f, 1.0f);
        steerInput = std::clamp(in.steer, -1.0f, 1.0f);

        // ---- Gearbox
        if (shiftTimer > 0.0f) shiftTimer -= dt;
        float speedAbs = std::fabs(vx);
        if (!sp.hover)
        {
            if (in.hGear != -100)
            {
                // H-pattern shifter: the lever is the gear.
                int want = std::clamp(in.hGear, -1, sp.gearCount);
                if (want != gear) { gear = want; shiftTimer = 0.12f; }
            }
            else if (autoGears)
            {
                if (gear >= 1 && shiftTimer <= 0.0f)
                {
                    if (rpm > sp.redline * 0.95f && gear < sp.gearCount && throttle > 0.1f) { ++gear; shiftTimer = 0.18f; }
                    else if (rpm < sp.redline * 0.48f && gear > 1) { --gear; shiftTimer = 0.12f; }
                }
            }
            else
            {
                if (in.shiftUp && gear < sp.gearCount) { ++gear; shiftTimer = 0.12f; }
                if (in.shiftDown && gear > -1) { --gear; shiftTimer = 0.12f; }
            }
        }
        // Reverse with an automatic box: hold the brake at a standstill; the throttle goes forward again.
        bool autoBox = autoGears && in.hGear == -100;
        if (autoBox || sp.hover)
        {
            if (gear >= 1 && speedAbs < 0.8f && brake > 0.5f && throttle < 0.1f)
            {
                reverseHold += dt;
                if (reverseHold > 0.35f) { gear = -1; reverseHold = 0.0f; }
            }
            else reverseHold = 0.0f;
            if (gear == -1 && throttle > 0.1f && vx > -1.0f) gear = 1;
        }
        // In reverse on an automatic, the brake pedal drives backwards and the throttle brakes.
        float drivePedal = throttle, brakePedal = brake;
        if (gear == -1 && (autoBox || sp.hover)) { drivePedal = brake; brakePedal = throttle; }

        // ---- Ground
        Contact c = track.Query(pos, hint);
        hint = c.index;
        s = c.s;
        lateral = c.lateral;
        surface = c.grip;
        onRoad = c.onRoad;
        curb = c.curb;
        bumps = c.roughness;
        XMFLOAT3 n = c.normal;
        float groundY = c.height + (sp.hover ? sp.hoverHeight : 0.0f);

        // ---- Steering
        float target = steerInput * sp.maxSteer;
        if (!in.wheel)
        {
            float k = 1.0f / (1.0f + speedAbs * speedAbs * sp.steerSpeedK);
            target *= k;
            float rate = 3.2f * dt;
            steerAngle += std::clamp(target - steerAngle, -rate, rate);
        }
        else
        {
            steerAngle = target;
        }

        // ---- Engine
        float ratio = 0.0f;
        if (!sp.hover && gear != 0) ratio = (gear < 0 ? sp.gears[0] * 1.1f : sp.gears[gear - 1]) * sp.finalDrive;
        float driveForce = 0.0f;
        bool limiter = false;
        if (sp.hover)
        {
            float top = std::sqrt(sp.thrust / sp.drag);
            float target = sp.idle + (sp.redline - sp.idle) * (0.15f + 0.85f * std::min(1.0f, speedAbs / top) * (0.4f + 0.6f * drivePedal));
            rpm += (target - rpm) * std::min(1.0f, dt * 4.0f);
            driveForce = sp.thrust * drivePedal * (gear < 0 ? -0.35f : 1.0f);
        }
        else
        {
            float wheelRpm = vx / sp.wheelRadius * 60.0f / XM_2PI;
            float fromWheels = std::fabs(wheelRpm * ratio);
            float clutchSlip = 1.0f - std::min(1.0f, speedAbs / 9.0f);
            float launch = sp.idle + drivePedal * sp.redline * 0.45f * clutchSlip;
            float want = (gear == 0 || in.clutch > 0.6f) ? sp.idle + drivePedal * (sp.redline - sp.idle) : std::max(fromWheels, launch);
            rpm += (want - rpm) * std::min(1.0f, dt * (gear == 0 ? 6.0f : 25.0f));
            rpm = std::clamp(rpm, sp.idle * 0.8f, sp.redline * 1.02f);
            limiter = rpm >= sp.redline;
            if (gear != 0 && shiftTimer <= 0.0f && in.clutch < 0.6f)
            {
                float torque = sp.peakTorque * TorqueCurve(rpm / sp.redline) * (limiter ? 0.0f : drivePedal);
                // Engine braking off the throttle.
                torque -= (1.0f - drivePedal) * sp.peakTorque * 0.18f * (rpm / sp.redline) * Sign(vx * (gear < 0 ? -1.0f : 1.0f));
                driveForce = torque * ratio * 0.9f / sp.wheelRadius * (gear < 0 ? -1.0f : 1.0f);
            }
        }

        // ---- Loads (weight shifts toward the rear under power and to the front under braking)
        float downforce = sp.downforce * vx * vx;
        float weight = sp.mass * G * std::max(0.3f, n.y);
        float shift = sp.mass * ax * sp.cgHeight * 0.6f;
        float nf = (weight * sp.b - shift) / L + downforce * 0.45f;
        float nr = (weight * sp.a + shift) / L + downforce * 0.55f;
        nf = std::max(nf, 0.0f);
        nr = std::max(nr, 0.0f);
        if (airborne) { nf = nr = 0.0f; }

        // ---- Tyres
        float grip = sp.grip * surface;
        float vxs = std::max(speedAbs, 3.0f);
        float dir = vx >= -0.5f ? 1.0f : -1.0f;
        float alphaF = std::atan2(vy + yawRate * sp.a, vxs) - steerAngle * dir;
        float alphaR = std::atan2(vy - yawRate * sp.b, vxs);
        float gripR = grip * (1.0f - 0.55f * std::clamp(in.handbrake, 0.0f, 1.0f));
        float fyF = -grip * nf * TyreCurve(alphaF, sp.stiffF, 1.25f);
        float fyR = -gripR * 1.03f * nr * TyreCurve(alphaR, sp.stiffR, 1.12f);

        // Brakes: 65% front, 35% rear; the handbrake locks the rear.
        float brakeF = 0.0f, brakeR = 0.0f;
        float bf = brakePedal * sp.brake;
        brakeF = bf * 0.65f;
        brakeR = bf * 0.35f + std::clamp(in.handbrake, 0.0f, 1.0f) * sp.brake * 0.4f;
        float fxF = -Sign(vx) * std::min(brakeF, grip * nf);
        float fxR = 0.0f;
        if (sp.hover)
        {
            fxR = driveForce - Sign(vx) * brakeR * (speedAbs > 0.3f ? 1.0f : speedAbs / 0.3f);
            fxF *= speedAbs > 0.3f ? 1.0f : speedAbs / 0.3f;
        }
        else
        {
            float maxR = gripR * nr;
            float availR = std::sqrt(std::max(0.0f, maxR * maxR - fyR * fyR * 0.6f));
            float wantR = driveForce - Sign(vx) * brakeR * (speedAbs > 0.3f ? 1.0f : speedAbs / 0.3f);
            fxR = std::clamp(wantR, -availR, availR);
            spin = availR > 1.0f ? std::clamp((std::fabs(wantR) - availR) / availR, 0.0f, 1.0f) : 0.0f;
            // Power oversteer: a spinning rear tyre loses side grip.
            fyR *= 1.0f - 0.4f * spin;
            float availF = std::sqrt(std::max(0.0f, grip * grip * nf * nf - fyF * fyF * 0.6f));
            fxF = std::clamp(fxF * (speedAbs > 0.3f ? 1.0f : speedAbs / 0.3f), -availF, availF);
        }
        slipFront = std::fabs(alphaF);
        slipRear = std::fabs(alphaR);

        // ---- Air, rolling, slope
        float fDrag = -sp.drag * vx * std::fabs(vx) - sp.rolling * vx;
        float fLatDrag = -sp.drag * 2.0f * vy * std::fabs(vy);
        XMFLOAT3 f3 = Forward(), r3 = Right();
        float slopeF = -(f3.x * n.x + f3.z * n.z);   // ground tilting the car forward or back
        float slopeR = -(r3.x * n.x + r3.z * n.z);
        float fSlopeX = airborne ? 0.0f : sp.mass * G * slopeF * -1.0f;
        float fSlopeY = airborne ? 0.0f : sp.mass * G * slopeR * -1.0f;

        float cs = std::cos(steerAngle), sn = std::sin(steerAngle);
        float Fx = fxF * cs - fyF * sn + fxR + fDrag + fSlopeX;
        float Fy = fyF * cs + fxF * sn + fyR + fLatDrag + fSlopeY;
        float torque = sp.a * (fyF * cs + fxF * sn) - sp.b * fyR;

        // Stability help: when the car turns faster (or slower) than the front wheels point,
        // a correcting turn brings it back, like the stability control of a road car.
        if (!airborne && in.assist > 0.0f && speedAbs > 3.0f)
        {
            float wantYaw = vx * std::tan(steerAngle) / L;
            float limitYaw = grip * G * 1.15f / std::max(speedAbs, 1.0f);
            wantYaw = std::clamp(wantYaw, -limitYaw, limitYaw);
            float err = yawRate - wantYaw;
            float dead = 0.06f * (1.0f - in.assist) + 0.02f;
            if (std::fabs(err) > dead)
                torque -= (err - Sign(err) * dead) * sp.inertia * 7.0f * in.assist;
            // Ease a sideways slide back in line.
            if (std::fabs(vy) > 1.2f) vy -= Sign(vy) * std::min(std::fabs(vy) - 1.2f, 4.0f * in.assist * dt * std::fabs(vy));
        }

        float newAx = Fx / sp.mass, newAy = Fy / sp.mass;
        if (!airborne)
        {
            vx += (newAx + vy * yawRate) * dt;
            vy += (newAy - vx * yawRate) * dt;
            yawRate += torque / sp.inertia * dt;
        }
        else
        {
            // In the air: only drag, and the car keeps its turn.
            vx += fDrag / sp.mass * dt;
            yawRate *= 1.0f - std::min(1.0f, dt * 0.5f);
        }
        ax += (newAx - ax) * std::min(1.0f, dt * 8.0f);
        ay += (newAy - ay) * std::min(1.0f, dt * 8.0f);

        // Brakes stop the car; they never push it backwards.
        if (drivePedal < 0.05f && std::fabs(vx) < 0.4f && (brakePedal > 0.05f || in.handbrake > 0.1f)) vx = 0.0f;
        // Slow and straight: settle instead of jittering.
        if (speedAbs < 4.0f && !airborne)
        {
            float k = speedAbs / 4.0f;
            float kin = vx * std::tan(steerAngle) / L;
            yawRate = kin + (yawRate - kin) * k;
            vy *= 0.6f + 0.4f * k;
        }
        if (sp.hover && !airborne)
        {
            // The hover pads hold a line: less snap than tyres, more slide.
            vy *= 1.0f - std::min(1.0f, dt * 0.6f);
        }

        heading -= yawRate * dt;
        if (heading > XM_PI) heading -= XM_2PI;
        if (heading < -XM_PI) heading += XM_2PI;

        // ---- Move
        XMFLOAT3 vel = Velocity();
        pos.x += vel.x * dt;
        pos.z += vel.z * dt;

        // Vertical: follow the ground, and fly off crests when it falls away faster than gravity.
        Contact c2 = track.Query(pos, hint);
        float ground2 = c2.height + (sp.hover ? sp.hoverHeight + 0.06f * std::sin(hoverBob) : 0.0f);
        hoverBob += dt * 3.0f;
        pos.y += vSpeedY * dt;
        vSpeedY -= G * dt;
        if (pos.y <= ground2 + 0.03f)
        {
            if (airborne)
            {
                landing = std::clamp(-vSpeedY / 8.0f, 0.0f, 1.0f);
                if (airTime > 0.25f) vx *= 0.97f;
            }
            // Vertical speed from the slope under the wheels (a kerb or pavement step doesn't launch the car).
            XMFLOAT3 gn = c2.normal;
            float ny = std::max(0.2f, gn.y);
            float groundVel = vel.x * (-gn.x / ny) + vel.z * (-gn.z / ny);
            pos.y = ground2;
            vSpeedY = std::clamp(groundVel, -30.0f, 30.0f);
            airborne = false;
            airTime = 0.0f;
        }
        else
        {
            airborne = true;
            airTime += dt;
        }
        prevGround = ground2;
        (void)groundY;

        // ---- Barriers: push back out and lose the speed going into them.
        wallHit = 0.0f;
        scrape = std::max(0.0f, scrape - dt * 3.0f);
        float bodyHalf = sp.width * 0.5f;
        if (std::fabs(c2.lateral) + bodyHalf > c2.wallLimit)
        {
            TrackSample const& t = track.At(c2.index);
            XMFLOAT3 rf(t.right.x, 0.0f, t.right.z);
            float l = std::sqrt(rf.x * rf.x + rf.z * rf.z);
            rf.x /= l; rf.z /= l;
            float side = Sign(c2.lateral);
            float over = std::fabs(c2.lateral) + bodyHalf - c2.wallLimit;
            pos.x -= rf.x * side * over;
            pos.z -= rf.z * side * over;
            XMFLOAT3 v = Velocity();
            float into = (v.x * rf.x + v.z * rf.z) * side;
            if (into > 0.0f)
            {
                v.x -= rf.x * side * into * 1.3f;
                v.z -= rf.z * side * into * 1.3f;
                // Scraping along the wall bleeds speed.
                float keep = 1.0f - std::min(0.5f, into * 0.02f);
                v.x *= keep;
                v.z *= keep;
                SetVelocity(v);
                yawRate *= 0.5f;
                wallHit = into;
                scrape = std::min(1.0f, scrape + into * 0.1f);
                // Turn toward the road a little, so the car slides off the wall.
                float roadHeading = std::atan2(t.fwd.x, t.fwd.z);
                float diff = roadHeading - heading;
                while (diff > XM_PI) diff -= XM_2PI;
                while (diff < -XM_PI) diff += XM_2PI;
                if (std::fabs(diff) < XM_PIDIV2) heading += diff * std::min(0.35f, into * 0.02f);
            }
        }

        // ---- The body: ground tilt, roll and pitch; the bike leans into turns.
        XMFLOAT3 targetUp = airborne ? up : c2.normal;
        up.x += (targetUp.x - up.x) * std::min(1.0f, dt * 10.0f);
        up.y += (targetUp.y - up.y) * std::min(1.0f, dt * 10.0f);
        up.z += (targetUp.z - up.z) * std::min(1.0f, dt * 10.0f);
        float targetRoll = sp.bike ? 0.0f : std::clamp(-ay * 0.012f, -0.09f, 0.09f);
        float targetPitch = std::clamp(-ax * 0.009f, -0.07f, 0.07f);
        if (sp.hover) { targetRoll = std::clamp(ay * 0.03f, -0.35f, 0.35f); targetPitch = std::clamp(-ax * 0.012f, -0.1f, 0.1f); }
        if (sp.bike)
        {
            float targetLean = std::clamp(std::atan(vx * yawRate / G), -0.85f, 0.85f);
            lean += (targetLean - lean) * std::min(1.0f, dt * 6.0f);
            // A small wheelie when the power comes on in the low gears.
            if (gear == 1 && drivePedal > 0.8f && speedAbs < 18.0f) targetPitch = -0.12f;
        }
        else lean = 0.0f;
        roll += (targetRoll - roll) * std::min(1.0f, dt * 6.0f);
        pitch += (targetPitch - pitch) * std::min(1.0f, dt * 6.0f);
        landing = std::max(0.0f, landing - dt * 2.5f);
        wheelSpin += (vx + (spin > 0.0f ? Sign(driveForce) * spin * 10.0f : 0.0f)) / std::max(0.2f, sp.wheelRadius) * dt;

        // Force feedback: the front tyres pull the wheel back to centre as they load up, then go
        // light when they slide; a little centring even when parked.
        float load = std::clamp(nf / std::max(1.0f, sp.mass * G * 0.5f), 0.0f, 1.6f);
        float self = -TyreCurve(alphaF, sp.stiffF * 0.7f) * std::cos(std::clamp(alphaF * 3.0f, -1.4f, 1.4f)) * load;
        float centre = -steerInput * 0.08f;
        aligning = std::clamp(self * 0.75f + centre, -1.0f, 1.0f) * (airborne ? 0.1f : 1.0f);
    }

    // ---------------------------------------------------------------- computer drivers

    VehicleInput DriveComputer(Vehicle& v, Track const& track, std::vector<Vehicle> const& all, float dt)
    {
        VehicleInput in;
        VehicleSpec const& sp = v.S();
        float speed = v.vx;

        // Stuck against something: back out, steering the other way.
        if (v.aiReverse > 0.0f)
        {
            v.aiReverse -= dt;
            in.brake = 1.0f;
            // Backing up with the wheel turned away from the road swings the nose toward it.
            in.steer = Sign(v.lateral);
            v.gear = -1;
            return in;
        }
        if (std::fabs(speed) < 2.0f) v.aiStuck += dt; else v.aiStuck = 0.0f;
        if (v.aiStuck > 2.0f) { v.aiStuck = 0.0f; v.aiReverse = 2.0f; }
        if (v.gear < 1) v.gear = 1;

        // Look ahead along the racing line, with this driver's own lane and room for others.
        float look = std::clamp(7.0f + std::fabs(speed) * 0.55f, 9.0f, 46.0f);
        float hw = track.HalfWidthAt(v.s + look);
        float avoidTarget = 0.0f;
        for (Vehicle const& o : all)
        {
            if (&o == &v) continue;
            float ds = o.s - v.s;
            if (ds < -track.Length() * 0.5f) ds += track.Length();
            if (ds > track.Length() * 0.5f) ds -= track.Length();
            if (ds < 0.0f || ds > 22.0f) continue;
            float dl = o.lateral - v.lateral;
            if (std::fabs(dl) > 3.2f) continue;
            if (o.vx > speed + 1.0f) continue;
            // Pass on the side with more road.
            float roomRight = hw - o.lateral, roomLeft = hw + o.lateral;
            avoidTarget = roomRight > roomLeft ? 3.4f : -3.4f;
            avoidTarget += o.lateral - (v.aiLane + track.LineAt(v.s + look));
        }
        v.aiAvoid += (avoidTarget - v.aiAvoid) * std::min(1.0f, dt * 1.5f);
        float lat = track.LineAt(v.s + look) * 0.85f + v.aiLane + v.aiAvoid;
        lat = std::clamp(lat, -(hw - 1.6f), hw - 1.6f);
        XMFLOAT3 target = track.PointAt(v.s + look, lat);
        XMFLOAT3 f = v.Forward(), r = v.Right();
        float dx = target.x - v.pos.x, dz = target.z - v.pos.z;
        float fwd = dx * f.x + dz * f.z, side = dx * r.x + dz * r.z;
        float angle = std::atan2(side, std::max(0.1f, fwd));
        float L = sp.a + sp.b;
        float wheel = std::atan(2.0f * L * std::sin(angle) / look);
        if (sp.hover) wheel *= 1.4f;
        in.steer = std::clamp(wheel / sp.maxSteer, -1.0f, 1.0f);
        in.wheel = true;   // the driver steers exactly
        in.assist = 1.0f;

        // Speed: what the road ahead allows for this vehicle's grip and this driver's skill.
        float limit = FLT_MAX;
        for (float ahead = 0.0f; ahead <= 60.0f; ahead += 6.0f)
        {
            float m = track.SpeedAt(v.s + ahead) * std::sqrt(sp.grip * (sp.hover ? 0.85f : 0.92f));
            // Room to brake down to it.
            float reach = std::sqrt(m * m + 2.0f * 8.5f * std::max(0.0f, ahead - 4.0f));
            limit = std::min(limit, reach);
        }
        limit *= v.aiSkill;
        if (!v.onRoad) limit *= 0.85f;
        if (speed < limit - 1.0f) { in.throttle = 1.0f; in.brake = 0.0f; }
        else if (speed > limit + 1.0f) { in.throttle = 0.0f; in.brake = std::clamp((speed - limit) / 3.0f, 0.35f, 1.0f); }
        else { in.throttle = 0.45f; in.brake = 0.0f; }
        // Ease off the throttle while the car is sliding.
        if (v.slipRear > 0.18f) in.throttle *= 0.5f;
        return in;
    }

    // ---------------------------------------------------------------- contact between cars

    void CollideVehicles(std::vector<Vehicle>& all)
    {
        // Each vehicle is two circles (nose and tail) on the ground.
        for (size_t i = 0; i < all.size(); ++i)
            for (size_t j = i + 1; j < all.size(); ++j)
            {
                Vehicle& a = all[i];
                Vehicle& b = all[j];
                float dx0 = b.pos.x - a.pos.x, dz0 = b.pos.z - a.pos.z;
                if (dx0 * dx0 + dz0 * dz0 > 64.0f) continue;
                if (std::fabs(b.pos.y - a.pos.y) > 2.0f) continue;
                VehicleSpec const& sa = a.S();
                VehicleSpec const& sb = b.S();
                float ra = sa.width * 0.55f, rb = sb.width * 0.55f;
                for (int ka = -1; ka <= 1; ka += 2)
                    for (int kb = -1; kb <= 1; kb += 2)
                    {
                        XMFLOAT3 fa = a.Forward(), fb = b.Forward();
                        float oa = ka * sa.length * 0.25f, ob = kb * sb.length * 0.25f;
                        float ax = a.pos.x + fa.x * oa, az = a.pos.z + fa.z * oa;
                        float bx = b.pos.x + fb.x * ob, bz = b.pos.z + fb.z * ob;
                        float dx = bx - ax, dz = bz - az;
                        float d2 = dx * dx + dz * dz;
                        float rr = ra + rb;
                        if (d2 >= rr * rr || d2 < 1e-6f) continue;
                        float d = std::sqrt(d2);
                        float nx = dx / d, nz = dz / d;
                        float overlap = rr - d;
                        float wa = sb.mass / (sa.mass + sb.mass), wb = sa.mass / (sa.mass + sb.mass);
                        a.pos.x -= nx * overlap * wa; a.pos.z -= nz * overlap * wa;
                        b.pos.x += nx * overlap * wb; b.pos.z += nz * overlap * wb;
                        XMFLOAT3 va = a.Velocity(), vb = b.Velocity();
                        float rel = (vb.x - va.x) * nx + (vb.z - va.z) * nz;
                        if (rel < 0.0f)
                        {
                            float jimp = -(1.0f + 0.25f) * rel / (1.0f / sa.mass + 1.0f / sb.mass);
                            va.x -= nx * jimp / sa.mass; va.z -= nz * jimp / sa.mass;
                            vb.x += nx * jimp / sb.mass; vb.z += nz * jimp / sb.mass;
                            a.SetVelocity(va);
                            b.SetVelocity(vb);
                            // A knock off-centre turns the car.
                            a.yawRate += ka * jimp / sa.inertia * 0.6f;
                            b.yawRate -= kb * jimp / sb.inertia * 0.6f;
                            a.wallHit = std::max(a.wallHit, -rel * 0.5f);
                            b.wallHit = std::max(b.wallHit, -rel * 0.5f);
                        }
                    }
            }
    }
}

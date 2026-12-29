// XiRo: Redline - the three vehicles, their driving physics, the computer drivers and contact
// between cars.
//
// The physics is a single-track ("bicycle") model with tyre slip: each axle makes side force from
// its slip angle (a Pacejka-style curve), load moves between the axles when braking and
// accelerating, the driven wheels can spin, and grip comes from the surface under them (tarmac,
// kerb, pavement, dirt, grass). The engine has a torque curve, a gearbox (automatic, paddles or
// an H-pattern shifter) and a rev limiter. On a racing wheel the steering is 1:1 with no help;
// on a controller or keyboard the lock is eased off with speed so it stays drivable.
#pragma once

#include "Track.h"

namespace Redline
{
    enum class VehicleType { Bike = 0, Car = 1, Hover = 2, Count = 3 };

    struct VehicleSpec
    {
        const wchar_t* name;
        const wchar_t* blurb;
        float mass, inertia;          // kg, kg m^2
        float a, b;                   // centre of mass to front / rear axle (m)
        float cgHeight;
        float maxSteer;               // road wheel angle at full lock (rad)
        float steerSpeedK;            // controller steering eases off with speed
        float grip;                   // tyre friction
        float stiffF, stiffR;         // how sharply the tyres bite
        float peakTorque, redline, idle;
        float gears[6];
        int gearCount;
        float finalDrive, wheelRadius;
        float drag, rolling, brake;   // N per (m/s)^2, N per m/s, N at full brake
        float downforce;              // N per (m/s)^2
        float thrust;                 // hover racer: N at full throttle
        float hoverHeight;
        float length, width, height;
        bool hover;
        bool bike;
    };

    VehicleSpec const& Spec(VehicleType type);

    struct VehicleInput
    {
        float steer = 0.0f;           // -1 left .. 1 right
        float throttle = 0.0f;
        float brake = 0.0f;
        float handbrake = 0.0f;
        float clutch = 0.0f;
        bool shiftUp = false, shiftDown = false;
        int hGear = -100;             // H-pattern shifter: -1 reverse, 0 neutral, 1..6; -100 not used
        bool wheel = false;           // a racing wheel: no steering help
        float assist = 1.0f;          // stability help: 0 off .. 1 full (catches slides and spins)
    };

    class Vehicle
    {
    public:
        void Reset(VehicleType type, XMFLOAT3 pos, float heading);
        void Step(float dt, VehicleInput const& in, Track const& track);
        void PlaceOnTrack(Track const& track, float s, float lateral);   // the reset button

        XMFLOAT3 Forward() const { return { std::sin(heading), 0.0f, std::cos(heading) }; }
        XMFLOAT3 Right() const { return { -std::cos(heading), 0.0f, std::sin(heading) }; }
        XMFLOAT3 Velocity() const;
        void SetVelocity(XMFLOAT3 v);
        float Speed() const { return std::sqrt(vx * vx + vy * vy); }
        DirectX::XMMATRIX World() const;             // body (with roll, pitch and ground tilt)
        VehicleSpec const& S() const { return Spec(type); }
        float Progress(float lapLength) const { return static_cast<float>(lap - 1) * lapLength + s; }

        // State
        VehicleType type = VehicleType::Car;
        int slot = 0;
        bool player = false;
        int paint = 0;
        XMFLOAT3 pos{};
        float heading = 0.0f;         // forward = (sin, 0, cos)
        float vx = 0.0f, vy = 0.0f;   // body frame: forward, right
        float yawRate = 0.0f;         // turning right is positive
        float vSpeedY = 0.0f;
        float prevGround = 0.0f;
        float steerAngle = 0.0f;
        float steerInput = 0.0f;
        int gear = 1;
        float rpm = 900.0f;
        bool autoGears = true;
        float shiftTimer = 0.0f;
        float reverseHold = 0.0f;
        bool airborne = false;
        float airTime = 0.0f;
        float landing = 0.0f;         // a hard landing, for the camera and the wheel
        XMFLOAT3 up{ 0, 1, 0 };
        float roll = 0.0f, pitch = 0.0f, lean = 0.0f;
        float ax = 0.0f, ay = 0.0f;   // body accelerations (m/s^2)
        float wheelSpin = 0.0f;       // wheel rotation angle
        float slipFront = 0.0f, slipRear = 0.0f, spin = 0.0f;
        float aligning = 0.0f;        // self-aligning torque, -1 .. 1, for force feedback
        float surface = 1.0f;
        bool onRoad = true;
        bool curb = false;
        float bumps = 0.0f;
        float wallHit = 0.0f;         // speed into a wall this step
        float scrape = 0.0f;
        float throttle = 0.0f, brake = 0.0f;
        float hoverBob = 0.0f;

        // Race
        int hint = -1;
        float s = 0.0f;
        float lateral = 0.0f;
        int lap = 0;                  // 0 on the grid; 1 once over the line
        float lapTime = 0.0f, lastLap = 0.0f, bestLap = 0.0f, raceTime = 0.0f;
        bool finished = false;
        float finishTime = 0.0f;
        int place = 0;
        bool wrongWay = false;

        // Computer driver
        float aiSkill = 0.94f;
        float aiLane = 0.0f;
        float aiAvoid = 0.0f;
        float aiStuck = 0.0f;
        float aiReverse = 0.0f;
    };

    VehicleInput DriveComputer(Vehicle& v, Track const& track, std::vector<Vehicle> const& all, float dt);
    void CollideVehicles(std::vector<Vehicle>& all);
}

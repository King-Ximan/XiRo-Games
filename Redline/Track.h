// XiRo: Redline - the three tracks: their centre lines, the ground around them, what the cars
// touch (road, kerbs, run-off, barriers), what computer drivers aim for, and the scenery.
//
//   Victoria Harbour at night: a waterfront loop with a flyover, wet streets, neon and the skyline
//                              across the water.
//   Xi World streets:          a city circuit at dusk along XiRo's training-ground streets, with
//                              a hill street and hard 90 degree corners.
//   Ridge Run:                 an off-road dirt course over a hillside in daylight, with a jump.
#pragma once

#include "Mesh.h"

namespace Redline
{
    enum class TrackId { Harbour = 0, City = 1, Hill = 2, Count = 3 };

    // Materials understood by ScenePS.hlsl (material.x).
    enum Material
    {
        MatLit = 0, MatAsphalt = 1, MatTerrain = 2, MatWater = 3, MatSky = 4, MatEmissive = 5, MatPaint = 6,
        MatDirt = 7, MatFacade = 8, MatGlass = 9, MatGhost = 10, MatTextured = 11, MatCurb = 12, MatFoliage = 13,
        MatParticle = 14, MatConcrete = 15, MatCount = 16
    };

    struct TrackSample
    {
        XMFLOAT3 c{};            // centre of the road surface
        XMFLOAT3 fwd{};          // along the road (follows the slope)
        XMFLOAT3 right{};        // across the road (follows the banking)
        XMFLOAT3 up{};
        float halfWidth = 7.0f;
        float s = 0.0f;          // metres from the start line
        float curvature = 0.0f;  // 1/m, positive turns right
        float maxSpeed = 90.0f;  // m/s a car with grip 1.0 can carry here (with braking ahead)
        float line = 0.0f;       // lateral offset of a good racing line (m, + right)
        bool curbs = false;
    };

    struct Lamp
    {
        XMFLOAT3 pos;
        XMFLOAT3 color;
        float radius;
    };

    // One batch of static scenery: everything with the same material, merged.
    struct ScenePart
    {
        int material = MatLit;
        float roughness = 0.6f;
        float metalness = 0.0f;
        bool shadow = true;
        bool transparent = false;
        MeshBuilder mesh;
    };

    struct Environment
    {
        XMFLOAT3 sunDir{ 0, 1, 0 };      // toward the sun (or the moon at night)
        XMFLOAT3 sunColor{ 1, 1, 1 };
        XMFLOAT3 skyTop{ 0.2f, 0.4f, 0.8f };
        XMFLOAT3 skyHorizon{ 0.7f, 0.8f, 0.9f };
        XMFLOAT3 groundColor{ 0.2f, 0.18f, 0.15f };
        XMFLOAT3 fogColor{ 0.7f, 0.8f, 0.9f };
        float fogDensity = 0.0006f;
        float night = 0.0f;              // 0 day .. 1 night: lit windows, lamps, stars
        float ambient = 1.0f;
        float exposure = 1.0f;
        float wetness = 0.0f;            // shiny roads
        bool water = false;
        float waterLevel = -1.0f;
        bool dirt = false;               // dust behind the wheels
    };

    // What a vehicle touches at a point.
    struct Contact
    {
        float height = 0.0f;
        XMFLOAT3 normal{ 0, 1, 0 };
        float lateral = 0.0f;            // + right of the centre line
        float s = 0.0f;                  // metres along the lap
        int index = 0;
        float grip = 1.0f;
        bool onRoad = true;
        bool curb = false;
        bool wall = false;               // at or past the barrier
        float wallLimit = 10.0f;         // |lateral| of the barrier
        float roughness = 0.0f;          // bumps (0 smooth .. 1 rough), for the wheel and the camera
    };

    struct GridSlot
    {
        XMFLOAT3 pos;
        float heading;
    };

    class Track
    {
    public:
        void Build(TrackId id);
        TrackId Id() const { return m_id; }
        static const wchar_t* Name(TrackId id);
        static const wchar_t* Blurb(TrackId id);
        float Length() const { return m_length; }
        int Count() const { return static_cast<int>(m_samples.size()); }
        TrackSample const& At(int i) const;          // wraps around the lap
        int IndexAt(float s) const;
        Contact Query(XMFLOAT3 p, int hint) const;
        XMFLOAT3 PointAt(float s, float lateral) const;
        void FrameAt(float s, XMFLOAT3& fwd, XMFLOAT3& right) const;
        float SpeedAt(float s) const;
        float LineAt(float s) const;
        float HalfWidthAt(float s) const;
        GridSlot Grid(int slot) const;
        float Ground(float x, float z) const;        // the ground away from the road
        float Wrap(float s) const;                   // into 0 .. Length

        std::deque<ScenePart> parts;               // a deque: adding a batch never moves the others
        std::vector<Lamp> lamps;
        Environment env{};
        std::vector<XMFLOAT2> outline;               // for the map in the corner
        float mapMinX = 0, mapMaxX = 1, mapMinZ = 0, mapMaxZ = 1;

    private:
        struct Ctrl { float x, z, y, halfWidth, radius; };
        void MakeCentreLine(std::vector<Ctrl> const& ctrl, bool rounded);
        void Finish();                               // frames, curvature, speeds, line
        void BuildGround();
        float Raw(float x, float z) const;           // the ground before the road is cut in
        ScenePart& Part(int material, float roughness = 0.6f, float metalness = 0.0f, bool shadow = true, bool transparent = false);
        void BuildRoad();
        void BuildBarriers();
        void BuildStartLine();
        void BuildHarbour();
        void BuildCity();
        void BuildHill();
        void AddLampPost(float s, float side, XMFLOAT3 color);
        void AddBuilding(XMFLOAT3 base, float w, float d, float h, float yaw, XMFLOAT4 color, bool neon);
        void AddArch(float s, XMFLOAT4 colorA, XMFLOAT4 colorB);
        void AddTree(float x, float z, float size);
        float DistanceToRoad(float x, float z) const; // metres from the centre line (approximate)
        float Rand() { m_rng ^= m_rng << 13; m_rng ^= m_rng >> 17; m_rng ^= m_rng << 5; return (m_rng & 0xFFFFFF) / 16777215.0f; }
        float Rand(float a, float b) { return a + (b - a) * Rand(); }

        TrackId m_id = TrackId::Harbour;
        std::vector<TrackSample> m_samples;
        float m_length = 1.0f;
        float m_ds = 3.0f;
        float m_runoff = 4.0f;       // beyond the kerb, before the barrier (city, harbour) or the fence (hill)
        bool m_walls = true;
        float m_sidewalkRise = 0.15f;
        uint32_t m_rng = 0x9E3779B9u;

        // Ground height field.
        std::vector<float> m_ground;
        std::vector<float> m_groundDist;
        int m_gw = 0, m_gh = 0;
        float m_gx0 = 0, m_gz0 = 0, m_cell = 8.0f;
    };
}

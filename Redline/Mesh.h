// XiRo: Redline - geometry built in code: boxes, cylinders, spheres, lathes and lofted bodies,
// merged into big meshes so a whole track draws in a few calls.
#pragma once

namespace Redline
{
    using DirectX::XMFLOAT2;
    using DirectX::XMFLOAT3;
    using DirectX::XMFLOAT4;
    using DirectX::XMFLOAT4X4;

    // The one vertex layout of the game (scene, vehicles, XiRo, Tripo models).
    struct Vertex
    {
        XMFLOAT3 pos;
        XMFLOAT3 normal;
        XMFLOAT2 uv;
        XMFLOAT4 color;
    };
    static_assert(sizeof(Vertex) == 48, "vertex layout must match the input layout");

    // One cross section of a lofted body (car shells, hover racer): a rounded rectangle
    // ("superellipse") at z, centred at height y.
    struct LoftSection
    {
        float z;
        float y;
        float halfW;
        float halfH;
        float power;        // 2 = ellipse, higher = boxier
        float flatBottom;   // 0..1: how much of the lower half is cut flat
    };

    class MeshBuilder
    {
    public:
        std::vector<Vertex> verts;
        std::vector<uint32_t> indices;

        bool Empty() const { return indices.empty(); }
        void Clear() { verts.clear(); indices.clear(); }
        uint32_t Base() const { return static_cast<uint32_t>(verts.size()); }
        uint32_t Add(XMFLOAT3 p, XMFLOAT3 n, XMFLOAT2 uv, XMFLOAT4 c)
        {
            verts.push_back({ p, n, uv, c });
            return static_cast<uint32_t>(verts.size() - 1);
        }
        void Tri(uint32_t a, uint32_t b, uint32_t c) { indices.push_back(a); indices.push_back(b); indices.push_back(c); }
        void QuadIdx(uint32_t a, uint32_t b, uint32_t c, uint32_t d) { Tri(a, b, c); Tri(a, c, d); }

        // A flat quad from four world points (a b c d around the edge). uv in the given corners.
        void Quad(XMFLOAT3 a, XMFLOAT3 b, XMFLOAT3 c, XMFLOAT3 d, XMFLOAT4 color,
                  XMFLOAT2 ua = { 0, 0 }, XMFLOAT2 ub = { 1, 0 }, XMFLOAT2 uc = { 1, 1 }, XMFLOAT2 ud = { 0, 1 });

        // Unit primitives, placed by 'world' (normals follow the inverse transpose).
        void Box(DirectX::FXMMATRIX world, XMFLOAT4 color);                                   // -0.5..0.5
        void Cylinder(DirectX::FXMMATRIX world, XMFLOAT4 color, int segments = 16, bool caps = true);   // radius 0.5, y -0.5..0.5
        void Cone(DirectX::FXMMATRIX world, XMFLOAT4 color, int segments = 12);               // base y -0.5, tip y 0.5
        void Sphere(DirectX::FXMMATRIX world, XMFLOAT4 color, int slices = 16, int stacks = 10);   // radius 0.5
        // Turned around the local Y axis: profile points are (radius, y), first to last.
        void Lathe(DirectX::FXMMATRIX world, std::vector<XMFLOAT2> const& profile, XMFLOAT4 color, int segments = 20);
        // A smooth body through the sections (along local +Z), with ends closed.
        void Loft(DirectX::FXMMATRIX world, std::vector<LoftSection> const& sections, XMFLOAT4 color, int ring = 28, bool capEnds = true);

        void Append(MeshBuilder const& other, DirectX::FXMMATRIX world);
        // Recomputes smooth normals for the vertices from 'firstVertex' on.
        void SmoothNormals(uint32_t firstVertex, uint32_t firstIndex);
        void Bounds(XMFLOAT3& mn, XMFLOAT3& mx) const;

    private:
        void Transform(uint32_t firstVertex, DirectX::FXMMATRIX world);
    };
}

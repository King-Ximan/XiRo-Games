// XiRo: Redline - geometry built in code (see Mesh.h).
#include "pch.h"
#include "Mesh.h"

using namespace DirectX;

namespace Redline
{
    void MeshBuilder::Transform(uint32_t firstVertex, FXMMATRIX world)
    {
        XMMATRIX normalMat = XMMatrixTranspose(XMMatrixInverse(nullptr, world));
        for (size_t i = firstVertex; i < verts.size(); ++i)
        {
            Vertex& v = verts[i];
            XMStoreFloat3(&v.pos, XMVector3TransformCoord(XMLoadFloat3(&v.pos), world));
            XMVECTOR n = XMVector3TransformNormal(XMLoadFloat3(&v.normal), normalMat);
            XMStoreFloat3(&v.normal, XMVector3Normalize(n));
        }
        // A mirroring transform flips the winding; keep faces pointing out.
        if (XMVectorGetX(XMMatrixDeterminant(world)) < 0.0f)
        {
            // Only triangles that use the new vertices.
            for (size_t k = 0; k + 2 < indices.size(); k += 3)
                if (indices[k] >= firstVertex) std::swap(indices[k + 1], indices[k + 2]);
        }
    }

    void MeshBuilder::Quad(XMFLOAT3 a, XMFLOAT3 b, XMFLOAT3 c, XMFLOAT3 d, XMFLOAT4 color, XMFLOAT2 ua, XMFLOAT2 ub, XMFLOAT2 uc, XMFLOAT2 ud)
    {
        XMVECTOR va = XMLoadFloat3(&a), vb = XMLoadFloat3(&b), vc = XMLoadFloat3(&c);
        XMFLOAT3 n;
        XMStoreFloat3(&n, XMVector3Normalize(XMVector3Cross(vb - va, vc - va)));
        uint32_t i0 = Add(a, n, ua, color), i1 = Add(b, n, ub, color), i2 = Add(c, n, uc, color), i3 = Add(d, n, ud, color);
        QuadIdx(i0, i1, i2, i3);
    }

    void MeshBuilder::Box(FXMMATRIX world, XMFLOAT4 color)
    {
        uint32_t first = Base();
        static const float faces[6][3] = { { 1, 0, 0 }, { -1, 0, 0 }, { 0, 1, 0 }, { 0, -1, 0 }, { 0, 0, 1 }, { 0, 0, -1 } };
        for (auto const& f : faces)
        {
            XMVECTOR n = XMVectorSet(f[0], f[1], f[2], 0);
            XMVECTOR up = std::fabs(f[1]) > 0.5f ? XMVectorSet(0, 0, 1, 0) : XMVectorSet(0, 1, 0, 0);
            XMVECTOR side = XMVector3Cross(up, n);
            XMVECTOR c = n * 0.5f;
            XMFLOAT3 nn;
            XMStoreFloat3(&nn, n);
            XMFLOAT3 p[4];
            XMStoreFloat3(&p[0], c - side * 0.5f - up * 0.5f);
            XMStoreFloat3(&p[1], c + side * 0.5f - up * 0.5f);
            XMStoreFloat3(&p[2], c + side * 0.5f + up * 0.5f);
            XMStoreFloat3(&p[3], c - side * 0.5f + up * 0.5f);
            uint32_t b = Base();
            Add(p[0], nn, { 0, 1 }, color);
            Add(p[1], nn, { 1, 1 }, color);
            Add(p[2], nn, { 1, 0 }, color);
            Add(p[3], nn, { 0, 0 }, color);
            // Counter-clockwise seen from outside (right-handed, normal out).
            Tri(b, b + 1, b + 2);
            Tri(b, b + 2, b + 3);
        }
        Transform(first, world);
    }

    void MeshBuilder::Cylinder(FXMMATRIX world, XMFLOAT4 color, int segments, bool caps)
    {
        uint32_t first = Base();
        for (int i = 0; i <= segments; ++i)
        {
            float a = XM_2PI * static_cast<float>(i) / static_cast<float>(segments);
            float c = std::cos(a), s = std::sin(a);
            float u = static_cast<float>(i) / static_cast<float>(segments);
            Add({ 0.5f * c, -0.5f, 0.5f * s }, { c, 0, s }, { u, 1 }, color);
            Add({ 0.5f * c, 0.5f, 0.5f * s }, { c, 0, s }, { u, 0 }, color);
        }
        for (int i = 0; i < segments; ++i)
        {
            uint32_t a = first + i * 2;
            Tri(a, a + 1, a + 3);
            Tri(a, a + 3, a + 2);
        }
        if (caps)
        {
            for (int top = 0; top < 2; ++top)
            {
                float y = top ? 0.5f : -0.5f;
                XMFLOAT3 n(0, top ? 1.0f : -1.0f, 0);
                uint32_t centre = Add({ 0, y, 0 }, n, { 0.5f, 0.5f }, color);
                for (int i = 0; i <= segments; ++i)
                {
                    float a = XM_2PI * static_cast<float>(i) / static_cast<float>(segments);
                    Add({ 0.5f * std::cos(a), y, 0.5f * std::sin(a) }, n, { 0.5f + 0.5f * std::cos(a), 0.5f + 0.5f * std::sin(a) }, color);
                }
                for (int i = 0; i < segments; ++i)
                {
                    if (top) Tri(centre, centre + 2 + i, centre + 1 + i);
                    else Tri(centre, centre + 1 + i, centre + 2 + i);
                }
            }
        }
        Transform(first, world);
    }

    void MeshBuilder::Cone(FXMMATRIX world, XMFLOAT4 color, int segments)
    {
        uint32_t first = Base();
        float slope = 0.5f;   // radius 0.5 over height 1
        for (int i = 0; i < segments; ++i)
        {
            float a0 = XM_2PI * static_cast<float>(i) / static_cast<float>(segments);
            float a1 = XM_2PI * static_cast<float>(i + 1) / static_cast<float>(segments);
            float am = 0.5f * (a0 + a1);
            auto nrm = [&](float a)
            {
                XMFLOAT3 n;
                XMStoreFloat3(&n, XMVector3Normalize(XMVectorSet(std::cos(a), slope, std::sin(a), 0)));
                return n;
            };
            uint32_t b0 = Add({ 0.5f * std::cos(a0), -0.5f, 0.5f * std::sin(a0) }, nrm(a0), { 0, 1 }, color);
            uint32_t b1 = Add({ 0.5f * std::cos(a1), -0.5f, 0.5f * std::sin(a1) }, nrm(a1), { 1, 1 }, color);
            uint32_t t = Add({ 0, 0.5f, 0 }, nrm(am), { 0.5f, 0 }, color);
            Tri(b0, t, b1);
        }
        XMFLOAT3 down(0, -1, 0);
        uint32_t centre = Add({ 0, -0.5f, 0 }, down, { 0.5f, 0.5f }, color);
        for (int i = 0; i <= segments; ++i)
        {
            float a = XM_2PI * static_cast<float>(i) / static_cast<float>(segments);
            Add({ 0.5f * std::cos(a), -0.5f, 0.5f * std::sin(a) }, down, { 0, 0 }, color);
        }
        for (int i = 0; i < segments; ++i) Tri(centre, centre + 1 + i, centre + 2 + i);
        Transform(first, world);
    }

    void MeshBuilder::Sphere(FXMMATRIX world, XMFLOAT4 color, int slices, int stacks)
    {
        uint32_t first = Base();
        for (int j = 0; j <= stacks; ++j)
        {
            float v = static_cast<float>(j) / static_cast<float>(stacks);
            float phi = XM_PI * v;
            for (int i = 0; i <= slices; ++i)
            {
                float u = static_cast<float>(i) / static_cast<float>(slices);
                float th = XM_2PI * u;
                XMFLOAT3 n(std::sin(phi) * std::cos(th), std::cos(phi), std::sin(phi) * std::sin(th));
                Add({ n.x * 0.5f, n.y * 0.5f, n.z * 0.5f }, n, { u, v }, color);
            }
        }
        uint32_t row = static_cast<uint32_t>(slices + 1);
        for (int j = 0; j < stacks; ++j)
            for (int i = 0; i < slices; ++i)
            {
                uint32_t a = first + j * row + i;
                Tri(a, a + 1, a + row + 1);
                Tri(a, a + row + 1, a + row);
            }
        Transform(first, world);
    }

    void MeshBuilder::Lathe(FXMMATRIX world, std::vector<XMFLOAT2> const& profile, XMFLOAT4 color, int segments)
    {
        if (profile.size() < 2) return;
        uint32_t first = Base();
        uint32_t firstIndex = static_cast<uint32_t>(indices.size());
        uint32_t rows = static_cast<uint32_t>(profile.size());
        for (int i = 0; i <= segments; ++i)
        {
            float a = XM_2PI * static_cast<float>(i) / static_cast<float>(segments);
            float c = std::cos(a), s = std::sin(a);
            for (uint32_t k = 0; k < rows; ++k)
                Add({ profile[k].x * c, profile[k].y, profile[k].x * s }, { c, 0, s },
                    { static_cast<float>(i) / segments, static_cast<float>(k) / (rows - 1) }, color);
        }
        for (int i = 0; i < segments; ++i)
            for (uint32_t k = 0; k + 1 < rows; ++k)
            {
                uint32_t a = first + i * rows + k, b = first + (i + 1) * rows + k;
                Tri(a, a + 1, b + 1);
                Tri(a, b + 1, b);
            }
        SmoothNormals(first, firstIndex);
        Transform(first, world);
    }

    void MeshBuilder::Loft(FXMMATRIX world, std::vector<LoftSection> const& sections, XMFLOAT4 color, int ring, bool capEnds)
    {
        if (sections.size() < 2) return;
        uint32_t first = Base();
        uint32_t firstIndex = static_cast<uint32_t>(indices.size());
        uint32_t per = static_cast<uint32_t>(ring + 1);
        float total = sections.back().z - sections.front().z;
        for (size_t k = 0; k < sections.size(); ++k)
        {
            LoftSection const& s = sections[k];
            for (int i = 0; i <= ring; ++i)
            {
                float a = XM_2PI * static_cast<float>(i) / static_cast<float>(ring);
                float c = std::cos(a), sn = std::sin(a);
                float e = 2.0f / std::max(1.0f, s.power);
                float x = (c >= 0 ? 1.0f : -1.0f) * std::pow(std::fabs(c), e) * s.halfW;
                float yy = (sn >= 0 ? 1.0f : -1.0f) * std::pow(std::fabs(sn), e);
                if (yy < 0.0f) yy = std::max(yy, -1.0f + s.flatBottom);
                float y = s.y + yy * s.halfH;
                Add({ x, y, s.z }, { c, sn, 0 }, { static_cast<float>(i) / ring, total > 0 ? (s.z - sections.front().z) / total : 0.0f }, color);
            }
        }
        for (size_t k = 0; k + 1 < sections.size(); ++k)
            for (int i = 0; i < ring; ++i)
            {
                uint32_t a = first + static_cast<uint32_t>(k) * per + i, b = a + per;
                // Ring runs counter-clockwise seen from +Z; this winding faces outward.
                Tri(a, b + 1, b);
                Tri(a, a + 1, b + 1);
            }
        if (capEnds)
        {
            for (int end = 0; end < 2; ++end)
            {
                LoftSection const& s = end ? sections.back() : sections.front();
                uint32_t ringStart = first + (end ? static_cast<uint32_t>(sections.size() - 1) * per : 0u);
                uint32_t centre = Add({ 0, s.y, s.z }, { 0, 0, end ? 1.0f : -1.0f }, { 0.5f, 0.5f }, color);
                for (int i = 0; i < ring; ++i)
                {
                    if (end) Tri(centre, ringStart + i, ringStart + i + 1);
                    else Tri(centre, ringStart + i + 1, ringStart + i);
                }
            }
        }
        SmoothNormals(first, firstIndex);
        Transform(first, world);
    }

    void MeshBuilder::SmoothNormals(uint32_t firstVertex, uint32_t firstIndex)
    {
        for (size_t i = firstVertex; i < verts.size(); ++i) verts[i].normal = XMFLOAT3(0, 0, 0);
        for (size_t k = firstIndex; k + 2 < indices.size(); k += 3)
        {
            uint32_t a = indices[k], b = indices[k + 1], c = indices[k + 2];
            if (a < firstVertex || b < firstVertex || c < firstVertex) continue;
            XMVECTOR pa = XMLoadFloat3(&verts[a].pos), pb = XMLoadFloat3(&verts[b].pos), pc = XMLoadFloat3(&verts[c].pos);
            XMVECTOR n = XMVector3Cross(pb - pa, pc - pa);   // area weighted
            for (uint32_t idx : { a, b, c })
            {
                XMVECTOR acc = XMLoadFloat3(&verts[idx].normal) + n;
                XMStoreFloat3(&verts[idx].normal, acc);
            }
        }
        // Seams (the ring's first and last column share a position): average them.
        for (size_t i = firstVertex; i < verts.size(); ++i)
        {
            XMVECTOR n = XMLoadFloat3(&verts[i].normal);
            if (XMVectorGetX(XMVector3LengthSq(n)) < 1e-12f) n = XMVectorSet(0, 1, 0, 0);
            XMStoreFloat3(&verts[i].normal, XMVector3Normalize(n));
        }
    }

    void MeshBuilder::Append(MeshBuilder const& other, FXMMATRIX world)
    {
        uint32_t first = Base();
        verts.insert(verts.end(), other.verts.begin(), other.verts.end());
        for (uint32_t i : other.indices) indices.push_back(i + first);
        Transform(first, world);
    }

    void MeshBuilder::Bounds(XMFLOAT3& mn, XMFLOAT3& mx) const
    {
        mn = XMFLOAT3(FLT_MAX, FLT_MAX, FLT_MAX);
        mx = XMFLOAT3(-FLT_MAX, -FLT_MAX, -FLT_MAX);
        for (Vertex const& v : verts)
        {
            mn.x = std::min(mn.x, v.pos.x); mn.y = std::min(mn.y, v.pos.y); mn.z = std::min(mn.z, v.pos.z);
            mx.x = std::max(mx.x, v.pos.x); mx.y = std::max(mx.y, v.pos.y); mx.z = std::max(mx.z, v.pos.z);
        }
        if (verts.empty()) { mn = XMFLOAT3(0, 0, 0); mx = XMFLOAT3(0, 0, 0); }
    }
}

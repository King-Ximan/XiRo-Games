// XiRo: Redline - tracks (see Track.h).
#include "pch.h"
#include "Track.h"

using namespace DirectX;

namespace
{
    float Hash2(int x, int z)
    {
        uint32_t h = static_cast<uint32_t>(x) * 374761393u + static_cast<uint32_t>(z) * 668265263u;
        h = (h ^ (h >> 13)) * 1274126177u;
        return static_cast<float>((h ^ (h >> 16)) & 0xFFFFFF) / 16777215.0f;
    }

    float ValueNoise(float x, float z)
    {
        float fx = std::floor(x), fz = std::floor(z);
        int ix = static_cast<int>(fx), iz = static_cast<int>(fz);
        float tx = x - fx, tz = z - fz;
        tx = tx * tx * (3.0f - 2.0f * tx);
        tz = tz * tz * (3.0f - 2.0f * tz);
        float a = Hash2(ix, iz), b = Hash2(ix + 1, iz), c = Hash2(ix, iz + 1), d = Hash2(ix + 1, iz + 1);
        return (a + (b - a) * tx) + ((c + (d - c) * tx) - (a + (b - a) * tx)) * tz;
    }

    float Fbm(float x, float z, int octaves)
    {
        float v = 0.0f, amp = 0.5f;
        for (int i = 0; i < octaves; ++i)
        {
            v += amp * ValueNoise(x, z);
            x = x * 2.03f + 17.1f;
            z = z * 2.03f + 31.7f;
            amp *= 0.5f;
        }
        return v;
    }

    float Smooth(float a, float b, float x)
    {
        float t = std::clamp((x - a) / (b - a), 0.0f, 1.0f);
        return t * t * (3.0f - 2.0f * t);
    }

    XMFLOAT3 Add(XMFLOAT3 a, XMFLOAT3 b) { return { a.x + b.x, a.y + b.y, a.z + b.z }; }
    XMFLOAT3 Mul(XMFLOAT3 a, float k) { return { a.x * k, a.y * k, a.z * k }; }
    XMFLOAT3 Norm(XMFLOAT3 a)
    {
        float l = std::sqrt(a.x * a.x + a.y * a.y + a.z * a.z);
        return l > 1e-6f ? XMFLOAT3(a.x / l, a.y / l, a.z / l) : XMFLOAT3(0, 1, 0);
    }
    XMFLOAT3 Cross(XMFLOAT3 a, XMFLOAT3 b) { return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x }; }
    float Dot(XMFLOAT3 a, XMFLOAT3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
}

namespace Redline
{
    const wchar_t* Track::Name(TrackId id)
    {
        switch (id)
        {
        case TrackId::Harbour: return L"Victoria Harbour";
        case TrackId::City: return L"Xi World Streets";
        default: return L"Ridge Run";
        }
    }

    const wchar_t* Track::Blurb(TrackId id)
    {
        switch (id)
        {
        case TrackId::Harbour: return L"Night. Wet waterfront streets, a flyover and the skyline across the water.";
        case TrackId::City: return L"Dusk. XiRo's training-ground streets: hard corners and a hill street.";
        default: return L"Day. Off-road dirt over the hillside, with a jump on the crest.";
        }
    }

    TrackSample const& Track::At(int i) const
    {
        int n = static_cast<int>(m_samples.size());
        i %= n;
        if (i < 0) i += n;
        return m_samples[static_cast<size_t>(i)];
    }

    float Track::Wrap(float s) const
    {
        s = std::fmod(s, m_length);
        if (s < 0.0f) s += m_length;
        return s;
    }

    int Track::IndexAt(float s) const
    {
        return static_cast<int>(std::floor(Wrap(s) / m_ds)) % Count();
    }

    ScenePart& Track::Part(int material, float roughness, float metalness, bool shadow, bool transparent)
    {
        for (auto& p : parts)
            if (p.material == material && p.roughness == roughness && p.metalness == metalness && p.shadow == shadow && p.transparent == transparent)
                return p;
        parts.emplace_back();
        ScenePart& p = parts.back();
        p.material = material;
        p.roughness = roughness;
        p.metalness = metalness;
        p.shadow = shadow;
        p.transparent = transparent;
        return p;
    }

    // ---------------------------------------------------------------- centre line

    void Track::MakeCentreLine(std::vector<Ctrl> const& ctrl, bool rounded)
    {
        struct P { float x, z, y, hw; };
        std::vector<P> dense;
        size_t n = ctrl.size();
        if (rounded)
        {
            for (size_t i = 0; i < n; ++i)
            {
                Ctrl const& a = ctrl[(i + n - 1) % n];
                Ctrl const& b = ctrl[i];
                Ctrl const& c = ctrl[(i + 1) % n];
                float d1x = b.x - a.x, d1z = b.z - a.z, d2x = c.x - b.x, d2z = c.z - b.z;
                float l1 = std::sqrt(d1x * d1x + d1z * d1z), l2 = std::sqrt(d2x * d2x + d2z * d2z);
                if (l1 < 1e-3f || l2 < 1e-3f) { dense.push_back({ b.x, b.z, b.y, b.halfWidth }); continue; }
                d1x /= l1; d1z /= l1; d2x /= l2; d2z /= l2;
                float cosA = std::clamp(d1x * d2x + d1z * d2z, -1.0f, 1.0f);
                float phi = std::acos(cosA);
                if (phi < 0.01f || b.radius <= 0.0f) { dense.push_back({ b.x, b.z, b.y, b.halfWidth }); continue; }
                float t = b.radius * std::tan(phi * 0.5f);
                t = std::min(t, 0.45f * std::min(l1, l2));
                float r = t / std::tan(phi * 0.5f);
                float t1x = b.x - d1x * t, t1z = b.z - d1z * t;
                // Toward the inside of the turn: d2 without its part along d1.
                float nx = d2x - d1x * cosA, nz = d2z - d1z * cosA;
                float nl = std::sqrt(nx * nx + nz * nz);
                nx /= nl; nz /= nl;
                float ox = t1x + nx * r, oz = t1z + nz * r;
                float v1x = t1x - ox, v1z = t1z - oz;
                float sign = (d1x * d2z - d1z * d2x) > 0.0f ? 1.0f : -1.0f;
                int steps = std::max(3, static_cast<int>(phi * r / 2.0f));
                for (int k = 0; k <= steps; ++k)
                {
                    float ang = sign * phi * static_cast<float>(k) / static_cast<float>(steps);
                    float cs = std::cos(ang), sn = std::sin(ang);
                    dense.push_back({ ox + v1x * cs - v1z * sn, oz + v1x * sn + v1z * cs, b.y, b.halfWidth });
                }
            }
        }
        else
        {
            // Closed Catmull-Rom spline through the points.
            for (size_t i = 0; i < n; ++i)
            {
                Ctrl const& p0 = ctrl[(i + n - 1) % n];
                Ctrl const& p1 = ctrl[i];
                Ctrl const& p2 = ctrl[(i + 1) % n];
                Ctrl const& p3 = ctrl[(i + 2) % n];
                for (int k = 0; k < 24; ++k)
                {
                    float t = static_cast<float>(k) / 24.0f, t2 = t * t, t3 = t2 * t;
                    auto cr = [&](float a, float b, float c, float d)
                    {
                        return 0.5f * ((2.0f * b) + (-a + c) * t + (2.0f * a - 5.0f * b + 4.0f * c - d) * t2 + (-a + 3.0f * b - 3.0f * c + d) * t3);
                    };
                    dense.push_back({ cr(p0.x, p1.x, p2.x, p3.x), cr(p0.z, p1.z, p2.z, p3.z),
                                      p1.y + (p2.y - p1.y) * t, p1.halfWidth + (p2.halfWidth - p1.halfWidth) * t });
                }
            }
        }

        // Even spacing.
        std::vector<float> cum(dense.size() + 1, 0.0f);
        for (size_t i = 0; i < dense.size(); ++i)
        {
            P const& a = dense[i];
            P const& b = dense[(i + 1) % dense.size()];
            cum[i + 1] = cum[i] + std::sqrt((b.x - a.x) * (b.x - a.x) + (b.z - a.z) * (b.z - a.z));
        }
        float total = cum.back();
        int count = std::max(64, static_cast<int>(std::lround(total / 3.0f)));
        m_ds = total / static_cast<float>(count);
        m_length = total;
        m_samples.assign(static_cast<size_t>(count), TrackSample{});
        size_t seg = 0;
        for (int k = 0; k < count; ++k)
        {
            float s = static_cast<float>(k) * m_ds;
            while (seg + 1 < cum.size() - 1 && cum[seg + 1] < s) ++seg;
            float span = std::max(1e-4f, cum[seg + 1] - cum[seg]);
            float t = std::clamp((s - cum[seg]) / span, 0.0f, 1.0f);
            P const& a = dense[seg];
            P const& b = dense[(seg + 1) % dense.size()];
            TrackSample& ts = m_samples[static_cast<size_t>(k)];
            ts.c = XMFLOAT3(a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t);
            ts.halfWidth = a.hw + (b.hw - a.hw) * t;
        }

        // Smooth out kinks, then let heights and widths flow.
        auto smoothPass = [&](float k, bool xz, bool y, bool hw)
        {
            std::vector<TrackSample> copy = m_samples;
            int c = static_cast<int>(m_samples.size());
            for (int i = 0; i < c; ++i)
            {
                TrackSample const& p = copy[static_cast<size_t>((i + c - 1) % c)];
                TrackSample const& q = copy[static_cast<size_t>((i + 1) % c)];
                TrackSample& o = m_samples[static_cast<size_t>(i)];
                TrackSample const& m = copy[static_cast<size_t>(i)];
                if (xz)
                {
                    o.c.x = m.c.x + k * (0.5f * (p.c.x + q.c.x) - m.c.x);
                    o.c.z = m.c.z + k * (0.5f * (p.c.z + q.c.z) - m.c.z);
                }
                if (y) o.c.y = m.c.y + k * (0.5f * (p.c.y + q.c.y) - m.c.y);
                if (hw) o.halfWidth = m.halfWidth + k * (0.5f * (p.halfWidth + q.halfWidth) - m.halfWidth);
            }
        };
        for (int i = 0; i < 4; ++i) smoothPass(0.4f, true, false, false);
        for (int i = 0; i < 60; ++i) smoothPass(0.5f, false, true, true);
    }

    void Track::Finish()
    {
        int n = Count();
        std::vector<XMFLOAT3> flatFwd(static_cast<size_t>(n));
        for (int i = 0; i < n; ++i)
        {
            TrackSample& t = m_samples[static_cast<size_t>(i)];
            XMFLOAT3 a = At(i - 1).c, b = At(i + 1).c;
            t.fwd = Norm({ b.x - a.x, b.y - a.y, b.z - a.z });
            flatFwd[static_cast<size_t>(i)] = Norm({ t.fwd.x, 0.0f, t.fwd.z });
            t.s = static_cast<float>(i) * m_ds;
        }
        // Curvature: how fast the direction turns toward the right.
        std::vector<float> curv(static_cast<size_t>(n));
        for (int i = 0; i < n; ++i)
        {
            XMFLOAT3 f0 = flatFwd[static_cast<size_t>((i + n - 1) % n)], f1 = flatFwd[static_cast<size_t>((i + 1) % n)];
            XMFLOAT3 f = flatFwd[static_cast<size_t>(i)];
            XMFLOAT3 rightFlat(-f.z, 0.0f, f.x);
            curv[static_cast<size_t>(i)] = Dot({ f1.x - f0.x, 0.0f, f1.z - f0.z }, rightFlat) / (2.0f * m_ds);
        }
        for (int pass = 0; pass < 3; ++pass)
        {
            std::vector<float> c2 = curv;
            for (int i = 0; i < n; ++i)
                curv[static_cast<size_t>(i)] = (c2[static_cast<size_t>((i + n - 2) % n)] + c2[static_cast<size_t>((i + n - 1) % n)] + c2[static_cast<size_t>(i)] +
                                                c2[static_cast<size_t>((i + 1) % n)] + c2[static_cast<size_t>((i + 2) % n)]) / 5.0f;
        }
        float bankK = m_id == TrackId::City ? 0.0f : (m_id == TrackId::Hill ? 4.0f : 2.5f);
        float bankMax = m_id == TrackId::Hill ? 0.12f : 0.06f;
        for (int i = 0; i < n; ++i)
        {
            TrackSample& t = m_samples[static_cast<size_t>(i)];
            t.curvature = curv[static_cast<size_t>(i)];
            float bank = std::clamp(t.curvature * bankK, -bankMax, bankMax);
            XMFLOAT3 f = flatFwd[static_cast<size_t>(i)];
            XMFLOAT3 right(-f.z * std::cos(bank), -std::sin(bank), f.x * std::cos(bank));
            t.up = Norm(Cross(right, t.fwd));
            t.right = Norm(Cross(t.fwd, t.up));
        }

        // How fast a car with grip 1.0 can go, then braking room before each slow part.
        for (int i = 0; i < n; ++i)
        {
            TrackSample& t = m_samples[static_cast<size_t>(i)];
            float k = std::max(std::fabs(t.curvature), 1e-4f);
            t.maxSpeed = std::min(92.0f, std::sqrt(9.81f / k));   // grip 1.0; drivers scale it by their vehicle
        }
        for (int loop = 0; loop < 2; ++loop)
            for (int i = n - 1; i >= 0; --i)
            {
                TrackSample& t = m_samples[static_cast<size_t>(i)];
                float next = At(i + 1).maxSpeed;
                t.maxSpeed = std::min(t.maxSpeed, std::sqrt(next * next + 2.0f * 8.0f * m_ds));
            }

        // A racing line: toward the inside of corners, eased in and out.
        std::vector<float> line(static_cast<size_t>(n));
        for (int i = 0; i < n; ++i)
        {
            TrackSample const& t = m_samples[static_cast<size_t>(i)];
            float lim = std::max(0.0f, t.halfWidth - 2.2f);
            line[static_cast<size_t>(i)] = std::clamp(t.curvature * 300.0f, -lim, lim);
        }
        for (int pass = 0; pass < 4; ++pass)
        {
            std::vector<float> l2 = line;
            for (int i = 0; i < n; ++i)
            {
                float sum = 0.0f;
                for (int k = -8; k <= 8; ++k) sum += l2[static_cast<size_t>(((i + k) % n + n) % n)];
                line[static_cast<size_t>(i)] = sum / 17.0f;
            }
        }
        for (int i = 0; i < n; ++i)
        {
            TrackSample& t = m_samples[static_cast<size_t>(i)];
            float lim = std::max(0.0f, t.halfWidth - 2.0f);
            t.line = std::clamp(line[static_cast<size_t>(i)], -lim, lim);
        }

        // Kerbs on the corners.
        std::vector<bool> corner(static_cast<size_t>(n), false);
        for (int i = 0; i < n; ++i) corner[static_cast<size_t>(i)] = std::fabs(m_samples[static_cast<size_t>(i)].curvature) > 0.007f;
        for (int i = 0; i < n; ++i)
        {
            bool any = false;
            for (int k = -4; k <= 4 && !any; ++k) any = corner[static_cast<size_t>(((i + k) % n + n) % n)];
            m_samples[static_cast<size_t>(i)].curbs = any && m_id != TrackId::Hill;
        }

        // The map in the corner.
        outline.clear();
        mapMinX = mapMinZ = FLT_MAX;
        mapMaxX = mapMaxZ = -FLT_MAX;
        for (int i = 0; i < n; i += 3)
        {
            XMFLOAT3 c = m_samples[static_cast<size_t>(i)].c;
            outline.push_back({ c.x, c.z });
            mapMinX = std::min(mapMinX, c.x); mapMaxX = std::max(mapMaxX, c.x);
            mapMinZ = std::min(mapMinZ, c.z); mapMaxZ = std::max(mapMaxZ, c.z);
        }
    }

    // ---------------------------------------------------------------- the ground

    float Track::Raw(float x, float z) const
    {
        switch (m_id)
        {
        case TrackId::Harbour:
        {
            float sea = -6.0f * Smooth(36.0f, 70.0f, z);
            // The peak behind the city.
            float peak = 280.0f * Smooth(-520.0f, -1100.0f, z) * (0.55f + 0.45f * Fbm(x / 260.0f, z / 260.0f, 4));
            return sea + peak;
        }
        case TrackId::City:
            return 0.0f;
        default:
        {
            float h = 70.0f * Fbm(x / 260.0f + 3.1f, z / 260.0f + 7.7f, 5) + 18.0f * Fbm(x / 70.0f, z / 70.0f, 3);
            float d = std::sqrt((x - 160.0f) * (x - 160.0f) + (z - 220.0f) * (z - 220.0f));
            h += std::max(0.0f, d - 650.0f) * 0.45f;   // mountains around the valley
            return h - 40.0f;
        }
        }
    }

    void Track::BuildGround()
    {
        float margin = m_id == TrackId::Hill ? 700.0f : 620.0f;
        m_cell = 8.0f;
        m_gx0 = mapMinX - margin;
        m_gz0 = mapMinZ - margin;
        m_gw = static_cast<int>((mapMaxX - mapMinX + 2.0f * margin) / m_cell) + 1;
        m_gh = static_cast<int>((mapMaxZ - mapMinZ + 2.0f * margin) / m_cell) + 1;
        m_ground.assign(static_cast<size_t>(m_gw) * m_gh, 0.0f);
        m_groundDist.assign(static_cast<size_t>(m_gw) * m_gh, 1e6f);

        // Every other sample is close enough for the distance (3 m apart, 8 m cells).
        std::vector<XMFLOAT4> pts;
        for (int i = 0; i < Count(); i += 2)
        {
            TrackSample const& t = m_samples[static_cast<size_t>(i)];
            pts.push_back({ t.c.x, t.c.z, t.c.y, t.halfWidth });
        }
        float edge = m_id == TrackId::Hill ? 3.0f : m_runoff + 1.5f;
        float fade = m_id == TrackId::Hill ? 34.0f : 40.0f;
        float drop = 0.25f;
        for (int gz = 0; gz < m_gh; ++gz)
            for (int gx = 0; gx < m_gw; ++gx)
            {
                float x = m_gx0 + gx * m_cell, z = m_gz0 + gz * m_cell;
                float best = FLT_MAX;
                XMFLOAT4 nearest{};
                for (XMFLOAT4 const& p : pts)
                {
                    float dx = p.x - x, dz = p.y - z;
                    float d2 = dx * dx + dz * dz;
                    if (d2 < best) { best = d2; nearest = p; }
                }
                float d = std::sqrt(best);
                float w = Smooth(nearest.w + edge, nearest.w + edge + fade, d);
                float raw = Raw(x, z);
                size_t k = static_cast<size_t>(gz) * m_gw + gx;
                m_ground[k] = (nearest.z - drop) + (raw - (nearest.z - drop)) * w;
                m_groundDist[k] = d;
            }

        // The ground mesh.
        int mat = m_id == TrackId::Hill ? MatTerrain : MatConcrete;
        XMFLOAT4 col = m_id == TrackId::Hill ? XMFLOAT4(0.30f, 0.36f, 0.16f, 1.0f)
                     : (m_id == TrackId::City ? XMFLOAT4(0.30f, 0.29f, 0.28f, 1.0f) : XMFLOAT4(0.16f, 0.16f, 0.17f, 1.0f));
        ScenePart& part = Part(mat, 0.9f, 0.0f, true);
        MeshBuilder& m = part.mesh;
        uint32_t base = m.Base();
        for (int gz = 0; gz < m_gh; ++gz)
            for (int gx = 0; gx < m_gw; ++gx)
            {
                float x = m_gx0 + gx * m_cell, z = m_gz0 + gz * m_cell;
                auto h = [&](int ix, int iz)
                {
                    ix = std::clamp(ix, 0, m_gw - 1); iz = std::clamp(iz, 0, m_gh - 1);
                    return m_ground[static_cast<size_t>(iz) * m_gw + ix];
                };
                XMFLOAT3 n = Norm({ h(gx - 1, gz) - h(gx + 1, gz), 2.0f * m_cell, h(gx, gz - 1) - h(gx, gz + 1) });
                m.Add({ x, h(gx, gz), z }, n, { x, z }, col);
            }
        for (int gz = 0; gz + 1 < m_gh; ++gz)
            for (int gx = 0; gx + 1 < m_gw; ++gx)
            {
                uint32_t a = base + static_cast<uint32_t>(gz * m_gw + gx);
                if (env.water)
                {
                    float hmax = std::max({ m_ground[a - base], m_ground[a - base + 1], m_ground[a - base + m_gw], m_ground[a - base + m_gw + 1] });
                    if (hmax < env.waterLevel - 2.0f) continue;   // deep under the water
                }
                m.Tri(a, a + m_gw, a + m_gw + 1);
                m.Tri(a, a + m_gw + 1, a + 1);
            }
    }

    float Track::Ground(float x, float z) const
    {
        if (m_ground.empty()) return Raw(x, z);
        float fx = (x - m_gx0) / m_cell, fz = (z - m_gz0) / m_cell;
        if (fx < 0.0f || fz < 0.0f || fx >= m_gw - 1 || fz >= m_gh - 1) return Raw(x, z);
        int ix = static_cast<int>(fx), iz = static_cast<int>(fz);
        float tx = fx - ix, tz = fz - iz;
        auto h = [&](int a, int b) { return m_ground[static_cast<size_t>(b) * m_gw + a]; };
        float h0 = h(ix, iz) + (h(ix + 1, iz) - h(ix, iz)) * tx;
        float h1 = h(ix, iz + 1) + (h(ix + 1, iz + 1) - h(ix, iz + 1)) * tx;
        return h0 + (h1 - h0) * tz;
    }

    float Track::DistanceToRoad(float x, float z) const
    {
        if (m_groundDist.empty()) return 1e6f;
        float fx = (x - m_gx0) / m_cell, fz = (z - m_gz0) / m_cell;
        if (fx < 0.0f || fz < 0.0f || fx >= m_gw - 1 || fz >= m_gh - 1) return 1e6f;
        int ix = static_cast<int>(fx + 0.5f), iz = static_cast<int>(fz + 0.5f);
        return m_groundDist[static_cast<size_t>(iz) * m_gw + ix];
    }

    // ---------------------------------------------------------------- queries

    Contact Track::Query(XMFLOAT3 p, int hint) const
    {
        Contact c;
        int n = Count();
        auto d2At = [&](int i)
        {
            XMFLOAT3 q = At(i).c;
            return (q.x - p.x) * (q.x - p.x) + (q.z - p.z) * (q.z - p.z) + 0.25f * (q.y - p.y) * (q.y - p.y);
        };
        int best = 0;
        float bestD = FLT_MAX;
        if (hint >= 0)
        {
            for (int k = -20; k <= 40; ++k)
            {
                int i = ((hint + k) % n + n) % n;
                float d = d2At(i);
                if (d < bestD) { bestD = d; best = i; }
            }
        }
        if (hint < 0 || bestD > 70.0f * 70.0f)
        {
            for (int i = 0; i < n; ++i)
            {
                float d = d2At(i);
                if (d < bestD) { bestD = d; best = i; }
            }
        }
        // Between which two samples: project onto the segment ahead or behind.
        TrackSample const& a = At(best);
        XMFLOAT3 ff = Norm({ a.fwd.x, 0.0f, a.fwd.z });
        float along = (p.x - a.c.x) * ff.x + (p.z - a.c.z) * ff.z;
        int i0 = along >= 0.0f ? best : best - 1;
        i0 = (i0 % n + n) % n;
        TrackSample const& s0 = At(i0);
        TrackSample const& s1 = At(i0 + 1);
        float sx = s1.c.x - s0.c.x, sz = s1.c.z - s0.c.z;
        float len2 = std::max(1e-4f, sx * sx + sz * sz);
        float t = std::clamp(((p.x - s0.c.x) * sx + (p.z - s0.c.z) * sz) / len2, 0.0f, 1.0f);
        XMFLOAT3 cen(s0.c.x + sx * t, s0.c.y + (s1.c.y - s0.c.y) * t, s0.c.z + sz * t);
        XMFLOAT3 rgt = Norm({ s0.right.x + (s1.right.x - s0.right.x) * t, s0.right.y + (s1.right.y - s0.right.y) * t, s0.right.z + (s1.right.z - s0.right.z) * t });
        XMFLOAT3 upv = Norm({ s0.up.x + (s1.up.x - s0.up.x) * t, s0.up.y + (s1.up.y - s0.up.y) * t, s0.up.z + (s1.up.z - s0.up.z) * t });
        float hw = s0.halfWidth + (s1.halfWidth - s0.halfWidth) * t;
        float flatLen = std::max(1e-4f, std::sqrt(rgt.x * rgt.x + rgt.z * rgt.z));
        float lateral = ((p.x - cen.x) * rgt.x + (p.z - cen.z) * rgt.z) / flatLen;
        float roadY = cen.y + lateral * rgt.y / flatLen;

        c.index = i0;
        c.s = Wrap(s0.s + t * m_ds);
        c.lateral = lateral;
        c.normal = upv;
        c.height = roadY;
        c.grip = m_id == TrackId::Hill ? 0.86f : 1.0f;
        c.onRoad = true;
        float roadEdge = hw + 1.1f;
        float al = std::fabs(lateral);
        if (m_walls)
        {
            c.wallLimit = hw + m_runoff - 0.6f;
            if (al > roadEdge)
            {
                c.onRoad = false;
                c.height = roadY + m_sidewalkRise;
                c.grip = 0.85f;
                c.roughness = 0.15f;
            }
            else if (s0.curbs && al > hw - 0.05f)
            {
                c.curb = true;
                c.height = roadY + 0.04f;
                c.roughness = 0.5f;
            }
        }
        else
        {
            c.wallLimit = hw + 16.0f;
            if (al > roadEdge)
            {
                c.onRoad = false;
                float g = Ground(p.x, p.z);
                // The road strip sits a little above the ground; ease down onto it.
                float k = Smooth(roadEdge, roadEdge + 3.0f, al);
                c.height = roadY + (g - roadY) * k;
                float e = 1.0f;
                float gx = Ground(p.x + e, p.z) - Ground(p.x - e, p.z);
                float gz = Ground(p.x, p.z + e) - Ground(p.x, p.z - e);
                XMFLOAT3 gn = Norm({ -gx, 2.0f * e, -gz });
                c.normal = Norm({ upv.x + (gn.x - upv.x) * k, upv.y + (gn.y - upv.y) * k, upv.z + (gn.z - upv.z) * k });
                c.grip = 0.62f;
                c.roughness = 0.45f;
            }
            else
            {
                c.roughness = 0.12f;
            }
        }
        c.wall = al >= c.wallLimit;
        return c;
    }

    XMFLOAT3 Track::PointAt(float s, float lateral) const
    {
        s = Wrap(s);
        int i = IndexAt(s);
        float t = (s - At(i).s) / m_ds;
        if (t < 0.0f) t += m_length / m_ds;
        t = std::clamp(t, 0.0f, 1.0f);
        TrackSample const& a = At(i);
        TrackSample const& b = At(i + 1);
        XMFLOAT3 c(a.c.x + (b.c.x - a.c.x) * t, a.c.y + (b.c.y - a.c.y) * t, a.c.z + (b.c.z - a.c.z) * t);
        XMFLOAT3 r(a.right.x + (b.right.x - a.right.x) * t, a.right.y + (b.right.y - a.right.y) * t, a.right.z + (b.right.z - a.right.z) * t);
        return Add(c, Mul(r, lateral));
    }

    void Track::FrameAt(float s, XMFLOAT3& fwd, XMFLOAT3& right) const
    {
        int i = IndexAt(s);
        fwd = At(i).fwd;
        right = At(i).right;
    }

    float Track::SpeedAt(float s) const { return At(IndexAt(s)).maxSpeed; }
    float Track::LineAt(float s) const { return At(IndexAt(s)).line; }
    float Track::HalfWidthAt(float s) const { return At(IndexAt(s)).halfWidth; }

    GridSlot Track::Grid(int slot) const
    {
        int row = slot / 2, col = slot % 2;
        float s = Wrap(-(10.0f + row * 9.0f + col * 4.5f));
        float hw = HalfWidthAt(s);
        float lateral = (col == 0 ? -1.0f : 1.0f) * hw * 0.42f;
        GridSlot g;
        g.pos = PointAt(s, lateral);
        XMFLOAT3 f, r;
        FrameAt(s, f, r);
        g.heading = std::atan2(f.x, f.z);
        return g;
    }

    // ---------------------------------------------------------------- road, kerbs, barriers

    void Track::BuildRoad()
    {
        int n = Count();
        bool dirt = env.dirt;
        XMFLOAT4 roadCol = dirt ? XMFLOAT4(0.40f, 0.29f, 0.19f, 0.0f)
                         : (m_id == TrackId::Harbour ? XMFLOAT4(0.085f, 0.085f, 0.095f, 0.0f) : XMFLOAT4(0.12f, 0.12f, 0.125f, 0.0f));
        ScenePart& road = Part(dirt ? MatDirt : MatAsphalt, dirt ? 0.95f : 0.75f, 0.0f, false);
        ScenePart& curb = Part(MatCurb, 0.6f, 0.0f, false);
        ScenePart& walk = Part(MatConcrete, 0.85f, 0.0f, true);
        auto P = [&](int i, float lat, float dy)
        {
            TrackSample const& t = At(i);
            return XMFLOAT3(t.c.x + t.right.x * lat, t.c.y + t.right.y * lat + dy, t.c.z + t.right.z * lat);
        };
        // The road: four columns across, so the lighting follows the camber.
        const float cols[5] = { -1.0f, -0.5f, 0.0f, 0.5f, 1.0f };
        uint32_t base = road.mesh.Base();
        for (int k = 0; k <= n; ++k)
        {
            TrackSample const& t = At(k);
            float edge = t.halfWidth + 1.1f;
            for (float cfr : cols)
            {
                float lat = cfr * edge;
                XMFLOAT4 col = roadCol;
                col.w = t.halfWidth;   // the shader draws the edge lines from this
                road.mesh.Add(P(k, lat, 0.0f), t.up, { lat, static_cast<float>(k) * m_ds }, col);
            }
        }
        for (int k = 0; k < n; ++k)
            for (uint32_t c = 0; c < 4; ++c)
            {
                uint32_t a = base + static_cast<uint32_t>(k) * 5 + c, b = a + 5;
                road.mesh.Tri(a, b, b + 1);
                road.mesh.Tri(a, b + 1, a + 1);
            }

        // Kerbs: raised red and white strips on the corners.
        for (int k = 0; k < n; ++k)
        {
            TrackSample const& t0 = At(k);
            TrackSample const& t1 = At(k + 1);
            if (!t0.curbs || !t1.curbs) continue;
            for (int side = -1; side <= 1; side += 2)
            {
                float in0 = side * (t0.halfWidth - 0.05f), out0 = side * (t0.halfWidth + 1.1f);
                float in1 = side * (t1.halfWidth - 0.05f), out1 = side * (t1.halfWidth + 1.1f);
                float s0 = static_cast<float>(k) * m_ds, s1 = s0 + m_ds;
                XMFLOAT4 col(1, 1, 1, 1);
                if (side > 0) curb.mesh.Quad(P(k, in0, 0.04f), P(k + 1, in1, 0.04f), P(k + 1, out1, 0.03f), P(k, out0, 0.03f), col, { in0, s0 }, { in1, s1 }, { out1, s1 }, { out0, s0 });
                else curb.mesh.Quad(P(k, out0, 0.03f), P(k + 1, out1, 0.03f), P(k + 1, in1, 0.04f), P(k, in0, 0.04f), col, { out0, s0 }, { out1, s1 }, { in1, s1 }, { in0, s0 });
            }
        }

        if (m_walls)
        {
            // Pavements: a step up, then flat to the barrier.
            XMFLOAT4 walkCol = m_id == TrackId::Harbour ? XMFLOAT4(0.20f, 0.20f, 0.21f, 1.0f) : XMFLOAT4(0.42f, 0.41f, 0.40f, 1.0f);
            for (int k = 0; k < n; ++k)
                for (int side = -1; side <= 1; side += 2)
                {
                    TrackSample const& t0 = At(k);
                    TrackSample const& t1 = At(k + 1);
                    float e0 = side * (t0.halfWidth + 1.1f), e1 = side * (t1.halfWidth + 1.1f);
                    float w0 = side * (t0.halfWidth + m_runoff + 0.3f), w1 = side * (t1.halfWidth + m_runoff + 0.3f);
                    float r = m_sidewalkRise;
                    if (side > 0)
                    {
                        walk.mesh.Quad(P(k, e0, 0.0f), P(k + 1, e1, 0.0f), P(k + 1, e1, r), P(k, e0, r), walkCol);
                        walk.mesh.Quad(P(k, e0, r), P(k + 1, e1, r), P(k + 1, w1, r), P(k, w0, r), walkCol, { e0, 0 }, { e1, m_ds }, { w1, m_ds }, { w0, 0 });
                    }
                    else
                    {
                        walk.mesh.Quad(P(k, e0, r), P(k + 1, e1, r), P(k + 1, e1, 0.0f), P(k, e0, 0.0f), walkCol);
                        walk.mesh.Quad(P(k, w0, r), P(k + 1, w1, r), P(k + 1, e1, r), P(k, e0, r), walkCol, { w0, 0 }, { w1, m_ds }, { e1, m_ds }, { e0, 0 });
                    }
                }
        }
        else
        {
            // Off-road: a short skirt down from the dirt strip into the ground.
            ScenePart& skirt = Part(MatDirt, 0.95f, 0.0f, false);
            for (int k = 0; k < n; ++k)
                for (int side = -1; side <= 1; side += 2)
                {
                    TrackSample const& t0 = At(k);
                    TrackSample const& t1 = At(k + 1);
                    float e0 = side * (t0.halfWidth + 1.1f), e1 = side * (t1.halfWidth + 1.1f);
                    float o0 = side * (t0.halfWidth + 3.0f), o1 = side * (t1.halfWidth + 3.0f);
                    XMFLOAT4 col(0.36f, 0.27f, 0.18f, t0.halfWidth);
                    XMFLOAT3 a = P(k, e0, 0.0f), b = P(k + 1, e1, 0.0f);
                    XMFLOAT3 c = P(k + 1, o1, 0.0f), d = P(k, o0, 0.0f);
                    c.y = Ground(c.x, c.z) - 0.05f;
                    d.y = Ground(d.x, d.z) - 0.05f;
                    if (side > 0) skirt.mesh.Quad(a, b, c, d, col, { e0, 0 }, { e1, m_ds }, { o1, m_ds }, { o0, 0 });
                    else skirt.mesh.Quad(d, c, b, a, col, { o0, 0 }, { o1, m_ds }, { e1, m_ds }, { e0, 0 });
                }
        }
    }

    void Track::BuildBarriers()
    {
        int n = Count();
        auto P = [&](int i, float lat, float dy)
        {
            TrackSample const& t = At(i);
            return XMFLOAT3(t.c.x + t.right.x * lat, t.c.y + t.right.y * lat + dy, t.c.z + t.right.z * lat);
        };
        if (m_walls)
        {
            ScenePart& wall = Part(MatConcrete, 0.8f, 0.0f, true);
            ScenePart& led = Part(MatEmissive, 1.0f, 0.0f, false);
            XMFLOAT4 col = m_id == TrackId::Harbour ? XMFLOAT4(0.42f, 0.43f, 0.45f, 1.0f) : XMFLOAT4(0.62f, 0.60f, 0.57f, 1.0f);
            XMFLOAT4 ledCol = m_id == TrackId::Harbour ? XMFLOAT4(0.1f, 1.6f, 2.4f, 1.0f) : XMFLOAT4(2.4f, 0.6f, 0.15f, 1.0f);
            for (int k = 0; k < n; ++k)
                for (int side = -1; side <= 1; side += 2)
                {
                    TrackSample const& t0 = At(k);
                    TrackSample const& t1 = At(k + 1);
                    float i0 = side * (t0.halfWidth + m_runoff), i1 = side * (t1.halfWidth + m_runoff);
                    float o0 = side * (t0.halfWidth + m_runoff + 0.55f), o1 = side * (t1.halfWidth + m_runoff + 0.55f);
                    float r = m_sidewalkRise, h = 1.05f;
                    XMFLOAT3 ib0 = P(k, i0, r - 0.05f), ib1 = P(k + 1, i1, r - 0.05f), it0 = P(k, i0, r + h), it1 = P(k + 1, i1, r + h);
                    XMFLOAT3 ot0 = P(k, o0, r + h), ot1 = P(k + 1, o1, r + h), ob0 = P(k, o0, r - 1.0f), ob1 = P(k + 1, o1, r - 1.0f);
                    if (side > 0)
                    {
                        wall.mesh.Quad(ib0, it0, it1, ib1, col);
                        wall.mesh.Quad(it0, ot0, ot1, it1, col);
                        wall.mesh.Quad(ot0, ob0, ob1, ot1, col);
                    }
                    else
                    {
                        wall.mesh.Quad(ib1, it1, it0, ib0, col);
                        wall.mesh.Quad(it1, ot1, ot0, it0, col);
                        wall.mesh.Quad(ot1, ob1, ob0, ot0, col);
                    }
                    // A light strip along the inside top edge.
                    XMFLOAT3 l0 = P(k, i0 - side * 0.01f, r + h - 0.12f), l1 = P(k + 1, i1 - side * 0.01f, r + h - 0.12f);
                    XMFLOAT3 l2 = P(k + 1, i1 - side * 0.01f, r + h - 0.04f), l3 = P(k, i0 - side * 0.01f, r + h - 0.04f);
                    led.mesh.Quad(l0, l1, l2, l3, ledCol);
                }
        }
        else
        {
            // A post and rope fence well off the road.
            ScenePart& wood = Part(MatLit, 0.9f, 0.0f, true);
            ScenePart& tape = Part(MatLit, 0.5f, 0.0f, false);
            float lat = 0.0f;
            for (int k = 0; k < n; k += 3)
                for (int side = -1; side <= 1; side += 2)
                {
                    TrackSample const& t = At(k);
                    lat = side * (t.halfWidth + 15.0f);
                    XMFLOAT3 p = P(k, lat, 0.0f);
                    p.y = Ground(p.x, p.z);
                    wood.mesh.Box(XMMatrixScaling(0.14f, 1.3f, 0.14f) * XMMatrixTranslation(p.x, p.y + 0.55f, p.z), { 0.35f, 0.24f, 0.14f, 1 });
                    TrackSample const& t2 = At(k + 3);
                    XMFLOAT3 q = P(k + 3, side * (t2.halfWidth + 15.0f), 0.0f);
                    q.y = Ground(q.x, q.z);
                    XMFLOAT4 tc = (k / 3) % 2 ? XMFLOAT4(0.9f, 0.1f, 0.05f, 1) : XMFLOAT4(0.95f, 0.95f, 0.95f, 1);
                    tape.mesh.Quad({ p.x, p.y + 1.05f, p.z }, { q.x, q.y + 1.05f, q.z }, { q.x, q.y + 1.15f, q.z }, { p.x, p.y + 1.15f, p.z }, tc);
                }
        }
    }

    void Track::BuildStartLine()
    {
        ScenePart& lit = Part(MatLit, 0.5f, 0.0f, false);
        TrackSample const& t = At(0);
        float hw = t.halfWidth + 1.1f;
        for (int row = 0; row < 2; ++row)
            for (int c = 0; static_cast<float>(c) < 2.0f * hw; ++c)
            {
                bool white = (c + row) % 2 == 0;
                XMFLOAT4 col = white ? XMFLOAT4(0.9f, 0.9f, 0.9f, 1) : XMFLOAT4(0.03f, 0.03f, 0.03f, 1);
                float l0 = -hw + c, l1 = std::min(hw, l0 + 1.0f);
                float s0 = row * 1.0f, s1 = s0 + 1.0f;
                XMFLOAT3 a = PointAt(s0, l0), b = PointAt(s0, l1), cc = PointAt(s1, l1), d = PointAt(s1, l0);
                a.y += 0.02f; b.y += 0.02f; cc.y += 0.02f; d.y += 0.02f;
                lit.mesh.Quad(a, d, cc, b, col);
            }

        // The gantry over the line.
        ScenePart& metal = Part(MatLit, 0.35f, 0.9f, true);
        ScenePart& glow = Part(MatEmissive, 1.0f, 0.0f, false);
        float half = m_walls ? t.halfWidth + m_runoff - 0.2f : t.halfWidth + 4.0f;
        float heading = std::atan2(t.fwd.x, t.fwd.z);
        XMMATRIX frame = XMMatrixRotationY(heading) * XMMatrixTranslation(t.c.x, t.c.y, t.c.z);
        XMFLOAT4 dark(0.06f, 0.065f, 0.075f, 1);
        // Local frame: +X is left of the road (heading turns +Z forward; right is -X).
        for (int side = -1; side <= 1; side += 2)
            metal.mesh.Box(XMMatrixScaling(0.7f, 8.0f, 0.7f) * XMMatrixTranslation(side * half, 4.0f, 0.0f) * frame, dark);
        metal.mesh.Box(XMMatrixScaling(2.0f * half + 0.7f, 1.4f, 1.0f) * XMMatrixTranslation(0, 8.2f, 0) * frame, dark);
        XMFLOAT4 red(4.0f, 0.25f, 0.12f, 1), cyan(0.2f, 2.2f, 3.2f, 1);
        glow.mesh.Box(XMMatrixScaling(2.0f * half, 0.18f, 1.05f) * XMMatrixTranslation(0, 7.65f, 0) * frame, red);
        glow.mesh.Box(XMMatrixScaling(2.0f * half, 0.10f, 1.05f) * XMMatrixTranslation(0, 8.85f, 0) * frame, cyan);
        // Start lights: five pods on the beam.
        for (int i = 0; i < 5; ++i)
            glow.mesh.Box(XMMatrixScaling(0.5f, 0.5f, 0.3f) * XMMatrixTranslation((i - 2) * 1.1f, 8.2f, -0.55f) * frame, { 1.5f, 0.1f, 0.05f, 1 });
    }

    void Track::AddLampPost(float s, float side, XMFLOAT3 color)
    {
        ScenePart& metal = Part(MatLit, 0.4f, 0.8f, true);
        ScenePart& glow = Part(MatEmissive, 1.0f, 0.0f, false);
        float hw = HalfWidthAt(s);
        float lat = side * (hw + m_runoff - 0.7f);
        XMFLOAT3 base = PointAt(s, lat);
        base.y += m_sidewalkRise;
        XMFLOAT3 inward = PointAt(s, lat - side * 2.4f);
        inward.y = base.y;
        XMFLOAT4 grey(0.18f, 0.19f, 0.2f, 1);
        metal.mesh.Cylinder(XMMatrixScaling(0.24f, 8.0f, 0.24f) * XMMatrixTranslation(base.x, base.y + 4.0f, base.z), grey, 8, false);
        float dx = inward.x - base.x, dz = inward.z - base.z;
        float yaw = std::atan2(dx, dz);
        metal.mesh.Box(XMMatrixScaling(0.16f, 0.16f, 2.5f) * XMMatrixRotationY(yaw) * XMMatrixTranslation((base.x + inward.x) * 0.5f, base.y + 8.0f, (base.z + inward.z) * 0.5f), grey);
        glow.mesh.Box(XMMatrixScaling(0.45f, 0.12f, 0.8f) * XMMatrixRotationY(yaw) * XMMatrixTranslation(inward.x, base.y + 7.88f, inward.z),
                      { color.x * 6.0f, color.y * 6.0f, color.z * 6.0f, 1 });
        lamps.push_back({ { inward.x, base.y + 7.4f, inward.z }, color, 30.0f });
    }

    void Track::AddBuilding(XMFLOAT3 base, float w, float d, float h, float yaw, XMFLOAT4 color, bool neon)
    {
        ScenePart& facade = Part(MatFacade, 0.4f, 0.0f, true);
        XMMATRIX place = XMMatrixRotationY(yaw) * XMMatrixTranslation(base.x, base.y, base.z);
        facade.mesh.Box(XMMatrixScaling(w, h, d) * XMMatrixTranslation(0, h * 0.5f - 1.0f, 0) * place, color);
        ScenePart& roof = Part(MatLit, 0.7f, 0.2f, true);
        if (h > 30.0f) roof.mesh.Box(XMMatrixScaling(w * 0.4f, 3.0f, d * 0.35f) * XMMatrixTranslation(w * 0.12f, h + 0.5f, -d * 0.1f) * place, { 0.2f, 0.2f, 0.22f, 1 });
        ScenePart& glow = Part(MatEmissive, 1.0f, 0.0f, false);
        if (h > 110.0f)
        {
            roof.mesh.Cylinder(XMMatrixScaling(0.4f, 22.0f, 0.4f) * XMMatrixTranslation(0, h + 10.0f, 0) * place, { 0.3f, 0.3f, 0.32f, 1 }, 6, false);
            glow.mesh.Sphere(XMMatrixScaling(1.2f, 1.2f, 1.2f) * XMMatrixTranslation(0, h + 21.5f, 0) * place, { 6.0f, 0.2f, 0.1f, 1 }, 8, 6);
        }
        if (neon)
        {
            static const XMFLOAT4 colours[5] = { { 3.5f, 0.2f, 2.2f, 1 }, { 0.2f, 2.6f, 3.5f, 1 }, { 3.6f, 1.2f, 0.2f, 1 }, { 0.5f, 3.2f, 1.0f, 1 }, { 2.0f, 0.5f, 3.8f, 1 } };
            XMFLOAT4 c = colours[static_cast<int>(Rand() * 4.99f)];
            float band = Rand(0.55f, 0.9f) * h;
            glow.mesh.Box(XMMatrixScaling(w + 0.3f, 0.9f, d + 0.3f) * XMMatrixTranslation(0, band, 0) * place, c);
            glow.mesh.Box(XMMatrixScaling(0.5f, h * 0.7f, 0.5f) * XMMatrixTranslation(w * 0.5f, h * 0.4f, d * 0.5f) * place, c);
        }
    }

    void Track::AddArch(float s, XMFLOAT4 colorA, XMFLOAT4 colorB)
    {
        ScenePart& glow = Part(MatEmissive, 1.0f, 0.0f, false);
        ScenePart& metal = Part(MatLit, 0.35f, 0.9f, true);
        float hw = HalfWidthAt(s) + m_runoff;
        XMFLOAT3 c = PointAt(s, 0.0f);
        XMFLOAT3 f, r;
        FrameAt(s, f, r);
        float heading = std::atan2(f.x, f.z);
        XMMATRIX frame = XMMatrixRotationY(heading) * XMMatrixTranslation(c.x, c.y, c.z);
        const int segs = 14;
        for (int i = 0; i < segs; ++i)
        {
            float a0 = XM_PI * i / segs, a1 = XM_PI * (i + 1) / segs;
            float x0 = std::cos(a0) * hw, y0 = std::sin(a0) * 10.0f, x1 = std::cos(a1) * hw, y1 = std::sin(a1) * 10.0f;
            float mx = (x0 + x1) * 0.5f, my = (y0 + y1) * 0.5f;
            float len = std::sqrt((x1 - x0) * (x1 - x0) + (y1 - y0) * (y1 - y0));
            float rot = std::atan2(y1 - y0, x1 - x0);
            XMMATRIX seg = XMMatrixScaling(len + 0.1f, 0.5f, 0.5f) * XMMatrixRotationZ(rot) * XMMatrixTranslation(mx, my, 0.0f) * frame;
            metal.mesh.Box(XMMatrixScaling(1.0f, 1.6f, 1.6f) * seg, { 0.05f, 0.05f, 0.06f, 1 });
            glow.mesh.Box(XMMatrixTranslation(0, 0, 0.45f) * seg, i % 2 ? colorA : colorB);
            glow.mesh.Box(XMMatrixTranslation(0, 0, -0.45f) * seg, i % 2 ? colorB : colorA);
        }
    }

    void Track::AddTree(float x, float z, float size)
    {
        ScenePart& bark = Part(MatLit, 0.9f, 0.0f, true);
        ScenePart& leaves = Part(MatFoliage, 0.8f, 0.0f, true);
        float y = Ground(x, z);
        float g = Rand(0.75f, 1.1f);
        XMFLOAT4 green(0.10f * g, 0.22f * g, 0.08f * g, 1);
        bark.mesh.Cylinder(XMMatrixScaling(0.35f * size, 3.0f * size, 0.35f * size) * XMMatrixTranslation(x, y + 1.4f * size, z), { 0.24f, 0.16f, 0.1f, 1 }, 6, false);
        leaves.mesh.Cone(XMMatrixScaling(4.2f * size, 6.0f * size, 4.2f * size) * XMMatrixTranslation(x, y + 5.0f * size, z), green, 9);
        leaves.mesh.Cone(XMMatrixScaling(3.0f * size, 4.5f * size, 3.0f * size) * XMMatrixTranslation(x, y + 8.0f * size, z), green, 9);
    }

    // ---------------------------------------------------------------- the three tracks

    void Track::Build(TrackId id)
    {
        m_id = id;
        parts.clear();
        lamps.clear();
        m_rng = 0x9E3779B9u + static_cast<uint32_t>(id) * 7919u;
        switch (id)
        {
        case TrackId::Harbour: BuildHarbour(); break;
        case TrackId::City: BuildCity(); break;
        default: BuildHill(); break;
        }
        // Drop empty batches.
        parts.erase(std::remove_if(parts.begin(), parts.end(), [](ScenePart const& p) { return p.mesh.Empty(); }), parts.end());
    }

    void Track::BuildHarbour()
    {
        Environment& e = env;
        e.sunDir = Norm({ -0.35f, 0.42f, 0.84f });   // the moon over the water
        e.sunColor = { 0.30f, 0.36f, 0.52f };
        e.skyTop = { 0.004f, 0.007f, 0.022f };
        e.skyHorizon = { 0.05f, 0.05f, 0.10f };
        e.groundColor = { 0.02f, 0.02f, 0.03f };
        e.fogColor = { 0.035f, 0.04f, 0.075f };
        e.fogDensity = 0.0011f;
        e.night = 1.0f;
        e.ambient = 0.45f;
        e.exposure = 1.7f;
        e.wetness = 0.7f;
        e.water = true;
        e.waterLevel = -1.0f;
        e.dirt = false;
        m_walls = true;
        m_runoff = 4.5f;
        m_sidewalkRise = 0.15f;

        // Waterfront straight (start), the pier hairpin, up onto the flyover, the chicane, back down.
        std::vector<Ctrl> ctrl = {
            { 0, 6, 0, 7.5f, 0 },
            { 330, 6, 0, 7.5f, 60 },
            { 560, 0, 0, 7.5f, 90 },
            { 700, -110, 0, 7.0f, 45 },
            { 640, -240, 0, 7.5f, 28 },
            { 520, -200, 4, 7.0f, 60 },
            { 400, -165, 9, 7.0f, 120 },
            { 250, -190, 10, 7.0f, 150 },
            { 120, -235, 4, 7.0f, 60 },
            { 40, -170, 0, 7.0f, 22 },
            { -40, -200, 0, 7.0f, 22 },
            { -170, -160, 0, 7.5f, 50 },
            { -240, -60, 0, 7.5f, 45 },
            { -170, 6, 0, 7.5f, 40 },
        };
        MakeCentreLine(ctrl, true);
        Finish();
        BuildGround();
        BuildRoad();
        BuildBarriers();
        BuildStartLine();

        // The water and the sea wall.
        ScenePart& water = Part(MatWater, 0.05f, 0.0f, false);
        water.mesh.Quad({ -3500, e.waterLevel, 38 }, { -3500, e.waterLevel, 4000 }, { 4500, e.waterLevel, 4000 }, { 4500, e.waterLevel, 38 }, { 0.01f, 0.02f, 0.03f, 1 });
        ScenePart& concrete = Part(MatConcrete, 0.85f, 0.0f, true);
        concrete.mesh.Box(XMMatrixScaling(5000.0f, 5.0f, 3.0f) * XMMatrixTranslation(400.0f, -2.3f, 37.0f), { 0.25f, 0.25f, 0.26f, 1 });
        ScenePart& rail = Part(MatLit, 0.4f, 0.9f, true);
        rail.mesh.Box(XMMatrixScaling(1300.0f, 0.08f, 0.08f) * XMMatrixTranslation(250.0f, 1.2f, 36.2f), { 0.5f, 0.52f, 0.55f, 1 });
        for (float x = -400.0f; x < 900.0f; x += 4.0f)
            rail.mesh.Box(XMMatrixScaling(0.06f, 1.2f, 0.06f) * XMMatrixTranslation(x, 0.6f, 36.2f), { 0.5f, 0.52f, 0.55f, 1 });

        // The pier and its cranes.
        concrete.mesh.Box(XMMatrixScaling(170.0f, 3.0f, 120.0f) * XMMatrixTranslation(830.0f, -1.3f, 95.0f), { 0.22f, 0.22f, 0.23f, 1 });
        ScenePart& paint = Part(MatLit, 0.5f, 0.3f, true);
        ScenePart& glow = Part(MatEmissive, 1.0f, 0.0f, false);
        for (int i = 0; i < 3; ++i)
        {
            float x = 770.0f + i * 50.0f, z = 120.0f;
            XMFLOAT4 orange(0.75f, 0.28f, 0.06f, 1);
            for (int leg = 0; leg < 4; ++leg)
                paint.mesh.Box(XMMatrixScaling(1.2f, 42.0f, 1.2f) * XMMatrixTranslation(x + (leg % 2) * 14.0f - 7.0f, 21.0f, z + (leg / 2) * 14.0f - 7.0f), orange);
            paint.mesh.Box(XMMatrixScaling(3.0f, 3.0f, 95.0f) * XMMatrixTranslation(x, 43.0f, z + 15.0f), orange);
            paint.mesh.Box(XMMatrixScaling(16.0f, 5.0f, 16.0f) * XMMatrixTranslation(x, 39.0f, z), orange);
            glow.mesh.Sphere(XMMatrixScaling(1.0f, 1.0f, 1.0f) * XMMatrixTranslation(x, 46.0f, z + 60.0f), { 6.0f, 0.3f, 0.1f, 1 }, 8, 6);
        }
        // Ships on the water.
        for (int i = 0; i < 6; ++i)
        {
            float x = Rand(-900.0f, 1700.0f), z = Rand(220.0f, 520.0f), len = Rand(60.0f, 150.0f);
            float yaw = Rand(-0.4f, 0.4f) + XM_PIDIV2;
            XMMATRIX place = XMMatrixRotationY(yaw) * XMMatrixTranslation(x, e.waterLevel, z);
            paint.mesh.Box(XMMatrixScaling(len * 0.16f, 9.0f, len) * XMMatrixTranslation(0, 2.5f, 0) * place, { 0.12f, 0.13f, 0.16f, 1 });
            paint.mesh.Box(XMMatrixScaling(len * 0.13f, 8.0f, len * 0.25f) * XMMatrixTranslation(0, 10.5f, -len * 0.3f) * place, { 0.8f, 0.8f, 0.82f, 1 });
            for (int k = 0; k < 8; ++k)
                glow.mesh.Box(XMMatrixScaling(len * 0.165f, 0.3f, 0.6f) * XMMatrixTranslation(0, 6.0f, -len * 0.45f + k * len * 0.12f) * place, { 3.0f, 2.2f, 1.2f, 1 });
        }

        // The skyline across the water.
        for (int i = 0; i < 190; ++i)
        {
            float x = Rand(-1700.0f, 2500.0f), z = Rand(700.0f, 1250.0f);
            float h = Rand(40.0f, 150.0f) + (Rand() < 0.25f ? Rand(100.0f, 260.0f) : 0.0f);
            float w = Rand(26.0f, 70.0f), d = Rand(26.0f, 60.0f);
            float g = Rand(0.2f, 0.45f);
            AddBuilding({ x, Raw(x, z) < -1.0f ? 0.0f : Raw(x, z), z }, w, d, h, Rand(-0.3f, 0.3f), { g, g * 1.02f, g * 1.08f, Rand() }, Rand() < 0.35f);
        }
        // The city between the waterfront and the peak.
        for (int i = 0; i < 420; ++i)
        {
            float x = Rand(-900.0f, 1300.0f), z = Rand(-950.0f, 20.0f);
            float w = Rand(18.0f, 46.0f), d = Rand(18.0f, 40.0f);
            float clear = 7.5f + m_runoff + 4.0f + 0.75f * std::max(w, d);
            if (DistanceToRoad(x, z) < clear) continue;
            float h = Rand(18.0f, 80.0f) + (Rand() < 0.2f ? Rand(60.0f, 180.0f) : 0.0f);
            float g = Rand(0.18f, 0.42f);
            AddBuilding({ x, Ground(x, z), z }, w, d, h, Rand(-0.2f, 0.2f), { g, g, g * 1.05f, Rand() }, Rand() < 0.3f);
        }

        // Street lamps, and neon arches over the road.
        for (float s = 20.0f; s < m_length; s += 42.0f)
            AddLampPost(s, (static_cast<int>(s / 42.0f) % 2) ? 1.0f : -1.0f, { 1.0f, 0.72f, 0.42f });
        AddArch(m_length * 0.22f, { 3.6f, 0.15f, 2.4f, 1 }, { 0.15f, 2.4f, 3.6f, 1 });
        AddArch(m_length * 0.52f, { 0.15f, 2.4f, 3.6f, 1 }, { 3.6f, 1.2f, 0.1f, 1 });
        AddArch(m_length * 0.78f, { 3.6f, 0.15f, 2.4f, 1 }, { 3.6f, 1.2f, 0.1f, 1 });
    }

    void Track::BuildCity()
    {
        Environment& e = env;
        e.sunDir = Norm({ 0.62f, 0.13f, -0.77f });
        e.sunColor = { 2.7f, 1.45f, 0.75f };
        e.skyTop = { 0.08f, 0.12f, 0.30f };
        e.skyHorizon = { 0.95f, 0.52f, 0.32f };
        e.groundColor = { 0.18f, 0.13f, 0.11f };
        e.fogColor = { 0.62f, 0.44f, 0.40f };
        e.fogDensity = 0.0010f;
        e.night = 0.45f;
        e.ambient = 0.55f;
        e.exposure = 1.05f;
        e.wetness = 0.15f;
        e.water = false;
        e.dirt = false;
        m_walls = true;
        m_runoff = 5.5f;
        m_sidewalkRise = 0.15f;

        // Xi World's grid: long avenues, hard 90 degree corners and a hill street.
        std::vector<Ctrl> ctrl = {
            { 60, 0, 0, 7.5f, 0 },
            { 0, 0, 0, 7.5f, 24 },
            { 0, 420, 0, 7.5f, 22 },
            { -180, 420, 0, 7.0f, 20 },
            { -180, 660, 2, 7.0f, 26 },
            { 240, 660, 14, 7.5f, 30 },
            { 240, 300, 4, 7.5f, 22 },
            { 420, 300, 0, 7.0f, 20 },
            { 420, -120, 0, 7.5f, 28 },
            { 120, -120, 0, 7.5f, 24 },
        };
        MakeCentreLine(ctrl, true);
        Finish();
        BuildGround();
        BuildRoad();
        BuildBarriers();
        BuildStartLine();

        // Buildings shoulder to shoulder along the streets.
        for (int side = -1; side <= 1; side += 2)
        {
            float s = 0.0f;
            while (s < m_length)
            {
                float w = Rand(14.0f, 28.0f), d = Rand(16.0f, 30.0f);
                float hw = HalfWidthAt(s);
                float lat = side * (hw + m_runoff + 2.5f + d * 0.5f);
                XMFLOAT3 p = PointAt(s + w * 0.5f, lat);
                XMFLOAT3 f, r;
                FrameAt(s + w * 0.5f, f, r);
                float clear = hw + m_runoff + 1.5f + 0.55f * std::max(w, d);
                if (DistanceToRoad(p.x, p.z) > clear)
                {
                    bool downtown = p.x > 100.0f;
                    float h = Rand(16.0f, 55.0f) + (downtown ? Rand(20.0f, 110.0f) : 0.0f);
                    float g = Rand(0.35f, 0.62f);
                    XMFLOAT4 col(g, g * Rand(0.92f, 1.0f), g * Rand(0.85f, 1.0f), Rand());
                    AddBuilding({ p.x, Ground(p.x, p.z), p.z }, w, d, h, std::atan2(f.x, f.z), col, Rand() < 0.25f);
                }
                s += w + Rand(1.0f, 6.0f);
            }
        }
        // The rest of the city around the circuit.
        for (int i = 0; i < 380; ++i)
        {
            float x = Rand(mapMinX - 600.0f, mapMaxX + 600.0f), z = Rand(mapMinZ - 600.0f, mapMaxZ + 600.0f);
            float w = Rand(20.0f, 50.0f), d = Rand(20.0f, 50.0f);
            if (DistanceToRoad(x, z) < 45.0f + 0.75f * std::max(w, d)) continue;
            float h = Rand(20.0f, 90.0f) + (Rand() < 0.2f ? Rand(60.0f, 200.0f) : 0.0f);
            float g = Rand(0.3f, 0.6f);
            AddBuilding({ x, Ground(x, z), z }, w, d, h, 0.0f, { g, g, g * 0.95f, Rand() }, Rand() < 0.2f);
        }
        // Street lamps and pavement trees.
        for (float s = 15.0f; s < m_length; s += 48.0f)
            AddLampPost(s, (static_cast<int>(s / 48.0f) % 2) ? 1.0f : -1.0f, { 1.0f, 0.8f, 0.55f });
        ScenePart& leaves = Part(MatFoliage, 0.8f, 0.0f, true);
        ScenePart& bark = Part(MatLit, 0.9f, 0.0f, true);
        for (float s = 35.0f; s < m_length; s += 31.0f)
            for (int side = -1; side <= 1; side += 2)
            {
                if (std::fabs(At(IndexAt(s)).curvature) > 0.004f) continue;
                XMFLOAT3 p = PointAt(s, side * (HalfWidthAt(s) + m_runoff - 1.8f));
                p.y += m_sidewalkRise;
                bark.mesh.Cylinder(XMMatrixScaling(0.25f, 3.0f, 0.25f) * XMMatrixTranslation(p.x, p.y + 1.5f, p.z), { 0.25f, 0.17f, 0.1f, 1 }, 6, false);
                leaves.mesh.Sphere(XMMatrixScaling(3.6f, 3.2f, 3.6f) * XMMatrixTranslation(p.x, p.y + 4.2f, p.z), { 0.12f, 0.24f, 0.09f, 1 }, 10, 7);
            }
        AddArch(m_length * 0.35f, { 0.2f, 2.6f, 3.6f, 1 }, { 3.6f, 1.6f, 0.2f, 1 });
        AddArch(m_length * 0.68f, { 3.6f, 1.6f, 0.2f, 1 }, { 0.2f, 2.6f, 3.6f, 1 });
    }

    void Track::BuildHill()
    {
        Environment& e = env;
        e.sunDir = Norm({ -0.45f, 0.72f, 0.38f });
        e.sunColor = { 3.3f, 3.05f, 2.7f };
        e.skyTop = { 0.16f, 0.34f, 0.78f };
        e.skyHorizon = { 0.66f, 0.78f, 0.92f };
        e.groundColor = { 0.25f, 0.22f, 0.16f };
        e.fogColor = { 0.64f, 0.74f, 0.86f };
        e.fogDensity = 0.0006f;
        e.night = 0.0f;
        e.ambient = 1.0f;
        e.exposure = 0.85f;
        e.wetness = 0.0f;
        e.water = false;
        e.dirt = true;
        m_walls = false;
        m_runoff = 3.0f;
        m_sidewalkRise = 0.0f;

        std::vector<Ctrl> ctrl = {
            { 0, 0, 0, 6.5f, 0 }, { 140, 30, 0, 6.5f, 0 }, { 260, 20, 0, 7.0f, 0 }, { 400, -30, 0, 6.5f, 0 },
            { 540, 60, 0, 6.5f, 0 }, { 560, 200, 0, 7.0f, 0 }, { 500, 320, 0, 6.5f, 0 }, { 360, 380, 0, 6.5f, 0 },
            { 230, 300, 0, 6.0f, 0 }, { 130, 400, 0, 6.5f, 0 }, { -40, 470, 0, 7.0f, 0 }, { -190, 360, 0, 6.5f, 0 },
            { -240, 200, 0, 6.5f, 0 }, { -150, 70, 0, 6.5f, 0 },
        };
        MakeCentreLine(ctrl, false);
        // Follow the hillside, smoothly, then add the jump on the long crest.
        for (auto& t : m_samples) t.c.y = Raw(t.c.x, t.c.z) + 1.0f;
        int n = Count();
        for (int pass = 0; pass < 80; ++pass)
        {
            std::vector<TrackSample> copy = m_samples;
            for (int i = 0; i < n; ++i)
            {
                float sum = 0.0f;
                for (int k = -3; k <= 3; ++k) sum += copy[static_cast<size_t>(((i + k) % n + n) % n)].c.y;
                m_samples[static_cast<size_t>(i)].c.y = sum / 7.0f;
            }
        }
        float jump = m_length * 0.31f;
        for (int i = 0; i < n; ++i)
        {
            float s = i * m_ds;
            float d = s - jump;
            if (d > 0.0f && d < 26.0f) m_samples[static_cast<size_t>(i)].c.y += 2.4f * std::sin(XM_PI * d / 26.0f);
        }
        Finish();
        BuildGround();
        BuildRoad();
        BuildBarriers();
        BuildStartLine();

        // Pines over the hillside, rocks and hay bales.
        for (int i = 0; i < 1600; ++i)
        {
            float x = Rand(mapMinX - 500.0f, mapMaxX + 500.0f), z = Rand(mapMinZ - 500.0f, mapMaxZ + 500.0f);
            float d = DistanceToRoad(x, z);
            if (d < 14.0f || d > 600.0f) continue;
            AddTree(x, z, Rand(0.8f, 1.5f));
        }
        ScenePart& rock = Part(MatLit, 0.95f, 0.0f, true);
        for (int i = 0; i < 260; ++i)
        {
            float x = Rand(mapMinX - 300.0f, mapMaxX + 300.0f), z = Rand(mapMinZ - 300.0f, mapMaxZ + 300.0f);
            if (DistanceToRoad(x, z) < 11.0f) continue;
            float sz = Rand(0.8f, 3.5f), g = Rand(0.3f, 0.45f);
            rock.mesh.Sphere(XMMatrixScaling(sz * Rand(1.0f, 1.8f), sz * Rand(0.5f, 0.9f), sz) * XMMatrixRotationY(Rand(0.0f, 6.0f)) *
                             XMMatrixTranslation(x, Ground(x, z) + sz * 0.15f, z), { g, g * 0.96f, g * 0.9f, 1 }, 9, 6);
        }
        ScenePart& hay = Part(MatLit, 0.95f, 0.0f, true);
        for (int i = 0; i < Count(); i += 4)
        {
            TrackSample const& t = At(i);
            if (std::fabs(t.curvature) < 0.012f) continue;
            float side = t.curvature > 0.0f ? -1.0f : 1.0f;   // the outside of the corner
            XMFLOAT3 p = PointAt(t.s, side * (t.halfWidth + 6.0f));
            p.y = Ground(p.x, p.z);
            float yaw = std::atan2(t.fwd.x, t.fwd.z);
            hay.mesh.Cylinder(XMMatrixScaling(1.3f, 1.4f, 1.3f) * XMMatrixRotationZ(XM_PIDIV2) * XMMatrixRotationY(yaw) * XMMatrixTranslation(p.x, p.y + 0.65f, p.z),
                              { 0.72f, 0.6f, 0.3f, 1 }, 12, true);
        }
        // Flags on the jump.
        ScenePart& flag = Part(MatLit, 0.6f, 0.0f, true);
        for (int side = -1; side <= 1; side += 2)
        {
            XMFLOAT3 p = PointAt(jump + 13.0f, side * (HalfWidthAt(jump) + 3.0f));
            flag.mesh.Cylinder(XMMatrixScaling(0.08f, 5.0f, 0.08f) * XMMatrixTranslation(p.x, p.y + 2.5f, p.z), { 0.8f, 0.8f, 0.8f, 1 }, 6, false);
            flag.mesh.Box(XMMatrixScaling(0.05f, 1.0f, 1.6f) * XMMatrixTranslation(p.x, p.y + 4.4f, p.z + 0.8f), { 0.95f, 0.15f, 0.05f, 1 });
        }
    }
}

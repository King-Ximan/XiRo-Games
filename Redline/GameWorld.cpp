// XiRo: Redline - puts a track onto the GPU: its scenery split into blocks of about 250 m, so
// the parts out of view (and out of the shadow) aren't drawn.
#include "pch.h"
#include "Game.h"

#include <unordered_map>

using namespace DirectX;

namespace Redline
{
    void Game::LoadTrack(TrackId id)
    {
        if (id == m_loadedTrack && !m_chunks.empty()) return;
        LARGE_INTEGER t0, t1;
        QueryPerformanceCounter(&t0);
        m_track.Build(id);
        m_chunks.clear();
        const float cell = 250.0f;
        for (ScenePart const& part : m_track.parts)
        {
            MeshBuilder const& src = part.mesh;
            std::map<std::pair<int, int>, MeshBuilder> cells;
            std::map<std::pair<int, int>, std::unordered_map<uint32_t, uint32_t>> remaps;
            for (size_t k = 0; k + 2 < src.indices.size(); k += 3)
            {
                uint32_t a = src.indices[k], b = src.indices[k + 1], c = src.indices[k + 2];
                XMFLOAT3 pa = src.verts[a].pos, pb = src.verts[b].pos, pc = src.verts[c].pos;
                float cx = (pa.x + pb.x + pc.x) / 3.0f, cz = (pa.z + pb.z + pc.z) / 3.0f;
                std::pair<int, int> key(static_cast<int>(std::floor(cx / cell)), static_cast<int>(std::floor(cz / cell)));
                MeshBuilder& dst = cells[key];
                auto& remap = remaps[key];
                uint32_t out[3];
                uint32_t in[3] = { a, b, c };
                for (int j = 0; j < 3; ++j)
                {
                    auto it = remap.find(in[j]);
                    if (it != remap.end()) out[j] = it->second;
                    else
                    {
                        out[j] = static_cast<uint32_t>(dst.verts.size());
                        dst.verts.push_back(src.verts[in[j]]);
                        remap[in[j]] = out[j];
                    }
                }
                dst.Tri(out[0], out[1], out[2]);
            }
            for (auto const& kv : cells)
            {
                SceneChunk ch;
                ch.mesh = MakeMesh(kv.second);
                if (!ch.mesh.Ok()) continue;
                ch.material = part.material;
                ch.roughness = part.roughness;
                ch.metalness = part.metalness;
                ch.shadow = part.shadow;
                ch.transparent = part.transparent;
                m_chunks.push_back(std::move(ch));
            }
        }
        // The track's scenery data isn't needed on the CPU any more.
        for (auto& p : m_track.parts) { p.mesh.verts.clear(); p.mesh.verts.shrink_to_fit(); p.mesh.indices.clear(); p.mesh.indices.shrink_to_fit(); }
        m_loadedTrack = id;
        QueryPerformanceCounter(&t1);
        XiCrash::EventW(L"Track %s ready: %d blocks, %.0f m, %.2f s.", Track::Name(id), static_cast<int>(m_chunks.size()), m_track.Length(),
                        static_cast<double>(t1.QuadPart - t0.QuadPart) / static_cast<double>(m_freq.QuadPart ? m_freq.QuadPart : 1));
    }

    void Game::BuildSky()
    {
        MeshBuilder m;
        m.Sphere(XMMatrixScaling(2.0f, 2.0f, 2.0f), XMFLOAT4(1, 1, 1, 1), 32, 16);
        m_sky = MakeMesh(m);
    }
}

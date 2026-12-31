// XiRo: Lantern Over Victoria - device, render targets, meshes, models and quality scaling.
#include "pch.h"
#include "Game.h"
#include "GpuTypes.h"

// Compiled shader bytecode, generated at build time by FxCompile.
#include "SceneVS.h"
#include "SceneInstVS.h"
#include "SceneBendVS.h"
#include "ScenePS.h"
#include "ParticleVS.h"
#include "ParticlePS.h"
#include "RainVS.h"
#include "RainPS.h"
#include "PostVS.h"
#include "BloomPS.h"
#include "CompositePS.h"
#include "AoPS.h"
#include "FxaaPS.h"
#include "XrCopyPS.h"

#include <unordered_map>

using namespace DirectX;
using namespace winrt;
using namespace winrt::Windows::UI::Core;
using namespace winrt::Windows::Graphics::Display;

namespace
{
    struct Vertex
    {
        XMFLOAT3 position;
        XMFLOAT3 normal;
        XMFLOAT2 uv;
    };
    static_assert(sizeof(Vertex) == 32, "vertex layout must match the asset files");

    // Xi's XiRo.glb is one welded skin. Where each hand rests on its thigh, a small patch of the
    // thigh's outer surface came out in the arm part, so whenever an arm swung, that patch went with
    // it: a thin strip floating between the thigh and the arm, and a hole in the thigh. Any small
    // piece of an arm part that is joined to the rest of the body only through a leg goes back to
    // that leg. Parts are { start, count } ranges of 'indices', in body, arms, legs order.
    void ReturnThighPatches(const Vertex* verts, uint32_t vertexCount, std::vector<uint32_t>& indices,
                            uint32_t (&start)[5], uint32_t (&count)[5])
    {
        constexpr int LeftArm = 1, LeftLeg = 3;
        for (int p = 0; p < 5; ++p)
            if (count[p] % 3 != 0 || static_cast<uint64_t>(start[p]) + count[p] > indices.size()) return;
        for (uint32_t i : indices)
            if (i >= vertexCount) return;

        // Weld vertices that share a position (seams split them for normals and texture).
        std::vector<uint32_t> weld(vertexCount);
        std::unordered_map<uint64_t, uint32_t> byPosition;
        byPosition.reserve(vertexCount);
        for (uint32_t v = 0; v < vertexCount; ++v)
        {
            auto q = [](float f) { return static_cast<uint64_t>(std::lround(f * 10000.0f) + (1 << 20)) & 0x1FFFFF; };
            uint64_t key = (q(verts[v].position.x) << 42) | (q(verts[v].position.y) << 21) | q(verts[v].position.z);
            weld[v] = byPosition.emplace(key, static_cast<uint32_t>(byPosition.size())).first->second;
        }
        size_t weldCount = byPosition.size();

        // Which parts use each welded vertex.
        std::vector<uint8_t> usedBy(weldCount, 0);
        for (int p = 0; p < 5; ++p)
            for (uint32_t k = start[p]; k < start[p] + count[p]; ++k) usedBy[weld[indices[k]]] |= static_cast<uint8_t>(1u << p);

        std::vector<std::vector<uint32_t>> tris(5);
        for (int p = 0; p < 5; ++p) tris[p].assign(indices.begin() + start[p], indices.begin() + start[p] + count[p]);

        std::vector<uint32_t> parent(weldCount);
        auto find = [&](uint32_t x)
        {
            while (parent[x] != x) { parent[x] = parent[parent[x]]; x = parent[x]; }
            return x;
        };
        bool changed = false;
        for (int side = 0; side < 2; ++side)
        {
            int arm = LeftArm + side, leg = LeftLeg + side;
            auto& armTris = tris[arm];
            for (uint32_t w = 0; w < weldCount; ++w) parent[w] = w;
            for (size_t k = 0; k < armTris.size(); k += 3)
            {
                uint32_t a = find(weld[armTris[k]]), b = find(weld[armTris[k + 1]]), c = find(weld[armTris[k + 2]]);
                parent[b] = a;
                parent[find(c)] = find(a);
            }
            // Size each connected piece and note the pieces that touch the leg.
            std::vector<uint32_t> pieceTris(weldCount, 0);
            std::vector<uint8_t> touchesLeg(weldCount, 0);
            for (size_t k = 0; k < armTris.size(); k += 3)
            {
                uint32_t root = find(weld[armTris[k]]);
                ++pieceTris[root];
                for (int j = 0; j < 3; ++j)
                    if (usedBy[weld[armTris[k + j]]] & (1u << leg)) touchesLeg[root] = 1;
            }
            size_t armTriCount = armTris.size() / 3;
            std::vector<uint32_t> keep, give;
            for (size_t k = 0; k < armTris.size(); k += 3)
            {
                uint32_t root = find(weld[armTris[k]]);
                bool patch = touchesLeg[root] && pieceTris[root] * 20 < armTriCount;   // never the arm itself
                auto& to = patch ? give : keep;
                to.insert(to.end(), armTris.begin() + k, armTris.begin() + k + 3);
            }
            if (give.empty()) continue;
            armTris = std::move(keep);
            tris[leg].insert(tris[leg].end(), give.begin(), give.end());
            changed = true;
        }
        if (!changed) return;

        indices.clear();
        for (int p = 0; p < 5; ++p)
        {
            start[p] = static_cast<uint32_t>(indices.size());
            count[p] = static_cast<uint32_t>(tris[p].size());
            indices.insert(indices.end(), tris[p].begin(), tris[p].end());
        }
    }

    bool ReadPackageFile(const wchar_t* relativePath, std::vector<uint8_t>& out)
    {
        try
        {
            std::wstring path(winrt::Windows::ApplicationModel::Package::Current().InstalledLocation().Path().c_str());
            path += L"\\";
            path += relativePath;
            FILE* f = nullptr;
            if (_wfopen_s(&f, path.c_str(), L"rb") != 0 || !f) return false;
            fseek(f, 0, SEEK_END);
            long size = ftell(f);
            fseek(f, 0, SEEK_SET);
            if (size <= 0) { fclose(f); return false; }
            out.resize(static_cast<size_t>(size));
            size_t got = fread(out.data(), 1, out.size(), f);
            fclose(f);
            return got == out.size();
        }
        catch (...)
        {
            return false;
        }
    }

    struct Reader
    {
        std::vector<uint8_t> const& data;
        size_t pos = 0;
        bool ok = true;
        template <typename T> T Get()
        {
            T value{};
            if (pos + sizeof(T) > data.size()) { ok = false; return value; }
            memcpy(&value, data.data() + pos, sizeof(T));
            pos += sizeof(T);
            return value;
        }
        const uint8_t* Take(size_t bytes)
        {
            if (pos + bytes > data.size()) { ok = false; return nullptr; }
            const uint8_t* p = data.data() + pos;
            pos += bytes;
            return p;
        }
    };
}

namespace Lantern
{
    void Game::Initialize(CoreWindow const& window)
    {
        m_window = window;
        m_keys.Attach(window);
        QueryPerformanceFrequency(&m_freq);
        QueryPerformanceCounter(&m_lastTick);

        DetectTier();
        XiCrash::EventW(L"Startup: device %s, quality tier %d.", m_deviceName ? m_deviceName : L"?", static_cast<int>(m_tier));
        XiCrash::Event("Startup: graphics device.");
        CreateDevice();
        XiCrash::Gpu(m_device.get(), static_cast<int>(m_featureLevel));
        XiCrash::Event("Startup: shaders.");
        CreateShaders();
        XiCrash::Event("Startup: meshes and states.");
        CreateMeshes();
        CreateStates();
        XiCrash::Event("Startup: XiRo and the sword.");
        LoadRobot();
        LoadSword();
        XiCrash::Event("Startup: Victoria Harbour.");
        BuildWorld();
        XiCrash::Event("Startup: quality settings and screen buffers.");
        ApplyQuality();
        XiCrash::Event("Startup: screen %u x %u, drawing at %u x %u.", m_width, m_height, m_renderW, m_renderH);

        XiCrash::Event("Startup: sound.");
        m_audio.Initialize();
        XiCrash::Event("Startup: saved progress.");
        LoadProgress();
        XiCrash::Event("Startup: voice commands.");
        m_voice.Initialize();
        m_state = State::Title;
        m_fade = 1.0f;
        m_fadeTarget = 0.0f;
        StartChapter(0);
        m_state = State::Title;
    }

    // Series X gets the most: supersampling, 4K shadows, the densest rain. Series S keeps the
    // same effects at a lower resolution so it holds 60 frames a second.
    void Game::DetectTier()
    {
        m_tier = Tier::SeriesX;
        m_deviceName = L"PC";
        try
        {
            std::wstring form(winrt::Windows::System::Profile::AnalyticsInfo::DeviceForm().c_str());
            std::wstring family(winrt::Windows::System::Profile::AnalyticsInfo::VersionInfo().DeviceFamily().c_str());
            if (form.find(L"Series X") != std::wstring::npos) { m_tier = Tier::SeriesX; m_deviceName = L"Xbox Series X"; }
            else if (form.find(L"Series S") != std::wstring::npos) { m_tier = Tier::SeriesS; m_deviceName = L"Xbox Series S"; }
            else if (family.find(L"Xbox") != std::wstring::npos)
            {
                // Unknown Xbox: Xbox One family or a form string we do not know.
                bool oneX = form.find(L"One X") != std::wstring::npos;
                m_tier = oneX ? Tier::SeriesS : Tier::One;
                m_deviceName = oneX ? L"Xbox One X" : L"Xbox";
            }
        }
        catch (...)
        {
        }
    }

    void Game::ApplyQuality()
    {
        Tier t = m_tier;
        if (m_quality == Quality::Fidelity && t == Tier::SeriesS) t = Tier::SeriesX;
        UINT shadow = 2048;
        switch (t)
        {
        case Tier::SeriesX: m_maxScale = 1.5f; m_minScale = 0.8f; shadow = 4096; m_rainCount = 30000; m_reflections = true; break;
        case Tier::SeriesS: m_maxScale = 1.0f; m_minScale = 0.6f; shadow = 2048; m_rainCount = 15000; m_reflections = true; break;
        default:            m_maxScale = 0.8f; m_minScale = 0.6f; shadow = 1024; m_rainCount = 6000;  m_reflections = false; break;
        }
        if (m_quality == Quality::Performance)
        {
            m_maxScale = std::min(m_maxScale, 0.9f);
            m_minScale = std::min(m_minScale, 0.6f);
            shadow = std::min<UINT>(shadow, 2048);
            m_rainCount /= 2;
        }
        m_renderScale = std::min(m_renderScale, m_maxScale);
        if (m_renderScale < m_minScale) m_renderScale = m_maxScale;
        if (shadow != m_shadowSize || !m_shadowDsv)
        {
            m_shadowSize = shadow;
            CreateShadowMap();
        }
        CreateSizeDependentResources();
    }

    void Game::CreateDevice()
    {
        UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
        D3D_FEATURE_LEVEL levels[] = { D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_1, D3D_FEATURE_LEVEL_10_0 };
        m_device = nullptr;
        m_context = nullptr;
        check_hresult(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, flags, levels, ARRAYSIZE(levels),
            D3D11_SDK_VERSION, m_device.put(), &m_featureLevel, m_context.put()));

        D2D1_FACTORY_OPTIONS options{};
        m_d2dFactory = nullptr;
        check_hresult(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, __uuidof(ID2D1Factory1), &options, m_d2dFactory.put_void()));
        auto dxgiDevice = m_device.as<IDXGIDevice>();
        m_d2dDevice = nullptr;
        m_d2d = nullptr;
        check_hresult(m_d2dFactory->CreateDevice(dxgiDevice.get(), m_d2dDevice.put()));
        check_hresult(m_d2dDevice->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, m_d2d.put()));

        if (!m_dw)
        {
            check_hresult(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), reinterpret_cast<::IUnknown**>(m_dw.put())));
            auto font = [&](float size, DWRITE_FONT_WEIGHT weight, com_ptr<IDWriteTextFormat>& out)
            {
                check_hresult(m_dw->CreateTextFormat(L"Segoe UI", nullptr, weight, DWRITE_FONT_STYLE_NORMAL,
                    DWRITE_FONT_STRETCH_NORMAL, size, L"en-us", out.put()));
            };
            font(76.0f, DWRITE_FONT_WEIGHT_BLACK, m_fontHuge);
            font(34.0f, DWRITE_FONT_WEIGHT_BOLD, m_fontTitle);
            font(24.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD, m_fontText);
            font(19.0f, DWRITE_FONT_WEIGHT_NORMAL, m_fontSmall);
            font(26.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD, m_fontCentre);
            font(34.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD, m_fontSubtitleLarge);
            m_fontSubtitleLarge->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
            m_fontSubtitleLarge->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP);
            m_fontCentre->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
            m_fontHuge->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
            m_fontText->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP);
            m_fontCentre->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP);
        }

        auto brush = [&](float r, float g, float b, float a, com_ptr<ID2D1SolidColorBrush>& out)
        {
            out = nullptr;
            check_hresult(m_d2d->CreateSolidColorBrush(D2D1::ColorF(r, g, b, a), out.put()));
        };
        brush(0.92f, 0.95f, 1.0f, 1.0f, m_brushText);
        brush(0.2f, 0.9f, 1.0f, 1.0f, m_brushCyan);
        brush(1.0f, 0.74f, 0.25f, 1.0f, m_brushGold);
        brush(0.0f, 0.02f, 0.05f, 0.62f, m_brushPanel);
        brush(1.0f, 0.25f, 0.2f, 1.0f, m_brushRed);
        brush(0.6f, 0.66f, 0.75f, 1.0f, m_brushDim);
        brush(0.35f, 1.0f, 0.5f, 1.0f, m_brushGreen);
        brush(0.0f, 0.0f, 0.0f, 0.82f, m_brushBlack);

        for (auto& t : m_timers)
        {
            D3D11_QUERY_DESC qd{};
            qd.Query = D3D11_QUERY_TIMESTAMP_DISJOINT;
            t.disjoint = nullptr; t.begin = nullptr; t.end = nullptr; t.pending = false;
            m_device->CreateQuery(&qd, t.disjoint.put());
            qd.Query = D3D11_QUERY_TIMESTAMP;
            m_device->CreateQuery(&qd, t.begin.put());
            m_device->CreateQuery(&qd, t.end.put());
        }
    }

    void Game::CreateShaders()
    {
        m_sceneVS = nullptr; m_sceneInstVS = nullptr; m_particleVS = nullptr; m_rainVS = nullptr; m_postVS = nullptr;
        m_scenePS = nullptr; m_particlePS = nullptr; m_rainPS = nullptr; m_bloomPS = nullptr; m_compositePS = nullptr;
        check_hresult(m_device->CreateVertexShader(g_SceneVS, sizeof(g_SceneVS), nullptr, m_sceneVS.put()));
        check_hresult(m_device->CreateVertexShader(g_SceneInstVS, sizeof(g_SceneInstVS), nullptr, m_sceneInstVS.put()));
        m_sceneBendVS = nullptr;
        check_hresult(m_device->CreateVertexShader(g_SceneBendVS, sizeof(g_SceneBendVS), nullptr, m_sceneBendVS.put()));
        check_hresult(m_device->CreateVertexShader(g_ParticleVS, sizeof(g_ParticleVS), nullptr, m_particleVS.put()));
        check_hresult(m_device->CreateVertexShader(g_RainVS, sizeof(g_RainVS), nullptr, m_rainVS.put()));
        check_hresult(m_device->CreateVertexShader(g_PostVS, sizeof(g_PostVS), nullptr, m_postVS.put()));
        check_hresult(m_device->CreatePixelShader(g_ScenePS, sizeof(g_ScenePS), nullptr, m_scenePS.put()));
        check_hresult(m_device->CreatePixelShader(g_ParticlePS, sizeof(g_ParticlePS), nullptr, m_particlePS.put()));
        check_hresult(m_device->CreatePixelShader(g_RainPS, sizeof(g_RainPS), nullptr, m_rainPS.put()));
        check_hresult(m_device->CreatePixelShader(g_BloomPS, sizeof(g_BloomPS), nullptr, m_bloomPS.put()));
        check_hresult(m_device->CreatePixelShader(g_CompositePS, sizeof(g_CompositePS), nullptr, m_compositePS.put()));
        m_aoPS = nullptr; m_fxaaPS = nullptr;
        check_hresult(m_device->CreatePixelShader(g_AoPS, sizeof(g_AoPS), nullptr, m_aoPS.put()));
        check_hresult(m_device->CreatePixelShader(g_FxaaPS, sizeof(g_FxaaPS), nullptr, m_fxaaPS.put()));
        m_xrCopyPS = nullptr;
        check_hresult(m_device->CreatePixelShader(g_XrCopyPS, sizeof(g_XrCopyPS), nullptr, m_xrCopyPS.put()));

        D3D11_INPUT_ELEMENT_DESC scene[] =
        {
            { "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0,  D3D11_INPUT_PER_VERTEX_DATA, 0 },
            { "NORMAL",   0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0 },
            { "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT,    0, 24, D3D11_INPUT_PER_VERTEX_DATA, 0 },
        };
        m_sceneLayout = nullptr;
        check_hresult(m_device->CreateInputLayout(scene, ARRAYSIZE(scene), g_SceneVS, sizeof(g_SceneVS), m_sceneLayout.put()));

        D3D11_INPUT_ELEMENT_DESC inst[] =
        {
            { "POSITION",  0, DXGI_FORMAT_R32G32B32_FLOAT,    0, 0,  D3D11_INPUT_PER_VERTEX_DATA, 0 },
            { "NORMAL",    0, DXGI_FORMAT_R32G32B32_FLOAT,    0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0 },
            { "TEXCOORD",  0, DXGI_FORMAT_R32G32_FLOAT,       0, 24, D3D11_INPUT_PER_VERTEX_DATA, 0 },
            { "INSTROW",   0, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 0,  D3D11_INPUT_PER_INSTANCE_DATA, 1 },
            { "INSTROW",   1, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 16, D3D11_INPUT_PER_INSTANCE_DATA, 1 },
            { "INSTROW",   2, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 32, D3D11_INPUT_PER_INSTANCE_DATA, 1 },
            { "INSTCOLOR", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 48, D3D11_INPUT_PER_INSTANCE_DATA, 1 },
        };
        m_instLayout = nullptr;
        check_hresult(m_device->CreateInputLayout(inst, ARRAYSIZE(inst), g_SceneInstVS, sizeof(g_SceneInstVS), m_instLayout.put()));

        D3D11_INPUT_ELEMENT_DESC part[] =
        {
            { "PPOS",   0, DXGI_FORMAT_R32G32B32_FLOAT,    0, 0,  D3D11_INPUT_PER_INSTANCE_DATA, 1 },
            { "PSZ",    0, DXGI_FORMAT_R32_FLOAT,          0, 12, D3D11_INPUT_PER_INSTANCE_DATA, 1 },
            { "PVEL",   0, DXGI_FORMAT_R32G32B32_FLOAT,    0, 16, D3D11_INPUT_PER_INSTANCE_DATA, 1 },
            { "PKIND",  0, DXGI_FORMAT_R32_FLOAT,          0, 28, D3D11_INPUT_PER_INSTANCE_DATA, 1 },
            { "PCOLOR", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 32, D3D11_INPUT_PER_INSTANCE_DATA, 1 },
        };
        m_particleLayout = nullptr;
        check_hresult(m_device->CreateInputLayout(part, ARRAYSIZE(part), g_ParticleVS, sizeof(g_ParticleVS), m_particleLayout.put()));
    }

    void Game::CreateMeshes()
    {
        auto make = [&](std::vector<Vertex> const& v, std::vector<uint16_t> const& i, Mesh& m)
        {
            D3D11_BUFFER_DESC vd{};
            vd.ByteWidth = static_cast<UINT>(v.size() * sizeof(Vertex));
            vd.Usage = D3D11_USAGE_IMMUTABLE;
            vd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
            D3D11_SUBRESOURCE_DATA vs{ v.data(), 0, 0 };
            m.vb = nullptr;
            check_hresult(m_device->CreateBuffer(&vd, &vs, m.vb.put()));
            D3D11_BUFFER_DESC id{};
            id.ByteWidth = static_cast<UINT>(i.size() * sizeof(uint16_t));
            id.Usage = D3D11_USAGE_IMMUTABLE;
            id.BindFlags = D3D11_BIND_INDEX_BUFFER;
            D3D11_SUBRESOURCE_DATA is{ i.data(), 0, 0 };
            m.ib = nullptr;
            check_hresult(m_device->CreateBuffer(&id, &is, m.ib.put()));
            m.count = static_cast<UINT>(i.size());
        };

        // Unit cube, flat normals per face.
        {
            std::vector<Vertex> v;
            std::vector<uint16_t> idx;
            const XMFLOAT3 normals[6] = { {1,0,0}, {-1,0,0}, {0,1,0}, {0,-1,0}, {0,0,1}, {0,0,-1} };
            for (int f = 0; f < 6; ++f)
            {
                XMVECTOR n = XMLoadFloat3(&normals[f]);
                XMVECTOR u = (f < 2) ? XMVectorSet(0, 1, 0, 0) : (f < 4) ? XMVectorSet(0, 0, 1, 0) : XMVectorSet(1, 0, 0, 0);
                XMVECTOR w = XMVector3Cross(n, u);
                const float su[4] = { -1, 1, 1, -1 };
                const float sv[4] = { -1, -1, 1, 1 };
                uint16_t base = static_cast<uint16_t>(v.size());
                for (int c = 0; c < 4; ++c)
                {
                    XMVECTOR p = XMVectorScale(XMVectorAdd(XMVectorAdd(n, XMVectorScale(u, su[c])), XMVectorScale(w, sv[c])), 0.5f);
                    Vertex vert{};
                    XMStoreFloat3(&vert.position, p);
                    vert.normal = normals[f];
                    vert.uv = XMFLOAT2(su[c] * 0.5f + 0.5f, sv[c] * 0.5f + 0.5f);
                    v.push_back(vert);
                }
                const uint16_t quad[6] = { 0, 1, 2, 0, 2, 3 };
                for (uint16_t q : quad) idx.push_back(static_cast<uint16_t>(base + q));
            }
            make(v, idx, m_meshes[static_cast<int>(MeshKind::Cube)]);
        }
        // Sphere, radius 0.5.
        {
            std::vector<Vertex> v;
            std::vector<uint16_t> idx;
            const int rings = 18, segs = 28;
            for (int r = 0; r <= rings; ++r)
            {
                float phi = XM_PI * r / rings;
                for (int g = 0; g <= segs; ++g)
                {
                    float th = XM_2PI * g / segs;
                    XMFLOAT3 n(std::sin(phi) * std::cos(th), std::cos(phi), std::sin(phi) * std::sin(th));
                    v.push_back({ XMFLOAT3(n.x * 0.5f, n.y * 0.5f, n.z * 0.5f), n, XMFLOAT2(static_cast<float>(g) / segs, static_cast<float>(r) / rings) });
                }
            }
            for (int r = 0; r < rings; ++r)
                for (int g = 0; g < segs; ++g)
                {
                    uint16_t a = static_cast<uint16_t>(r * (segs + 1) + g);
                    uint16_t b = static_cast<uint16_t>(a + segs + 1);
                    idx.insert(idx.end(), { a, b, static_cast<uint16_t>(a + 1), static_cast<uint16_t>(a + 1), b, static_cast<uint16_t>(b + 1) });
                }
            make(v, idx, m_meshes[static_cast<int>(MeshKind::Sphere)]);
        }
        // Cylinder (radius 0.5, height 1) and cone (top radius small, open), both along Y.
        for (int kind = 0; kind < 2; ++kind)
        {
            std::vector<Vertex> v;
            std::vector<uint16_t> idx;
            const int segs = 24;
            float topR = kind == 0 ? 0.5f : 0.03f;
            float slope = (0.5f - topR);
            for (int g = 0; g <= segs; ++g)
            {
                float th = XM_2PI * g / segs;
                float c = std::cos(th), s = std::sin(th);
                XMVECTOR nn = XMVector3Normalize(XMVectorSet(c, slope, s, 0));
                XMFLOAT3 n;
                XMStoreFloat3(&n, nn);
                v.push_back({ XMFLOAT3(c * 0.5f, -0.5f, s * 0.5f), n, XMFLOAT2(static_cast<float>(g) / segs, 1.0f) });
                v.push_back({ XMFLOAT3(c * topR, 0.5f, s * topR), n, XMFLOAT2(static_cast<float>(g) / segs, 0.0f) });
            }
            for (int g = 0; g < segs; ++g)
            {
                uint16_t a = static_cast<uint16_t>(g * 2);
                idx.insert(idx.end(), { a, static_cast<uint16_t>(a + 1), static_cast<uint16_t>(a + 2),
                                        static_cast<uint16_t>(a + 1), static_cast<uint16_t>(a + 3), static_cast<uint16_t>(a + 2) });
            }
            if (kind == 0)
            {
                for (int cap = 0; cap < 2; ++cap)
                {
                    float y = cap ? 0.5f : -0.5f;
                    XMFLOAT3 n(0.0f, cap ? 1.0f : -1.0f, 0.0f);
                    uint16_t centre = static_cast<uint16_t>(v.size());
                    v.push_back({ XMFLOAT3(0.0f, y, 0.0f), n, XMFLOAT2(0.5f, 0.5f) });
                    for (int g = 0; g <= segs; ++g)
                    {
                        float th = XM_2PI * g / segs;
                        v.push_back({ XMFLOAT3(std::cos(th) * 0.5f, y, std::sin(th) * 0.5f), n, XMFLOAT2(0.5f, 0.5f) });
                    }
                    for (int g = 0; g < segs; ++g)
                        idx.insert(idx.end(), { centre, static_cast<uint16_t>(centre + 1 + g), static_cast<uint16_t>(centre + 2 + g) });
                }
            }
            make(v, idx, m_meshes[kind == 0 ? static_cast<int>(MeshKind::Cylinder) : static_cast<int>(MeshKind::Cone)]);
        }

        // Particle instances (rewritten every frame).
        D3D11_BUFFER_DESC pd{};
        pd.ByteWidth = static_cast<UINT>(m_particleCapacity * sizeof(ParticleGpu));
        pd.Usage = D3D11_USAGE_DYNAMIC;
        pd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
        pd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        m_particleBuffer = nullptr;
        check_hresult(m_device->CreateBuffer(&pd, nullptr, m_particleBuffer.put()));
        m_towersDirty = true;
    }

    void Game::UpdateTowerBuffer()
    {
        if (!m_towersDirty || m_towers.empty()) return;
        D3D11_BUFFER_DESC d{};
        d.ByteWidth = static_cast<UINT>(m_towers.size() * sizeof(TowerInstance));
        d.Usage = D3D11_USAGE_IMMUTABLE;
        d.BindFlags = D3D11_BIND_VERTEX_BUFFER;
        D3D11_SUBRESOURCE_DATA s{ m_towers.data(), 0, 0 };
        m_towerBuffer = nullptr;
        check_hresult(m_device->CreateBuffer(&d, &s, m_towerBuffer.put()));
        m_towersDirty = false;
    }

    void Game::CreateStates()
    {
        auto cb = [&](UINT bytes, com_ptr<ID3D11Buffer>& out)
        {
            D3D11_BUFFER_DESC d{};
            d.ByteWidth = bytes;
            d.Usage = D3D11_USAGE_DEFAULT;
            d.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
            out = nullptr;
            check_hresult(m_device->CreateBuffer(&d, nullptr, out.put()));
        };
        cb(sizeof(FrameConstants), m_frameCB);
        cb(sizeof(ObjectConstants), m_objectCB);
        cb(sizeof(PostConstants), m_postCB);
        cb(sizeof(BendConstants), m_bendCB);

        D3D11_BLEND_DESC bd{};
        bd.RenderTarget[0].BlendEnable = TRUE;
        bd.RenderTarget[0].SrcBlend = D3D11_BLEND_SRC_ALPHA;
        bd.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
        bd.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
        bd.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;
        bd.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_ZERO;
        bd.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
        bd.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
        m_alphaBlend = nullptr;
        check_hresult(m_device->CreateBlendState(&bd, m_alphaBlend.put()));
        bd.RenderTarget[0].SrcBlend = D3D11_BLEND_ONE;
        bd.RenderTarget[0].DestBlend = D3D11_BLEND_ONE;
        m_addBlend = nullptr;
        check_hresult(m_device->CreateBlendState(&bd, m_addBlend.put()));

        D3D11_DEPTH_STENCIL_DESC dd{};
        dd.DepthEnable = TRUE;
        dd.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
        dd.DepthFunc = D3D11_COMPARISON_LESS_EQUAL;
        m_depthReadOnly = nullptr;
        check_hresult(m_device->CreateDepthStencilState(&dd, m_depthReadOnly.put()));
        dd.DepthEnable = FALSE;
        m_depthOff = nullptr;
        check_hresult(m_device->CreateDepthStencilState(&dd, m_depthOff.put()));

        D3D11_RASTERIZER_DESC rs{};
        rs.FillMode = D3D11_FILL_SOLID;
        rs.CullMode = D3D11_CULL_NONE;
        rs.DepthClipEnable = TRUE;
        m_rasterNoCull = nullptr;
        check_hresult(m_device->CreateRasterizerState(&rs, m_rasterNoCull.put()));
        rs.DepthBias = 1200;
        rs.SlopeScaledDepthBias = 2.0f;
        rs.DepthBiasClamp = 0.01f;
        m_rasterShadow = nullptr;
        check_hresult(m_device->CreateRasterizerState(&rs, m_rasterShadow.put()));

        D3D11_SAMPLER_DESC sd{};
        sd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
        sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_WRAP;
        sd.MaxLOD = FLT_MAX;
        sd.ComparisonFunc = D3D11_COMPARISON_NEVER;
        m_linearWrap = nullptr;
        check_hresult(m_device->CreateSamplerState(&sd, m_linearWrap.put()));
        sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
        m_linearClamp = nullptr;
        check_hresult(m_device->CreateSamplerState(&sd, m_linearClamp.put()));
        sd.Filter = D3D11_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT;
        sd.ComparisonFunc = D3D11_COMPARISON_LESS_EQUAL;
        sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_BORDER;
        sd.BorderColor[0] = sd.BorderColor[1] = sd.BorderColor[2] = sd.BorderColor[3] = 1.0f;
        m_shadowCmp = nullptr;
        check_hresult(m_device->CreateSamplerState(&sd, m_shadowCmp.put()));

        const uint32_t white = 0xFFFFFFFFu;
        D3D11_TEXTURE2D_DESC td{};
        td.Width = td.Height = 1;
        td.MipLevels = td.ArraySize = 1;
        td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        td.SampleDesc.Count = 1;
        td.Usage = D3D11_USAGE_IMMUTABLE;
        td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        D3D11_SUBRESOURCE_DATA init{ &white, 4, 0 };
        com_ptr<ID3D11Texture2D> tex;
        check_hresult(m_device->CreateTexture2D(&td, &init, tex.put()));
        m_whiteTex = nullptr;
        check_hresult(m_device->CreateShaderResourceView(tex.get(), nullptr, m_whiteTex.put()));
    }

    void Game::CreateShadowMap()
    {
        m_shadowDsv = nullptr;
        m_shadowSrv = nullptr;
        D3D11_TEXTURE2D_DESC td{};
        td.Width = td.Height = m_shadowSize;
        td.MipLevels = td.ArraySize = 1;
        td.Format = DXGI_FORMAT_R32_TYPELESS;
        td.SampleDesc.Count = 1;
        td.Usage = D3D11_USAGE_DEFAULT;
        td.BindFlags = D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE;
        com_ptr<ID3D11Texture2D> tex;
        check_hresult(m_device->CreateTexture2D(&td, nullptr, tex.put()));
        D3D11_DEPTH_STENCIL_VIEW_DESC dv{};
        dv.Format = DXGI_FORMAT_D32_FLOAT;
        dv.ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D;
        check_hresult(m_device->CreateDepthStencilView(tex.get(), &dv, m_shadowDsv.put()));
        D3D11_SHADER_RESOURCE_VIEW_DESC sv{};
        sv.Format = DXGI_FORMAT_R32_FLOAT;
        sv.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
        sv.Texture2D.MipLevels = 1;
        check_hresult(m_device->CreateShaderResourceView(tex.get(), &sv, m_shadowSrv.put()));
    }

    void Game::ReleaseSizeDependentResources()
    {
        if (m_d2d) m_d2d->SetTarget(nullptr);
        m_d2dTarget = nullptr;
        if (m_context) m_context->OMSetRenderTargets(0, nullptr, nullptr);
        m_backRtv = nullptr;
        m_hdrTex = nullptr; m_hdrRtv = nullptr; m_hdrSrv = nullptr; m_depthDsv = nullptr; m_depthSrv = nullptr;
        m_aoRtv = nullptr; m_aoSrv = nullptr; m_ldrRtv = nullptr; m_ldrSrv = nullptr;
        m_reflRtv = nullptr; m_reflSrv = nullptr; m_reflDsv = nullptr;
        for (int i = 0; i < 4; ++i) { m_bloomRtv[i] = nullptr; m_bloomSrv[i] = nullptr; }
        if (m_context) m_context->Flush();
    }

    void Game::CreateSizeDependentResources()
    {
        auto bounds = m_window.Bounds();
        float dpi = DisplayInformation::GetForCurrentView().LogicalDpi();
        UINT winW = std::max<UINT>(1, static_cast<UINT>(std::lround(bounds.Width * dpi / 96.0f)));
        UINT winH = std::max<UINT>(1, static_cast<UINT>(std::lround(bounds.Height * dpi / 96.0f)));
        // The swap chain can be larger than the window: on Xbox this is how a game outputs
        // 1440p or 4K while the app window stays 1080p.
        ChooseOutputSize(winW, winH, m_width, m_height);
        m_hudScale = static_cast<float>(m_height) / 1080.0f;

        ReleaseSizeDependentResources();

        if (m_swapChain)
        {
            HRESULT hr = m_swapChain->ResizeBuffers(2, m_width, m_height, DXGI_FORMAT_B8G8R8A8_UNORM, 0);
            if (hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET)
            {
                XiCrash::DeviceLost("resizing the screen", hr, m_device.get());
                HandleDeviceLost();
                return;
            }
            check_hresult(hr);
        }
        else
        {
            auto dxgiDevice = m_device.as<IDXGIDevice1>();
            com_ptr<IDXGIAdapter> adapter;
            check_hresult(dxgiDevice->GetAdapter(adapter.put()));
            com_ptr<IDXGIFactory2> factory;
            check_hresult(adapter->GetParent(__uuidof(IDXGIFactory2), factory.put_void()));
            DXGI_SWAP_CHAIN_DESC1 desc{};
            desc.Width = m_width;
            desc.Height = m_height;
            desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
            desc.SampleDesc.Count = 1;
            desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
            desc.BufferCount = 2;
            desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
            desc.Scaling = DXGI_SCALING_STRETCH;
            desc.AlphaMode = DXGI_ALPHA_MODE_IGNORE;
            check_hresult(factory->CreateSwapChainForCoreWindow(m_device.get(), winrt::get_unknown(m_window), &desc, nullptr, m_swapChain.put()));
            dxgiDevice->SetMaximumFrameLatency(1);
        }

        com_ptr<ID3D11Texture2D> back;
        check_hresult(m_swapChain->GetBuffer(0, __uuidof(ID3D11Texture2D), back.put_void()));
        check_hresult(m_device->CreateRenderTargetView(back.get(), nullptr, m_backRtv.put()));

        com_ptr<IDXGISurface> surface;
        check_hresult(m_swapChain->GetBuffer(0, __uuidof(IDXGISurface), surface.put_void()));
        D2D1_BITMAP_PROPERTIES1 props = D2D1::BitmapProperties1(
            D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW,
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE), 96.0f, 96.0f);
        check_hresult(m_d2d->CreateBitmapFromDxgiSurface(surface.get(), &props, m_d2dTarget.put()));
        m_d2d->SetTarget(m_d2dTarget.get());

        CreateRenderTargets();
    }

    void Game::CreateRenderTargets()
    {
        // Keep the largest target within what the console can afford: 4K on Series X,
        // 1440p on Series S, 1080p on older consoles. Dynamic resolution works below that.
        float capW = m_tier == Tier::SeriesX ? 3840.0f : (m_tier == Tier::SeriesS ? 2560.0f : 1920.0f);
        if (m_quality == Quality::Fidelity && m_tier == Tier::SeriesS) capW = 2560.0f;
        float maxScale = std::min(m_maxScale, capW / static_cast<float>(m_width));
        maxScale = std::max(maxScale, 0.5f);
        m_maxScale = maxScale;
        m_renderScale = std::clamp(m_renderScale, m_minScale, m_maxScale);
        m_maxW = std::max<UINT>(1, static_cast<UINT>(m_width * m_maxScale + 0.5f));
        m_maxH = std::max<UINT>(1, static_cast<UINT>(m_height * m_maxScale + 0.5f));

        auto colour = [&](UINT w, UINT h, DXGI_FORMAT fmt, com_ptr<ID3D11RenderTargetView>& rtv, com_ptr<ID3D11ShaderResourceView>& srv, com_ptr<ID3D11Texture2D>* keep)
        {
            D3D11_TEXTURE2D_DESC td{};
            td.Width = w; td.Height = h;
            td.MipLevels = td.ArraySize = 1;
            td.Format = fmt;
            td.SampleDesc.Count = 1;
            td.Usage = D3D11_USAGE_DEFAULT;
            td.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
            com_ptr<ID3D11Texture2D> tex;
            check_hresult(m_device->CreateTexture2D(&td, nullptr, tex.put()));
            rtv = nullptr; srv = nullptr;
            check_hresult(m_device->CreateRenderTargetView(tex.get(), nullptr, rtv.put()));
            check_hresult(m_device->CreateShaderResourceView(tex.get(), nullptr, srv.put()));
            if (keep) *keep = tex;
        };
        auto depth = [&](UINT w, UINT h, com_ptr<ID3D11DepthStencilView>& dsv)
        {
            D3D11_TEXTURE2D_DESC td{};
            td.Width = w; td.Height = h;
            td.MipLevels = td.ArraySize = 1;
            td.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
            td.SampleDesc.Count = 1;
            td.Usage = D3D11_USAGE_DEFAULT;
            td.BindFlags = D3D11_BIND_DEPTH_STENCIL;
            com_ptr<ID3D11Texture2D> tex;
            check_hresult(m_device->CreateTexture2D(&td, nullptr, tex.put()));
            dsv = nullptr;
            check_hresult(m_device->CreateDepthStencilView(tex.get(), nullptr, dsv.put()));
        };

        colour(m_maxW, m_maxH, DXGI_FORMAT_R16G16B16A16_FLOAT, m_hdrRtv, m_hdrSrv, &m_hdrTex);
        {
            // Scene depth that ambient occlusion can also read.
            D3D11_TEXTURE2D_DESC td{};
            td.Width = m_maxW; td.Height = m_maxH;
            td.MipLevels = td.ArraySize = 1;
            td.Format = DXGI_FORMAT_R24G8_TYPELESS;
            td.SampleDesc.Count = 1;
            td.Usage = D3D11_USAGE_DEFAULT;
            td.BindFlags = D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE;
            com_ptr<ID3D11Texture2D> tex;
            check_hresult(m_device->CreateTexture2D(&td, nullptr, tex.put()));
            D3D11_DEPTH_STENCIL_VIEW_DESC dv{};
            dv.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
            dv.ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D;
            m_depthDsv = nullptr;
            check_hresult(m_device->CreateDepthStencilView(tex.get(), &dv, m_depthDsv.put()));
            D3D11_SHADER_RESOURCE_VIEW_DESC sv{};
            sv.Format = DXGI_FORMAT_R24_UNORM_X8_TYPELESS;
            sv.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
            sv.Texture2D.MipLevels = 1;
            m_depthSrv = nullptr;
            check_hresult(m_device->CreateShaderResourceView(tex.get(), &sv, m_depthSrv.put()));
        }
        m_aoW = std::max<UINT>(8, m_width / 2);
        m_aoH = std::max<UINT>(8, m_height / 2);
        colour(m_aoW, m_aoH, DXGI_FORMAT_R8_UNORM, m_aoRtv, m_aoSrv, nullptr);
        colour(m_width, m_height, DXGI_FORMAT_R8G8B8A8_UNORM, m_ldrRtv, m_ldrSrv, nullptr);

        m_reflW = std::max<UINT>(16, m_width / 2);
        m_reflH = std::max<UINT>(16, m_height / 2);
        colour(m_reflW, m_reflH, DXGI_FORMAT_R16G16B16A16_FLOAT, m_reflRtv, m_reflSrv, nullptr);
        depth(m_reflW, m_reflH, m_reflDsv);

        for (int level = 0; level < 2; ++level)
        {
            UINT div = level == 0 ? 2u : 4u;
            m_bloomW[level] = std::max<UINT>(8, m_width / div);
            m_bloomH[level] = std::max<UINT>(8, m_height / div);
            colour(m_bloomW[level], m_bloomH[level], DXGI_FORMAT_R16G16B16A16_FLOAT, m_bloomRtv[level * 2], m_bloomSrv[level * 2], nullptr);
            colour(m_bloomW[level], m_bloomH[level], DXGI_FORMAT_R16G16B16A16_FLOAT, m_bloomRtv[level * 2 + 1], m_bloomSrv[level * 2 + 1], nullptr);
        }
    }

    void Game::ChooseOutputSize(UINT windowW, UINT windowH, UINT& outW, UINT& outH)
    {
        // What the TV is running at (Xbox); on PC this is not available and the window size is used.
        m_displayW = windowW;
        m_displayH = windowH;
        try
        {
            auto hdmi = winrt::Windows::Graphics::Display::Core::HdmiDisplayInformation::GetForCurrentView();
            if (hdmi)
            {
                auto mode = hdmi.GetCurrentDisplayMode();
                if (mode && mode.ResolutionHeightInRawPixels() > 0)
                {
                    m_displayW = mode.ResolutionWidthInRawPixels();
                    m_displayH = mode.ResolutionHeightInRawPixels();
                }
            }
        }
        catch (...)
        {
        }
        UINT tierCap = m_tier == Tier::SeriesX ? 2160u : (m_tier == Tier::SeriesS ? 1440u : 1080u);
        UINT want = 0;
        switch (m_outputRes)
        {
        case 1: want = 1080; break;
        case 2: want = 1440; break;
        case 3: want = 2160; break;
        default: want = std::min(tierCap, std::max(m_displayH, windowH)); break;
        }
        // Never above what the TV runs at (but 1080p is always allowed).
        want = std::min(want, std::max<UINT>(1080, std::max(m_displayH, windowH)));
        if (want <= windowH)
        {
            outW = windowW;
            outH = windowH;
            return;
        }
        outH = want;
        outW = want * 16 / 9;
    }

    void Game::OnResize()
    {
        if (m_device) CreateSizeDependentResources();
    }

    void Game::HandleDeviceLost()
    {
        // The headset's pictures belong to the old device: it goes off and can be turned on again.
        if (m_xr.Active()) XiCrash::Event("PC headset: off (graphics device lost).");
        m_xr.Stop();
        ReleaseHeadsetTargets();
        ReleaseSizeDependentResources();
        m_swapChain = nullptr;
        m_shadowDsv = nullptr; m_shadowSrv = nullptr;
        m_robotVB = nullptr; m_robotIB = nullptr; m_robotTex = nullptr; m_swordVB = nullptr; m_swordIB = nullptr;
        m_towerBuffer = nullptr; m_towersDirty = true;
        m_brushText = nullptr; m_brushCyan = nullptr; m_brushGold = nullptr; m_brushPanel = nullptr;
        m_brushRed = nullptr; m_brushDim = nullptr; m_brushGreen = nullptr; m_brushBlack = nullptr;
        m_d2d = nullptr; m_d2dDevice = nullptr;
        if (m_context) m_context->ClearState();

        CreateDevice();
        CreateShaders();
        CreateMeshes();
        CreateStates();
        LoadRobot();
        LoadSword();
        CreateShadowMap();
        CreateSizeDependentResources();
        XiCrash::Event("Graphics rebuilt after the device was lost.");
    }

    void Game::LoadRobot()
    {
        m_robotLoaded = false;
        std::vector<uint8_t> file;
        if (!ReadPackageFile(L"Assets\\xiro.bin", file)) return;
        Reader r{ file };
        const uint8_t* magic = r.Take(4);
        if (!magic || memcmp(magic, "XIRO", 4) != 0) return;
        uint32_t version = r.Get<uint32_t>();
        uint32_t vertexCount = r.Get<uint32_t>();
        uint32_t indexCount = r.Get<uint32_t>();
        if (version != 2 || !r.ok) return;
        for (int p = 0; p < PartCount; ++p)
        {
            m_robotParts[p].start = r.Get<uint32_t>();
            m_robotParts[p].count = r.Get<uint32_t>();
        }
        for (int p = 0; p < PartCount; ++p) m_pivots[p] = r.Get<XMFLOAT3>();
        for (int h = 0; h < 2; ++h) m_hands[h] = r.Get<XMFLOAT3>();
        uint32_t texW = r.Get<uint32_t>();
        uint32_t texH = r.Get<uint32_t>();
        const uint8_t* verts = r.Take(static_cast<size_t>(vertexCount) * sizeof(Vertex));
        const uint8_t* idx = r.Take(static_cast<size_t>(indexCount) * sizeof(uint32_t));
        const uint8_t* pixels = r.Take(static_cast<size_t>(texW) * texH * 4);
        if (!r.ok || !verts || !idx || !pixels || texW == 0 || texH == 0) return;
        // 1.9: XiRo's hand, finger and foot joints, after the texture (tools\rig_xiro.py).
        const uint8_t* rig = ReadRig(file.data() + r.pos, file.data() + file.size(), vertexCount);

        D3D11_BUFFER_DESC vb{};
        vb.ByteWidth = vertexCount * sizeof(Vertex);
        vb.Usage = D3D11_USAGE_IMMUTABLE;
        vb.BindFlags = D3D11_BIND_VERTEX_BUFFER;
        D3D11_SUBRESOURCE_DATA vbData{ verts, 0, 0 };
        m_robotVB = nullptr;
        if (FAILED(m_device->CreateBuffer(&vb, &vbData, m_robotVB.put()))) return;

        // Put the thigh patches that came out with the arms back on the legs.
        std::vector<uint32_t> indices(indexCount);
        memcpy(indices.data(), idx, indices.size() * sizeof(uint32_t));
        uint32_t partStart[PartCount], partCount[PartCount];
        for (int p = 0; p < PartCount; ++p) { partStart[p] = m_robotParts[p].start; partCount[p] = m_robotParts[p].count; }
        ReturnThighPatches(reinterpret_cast<const Vertex*>(verts), vertexCount, indices, partStart, partCount);
        for (int p = 0; p < PartCount; ++p) { m_robotParts[p].start = partStart[p]; m_robotParts[p].count = partCount[p]; }

        D3D11_BUFFER_DESC ib{};
        ib.ByteWidth = static_cast<UINT>(indices.size() * sizeof(uint32_t));
        ib.Usage = D3D11_USAGE_IMMUTABLE;
        ib.BindFlags = D3D11_BIND_INDEX_BUFFER;
        D3D11_SUBRESOURCE_DATA ibData{ indices.data(), 0, 0 };
        m_robotIB = nullptr;
        if (FAILED(m_device->CreateBuffer(&ib, &ibData, m_robotIB.put()))) return;

        // Skinned so the wrists, fingers and ankles bend too. Without it XiRo bends as before.
        try { BuildRobotSkin(verts, vertexCount, indices, rig); }
        catch (...) { m_skinVB = nullptr; m_skinPosVB = nullptr; m_skinIB = nullptr; }

        D3D11_TEXTURE2D_DESC td{};
        td.Width = texW;
        td.Height = texH;
        td.MipLevels = 0;
        td.ArraySize = 1;
        td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        td.SampleDesc.Count = 1;
        td.Usage = D3D11_USAGE_DEFAULT;
        td.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
        td.MiscFlags = D3D11_RESOURCE_MISC_GENERATE_MIPS;
        com_ptr<ID3D11Texture2D> tex;
        if (FAILED(m_device->CreateTexture2D(&td, nullptr, tex.put()))) return;
        m_context->UpdateSubresource(tex.get(), 0, nullptr, pixels, texW * 4, 0);
        m_robotTex = nullptr;
        if (FAILED(m_device->CreateShaderResourceView(tex.get(), nullptr, m_robotTex.put()))) return;
        m_context->GenerateMips(m_robotTex.get());
        m_robotLoaded = true;
    }

    void Game::LoadSword()
    {
        m_swordLoaded = false;
        std::vector<uint8_t> file;
        if (!ReadPackageFile(L"Assets\\sword.bin", file)) return;
        Reader r{ file };
        const uint8_t* magic = r.Take(4);
        if (!magic || memcmp(magic, "SWRD", 4) != 0) return;
        uint32_t version = r.Get<uint32_t>();
        uint32_t vertexCount = r.Get<uint32_t>();
        uint32_t indexCount = r.Get<uint32_t>();
        if (version != 1 || !r.ok) return;
        for (int p = 0; p < 2; ++p)
        {
            m_swordParts[p].start = r.Get<uint32_t>();
            m_swordParts[p].count = r.Get<uint32_t>();
        }
        const uint8_t* verts = r.Take(static_cast<size_t>(vertexCount) * sizeof(Vertex));
        const uint8_t* idx = r.Take(static_cast<size_t>(indexCount) * sizeof(uint32_t));
        if (!r.ok || !verts || !idx) return;
        D3D11_BUFFER_DESC vb{};
        vb.ByteWidth = vertexCount * sizeof(Vertex);
        vb.Usage = D3D11_USAGE_IMMUTABLE;
        vb.BindFlags = D3D11_BIND_VERTEX_BUFFER;
        D3D11_SUBRESOURCE_DATA vbData{ verts, 0, 0 };
        m_swordVB = nullptr;
        if (FAILED(m_device->CreateBuffer(&vb, &vbData, m_swordVB.put()))) return;
        D3D11_BUFFER_DESC ib{};
        ib.ByteWidth = indexCount * sizeof(uint32_t);
        ib.Usage = D3D11_USAGE_IMMUTABLE;
        ib.BindFlags = D3D11_BIND_INDEX_BUFFER;
        D3D11_SUBRESOURCE_DATA ibData{ idx, 0, 0 };
        m_swordIB = nullptr;
        if (FAILED(m_device->CreateBuffer(&ib, &ibData, m_swordIB.put()))) return;
        m_swordLoaded = true;
    }

    // ---- GPU timing and dynamic resolution

    void Game::BeginGpuTimer()
    {
        Timer& t = m_timers[m_timerIndex];
        if (!t.disjoint || t.pending) return;
        m_context->Begin(t.disjoint.get());
        m_context->End(t.begin.get());
    }

    void Game::EndGpuTimer()
    {
        Timer& t = m_timers[m_timerIndex];
        if (t.disjoint && !t.pending)
        {
            m_context->End(t.end.get());
            m_context->End(t.disjoint.get());
            t.pending = true;
        }
        m_timerIndex = (m_timerIndex + 1) % 4;

        // Read the oldest finished timer without stalling.
        for (auto& old : m_timers)
        {
            if (!old.pending) continue;
            D3D11_QUERY_DATA_TIMESTAMP_DISJOINT dj{};
            if (m_context->GetData(old.disjoint.get(), &dj, sizeof(dj), D3D11_ASYNC_GETDATA_DONOTFLUSH) != S_OK) continue;
            UINT64 a = 0, b = 0;
            if (m_context->GetData(old.begin.get(), &a, sizeof(a), D3D11_ASYNC_GETDATA_DONOTFLUSH) != S_OK) continue;
            if (m_context->GetData(old.end.get(), &b, sizeof(b), D3D11_ASYNC_GETDATA_DONOTFLUSH) != S_OK) continue;
            old.pending = false;
            if (!dj.Disjoint && dj.Frequency > 0 && b > a)
            {
                float ms = static_cast<float>(static_cast<double>(b - a) / static_cast<double>(dj.Frequency) * 1000.0);
                m_gpuMs = m_gpuMs * 0.85f + ms * 0.15f;
            }
        }
    }

    // Keeps the GPU under about 14 ms a frame (60 fps with headroom) by changing how many
    // pixels the scene renders; the final image is always full screen.
    void Game::UpdateDynamicResolution()
    {
        // With the headset running, its eyes scale instead (about 90 frames a second: 10 ms of GPU).
        if (m_xr.Running())
        {
            const float xrTarget = 10.0f;
            if (m_gpuMs > xrTarget + 0.6f) m_xrScale -= std::min(0.06f, 0.01f * (m_gpuMs - xrTarget));
            else if (m_gpuMs < xrTarget - 2.5f) m_xrScale += 0.01f;
            m_xrScale = std::clamp(m_xrScale, 0.6f, 1.0f);
            return;
        }

        const float target = 14.0f;
        if (m_gpuMs > target + 0.8f)
        {
            m_renderScale -= std::min(0.08f, 0.01f * (m_gpuMs - target));
            m_scaleCalm = 0;
        }
        else if (m_gpuMs < target - 3.0f)
        {
            if (++m_scaleCalm > 45) { m_renderScale += 0.02f; m_scaleCalm = 30; }
        }
        else
        {
            m_scaleCalm = 0;
        }
        m_renderScale = std::clamp(m_renderScale, m_minScale, m_maxScale);
        m_renderW = std::min(m_maxW, std::max<UINT>(64, static_cast<UINT>(m_width * m_renderScale)));
        m_renderH = std::min(m_maxH, std::max<UINT>(64, static_cast<UINT>(m_height * m_renderScale)));
    }

    void Game::Present()
    {
        if (!m_swapChain) return;
        HRESULT hr = m_swapChain->Present(m_xr.Running() ? 0 : 1, 0);   // the headset sets the pace when it's on
        if (hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET)
        {
            XiCrash::DeviceLost("showing a frame", hr, m_device.get());
            HandleDeviceLost();
        }
        else check_hresult(hr);
    }

    void Game::Suspend()
    {
        if (m_state == State::Playing) { m_state = State::Paused; m_menu = 0; }
        SaveProgress();
        m_audio.Suspend();
        if (!m_device) return;
        m_context->ClearState();
        m_device.as<IDXGIDevice3>()->Trim();
    }

    void Game::OnVisibilityChanged(bool visible)
    {
        // Losing focus (guide button, another app, a call) pauses the game.
        if (!visible && m_state == State::Playing) { m_state = State::Paused; m_menu = 0; }
    }

    void Game::Resume()
    {
        m_audio.Resume();
        QueryPerformanceCounter(&m_lastTick);
    }
}

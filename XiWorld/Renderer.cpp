// XiWorld - Direct3D 11 renderer and game logic for the XiRo robot.
#include "pch.h"
#include "Renderer.h"

// Compiled shader bytecode, generated at build time by FxCompile (see XiWorld.vcxproj).
#include "VertexShader.h"
#include "PixelShader.h"

using namespace DirectX;
using namespace winrt;
#ifndef XI_DESKTOP
using namespace winrt::Windows::UI::Core;
using namespace winrt::Windows::Graphics::Display;
#endif
using namespace winrt::Windows::Gaming::Input;

namespace
{
    struct Vertex
    {
        XMFLOAT3 position;
        XMFLOAT3 normal;
        XMFLOAT2 uv;
    };
    static_assert(sizeof(Vertex) == 32, "vertex layout must match the asset files");

    struct SceneConstants
    {
        XMFLOAT4X4 world;
        XMFLOAT4X4 viewProj;
        XMFLOAT4   tint;        // rgb colour, a = emissive
        XMFLOAT4   camPosFog;   // xyz camera, w fog density
        XMFLOAT4   lightDir;    // xyz toward light, w: 0 solid, 1 floor, 2 hologram
        XMFLOAT4   params;      // x = time
        XMFLOAT4X4 lightViewProj;   // world -> shadow map
        XMFLOAT4   shadowInfo;      // x texel size, y shadows on, z no HDR target
        XMFLOAT4   envInfo;         // 1.43: x place (0 the landing world), y quality (1 High), z material
        XMFLOAT4   placeSun, placeZen, placeHor, placeGlow;   // 1.43: the place's sun and sky colours
    };

    // 1.43: sun and sky colours of each place (0 the landing world, 1 harbour at dusk, 2 lake at sunset,
    // 3 colosseum, 4 ruins, 5 island, 6 streets, 7 library, 8 lab, 9 theatre). Picked here, not in the shader.
    struct PlaceColours { XMFLOAT3 sun, zen, hor, glow; };
    const PlaceColours PlaceColourTable[10] = {
        { { 3.20f, 2.496f, 1.856f }, { 0.010f, 0.020f, 0.060f }, { 0.07f, 0.08f, 0.15f }, { 0.0f, 0.0f, 0.0f } },
        { { 2.60f, 1.612f, 1.092f }, { 0.03f, 0.04f, 0.12f },    { 0.55f, 0.28f, 0.22f }, { 1.0f, 0.45f, 0.25f } },
        { { 3.00f, 1.980f, 1.200f }, { 0.08f, 0.14f, 0.32f },    { 0.85f, 0.48f, 0.26f }, { 1.0f, 0.55f, 0.25f } },
        { { 3.60f, 3.348f, 2.952f }, { 0.10f, 0.28f, 0.62f },    { 0.62f, 0.72f, 0.82f }, { 1.0f, 0.95f, 0.85f } },
        { { 3.20f, 2.560f, 1.856f }, { 0.14f, 0.22f, 0.45f },    { 0.80f, 0.62f, 0.42f }, { 1.0f, 0.75f, 0.45f } },
        { { 3.80f, 3.648f, 3.344f }, { 0.12f, 0.32f, 0.72f },    { 0.62f, 0.78f, 0.92f }, { 1.0f, 1.0f, 0.92f } },
        { { 3.40f, 3.060f, 2.652f }, { 0.16f, 0.30f, 0.60f },    { 0.78f, 0.78f, 0.80f }, { 1.0f, 0.92f, 0.80f } },
        { { 1.60f, 1.312f, 0.960f }, { 0.06f, 0.04f, 0.03f },    { 0.16f, 0.10f, 0.06f }, { 0.0f, 0.0f, 0.0f } },
        { { 0.98f, 1.204f, 1.400f }, { 0.005f, 0.012f, 0.025f }, { 0.02f, 0.06f, 0.10f }, { 0.0f, 0.0f, 0.0f } },
        { { 0.50f, 0.430f, 0.350f }, { 0.01f, 0.005f, 0.005f },  { 0.04f, 0.015f, 0.015f }, { 0.0f, 0.0f, 0.0f } },
    };
    XMFLOAT4 F4(XMFLOAT3 v) { return XMFLOAT4(v.x, v.y, v.z, 0.0f); }
    static_assert(sizeof(SceneConstants) % 16 == 0, "constant buffer must be 16-byte aligned");

    constexpr float FogDensity   = 0.03f;
    constexpr float WalkSpeed    = 3.5f;     // metres per second
    constexpr float SprintSpeed  = 7.0f;
    constexpr float JumpSpeed    = 6.2f;
    constexpr float Gravity      = 18.0f;
    constexpr float WorldLimit   = 60.0f;
    constexpr float ArmSwingTime = 0.38f;    // seconds
    constexpr float KickTime     = 0.46f;
    constexpr float ArmSwingPeak = XMConvertToRadians(115.0f);
    constexpr float KickPeak     = XMConvertToRadians(80.0f);
    constexpr float HeldArmAngle = XMConvertToRadians(70.0f);
    constexpr float ModeSolid    = 0.0f;
    constexpr float ModeFloor    = 1.0f;
    constexpr float ModeHologram = 2.0f;

    // Holographic palette.
    const XMFLOAT3 HoloCyan(0.1f, 0.9f, 1.0f);
    const XMFLOAT3 HoloMagenta(1.0f, 0.3f, 0.9f);
    const XMFLOAT3 HoloGreen(0.3f, 1.0f, 0.45f);
    const XMFLOAT3 HoloAmber(1.0f, 0.7f, 0.2f);
    const XMFLOAT3 HoloRed(1.0f, 0.25f, 0.2f);
    const XMFLOAT3 HoloYellow(1.0f, 0.95f, 0.3f);
    const XMFLOAT3 HoloOrange(1.0f, 0.55f, 0.1f);
    const XMFLOAT3 HoloBrown(0.85f, 0.5f, 0.25f);
    const XMFLOAT3 StarSteel(0.82f, 0.88f, 0.96f);

    constexpr float StarSpeed    = 24.0f;    // metres per second
    constexpr float StarGravity  = 6.0f;
    constexpr float StarSize     = 0.3f;     // across, in metres
    constexpr float StarCooldown = 0.28f;
    constexpr size_t MaxStars    = 40;
    constexpr float FadeTime     = 0.6f;     // tagged animal glows, then vanishes
    constexpr float RespawnTime  = 4.0f;

    // World matrix of one piece inside its object.
    XMMATRIX PieceMatrix(XiWorld::Piece const& p)
    {
        return XMMatrixScaling(p.scale.x, p.scale.y, p.scale.z) *
               XMMatrixRotationRollPitchYaw(p.localRot.x, p.localRot.y, p.localRot.z) *
               XMMatrixTranslation(p.localPos.x, p.localPos.y, p.localPos.z);
    }

    // Where a segment from la to lb first enters the unit box or unit sphere (radius 0.5), as 0..1.
    bool SegmentEnters(XMFLOAT3 const& la, XMFLOAT3 const& lb, bool sphere, float& tOut)
    {
        float d[3] = { lb.x - la.x, lb.y - la.y, lb.z - la.z };
        float o[3] = { la.x, la.y, la.z };
        if (sphere)
        {
            float a = d[0] * d[0] + d[1] * d[1] + d[2] * d[2];
            float b = 2.0f * (o[0] * d[0] + o[1] * d[1] + o[2] * d[2]);
            float c = o[0] * o[0] + o[1] * o[1] + o[2] * o[2] - 0.25f;
            if (c <= 0.0f) { tOut = 0.0f; return true; }
            if (a < 1e-12f) return false;
            float disc = b * b - 4.0f * a * c;
            if (disc < 0.0f) return false;
            float t = (-b - std::sqrt(disc)) / (2.0f * a);
            if (t < 0.0f || t > 1.0f) return false;
            tOut = t;
            return true;
        }
        float t0 = 0.0f, t1 = 1.0f;
        for (int k = 0; k < 3; ++k)
        {
            if (std::fabs(d[k]) < 1e-9f)
            {
                if (o[k] < -0.5f || o[k] > 0.5f) return false;
                continue;
            }
            float ta = (-0.5f - o[k]) / d[k];
            float tb = (0.5f - o[k]) / d[k];
            if (ta > tb) std::swap(ta, tb);
            t0 = std::max(t0, ta);
            t1 = std::min(t1, tb);
            if (t0 > t1) return false;
        }
        tOut = t0;
        return true;
    }

    bool Has(GamepadButtons state, GamepadButtons button)
    {
        return (state & button) == button;
    }

    float DeadZone(double value)
    {
        float v = static_cast<float>(value);
        if (std::fabs(v) < 0.15f) return 0.0f;
        float sign = v < 0.0f ? -1.0f : 1.0f;
        return sign * (std::fabs(v) - 0.15f) / 0.85f;
    }

    float WrapAngle(float a)
    {
        while (a > XM_PI) a -= XM_2PI;
        while (a < -XM_PI) a += XM_2PI;
        return a;
    }

    // Reads a whole file from the app's install folder.
    bool ReadPackageFile(const wchar_t* relativePath, std::vector<uint8_t>& out)
    {
        return XiWorld::ReadInstalledAsset(relativePath, out);   // Platform.cpp: the package or the exe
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

namespace XiWorld
{
    // ------------------------------------------------------------------ setup

#ifdef XI_DESKTOP
    void Renderer::Initialize(HWND window)
    {
        m_hwnd = window;
        XiCrash::Event("Startup: input (Windows PC desktop build).");
        m_keys.Attach(window);
        m_web.Create();
#else
    void Renderer::Initialize(CoreWindow const& window, winrt::Windows::UI::Xaml::Controls::SwapChainPanel const& panel,
                              winrt::Windows::UI::Xaml::Controls::Grid const& root)
    {
        m_window = window;
        m_panel = panel;
        XiCrash::Event("Startup: input and web view.");
        m_keys.Attach(window);
        m_keys.AttachPanel(root);   // the root grid has a background, so it is hit-tested (the panel isn't)
        m_web.Create(root);
#endif
        QueryPerformanceFrequency(&m_frequency);
        QueryPerformanceCounter(&m_lastTick);

        XiCrash::Event("Startup: graphics device.");
        CreateDevice();
        XiCrash::Gpu(m_device.get(), static_cast<int>(m_featureLevel));
        XiCrash::Event("Startup: player profile.");
        LoadProfile();
        LoadGraphicsSetting();   // 1.43: Auto, High, Low or Classic
        XiCrash::Event("Startup: scene, robot and models.");
        CreateScene();
        XiCrash::Event("Startup: screen buffers.");
        CreateSizeDependentResources();
        XiCrash::Event("Startup: screen %u x %u.", m_width, m_height);

        XiCrash::Event("Startup: sound.");
        m_audio.Initialize();
        XiCrash::Event("Startup: voice commands.");
        m_voice.Initialize();
#ifdef XI_DESKTOP
        XiCrash::Event("Voice commands and microphone: off (opt-in; the player turns them on with F3).");
#endif
        XiCrash::Event("Startup: XiRo's voice.");
        m_xiroVoice.Initialize();
#ifdef XI_DESKTOP
        m_startHintUntil = GetTickCount64() + 7000;   // 1.41.3: "H: controls" for the first seconds
        Say(PlayerTitleName() + L" online. Press F3 if you want to give me voice commands.");
#else
        Say(PlayerTitleName() + L" online. Ask me what I can do.");
#endif
    }

    // XiWorld for PC 1.41.2 (King Ximan): voice control is opt-in. Only the player's own F3 press turns the
    // speech recognizer and the microphone on; nothing else does, and the choice is not saved.
    void Renderer::SetVoiceControl(bool on)
    {
        if (on == m_voice.Wanted()) return;
        if (on)
        {
            m_voice.Enable();
            m_audio.EnableMicrophone(true);
            XiCrash::Event("Voice commands: turned on by the player.");
            m_actionLabel = L"Voice commands: on (F3 turns them off)";
        }
        else
        {
            m_voice.Disable();
            m_audio.EnableMicrophone(false);
            XiCrash::Event("Voice commands: turned off by the player.");
            m_actionLabel = L"Voice commands: off (F3 turns them on)";
        }
        m_actionLabelTime = 2.5f;
        m_audio.Play(on ? Sound::SwordOn : Sound::SwordOff, 0.4f);
    }

    void Renderer::CreateDevice()
    {
        UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;   // needed for Direct2D
        D3D_FEATURE_LEVEL levels[] =
        {
            D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0,
            D3D_FEATURE_LEVEL_10_1, D3D_FEATURE_LEVEL_10_0,
        };

        m_device = nullptr;
        m_context = nullptr;
#ifdef XI_DESKTOP
        // A PC with no working graphics card driver still starts, on Windows' software renderer (WARP).
        HRESULT created = D3D11CreateDevice(
            nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, flags,
            levels, ARRAYSIZE(levels), D3D11_SDK_VERSION,
            m_device.put(), &m_featureLevel, m_context.put());
        m_softwareGpu = false;
        if (FAILED(created))
        {
            XiCrash::Event("Startup: no graphics card device (0x%08X); using the software renderer.", static_cast<unsigned>(created));
            m_device = nullptr; m_context = nullptr;
            check_hresult(D3D11CreateDevice(
                nullptr, D3D_DRIVER_TYPE_WARP, nullptr, flags,
                levels, ARRAYSIZE(levels), D3D11_SDK_VERSION,
                m_device.put(), &m_featureLevel, m_context.put()));
            m_softwareGpu = true;
        }
#else
        check_hresult(D3D11CreateDevice(
            nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, flags,
            levels, ARRAYSIZE(levels), D3D11_SDK_VERSION,
            m_device.put(), &m_featureLevel, m_context.put()));
#endif

        D2D1_FACTORY_OPTIONS options{};
        m_d2dFactory = nullptr;
        check_hresult(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED,
            __uuidof(ID2D1Factory1), &options, m_d2dFactory.put_void()));

        auto dxgiDevice = m_device.as<IDXGIDevice>();
        m_d2dDevice = nullptr;
        m_d2dContext = nullptr;
        check_hresult(m_d2dFactory->CreateDevice(dxgiDevice.get(), m_d2dDevice.put()));
        check_hresult(m_d2dDevice->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, m_d2dContext.put()));

        if (!m_dwFactory)
        {
            check_hresult(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                reinterpret_cast<::IUnknown**>(m_dwFactory.put())));
            check_hresult(m_dwFactory->CreateTextFormat(L"Segoe UI", nullptr,
                DWRITE_FONT_WEIGHT_BOLD, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
                34.0f, L"en-us", m_titleFormat.put()));
            check_hresult(m_dwFactory->CreateTextFormat(L"Segoe UI", nullptr,
                DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
                20.0f, L"en-us", m_textFormat.put()));
        }

        m_textBrush = nullptr;
        m_accentBrush = nullptr;
        m_panelBrush = nullptr;
        m_lockBrush = nullptr;
        m_goldBrush = nullptr;
        check_hresult(m_d2dContext->CreateSolidColorBrush(D2D1::ColorF(1.0f, 0.25f, 0.45f, 1.0f), m_lockBrush.put()));
        check_hresult(m_d2dContext->CreateSolidColorBrush(D2D1::ColorF(1.0f, 0.8f, 0.3f, 1.0f), m_goldBrush.put()));   // 1.41 quests
        check_hresult(m_d2dContext->CreateSolidColorBrush(D2D1::ColorF(0.88f, 0.97f, 1.0f, 1.0f), m_textBrush.put()));
        check_hresult(m_d2dContext->CreateSolidColorBrush(D2D1::ColorF(0.0f, 0.9f, 1.0f, 1.0f), m_accentBrush.put()));
        check_hresult(m_d2dContext->CreateSolidColorBrush(D2D1::ColorF(0.0f, 0.02f, 0.05f, 0.62f), m_panelBrush.put()));
    }

    void Renderer::CreateScene()
    {
        check_hresult(m_device->CreateVertexShader(g_VertexShader, sizeof(g_VertexShader), nullptr, m_vertexShader.put()));
        check_hresult(m_device->CreatePixelShader(g_PixelShader, sizeof(g_PixelShader), nullptr, m_pixelShader.put()));

        D3D11_INPUT_ELEMENT_DESC layout[] =
        {
            { "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0,  D3D11_INPUT_PER_VERTEX_DATA, 0 },
            { "NORMAL",   0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0 },
            { "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT,    0, 24, D3D11_INPUT_PER_VERTEX_DATA, 0 },
        };
        check_hresult(m_device->CreateInputLayout(layout, ARRAYSIZE(layout),
            g_VertexShader, sizeof(g_VertexShader), m_inputLayout.put()));

        auto makeBuffer = [&](const void* data, UINT bytes, UINT bind, com_ptr<ID3D11Buffer>& out)
        {
            D3D11_BUFFER_DESC desc{};
            desc.ByteWidth = bytes;
            desc.Usage = D3D11_USAGE_DEFAULT;
            desc.BindFlags = bind;
            D3D11_SUBRESOURCE_DATA init{};
            init.pSysMem = data;
            out = nullptr;
            check_hresult(m_device->CreateBuffer(&desc, data ? &init : nullptr, out.put()));
        };

        // Unit cube with a flat normal per face (24 vertices, 36 indices).
        std::vector<Vertex> cubeVerts;
        std::vector<uint16_t> cubeIdx;
        const XMFLOAT3 faceNormals[6] = { {1,0,0}, {-1,0,0}, {0,1,0}, {0,-1,0}, {0,0,1}, {0,0,-1} };
        for (int f = 0; f < 6; ++f)
        {
            XMVECTOR n = XMLoadFloat3(&faceNormals[f]);
            XMVECTOR u = (f < 2) ? XMVectorSet(0, 1, 0, 0) : (f < 4) ? XMVectorSet(0, 0, 1, 0) : XMVectorSet(1, 0, 0, 0);
            XMVECTOR v = XMVector3Cross(n, u);
            const float su[4] = { -1, 1, 1, -1 };
            const float sv[4] = { -1, -1, 1, 1 };
            uint16_t base = static_cast<uint16_t>(cubeVerts.size());
            for (int c = 0; c < 4; ++c)
            {
                XMVECTOR p = XMVectorScale(XMVectorAdd(XMVectorAdd(n, XMVectorScale(u, su[c])), XMVectorScale(v, sv[c])), 0.5f);
                Vertex vert{};
                XMStoreFloat3(&vert.position, p);
                vert.normal = faceNormals[f];
                vert.uv = XMFLOAT2(0.5f, 0.5f);
                cubeVerts.push_back(vert);
            }
            const uint16_t quad[6] = { 0, 1, 2, 0, 2, 3 };
            for (uint16_t q : quad) cubeIdx.push_back(static_cast<uint16_t>(base + q));
        }
        m_cubeIndexCount = static_cast<UINT>(cubeIdx.size());
        makeBuffer(cubeVerts.data(), static_cast<UINT>(cubeVerts.size() * sizeof(Vertex)), D3D11_BIND_VERTEX_BUFFER, m_cubeVB);
        makeBuffer(cubeIdx.data(), static_cast<UINT>(cubeIdx.size() * sizeof(uint16_t)), D3D11_BIND_INDEX_BUFFER, m_cubeIB);

        // Sphere (radius 0.5) and cylinder (radius 0.5, height 1 along Y) for street objects.
        {
            std::vector<Vertex> sv;
            std::vector<uint16_t> si;
            const int rings = 12, segs = 18;
            for (int r = 0; r <= rings; ++r)
            {
                float phi = XM_PI * r / rings;
                for (int g = 0; g <= segs; ++g)
                {
                    float th = XM_2PI * g / segs;
                    XMFLOAT3 n(std::sin(phi) * std::cos(th), std::cos(phi), std::sin(phi) * std::sin(th));
                    sv.push_back({ XMFLOAT3(n.x * 0.5f, n.y * 0.5f, n.z * 0.5f), n, XMFLOAT2(0.5f, 0.5f) });
                }
            }
            for (int r = 0; r < rings; ++r)
                for (int g = 0; g < segs; ++g)
                {
                    uint16_t a = static_cast<uint16_t>(r * (segs + 1) + g);
                    uint16_t b = static_cast<uint16_t>(a + segs + 1);
                    si.insert(si.end(), { a, b, static_cast<uint16_t>(a + 1), static_cast<uint16_t>(a + 1), b, static_cast<uint16_t>(b + 1) });
                }
            m_sphereIndexCount = static_cast<UINT>(si.size());
            makeBuffer(sv.data(), static_cast<UINT>(sv.size() * sizeof(Vertex)), D3D11_BIND_VERTEX_BUFFER, m_sphereVB);
            makeBuffer(si.data(), static_cast<UINT>(si.size() * sizeof(uint16_t)), D3D11_BIND_INDEX_BUFFER, m_sphereIB);
        }
        {
            std::vector<Vertex> cv;
            std::vector<uint16_t> ci;
            const int segs = 20;
            for (int g = 0; g <= segs; ++g)   // side
            {
                float th = XM_2PI * g / segs;
                XMFLOAT3 n(std::cos(th), 0.0f, std::sin(th));
                cv.push_back({ XMFLOAT3(n.x * 0.5f, -0.5f, n.z * 0.5f), n, XMFLOAT2(0.5f, 0.5f) });
                cv.push_back({ XMFLOAT3(n.x * 0.5f,  0.5f, n.z * 0.5f), n, XMFLOAT2(0.5f, 0.5f) });
            }
            for (int g = 0; g < segs; ++g)
            {
                uint16_t a = static_cast<uint16_t>(g * 2);
                ci.insert(ci.end(), { a, static_cast<uint16_t>(a + 1), static_cast<uint16_t>(a + 2),
                                      static_cast<uint16_t>(a + 1), static_cast<uint16_t>(a + 3), static_cast<uint16_t>(a + 2) });
            }
            for (int cap = 0; cap < 2; ++cap)   // top and bottom
            {
                float y = cap ? 0.5f : -0.5f;
                XMFLOAT3 n(0.0f, cap ? 1.0f : -1.0f, 0.0f);
                uint16_t center = static_cast<uint16_t>(cv.size());
                cv.push_back({ XMFLOAT3(0.0f, y, 0.0f), n, XMFLOAT2(0.5f, 0.5f) });
                for (int g = 0; g <= segs; ++g)
                {
                    float th = XM_2PI * g / segs;
                    cv.push_back({ XMFLOAT3(std::cos(th) * 0.5f, y, std::sin(th) * 0.5f), n, XMFLOAT2(0.5f, 0.5f) });
                }
                for (int g = 0; g < segs; ++g)
                    ci.insert(ci.end(), { center, static_cast<uint16_t>(center + 1 + g), static_cast<uint16_t>(center + 2 + g) });
            }
            m_cylIndexCount = static_cast<UINT>(ci.size());
            makeBuffer(cv.data(), static_cast<UINT>(cv.size() * sizeof(Vertex)), D3D11_BIND_VERTEX_BUFFER, m_cylVB);
            makeBuffer(ci.data(), static_cast<UINT>(ci.size() * sizeof(uint16_t)), D3D11_BIND_INDEX_BUFFER, m_cylIB);
        }

        // Ninja star: four blades, thick in the middle, sharp at the edges, lying in the XZ plane (radius 0.5).
        {
            std::vector<Vertex> nv;
            std::vector<uint16_t> ni;
            const int rim = 8;
            XMFLOAT3 ring[rim];
            for (int k = 0; k < rim; ++k)
            {
                float a = XM_2PI * k / rim;
                float r = (k % 2 == 0) ? 0.5f : 0.15f;
                ring[k] = XMFLOAT3(std::sin(a) * r, 0.0f, std::cos(a) * r);
            }
            auto tri = [&](XMFLOAT3 a, XMFLOAT3 b, XMFLOAT3 c)
            {
                XMVECTOR va = XMLoadFloat3(&a), vb = XMLoadFloat3(&b), vc = XMLoadFloat3(&c);
                XMFLOAT3 n;
                XMStoreFloat3(&n, XMVector3Normalize(XMVector3Cross(XMVectorSubtract(vb, va), XMVectorSubtract(vc, va))));
                for (XMFLOAT3 const& p : { a, b, c })
                {
                    ni.push_back(static_cast<uint16_t>(nv.size()));
                    nv.push_back({ p, n, XMFLOAT2(0.5f, 0.5f) });
                }
            };
            const XMFLOAT3 top(0.0f, 0.05f, 0.0f), bottom(0.0f, -0.05f, 0.0f);
            for (int k = 0; k < rim; ++k)
            {
                XMFLOAT3 p0 = ring[k], p1 = ring[(k + 1) % rim];
                XMFLOAT3 p0t(p0.x, 0.01f, p0.z), p1t(p1.x, 0.01f, p1.z);
                XMFLOAT3 p0b(p0.x, -0.01f, p0.z), p1b(p1.x, -0.01f, p1.z);
                tri(top, p1t, p0t);
                tri(bottom, p0b, p1b);
                tri(p0t, p1t, p1b);
                tri(p0t, p1b, p0b);
            }
            m_starIndexCount = static_cast<UINT>(ni.size());
            makeBuffer(nv.data(), static_cast<UINT>(nv.size() * sizeof(Vertex)), D3D11_BIND_VERTEX_BUFFER, m_starVB);
            makeBuffer(ni.data(), static_cast<UINT>(ni.size() * sizeof(uint16_t)), D3D11_BIND_INDEX_BUFFER, m_starIB);
        }

        // See-through blending and depth-read-only for holograms.
        {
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
            // Additive glow (XiRo's thrusters).
            bd.RenderTarget[0].DestBlend = D3D11_BLEND_ONE;
            m_additiveBlend = nullptr;
            check_hresult(m_device->CreateBlendState(&bd, m_additiveBlend.put()));

            D3D11_DEPTH_STENCIL_DESC dd{};
            dd.DepthEnable = TRUE;
            dd.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
            dd.DepthFunc = D3D11_COMPARISON_LESS;
            m_depthReadOnly = nullptr;
            check_hresult(m_device->CreateDepthStencilState(&dd, m_depthReadOnly.put()));
        }

        // Large floor quad at y = 0.
        const float s = 120.0f;
        Vertex floorVerts[4] =
        {
            { XMFLOAT3(-s, 0, -s), XMFLOAT3(0, 1, 0), XMFLOAT2(0, 0) },
            { XMFLOAT3( s, 0, -s), XMFLOAT3(0, 1, 0), XMFLOAT2(0, 0) },
            { XMFLOAT3( s, 0,  s), XMFLOAT3(0, 1, 0), XMFLOAT2(0, 0) },
            { XMFLOAT3(-s, 0,  s), XMFLOAT3(0, 1, 0), XMFLOAT2(0, 0) },
        };
        const uint16_t floorIdx[6] = { 0, 2, 1, 0, 3, 2 };
        makeBuffer(floorVerts, sizeof(floorVerts), D3D11_BIND_VERTEX_BUFFER, m_floorVB);
        makeBuffer(floorIdx, sizeof(floorIdx), D3D11_BIND_INDEX_BUFFER, m_floorIB);

        makeBuffer(nullptr, sizeof(SceneConstants), D3D11_BIND_CONSTANT_BUFFER, m_constantBuffer);

        D3D11_RASTERIZER_DESC rs{};
        rs.FillMode = D3D11_FILL_SOLID;
        rs.CullMode = D3D11_CULL_NONE;
        rs.DepthClipEnable = TRUE;
        m_rasterizer = nullptr;
        check_hresult(m_device->CreateRasterizerState(&rs, m_rasterizer.put()));

        D3D11_SAMPLER_DESC sd{};
        sd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
        sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_WRAP;
        sd.MaxLOD = FLT_MAX;
        sd.ComparisonFunc = D3D11_COMPARISON_NEVER;
        m_sampler = nullptr;
        check_hresult(m_device->CreateSamplerState(&sd, m_sampler.put()));

        // 1x1 white texture for everything that has no skin.
        {
            const uint32_t white = 0xFFFFFFFFu;
            D3D11_TEXTURE2D_DESC td{};
            td.Width = td.Height = 1;
            td.MipLevels = td.ArraySize = 1;
            td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
            td.SampleDesc.Count = 1;
            td.Usage = D3D11_USAGE_DEFAULT;
            td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
            D3D11_SUBRESOURCE_DATA init{ &white, 4, 0 };
            com_ptr<ID3D11Texture2D> tex;
            check_hresult(m_device->CreateTexture2D(&td, &init, tex.put()));
            m_whiteTexture = nullptr;
            check_hresult(m_device->CreateShaderResourceView(tex.get(), nullptr, m_whiteTexture.put()));
        }

        m_theater.CreateDeviceResources(m_device.get());
        CreateGraphicsResources();
        LoadRobot();
        LoadSword();

        if (m_objects.empty()) BuildStreet();
    }

    void Renderer::LoadRobot()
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

        D3D11_BUFFER_DESC vb{};
        vb.ByteWidth = vertexCount * sizeof(Vertex);
        vb.Usage = D3D11_USAGE_IMMUTABLE;
        vb.BindFlags = D3D11_BIND_VERTEX_BUFFER;
        D3D11_SUBRESOURCE_DATA vbData{ verts, 0, 0 };
        m_robotVB = nullptr;
        if (FAILED(m_device->CreateBuffer(&vb, &vbData, m_robotVB.put()))) return;

        D3D11_BUFFER_DESC ib{};
        ib.ByteWidth = indexCount * sizeof(uint32_t);
        ib.Usage = D3D11_USAGE_IMMUTABLE;
        ib.BindFlags = D3D11_BIND_INDEX_BUFFER;
        D3D11_SUBRESOURCE_DATA ibData{ idx, 0, 0 };
        m_robotIB = nullptr;
        if (FAILED(m_device->CreateBuffer(&ib, &ibData, m_robotIB.put()))) return;

        // Skin texture with a full mip chain.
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
        m_robotTexture = nullptr;
        if (FAILED(m_device->CreateShaderResourceView(tex.get(), nullptr, m_robotTexture.put()))) return;
        m_context->GenerateMips(m_robotTexture.get());

        // 1.42: the hand, finger and foot joints measured on the model (tools\rig_xiro.py), after the texture.
        const uint8_t* rigWeights = ReadRobotRig(file.data() + r.pos, file.data() + file.size(), vertexCount);

        // Skin weights so the knees, elbows and waist bend smoothly. Without them XiRo still draws, in rigid parts.
        try { BuildRobotSkin(verts, vertexCount, reinterpret_cast<const uint32_t*>(idx), rigWeights); }
        catch (...) { m_robotSkinVB = nullptr; m_robotSkinPosVB = nullptr; m_robotSkinIB = nullptr; }

        m_robotLoaded = true;
    }

    void Renderer::LoadSword()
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

    void Renderer::ReleaseSizeDependentResources()
    {
        if (m_d2dContext) m_d2dContext->SetTarget(nullptr);
        m_d2dTarget = nullptr;
        if (m_context) m_context->OMSetRenderTargets(0, nullptr, nullptr);
        m_rtv = nullptr;
        m_dsv = nullptr;
        ReleaseHdrTargets();
        if (m_context) m_context->Flush();
    }

    void Renderer::CreateSizeDependentResources()
    {
#ifdef XI_DESKTOP
        // The window's inside, in real pixels (the exe is per-monitor DPI aware).
        RECT client{};
        if (m_hwnd) GetClientRect(m_hwnd, &client);
        m_width  = std::max<UINT>(1, static_cast<UINT>(client.right - client.left));
        m_height = std::max<UINT>(1, static_cast<UINT>(client.bottom - client.top));
#else
        // The panel's size in real pixels (its size in view pixels times the display's scale).
        auto bounds = m_window.Bounds();
        float dpi = DisplayInformation::GetForCurrentView().LogicalDpi();
        float scaleX = dpi / 96.0f, scaleY = dpi / 96.0f;
        double viewW = bounds.Width, viewH = bounds.Height;
        if (m_panel)
        {
            if (m_panel.ActualWidth() > 0 && m_panel.ActualHeight() > 0) { viewW = m_panel.ActualWidth(); viewH = m_panel.ActualHeight(); }
            if (m_panel.CompositionScaleX() > 0.0f) { scaleX = m_panel.CompositionScaleX(); scaleY = m_panel.CompositionScaleY(); }
        }
        m_width  = std::max<UINT>(1, static_cast<UINT>(std::lround(viewW * scaleX)));
        m_height = std::max<UINT>(1, static_cast<UINT>(std::lround(viewH * scaleY)));
#endif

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
            desc.Scaling = DXGI_SCALING_STRETCH;   // composition swap chains (the XAML panel) need stretch
            desc.AlphaMode = DXGI_ALPHA_MODE_IGNORE;

#ifdef XI_DESKTOP
            check_hresult(factory->CreateSwapChainForHwnd(m_device.get(), m_hwnd, &desc, nullptr, nullptr, m_swapChain.put()));
            factory->MakeWindowAssociation(m_hwnd, DXGI_MWA_NO_ALT_ENTER);   // Alt+Enter is the game's own borderless switch
            dxgiDevice->SetMaximumFrameLatency(1);
#else
            check_hresult(factory->CreateSwapChainForComposition(m_device.get(), &desc, nullptr, m_swapChain.put()));
            dxgiDevice->SetMaximumFrameLatency(1);
            if (m_panel)
            {
                auto native = m_panel.as<ISwapChainPanelNative>();
                check_hresult(native->SetSwapChain(m_swapChain.get()));
            }
#endif
        }
#ifndef XI_DESKTOP
        // Real pixels shown 1:1 on the panel, whatever the display scale (the Xbox's is 200%).
        if (auto sc2 = m_swapChain.try_as<IDXGISwapChain2>())
        {
            DXGI_MATRIX_3X2_F inverse{};
            inverse._11 = 1.0f / scaleX;
            inverse._22 = 1.0f / scaleY;
            sc2->SetMatrixTransform(&inverse);
        }
#endif

        com_ptr<ID3D11Texture2D> backBuffer;
        check_hresult(m_swapChain->GetBuffer(0, __uuidof(ID3D11Texture2D), backBuffer.put_void()));
        check_hresult(m_device->CreateRenderTargetView(backBuffer.get(), nullptr, m_rtv.put()));
        CreateHdrTargets();

        D3D11_TEXTURE2D_DESC depthDesc{};
        depthDesc.Width = m_width;
        depthDesc.Height = m_height;
        depthDesc.MipLevels = 1;
        depthDesc.ArraySize = 1;
        depthDesc.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
        depthDesc.SampleDesc.Count = m_msaa;   // matches the HDR scene target
        depthDesc.Usage = D3D11_USAGE_DEFAULT;
        depthDesc.BindFlags = D3D11_BIND_DEPTH_STENCIL;
        com_ptr<ID3D11Texture2D> depth;
        check_hresult(m_device->CreateTexture2D(&depthDesc, nullptr, depth.put()));
        check_hresult(m_device->CreateDepthStencilView(depth.get(), nullptr, m_dsv.put()));

        com_ptr<IDXGISurface> surface;
        check_hresult(m_swapChain->GetBuffer(0, __uuidof(IDXGISurface), surface.put_void()));
        D2D1_BITMAP_PROPERTIES1 props = D2D1::BitmapProperties1(
            D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW,
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE), 96.0f, 96.0f);
        check_hresult(m_d2dContext->CreateBitmapFromDxgiSurface(surface.get(), &props, m_d2dTarget.put()));
        m_d2dContext->SetTarget(m_d2dTarget.get());
    }

    void Renderer::OnResize()
    {
        if (m_device) CreateSizeDependentResources();
    }

    void Renderer::HandleDeviceLost()
    {
        if (m_vrHoldHand >= 0) ReleaseVrHold(false);
        m_xr.Stop();   // its pictures belong to the old device
        ReleaseHeadsetHud();
        m_xrCopyPS = nullptr;
        m_xrBaseOk = false;
        ReleaseSizeDependentResources();
        m_swapChain = nullptr;
        m_vertexShader = nullptr; m_pixelShader = nullptr; m_inputLayout = nullptr;
        m_cubeVB = nullptr; m_cubeIB = nullptr; m_floorVB = nullptr; m_floorIB = nullptr;
        m_constantBuffer = nullptr; m_rasterizer = nullptr; m_sampler = nullptr; m_whiteTexture = nullptr;
        m_robotVB = nullptr; m_robotIB = nullptr; m_robotTexture = nullptr;
        m_swordVB = nullptr; m_swordIB = nullptr;
        m_textBrush = nullptr; m_accentBrush = nullptr; m_panelBrush = nullptr; m_lockBrush = nullptr; m_goldBrush = nullptr;
        m_avatarTex = nullptr; m_avatarQuadVB = nullptr; m_avatarQuadIB = nullptr; m_screenVB = nullptr; m_screenIB = nullptr; m_avatarTexFor.clear(); m_avatarTexDevice = nullptr;
        m_starVB = nullptr; m_starIB = nullptr;
        m_d2dContext = nullptr; m_d2dDevice = nullptr;
        if (m_context) m_context->ClearState();

        CreateDevice();
        XiCrash::Gpu(m_device.get(), static_cast<int>(m_featureLevel));
        CreateScene();
        CreateSizeDependentResources();
        XiCrash::Event("Graphics rebuilt after the device was lost.");
    }

    // ------------------------------------------------------------------ game logic

    void Renderer::ComputeBounds(SceneObject& o) const
    {
        XMFLOAT3 lo(1e9f, 1e9f, 1e9f), hi(-1e9f, -1e9f, -1e9f);
        float volume = 0.0f;
        for (auto const& p : o.pieces)
        {
            float r = 0.5f * std::max(p.scale.x, std::max(p.scale.y, p.scale.z));
            float ry = (p.localRot.x != 0.0f || p.localRot.z != 0.0f) ? r : 0.5f * p.scale.y;
            lo.x = std::min(lo.x, p.localPos.x - r); hi.x = std::max(hi.x, p.localPos.x + r);
            lo.y = std::min(lo.y, p.localPos.y - ry); hi.y = std::max(hi.y, p.localPos.y + ry);
            lo.z = std::min(lo.z, p.localPos.z - r); hi.z = std::max(hi.z, p.localPos.z + r);
            volume += p.scale.x * p.scale.y * p.scale.z;
        }
        if (o.pieces.empty()) { lo = XMFLOAT3(-0.5f, -0.5f, -0.5f); hi = XMFLOAT3(0.5f, 0.5f, 0.5f); }
        o.boundsCenter = XMFLOAT3((lo.x + hi.x) * 0.5f, (lo.y + hi.y) * 0.5f, (lo.z + hi.z) * 0.5f);
        o.radius = 0.5f * std::max(hi.x - lo.x, std::max(hi.y - lo.y, hi.z - lo.z));
        o.minY = lo.y;
        float density = o.hologram ? 0.6f : 2.0f;
        o.mass = std::max(0.3f, volume * density);
    }

    DirectX::XMMATRIX Renderer::ObjectMatrix(SceneObject const& o) const
    {
        float bob = o.held ? 0.0f : o.bobAmount * std::sin(m_time * o.bobSpeed + o.bobPhase);
        float slide = o.slideAmount * std::sin(m_time * 0.9f + o.bobPhase);
        XMMATRIX m = XMMatrixRotationY(o.yaw + o.extraYaw + m_time * o.spinSpeed);
        if (o.tipAngle > 0.0f)
        {
            // Fall over around the base, toward tipDir.
            XMVECTOR dir = XMVectorSet(std::sin(o.tipDir), 0.0f, -std::cos(o.tipDir), 0.0f);
            XMVECTOR axis = XMVector3Cross(XMVectorSet(0, 1, 0, 0), dir);
            m = m * XMMatrixRotationAxis(axis, o.tipAngle);
        }
        float sy = std::sin(o.yaw), cy = std::cos(o.yaw);
        return m * XMMatrixTranslation(o.position.x + o.offset.x + cy * slide, o.position.y + o.offset.y + bob,
                                       o.position.z + o.offset.z - sy * slide);
    }

    DirectX::XMVECTOR Renderer::ObjectCenter(SceneObject const& o) const
    {
        return XMVector3TransformCoord(XMLoadFloat3(&o.boundsCenter), ObjectMatrix(o));
    }

    // Where a carried object floats: in front of XiRo's hands, further out for big things.
    DirectX::XMVECTOR Renderer::HoldPoint(SceneObject const& o) const
    {
        float sinB = std::sin(m_bodyYaw), cosB = std::cos(m_bodyYaw);
        float crouchScale = 1.0f - 0.3f * m_crouch;
        float height = std::max(1.25f * crouchScale, o.radius + 0.1f);
        float reach = 0.7f + o.radius;
        return XMVectorSet(m_playerPos.x + sinB * reach, m_playerPos.y + height, m_playerPos.z - cosB * reach, 0.0f);
    }

    // The object closest to the middle of the view (within 25 m), or -1.
    int Renderer::FindTarget() const
    {
        XMVECTOR cam = XMLoadFloat3(&m_camPos);
        XMVECTOR fwd = XMLoadFloat3(&m_camForward);
        int best = -1;
        float bestScore = 1e9f;
        for (int i = 0; i < static_cast<int>(m_objects.size()); ++i)
        {
            auto const& o = m_objects[i];
            if (o.held || o.respawn > 0.0f) continue;
            XMVECTOR v = XMVectorSubtract(ObjectCenter(o), cam);
            float t = XMVectorGetX(XMVector3Dot(v, fwd));
            if (t < 0.5f || t > 25.0f) continue;
            float perp = XMVectorGetX(XMVector3Length(XMVectorSubtract(v, XMVectorScale(fwd, t))));
            float score = (perp - o.radius * 0.8f) / t;
            if (score < 0.1f && score < bestScore)
            {
                bestScore = score;
                best = i;
            }
        }
        return best;
    }

    void Renderer::RemoveObject(int index)
    {
        auto fix = [&](int& ref) { if (ref == index) ref = -1; else if (ref > index) --ref; };
        fix(m_held); fix(m_target); fix(m_fetchTarget); fix(m_aimLock);
        m_objects.erase(m_objects.begin() + index);
    }

    // Breaks an object into its pieces, which fly apart away from "from".
    void Renderer::BreakObject(int index, FXMVECTOR from, float power)
    {
        SceneObject src = m_objects[index];
        XMMATRIX world = ObjectMatrix(src);
        float yaw = src.yaw + src.extraYaw;
        std::vector<SceneObject> parts;
        for (auto const& p : src.pieces)
        {
            XMVECTOR c = XMVector3TransformCoord(XMLoadFloat3(&p.localPos), world);
            SceneObject o;
            XMStoreFloat3(&o.position, c);
            Piece q = p;
            q.localPos = XMFLOAT3(0, 0, 0);
            o.pieces.push_back(q);
            o.kind = ObjectKind::Plain;
            o.hologram = src.hologram;
            o.gravity = true;
            o.yaw = yaw;
            XMVECTOR out = XMVectorSubtract(c, from);
            out = XMVectorSetY(out, 0.0f);
            out = XMVector3Normalize(XMVectorAdd(XMVector3Normalize(out),
                XMVectorSet((Random01() - 0.5f) * 0.8f, 0.6f + Random01() * 0.6f, (Random01() - 0.5f) * 0.8f, 0.0f)));
            XMFLOAT3 v;
            XMStoreFloat3(&v, XMVectorScale(out, power * (0.6f + 0.6f * Random01())));
            o.velocity = XMFLOAT3(src.velocity.x + v.x, src.velocity.y + v.y, src.velocity.z + v.z);
            o.extraSpin = (Random01() - 0.5f) * 10.0f;
            ComputeBounds(o);
            parts.push_back(o);
        }
        RemoveObject(index);
        for (auto& o : parts) m_objects.push_back(o);
        m_audio.Play(Sound::Crash);
    }

    // Chopping a fruit splits it into two halves (small halves can be chopped again).
    void Renderer::SplitFruit(int index)
    {
        SceneObject a = m_objects[index];
        if (a.pieces.empty()) return;
        Piece& p = a.pieces[0];
        float size = std::max(p.scale.x, std::max(p.scale.y, p.scale.z));
        XMVECTOR c = ObjectCenter(a);
        float sinB = std::sin(m_bodyYaw), cosB = std::cos(m_bodyYaw);
        XMFLOAT3 side(cosB, 0.0f, sinB);

        p.scale.x *= 0.55f;
        p.emissive = 0.5f;
        a.kind = size > 0.12f ? ObjectKind::Fruit : ObjectKind::Plain;
        a.held = false;
        a.offset = XMFLOAT3(0, 0, 0);
        a.tipAngle = 0.0f;
        a.yaw = m_bodyYaw + XM_PIDIV2;
        a.extraYaw = 0.0f;
        a.id = 0;                         // the halves are new objects
        SceneObject b = a;
        XMFLOAT3 cc;
        XMStoreFloat3(&cc, c);
        a.position = XMFLOAT3(cc.x + side.x * size * 0.3f, cc.y, cc.z + side.z * size * 0.3f);
        b.position = XMFLOAT3(cc.x - side.x * size * 0.3f, cc.y, cc.z - side.z * size * 0.3f);
        a.velocity = XMFLOAT3(side.x * 2.5f, 2.5f, side.z * 2.5f);
        b.velocity = XMFLOAT3(-side.x * 2.5f, 2.5f, -side.z * 2.5f);
        a.extraSpin = 4.0f; b.extraSpin = -4.0f;
        a.gravity = b.gravity = true;
        ComputeBounds(a); ComputeBounds(b);
        RemoveObject(index);
        m_objects.push_back(a);
        m_objects.push_back(b);
        m_audio.Play(Sound::Chop);
        m_audio.Play(Sound::Splat, 0.7f);
    }

    // Fruit types: 0 apple, 1 orange, 2 banana, 3 watermelon, 4 pear.
    int Renderer::SpawnFruit(XMFLOAT3 position, int type)
    {
        SceneObject o;
        o.position = position;
        o.kind = ObjectKind::Fruit;
        o.hologram = true;
        o.gravity = true;
        Piece p;
        p.mesh = MeshKind::Sphere;
        switch (type)
        {
        case 0:  p.scale = XMFLOAT3(0.22f, 0.22f, 0.22f); p.color = HoloRed; break;
        case 1:  p.scale = XMFLOAT3(0.24f, 0.24f, 0.24f); p.color = HoloOrange; break;
        case 2:  p.scale = XMFLOAT3(0.42f, 0.11f, 0.11f); p.color = HoloYellow; p.localRot = XMFLOAT3(0.0f, 0.0f, 0.25f); break;
        case 3:  p.scale = XMFLOAT3(0.55f, 0.45f, 0.45f); p.color = HoloGreen; break;
        default: p.scale = XMFLOAT3(0.2f, 0.26f, 0.2f); p.color = XMFLOAT3(0.6f, 1.0f, 0.3f); break;
        }
        p.emissive = 0.2f;
        o.pieces.push_back(p);
        ComputeBounds(o);
        m_objects.push_back(o);
        return static_cast<int>(m_objects.size()) - 1;
    }

    void Renderer::BuildStreet()
    {
        m_objects.clear();
        m_animalRigs.clear();
        m_held = m_target = m_fetchTarget = m_aimLock = -1;
        m_citySelected = 0;
        m_cityUndo.clear();
        ResetBike();
        m_flying = false;
        m_flyTilt = 0.0f;
        m_stars.clear();
        m_score = m_starHits = m_starThrows = 0;

        auto box = [](XMFLOAT3 pos, XMFLOAT3 scale, XMFLOAT3 color, float emissive = 0.0f, MeshKind mesh = MeshKind::Cube, XMFLOAT3 rot = XMFLOAT3(0, 0, 0))
        {
            Piece p;
            p.localPos = pos; p.scale = scale; p.color = color; p.emissive = emissive; p.mesh = mesh; p.localRot = rot;
            return p;
        };
        auto finish = [&](SceneObject& o) { ComputeBounds(o); m_objects.push_back(o); };

        // --- Original solid scene: glowing core, pillars, floating cubes, blocks.
        const XMFLOAT3 cyan(0.0f, 0.85f, 1.0f);
        const XMFLOAT3 violet(0.55f, 0.35f, 1.0f);
        const XMFLOAT3 steel(0.55f, 0.62f, 0.72f);
        auto solid = [&](XMFLOAT3 pos, XMFLOAT3 scale, XMFLOAT3 color, float emissive, float spin, float bob)
        {
            SceneObject o;
            o.position = pos; o.spinSpeed = spin; o.bobAmount = bob; o.bobPhase = pos.x;
            o.pieces.push_back(box(XMFLOAT3(0, 0, 0), scale, color, emissive));
            finish(o);
        };
        solid(XMFLOAT3(0, 1.6f, 0), XMFLOAT3(1.0f, 1.0f, 1.0f), cyan, 1.0f, 0.8f, 0.25f);
        for (int i = 0; i < 12; ++i)
        {
            float a = XM_2PI * i / 12.0f;
            solid(XMFLOAT3(std::sin(a) * 14.0f, 3.0f, std::cos(a) * 14.0f), XMFLOAT3(1.0f, 6.0f, 1.0f), steel, 0.0f, 0.0f, 0.0f);
        }
        for (int i = 0; i < 24; ++i)
        {
            float a = XM_2PI * i / 24.0f + 0.13f;
            float r = 4.0f + (i % 4) * 2.2f;
            float h = 0.8f + (i % 5) * 0.5f;
            float size = 0.35f + (i % 3) * 0.15f;
            solid(XMFLOAT3(std::sin(a) * r, h, std::cos(a) * r), XMFLOAT3(size, size, size),
                  (i % 2) ? violet : cyan, 0.35f, 0.4f + (i % 3) * 0.3f, 0.15f);
        }
        const XMFLOAT3 blocks[] = { {-6, 0.5f, 8}, {7, 0.5f, 6}, {-9, 0.5f, -5}, {5, 0.5f, -9} };
        for (auto const& b : blocks) solid(b, XMFLOAT3(2.0f, 1.0f, 2.0f), steel, 0.0f, 0.0f, 0.0f);

        // --- Holographic street.
        auto holo = [&](XMFLOAT3 pos, float yaw, ObjectKind kind) { SceneObject o; o.position = pos; o.yaw = yaw; o.kind = kind; o.hologram = true; o.gravity = true; return o; };

        // Fruit store (static building) facing the player's start.
        {
            SceneObject s = holo(XMFLOAT3(0.0f, 0.0f, -24.0f), 0.0f, ObjectKind::Store);
            s.isStatic = true; s.gravity = false;
            s.pieces.push_back(box(XMFLOAT3(0, 1.6f, -2.0f), XMFLOAT3(8.0f, 3.2f, 0.2f), HoloCyan));                 // back wall
            s.pieces.push_back(box(XMFLOAT3(-4.0f, 1.6f, 0.0f), XMFLOAT3(0.2f, 3.2f, 4.0f), HoloCyan));             // side walls
            s.pieces.push_back(box(XMFLOAT3(4.0f, 1.6f, 0.0f), XMFLOAT3(0.2f, 3.2f, 4.0f), HoloCyan));
            s.pieces.push_back(box(XMFLOAT3(0, 3.3f, 0.2f), XMFLOAT3(8.6f, 0.2f, 4.6f), HoloCyan));                  // roof
            for (int i = 0; i < 6; ++i)                                                                              // striped awning
                s.pieces.push_back(box(XMFLOAT3(-3.6f + i * 1.44f, 2.9f, 2.7f), XMFLOAT3(1.44f, 0.08f, 1.3f),
                                       (i % 2) ? HoloMagenta : HoloCyan, 0.2f, MeshKind::Cube, XMFLOAT3(-0.35f, 0, 0)));
            s.pieces.push_back(box(XMFLOAT3(0, 0.55f, 1.6f), XMFLOAT3(7.0f, 1.1f, 0.8f), HoloAmber));                // counter
            s.pieces.push_back(box(XMFLOAT3(0, 1.0f, -1.5f), XMFLOAT3(7.4f, 0.08f, 0.6f), HoloAmber));               // shelves
            s.pieces.push_back(box(XMFLOAT3(0, 1.8f, -1.5f), XMFLOAT3(7.4f, 0.08f, 0.6f), HoloAmber));
            s.pieces.push_back(box(XMFLOAT3(0, 3.95f, 2.0f), XMFLOAT3(5.0f, 0.8f, 0.12f), HoloMagenta, 0.8f));       // sign
            finish(s);

            // Fruit on the counter and shelves.
            for (int i = 0; i < 12; ++i)
            {
                int type = i % 5;
                SpawnFruit(XMFLOAT3(-3.0f + i * 0.55f, 1.35f, -24.0f + 1.6f), type == 3 ? 0 : type);
            }
            for (int i = 0; i < 8; ++i) SpawnFruit(XMFLOAT3(-3.2f + i * 0.9f, 1.25f, -25.5f), i % 5);
            for (int i = 0; i < 8; ++i) SpawnFruit(XMFLOAT3(-3.2f + i * 0.9f, 2.05f, -25.5f), (i + 2) % 5);
            SpawnFruit(XMFLOAT3(-2.0f, 1.45f, -22.35f), 3);
            SpawnFruit(XMFLOAT3(2.2f, 1.45f, -22.35f), 3);

            // Fruit crates out front.
            for (int c = 0; c < 2; ++c)
            {
                float x = c ? 5.6f : -5.6f;
                SceneObject crate = holo(XMFLOAT3(x, 0.0f, -20.6f), 0.2f * (c ? 1.0f : -1.0f), ObjectKind::Crate);
                crate.pieces.push_back(box(XMFLOAT3(0, 0.4f, 0), XMFLOAT3(1.0f, 0.06f, 1.0f), HoloAmber));
                crate.pieces.push_back(box(XMFLOAT3(0, 0.05f, 0), XMFLOAT3(1.0f, 0.06f, 1.0f), HoloAmber));
                crate.pieces.push_back(box(XMFLOAT3(-0.47f, 0.22f, 0), XMFLOAT3(0.06f, 0.4f, 1.0f), HoloAmber));
                crate.pieces.push_back(box(XMFLOAT3(0.47f, 0.22f, 0), XMFLOAT3(0.06f, 0.4f, 1.0f), HoloAmber));
                crate.pieces.push_back(box(XMFLOAT3(0, 0.22f, -0.47f), XMFLOAT3(1.0f, 0.4f, 0.06f), HoloAmber));
                crate.pieces.push_back(box(XMFLOAT3(0, 0.22f, 0.47f), XMFLOAT3(1.0f, 0.4f, 0.06f), HoloAmber));
                finish(crate);
                for (int f = 0; f < 4; ++f)
                    SpawnFruit(XMFLOAT3(x - 0.25f + (f % 2) * 0.5f, 0.75f, -20.85f + (f / 2) * 0.5f), c ? 1 : 0);
            }
        }

        // Trees.
        const XMFLOAT3 treeSpots[] = { {-17, 0, -8}, {17, 0, -8}, {-18, 0, 6}, {18, 0, 6}, {-10, 0, -31}, {10, 0, -31}, {-22, 0, -20}, {22, 0, -20} };
        for (auto const& t : treeSpots)
        {
            SceneObject tree = holo(t, Random01() * XM_2PI, ObjectKind::Tree);
            tree.fruitLeft = 3;
            tree.pieces.push_back(box(XMFLOAT3(0, 1.3f, 0), XMFLOAT3(0.4f, 2.6f, 0.4f), HoloAmber, 0.0f, MeshKind::Cylinder));
            tree.pieces.push_back(box(XMFLOAT3(0, 3.2f, 0), XMFLOAT3(2.4f, 2.0f, 2.4f), HoloGreen, 0.1f, MeshKind::Sphere));
            tree.pieces.push_back(box(XMFLOAT3(0.7f, 3.8f, 0.3f), XMFLOAT3(1.6f, 1.4f, 1.6f), HoloGreen, 0.1f, MeshKind::Sphere));
            tree.pieces.push_back(box(XMFLOAT3(-0.6f, 3.7f, -0.4f), XMFLOAT3(1.7f, 1.5f, 1.7f), HoloGreen, 0.1f, MeshKind::Sphere));
            finish(tree);
        }

        // Cars.
        auto addCar = [&](XMFLOAT3 pos, float yaw, XMFLOAT3 color)
        {
            SceneObject car = holo(pos, yaw, ObjectKind::Vehicle);
            car.pieces.push_back(box(XMFLOAT3(0, 0.6f, 0), XMFLOAT3(1.8f, 0.6f, 4.0f), color));                       // body
            car.pieces.push_back(box(XMFLOAT3(0, 1.15f, 0.2f), XMFLOAT3(1.6f, 0.55f, 2.0f), color));                  // cabin
            for (int w = 0; w < 4; ++w)
                car.pieces.push_back(box(XMFLOAT3((w % 2) ? 0.95f : -0.95f, 0.35f, (w / 2) ? 1.3f : -1.3f),
                                         XMFLOAT3(0.7f, 0.25f, 0.7f), HoloCyan, 0.0f, MeshKind::Cylinder, XMFLOAT3(0, 0, XM_PIDIV2)));
            car.pieces.push_back(box(XMFLOAT3(-0.6f, 0.65f, -2.02f), XMFLOAT3(0.35f, 0.15f, 0.05f), HoloYellow, 1.0f));  // headlights
            car.pieces.push_back(box(XMFLOAT3(0.6f, 0.65f, -2.02f), XMFLOAT3(0.35f, 0.15f, 0.05f), HoloYellow, 1.0f));
            car.pieces.push_back(box(XMFLOAT3(-0.6f, 0.65f, 2.02f), XMFLOAT3(0.35f, 0.15f, 0.05f), HoloRed, 1.0f));     // tail lights
            car.pieces.push_back(box(XMFLOAT3(0.6f, 0.65f, 2.02f), XMFLOAT3(0.35f, 0.15f, 0.05f), HoloRed, 1.0f));
            finish(car);
        };
        addCar(XMFLOAT3(9.0f, 0.0f, -15.0f), 0.3f, HoloMagenta);
        addCar(XMFLOAT3(17.0f, 0.0f, -26.0f), 1.6f, HoloCyan);

        // Truck.
        {
            SceneObject truck = holo(XMFLOAT3(-12.0f, 0.0f, -16.0f), 1.2f, ObjectKind::Vehicle);
            truck.pieces.push_back(box(XMFLOAT3(0, 0.55f, 0), XMFLOAT3(2.2f, 0.3f, 6.6f), HoloAmber));                 // chassis
            truck.pieces.push_back(box(XMFLOAT3(0, 1.45f, -2.4f), XMFLOAT3(2.2f, 1.6f, 1.8f), HoloAmber));            // cab
            truck.pieces.push_back(box(XMFLOAT3(0, 1.9f, 1.0f), XMFLOAT3(2.4f, 2.4f, 4.6f), HoloCyan));               // cargo box
            const float wz[3] = { -2.4f, 0.6f, 2.2f };
            for (int w = 0; w < 6; ++w)
                truck.pieces.push_back(box(XMFLOAT3((w % 2) ? 1.15f : -1.15f, 0.45f, wz[w / 2]),
                                           XMFLOAT3(0.9f, 0.35f, 0.9f), HoloMagenta, 0.0f, MeshKind::Cylinder, XMFLOAT3(0, 0, XM_PIDIV2)));
            truck.pieces.push_back(box(XMFLOAT3(-0.7f, 1.0f, -3.32f), XMFLOAT3(0.4f, 0.2f, 0.05f), HoloYellow, 1.0f));
            truck.pieces.push_back(box(XMFLOAT3(0.7f, 1.0f, -3.32f), XMFLOAT3(0.4f, 0.2f, 0.05f), HoloYellow, 1.0f));
            finish(truck);
        }

        // Fences around the store lot.
        auto addFence = [&](XMFLOAT3 pos, float yaw)
        {
            SceneObject f = holo(pos, yaw, ObjectKind::Fence);
            f.pieces.push_back(box(XMFLOAT3(-1.2f, 0.6f, 0), XMFLOAT3(0.12f, 1.2f, 0.12f), HoloCyan));
            f.pieces.push_back(box(XMFLOAT3(1.2f, 0.6f, 0), XMFLOAT3(0.12f, 1.2f, 0.12f), HoloCyan));
            f.pieces.push_back(box(XMFLOAT3(0, 0.9f, 0), XMFLOAT3(2.4f, 0.08f, 0.06f), HoloCyan, 0.2f));
            f.pieces.push_back(box(XMFLOAT3(0, 0.45f, 0), XMFLOAT3(2.4f, 0.08f, 0.06f), HoloCyan, 0.2f));
            finish(f);
        };
        for (int i = 0; i < 3; ++i)
        {
            addFence(XMFLOAT3(-13.0f + i * 2.4f, 0.0f, -18.0f), 0.0f);
            addFence(XMFLOAT3(8.2f + i * 2.4f, 0.0f, -18.0f), 0.0f);
        }
        for (int i = 0; i < 4; ++i)
        {
            addFence(XMFLOAT3(-14.2f, 0.0f, -19.2f - i * 2.4f), XM_PIDIV2);
            addFence(XMFLOAT3(14.2f, 0.0f, -19.2f - i * 2.4f), XM_PIDIV2);
        }

        BuildRange();
        PlaceQueue();   // 1.39: the players in the queue, as their avatars
    }

    void Renderer::StartAction(int action, const wchar_t* label)
    {
        if (m_action[action] >= 0.0f) return;
        m_action[action] = 0.0f;
        m_actionLabel = label;
        m_actionLabelTime = 1.0f;
        bool kick = (action == ActLeftKick || action == ActRightKick);
        m_audio.Play(kick ? Sound::Kick : Sound::Swing, (action == ActRightArm && m_swordEquipped) ? 1.0f : 0.8f);
    }

    // At the peak of a swing or kick, whatever is close in front reacts:
    // the sword chops (fruit splits, trees fall, fences/cars/crates break),
    // kicks and punches knock things away, break fences and crates, and shake fruit off trees.
    void Renderer::ApplyHit(int action)
    {
        float sinB = std::sin(m_bodyYaw), cosB = std::cos(m_bodyYaw);
        XMVECTOR fwd = XMVectorSet(sinB, 0.0f, -cosB, 0.0f);
        XMVECTOR right = XMVectorSet(cosB, 0.0f, sinB, 0.0f);   // XiRo's right
        bool kick = (action == ActLeftKick || action == ActRightKick);
        bool left = (action == ActLeftArm || action == ActLeftKick);
        bool chop = (action == ActRightArm && m_swordEquipped);
        float crouchScale = 1.0f - 0.3f * m_crouch;

        float height = kick ? 0.55f : 1.3f * crouchScale;
        float reachDist = kick ? 0.8f : (chop ? 1.3f : 0.75f);
        float side = (kick ? 0.12f : 0.25f) * (left ? -1.0f : 1.0f);
        XMVECTOR body = XMLoadFloat3(&m_playerPos);
        XMVECTOR reach = XMVectorAdd(body,
            XMVectorAdd(XMVectorSet(0.0f, height, 0.0f, 0.0f), XMVectorAdd(XMVectorScale(fwd, reachDist), XMVectorScale(right, side))));
        float hitRadius = chop ? 1.4f : 1.0f;
        float power = kick ? 8.0f : (chop ? 9.0f : 6.0f);

        // Find what was hit first, then react (reacting can add or remove objects).
        std::vector<int> hits;
        for (int i = 0; i < static_cast<int>(m_objects.size()); ++i)
        {
            auto const& o = m_objects[i];
            if (o.held || o.respawn > 0.0f) continue;
            float dist = XMVectorGetX(XMVector3Length(XMVectorSubtract(ObjectCenter(o), reach)));
            // Big objects: measure to their nearest side rather than their centre.
            float size = std::min(o.radius, 2.5f);
            if (dist <= hitRadius + size) hits.push_back(i);
        }
        if (hits.empty()) return;

        bool anything = false;
        for (int h = static_cast<int>(hits.size()) - 1; h >= 0; --h)   // high to low so removals keep indices valid
        {
            int i = hits[h];
            auto& o = m_objects[i];
            if (o.isStatic) { anything = true; continue; }

            XMVECTOR c = ObjectCenter(o);
            XMVECTOR dir = XMVectorSetY(XMVectorSubtract(c, body), 0.0f);
            if (XMVectorGetX(XMVector3LengthSq(dir)) < 1e-4f) dir = fwd;
            dir = XMVector3Normalize(XMVectorAdd(XMVector3Normalize(dir), XMVectorSet(0.0f, 0.35f, 0.0f, 0.0f)));

            switch (o.kind)
            {
            case ObjectKind::Animal:
                ScoreHit(i, c);
                anything = true;
                continue;
            case ObjectKind::Fruit:
                if (chop) { SplitFruit(i); anything = true; continue; }
                break;
            case ObjectKind::Tree:
                if (chop && o.tipAngle == 0.0f)
                {
                    o.tipDir = m_bodyYaw;           // falls away from XiRo
                    o.tipVel = 0.4f;
                    m_audio.Play(Sound::Chop);
                    m_actionLabel = L"Timber!";
                    m_actionLabelTime = 1.2f;
                    anything = true;
                    continue;
                }
                if (!chop && o.tipAngle == 0.0f)
                {
                    // Shake it: a fruit drops from the leaves.
                    if (o.fruitLeft > 0)
                    {
                        --o.fruitLeft;
                        XMFLOAT3 top;
                        XMStoreFloat3(&top, ObjectCenter(o));
                        float a = Random01() * XM_2PI;
                        SpawnFruit(XMFLOAT3(top.x + std::sin(a) * 0.9f, top.y + 0.5f, top.z + std::cos(a) * 0.9f), Random01() < 0.5f ? 0 : 4);
                    }
                    m_audio.Play(Sound::Hit, 0.7f);
                    anything = true;
                    continue;
                }
                break;
            case ObjectKind::Fence:
            case ObjectKind::Crate:
                if (chop || kick) { BreakObject(i, body, chop ? 6.0f : 5.0f); anything = true; continue; }
                break;
            case ObjectKind::Vehicle:
                if (chop) { BreakObject(i, body, 4.0f); anything = true; continue; }
                m_audio.Play(Sound::Honk);
                break;
            default:
                break;
            }

            // Knock it away (heavier things move less).
            XMFLOAT3 imp;
            XMStoreFloat3(&imp, XMVectorScale(dir, power / std::sqrt(o.mass)));
            o.velocity.x += imp.x; o.velocity.y += imp.y; o.velocity.z += imp.z;
            o.extraSpin += (left ? -4.0f : 4.0f) / o.mass;
            anything = true;
        }
        if (anything) m_audio.Play(Sound::Hit);
    }

    void Renderer::DoPickUpOrDrop()
    {
        if (m_held >= 0)
        {
            auto& o = m_objects[m_held];
            o.held = false;
            o.velocity = XMFLOAT3(0, 0, 0);
            m_held = -1;
            m_grabAnim = 0.0f;   // 1.42: the hands open to let it go
            m_actionLabel = L"Dropped";
            m_actionLabelTime = 1.0f;
            return;
        }

        int t = FindTarget();
        if (t < 0) { m_actionLabel = L"Nothing in view to pick up"; m_actionLabelTime = 1.2f; return; }

        if (m_objects[t].kind == ObjectKind::Store)
        {
            // Interacting with the store hands XiRo a fresh fruit.
            int f = SpawnFruit(XMFLOAT3(m_playerPos.x, m_playerPos.y + 1.3f, m_playerPos.z), static_cast<int>(Random01() * 4.99f));
            m_held = f;
            m_objects[f].held = true;
            m_actionLabel = L"Took a fruit from the store";
            m_actionLabelTime = 1.2f;
            m_grabAnim = 0.0f;
            m_audio.Play(Sound::Pickup);
            return;
        }
        if (!Carryable(m_objects[t]))
        {
            m_actionLabel = L"That's a target: throw a ninja star at it";
            m_actionLabelTime = 1.2f;
            return;
        }

        m_held = t;
        auto& o = m_objects[t];
        o.held = true;
        o.velocity = XMFLOAT3(0, 0, 0);
        o.tipAngle = 0.0f;
        o.tipVel = 0.0f;
        m_actionLabel = L"Picked up";
        m_actionLabelTime = 1.0f;
        m_grabAnim = 0.0f;   // 1.42: the hands open as they reach, then close on it
        m_audio.Play(Sound::Pickup);
    }

    void Renderer::DoThrow()
    {
        if (m_held < 0) { m_actionLabel = L"Not holding anything"; m_actionLabelTime = 1.0f; return; }
        auto& o = m_objects[m_held];
        o.held = false;
        o.gravity = o.gravity || o.hologram;
        float speed = 16.0f / std::sqrt(std::max(1.0f, o.mass));
        o.velocity = XMFLOAT3(m_camForward.x * speed, m_camForward.y * speed + 2.5f, m_camForward.z * speed);
        o.extraSpin += 3.0f / std::max(1.0f, o.mass);
        m_held = -1;
        m_actionLabel = L"Thrown";
        m_actionLabelTime = 1.0f;
        m_audio.Play(Sound::Throw);
    }

    void Renderer::SetSword(bool on)
    {
        if (on == m_swordEquipped) return;
        m_swordEquipped = on;
        m_actionLabel = on ? L"Sword drawn" : L"Sword put away";
        m_actionLabelTime = 1.0f;
        m_audio.Play(on ? Sound::SwordOn : Sound::SwordOff);
    }

    void Renderer::HandleInput(float dt)
    {
        float moveFwd = 0.0f, moveStrafe = 0.0f;
        bool sprint = false;

        // The controller, plus the keyboard and mouse on a PC (both can be used together).
        auto pads = Gamepad::Gamepads();
        GamepadReading r{};
        bool pad = pads.Size() > 0;
        if (pad) r = pads.GetAt(0).GetCurrentReading();
        MergeVrPad(r, pad);   // 1.37: the VR controllers' buttons and sticks, mapped by what is open

        // The web browser takes the controller and keyboard while open (the controller is a pointer
        // in the page on the Xbox). View closes it.
        m_web.Layout(m_mode == StereoMode::SideBySide ? 1 : m_mode == StereoMode::TopBottom ? 2 : 0);
        if (m_web.TakeClosed()) m_actionLabel = L"Browser closed", m_actionLabelTime = 1.5f;
#ifdef XI_DESKTOP
        m_keys.SetPointerFree(m_web.IsOpen() || (m_theater.IsOpen() && m_wallWebOn));   // 1.43: the pointer clicks the wall's page
#else
        m_keys.SetPointerFree(m_web.IsOpen());
#endif
        if (m_web.IsOpen())
        {
            m_keys.SetTyping(true);
            if (Has(r.Buttons, GamepadButtons::View) && !Has(m_prevButtons, GamepadButtons::View)) CloseBrowser();
            m_prevButtons = r.Buttons;
            m_prevLT = r.LeftTrigger;
            m_prevRT = r.RightTrigger;
            UpdatePlayer(dt, 0.0f, 0.0f, false);
            return;
        }
        bool keys = m_keys.Merge(r, dt);
        m_keysOnly = keys && !pad;
        m_hasController = pad || keys;
        if (m_hasController)
        {
            auto pressed = [&](GamepadButtons b) { return Has(r.Buttons, b) && !Has(m_prevButtons, b); };
            auto released = [&](GamepadButtons b) { return !Has(r.Buttons, b) && Has(m_prevButtons, b); };

            // 1.39: the profile setup (Muse name, then avatar) takes the controller while open.
            if (m_profileSetup)
            {
                UpdateProfileSetup(r, m_prevButtons);
                m_prevButtons = r.Buttons;
                m_prevLT = r.LeftTrigger;
                m_prevRT = r.RightTrigger;
                UpdatePlayer(dt, 0.0f, 0.0f, false);
                return;
            }

            // Display settings take the controller while open.
            if (m_settings)
            {
                UpdateSettings(r, m_prevButtons);
                m_prevButtons = r.Buttons;
                m_prevLT = r.LeftTrigger;
                m_prevRT = r.RightTrigger;
                m_crouch = std::clamp(m_crouch - 6.0f * dt, 0.0f, 1.0f);
                UpdatePlayer(dt, 0.0f, 0.0f, false);
                return;
            }

            // "Reset XiWorld?" takes the controller until it's answered: A (or Menu again) resets, B keeps everything.
            if (m_resetConfirm)
            {
                if (pressed(GamepadButtons::A) || pressed(GamepadButtons::Menu)) ResetWorld();
                else if (pressed(GamepadButtons::B)) CancelResetWorld();
                m_prevButtons = r.Buttons;
                m_prevLT = r.LeftTrigger;
                m_prevRT = r.RightTrigger;
                UpdatePlayer(dt, 0.0f, 0.0f, false);
                return;
            }

            // 1.41.3: the controls card takes the controller while it is open.
            if (m_controlsCard)
            {
                UpdateControlsCard(r, m_prevButtons);
                m_prevButtons = r.Buttons;
                m_prevLT = r.LeftTrigger;
                m_prevRT = r.RightTrigger;
                m_crouch = std::clamp(m_crouch - 6.0f * dt, 0.0f, 1.0f);
                UpdatePlayer(dt, 0.0f, 0.0f, false);
                return;
            }

            // The Gamebar takes the controller while it is open.
            if (m_gamebar)
            {
                UpdateGamebar(r, m_prevButtons);
                m_prevButtons = r.Buttons;
                m_prevLT = r.LeftTrigger;
                m_prevRT = r.RightTrigger;
                m_crouch = std::clamp(m_crouch - 6.0f * dt, 0.0f, 1.0f);
                UpdatePlayer(dt, 0.0f, 0.0f, false);
                return;
            }

            // 1.42: the Multiplayer panel takes the controller while open.
            if (m_mpPanel)
            {
                UpdateMpPanel(r, m_prevButtons);
                m_prevButtons = r.Buttons;
                m_prevLT = r.LeftTrigger;
                m_prevRT = r.RightTrigger;
                m_crouch = std::clamp(m_crouch - 6.0f * dt, 0.0f, 1.0f);
                UpdatePlayer(dt, 0.0f, 0.0f, false);
                return;
            }

            // 1.41: the quest list, the Lore Quiz and fishing take the controller while open.
            if (QuestTakesController())
            {
                if (m_relicPuzzle.open) UpdateRelicPuzzleInput(r, m_prevButtons);
                else if (m_quiz.open) UpdateQuizInput(r, m_prevButtons);
                else if (m_fishing.open) UpdateFishingInput(r, m_prevButtons);
                else UpdateQuestPanel(r, m_prevButtons);
                if (m_fishing.open)
                {
                    m_yaw   += DeadZone(r.RightThumbstickX) * 2.4f * dt;   // look around the lake
                    m_pitch += DeadZone(r.RightThumbstickY) * 1.6f * dt;
                }
                m_prevButtons = r.Buttons;
                m_prevLT = r.LeftTrigger;
                m_prevRT = r.RightTrigger;
                m_crouch = std::clamp(m_crouch - 6.0f * dt, 0.0f, 1.0f);
                UpdatePlayer(dt, 0.0f, 0.0f, false);
                return;
            }

            // The theatre takes the controller while it's open.
            if (m_theater.IsOpen())
            {
                UpdateTheaterInput(r, m_prevButtons, dt);
                m_prevButtons = r.Buttons;
                m_prevLT = r.LeftTrigger;
                m_prevRT = r.RightTrigger;
                UpdatePlayer(dt, 0.0f, 0.0f, false);
                return;
            }
            if (m_cityMenu)
            {
                // The city menu has the buttons; the sticks still walk XiRo and look around.
                UpdateCityMenu(r, m_prevButtons);
                m_crouch = std::clamp(m_crouch - 6.0f * dt, 0.0f, 1.0f);
            }
            else
            {
            bool xHeld = Has(r.Buttons, GamepadButtons::X);

            // A: jump; press it again in the air for a super jump. Climbs while flying.
            if (pressed(GamepadButtons::A)) PressJump();

            // B: crouch while held (descend while flying, get off the dirt bike).
            if (m_riding && pressed(GamepadButtons::B)) DismountBike();
            bool crouchHeld = (Has(r.Buttons, GamepadButtons::B) || m_voiceCrouch) && !m_flying && !m_riding;
            if (pressed(GamepadButtons::B)) m_voiceCrouch = false;
            m_crouch = std::clamp(m_crouch + (crouchHeld ? 6.0f : -6.0f) * dt, 0.0f, 1.0f);
            m_flyLift = m_flying ? (Has(r.Buttons, GamepadButtons::A) ? 1.0f : 0.0f) - (Has(r.Buttons, GamepadButtons::B) ? 1.0f : 0.0f) : 0.0f;

            // LB / RB: swing left / right arm. LT / RT: kick left / right leg (on the bike: brake and throttle).
            if (pressed(GamepadButtons::LeftShoulder))  StartAction(ActLeftArm, L"Left arm swing");
            if (pressed(GamepadButtons::RightShoulder)) StartAction(ActRightArm, m_swordEquipped ? L"Sword swing" : L"Right arm swing");
            if (m_riding)
            {
                float stickY = DeadZone(r.LeftThumbstickY);
                m_bikeGas = std::max(static_cast<float>(r.RightTrigger), std::max(0.0f, stickY));
                m_bikeBrake = std::max(static_cast<float>(r.LeftTrigger), std::max(0.0f, -stickY));
            }
            else if (!m_flying)
            {
                if (r.LeftTrigger > 0.5 && m_prevLT <= 0.5)  StartAction(ActLeftKick, L"Left kick");
                if (r.RightTrigger > 0.5 && m_prevRT <= 0.5) StartAction(ActRightKick, L"Right kick");
            }

            // Y: tap to fly (thrusters on / off), hold for the sword.
            if (pressed(GamepadButtons::Y)) { m_yHeldGame = 0.0f; m_yLongGame = false; }
            else if (Has(r.Buttons, GamepadButtons::Y))
            {
                m_yHeldGame += dt;
                if (!m_yLongGame && m_yHeldGame >= 0.5f) { m_yLongGame = true; SetSword(!m_swordEquipped); }
            }
            if (released(GamepadButtons::Y) && !m_yLongGame) SetFlying(!m_flying);

            // X: tap for the next 3D mode; hold X with the D-pad to tune depth and focus.
            if (pressed(GamepadButtons::X)) m_xUsedForAdjust = false;
            if (xHeld)
            {
                if (Has(r.Buttons, GamepadButtons::DPadLeft))  { m_eyeSeparation -= 0.05f * dt; m_xUsedForAdjust = true; }
                if (Has(r.Buttons, GamepadButtons::DPadRight)) { m_eyeSeparation += 0.05f * dt; m_xUsedForAdjust = true; }
                if (Has(r.Buttons, GamepadButtons::DPadUp))    { m_convergence += 3.0f * dt; m_xUsedForAdjust = true; }
                if (Has(r.Buttons, GamepadButtons::DPadDown))  { m_convergence -= 3.0f * dt; m_xUsedForAdjust = true; }
                m_eyeSeparation = std::clamp(m_eyeSeparation, 0.0f, 0.25f);
                m_convergence = std::clamp(m_convergence, 1.0f, 30.0f);
            }
            if (released(GamepadButtons::X) && !m_xUsedForAdjust) OpenSettings();   // full screen or 3D setup

            // D-pad (without X): pick up / drop, throw, turn what you hold.
            if (!xHeld)
            {
                if (pressed(GamepadButtons::DPadUp))
                {
                    if (!m_riding && m_held < 0 && QuestInteract()) {}           // 1.41: a quest spot (riddle post, package, clue...)
                    else if (m_riding) DismountBike();                           // get off the dirt bike
                    else if (m_held < 0 && !m_flying && NearBike()) MountBike(); // or on, when standing by it
                    else DoPickUpOrDrop();
                }
                if (pressed(GamepadButtons::DPadDown)) DoThrow();
                if (m_held >= 0)
                {
                    if (Has(r.Buttons, GamepadButtons::DPadLeft))  m_objects[m_held].extraYaw += 2.0f * dt;
                    if (Has(r.Buttons, GamepadButtons::DPadRight)) m_objects[m_held].extraYaw -= 2.0f * dt;
                }
                else if (Has(r.Buttons, GamepadButtons::DPadRight))
                {
                    ThrowStar();   // hold for a stream of stars
                }
                if (m_held < 0 && pressed(GamepadButtons::DPadLeft))
                {
                    if (m_undoHintTime > 0.0f) { UndoCity(); m_undoHintTime = 0.0f; }   // just deleted something: bring it back
                    else OpenCityMenu();                                                   // Xi World: build the city
                }
            }

            // Right stick click: delete what XiRo holds or has selected; otherwise hide or show the readout.
            if (pressed(GamepadButtons::RightThumbstick))
            {
                if (DeleteTarget() >= 0 && !m_keysOnly) DeleteItem();   // on a keyboard, T only hides it (Del deletes)
#ifdef XI_DESKTOP
                else OpenControlsCard();   // 1.41.3: H / T / right stick click opens the controls card (the readout is gone)
#else
                else m_showHud = !m_showHud;
#endif
            }
            // View: tap switches first / third person, hold opens the Gamebar.
            if (m_viewBlock)
            {
                if (!Has(r.Buttons, GamepadButtons::View)) m_viewBlock = false;
                m_viewHeld = 0.0f;
            }
            else if (Has(r.Buttons, GamepadButtons::View))
            {
                m_viewHeld += dt;
                if (m_viewHeld >= 0.6f) { m_viewHeld = 0.0f; m_viewBlock = true; OpenGamebar(); }
            }
            else if (released(GamepadButtons::View))
            {
                if (m_viewHeld > 0.0f)
                {
                    m_thirdPerson = !m_thirdPerson;
                    Say(m_thirdPerson ? L"Camera behind me." : L"Seeing through my eyes.");
                }
                m_viewHeld = 0.0f;
            }

            // Menu: tap to reset Xi World (asks first).
            bool menuTap = false;
            if (m_menuBlock)
            {
                if (!Has(r.Buttons, GamepadButtons::Menu)) m_menuBlock = false;
                m_menuHeld = 0.0f;
            }
            else if (Has(r.Buttons, GamepadButtons::Menu))
            {
                m_menuHeld += dt;
            }
            else if (released(GamepadButtons::Menu))
            {
                menuTap = m_menuHeld > 0.0f;
                m_menuHeld = 0.0f;
            }
            if (menuTap) AskResetWorld();   // Menu tap: reset Xi World, after a yes (1.34)
            }   // end of the buttons that the city menu takes over

            // Right stick: look / orbit the camera.
            m_yaw   += DeadZone(r.RightThumbstickX) * 2.4f * dt;
            m_pitch += DeadZone(r.RightThumbstickY) * 1.6f * dt;

            // Left stick: walk. Click it to sprint.
            moveFwd = DeadZone(r.LeftThumbstickY);
            moveStrafe = DeadZone(r.LeftThumbstickX);
            sprint = Has(r.Buttons, GamepadButtons::LeftThumbstick);
            if (std::fabs(moveFwd) > 0.0f || std::fabs(moveStrafe) > 0.0f)
            {
                m_autoWalk = false;
                m_fetchTarget = -1;
                if (TaskActive()) { CancelTask(); Say(L"Okay, you drive."); }   // the stick takes over from a voice task
            }

            m_prevButtons = r.Buttons;
            m_prevLT = r.LeftTrigger;
            m_prevRT = r.RightTrigger;
        }
        else
        {
            m_crouch = std::clamp(m_crouch + (m_voiceCrouch ? 6.0f : -6.0f) * dt, 0.0f, 1.0f);
        }

        // Voice-driven turning and walking.
        if (m_turnRequest != 0.0f)
        {
            float step = std::copysign(std::min(std::fabs(m_turnRequest), 3.0f * dt), m_turnRequest);
            m_yaw += step;
            m_turnRequest -= step;
        }
        if (m_fetchTarget >= 0)
        {
            XMVECTOR c = ObjectCenter(m_objects[m_fetchTarget]);
            float dx = XMVectorGetX(c) - m_playerPos.x;
            float dz = XMVectorGetZ(c) - m_playerPos.z;
            float dist = std::sqrt(dx * dx + dz * dz);
            float radius = std::min(m_objects[m_fetchTarget].radius, 3.0f);
            if (dist < 1.0f + radius)
            {
                m_bodyYaw = std::atan2(dx, -dz);
                if (m_held < 0 && Carryable(m_objects[m_fetchTarget]))
                {
                    m_held = m_fetchTarget;
                    m_objects[m_held].held = true;
                    m_objects[m_held].velocity = XMFLOAT3(0, 0, 0);
                    m_grabAnim = 0.0f;
                    m_audio.Play(Sound::Pickup);
                    m_actionLabel = L"Fetched";
                    m_actionLabelTime = 1.0f;
                }
                m_fetchTarget = -1;
            }
            else
            {
                // Walk straight toward it, in camera-relative terms.
                float wantYaw = std::atan2(dx, -dz);
                float rel = WrapAngle(wantYaw - m_yaw);
                moveFwd = std::cos(rel);
                moveStrafe = std::sin(rel);
            }
        }
        else if (TaskActive())
        {
            UpdateTask(dt, moveFwd, moveStrafe);
        }
        else if (m_autoWalk)
        {
            float rel = WrapAngle(m_bodyYaw - m_yaw);
            moveFwd = std::cos(rel);
            moveStrafe = std::sin(rel);
        }

        m_pitch = m_thirdPerson ? std::clamp(m_pitch, -1.1f, 0.5f) : std::clamp(m_pitch, -1.4f, 1.4f);
        UpdatePlayer(dt, moveFwd, moveStrafe, sprint);
    }

    void Renderer::UpdatePlayer(float dt, float moveFwd, float moveStrafe, bool sprint)
    {
        if (m_riding)
        {
            UpdateBike(dt, moveStrafe, m_bikeGas, m_bikeBrake);
            moveFwd = moveStrafe = 0.0f;
        }
        // Camera-relative movement.
        float sinY = std::sin(m_yaw), cosY = std::cos(m_yaw);
        float mx = sinY * moveFwd + cosY * moveStrafe;
        float mz = -cosY * moveFwd + sinY * moveStrafe;
        float amount = std::min(1.0f, std::sqrt(mx * mx + mz * mz));
        float speed = (sprint ? SprintSpeed : WalkSpeed) * (1.0f - 0.5f * m_crouch);
        if (m_flying) speed = sprint ? 20.0f : 10.0f;   // thrusters
        m_flyTilt += ((m_flying && !m_grounded ? 0.55f * amount : 0.0f) - m_flyTilt) * std::min(1.0f, 4.0f * dt);
        {
            float nx = std::clamp(m_playerPos.x + mx * speed * dt, -WorldLimit, WorldLimit);
            float nz = std::clamp(m_playerPos.z + mz * speed * dt, -WorldLimit, WorldLimit);
            if (m_riding) { m_playerPos.x = nx; m_playerPos.z = nz; }
            else MovePlayerXZ(nx, nz);   // 1.43.3: solid things stop him (Collision.cpp)
        }

        // XiRo turns to face where it walks (third person) or where you look (first person).
        if (m_thirdPerson)
        {
            if (amount > 0.05f)
            {
                float target = std::atan2(mx, -mz);
                float diff = WrapAngle(target - m_bodyYaw);
                m_bodyYaw = WrapAngle(m_bodyYaw + diff * std::min(1.0f, 10.0f * dt));
            }
        }
        else
        {
            m_bodyYaw = m_yaw;
        }

        // Walk cycle.
        m_moveAmount += (amount * (sprint ? 1.3f : 1.0f) - m_moveAmount) * std::min(1.0f, 8.0f * dt);
        m_walkPhase += dt * (6.0f + 4.0f * (sprint ? 1.0f : 0.0f)) * m_moveAmount;

        // Flying: no gravity; A climbs, B descends, touching down just hovers on the ground.
        if (m_flying)
        {
            m_playerPos.y = std::clamp(m_playerPos.y + m_flyLift * 7.0f * dt, 0.0f, 60.0f);
            m_velY = 0.0f;
        }
        // 1.43.3: standing on hills, steps and whatever he walks onto; jumping, falling and landing (Collision.cpp).
        SettlePlayer(dt);

        // Ninja star throw.
        m_starCooldown = std::max(0.0f, m_starCooldown - dt);
        if (m_throwAnim >= 0.0f)
        {
            m_throwAnim += dt / 0.3f;
            if (m_throwAnim >= 1.0f) m_throwAnim = -1.0f;
        }

        // Timed moves.
        for (int a = 0; a < ActCount; ++a)
        {
            if (m_action[a] < 0.0f) continue;
            float duration = (a == ActLeftKick || a == ActRightKick) ? KickTime : ArmSwingTime;
            float before = m_action[a];
            m_action[a] += dt / duration;
            if (before < 0.5f && m_action[a] >= 0.5f) ApplyHit(a);
            if (m_action[a] >= 1.0f) m_action[a] = -1.0f;
        }

        // First person: XiRo's arms and legs show while it swings, kicks or throws, and a moment after.
        {
            bool moving = m_throwAnim >= 0.0f;
            for (int a = 0; a < ActCount; ++a) if (m_action[a] >= 0.0f) moving = true;
            m_fpLimbTime = moving ? 0.15f : std::max(0.0f, m_fpLimbTime - dt);
        }

        // "Dance": a little routine of moves.
        if (m_danceTime >= 0.0f)
        {
            float before = m_danceTime;
            m_danceTime += dt;
            auto at = [&](float t) { return before < t && m_danceTime >= t; };
            if (at(0.05f)) StartAction(ActLeftArm, L"Dance");
            if (at(0.45f)) StartAction(ActRightArm, L"Dance");
            if (at(0.85f)) StartAction(ActLeftKick, L"Dance");
            if (at(1.35f)) StartAction(ActRightKick, L"Dance");
            if (at(1.85f) && m_grounded) { m_velY = JumpSpeed; m_grounded = false; m_audio.Play(Sound::Jump); }
            if (at(2.0f)) m_turnRequest += XM_2PI;
            if (m_danceTime > 3.2f) m_danceTime = -1.0f;
        }
    }

    void Renderer::UpdateObjects(float dt)
    {
        float damping = std::exp(-1.2f * dt);
        for (int i = 0; i < static_cast<int>(m_objects.size()); ++i)
        {
            auto& o = m_objects[i];
            if (o.id == 0) o.id = m_nextId++;
            o.flash = std::max(0.0f, o.flash - 1.5f * dt);
            if (o.respawn > 0.0f)
            {
                o.respawn -= dt;
                if (o.respawn <= 0.0f)
                {
                    // Back on the range somewhere else, glowing as it appears.
                    o.respawn = 0.0f;
                    float a = Random01() * XM_2PI, r = std::sqrt(Random01()) * o.wanderRadius;
                    o.position = XMFLOAT3(o.home.x + std::sin(a) * r, 0.0f, o.home.z + std::cos(a) * r);
                    o.wanderTarget = o.position;
                    o.wanderTimer = 0.5f;
                    o.flash = 1.2f;
                }
            }
            if (o.kind == ObjectKind::Animal) { UpdateAnimal(o, dt); UpdateAnimalRig(o, dt); continue; }
            if (o.isStatic) continue;
            if (o.held)
            {
                // Glide toward the hold point (in a VR hand: stay in the hand).
                XMVECTOR want = HoldPoint(o);
                bool inHand = VrHoldPoint(o, want);
                XMVECTOR rest = XMVectorAdd(XMLoadFloat3(&o.position), XMLoadFloat3(&o.boundsCenter));
                XMVECTOR cur = XMLoadFloat3(&o.offset);
                XMStoreFloat3(&o.offset, XMVectorLerp(cur, XMVectorSubtract(want, rest), inHand ? 1.0f : std::min(1.0f, 12.0f * dt)));
                continue;
            }

            // Chopped trees fall over and settle.
            if (o.tipVel != 0.0f)
            {
                o.tipVel += 3.5f * std::max(0.2f, std::sin(o.tipAngle + 0.15f)) * dt;
                o.tipAngle += o.tipVel * dt;
                if (o.tipAngle >= XM_PIDIV2 - 0.05f)
                {
                    o.tipAngle = XM_PIDIV2 - 0.05f;
                    o.tipVel = 0.0f;
                    o.kind = ObjectKind::Plain;      // now a log that can be carried or kicked
                    m_audio.Play(Sound::Crash, 0.8f);
                }
            }

            if (o.gravity && o.tipAngle == 0.0f) o.velocity.y -= Gravity * dt;

            o.offset.x += o.velocity.x * dt;
            o.offset.y += o.velocity.y * dt;
            o.offset.z += o.velocity.z * dt;
            o.velocity.x *= damping; o.velocity.z *= damping;
            if (!o.gravity) o.velocity.y *= damping;
            o.extraYaw += o.extraSpin * dt;
            o.extraSpin *= damping;

            if (o.tipAngle > 0.0f) o.velocity.y = 0.0f;

            // Keep everything above the floor (or the counter, shelf or crate it sits on) and inside the world.
            if (o.tipAngle == 0.0f)
            {
                float bottom = o.position.y + o.offset.y + o.minY;
                XMFLOAT3 c;
                XMStoreFloat3(&c, ObjectCenter(o));
                float ground = o.gravity ? SupportHeight(c, bottom, i) : 0.0f;
                if (bottom < ground)
                {
                    o.offset.y += ground - bottom;
                    if (o.velocity.y < 0.0f) o.velocity.y = -o.velocity.y * 0.3f;
                    if (std::fabs(o.velocity.y) < 0.4f) o.velocity.y = 0.0f;
                    // Ground friction.
                    float friction = std::exp(-4.0f * dt);
                    o.velocity.x *= friction; o.velocity.z *= friction;
                    o.extraSpin *= friction;
                }
            }
            o.offset.x = std::clamp(o.position.x + o.offset.x, -WorldLimit, WorldLimit) - o.position.x;
            o.offset.z = std::clamp(o.position.z + o.offset.z, -WorldLimit, WorldLimit) - o.position.z;
        }
    }

    // Highest surface under a point that an object can rest on: the floor, the store's
    // counter and shelves, or the top of a crate.
    float Renderer::SupportHeight(XMFLOAT3 point, float bottom, int self) const
    {
        float best = 0.0f;
        for (int i = 0; i < static_cast<int>(m_objects.size()); ++i)
        {
            if (i == self) continue;
            auto const& s = m_objects[i];
            if (s.held || s.tipAngle != 0.0f) continue;
            if (s.kind != ObjectKind::Store && s.kind != ObjectKind::Crate) continue;
            // Into the supporting object's own space (yaw and position only).
            float yaw = s.yaw + s.extraYaw;
            float dx = point.x - (s.position.x + s.offset.x);
            float dz = point.z - (s.position.z + s.offset.z);
            float cy = std::cos(yaw), sy = std::sin(yaw);
            float lx = dx * cy - dz * sy;
            float lz = dx * sy + dz * cy;
            float baseY = s.position.y + s.offset.y;
            for (auto const& p : s.pieces)
            {
                if (p.mesh != MeshKind::Cube || p.localRot.x != 0.0f || p.localRot.z != 0.0f) continue;
                if (p.scale.x < 0.3f || p.scale.z < 0.3f) continue;                 // only flat tops
                if (std::fabs(lx - p.localPos.x) > p.scale.x * 0.5f) continue;
                if (std::fabs(lz - p.localPos.z) > p.scale.z * 0.5f) continue;
                float top = baseY + p.localPos.y + p.scale.y * 0.5f;
                if (top <= bottom + 0.3f && top > best) best = top;
            }
        }
        return best;
    }

    void Renderer::UpdateCamera()
    {
        if (m_theater.IsOpen()) { TheaterCamera(); return; }
        if (m_rigShowcase) { RigShowcaseCamera(); return; }   // --rig-selftest
        float sinY = std::sin(m_yaw), cosY = std::cos(m_yaw);
        float viewPitch = m_thirdPerson ? m_pitch : std::max(-1.45f, m_pitch - FirstPersonDip());   // first person: a kick tips the view down
        float cosP = std::cos(viewPitch), sinP = std::sin(viewPitch);
        XMFLOAT3 fwd(sinY * cosP, sinP, -cosY * cosP);
        m_camForward = fwd;
        float crouchScale = 1.0f - 0.3f * m_crouch;

        if (m_thirdPerson)
        {
            XMFLOAT3 target(m_playerPos.x, m_playerPos.y + 1.45f * crouchScale, m_playerPos.z);
            m_camPos = XMFLOAT3(target.x - fwd.x * m_camDistance,
                                std::max(0.25f, target.y - fwd.y * m_camDistance),
                                target.z - fwd.z * m_camDistance);
        }
        else
        {
            float eye = 1.68f - 0.6f * m_crouch;
            m_camPos = XMFLOAT3(m_playerPos.x, m_playerPos.y + eye, m_playerPos.z);
        }
    }

    void Renderer::HandleVoice()
    {
        VoiceCommand cmd;
        std::wstring heard;
        while (m_voice.Poll(cmd, heard))
        {
            // While XiRo talks (and just after), the mic hears XiRo's own voice: only "stop" and
            // "cancel" get through then.
            bool urgent = cmd == VoiceCommand::Stop || cmd == VoiceCommand::CancelTask ||
                          cmd == VoiceCommand::PauseVideo || cmd == VoiceCommand::CloseTheater;
            if (m_xiroVoice.Busy() && !urgent) continue;
            if (cmd == VoiceCommand::Unrecognized)
            {
                bool videoPlaying = m_theater.IsOpen() && m_theater.Playing();
                if (m_unknownCooldown <= 0.0f && !videoPlaying)
                {
                    Say(L"Sorry, I didn't catch that. Ask me what I can do.");
                    m_unknownCooldown = 10.0f;
                }
                continue;
            }
            m_heard = heard;
            m_heardTime = 2.5f;
            XiCrash::EventW(L"Voice: \u201C%s\u201D (command %d).", heard.c_str(), static_cast<int>(cmd));
            m_pendingReply = ReplyFor(cmd);
            if (cmd == VoiceCommand::Stop && TaskActive()) { CancelTask(); m_pendingReply = L"Okay, I stopped."; }

            do
            {
            if (cmd == VoiceCommand::OpenBrowser || cmd == VoiceCommand::OpenYouTube || cmd == VoiceCommand::CloseBrowser)
            {
                if (cmd == VoiceCommand::CloseBrowser) { CloseBrowser(); m_pendingReply = L"Browser closed."; }
                else
                {
                    OpenBrowser(cmd == VoiceCommand::OpenYouTube ? L"https://www.youtube.com/" : L"");
                    m_pendingReply = cmd == VoiceCommand::OpenYouTube ? L"Opening YouTube." : L"Here's the browser.";
                }
                break;
            }
            // Reset Xi World (asks first), and the yes or no to that question.
            if (cmd == VoiceCommand::ResetWorld) { AskResetWorld(); break; }
            if (cmd == VoiceCommand::ConfirmYes || cmd == VoiceCommand::ConfirmNo || (m_resetConfirm && cmd == VoiceCommand::CancelTask))
            {
                if (!m_resetConfirm) { m_pendingReply.clear(); break; }   // nothing was asked
                if (cmd == VoiceCommand::ConfirmYes) ResetWorld(); else CancelResetWorld();
                break;
            }
            if (cmd == VoiceCommand::QuestsOpen || cmd == VoiceCommand::QuestsClose || cmd == VoiceCommand::QuestCheck) { HandleQuestVoice(cmd); break; }   // 1.41
            if (cmd == VoiceCommand::GunStockOn || cmd == VoiceCommand::GunStockOff) { m_pendingReply = SetGunStock(cmd == VoiceCommand::GunStockOn); break; }
            if (cmd == VoiceCommand::CalibrateGun) { m_pendingReply = CalibrateGunStock(); break; }
            if (cmd == VoiceCommand::SwapGunHand) { m_pendingReply = SwapGunHand(); break; }
            if (cmd == VoiceCommand::HeadsetOn || cmd == VoiceCommand::HeadsetOff)
            {
                m_pendingReply = SetHeadset(cmd == VoiceCommand::HeadsetOn);
                break;
            }
            if (cmd == VoiceCommand::Recenter)
            {
                m_pendingReply = m_xr.Active() ? RecenterHeadset() : L"Recenter works in the VR headset. Say headset on first.";
                break;
            }
            if (cmd >= VoiceCommand::OpenTheater && cmd <= VoiceCommand::CloseTheater) { HandleTheaterVoice(cmd); break; }
            if (cmd >= VoiceCommand::OpenGamebar && cmd <= VoiceCommand::CloseControls) { HandleMenuVoice(cmd); break; }
            if (m_theater.IsOpen() && cmd != VoiceCommand::Mono && cmd != VoiceCommand::Stereo && cmd != VoiceCommand::Help &&
                cmd != VoiceCommand::HeadsetOn && cmd != VoiceCommand::HeadsetOff && cmd != VoiceCommand::Recenter)
            {
                m_pendingReply = L"We're in the theatre. Say close theater first.";
                break;
            }
            if (cmd == VoiceCommand::XiWorld)
            {
                if (m_gamebar) CloseGamebar();
                if (!m_cityMenu) OpenCityMenu();
                m_pendingReply = L"Welcome to Xi World, my training ground. Pick something to build and press A.";
                break;
            }
            if (cmd >= VoiceCommand::Fly && cmd <= VoiceCommand::GetOffBike)
            {
                switch (cmd)
                {
                case VoiceCommand::Fly:  SetFlying(true);  m_pendingReply = L"Thrusters on. Hold A to climb, B to come down."; break;
                case VoiceCommand::Land: if (m_flying) { SetFlying(false); m_pendingReply = L"Coming down."; } else m_pendingReply = L"I'm not flying."; break;
                case VoiceCommand::SuperJump:
                    if (m_riding) { m_bike.velY = 14.0f; m_bike.air = true; }
                    else if (!m_flying) { m_velY = 16.0f; m_grounded = false; m_superJumped = true; }
                    m_audio.Play(Sound::Jump);
                    m_pendingReply = L"Super jump!";
                    break;
                case VoiceCommand::RideBike:
                    if (m_riding) { m_pendingReply = L"I'm already on it."; break; }
                    if (!NearBike()) SummonBike();
                    MountBike();
                    m_pendingReply = L"Let's ride. Right trigger to go, left trigger to brake.";
                    break;
                default:
                    if (m_riding) { DismountBike(); m_pendingReply = L"Parked."; } else m_pendingReply = L"I'm not on the bike.";
                    break;
                }
                break;
            }
            if (cmd == VoiceCommand::GoToPlayer) { MpVoiceGoTo(heard); break; }   // 1.42
            if (cmd == VoiceCommand::CityMenu || cmd == VoiceCommand::CloseCityMenu || cmd == VoiceCommand::CityPlace)
            {
                if (MpInRoom()) { m_pendingReply = L"No building in multiplayer."; break; }
                HandleCityVoice(cmd, heard);
                break;
            }
            if (cmd == VoiceCommand::GoPlace) { GoToPlace(heard); break; }
            if (cmd >= VoiceCommand::CancelTask) { HandleTaskVoice(cmd); break; }
            if (cmd == VoiceCommand::SelectThat || cmd == VoiceCommand::SelectNext || cmd == VoiceCommand::SelectPrevious ||
                cmd == VoiceCommand::SelectNone || cmd == VoiceCommand::DeletePart || cmd == VoiceCommand::Undo)
            {
                HandleCityVoice(cmd, heard);   // in Xi World these work on what you placed from the city menu
                break;
            }
            switch (cmd)
            {
            case VoiceCommand::Jump:
                if (m_grounded) { m_velY = JumpSpeed; m_grounded = false; m_audio.Play(Sound::Jump); }
                break;
            case VoiceCommand::Crouch:      m_voiceCrouch = true; break;
            case VoiceCommand::Stand:       m_voiceCrouch = false; break;
            case VoiceCommand::SwingLeft:   StartAction(ActLeftArm, L"Left arm swing"); break;
            case VoiceCommand::SwingRight:  StartAction(ActRightArm, m_swordEquipped ? L"Sword swing" : L"Right arm swing"); break;
            case VoiceCommand::KickLeft:    StartAction(ActLeftKick, L"Left kick"); break;
            case VoiceCommand::KickRight:   StartAction(ActRightKick, L"Right kick"); break;
            case VoiceCommand::SwordOn:     SetSword(true); break;
            case VoiceCommand::SwordOff:    SetSword(false); break;
            case VoiceCommand::PickUp:
                if (m_held >= 0) { m_pendingReply = L"My hands are already full."; break; }
                DoPickUpOrDrop();
                if (m_held < 0) m_pendingReply = L"I don't see anything I can pick up there.";
                break;
            case VoiceCommand::Drop:
                if (m_held >= 0) DoPickUpOrDrop(); else m_pendingReply = L"I'm not holding anything.";
                break;
            case VoiceCommand::Throw:
                if (m_held < 0) m_pendingReply = L"I'm not holding anything to throw.";
                DoThrow();
                break;
            case VoiceCommand::Fetch:
            {
                int t = FindTarget();
                if (t >= 0 && m_held < 0) { m_fetchTarget = t; m_autoWalk = false; }
                else
                {
                    m_actionLabel = m_held >= 0 ? L"Hands are full" : L"Look at something to fetch";
                    m_actionLabelTime = 1.2f;
                    m_pendingReply = m_held >= 0 ? L"My hands are full." : L"Look at what you want, then ask me.";
                }
                break;
            }
            case VoiceCommand::WalkForward: m_autoWalk = true; m_fetchTarget = -1; if (!m_thirdPerson) m_bodyYaw = m_yaw; break;
            case VoiceCommand::Stop:        m_autoWalk = false; m_fetchTarget = -1; m_danceTime = -1.0f; break;
            case VoiceCommand::TurnLeft:    m_turnRequest -= XM_PIDIV2; if (m_autoWalk) m_bodyYaw -= XM_PIDIV2; break;
            case VoiceCommand::TurnRight:   m_turnRequest += XM_PIDIV2; if (m_autoWalk) m_bodyYaw += XM_PIDIV2; break;
            case VoiceCommand::FirstPerson: m_thirdPerson = false; break;
            case VoiceCommand::ThirdPerson: m_thirdPerson = true; break;
            case VoiceCommand::Mono:        m_mode = StereoMode::Mono; if (m_settings) CloseSettings(true); break;
            case VoiceCommand::Stereo:      if (!m_settings) OpenSettings(); m_pendingReply = L"Pick your glasses or your 3D TV."; break;
            case VoiceCommand::HidePanel:   m_showHud = false; break;
            case VoiceCommand::ShowPanel:   m_showHud = true; break;
            case VoiceCommand::Dance:       m_danceTime = 0.0f; break;
            case VoiceCommand::ThrowStar:
                if (m_held >= 0) m_pendingReply = L"My hands are full. Tell me to drop it first.";
                m_starCooldown = 0.0f;
                ThrowStar();
                break;
            case VoiceCommand::Reset:       m_playerPos = XMFLOAT3(0.0f, 0.0f, 8.0f); m_yaw = 0.0f; m_bodyYaw = 0.0f; break;
            default: break;
            }
            } while (false);

            if (!m_pendingReply.empty()) Say(m_pendingReply);
            m_pendingReply.clear();
        }
    }

    void Renderer::Update()
    {
        LARGE_INTEGER now;
        QueryPerformanceCounter(&now);
        float dt = static_cast<float>(now.QuadPart - m_lastTick.QuadPart) / static_cast<float>(m_frequency.QuadPart);
        m_lastTick = now;
        if (dt > 0.0f) m_fps = m_fps * 0.95f + (1.0f / dt) * 0.05f;
        dt = std::min(dt, 0.1f);

        m_time += dt;
        m_actionLabelTime = std::max(0.0f, m_actionLabelTime - dt);
        m_undoHintTime = std::max(0.0f, m_undoHintTime - dt);
        if (m_resetConfirm && (m_resetConfirmTime -= dt) <= 0.0f) CancelResetWorld();
        m_heardTime = std::max(0.0f, m_heardTime - dt);
        m_unknownCooldown = std::max(0.0f, m_unknownCooldown - dt);
        m_xiroVoice.Tick(dt);

        HandleVoice();
        UpdateVrHands(dt);   // 1.37: VR hand controllers (PC headset), before the buttons they add
        HandleInput(dt);
        UpdateKeyboard();
        UpdateTheater(dt);
        UpdatePose(dt);
        if (JaguarBody()) UpdateJaguarPose(dt);
        UpdateObjects(dt);
        UpdateStars(dt);
        UpdateQuests(dt);   // 1.41
        UpdatePlaces(dt);   // 1.43: into and out of the quests' places
        UpdateQuestSparks(dt);
        MpUpdate(dt);       // 1.42 multiplayer and the plaza theatre
        UpdateCamera();
        m_target = (m_held < 0) ? FindTarget() : -1;
        UpdateAim();
    }

    // ------------------------------------------------------------------ robot pose

    // Angle of a limb around its shoulder or hip. Negative swings it forward.
    float Renderer::LimbAngle(int part) const
    {
        float walk = std::sin(m_walkPhase) * 0.5f * std::min(1.0f, m_moveAmount);
        auto actionAngle = [&](int action, float peak) -> float
        {
            if (m_action[action] < 0.0f) return 0.0f;
            return -peak * std::sin(XM_PI * m_action[action]);
        };

        switch (part)
        {
        case PartLeftArm:
            if (m_throwAnim >= 0.0f && m_throwLeft) return -ArmSwingPeak * std::sin(XM_PI * m_throwAnim);
            if (m_action[ActLeftArm] >= 0.0f) return actionAngle(ActLeftArm, ArmSwingPeak);
            if (m_held >= 0) return -HeldArmAngle;
            return walk * 0.8f;
        case PartRightArm:
            if (m_throwAnim >= 0.0f && !m_throwLeft) return -ArmSwingPeak * std::sin(XM_PI * m_throwAnim);
            if (m_action[ActRightArm] >= 0.0f) return actionAngle(ActRightArm, ArmSwingPeak);
            if (m_held >= 0) return -HeldArmAngle;
            return -walk * 0.8f + (m_swordEquipped ? -0.15f : 0.0f);
        case PartLeftLeg:
            if (m_action[ActLeftKick] >= 0.0f) return actionAngle(ActLeftKick, KickPeak);
            return -walk;
        case PartRightLeg:
            if (m_action[ActRightKick] >= 0.0f) return actionAngle(ActRightKick, KickPeak);
            return walk;
        default:
            return 0.0f;
        }
    }

    DirectX::XMMATRIX Renderer::RobotBase() const
    {
        float crouchScale = 1.0f - 0.3f * m_crouch;
        // The model faces +Z; turn it to face along the body yaw.
        return XMMatrixScaling(1.0f, crouchScale, 1.0f) *
               XMMatrixRotationY(XM_PI - m_bodyYaw) *
               XMMatrixTranslation(m_playerPos.x, m_playerPos.y, m_playerPos.z);
    }

    DirectX::XMMATRIX Renderer::PartMatrix(int part) const
    {
        if (part == PartBody) return RobotBase();
        XMFLOAT3 const& p = m_pivots[part];
        return XMMatrixTranslation(-p.x, -p.y, -p.z) *
               XMMatrixRotationX(LimbAngle(part)) *
               XMMatrixTranslation(p.x, p.y, p.z) *
               RobotBase();
    }

    // ------------------------------------------------------------------ drawing

    void Renderer::Render()
    {
        if (!m_rtv) return;

        ID3D11Buffer* cb = m_constantBuffer.get();
        ID3D11SamplerState* sampler = m_sampler.get();
        m_context->IASetInputLayout(m_inputLayout.get());
        m_context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        m_context->VSSetShader(m_vertexShader.get(), nullptr, 0);
        m_context->VSSetConstantBuffers(0, 1, &cb);
        m_context->PSSetShader(m_pixelShader.get(), nullptr, 0);
        m_context->PSSetConstantBuffers(0, 1, &cb);
        m_context->PSSetSamplers(0, 1, &sampler);
        m_context->RSSetState(m_rasterizer.get());

        // Sun shadows first, then the scene into the HDR target (or straight to the screen if
        // the console couldn't make one).
        RenderShadows();
        m_colArmed = true;   // 1.43.3: the screen's first eye collects the solid shapes (Collision.cpp)
        if (m_xr.Active()) RenderHeadset();   // the headset's eyes first (PC), then the screen
        float clear[4];
        ClearColor(clear);
        ID3D11RenderTargetView* rtv = m_hdrRtv ? m_hdrRtv.get() : m_rtv.get();
        m_context->OMSetRenderTargets(1, &rtv, m_dsv.get());
        m_context->ClearRenderTargetView(rtv, clear);
        m_context->ClearDepthStencilView(m_dsv.get(), D3D11_CLEAR_DEPTH | D3D11_CLEAR_STENCIL, 1.0f, 0);

        float w = static_cast<float>(m_width);
        float h = static_cast<float>(m_height);
        float aspect = w / h;   // half-SBS / half-TB: each eye is squeezed, the display stretches it back

        switch (m_mode)
        {
        case StereoMode::Mono:
            DrawEye({ 0, 0, w, h, 0, 1 }, 0.0f, aspect);
            break;
        case StereoMode::SideBySide:
            DrawEye({ 0,        0, w * 0.5f, h, 0, 1 }, -1.0f, aspect);
            DrawEye({ w * 0.5f, 0, w * 0.5f, h, 0, 1 }, +1.0f, aspect);
            break;
        case StereoMode::TopBottom:
            DrawEye({ 0, 0,        w, h * 0.5f, 0, 1 }, -1.0f, aspect);
            DrawEye({ 0, h * 0.5f, w, h * 0.5f, 0, 1 }, +1.0f, aspect);
            break;
        }

        PostProcess();   // bloom, tone mapping and grading onto the screen
        DrawHud();
    }

    void Renderer::ClearColor(float clear[4]) const
    {
        clear[0] = 0.07f; clear[1] = 0.08f; clear[2] = 0.15f; clear[3] = 1.0f;   // horizon colour; the sky covers it
    }

    // ------------------------------------------------------------------ VR headset (OpenXR, PC)
    // ------------------------------------------------------------------ web browser (1.32)
    void Renderer::OpenBrowser(std::wstring const& address)
    {
        XiCrash::Event("Web browser opened.");
        if (m_keys.Captured()) m_keys.Release();   // the mouse is a pointer again, for the page
        m_web.Open(address);
        m_audio.Play(Sound::Pickup, 0.5f);
    }

    void Renderer::CloseBrowser()
    {
        m_web.Close();
        m_keys.SetTyping(false);
    }

    bool Renderer::BrowserBack()
    {
        if (!m_web.IsOpen()) return false;
        if (!m_web.Back()) CloseBrowser();
        return true;
    }

    std::wstring Renderer::SetHeadset(bool on)
    {
        if (!on)
        {
            if (m_vrHoldHand >= 0) ReleaseVrHold(false);
            m_xr.Stop();
            ReleaseHeadsetHud();
            m_xrBaseOk = false;
            m_vrAim = false;
            return L"Headset off.";
        }
        if (IsXboxConsole()) return L"The Xbox has no headset support in Developer Mode. Use 3D glasses or a 3D TV in Display settings.";
        if (m_xr.Active()) return L"The headset is already on. Say recenter to face forward.";
        if (!m_xr.Start(m_device.get(), XrHudW, XrHudH)) return L"I couldn't start the headset: " + m_xr.Status() + L".";
        try { CreateHeadsetHud(); }
        catch (winrt::hresult_error const& e)
        {
            // Menus then stay on the monitor; the headset still works.
            XiCrash::ReportError("headset menu panel", e.code().value, e.message().c_str());
            ReleaseHeadsetHud();
        }
        LoadGunStock();
        m_thirdPerson = false;   // through XiRo's eyes in the headset (View still switches)
        return L"Put on your headset. Say recenter to face forward. Your hands are XiRo's hands: grip to grab, trigger to throw a star or press.";
    }

    void Renderer::RenderHeadset()
    {
        if (!m_xr.BeginFrame()) return;
        // The headset looks from the game's camera, turned by where the game faces (sticks still
        // turn you); your head adds its own real position and turn on top.
        float yaw = std::atan2(m_camForward.x, -m_camForward.z);
        XMMATRIX base = XMMatrixRotationY(-yaw) * XMMatrixTranslation(m_camPos.x, m_camPos.y, m_camPos.z);
        XMStoreFloat4x4(&m_xrBase, base);   // for the hand controllers (next frame's input)
        m_xrBaseOk = true;
        XMFLOAT4X4 savedViewProj = m_viewProj;
        XMFLOAT3 savedEye = m_eyePos;
        m_xrPass = true;
        for (int i = 0; i < m_xr.EyeCount(); ++i)
        {
            XrHeadset::Eye e;
            if (!m_xr.AcquireEye(i, e)) continue;
            float clear[4];
            ClearColor(clear);
            m_context->OMSetRenderTargets(1, &e.rtv, e.dsv);
            m_context->ClearRenderTargetView(e.rtv, clear);
            m_context->ClearDepthStencilView(e.dsv, D3D11_CLEAR_DEPTH | D3D11_CLEAR_STENCIL, 1.0f, 0);
            m_context->RSSetViewports(1, &e.viewport);

            XMVECTOR q = XMVectorSet(e.pose.orientation.x, e.pose.orientation.y, e.pose.orientation.z, e.pose.orientation.w);
            XMMATRIX eyeWorld = XMMatrixRotationQuaternion(q) *
                                XMMatrixTranslation(e.pose.position.x, e.pose.position.y, e.pose.position.z) * base;
            XMMATRIX view = XMMatrixInverse(nullptr, eyeWorld);
            const float nearZ = 0.05f, farZ = 200.0f;
            XMMATRIX proj = XMMatrixPerspectiveOffCenterRH(nearZ * std::tan(e.fov.angleLeft), nearZ * std::tan(e.fov.angleRight),
                                                           nearZ * std::tan(e.fov.angleDown), nearZ * std::tan(e.fov.angleUp), nearZ, farZ);
            XMStoreFloat4x4(&m_viewProj, view * proj);
            XMFLOAT3 p;
            XMStoreFloat3(&p, XMVector3TransformCoord(XMVectorZero(), eyeWorld));
            m_eyePos = p;
            m_currentEye = i == 0 ? -1.0f : 1.0f;
            DrawWorld(m_currentEye);
            DrawVrHands();
            m_xr.ReleaseEye(i);
        }
        m_xrPass = false;
        m_viewProj = savedViewProj;
        m_eyePos = savedEye;
        DrawHeadsetHud();   // menus and the readout on a panel in front of you
        m_xr.EndFrame();
    }

    // eye: -1 = left, +1 = right, 0 = mono.
    void Renderer::DrawEye(D3D11_VIEWPORT const& viewport, float eye, float aspect)
    {
        m_context->RSSetViewports(1, &viewport);

        XMVECTOR forward = XMLoadFloat3(&m_camForward);
        XMVECTOR right = XMVector3Normalize(XMVector3Cross(forward, XMVectorSet(0, 1, 0, 0)));
        XMVECTOR up = XMVectorSet(0, 1, 0, 0);

        // Parallel-axis stereo with an off-axis frustum (no vertical parallax).
        float halfOffset = 0.5f * m_eyeSeparation * eye;
        XMVECTOR eyePos = XMVectorAdd(XMLoadFloat3(&m_camPos), XMVectorScale(right, halfOffset));
        XMMATRIX view = XMMatrixLookToRH(eyePos, forward, up);

        const float nearZ = 0.05f, farZ = 200.0f;
        const float fovY = XMConvertToRadians(65.0f);
        float top = nearZ * std::tan(fovY * 0.5f);
        float halfWidth = top * aspect;
        // The screen stays put at the focus distance: an off-axis frustum for each stereo eye.
        float frustumShift = halfOffset * nearZ / m_convergence;
        float frustumShiftY = 0.0f;
        XMMATRIX proj = XMMatrixPerspectiveOffCenterRH(
            -halfWidth - frustumShift, halfWidth - frustumShift, -top - frustumShiftY, top - frustumShiftY, nearZ, farZ);

        XMStoreFloat4x4(&m_viewProj, view * proj);
        if (eye <= 0.0f) m_promptViewProj = m_viewProj;   // mono, or the left eye
        XMStoreFloat3(&m_eyePos, eyePos);
        m_currentEye = eye;
        DrawWorld(eye);
    }

    void Renderer::DrawWorld(float eye)
    {
        // 1.43.3: once a frame, on the screen (not the headset eyes), whatever is drawn solid becomes
        // the colliders XiRo walks on and into next frame (Collision.cpp).
        bool collect = m_colArmed && !m_xrPass;
        if (collect) { m_colArmed = false; m_colliderBuild.clear(); m_colCapture = true; }
        DrawWorldScene(eye);
        if (collect) { m_colCapture = false; m_colliders.swap(m_colliderBuild); }
    }

    void Renderer::DrawWorldScene(float eye)
    {
        auto noCollide = [&](auto&& draw) { bool c = m_colCapture; m_colCapture = false; draw(); m_colCapture = c; };
        auto drawObject = [&](int i) { if (m_objects[i].held || m_objects[i].kind == ObjectKind::Fruit) noCollide([&] { DrawObject(i); }); else DrawObject(i); };
        if (m_theater.IsOpen()) { DrawTheatre(eye); return; }   // the theatre hall replaces Xi World

        // 1.43: a quest's own place replaces the landing world while the quest is played.
        if (m_place != 0) { DrawPlace(eye); return; }

        ID3D11ShaderResourceView* white = m_whiteTexture.get();

        noCollide([&] { DrawSky(); });
        DrawMesh(m_floorVB.get(), m_floorIB.get(), DXGI_FORMAT_R16_UINT, 0, 6,
                 XMMatrixIdentity(), XMFLOAT3(1, 1, 1), 0.0f, ModeFloor, white);

        // Solid objects first, then XiRo, then see-through holograms from far to near.
        for (int i = 0; i < static_cast<int>(m_objects.size()); ++i)
            if (!m_objects[i].hologram) drawObject(i);

        DrawQuestWorld(false);   // 1.41: emblems, riddle post, package, guardian, clues, kiosk, fishing line
        MpDrawWorld(false);      // 1.42: the XiWorld Theatre and the other players in the room
        noCollide([&] {
            DrawRamps();         // ramps are ground (GroundAt), not walls
            DrawBike();
            if (m_thirdPerson) { DrawRobot(); DrawThrusters(); }
            else if (!AnimalBody() && !PictureBody()) DrawFirstPersonLimbs();                          // first person: your own arms and legs when you swing or kick
            DrawStars();
        });

        std::vector<std::pair<float, int>> holograms;
        XMVECTOR eyeV = XMLoadFloat3(&m_eyePos);
        for (int i = 0; i < static_cast<int>(m_objects.size()); ++i)
        {
            if (!m_objects[i].hologram) continue;
            float d = XMVectorGetX(XMVector3LengthSq(XMVectorSubtract(ObjectCenter(m_objects[i]), eyeV)));
            holograms.emplace_back(d, i);
        }
        std::sort(holograms.begin(), holograms.end(), [](auto const& a, auto const& b) { return a.first > b.first; });

        float blendFactor[4] = { 0, 0, 0, 0 };
        m_context->OMSetBlendState(m_alphaBlend.get(), blendFactor, 0xFFFFFFFF);
        m_context->OMSetDepthStencilState(m_depthReadOnly.get(), 0);
        for (auto const& h : holograms) drawObject(h.second);
        DrawQuestWorld(true);    // 1.41: harbour and Star Ferry, pylon, Peak, wreck, lake, bay, drop pad
        MpDrawWorld(true);       // 1.42: the theatre's marquee
        m_context->OMSetBlendState(nullptr, blendFactor, 0xFFFFFFFF);
        m_context->OMSetDepthStencilState(nullptr, 0);
    }

    void Renderer::DrawObject(int index)
    {
        auto const& o = m_objects[index];
        if (o.respawn > 0.0f && o.respawn <= RespawnTime) return;   // tagged animal: gone for now
        XMMATRIX objWorld = ObjectMatrix(o);
        // What you are looking at, or carrying, glows.
        float glowBoost = 0.0f;
        if (index == m_target) glowBoost += 0.45f + 0.25f * std::sin(m_time * 8.0f);
        if (index == m_aimLock) glowBoost += 0.5f + 0.3f * std::sin(m_time * 12.0f);
        if (o.held) glowBoost += 0.6f;
        if (m_citySelected && o.id == m_citySelected) glowBoost += 0.7f + 0.4f * std::sin(m_time * 6.0f);   // selected in the city menu
        glowBoost += 1.5f * o.flash;
        if (o.respawn > 0.0f) glowBoost += 2.5f * (0.5f + 0.5f * std::sin(m_time * 60.0f));   // fading out
        float mode = o.hologram ? ModeHologram : ModeSolid;
        ID3D11ShaderResourceView* white = m_whiteTexture.get();
        if (o.kind == ObjectKind::Animal && DrawAnimalRig(o, mode, glowBoost)) return;   // 1.43: real legs

        for (auto const& p : o.pieces)
        {
            XMMATRIX world = PieceMatrix(p) * objWorld;
            ID3D11Buffer* vb = m_cubeVB.get();
            ID3D11Buffer* ib = m_cubeIB.get();
            UINT count = m_cubeIndexCount;
            if (p.mesh == MeshKind::Sphere)   { vb = m_sphereVB.get(); ib = m_sphereIB.get(); count = m_sphereIndexCount; }
            if (p.mesh == MeshKind::Cylinder) { vb = m_cylVB.get();    ib = m_cylIB.get();    count = m_cylIndexCount; }
            DrawMesh(vb, ib, DXGI_FORMAT_R16_UINT, 0, count, world, p.color, p.emissive + glowBoost, mode, white);
        }
    }

    void Renderer::DrawRobot()
    {
        // 1.42: --rig-selftest shows XiRo's hands and feet in four poses beside the walking jaguar.
        if (m_rigShowcase) { DrawRigShowcase(); return; }
        // 1.43: the jaguar and XiRo Perro walk on four real bending legs.
        if (AnimalBody()) { DrawAnimalAvatar(); return; }
        // 1.39: a player whose avatar is the jaguar walks Xi World as the jaguar.
        if (JaguarBody())
        {
            DrawJaguarBody(m_playerPos, m_bodyYaw, m_jagPose);
            return;
        }
        // 1.41: a player whose avatar is their own picture walks as themselves, never as XiRo.
        if (PictureBody()) { DrawPictureBody(); return; }
        // XiRo glows cyan while you talk into the mic.
        float voice = m_audio.MicLevel();
        float talk = m_xiroVoice.Pulse(m_time);   // and pulses while XiRo talks back
        XMFLOAT3 tint(1.0f - 0.25f * voice - 0.35f * talk, 1.0f, 1.0f);
        float glow = 0.6f * voice + 0.9f * talk;

        if (m_robotLoaded && DrawRobotSkinned(tint, glow))
        {
        }
        else if (m_robotLoaded)
        {
            for (int p = 0; p < PartCount; ++p)
            {
                if (m_robotParts[p].count == 0) continue;
                DrawMesh(m_robotVB.get(), m_robotIB.get(), DXGI_FORMAT_R32_UINT,
                         m_robotParts[p].start, m_robotParts[p].count,
                         PartMatrix(p), tint, glow, ModeSolid, m_robotTexture.get());
            }
        }
        else
        {
            // Stand-in robot made of boxes if the model file is missing.
            ID3D11ShaderResourceView* white = m_whiteTexture.get();
            XMFLOAT3 shell(0.85f, 0.88f, 0.92f);
            m_pivots[PartLeftArm]  = XMFLOAT3( 0.22f, 1.40f, 0.0f);
            m_pivots[PartRightArm] = XMFLOAT3(-0.22f, 1.40f, 0.0f);
            m_pivots[PartLeftLeg]  = XMFLOAT3( 0.10f, 0.90f, 0.0f);
            m_pivots[PartRightLeg] = XMFLOAT3(-0.10f, 0.90f, 0.0f);
            m_hands[0] = XMFLOAT3( 0.22f, 0.75f, 0.0f);
            m_hands[1] = XMFLOAT3(-0.22f, 0.75f, 0.0f);
            DrawMesh(m_cubeVB.get(), m_cubeIB.get(), DXGI_FORMAT_R16_UINT, 0, m_cubeIndexCount,
                     XMMatrixScaling(0.36f, 0.55f, 0.22f) * XMMatrixTranslation(0, 1.2f, 0) * RobotBase(), shell, glow, ModeSolid, white);
            DrawMesh(m_cubeVB.get(), m_cubeIB.get(), DXGI_FORMAT_R16_UINT, 0, m_cubeIndexCount,
                     XMMatrixScaling(0.22f, 0.24f, 0.24f) * XMMatrixTranslation(0, 1.66f, 0) * RobotBase(), shell, glow + 0.2f, ModeSolid, white);
            for (int p = PartLeftArm; p <= PartRightLeg; ++p)
            {
                bool arm = p <= PartRightArm;
                float len = arm ? 0.65f : 0.9f;
                XMFLOAT3 const& pv = m_pivots[p];
                XMMATRIX limb = XMMatrixScaling(arm ? 0.1f : 0.14f, len, arm ? 0.1f : 0.14f) *
                                XMMatrixTranslation(pv.x, pv.y - len * 0.5f, pv.z);
                DrawMesh(m_cubeVB.get(), m_cubeIB.get(), DXGI_FORMAT_R16_UINT, 0, m_cubeIndexCount,
                         XMMatrixTranslation(0, 0, 0) * limb * XMMatrixTranslation(-pv.x, -pv.y, -pv.z) *
                         XMMatrixRotationX(LimbAngle(p)) * XMMatrixTranslation(pv.x, pv.y, pv.z) * RobotBase(),
                         shell, glow, ModeSolid, white);
            }
        }

        // Sword accessory in XiRo's right hand: grip in the fist, blade pointing forward and a little down.
        if (m_swordEquipped && m_swordLoaded)
        {
            XMFLOAT3 hand = m_hands[1];
            XMMATRIX swordLocal =
                XMMatrixTranslation(0.0f, 0.12f, 0.0f) *                 // grip centre to the origin
                XMMatrixRotationX(XMConvertToRadians(110.0f)) *          // blade forward, tipped down
                XMMatrixTranslation(hand.x, hand.y + 0.07f, hand.z + 0.02f);
            XMMATRIX world = m_robotSkinVB ? SwordWorld() : swordLocal * PartMatrix(PartRightArm);
            ID3D11ShaderResourceView* white = m_whiteTexture.get();
            float swing = m_action[ActRightArm] >= 0.0f ? std::sin(XM_PI * m_action[ActRightArm]) : 0.0f;
            DrawMesh(m_swordVB.get(), m_swordIB.get(), DXGI_FORMAT_R32_UINT,
                     m_swordParts[0].start, m_swordParts[0].count, world,
                     XMFLOAT3(0.78f, 0.86f, 0.95f), 0.25f + 0.8f * swing, ModeSolid, white);   // blade
            DrawMesh(m_swordVB.get(), m_swordIB.get(), DXGI_FORMAT_R32_UINT,
                     m_swordParts[1].start, m_swordParts[1].count, world,
                     XMFLOAT3(0.08f, 0.08f, 0.09f), 0.0f, ModeSolid, white);                   // hilt
        }
    }

    void Renderer::DrawMesh(ID3D11Buffer* vb, ID3D11Buffer* ib, DXGI_FORMAT indexFormat,
                            UINT startIndex, UINT indexCount,
                            FXMMATRIX world, XMFLOAT3 color, float emissive, float mode,
                            ID3D11ShaderResourceView* texture)
    {
        if (!vb || !ib || indexCount == 0) return;
        if (m_colCapture) CaptureCollider(vb, world, emissive, mode);   // 1.43.3 (Collision.cpp)

        SceneConstants c;
        XMStoreFloat4x4(&c.world, XMMatrixTranspose(world));
        XMStoreFloat4x4(&c.viewProj, XMMatrixTranspose(XMLoadFloat4x4(&m_viewProj)));
        c.tint = XMFLOAT4(color.x, color.y, color.z, emissive);
        c.camPosFog = XMFLOAT4(m_eyePos.x, m_eyePos.y, m_eyePos.z, FogDensity);
        XMFLOAT3 sun = SunDirection();
        c.lightDir = XMFLOAT4(sun.x, sun.y, sun.z, mode);
        c.params = XMFLOAT4(m_time, m_drawAlpha, m_drawRim, m_drawHalf);
        XMStoreFloat4x4(&c.lightViewProj, XMMatrixTranspose(XMLoadFloat4x4(&m_lightViewProj)));
        c.shadowInfo = XMFLOAT4(1.0f / 2048.0f, m_shadowsOn ? 1.0f : 0.0f, (m_hdrTex && !m_xrPass) ? 0.0f : 1.0f, 0.0f);
        // 1.43: inside a place, hologram and plain parts are drawn solid with a real material picked from their colour.
        float mat = m_drawMat;
        if (m_richDraw && texture == m_whiteTexture.get() && (mode < 0.5f || (mode > 1.5f && mode < 2.5f)))
        {
            if (mat <= 0.0f) mat = MatForColour(color, emissive);
            mode = 0.0f;
            c.lightDir.w = 0.0f;
        }
        c.envInfo = XMFLOAT4(static_cast<float>(m_drawPlace), m_gfxHigh ? 1.0f : 0.0f, mat, 0.0f);
        {
            PlaceColours const& pc = PlaceColourTable[std::clamp(m_drawPlace, 0, 9)];
            c.placeSun = F4(pc.sun); c.placeZen = F4(pc.zen); c.placeHor = F4(pc.hor); c.placeGlow = F4(pc.glow);
        }
        m_context->UpdateSubresource(m_constantBuffer.get(), 0, nullptr, &c, 0, 0);

        UINT stride = sizeof(Vertex);
        UINT offset = 0;
        m_context->IASetVertexBuffers(0, 1, &vb, &stride, &offset);
        m_context->IASetIndexBuffer(ib, indexFormat, 0);
        m_context->PSSetShaderResources(0, 1, &texture);
        m_context->DrawIndexed(indexCount, startIndex, 0);
    }

    void Renderer::DrawHud()
    {
        if (!m_d2dTarget) return;
        bool showLabel = m_actionLabelTime > 0.0f || m_heardTime > 0.0f;
        (void)showLabel;   // the aiming reticle is always drawn while playing

        float w = static_cast<float>(m_width);
        float h = static_cast<float>(m_height);

        m_d2dContext->BeginDraw();
        // In 3D modes the readout is drawn once per eye, squeezed like the 3D image.
        switch (m_mode)
        {
        case StereoMode::Mono:
            m_d2dContext->SetTransform(D2D1::Matrix3x2F::Identity());
            DrawHudPanel();
            break;
        case StereoMode::SideBySide:
            m_d2dContext->SetTransform(D2D1::Matrix3x2F::Scale(D2D1::SizeF(0.5f, 1.0f)));
            DrawHudPanel();
            m_d2dContext->SetTransform(D2D1::Matrix3x2F::Scale(D2D1::SizeF(0.5f, 1.0f)) *
                                       D2D1::Matrix3x2F::Translation(w * 0.5f, 0.0f));
            DrawHudPanel();
            break;
        case StereoMode::TopBottom:
            m_d2dContext->SetTransform(D2D1::Matrix3x2F::Scale(D2D1::SizeF(1.0f, 0.5f)));
            DrawHudPanel();
            m_d2dContext->SetTransform(D2D1::Matrix3x2F::Scale(D2D1::SizeF(1.0f, 0.5f)) *
                                       D2D1::Matrix3x2F::Translation(0.0f, h * 0.5f));
            DrawHudPanel();
            break;
        }
        m_d2dContext->SetTransform(D2D1::Matrix3x2F::Identity());

        DrawPlaceFade();   // 1.43: the fade between places
        HRESULT hr = m_d2dContext->EndDraw();
        if (hr != D2DERR_RECREATE_TARGET) check_hresult(hr);
    }

    // 1.41.3: names and titles in the world show only while the aiming circle is on them (hover).
    bool Renderer::AimedAtScreenPoint(float sx, float sy) const
    {
        float cx = static_cast<float>(m_width) * 0.5f, cy = static_cast<float>(m_height) * 0.5f;
        float dx = sx - cx, dy = sy - cy;   // the tag sits over the head, so the body is below it
        return std::fabs(dx) < static_cast<float>(m_width) * 0.06f + 40.0f && dy > -60.0f && dy < static_cast<float>(m_height) * 0.30f;
    }

    void Renderer::DrawHudPanel()
    {
        // After a crash or freeze, the first seconds show where the crash log is (drawn over everything).
        XiCrash::DrawNotice(m_d2dContext.get(), m_textFormat.get(), m_panelBrush.get(), m_textBrush.get(), m_accentBrush.get(),
                            static_cast<float>(m_width), static_cast<float>(m_height));
        // XiRo's spoken lines are heard, not shown: no subtitles on the Xbox (Xi's call).
        if (m_profileSetup) { DrawProfileSetup(); return; }
        if (m_settings) { DrawSettingsPanel(); return; }
        if (m_theater.IsOpen()) { DrawTheaterHud(); return; }
        if (m_gamebar) { DrawGamebarPanel(); return; }
        if (m_controlsCard) { DrawControlsCard(); return; }   // 1.41.3
        if (m_questPanel) { DrawQuestPanel(); return; }   // 1.41 quests
        if (m_mpPanel) { DrawMpPanel(); return; }         // 1.42 multiplayer
        if (m_quiz.open) { DrawQuiz(); return; }
        if (m_relicPuzzle.open) { DrawQuestPrompt(); DrawRelicPuzzle(); return; }
        if (m_fishing.open) { DrawQuestPrompt(); DrawFishingHud(); return; }
        if (m_cityMenu) DrawCityMenuPanel();
        DrawQueueTags();
        MpDrawTags();       // 1.42: names, phrases and emotes over the other players
        DrawPlayerTag();
        DrawQuestTracker();
        DrawQuestPrompt();
        DrawDeletePrompt();
        DrawResetConfirm();
        DrawStartHint();

        float w = static_cast<float>(m_width);
        float h = static_cast<float>(m_height);

        // Aiming reticle in the middle of the view; it turns pink and widens when a throw will lock on.
        {
            float cx = w * 0.5f, cy = h * 0.5f;
            bool locked = m_aimLock >= 0;
            ID2D1SolidColorBrush* brush = locked ? m_lockBrush.get() : m_accentBrush.get();
            float r = locked ? 20.0f : 11.0f;
            m_d2dContext->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), r, r), brush, 2.0f);
            m_d2dContext->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), 2.5f, 2.5f), brush);
            if (locked)
            {
                const float in = r + 4.0f, out = r + 14.0f;
                m_d2dContext->DrawLine(D2D1::Point2F(cx - out, cy), D2D1::Point2F(cx - in, cy), brush, 2.0f);
                m_d2dContext->DrawLine(D2D1::Point2F(cx + in, cy), D2D1::Point2F(cx + out, cy), brush, 2.0f);
                m_d2dContext->DrawLine(D2D1::Point2F(cx, cy - out), D2D1::Point2F(cx, cy - in), brush, 2.0f);
                m_d2dContext->DrawLine(D2D1::Point2F(cx, cy + in), D2D1::Point2F(cx, cy + out), brush, 2.0f);
            }
        }

        // Action / voice line, centred near the bottom (shown even with the panel hidden).
        if (m_actionLabelTime > 0.0f || m_heardTime > 0.0f)
        {
            wchar_t label[256];
            if (m_heardTime > 0.0f && !m_heard.empty())
                swprintf_s(label, L"\u201C%s\u201D", m_heard.c_str());
            else
                swprintf_s(label, L"%s", m_actionLabel);
            float bw = 520.0f, bh = 52.0f;
            float bx = (w - bw) * 0.5f, by = h * 0.82f;
            D2D1_ROUNDED_RECT box = D2D1::RoundedRect(D2D1::RectF(bx, by, bx + bw, by + bh), 12.0f, 12.0f);
            m_d2dContext->FillRoundedRectangle(box, m_panelBrush.get());
            m_textFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
            m_d2dContext->DrawText(label, static_cast<UINT32>(wcslen(label)), m_textFormat.get(),
                D2D1::RectF(bx, by + 12, bx + bw, by + bh), m_accentBrush.get());
            m_textFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
        }

        if (!m_showHud) return;

        float x = w * 0.05f;
        float y = h * 0.06f;
        float panelW = 780.0f;   // 1.39: room for the Muse name and picture
        float panelH = 330.0f;

        D2D1_ROUNDED_RECT panel = D2D1::RoundedRect(D2D1::RectF(x, y, x + panelW, y + panelH), 14.0f, 14.0f);
        m_d2dContext->FillRoundedRectangle(panel, m_panelBrush.get());
        m_d2dContext->DrawRoundedRectangle(panel, m_accentBrush.get(), 2.0f);

        // 1.39: the player's Muse name (XiRo until a profile is set), with their avatar picture.
        std::wstring titleText = L"Xi World \u00B7 " + PlayerTitleName();
        int myBadges = MyBadges();   // 1.41: a badge or two by name, more as a count
        int badgeCount = 0;
        for (int b = myBadges; b; b &= b - 1) ++badgeCount;
        if (badgeCount > 2) titleText += L"  \u2605 " + std::to_wstring(badgeCount) + L" badges";
        else if (badgeCount > 0) titleText += L"  " + BadgeText(myBadges);
        float titleX = x + 22;
        if (ID2D1Bitmap1* icon = AvatarIcon())
        {
            D2D1_RECT_F at = D2D1::RectF(x + 20, y + 10, x + 66, y + 56);
            m_d2dContext->DrawBitmap(icon, at, 1.0f, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
            m_d2dContext->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(x + 43, y + 33), 23.0f, 23.0f), m_accentBrush.get(), 2.0f);
            titleX = x + 76;
        }
        m_d2dContext->DrawText(titleText.c_str(), static_cast<UINT32>(titleText.size()), m_titleFormat.get(),
            D2D1::RectF(titleX, y + 12, x + panelW - 345, y + 56), m_accentBrush.get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);

        // Mic meter in the title row.
        {
            float level = m_audio.MicLevel();
            float mx = x + panelW - 200.0f, my = y + 24.0f;
            const wchar_t* micText = L"Mic";
            switch (m_audio.GetMicStatus())
            {
            case MicStatus::Off:         micText = L"Mic off"; break;
            case MicStatus::Starting:    micText = L"Mic starting"; break;
            case MicStatus::Denied:      micText = L"Mic not allowed"; break;
            case MicStatus::Unavailable: micText = L"No mic"; break;
            default: break;
            }
            m_d2dContext->DrawText(micText, static_cast<UINT32>(wcslen(micText)), m_textFormat.get(),
                D2D1::RectF(mx - 140.0f, my - 2.0f, mx - 6.0f, my + 24.0f), m_textBrush.get());
            m_d2dContext->DrawRectangle(D2D1::RectF(mx, my, mx + 170.0f, my + 18.0f), m_accentBrush.get(), 1.5f);
            if (m_audio.GetMicStatus() == MicStatus::Listening)
                m_d2dContext->FillRectangle(D2D1::RectF(mx + 2.0f, my + 2.0f, mx + 2.0f + 166.0f * level, my + 16.0f), m_accentBrush.get());
        }

        const wchar_t* voiceText = L"Voice: starting";
        switch (m_voice.Status())
        {
        case VoiceStatus::Off:         voiceText = L"Voice commands: off (press F3 to turn them on)"; break;
        case VoiceStatus::Listening:   voiceText = L"Voice: say \u201CXiRo, jump\u201D, \u201Cfetch\u201D, \u201Cdraw sword\u201D..."; break;
        case VoiceStatus::Denied:      voiceText = IsXboxConsole() ? L"Voice: allow speech recognition in Xbox privacy settings"
                                                                   : L"Voice: allow the microphone and speech in Windows privacy settings"; break;
        case VoiceStatus::Unavailable: voiceText = IsXboxConsole() ? L"Voice commands not available on this console"
                                                                   : L"Voice: install a speech language in Windows settings"; break;
        default: break;
        }

        wchar_t lines[1024];
        if (m_keysOnly)
        {
            swprintf_s(lines,
                L"%s   Depth %.0f mm   Focus %.1f m   %.0f fps\n"
                L"%s   %s   Ninja stars: score %d\n"
                L"%s\n"
                L"WASD walk   Space jump   Q crouch   Z/C swing arms   R/V kick   F fly (hold: sword)\n"
                L"→ ninja star   ↑ pick up/drop   ↓ throw   Del: delete held   Tab: 1st/3rd person   Shift: sprint   E: display\n"
                L"Hold Tab: Gamebar   Enter: reset Xi World   T: hide this   F11: full screen"
#ifdef XI_DESKTOP
                L"   F3: voice on/off   H: controls"
#endif
                L"\n"
                L"%s",
                DisplayName(), m_eyeSeparation * 1000.0f, m_convergence, m_fps,
                m_thirdPerson ? L"Third person" : L"First person",
                m_swordEquipped ? L"Sword on" : L"Sword off", m_score,
                m_keys.Captured() ? L"Mouse looks around (Esc frees it)" : L"Click the window so the mouse looks around",
                voiceText);
        }
        else if (m_hasController)
        {
            swprintf_s(lines,
                L"%s   Depth %.0f mm   Focus %.1f m   %.0f fps\n"
                L"%s   %s%s\n"
                L"Ninja stars: score %d   hits %d of %d\n"
                L"A jump   B crouch   LB/RB swing arms   LT/RT kick\n"
                L"Y sword   D-pad \u2192 ninja star   \u2191 pick up/drop   \u2193 throw   \u2190\u2192 turn held\n"
                L"View: 1st/3rd person   Click L: sprint   X: display (full screen / 3D)\n"
                L"Hold X + D-pad: depth/focus   Click R: delete held (else hide this)   Hold View: Gamebar   Menu: reset Xi World\n"
                L"%s",
                DisplayName(), m_eyeSeparation * 1000.0f, m_convergence, m_fps,
                m_thirdPerson ? L"Third person" : L"First person",
                m_swordEquipped ? L"Sword on" : L"Sword off",
                m_held >= 0 ? L"   Carrying" : (m_aimLock >= 0 ? L"   Locked on" : (m_target >= 0 ? L"   Target in view" : L"")),
                m_score, m_starHits, m_starThrows,
                voiceText);
        }
        else
        {
            swprintf_s(lines, IsXboxConsole() ? L"%s   %.0f fps\nConnect a controller to play.\n%s%s"
                                              : L"%s   %.0f fps\nPress a key or connect a controller to play.\n%s%s",
                DisplayName(), m_fps, voiceText,
                m_robotLoaded ? L"" : L"\nRobot model not found, showing stand-in.");
        }
        m_d2dContext->DrawText(lines, static_cast<UINT32>(wcslen(lines)), m_textFormat.get(),
            D2D1::RectF(x + 22, y + 62, x + panelW - 22, y + panelH - 10), m_textBrush.get());
    }

    void Renderer::Present()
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

    void Renderer::Trim()
    {
        if (!m_device) return;
        m_context->ClearState();
        m_device.as<IDXGIDevice3>()->Trim();
    }

    // ------------------------------------------------------------------ ninja stars and the target range

    namespace
    {
        Piece MakePiece(XMFLOAT3 pos, XMFLOAT3 scale, XMFLOAT3 color, float emissive = 0.0f,
                        MeshKind mesh = MeshKind::Cube, XMFLOAT3 rot = XMFLOAT3(0, 0, 0))
        {
            Piece p;
            p.localPos = pos; p.scale = scale; p.color = color; p.emissive = emissive; p.mesh = mesh; p.localRot = rot;
            return p;
        }
    }

    bool Renderer::Carryable(SceneObject const& o) const
    {
        return !o.isStatic && o.kind != ObjectKind::Target && o.kind != ObjectKind::Animal;
    }

    int Renderer::FindObjectById(uint32_t id) const
    {
        if (id == 0) return -1;
        for (int i = 0; i < static_cast<int>(m_objects.size()); ++i)
            if (m_objects[i].id == id) return i;
        return -1;
    }

    // The ninja star range sits behind XiRo's starting point (turn around): target boards
    // along the back, holographic animals roaming in front of them.
    void Renderer::BuildRange()
    {
        AddTargetBoard(XMFLOAT3(-10.0f, 0.0f, 37.0f), XM_PI, 0.0f);
        AddTargetBoard(XMFLOAT3(-5.0f, 0.0f, 33.0f), XM_PI, 0.0f);
        AddTargetBoard(XMFLOAT3(0.0f, 0.0f, 39.0f), XM_PI, 2.5f);
        AddTargetBoard(XMFLOAT3(5.0f, 0.0f, 33.0f), XM_PI, 0.0f);
        AddTargetBoard(XMFLOAT3(10.0f, 0.0f, 37.0f), XM_PI, 1.5f);

        AddAnimal(AnimalType::Deer, XMFLOAT3(-9.0f, 0.0f, 24.0f), 4.0f);
        AddAnimal(AnimalType::Deer, XMFLOAT3(-6.0f, 0.0f, 28.0f), 4.0f);
        AddAnimal(AnimalType::Bear, XMFLOAT3(9.0f, 0.0f, 27.0f), 3.0f);
        AddAnimal(AnimalType::Lion, XMFLOAT3(-2.0f, 0.0f, 22.0f), 4.0f);
        AddAnimal(AnimalType::Lioness, XMFLOAT3(2.0f, 0.0f, 25.0f), 4.0f);
        AddAnimal(AnimalType::Tiger, XMFLOAT3(6.0f, 0.0f, 21.0f), 4.0f);
        AddAnimal(AnimalType::Tiger, XMFLOAT3(-5.0f, 0.0f, 30.0f), 3.5f);
        AddAnimal(AnimalType::FingerMonkey, XMFLOAT3(-1.0f, 0.0f, 30.0f), 2.5f);
        AddAnimal(AnimalType::FingerMonkey, XMFLOAT3(1.0f, 0.0f, 28.0f), 2.5f);
        AddAnimal(AnimalType::FingerMonkey, XMFLOAT3(3.0f, 0.0f, 30.0f), 2.5f);
    }

    // A round holographic target on a post. The face points along the object's +Z.
    void Renderer::AddTargetBoard(XMFLOAT3 pos, float yaw, float slide)
    {
        SceneObject o;
        o.position = pos;
        o.yaw = yaw;
        o.kind = ObjectKind::Target;
        o.hologram = true;
        o.isStatic = true;
        o.gravity = false;
        o.slideAmount = slide;
        o.bobPhase = pos.x;
        o.aimCenter = XMFLOAT3(0.0f, 1.75f, 0.06f);
        const XMFLOAT3 faceOn(XM_PIDIV2, 0.0f, 0.0f);   // cylinder axis turned to face forward
        o.pieces.push_back(MakePiece(XMFLOAT3(0, 0.85f, -0.08f), XMFLOAT3(0.1f, 1.7f, 0.1f), HoloCyan, 0.0f, MeshKind::Cylinder));
        o.pieces.push_back(MakePiece(XMFLOAT3(0, 0.03f, -0.08f), XMFLOAT3(0.9f, 0.06f, 0.4f), HoloCyan));
        o.pieces.push_back(MakePiece(XMFLOAT3(0, 1.75f, 0.0f), XMFLOAT3(1.34f, 0.06f, 1.34f), HoloCyan, 0.0f, MeshKind::Cylinder, faceOn));
        o.pieces.push_back(MakePiece(XMFLOAT3(0, 1.75f, 0.04f), XMFLOAT3(1.24f, 0.02f, 1.24f), HoloMagenta, 0.2f, MeshKind::Cylinder, faceOn));
        o.pieces.push_back(MakePiece(XMFLOAT3(0, 1.75f, 0.055f), XMFLOAT3(0.6f, 0.02f, 0.6f), HoloCyan, 0.3f, MeshKind::Cylinder, faceOn));
        o.pieces.push_back(MakePiece(XMFLOAT3(0, 1.75f, 0.07f), XMFLOAT3(0.24f, 0.02f, 0.24f), HoloRed, 0.8f, MeshKind::Cylinder, faceOn));
        ComputeBounds(o);
        m_objects.push_back(o);
    }

    // Holographic animals, built from spheres, cylinders and boxes, facing their local +Z.
    void Renderer::AddAnimal(AnimalType type, XMFLOAT3 home, float radius)
    {
        SceneObject o;
        o.kind = ObjectKind::Animal;
        o.hologram = true;
        switch (type)   // 1.43: these walk on four real bending legs (AnimalRigs.cpp)
        {
        case AnimalType::Deer:    o.rigSpecies = static_cast<int>(Quad::Species::Deer); break;
        case AnimalType::Bear:    o.rigSpecies = static_cast<int>(Quad::Species::Bear); break;
        case AnimalType::Lion:    o.rigSpecies = static_cast<int>(Quad::Species::Lion); break;
        case AnimalType::Lioness: o.rigSpecies = static_cast<int>(Quad::Species::Lioness); break;
        case AnimalType::Tiger:   o.rigSpecies = static_cast<int>(Quad::Species::Tiger); break;
        default: break;
        }
        o.gravity = false;
        o.home = home;
        o.wanderRadius = radius;
        float a = Random01() * XM_2PI, r = std::sqrt(Random01()) * radius;
        o.position = XMFLOAT3(home.x + std::sin(a) * r, 0.0f, home.z + std::cos(a) * r);
        o.yaw = Random01() * XM_2PI;
        o.wanderTarget = o.position;
        o.wanderTimer = Random01() * 2.0f;
        o.bobPhase = Random01() * XM_2PI;

        auto add = [&](XMFLOAT3 pos, XMFLOAT3 scale, XMFLOAT3 color, float emissive = 0.0f,
                       MeshKind mesh = MeshKind::Sphere, XMFLOAT3 rot = XMFLOAT3(0, 0, 0))
        {
            o.pieces.push_back(MakePiece(pos, scale, color, emissive, mesh, rot));
        };
        auto leg = [&](float x, float z, float h, float w, XMFLOAT3 color)
        {
            add(XMFLOAT3(x, h * 0.5f, z), XMFLOAT3(w, h, w), color, 0.0f, MeshKind::Cylinder);
        };
        auto legs = [&](float x, float z, float h, float w, XMFLOAT3 color)
        {
            leg(-x, -z, h, w, color); leg(x, -z, h, w, color); leg(-x, z, h, w, color); leg(x, z, h, w, color);
        };
        auto bigCat = [&](XMFLOAT3 coat, bool mane)
        {
            add(XMFLOAT3(0, 0.85f, 0), XMFLOAT3(0.6f, 0.58f, 1.45f), coat);                                   // body
            if (mane) add(XMFLOAT3(0, 1.12f, 0.62f), XMFLOAT3(0.8f, 0.8f, 0.5f), HoloAmber, 0.15f);          // mane
            add(XMFLOAT3(0, 1.08f, 0.84f), XMFLOAT3(0.4f, 0.4f, 0.45f), coat);                                // head
            add(XMFLOAT3(0, 1.0f, 1.07f), XMFLOAT3(0.2f, 0.16f, 0.16f), coat);                                // muzzle
            add(XMFLOAT3(-0.14f, 1.27f, 0.82f), XMFLOAT3(0.1f, 0.1f, 0.06f), coat);                           // ears
            add(XMFLOAT3(0.14f, 1.27f, 0.82f), XMFLOAT3(0.1f, 0.1f, 0.06f), coat);
            legs(0.2f, 0.45f, 0.62f, 0.12f, coat);
            add(XMFLOAT3(0, 0.75f, -0.95f), XMFLOAT3(0.05f, 0.7f, 0.05f), coat, 0.0f, MeshKind::Cylinder, XMFLOAT3(1.1f, 0, 0));   // tail
            add(XMFLOAT3(0, 0.58f, -1.28f), XMFLOAT3(0.13f, 0.13f, 0.13f), mane ? HoloAmber : coat);
        };

        switch (type)
        {
        case AnimalType::Deer:
        {
            const XMFLOAT3 coat = HoloAmber;
            add(XMFLOAT3(0, 1.05f, 0), XMFLOAT3(0.55f, 0.6f, 1.25f), coat);                                    // body
            add(XMFLOAT3(0, 1.45f, 0.5f), XMFLOAT3(0.17f, 0.6f, 0.17f), coat, 0.0f, MeshKind::Cylinder, XMFLOAT3(0.55f, 0, 0));   // neck
            add(XMFLOAT3(0, 1.78f, 0.72f), XMFLOAT3(0.24f, 0.26f, 0.42f), coat);                               // head
            add(XMFLOAT3(-0.12f, 1.92f, 0.62f), XMFLOAT3(0.06f, 0.14f, 0.04f), coat);                          // ears
            add(XMFLOAT3(0.12f, 1.92f, 0.62f), XMFLOAT3(0.06f, 0.14f, 0.04f), coat);
            for (int side = -1; side <= 1; side += 2)                                                          // antlers
            {
                float sx = static_cast<float>(side);
                add(XMFLOAT3(0.1f * sx, 2.08f, 0.6f), XMFLOAT3(0.035f, 0.36f, 0.035f), HoloYellow, 0.3f, MeshKind::Cube, XMFLOAT3(0, 0, -0.45f * sx));
                add(XMFLOAT3(0.2f * sx, 2.2f, 0.6f), XMFLOAT3(0.03f, 0.2f, 0.03f), HoloYellow, 0.3f, MeshKind::Cube, XMFLOAT3(0, 0, -1.0f * sx));
            }
            legs(0.18f, 0.45f, 0.85f, 0.09f, coat);
            add(XMFLOAT3(0, 1.15f, -0.62f), XMFLOAT3(0.1f, 0.14f, 0.1f), HoloYellow);                          // tail
            o.points = 20; o.label = L"Deer tagged";
            o.walkSpeed = 1.6f; o.walkBob = 0.035f; o.bobSpeed = 9.0f;
            o.aimCenter = XMFLOAT3(0, 1.1f, 0);
            break;
        }
        case AnimalType::Bear:
        {
            const XMFLOAT3 coat = HoloBrown;
            add(XMFLOAT3(0, 0.95f, 0), XMFLOAT3(1.0f, 0.95f, 1.6f), coat);                                     // body
            add(XMFLOAT3(0, 1.25f, 0.95f), XMFLOAT3(0.6f, 0.55f, 0.6f), coat);                                 // head
            add(XMFLOAT3(0, 1.17f, 1.27f), XMFLOAT3(0.28f, 0.24f, 0.3f), HoloAmber);                           // snout
            add(XMFLOAT3(-0.22f, 1.53f, 0.9f), XMFLOAT3(0.18f, 0.18f, 0.1f), coat);                            // ears
            add(XMFLOAT3(0.22f, 1.53f, 0.9f), XMFLOAT3(0.18f, 0.18f, 0.1f), coat);
            legs(0.3f, 0.5f, 0.6f, 0.28f, coat);
            o.points = 15; o.label = L"Bear tagged";
            o.walkSpeed = 0.9f; o.walkBob = 0.03f; o.bobSpeed = 5.0f;
            o.aimCenter = XMFLOAT3(0, 1.0f, 0.2f);
            break;
        }
        case AnimalType::Lion:
            bigCat(HoloYellow, true);
            o.points = 25; o.label = L"Lion tagged";
            o.walkSpeed = 1.8f; o.walkBob = 0.03f; o.bobSpeed = 8.0f;
            o.aimCenter = XMFLOAT3(0, 0.95f, 0.2f);
            break;
        case AnimalType::Lioness:
            bigCat(XMFLOAT3(1.0f, 0.85f, 0.45f), false);
            o.points = 25; o.label = L"Lioness tagged";
            o.walkSpeed = 1.9f; o.walkBob = 0.03f; o.bobSpeed = 8.0f;
            o.aimCenter = XMFLOAT3(0, 0.95f, 0.2f);
            break;
        case AnimalType::Tiger:
        {
            bigCat(HoloOrange, false);
            for (int k = 0; k < 4; ++k)                                                                       // stripes
            {
                float z = -0.45f + 0.3f * k;
                float top = 0.85f + 0.29f * std::sqrt(std::max(0.0f, 1.0f - (z / 0.725f) * (z / 0.725f)));
                add(XMFLOAT3(0, top - 0.02f, z), XMFLOAT3(0.44f, 0.1f, 0.07f), HoloMagenta, 0.4f, MeshKind::Cube);
            }
            o.points = 25; o.label = L"Tiger tagged";
            o.walkSpeed = 2.0f; o.walkBob = 0.03f; o.bobSpeed = 8.0f;
            o.aimCenter = XMFLOAT3(0, 0.95f, 0.2f);
            break;
        }
        case AnimalType::FingerMonkey:
        default:
        {
            // Pygmy marmosets are tiny; these are drawn a little larger so you can see them, and score the most.
            const float k = 1.6f;
            const XMFLOAT3 coat(1.0f, 0.8f, 0.5f);
            add(XMFLOAT3(0, 0.2f * k, 0), XMFLOAT3(0.14f * k, 0.16f * k, 0.2f * k), coat);                     // body
            add(XMFLOAT3(0, 0.33f * k, 0.1f * k), XMFLOAT3(0.13f * k, 0.13f * k, 0.12f * k), coat);            // head
            add(XMFLOAT3(-0.06f * k, 0.38f * k, 0.09f * k), XMFLOAT3(0.04f * k, 0.05f * k, 0.03f * k), HoloGreen, 0.3f);   // ear tufts
            add(XMFLOAT3(0.06f * k, 0.38f * k, 0.09f * k), XMFLOAT3(0.04f * k, 0.05f * k, 0.03f * k), HoloGreen, 0.3f);
            legs(0.05f * k, 0.06f * k, 0.12f * k, 0.03f * k, coat);
            add(XMFLOAT3(0, 0.33f * k, -0.17f * k), XMFLOAT3(0.025f * k, 0.3f * k, 0.025f * k), coat, 0.0f, MeshKind::Cylinder, XMFLOAT3(-0.35f, 0, 0));   // tail
            o.points = 50; o.label = L"Finger monkey tagged";
            o.walkSpeed = 2.4f; o.walkBob = 0.07f; o.bobSpeed = 14.0f;
            o.aimCenter = XMFLOAT3(0, 0.22f * k, 0);
            break;
        }
        }

        ComputeBounds(o);
        m_objects.push_back(o);
    }

    // Animals wander around their part of the range, pause now and then, and run from XiRo.
    void Renderer::UpdateAnimal(SceneObject& o, float dt)
    {
        if (o.respawn > 0.0f) return;
        float px = o.position.x, pz = o.position.z;

        float ax = px - m_playerPos.x, az = pz - m_playerPos.z;
        float away = std::sqrt(ax * ax + az * az);
        bool fleeing = away < 3.5f && away > 1e-3f;
        if (fleeing)
        {
            o.wanderTarget = XMFLOAT3(px + ax / away * 4.0f, 0.0f, pz + az / away * 4.0f);
            o.wanderTimer = 1.0f;
        }

        o.wanderTimer -= dt;
        float dx = o.wanderTarget.x - px, dz = o.wanderTarget.z - pz;
        if (!fleeing && (o.wanderTimer <= 0.0f || dx * dx + dz * dz < 0.0625f))
        {
            if (Random01() < 0.35f)
            {
                o.wanderTarget = o.position;               // stand still for a moment
                o.wanderTimer = 1.5f + 2.5f * Random01();
            }
            else
            {
                float a = Random01() * XM_2PI, r = std::sqrt(Random01()) * o.wanderRadius;
                o.wanderTarget = XMFLOAT3(o.home.x + std::sin(a) * r, 0.0f, o.home.z + std::cos(a) * r);
                o.wanderTimer = 4.0f + 4.0f * Random01();
            }
        }

        // Stay near home, even when running.
        float hx = o.wanderTarget.x - o.home.x, hz = o.wanderTarget.z - o.home.z;
        float hd = std::sqrt(hx * hx + hz * hz);
        float maxR = o.wanderRadius * 1.6f;
        if (hd > maxR)
        {
            o.wanderTarget.x = o.home.x + hx / hd * maxR;
            o.wanderTarget.z = o.home.z + hz / hd * maxR;
        }

        dx = o.wanderTarget.x - px;
        dz = o.wanderTarget.z - pz;
        float dist = std::sqrt(dx * dx + dz * dz);
        if (dist > 0.25f)
        {
            float turn = WrapAngle(std::atan2(dx, dz) - o.yaw);
            o.yaw = WrapAngle(o.yaw + turn * std::min(1.0f, 4.0f * dt));
            float speed = o.walkSpeed * (fleeing ? 2.2f : 1.0f);
            float step = speed * dt * std::max(0.0f, std::cos(turn));
            o.position.x = std::clamp(px + std::sin(o.yaw) * step, -WorldLimit, WorldLimit);
            o.position.z = std::clamp(pz + std::cos(o.yaw) * step, -WorldLimit, WorldLimit);
            o.bobAmount = o.walkBob * (fleeing ? 1.5f : 1.0f);
        }
        else
        {
            o.bobAmount = o.walkBob * 0.2f;
        }
    }

    // First thing a segment from a to b runs into, as a fraction of the way along it.
    bool Renderer::SegmentHit(FXMVECTOR a, FXMVECTOR b, int& object, float& t) const
    {
        object = -1;
        float best = 2.0f;
        XMVECTOR seg = XMVectorSubtract(b, a);
        float segLenSq = std::max(XMVectorGetX(XMVector3LengthSq(seg)), 1e-8f);
        for (int i = 0; i < static_cast<int>(m_objects.size()); ++i)
        {
            auto const& o = m_objects[i];
            if (o.held || o.respawn > 0.0f || o.pieces.empty()) continue;

            // Quick reject by distance from the segment to the object's centre.
            XMVECTOR c = ObjectCenter(o);
            float proj = std::clamp(XMVectorGetX(XMVector3Dot(XMVectorSubtract(c, a), seg)) / segLenSq, 0.0f, 1.0f);
            XMVECTOR closest = XMVectorAdd(a, XMVectorScale(seg, proj));
            if (XMVectorGetX(XMVector3Length(XMVectorSubtract(c, closest))) > o.radius * 1.5f + 0.3f) continue;

            XMMATRIX objWorld = ObjectMatrix(o);
            for (auto const& p : o.pieces)
            {
                XMVECTOR det;
                XMMATRIX inv = XMMatrixInverse(&det, PieceMatrix(p) * objWorld);
                if (std::fabs(XMVectorGetX(det)) < 1e-12f) continue;
                XMFLOAT3 la, lb;
                XMStoreFloat3(&la, XMVector3TransformCoord(a, inv));
                XMStoreFloat3(&lb, XMVector3TransformCoord(b, inv));
                float tt;
                if (SegmentEnters(la, lb, p.mesh == MeshKind::Sphere, tt) && tt < best)
                {
                    best = tt;
                    object = i;
                }
            }
        }
        if (object < 0) return false;
        t = best;
        return true;
    }

    // Points for a star or a hit landing on a target board or an animal. Returns false for no score.
    bool Renderer::ScoreHit(int index, FXMVECTOR point)
    {
        auto& o = m_objects[index];
        if (o.respawn > 0.0f) return false;
        int pts = 0;
        const wchar_t* what = nullptr;
        if (o.kind == ObjectKind::Target)
        {
            XMFLOAT3 local;
            XMStoreFloat3(&local, XMVector3TransformCoord(point, XMMatrixInverse(nullptr, ObjectMatrix(o))));
            float dx = local.x - o.aimCenter.x, dy = local.y - o.aimCenter.y;
            float r = std::sqrt(dx * dx + dy * dy);
            if (r <= 0.12f)      { pts = 50; what = L"Bullseye!"; }
            else if (r <= 0.3f)  { pts = 25; what = L"Inner ring"; }
            else if (r <= 0.62f) { pts = 10; what = L"Outer ring"; }
            else return false;   // the post
        }
        else if (o.kind == ObjectKind::Animal)
        {
            pts = o.points;
            what = o.label;
            o.respawn = RespawnTime + FadeTime;   // glows, fades out, and comes back somewhere else
        }
        else
        {
            return false;
        }

        o.flash = 1.5f;
        m_score += pts;
        swprintf_s(m_scoreLabel, L"%s  +%d   Score %d", what, pts, m_score);
        m_actionLabel = m_scoreLabel;
        m_actionLabelTime = 1.6f;
        m_heardTime = 0.0f;
        m_audio.Play(Sound::Ding);
        return true;
    }

    // What's under the reticle, and whether a target or animal is close enough to lock on to.
    void Renderer::UpdateAim()
    {
        m_aimLock = -1;
        if (m_gamebar) return;

        // In the headset with hand controllers, the aim is a hand's pointer (1.37), not the middle of the view.
        XMVECTOR cam = XMLoadFloat3(m_vrAim ? &m_vrAimFrom : &m_camPos);
        XMVECTOR fwd = XMLoadFloat3(m_vrAim ? &m_vrAimDir : &m_camForward);
        float bestAngle = 1e9f;
        XMVECTOR lockPoint = XMVectorZero();
        for (int i = 0; i < static_cast<int>(m_objects.size()); ++i)
        {
            auto const& o = m_objects[i];
            if ((o.kind != ObjectKind::Target && o.kind != ObjectKind::Animal) || o.respawn > 0.0f) continue;
            XMVECTOR c = XMVector3TransformCoord(XMLoadFloat3(&o.aimCenter), ObjectMatrix(o));
            XMVECTOR v = XMVectorSubtract(c, cam);
            float dist = XMVectorGetX(XMVector3Length(v));
            if (dist < 1.5f || dist > 45.0f) continue;
            float cosA = XMVectorGetX(XMVector3Dot(v, fwd)) / dist;
            if (cosA <= 0.0f) continue;
            float angle = std::acos(std::min(1.0f, cosA));
            float allow = XMConvertToRadians(6.0f) + std::atan(std::min(o.radius, 1.5f) / dist);
            if (angle < allow && angle < bestAngle)
            {
                bestAngle = angle;
                m_aimLock = i;
                lockPoint = c;
            }
        }

        if (m_aimLock >= 0)
        {
            XMStoreFloat3(&m_aimPoint, lockPoint);
            return;
        }

        // No lock: whatever the middle of the view points at (or the floor, or far away).
        XMVECTOR a = XMVectorAdd(cam, XMVectorScale(fwd, 0.5f));
        XMVECTOR b = XMVectorAdd(cam, XMVectorScale(fwd, 60.0f));
        float tHit = 2.0f;
        int obj;
        float t;
        if (SegmentHit(a, b, obj, t)) tHit = t;
        float fy = XMVectorGetY(fwd);
        if (fy < -0.01f)
        {
            float tFloor = (XMVectorGetY(a) / -fy) / 59.5f;
            if (tFloor >= 0.0f && tFloor < tHit) tHit = tFloor;
        }
        if (tHit > 1.0f) tHit = 1.0f;
        XMStoreFloat3(&m_aimPoint, XMVectorLerp(a, b, tHit));
    }

    void Renderer::ThrowStar()
    {
        if (m_gamebar || m_starCooldown > 0.0f) return;
        if (m_held >= 0)
        {
            m_actionLabel = L"Hands full: drop it to throw stars";
            m_actionLabelTime = 1.2f;
            return;
        }
        m_starCooldown = StarCooldown;
        m_throwLeft = m_swordEquipped;   // the sword stays in the right hand

        XMVECTOR target = XMLoadFloat3(&m_aimPoint);
        XMVECTOR origin;
        if (m_vrAim)
        {
            // From your hand, a little in front of it (1.37).
            origin = XMVectorAdd(XMLoadFloat3(&m_vrAimFrom), XMVectorScale(XMLoadFloat3(&m_vrAimDir), 0.12f));
        }
        else if (m_thirdPerson)
        {
            // Turn XiRo toward the throw, then release at shoulder height in front of the throwing arm.
            float tx = m_aimPoint.x - m_playerPos.x, tz = m_aimPoint.z - m_playerPos.z;
            if (tx * tx + tz * tz > 0.01f) m_bodyYaw = std::atan2(tx, -tz);
            float sinB = std::sin(m_bodyYaw), cosB = std::cos(m_bodyYaw);
            float side = m_throwLeft ? -0.25f : 0.25f;
            float height = 1.35f * (1.0f - 0.3f * m_crouch);
            origin = XMVectorSet(m_playerPos.x + sinB * 0.45f + cosB * side,
                                 m_playerPos.y + height,
                                 m_playerPos.z - cosB * 0.45f + sinB * side, 0.0f);
        }
        else
        {
            XMVECTOR fwd = XMLoadFloat3(&m_camForward);
            XMVECTOR right = XMVector3Normalize(XMVector3Cross(fwd, XMVectorSet(0, 1, 0, 0)));
            if (m_throwLeft) right = XMVectorNegate(right);
            origin = XMVectorAdd(XMLoadFloat3(&m_camPos),
                     XMVectorAdd(XMVectorScale(fwd, 0.35f), XMVectorAdd(XMVectorScale(right, 0.18f), XMVectorSet(0, -0.22f, 0, 0))));
        }

        // Lob it so it arrives at the aim point despite gravity.
        XMVECTOR d = XMVectorSubtract(target, origin);
        float dist = XMVectorGetX(XMVector3Length(d));
        if (dist < 0.5f)
        {
            d = XMVectorScale(XMLoadFloat3(&m_camForward), 20.0f);
            dist = 20.0f;
        }
        float t = std::max(0.05f, dist / StarSpeed);
        XMVECTOR vel = XMVectorAdd(XMVectorScale(d, 1.0f / t), XMVectorSet(0.0f, 0.5f * StarGravity * t, 0.0f, 0.0f));

        NinjaStar s;
        XMStoreFloat3(&s.pos, origin);
        XMStoreFloat3(&s.vel, vel);
        s.spin = Random01() * XM_2PI;
        s.tilt = (Random01() - 0.5f) * 0.3f;
        s.homing = (m_aimLock >= 0) ? m_objects[m_aimLock].id : 0;
        if (m_stars.size() >= MaxStars)
        {
            auto old = std::find_if(m_stars.begin(), m_stars.end(),
                [](NinjaStar const& n) { return n.state != NinjaStar::State::Flying; });
            m_stars.erase(old != m_stars.end() ? old : m_stars.begin());
        }
        m_stars.push_back(s);

        ++m_starThrows;
        m_throwAnim = 0.0f;
        m_audio.Play(Sound::StarThrow);
    }

    DirectX::XMMATRIX Renderer::StarMatrix(NinjaStar const& s) const
    {
        if (s.state == NinjaStar::State::Stuck)
        {
            int i = FindObjectById(s.stuckTo);
            if (i >= 0) return XMLoadFloat4x4(&s.rel) * ObjectMatrix(m_objects[i]);
        }
        return XMMatrixScaling(StarSize, StarSize, StarSize) * XMMatrixRotationY(s.spin) *
               XMMatrixRotationX(s.tilt) * XMMatrixTranslation(s.pos.x, s.pos.y, s.pos.z);
    }

    void Renderer::UpdateStars(float dt)
    {
        for (size_t k = 0; k < m_stars.size();)
        {
            NinjaStar& s = m_stars[k];
            bool remove = false;
            switch (s.state)
            {
            case NinjaStar::State::Flying:
            {
                s.life += dt;
                s.spin += 28.0f * dt;
                XMVECTOR a = XMLoadFloat3(&s.pos);
                XMVECTOR vel = XMLoadFloat3(&s.vel);

                // Aim assist: a locked-on star curves toward its target.
                if (s.homing)
                {
                    int h = FindObjectById(s.homing);
                    if (h >= 0 && m_objects[h].respawn <= 0.0f)
                    {
                        XMVECTOR tp = XMVector3TransformCoord(XMLoadFloat3(&m_objects[h].aimCenter), ObjectMatrix(m_objects[h]));
                        XMVECTOR to = XMVectorSubtract(tp, a);
                        float d = XMVectorGetX(XMVector3Length(to));
                        if (d > 0.3f)
                            vel = XMVectorLerp(vel, XMVectorScale(to, StarSpeed / d), std::min(1.0f, 5.0f * dt));
                    }
                    else s.homing = 0;
                }

                XMVECTOR b = XMVectorAdd(a, XMVectorScale(vel, dt));
                int obj;
                float t = 2.0f;
                bool hit = SegmentHit(a, b, obj, t);
                float aY = XMVectorGetY(a), bY = XMVectorGetY(b);
                float tFloor = 2.0f;
                if (bY <= 0.02f) tFloor = std::clamp((aY - 0.02f) / std::max(aY - bY, 1e-6f), 0.0f, 1.0f);

                if (hit && t <= tFloor)
                {
                    XMVECTOR point = XMVectorLerp(a, b, t);
                    if (m_objects[obj].kind == ObjectKind::Fruit)
                    {
                        // Slices straight through fruit.
                        SplitFruit(obj);
                        m_actionLabel = L"Sliced!";
                        m_actionLabelTime = 0.8f;
                        XMStoreFloat3(&s.pos, b);
                        XMStoreFloat3(&s.vel, XMVectorScale(vel, 0.7f));
                        break;
                    }
                    bool scored = ScoreHit(obj, point);
                    if (scored) ++m_starHits;
                    else m_audio.Play(Sound::Thunk);

                    // Stick in, blade first, and move with whatever it hit.
                    auto& o = m_objects[obj];
                    if (o.id == 0) o.id = m_nextId++;
                    XMVECTOR embed = XMVectorAdd(point, XMVectorScale(XMVector3Normalize(vel), 0.05f));
                    XMFLOAT3 e;
                    XMStoreFloat3(&e, embed);
                    XMMATRIX world = XMMatrixScaling(StarSize, StarSize, StarSize) * XMMatrixRotationY(s.spin) *
                                     XMMatrixRotationX(s.tilt) * XMMatrixTranslation(e.x, e.y, e.z);
                    XMStoreFloat4x4(&s.rel, world * XMMatrixInverse(nullptr, ObjectMatrix(o)));
                    s.pos = e;
                    s.stuckTo = o.id;
                    s.state = NinjaStar::State::Stuck;
                    if (Carryable(o))
                    {
                        XMFLOAT3 push;
                        XMStoreFloat3(&push, XMVectorScale(vel, 0.06f / std::sqrt(o.mass)));
                        o.velocity.x += push.x; o.velocity.y += push.y; o.velocity.z += push.z;
                    }
                }
                else if (tFloor <= 1.0f)
                {
                    XMStoreFloat3(&s.pos, XMVectorLerp(a, b, tFloor));
                    s.pos.y = 0.02f;
                    s.tilt = 0.0f;
                    s.state = NinjaStar::State::Floor;
                    m_audio.Play(Sound::Thunk, 0.5f);
                }
                else
                {
                    XMStoreFloat3(&s.pos, b);
                    XMStoreFloat3(&s.vel, vel);
                    s.vel.y -= StarGravity * dt;
                    if (s.life > 6.0f || std::fabs(s.pos.x) > WorldLimit + 30.0f || std::fabs(s.pos.z) > WorldLimit + 30.0f)
                        remove = true;
                }
                break;
            }
            case NinjaStar::State::Falling:
                s.vel.y -= Gravity * dt;
                s.pos.x += s.vel.x * dt; s.pos.y += s.vel.y * dt; s.pos.z += s.vel.z * dt;
                s.spin += 6.0f * dt;
                if (s.pos.y <= 0.02f)
                {
                    s.pos.y = 0.02f;
                    s.tilt = 0.0f;
                    s.state = NinjaStar::State::Floor;
                }
                break;
            case NinjaStar::State::Stuck:
            {
                int i = FindObjectById(s.stuckTo);
                bool gone = i < 0 || (m_objects[i].respawn > 0.0f && m_objects[i].respawn <= RespawnTime);
                if (i >= 0)
                {
                    XMFLOAT4X4 m;
                    XMStoreFloat4x4(&m, XMLoadFloat4x4(&s.rel) * ObjectMatrix(m_objects[i]));
                    s.pos = XMFLOAT3(m._41, m._42, m._43);
                }
                if (gone)
                {
                    // What it was stuck in broke, split or faded away: drop to the floor.
                    s.state = NinjaStar::State::Falling;
                    s.vel = XMFLOAT3(0, 0, 0);
                    s.stuckTo = 0;
                }
                break;
            }
            case NinjaStar::State::Floor:
            default:
                break;
            }

            if (remove) m_stars.erase(m_stars.begin() + static_cast<std::ptrdiff_t>(k));
            else ++k;
        }
    }

    void Renderer::DrawStars()
    {
        if (!m_starVB) return;
        ID3D11ShaderResourceView* white = m_whiteTexture.get();
        for (auto const& s : m_stars)
        {
            float glow = s.state == NinjaStar::State::Flying ? 0.9f : 0.25f;
            DrawMesh(m_starVB.get(), m_starIB.get(), DXGI_FORMAT_R16_UINT, 0, m_starIndexCount,
                     StarMatrix(s), StarSteel, glow, ModeSolid, white);
        }
    }
}

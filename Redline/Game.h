// XiRo: Redline - a XiRo VR racing game for Xbox Developer Mode and Windows PCs.
//
// Three vehicles (XiRo's dirt bike, the Redline GT street car, the XiRo hover racer), three
// tracks (Victoria Harbour at night, Xi World streets at dusk, the Ridge Run off-road course),
// and three modes: a quick race against computer drivers, a time trial against your own ghost,
// and a three-race championship. Racing wheels, pedals, shifters and sim rigs work through
// Windows' racing wheel support, with force feedback; controllers and keyboards work too.
// The cockpit view is made for VR headsets (PC) and sim rigs; 3D glasses and 3D TVs work
// from Settings. Tripo 3D models (.glb) replace the built-in vehicles as they arrive.
//
// Files: GameSetup.cpp (device, targets, settings files), GameWorld.cpp (tracks onto the GPU),
// GameModels.cpp (vehicle shapes, XiRo, Tripo models), GameRace.cpp (menus, races, camera,
// sound, force feedback), GameRender.cpp (shadows, scene, post), GameHud.cpp (HUD and menus),
// GameHeadset.cpp (PC VR headset).
#pragma once

#include "Vehicle.h"
#include "Input.h"
#include "Audio.h"
#include "GlbModel.h"
#include "XrHeadset.h"

namespace Redline
{
    enum class Screen { Title, Main, Vehicle, Track, Setup, Countdown, Racing, Paused, Results, Standings, Settings, WheelSetup, Models };
    enum class Mode { QuickRace = 0, TimeTrial = 1, Championship = 2 };
    enum class StereoMode { Mono = 0, SideBySide, TopBottom };
    enum class Tier { SeriesX, SeriesS, One };
    enum CameraMode { CamChase = 0, CamClose, CamCockpit, CamBumper, CamCount };

    struct GpuMesh
    {
        winrt::com_ptr<ID3D11Buffer> vb, ib;
        UINT count = 0;
        XMFLOAT3 bmin{}, bmax{};
        bool Ok() const { return vb && ib && count > 0; }
    };

    // A batch of track scenery on the GPU, with the look it is drawn with.
    struct SceneChunk
    {
        GpuMesh mesh;
        int material = 0;
        float roughness = 0.6f, metalness = 0.0f;
        bool shadow = true, transparent = false;
    };

    // A Tripo model on the GPU.
    struct ModelGpu
    {
        struct Part
        {
            GpuMesh mesh;
            int texture = -1;
            XMFLOAT4 baseColor{ 1, 1, 1, 1 };
            float metallic = 0.0f, roughness = 0.6f;
            XMFLOAT3 emissive{ 0, 0, 0 };
            bool blend = false;
        };
        std::vector<Part> parts;
        std::vector<winrt::com_ptr<ID3D11ShaderResourceView>> textures;
        bool loaded = false;
        bool rider = true;              // draw XiRo on it (bike, hover)
        std::wstring status;            // shown on the Models screen
        XMFLOAT3 bmin{}, bmax{};
    };

    // The built-in shape of one vehicle, in its own space (+Z forward, +Y up, +X left).
    struct VehicleShape
    {
        GpuMesh paint, trim, chrome, glass, glow, lightFront, lightRear, cockpit, steering, thruster;
        GpuMesh tyre, rim;
        XMFLOAT3 wheels[4]{};
        int wheelCount = 4;
        float wheelRadius = 0.33f;
        float wheelWidth = 0.28f;
        XMFLOAT3 steerPos{};            // steering wheel or handlebars
        float steerTilt = 0.0f;
        XMFLOAT3 seat{};                // where XiRo's hips sit
        XMFLOAT3 eye{};                 // the cockpit camera
        XMFLOAT3 chase{};               // chase camera: x unused, y height, z distance
    };

    struct GhostFrame
    {
        float t;
        XMFLOAT3 pos;
        float heading, roll, pitch;
    };

    struct Particle
    {
        XMFLOAT3 pos{}, vel{};
        XMFLOAT4 color{ 1, 1, 1, 1 };
        float size = 0.5f, grow = 1.0f, life = 1.0f, maxLife = 1.0f;
        bool glow = false;
    };

    // A see-through draw (glass, ghosts) kept for after the solid scene.
    struct DeferredDraw
    {
        GpuMesh const* mesh = nullptr;
        XMFLOAT4X4 world{};
        int material = 0;
        XMFLOAT4 tint{ 1, 1, 1, 1 };
        float roughness = 0.1f, metalness = 0.0f;
    };

    struct PostConstants;

    std::wstring LocalFolder();
    bool ReadPackageFile(const wchar_t* relativePath, std::vector<uint8_t>& out);
    bool ReadAnyFile(std::wstring const& path, std::vector<uint8_t>& out);

    class Game
    {
    public:
        void Initialize(winrt::Windows::UI::Core::CoreWindow const& window);
        void OnResize();
        void Update();
        void Render();
        void Present();
        void Suspend();
        void Resume();
        void OnVisibilityChanged(bool visible);

    private:
        // ---- GameSetup.cpp
        void DetectTier();
        void CreateDevice();
        void CreateShaders();
        void CreateStates();
        void CreateShadowMap();
        void CreateSizeDependentResources();
        void ReleaseSizeDependentResources();
        void CreateRenderTargets();
        void ChooseOutputSize(UINT windowW, UINT windowH, UINT& outW, UINT& outH);
        void HandleDeviceLost();
        void BeginGpuTimer();
        void EndGpuTimer();
        void UpdateDynamicResolution();
        GpuMesh MakeMesh(MeshBuilder const& m);
        winrt::com_ptr<ID3D11ShaderResourceView> MakeTexture(const uint8_t* rgba, uint32_t w, uint32_t h);
        void LoadSettings();
        void SaveSettings();
        void LoadRecords();
        void SaveRecords();
        bool LoadGhost();
        void SaveGhost();

        // ---- GameWorld.cpp
        void LoadTrack(TrackId id);
        void BuildSky();

        // ---- GameModels.cpp
        void BuildVehicleShapes();
        void LoadRobot();
        void LoadTripoModels();
        void DrawVehicle(Vehicle const& v, bool shadowPass, bool hideDriver, bool ghost = false, XMFLOAT4 ghostColor = XMFLOAT4(0, 0, 0, 0));
        void DrawRider(DirectX::FXMMATRIX seat, VehicleType type, bool shadowPass, bool armsOnly, float steer);
        void DrawBent(int part, DirectX::FXMMATRIX upper, DirectX::CXMMATRIX lower, float jointY, float band, bool bendAbove);
        void DrawModel(ModelGpu const& model, DirectX::FXMMATRIX world, bool ghost, XMFLOAT4 ghostColor);
        XMFLOAT4 PaintColor(int paint) const;

        // ---- GameRace.cpp
        void UpdateMenus(float dt);
        void UpdateRace(float dt);
        void UpdateCamera(float dt);
        void UpdateParticles(float dt);
        void UpdateSound(float dt);
        void UpdateFeedback(float dt);
        void StartRace();
        void FinishRace();
        void PlacePositions();
        void ResetPlayer();
        void RecordGhost();
        void Emit(XMFLOAT3 pos, XMFLOAT3 vel, XMFLOAT4 color, float size, float grow, float life, bool glow);
        int  SettingsCount() const;
        void SettingLabel(int item, wchar_t* out, size_t size) const;
        void AdjustSetting(int item, int dir);
        int  SetupCount() const;
        void SetupLabel(int item, wchar_t* out, size_t size) const;
        void AdjustSetup(int item, int dir);
        float SkillFor(int driver) const;
        TrackId RaceTrack() const;
        const wchar_t* DriverName(int slot) const;
        std::wstring FormatTime(float seconds, bool sign = false) const;
        std::wstring RecordKey() const;

        // ---- GameRender.cpp
        void SetFrame(DirectX::FXMMATRIX viewProj, XMFLOAT3 eye, bool shadowPass);
        void DrawScene(bool shadowPass, DirectX::FXMMATRIX viewProj, XMFLOAT3 eye);
        void DrawMesh(GpuMesh const& m, DirectX::FXMMATRIX world, int material, XMFLOAT4 tint, float rough, float metal,
                      float emissive = 0.0f, XMFLOAT4 extra = XMFLOAT4(0, 0, 0, 0), ID3D11ShaderResourceView* tex = nullptr);
        void DrawParticles(XMFLOAT3 eye, XMFLOAT3 right, XMFLOAT3 up);
        void DrawEye(D3D11_VIEWPORT const& vp, float eyeShift, float aspect);
        void DrawEyeWith(D3D11_VIEWPORT const& vp, DirectX::FXMMATRIX view, DirectX::CXMMATRIX proj, XMFLOAT3 eyePos);
        void RenderShadows();
        void RenderPost();
        void BeginPost();
        void PostPass(ID3D11RenderTargetView* target, UINT w, UINT h, ID3D11ShaderResourceView* src, PostConstants const& pc, ID3D11PixelShader* ps);
        void RenderBloom(ID3D11ShaderResourceView* src, float srcTexW, float srcTexH, float uvx, float uvy);
        void GatherLights(XMFLOAT3 eye);
        DirectX::XMMATRIX ViewMatrix(float eyeShift) const;
        DirectX::XMMATRIX ProjMatrix(float aspect, float eyeShift) const;
        bool Visible(XMFLOAT3 mn, XMFLOAT3 mx) const;

        // ---- GameHud.cpp
        void DrawHud();
        void DrawHudPanel(float w, float h);
        void DrawRaceHud(float w, float h);
        void DrawMap(float x, float y, float size);
        void DrawMenu(float w, float h, const wchar_t* title, std::vector<std::wstring> const& items, int selected, const wchar_t* footer);
        void DrawResults(float w, float h);
        void DrawStandings(float w, float h);
        void DrawModels(float w, float h);
        void DrawWheelSetup(float w, float h);
        void Text(const wchar_t* s, IDWriteTextFormat* fmt, float x, float y, float w, float h, ID2D1Brush* brush);
        void Panel(float x, float y, float w, float h, ID2D1Brush* brush = nullptr);

        // ---- GameHeadset.cpp
        std::wstring SetHeadset(bool on);
        std::wstring RecenterHeadset();
        void CreateHeadsetTargets();
        void ReleaseHeadsetTargets();
        void RenderHeadset();
        void DrawHeadsetHud();

        // ---------------------------------------------------------------- device
        winrt::Windows::UI::Core::CoreWindow m_window{ nullptr };
        winrt::com_ptr<ID3D11Device>           m_device;
        winrt::com_ptr<ID3D11DeviceContext>    m_context;
        winrt::com_ptr<IDXGISwapChain1>        m_swapChain;
        winrt::com_ptr<ID3D11RenderTargetView> m_backRtv;
        D3D_FEATURE_LEVEL m_featureLevel = D3D_FEATURE_LEVEL_10_0;

        winrt::com_ptr<ID3D11RenderTargetView>   m_hdrRtv, m_ldrRtv;
        winrt::com_ptr<ID3D11ShaderResourceView> m_hdrSrv, m_ldrSrv;
        winrt::com_ptr<ID3D11DepthStencilView>   m_depthDsv;
        winrt::com_ptr<ID3D11RenderTargetView>   m_bloomRtv[4];
        winrt::com_ptr<ID3D11ShaderResourceView> m_bloomSrv[4];
        UINT m_bloomW[2]{}, m_bloomH[2]{};
        winrt::com_ptr<ID3D11DepthStencilView>   m_shadowDsv;
        winrt::com_ptr<ID3D11ShaderResourceView> m_shadowSrv;
        UINT m_shadowSize = 2048;

        winrt::com_ptr<ID3D11VertexShader> m_sceneVS, m_bendVS, m_postVS;
        winrt::com_ptr<ID3D11PixelShader>  m_scenePS, m_bloomPS, m_compositePS, m_fxaaPS, m_xrCopyPS;
        winrt::com_ptr<ID3D11InputLayout>  m_layout;
        winrt::com_ptr<ID3D11Buffer> m_frameCB, m_objectCB, m_postCB, m_bendCB, m_particleVB;
        UINT m_particleCapacity = 6000;
        winrt::com_ptr<ID3D11BlendState> m_alphaBlend, m_addBlend;
        winrt::com_ptr<ID3D11DepthStencilState> m_depthOn, m_depthReadOnly, m_depthOff, m_depthShadow;
        winrt::com_ptr<ID3D11RasterizerState> m_rasterNoCull, m_rasterShadow;
        winrt::com_ptr<ID3D11SamplerState> m_linearWrap, m_linearClamp, m_shadowCmp;
        winrt::com_ptr<ID3D11ShaderResourceView> m_whiteTex;

        struct Timer { winrt::com_ptr<ID3D11Query> disjoint, begin, end; bool pending = false; };
        Timer m_timers[4];
        int m_timerIndex = 0;
        float m_gpuMs = 8.0f;
        float m_renderScale = 1.0f, m_minScale = 0.7f, m_maxScale = 1.0f;
        int m_scaleCalm = 0;

        winrt::com_ptr<ID2D1Factory1>        m_d2dFactory;
        winrt::com_ptr<ID2D1Device>          m_d2dDevice;
        winrt::com_ptr<ID2D1DeviceContext>   m_d2d;
        winrt::com_ptr<ID2D1Bitmap1>         m_d2dTarget;
        winrt::com_ptr<IDWriteFactory>       m_dw;
        winrt::com_ptr<IDWriteTextFormat>    m_fontHuge, m_fontBig, m_fontTitle, m_fontText, m_fontSmall, m_fontCentre, m_fontSpeed;
        winrt::com_ptr<ID2D1SolidColorBrush> m_brushText, m_brushAccent, m_brushRed, m_brushGold, m_brushPanel, m_brushDim, m_brushGreen, m_brushBlack, m_brushWhite;

        UINT m_width = 1, m_height = 1, m_maxW = 1, m_maxH = 1, m_renderW = 1, m_renderH = 1;
        UINT m_displayW = 0, m_displayH = 0;
        float m_hudScale = 1.0f;
        Tier m_tier = Tier::SeriesS;
        const wchar_t* m_deviceName = L"PC";

        // ---------------------------------------------------------------- world
        Track m_track;
        TrackId m_loadedTrack = TrackId::Count;
        std::vector<SceneChunk> m_chunks;
        GpuMesh m_sky;
        VehicleShape m_shapes[3];
        GpuMesh m_robotMesh;
        winrt::com_ptr<ID3D11ShaderResourceView> m_robotTex;
        struct Range { UINT start = 0, count = 0; };
        Range m_robotParts[5];
        XMFLOAT3 m_pivots[5]{};
        bool m_robotLoaded = false;
        ModelGpu m_tripo[3];             // car, bike, hover from Tripo
        ModelGpu m_tripoRider;           // XiRo seated, from Tripo (optional)

        // ---------------------------------------------------------------- race
        Screen m_screen = Screen::Title;
        Screen m_settingsFrom = Screen::Main;
        Mode m_mode = Mode::QuickRace;
        VehicleType m_vehicle = VehicleType::Car;
        TrackId m_trackChoice = TrackId::Harbour;
        int m_laps = 3;
        int m_opponents = 7;
        int m_difficulty = 1;            // 0 easy, 1 normal, 2 hard
        bool m_manual = false;
        int m_menu = 0;
        std::vector<Vehicle> m_cars;     // [0] is the player
        std::vector<int> m_order;        // race positions (indices into m_cars)
        float m_countdown = 0.0f;
        int m_lastBeep = -1;
        float m_raceClock = 0.0f;
        float m_finishWait = 0.0f;
        bool m_playerFinished = false;
        int m_round = 0;                 // championship race 0..2
        std::vector<int> m_points;       // championship points per car slot
        std::vector<int> m_lastPoints;
        float m_message = 0.0f;
        std::wstring m_messageText;
        float m_wrongWay = 0.0f;
        float m_lapFlash = 0.0f;
        float m_bestFlash = 0.0f;

        // Time trial ghost.
        std::vector<GhostFrame> m_ghostRun;      // the lap being driven
        std::vector<GhostFrame> m_ghostBest;     // the best lap so far
        float m_ghostBestTime = 0.0f;
        float m_ghostSample = 0.0f;
        std::map<std::wstring, float> m_records; // best laps by track and vehicle
        float m_delta = 0.0f;

        // Camera
        int m_cameraMode = CamChase;
        XMFLOAT3 m_camPos{}, m_camTarget{}, m_camFwd{ 0, 0, 1 }, m_camUp{ 0, 1, 0 };
        XMFLOAT3 m_camVel{};
        float m_camYaw = 0.0f;
        float m_fov = 1.1f;
        float m_shake = 0.0f;
        bool m_lookBack = false;
        bool m_cockpitNow = false;       // drawing from inside the vehicle this frame
        float m_titleTime = 0.0f;
        float m_speedBlur = 0.0f;
        float m_impactFlash = 0.0f;

        std::vector<DeferredDraw> m_deferred;
        bool m_shadowPass = false;

        // Particles
        std::vector<Particle> m_particles;
        std::vector<Vertex> m_particleVerts;
        uint32_t m_rng = 0x2545F491u;
        float Rand() { m_rng ^= m_rng << 13; m_rng ^= m_rng >> 17; m_rng ^= m_rng << 5; return (m_rng & 0xFFFFFF) / 16777215.0f; }
        float Rand(float a, float b) { return a + (b - a) * Rand(); }

        // Settings
        int m_units = 0;                 // 0 km/h, 1 mph
        int m_assist = 2;                // stability help: 0 off, 1 light, 2 full
        int m_wheelRotation = 900;       // degrees lock to lock, for the steering wheel you see
        int m_screenSetup = 0;           // 0 full screen, 1 3D glasses (side by side), 2 3D TV (top / bottom)
        int m_volume = 9;                // 0..10
        bool m_showMap = true;
        float m_eyeSeparation = 0.065f;
        float m_convergence = 6.0f;
        int m_settingsItem = 0;
        StereoMode m_stereo = StereoMode::Mono;

        // Per frame
        float m_time = 0.0f, m_dt = 0.016f, m_fps = 60.0f;
        float m_fade = 1.0f;
        LARGE_INTEGER m_lastTick{}, m_freq{};
        XMFLOAT4X4 m_viewProj{}, m_shadowViewProj{}, m_centreViewProj{};
        XMFLOAT3 m_eye{};
        DirectX::XMFLOAT4 m_frustum[6]{};
        struct Light { XMFLOAT3 pos; float radius; XMFLOAT3 color; };
        std::vector<Light> m_lights;
        bool m_shadowsOn = true;

        Input m_input;
        Audio m_audio;
        float m_ffbBump = 0.0f;
        int m_lastGear = 1;
        float m_resetCooldown = 0.0f;
        float m_curbPhase = 0.0f;

        // PC VR headset (GameHeadset.cpp)
        XrHeadset m_xr;
        bool m_xrFrame = false;
        bool m_hudForHeadset = false;
        float m_xrScale = 1.0f;
        UINT m_xrW = 0, m_xrH = 0;
        winrt::com_ptr<ID3D11RenderTargetView>   m_xrHdrRtv, m_xrLdrRtv;
        winrt::com_ptr<ID3D11ShaderResourceView> m_xrHdrSrv, m_xrLdrSrv;
        winrt::com_ptr<ID3D11DepthStencilView>   m_xrDsv;
        winrt::com_ptr<ID3D11ShaderResourceView> m_hudSrv;
        winrt::com_ptr<ID2D1Bitmap1>             m_hudBitmap;
        std::wstring m_headsetNote;
        float m_headsetNoteTime = 0.0f;
        static constexpr UINT HudPixelsW = 1920, HudPixelsH = 1080;
    };
}

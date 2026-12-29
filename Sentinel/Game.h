// XiRo: Sentinel
// A first-person shooter for Xbox Developer Mode and Windows PCs, with VR on a PC headset.
// Xi World at night: XiRo, the city's Sentinel, guards the streets from rogue drones and
// robots that a hijacking signal (the Static) has turned against the city.
//
// Files: GameSetup.cpp (device, targets, quality, models), GameWorld.cpp (the city),
// GameLogic.cpp (frame, input, XiRo's moves), GameCombat.cpp (weapons, enemies, bolts),
// GameModes.cpp (campaign, wave defense, target range), GameRender.cpp (shadows, reflections,
// HDR, bloom), GameActors.cpp (drawing XiRo's weapons and the machines), GameHud.cpp (HUD and menus).
#pragma once

#include "GameAudio.h"
#include "Voice.h"
#include "KeyboardMouse.h"
#include "XrHeadset.h"

namespace Sentinel
{
    using DirectX::XMFLOAT2;
    using DirectX::XMFLOAT3;
    using DirectX::XMFLOAT4;
    using DirectX::XMFLOAT4X4;

    enum class StereoMode { Mono = 0, SideBySide, TopBottom };
    enum class Quality { Auto = 0, Fidelity, Performance };
    enum class Tier { SeriesX, SeriesS, One };

    // Surface types understood by ScenePS.hlsl (material.x).
    enum Surface
    {
        SurfSolid = 0, SurfGround = 1, SurfWater = 2, SurfHologram = 3, SurfSky = 4, SurfEmissive = 5,
        SurfTower = 6, SurfVolume = 7, SurfRobot = 8, SurfDesk = 9, SurfVesh = 10
    };

    enum RobotPart { PartBody = 0, PartLeftArm, PartRightArm, PartLeftLeg, PartRightLeg, PartCount };
    enum class MeshKind { Cube = 0, Sphere, Cylinder, Cone };

    // Xi's Tripo models, dropped into Sentinel/Models as GLB and converted at build time (Models.cpp).
    enum class ModelKind { ArmBlaster = 0, EnergyRifle, Sword, NinjaStar, Drone, Sentry, Crusher, Warden, Relay, Count };

    struct Piece
    {
        XMFLOAT3 pos{ 0, 0, 0 };
        XMFLOAT3 scale{ 1, 1, 1 };
        XMFLOAT3 rot{ 0, 0, 0 };        // pitch, yaw, roll
        XMFLOAT3 color{ 1, 1, 1 };
        float emissive = 0.0f;
        MeshKind mesh = MeshKind::Cube;
        int surface = SurfSolid;
        float spec = 0.3f;
        float shininess = 24.0f;
        float alpha = 1.0f;
        bool castShadow = true;
    };

    // Axis-aligned box the player stands on or walks into (and shots stop at).
    struct Collider
    {
        float x0, x1, z0, z1, bottom, top;
        bool stepUp = false;
    };

    struct TowerInstance
    {
        XMFLOAT4 row0, row1, row2;      // 3x4 world matrix rows
        XMFLOAT4 color;                 // facade rgb, seed
    };

    struct ParticleGpu
    {
        XMFLOAT3 pos;
        float size;
        XMFLOAT3 vel;
        float kind;
        XMFLOAT4 color;
    };

    enum PKind { PGlow = 0, PStreak = 1, PDecal = 2, PSmoke = 3, PLantern = 4 };

    struct Particle
    {
        XMFLOAT3 pos{};
        XMFLOAT3 vel{};
        XMFLOAT4 color{ 1, 1, 1, 1 };
        float size = 0.1f;
        float life = 1.0f;
        float maxLife = 1.0f;
        float gravity = 0.0f;
        float drag = 0.0f;
        int kind = PGlow;
        bool fade = true;
    };

    struct Debris
    {
        XMFLOAT3 pos{}, vel{}, rot{}, spin{}, scale{ 0.3f, 0.1f, 0.3f }, color{ 0.2f, 0.2f, 0.22f };
        float life = 4.0f;
        float emissive = 0.0f;
        int surface = SurfSolid;
        MeshKind mesh = MeshKind::Cube;
    };

    // ---- XiRo's weapons
    enum class Weapon { Blaster = 0, Rifle, Sword, Stars, Count };

    // A shot's light trail, drawn for a moment.
    struct Tracer
    {
        XMFLOAT3 from{}, to{};
        XMFLOAT3 color{ 0.3f, 0.9f, 1.0f };
        float life = 0.08f;
        float width = 0.03f;
    };

    // A thrown ninja star.
    struct Star
    {
        XMFLOAT3 pos{}, vel{};
        float spin = 0.0f;
        float life = 3.0f;
        int target = -1;                // enemy it curves toward
        bool stuck = false;
    };

    // ---- the machines
    enum class EnemyKind { Drone = 0, Sentry, Crusher, Warden };
    enum class EnemyState { Arrive, Move, Aim, Fire, Charge, Slam, Stagger, Dying };

    struct Enemy
    {
        EnemyKind kind = EnemyKind::Drone;
        EnemyState state = EnemyState::Arrive;
        XMFLOAT3 pos{}, vel{}, goal{};
        float yaw = 0.0f;
        float hp = 30.0f, maxHp = 30.0f;
        float timer = 1.0f;
        float phase = 0.0f;             // animation clock
        float hitFlash = 0.0f;
        float charge = 0.0f;            // weapon glow before a shot, 0..1
        int burst = 0;                  // shots left in a burst
        float strafe = 1.0f;            // drones circle one way or the other
        float marked = 0.0f;            // seconds the visor keeps it marked
        bool alive = true;
        // The Warden: its core opens between volleys.
        float coreOpen = 0.0f;
        int bossPhase = 0;
    };

    enum class BoltKind { Bolt, Heavy, Missile };

    // Something the machines fire.
    struct Bolt
    {
        BoltKind kind = BoltKind::Bolt;
        XMFLOAT3 pos{}, vel{}, target{};
        float life = 4.0f;
        float damage = 8.0f;
        float radius = 0.35f;
        bool deflected = false;         // knocked back by the sword: now it hurts the machines
    };

    // Pickups the machines drop.
    struct Pickup
    {
        XMFLOAT3 pos{};
        int kind = 0;                   // 0 energy cells (rifle), 1 repair (health)
        float life = 20.0f;
        float spin = 0.0f;
    };

    // Jammer relays (campaign mission 2) and the target range's holographic targets.
    struct Relay
    {
        XMFLOAT3 pos{};
        float hp = 300.0f;
        float hitFlash = 0.0f;
        bool alive = true;
    };

    struct Target
    {
        XMFLOAT3 pos{}, from{}, to{};
        float t = 0.0f, speed = 0.0f;   // moving targets slide between from and to
        float life = 3.0f;
        float pop = 0.0f;               // 0..1 rising out of the ground
        float hitTime = -1.0f;          // > 0 while it shatters
        int points = 100;
        bool alive = true;
    };

    struct Line
    {
        const wchar_t* speaker;
        const wchar_t* text;
    };

    enum class State { Title, Briefing, Playing, Paused, Result, Credits, Settings };
    enum class Mode { Campaign = 0, Waves, Range };

    struct PostConstants;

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
        void ApplyQuality();
        void CreateDevice();
        void CreateShaders();
        void CreateMeshes();
        void CreateStates();
        void CreateShadowMap();
        void CreateSizeDependentResources();
        void ReleaseSizeDependentResources();
        void CreateRenderTargets();
        void HandleDeviceLost();
        void LoadRobot();
        void LoadSword();
        void UpdateTowerBuffer();
        void BeginGpuTimer();
        void EndGpuTimer();
        void UpdateDynamicResolution();

        // ---- Models.cpp: Xi's Tripo models (optional; placeholder shapes until they arrive)
        void LoadModels();
        bool HasModel(ModelKind kind) const { return m_models[static_cast<int>(kind)].loaded; }
        // Draws a model standing on 'world' origin, scaled so it is 'height' metres tall (or long for weapons).
        void DrawModel(ModelKind kind, DirectX::FXMMATRIX world, float height, float emissive = 0.0f, XMFLOAT3 tint = XMFLOAT3(1, 1, 1));

        // ---- GameWorld.cpp
        void BuildWorld();
        void BuildPlaza();
        void BuildCity();
        void AddProp(Piece const& p, bool transparent = false);
        void AddBox(XMFLOAT3 center, XMFLOAT3 size, XMFLOAT3 color, int surface = SurfSolid, float spec = 0.3f, float emissive = 0.0f, bool collide = true);
        void AddCylinder(XMFLOAT3 center, float radius, float height, XMFLOAT3 color, int surface = SurfSolid, float spec = 0.3f, float emissive = 0.0f, bool collide = true);
        float SupportHeight(XMFLOAT3 p, float radius) const;
        void PushOut(XMFLOAT3& p, float radius) const;
        bool InWater(XMFLOAT3) const { return false; }
        // Ray against the city (ground and boxes): distance to the first hit, or maxDist.
        float RayWorld(XMFLOAT3 from, XMFLOAT3 dir, float maxDist) const;
        bool LineOfSight(XMFLOAT3 a, XMFLOAT3 b) const;

        // ---- GameLogic.cpp
        void HandleInput(float dt);
        void UpdatePlayer(float dt);
        void UpdateCamera(float dt);
        void SuperJump();
        void ToggleFlight();
        void ToggleBike();
        void LeaveMoves();
        void UpdateThrusters(float dt);
        void StartDodge();
        void DamagePlayer(float amount, XMFLOAT3 from);
        void Sparks(XMFLOAT3 pos, XMFLOAT3 color, int count, float power);
        void Shards(XMFLOAT3 pos, int count, float power, XMFLOAT3 color);
        void Shockwave(XMFLOAT3 pos, float radius, XMFLOAT3 color);
        void Explosion(XMFLOAT3 pos, float size);
        void UpdateEffects(float dt);
        float WorldScale() const { return 1.0f; }

        // Settings shared by the title screen and the pause menu (GameLogic.cpp).
        int  SettingsCount() const;
        void SettingLabel(int item, wchar_t* out, size_t size) const;
        void AdjustSetting(int item, int dir);
        void ChooseOutputSize(UINT windowW, UINT windowH, UINT& outW, UINT& outH);

        // ---- GameCombat.cpp
        void UpdateWeapons(float dt);
        void Fire();
        void FireHitscan(float damage, float spread, XMFLOAT3 color, float width);
        void ThrowStar();
        void Slash();
        void SlashHit();
        void Reload();
        void SelectWeapon(Weapon w, bool announce);
        void NextWeapon(int dir);
        void VisorPulse();
        XMFLOAT3 AimDirection() const;          // where a shot goes (head in the headset, else the camera), with aim assist
        XMFLOAT3 MuzzlePosition() const;
        // Nearest enemy hit along a ray: index, distance and whether it was a weak spot.
        int  RayEnemies(XMFLOAT3 from, XMFLOAT3 dir, float maxDist, float& dist, bool& weak) const;
        int  RayTargets(XMFLOAT3 from, XMFLOAT3 dir, float maxDist, float& dist) const;
        int  RayRelays(XMFLOAT3 from, XMFLOAT3 dir, float maxDist, float& dist) const;
        void DamageEnemy(int index, float amount, XMFLOAT3 at, bool weak);
        void KillEnemy(int index);
        void SpawnEnemy(EnemyKind kind, XMFLOAT3 pos);
        void UpdateEnemies(float dt);
        void UpdateWarden(Enemy& e, float dt);
        void EnemyFire(Enemy& e, BoltKind kind, XMFLOAT3 target);
        void UpdateBolts(float dt);
        void UpdateStars(float dt);
        void UpdatePickups(float dt);
        void UpdateTargets(float dt);
        int  AliveEnemies() const;
        XMFLOAT3 EnemyCentre(Enemy const& e) const;
        float EnemyRadius(Enemy const& e) const;

        // ---- GameModes.cpp
        void StartMode(Mode mode, int mission);
        void BeginPlay();
        void UpdateMode(float dt);
        void UpdateCampaign(float dt);
        void UpdateWaves(float dt);
        void UpdateRange(float dt);
        void StartWave(int wave);
        void SpawnFromEdge(EnemyKind kind);
        void SpawnTarget();
        void FinishMode(bool success, const wchar_t* title, const wchar_t* detail);
        void Say(const wchar_t* speaker, const wchar_t* text, float seconds = 0.0f);
        void SetObjective(const wchar_t* text);
        void SaveProgress();
        void LoadProgress();
        void ResetEncounter();
        void Respawn();
        const wchar_t* ModeName() const;
        const wchar_t* MissionName(int mission) const;
        Line const* BriefingLines(int& count) const;

        // ---- GameVoice.cpp
        void UpdateVoice(float dt);
        void RunVoiceCommand(VoiceCmd command);
        void Reply(std::wstring const& text);
        const wchar_t* HintText() const;
        void DrawVoicePanel(float w, float h);
        void SpeakLines();                       // the story is voiced, so it needs no subtitles

        // ---- GameRender.cpp
        void SetFrameConstants(DirectX::FXMMATRIX viewProj, XMFLOAT3 eye, bool reflection);
        void DrawScene(bool shadowPass, bool reflectionPass);
        void DrawOpaque(bool shadowPass, bool reflectionPass);
        void DrawTransparent();
        void DrawParticles();
        void DrawRain();
        void DrawRobot(bool shadowPass, bool firstPerson = false);
        void DrawBike(bool shadowPass);
        void DrawArms();
        void DrawBent(int part, DirectX::FXMMATRIX upper, DirectX::CXMMATRIX lower, float jointY, float band, bool bendAbove, float veil,
                      float clipAboveY = 0.0f);
        void DrawPiece(Piece const& p, DirectX::FXMMATRIX parent, float extraEmissive = 0.0f);
        void DrawMesh(MeshKind mesh, DirectX::FXMMATRIX world, XMFLOAT3 color, float emissive, int surface,
                      float spec = 0.3f, float shininess = 24.0f, float alpha = 1.0f, XMFLOAT4 extra = XMFLOAT4(0, 0, 0, 0));
        void DrawRaw(ID3D11Buffer* vb, ID3D11Buffer* ib, DXGI_FORMAT fmt, UINT start, UINT count,
                     DirectX::FXMMATRIX world, XMFLOAT3 color, float emissive, int surface,
                     float spec, float shininess, float alpha, XMFLOAT4 extra, ID3D11ShaderResourceView* tex);
        void DrawLine(XMFLOAT3 a, XMFLOAT3 b, float width, XMFLOAT3 color, float emissive);
        void DrawEye(D3D11_VIEWPORT const& vp, float eye, float aspect);
        void DrawEyeWith(D3D11_VIEWPORT const& vp, DirectX::FXMMATRIX view, DirectX::CXMMATRIX proj, XMFLOAT3 eyePos);
        void RenderShadows();
        void RenderReflection();
        void RenderReflectionWith(DirectX::FXMMATRIX view, DirectX::CXMMATRIX proj, XMFLOAT3 eyePos);
        void RenderPost();
        void BeginPost();
        void PostPass(ID3D11RenderTargetView* target, UINT w, UINT h, ID3D11ShaderResourceView* src, PostConstants const& pc, ID3D11PixelShader* ps);
        void RenderBloom(ID3D11ShaderResourceView* src, float srcTexW, float srcTexH, float uvx, float uvy);

        // ---- GameActors.cpp: the machines, XiRo's weapons, shots and targets
        void DrawEnemies(bool shadowPass);
        void DrawEnemy(Enemy const& e, bool shadowPass);
        void DrawDrone(Enemy const& e, DirectX::FXMMATRIX at, bool shadowPass);
        void DrawSentry(Enemy const& e, DirectX::FXMMATRIX at, bool shadowPass);
        void DrawCrusher(Enemy const& e, DirectX::FXMMATRIX at, bool shadowPass);
        void DrawWarden(Enemy const& e, DirectX::FXMMATRIX at, bool shadowPass);
        void DrawRelays(bool shadowPass);
        void DrawWeapon(Weapon w, DirectX::FXMMATRIX grip, float glow);   // grip: +Z points down the barrel
        void DrawStarShape(DirectX::FXMMATRIX at, float glow);
        void DrawShots();                        // tracers, bolts, stars, pickups, targets (see-through pass)
        void GatherLights();

        // ---- GameHeadset.cpp: VR headset on a Windows PC (OpenXR)
        std::wstring SetHeadset(bool on);
        std::wstring RecenterHeadset();
        // Hand controllers and the gun stock in the PC headset (0.2, GameGun.cpp).
        bool XrHandsInPlay() const;
        void UpdateXrHands(float dt);
        void DrawXrHands();
        bool SwordSweep(XMFLOAT3 hilt, XMFLOAT3 tip, XMFLOAT3 velocity);
        std::wstring CalibrateGunAim();
        std::wstring SwapGunHand();
        void LoadGun();
        void SaveGun();
        void CreateHeadsetTargets();
        void ReleaseHeadsetTargets();
        void RenderHeadset();
        void DrawHeadsetHud();
        void UpdateHeadLook();
        DirectX::XMMATRIX ViewMatrix(float eyeOffset) const;
        DirectX::XMMATRIX ProjMatrix(float aspect, float eyeOffset) const;

        // ---- GameHud.cpp
        void DrawHud();
        void DrawHudPanel(float w, float h, float eyeShift);
        void DrawPlayingHud(float w, float h, float eyeShift);
        void DrawTitle(float w, float h);
        void DrawBriefing(float w, float h);
        void DrawPause(float w, float h);
        void DrawResult(float w, float h);
        void DrawCredits(float w, float h);
        void DrawSettings(float w, float h);
        void DrawBar(float x, float y, float w, float h, float value, ID2D1Brush* fill);
        void Text(const wchar_t* s, IDWriteTextFormat* fmt, float x, float y, float w, float h, ID2D1Brush* brush);
        bool ProjectToScreen(XMFLOAT3 p, float& sx, float& sy) const;

        // ---------------------------------------------------------------- state
        winrt::Windows::UI::Core::CoreWindow m_window{ nullptr };

        // Device
        winrt::com_ptr<ID3D11Device>           m_device;
        winrt::com_ptr<ID3D11DeviceContext>    m_context;
        winrt::com_ptr<IDXGISwapChain1>        m_swapChain;
        winrt::com_ptr<ID3D11RenderTargetView> m_backRtv;
        D3D_FEATURE_LEVEL m_featureLevel = D3D_FEATURE_LEVEL_10_0;

        winrt::com_ptr<ID3D11Texture2D>          m_hdrTex;
        winrt::com_ptr<ID3D11RenderTargetView>   m_hdrRtv;
        winrt::com_ptr<ID3D11ShaderResourceView> m_hdrSrv;
        winrt::com_ptr<ID3D11DepthStencilView>   m_depthDsv;
        winrt::com_ptr<ID3D11ShaderResourceView> m_depthSrv;
        winrt::com_ptr<ID3D11RenderTargetView>   m_aoRtv, m_ldrRtv;
        winrt::com_ptr<ID3D11ShaderResourceView> m_aoSrv, m_ldrSrv;
        UINT m_aoW = 1, m_aoH = 1;
        winrt::com_ptr<ID3D11RenderTargetView>   m_reflRtv;
        winrt::com_ptr<ID3D11ShaderResourceView> m_reflSrv;
        winrt::com_ptr<ID3D11DepthStencilView>   m_reflDsv;
        UINT m_reflW = 1, m_reflH = 1;
        winrt::com_ptr<ID3D11RenderTargetView>   m_bloomRtv[4];
        winrt::com_ptr<ID3D11ShaderResourceView> m_bloomSrv[4];
        UINT m_bloomW[2]{}, m_bloomH[2]{};
        winrt::com_ptr<ID3D11DepthStencilView>   m_shadowDsv;
        winrt::com_ptr<ID3D11ShaderResourceView> m_shadowSrv;
        UINT m_shadowSize = 2048;

        winrt::com_ptr<ID3D11VertexShader> m_sceneVS, m_sceneInstVS, m_particleVS, m_rainVS, m_postVS;
        winrt::com_ptr<ID3D11PixelShader>  m_scenePS, m_particlePS, m_rainPS, m_bloomPS, m_compositePS, m_aoPS, m_fxaaPS, m_xrCopyPS;
        winrt::com_ptr<ID3D11InputLayout>  m_sceneLayout, m_instLayout, m_particleLayout;
        winrt::com_ptr<ID3D11Buffer> m_frameCB, m_objectCB, m_postCB, m_bendCB;
        winrt::com_ptr<ID3D11VertexShader> m_sceneBendVS;
        winrt::com_ptr<ID3D11BlendState> m_alphaBlend, m_addBlend;
        winrt::com_ptr<ID3D11DepthStencilState> m_depthReadOnly, m_depthOff;
        winrt::com_ptr<ID3D11RasterizerState> m_rasterNoCull, m_rasterShadow;
        winrt::com_ptr<ID3D11SamplerState> m_linearWrap, m_linearClamp, m_shadowCmp;
        winrt::com_ptr<ID3D11ShaderResourceView> m_whiteTex;

        struct Mesh { winrt::com_ptr<ID3D11Buffer> vb, ib; UINT count = 0; };
        Mesh m_meshes[4];
        winrt::com_ptr<ID3D11Buffer> m_towerBuffer;
        winrt::com_ptr<ID3D11Buffer> m_particleBuffer;
        UINT m_particleCapacity = 8192;

        // XiRo and his sword (from Xi's XiRo.glb and the white sword robot)
        winrt::com_ptr<ID3D11Buffer> m_robotVB, m_robotIB, m_swordVB, m_swordIB;
        winrt::com_ptr<ID3D11ShaderResourceView> m_robotTex;
        struct Range { UINT start = 0, count = 0; };
        Range m_robotParts[PartCount];
        Range m_swordParts[2];
        XMFLOAT3 m_pivots[PartCount]{};
        XMFLOAT3 m_hands[2]{};
        bool m_robotLoaded = false;
        bool m_swordLoaded = false;

        // Xi's Tripo models (Models.cpp)
        struct Model
        {
            winrt::com_ptr<ID3D11Buffer> vb, ib;
            winrt::com_ptr<ID3D11ShaderResourceView> tex;
            UINT count = 0;
            XMFLOAT3 lo{}, hi{};
            bool loaded = false;
        };
        Model m_models[static_cast<int>(ModelKind::Count)];
        int m_modelCount = 0;

        struct Timer { winrt::com_ptr<ID3D11Query> disjoint, begin, end; bool pending = false; };
        Timer m_timers[4];
        int m_timerIndex = 0;
        float m_gpuMs = 8.0f;
        float m_renderScale = 1.0f;
        float m_minScale = 0.7f, m_maxScale = 1.0f;
        int m_scaleCalm = 0;

        winrt::com_ptr<ID2D1Factory1>        m_d2dFactory;
        winrt::com_ptr<ID2D1Device>          m_d2dDevice;
        winrt::com_ptr<ID2D1DeviceContext>   m_d2d;
        winrt::com_ptr<ID2D1Bitmap1>         m_d2dTarget;
        winrt::com_ptr<IDWriteFactory>       m_dw;
        winrt::com_ptr<IDWriteTextFormat>    m_fontHuge, m_fontTitle, m_fontText, m_fontSmall, m_fontCentre;
        winrt::com_ptr<ID2D1SolidColorBrush> m_brushText, m_brushCyan, m_brushGold, m_brushPanel, m_brushRed, m_brushDim, m_brushGreen, m_brushBlack;

        UINT m_width = 1, m_height = 1;
        UINT m_maxW = 1, m_maxH = 1;
        UINT m_renderW = 1, m_renderH = 1;

        Tier m_tier = Tier::SeriesS;
        Quality m_quality = Quality::Auto;
        int m_rainCount = 14000;
        bool m_reflections = true;
        const wchar_t* m_deviceName = L"";

        // World
        std::vector<Piece> m_props;
        std::vector<Piece> m_glass;
        std::vector<Collider> m_colliders;
        std::vector<TowerInstance> m_towers;
        std::vector<XMFLOAT3> m_spawns;          // street mouths where the machines come in
        std::vector<XMFLOAT3> m_relaySpots;      // jammer relay sites (mission 2)
        std::vector<XMFLOAT3> m_lamps;           // street lamps (lights near the camera)
        bool m_towersDirty = true;
        XMFLOAT3 m_spire{ 0.0f, 0.0f, 0.0f };    // the Sentinel spire in the plaza
        uint32_t m_rng = 0x2545F491u;
        float Rand() { m_rng ^= m_rng << 13; m_rng ^= m_rng >> 17; m_rng ^= m_rng << 5; return (m_rng & 0xFFFFFF) / 16777215.0f; }
        float Rand(float a, float b) { return a + (b - a) * Rand(); }

        // Actors
        std::vector<Enemy> m_enemies;
        std::vector<Bolt> m_bolts;
        std::vector<Tracer> m_tracers;
        std::vector<Star> m_stars;
        std::vector<Pickup> m_pickups;
        std::vector<Relay> m_relays;
        std::vector<Target> m_targets;
        std::vector<Particle> m_particles;
        std::vector<Debris> m_debris;
        std::vector<ParticleGpu> m_gpuParticles;

        // Player (XiRo). Feet position; yaw 0 faces -Z.
        XMFLOAT3 m_pos{ 0, 0, 0 };
        XMFLOAT3 m_vel{ 0, 0, 0 };
        XMFLOAT3 m_checkpoint{ 0, 0, 0 };
        float m_checkpointYaw = 0.0f;
        bool  m_grounded = true;
        float m_yaw = 0.0f, m_pitch = 0.0f;
        float m_health = 100.0f;
        float m_hurtTime = 10.0f;
        float m_damageFlash = 0.0f;
        float m_hurtYaw = 0.0f;                  // which way the last hit came from (HUD arrow)
        float m_hurtShow = 0.0f;
        float m_walkPhase = 0.0f;
        float m_moveAmount = 0.0f;
        float m_slash = -1.0f;
        int   m_slashSide = 0;
        bool  m_slashHit = false;
        float m_dodge = -1.0f;
        XMFLOAT3 m_dodgeDir{ 0, 0, 0 };
        bool  m_thirdPerson = false;
        float m_camBlend = 0.0f;
        XMFLOAT3 m_camPos{}, m_camFwd{ 0, 0, -1 };
        float m_shake = 0.0f;
        float m_lastJumpPress = -10.0f;
        bool  m_superUsed = false;
        bool  m_softLanding = false;
        float m_thrust = 0.0f;
        float m_thrustPuff = 0.0f;
        bool  m_flying = false;
        bool  m_onBike = false;
        float m_bikeYaw = 0.0f;
        float m_bikeLean = 0.0f;
        float m_bikeWheel = 0.0f;
        float m_respawnTimer = 0.0f;

        // Weapons
        Weapon m_weapon = Weapon::Rifle;
        float m_fireCooldown = 0.0f;
        bool  m_fireHeld = false;
        float m_heat = 0.0f;                     // arm blaster, 0..1
        bool  m_overheated = false;
        int   m_clip = 36, m_cells = 144;        // energy rifle
        static constexpr int ClipSize = 36, MaxCells = 288;
        float m_reload = -1.0f;                  // 0..1 while reloading
        int   m_starCount = 10;
        static constexpr int MaxStars = 10;
        float m_starRegen = 0.0f;
        float m_recoil = 0.0f;                   // kicks the weapon back after a shot
        float m_muzzle = 0.0f;                   // muzzle flash
        float m_aim = 0.0f;                      // 0 hip .. 1 aiming down the sights (LT)
        bool  m_aimHeld = false;
        float m_spread = 0.0f;                   // extra spread from firing, cools down
        float m_hitMarker = 0.0f;
        bool  m_hitWeak = false;
        float m_weaponSwap = 0.0f;               // 1 -> 0 as a new weapon comes up
        XMFLOAT3 m_gunMuzzle{};                  // first person: the barrel's end as last drawn
        bool  m_gunMuzzleOk = false;
        float m_visor = 0.0f;                    // visor pulse seconds left (marks the machines)
        float m_visorCooldown = 0.0f;
        bool  m_aimAssist = true;

        // Effects shared with the renderer and post (kept from Lantern's look)
        float m_foresightLook = 0.0f;
        float m_veil = 0.0f;
        float m_overclockLook = 0.0f;            // gold grade when a boss falls
        float m_scan = 0.0f;                     // visor tint while the pulse runs
        float m_lightning = 0.0f;
        float m_nextLightning = 9.0f;
        float m_wetness = 0.75f;
        float m_skyClear = 0.0f;
        float m_latticeOpen = 0.0f;

        // Modes
        State m_state = State::Title;
        Mode  m_playMode = Mode::Campaign;       // the mode being played (m_mode is the 3D screen setup)
        int   m_mission = 0;                     // campaign mission 0..2
        int   m_step = 0;
        float m_stepTime = 0.0f;
        bool  m_stepEntered = false;
        int   m_unlocked = 0;                    // missions open
        int   m_wave = 0;
        float m_waveBreak = 0.0f;                // seconds until the next wave
        int   m_waveToSpawn = 0;                 // machines still to come this wave
        float m_spawnTimer = 0.0f;
        int   m_bestWave = 0;
        int   m_score = 0;
        int   m_bestRange = 0;
        float m_rangeTime = 0.0f;
        float m_targetTimer = 0.0f;
        int   m_combo = 0;
        float m_comboTime = 0.0f;
        int   m_shotsFired = 0, m_shotsHit = 0;
        int   m_kills = 0;
        const wchar_t* m_objective = L"";
        float m_objectiveFlash = 0.0f;
        XMFLOAT3 m_marker{};                     // where the objective is (HUD marker)
        bool  m_hasMarker = false;
        struct Spoken { const wchar_t* speaker; const wchar_t* text; float time; };
        std::vector<Spoken> m_lines;
        float m_lineTime = 0.0f;
        int   m_menu = 0;
        int   m_titleMode = 0;                   // title menu: which mode / mission is picked
        float m_titleTime = 0.0f;
        float m_fade = 1.0f;
        float m_fadeTarget = 0.0f;
        bool  m_resultSuccess = false;
        const wchar_t* m_resultTitle = L"";
        std::wstring m_resultDetail;
        float m_resultTime = 0.0f;
        float m_creditsTime = 0.0f;
        bool  m_newBest = false;

        int  m_outputRes = 0;
        UINT m_displayW = 0, m_displayH = 0;
        float m_hudScale = 1.0f;

        // Settings and accessibility
        int   m_settingsItem = 0;
        State m_settingsFrom = State::Title;
        bool  m_subtitleLarge = false;
        int   m_subtitles = 0;                   // 0 off (voices only, the default), 1 on, 2 large
        bool  m_invertY = false;
        float m_lookSpeed = 1.0f;
        KeyboardMouse m_keys;
        bool  m_reduceFlashes = false;
        bool  m_controllerLost = false;
        bool  m_hadController = false;
        winrt::com_ptr<IDWriteTextFormat> m_fontSubtitleLarge;

        // Output
        StereoMode m_mode = StereoMode::Mono;
        int   m_screenSetup = 0;                 // 0 full screen, 1 3D glasses, 2 3D TV side-by-side, 3 3D TV top/bottom
        float m_eyeSeparation = 0.065f;
        float m_convergence = 4.0f;
        bool  m_showHud = true;
        bool  m_hasController = false;
        float m_time = 0.0f;
        float m_worldTime = 0.0f;
        float m_fps = 60.0f;
        float m_dt = 0.016f;
        float m_fovY = 1.31f;                    // narrows when aiming down the sights

        XMFLOAT4X4 m_viewProj{};
        XMFLOAT4X4 m_centreViewProj{};
        XMFLOAT4X4 m_shadowViewProj{};
        XMFLOAT3 m_eye{};
        struct PointLight { XMFLOAT3 pos; float radius; XMFLOAT3 color; };
        std::vector<PointLight> m_lights;

        GameAudio m_audio;

        // VR headset on a PC (GameHeadset.cpp)
        XrHeadset m_xr;
        bool  m_xrFrame = false;
        bool  m_xrLook = false;
        bool  m_hudForHeadset = false;
        float m_headYaw = 0.0f, m_headPitch = 0.0f;
        float m_viewYaw = 0.0f;
        float m_xrScale = 1.0f;
        UINT  m_xrW = 0, m_xrH = 0;
        winrt::com_ptr<ID3D11RenderTargetView>   m_xrHdrRtv, m_xrLdrRtv;
        winrt::com_ptr<ID3D11ShaderResourceView> m_xrHdrSrv, m_xrLdrSrv;
        winrt::com_ptr<ID3D11DepthStencilView>   m_xrDsv;
        winrt::com_ptr<ID3D11ShaderResourceView> m_hudSrv;
        winrt::com_ptr<ID2D1Bitmap1>             m_hudBitmap;
        XMFLOAT4X4 m_xrBase{};
        bool  m_xrBaseOk = false;                // m_xrBase is from a real headset frame
        // Hand controllers and the gun stock (0.2)
        XiXr::GunSetup m_gunSetup;
        bool  m_gunLoaded = false;
        bool  m_gunAimOk = false;                // shots and stars go along the gun, not the head
        XMFLOAT3 m_gunFrom{}, m_gunDir{ 0, 0, -1 };
        bool  m_twoHanded = false;               // the front hand holds the stock
        bool  m_handOn[2]{};
        XMFLOAT4X4 m_handWorld[2]{};
        XMFLOAT3 m_handVel[2]{};
        bool  m_xrSnapReady = true;
        float m_swordCooldown = 0.0f;
        bool  m_swingSound = false;
        bool  m_bladeOk = false;
        XMFLOAT3 m_bladeHilt{}, m_bladeTip{};
        bool  m_starHeld = false;
        int   m_shotsSeen = 0;
        XMFLOAT4X4 m_xrHudViewProj{};
        static constexpr UINT HudPixelsW = 1920, HudPixelsH = 1080;

        // Talking to XiRo (GameVoice.cpp)
        Voice m_voice;
        bool  m_voiceReplies = true;
        bool  m_voiceNoticeShown = false;
        std::wstring m_voiceHeard, m_voiceReply;
        float m_voiceShow = 0.0f;
        const wchar_t* m_spokenLine = nullptr;
        bool  m_voiceFire = false;               // "fire" held by voice for a moment
        float m_voiceFireTime = 0.0f;

        LARGE_INTEGER m_lastTick{}, m_freq{};
        winrt::Windows::Gaming::Input::GamepadButtons m_prevButtons{};
        winrt::Windows::Gaming::Input::GamepadReading m_pad{};
        winrt::Windows::Gaming::Input::GamepadButtons m_pressed{};
        bool m_ltPressed = false, m_rtPressed = false;
        double m_prevLT = 0.0, m_prevRT = 0.0;
        float m_prevLX = 0.0f, m_prevLY = 0.0f;
    };
}

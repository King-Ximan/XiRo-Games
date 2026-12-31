// XiRo: Lantern Over Victoria
// A first-person, story-led action game for Xbox Developer Mode. XiRo stands inside the
// holographic Command Table: the desk projects Victoria Harbour in the rain as a giant hologram
// city, and the Vesh open the sky from the projector pod above it.
//
// Files: GameSetup.cpp (device, targets, quality), GameWorld.cpp (the desk and the city),
// GameLogic.cpp (player, abilities, enemies), GameStory.cpp (chapters, scenes, dialogue),
// GameRender.cpp (shadows, reflections, HDR, bloom), GameHud.cpp (HUD and menus).
#pragma once

#include "GameAudio.h"
#include "Voice.h"
#include "KeyboardMouse.h"
#include "XrHeadset.h"

namespace Lantern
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
    // 1.9: XiRo's skeleton (GameRig.cpp), the same order as tools\rig_xiro.py and XiWorld 1.42.
    enum RigBone
    {
        BonePelvis = 0, BoneTorso, BoneUpperArmL, BoneForearmL, BoneUpperArmR, BoneForearmR,
        BoneThighL, BoneShinL, BoneThighR, BoneShinR,
        BoneHandL, BoneHandR, BoneFootL, BoneFootR, BoneToesL, BoneToesR,
        BoneFingers,                                   // + side * 15 + finger * 3 + segment (finger 0 is the thumb)
        RigBoneCount = BoneFingers + 30
    };
    // Hands and feet, [0] left, [1] right: curl 1 = fist, 0 = as modelled, -1 = straight fingers; wrist > 0 bends
    // toward the palm; ankle > 0 points the toes down; toe < 0 bends them up.
    struct HandFootPose
    {
        float curl[2]{}, thumb[2]{}, wrist[2]{}, ankle[2]{}, toe[2]{};
    };
    enum class MeshKind { Cube = 0, Sphere, Cylinder, Cone };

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

    // Axis-aligned box the player stands on or walks into.
    struct Collider
    {
        float x0, x1, z0, z1, bottom, top;
        bool stepUp = false;            // hologram plate edges: walk up onto them
    };

    struct Anchor
    {
        XMFLOAT3 pos;
        int area = 0;                   // 0 harbour, 1 central, 2 peak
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

    enum PKind { PGlow = 0, PStreak = 1, PDecal = 2, PLarva = 3, PLantern = 4 };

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
        bool ground = false;            // stops on the ground (ichor drops) and leaves a pool
    };

    struct Debris
    {
        XMFLOAT3 pos{}, vel{}, rot{}, spin{}, scale{ 0.3f, 0.1f, 0.3f }, color{ 0.2f, 0.15f, 0.1f };
        float life = 4.0f;
        float emissive = 0.0f;
        int surface = SurfVesh;
        MeshKind mesh = MeshKind::Sphere;
    };

    enum class ProjKind { Acid, Lance, Orb, Gel };

    struct Projectile
    {
        ProjKind kind = ProjKind::Acid;
        XMFLOAT3 pos{}, vel{}, target{};
        float life = 4.0f;
        float delay = 0.0f;             // lances: telegraph time before they fall
        float damage = 10.0f;
        float radius = 0.6f;
    };

    struct Hazard
    {
        XMFLOAT3 pos{};
        float radius = 1.5f;
        float life = 5.0f;
        float dps = 12.0f;
        XMFLOAT3 color{ 0.6f, 1.0f, 0.2f };
    };

    enum class DroneState { Hanging, Idle, Chase, Windup, Lunge, SpitWindup, Recover };

    struct Drone
    {
        XMFLOAT3 pos{}, vel{}, home{};
        XMFLOAT3 lungeTarget{};
        DroneState state = DroneState::Idle;
        float hp = 3.0f;
        float timer = 1.0f;
        float phase = 0.0f;
        float hitFlash = 0.0f;
        float cableTop = 0.0f;          // hanging drones dangle from a cable up to here
        bool alive = true;
        bool nextIsSpit = false;
    };

    struct Walker
    {
        XMFLOAT3 pos{};
        float yaw = 0.0f;
        float speed = 0.8f;
        float phase = 0.0f;
        float kneel = 0.0f;
        bool freed = false;
        bool hostsDrone = false;
    };

    struct Pylon
    {
        XMFLOAT3 pos{};
        int freq = 0;                   // 0..3, the order to strike them in
        bool locked = false;
        float pulse = 0.0f;
        float clench = 0.0f;
    };

    struct Cantor
    {
        XMFLOAT3 pos{};
        float yaw = 0.0f;
        float hp = 14.0f;
        int state = 0;                  // 0 dropping, 1 stalk, 2 slam windup, 3 gel windup, 4 gel jet, 5 recover
        float timer = 0.0f;
        float open = 0.0f;              // face petals 0 closed .. 1 open
        float hitFlash = 0.0f;
        float y = 40.0f;
        bool active = false;
        bool alive = false;
    };

    struct Mirror
    {
        float angle = 0.0f;
        bool alive = true;
        float respawn = 0.0f;
        float fire = 2.0f;
        float hitFlash = 0.0f;
    };

    struct Omen
    {
        int phase = 0;                  // 0 intro, 1 lances, 2 mirror chorus, 3 overclock, 4 dying, 5 dead
        float timer = 0.0f;
        int lances = 0;
        float handDown = 0.0f;          // > 0 while a hand rests on the spire
        XMFLOAT3 handPos{};
        int handHits = 0;
        int trueIndex = 0;
        int trueHits = 0;
        float meter = 0.0f;             // Overclock charge, 0..1
        bool overclocked = false;
        int heartHits = 0;
        float grabTimer = 8.0f;
        float grabWindup = 0.0f;
        bool grabbing = false;
        int mash = 0;
        float shell = 1.0f;             // 1 intact .. 0 peeled away
        float hitFlash = 0.0f;
        float deathTime = 0.0f;
        float height = 22.0f;
        Mirror mirrors[5];
    };

    struct Clue
    {
        XMFLOAT3 pos{};
        const wchar_t* name = L"";
        const wchar_t* finding = L"";
        float progress = 0.0f;
        bool found = false;
        int chapter = 0;
    };

    struct Line
    {
        const wchar_t* speaker;
        const wchar_t* text;
    };

    enum class State { Title, Playing, Interlude, Paused, Choice, Ending, Credits, Settings };

    // Jobs XiRo carries out on his own after a voice command (GameVoice.cpp).
    enum class AutoTask { None, Guide, Fight, Scan };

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

        // ---- GameWorld.cpp
        void BuildWorld();
        void BuildDesk();
        void BuildCity();
        void BuildHarbour();
        void BuildCentral();
        void BuildPeak();
        void AddProp(Piece const& p, bool transparent = false);
        void AddBox(XMFLOAT3 center, XMFLOAT3 size, XMFLOAT3 color, int surface = SurfSolid, float spec = 0.3f, float emissive = 0.0f, bool collide = true);
        void AddCylinder(XMFLOAT3 center, float radius, float height, XMFLOAT3 color, int surface = SurfSolid, float spec = 0.3f, float emissive = 0.0f, bool collide = true);
        float SupportHeight(XMFLOAT3 p, float radius) const;
        void PushOut(XMFLOAT3& p, float radius) const;
        bool InWater(XMFLOAT3 p) const;

        // ---- GameLogic.cpp
        void HandleInput(float dt);
        void UpdatePlayer(float dt);
        void UpdateCamera(float dt);
        void UpdateAbilities(float dt);
        void UpdateDrones(float dt);
        void UpdateWalkers(float dt);
        void UpdatePylons(float dt);
        void UpdateCantor(float dt);
        void UpdateOmen(float dt);
        void UpdateProjectiles(float dt);
        void UpdateEffects(float dt);
        void Slash();
        void SlashHit();
        void StartGrapple();
        void SuperJump();
        void Kick();
        void ToggleFlight();
        void ToggleBike();
        void LeaveMoves();                       // off the bike, out of the sky (respawn, cutscenes, grapple)
        void UpdateThrusters(float dt);
        void StartDodge();
        void DamagePlayer(float amount, XMFLOAT3 from);
        void KillDrone(int index, bool takedown);
        void SpawnDrone(XMFLOAT3 pos, bool hanging);
        void Ichor(XMFLOAT3 pos, int count, float power, bool pool);
        void Sparks(XMFLOAT3 pos, XMFLOAT3 color, int count, float power);
        void ShellShards(XMFLOAT3 pos, int count, float power, XMFLOAT3 color);
        void Shockwave(XMFLOAT3 pos, float radius, XMFLOAT3 color);
        int  FindAnchor() const;
        int  FindClue() const;
        bool InView(XMFLOAT3 p, float maxDist, float minDot) const;
        XMFLOAT3 HandPosition() const;
        float WorldScale() const;

        // Settings shared by the title screen and the pause menu (GameLogic.cpp).
        int  SettingsCount() const;
        void SettingLabel(int item, wchar_t* out, size_t size) const;
        void AdjustSetting(int item, int dir);
        void ChooseOutputSize(UINT windowW, UINT windowH, UINT& outW, UINT& outH);

        // ---- GameStory.cpp
        void StartChapter(int chapter);
        void UpdateStory(float dt);
        void Say(const wchar_t* speaker, const wchar_t* text, float seconds = 0.0f);
        void SayLines(Line const* lines, int count);
        void SetObjective(const wchar_t* text);
        void StartInterlude(int which);
        void UpdateInterlude(float dt);
        void FinishChapter();
        void StartEnding(int choice);
        void UpdateEnding(float dt);
        void SaveProgress();
        void LoadProgress();
        void ResetEncounter();
        void Respawn();

        // ---- GameVoice.cpp
        void UpdateVoice(float dt);
        void RunVoiceCommand(VoiceCmd command);
        void UpdateAutopilot(float dt);
        void StartAuto(AutoTask task);
        void Reply(std::wstring const& text);
        const wchar_t* HintText() const;
        bool GuideTarget(XMFLOAT3& target, float& stopDist, int& kind) const;
        bool FightTarget(XMFLOAT3& target, float& reach, bool& strikeNow) const;
        int  AutoAnchor(XMFLOAT3 target) const;
        void SteerTo(XMFLOAT3 target, float dt);
        void DrawVoicePanel(float w, float h);
        void SpeakStory();                       // voices the dialogue, so the story needs no subtitles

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
        // One part of XiRo that bends at a joint: 'upper' moves the part, 'lower' the side past the joint.
        void DrawBent(int part, DirectX::FXMMATRIX upper, DirectX::CXMMATRIX lower, float jointY, float band, bool bendAbove, float veil,
                      float clipAboveY = 0.0f);
        // ---- GameRig.cpp (1.9): XiRo's hands, fingers and feet
        const uint8_t* ReadRig(const uint8_t* at, const uint8_t* end, uint32_t vertexCount);
        void BuildRobotSkin(const uint8_t* vertices, uint32_t vertexCount, std::vector<uint32_t> const& indices, const uint8_t* rig);
        DirectX::XMMATRIX RigLower(int bone, DirectX::FXMMATRIX upper, float angle, float fallbackY) const;
        void RigHandsFeet(HandFootPose const& p, DirectX::XMMATRIX* bones) const;
        DirectX::XMMATRIX RigGripRight(DirectX::XMMATRIX const* bones) const;
        void DrawSkinned(DirectX::XMMATRIX const* bones, unsigned partMask, float veil, float clipAboveY = 0.0f);
        void DrawPiece(Piece const& p, DirectX::FXMMATRIX parent, float extraEmissive = 0.0f);
        void DrawMesh(MeshKind mesh, DirectX::FXMMATRIX world, XMFLOAT3 color, float emissive, int surface,
                      float spec = 0.3f, float shininess = 24.0f, float alpha = 1.0f, XMFLOAT4 extra = XMFLOAT4(0, 0, 0, 0));
        void DrawRaw(ID3D11Buffer* vb, ID3D11Buffer* ib, DXGI_FORMAT fmt, UINT start, UINT count,
                     DirectX::FXMMATRIX world, XMFLOAT3 color, float emissive, int surface,
                     float spec, float shininess, float alpha, XMFLOAT4 extra, ID3D11ShaderResourceView* tex);
        void DrawLine(XMFLOAT3 a, XMFLOAT3 b, float width, XMFLOAT3 color, float emissive);
        void DrawDrone(Drone const& d);
        void DrawVeshActors(bool shadowPass);
        void DrawEye(D3D11_VIEWPORT const& vp, float eye, float aspect);
        void DrawEyeWith(D3D11_VIEWPORT const& vp, DirectX::FXMMATRIX view, DirectX::CXMMATRIX proj, XMFLOAT3 eyePos);
        void RenderShadows();
        void RenderReflection();
        void RenderReflectionWith(DirectX::FXMMATRIX view, DirectX::CXMMATRIX proj, XMFLOAT3 eyePos);
        void RenderPost();
        void BeginPost();
        void PostPass(ID3D11RenderTargetView* target, UINT w, UINT h, ID3D11ShaderResourceView* src, PostConstants const& pc, ID3D11PixelShader* ps);
        void RenderBloom(ID3D11ShaderResourceView* src, float srcTexW, float srcTexH, float uvx, float uvy);

        // ---- GameHeadset.cpp: VR headset on a Windows PC (OpenXR, 1.8)
        std::wstring SetHeadset(bool on);        // XiRo's answer
        std::wstring RecenterHeadset();
        void CreateHeadsetTargets();
        void ReleaseHeadsetTargets();
        void RenderHeadset();                    // both eyes into the headset, the left eye onto the monitor
        void DrawHeadsetHud();                   // the HUD panel that floats in front of you
        void UpdateHeadLook();                   // where the head looks, for aiming
        void GatherLights();
        DirectX::XMMATRIX ViewMatrix(float eyeOffset) const;
        DirectX::XMMATRIX ProjMatrix(float aspect, float eyeOffset) const;

        // ---- GameHud.cpp
        void DrawHud();
        void DrawHudPanel(float w, float h, float eyeShift);
        void DrawPlayingHud(float w, float h, float eyeShift);
        void DrawTitle(float w, float h);
        void DrawPause(float w, float h);
        void DrawInterludeCard(float w, float h);
        void DrawChoice(float w, float h);
        void DrawEndingCard(float w, float h);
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

        // HDR scene target (sized for the largest render scale) and its depth.
        winrt::com_ptr<ID3D11Texture2D>          m_hdrTex;
        winrt::com_ptr<ID3D11RenderTargetView>   m_hdrRtv;
        winrt::com_ptr<ID3D11ShaderResourceView> m_hdrSrv;
        winrt::com_ptr<ID3D11DepthStencilView>   m_depthDsv;
        winrt::com_ptr<ID3D11ShaderResourceView> m_depthSrv;     // read by ambient occlusion
        // Ambient occlusion (half resolution) and the tone-mapped image before edge smoothing.
        winrt::com_ptr<ID3D11RenderTargetView>   m_aoRtv, m_ldrRtv;
        winrt::com_ptr<ID3D11ShaderResourceView> m_aoSrv, m_ldrSrv;
        UINT m_aoW = 1, m_aoH = 1;
        // Planar reflection (half resolution).
        winrt::com_ptr<ID3D11RenderTargetView>   m_reflRtv;
        winrt::com_ptr<ID3D11ShaderResourceView> m_reflSrv;
        winrt::com_ptr<ID3D11DepthStencilView>   m_reflDsv;
        UINT m_reflW = 1, m_reflH = 1;
        // Bloom chain: half and quarter resolution, two of each for ping-pong blur.
        winrt::com_ptr<ID3D11RenderTargetView>   m_bloomRtv[4];
        winrt::com_ptr<ID3D11ShaderResourceView> m_bloomSrv[4];
        UINT m_bloomW[2]{}, m_bloomH[2]{};
        // Shadow map.
        winrt::com_ptr<ID3D11DepthStencilView>   m_shadowDsv;
        winrt::com_ptr<ID3D11ShaderResourceView> m_shadowSrv;
        UINT m_shadowSize = 2048;

        // Shaders and states
        winrt::com_ptr<ID3D11VertexShader> m_sceneVS, m_sceneInstVS, m_particleVS, m_rainVS, m_postVS;
        winrt::com_ptr<ID3D11PixelShader>  m_scenePS, m_particlePS, m_rainPS, m_bloomPS, m_compositePS, m_aoPS, m_fxaaPS, m_xrCopyPS;
        winrt::com_ptr<ID3D11InputLayout>  m_sceneLayout, m_instLayout, m_particleLayout;
        winrt::com_ptr<ID3D11Buffer> m_frameCB, m_objectCB, m_postCB, m_bendCB;
        winrt::com_ptr<ID3D11VertexShader> m_sceneBendVS;   // XiRo's knees, elbows and waist
        winrt::com_ptr<ID3D11BlendState> m_alphaBlend, m_addBlend;
        winrt::com_ptr<ID3D11DepthStencilState> m_depthReadOnly, m_depthOff;
        winrt::com_ptr<ID3D11RasterizerState> m_rasterNoCull, m_rasterShadow;
        winrt::com_ptr<ID3D11SamplerState> m_linearWrap, m_linearClamp, m_shadowCmp;
        winrt::com_ptr<ID3D11ShaderResourceView> m_whiteTex;

        // Meshes
        struct Mesh { winrt::com_ptr<ID3D11Buffer> vb, ib; UINT count = 0; };
        Mesh m_meshes[4];
        winrt::com_ptr<ID3D11Buffer> m_towerBuffer;
        winrt::com_ptr<ID3D11Buffer> m_particleBuffer;
        UINT m_particleCapacity = 8192;

        // XiRo and the Kinetic Tanto (from Xi's XiRo.glb and the white sword robot)
        winrt::com_ptr<ID3D11Buffer> m_robotVB, m_robotIB, m_swordVB, m_swordIB;
        winrt::com_ptr<ID3D11ShaderResourceView> m_robotTex;
        struct Range { UINT start = 0, count = 0; };
        Range m_robotParts[PartCount];
        Range m_swordParts[2];
        XMFLOAT3 m_pivots[PartCount]{};
        XMFLOAT3 m_hands[2]{};
        bool m_robotLoaded = false;
        bool m_swordLoaded = false;
        // 1.9: the rig from the SKIN chunk in Assets\xiro.bin, and XiRo's skinned copy.
        bool m_rigLoaded = false;
        XMFLOAT3 m_rigPivot[RigBoneCount]{};
        XMFLOAT3 m_rigAxis[RigBoneCount]{};
        float m_rigFist[RigBoneCount]{};
        float m_rigOpen[RigBoneCount]{};
        XMFLOAT3 m_rigGrip[2]{};
        winrt::com_ptr<ID3D11Buffer> m_skinVB, m_skinPosVB, m_skinIB, m_boneCB;
        winrt::com_ptr<ID3D11VertexShader> m_sceneSkinVS;
        winrt::com_ptr<ID3D11InputLayout> m_skinLayout;
        Range m_skinRange[PartCount];

        // GPU timing for dynamic resolution
        struct Timer { winrt::com_ptr<ID3D11Query> disjoint, begin, end; bool pending = false; };
        Timer m_timers[4];
        int m_timerIndex = 0;
        float m_gpuMs = 8.0f;
        float m_renderScale = 1.0f;
        float m_minScale = 0.7f, m_maxScale = 1.0f;
        int m_scaleCalm = 0;

        // Direct2D / DirectWrite
        winrt::com_ptr<ID2D1Factory1>        m_d2dFactory;
        winrt::com_ptr<ID2D1Device>          m_d2dDevice;
        winrt::com_ptr<ID2D1DeviceContext>   m_d2d;
        winrt::com_ptr<ID2D1Bitmap1>         m_d2dTarget;
        winrt::com_ptr<IDWriteFactory>       m_dw;
        winrt::com_ptr<IDWriteTextFormat>    m_fontHuge, m_fontTitle, m_fontText, m_fontSmall, m_fontCentre;
        winrt::com_ptr<ID2D1SolidColorBrush> m_brushText, m_brushCyan, m_brushGold, m_brushPanel, m_brushRed, m_brushDim, m_brushGreen, m_brushBlack;

        UINT m_width = 1, m_height = 1;          // back buffer
        UINT m_maxW = 1, m_maxH = 1;             // HDR target allocation
        UINT m_renderW = 1, m_renderH = 1;       // part of it used this frame

        // Quality
        Tier m_tier = Tier::SeriesS;
        Quality m_quality = Quality::Auto;
        int m_rainCount = 14000;
        bool m_reflections = true;
        const wchar_t* m_deviceName = L"";

        // World
        std::vector<Piece> m_props;              // static opaque pieces
        std::vector<Piece> m_glass;              // static see-through pieces
        std::vector<Collider> m_colliders;
        std::vector<Anchor> m_anchors;
        std::vector<TowerInstance> m_towers;
        bool m_towersDirty = true;
        XMFLOAT3 m_peakTop{ 95.0f, 32.0f, 50.0f };
        XMFLOAT3 m_towerBase{ 0.0f, 0.0f, 44.0f };
        XMFLOAT3 m_ferryPos{ -34.0f, -1.2f, -9.0f };
        XMFLOAT3 m_tankPos{ 74.0f, 0.0f, -36.0f };
        uint32_t m_rng = 0x2545F491u;
        float Rand() { m_rng ^= m_rng << 13; m_rng ^= m_rng >> 17; m_rng ^= m_rng << 5; return (m_rng & 0xFFFFFF) / 16777215.0f; }
        float Rand(float a, float b) { return a + (b - a) * Rand(); }

        // Actors
        std::vector<Drone> m_drones;
        std::vector<Walker> m_walkers;
        std::vector<Pylon> m_pylons;
        std::vector<Particle> m_particles;
        std::vector<Particle> m_pools;           // ichor pools on the ground (persist)
        std::vector<Debris> m_debris;
        std::vector<Projectile> m_projectiles;
        std::vector<Hazard> m_hazards;
        std::vector<Clue> m_clues;
        std::vector<ParticleGpu> m_gpuParticles;
        Cantor m_cantor;
        Omen m_omen;
        int m_pylonNext = 0;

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
        float m_walkPhase = 0.0f;
        float m_moveAmount = 0.0f;
        float m_slash = -1.0f;                   // swing progress 0..1, -1 idle
        float m_kick = -1.0f;                    // kick progress 0..1, -1 idle
        bool  m_kickHit = false;
        int   m_slashSide = 0;                   // alternates right / left
        bool  m_slashHit = false;
        float m_dodge = -1.0f;
        XMFLOAT3 m_dodgeDir{ 0, 0, 0 };
        bool  m_thirdPerson = false;
        float m_camBlend = 0.0f;                 // 0 first person .. 1 third person
        float m_slick = 0.0f;                    // standing in ichor: footing slides
        float m_bob = 0.0f;
        XMFLOAT3 m_camPos{}, m_camFwd{ 0, 0, -1 };
        float m_shake = 0.0f;

        // Abilities
        bool  m_grappling = false;
        XMFLOAT3 m_grappleFrom{}, m_grappleTo{};
        float m_grappleT = 0.0f, m_grappleLen = 1.0f;
        float m_grappleCooldown = 0.0f;
        int   m_anchorTarget = -1;
        float m_foresight = 0.0f;                // seconds left
        float m_foresightCooldown = 0.0f;
        float m_foresightLook = 0.0f;            // 0..1 screen effect
        float m_veil = 0.0f;                     // 0..1
        bool  m_veilHeld = false;
        float m_scan = 0.0f;                     // 0..1 visor
        bool  m_scanHeld = false;
        bool  m_scanUnlocked = false;
        bool  m_scanOn = false;                  // D-pad up turns the scan on and off
        bool  m_autoScanHold = false;            // a voice job is holding the scan this frame
        // Super jump (double press A), thruster flight (Y) and the dirt bike (D-pad down).
        float m_lastJumpPress = -10.0f;          // m_time of the last A press
        bool  m_superUsed = false;               // one super jump until XiRo lands
        bool  m_softLanding = false;             // the thrusters catch the fall, no landing damage
        float m_thrust = 0.0f;                   // 0..1 thruster flame
        float m_thrustPuff = 0.0f;               // thruster particles still to emit
        bool  m_flying = false;
        bool  m_onBike = false;
        float m_bikeYaw = 0.0f;
        float m_bikeLean = 0.0f;
        float m_bikeWheel = 0.0f;                // wheel spin angle
        int   m_clueTarget = -1;
        float m_overclockLook = 0.0f;
        bool  m_grabbed = false;
        float m_grabHold = 0.0f;
        float m_respawnTimer = 0.0f;

        // Story
        State m_state = State::Title;
        State m_prevState = State::Title;
        int m_chapter = 0;
        int m_step = 0;
        float m_stepTime = 0.0f;
        bool  m_stepEntered = false;
        int m_unlocked = 0;
        const wchar_t* m_objective = L"";
        float m_objectiveFlash = 0.0f;
        struct Spoken { const wchar_t* speaker; const wchar_t* text; float time; };
        std::vector<Spoken> m_lines;
        float m_lineTime = 0.0f;
        int m_interlude = 0;
        int m_interludeLine = 0;
        float m_interludeTime = 0.0f;
        int m_choice = 0;
        int m_ending = -1;
        float m_endingTime = 0.0f;
        float m_fade = 1.0f;
        float m_fadeTarget = 0.0f;
        int m_menu = 0;
        float m_titleTime = 0.0f;
        bool  m_reconstructing = false;
        float m_reconT = 0.0f;
        float m_lanternsRising = 0.0f;
        float m_latticeOpen = 0.3f;
        float m_lightning = 0.0f;
        float m_nextLightning = 6.0f;
        float m_wetness = 1.0f;
        float m_skyClear = 0.0f;
        float m_goldRain = 0.0f;
        int   m_kills = 0;

        // Output resolution: 0 auto (the TV's mode, up to 2160p on Series X and 1440p on Series S),
        // 1 1080p, 2 1440p, 3 2160p.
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
        KeyboardMouse m_keys;                    // keyboard and mouse on a PC
        bool  m_reduceFlashes = false;
        bool  m_easyGrab = false;
        bool  m_controllerLost = false;
        bool  m_hadController = false;
        float m_grabHoldX = 0.0f;
        winrt::com_ptr<IDWriteTextFormat> m_fontSubtitleLarge;

        // Output
        StereoMode m_mode = StereoMode::Mono;
        int   m_screenSetup = 0;                 // 0 full screen, 1 3D glasses, 2 3D TV side-by-side, 3 3D TV top/bottom
        float m_eyeSeparation = 0.065f;
        float m_convergence = 4.0f;
        bool  m_showHud = true;
        bool  m_hasController = false;
        float m_time = 0.0f;                     // real time
        float m_worldTime = 0.0f;                // slowed by Foresight
        float m_fps = 60.0f;
        float m_dt = 0.016f;

        // Per-pass values
        XMFLOAT4X4 m_viewProj{};
        XMFLOAT4X4 m_centreViewProj{};
        XMFLOAT4X4 m_shadowViewProj{};
        XMFLOAT3 m_eye{};
        struct PointLight { XMFLOAT3 pos; float radius; XMFLOAT3 color; };
        std::vector<PointLight> m_lights;

        GameAudio m_audio;

        // VR headset on a PC (GameHeadset.cpp, 1.8)
        XrHeadset m_xr;
        bool  m_xrFrame = false;                 // this frame draws into the headset
        bool  m_xrLook = false;                  // the head aims (playing with the headset on)
        bool  m_hudForHeadset = false;           // drawing the HUD panel for the headset now
        float m_headYaw = 0.0f, m_headPitch = 0.0f;
        float m_viewYaw = 0.0f;                  // the game's turn that the headset's forward follows
        float m_xrScale = 1.0f;                  // dynamic resolution of the eyes
        UINT  m_xrW = 0, m_xrH = 0;              // eye target allocation
        winrt::com_ptr<ID3D11RenderTargetView>   m_xrHdrRtv, m_xrLdrRtv;
        winrt::com_ptr<ID3D11ShaderResourceView> m_xrHdrSrv, m_xrLdrSrv;
        winrt::com_ptr<ID3D11DepthStencilView>   m_xrDsv;
        winrt::com_ptr<ID3D11ShaderResourceView> m_hudSrv;   // the HUD panel, drawn by Direct2D
        winrt::com_ptr<ID2D1Bitmap1>             m_hudBitmap;
        XMFLOAT4X4 m_xrBase{};                   // play space to game world, this frame
        XMFLOAT4X4 m_xrHudViewProj{};            // the game world onto the HUD panel, seen from the head
        static constexpr UINT HudPixelsW = 1920, HudPixelsH = 1080;

        // Talking to XiRo (GameVoice.cpp)
        Voice m_voice;
        bool  m_voiceReplies = true;             // XiRo answers out loud
        bool  m_voiceNoticeShown = false;
        std::wstring m_voiceHeard, m_voiceReply;
        float m_voiceShow = 0.0f;                // seconds the voice panel stays up
        float m_voiceVeil = 0.0f;                // seconds of Mirror Veil asked for by voice
        const wchar_t* m_spokenLine = nullptr;   // the story line last given a voice
        int   m_spokenInterlude = -1, m_spokenInterludeLine = -1;
        int   m_spokenEnding = 0;
        AutoTask m_auto = AutoTask::None;
        float m_autoTime = 0.0f;
        float m_autoCheck = 0.0f;
        float m_autoStuck = 0.0f;
        float m_autoStrike = 0.0f;
        float m_autoGrapple = 0.0f;
        int   m_autoFound = 0;
        XMFLOAT3 m_autoLast{};

        LARGE_INTEGER m_lastTick{}, m_freq{};
        winrt::Windows::Gaming::Input::GamepadButtons m_prevButtons{};
        winrt::Windows::Gaming::Input::GamepadReading m_pad{};
        winrt::Windows::Gaming::Input::GamepadButtons m_pressed{};
        bool m_ltPressed = false, m_rtPressed = false;
        double m_prevLT = 0.0, m_prevRT = 0.0;
        float m_prevLX = 0.0f, m_prevLY = 0.0f;
    };

    // The line shown in an interlude scene (GameStory.cpp); null when the scene is over.
    Line const* InterludeLine(int scene, int index, int* count);
    // The closing narration of each ending (GameHud.cpp).
    const wchar_t* EndingText(int ending);
}

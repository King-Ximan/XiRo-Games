// XiWorld - Direct3D 11 renderer: the XiRo robot in a 3D world, third- or first-person,
// with jump / crouch / arm swings / kicks, a sword accessory, picking up and moving
// objects, mono and stereoscopic (3D) output, and an on-screen readout.
#pragma once

#include "Audio.h"
#include "VoiceCommands.h"
#include "Theater.h"
#include "Speech.h"
#include "KeyboardMouse.h"
#include "XrHeadset.h"
#include "WebBrowser.h"
#include "WallBrowser.h"
#include "Quadruped.h"
#include "NetRoom.h"
#include <winrt/Windows.Data.Json.h>
#include <array>
#include <deque>
#include <map>

namespace XiWorld
{
    // How each frame is laid out on screen.
    //  Mono       - one camera, full frame. Best for streaming and capture.
    //  SideBySide - half-width left eye | right eye (3D TVs and 3D glasses).
    //  TopBottom  - left eye on top, right eye below.
    enum class StereoMode { Mono, SideBySide, TopBottom };

    // Robot body parts, in the order stored in Assets/xiro.bin.
    enum RobotPart { PartBody = 0, PartLeftArm, PartRightArm, PartLeftLeg, PartRightLeg, PartCount };
    // XiRo's skeleton (RobotPose.cpp, the same order as tools/rig_xiro.py and SkinnedVertexShader.hlsl).
    // 1.42 adds the hands, feet, toes and three segments on each finger and thumb.
    enum RobotBone
    {
        BonePelvis = 0, BoneTorso, BoneUpperArmL, BoneForearmL, BoneUpperArmR, BoneForearmR,
        BoneThighL, BoneShinL, BoneThighR, BoneShinR,
        BoneHandL, BoneHandR, BoneFootL, BoneFootR, BoneToesL, BoneToesR,
        BoneFingers,                                   // + side * 15 + finger * 3 + segment (finger 0 is the thumb)
        RobotBoneCount = BoneFingers + 30
    };

    // Timed moves started by a button.
    enum Action { ActLeftArm = 0, ActRightArm, ActLeftKick, ActRightKick, ActCount };

    enum class MeshKind { Cube = 0, Sphere, Cylinder };

    enum class ObjectKind { Plain, Fruit, Tree, Vehicle, Fence, Store, Crate, Target, Animal, City, Avatar };   // Avatar: a player in the queue (1.39)   // City: placed from the Xi World city menu

    // Holographic animals on the ninja star range.
    enum class AnimalType { Deer, Bear, Lion, Lioness, Tiger, FingerMonkey };

    // One shape inside an object. Positions are relative to the object's origin.
    struct Piece
    {
        DirectX::XMFLOAT3 localPos{ 0, 0, 0 };
        DirectX::XMFLOAT3 scale{ 1, 1, 1 };
        DirectX::XMFLOAT3 localRot{ 0, 0, 0 };   // pitch, yaw, roll (radians)
        DirectX::XMFLOAT3 color{ 1, 1, 1 };
        float emissive = 0.0f;
        MeshKind mesh = MeshKind::Cube;
    };

    struct SceneObject
    {
        DirectX::XMFLOAT3 position{ 0, 0, 0 };   // origin (centre for floating cubes, base for street objects)
        std::vector<Piece> pieces;
        ObjectKind kind = ObjectKind::Plain;
        bool  hologram = false;         // drawn see-through with a holographic glow
        bool  isStatic = false;         // the store building: never moves
        bool  gravity = false;          // falls and rests on the floor
        float spinSpeed = 0.0f;         // radians per second around Y
        float bobAmount = 0.0f;         // metres of up/down float
        float yaw = 0.0f;               // facing
        DirectX::XMFLOAT3 offset{ 0, 0, 0 };     // moved away from rest by the player
        DirectX::XMFLOAT3 velocity{ 0, 0, 0 };
        float extraYaw = 0.0f;          // turned by the player
        float extraSpin = 0.0f;         // spin left over from a hit
        bool  held = false;
        // Falling over (chopped trees).
        float tipAngle = 0.0f;
        float tipVel = 0.0f;
        float tipDir = 0.0f;            // yaw of the direction it falls
        int   fruitLeft = 0;            // trees drop fruit when kicked or punched
        // Worked out from the pieces.
        DirectX::XMFLOAT3 boundsCenter{ 0, 0, 0 };
        float radius = 0.5f;
        float minY = -0.5f;
        float mass = 1.0f;
        // Ninja star range (targets and animals).
        uint32_t id = 0;                // stable id so thrown stars can stay stuck in it
        float bobSpeed = 1.3f;
        float bobPhase = 0.0f;
        float slideAmount = 0.0f;       // metres of side-to-side travel (moving target boards)
        float flash = 0.0f;             // glow after a hit
        float respawn = 0.0f;           // > 0: tagged animal fading out, hidden, then back
        DirectX::XMFLOAT3 aimCenter{ 0, 0, 0 };  // where aim lock points, in object space
        int   points = 0;
        const wchar_t* label = L"";
        DirectX::XMFLOAT3 home{ 0, 0, 0 };
        DirectX::XMFLOAT3 wanderTarget{ 0, 0, 0 };
        float wanderRadius = 0.0f;
        float wanderTimer = 0.0f;
        float walkSpeed = 0.0f;
        float walkBob = 0.0f;
        int   rigSpecies = -1;          // 1.43: a four-legged animal that walks with real bending legs (Quad::Species)
        int   rig = -1;                 // its rig in m_animalRigs
    };

    // A thrown ninja star.
    struct NinjaStar
    {
        enum class State { Flying, Falling, Stuck, Floor };
        State state = State::Flying;
        DirectX::XMFLOAT3 pos{ 0, 0, 0 };
        DirectX::XMFLOAT3 vel{ 0, 0, 0 };
        float spin = 0.0f;
        float tilt = 0.0f;
        float life = 0.0f;
        uint32_t stuckTo = 0;           // object id while stuck
        uint32_t homing = 0;            // locked-on target (object id) it steers toward
        DirectX::XMFLOAT4X4 rel{};      // star matrix relative to that object
    };

    // Tasks XiRo carries out by itself after a voice command (Tasks.cpp).
    enum class TaskKind { None, GoTo, GetFruit, HitTargets, TagAnimal, ChopTree };
    struct XiRoTask
    {
        TaskKind kind = TaskKind::None;
        int step = 0;
        float timer = 0.0f;
        float stuck = 0.0f;
        float lastDist = 1e9f;
        DirectX::XMFLOAT3 goal{ 0, 0, 0 };
        DirectX::XMFLOAT3 home{ 0, 0, 0 };
        float stopDist = 1.0f;
        uint32_t targetId = 0;
        const wchar_t* what = L"";       // a place or an animal, for what XiRo says
        const wchar_t* animal = L"";     // label prefix of the animal to tag
        int throws = 0, hits = 0, index = 0;
        std::vector<uint32_t> queue;
    };

    // XiRo's skeleton (RobotPose.cpp). Angles in radians; negative hip/shoulder swings forward.
    struct RobotPose
    {
        float twist = 0.0f, pitch = 0.0f, drop = 0.0f;   // waist turn and lean, hips lowered by bent legs
        float shoulder[2]{}, armOut[2]{}, elbow[2]{};    // [0] left, [1] right
        float hip[2]{}, legOut[2]{}, knee[2]{};
        // 1.42: hands and feet. curl 1 = fist, 0 = as modelled, -1 = straight fingers; the thumb on its own.
        // wrist > 0 bends the hand toward the palm; ankle > 0 points the toes down; toe < 0 bends them up.
        float curl[2]{}, thumb[2]{}, wrist[2]{}, ankle[2]{}, toe[2]{};
    };
    // 1.42: Destiny's jaguar's skeleton (Rig.cpp). Legs: 0 front left, 1 front right, 2 back left, 3 back right.
    constexpr int JaguarBoneCount = 23;
    struct JaguarPose
    {
        float drop = 0.0f, hipsPitch = 0.0f, spinePitch = 0.0f, spineYaw = 0.0f;
        float neckPitch = 0.0f, neckYaw = 0.0f, headPitch = 0.0f, headYaw = 0.0f, jaw = 0.0f, breathe = 0.0f;
        float upper[4]{}, lower[4]{}, paw[4]{}, out[4]{}, flick[4]{};   // shoulder/hip, elbow/knee, wrist/ankle; swipe out; claws
        float tailYaw[4]{}, tailPitch[4]{}, ear[2]{};
    };
    struct RobotJoints
    {
        DirectX::XMFLOAT3 waist{}, shoulder[2]{}, elbow[2]{}, hip[2]{}, knee[2]{};
        float thigh = 0.41f, shin = 0.45f;
    };

    struct MeshPart
    {
        UINT start = 0;
        UINT count = 0;
    };


    // 1.39 player profiles (Profiles.cpp): only the Muse name and avatar of each player.
    struct QueuedPlayer { std::wstring name; std::wstring avatar; };
    struct QueueTag { std::wstring name; DirectX::XMFLOAT3 head; int badges = 0; };   // badges: QuestBadge bits (1.41)
    enum QuestBadge { BadgeSeeker = 1, BadgeGuardian = 2, BadgeScholar = 4, BadgeRelicMaster = 8, BadgeChampion = 16 };

    // 1.41 quests (Quests.cpp): one player's progress, saved per Muse name (XiRo when no profile is set).
    enum QuestId { QuestEmblems = 0, QuestRiddle, QuestCourier, QuestGuardian, QuestTreasure, QuestQuiz, QuestFishing, QuestRelic, QuestGauntlet, QuestCount };
    constexpr int EmblemCount = 5;
    constexpr int RiddleCount = 3;
    constexpr int ClueCount = 4;
    constexpr int FishGoal = 3;
    struct QuestProgress
    {
        bool  emblem[EmblemCount]{};      // which golden XiRo emblems this player has found
        bool  emblemsDone = false;        // all five found: the Seeker badge
        int   riddleStep = 0;             // riddles solved so far, 0..3
        bool  riddleStarted = false;      // read at the riddle post
        bool  riddleDone = false;
        float courierBest = 0.0f;         // best delivery time in seconds, 0 = none yet
        int   courierRuns = 0, courierWins = 0;
        bool  guardianDone = false;       // won the Guardian Trial: the Guardian badge
        float guardianBest = 0.0f;        // fastest win in seconds
        int   guardianTries = 0;
        int   clueStep = 0;               // Treasure Trail: clues read so far, 0..4
        bool  treasureDone = false;       // the chest is dug up
        int   quizBest = 0;               // most right answers in one Lore Quiz
        bool  quizDone = false;           // passed: the Scholar badge
        int   fishCaught = 0;             // fish caught at the lake
        bool  fishDone = false;           // three caught
        float fishBiggest = 0.0f;         // in kilograms
        bool  relicStarted = false;       // Relic Hunt: The Sealed Vault (read at the vault)
        int   relicStep = 0;              // relics unlocked so far, 0..7 (each appears only after the one before)
        bool  relicDone = false;          // the vault opened: the Relic Master badge
        int   relicScore = 0, relicBest = 0, relicTries = 0;
        int   decoyTaken = 0;             // decoy emblems grabbed this hunt (bits)
        bool  gauntletDone = false;       // Guardian Prime beaten: the Gauntlet Champion badge
        int   gauntletBest = 0, gauntletTries = 0;
        int   tracked = -1;               // the quest the tracker shows, -1 none
    };
    // The Guardian Trial in its bay (Quests.cpp).
    struct GuardianTrial
    {
        bool  active = false;
        float time = 0.0f;                // seconds into the trial
        float sweepAngle = 0.0f;          // where the guardian's beam points
        float sweepWarn = 0.0f;           // > 0: the next sweep is being shown, not moving yet
        float sweepLeft = 0.0f;           // radians the current sweep still turns
        bool  sweepHigh = false;          // high beam: crouch under it; low beam: jump over it
        int   zone = 0;                   // target zone that is lit
        int   strikes = 0, hitsTaken = 0;
        float hurt = 0.0f;                // after being hit: a moment before the beam can hit again
        float prevAction[4]{ -1.0f, -1.0f, -1.0f, -1.0f };
    };
    // Relic Hunt: the lock on a relic, a riddle (pick one of three) or a rune sequence (repeat it on the D-pad).
    struct RelicPuzzle
    {
        bool open = false;
        int  kind = 0;                    // 0 riddle, 1 runes
        int  relic = 0;
        int  shuffle[3]{ 0, 1, 2 };
        int  choice = 0;
        std::vector<int> seq;             // runes: 0 up, 1 right, 2 down, 3 left
        bool playing = false;             // runes are being shown
        int  shown = 0, entered = 0;
        float timer = 0.0f, feedback = 0.0f;
        bool firstTry = true, lastRight = false;
    };
    // Guardian Gauntlet: three waves of guardians, then Guardian Prime.
    struct GauntletBot
    {
        DirectX::XMFLOAT3 pos{};
        int   hp = 0, maxHp = 0, zone = 0;
        float beamAngle = 0.0f, beamWarn = 1.0f, beamLeft = 0.0f;
        bool  high = false, doubleBeam = false, prime = false;
        float speed = 2.2f, warnTime = 1.0f, length = 6.0f, scale = 1.0f, flash = 0.0f;
    };
    struct GauntletRing { DirectX::XMFLOAT3 centre{}; float radius = 0.0f; bool resolved = false; };
    struct GauntletState
    {
        bool  active = false;
        int   wave = 0;                   // 1..3, then 4 = Guardian Prime
        float time = 0.0f, intermission = 0.0f, hurt = 0.0f, ringTimer = 0.0f, strikeTimer = 0.0f, strikeWarn = 0.0f;
        DirectX::XMFLOAT3 strikeAt{};
        std::vector<GauntletBot> bots;
        std::vector<GauntletRing> rings;
        int   score = 0, combo = 0, bestCombo = 0, shield = 5, precise = 0, dodges = 0;
        float prevAction[4]{ -1.0f, -1.0f, -1.0f, -1.0f };
    };
    struct QuizState
    {
        bool open = false;
        int  order[6]{};                  // which questions, in what order
        int  index = 0, right = 0, choice = 0;
        int  shuffle[3]{ 0, 1, 2 };       // answer order on screen for this question
        float feedback = 0.0f;            // showing right / wrong
        bool lastRight = false;
    };
    struct FishingState
    {
        bool  open = false;
        int   stage = 0;                  // 0 ready to cast, 1 line out waiting, 2 bite (press A), 3 reeling, 4 caught (showing)
        float timer = 0.0f;
        float reel = 0.0f;                // 0..1 reeled in
        DirectX::XMFLOAT3 bobber{};
        std::wstring lastFish;
        float lastWeight = 0.0f;
    };
    std::vector<Piece> JaguarPieces(bool seated);   // Destiny's jaguar, seated as in her picture or standing
    std::vector<Piece> HoloFigurePieces();
    // 1.43: a sparkle from a quest moment (an emblem found, a strike, a catch), drawn as a glowing bead.
    struct QuestSpark { DirectX::XMFLOAT3 pos{}, vel{}, colour{}; float life = 0.0f, max = 1.0f; };
    std::vector<Piece> JaguarFacePieces();                              // 1.43: hung on the rig's head
    std::vector<Piece> JaguarSpotPieces(DirectX::XMFLOAT3 halfSize);    // 1.43: rosettes on the rig's body

    // 1.42 multiplayer (Multiplayer.cpp): another player in the room, as their Muse name and avatar.
    struct RemotePlayer
    {
        std::wstring id, name, avatar;             // avatar: xiro, jaguar (Destiny's alone) or custom (their picture)
        bool host = false;
        std::string pic;                           // a picture avatar's 128 x 128 PNG, base64
        winrt::com_ptr<ID3D11ShaderResourceView> picTex;
        bool picTried = false;
        struct Snap { double t; DirectX::XMFLOAT3 p; float yaw; };
        std::deque<Snap> snaps;                    // recent positions, shown a tenth of a second behind
        DirectX::XMFLOAT3 pos{ 0.0f, -100.0f, 0.0f };
        float yaw = 0.0f, walkPhase = 0.0f, move = 0.0f, fade = 0.0f, hi5Flash = 0.0f;
        std::wstring anim = L"idle", held;
        std::wstring bubble;
        float bubbleTime = 0.0f;
        int   emote = -1;
        float emoteTime = 0.0f;
        bool  muted = false;                       // hidden by this player (their phrases, emotes and voice)
        int   poses = 0;
        bool  voiceOn = false, voiceMuted = false; // 1.42 voice: they turned voice on; the host turned it off
        float talkTime = 0.0f;                     // > 0 while their voice is arriving
    };
    struct MpPiece { std::wstring item, owner; DirectX::XMFLOAT3 p{}; float r = 0.0f; };
    struct MpTheatreState
    {
        std::wstring mode, src, title, controller;
        bool playing = false;
        double pos = 0.0, at = 0.0;                // at: server time (ms) the position was set
        int rev = -1;
        std::vector<std::array<std::wstring, 3>> list;   // mode, src, title
    };

    class Renderer
    {
    public:
#ifdef XI_DESKTOP
        // Windows PC desktop build (XiWorld.exe): the game draws straight into a plain window.
        void Initialize(HWND window);
        bool OnWindowMessage(UINT msg, WPARAM wp, LPARAM lp) { if (WallWebMessage(msg, wp, lp)) return true; return m_keys.OnMessage(msg, wp, lp); }
        void StartWallWebTest();   // 1.43: --wall-web-test, the build check for the browser on the theatre wall
        const wchar_t* GpuKind() const { return m_softwareGpu ? L"software renderer" : L"graphics device"; }
#else
        // 1.32: the app runs on XAML; the game draws into a SwapChainPanel under the web browser.
        void Initialize(winrt::Windows::UI::Core::CoreWindow const& window,
                        winrt::Windows::UI::Xaml::Controls::SwapChainPanel const& panel,
                        winrt::Windows::UI::Xaml::Controls::Grid const& root);
#endif
        // 1.41.2: voice commands are opt-in on the PC (off at every start; F3 turns them on and off); the Xbox package starts with them on.
        void SetVoiceControl(bool on);
        bool VoiceControlOn() const { return m_voice.Wanted(); }
        void OpenBrowser(std::wstring const& address);
        void CloseBrowser();
        bool BrowserBack();                    // Xbox B: a page back, or close the browser
        void OnResize();
        void Update();
        void Render();
        void StartPlacesGallery();             // 1.43: --places-gallery visits every place for the build check's pictures
        void Present();
        void Trim();
        void SaveOnSuspend() {}   // nothing to keep when the app is put away
        void StartQuestSelfTest();             // 1.41: --quest-selftest on XiWorld.exe plays the three quests by itself (build check)
        void OpenControlsCardForTest() { OpenControlsCard(); }   // 1.41.3: --open-controls (start test screenshot)

    private:
        void CreateDevice();
        void CreateScene();
        void LoadRobot();
        void LoadSword();
        void CreateSizeDependentResources();
        void ReleaseSizeDependentResources();
        void HandleDeviceLost();

        void HandleInput(float dt);
        void UpdatePlayer(float dt, float moveFwd, float moveStrafe, bool sprint);
        void UpdateObjects(float dt);
        void UpdateCamera();
        void StartAction(int action, const wchar_t* label);
        void ApplyHit(int action);
        int  FindTarget() const;
        void ComputeBounds(SceneObject& o) const;
        DirectX::XMMATRIX ObjectMatrix(SceneObject const& o) const;
        void BuildStreet();
        void RemoveObject(int index);
        void BreakObject(int index, DirectX::FXMVECTOR from, float power);
        void SplitFruit(int index);
        int  SpawnFruit(DirectX::XMFLOAT3 position, int type);
        void DrawObject(int index);
        float SupportHeight(DirectX::XMFLOAT3 point, float bottom, int self) const;
        DirectX::XMVECTOR ObjectCenter(SceneObject const& o) const;
        DirectX::XMVECTOR HoldPoint(SceneObject const& o) const;
        float LimbAngle(int part) const;
        DirectX::XMMATRIX RobotBase() const;
        DirectX::XMMATRIX PartMatrix(int part) const;
        // Skinned XiRo with bending knees, elbows and waist (RobotPose.cpp).
        void ComputeJoints();
        void BuildRobotSkin(const uint8_t* vertices, uint32_t vertexCount, const uint32_t* indices, const uint8_t* rigWeights);
        const uint8_t* ReadRobotRig(const uint8_t* at, const uint8_t* end, uint32_t vertexCount);   // 1.42: the SKIN chunk
        DirectX::XMMATRIX SwordWorld() const;         // the sword's grip in XiRo's right fist
        // 1.42: Destiny's jaguar with all its joints, and the rig self-test (Rig.cpp).
        void BuildJaguarRig();
        void UpdateJaguarPose(float dt);
        void JaguarBones(JaguarPose const& pose, DirectX::XMMATRIX* out) const;
        void DrawJaguarBody(DirectX::XMFLOAT3 at, float yaw, JaguarPose const& pose);
    public:
        void StartRigSelfTest();               // --rig-selftest on XiWorld.exe: checks every new joint, shows the poses
    private:
        void RigSelfTestCheck();
        void DrawRigShowcase();
        void RigShowcaseCamera();
        void UpdatePose(float dt);
        void RobotBones(DirectX::XMMATRIX* out) const;
        DirectX::XMMATRIX RobotRoot() const;
        DirectX::XMMATRIX RightForearmWorld() const;
        bool DrawRobotSkinned(DirectX::XMFLOAT3 tint, float glow, bool limbsOnly = false);
        void DrawFirstPersonLimbs();          // 1.30: XiRo's own arms and legs in view while it kicks, swings or throws
        float FirstPersonDip() const;          // first person: how far the view dips to see a kick

        // Modern rendering (Graphics.cpp): HDR + MSAA, sun shadows, sky, bloom, tone mapping.
        static DirectX::XMFLOAT3 SunDirection();
        void CreateGraphicsResources();
        void CreateHdrTargets();
        void ReleaseHdrTargets();
        void RenderShadows();
        void DrawSky();
        void PostProcess();

        // Ninja stars, target boards and holographic animals.
        void BuildRange();
        // 1.39 player profiles and the queue (Profiles.cpp).
        void LoadProfile();
        void LoadQueue();
        void SaveProfile();
        void PlaceQueue();
        void DrawQueueTags();
        void OpenProfileSetup();
        void CloseProfileSetup();
        void ProfileTypeChar(wchar_t c);
        void ProfileNameDone();
        void UpdateProfileSetup(winrt::Windows::Gaming::Input::GamepadReading const& r, winrt::Windows::Gaming::Input::GamepadButtons previous);
        void DrawProfileSetup();
        bool ProfileComplete() const { return !m_profileName.empty() && !m_profileAvatar.empty(); }
        bool ProfileTyping() const { return m_profileSetup && m_profileStep == 0; }
        std::wstring PlayerTitleName() const;
        static std::wstring AvatarLabel(std::wstring const& avatar);
        ID2D1Bitmap1* AvatarIcon();
        // 1.41 (Xi: "The guests should play as XiRo not Destiny"): the avatar the player actually plays as. A guest (no
        // Muse name) is always XiRo, and Destiny's jaguar belongs only to a player whose Muse name is Destiny.
        std::wstring EffectiveAvatar() const;
        static bool IsDestiny(std::wstring const& name);
        bool JaguarBody() const { return EffectiveAvatar() == L"jaguar"; }
        // 1.41 quests (Quests.cpp): Emblem Hunt, Lantern Riddle and Courier Run, with a tracker and a quest list.
        std::wstring QuestPlayerKey() const;         // the Muse name, or XiRo when none is set
        std::wstring QuestFilePath(std::wstring const& player) const;
        void LoadQuests();
        void SaveQuests();
        int  PlayerBadges(std::wstring const& player) const;   // QuestBadge bits from that player's quest file
        int  MyBadges() const;
        void UpdateQuests(float dt);
        bool QuestInteract();                        // D-pad up / up arrow / "check this" near a quest spot
        int  NearQuestSpot(float range) const;       // which quest spot the player stands at, -1 none
        void StartCourier();
        void EndCourier(bool delivered);
        void CancelCourier();
        void QuestToast(std::wstring const& text, float seconds = 2.5f);
        void OpenQuestPanel();
        void CloseQuestPanel();
        void UpdateQuestPanel(winrt::Windows::Gaming::Input::GamepadReading const& r, winrt::Windows::Gaming::Input::GamepadButtons previous);
        void RestartQuest(int quest);
        void HandleQuestVoice(VoiceCommand command);
        void DrawQuestWorld(bool holograms);
        void DrawQuestPieces(std::vector<Piece> const& pieces, DirectX::FXMMATRIX base, float glow, bool hologram);
        void DrawQuestTracker();
        void DrawQuestPanel();
        void DrawQuestPrompt();
        void DrawPlayerTag();
        void QuestSelfTestStep(float dt);
        void DrawNameTag(std::wstring const& name, DirectX::XMFLOAT3 head, int badges, bool always = false);   // always: a phrase or emote bubble (not hidden until aimed at)
        std::wstring BadgeText(int badges, int perLine = 99) const;
        // 1.41 (Xi: players play as themselves): a picture avatar's own body, a hologram figure carrying their picture.
        bool PictureBody() const { return EffectiveAvatar().rfind(L"custom:", 0) == 0; }
        ID3D11ShaderResourceView* AvatarTexture();
        void DrawPictureBody();
        // 1.42 multiplayer (Multiplayer.cpp): rooms, other players, the shared street and the plaza theatre.
    public:
        void StartMpSelfTest(std::wstring const& role, std::wstring const& server, std::wstring const& room, std::wstring const& hostKey, std::wstring const& adminKey);
        bool MpSelfTestDone() const { return m_mpSelfTest && m_mpTestStep >= 100; }   // the build closes the copy then
    private:
        struct MpRow { std::wstring label; int action = 0; int arg = 0; std::wstring id; };
        void LoadMpSettings();
        void SaveMpSettings();
        bool MpInRoom() const;
        void MpCreateRoom();
        void MpJoin(std::wstring const& code, std::wstring const& hostKey);
        void MpJoinWorld(std::wstring const& friendName);
        void MpVoiceGoTo(std::wstring const& heard);   // "go to Destiny": walk to that player
        // 1.42 player voice (Xi, Dec 29: private rooms and the main world). Off until the player turns it on; push-to-talk (B) or open mic.
        void MpSetVoiceChat(bool on);
        void MpUpdateVoice();
        void MpHearVoice(std::wstring const& id, std::string const& data);
        bool m_mpVoiceChat = false, m_mpVoiceOpenMic = false, m_mpMeVoiceMuted = false, m_mpTalking = false;
        int  m_mpVoiceSeq = 0;
        int  m_mpPosesSent = 0;   // self-test diagnostics
        double m_mpArrivedMs = 0.0;   // LocalMs() when the message being handled arrived
        bool m_mpTestHeardSay = false;   // self-test: the other copy's phrase arrived
        std::wstring m_mpVoiceNames;                    // the names last given to voice commands (joined)
        int  MpTypeLength() const;
        void MpTypeDone();
        ID2D1Bitmap1* MpPendingBitmap(int index);
        void MpLeave(const wchar_t* why);
        std::string MpOwnPicture();
        ID3D11ShaderResourceView* MpPictureTexture(RemotePlayer& p);
        void MpUpdate(float dt);
        void MpTickRejoin(float dt);
        void MpTickTimers(float dt);
        void MpSendPose(float dt);
        void MpUpdateRemotes(float dt);
        void MpAddRemote(winrt::Windows::Data::Json::JsonObject const& o);
        void MpReadTheatre(winrt::Windows::Data::Json::JsonObject const& st);
        double MpTheatreTarget(double serverNow) const;
        std::wstring MpName(std::wstring const& id) const;
        void MpHandle(std::string const& text);
        void MpApplyPiece(winrt::Windows::Data::Json::JsonObject const& piece, std::wstring const& by, int64_t clientRef);
        void MpRemovePiece(int pid);
        void MpSyncCity(float dt);
        void UpdatePlazaTheatre(float dt);
        void MpTheatre(const char* op, std::string const& extra = std::string());
        bool MpTheatreControl() const;
        void MpLoadHostList();
        void DrawMpRemote(RemotePlayer& p);
        void DrawPlazaTheatre(bool holograms);
        void MpDrawWorld(bool holograms);
        void MpDrawTags();
        void OpenMpPanel();
        void CloseMpPanel();
        std::vector<MpRow> MpRows() const;
        void MpScanVideos();
        void MpDo(MpRow const& row);
        void UpdateMpPanel(winrt::Windows::Gaming::Input::GamepadReading const& r, winrt::Windows::Gaming::Input::GamepadButtons previous);
        void MpTypeChar(wchar_t c);
        void DrawMpPanel();
        void MpSelfTestStep(float dt);
        bool MakeCityObject(std::wstring const& item, DirectX::XMFLOAT3 position, float yaw, SceneObject& out) const;   // CityBuilder.cpp
        // Relic Hunt and Guardian Gauntlet (QuestsAdvanced.cpp).
        void BuildAdvancedModels();
        bool AdvancedInteract();
        int  AdvancedNear() const;                   // 1 the vault, 2 the relic, 3 the gauntlet console; 0 none
        void UpdateAdvanced(float dt, bool free);
        void DrawAdvancedWorld(bool holograms);
        std::wstring AdvancedTrackerText(int quest) const;
        void AdvancedPanelStatus(int quest, wchar_t* status, size_t size, bool& complete) const;
        void RestartAdvanced(int quest);
        void StartRelicHunt();
        void OpenRelicPuzzle(int relic);
        void RelicAnswer(int shown);
        void RelicRune(int dir);
        void RelicSolved();
        void UpdateRelicPuzzleInput(winrt::Windows::Gaming::Input::GamepadReading const& r, winrt::Windows::Gaming::Input::GamepadButtons previous);
        void DrawRelicPuzzle();
        void StartGauntlet();
        void StartGauntletWave(int wave);
        void EndGauntlet(bool won, const wchar_t* why);
        void UpdateGauntlet(float dt);
        void GauntletHit(DirectX::XMFLOAT3 from);
        void GauntletDodge();
        DirectX::XMFLOAT3 GauntletZonePos(GauntletBot const& b) const;
        void DrawGauntletMeter(float x, float y, float w);
        bool AdvancedSelfTestStep();                 // true once Relic Hunt and the Gauntlet have been played
        void BuildQuestModels();
        // Guardian Trial, Treasure Trail, Lore Quiz and Fishing (Quests.cpp).
        void StartGuardian();
        void EndGuardian(bool won, const wchar_t* why);
        void UpdateGuardian(float dt);
        void GuardianStrike();
        DirectX::XMFLOAT3 GuardianZonePos(int zone) const;
        void ReadClue(int clue);
        void OpenQuiz();
        void CloseQuiz();
        void QuizAnswer(int shown);
        void NextQuizQuestion();
        void UpdateQuizInput(winrt::Windows::Gaming::Input::GamepadReading const& r, winrt::Windows::Gaming::Input::GamepadButtons previous);
        void DrawQuiz();
        void StartFishing();
        void StopFishing();
        void FishingPress();
        void UpdateFishing(float dt);
        void UpdateFishingInput(winrt::Windows::Gaming::Input::GamepadReading const& r, winrt::Windows::Gaming::Input::GamepadButtons previous);
        void DrawFishingWorld();
        void DrawFishingHud();
        bool QuestTakesController() const { return m_questPanel || m_quiz.open || m_fishing.open || m_relicPuzzle.open; }
        void AddTargetBoard(DirectX::XMFLOAT3 pos, float yaw, float slide);
        void AddAnimal(AnimalType type, DirectX::XMFLOAT3 home, float radius);
        void UpdateAnimal(SceneObject& o, float dt);
        void ThrowStar();
        void UpdateStars(float dt);
        void UpdateAim();
        void DrawStars();
        bool SegmentHit(DirectX::FXMVECTOR a, DirectX::FXMVECTOR b, int& object, float& t) const;
        int  FindObjectById(uint32_t id) const;
        bool ScoreHit(int index, DirectX::FXMVECTOR point);
        DirectX::XMMATRIX StarMatrix(NinjaStar const& s) const;
        bool Carryable(SceneObject const& o) const;

        void DrawEye(D3D11_VIEWPORT const& viewport, float eye, float aspect);
        void DrawWorld(float eye);             // everything after the camera is set (one eye)
        void RenderHeadset();                  // 1.31: both eyes into an OpenXR headset (PC)
        std::wstring SetHeadset(bool on);      // XiRo's answer
        // 1.37: hand controllers in the headset (VrHands.cpp): point, grab, throw, press; menus on a floating panel.
        std::wstring RecenterHeadset();
        void UpdateVrHands(float dt);
        void MergeVrPad(winrt::Windows::Gaming::Input::GamepadReading& r, bool& pad);
        void ReleaseVrHold(bool throwIt);
        bool VrHoldPoint(SceneObject const& o, DirectX::XMVECTOR& point) const;
        void DrawVrHands();
        void CreateHeadsetHud();
        void ReleaseHeadsetHud();
        void DrawHeadsetHud();
        bool HeadsetHudWanted() const;
        bool HudHover(D2D1_RECT_F const& rect) const;   // a VR pointer is on this part of the HUD (screen pixels)
        bool HudPoint(int hand, float& px, float& py, float& dist) const;   // where a hand's pointer meets the HUD panel
        // 1.38: the web browser on the headset's panel (BrowserXr.cpp): point, click, scroll and type with the hands.
        bool HeadsetBrowser() const { return m_web.IsOpen() && m_xr.Running(); }
        void UpdateVrBrowser(float dt);
        void DrawHeadsetBrowser();
        void VrBrowserPress(int item, float px, float py);
        void VrBrowserKey(int item);
        D2D1_RECT_F VrBrowserPageRect() const;   // where the page's picture is drawn (screen pixels)
        std::wstring SetGunStock(bool on);
        std::wstring CalibrateGunStock();
        std::wstring SwapGunHand();
        void SaveGunStock();
        void LoadGunStock();
        void ClearColor(float clear[4]) const;
        void DrawRobot();
        // 1.43: places (Places.cpp): each quest opens into its own updated-graphics environment.
        void DetectGraphics();
        void LoadGraphicsSetting();
        void SaveGraphicsSetting();
        void CycleGraphicsSetting();
        std::wstring GraphicsSettingText() const;
        static int QuestPlace(int quest);
        int  PlayingQuest() const;
        int  WantedPlace() const;
        void UpdatePlaces(float dt);
        void LeaveQuestPlace();
        static float MatForColour(DirectX::XMFLOAT3 c, float emissive);
        void DrawPlace(float eye);
        void DrawPlaceScenery(int place);
        void DrawPlaceFade();
        void QuestBurst(DirectX::XMFLOAT3 at, DirectX::XMFLOAT3 colour, int count, float speed);
        void UpdateQuestSparks(float dt);
        void DrawQuestSparks();
        void PlacesGalleryStep(float dt);
        // 1.43: four-legged bodies (AnimalRigs.cpp).
        bool PerroBody() const { return EffectiveAvatar() == L"perro"; }
        bool AnimalBody() const { return JaguarBody() || PerroBody(); }
        void DrawAnimalAvatar();
        void UpdateAnimalRig(SceneObject& o, float dt);
        bool DrawAnimalRig(SceneObject const& o, float mode, float glowBoost);
        void DrawQuadShapes(Quad::Rig const& rig, float mode, float glow, DirectX::XMFLOAT3 const* tint);
        void DrawMesh(ID3D11Buffer* vb, ID3D11Buffer* ib, DXGI_FORMAT indexFormat,
                      UINT startIndex, UINT indexCount,
                      DirectX::FXMMATRIX world, DirectX::XMFLOAT3 color,
                      float emissive, float mode, ID3D11ShaderResourceView* texture);
        void DrawHud();
        void DrawHudPanel();
        void HandleVoice();
        void DoPickUpOrDrop();
        void DoThrow();
        void SetSword(bool on);

        void UpdateKeyboard();   // a real keyboard on a PC (Keyboard.cpp)
        // The theatre (TheatreWorld.cpp): videos on an extra-large screen wall, or all around you.
        void OpenTheater();
        void CloseTheater();
        void HandleTheaterVoice(VoiceCommand command);
        void HandleMenuVoice(VoiceCommand command);   // 1.41.4: Gamebar and controls menu by voice
        void UpdateTheaterInput(winrt::Windows::Gaming::Input::GamepadReading const& r, winrt::Windows::Gaming::Input::GamepadButtons previous, float dt);
        void UpdateTheater(float dt);
        void TheaterCamera();
        void CreateScreenQuad();
        void DrawTheatre(float eye);
        void DrawTheaterHud();
        // 1.43: the browser on the theatre's extra-large wall, with its small search and control bar (PC; TheatreWorld.cpp).
#ifdef XI_DESKTOP
        bool WebWall() const { return m_wallWebOn; }
        void ToggleWallWeb();
        bool WallWebInput(winrt::Windows::Gaming::Input::GamepadReading const& r, winrt::Windows::Gaming::Input::GamepadButtons previous, float dt);
        void UpdateWallWeb(float dt);
        void DrawWallWebBar();
        bool WallWebMessage(UINT msg, WPARAM wp, LPARAM lp);
        bool WallWebTyping() const { return m_theater.IsOpen() && m_wallWebOn && (m_wallBarFocus || m_wallWeb.PageTyping()); }
        void WallWebChar(wchar_t c);
        void WallWebSubmit();
        void WallBarPress(int item);
        bool WallPagePoint(float mx, float my, double& px, double& py) const;
#else
        bool WebWall() const { return false; }
#endif

        // XiRo talks back and carries out tasks (Tasks.cpp).
        void Say(std::wstring const& text);
        const wchar_t* ReplyFor(VoiceCommand command) const;
        void HandleTaskVoice(VoiceCommand command);
        bool TaskActive() const { return m_task.kind != TaskKind::None; }
        void CancelTask();
        void BeginGameTask(TaskKind kind, const wchar_t* what);
        void GoToPlace(std::wstring const& heard);   // 1.41.4: "go to the ferry" and the rest (Tasks.cpp)
        void SetTaskGoal(DirectX::XMFLOAT3 goal, float stopDist);
        int  TaskWalk(float dt, float& moveFwd, float& moveStrafe);   // 1 arrived, 0 walking, -1 stuck
        void UpdateTask(float dt, float& moveFwd, float& moveStrafe);
        int  FindNearest(ObjectKind kind, const wchar_t* labelPrefix) const;
        bool TaskThrowAt(int index);
        void TakeFruit();
        void DrawSpeechBubble();

        // 1.43.3 (Collision.cpp, Xi Jan 1): XiRo stands on hills and whatever he walks onto, and solid things
        // no longer pass through him. The world's solid shapes are taken from what was drawn last frame.
        struct Collider
        {
            uint8_t shape = 0;                  // 0 box, 1 sphere (radius 0.5), 2 cylinder (radius 0.5, height 1 along Y)
            bool terrain = false;               // a wide, low mound on the ground (the Peak, rocks): walked up, never a wall
            DirectX::XMFLOAT4X4 inv;            // world to unit shape
            DirectX::XMFLOAT3 lo{ 0, 0, 0 }, hi{ 0, 0, 0 };   // world bounds
        };
        void CaptureCollider(ID3D11Buffer* vb, DirectX::FXMMATRIX world, float emissive, float mode);
        void AddBodyCollider(DirectX::XMFLOAT3 feet, float radius, float height);
        bool ColumnHit(Collider const& c, float x, float z, float& yBot, float& yTop) const;
        float SupportAt(float x, float z, float feet, float stepUp) const;    // highest walkable top at (x, z)
        bool BodyBlocked(float x, float z, float feet, float height, int* hits = nullptr) const;
        float CeilingAbove(float x, float z, float feet, float head) const;
        void MovePlayerXZ(float nx, float nz);
        void SettlePlayer(float dt);
        float BodyHeight() const;
        std::vector<Collider> m_colliders, m_colliderBuild;
        bool  m_colCapture = false;     // DrawMesh adds what it draws to m_colliderBuild
        bool  m_colArmed = false;       // the next screen DrawWorld collects
        float m_groundY = 0.0f;         // the ground under XiRo's feet
        float HeightAboveGround() const { return m_playerPos.y - m_groundY; }
        void DrawWorldScene(float eye);

        // Getting around Xi World (Vehicles.cpp): dirt bike, super jump, flying.
        float GroundAt(float x, float z) const;
        DirectX::XMMATRIX BikeWorld() const;
        DirectX::XMMATRIX RidingRoot() const;
        void ResetBike();
        bool NearBike() const;
        void MountBike();
        void DismountBike();
        void SummonBike();
        void PressJump();
        void SetFlying(bool on);
        void UpdateBike(float dt, float steer, float gas, float brake);
        void DrawBike();
        void DrawRamps();
        void DrawThrusters();

        // Gamebar (Gamebar.cpp): lists the XiRo games and launches them.
        void OpenGamebar();
        void CloseGamebar();
        void UpdateGamebar(winrt::Windows::Gaming::Input::GamepadReading const& r, winrt::Windows::Gaming::Input::GamepadButtons previous);
        // 1.41.3: the controls card (ControlsCard.cpp) and the clean screen.
        void OpenControlsCard();
        void CloseControlsCard();
        void UpdateControlsCard(winrt::Windows::Gaming::Input::GamepadReading const& r, winrt::Windows::Gaming::Input::GamepadButtons previous);
        void DrawControlsCard();
        void DrawStartHint();
        bool AimedAtScreenPoint(float sx, float sy) const;   // the aiming circle is on this point (hover for name tags)
        // Xi World city menu (CityBuilder.cpp).
        static int CityItemCount();
        void OpenCityMenu();
        void CloseCityMenu();
        int  FindCityItem(uint32_t id) const;
        void PlaceCityItem(int type);
        void SelectCityItem(int dir);
        void TurnCityItem(float radians);
        void DeleteCityItem();
        void UndoCity();
        // XiWorld 1.33: whatever XiRo holds or has selected can be deleted (and undone).
        int  DeleteTarget() const;         // the held item, else a selected placed item nearby; -1 if none
        void DeleteItem();
        void DeleteHeld();
        void DrawDeletePrompt();
        // XiWorld 1.34: reset Xi World to a fresh start, after a yes.
        void AskResetWorld();
        void ResetWorld();
        void CancelResetWorld();
        void DrawResetConfirm();
        void UpdateCityMenu(winrt::Windows::Gaming::Input::GamepadReading const& r, winrt::Windows::Gaming::Input::GamepadButtons previous);
        void HandleCityVoice(VoiceCommand command, std::wstring const& heard);
        void DrawCityMenuPanel();
        void DrawGamebarPanel();

        // Display settings (Settings.cpp): full screen by default; 3D only after a glasses or 3D TV setup.
        void OpenSettings();
        void CloseSettings(bool keep);
        void UpdateSettings(winrt::Windows::Gaming::Input::GamepadReading const& r, winrt::Windows::Gaming::Input::GamepadButtons previous);
        void DrawSettingsPanel();
        const wchar_t* DisplayName() const;
        winrt::fire_and_forget LaunchGamebarEntry(int index);
        winrt::fire_and_forget CheckGamebarInstalled();

#ifdef XI_DESKTOP
        HWND m_hwnd = nullptr;
        bool m_softwareGpu = false;   // no graphics card driver: Windows' software renderer (slow, but it runs)
#else
        winrt::Windows::UI::Core::CoreWindow m_window{ nullptr };
        winrt::Windows::UI::Xaml::Controls::SwapChainPanel m_panel{ nullptr };
#endif
        WebBrowser m_web;

        // Direct3D
        winrt::com_ptr<ID3D11Device>             m_device;
        winrt::com_ptr<ID3D11DeviceContext>      m_context;
        winrt::com_ptr<IDXGISwapChain1>          m_swapChain;
        winrt::com_ptr<ID3D11RenderTargetView>   m_rtv;
        winrt::com_ptr<ID3D11DepthStencilView>   m_dsv;
        winrt::com_ptr<ID3D11VertexShader>       m_vertexShader;
        winrt::com_ptr<ID3D11PixelShader>        m_pixelShader;
        winrt::com_ptr<ID3D11InputLayout>        m_inputLayout;
        winrt::com_ptr<ID3D11Buffer>             m_cubeVB;
        winrt::com_ptr<ID3D11Buffer>             m_cubeIB;
        winrt::com_ptr<ID3D11Buffer>             m_sphereVB;
        winrt::com_ptr<ID3D11Buffer>             m_sphereIB;
        winrt::com_ptr<ID3D11Buffer>             m_cylVB;
        winrt::com_ptr<ID3D11Buffer>             m_cylIB;
        UINT m_sphereIndexCount = 0;
        UINT m_cylIndexCount = 0;
        winrt::com_ptr<ID3D11Buffer>             m_starVB;
        winrt::com_ptr<ID3D11Buffer>             m_starIB;
        UINT m_starIndexCount = 0;
        winrt::com_ptr<ID3D11BlendState>         m_alphaBlend;
        winrt::com_ptr<ID3D11BlendState>         m_additiveBlend;   // XiRo's thruster glow
        winrt::com_ptr<ID3D11DepthStencilState>  m_depthReadOnly;
        winrt::com_ptr<ID3D11Buffer>             m_floorVB;
        winrt::com_ptr<ID3D11Buffer>             m_floorIB;
        winrt::com_ptr<ID3D11Buffer>             m_constantBuffer;
        winrt::com_ptr<ID3D11RasterizerState>    m_rasterizer;
        winrt::com_ptr<ID3D11SamplerState>       m_sampler;
        winrt::com_ptr<ID3D11ShaderResourceView> m_whiteTexture;
        D3D_FEATURE_LEVEL                        m_featureLevel = D3D_FEATURE_LEVEL_10_0;
        UINT m_cubeIndexCount = 0;

        // XiRo robot (Assets/xiro.bin) and sword (Assets/sword.bin)
        winrt::com_ptr<ID3D11Buffer>             m_robotVB;
        winrt::com_ptr<ID3D11Buffer>             m_robotIB;
        winrt::com_ptr<ID3D11ShaderResourceView> m_robotTexture;
        MeshPart          m_robotParts[PartCount];
        DirectX::XMFLOAT3 m_pivots[PartCount]{};
        DirectX::XMFLOAT3 m_hands[2]{};
        bool              m_robotLoaded = false;
        // HDR scene, bloom and shadows (Graphics.cpp)
        winrt::com_ptr<ID3D11Texture2D>          m_hdrTex, m_hdrResolved, m_bloomHalf, m_bloomA, m_bloomB;
        winrt::com_ptr<ID3D11RenderTargetView>   m_hdrRtv, m_bloomHalfRtv, m_bloomARtv, m_bloomBRtv;
        winrt::com_ptr<ID3D11ShaderResourceView> m_hdrSrv, m_bloomHalfSrv, m_bloomASrv, m_bloomBSrv;
        winrt::com_ptr<ID3D11DepthStencilView>   m_shadowDsv;
        winrt::com_ptr<ID3D11ShaderResourceView> m_shadowSrv;
        winrt::com_ptr<ID3D11SamplerState>       m_shadowSampler, m_linearClamp;
        winrt::com_ptr<ID3D11RasterizerState>    m_shadowRaster;
        winrt::com_ptr<ID3D11VertexShader>       m_postVS;
        winrt::com_ptr<ID3D11PixelShader>        m_bloomPS, m_compositePS;
        winrt::com_ptr<ID3D11Buffer>             m_postCB;
        DirectX::XMFLOAT4X4 m_lightViewProj{};
        UINT m_msaa = 1;
        bool m_shadowPass = false;
        bool m_shadowsOn = false;
        winrt::com_ptr<ID3D11Buffer>             m_robotSkinVB;    // two bones and a weight per vertex
        winrt::com_ptr<ID3D11Buffer>             m_robotSkinPosVB; // XiRo's vertices, one copy per part, for skinning
        winrt::com_ptr<ID3D11Buffer>             m_robotSkinIB;
        winrt::com_ptr<ID3D11Buffer>             m_robotLimbIB;        // arms and legs only (first person)
        UINT                                     m_robotLimbIndexCount = 0;
        float                                    m_fpLimbTime = 0.0f;  // first person: limbs show while this runs
        bool                                     m_fpView = false;     // drawing the first-person limbs now
        UINT                                     m_robotSkinIndexCount = 0;
        winrt::com_ptr<ID3D11VertexShader>       m_skinnedVS;
        winrt::com_ptr<ID3D11InputLayout>        m_skinnedLayout;
        winrt::com_ptr<ID3D11Buffer>             m_boneCB;
        RobotPose         m_pose;
        RobotJoints       m_joints;
        // 1.42: XiRo's measured hand, finger and foot joints (from the SKIN chunk in Assets\xiro.bin).
        bool              m_rigLoaded = false;
        DirectX::XMFLOAT3 m_rigPivot[RobotBoneCount]{};
        DirectX::XMFLOAT3 m_rigAxis[RobotBoneCount]{};
        float             m_rigFist[RobotBoneCount]{};      // a finger joint's angle in a closed fist
        float             m_rigOpen[RobotBoneCount]{};      // and with the finger straight
        DirectX::XMFLOAT3 m_rigGrip[2]{};                   // inside each closed fist
        float             m_grabAnim = -1.0f;               // picking up or putting down: the hands open, then close
        std::vector<Piece>   m_jagPieces;                    // the jaguar's coat, face and legs
        std::vector<uint8_t> m_jagBone;                      // the joint each piece moves with
        DirectX::XMFLOAT3    m_jagPivot[JaguarBoneCount]{};
        JaguarPose           m_jagPose;
        bool                 m_rigShowcase = false;          // --rig-selftest
        float                m_rigShownAt = -1.0f;
        bool                 m_rigCloseUp = false;
        winrt::com_ptr<ID3D11Buffer>             m_swordVB;
        winrt::com_ptr<ID3D11Buffer>             m_swordIB;
        MeshPart          m_swordParts[2];      // blade, hilt
        bool              m_swordLoaded = false;

        // Direct2D / DirectWrite (on-screen readout)
        winrt::com_ptr<ID2D1Factory1>           m_d2dFactory;
        winrt::com_ptr<ID2D1Device>             m_d2dDevice;
        winrt::com_ptr<ID2D1DeviceContext>      m_d2dContext;
        winrt::com_ptr<ID2D1Bitmap1>            m_d2dTarget;
        winrt::com_ptr<IDWriteFactory>          m_dwFactory;
        winrt::com_ptr<IDWriteTextFormat>       m_titleFormat;
        winrt::com_ptr<IDWriteTextFormat>       m_textFormat;
        winrt::com_ptr<ID2D1SolidColorBrush>    m_textBrush;
        winrt::com_ptr<ID2D1SolidColorBrush>    m_accentBrush;
        winrt::com_ptr<ID2D1SolidColorBrush>    m_panelBrush;
        winrt::com_ptr<ID2D1SolidColorBrush>    m_lockBrush;

        UINT  m_width = 1;
        UINT  m_height = 1;

        // World
        std::vector<SceneObject> m_objects;
        int   m_target = -1;        // object in the middle of the view
        int   m_held = -1;          // object being carried
        uint32_t m_rng = 0x9E3779B9u;
        float Random01() { m_rng ^= m_rng << 13; m_rng ^= m_rng >> 17; m_rng ^= m_rng << 5; return (m_rng & 0xFFFFFF) / 16777215.0f; }

        // Player (XiRo). Feet position in metres; yaw 0 faces -Z.
        DirectX::XMFLOAT3 m_playerPos{ 0.0f, 0.0f, 8.0f };
        float m_velY = 0.0f;
        bool  m_grounded = true;
        float m_bodyYaw = 0.0f;
        float m_crouch = 0.0f;      // 0 standing .. 1 crouched
        float m_walkPhase = 0.0f;
        float m_moveAmount = 0.0f;  // 0..1, drives the walk swing
        float m_action[ActCount] = { -1.0f, -1.0f, -1.0f, -1.0f };   // progress 0..1, -1 = idle
        bool  m_thirdPerson = true;
        bool  m_swordEquipped = true;

        // Camera: orbit (third person) or eyes (first person). Pitch > 0 looks up.
        float m_yaw = 0.0f;
        float m_pitch = -0.22f;
        float m_camDistance = 3.6f;
        DirectX::XMFLOAT3 m_camPos{};
        DirectX::XMFLOAT3 m_camForward{ 0, 0, -1 };

        // Per-eye values used while drawing
        DirectX::XMFLOAT4X4 m_viewProj{};
        DirectX::XMFLOAT3   m_eyePos{};

        // Stereo settings for 3D glasses and 3D TVs.
        StereoMode m_mode = StereoMode::Mono;          // always starts full screen; 3D only from Display settings
        int  m_display = 0;                            // 0 full screen, 1 3D glasses, 2 3D TV
        bool m_settings = false;                       // Display settings panel open
        // 1.39 player profile: Muse name and avatar only.
        std::wstring m_profileName, m_profileAvatar;
        std::vector<QueuedPlayer> m_queue;
        std::vector<QueueTag> m_queueTags;
        bool m_profileSetup = false;
        int  m_profileStep = 0;                        // 0 type the Muse name, 1 pick the avatar
        std::wstring m_profileTyped, m_profileMessage, m_avatarIconFailed;
        std::vector<std::wstring> m_profileChoices;
        int  m_profileChoice = 0;
        winrt::com_ptr<ID2D1Bitmap1> m_avatarIcon;
        ID2D1DeviceContext* m_avatarIconContext = nullptr;
        std::vector<Piece> m_jaguarBody;
        // 1.43: real four-legged movement (Quadruped.h, AnimalRigs.cpp).
        int   m_place = 0;            // 1.43: the place drawn now (0 the landing world)
        float m_placeFade = 0.0f;     // black fade between places, 0..1
        int   m_gfxSetting = 0;       // 0 Auto, 1 High, 2 Low, 3 Classic (graphics.txt)
        bool  m_gfxAutoLow = false;
        std::wstring m_gfxWhy;
        bool  m_richDraw = false;     // inside a place: hologram and plain parts are drawn solid with real materials
        std::vector<QuestSpark> m_sparks;
        int   m_galleryPlace = -1, m_galleryStep = -1;
        float m_galleryTimer = 0.0f;
        QuestProgress m_gallerySaved;
        std::wstring m_avatarOverride; // the gallery's avatar for a picture (never saved)
        int   m_drawPlace = 0;        // 1.43: which place's sky and light the next draws use (0 the landing world)
        float m_drawMat = 0.0f;       // 1.43: the material of the next draw (0 the classic look)
        bool  m_gfxHigh = true;       // 1.43: High graphics (Low on the Celeron laptop: Auto)
        Quad::Rig m_playerRig;
        int   m_playerRigSpecies = -1;
        float m_playerRigTime = -1.0f;
        std::vector<Quad::Rig> m_animalRigs;
        std::vector<Piece> m_jaguarFace, m_jaguarSpots;
        // 1.42 multiplayer.
        std::unique_ptr<RoomLink> m_mpLink;
        ServerClock m_mpClock;
        bool m_mpSettingsLoaded = false;
        std::wstring m_mpServer, m_mpCode, m_mpHostKey, m_mpYou, m_mpName, m_mpLastCode, m_mpStatus, m_mpRefusal;
        std::map<std::wstring, std::wstring> m_mpHostKeys;   // room code -> host key, for rooms this player made
        std::future<CreatedRoom> m_mpCreating;
        bool m_mpJoined = false, m_mpHelloSent = false, m_mpHost = false, m_mpLocked = false;
        bool m_mpWorld = false, m_mpAdmin = false, m_mpBuilding = false, m_mpJoiningWorld = false, m_mpNeedNameCode = false, m_mpPicApproved = false, m_mpKeyTyping = false;
        std::wstring m_mpDeviceKey, m_mpAdminKey, m_mpTransfer, m_mpNameCode, m_mpRefusalCode;
        int m_mpTypeKind = 0;                         // typing: 0 room code, 1 name code, 2 a friend's Muse name
        std::vector<std::pair<std::wstring, std::string>> m_mpPendingPics;   // owner: pictures waiting (name, base64)
        std::map<std::wstring, winrt::com_ptr<ID2D1Bitmap1>> m_mpPicBitmaps;
        int  m_mpRetries = 0;
        float m_mpRejoinTimer = 0.0f;
        std::wstring m_mpRejoinCode, m_mpRejoinKey;
        std::map<std::wstring, RemotePlayer> m_mpPlayers;
        std::vector<std::wstring> m_mpPhrases;
        float m_mpPingTimer = 0.0f, m_mpHeartbeat = 25.0f, m_mpPoseTimer = 0.0f, m_mpCityTimer = 0.0f;
        int   m_mpPings = 0;
        DirectX::XMFLOAT3 m_mpSentPos{ 0.0f, -100.0f, 0.0f };
        float m_mpSentYaw = 0.0f;
        std::string m_mpSentAnim;
        std::map<int, MpPiece> m_mpPieces;            // the room's street as the server has it
        std::map<int, uint32_t> m_mpPieceToObj;       // server piece -> object id here
        std::map<uint32_t, int> m_mpObjToPiece;
        std::map<uint32_t, double> m_mpPending;       // placed here, not confirmed yet (object id -> when sent)
        std::map<int, double> m_mpAwait;              // moved or deleted here, waiting for the room
        std::vector<SceneObject> m_mpStash;           // your own street while you're in a room
        MpTheatreState m_mpTheatre;
        Theater m_plazaTheater;
        bool m_plazaCreated = false;
        std::wstring m_plazaLoaded;
        float m_plazaCheck = 0.0f;
        double m_plazaDrift = 0.0;
        int m_mpAsked = -1;                           // a theatre request waiting for the controller
        std::vector<std::wstring> m_mpFiles;          // videos in the Videos folder (same-file mode)
        bool m_mpPanel = false, m_mpTyping = false;
        int  m_mpPage = 0, m_mpSel = 0, m_mpCodeCursor = 0;
        std::wstring m_mpCodeTyped, m_mpTarget;
        std::wstring m_mpMyBubble, m_mpHi5From;
        float m_mpMyBubbleTime = 0.0f, m_mpMyEmoteTime = 0.0f, m_mpHi5Time = 0.0f;
        int   m_mpMyEmote = -1, m_mpHi5Count = 0;
        // --mp-selftest
        bool m_mpSelfTest = false;
        std::wstring m_mpTestRole, m_mpTestRoom, m_mpTestKey, m_mpTestFail;
        std::vector<std::wstring> m_mpTestErrors;
        float m_mpTestTimer = 0.0f, m_mpTestTime = 0.0f, m_mpTestMark = 0.0f;
        double m_mpTestStartMs = 0.0;     // the self-test runs on the wall clock (a slow test PC runs few frames)
        int m_mpTestPicsShown = 0;
        int m_mpTestStep = 0, m_mpTestMyPieces = 0, m_mpTestTheirPieces = 0, m_mpTestReverted = 0, m_mpTestDeleted = -1;
        // 1.41 quests.
        QuestProgress m_quest;
        std::wstring  m_questPlayer;               // whose progress m_quest holds
        bool  m_questPanel = false;
        int   m_questSel = 0;
        int   m_questRestartAsk = -1;              // X pressed once on this quest: press again to start it over
        bool  m_courierCarrying = false;
        float m_courierTime = 0.0f;                // seconds since the package was picked up
        float m_questToastTime = 0.0f;
        std::wstring m_questToast;
        int   m_questNearSpot = -1;                // quest spot in reach, for the on-screen prompt
        GuardianTrial m_guardian;
        QuizState     m_quiz;
        FishingState  m_fishing;
        float m_chestRise = 0.0f;                  // Treasure Trail: the chest rising out of the ground, 0..1
        RelicPuzzle   m_relicPuzzle;
        GauntletState m_gauntlet;
        float m_vaultOpen = 0.0f;                  // the Sealed Vault's doors, 0 shut .. 1 open
        int   m_advNear = 0;
        int   m_advSelfStep = 0;
        std::vector<Piece> m_questVault, m_questRelic, m_questDecoy, m_questArena;
        winrt::com_ptr<ID3D11ShaderResourceView> m_avatarTex;
        winrt::com_ptr<ID3D11Buffer> m_avatarQuadVB, m_avatarQuadIB;
        std::wstring m_avatarTexFor;
        ID3D11Device* m_avatarTexDevice = nullptr;
        std::vector<Piece> m_questEmblem, m_questPost, m_questFerry, m_questPylon, m_questPeak, m_questWreck, m_questPackage, m_questPad,
                           m_questGuardian, m_questBay, m_questClue, m_questSign, m_questChest, m_questKiosk, m_questLake;
        winrt::com_ptr<ID2D1SolidColorBrush> m_goldBrush;
        bool  m_questSelfTest = false;
        float m_questSelfTestTimer = 0.0f;
        int   m_questSelfTestStep = 0;
        std::wstring m_questSelfTestFail;
        int  m_settingsStep = 0;                       // 0 pick the device, 1 pick the 3D layout
        int  m_settingsSel = 0;
        StereoMode m_settingsPrevMode = StereoMode::Mono;
        float m_eyeSeparation = 0.065f;   // average human interpupillary distance
        float m_convergence = 3.6f;       // depth that appears at screen level

#ifdef XI_DESKTOP
        bool  m_showHud = false;   // 1.41.3: the PC screen starts clean (King Ximan); the controls card replaces the readout
#else
        bool  m_showHud = true;
#endif
        bool  m_hasController = false;
        bool  m_keysOnly = false;          // playing with keyboard and mouse (no controller plugged in)
        KeyboardMouse m_keys;
        float m_time = 0.0f;
        float m_fps = 60.0f;
        const wchar_t* m_actionLabel = L"";
        float m_actionLabelTime = 0.0f;
        bool  m_xUsedForAdjust = false;

        // Sound, microphone and voice commands
        AudioSystem   m_audio;
        VoiceCommands m_voice;
        std::wstring  m_heard;            // last voice command heard
        float m_heardTime = 0.0f;
        bool  m_autoWalk = false;         // "walk forward" until "stop"
        int   m_fetchTarget = -1;         // "fetch": walk to this object and pick it up
        float m_danceTime = -1.0f;        // "dance": a short routine of moves
        float m_turnRequest = 0.0f;       // "turn left/right": radians still to turn
        bool  m_voiceCrouch = false;

        // Ninja stars: D-pad right (or say "ninja star") throws at what's under the reticle.
        std::vector<NinjaStar> m_stars;
        uint32_t m_nextId = 1;
        float m_starCooldown = 0.0f;
        float m_throwAnim = -1.0f;        // throwing arm, 0..1, -1 = idle
        bool  m_throwLeft = false;
        int   m_aimLock = -1;             // target or animal the throw will home in on
        DirectX::XMFLOAT3 m_aimPoint{ 0, 0, 0 };
        int   m_score = 0;
        int   m_starHits = 0;
        int   m_starThrows = 0;
        wchar_t m_scoreLabel[128]{};

        bool  m_voiceMuted = false;
        Theater m_theater;                // the theatre (TheatreWorld.cpp)
        float m_theaterYaw = 0.0f, m_theaterPitch = 0.06f;
        winrt::com_ptr<ID3D11Buffer> m_screenVB, m_screenIB;   // the theatre's screen
#ifdef XI_DESKTOP
        // 1.43: the browser on the theatre wall.
        WallBrowser m_wallWeb;
        bool  m_wallWebOn = false;        // the wall shows the browser (View or Tab switches back to the video)
        bool  m_wallBarFocus = false;     // typing into the bar's search / address box
        std::wstring m_wallBarText;
        float m_wallBarShow = 0.0f;       // the bar shows while the pointer or a button was used in the last seconds
        float m_wallMouseX = -1.0f, m_wallMouseY = -1.0f;
        D2D1_RECT_F m_wallBarRects[6]{};   // back, forward, reload, the box, play / pause, back to the video
        bool  m_wallBarDrawn = false;
        winrt::com_ptr<ID3D11Texture2D> m_wallTex;
        winrt::com_ptr<ID3D11ShaderResourceView> m_wallSrv;
        uint32_t m_wallTexW = 0, m_wallTexH = 0, m_wallSerial = 0;
        int   m_wallTest = -1;            // --wall-web-test: 0 waiting for the page's picture, 1 search sent, 2 keyboard search sent
        // 1.43: a keyboard on the screen for typing a search with a controller (X opens it)
        bool  m_wallPad = false;
        int   m_wallPadRow = 1, m_wallPadCol = 0;
        float m_wallPadRepeat = 0.0f;
        void  WallPadMove(int dRow, int dCol);
        void  WallPadPress();
        bool  WallPadType(wchar_t c);   // the test: picks the key for c and presses it
        float m_wallTestTime = 0.0f;
#endif
        XrHeadset m_xr;                   // 1.31: OpenXR headset on a PC
        bool  m_xrPass = false;           // drawing an eye for the headset now
        // 1.37: VR hand controllers (VrHands.cpp).
        struct VrHand
        {
            bool on = false;
            DirectX::XMFLOAT3 grip{}, aimFrom{}, aimDir{ 0, 0, -1 };   // world
            DirectX::XMFLOAT4X4 gripWorld{};
            DirectX::XMFLOAT3 velocity{};                               // world, metres per second
            float laser = 0.35f;                                        // pointer length drawn (m)
            bool laserHot = false;                                      // on something it can use
        };
        VrHand m_vr[2];
        DirectX::XMFLOAT4X4 m_xrBase{};          // headset play space -> world, from the last headset frame
        bool  m_xrBaseOk = false;
        bool  m_vrAim = false;                   // ninja stars aim along a hand's pointer, not the view
        DirectX::XMFLOAT3 m_vrAimFrom{}, m_vrAimDir{ 0, 0, -1 };
        int   m_vrHoldHand = -1;                 // the hand holding m_held
        bool  m_vrSnapReady = true;
        float m_vrStickPrev[2]{};
        bool  m_hudPointer = false;              // a pointer is on the HUD panel ...
        float m_hudPx = 0.0f, m_hudPy = 0.0f;    // ... at these screen pixels
        winrt::com_ptr<ID2D1Bitmap1>             m_xrHudBitmap;
        winrt::com_ptr<ID3D11ShaderResourceView> m_xrHudSrv;
        winrt::com_ptr<ID3D11PixelShader>        m_xrCopyPS;
        static constexpr UINT XrHudW = 1600, XrHudH = 900;
        // 1.38: the browser on the headset's panel.
        winrt::com_ptr<ID2D1Bitmap1>      m_vrWebBitmap;          // the newest picture of the page
        uint32_t m_vrWebSerial = 0, m_vrWebW = 0, m_vrWebH = 0;
        winrt::com_ptr<IDWriteTextFormat> m_vrWebFormat, m_vrWebSmall;
        float m_vrWebFormatScale = 0.0f;
        bool  m_vrWebKeys = false;               // the on-panel keyboard is showing
        bool  m_vrWebShift = false;
        bool  m_vrWebAddr = false;               // typing goes to the address bar (else to the page)
        std::wstring m_vrWebAddrText;
        int   m_vrWebHand = -1;                  // the hand pressing on the page, while its trigger is held
        bool  m_vrWebDrag = false;               // ... and moving: it scrolls instead of clicking
        float m_vrWebPressX = 0.0f, m_vrWebPressY = 0.0f, m_vrWebLastX = 0.0f, m_vrWebLastY = 0.0f;
        float m_vrWebScrollX = 0.0f, m_vrWebScrollY = 0.0f, m_vrWebScrollAtX = 0.0f, m_vrWebScrollAtY = 0.0f;
        float m_vrWebScrollWait = 0.0f;
        // Gun stock (PSVR Aim style attachment for two VR controllers): ninja stars aim along the stock.
        bool  m_vrGunStock = false;
        XiXr::GunSetup m_vrGunSetup;
        XiXr::GunRay m_vrGun;
        bool  m_vrGunLoaded = false;       // Settings: XiRo's spoken replies off
        float m_menuHeld = 0.0f;
        bool  m_menuBlock = false;        // ignore Menu until it is let go
        float m_drawAlpha = 0.0f;         // passed to the shader for glow effects
        float m_drawRim = 0.0f;
        XiRoVoice m_xiroVoice;
        std::wstring m_pendingReply;      // what XiRo will say about the command being handled
        float m_unknownCooldown = 0.0f;   // don't say "didn't catch that" too often
        XiRoTask m_task;

        struct Bike
        {
            DirectX::XMFLOAT3 pos{ 4.5f, 0.0f, 4.0f };
            float yaw = 0.3f, speed = 0.0f, lean = 0.0f, pitch = 0.0f, wheelSpin = 0.0f;
            float velY = 0.0f, lastClimb = 0.0f;
            bool  air = false;
        };
        Bike  m_bike;
        bool  m_riding = false;
        float m_bikeGas = 0.0f, m_bikeBrake = 0.0f;
        bool  m_flying = false;
        float m_flyLift = 0.0f;            // +1 climbing, -1 descending
        float m_flyTilt = 0.0f;            // XiRo leans into the flight
        float m_lastJumpPress = -10.0f;
        bool  m_superJumped = false;
        float m_yHeldGame = 0.0f;          // Y in the game: tap flies, hold for the sword
        bool  m_yLongGame = false;
        float m_drawHalf = 0.0f;          // passed to the shader: which half of a 3D video frame this eye sees
        float m_currentEye = 0.0f;        // -1 left, +1 right, 0 mono, while drawing

        // Gamebar: hold View to open.
        bool  m_gamebar = false;
        int   m_gamebarSel = 0;
        bool  m_controlsCard = false;   // 1.41.3
        bool  m_controlsAll = false;
        int   m_controlsSel = 0;
        ULONGLONG m_startHintUntil = 0;
        bool  m_cityMenu = false;          // Xi World city menu open
        int   m_citySel = 0;               // highlighted item in the menu
        uint32_t m_citySelected = 0;       // id of the placed item that is selected (glows)
        struct CityUndo { bool placed; SceneObject object; };
        std::vector<CityUndo> m_cityUndo;
        float m_undoHintTime = 0.0f;
        bool  m_resetConfirm = false;      // "Reset XiWorld?" is showing
        float m_resetConfirmTime = 0.0f;   // it closes by itself (no reset) when this runs out       // after a delete: D-pad left undoes it for a few seconds
        DirectX::XMFLOAT4X4 m_promptViewProj{};   // the first eye's view, for placing the Delete prompt
        int   m_gamebarInstalled[12]{};        // 0 unknown, 1 available, 2 not installed
        std::wstring m_gamebarStatus;
        float m_viewHeld = 0.0f;
        bool  m_viewBlock = false;
        double m_prevStickY = 0.0;

        LARGE_INTEGER m_lastTick{};
        LARGE_INTEGER m_frequency{};
        winrt::Windows::Gaming::Input::GamepadButtons m_prevButtons{};
        double m_prevLT = 0.0;
        double m_prevRT = 0.0;
    };
}

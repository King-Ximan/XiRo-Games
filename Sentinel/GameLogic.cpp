// XiRo: Sentinel - frame update, input, XiRo's moves (walk, jump, super jump, flight, the dirt bike,
// dodge), the camera, effects and settings. Weapons and the machines are in GameCombat.cpp.
#include "pch.h"
#include "Game.h"

using namespace DirectX;
using namespace winrt;
using namespace winrt::Windows::Gaming::Input;

namespace
{
    bool Has(GamepadButtons s, GamepadButtons b) { return (s & b) == b; }

    float DeadZone(double value)
    {
        float v = static_cast<float>(value);
        if (std::fabs(v) < 0.15f) return 0.0f;
        return (v < 0.0f ? -1.0f : 1.0f) * (std::fabs(v) - 0.15f) / 0.85f;
    }

    XMFLOAT3 Add(XMFLOAT3 a, XMFLOAT3 b) { return XMFLOAT3(a.x + b.x, a.y + b.y, a.z + b.z); }
    XMFLOAT3 Sub(XMFLOAT3 a, XMFLOAT3 b) { return XMFLOAT3(a.x - b.x, a.y - b.y, a.z - b.z); }
    XMFLOAT3 Mul(XMFLOAT3 a, float s) { return XMFLOAT3(a.x * s, a.y * s, a.z * s); }
    float Len(XMFLOAT3 a) { return std::sqrt(a.x * a.x + a.y * a.y + a.z * a.z); }
    float LenXZ(XMFLOAT3 a) { return std::sqrt(a.x * a.x + a.z * a.z); }
    XMFLOAT3 Norm(XMFLOAT3 a) { float l = Len(a); return l > 1e-5f ? Mul(a, 1.0f / l) : XMFLOAT3(0, 0, 0); }

    float WrapAngle(float a)
    {
        while (a > XM_PI) a -= XM_2PI;
        while (a < -XM_PI) a += XM_2PI;
        return a;
    }

    constexpr float EyeHeight = 1.62f;
    constexpr float WalkSpeed = 5.0f;
    constexpr float SprintSpeed = 8.4f;
    constexpr float JumpSpeed = 7.6f;
    constexpr float Gravity = 20.0f;
    constexpr float SuperJumpSpeed = 28.0f;      // about 20 m up
    constexpr float FlySpeed = 13.0f, FlyBoost = 26.0f;
    constexpr float BikeSpeed = 15.0f, BikeBoost = 23.0f;
    constexpr float HipFov = 1.31f, AimFov = 0.78f;
}

namespace Sentinel
{
    // ------------------------------------------------------------------ frame

    void Game::Update()
    {
        LARGE_INTEGER now;
        QueryPerformanceCounter(&now);
        float dt = static_cast<float>(now.QuadPart - m_lastTick.QuadPart) / static_cast<float>(m_freq.QuadPart);
        m_lastTick = now;
        if (dt > 0.0f) m_fps = m_fps * 0.95f + (1.0f / dt) * 0.05f;
        dt = std::min(dt, 0.05f);
        m_dt = dt;
        m_time += dt;

        // Controller, with the keyboard and mouse mixed into the same reading on a PC.
        auto pads = Gamepad::Gamepads();
        m_hasController = pads.Size() > 0;
        if (m_hasController) m_pad = pads.GetAt(0).GetCurrentReading();
        else m_pad = GamepadReading{};
        float lookK = m_aim > 0.5f ? 0.6f : 1.0f;
        if (m_keys.Merge(m_pad, dt, 2.6f * m_lookSpeed * lookK, 1.9f * m_lookSpeed * lookK)) m_hasController = true;
        if (m_keys.TakeHeadsetKey()) { m_voiceHeard.clear(); Reply(SetHeadset(!m_xr.Active())); }
        if (m_keys.TakeRecenterKey()) { m_voiceHeard.clear(); Reply(RecenterHeadset()); }
        int key = m_keys.TakeWeaponKey();
        if (key >= 1 && key <= 4 && m_state == State::Playing) SelectWeapon(static_cast<Weapon>(key - 1), false);
        if ((key == 5 || key == 6) && m_state == State::Playing) NextWeapon(key == 5 ? 1 : -1);
        UpdateHeadLook();
        UpdateXrHands(dt);   // 0.2: VR controllers and the gun stock (PC headset)
        m_pressed = m_pad.Buttons & ~m_prevButtons;
        m_ltPressed = m_pad.LeftTrigger > 0.5 && m_prevLT <= 0.5;
        m_rtPressed = m_pad.RightTrigger > 0.5 && m_prevRT <= 0.5;
        m_worldTime += dt;

        UpdateVoice(dt);
        HandleInput(dt);

        if (m_state == State::Playing)
        {
            UpdatePlayer(dt);
            UpdateThrusters(dt);
            UpdateWeapons(dt);
            UpdateEnemies(dt);
            UpdateBolts(dt);
            UpdateStars(dt);
            UpdatePickups(dt);
            UpdateTargets(dt);
            UpdateMode(dt);
        }
        else if (m_state == State::Title || m_state == State::Briefing)
        {
            m_titleTime += dt;
        }
        else if (m_state == State::Result)
        {
            m_resultTime += dt;
        }
        else if (m_state == State::Credits)
        {
            m_creditsTime += dt;
            if (m_creditsTime > 22.0f) { m_state = State::Title; m_menu = 0; }
        }

        if (m_state != State::Paused) UpdateEffects(dt);
        UpdateCamera(dt);

        // Lines: voiced, and on screen only with subtitles on.
        if (!m_lines.empty())
        {
            m_lineTime += dt;
            if (m_lineTime > m_lines.front().time)
            {
                m_lines.erase(m_lines.begin());
                m_lineTime = 0.0f;
                m_spokenLine = nullptr;
            }
        }
        m_objectiveFlash = std::max(0.0f, m_objectiveFlash - dt);
        SpeakLines();

        m_fade += (m_fadeTarget - m_fade) * std::min(1.0f, dt * 2.5f);

        // Ambience: light rain, the city's hum, and an alarm under the Warden.
        bool boss = false;
        for (auto const& e : m_enemies) if (e.alive && e.kind == EnemyKind::Warden) { boss = true; break; }
        m_audio.SetLoop(Loop::Rain, m_state == State::Paused ? 0.12f : 0.4f * m_wetness, 1.0f);
        m_audio.SetLoop(Loop::Hum, m_state == State::Title ? 0.25f : 0.18f, 1.0f);
        m_audio.SetLoop(Loop::Alarm, boss && m_state == State::Playing ? 0.35f : 0.0f, 1.0f);

        m_hadController = m_hasController;
        m_prevButtons = m_pad.Buttons;
        m_prevLT = m_pad.LeftTrigger;
        m_prevRT = m_pad.RightTrigger;
        m_prevLX = static_cast<float>(m_pad.LeftThumbstickX);
        m_prevLY = static_cast<float>(m_pad.LeftThumbstickY);

        UpdateDynamicResolution();
    }

    // ------------------------------------------------------------------ input

    void Game::HandleInput(float dt)
    {
        auto pressed = [&](GamepadButtons b) { return Has(m_pressed, b); };
        auto held = [&](GamepadButtons b) { return Has(m_pad.Buttons, b); };

        float ly = static_cast<float>(m_pad.LeftThumbstickY);
        float lx = static_cast<float>(m_pad.LeftThumbstickX);
        bool menuUp = pressed(GamepadButtons::DPadUp) || (ly > 0.6f && m_prevLY <= 0.6f);
        bool menuDown = pressed(GamepadButtons::DPadDown) || (ly < -0.6f && m_prevLY >= -0.6f);
        bool menuLeft = pressed(GamepadButtons::DPadLeft) || (lx < -0.6f && m_prevLX >= -0.6f);
        bool menuRight = pressed(GamepadButtons::DPadRight) || (lx > 0.6f && m_prevLX <= 0.6f);

        switch (m_state)
        {
        case State::Title:
        {
            // Campaign (mission picked with left / right), Wave defense, Target range, Settings.
            const int items = 4;
            if (menuUp) { m_menu = (m_menu + items - 1) % items; m_audio.Play(Sfx::MenuMove); }
            if (menuDown) { m_menu = (m_menu + 1) % items; m_audio.Play(Sfx::MenuMove); }
            if (m_menu == 0 && (menuLeft || menuRight))
            {
                int open = std::min(2, m_unlocked);
                m_titleMode = (m_titleMode + (menuRight ? 1 : open)) % (open + 1);
                m_audio.Play(Sfx::MenuMove);
            }
            if (pressed(GamepadButtons::A) || pressed(GamepadButtons::Menu))
            {
                m_audio.Play(Sfx::Confirm);
                if (m_menu == 0) StartMode(Mode::Campaign, std::min(m_titleMode, m_unlocked));
                else if (m_menu == 1) StartMode(Mode::Waves, 0);
                else if (m_menu == 2) StartMode(Mode::Range, 0);
                else { m_settingsFrom = State::Title; m_settingsItem = 0; m_state = State::Settings; }
            }
            return;
        }
        case State::Briefing:
        {
            if (pressed(GamepadButtons::A) || pressed(GamepadButtons::Menu)) { m_audio.Play(Sfx::Confirm); BeginPlay(); }
            if (pressed(GamepadButtons::B)) { m_lines.clear(); m_state = State::Title; m_menu = 0; m_audio.Play(Sfx::MenuMove); }
            return;
        }
        case State::Paused:
        {
            const int items = 4;   // Resume, Restart, Settings, Quit to title
            if (menuUp) { m_menu = (m_menu + items - 1) % items; m_audio.Play(Sfx::MenuMove); }
            if (menuDown) { m_menu = (m_menu + 1) % items; m_audio.Play(Sfx::MenuMove); }
            if (m_controllerLost && m_hasController) m_controllerLost = false;
            if (pressed(GamepadButtons::B) || pressed(GamepadButtons::Menu)) { m_state = State::Playing; return; }
            if (pressed(GamepadButtons::A))
            {
                m_audio.Play(Sfx::Confirm);
                switch (m_menu)
                {
                case 0: m_state = State::Playing; break;
                case 1: StartMode(m_playMode, m_mission); BeginPlay(); break;
                case 2: m_settingsFrom = State::Paused; m_settingsItem = 0; m_state = State::Settings; break;
                default: SaveProgress(); m_lines.clear(); m_enemies.clear(); m_state = State::Title; m_menu = 0; break;
                }
            }
            return;
        }
        case State::Settings:
        {
            int items = SettingsCount();
            if (menuUp) { m_settingsItem = (m_settingsItem + items - 1) % items; m_audio.Play(Sfx::MenuMove); }
            if (menuDown) { m_settingsItem = (m_settingsItem + 1) % items; m_audio.Play(Sfx::MenuMove); }
            bool back = pressed(GamepadButtons::B) || (pressed(GamepadButtons::A) && m_settingsItem == items - 1);
            if (back) { SaveProgress(); m_state = m_settingsFrom; m_audio.Play(Sfx::Confirm); return; }
            if (m_settingsItem == 1)
            {
                if (held(GamepadButtons::DPadLeft)) m_eyeSeparation = std::max(0.0f, m_eyeSeparation - 0.05f * dt);
                if (held(GamepadButtons::DPadRight)) m_eyeSeparation = std::min(0.2f, m_eyeSeparation + 0.05f * dt);
            }
            else
            {
                int dir = pressed(GamepadButtons::DPadLeft) ? -1 : ((pressed(GamepadButtons::DPadRight) || pressed(GamepadButtons::A)) ? 1 : 0);
                if (dir != 0) { AdjustSetting(m_settingsItem, dir); m_audio.Play(Sfx::MenuMove); }
            }
            return;
        }
        case State::Result:
        {
            if (m_resultTime < 1.0f) return;
            if (pressed(GamepadButtons::A) || pressed(GamepadButtons::Menu))
            {
                m_audio.Play(Sfx::Confirm);
                // Campaign: on to the next mission (or the credits); otherwise play again.
                if (m_playMode == Mode::Campaign && m_resultSuccess)
                {
                    if (m_mission >= 2) { m_state = State::Credits; m_creditsTime = 0.0f; }
                    else StartMode(Mode::Campaign, m_mission + 1);
                }
                else StartMode(m_playMode, m_mission);
            }
            if (pressed(GamepadButtons::B)) { m_state = State::Title; m_menu = 0; m_audio.Play(Sfx::MenuMove); }
            return;
        }
        case State::Credits:
        {
            if (pressed(GamepadButtons::A) || pressed(GamepadButtons::B) || pressed(GamepadButtons::Menu)) m_creditsTime = 100.0f;
            return;
        }
        default:
            break;
        }

        // ---- Playing
        if (pressed(GamepadButtons::Menu)) { m_state = State::Paused; m_menu = 0; m_audio.Play(Sfx::MenuMove); return; }
        if (m_hadController && !m_hasController)
        {
            m_controllerLost = true;
            m_state = State::Paused;
            m_menu = 0;
            return;
        }
        if (m_respawnTimer > 0.0f) return;

        // Aim down the sights with LT (slower look); not in the headset, where your head aims.
        m_aimHeld = m_pad.LeftTrigger > 0.35 && !m_xr.Running() && m_weapon != Weapon::Sword && !m_onBike;
        float aimLook = 1.0f - 0.45f * m_aim;

        // Aim assist (controller): the look slows a little over a machine.
        float assist = 1.0f;
        if (m_aimAssist && !m_keys.Captured())
        {
            float d = 0.0f; bool weak = false;
            if (RayEnemies(m_camPos, m_camFwd, 80.0f, d, weak) >= 0) assist = 0.6f;
        }

        m_yaw += DeadZone(m_pad.RightThumbstickX) * 2.6f * dt * aimLook * assist * m_lookSpeed;
        m_pitch += DeadZone(m_pad.RightThumbstickY) * 1.9f * dt * aimLook * assist * m_lookSpeed * (m_invertY ? -1.0f : 1.0f);
        m_pitch = std::clamp(m_pitch, -1.35f, 1.35f);
        if (m_xrLook) m_pitch = std::clamp(m_headPitch, -1.35f, 1.35f);
        if (m_xr.Active() && pressed(GamepadButtons::DPadLeft)) Reply(RecenterHeadset());

        // A jumps; twice quickly fires the thrusters for a super jump.
        if (pressed(GamepadButtons::A) && !m_flying)
        {
            bool doublePress = m_time - m_lastJumpPress < 0.35f;
            m_lastJumpPress = m_time;
            if (doublePress && !m_grounded) { SuperJump(); m_lastJumpPress = -10.0f; }
            else if (m_grounded) { m_vel.y = m_onBike ? JumpSpeed * 1.15f : JumpSpeed; m_grounded = false; m_audio.Play(Sfx::Jump); }
        }
        if (pressed(GamepadButtons::B) && !m_flying && !m_onBike) StartDodge();
        if (pressed(GamepadButtons::Y)) ToggleFlight();
        if (pressed(GamepadButtons::DPadUp)) ToggleBike();
        if (pressed(GamepadButtons::DPadDown)) VisorPulse();
        if (pressed(GamepadButtons::DPadRight)) Reload();
        if (pressed(GamepadButtons::X)) Slash();                           // the sword, whatever is in hand
        if (pressed(GamepadButtons::RightShoulder)) NextWeapon(1);
        if (pressed(GamepadButtons::LeftShoulder)) ThrowStar();             // a quick ninja star
        if (pressed(GamepadButtons::View) || pressed(GamepadButtons::RightThumbstick)) m_thirdPerson = !m_thirdPerson;

        // RT fires (held for the rifle).
        m_fireHeld = m_pad.RightTrigger > 0.4 || m_voiceFire;
        if (m_rtPressed && m_weapon != Weapon::Rifle) Fire();
    }

    // ------------------------------------------------------------------ super jump, flight, dirt bike

    void Game::SuperJump()
    {
        if (m_superUsed || m_flying) return;
        m_superUsed = true;
        m_softLanding = true;
        m_grounded = false;
        m_vel.y = SuperJumpSpeed;
        m_dodge = -1.0f;
        m_thrust = 1.0f;
        Sparks(Add(m_pos, XMFLOAT3(0, 0.1f, 0)), XMFLOAT3(0.3f, 0.8f, 1.0f), 50, 5.0f);
        m_audio.Play(Sfx::Burst, 0.6f, 1.5f);
        m_audio.Play(Sfx::Jump, 1.0f, 0.7f);
        m_shake = std::max(m_shake, 0.3f);
    }

    void Game::ToggleFlight()
    {
        if (m_flying)
        {
            m_flying = false;
            m_softLanding = true;
            m_audio.Play(Sfx::Land, 0.4f, 1.4f);
            return;
        }
        if (m_onBike) ToggleBike();
        m_flying = true;
        m_grounded = false;
        m_dodge = -1.0f;
        m_vel.y = std::max(m_vel.y, 5.0f);
        m_thrust = 1.0f;
        Sparks(Add(m_pos, XMFLOAT3(0, 0.1f, 0)), XMFLOAT3(0.3f, 0.8f, 1.0f), 40, 4.0f);
        m_audio.Play(Sfx::Thrusters, 0.6f, 1.0f);
        m_shake = std::max(m_shake, 0.15f);
    }

    void Game::ToggleBike()
    {
        if (m_onBike)
        {
            m_onBike = false;
            Sparks(Add(m_pos, XMFLOAT3(0, 0.6f, 0)), XMFLOAT3(0.3f, 0.8f, 1.0f), 30, 3.0f);
            m_audio.Play(Sfx::Land, 0.5f, 0.8f);
            return;
        }
        if (m_flying) { m_flying = false; m_softLanding = true; }
        m_onBike = true;
        m_bikeYaw = m_yaw;
        m_bikeLean = 0.0f;
        m_dodge = -1.0f;
        Sparks(Add(m_pos, XMFLOAT3(0, 0.6f, 0)), XMFLOAT3(0.3f, 0.8f, 1.0f), 50, 3.5f);
        m_audio.Play(Sfx::Thrusters, 0.45f, 0.7f);
    }

    void Game::LeaveMoves()
    {
        if (m_flying) { m_flying = false; m_softLanding = true; }
        m_onBike = false;
    }

    void Game::UpdateThrusters(float dt)
    {
        bool braking = m_softLanding && !m_grounded && m_vel.y < -6.0f;
        bool rising = m_softLanding && !m_grounded && m_vel.y > 8.0f;
        float want = m_flying ? 0.6f + 0.4f * std::min(1.0f, Len(m_vel) / 20.0f) : ((braking || rising) ? 1.0f : 0.0f);
        m_thrust += (want - m_thrust) * std::min(1.0f, dt * 8.0f);
        if (m_thrust < 0.05f || m_state != State::Playing) return;

        m_thrustPuff += dt * 120.0f * m_thrust;
        float yaw = XM_PI - m_yaw;
        XMFLOAT3 side(std::cos(yaw) * 0.1f, 0.0f, -std::sin(yaw) * 0.1f);
        while (m_thrustPuff >= 1.0f)
        {
            m_thrustPuff -= 1.0f;
            Particle p;
            p.pos = Add(Add(m_pos, Rand() < 0.5f ? side : Mul(side, -1.0f)), XMFLOAT3(Rand(-0.03f, 0.03f), 0.04f, Rand(-0.03f, 0.03f)));
            p.vel = Add(Mul(m_vel, 0.3f), XMFLOAT3(Rand(-0.6f, 0.6f), -Rand(5.0f, 9.0f) * m_thrust, Rand(-0.6f, 0.6f)));
            p.drag = 3.0f;
            p.size = Rand(0.05f, 0.11f) * (0.6f + 0.4f * m_thrust);
            p.kind = PGlow;
            float hot = Rand();
            p.color = XMFLOAT4(0.5f + 1.5f * hot, 1.2f + 1.0f * hot, 2.6f, 1.0f);
            p.life = p.maxLife = Rand(0.15f, 0.32f);
            m_particles.push_back(p);
        }
    }

    void Game::StartDodge()
    {
        if (m_dodge >= 0.0f || m_flying || m_onBike) return;
        float sx = DeadZone(m_pad.LeftThumbstickX), sy = DeadZone(m_pad.LeftThumbstickY);
        float sinY = std::sin(m_yaw), cosY = std::cos(m_yaw);
        XMFLOAT3 dir(sinY * sy + cosY * sx, 0.0f, -cosY * sy + sinY * sx);
        if (LenXZ(dir) < 0.2f) dir = XMFLOAT3(-sinY, 0.0f, cosY);   // back-step
        m_dodgeDir = Norm(dir);
        m_dodge = 0.0f;
        m_audio.Play(Sfx::Dodge);
    }

    // ------------------------------------------------------------------ XiRo

    void Game::UpdatePlayer(float dt)
    {
        if (m_respawnTimer > 0.0f)
        {
            m_respawnTimer -= dt;
            if (m_respawnTimer <= 0.0f) Respawn();
            return;
        }

        float sx = DeadZone(m_pad.LeftThumbstickX), sy = DeadZone(m_pad.LeftThumbstickY);
        bool sprint = Has(m_pad.Buttons, GamepadButtons::LeftThumbstick) && m_aim < 0.5f;
        float sinY = std::sin(m_yaw), cosY = std::cos(m_yaw);
        XMFLOAT3 wish(sinY * sy + cosY * sx, 0.0f, -cosY * sy + sinY * sx);
        float amount = std::min(1.0f, LenXZ(wish));
        float speed = (sprint ? SprintSpeed : WalkSpeed) * (1.0f - 0.4f * m_aim);
        XMFLOAT3 target = Mul(wish, speed);

        float fallSpeed = 0.0f;
        if (m_flying)
        {
            float cosP = std::cos(m_pitch), sinP = std::sin(m_pitch);
            XMFLOAT3 fwd(sinY * cosP, sinP, -cosY * cosP), right(cosY, 0.0f, sinY);
            float climb = (Has(m_pad.Buttons, GamepadButtons::A) ? 1.0f : 0.0f) - (Has(m_pad.Buttons, GamepadButtons::B) ? 1.0f : 0.0f);
            float fly = sprint ? FlyBoost : FlySpeed;
            XMFLOAT3 aim = Add(Add(Mul(fwd, sy * fly), Mul(right, sx * fly)), XMFLOAT3(0.0f, climb * 9.0f, 0.0f));
            float rate = std::min(1.0f, 3.0f * dt);
            m_vel = Add(m_vel, Mul(Sub(aim, m_vel), rate));
            m_vel.y += std::sin(m_time * 2.3f) * 0.25f * dt;
            m_pos = Add(m_pos, Mul(m_vel, dt));
            PushOut(m_pos, 0.35f);
            float floor = SupportHeight(m_pos, 0.3f);
            if (m_pos.y < floor) { m_pos.y = floor; m_vel.y = std::max(0.0f, m_vel.y); }
            if (m_pos.y > 120.0f) { m_pos.y = 120.0f; m_vel.y = std::min(0.0f, m_vel.y); }
            m_grounded = false;
            amount = 0.0f;
        }
        else
        {
            float traction = m_grounded ? 14.0f : 3.5f;
            if (m_onBike)
            {
                target = Mul(wish, sprint ? BikeBoost : BikeSpeed);
                traction = m_grounded ? 2.6f : 0.8f;
            }
            m_vel.x += (target.x - m_vel.x) * std::min(1.0f, traction * dt);
            m_vel.z += (target.z - m_vel.z) * std::min(1.0f, traction * dt);

            if (m_dodge >= 0.0f)
            {
                m_dodge += dt / 0.3f;
                m_vel.x = m_dodgeDir.x * 16.0f;
                m_vel.z = m_dodgeDir.z * 16.0f;
                if (m_dodge >= 1.0f) { m_dodge = -1.0f; m_vel.x *= 0.3f; m_vel.z *= 0.3f; }
            }

            m_vel.y -= Gravity * dt;
            if (m_softLanding && m_vel.y < -11.0f) m_vel.y += (-11.0f - m_vel.y) * std::min(1.0f, 6.0f * dt);
            fallSpeed = -m_vel.y;
            m_pos.x += m_vel.x * dt;
            m_pos.z += m_vel.z * dt;
            m_pos.y += m_vel.y * dt;
            PushOut(m_pos, 0.35f);

            float support = SupportHeight(m_pos, 0.3f);
            if (m_pos.y <= support)
            {
                if (!m_grounded && fallSpeed > 6.0f) m_audio.Play(Sfx::Land, std::min(1.0f, fallSpeed / 16.0f));
                if (!m_grounded && fallSpeed > 30.0f && !m_softLanding) DamagePlayer((fallSpeed - 30.0f) * 2.0f, m_pos);
                m_pos.y = support;
                m_vel.y = 0.0f;
                m_grounded = true;
                m_softLanding = false;
                m_superUsed = false;
            }
            else if (m_grounded && m_pos.y - support < 0.35f && m_vel.y <= 0.0f)
            {
                m_pos.y = support;
                m_vel.y = 0.0f;
            }
            else
            {
                m_grounded = false;
            }

            if (m_onBike)
            {
                float speedXZ = LenXZ(m_vel);
                float turn = 0.0f;
                if (speedXZ > 0.8f)
                {
                    float heading = std::atan2(m_vel.x, -m_vel.z);
                    float diff = WrapAngle(heading - m_bikeYaw);
                    float step = diff * std::min(1.0f, dt * 6.0f);
                    m_bikeYaw = WrapAngle(m_bikeYaw + step);
                    turn = step / std::max(dt, 1e-4f);
                }
                float lean = std::clamp(-turn * speedXZ * 0.035f, -0.6f, 0.6f);
                m_bikeLean += (lean - m_bikeLean) * std::min(1.0f, dt * 5.0f);
                float along = m_vel.x * std::sin(m_bikeYaw) - m_vel.z * std::cos(m_bikeYaw);
                m_bikeWheel += along * dt / 0.33f;
                amount = 0.0f;
            }
        }

        // Out of the city (off the edge of Xi World): back to the last checkpoint.
        if (m_pos.y < -40.0f)
        {
            DamagePlayer(10.0f, m_pos);
            if (m_health > 0.0f) { m_respawnTimer = 0.6f; m_fadeTarget = 1.0f; }
            return;
        }

        m_moveAmount += (amount * (sprint ? 1.3f : 1.0f) * (m_grounded ? 1.0f : 0.2f) - m_moveAmount) * std::min(1.0f, 8.0f * dt);
        m_walkPhase += dt * (7.0f + (sprint ? 3.0f : 0.0f)) * m_moveAmount;

        // XiRo's shell repairs itself after five seconds without damage.
        m_hurtTime += dt;
        if (m_hurtTime > 5.0f) m_health = std::min(100.0f, m_health + 8.0f * dt);
        m_damageFlash = std::max(0.0f, m_damageFlash - dt * 1.5f);
        m_hurtShow = std::max(0.0f, m_hurtShow - dt);
    }

    void Game::UpdateCamera(float dt)
    {
        m_shake = std::max(0.0f, m_shake - dt * 1.8f);
        if (m_reduceFlashes) m_shake = std::min(m_shake, 0.25f);
        bool cinematic = m_state == State::Title || m_state == State::Briefing || m_state == State::Credits ||
                         (m_state == State::Settings && m_settingsFrom == State::Title) || (m_state == State::Result && m_resultTime > 0.6f);
        // Aim down the sights: a narrower view.
        m_aim += ((m_aimHeld && m_state == State::Playing ? 1.0f : 0.0f) - m_aim) * std::min(1.0f, dt * 12.0f);
        m_fovY = HipFov + (AimFov - HipFov) * m_aim;
        if (cinematic)
        {
            // A slow orbit over the plaza and the Sentinel spire.
            m_fovY = HipFov;
            float t = m_time;
            XMFLOAT3 focus = Add(m_spire, XMFLOAT3(0, 14.0f, 0));
            float radius = m_state == State::Credits ? 95.0f : 70.0f, height = m_state == State::Credits ? 50.0f : 26.0f, speed = 0.05f;
            XMFLOAT3 eye(focus.x + std::cos(t * speed) * radius, focus.y + height, focus.z + std::sin(t * speed) * radius);
            m_camPos = eye;
            m_camFwd = Norm(Sub(focus, eye));
            m_viewYaw = std::atan2(m_camFwd.x, -m_camFwd.z);
            return;
        }

        float aimYaw = m_yaw + (m_xrLook ? m_headYaw : 0.0f);
        float cosP = std::cos(m_pitch), sinP = std::sin(m_pitch);
        XMFLOAT3 fwd(std::sin(aimYaw) * cosP, sinP, -std::cos(aimYaw) * cosP);
        m_camFwd = fwd;
        m_viewYaw = m_yaw;

        bool headset = m_xr.Running();
        float bob = headset ? 0.0f : std::sin(m_walkPhase * 2.0f) * 0.035f * m_moveAmount * (1.0f - 0.7f * m_aim);
        XMFLOAT3 eye(m_pos.x, m_pos.y + EyeHeight + bob - (m_dodge >= 0.0f ? 0.35f * std::sin(m_dodge * XM_PI) : 0.0f) - (m_onBike ? 0.2f : 0.0f), m_pos.z);

        m_camBlend += ((m_thirdPerson ? 1.0f : 0.0f) - m_camBlend) * std::min(1.0f, dt * 6.0f);
        if (m_camBlend > 0.01f)
        {
            // Third person for streaming: over XiRo's right shoulder, stopping at walls; closer when aiming.
            XMFLOAT3 pull = m_xrLook ? XMFLOAT3(std::sin(m_yaw), 0.0f, -std::cos(m_yaw)) : fwd;
            XMFLOAT3 right = Norm(XMFLOAT3(-pull.z, 0.0f, pull.x));
            XMFLOAT3 pivot = Add(eye, Add(Mul(right, 0.6f * m_camBlend), XMFLOAT3(0, -0.05f, 0)));
            float want = (3.4f - 1.6f * m_aim) * m_camBlend;
            float dist = want;
            for (int i = 1; i <= 10; ++i)
            {
                float d = want * i / 10.0f;
                XMFLOAT3 p = Sub(pivot, Mul(pull, d));
                bool blocked = false;
                for (auto const& c : m_colliders)
                    if (!c.stepUp && p.x > c.x0 - 0.2f && p.x < c.x1 + 0.2f && p.z > c.z0 - 0.2f && p.z < c.z1 + 0.2f && p.y > c.bottom && p.y < c.top + 0.2f) { blocked = true; break; }
                if (blocked) { dist = want * (i - 1) / 10.0f; break; }
            }
            eye = Sub(pivot, Mul(pull, dist));
        }
        if (m_shake > 0.0f && !headset)
        {
            float s = m_shake * m_shake * 0.25f;
            eye.x += (Rand() - 0.5f) * s;
            eye.y += (Rand() - 0.5f) * s;
            eye.z += (Rand() - 0.5f) * s;
        }
        m_camPos = eye;
    }

    void Game::DamagePlayer(float amount, XMFLOAT3 from)
    {
        if (m_dodge >= 0.0f || m_respawnTimer > 0.0f || m_state != State::Playing || m_playMode == Mode::Range) return;
        m_health -= amount;
        m_hurtTime = 0.0f;
        m_damageFlash = std::min(1.0f, m_damageFlash + amount / 30.0f);
        m_shake = std::max(m_shake, 0.35f);
        XMFLOAT3 d = Sub(from, m_pos);
        if (LenXZ(d) > 0.5f) { m_hurtYaw = WrapAngle(std::atan2(d.x, -d.z) - m_yaw - (m_xrLook ? m_headYaw : 0.0f)); m_hurtShow = 1.2f; }
        m_audio.Play(Sfx::Hurt, 0.8f, Rand(0.9f, 1.1f));
        if (m_health <= 0.0f)
        {
            m_health = 0.0f;
            m_respawnTimer = 2.2f;
            m_fadeTarget = 1.0f;
            LeaveMoves();
            Say(L"XiRo", m_playMode == Mode::Waves ? L"Shell breached. I'm going down." : L"Shell breached. Rebooting at the last checkpoint.", 2.5f);
        }
    }

    // ------------------------------------------------------------------ effects

    void Game::Sparks(XMFLOAT3 pos, XMFLOAT3 color, int count, float power)
    {
        for (int i = 0; i < count; ++i)
        {
            Particle p;
            p.pos = pos;
            p.vel = Mul(Norm(XMFLOAT3(Rand(-1, 1), Rand(-0.3f, 1.0f), Rand(-1, 1))), power * Rand(0.4f, 1.0f));
            p.gravity = 6.0f;
            p.drag = 1.0f;
            p.size = Rand(0.03f, 0.07f);
            p.kind = PStreak;
            p.color = XMFLOAT4(color.x * 2.0f, color.y * 2.0f, color.z * 2.0f, 1.0f);
            p.life = p.maxLife = Rand(0.3f, 0.8f);
            m_particles.push_back(p);
        }
    }

    void Game::Shards(XMFLOAT3 pos, int count, float power, XMFLOAT3 color)
    {
        for (int i = 0; i < count; ++i)
        {
            Debris d;
            d.pos = pos;
            d.vel = Mul(Norm(XMFLOAT3(Rand(-1, 1), Rand(0.2f, 1.2f), Rand(-1, 1))), power * Rand(0.4f, 1.0f));
            d.spin = XMFLOAT3(Rand(-9, 9), Rand(-9, 9), Rand(-9, 9));
            float s = Rand(0.08f, 0.3f);
            d.scale = XMFLOAT3(s, s * Rand(0.2f, 0.6f), s * Rand(0.5f, 1.2f));
            d.color = color;
            d.mesh = Rand() < 0.7f ? MeshKind::Cube : MeshKind::Cylinder;
            d.surface = SurfSolid;
            d.emissive = 0.0f;
            d.life = Rand(3.0f, 6.0f);
            m_debris.push_back(d);
        }
        if (m_debris.size() > 400) m_debris.erase(m_debris.begin(), m_debris.begin() + (m_debris.size() - 400));
    }

    void Game::Shockwave(XMFLOAT3 pos, float radius, XMFLOAT3 color)
    {
        for (int i = 0; i < 48; ++i)
        {
            float a = i * XM_2PI / 48.0f;
            Particle p;
            p.pos = XMFLOAT3(pos.x, pos.y + 0.2f, pos.z);
            p.vel = XMFLOAT3(std::cos(a) * radius * 2.5f, Rand(0.0f, 1.0f), std::sin(a) * radius * 2.5f);
            p.drag = 3.0f;
            p.size = 0.25f;
            p.kind = PStreak;
            p.color = XMFLOAT4(color.x * 2.5f, color.y * 2.5f, color.z * 2.5f, 1.0f);
            p.life = p.maxLife = 0.45f;
            m_particles.push_back(p);
        }
        Particle flash;
        flash.pos = Add(pos, XMFLOAT3(0, 0.5f, 0));
        flash.size = radius * 1.2f;
        flash.color = XMFLOAT4(color.x * 2.0f, color.y * 2.0f, color.z * 2.0f, 1.0f);
        flash.life = flash.maxLife = 0.3f;
        m_particles.push_back(flash);
    }

    // A machine coming apart: a fireball, sparks, smoke and parts.
    void Game::Explosion(XMFLOAT3 pos, float size)
    {
        int n = static_cast<int>(40 * size);
        for (int i = 0; i < n; ++i)
        {
            Particle p;
            p.pos = Add(pos, XMFLOAT3(Rand(-0.3f, 0.3f) * size, Rand(-0.3f, 0.3f) * size, Rand(-0.3f, 0.3f) * size));
            p.vel = Mul(Norm(XMFLOAT3(Rand(-1, 1), Rand(-0.2f, 1.3f), Rand(-1, 1))), Rand(1.0f, 5.0f) * size);
            p.drag = 2.5f;
            p.gravity = -1.0f;
            p.size = Rand(0.25f, 0.6f) * size;
            p.kind = PGlow;
            float hot = Rand();
            p.color = XMFLOAT4(2.4f + 1.2f * hot, 0.9f + 0.9f * hot, 0.25f + 0.3f * hot, 1.0f);
            p.life = p.maxLife = Rand(0.25f, 0.6f);
            m_particles.push_back(p);
        }
        for (int i = 0; i < n / 2; ++i)
        {
            // Smoke: dark and slow, lingering.
            Particle s;
            s.pos = Add(pos, XMFLOAT3(Rand(-0.4f, 0.4f) * size, Rand(0.0f, 0.4f) * size, Rand(-0.4f, 0.4f) * size));
            s.vel = XMFLOAT3(Rand(-0.8f, 0.8f), Rand(0.8f, 2.2f), Rand(-0.8f, 0.8f));
            s.drag = 0.8f;
            s.size = Rand(0.5f, 1.1f) * size;
            s.kind = PSmoke;
            s.color = XMFLOAT4(0.05f, 0.05f, 0.06f, 0.5f);
            s.life = s.maxLife = Rand(1.0f, 2.2f);
            m_particles.push_back(s);
        }
        Sparks(pos, XMFLOAT3(1.0f, 0.6f, 0.2f), static_cast<int>(30 * size), 9.0f * size);
        Particle flash;
        flash.pos = pos;
        flash.size = 3.5f * size;
        flash.color = XMFLOAT4(3.0f, 1.6f, 0.6f, 1.0f);
        flash.life = flash.maxLife = 0.18f;
        m_particles.push_back(flash);
        m_lights.push_back({ pos, 10.0f * size, XMFLOAT3(3.0f, 1.5f, 0.5f) });
        float d = Len(Sub(pos, m_pos));
        m_shake = std::max(m_shake, std::clamp(1.2f * size - d * 0.03f, 0.0f, 1.0f));
        m_audio.Play(Sfx::Explosion, std::clamp(1.2f - d * 0.015f, 0.25f, 1.0f), Rand(0.85f, 1.1f) / std::sqrt(size));
    }

    void Game::UpdateEffects(float dt)
    {
        for (auto& p : m_particles)
        {
            if (p.life <= 0.0f) continue;
            p.life -= dt;
            p.vel.y -= p.gravity * dt;
            float drag = std::exp(-p.drag * dt);
            p.vel = Mul(p.vel, drag);
            p.pos = Add(p.pos, Mul(p.vel, dt));
        }
        m_particles.erase(std::remove_if(m_particles.begin(), m_particles.end(), [](Particle const& p) { return p.life <= 0.0f; }), m_particles.end());
        if (m_particles.size() > 6000) m_particles.erase(m_particles.begin(), m_particles.begin() + (m_particles.size() - 6000));

        for (auto& d : m_debris)
        {
            d.life -= dt;
            d.vel.y -= 14.0f * dt;
            d.pos = Add(d.pos, Mul(d.vel, dt));
            d.rot = Add(d.rot, Mul(d.spin, dt));
            float g = SupportHeight(Add(d.pos, XMFLOAT3(0, 0.3f, 0)), 0.05f);
            if (d.pos.y < g)
            {
                d.pos.y = g;
                d.vel = XMFLOAT3(d.vel.x * 0.5f, -d.vel.y * 0.3f, d.vel.z * 0.5f);
                d.spin = Mul(d.spin, 0.6f);
            }
        }
        m_debris.erase(std::remove_if(m_debris.begin(), m_debris.end(), [](Debris const& d) { return d.life <= 0.0f; }), m_debris.end());

        for (auto& t : m_tracers) t.life -= dt;
        m_tracers.erase(std::remove_if(m_tracers.begin(), m_tracers.end(), [](Tracer const& t) { return t.life <= 0.0f; }), m_tracers.end());

        // Distant lightning now and then (the storm is far off over the city).
        m_lightning = std::max(0.0f, m_lightning - dt * 4.0f);
        m_nextLightning -= dt;
        if (m_nextLightning <= 0.0f)
        {
            m_lightning = m_reduceFlashes ? 0.15f : 0.55f;
            m_nextLightning = Rand(14.0f, 30.0f);
            m_audio.Play(Sfx::Thunder, 0.45f, Rand(0.8f, 1.1f));
        }
        m_overclockLook = std::max(0.0f, m_overclockLook - dt * 0.3f);
        m_scan += ((m_visor > 0.0f && m_state == State::Playing ? 1.0f : 0.0f) - m_scan) * std::min(1.0f, dt * 5.0f);
    }

    // ------------------------------------------------------------------ settings

    int Game::SettingsCount() const { return 13; }

    void Game::SettingLabel(int item, wchar_t* out, size_t size) const
    {
        const wchar_t* screens[4] = { L"Full screen", L"3D glasses (side-by-side)",
            L"3D TV, side-by-side (set the TV to SBS 3D)", L"3D TV, top/bottom (set the TV to TAB 3D)" };
        const wchar_t* stereo = screens[std::clamp(m_screenSetup, 0, 3)];
        const wchar_t* quality = m_quality == Quality::Auto ? L"Auto (best for this device)" : (m_quality == Quality::Fidelity ? L"Fidelity" : L"Performance");
        const wchar_t* res[4] = { L"Auto (follows the TV)", L"1080p", L"1440p", L"2160p (4K)" };
        switch (item)
        {
        case 0: swprintf_s(out, size, L"Screen: %s", stereo); break;
        case 1: swprintf_s(out, size, m_screenSetup == 0 ? L"3D depth: %.0f mm (used when Screen is set to 3D)" : L"3D depth: %.0f mm (hold ← →)", m_eyeSeparation * 1000.0f); break;
        case 2: swprintf_s(out, size, L"Graphics: %s", quality); break;
        case 3: swprintf_s(out, size, L"Output resolution: %s · now %ux%u", res[std::clamp(m_outputRes, 0, 3)], m_width, m_height); break;
        case 4: swprintf_s(out, size, L"Subtitles: %s", m_subtitles == 0 ? L"off (voices only)" : (m_subtitles == 1 ? L"on" : L"large")); break;
        case 5: swprintf_s(out, size, L"Look speed: %.0f%%", m_lookSpeed * 100.0f); break;
        case 6: swprintf_s(out, size, L"Invert look up/down: %s", m_invertY ? L"on" : L"off"); break;
        case 7: swprintf_s(out, size, L"Aim assist (controller): %s", m_aimAssist ? L"on" : L"off"); break;
        case 8: swprintf_s(out, size, L"Reduce flashing and camera shake: %s", m_reduceFlashes ? L"on" : L"off"); break;
        case 9: swprintf_s(out, size, L"HUD: %s", m_showHud ? L"full" : L"crosshair only (streaming)"); break;
        case 10:
        {
            VoiceStatus st = m_voice.Status();
            const wchar_t* listen = st == VoiceStatus::Listening ? L"listening" : (st == VoiceStatus::Starting ? L"starting" :
                (st == VoiceStatus::Denied ? L"off in privacy settings" : L"no microphone"));
            swprintf_s(out, size, L"XiRo talks back: %s · voice commands %s", m_voiceReplies ? L"on" : L"off", listen);
            break;
        }
        case 11:
            if (IsXboxConsole()) swprintf_s(out, size, L"VR headset: PC only (on Xbox, use Screen for 3D glasses or a 3D TV)");
            else if (m_xr.Active()) swprintf_s(out, size, L"VR headset: %s · D-pad left recenters", m_xr.Status().c_str());
            else swprintf_s(out, size, L"VR headset: off (A turns it on)");
            break;
        default: swprintf_s(out, size, L"Back"); break;
        }
    }

    void Game::AdjustSetting(int item, int dir)
    {
        switch (item)
        {
        case 0:
            m_screenSetup = (m_screenSetup + 4 + dir) % 4;
            m_mode = m_screenSetup == 0 ? StereoMode::Mono : (m_screenSetup == 3 ? StereoMode::TopBottom : StereoMode::SideBySide);
            break;
        case 2: m_quality = static_cast<Quality>((static_cast<int>(m_quality) + 3 + dir) % 3); ApplyQuality(); break;
        case 3:
        {
            int maxRes = m_tier == Tier::SeriesX ? 3 : (m_tier == Tier::SeriesS ? 2 : 1);
            m_outputRes = (m_outputRes + dir + maxRes + 1) % (maxRes + 1);
            CreateSizeDependentResources();
            break;
        }
        case 4: m_subtitles = (m_subtitles + 3 + dir) % 3; m_subtitleLarge = m_subtitles == 2; break;
        case 5: m_lookSpeed = std::clamp(m_lookSpeed + dir * 0.1f, 0.5f, 2.0f); break;
        case 6: m_invertY = !m_invertY; break;
        case 7: m_aimAssist = !m_aimAssist; break;
        case 8: m_reduceFlashes = !m_reduceFlashes; break;
        case 9: m_showHud = !m_showHud; break;
        case 10: m_voiceReplies = !m_voiceReplies; break;
        case 11: Reply(SetHeadset(!m_xr.Active())); break;
        default: break;
        }
    }
}

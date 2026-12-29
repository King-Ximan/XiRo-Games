// XiRo: Lantern Over Victoria - frame update, XiRo's controls and abilities, and the Vesh.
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
    float Dot(XMFLOAT3 a, XMFLOAT3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
    XMFLOAT3 Lerp(XMFLOAT3 a, XMFLOAT3 b, float t) { return XMFLOAT3(a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t); }

    float WrapAngle(float a)
    {
        while (a > XM_PI) a -= XM_2PI;
        while (a < -XM_PI) a += XM_2PI;
        return a;
    }

    constexpr float EyeHeight = 1.62f;
    constexpr float WalkSpeed = 4.4f;
    constexpr float SprintSpeed = 7.8f;
    constexpr float JumpSpeed = 7.6f;
    constexpr float Gravity = 20.0f;
    constexpr float SuperJumpSpeed = 28.0f;      // about 20 m up
    constexpr float FlySpeed = 13.0f, FlyBoost = 26.0f;
    constexpr float BikeSpeed = 15.0f, BikeBoost = 23.0f;
    constexpr float SlashTime = 0.30f;
    constexpr float KickTime = 0.45f;
}

namespace Lantern
{
    float Game::WorldScale() const
    {
        // Foresight: time thickens for everything but XiRo.
        return m_foresight > 0.0f ? 0.22f : 1.0f;
    }

    XMFLOAT3 Game::HandPosition() const
    {
        XMFLOAT3 right = Norm(XMFLOAT3(-m_camFwd.z, 0.0f, m_camFwd.x));
        return Add(Add(m_camPos, Mul(m_camFwd, 0.6f)), Add(Mul(right, 0.28f), XMFLOAT3(0, -0.3f, 0)));
    }

    bool Game::InView(XMFLOAT3 p, float maxDist, float minDot) const
    {
        XMFLOAT3 d = Sub(p, m_camPos);
        float l = Len(d);
        if (l > maxDist || l < 0.01f) return false;
        return Dot(Mul(d, 1.0f / l), m_camFwd) >= minDot;
    }

    int Game::FindAnchor() const
    {
        int best = -1;
        float bestScore = 1e9f;
        for (int i = 0; i < static_cast<int>(m_anchors.size()); ++i)
        {
            XMFLOAT3 a = m_anchors[i].pos;
            XMFLOAT3 d = Sub(a, m_camPos);
            float l = Len(d);
            if (l < 3.5f || l > 60.0f) continue;
            if (a.y < m_pos.y - 3.0f) continue;
            float dot = Dot(Mul(d, 1.0f / l), m_camFwd);
            if (dot < 0.86f) continue;
            float score = (1.0f - dot) * 40.0f + l * 0.02f;
            if (score < bestScore) { bestScore = score; best = i; }
        }
        return best;
    }

    int Game::FindClue() const
    {
        int best = -1;
        float bestDot = 0.0f;
        for (int i = 0; i < static_cast<int>(m_clues.size()); ++i)
        {
            auto const& c = m_clues[i];
            if (c.found || c.chapter != m_chapter) continue;
            XMFLOAT3 d = Sub(c.pos, m_camPos);
            float l = Len(d);
            if (l > 16.0f) continue;
            float dot = Dot(Mul(d, 1.0f / std::max(0.01f, l)), m_camFwd);
            if (dot > 0.9f && dot > bestDot) { bestDot = dot; best = i; }
        }
        return best;
    }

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

        // Controller.
        auto pads = Gamepad::Gamepads();
        m_hasController = pads.Size() > 0;
        if (m_hasController) m_pad = pads.GetAt(0).GetCurrentReading();
        else m_pad = GamepadReading{};
        // On a PC the keyboard and mouse count as a controller too (mixed into the same reading).
        if (m_keys.Merge(m_pad, dt, 2.5f * m_lookSpeed, 1.8f * m_lookSpeed)) m_hasController = true;
        // PC headset keys (1.8): H turns it on or off, Home recenters.
        if (m_keys.TakeHeadsetKey()) { m_voiceHeard.clear(); Reply(SetHeadset(!m_xr.Active())); }
        if (m_keys.TakeRecenterKey()) { m_voiceHeard.clear(); Reply(RecenterHeadset()); }
        UpdateHeadLook();
        m_pressed = m_pad.Buttons & ~m_prevButtons;
        m_ltPressed = m_pad.LeftTrigger > 0.5 && m_prevLT <= 0.5;
        bool hadController = m_hadController;
        m_rtPressed = m_pad.RightTrigger > 0.5 && m_prevRT <= 0.5;

        float ws = (m_state == State::Playing) ? WorldScale() : 1.0f;
        float wdt = dt * ws;
        m_worldTime += wdt;

        // Voice commands and XiRo's jobs feed the same inputs a player would, before input is read.
        UpdateVoice(dt);
        HandleInput(dt);

        if (m_state == State::Playing)
        {
            UpdateAbilities(dt);
            UpdatePlayer(dt * (m_foresight > 0.0f ? 0.75f : 1.0f));
            UpdateThrusters(dt);
            UpdateDrones(wdt);
            UpdateWalkers(wdt);
            UpdatePylons(wdt);
            UpdateCantor(wdt);
            UpdateOmen(wdt);
            UpdateProjectiles(wdt);
            UpdateStory(dt);
        }
        else if (m_state == State::Interlude)
        {
            UpdateInterlude(dt);
        }
        else if (m_state == State::Ending || m_state == State::Credits || m_state == State::Choice)
        {
            UpdateEnding(dt);
        }
        else if (m_state == State::Title)
        {
            m_titleTime += dt;
        }

        if (m_state != State::Paused) UpdateEffects(wdt);
        UpdateCamera(dt);

        // Lines on screen.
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
        SpeakStory();

        // Fades.
        m_fade += (m_fadeTarget - m_fade) * std::min(1.0f, dt * 2.5f);

        // Ambience: rain, the choir (louder near the tower and the Omen), the heart.
        float choir = 0.12f + 0.25f * m_latticeOpen;
        if (m_chapter == 1 && m_state == State::Playing) choir += 0.25f;
        if (m_chapter == 2 && m_omen.phase > 0 && m_omen.phase < 5) choir += 0.35f;
        float pitch = m_foresight > 0.0f ? 0.55f : 1.0f;
        m_audio.SetLoop(Loop::Rain, m_state == State::Paused ? 0.15f : 0.55f * m_wetness, pitch);
        m_audio.SetLoop(Loop::Choir, m_state == State::Title ? 0.15f : choir, pitch * (1.0f - 0.2f * m_skyClear));
        m_audio.SetLoop(Loop::Heart, (m_chapter == 2 && m_omen.phase == 3 && m_omen.overclocked) ? 0.9f : 0.0f, pitch);

        (void)hadController;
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

        // Stick taps for menus.
        float ly = static_cast<float>(m_pad.LeftThumbstickY);
        bool menuUp = pressed(GamepadButtons::DPadUp) || (ly > 0.6f && m_prevLY <= 0.6f);
        bool menuDown = pressed(GamepadButtons::DPadDown) || (ly < -0.6f && m_prevLY >= -0.6f);
        bool menuLeft = pressed(GamepadButtons::DPadLeft);
        bool menuRight = pressed(GamepadButtons::DPadRight);

        // The picture is always full screen unless 3D is picked in Settings (no button flips it to split screen).

        switch (m_state)
        {
        case State::Title:
        {
            const int items = 3;   // New game, Continue, Settings
            if (menuUp) { m_menu = (m_menu + items - 1) % items; m_audio.Play(Sfx::MenuMove); }
            if (menuDown) { m_menu = (m_menu + 1) % items; m_audio.Play(Sfx::MenuMove); }
            if (pressed(GamepadButtons::A) || pressed(GamepadButtons::Menu))
            {
                m_audio.Play(Sfx::Confirm);
                if (m_menu == 0) { StartChapter(0); m_state = State::Interlude; StartInterlude(0); }
                else if (m_menu == 1) { StartChapter(m_unlocked); m_state = State::Playing; }
                else { m_settingsFrom = State::Title; m_settingsItem = 0; m_state = State::Settings; }
            }
            return;
        }
        case State::Paused:
        {
            const int items = 5;   // Resume, Restart chapter, Chapter, Settings, Quit to title
            if (menuUp) { m_menu = (m_menu + items - 1) % items; m_audio.Play(Sfx::MenuMove); }
            if (menuDown) { m_menu = (m_menu + 1) % items; m_audio.Play(Sfx::MenuMove); }
            if (m_controllerLost && m_hasController) m_controllerLost = false;
            if (pressed(GamepadButtons::B) || pressed(GamepadButtons::Menu)) { m_state = State::Playing; return; }
            bool activate = pressed(GamepadButtons::A);
            int dir = menuLeft ? -1 : (menuRight ? 1 : 0);
            switch (m_menu)
            {
            case 0: if (activate) m_state = State::Playing; break;
            case 1: if (activate) { StartChapter(m_chapter); m_state = State::Playing; } break;
            case 2:
                if (dir != 0 || activate)
                {
                    int c = m_chapter + (dir == 0 ? 1 : dir);
                    if (c > m_unlocked) c = 0;
                    if (c < 0) c = m_unlocked;
                    StartChapter(c);
                    m_state = State::Playing;
                }
                break;
            case 3: if (activate) { m_settingsFrom = State::Paused; m_settingsItem = 0; m_state = State::Settings; } break;
            case 4: if (activate) { SaveProgress(); StartChapter(0); m_state = State::Title; m_menu = 0; } break;
            }
            if (activate || dir != 0) m_audio.Play(Sfx::MenuMove);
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
                // 3D depth changes while held.
                if (held(GamepadButtons::DPadLeft)) m_eyeSeparation = std::max(0.0f, m_eyeSeparation - 0.05f * dt);
                if (held(GamepadButtons::DPadRight)) m_eyeSeparation = std::min(0.2f, m_eyeSeparation + 0.05f * dt);
            }
            else
            {
                int dir = menuLeft ? -1 : ((menuRight || pressed(GamepadButtons::A)) ? 1 : 0);
                if (dir != 0) { AdjustSetting(m_settingsItem, dir); m_audio.Play(Sfx::MenuMove); }
            }
            return;
        }
        case State::Interlude:
        {
            if (pressed(GamepadButtons::A))
            {
                m_interludeTime = 1000.0f;   // next line
            }
            if (pressed(GamepadButtons::Menu)) m_interludeLine = 1000;   // skip the scene
            return;
        }
        case State::Choice:
        {
            if (menuUp) { m_choice = (m_choice + 2) % 3; m_audio.Play(Sfx::MenuMove); }
            if (menuDown) { m_choice = (m_choice + 1) % 3; m_audio.Play(Sfx::MenuMove); }
            if (pressed(GamepadButtons::A)) { m_audio.Play(Sfx::Confirm); StartEnding(m_choice); }
            return;
        }
        case State::Ending:
        case State::Credits:
        {
            if (pressed(GamepadButtons::A) || pressed(GamepadButtons::Menu)) m_endingTime += 6.0f;
            return;
        }
        default:
            break;
        }

        // ---- Playing
        if (pressed(GamepadButtons::Menu)) { m_state = State::Paused; m_menu = 0; m_audio.Play(Sfx::MenuMove); return; }
        if (m_hadController && !m_hasController)
        {
            // Controller disconnected: pause until it comes back.
            m_controllerLost = true;
            m_state = State::Paused;
            m_menu = 0;
            return;
        }
        if (m_respawnTimer > 0.0f) return;

        // Look. Right stick, faster horizontally; slowed a touch while scanning.
        float lookScale = m_scan > 0.5f ? 0.7f : 1.0f;
        m_yaw += DeadZone(m_pad.RightThumbstickX) * 2.5f * dt * lookScale * m_lookSpeed;
        m_pitch += DeadZone(m_pad.RightThumbstickY) * 1.8f * dt * lookScale * m_lookSpeed * (m_invertY ? -1.0f : 1.0f);
        m_pitch = std::clamp(m_pitch, -1.35f, 1.35f);
        if (m_xrLook) m_pitch = std::clamp(m_headPitch, -1.35f, 1.35f);   // the headset: the head looks up and down
        // The headset: D-pad left (or the Left arrow) recenters.
        if (m_xr.Active() && pressed(GamepadButtons::DPadLeft)) Reply(RecenterHeadset());

        // Crime-scene reconstruction takes the triggers and A/B.
        if (m_reconstructing)
        {
            float scrub = static_cast<float>(m_pad.RightTrigger - m_pad.LeftTrigger);
            m_reconT = std::clamp(m_reconT + scrub * dt * 0.35f, 0.0f, 1.0f);
            if (pressed(GamepadButtons::A))
            {
                if (m_reconT > 0.76f && m_reconT < 0.88f)
                {
                    m_reconstructing = false;
                    m_audio.Play(Sfx::Clue);
                    m_step++;
                    m_stepTime = 0.0f;
                }
                else
                {
                    m_audio.Play(Sfx::Deflect);
                    Say(L"XiRo", m_reconT < 0.76f ? L"Not yet. The strand has not reached the hull." : L"Too late. The steel is already blistering. Back up.", 3.0f);
                }
            }
            return;
        }

        if (m_grabbed)
        {
            if (pressed(GamepadButtons::X)) { m_omen.mash++; m_audio.Play(Sfx::Hit, 0.6f, 1.3f); }
            // Accessibility: holding X counts as mashing.
            if (m_easyGrab && held(GamepadButtons::X))
            {
                m_grabHoldX += dt;
                if (m_grabHoldX > 0.3f) { m_grabHoldX = 0.0f; m_omen.mash++; m_audio.Play(Sfx::Hit, 0.6f, 1.3f); }
            }
            return;
        }

        // A jumps; a second press of A straight after fires the thrusters for a super high jump.
        if (pressed(GamepadButtons::A) && !m_grappling && !m_flying)
        {
            bool doublePress = m_time - m_lastJumpPress < 0.35f;
            m_lastJumpPress = m_time;
            if (doublePress && !m_grounded) { SuperJump(); m_lastJumpPress = -10.0f; }
            else if (m_grounded) { m_vel.y = m_onBike ? JumpSpeed * 1.15f : JumpSpeed; m_grounded = false; m_audio.Play(Sfx::Jump); }
        }
        if (pressed(GamepadButtons::B) && !m_flying && !m_onBike) StartDodge();   // in the air B dives instead
        if (pressed(GamepadButtons::Y)) ToggleFlight();
        if (pressed(GamepadButtons::DPadUp)) ToggleBike();   // D-pad up, as in XiWorld (1.6; was D-pad down)
        if (pressed(GamepadButtons::DPadDown))
        {
            m_scanOn = !m_scanOn;
            m_audio.Play(m_scanOn ? Sfx::Scan : Sfx::MenuMove, 0.6f);
        }
        if (pressed(GamepadButtons::X)) Slash();
        if (m_rtPressed) StartGrapple();
        if (pressed(GamepadButtons::LeftShoulder))
        {
            if (m_foresightCooldown <= 0.0f && m_foresight <= 0.0f)
            {
                m_foresight = 3.0f;
                m_audio.Play(Sfx::ForesightOn);
            }
            else m_audio.Play(Sfx::Deflect, 0.4f);
        }
        bool overclockReady = m_chapter == 2 && m_omen.phase == 3 && m_omen.meter >= 1.0f && !m_omen.overclocked;
        if (pressed(GamepadButtons::RightShoulder) && !overclockReady) Kick();   // RB kicks, except when the Lantern Core is ready
        if (pressed(GamepadButtons::RightShoulder) && overclockReady)
        {
            m_omen.overclocked = true;
            m_audio.Play(Sfx::Overclock);
            m_shake = 1.0f;
            Say(L"XiRo", L"Overclock. Lantern Core open.", 3.0f);
        }
        // View (or clicking the right stick) switches between first and third person.
        if (pressed(GamepadButtons::View) || pressed(GamepadButtons::RightThumbstick)) m_thirdPerson = !m_thirdPerson;
        m_veilHeld = m_pad.LeftTrigger > 0.4;
        m_scanHeld = m_scanOn || m_autoScanHold;
    }

    // ------------------------------------------------------------------ XiRo

    void Game::Slash()
    {
        if (m_slash >= 0.0f && m_slash < 0.65f) return;
        m_slash = 0.0f;
        m_slashSide ^= 1;
        m_slashHit = false;
        m_veil = std::min(m_veil, 0.3f);
        m_audio.Play(Sfx::Slash, 0.9f, 0.9f + 0.2f * Rand());
    }

    void Game::Kick()
    {
        if ((m_kick >= 0.0f && m_kick < 0.8f) || m_grappling || m_flying || m_grabbed) return;
        m_kick = 0.0f;
        m_kickHit = false;
        m_veil = std::min(m_veil, 0.3f);
        m_audio.Play(Sfx::Dodge, 0.8f, 1.3f);
    }

    void Game::SlashHit()
    {
        float dmg = m_omen.overclocked ? 3.0f : 1.0f;
        XMFLOAT3 chest = Add(m_pos, XMFLOAT3(0, 1.2f, 0));
        XMFLOAT3 fwd = Norm(XMFLOAT3(m_camFwd.x, 0.0f, m_camFwd.z));
        auto inArc = [&](XMFLOAT3 p, float reach)
        {
            XMFLOAT3 d = Sub(p, chest);
            float l = Len(d);
            if (l > reach) return false;
            if (l < 1.0f) return true;
            XMFLOAT3 flat = Norm(XMFLOAT3(d.x, 0.0f, d.z));
            return Dot(flat, fwd) > 0.35f;
        };
        bool hitSomething = false;

        for (int i = 0; i < static_cast<int>(m_drones.size()); ++i)
        {
            Drone& d = m_drones[i];
            if (!d.alive || !inArc(d.pos, 3.2f)) continue;
            d.hp -= dmg;
            d.hitFlash = 1.0f;
            d.vel = Add(d.vel, Mul(fwd, 6.0f));
            hitSomething = true;
            Ichor(d.pos, 18, 4.0f, false);
            if (d.state == DroneState::Hanging) d.state = DroneState::Chase;
            if (d.hp <= 0.0f) KillDrone(i, false);
            else m_audio.Play(Sfx::Hit);
        }

        for (auto& w : m_walkers)
        {
            if (w.freed || !inArc(Add(w.pos, XMFLOAT3(0, 1.0f, 0)), 3.0f)) continue;
            w.freed = true;
            hitSomething = true;
            m_audio.Play(Sfx::Deflect, 0.8f, 0.6f);
            Sparks(Add(w.pos, XMFLOAT3(0, 2.2f, 0)), XMFLOAT3(0.4f, 0.9f, 1.0f), 30, 3.0f);
            if (w.hostsDrone)
            {
                // A drone unfolds out of the sleeper, dripping, and lunges.
                XMFLOAT3 p = Add(w.pos, XMFLOAT3(0, 1.4f, 0));
                Ichor(p, 60, 5.0f, true);
                m_audio.Play(Sfx::Burst);
                m_audio.Play(Sfx::Roar, 0.5f, 1.8f);
                SpawnDrone(Add(p, XMFLOAT3(0, 0.8f, 0)), false);
                m_drones.back().state = DroneState::Windup;
                m_drones.back().timer = 0.9f;
                Say(L"Ah Kit", L"XiRo, his chest! Something just came out of him!", 3.0f);
            }
        }

        for (auto& p : m_pylons)
        {
            if (p.locked || !inArc(Add(p.pos, XMFLOAT3(0, 1.5f, 0)), 3.8f)) continue;
            hitSomething = true;
            m_audio.Play(static_cast<Sfx>(static_cast<int>(Sfx::Tone0) + p.freq));
            p.pulse = 1.0f;
            if (m_chapter == 1 && m_step == 4)
            {
                if (p.freq == m_pylonNext)
                {
                    p.locked = true;
                    m_pylonNext++;
                    Sparks(Add(p.pos, XMFLOAT3(0, 5, 0)), XMFLOAT3(1.0f, 0.8f, 0.3f), 40, 4.0f);
                }
                else
                {
                    // Wrong note: the pylon clenches and spits acid.
                    p.clench = 1.0f;
                    m_audio.Play(Sfx::PylonWrong);
                    Projectile pr;
                    pr.kind = ProjKind::Acid;
                    pr.pos = Add(p.pos, XMFLOAT3(0, 6.0f, 0));
                    XMFLOAT3 to = Sub(Add(m_pos, XMFLOAT3(0, 1.0f, 0)), pr.pos);
                    pr.vel = Add(Mul(Norm(to), 15.0f), XMFLOAT3(0, 3.0f, 0));
                    pr.damage = 12.0f;
                    m_projectiles.push_back(pr);
                    for (auto& q : m_pylons) q.locked = false;
                    m_pylonNext = 0;
                }
            }
            break;
        }

        if (m_cantor.alive && m_cantor.y < 1.0f && inArc(Add(m_cantor.pos, XMFLOAT3(0, 2.2f, 0)), 4.8f))
        {
            hitSomething = true;
            m_cantor.hitFlash = 1.0f;
            if (m_cantor.open > 0.5f || m_omen.overclocked)
            {
                m_cantor.hp -= dmg;
                Ichor(Add(m_cantor.pos, XMFLOAT3(0, 3.2f, 0)), 35, 5.0f, true);
                m_audio.Play(Sfx::Hit, 1.0f, 0.7f);
            }
            else
            {
                m_cantor.hp -= 0.25f * dmg;
                Sparks(Add(m_cantor.pos, XMFLOAT3(0, 2.5f, 0)), XMFLOAT3(1.0f, 0.9f, 0.6f), 20, 5.0f);
                m_audio.Play(Sfx::Deflect);
            }
            if (m_cantor.hp <= 0.0f)
            {
                m_cantor.alive = false;
                XMFLOAT3 c = Add(m_cantor.pos, XMFLOAT3(0, 2.5f, 0));
                Ichor(c, 220, 9.0f, true);
                ShellShards(c, 16, 9.0f, XMFLOAT3(0.35f, 0.25f, 0.15f));
                m_audio.Play(Sfx::Burst);
                m_audio.Play(Sfx::Roar, 0.8f, 0.6f);
                m_shake = 0.8f;
            }
        }

        // The Omen: hands, mirrors and heart.
        if (m_chapter == 2)
        {
            Omen& o = m_omen;
            if (o.phase == 1 && o.handDown > 0.0f && inArc(o.handPos, 4.0f))
            {
                hitSomething = true;
                o.handHits++;
                o.handDown = 0.0f;
                o.hitFlash = 1.0f;
                Ichor(o.handPos, 80, 6.0f, true);
                m_audio.Play(Sfx::Hit, 1.0f, 0.6f);
                m_audio.Play(Sfx::Roar, 0.6f, 1.2f);
            }
            if (o.phase == 2)
            {
                for (int i = 0; i < 5; ++i)
                {
                    Mirror& mr = o.mirrors[i];
                    if (!mr.alive) continue;
                    XMFLOAT3 mp(m_peakTop.x + std::cos(mr.angle) * 9.0f, m_peakTop.y + 2.5f, m_peakTop.z + std::sin(mr.angle) * 9.0f);
                    if (!inArc(mp, 3.6f)) continue;
                    hitSomething = true;
                    if (i == o.trueIndex)
                    {
                        o.trueHits++;
                        o.hitFlash = 1.0f;
                        Ichor(mp, 90, 6.0f, true);
                        m_audio.Play(Sfx::Hit, 1.0f, 0.5f);
                        m_audio.Play(Sfx::Roar, 0.7f, 1.0f);
                        // The chorus reshuffles.
                        int next = static_cast<int>(Rand() * 4.99f);
                        if (next == o.trueIndex) next = (next + 2) % 5;
                        o.trueIndex = next;
                        for (auto& q : o.mirrors) { q.alive = true; q.angle += 1.1f; }
                    }
                    else
                    {
                        mr.alive = false;
                        mr.respawn = 5.0f;
                        ShellShards(mp, 10, 7.0f, XMFLOAT3(0.6f, 0.8f, 0.9f));
                        m_audio.Play(Sfx::Shatter);
                        // Hollow shells burst into pale larvae.
                        for (int k = 0; k < 10; ++k)
                        {
                            Particle lv;
                            lv.kind = PLarva;
                            lv.pos = XMFLOAT3(mp.x + Rand(-1.5f, 1.5f), m_peakTop.y, mp.z + Rand(-1.5f, 1.5f));
                            lv.vel = XMFLOAT3(Rand(-1, 1), 0, Rand(-1, 1));
                            lv.size = 0.35f;
                            lv.color = XMFLOAT4(0.85f, 0.82f, 0.7f, Rand());
                            lv.life = lv.maxLife = 9.0f;
                            lv.fade = false;
                            m_particles.push_back(lv);
                        }
                    }
                    break;
                }
            }
            if (o.phase == 3)
            {
                XMFLOAT3 heart(m_peakTop.x, m_peakTop.y + (o.overclocked ? 3.2f : o.height), m_peakTop.z);
                if (inArc(heart, o.overclocked ? 4.6f : 3.0f))
                {
                    hitSomething = true;
                    if (o.overclocked)
                    {
                        o.heartHits++;
                        o.hitFlash = 1.0f;
                        Ichor(heart, 120, 7.0f, true);
                        m_audio.Play(Sfx::Hit, 1.0f, 0.45f);
                    }
                    else
                    {
                        Sparks(heart, XMFLOAT3(1.0f, 0.8f, 0.4f), 25, 5.0f);
                        m_audio.Play(Sfx::Deflect);
                        o.meter = std::min(1.0f, o.meter + 0.06f);
                    }
                }
            }
        }

        // Larvae.
        std::vector<XMFLOAT3> squashed;
        for (auto& p : m_particles)
        {
            if (p.kind != PLarva || p.life <= 0.0f) continue;
            if (inArc(p.pos, 2.8f)) { p.life = 0.0f; squashed.push_back(p.pos); hitSomething = true; }
        }
        for (auto const& sp : squashed) Ichor(sp, 6, 2.0f, false);

        if (hitSomething) m_shake = std::max(m_shake, 0.25f);
    }

    void Game::StartGrapple()
    {
        if (m_grappling || m_grappleCooldown > 0.0f) return;
        if (m_anchorTarget < 0) { m_audio.Play(Sfx::Deflect, 0.3f); return; }
        LeaveMoves();
        m_grappling = true;
        m_grappleFrom = m_pos;
        XMFLOAT3 a = m_anchors[m_anchorTarget].pos;
        XMFLOAT3 back = Norm(XMFLOAT3(m_pos.x - a.x, 0.0f, m_pos.z - a.z));
        m_grappleTo = Add(a, Add(Mul(back, 0.6f), XMFLOAT3(0, -1.2f, 0)));
        m_grappleLen = std::max(1.0f, Len(Sub(m_grappleTo, m_grappleFrom)));
        m_grappleT = 0.0f;
        m_veil = 0.0f;
        m_audio.Play(Sfx::Grapple);
    }

    // ------------------------------------------------------------------ super jump, flight, dirt bike

    void Game::SuperJump()
    {
        // The thrusters in XiRo's feet fire: a jump of about twenty metres, and they catch him on the way down.
        if (m_superUsed || m_grappling || m_flying || m_grabbed) return;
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
            // Thrusters to hover-brake: XiRo drops and they catch him before the ground.
            m_flying = false;
            m_softLanding = true;
            m_audio.Play(Sfx::Land, 0.4f, 1.4f);
            return;
        }
        if (m_grappling || m_grabbed || m_reconstructing) return;
        if (m_onBike) ToggleBike();
        m_flying = true;
        m_grounded = false;
        m_dodge = -1.0f;
        m_vel.y = std::max(m_vel.y, 5.0f);
        m_thrust = 1.0f;
        Sparks(Add(m_pos, XMFLOAT3(0, 0.1f, 0)), XMFLOAT3(0.3f, 0.8f, 1.0f), 40, 4.0f);
        m_audio.Play(Sfx::Overclock, 0.5f, 1.6f);
        m_shake = std::max(m_shake, 0.15f);
    }

    void Game::ToggleBike()
    {
        if (m_onBike)
        {
            // The bike folds back into light.
            m_onBike = false;
            Sparks(Add(m_pos, XMFLOAT3(0, 0.6f, 0)), XMFLOAT3(0.3f, 0.8f, 1.0f), 30, 3.0f);
            m_audio.Play(Sfx::Land, 0.5f, 0.8f);
            return;
        }
        if (m_grappling || m_grabbed || m_reconstructing) return;
        if (m_flying) { m_flying = false; m_softLanding = true; }
        // XiRo's dirt bike builds itself out of hard light under him.
        m_onBike = true;
        m_bikeYaw = m_yaw;
        m_bikeLean = 0.0f;
        m_dodge = -1.0f;
        Sparks(Add(m_pos, XMFLOAT3(0, 0.6f, 0)), XMFLOAT3(0.3f, 0.8f, 1.0f), 50, 3.5f);
        m_audio.Play(Sfx::Overclock, 0.45f, 0.7f);
    }

    void Game::LeaveMoves()
    {
        if (m_flying) { m_flying = false; m_softLanding = true; }
        m_onBike = false;
    }

    void Game::UpdateThrusters(float dt)
    {
        // Flame while flying, on the way up a super jump, and while braking a fall.
        bool braking = m_softLanding && !m_grounded && m_vel.y < -6.0f;
        bool rising = m_softLanding && !m_grounded && m_vel.y > 8.0f;
        float want = m_flying ? 0.6f + 0.4f * std::min(1.0f, Len(m_vel) / 20.0f) : ((braking || rising) ? 1.0f : 0.0f);
        m_thrust += (want - m_thrust) * std::min(1.0f, dt * 8.0f);
        if (m_thrust < 0.05f || m_state != State::Playing) return;

        // Blue-white jets from the soles of both feet, pointing down XiRo's legs.
        m_thrustPuff += dt * 120.0f * m_thrust;
        float yaw = XM_PI - m_yaw;
        XMFLOAT3 side(std::cos(yaw) * 0.1f, 0.0f, -std::sin(yaw) * 0.1f);
        while (m_thrustPuff >= 1.0f)
        {
            m_thrustPuff -= 1.0f;
            Particle p;
            p.pos = Add(Add(m_pos, Rand() < 0.5f ? side : Mul(side, -1.0f)), XMFLOAT3(Rand(-0.03f, 0.03f), 0.04f, Rand(-0.03f, 0.03f)));
            p.vel = Add(Mul(m_vel, 0.3f), XMFLOAT3(Rand(-0.6f, 0.6f), -Rand(5.0f, 9.0f) * m_thrust, Rand(-0.6f, 0.6f)));
            p.gravity = 0.0f;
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
        if (m_dodge >= 0.0f || m_grappling || m_flying || m_onBike) return;
        float sx = DeadZone(m_pad.LeftThumbstickX), sy = DeadZone(m_pad.LeftThumbstickY);
        float sinY = std::sin(m_yaw), cosY = std::cos(m_yaw);
        XMFLOAT3 dir(sinY * sy + cosY * sx, 0.0f, -cosY * sy + sinY * sx);
        if (LenXZ(dir) < 0.2f) dir = XMFLOAT3(-sinY, 0.0f, cosY);   // back-step
        m_dodgeDir = Norm(dir);
        m_dodge = 0.0f;
        m_audio.Play(Sfx::Dodge);
    }

    void Game::UpdateAbilities(float dt)
    {
        // Foresight lasts three seconds, then recharges for ten.
        if (m_foresight > 0.0f)
        {
            m_foresight -= dt;
            if (m_foresight <= 0.0f) { m_foresight = 0.0f; m_foresightCooldown = 10.0f; m_audio.Play(Sfx::ForesightOff); }
        }
        else m_foresightCooldown = std::max(0.0f, m_foresightCooldown - dt);
        m_foresightLook += ((m_foresight > 0.0f ? 1.0f : 0.0f) - m_foresightLook) * std::min(1.0f, dt * 8.0f);

        // Mirror Veil: hold LT and keep still.
        float speed = LenXZ(m_vel);
        bool veiling = m_veilHeld && speed < 1.2f && m_grounded && m_slash < 0.0f && !m_grappling;
        float before = m_veil;
        m_veil = std::clamp(m_veil + (veiling ? 2.5f : -4.0f) * dt, 0.0f, 1.0f);
        if (before < 0.5f && m_veil >= 0.5f) m_audio.Play(Sfx::VeilOn, 0.7f);

        // Resonance Scan / visor analysis.
        m_scan = std::clamp(m_scan + (m_scanHeld ? 4.0f : -3.0f) * dt, 0.0f, 1.0f);
        m_clueTarget = m_scan > 0.5f ? FindClue() : -1;
        if (m_clueTarget >= 0)
        {
            Clue& c = m_clues[m_clueTarget];
            c.progress += dt / 1.3f;
            if (c.progress >= 1.0f)
            {
                c.found = true;
                m_audio.Play(Sfx::Clue);
                Say(L"XiRo", c.finding, 5.5f);
            }
        }

        m_overclockLook += (((m_omen.overclocked && m_chapter == 2 && m_omen.phase >= 3) ? 1.0f : 0.0f) - m_overclockLook) * std::min(1.0f, dt * 3.0f);
        m_grappleCooldown = std::max(0.0f, m_grappleCooldown - dt);
        m_anchorTarget = m_grappling ? m_anchorTarget : FindAnchor();
    }

    void Game::UpdatePlayer(float dt)
    {
        if (m_respawnTimer > 0.0f)
        {
            m_respawnTimer -= dt;
            if (m_respawnTimer <= 0.0f) Respawn();
            return;
        }

        if (m_grabbed)
        {
            // Held up by the Omen's hand.
            XMFLOAT3 hold(m_peakTop.x, m_peakTop.y + 6.0f, m_peakTop.z + 4.0f);
            m_pos = Lerp(m_pos, hold, std::min(1.0f, dt * 4.0f));
            m_vel = XMFLOAT3(0, 0, 0);
            return;
        }

        if (m_grappling)
        {
            m_grappleT += dt * 34.0f / m_grappleLen;
            float t = std::min(1.0f, m_grappleT);
            float ease = t * t * (3.0f - 2.0f * t);
            m_pos = Lerp(m_grappleFrom, m_grappleTo, ease);
            m_pos.y += std::sin(t * XM_PI) * std::min(4.0f, m_grappleLen * 0.12f);
            if (t >= 1.0f)
            {
                m_grappling = false;
                m_grappleCooldown = 0.35f;
                XMFLOAT3 dir = Norm(Sub(m_grappleTo, m_grappleFrom));
                m_vel = XMFLOAT3(dir.x * 4.0f, 5.5f, dir.z * 4.0f);
                m_grounded = false;
            }
            return;
        }

        // Movement relative to where XiRo is looking.
        float sx = DeadZone(m_pad.LeftThumbstickX), sy = DeadZone(m_pad.LeftThumbstickY);
        if (m_reconstructing || (!m_lines.empty() && m_chapter == 2 && m_omen.phase == 0)) { sx = sx * 0.4f; sy = sy * 0.4f; }
        bool sprint = Has(m_pad.Buttons, GamepadButtons::LeftThumbstick);
        float sinY = std::sin(m_yaw), cosY = std::cos(m_yaw);
        XMFLOAT3 wish(sinY * sy + cosY * sx, 0.0f, -cosY * sy + sinY * sx);
        float amount = std::min(1.0f, LenXZ(wish));
        float speed = sprint ? SprintSpeed : WalkSpeed;
        XMFLOAT3 target = Mul(wish, speed);

        float fallSpeed = 0.0f;
        if (m_flying)
        {
            // Thruster flight: the stick flies where XiRo looks, hold A to climb, hold B to dive,
            // click the left stick to boost.
            float cosP = std::cos(m_pitch), sinP = std::sin(m_pitch);
            XMFLOAT3 fwd(sinY * cosP, sinP, -cosY * cosP), right(cosY, 0.0f, sinY);
            float climb = (Has(m_pad.Buttons, GamepadButtons::A) ? 1.0f : 0.0f) - (Has(m_pad.Buttons, GamepadButtons::B) ? 1.0f : 0.0f);
            float fly = sprint ? FlyBoost : FlySpeed;
            XMFLOAT3 aim = Add(Add(Mul(fwd, sy * fly), Mul(right, sx * fly)), XMFLOAT3(0.0f, climb * 9.0f, 0.0f));
            float rate = std::min(1.0f, 3.0f * dt);
            m_vel = Add(m_vel, Mul(Sub(aim, m_vel), rate));
            m_vel.y += std::sin(m_time * 2.3f) * 0.25f * dt;   // a slight hover bob
            m_pos = Add(m_pos, Mul(m_vel, dt));
            PushOut(m_pos, 0.35f);
            float floor = SupportHeight(m_pos, 0.3f);
            if (m_pos.y < floor) { m_pos.y = floor; m_vel.y = std::max(0.0f, m_vel.y); }
            if (InWater(XMFLOAT3(m_pos.x, m_pos.y - 0.6f, m_pos.z))) m_vel.y = std::max(m_vel.y, 4.0f);   // skim, don't sink
            if (m_pos.y > 160.0f) { m_pos.y = 160.0f; m_vel.y = std::min(0.0f, m_vel.y); }
            m_grounded = false;
            amount = 0.0f;
        }
        else
        {
            float traction = m_grounded ? (14.0f - 11.0f * m_slick) : 3.5f;
            if (m_onBike)
            {
                // The dirt bike: faster, with momentum; it slides a little on ichor.
                target = Mul(wish, sprint ? BikeBoost : BikeSpeed);
                traction = m_grounded ? (2.6f - 1.6f * m_slick) : 0.8f;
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
            // After a super jump or flight the thrusters brake the fall.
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
                m_pos.y = support;   // follow small steps down
                m_vel.y = 0.0f;
            }
            else
            {
                m_grounded = false;
            }

            if (m_onBike)
            {
                // The bike points where it is going, leans into turns and spins its wheels.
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

        // Drop onto a drone from above: takedown.
        if (!m_grounded && m_vel.y < -2.0f && !m_flying)
        {
            for (int i = 0; i < static_cast<int>(m_drones.size()); ++i)
            {
                Drone& d = m_drones[i];
                if (!d.alive) continue;
                float dy = m_pos.y - d.pos.y;
                if (LenXZ(Sub(d.pos, m_pos)) < 1.4f && dy > -0.5f && dy < 1.6f)
                {
                    KillDrone(i, true);
                    m_vel.y = 6.0f;
                    Say(L"XiRo", L"Takedown.", 1.5f);
                }
            }
        }

        // Water and the edge of the desk.
        if (InWater(m_pos) || m_pos.y < -70.0f)
        {
            if (InWater(m_pos))
            {
                Sparks(m_pos, XMFLOAT3(0.5f, 0.7f, 0.9f), 50, 4.0f);
                m_audio.Play(Sfx::Burst, 0.5f, 1.8f);
            }
            DamagePlayer(10.0f, m_pos);
            if (m_health > 0.0f) { m_respawnTimer = 0.6f; m_fadeTarget = 1.0f; }
            return;
        }

        // Footing slides in ichor.
        m_slick = 0.0f;
        for (auto const& p : m_pools)
            if (LenXZ(Sub(p.pos, m_pos)) < p.size * 0.9f && std::fabs(p.pos.y - m_pos.y) < 0.4f) { m_slick = 1.0f; break; }

        // Front kick: lands at the top of the leg's arc, like a Tanto strike.
        if (m_kick >= 0.0f)
        {
            float before = m_kick;
            m_kick += dt / KickTime;
            if (before < 0.5f && m_kick >= 0.5f && !m_kickHit) { m_kickHit = true; SlashHit(); }
            if (m_kick >= 1.0f) m_kick = -1.0f;
        }

        // Kinetic Tanto swing.
        if (m_slash >= 0.0f)
        {
            float before = m_slash;
            m_slash += dt / SlashTime;
            if (before < 0.45f && m_slash >= 0.45f && !m_slashHit) { m_slashHit = true; SlashHit(); }
            if (m_slash >= 1.0f) m_slash = -1.0f;
        }

        // Walking sway for the hands and the camera bob.
        m_moveAmount += (amount * (sprint ? 1.3f : 1.0f) * (m_grounded ? 1.0f : 0.2f) - m_moveAmount) * std::min(1.0f, 8.0f * dt);
        m_walkPhase += dt * (7.0f + (sprint ? 3.0f : 0.0f)) * m_moveAmount;

        // Health returns slowly after four seconds without damage.
        m_hurtTime += dt;
        if (m_hurtTime > 4.0f) m_health = std::min(100.0f, m_health + 6.0f * dt);
        m_damageFlash = std::max(0.0f, m_damageFlash - dt * 1.5f);
    }

    void Game::UpdateCamera(float dt)
    {
        m_shake = std::max(0.0f, m_shake - dt * 1.8f);
        if (m_reduceFlashes) m_shake = std::min(m_shake, 0.25f);
        bool cinematic = m_state == State::Title || m_state == State::Interlude || m_state == State::Ending || m_state == State::Credits ||
                         m_state == State::Choice || (m_state == State::Settings && m_settingsFrom == State::Title);
        if (cinematic)
        {
            // Slow cinematic orbits.
            XMFLOAT3 focus;
            float radius, height, speed;
            float t = m_time;
            if (m_state == State::Title || m_state == State::Settings) { focus = XMFLOAT3(0, 10.0f, 0); radius = 190.0f; height = 95.0f; speed = 0.04f; }
            else if (m_state == State::Interlude && m_interlude == 0) { focus = XMFLOAT3(-45.0f, 12.0f, -12.0f); radius = 85.0f; height = 35.0f; speed = 0.05f; }
            else if (m_state == State::Interlude) { focus = Add(m_tankPos, XMFLOAT3(2.0f, 2.0f, 0)); radius = 16.0f; height = 7.0f; speed = 0.06f; }
            else { focus = Add(m_peakTop, XMFLOAT3(0, 8.0f, 0)); radius = 70.0f; height = 30.0f; speed = 0.05f; if (m_ending == 2) focus = XMFLOAT3(0, 20.0f, 0); }
            XMFLOAT3 eye(focus.x + std::cos(t * speed) * radius, focus.y + height, focus.z + std::sin(t * speed) * radius);
            m_camPos = eye;
            m_camFwd = Norm(Sub(focus, eye));
            m_viewYaw = std::atan2(m_camFwd.x, -m_camFwd.z);   // a headset faces the same way, level
            return;
        }

        // With the headset on, the head aims: its turn adds to XiRo's, its tilt is the pitch.
        float aimYaw = m_yaw + (m_xrLook ? m_headYaw : 0.0f);
        float cosP = std::cos(m_pitch), sinP = std::sin(m_pitch);
        XMFLOAT3 fwd(std::sin(aimYaw) * cosP, sinP, -std::cos(aimYaw) * cosP);
        m_camFwd = fwd;
        m_viewYaw = m_yaw;

        // No head bob or camera shake in the headset: the world moving on its own is what makes people sick.
        bool headset = m_xr.Running();
        float bob = headset ? 0.0f : std::sin(m_walkPhase * 2.0f) * 0.035f * m_moveAmount;
        XMFLOAT3 eye(m_pos.x, m_pos.y + EyeHeight + bob - (m_dodge >= 0.0f ? 0.35f * std::sin(m_dodge * XM_PI) : 0.0f) - (m_onBike ? 0.2f : 0.0f), m_pos.z);

        m_camBlend += ((m_thirdPerson ? 1.0f : 0.0f) - m_camBlend) * std::min(1.0f, dt * 6.0f);
        if (m_camBlend > 0.01f)
        {
            // Third person for streaming: pull back over XiRo's shoulder, stopping at walls.
            // In the headset the camera stays behind XiRo's body, not behind where the head looks.
            XMFLOAT3 pull = m_xrLook ? XMFLOAT3(std::sin(m_yaw), 0.0f, -std::cos(m_yaw)) : fwd;
            XMFLOAT3 right = Norm(XMFLOAT3(-pull.z, 0.0f, pull.x));
            XMFLOAT3 pivot = Add(eye, Add(Mul(right, 0.5f * m_camBlend), XMFLOAT3(0, -0.1f, 0)));
            float want = 3.6f * m_camBlend;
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

    void Game::DamagePlayer(float amount, XMFLOAT3)
    {
        if (m_dodge >= 0.0f || m_grappling || m_respawnTimer > 0.0f || m_state != State::Playing) return;
        m_health -= amount;
        m_hurtTime = 0.0f;
        m_damageFlash = std::min(1.0f, m_damageFlash + amount / 25.0f);
        m_shake = std::max(m_shake, 0.4f);
        m_veil = 0.0f;
        m_audio.Play(Sfx::Hurt);
        if (m_health <= 0.0f)
        {
            m_health = 0.0f;
            m_respawnTimer = 2.0f;
            m_fadeTarget = 1.0f;
            Say(L"XiRo", L"Core fault. Rebooting from the last checkpoint.", 2.5f);
        }
    }

    // ------------------------------------------------------------------ the Vesh

    void Game::SpawnDrone(XMFLOAT3 pos, bool hanging)
    {
        Drone d;
        d.pos = pos;
        d.home = pos;
        d.state = hanging ? DroneState::Hanging : DroneState::Idle;
        d.phase = Rand() * 10.0f;
        d.timer = Rand(1.0f, 2.5f);
        d.cableTop = pos.y + 8.0f;
        d.hp = 3.0f;
        d.nextIsSpit = Rand() < 0.5f;
        m_drones.push_back(d);
    }

    void Game::KillDrone(int index, bool takedown)
    {
        Drone& d = m_drones[index];
        d.alive = false;
        Ichor(d.pos, takedown ? 120 : 80, takedown ? 8.0f : 6.5f, true);
        ShellShards(d.pos, 7, 6.0f, XMFLOAT3(0.32f, 0.24f, 0.14f));
        // Torn tendrils.
        for (int i = 0; i < 6; ++i)
        {
            Debris t;
            t.pos = d.pos;
            t.vel = XMFLOAT3(Rand(-4, 4), Rand(2, 7), Rand(-4, 4));
            t.spin = XMFLOAT3(Rand(-8, 8), Rand(-8, 8), Rand(-8, 8));
            t.scale = XMFLOAT3(0.06f, Rand(0.5f, 1.1f), 0.06f);
            t.color = XMFLOAT3(1.0f, 0.75f, 0.3f);
            t.mesh = MeshKind::Cylinder;
            t.surface = SurfVesh;
            t.life = 5.0f;
            m_debris.push_back(t);
        }
        m_audio.Play(takedown ? Sfx::Takedown : Sfx::Hit, 1.0f, 0.8f);
        m_audio.Play(Sfx::Burst, 0.6f, 1.3f);
        m_shake = std::max(m_shake, 0.35f);
        m_kills++;
    }

    void Game::UpdateDrones(float dt)
    {
        XMFLOAT3 chest = Add(m_pos, XMFLOAT3(0, 1.2f, 0));
        for (auto& d : m_drones)
        {
            if (!d.alive) continue;
            d.phase += dt;
            d.hitFlash = std::max(0.0f, d.hitFlash - dt * 3.0f);
            XMFLOAT3 toPlayer = Sub(chest, d.pos);
            float dist = Len(toPlayer);
            float sight = m_veil > 0.7f ? 2.5f : 30.0f;
            bool sees = dist < sight;

            auto steer = [&](XMFLOAT3 goal, float maxSpeed, float accel)
            {
                XMFLOAT3 want = Mul(Norm(Sub(goal, d.pos)), std::min(maxSpeed, Len(Sub(goal, d.pos)) * 2.0f));
                d.vel = Lerp(d.vel, want, std::min(1.0f, accel * dt));
            };

            switch (d.state)
            {
            case DroneState::Hanging:
                d.pos.y = d.home.y + std::sin(d.phase * 1.2f) * 0.25f;
                d.pos.x = d.home.x + std::sin(d.phase * 0.7f) * 0.3f;
                d.vel = XMFLOAT3(0, 0, 0);
                if (sees && dist < 16.0f) { d.state = DroneState::Chase; d.timer = 1.4f; m_audio.Play(Sfx::Roar, 0.35f, 2.2f); }
                break;
            case DroneState::Idle:
            {
                XMFLOAT3 goal(d.home.x + std::cos(d.phase * 0.4f) * 4.0f, d.home.y + std::sin(d.phase * 0.9f), d.home.z + std::sin(d.phase * 0.4f) * 4.0f);
                steer(goal, 3.0f, 2.0f);
                if (sees && dist < 24.0f) { d.state = DroneState::Chase; d.timer = 1.6f; }
                break;
            }
            case DroneState::Chase:
            {
                XMFLOAT3 away = Norm(XMFLOAT3(-toPlayer.x, 0.0f, -toPlayer.z));
                XMFLOAT3 goal = Add(Add(chest, Mul(away, 6.0f)), XMFLOAT3(std::sin(d.phase) * 2.0f, 2.2f + std::sin(d.phase * 1.7f), std::cos(d.phase) * 2.0f));
                steer(goal, 8.0f, 3.0f);
                d.timer -= dt;
                if (!sees && dist > 6.0f) { d.state = DroneState::Idle; d.home = d.pos; break; }
                if (d.timer <= 0.0f)
                {
                    d.state = d.nextIsSpit ? DroneState::SpitWindup : DroneState::Windup;
                    d.timer = d.nextIsSpit ? 0.6f : 0.75f;
                    d.nextIsSpit = !d.nextIsSpit;
                    m_audio.Play(d.state == DroneState::Windup ? Sfx::LungeCharge : Sfx::Spit, 0.5f, d.state == DroneState::Windup ? 1.0f : 0.6f);
                }
                break;
            }
            case DroneState::Windup:
                d.vel = Mul(d.vel, std::exp(-6.0f * dt));
                d.timer -= dt;
                d.lungeTarget = Add(chest, Mul(m_vel, 0.25f));
                if (d.timer <= 0.0f)
                {
                    d.state = DroneState::Lunge;
                    d.timer = 0.55f;
                    d.vel = Mul(Norm(Sub(d.lungeTarget, d.pos)), 24.0f);
                }
                break;
            case DroneState::Lunge:
                d.timer -= dt;
                if (dist < 1.3f)
                {
                    DamagePlayer(14.0f, d.pos);
                    d.state = DroneState::Recover;
                    d.timer = 0.9f;
                    d.vel = Mul(d.vel, -0.3f);
                }
                else if (d.timer <= 0.0f) { d.state = DroneState::Recover; d.timer = 0.8f; }
                break;
            case DroneState::SpitWindup:
                d.vel = Mul(d.vel, std::exp(-6.0f * dt));
                d.timer -= dt;
                if (d.timer <= 0.0f)
                {
                    Projectile p;
                    p.kind = ProjKind::Acid;
                    p.pos = d.pos;
                    XMFLOAT3 aim = Add(chest, Mul(m_vel, dist / 16.0f));
                    p.vel = Add(Mul(Norm(Sub(aim, d.pos)), 16.0f), XMFLOAT3(0, dist * 0.18f, 0));
                    p.damage = 10.0f;
                    m_projectiles.push_back(p);
                    m_audio.Play(Sfx::Spit, 0.8f);
                    d.state = DroneState::Recover;
                    d.timer = 0.6f;
                }
                break;
            case DroneState::Recover:
                d.vel = Mul(d.vel, std::exp(-3.0f * dt));
                d.timer -= dt;
                if (d.timer <= 0.0f) { d.state = DroneState::Chase; d.timer = Rand(1.6f, 3.0f); }
                break;
            }

            // Keep apart from each other and above the ground.
            for (auto& o : m_drones)
            {
                if (&o == &d || !o.alive) continue;
                XMFLOAT3 sep = Sub(d.pos, o.pos);
                float l = Len(sep);
                if (l < 2.5f && l > 0.01f) d.vel = Add(d.vel, Mul(sep, (2.5f - l) * 2.0f * dt / l));
            }
            d.pos = Add(d.pos, Mul(d.vel, dt));
            float floor = SupportHeight(d.pos, 0.4f) + 0.8f;
            if (d.pos.y < floor) { d.pos.y = floor; d.vel.y = std::max(0.0f, d.vel.y); }

            // Dripping.
            if (Rand() < dt * 3.0f)
            {
                Particle p;
                p.pos = d.pos; p.pos.y -= 0.4f;
                p.vel = XMFLOAT3(0, -1.0f, 0);
                p.gravity = 9.0f; p.size = 0.05f; p.kind = PGlow;
                p.color = XMFLOAT4(1.2f, 0.75f, 0.2f, 1.0f);
                p.life = p.maxLife = 1.2f; p.ground = true;
                m_particles.push_back(p);
            }
        }
    }

    void Game::UpdateWalkers(float dt)
    {
        for (auto& w : m_walkers)
        {
            w.phase += dt;
            if (w.freed)
            {
                w.kneel = std::min(1.0f, w.kneel + dt * 1.5f);
                continue;
            }
            // Sleepwalking toward the harbour, humming.
            if (w.pos.z > 17.5f)
            {
                w.pos.z -= w.speed * dt;
                w.pos.x += std::sin(w.phase * 0.5f + w.yaw) * 0.15f * dt;
            }
            w.pos.y = SupportHeight(Add(w.pos, XMFLOAT3(0, 0.5f, 0)), 0.2f);
        }
    }

    void Game::UpdatePylons(float dt)
    {
        for (auto& p : m_pylons)
        {
            p.pulse = std::max(0.0f, p.pulse - dt * 1.2f);
            p.clench = std::max(0.0f, p.clench - dt * 1.0f);
        }
    }

    void Game::UpdateCantor(float dt)
    {
        Cantor& c = m_cantor;
        if (!c.alive) return;
        c.hitFlash = std::max(0.0f, c.hitFlash - dt * 3.0f);
        XMFLOAT3 to = Sub(m_pos, c.pos);
        float dist = LenXZ(to);
        float wantYaw = std::atan2(to.x, -to.z);

        switch (c.state)
        {
        case 0:   // dropping from the ceiling of cloud
            c.y -= dt * 30.0f;
            if (c.y <= 0.0f)
            {
                c.y = 0.0f;
                c.state = 1;
                c.timer = 2.0f;
                Shockwave(c.pos, 6.0f, XMFLOAT3(1.0f, 0.7f, 0.3f));
                if (dist < 6.0f) DamagePlayer(15.0f, c.pos);
                m_audio.Play(Sfx::LanceImpact);
                m_audio.Play(Sfx::Roar);
                m_shake = 1.0f;
            }
            break;
        case 1:   // stalk
        {
            float turn = std::remainder(wantYaw - c.yaw, XM_2PI);
            c.yaw += std::clamp(turn, -2.0f * dt, 2.0f * dt);
            if (dist > 3.5f)
            {
                c.pos.x += std::sin(c.yaw) * 2.8f * dt;
                c.pos.z -= std::cos(c.yaw) * 2.8f * dt;
            }
            c.open = std::max(0.0f, c.open - dt * 0.6f);
            c.timer -= dt;
            if (dist < 5.0f && c.timer < 1.0f) { c.state = 2; c.timer = 0.9f; m_audio.Play(Sfx::LungeCharge, 0.8f, 0.5f); }
            else if (c.timer <= 0.0f && dist < 18.0f) { c.state = 3; c.timer = 1.1f; m_audio.Play(Sfx::Roar, 0.7f, 1.3f); }
            break;
        }
        case 2:   // slam
            c.timer -= dt;
            if (c.timer <= 0.0f)
            {
                XMFLOAT3 hit(c.pos.x + std::sin(c.yaw) * 2.0f, 0.0f, c.pos.z - std::cos(c.yaw) * 2.0f);
                Shockwave(hit, 5.5f, XMFLOAT3(1.0f, 0.6f, 0.2f));
                if (LenXZ(Sub(m_pos, hit)) < 5.5f) DamagePlayer(22.0f, hit);
                m_audio.Play(Sfx::LanceImpact, 0.8f, 1.3f);
                m_shake = 0.7f;
                c.state = 5;
                c.timer = 0.9f;
            }
            break;
        case 3:   // face opens like a flower
        {
            float turn = std::remainder(wantYaw - c.yaw, XM_2PI);
            c.yaw += std::clamp(turn, -1.5f * dt, 1.5f * dt);
            c.open = std::min(1.0f, c.open + dt * 1.2f);
            c.timer -= dt;
            if (c.timer <= 0.0f) { c.state = 4; c.timer = 1.6f; m_audio.Play(Sfx::Gel); }
            break;
        }
        case 4:   // gel jet
        {
            c.timer -= dt;
            float turn = std::remainder(wantYaw - c.yaw, XM_2PI);
            c.yaw += std::clamp(turn, -0.8f * dt, 0.8f * dt);
            if (Rand() < dt * 18.0f)
            {
                Projectile p;
                p.kind = ProjKind::Gel;
                p.pos = XMFLOAT3(c.pos.x + std::sin(c.yaw) * 1.5f, 3.4f, c.pos.z - std::cos(c.yaw) * 1.5f);
                float spread = Rand(-0.25f, 0.25f);
                float sp = Rand(11.0f, 15.0f);
                p.vel = XMFLOAT3(std::sin(c.yaw + spread) * sp, Rand(2.0f, 4.0f), -std::cos(c.yaw + spread) * sp);
                p.damage = 8.0f;
                p.radius = 0.5f;
                m_projectiles.push_back(p);
            }
            if (c.timer <= 0.0f) { c.state = 5; c.timer = 2.2f; }
            break;
        }
        case 5:   // recover (face still open: the moment to strike)
            c.timer -= dt;
            if (c.timer <= 0.0f) { c.state = 1; c.timer = Rand(2.5f, 4.0f); }
            break;
        }
        // Keep XiRo from walking through it.
        if (dist < 2.6f && c.y < 1.0f)
        {
            XMFLOAT3 push = Norm(XMFLOAT3(to.x, 0.0f, to.z));
            m_pos.x = c.pos.x + push.x * 2.6f;
            m_pos.z = c.pos.z + push.z * 2.6f;
        }
    }

    void Game::UpdateOmen(float dt)
    {
        if (m_chapter != 2) return;
        Omen& o = m_omen;
        o.hitFlash = std::max(0.0f, o.hitFlash - dt * 2.5f);
        XMFLOAT3 c = m_peakTop;
        XMFLOAT3 body(c.x, c.y + o.height, c.z);
        auto fireLance = [&]()
        {
            Projectile p;
            p.kind = ProjKind::Lance;
            p.pos = Add(body, XMFLOAT3(Rand(-6, 6), 4.0f, Rand(-6, 6)));
            XMFLOAT3 t = Add(m_pos, Mul(XMFLOAT3(m_vel.x, 0, m_vel.z), 0.8f));
            float dx = t.x - c.x, dz = t.z - c.z;
            float r = std::sqrt(dx * dx + dz * dz);
            if (r > 15.5f) { t.x = c.x + dx / r * 15.5f; t.z = c.z + dz / r * 15.5f; }
            t.y = c.y;
            p.target = t;
            p.delay = 1.1f;
            p.damage = 24.0f;
            p.radius = 3.8f;
            p.life = 6.0f;
            m_projectiles.push_back(p);
            m_audio.Play(Sfx::LanceCharge, 0.7f);
        };

        switch (o.phase)
        {
        case 0:
            o.height += (24.0f - o.height) * std::min(1.0f, dt * 0.4f);
            break;
        case 1:
            o.height += (22.0f - o.height) * std::min(1.0f, dt);
            if (o.handDown > 0.0f)
            {
                o.handDown -= dt;
            }
            else
            {
                o.timer -= dt;
                if (o.timer <= 0.0f)
                {
                    if (o.lances > 0 && o.lances % 3 == 0)
                    {
                        // The song falters: a hand comes down onto the spire. Strike it.
                        float a = std::atan2(m_pos.z - c.z, m_pos.x - c.x) + Rand(-0.6f, 0.6f);
                        o.handPos = XMFLOAT3(c.x + std::cos(a) * 9.0f, c.y + 0.8f, c.z + std::sin(a) * 9.0f);
                        o.handDown = 4.5f;
                        Shockwave(o.handPos, 4.0f, XMFLOAT3(1.0f, 0.8f, 0.4f));
                        if (LenXZ(Sub(m_pos, o.handPos)) < 3.2f) DamagePlayer(18.0f, o.handPos);
                        m_audio.Play(Sfx::LanceImpact, 0.9f, 0.8f);
                        m_shake = 0.8f;
                        o.lances++;
                        o.timer = 1.0f;
                    }
                    else
                    {
                        fireLance();
                        o.lances++;
                        o.timer = 1.7f;
                    }
                }
            }
            if (o.handHits >= 3)
            {
                o.phase = 2;
                o.timer = 0.0f;
                o.trueIndex = static_cast<int>(Rand() * 4.99f);
                for (int i = 0; i < 5; ++i) { o.mirrors[i] = Mirror{}; o.mirrors[i].angle = i * XM_2PI / 5.0f; o.mirrors[i].fire = 2.0f + i * 0.7f; }
                m_audio.Play(Sfx::Shatter);
                Say(L"XiRo", L"It split into five. Only one of them is singing. The scan will find it.", 4.0f);
                SetObjective(L"Mirror Chorus: strike the true form. Scan (D-pad down) to see which one bleeds light.");
            }
            break;
        case 2:
            o.height += (40.0f - o.height) * std::min(1.0f, dt);
            o.timer += dt;
            for (int i = 0; i < 5; ++i)
            {
                Mirror& m = o.mirrors[i];
                m.angle += 0.18f * dt;
                m.hitFlash = std::max(0.0f, m.hitFlash - dt * 3.0f);
                if (!m.alive)
                {
                    m.respawn -= dt;
                    if (m.respawn <= 0.0f) m.alive = true;
                    continue;
                }
                m.fire -= dt;
                if (m.fire <= 0.0f)
                {
                    m.fire = Rand(3.0f, 5.0f);
                    Projectile p;
                    p.kind = ProjKind::Orb;
                    p.pos = XMFLOAT3(c.x + std::cos(m.angle) * 9.0f, c.y + 3.5f, c.z + std::sin(m.angle) * 9.0f);
                    p.vel = Mul(Norm(Sub(Add(m_pos, XMFLOAT3(0, 1.2f, 0)), p.pos)), 9.0f);
                    p.damage = 9.0f;
                    p.radius = 0.5f;
                    p.life = 5.0f;
                    m_projectiles.push_back(p);
                }
            }
            if (o.trueHits >= 3)
            {
                o.phase = 3;
                o.height = 16.0f;
                o.meter = 0.0f;
                o.grabTimer = 9.0f;
                o.timer = 3.0f;
                m_lanternsRising = 1.0f;
                Say(L"Ah Kit", L"Lantern FM is carrying your signal across the whole city. Every rooftop, XiRo. They're singing back!", 5.0f);
                SetObjective(L"Overclock: survive while the city sings. When the core is full, press RB.");
            }
            break;
        case 3:
        {
            if (!o.overclocked)
            {
                o.meter = std::min(1.0f, o.meter + dt / 16.0f);
            }
            else
            {
                o.shell = std::max(0.0f, o.shell - dt * 0.6f);
                if (o.shell > 0.05f && Rand() < dt * 10.0f)
                    ShellShards(Add(body, XMFLOAT3(Rand(-5, 5), Rand(-4, 6), Rand(-5, 5))), 1, 6.0f, XMFLOAT3(0.6f, 0.75f, 0.9f));
                o.height += (3.2f - o.height) * std::min(1.0f, dt * 0.8f);
            }
            o.timer -= dt;
            if (o.timer <= 0.0f && !o.grabbing)
            {
                fireLance();
                o.timer = o.overclocked ? 3.2f : 2.4f;
            }
            // The grab: a dozen wet fingers reach for XiRo's chest.
            o.grabTimer -= dt;
            if (o.grabTimer <= 0.0f && !o.grabbing && o.grabWindup <= 0.0f)
            {
                o.grabWindup = 1.3f;
                o.handPos = XMFLOAT3(m_pos.x, c.y + 0.2f, m_pos.z);
                m_audio.Play(Sfx::LungeCharge, 0.9f, 0.6f);
            }
            if (o.grabWindup > 0.0f)
            {
                o.grabWindup -= dt;
                if (o.grabWindup <= 0.0f)
                {
                    if (LenXZ(Sub(m_pos, o.handPos)) < 2.6f && m_dodge < 0.0f && !m_grappling)
                    {
                        o.grabbing = true;
                        LeaveMoves();
                        m_grabbed = true;
                        o.mash = 0;
                        o.timer = 3.0f;
                        m_audio.Play(Sfx::Roar, 0.9f, 0.9f);
                        Say(L"XiRo", L"It has me. Mash X!", 2.5f);
                    }
                    o.grabTimer = Rand(7.0f, 10.0f);
                }
            }
            if (o.grabbing)
            {
                m_grabHold += dt;
                if (o.mash >= 7)
                {
                    o.grabbing = false;
                    m_grabbed = false;
                    m_grabHold = 0.0f;
                    Ichor(Add(m_pos, XMFLOAT3(0, 1.0f, 0)), 50, 5.0f, false);
                    m_audio.Play(Sfx::Hit, 1.0f, 0.6f);
                    m_vel = XMFLOAT3(0, 5.0f, -4.0f);
                    o.timer = 2.0f;
                }
                else if (m_grabHold > 3.2f)
                {
                    o.grabbing = false;
                    m_grabbed = false;
                    m_grabHold = 0.0f;
                    DamagePlayer(30.0f, body);
                    m_vel = XMFLOAT3(0, 2.0f, 6.0f);
                    o.timer = 2.0f;
                }
            }
            if (o.heartHits >= 6)
            {
                o.phase = 4;
                o.deathTime = 0.0f;
                m_grabbed = false;
                o.grabbing = false;
                XMFLOAT3 heart(c.x, c.y + 3.2f, c.z);
                Ichor(heart, 400, 14.0f, true);
                ShellShards(heart, 30, 12.0f, XMFLOAT3(0.7f, 0.8f, 0.95f));
                m_audio.Play(Sfx::Burst);
                m_audio.Play(Sfx::ChordBreak);
                m_shake = 1.5f;
                m_goldRain = 1.0f;
                for (auto& p : m_projectiles) p.life = 0.0f;
            }
            break;
        }
        case 4:
            o.deathTime += dt;
            o.height += dt * 4.0f;
            if (o.deathTime > 1.0f && o.deathTime - dt <= 1.0f)
            {
                static const Line last[] = {
                    { L"Omen", L"You would share your mind with mortals?" },
                    { L"XiRo", L"They shared theirs with me first." },
                };
                SayLines(last, 2);
            }
            if (o.deathTime > 8.0f)
            {
                o.phase = 5;
                m_state = State::Choice;
                m_choice = 0;
                m_endingTime = 0.0f;
            }
            break;
        default:
            break;
        }
    }

    void Game::UpdateProjectiles(float dt)
    {
        XMFLOAT3 chest = Add(m_pos, XMFLOAT3(0, 1.1f, 0));
        for (auto& p : m_projectiles)
        {
            if (p.life <= 0.0f) continue;
            p.life -= dt;
            if (p.kind == ProjKind::Lance && p.delay > 0.0f)
            {
                p.delay -= dt;
                if (p.delay <= 0.0f)
                {
                    p.vel = Mul(Norm(Sub(p.target, p.pos)), 75.0f);
                    m_audio.Play(Sfx::Grapple, 0.6f, 0.5f);
                }
                continue;
            }
            if (p.kind == ProjKind::Acid || p.kind == ProjKind::Gel) p.vel.y -= 12.0f * dt;
            p.pos = Add(p.pos, Mul(p.vel, dt));

            // Trails.
            if (Rand() < dt * 40.0f)
            {
                Particle t;
                t.pos = p.pos;
                t.vel = Mul(p.vel, -0.05f);
                t.size = p.kind == ProjKind::Lance ? 0.6f : 0.15f;
                t.kind = PGlow;
                t.color = p.kind == ProjKind::Orb ? XMFLOAT4(0.7f, 0.9f, 1.2f, 1.0f)
                        : p.kind == ProjKind::Lance ? XMFLOAT4(1.6f, 1.1f, 0.4f, 1.0f)
                        : XMFLOAT4(0.7f, 1.2f, 0.2f, 1.0f);
                t.life = t.maxLife = 0.5f;
                m_particles.push_back(t);
            }

            if (p.kind == ProjKind::Lance)
            {
                if (p.pos.y <= p.target.y + 0.3f || Len(Sub(p.pos, p.target)) < 1.0f)
                {
                    p.life = 0.0f;
                    Shockwave(p.target, p.radius, XMFLOAT3(1.0f, 0.8f, 0.4f));
                    if (LenXZ(Sub(m_pos, p.target)) < p.radius && std::fabs(m_pos.y - p.target.y) < 3.0f) DamagePlayer(p.damage, p.target);
                    m_audio.Play(Sfx::LanceImpact);
                    m_shake = std::max(m_shake, 0.6f);
                }
                continue;
            }

            if (Len(Sub(p.pos, chest)) < p.radius + 0.5f)
            {
                DamagePlayer(p.damage, p.pos);
                p.life = 0.0f;
                Sparks(p.pos, XMFLOAT3(0.7f, 1.0f, 0.3f), 15, 3.0f);
                continue;
            }
            float ground = SupportHeight(p.pos, 0.1f);
            if (p.pos.y <= ground || InWater(p.pos))
            {
                p.life = 0.0f;
                if (!InWater(p.pos) && (p.kind == ProjKind::Acid || p.kind == ProjKind::Gel))
                {
                    Hazard h;
                    h.pos = XMFLOAT3(p.pos.x, ground, p.pos.z);
                    h.radius = p.kind == ProjKind::Gel ? 1.4f : 1.6f;
                    h.life = p.kind == ProjKind::Gel ? 6.0f : 4.0f;
                    h.dps = p.kind == ProjKind::Gel ? 14.0f : 10.0f;
                    h.color = p.kind == ProjKind::Gel ? XMFLOAT3(0.75f, 0.9f, 0.3f) : XMFLOAT3(0.5f, 1.0f, 0.15f);
                    m_hazards.push_back(h);
                    if (Rand() < 0.4f) m_audio.Play(Sfx::Acid, 0.5f);
                }
                Sparks(p.pos, XMFLOAT3(0.6f, 1.0f, 0.3f), 10, 2.5f);
            }
        }
        m_projectiles.erase(std::remove_if(m_projectiles.begin(), m_projectiles.end(), [](Projectile const& p) { return p.life <= 0.0f; }), m_projectiles.end());

        for (auto& h : m_hazards)
        {
            h.life -= dt;
            if (m_grounded && LenXZ(Sub(m_pos, h.pos)) < h.radius && std::fabs(m_pos.y - h.pos.y) < 0.6f)
            {
                if (m_dodge < 0.0f) { m_health -= h.dps * dt; m_hurtTime = 0.0f; m_damageFlash = std::max(m_damageFlash, 0.3f); }
                if (m_health <= 0.0f) DamagePlayer(1.0f, h.pos);
            }
            if (Rand() < dt * 6.0f)
            {
                Particle b;
                b.pos = XMFLOAT3(h.pos.x + Rand(-h.radius, h.radius) * 0.7f, h.pos.y + 0.05f, h.pos.z + Rand(-h.radius, h.radius) * 0.7f);
                b.vel = XMFLOAT3(0, Rand(0.3f, 0.9f), 0);
                b.size = 0.12f;
                b.color = XMFLOAT4(h.color.x, h.color.y, h.color.z, 0.8f);
                b.life = b.maxLife = 0.8f;
                m_particles.push_back(b);
            }
        }
        m_hazards.erase(std::remove_if(m_hazards.begin(), m_hazards.end(), [](Hazard const& h) { return h.life <= 0.0f; }), m_hazards.end());
    }

    // ------------------------------------------------------------------ particles

    void Game::Ichor(XMFLOAT3 pos, int count, float power, bool pool)
    {
        for (int i = 0; i < count; ++i)
        {
            Particle p;
            p.pos = pos;
            XMFLOAT3 dir = Norm(XMFLOAT3(Rand(-1, 1), Rand(-0.2f, 1.2f), Rand(-1, 1)));
            p.vel = Mul(dir, power * Rand(0.3f, 1.0f));
            p.gravity = 14.0f;
            p.drag = 0.4f;
            p.size = Rand(0.04f, 0.11f);
            p.kind = Rand() < 0.5f ? PStreak : PGlow;
            float g = Rand(0.65f, 0.85f);
            p.color = XMFLOAT4(1.3f, g, 0.18f, 1.0f);
            p.life = p.maxLife = Rand(0.8f, 1.6f);
            p.ground = pool && (i % 6 == 0);
            m_particles.push_back(p);
        }
        // A splash of warm light.
        Particle flash;
        flash.pos = pos;
        flash.size = 1.4f;
        flash.color = XMFLOAT4(1.4f, 0.8f, 0.2f, 1.0f);
        flash.life = flash.maxLife = 0.25f;
        m_particles.push_back(flash);
        if (pool)
        {
            float ground = SupportHeight(pos, 0.2f);
            if (!InWater(XMFLOAT3(pos.x, ground, pos.z)) && pos.y - ground < 8.0f)
            {
                Particle pl;
                pl.pos = XMFLOAT3(pos.x + Rand(-0.5f, 0.5f), ground + 0.03f, pos.z + Rand(-0.5f, 0.5f));
                pl.size = Rand(0.8f, 1.6f) * std::min(2.0f, 0.6f + count / 80.0f);
                pl.vel = XMFLOAT3(Rand(0.0f, 6.28f), 0, 0);
                pl.kind = PDecal;
                pl.color = XMFLOAT4(0.75f, 0.45f, 0.08f, Rand());
                pl.life = pl.maxLife = 1e9f;
                m_pools.push_back(pl);
                if (m_pools.size() > 160) m_pools.erase(m_pools.begin());
            }
        }
    }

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

    void Game::ShellShards(XMFLOAT3 pos, int count, float power, XMFLOAT3 color)
    {
        for (int i = 0; i < count; ++i)
        {
            Debris d;
            d.pos = pos;
            d.vel = Mul(Norm(XMFLOAT3(Rand(-1, 1), Rand(0.2f, 1.2f), Rand(-1, 1))), power * Rand(0.4f, 1.0f));
            d.spin = XMFLOAT3(Rand(-9, 9), Rand(-9, 9), Rand(-9, 9));
            float s = Rand(0.15f, 0.45f);
            d.scale = XMFLOAT3(s, s * 0.25f, s * 0.8f);
            d.color = color;
            d.mesh = MeshKind::Sphere;
            d.surface = SurfSolid;
            d.emissive = 0.1f;
            d.life = Rand(3.0f, 6.0f);
            m_debris.push_back(d);
        }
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

    void Game::UpdateEffects(float dt)
    {
        XMFLOAT3 chest = Add(m_pos, XMFLOAT3(0, 1.0f, 0));
        for (auto& p : m_particles)
        {
            if (p.life <= 0.0f) continue;
            p.life -= dt;
            if (p.kind == PLarva)
            {
                // Pale larvae wriggle across the grating toward XiRo.
                XMFLOAT3 to = Sub(m_pos, p.pos);
                to.y = 0.0f;
                XMFLOAT3 dir = Norm(to);
                p.vel = Lerp(p.vel, Mul(dir, 2.6f), std::min(1.0f, dt * 2.0f));
                p.pos = Add(p.pos, Mul(p.vel, dt));
                p.pos.y = SupportHeight(Add(p.pos, XMFLOAT3(0, 0.5f, 0)), 0.1f);
                if (LenXZ(to) < 0.7f && std::fabs(m_pos.y - p.pos.y) < 1.0f && m_state == State::Playing)
                {
                    DamagePlayer(4.0f, p.pos);
                    p.life = 0.0f;
                }
                continue;
            }
            p.vel.y -= p.gravity * dt;
            float drag = std::exp(-p.drag * dt);
            p.vel = Mul(p.vel, drag);
            p.pos = Add(p.pos, Mul(p.vel, dt));
            if (p.ground && p.vel.y < 0.0f)
            {
                float g = SupportHeight(p.pos, 0.05f);
                if (p.pos.y <= g)
                {
                    p.life = 0.0f;
                    if (!InWater(p.pos) && m_pools.size() < 200)
                    {
                        Particle pl;
                        pl.pos = XMFLOAT3(p.pos.x, g + 0.025f + Rand() * 0.01f, p.pos.z);
                        pl.size = Rand(0.15f, 0.4f);
                        pl.vel = XMFLOAT3(Rand(0.0f, 6.28f), 0, 0);
                        pl.kind = PDecal;
                        pl.color = XMFLOAT4(0.75f, 0.45f, 0.08f, Rand());
                        pl.life = pl.maxLife = 1e9f;
                        m_pools.push_back(pl);
                    }
                }
            }
        }
        m_particles.erase(std::remove_if(m_particles.begin(), m_particles.end(), [](Particle const& p) { return p.life <= 0.0f; }), m_particles.end());
        if (m_particles.size() > 6000) m_particles.erase(m_particles.begin(), m_particles.begin() + (m_particles.size() - 6000));
        (void)chest;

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

        // Lightning and thunder.
        m_lightning = std::max(0.0f, m_lightning - dt * 4.0f);
        m_nextLightning -= dt;
        if (m_nextLightning <= 0.0f && m_skyClear < 0.5f)
        {
            m_lightning = m_reduceFlashes ? 0.25f : 1.0f;
            m_nextLightning = Rand(7.0f, 16.0f);
            m_audio.Play(Sfx::Thunder, 0.7f, Rand(0.8f, 1.1f));
        }

        // Lanterns rising from rooftops when the city sings back.
        if (m_lanternsRising > 0.0f && Rand() < dt * 40.0f * m_lanternsRising && !m_towers.empty())
        {
            auto const& t = m_towers[static_cast<size_t>(Rand() * (m_towers.size() - 1))];
            Particle l;
            l.pos = XMFLOAT3(t.row0.w + Rand(-2, 2), t.row1.w + t.row1.y * 0.5f + 1.0f, t.row2.w + Rand(-2, 2));
            l.vel = XMFLOAT3(Rand(-0.4f, 0.4f) + 0.6f, Rand(1.5f, 3.0f), Rand(-0.4f, 0.4f));
            l.size = Rand(0.35f, 0.6f);
            l.kind = PLantern;
            l.color = XMFLOAT4(1.6f, 0.75f, 0.25f, Rand());
            l.life = l.maxLife = 60.0f;
            l.fade = false;
            m_particles.push_back(l);
        }
        // Gold rain after the heart bursts.
        if (m_goldRain > 0.0f)
        {
            m_goldRain = std::max(0.0f, m_goldRain - dt * 0.02f);
            for (int i = 0; i < 6; ++i)
            {
                if (Rand() > m_goldRain) continue;
                Particle g;
                g.pos = XMFLOAT3(m_camPos.x + Rand(-40, 40), m_camPos.y + Rand(15, 30), m_camPos.z + Rand(-40, 40));
                g.vel = XMFLOAT3(0, -14.0f, 0);
                g.size = 0.08f;
                g.kind = PStreak;
                g.color = XMFLOAT4(1.4f, 0.85f, 0.25f, 1.0f);
                g.life = g.maxLife = 2.5f;
                m_particles.push_back(g);
            }
        }
    }

    // ------------------------------------------------------------------ settings

    int Game::SettingsCount() const { return 13; }

    void Game::SettingLabel(int item, wchar_t* out, size_t size) const
    {
        const wchar_t* screens[4] = { L"Full screen", L"3D glasses (side-by-side)",
            L"3D TV, side-by-side (set the TV to SBS 3D)", L"3D TV, top/bottom (set the TV to TAB 3D)" };
        const wchar_t* stereo = screens[std::clamp(m_screenSetup, 0, 3)];
        const wchar_t* quality = m_quality == Quality::Auto ? L"Auto (best for this console)" : (m_quality == Quality::Fidelity ? L"Fidelity" : L"Performance");
        const wchar_t* res[4] = { L"Auto (follows the TV)", L"1080p", L"1440p", L"2160p (4K)" };
        switch (item)
        {
        case 0: swprintf_s(out, size, L"Screen: %s", stereo); break;
        case 1: swprintf_s(out, size, m_screenSetup == 0 ? L"3D depth: %.0f mm (used when Screen is set to 3D)" : L"3D depth: %.0f mm (hold \u2190 \u2192)", m_eyeSeparation * 1000.0f); break;
        case 2: swprintf_s(out, size, L"Graphics: %s", quality); break;
        case 3: swprintf_s(out, size, L"Output resolution: %s \u00B7 now %ux%u", res[std::clamp(m_outputRes, 0, 3)], m_width, m_height); break;
        case 4: swprintf_s(out, size, L"Subtitles: %s", m_subtitles == 0 ? L"off (voices only)" : (m_subtitles == 1 ? L"on" : L"large")); break;
        case 5: swprintf_s(out, size, L"Look speed: %.0f%%", m_lookSpeed * 100.0f); break;
        case 6: swprintf_s(out, size, L"Invert look up/down: %s", m_invertY ? L"on" : L"off"); break;
        case 7: swprintf_s(out, size, L"Reduce flashing and camera shake: %s", m_reduceFlashes ? L"on" : L"off"); break;
        case 8: swprintf_s(out, size, L"Escape grabs by holding X: %s", m_easyGrab ? L"on" : L"off"); break;
        case 9: swprintf_s(out, size, L"HUD: %s", m_showHud ? L"full" : L"subtitles only (streaming)"); break;
        case 10:
        {
            VoiceStatus st = m_voice.Status();
            const wchar_t* listen = st == VoiceStatus::Listening ? L"listening" : (st == VoiceStatus::Starting ? L"starting" :
                (st == VoiceStatus::Denied ? L"off in Xbox privacy settings" : L"no microphone"));
            swprintf_s(out, size, L"XiRo talks back: %s \u00B7 voice commands %s", m_voiceReplies ? L"on" : L"off", listen);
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
            // Screen setup: full screen, or 3D for 3D glasses or a 3D TV in its side-by-side or top/bottom format.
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
        case 7: m_reduceFlashes = !m_reduceFlashes; break;
        case 8: m_easyGrab = !m_easyGrab; break;
        case 9: m_showHud = !m_showHud; break;
        case 10: m_voiceReplies = !m_voiceReplies; break;
        case 11: Reply(SetHeadset(!m_xr.Active())); break;
        default: break;
        }
    }
}

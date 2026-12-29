// XiRo: Lantern Over Victoria - talking to XiRo.
// Voice commands work the controls, XiRo answers out loud (and in the voice panel), and a few
// commands hand XiRo a whole job: guide me to the objective, scan the area, take them out.
// Jobs run by feeding the same inputs a player would, so the game rules stay the same;
// moving the left stick or pressing A, B, X or RT takes control straight back.
#include "pch.h"
#include "Game.h"

using namespace DirectX;
using namespace winrt;
using namespace winrt::Windows::Gaming::Input;

namespace
{
    XMFLOAT3 Add(XMFLOAT3 a, XMFLOAT3 b) { return XMFLOAT3(a.x + b.x, a.y + b.y, a.z + b.z); }
    XMFLOAT3 Sub(XMFLOAT3 a, XMFLOAT3 b) { return XMFLOAT3(a.x - b.x, a.y - b.y, a.z - b.z); }
    float Len(XMFLOAT3 a) { return std::sqrt(a.x * a.x + a.y * a.y + a.z * a.z); }
    float LenXZ(XMFLOAT3 a) { return std::sqrt(a.x * a.x + a.z * a.z); }

    float WrapAngle(float a)
    {
        while (a > XM_PI) a -= XM_2PI;
        while (a < -XM_PI) a += XM_2PI;
        return a;
    }
}

namespace Lantern
{
    // ------------------------------------------------------------------ replies

    void Game::Reply(std::wstring const& text)
    {
        m_voiceReply = text;
        m_voiceShow = std::max(3.5f, 1.5f + static_cast<float>(text.size()) * 0.06f);
        if (m_voiceReplies) m_voice.Speak(text);
    }

    const wchar_t* Game::HintText() const
    {
        if (m_reconstructing)
            return L"Scrub time with the triggers. Press A just as the strand touches the hull, about four fifths of the way along.";
        if (m_grabbed)
            return L"Mash X. Break the grip.";
        if (m_chapter == 2)
        {
            if (m_omen.phase == 1) return L"Keep moving and read the lances with Foresight. When a hand comes down on the spire, strike it. Or say take them out.";
            if (m_omen.phase == 2) return L"Only one mirror is the real Omen. Scan with D-pad down to find it, then strike that one. Or say take them out.";
            if (m_omen.phase == 3)
            {
                if (m_omen.overclocked) return L"Overclocked. Strike the heart.";
                if (m_omen.meter >= 1.0f) return L"The Lantern Core is full. Press R B, or say overclock.";
                return L"Strike the heart to fill the Lantern Core. Or say take them out.";
            }
        }
        if (m_cantor.alive) return L"Its shell turns the blade. Wait for the face to open, then strike. Or say take it out.";
        if (m_chapter == 1 && m_step == 4) return L"Scan with D-pad down to see each pylon's rings. Strike from the lowest note to the highest. Or say solve the puzzle.";
        if (m_chapter == 1 && m_step == 0) return L"Scan with D-pad down to see the threads on the sleepers, then cut them with X. Or say cut the threads.";
        for (auto const& d : m_drones)
            if (d.alive) return L"Drones close. L B slows time, X strikes, or drop onto one from above. Or say take them out.";
        for (auto const& c : m_clues)
            if (!c.found && c.chapter == m_chapter && ((m_chapter == 0 && m_step == 2) || (m_chapter == 1 && m_step == 1)))
                return L"Turn on the scan with D-pad down near the glowing traces. Or say scan the area.";
        if (m_anchorTarget >= 0) return L"There's an anchor in sight. Pull R T to Shadowline to it. Or say guide me.";
        return L"Say guide me and I'll take us to the next objective.";
    }

    // ------------------------------------------------------------------ commands

    void Game::UpdateVoice(float dt)
    {
        m_voiceShow = std::max(0.0f, m_voiceShow - dt);
        m_voiceVeil = std::max(0.0f, m_voiceVeil - dt);

        if (!m_voiceNoticeShown && m_state == State::Playing)
        {
            VoiceStatus st = m_voice.Status();
            if (st == VoiceStatus::Denied)
            {
                m_voiceNoticeShown = true;
                m_voiceHeard.clear();
                Reply(L"Voice commands are off. Turn on speech recognition in the Xbox privacy settings and I'll listen.");
            }
            else if (st != VoiceStatus::Starting) m_voiceNoticeShown = true;
        }

        VoiceCmd cmd;
        std::wstring heard;
        while (m_voice.Poll(cmd, heard))
        {
            m_voiceHeard = heard;
            m_voiceShow = std::max(m_voiceShow, 2.0f);
            XiCrash::EventW(L"Voice: \u201C%s\u201D (command %d).", heard.c_str(), static_cast<int>(cmd));
            RunVoiceCommand(cmd);
        }

        m_autoScanHold = false;
        UpdateAutopilot(dt);
    }

    void Game::StartAuto(AutoTask task)
    {
        m_auto = task;
        m_autoTime = 0.0f;
        m_autoCheck = 0.0f;
        m_autoStuck = 0.0f;
        m_autoStrike = 0.0f;
        m_autoGrapple = 0.0f;
        m_autoFound = 0;
        m_autoLast = m_pos;
        LeaveMoves();   // jobs run on foot
    }

    void Game::RunVoiceCommand(VoiceCmd command)
    {
        bool playing = m_state == State::Playing && m_respawnTimer <= 0.0f;

        switch (command)
        {
        case VoiceCmd::Hello:
            Reply(L"I'm XiRo, Unit 01, the harbour's guardian. Ask me what's next, or tell me where to go.");
            return;
        case VoiceCmd::Thanks:
            Reply(std::fmod(m_time, 2.0f) < 1.0f ? L"Anytime." : L"That's what I'm here for.");
            return;
        case VoiceCmd::VoiceOff:
            Reply(L"Going quiet. I'll answer on screen.");
            m_voiceReplies = false;
            SaveProgress();
            return;
        case VoiceCmd::VoiceOn:
            m_voiceReplies = true;
            SaveProgress();
            Reply(L"I'm back.");
            return;
        case VoiceCmd::HeadsetOn: Reply(SetHeadset(true)); return;
        case VoiceCmd::HeadsetOff: Reply(SetHeadset(false)); return;
        case VoiceCmd::Recenter: Reply(RecenterHeadset()); return;
        case VoiceCmd::FirstPerson: m_thirdPerson = false; Reply(L"Through my eyes."); return;
        case VoiceCmd::ThirdPerson: m_thirdPerson = true; Reply(L"Camera behind me."); return;
        case VoiceCmd::StreamView:
            // Back to full screen from a 3D setup; 3D itself is only set up in Settings.
            m_screenSetup = 0;
            m_mode = StereoMode::Mono;
            SaveProgress();
            Reply(L"Full screen.");
            return;
        default: break;
        }

        // Menus and scenes.
        if (m_state == State::Title)
        {
            if (command == VoiceCmd::Next || command == VoiceCmd::Resume)
            {
                StartChapter(m_unlocked);
                m_state = State::Playing;
                Reply(L"Let's go.");
            }
            return;
        }
        if (m_state == State::Interlude)
        {
            if (command == VoiceCmd::Next) m_interludeTime = 1000.0f;
            if (command == VoiceCmd::Skip) m_interludeLine = 1000;
            return;
        }
        if (m_state == State::Ending || m_state == State::Credits)
        {
            if (command == VoiceCmd::Next || command == VoiceCmd::Skip) m_endingTime += 6.0f;
            return;
        }
        if (m_state == State::Paused)
        {
            if (command == VoiceCmd::Resume && (!m_controllerLost || m_hasController))
            {
                m_controllerLost = false;
                m_state = State::Playing;
                Reply(L"Back in.");
            }
            return;
        }
        if (m_state != State::Playing) return;

        switch (command)
        {
        case VoiceCmd::Pause:
            m_state = State::Paused;
            m_menu = 0;
            m_auto = AutoTask::None;
            Reply(L"Paused. Say resume when you're ready.");
            return;
        case VoiceCmd::Objective:
            Reply(m_objective && m_objective[0] ? std::wstring(L"Objective: ") + m_objective : std::wstring(L"No orders yet. Stay sharp."));
            return;
        case VoiceCmd::Hint:
            Reply(HintText());
            return;
        case VoiceCmd::Status:
        {
            wchar_t s[200];
            int hull = static_cast<int>(std::round(std::max(0.0f, m_health)));
            const wchar_t* state = m_health > 75.0f ? L"Systems green" : (m_health > 35.0f ? L"Hull damaged but holding" : L"Hull critical, I need to break off");
            const wchar_t* fore = m_foresight > 0.0f ? L"Foresight is running." : (m_foresightCooldown > 0.0f ? L"Foresight is recharging." : L"Foresight is ready.");
            swprintf_s(s, L"%s. Hull at %d percent. %s", state, hull, fore);
            Reply(s);
            return;
        }
        case VoiceCmd::Stop:
            m_voiceVeil = 0.0f;
            if (m_auto != AutoTask::None) { m_auto = AutoTask::None; Reply(L"Standing by. You have control."); }
            else Reply(L"Holding.");
            return;
        case VoiceCmd::Guide:
        {
            XMFLOAT3 t; float stop; int kind;
            if (!GuideTarget(t, stop, kind)) { Reply(L"Nothing to chase right now. Ask me what's next."); return; }
            StartAuto(AutoTask::Guide);
            Reply(kind == 2 ? L"Hostiles ahead. Moving in." : (kind == 1 ? L"I see a trace. Follow me." : L"On my way. Move the stick any time to take over."));
            return;
        }
        case VoiceCmd::Fight:
        {
            XMFLOAT3 t; float reach; bool strike;
            if (!m_grabbed && !FightTarget(t, reach, strike)) { Reply(L"Nothing here to fight."); return; }
            StartAuto(AutoTask::Fight);
            Reply(m_chapter == 1 && m_step == 4 ? L"Lowest note first. Watch." : (m_chapter == 1 && m_step == 0 ? L"Cutting the threads." : L"Engaging."));
            return;
        }
        case VoiceCmd::ScanArea:
            StartAuto(AutoTask::Scan);
            Reply(m_scanUnlocked ? L"Resonance scan." : L"Scanning.");
            return;
        default:
            break;
        }

        if (!playing || m_reconstructing) return;
        switch (command)
        {
        case VoiceCmd::Grapple:
        {
            int target = m_anchorTarget;
            if (target < 0)
            {
                // Nothing under the crosshair: take the nearest anchor that isn't below us.
                float best = 1e9f;
                for (int i = 0; i < static_cast<int>(m_anchors.size()); ++i)
                {
                    XMFLOAT3 a = m_anchors[i].pos;
                    float l = Len(Sub(a, m_pos));
                    if (l < 4.0f || l > 45.0f || a.y < m_pos.y - 3.0f) continue;
                    if (l < best) { best = l; target = i; }
                }
            }
            if (target < 0) { Reply(L"No anchor in reach."); return; }
            if (!m_grappling && m_grappleCooldown <= 0.0f)
            {
                m_anchorTarget = target;
                StartGrapple();
            }
            return;
        }
        case VoiceCmd::Jump:
            if (m_grounded && !m_grappling) { m_vel.y = 7.6f; m_grounded = false; m_audio.Play(Sfx::Jump); }
            return;
        case VoiceCmd::SuperJump:
            if (m_grounded && !m_grappling && !m_flying) { m_vel.y = 7.6f; m_grounded = false; }
            m_superUsed = false;
            SuperJump();
            return;
        case VoiceCmd::Fly:
            if (m_flying) Reply(L"Already airborne.");
            else { ToggleFlight(); if (m_flying) Reply(L"Thrusters on. Y or say land to come down."); }
            return;
        case VoiceCmd::Land:
            if (m_flying) { ToggleFlight(); Reply(L"Coming down."); }
            else if (m_onBike) { ToggleBike(); Reply(L"Bike's away."); }
            else Reply(L"Feet are on the ground.");
            return;
        case VoiceCmd::Bike:
            if (m_onBike) Reply(L"Already riding.");
            else { ToggleBike(); if (m_onBike) Reply(L"Bike's here. Let's ride."); }
            return;
        case VoiceCmd::BikeOff:
            if (m_onBike) { ToggleBike(); Reply(L"Bike's away."); }
            else Reply(L"I'm on foot.");
            return;
        case VoiceCmd::Dodge: StartDodge(); return;
        case VoiceCmd::Strike: Slash(); return;
        case VoiceCmd::Kick: Kick(); return;
        case VoiceCmd::Foresight:
            if (m_foresightCooldown <= 0.0f && m_foresight <= 0.0f) { m_foresight = 3.0f; m_audio.Play(Sfx::ForesightOn); }
            else Reply(L"Foresight is recharging.");
            return;
        case VoiceCmd::Veil:
            m_voiceVeil = 8.0f;
            Reply(L"Veiled. Stay still.");
            return;
        case VoiceCmd::Overclock:
            if (m_chapter == 2 && m_omen.phase == 3 && m_omen.meter >= 1.0f && !m_omen.overclocked)
            {
                m_omen.overclocked = true;
                m_audio.Play(Sfx::Overclock);
                m_shake = 1.0f;
                Reply(L"Overclock. Lantern Core open.");
            }
            else Reply(L"The Lantern Core isn't ready.");
            return;
        default:
            return;
        }
    }

    // ------------------------------------------------------------------ jobs

    bool Game::GuideTarget(XMFLOAT3& target, float& stopDist, int& kind) const
    {
        auto nearest = [&](XMFLOAT3 p, float& best) { float l = Len(Sub(p, m_pos)); if (l < best) { best = l; return true; } return false; };
        float best = 1e9f;
        bool found = false;

        // Clues the story is asking for.
        bool clueStep = (m_chapter == 0 && m_step == 2) || (m_chapter == 1 && m_step == 1);
        if (clueStep)
        {
            for (auto const& c : m_clues)
                if (!c.found && c.chapter == m_chapter && nearest(c.pos, best)) { target = c.pos; found = true; }
            if (found) { stopDist = 3.0f; kind = 1; return true; }
        }

        // Enemies the story is asking for.
        if (m_cantor.alive && m_cantor.y < 30.0f) { target = m_cantor.pos; stopDist = 7.0f; kind = 2; return true; }
        if (m_chapter == 1 && m_step == 4)
        {
            for (auto const& p : m_pylons)
                if (!p.locked && p.freq == m_pylonNext) { target = p.pos; stopDist = 3.5f; kind = 2; return true; }
        }
        if (m_chapter == 1 && m_step == 0)
        {
            for (auto const& w : m_walkers)
                if (!w.freed && nearest(w.pos, best)) { target = w.pos; found = true; }
            if (found) { stopDist = 3.0f; kind = 2; return true; }
        }
        for (auto const& d : m_drones)
            if (d.alive && nearest(d.pos, best)) { target = d.pos; found = true; }
        if (found) { stopDist = 4.0f; kind = 2; return true; }

        // Places.
        if (m_chapter == 0 && m_step == 0)
        {
            // Along the cranes: the next anchor a crane's length away.
            float score = 1e9f;
            for (auto const& a : m_anchors)
            {
                if (a.area != 0) continue;
                float l = Len(Sub(a.pos, m_pos));
                if (l < 8.0f || l > 50.0f || a.pos.y < m_pos.y - 3.0f) continue;
                float sc = std::fabs(l - 18.0f);
                if (sc < score) { score = sc; target = a.pos; found = true; }
            }
            if (found) { stopDist = 1.5f; kind = 0; return true; }
        }
        if (m_chapter == 1 && m_step < 4) { target = m_towerBase; stopDist = 8.0f; kind = 0; return LenXZ(Sub(target, m_pos)) > stopDist; }
        if (m_chapter == 2) { target = m_peakTop; stopDist = 6.0f; kind = 0; return LenXZ(Sub(target, m_pos)) > stopDist; }
        return false;
    }

    bool Game::FightTarget(XMFLOAT3& target, float& reach, bool& strikeNow) const
    {
        strikeNow = true;
        if (m_chapter == 2)
        {
            Omen const& o = m_omen;
            if (o.phase == 1 && o.handDown > 0.0f) { target = o.handPos; reach = 2.8f; return true; }
            if (o.phase == 2)
            {
                Mirror const& mr = o.mirrors[o.trueIndex];
                target = XMFLOAT3(m_peakTop.x + std::cos(mr.angle) * 9.0f, m_peakTop.y + 2.5f, m_peakTop.z + std::sin(mr.angle) * 9.0f);
                reach = 3.0f;
                return true;
            }
            if (o.phase == 3 && o.overclocked) { target = XMFLOAT3(m_peakTop.x, m_peakTop.y + 3.2f, m_peakTop.z); reach = 3.6f; return true; }
            if (o.phase == 3) { target = XMFLOAT3(m_peakTop.x, m_peakTop.y + o.height, m_peakTop.z); reach = 2.6f; return true; }
        }
        if (m_cantor.alive && m_cantor.y < 1.0f)
        {
            target = m_cantor.pos;
            strikeNow = m_cantor.open > 0.5f || m_omen.overclocked;
            reach = strikeNow ? 3.6f : 6.5f;   // keep clear of the shell until the face opens
            return true;
        }
        if (m_chapter == 1 && m_step == 4)
        {
            for (auto const& p : m_pylons)
                if (!p.locked && p.freq == m_pylonNext) { target = p.pos; reach = 2.8f; return true; }
        }

        float best = 45.0f;
        bool found = false;
        for (auto const& d : m_drones)
        {
            if (!d.alive) continue;
            float l = Len(Sub(d.pos, m_pos));
            if (l < best) { best = l; target = d.pos; reach = 2.4f; found = true; }
        }
        if (m_chapter == 1 && m_step == 0)
        {
            for (auto const& w : m_walkers)
            {
                if (w.freed) continue;
                float l = Len(Sub(w.pos, m_pos));
                if (l < best) { best = l; target = w.pos; reach = 2.2f; found = true; }
            }
        }
        // Larvae on the peak deck.
        if (!found && m_chapter == 2)
        {
            for (auto const& p : m_particles)
            {
                if (p.kind != PLarva || p.life <= 0.0f) continue;
                float l = Len(Sub(p.pos, m_pos));
                if (l < std::min(best, 14.0f)) { best = l; target = p.pos; reach = 2.0f; found = true; }
            }
        }
        return found;
    }

    int Game::AutoAnchor(XMFLOAT3 target) const
    {
        // The anchor in reach that gets XiRo closest to the target.
        float here = Len(Sub(target, m_pos));
        int best = -1;
        float bestScore = 1e9f;
        for (int i = 0; i < static_cast<int>(m_anchors.size()); ++i)
        {
            XMFLOAT3 a = m_anchors[i].pos;
            float l = Len(Sub(a, m_pos));
            if (l < 3.5f || l > 60.0f || a.y < m_pos.y - 3.0f) continue;
            float left = Len(Sub(target, a));
            if (left > here - 4.0f) continue;
            float score = left + l * 0.3f;
            if (score < bestScore) { bestScore = score; best = i; }
        }
        return best;
    }

    void Game::SteerTo(XMFLOAT3 target, float dt)
    {
        XMFLOAT3 d = Sub(target, m_pos);
        if (LenXZ(d) > 0.2f)
        {
            float want = std::atan2(d.x, -d.z);   // yaw 0 faces -Z
            float diff = WrapAngle(want - m_yaw);
            m_yaw += std::clamp(diff, -5.0f * dt, 5.0f * dt);
        }
        float eye = m_pos.y + 1.62f;
        float pitch = std::clamp(std::atan2(target.y - eye, std::max(0.5f, LenXZ(d))), -0.9f, 0.9f);
        m_pitch += (pitch - m_pitch) * std::min(1.0f, dt * 4.0f);
    }

    void Game::UpdateAutopilot(float dt)
    {
        // Mirror Veil asked for by voice: hold LT while XiRo stands still.
        if (m_voiceVeil > 0.0f && m_state == State::Playing && !m_reconstructing)
        {
            if (std::fabs(m_pad.LeftThumbstickX) > 0.3 || std::fabs(m_pad.LeftThumbstickY) > 0.3) m_voiceVeil = 0.0f;
            else m_pad.LeftTrigger = std::max(m_pad.LeftTrigger, 1.0);
        }

        if (m_auto == AutoTask::None) return;
        if (m_state != State::Playing) { if (m_state != State::Paused) m_auto = AutoTask::None; return; }

        // The player takes over by moving or pressing an action.
        bool moved = std::fabs(m_pad.LeftThumbstickX) > 0.35 || std::fabs(m_pad.LeftThumbstickY) > 0.35;
        auto takeover = GamepadButtons::A | GamepadButtons::B | GamepadButtons::X | GamepadButtons::Y | GamepadButtons::DPadUp;
        if ((moved || (m_pressed & takeover) != GamepadButtons::None || m_rtPressed) && !m_grabbed)
        {
            m_auto = AutoTask::None;
            Reply(L"All yours.");
            return;
        }
        if (m_respawnTimer > 0.0f) { m_auto = AutoTask::None; return; }

        m_autoTime += dt;
        m_autoStrike = std::max(0.0f, m_autoStrike - dt);
        m_autoGrapple = std::max(0.0f, m_autoGrapple - dt);

        auto press = [&](GamepadButtons b) { m_pressed = m_pressed | b; m_pad.Buttons = m_pad.Buttons | b; };
        auto walk = [&](XMFLOAT3 target, float stopDist, bool sprint)
        {
            XMFLOAT3 d = Sub(target, m_pos);
            float dist = LenXZ(d);
            SteerTo(target, dt);
            if (dist <= stopDist || m_grappling) return dist;
            float diff = std::fabs(WrapAngle(std::atan2(d.x, -d.z) - m_yaw));
            float speed = diff > 0.9f ? 0.25f : 1.0f;
            // Don't walk into the harbour unless the target is in it.
            XMFLOAT3 ahead(m_pos.x + std::sin(m_yaw) * 1.5f, m_pos.y, m_pos.z - std::cos(m_yaw) * 1.5f);
            if (m_grounded && InWater(XMFLOAT3(ahead.x, -1.2f, ahead.z)) && !InWater(XMFLOAT3(m_pos.x, -1.2f, m_pos.z)) &&
                !InWater(XMFLOAT3(target.x, -1.2f, target.z)) && SupportHeight(ahead, 0.3f) < -1.0f)
                speed = 0.0f;
            m_pad.LeftThumbstickY = speed;
            m_pad.LeftThumbstickX = 0.0;
            if (sprint && dist > 10.0f && speed > 0.5f) m_pad.Buttons = m_pad.Buttons | GamepadButtons::LeftThumbstick;
            return dist;
        };
        auto stuckCheck = [&](bool wantsToMove)
        {
            m_autoCheck += dt;
            if (m_autoCheck < 1.5f) return false;
            m_autoCheck = 0.0f;
            float travelled = Len(Sub(m_pos, m_autoLast));
            m_autoLast = m_pos;
            if (!wantsToMove || m_grappling || travelled > 0.8f) { m_autoStuck = 0.0f; return false; }
            m_autoStuck += 1.5f;
            if (m_grounded) { m_vel.y = 7.6f; m_grounded = false; m_audio.Play(Sfx::Jump); }   // hop over the edge in the way
            return m_autoStuck >= 6.0f;
        };
        auto tryGrapple = [&](XMFLOAT3 target, bool always)
        {
            if (m_autoGrapple > 0.0f || m_grappling || m_grappleCooldown > 0.0f || !m_grounded) return;
            m_autoGrapple = 0.6f;
            XMFLOAT3 d = Sub(target, m_pos);
            if (!always && d.y < 2.0f && LenXZ(d) < 22.0f) return;
            int a = AutoAnchor(target);
            if (a < 0) return;
            m_anchorTarget = a;
            StartGrapple();
        };

        switch (m_auto)
        {
        case AutoTask::Scan:
        {
            m_autoScanHold = true;   // hold the scan
            int bestClue = -1;
            float best = 16.0f;
            for (int i = 0; i < static_cast<int>(m_clues.size()); ++i)
            {
                auto const& c = m_clues[i];
                if (c.found || c.chapter != m_chapter) continue;
                float l = Len(Sub(c.pos, m_camPos));
                if (l < best) { best = l; bestClue = i; }
            }
            if (bestClue >= 0) SteerTo(m_clues[bestClue].pos, dt);
            int found = 0, left = 0;
            for (auto const& c : m_clues)
            {
                if (c.chapter != m_chapter) continue;
                if (c.found) ++found; else ++left;
            }
            if (m_autoTime < 0.1f) m_autoFound = found;
            bool done = (bestClue < 0 && m_autoTime > 3.0f) || m_autoTime > 14.0f;
            if (done)
            {
                m_auto = AutoTask::None;
                int got = found - m_autoFound;
                wchar_t s[160];
                if (left == 0) swprintf_s(s, L"%s That's every trace here.", got > 0 ? L"Got it." : L"Nothing new.");
                else if (got > 0) swprintf_s(s, L"Logged %d. %d trace%s left out there.", got, left, left == 1 ? L"" : L"s");
                else swprintf_s(s, L"Nothing in range. %d trace%s left. Say guide me and I'll find the next one.", left, left == 1 ? L"" : L"s");
                Reply(s);
            }
            return;
        }

        case AutoTask::Guide:
        {
            XMFLOAT3 target; float stopDist; int kind;
            if (!GuideTarget(target, stopDist, kind))
            {
                m_auto = AutoTask::None;
                Reply(L"We're here.");
                return;
            }
            tryGrapple(target, m_chapter == 0 && m_step == 0);   // the opening is crane to crane
            float dist = walk(target, stopDist, true);
            bool arrived = dist <= stopDist && std::fabs(target.y - m_pos.y) < 6.0f;
            if (arrived && !m_grappling)
            {
                if (kind == 1)
                {
                    StartAuto(AutoTask::Scan);
                    Reply(L"Here. Scanning the trace.");
                }
                else
                {
                    m_auto = AutoTask::None;
                    Reply(kind == 2 ? L"In range. Say take them out and I'll handle it." : L"We're here.");
                }
                return;
            }
            if (stuckCheck(true) || m_autoTime > 60.0f)
            {
                m_auto = AutoTask::None;
                Reply(L"I can't find a way through from here. Take the stick and point me somewhere new.");
            }
            return;
        }

        case AutoTask::Fight:
        {
            if (m_grabbed)
            {
                if (m_autoStrike <= 0.0f) { press(GamepadButtons::X); m_autoStrike = 0.12f; }
                return;
            }
            if (m_chapter == 2 && m_omen.phase == 3 && m_omen.meter >= 1.0f && !m_omen.overclocked)
            {
                m_omen.overclocked = true;
                m_audio.Play(Sfx::Overclock);
                m_shake = 1.0f;
                Reply(L"Overclock. Lantern Core open.");
            }

            XMFLOAT3 target; float reach; bool strikeNow;
            if (!FightTarget(target, reach, strikeNow))
            {
                m_auto = AutoTask::None;
                Reply(m_chapter == 1 && m_step >= 4 ? L"Chord broken." : L"Area clear.");
                return;
            }

            // Sidestep anything thrown at us.
            bool sidestep = false;
            for (auto const& p : m_projectiles)
            {
                if (p.delay > 0.0f) continue;
                if (Len(Sub(p.pos, Add(m_pos, XMFLOAT3(0, 1.0f, 0)))) < 3.0f && m_dodge < 0.0f) { sidestep = true; break; }
            }
            // Slow time when the drones crowd in.
            int close = 0;
            for (auto const& d : m_drones) if (d.alive && Len(Sub(d.pos, m_pos)) < 8.0f) ++close;
            if (close >= 2 && m_foresight <= 0.0f && m_foresightCooldown <= 0.0f) press(GamepadButtons::LeftShoulder);

            tryGrapple(target, false);
            float dist = walk(target, reach * 0.8f, true);
            if (sidestep)
            {
                press(GamepadButtons::B);
                m_pad.LeftThumbstickX = std::fmod(m_time, 2.0f) < 1.0f ? 1.0 : -1.0;
                m_pad.LeftThumbstickY = 0.0;
            }
            float dy = target.y - (m_pos.y + 1.2f);
            if (dist < reach && std::fabs(dy) < 2.8f && strikeNow && m_autoStrike <= 0.0f)
            {
                press(GamepadButtons::X);
                m_autoStrike = 0.35f;
            }
            // Hanging drones: jump and drop on them.
            if (dist < 2.5f && dy > 2.0f && dy < 6.0f && m_grounded) press(GamepadButtons::A);

            if (stuckCheck(dist > reach) || m_autoTime > 60.0f)
            {
                m_auto = AutoTask::None;
                Reply(L"I've done what I can from here. Your turn.");
            }
            return;
        }

        default:
            return;
        }
    }

    // ------------------------------------------------------------------ story voices

    namespace
    {
        VoiceStyle StyleFor(const wchar_t* speaker)
        {
            if (!speaker || !speaker[0]) return VoiceStyle::Narrator;
            if (wcscmp(speaker, L"XiRo") == 0) return VoiceStyle::XiRo;
            if (wcscmp(speaker, L"Omen") == 0) return VoiceStyle::Omen;
            if (wcscmp(speaker, L"Mei Ling") == 0) return VoiceStyle::MeiLing;
            if (wcscmp(speaker, L"Ah Kit") == 0) return VoiceStyle::AhKit;
            return VoiceStyle::Narrator;
        }
    }

    void Game::SpeakStory()
    {
        // Lines in play.
        if (!m_lines.empty() && m_lines.front().text != m_spokenLine)
        {
            m_spokenLine = m_lines.front().text;
            m_voice.Speak(m_spokenLine, StyleFor(m_lines.front().speaker), false);
        }
        // Scenes between chapters.
        if (m_state == State::Interlude && (m_interlude != m_spokenInterlude || m_interludeLine != m_spokenInterludeLine))
        {
            m_spokenInterlude = m_interlude;
            m_spokenInterludeLine = m_interludeLine;
            int count = 0;
            Line const* line = InterludeLine(m_interlude, m_interludeLine, &count);
            if (line && line->text) m_voice.Speak(line->text, StyleFor(line->speaker), false);
        }
        if (m_state != State::Interlude) m_spokenInterlude = -1;
        // Endings and the last scene after the credits.
        if (m_state == State::Ending)
        {
            if (m_spokenEnding == 0 && m_endingTime > 2.0f) { m_spokenEnding = 1; m_voice.Speak(EndingText(m_ending), VoiceStyle::Narrator, false); }
        }
        else if (m_state == State::Credits)
        {
            if (m_spokenEnding < 2 && m_endingTime > 11.0f)
            {
                m_spokenEnding = 2;
                m_voice.Speak(L"A rooftop antenna in Kowloon. Ah Kit adjusts the dial. The static clears, and a single gold tone rings out from deep space. Then something wet clicks on the line.", VoiceStyle::Narrator, false);
            }
            if (m_spokenEnding < 3 && m_endingTime > 19.5f)
            {
                m_spokenEnding = 3;
                m_voice.Speak(L"Lantern FM signing off... for now. Keep your lights on.", VoiceStyle::AhKit, false);
            }
        }
        else m_spokenEnding = 0;
    }

    // ------------------------------------------------------------------ HUD

    void Game::DrawVoicePanel(float w, float h)
    {
        // What was heard and said shows only with subtitles on; the job line always shows.
        bool captions = m_subtitles > 0 && m_voiceShow > 0.0f;
        if (!captions && m_auto == AutoTask::None) return;
        float pw = 560.0f, px = w * 0.94f - pw, py = h * 0.06f;
        float ph = 44.0f;
        if (!m_voiceHeard.empty() && captions) ph += 28.0f;
        if (!m_voiceReply.empty() && captions) ph += 78.0f;
        if (m_auto != AutoTask::None) ph += 28.0f;
        m_d2d->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(px, py, px + pw, py + ph), 10.0f, 10.0f), m_brushPanel.get());
        float y = py + 10.0f;
        Text(L"XiRo · voice link", m_fontSmall.get(), px + 16, y, pw - 32, 24, m_brushCyan.get());
        y += 28.0f;
        if (!m_voiceHeard.empty() && captions)
        {
            std::wstring you = L"You: “" + m_voiceHeard + L"”";
            Text(you.c_str(), m_fontSmall.get(), px + 16, y, pw - 32, 24, m_brushDim.get());
            y += 28.0f;
        }
        if (!m_voiceReply.empty() && captions)
        {
            Text(m_voiceReply.c_str(), m_fontText.get(), px + 16, y, pw - 32, 74, m_brushText.get());
            y += 78.0f;
        }
        if (m_auto != AutoTask::None)
        {
            const wchar_t* job = m_auto == AutoTask::Guide ? L"Guiding" : (m_auto == AutoTask::Fight ? L"Fighting" : L"Scanning");
            std::wstring line = std::wstring(job) + L" · move the stick or say stop to take over";
            Text(line.c_str(), m_fontSmall.get(), px + 16, y, pw - 32, 24, m_brushGold.get());
        }
    }
}

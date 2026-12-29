// XiRo: Sentinel - talking to XiRo.
// Voice commands work the controls (switch weapons, reload, visor, fly, bike...), XiRo answers out loud,
// and the mission lines are voiced, so the game needs no subtitles (Settings can turn them on).
#include "pch.h"
#include "Game.h"

using namespace DirectX;
using namespace winrt;

namespace Sentinel
{
    namespace
    {
        VoiceStyle StyleFor(const wchar_t* speaker)
        {
            if (!speaker || !speaker[0]) return VoiceStyle::Narrator;
            if (wcscmp(speaker, L"XiRo") == 0) return VoiceStyle::XiRo;
            if (wcscmp(speaker, L"Control") == 0) return VoiceStyle::Control;
            if (wcscmp(speaker, L"Warden") == 0) return VoiceStyle::Warden;
            return VoiceStyle::Narrator;
        }
    }

    void Game::Reply(std::wstring const& text)
    {
        m_voiceReply = text;
        m_voiceShow = std::max(3.5f, 1.5f + static_cast<float>(text.size()) * 0.06f);
        if (m_voiceReplies) m_voice.Speak(text);
    }

    const wchar_t* Game::HintText() const
    {
        for (auto const& e : m_enemies)
            if (e.alive && e.kind == EnemyKind::Warden)
                return e.coreOpen > 0.3f ? L"Its core is open. Everything you have, into the glow on its chest."
                                         : L"Keep moving and wait for the core to vent after each attack. Missiles land on the red rings: get out of them.";
        for (auto const& e : m_enemies)
            if (e.alive && e.kind == EnemyKind::Crusher)
                return L"Crushers charge, then slam. Dodge with B as it raises its fists, and aim for the small head at the front.";
        if (m_playMode == Mode::Range) return L"Aim down the sights with L T for the far targets. Quick hits in a row build the combo.";
        if (m_hasMarker) return L"Follow the gold beam. The distance is next to the marker.";
        if (m_weapon == Weapon::Blaster && m_overheated) return L"The blaster overheated. Switch to the rifle with R B while it cools.";
        for (auto const& e : m_enemies)
            if (e.alive) return L"Pulse the visor with D-pad down to mark every machine. Sentry heads take double damage, and the sword knocks bolts back.";
        return L"All quiet. Stay sharp.";
    }

    void Game::UpdateVoice(float dt)
    {
        m_voiceShow = std::max(0.0f, m_voiceShow - dt);

        if (!m_voiceNoticeShown && m_state == State::Playing)
        {
            VoiceStatus st = m_voice.Status();
            if (st == VoiceStatus::Denied)
            {
                m_voiceNoticeShown = true;
                m_voiceHeard.clear();
                Reply(L"Voice commands are off. Turn on speech recognition in the privacy settings and I'll listen.");
            }
            else if (st != VoiceStatus::Starting) m_voiceNoticeShown = true;
        }

        VoiceCmd cmd;
        std::wstring heard;
        while (m_voice.Poll(cmd, heard))
        {
            m_voiceHeard = heard;
            m_voiceShow = std::max(m_voiceShow, 2.0f);
            XiCrash::EventW(L"Voice: “%s” (command %d).", heard.c_str(), static_cast<int>(cmd));
            RunVoiceCommand(cmd);
        }
    }

    void Game::RunVoiceCommand(VoiceCmd command)
    {
        bool playing = m_state == State::Playing && m_respawnTimer <= 0.0f;
        switch (command)
        {
        case VoiceCmd::Hello: Reply(L"XiRo, Sentinel of Xi World. I keep the city safe at night."); break;
        case VoiceCmd::Objective: Reply(m_objective && m_objective[0] ? m_objective : L"Pick a mission, wave defense or the target range."); break;
        case VoiceCmd::Hint: Reply(HintText()); break;
        case VoiceCmd::Status:
        {
            wchar_t s[200];
            swprintf_s(s, L"Shell at %.0f percent. Rifle %d in the clip, %d cells. %d stars.", m_health, m_clip, m_cells, m_starCount);
            Reply(s);
            break;
        }
        case VoiceCmd::Fire:
            if (playing) { if (m_weapon == Weapon::Rifle) { m_voiceFire = true; m_voiceFireTime = 1.2f; } else Fire(); }
            break;
        case VoiceCmd::Reload: if (playing) { if (m_weapon != Weapon::Rifle) SelectWeapon(Weapon::Rifle, false); Reload(); Reply(L"Reloading."); } break;
        case VoiceCmd::NextWeapon: if (playing) { NextWeapon(1); const wchar_t* n[4] = { L"Blaster.", L"Rifle.", L"Sword.", L"Stars." }; Reply(n[static_cast<int>(m_weapon)]); } break;
        case VoiceCmd::Blaster: if (playing) SelectWeapon(Weapon::Blaster, true); break;
        case VoiceCmd::Rifle: if (playing) SelectWeapon(Weapon::Rifle, true); break;
        case VoiceCmd::Sword: if (playing) SelectWeapon(Weapon::Sword, true); break;
        case VoiceCmd::Stars: if (playing) SelectWeapon(Weapon::Stars, true); break;
        case VoiceCmd::Throw: if (playing) ThrowStar(); break;
        case VoiceCmd::Visor:
            if (playing)
            {
                bool ready = m_visorCooldown <= 0.0f;
                VisorPulse();
                if (ready)
                {
                    wchar_t s[80];
                    swprintf_s(s, L"%d machines marked.", AliveEnemies());
                    Reply(s);
                }
                else Reply(L"Visor is still recharging.");
            }
            break;
        case VoiceCmd::Jump: if (playing && m_grounded) { m_vel.y = 7.6f; m_grounded = false; m_audio.Play(Sfx::Jump); } break;
        case VoiceCmd::SuperJump: if (playing) { if (m_grounded) { m_vel.y = 7.6f; m_grounded = false; } SuperJump(); } break;
        case VoiceCmd::Fly: if (playing && !m_flying) { ToggleFlight(); Reply(L"Thrusters on."); } break;
        case VoiceCmd::Land: if (playing && m_flying) { ToggleFlight(); Reply(L"Landing."); } break;
        case VoiceCmd::Bike: if (playing && !m_onBike) ToggleBike(); break;
        case VoiceCmd::BikeOff: if (playing && m_onBike) ToggleBike(); break;
        case VoiceCmd::Dodge: if (playing) StartDodge(); break;
        case VoiceCmd::Start:
            if (m_state == State::Briefing) BeginPlay();
            else if (m_state == State::Title) StartMode(Mode::Campaign, std::min(m_titleMode, std::min(2, m_unlocked)));
            else if (m_state == State::Result)
            {
                if (m_playMode == Mode::Campaign && m_resultSuccess && m_mission < 2) StartMode(Mode::Campaign, m_mission + 1);
                else StartMode(m_playMode, m_mission);
            }
            break;
        case VoiceCmd::Pause: if (m_state == State::Playing) { m_state = State::Paused; m_menu = 0; } break;
        case VoiceCmd::Resume: if (m_state == State::Paused) m_state = State::Playing; break;
        case VoiceCmd::FirstPerson: m_thirdPerson = false; break;
        case VoiceCmd::ThirdPerson: m_thirdPerson = true; break;
        case VoiceCmd::StreamView:
            m_screenSetup = 0;
            m_mode = StereoMode::Mono;
            SaveProgress();
            Reply(L"Full screen.");
            break;
        case VoiceCmd::VoiceOff: Reply(L"Going quiet."); m_voiceReplies = false; SaveProgress(); break;
        case VoiceCmd::VoiceOn: m_voiceReplies = true; SaveProgress(); Reply(L"I'm back."); break;
        case VoiceCmd::Thanks: Reply(L"Any time."); break;
        case VoiceCmd::HeadsetOn: Reply(SetHeadset(true)); break;
        case VoiceCmd::HeadsetOff: Reply(SetHeadset(false)); break;
        case VoiceCmd::Recenter: Reply(RecenterHeadset()); break;
        case VoiceCmd::CalibrateGun: Reply(CalibrateGunAim()); break;
        case VoiceCmd::SwapGunHand: Reply(SwapGunHand()); break;
        default: break;
        }
    }

    void Game::SpeakLines()
    {
        if (!m_lines.empty() && m_lines.front().text != m_spokenLine)
        {
            m_spokenLine = m_lines.front().text;
            m_voice.Speak(m_spokenLine, StyleFor(m_lines.front().speaker), false);
        }
    }

    void Game::DrawVoicePanel(float w, float h)
    {
        // What was heard and XiRo's answer show only with subtitles on.
        bool captions = m_subtitles > 0 && m_voiceShow > 0.0f;
        if (!captions) return;
        float pw = 560.0f, px = w * 0.94f - pw, py = h * 0.06f;
        float ph = 44.0f;
        if (!m_voiceHeard.empty()) ph += 28.0f;
        if (!m_voiceReply.empty()) ph += 78.0f;
        m_d2d->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(px, py, px + pw, py + ph), 10.0f, 10.0f), m_brushPanel.get());
        float y = py + 10.0f;
        Text(L"XiRo · voice link", m_fontSmall.get(), px + 16, y, pw - 32, 24, m_brushCyan.get());
        y += 28.0f;
        if (!m_voiceHeard.empty())
        {
            std::wstring you = L"You: “" + m_voiceHeard + L"”";
            Text(you.c_str(), m_fontSmall.get(), px + 16, y, pw - 32, 24, m_brushDim.get());
            y += 28.0f;
        }
        if (!m_voiceReply.empty()) Text(m_voiceReply.c_str(), m_fontText.get(), px + 16, y, pw - 32, 74, m_brushText.get());
    }
}

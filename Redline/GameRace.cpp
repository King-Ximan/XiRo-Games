// XiRo: Redline - the frame update: menus, the three race modes, laps and positions, the ghost,
// the camera, particles, sound and force feedback.
#include "pch.h"
#include "Game.h"

using namespace DirectX;

namespace
{
    const int Points[8] = { 10, 8, 6, 5, 4, 3, 2, 1 };

    float AngleDiff(float a, float b)
    {
        float d = a - b;
        while (d > XM_PI) d -= XM_2PI;
        while (d < -XM_PI) d += XM_2PI;
        return d;
    }

    enum SetupRow { RowLaps, RowOpponents, RowDifficulty, RowGearbox, RowStart };

    std::vector<SetupRow> SetupRows(Redline::Mode mode)
    {
        switch (mode)
        {
        case Redline::Mode::TimeTrial: return { RowGearbox, RowStart };
        case Redline::Mode::Championship: return { RowDifficulty, RowGearbox, RowStart };
        default: return { RowLaps, RowOpponents, RowDifficulty, RowGearbox, RowStart };
        }
    }

    enum SettingRow { SetCamera, SetGearbox, SetAssist, SetUnits, SetPad, SetFfb, SetFfbDir, SetRotation, SetWheelSetup, SetScreen, SetVrHeadset, SetMap, SetVolume, SetBack, SetCount };
}

namespace Redline
{
    const wchar_t* Game::DriverName(int slot) const
    {
        static const wchar_t* names[8] = { L"You", L"Nova", L"Vex", L"Kaito", L"Rook", L"Sable", L"Juno", L"Blaze" };
        return names[std::clamp(slot, 0, 7)];
    }

    std::wstring Game::FormatTime(float seconds, bool sign) const
    {
        wchar_t buf[32];
        float a = std::fabs(seconds);
        int m = static_cast<int>(a / 60.0f);
        float s = a - m * 60.0f;
        const wchar_t* pre = sign ? (seconds < 0.0f ? L"-" : L"+") : L"";
        if (m > 0) swprintf_s(buf, L"%s%d:%06.3f", pre, m, s);
        else swprintf_s(buf, L"%s%.3f", pre, s);
        return buf;
    }

    std::wstring Game::RecordKey() const
    {
        static const wchar_t* tracks[3] = { L"harbour", L"city", L"ridge" };
        static const wchar_t* vehicles[3] = { L"bike", L"car", L"hover" };
        return std::wstring(tracks[static_cast<int>(RaceTrack())]) + L"_" + vehicles[static_cast<int>(m_vehicle)];
    }

    TrackId Game::RaceTrack() const
    {
        if (m_mode == Mode::Championship) return static_cast<TrackId>(std::clamp(m_round, 0, 2));
        return m_trackChoice;
    }

    float Game::SkillFor(int driver) const
    {
        static const float base[3] = { 0.84f, 0.92f, 0.985f };
        float spread = (static_cast<float>(driver % 4) - 1.5f) * 0.012f;
        return base[std::clamp(m_difficulty, 0, 2)] + spread;
    }

    void Game::Update()
    {
        LARGE_INTEGER now;
        QueryPerformanceCounter(&now);
        float dt = static_cast<float>(static_cast<double>(now.QuadPart - m_lastTick.QuadPart) / static_cast<double>(m_freq.QuadPart));
        m_lastTick = now;
        dt = std::clamp(dt, 0.0f, 0.1f);
        m_dt = dt;
        m_time += dt;
        if (dt > 0.0f) m_fps += (1.0f / dt - m_fps) * 0.05f;

        m_input.Update(dt);
        DriveControls const& d = m_input.Drive();
        if (d.headset) { m_headsetNote = SetHeadset(!m_xr.Active()); m_headsetNoteTime = 6.0f; }
        if (d.recenter) { m_headsetNote = RecenterHeadset(); m_headsetNoteTime = 4.0f; }
        m_headsetNoteTime = std::max(0.0f, m_headsetNoteTime - dt);
        m_fade = std::max(0.0f, m_fade - dt * 1.5f);
        m_message = std::max(0.0f, m_message - dt);
        m_lapFlash = std::max(0.0f, m_lapFlash - dt);
        m_bestFlash = std::max(0.0f, m_bestFlash - dt);
        m_impactFlash = std::max(0.0f, m_impactFlash - dt * 4.0f);
        m_resetCooldown = std::max(0.0f, m_resetCooldown - dt);

        switch (m_screen)
        {
        case Screen::Countdown:
        case Screen::Racing:
            UpdateRace(dt);
            break;
        default:
            m_titleTime += dt;
            UpdateMenus(dt);
            break;
        }
        UpdateParticles(dt);
        UpdateCamera(dt);
        UpdateSound(dt);
        UpdateFeedback(dt);
        UpdateDynamicResolution();
    }

    // ---------------------------------------------------------------- menus

    int Game::SetupCount() const { return static_cast<int>(SetupRows(m_mode).size()); }

    void Game::SetupLabel(int item, wchar_t* out, size_t size) const
    {
        auto rows = SetupRows(m_mode);
        if (item < 0 || item >= static_cast<int>(rows.size())) { out[0] = 0; return; }
        static const wchar_t* diff[3] = { L"Easy", L"Normal", L"Hard" };
        switch (rows[static_cast<size_t>(item)])
        {
        case RowLaps: swprintf_s(out, size, L"Laps:  %d", m_laps); break;
        case RowOpponents: swprintf_s(out, size, L"Computer drivers:  %d", m_opponents); break;
        case RowDifficulty: swprintf_s(out, size, L"Difficulty:  %s", diff[std::clamp(m_difficulty, 0, 2)]); break;
        case RowGearbox: swprintf_s(out, size, L"Gearbox:  %s", m_manual ? L"Manual (paddles, shifter, RB / LB, E / Q)" : L"Automatic"); break;
        default: swprintf_s(out, size, L"Start"); break;
        }
    }

    void Game::AdjustSetup(int item, int dir)
    {
        auto rows = SetupRows(m_mode);
        if (item < 0 || item >= static_cast<int>(rows.size())) return;
        switch (rows[static_cast<size_t>(item)])
        {
        case RowLaps: m_laps = std::clamp(m_laps + dir, 1, 10); break;
        case RowOpponents: m_opponents = std::clamp(m_opponents + dir, 0, 7); break;
        case RowDifficulty: m_difficulty = std::clamp(m_difficulty + dir, 0, 2); break;
        case RowGearbox: m_manual = !m_manual; break;
        default: break;
        }
    }

    int Game::SettingsCount() const { return SetCount; }

    void Game::SettingLabel(int item, wchar_t* out, size_t size) const
    {
        static const wchar_t* cams[CamCount] = { L"Chase", L"Close chase", L"Cockpit", L"Bumper" };
        static const wchar_t* assist[3] = { L"Off", L"Light", L"Full" };
        static const wchar_t* screens[3] = { L"Full screen", L"3D glasses (side by side)", L"3D TV (top and bottom)" };
        switch (item)
        {
        case SetCamera: swprintf_s(out, size, L"Camera:  %s", cams[m_cameraMode]); break;
        case SetGearbox: swprintf_s(out, size, L"Gearbox:  %s", m_manual ? L"Manual" : L"Automatic"); break;
        case SetAssist: swprintf_s(out, size, L"Stability help:  %s", assist[m_assist]); break;
        case SetUnits: swprintf_s(out, size, L"Speed in:  %s", m_units ? L"mph" : L"km/h"); break;
        case SetPad: swprintf_s(out, size, L"Controller steering:  %d%%", static_cast<int>(std::lround(m_input.padSensitivity * 100.0f))); break;
        case SetFfb: swprintf_s(out, size, L"Wheel force feedback:  %d%%", static_cast<int>(std::lround(m_input.ffbStrength * 100.0f))); break;
        case SetFfbDir: swprintf_s(out, size, L"Force feedback direction:  %s", m_input.ffbInvert ? L"Reversed" : L"Normal"); break;
        case SetRotation: swprintf_s(out, size, L"Wheel rotation (lock to lock):  %d degrees", m_wheelRotation); break;
        case SetWheelSetup: swprintf_s(out, size, L"Set up a wheel or pedals Windows doesn't recognise"); break;
        case SetScreen: swprintf_s(out, size, L"Screen:  %s", screens[m_screenSetup]); break;
        case SetVrHeadset: swprintf_s(out, size, L"VR headset (PC):  %s", IsXboxConsole() ? L"not on Xbox" : (m_xr.Active() ? L"On" : L"Off")); break;
        case SetMap: swprintf_s(out, size, L"Track map:  %s", m_showMap ? L"On" : L"Off"); break;
        case SetVolume: swprintf_s(out, size, L"Volume:  %d", m_volume); break;
        default: swprintf_s(out, size, L"Back"); break;
        }
    }

    void Game::AdjustSetting(int item, int dir)
    {
        switch (item)
        {
        case SetCamera: m_cameraMode = (m_cameraMode + dir + CamCount) % CamCount; break;
        case SetGearbox: m_manual = !m_manual; if (!m_cars.empty()) m_cars[0].autoGears = !m_manual; break;
        case SetAssist: m_assist = std::clamp(m_assist + dir, 0, 2); break;
        case SetUnits: m_units = 1 - m_units; break;
        case SetPad: m_input.padSensitivity = std::clamp(m_input.padSensitivity + dir * 0.1f, 0.3f, 2.0f); break;
        case SetFfb: m_input.ffbStrength = std::clamp(m_input.ffbStrength + dir * 0.1f, 0.0f, 1.0f); break;
        case SetFfbDir: m_input.ffbInvert = !m_input.ffbInvert; break;
        case SetRotation: m_wheelRotation = std::clamp(m_wheelRotation + dir * 90, 180, 1080); break;
        case SetScreen: m_screenSetup = (m_screenSetup + dir + 3) % 3; m_stereo = static_cast<StereoMode>(m_screenSetup); break;
        case SetVrHeadset: m_headsetNote = SetHeadset(!m_xr.Active()); m_headsetNoteTime = 6.0f; break;
        case SetMap: m_showMap = !m_showMap; break;
        case SetVolume: m_volume = std::clamp(m_volume + dir, 0, 10); m_audio.master = m_volume / 10.0f; break;
        default: break;
        }
    }

    void Game::UpdateMenus(float)
    {
        MenuControls const& m = m_input.Menu();
        auto move = [&](int count)
        {
            if (m.up) { m_menu = (m_menu + count - 1) % count; m_audio.Play(Sfx::Menu); }
            if (m.down) { m_menu = (m_menu + 1) % count; m_audio.Play(Sfx::Menu); }
        };
        auto go = [&](Screen s, int menu) { m_screen = s; m_menu = menu; m_audio.Play(Sfx::Confirm); };

        switch (m_screen)
        {
        case Screen::Title:
            if (m.accept || m.menu) go(Screen::Main, 0);
            break;
        case Screen::Main:
        {
            move(5);
            if (m.back) { m_screen = Screen::Title; break; }
            if (m.accept)
            {
                if (m_menu <= 2)
                {
                    m_mode = static_cast<Mode>(m_menu);
                    go(Screen::Vehicle, static_cast<int>(m_vehicle));
                }
                else if (m_menu == 3) { m_settingsFrom = Screen::Main; go(Screen::Settings, 0); }
                else go(Screen::Models, 0);
            }
            break;
        }
        case Screen::Vehicle:
        {
            if (m.left || m.up) { m_menu = (m_menu + 2) % 3; m_audio.Play(Sfx::Menu); }
            if (m.right || m.down) { m_menu = (m_menu + 1) % 3; m_audio.Play(Sfx::Menu); }
            m_vehicle = static_cast<VehicleType>(m_menu);
            if (!m_cars.empty() && m_cars[0].type != m_vehicle)
            {
                GridSlot g = m_track.Grid(0);
                m_cars[0].Reset(m_vehicle, g.pos, g.heading);
                m_audio.SetEngine(static_cast<int>(m_vehicle));
            }
            if (m.back) go(Screen::Main, static_cast<int>(m_mode));
            else if (m.accept)
            {
                if (m_mode == Mode::Championship) go(Screen::Setup, SetupCount() - 1);
                else go(Screen::Track, static_cast<int>(m_trackChoice));
            }
            break;
        }
        case Screen::Track:
        {
            if (m.left || m.up) { m_menu = (m_menu + 2) % 3; m_audio.Play(Sfx::Menu); }
            if (m.right || m.down) { m_menu = (m_menu + 1) % 3; m_audio.Play(Sfx::Menu); }
            m_trackChoice = static_cast<TrackId>(m_menu);
            if (m.back) go(Screen::Vehicle, static_cast<int>(m_vehicle));
            else if (m.accept)
            {
                LoadTrack(m_trackChoice);
                GridSlot g = m_track.Grid(0);
                if (!m_cars.empty()) m_cars[0].Reset(m_vehicle, g.pos, g.heading);
                go(Screen::Setup, SetupCount() - 1);
            }
            break;
        }
        case Screen::Setup:
        {
            int count = SetupCount();
            move(count);
            if (m.left) { AdjustSetup(m_menu, -1); m_audio.Play(Sfx::Menu); }
            if (m.right) { AdjustSetup(m_menu, 1); m_audio.Play(Sfx::Menu); }
            if (m.back) { if (m_mode == Mode::Championship) go(Screen::Vehicle, static_cast<int>(m_vehicle)); else go(Screen::Track, static_cast<int>(m_trackChoice)); }
            else if (m.accept)
            {
                if (m_menu == count - 1)
                {
                    m_audio.Play(Sfx::Confirm);
                    if (m_mode == Mode::Championship) m_round = 0;
                    SaveSettings();
                    StartRace();
                }
                else AdjustSetup(m_menu, 1);
            }
            break;
        }
        case Screen::Paused:
        {
            move(4);
            if (m.back || m.menu) { m_screen = Screen::Racing; break; }
            if (m.accept)
            {
                switch (m_menu)
                {
                case 0: m_screen = m_countdown > 0.0f ? Screen::Countdown : Screen::Racing; break;
                case 1: StartRace(); break;
                case 2: m_settingsFrom = Screen::Paused; go(Screen::Settings, 0); break;
                default:
                    if (m_mode == Mode::TimeTrial) SaveRecords();
                    m_input.StopFeedback();
                    go(Screen::Main, static_cast<int>(m_mode));
                    break;
                }
            }
            break;
        }
        case Screen::Results:
        {
            int count = m_mode == Mode::Championship ? 1 : 2;
            move(count);
            if (m.accept)
            {
                if (m_mode == Mode::Championship) go(Screen::Standings, 0);
                else if (m_menu == 0) { m_audio.Play(Sfx::Confirm); StartRace(); }
                else go(Screen::Main, static_cast<int>(m_mode));
            }
            break;
        }
        case Screen::Standings:
        {
            if (m.accept)
            {
                if (m_round >= 2) go(Screen::Main, static_cast<int>(Mode::Championship));
                else { ++m_round; m_audio.Play(Sfx::Confirm); StartRace(); }
            }
            break;
        }
        case Screen::Settings:
        {
            move(SettingsCount());
            if (m.left) { AdjustSetting(m_menu, -1); m_audio.Play(Sfx::Menu); }
            if (m.right) { AdjustSetting(m_menu, 1); m_audio.Play(Sfx::Menu); }
            bool leave = m.back || (m.accept && m_menu == SetBack);
            if (m.accept && m_menu == SetWheelSetup)
            {
                m_input.StartSetup();
                go(Screen::WheelSetup, 0);
                break;
            }
            if (m.accept && m_menu != SetBack) AdjustSetting(m_menu, 1);
            if (leave)
            {
                SaveSettings();
                go(m_settingsFrom, m_settingsFrom == Screen::Paused ? 2 : 3);
            }
            break;
        }
        case Screen::WheelSetup:
        {
            if (!m_input.SetupActive())
            {
                if (m.accept || m.back) { SaveSettings(); go(Screen::Settings, SetWheelSetup); }
                break;
            }
            if (m.back && m_input.SetupStep() == 0) { m_input.CancelSetup(); m_screen = Screen::Settings; m_menu = SetWheelSetup; break; }
            m_input.UpdateSetup(m.accept, m.back);
            if (!m_input.SetupActive()) { SaveSettings(); m_audio.Play(Sfx::Confirm); }
            break;
        }
        case Screen::Models:
        {
            if (m.accept)
            {
                LoadTripoModels();
                m_audio.Play(Sfx::Confirm);
                m_message = 3.0f;
                m_messageText = L"Models loaded again";
            }
            if (m.back) go(Screen::Main, 4);
            break;
        }
        default:
            break;
        }
    }

    // ---------------------------------------------------------------- races

    void Game::StartRace()
    {
        TrackId id = RaceTrack();
        LoadTrack(id);
        int count = m_mode == Mode::TimeTrial ? 1 : 1 + (m_mode == Mode::Championship ? 7 : m_opponents);
        int playerSlot = count >= 4 ? count / 2 : count - 1;
        m_cars.assign(static_cast<size_t>(count), Vehicle{});
        int nextSlot = 0;
        for (int i = 0; i < count; ++i)
        {
            int gridSlot = playerSlot;
            if (i != 0)
            {
                if (nextSlot == playerSlot) ++nextSlot;
                gridSlot = nextSlot++;
            }
            GridSlot g = m_track.Grid(gridSlot);
            Vehicle& v = m_cars[static_cast<size_t>(i)];
            v.Reset(m_vehicle, g.pos, g.heading);
            v.slot = i;
            v.player = i == 0;
            v.paint = i;
            v.autoGears = i == 0 ? !m_manual : true;
            v.aiSkill = SkillFor(i);
            v.aiLane = Rand(-1.2f, 1.2f);
            v.hint = -1;
        }
        if (m_mode == Mode::Championship && (m_round == 0 || m_points.size() != static_cast<size_t>(count))) m_points.assign(static_cast<size_t>(count), 0);
        m_order.clear();
        for (int i = 0; i < count; ++i) m_order.push_back(i);
        PlacePositions();
        m_ghostRun.clear();
        m_ghostSample = 0.0f;
        if (m_mode == Mode::TimeTrial) LoadGhost();
        m_particles.clear();
        m_audio.SetEngine(static_cast<int>(m_vehicle));
        m_countdown = 3.6f;
        m_lastBeep = -1;
        m_raceClock = 0.0f;
        m_playerFinished = false;
        m_finishWait = 0.0f;
        m_wrongWay = 0.0f;
        m_screen = Screen::Countdown;
        m_menu = 0;
        m_fade = 1.0f;
        m_camVel = XMFLOAT3(0, 0, 0);
        m_camYaw = m_cars[0].heading;
        m_lastGear = 1;
        XiCrash::EventW(L"Race: %s, %s, mode %d, %d cars.", Track::Name(id), Spec(m_vehicle).name, static_cast<int>(m_mode), count);
    }

    void Game::ResetPlayer()
    {
        if (m_cars.empty() || m_resetCooldown > 0.0f) return;
        Vehicle& v = m_cars[0];
        float hw = m_track.HalfWidthAt(v.s);
        v.PlaceOnTrack(m_track, v.s, std::clamp(v.lateral, -hw * 0.5f, hw * 0.5f));
        m_resetCooldown = 1.5f;
        m_message = 1.5f;
        m_messageText = L"Back on the track";
    }

    void Game::PlacePositions()
    {
        float L = m_track.Length();
        std::sort(m_order.begin(), m_order.end(), [&](int a, int b)
        {
            Vehicle const& va = m_cars[static_cast<size_t>(a)];
            Vehicle const& vb = m_cars[static_cast<size_t>(b)];
            if (va.finished != vb.finished) return va.finished;
            if (va.finished) return va.finishTime < vb.finishTime;
            return va.Progress(L) > vb.Progress(L);
        });
        for (size_t i = 0; i < m_order.size(); ++i) m_cars[static_cast<size_t>(m_order[i])].place = static_cast<int>(i) + 1;
    }

    void Game::Emit(XMFLOAT3 pos, XMFLOAT3 vel, XMFLOAT4 color, float size, float grow, float life, bool glow)
    {
        if (m_particles.size() >= m_particleCapacity) return;
        Particle p;
        p.pos = pos;
        p.vel = vel;
        p.color = color;
        p.size = size;
        p.grow = grow;
        p.life = p.maxLife = life;
        p.glow = glow;
        m_particles.push_back(p);
    }

    void Game::RecordGhost()
    {
        Vehicle const& v = m_cars[0];
        if (v.lap < 1) return;
        m_ghostSample -= m_dt;
        if (m_ghostSample > 0.0f) return;
        m_ghostSample = 0.05f;
        m_ghostRun.push_back({ v.lapTime, v.pos, v.heading, v.roll + v.lean, v.pitch });
    }

    void Game::UpdateRace(float dt)
    {
        DriveControls const& d = m_input.Drive();
        if (d.pause || m_input.Menu().menu)
        {
            m_screen = Screen::Paused;
            m_menu = 0;
            m_input.StopFeedback();
            return;
        }
        if (d.camera) m_cameraMode = (m_cameraMode + 1) % CamCount;
        m_lookBack = d.lookBack;
        if (d.reset && m_screen == Screen::Racing) ResetPlayer();

        float L = m_track.Length();
        Vehicle& me = m_cars[0];
        if (m_screen == Screen::Countdown)
        {
            float before = m_countdown;
            m_countdown -= dt;
            for (int n = 3; n >= 1; --n)
                if (before > n && m_countdown <= n) m_audio.Play(Sfx::Beep);
            // Engines rev on the grid; nobody moves yet.
            for (Vehicle& v : m_cars)
            {
                VehicleSpec const& sp = v.S();
                float pedal = v.player ? d.throttle : (0.3f + 0.3f * std::sin(m_time * 3.0f + v.slot));
                float target = sp.idle + pedal * (sp.redline - sp.idle) * 0.75f;
                v.rpm += (target - v.rpm) * std::min(1.0f, dt * 6.0f);
                v.throttle = pedal;
                v.steerInput = v.player ? d.steer : 0.0f;
            }
            if (m_countdown <= 0.0f)
            {
                m_countdown = 0.0f;
                m_screen = Screen::Racing;
                m_audio.Play(Sfx::Go);
                m_message = 1.2f;
                m_messageText = L"GO";
            }
            return;
        }

        // Physics at 120 steps a second.
        int steps = std::max(1, static_cast<int>(std::ceil(dt * 120.0f)));
        float h = dt / static_cast<float>(steps);
        VehicleInput pin;
        pin.steer = d.steer;
        pin.throttle = d.throttle;
        pin.brake = d.brake;
        pin.handbrake = d.handbrake;
        pin.clutch = d.clutch;
        pin.hGear = (m_manual && d.source == InputSource::Wheel) ? d.hGear : -100;
        pin.wheel = d.source == InputSource::Wheel || d.source == InputSource::PlainWheel;
        pin.assist = m_assist / 2.0f;
        me.autoGears = !m_manual;
        float playerProgress = me.Progress(L);
        for (int step = 0; step < steps; ++step)
        {
            pin.shiftUp = d.shiftUp && step == 0;
            pin.shiftDown = d.shiftDown && step == 0;
            for (size_t i = 0; i < m_cars.size(); ++i)
            {
                Vehicle& v = m_cars[i];
                float prevS = v.s;
                if (i == 0 && !v.finished)
                {
                    v.Step(h, pin, m_track);
                }
                else
                {
                    // A little help for drivers far behind, a little less for those far ahead.
                    float base = SkillFor(static_cast<int>(i));
                    float gap = playerProgress - v.Progress(L);
                    v.aiSkill = base + std::clamp(gap / 400.0f, -0.035f, 0.035f);
                    if (v.finished) v.aiSkill = 0.6f;
                    VehicleInput in = DriveComputer(v, m_track, m_cars, h);
                    v.Step(h, in, m_track);
                }
                // Laps: crossing the line forward counts, backward takes it back.
                if (prevS > L * 0.75f && v.s < L * 0.25f)
                {
                    if (v.lap >= 1)
                    {
                        v.lastLap = v.lapTime;
                        bool best = v.bestLap <= 0.0f || v.lapTime < v.bestLap;
                        if (best) v.bestLap = v.lapTime;
                        if (i == 0)
                        {
                            m_lapFlash = 3.0f;
                            m_audio.Play(Sfx::Lap);
                            float& record = m_records[RecordKey()];
                            if (record <= 0.0f || v.lapTime < record)
                            {
                                record = v.lapTime;
                                m_bestFlash = 3.0f;
                                SaveRecords();
                            }
                            if (m_mode == Mode::TimeTrial && (m_ghostBestTime <= 0.0f || v.lapTime < m_ghostBestTime) && m_ghostRun.size() > 10)
                            {
                                m_ghostBest = m_ghostRun;
                                m_ghostBestTime = v.lapTime;
                                SaveGhost();
                            }
                        }
                    }
                    ++v.lap;
                    v.lapTime = 0.0f;
                    if (i == 0) m_ghostRun.clear();
                    if (m_mode != Mode::TimeTrial && v.lap > m_laps && !v.finished)
                    {
                        v.finished = true;
                        v.finishTime = v.raceTime;
                        if (i == 0)
                        {
                            m_playerFinished = true;
                            PlacePositions();
                            m_message = 4.0f;
                            wchar_t buf[64];
                            swprintf_s(buf, L"FINISHED  P%d", v.place);
                            m_messageText = buf;
                        }
                    }
                }
                else if (prevS < L * 0.25f && v.s > L * 0.75f && v.lap > 0)
                {
                    --v.lap;
                }
                if (!v.finished) { v.raceTime += h; v.lapTime += h; }
            }
            CollideVehicles(m_cars);
        }
        m_raceClock += dt;
        PlacePositions();
        RecordGhost();

        // Ghost delta: how far ahead or behind the best lap at this point.
        m_delta = 0.0f;
        if (m_mode == Mode::TimeTrial && m_ghostBest.size() > 2 && me.lap >= 1)
        {
            float best = FLT_MAX;
            size_t at = 0;
            for (size_t k = 0; k < m_ghostBest.size(); k += 2)
            {
                float dx = m_ghostBest[k].pos.x - me.pos.x, dz = m_ghostBest[k].pos.z - me.pos.z;
                float d2 = dx * dx + dz * dz;
                if (d2 < best) { best = d2; at = k; }
            }
            if (best < 400.0f) m_delta = me.lapTime - m_ghostBest[at].t;
        }

        // Driving the wrong way.
        XMFLOAT3 f, r;
        m_track.FrameAt(me.s, f, r);
        XMFLOAT3 vf = me.Forward();
        if (vf.x * f.x + vf.z * f.z < -0.3f && me.vx > 3.0f) m_wrongWay += dt; else m_wrongWay = 0.0f;

        // Dust, smoke and sparks.
        for (Vehicle const& v : m_cars)
        {
            float speed = v.Speed();
            XMFLOAT3 back = v.Forward();
            XMFLOAT3 rear(v.pos.x - back.x * v.S().length * 0.35f, v.pos.y + 0.25f, v.pos.z - back.z * v.S().length * 0.35f);
            bool dirt = m_track.env.dirt || !v.onRoad;
            float slide = std::max(v.slipRear - 0.1f, 0.0f) * 4.0f + v.spin;
            if (v.S().hover)
            {
                if (speed > 20.0f && Rand() < 0.3f)
                    Emit(rear, XMFLOAT3(Rand(-0.5f, 0.5f), 0.2f, Rand(-0.5f, 0.5f)), XMFLOAT4(0.3f, 0.8f, 1.0f, 0.5f), 0.25f, 0.5f, 0.35f, true);
            }
            else if (dirt && speed > 6.0f && Rand() < std::min(1.0f, speed / 30.0f))
            {
                XMFLOAT4 c = m_track.env.dirt ? XMFLOAT4(0.55f, 0.43f, 0.3f, 0.55f) : XMFLOAT4(0.45f, 0.42f, 0.36f, 0.4f);
                Emit(rear, XMFLOAT3(Rand(-1.0f, 1.0f), Rand(0.5f, 1.5f), Rand(-1.0f, 1.0f)), c, 0.6f, 3.0f, 1.6f, false);
            }
            else if (slide > 0.4f && speed > 4.0f && Rand() < std::min(1.0f, slide))
            {
                Emit(rear, XMFLOAT3(Rand(-0.6f, 0.6f), Rand(0.3f, 0.9f), Rand(-0.6f, 0.6f)), XMFLOAT4(0.75f, 0.75f, 0.78f, 0.35f), 0.5f, 2.6f, 2.0f, false);
            }
            if (v.wallHit > 3.0f || v.scrape > 0.3f)
            {
                XMFLOAT3 rt = v.Right();
                float side = v.lateral > 0.0f ? 1.0f : -1.0f;
                XMFLOAT3 at(v.pos.x + rt.x * side * v.S().width * 0.5f, v.pos.y + 0.4f, v.pos.z + rt.z * side * v.S().width * 0.5f);
                for (int k = 0; k < 4; ++k)
                    Emit(at, XMFLOAT3(back.x * -3.0f + Rand(-3, 3), Rand(1, 4), back.z * -3.0f + Rand(-3, 3)), XMFLOAT4(1.0f, 0.6f, 0.2f, 1.0f), 0.08f, 0.0f, 0.4f, true);
            }
        }

        // The player's feedback: knocks flash the screen a little and shake the camera.
        if (me.wallHit > 3.0f)
        {
            m_audio.Play(Sfx::Hit, std::clamp(me.wallHit / 18.0f, 0.2f, 1.0f), Rand(0.9f, 1.1f));
            m_impactFlash = std::min(1.0f, me.wallHit / 30.0f);
            m_shake = std::min(1.0f, m_shake + me.wallHit / 25.0f);
            m_ffbBump = std::clamp(me.wallHit / 15.0f, 0.0f, 1.0f) * (me.lateral > 0.0f ? -1.0f : 1.0f);
        }
        if (me.landing > 0.35f && !me.airborne) { m_audio.Play(Sfx::Land, me.landing); m_shake = std::min(1.0f, m_shake + me.landing * 0.6f); }
        if (me.gear != m_lastGear) { m_audio.Play(Sfx::Shift, 0.6f); m_lastGear = me.gear; }

        if (m_playerFinished || (m_mode != Mode::TimeTrial && me.finished))
        {
            m_finishWait += dt;
            bool all = true;
            for (Vehicle const& v : m_cars) all = all && v.finished;
            if (all || m_finishWait > 20.0f) FinishRace();
        }
    }

    void Game::FinishRace()
    {
        PlacePositions();
        m_lastPoints.assign(m_cars.size(), 0);
        for (size_t i = 0; i < m_order.size(); ++i)
        {
            int car = m_order[i];
            int pts = i < 8 ? Points[i] : 0;
            m_lastPoints[static_cast<size_t>(car)] = pts;
            if (m_mode == Mode::Championship && static_cast<size_t>(car) < m_points.size()) m_points[static_cast<size_t>(car)] += pts;
        }
        SaveRecords();
        m_input.StopFeedback();
        m_screen = Screen::Results;
        m_menu = 0;
        XiCrash::Event("Race finished: player P%d.", m_cars.empty() ? 0 : m_cars[0].place);
    }

    // ---------------------------------------------------------------- camera

    void Game::UpdateCamera(float dt)
    {
        if (m_cars.empty()) return;
        Vehicle const& v = m_cars[0];
        VehicleShape const& shape = m_shapes[static_cast<int>(v.type)];
        bool racing = m_screen == Screen::Racing || m_screen == Screen::Countdown || m_screen == Screen::Paused || m_screen == Screen::Results;
        m_shake = std::max(0.0f, m_shake - dt * 2.5f);
        m_cockpitNow = false;
        float speed = v.Speed();

        if (!racing)
        {
            // Menus: a slow orbit around the car on the grid.
            float a = m_titleTime * 0.18f;
            float dist = v.type == VehicleType::Bike ? 5.5f : 8.0f;
            m_camPos = XMFLOAT3(v.pos.x + std::sin(a) * dist, v.pos.y + 1.8f, v.pos.z + std::cos(a) * dist);
            m_camTarget = XMFLOAT3(v.pos.x, v.pos.y + 0.7f, v.pos.z);
            m_camUp = XMFLOAT3(0, 1, 0);
            m_fov = 0.95f;
            m_speedBlur = 0.0f;
            m_camYaw = v.heading;
        }
        else
        {
            int mode = m_xr.Active() ? CamCockpit : m_cameraMode;
            // The chase camera swings round behind the car with a little lag.
            float lag = std::min(1.0f, dt * 5.0f);
            m_camYaw += AngleDiff(v.heading, m_camYaw) * lag;
            XMMATRIX world = v.World();
            auto local = [&](XMFLOAT3 p) { XMFLOAT3 o; XMStoreFloat3(&o, XMVector3TransformCoord(XMLoadFloat3(&p), world)); return o; };
            float back = m_lookBack ? -1.0f : 1.0f;
            if (mode == CamCockpit || mode == CamBumper)
            {
                XMFLOAT3 eyeLocal = shape.eye;
                if (mode == CamBumper)
                    eyeLocal = v.type == VehicleType::Bike ? XMFLOAT3(0, 0.95f, 0.95f) : (v.type == VehicleType::Hover ? XMFLOAT3(0, 0.85f, 2.6f) : XMFLOAT3(0, 0.62f, 2.32f));
                XMMATRIX view = world;
                if (v.type == VehicleType::Bike)
                {
                    // Less of the bike's lean on the helmet camera: easier on the eyes.
                    Vehicle copy = v;
                    copy.lean *= 0.35f;
                    view = copy.World();
                }
                XMFLOAT3 e;
                XMStoreFloat3(&e, XMVector3TransformCoord(XMLoadFloat3(&eyeLocal), view));
                XMVECTOR fwd = XMVector3Normalize(view.r[2]) * back;
                XMVECTOR upv = XMVector3Normalize(view.r[1]);
                float shake = (m_shake * 0.05f + v.bumps * 0.004f * std::min(1.0f, speed / 20.0f) + (v.curb ? 0.006f : 0.0f));
                e.x += Rand(-shake, shake); e.y += Rand(-shake, shake); e.z += Rand(-shake, shake);
                m_camPos = e;
                XMStoreFloat3(&m_camTarget, XMLoadFloat3(&e) + fwd * 10.0f);
                XMStoreFloat3(&m_camUp, upv);
                m_cockpitNow = mode == CamCockpit;
                m_fov = (mode == CamCockpit ? 1.2f : 1.12f) + std::min(speed / 90.0f, 1.0f) * 0.08f;
            }
            else
            {
                float dist = shape.chase.z, height = shape.chase.y;
                if (mode == CamClose) { dist *= 0.68f; height *= 0.72f; }
                float yaw = m_camYaw + (m_lookBack ? XM_PI : 0.0f);
                XMFLOAT3 fwd(std::sin(yaw), 0.0f, std::cos(yaw));
                XMFLOAT3 want(v.pos.x - fwd.x * dist, v.pos.y + height, v.pos.z - fwd.z * dist);
                // Stay above the ground behind the car.
                float ground = m_track.Query(want, v.hint).height + 0.6f;
                want.y = std::max(want.y, ground);
                if (m_screen == Screen::Countdown || m_fade > 0.9f) m_camPos = want;
                else
                {
                    float k = std::min(1.0f, dt * 9.0f);
                    m_camPos.x += (want.x - m_camPos.x) * k;
                    m_camPos.y += (want.y - m_camPos.y) * k;
                    m_camPos.z += (want.z - m_camPos.z) * k;
                }
                float sh = m_shake * 0.15f;
                m_camPos.x += Rand(-sh, sh); m_camPos.y += Rand(-sh, sh);
                m_camTarget = XMFLOAT3(v.pos.x + fwd.x * 3.0f, v.pos.y + (v.type == VehicleType::Bike ? 1.1f : 0.9f), v.pos.z + fwd.z * 3.0f);
                m_camUp = XMFLOAT3(0, 1, 0);
                m_fov = 1.02f + std::min(speed / 90.0f, 1.0f) * 0.2f;
                (void)local;
            }
            m_speedBlur = m_xr.Active() ? 0.0f : std::clamp((speed - 30.0f) / 50.0f, 0.0f, 1.0f) * (m_cockpitNow ? 0.6f : 1.0f);
        }
        XMVECTOR f = XMVector3Normalize(XMLoadFloat3(&m_camTarget) - XMLoadFloat3(&m_camPos));
        XMStoreFloat3(&m_camFwd, f);
    }

    // ---------------------------------------------------------------- particles, sound, feedback

    void Game::UpdateParticles(float dt)
    {
        for (Particle& p : m_particles)
        {
            p.life -= dt;
            p.pos.x += p.vel.x * dt; p.pos.y += p.vel.y * dt; p.pos.z += p.vel.z * dt;
            p.vel.x *= 1.0f - std::min(1.0f, dt * 1.5f);
            p.vel.z *= 1.0f - std::min(1.0f, dt * 1.5f);
            if (p.glow) p.vel.y -= 9.0f * dt; else p.vel.y *= 1.0f - std::min(1.0f, dt * 1.0f);
            p.size += p.grow * dt;
        }
        m_particles.erase(std::remove_if(m_particles.begin(), m_particles.end(), [](Particle const& p) { return p.life <= 0.0f; }), m_particles.end());
    }

    void Game::UpdateSound(float)
    {
        bool live = (m_screen == Screen::Racing || m_screen == Screen::Countdown) && !m_cars.empty();
        if (!live)
        {
            m_audio.Silence();
            if (!m_cars.empty() && m_screen != Screen::Paused && m_screen != Screen::Results && m_screen != Screen::Standings)
                m_audio.Engine(m_cars[0].S().idle * 1.1f, 0.1f, 0.25f);   // idling on the menu
            return;
        }
        Vehicle const& v = m_cars[0];
        m_audio.Engine(v.rpm, v.throttle, 0.85f);
        // The nearest computer driver.
        float nearest = FLT_MAX;
        Vehicle const* other = nullptr;
        for (size_t i = 1; i < m_cars.size(); ++i)
        {
            float dx = m_cars[i].pos.x - v.pos.x, dz = m_cars[i].pos.z - v.pos.z;
            float d2 = dx * dx + dz * dz;
            if (d2 < nearest) { nearest = d2; other = &m_cars[i]; }
        }
        if (other) m_audio.Pack(other->rpm, std::clamp(1.0f - std::sqrt(nearest) / 70.0f, 0.0f, 1.0f) * 0.7f);
        else m_audio.SetLoop(Loop::Pack, 0.0f);
        float speed = v.Speed();
        bool dirt = m_track.env.dirt || !v.onRoad;
        float squeal = std::clamp((std::max(v.slipRear, v.slipFront * 0.8f) - 0.09f) * 5.0f + v.spin * 0.7f, 0.0f, 1.0f);
        if (speed < 3.0f || v.airborne || v.S().hover) squeal = 0.0f;
        m_audio.SetLoop(Loop::Tyres, dirt ? 0.0f : squeal * 0.7f, 0.9f + squeal * 0.2f);
        float gravel = (dirt && !v.airborne && !v.S().hover) ? std::clamp(speed / 30.0f, 0.0f, 1.0f) * (0.4f + squeal * 0.5f) : 0.0f;
        m_audio.SetLoop(Loop::Gravel, gravel, 0.8f + std::min(speed / 60.0f, 0.6f));
        float wind = std::clamp((speed - 8.0f) / 70.0f, 0.0f, 1.0f);
        m_audio.SetLoop(Loop::Wind, wind * wind * (m_cockpitNow && v.type == VehicleType::Car ? 0.3f : 0.7f), 0.7f + wind * 0.6f);
    }

    void Game::UpdateFeedback(float dt)
    {
        bool live = m_screen == Screen::Racing && !m_cars.empty();
        if (!live)
        {
            if (m_screen == Screen::Countdown && !m_cars.empty()) m_input.SetFeedback(-m_input.Drive().steer * 0.25f, 0.0f, dt);
            return;
        }
        Vehicle const& v = m_cars[0];
        float speed = v.Speed();
        m_curbPhase += dt * (8.0f + speed * 1.5f);
        float rough = (v.curb ? 0.25f : 0.0f) + v.bumps * 0.18f * std::min(1.0f, speed / 15.0f);
        float buzz = std::sin(m_curbPhase) * rough;
        m_ffbBump *= std::max(0.0f, 1.0f - dt * 8.0f);
        float force = v.aligning * std::min(1.0f, 0.25f + speed / 12.0f) + buzz + m_ffbBump;
        float rumble = std::clamp(rough * 1.5f + v.spin * 0.6f + std::fabs(m_ffbBump) + v.landing * 0.8f, 0.0f, 1.0f);
        m_input.SetFeedback(force, rumble, dt);
    }
}

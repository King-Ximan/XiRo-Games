// XiRo: Redline - wheel, pedals, controller and keyboard (see Input.h).
#include "pch.h"
#include "Input.h"

using namespace winrt;
using namespace winrt::Windows::UI::Core;
using namespace winrt::Windows::UI::ViewManagement;
using namespace winrt::Windows::Gaming::Input;
using namespace winrt::Windows::Gaming::Input::ForceFeedback;
using namespace winrt::Windows::System;

namespace
{
    template <typename E> bool Has(E value, E flag) { return (value & flag) == flag; }

    float Curve(float x, float sensitivity)
    {
        // Stick steering: gentle near the centre, full at the edge.
        float a = std::fabs(x);
        a = std::clamp((a - 0.08f) / 0.92f, 0.0f, 1.0f);
        float k = std::clamp(sensitivity, 0.3f, 2.0f);
        float shaped = std::pow(a, 1.0f + 0.7f / k);
        return (x < 0.0f ? -1.0f : 1.0f) * shaped;
    }
}

namespace Redline
{
    bool IsXboxConsole()
    {
        static int cached = -1;
        if (cached < 0)
        {
            try
            {
                cached = winrt::Windows::System::Profile::AnalyticsInfo::VersionInfo().DeviceFamily() == L"Windows.Xbox" ? 1 : 0;
            }
            catch (...) { cached = 0; }
        }
        return cached == 1;
    }

    void Input::Attach(CoreWindow const& window)
    {
        m_window = window;
        window.KeyDown([this](auto&&, KeyEventArgs const&) { m_keyboardUsed = true; });
    }

    bool Input::Key(VirtualKey key) const
    {
        return m_window && (m_window.GetKeyState(key) & CoreVirtualKeyStates::Down) == CoreVirtualKeyStates::Down;
    }

    std::wstring Input::DeviceText() const
    {
        std::wstring s;
        if (m_wheel)
        {
            s = L"Racing wheel connected";
            if (m_wheel.HasClutch()) s += L", clutch";
            if (m_wheel.HasHandbrake()) s += L", handbrake";
            if (m_wheel.HasPatternShifter()) s += L", H shifter";
            s += m_effectReady.load() ? L", force feedback on" : L", no force feedback";
        }
        else if (m_raw)
        {
            s = plain.valid ? L"Wheel or pedals (set up)" : L"Wheel or pedals found: set them up below";
        }
        else if (m_pad) s = L"Controller connected";
        else s = L"Keyboard";
        return s;
    }

    void Input::LoadEffect()
    {
        m_effectReady = false;
        m_effectStarted = false;
        m_effect = nullptr;
        if (!m_wheel) return;
        try
        {
            ForceFeedbackMotor motor = m_wheel.WheelMotor();
            if (!motor) return;
            ConstantForceEffect effect;
            m_effect = effect;
            auto op = motor.LoadEffectAsync(effect);
            op.Completed([this](auto const& asyncOp, winrt::Windows::Foundation::AsyncStatus status)
            {
                try
                {
                    if (status == winrt::Windows::Foundation::AsyncStatus::Completed &&
                        asyncOp.GetResults() == ForceFeedbackLoadEffectResult::Succeeded)
                    {
                        m_effectReady = true;
                        XiCrash::Event("Wheel force feedback ready.");
                    }
                }
                catch (...) {}
            });
        }
        catch (...)
        {
            m_effect = nullptr;
        }
    }

    void Input::Update(float dt)
    {
        // Devices come and go: look again twice a second.
        m_listTimer -= dt;
        if (m_listTimer <= 0.0f)
        {
            m_listTimer = 0.5f;
            try
            {
                auto pads = Gamepad::Gamepads();
                m_pad = pads.Size() > 0 ? pads.GetAt(0) : nullptr;
                auto wheels = RacingWheel::RacingWheels();
                RacingWheel w = wheels.Size() > 0 ? wheels.GetAt(0) : nullptr;
                if (w != m_wheel)
                {
                    m_wheel = w;
                    XiCrash::Event(w ? "Racing wheel connected." : "Racing wheel disconnected.");
                    LoadEffect();
                }
                RawGameController raw{ nullptr };
                for (auto const& r : RawGameController::RawGameControllers())
                {
                    if (RacingWheel::FromGameController(r) || Gamepad::FromGameController(r)) continue;
                    if (r.AxisCount() < 2) continue;
                    raw = r;
                    break;
                }
                m_raw = raw;
            }
            catch (...) {}
        }

        DriveControls d;
        d.source = m_drive.source;
        m_drive = d;
        for (float& a : m_activity) a = std::max(0.0f, a - dt);
        PollKeyboard(dt);
        PollController(dt);
        PollPlainWheel(dt);
        PollWheel(dt);
        PollMenu(dt);
    }

    void Input::PollKeyboard(float dt)
    {
        if (!m_window) return;
        bool alt = Key(VirtualKey::Menu), enter = Key(VirtualKey::Enter), f11 = Key(VirtualKey::F11);
        enum { KUp, KDown, KCam, KReset, KPause, KHead, KRecenter, KFull, KAltEnter, KCount };
        bool now[KCount] = {
            Key(VirtualKey::E) || Key(VirtualKey::Shift), Key(VirtualKey::Q) || Key(VirtualKey::Control), Key(VirtualKey::C), Key(VirtualKey::R),
            Key(VirtualKey::Escape) || Key(VirtualKey::P), Key(VirtualKey::H), Key(VirtualKey::Home), f11, alt && enter };
        auto edge = [&](int k) { return now[k] && !m_prevKeys[k]; };
        if (!IsXboxConsole() && (edge(KFull) || edge(KAltEnter)))
        {
            auto view = ApplicationView::GetForCurrentView();
            if (view.IsFullScreenMode()) view.ExitFullScreenMode();
            else view.TryEnterFullScreenMode();
        }
        bool left = Key(VirtualKey::Left) || Key(VirtualKey::A);
        bool right = Key(VirtualKey::Right) || Key(VirtualKey::D);
        bool up = Key(VirtualKey::Up) || Key(VirtualKey::W);
        bool down = Key(VirtualKey::Down) || Key(VirtualKey::S);
        float target = (right ? 1.0f : 0.0f) - (left ? 1.0f : 0.0f);
        // Keys steer in a ramp, quicker back to the middle.
        float rate = (target == 0.0f || target * m_keySteer < 0.0f) ? 6.0f : 2.6f;
        m_keySteer += std::clamp(target - m_keySteer, -rate * dt, rate * dt);
        bool any = left || right || up || down || Key(VirtualKey::Space);
        if (any) m_activity[0] = 2.0f;
        if (m_activity[0] > 0.0f && m_activity[0] >= m_activity[1] && m_activity[0] >= m_activity[2] && m_activity[0] >= m_activity[3])
        {
            m_drive.source = InputSource::Keyboard;
            m_drive.steer = m_keySteer;
            m_drive.throttle = up ? 1.0f : 0.0f;
            m_drive.brake = down ? 1.0f : 0.0f;
            m_drive.handbrake = Key(VirtualKey::Space) ? 1.0f : 0.0f;
        }
        m_drive.shiftUp |= edge(KUp);
        m_drive.shiftDown |= edge(KDown);
        m_drive.camera |= edge(KCam);
        m_drive.reset |= edge(KReset);
        m_drive.pause |= edge(KPause);
        m_drive.lookBack |= Key(VirtualKey::B);
        if (!IsXboxConsole())
        {
            m_drive.headset |= edge(KHead);
            m_drive.recenter |= edge(KRecenter);
        }
        for (int k = 0; k < KCount; ++k) m_prevKeys[k] = now[k];
    }

    void Input::PollController(float)
    {
        if (!m_pad) return;
        GamepadReading r{};
        try { r = m_pad.GetCurrentReading(); } catch (...) { return; }
        GamepadButtons b = r.Buttons;
        auto edge = [&](GamepadButtons f) { return Has(b, f) && !Has(m_prevPad, f); };
        bool any = std::fabs(r.LeftThumbstickX) > 0.25 || r.RightTrigger > 0.1 || r.LeftTrigger > 0.1 || Has(b, GamepadButtons::A);
        if (any) m_activity[1] = 2.0f;
        if (m_activity[1] > 0.0f && m_activity[1] >= m_activity[0] && m_activity[1] >= m_activity[2] && m_activity[1] >= m_activity[3])
        {
            m_drive.source = InputSource::Controller;
            m_drive.steer = Curve(static_cast<float>(r.LeftThumbstickX), padSensitivity);
            m_drive.throttle = static_cast<float>(r.RightTrigger);
            m_drive.brake = static_cast<float>(r.LeftTrigger);
            m_drive.handbrake = Has(b, GamepadButtons::A) ? 1.0f : 0.0f;
        }
        m_drive.shiftUp |= edge(GamepadButtons::RightShoulder);
        m_drive.shiftDown |= edge(GamepadButtons::LeftShoulder);
        m_drive.camera |= edge(GamepadButtons::Y) || edge(GamepadButtons::View);
        m_drive.lookBack |= Has(b, GamepadButtons::B);
        m_drive.reset |= edge(GamepadButtons::X);
        m_drive.pause |= edge(GamepadButtons::Menu);
        m_drive.recenter |= edge(GamepadButtons::DPadLeft) && !IsXboxConsole();
        m_prevPad = b;
    }

    void Input::PollWheel(float)
    {
        if (!m_wheel) return;
        RacingWheelReading r{};
        try { r = m_wheel.GetCurrentReading(); } catch (...) { return; }
        RacingWheelButtons b = r.Buttons;
        auto edge = [&](RacingWheelButtons f) { return Has(b, f) && !Has(m_prevWheel, f); };
        bool any = std::fabs(r.Wheel) > 0.05 || r.Throttle > 0.05 || r.Brake > 0.05;
        if (any) m_activity[2] = 3.0f;
        if (m_activity[2] > 0.0f && m_activity[2] >= m_activity[0] && m_activity[2] >= m_activity[1])
        {
            m_drive.source = InputSource::Wheel;
            m_drive.steer = static_cast<float>(std::clamp(r.Wheel, -1.0, 1.0));
            m_drive.throttle = static_cast<float>(std::clamp(r.Throttle, 0.0, 1.0));
            m_drive.brake = static_cast<float>(std::clamp(r.Brake, 0.0, 1.0));
            m_drive.clutch = m_wheel.HasClutch() ? static_cast<float>(r.Clutch) : 0.0f;
            m_drive.handbrake = m_wheel.HasHandbrake() ? static_cast<float>(r.Handbrake) : (Has(b, RacingWheelButtons::Button4) ? 1.0f : 0.0f);
            if (m_wheel.HasPatternShifter()) m_drive.hGear = r.PatternShifterGear;
        }
        m_drive.shiftUp |= edge(RacingWheelButtons::NextGear);
        m_drive.shiftDown |= edge(RacingWheelButtons::PreviousGear);
        m_drive.camera |= edge(RacingWheelButtons::Button1);
        m_drive.lookBack |= Has(b, RacingWheelButtons::Button2);
        m_drive.reset |= edge(RacingWheelButtons::Button3);
        m_prevWheel = b;
    }

    bool Input::ReadPlain(std::vector<double>& axes, std::vector<bool>& buttons)
    {
        if (!m_raw) return false;
        try
        {
            uint32_t nb = static_cast<uint32_t>(m_raw.ButtonCount()), ns = static_cast<uint32_t>(m_raw.SwitchCount()), na = static_cast<uint32_t>(m_raw.AxisCount());
            std::unique_ptr<bool[]> b(new bool[std::max<uint32_t>(1, nb)]());
            std::vector<GameControllerSwitchPosition> sw(std::max<uint32_t>(1, ns));
            axes.assign(std::max<uint32_t>(1, na), 0.0);
            m_raw.GetCurrentReading(winrt::array_view<bool>(b.get(), b.get() + nb),
                                    winrt::array_view<GameControllerSwitchPosition>(sw.data(), sw.data() + ns),
                                    winrt::array_view<double>(axes.data(), axes.data() + na));
            axes.resize(na);
            buttons.assign(nb, false);
            for (uint32_t i = 0; i < nb; ++i) buttons[i] = b[i];
            return true;
        }
        catch (...)
        {
            return false;
        }
    }

    void Input::PollPlainWheel(float)
    {
        if (!m_raw || !plain.valid || SetupActive()) return;
        std::vector<double> ax;
        std::vector<bool> bt;
        if (!ReadPlain(ax, bt)) return;
        auto axis = [&](int i) { return (i >= 0 && i < static_cast<int>(ax.size())) ? static_cast<float>(ax[static_cast<size_t>(i)]) : 0.0f; };
        auto pedal = [&](int i, float rest, float full)
        {
            if (i < 0 || std::fabs(full - rest) < 0.05f) return 0.0f;
            return std::clamp((axis(i) - rest) / (full - rest), 0.0f, 1.0f);
        };
        float steer = 0.0f;
        if (plain.steerMax - plain.steerMin > 0.05f)
            steer = std::clamp((axis(plain.steerAxis) - plain.steerMin) / (plain.steerMax - plain.steerMin) * 2.0f - 1.0f, -1.0f, 1.0f);
        float thr = pedal(plain.throttleAxis, plain.throttleRest, plain.throttleFull);
        float brk = pedal(plain.brakeAxis, plain.brakeRest, plain.brakeFull);
        if (std::fabs(steer) > 0.05f || thr > 0.05f || brk > 0.05f) m_activity[3] = 3.0f;
        if (m_activity[3] > 0.0f && m_activity[3] >= m_activity[0] && m_activity[3] >= m_activity[1])
        {
            m_drive.source = InputSource::PlainWheel;
            m_drive.steer = steer;
            m_drive.throttle = thr;
            m_drive.brake = brk;
            m_drive.clutch = pedal(plain.clutchAxis, plain.clutchRest, plain.clutchFull);
        }
        auto edge = [&](int i)
        {
            if (i < 0 || i >= static_cast<int>(bt.size())) return false;
            bool was = i < static_cast<int>(m_prevRawButtons.size()) && m_prevRawButtons[static_cast<size_t>(i)];
            return bt[static_cast<size_t>(i)] && !was;
        };
        m_drive.shiftUp |= edge(plain.upButton);
        m_drive.shiftDown |= edge(plain.downButton);
        m_prevRawButtons = bt;
    }

    void Input::PollMenu(float dt)
    {
        MenuControls m;
        RequiredUINavigationButtons nav{};
        try
        {
            for (auto const& c : UINavigationController::UINavigationControllers())
                nav = nav | c.GetCurrentReading().RequiredButtons;
        }
        catch (...) {}
        // Racing wheels: the D-pad and paddles move through menus too.
        if (m_wheel)
        {
            try
            {
                RacingWheelButtons b = m_wheel.GetCurrentReading().Buttons;
                if (Has(b, RacingWheelButtons::DPadUp)) nav = nav | RequiredUINavigationButtons::Up;
                if (Has(b, RacingWheelButtons::DPadDown)) nav = nav | RequiredUINavigationButtons::Down;
                if (Has(b, RacingWheelButtons::DPadLeft)) nav = nav | RequiredUINavigationButtons::Left;
                if (Has(b, RacingWheelButtons::DPadRight)) nav = nav | RequiredUINavigationButtons::Right;
            }
            catch (...) {}
        }
        if (Key(VirtualKey::Up) || Key(VirtualKey::W)) nav = nav | RequiredUINavigationButtons::Up;
        if (Key(VirtualKey::Down) || Key(VirtualKey::S)) nav = nav | RequiredUINavigationButtons::Down;
        if (Key(VirtualKey::Left) || Key(VirtualKey::A)) nav = nav | RequiredUINavigationButtons::Left;
        if (Key(VirtualKey::Right) || Key(VirtualKey::D)) nav = nav | RequiredUINavigationButtons::Right;
        if (Key(VirtualKey::Enter) || Key(VirtualKey::Space)) nav = nav | RequiredUINavigationButtons::Accept;
        if (Key(VirtualKey::Escape) || Key(VirtualKey::Back)) nav = nav | RequiredUINavigationButtons::Cancel;
        if (Key(VirtualKey::P)) nav = nav | RequiredUINavigationButtons::Menu;

        auto edge = [&](RequiredUINavigationButtons f) { return Has(nav, f) && !Has(m_prevNav, f); };
        m.accept = edge(RequiredUINavigationButtons::Accept);
        m.back = edge(RequiredUINavigationButtons::Cancel);
        m.menu = edge(RequiredUINavigationButtons::Menu);
        // Held directions repeat after a moment.
        int dir = Has(nav, RequiredUINavigationButtons::Up) ? 1 : Has(nav, RequiredUINavigationButtons::Down) ? 2 :
                  Has(nav, RequiredUINavigationButtons::Left) ? 3 : Has(nav, RequiredUINavigationButtons::Right) ? 4 : 0;
        bool fire = false;
        if (dir != m_repeatDir) { m_repeatDir = dir; m_repeat = 0.42f; fire = dir != 0; }
        else if (dir != 0)
        {
            m_repeat -= dt;
            if (m_repeat <= 0.0f) { m_repeat = 0.11f; fire = true; }
        }
        if (fire)
        {
            m.up = dir == 1; m.down = dir == 2; m.left = dir == 3; m.right = dir == 4;
        }
        m_prevNav = nav;
        m_menu = m;
    }

    void Input::SetFeedback(float force, float rumble, float dt)
    {
        force = std::clamp(force * ffbStrength * (ffbInvert ? -1.0f : 1.0f), -1.0f, 1.0f);
        if (m_effectReady.load() && m_effect && m_drive.source == InputSource::Wheel)
        {
            m_forceTimer -= dt;
            if (m_forceTimer <= 0.0f && (std::fabs(force - m_lastForce) > 0.01f || !m_effectStarted))
            {
                m_forceTimer = 1.0f / 40.0f;
                try
                {
                    winrt::Windows::Foundation::TimeSpan longTime = std::chrono::seconds(60);
                    m_effect.SetParameters(winrt::Windows::Foundation::Numerics::float3(force, 0.0f, 0.0f), longTime);
                    if (!m_effectStarted || m_effect.State() != ForceFeedbackEffectState::Running)
                    {
                        m_effect.Start();
                        m_effectStarted = true;
                    }
                    m_lastForce = force;
                }
                catch (...) {}
            }
        }
        // Controllers rumble instead (and their triggers, for wheelspin and locking brakes).
        m_rumble += (rumble - m_rumble) * std::min(1.0f, dt * 12.0f);
        if (m_pad)
        {
            try
            {
                GamepadVibration v{};
                if (m_drive.source == InputSource::Controller)
                {
                    v.LeftMotor = std::clamp(m_rumble * 0.6, 0.0, 1.0);
                    v.RightMotor = std::clamp(m_rumble * 0.35 + std::fabs(force) * 0.08, 0.0, 1.0);
                    v.RightTrigger = std::clamp(m_rumble * 0.3, 0.0, 1.0);
                }
                m_pad.Vibration(v);
            }
            catch (...) {}
        }
    }

    void Input::StopFeedback()
    {
        try
        {
            if (m_effect && m_effectStarted) m_effect.Stop();
            m_effectStarted = false;
            if (m_pad) m_pad.Vibration(GamepadVibration{});
        }
        catch (...) {}
        m_rumble = 0.0f;
    }

    // ---------------------------------------------------------------- plain wheel set-up

    void Input::StartSetup()
    {
        if (!m_raw) { m_setupStep = -1; return; }
        m_setup = PlainWheelSetup{};
        m_setupStep = 0;
        std::vector<bool> bt;
        ReadPlain(m_setupStart, bt);
        m_setupMin = m_setupStart;
        m_setupMax = m_setupStart;
        m_prevRawButtons = bt;
    }

    const wchar_t* Input::SetupText() const
    {
        switch (m_setupStep)
        {
        case 0: return L"Turn the wheel all the way left, then all the way right, then back to the middle. Then press Accept (Enter or A).";
        case 1: return L"Press the throttle pedal all the way down and hold it. Then press Accept.";
        case 2: return L"Let go of the throttle. Press the brake pedal all the way down and hold it. Then press Accept.";
        case 3: return L"Let go of the brake. Press the clutch all the way down and hold it, then press Accept. No clutch? Press Back.";
        case 4: return L"Press the wheel button or paddle you want for shifting up. Press Back to skip.";
        case 5: return L"Press the wheel button or paddle you want for shifting down. Press Back to skip.";
        default: return L"";
        }
    }

    void Input::UpdateSetup(bool accept, bool back)
    {
        if (m_setupStep < 0) return;
        if (!m_raw) { m_setupStep = -1; return; }
        std::vector<double> ax;
        std::vector<bool> bt;
        if (!ReadPlain(ax, bt)) return;
        for (size_t i = 0; i < ax.size() && i < m_setupMin.size(); ++i)
        {
            m_setupMin[i] = std::min(m_setupMin[i], ax[i]);
            m_setupMax[i] = std::max(m_setupMax[i], ax[i]);
        }
        // The axis that moved most since the step began (ignoring ones already used).
        auto mostMoved = [&](std::vector<int> const& skip, float& rest, float& full)
        {
            int best = -1;
            double bestDelta = 0.25;
            for (size_t i = 0; i < ax.size() && i < m_setupStart.size(); ++i)
            {
                if (std::find(skip.begin(), skip.end(), static_cast<int>(i)) != skip.end()) continue;
                double d = std::fabs(ax[i] - m_setupStart[i]);
                if (d > bestDelta) { bestDelta = d; best = static_cast<int>(i); }
            }
            if (best >= 0) { rest = static_cast<float>(m_setupStart[static_cast<size_t>(best)]); full = static_cast<float>(ax[static_cast<size_t>(best)]); }
            return best;
        };
        auto next = [&]()
        {
            ++m_setupStep;
            m_setupStart = ax;
            m_setupMin = ax;
            m_setupMax = ax;
        };
        int newButton = -1;
        for (size_t i = 0; i < bt.size(); ++i)
        {
            bool was = i < m_prevRawButtons.size() && m_prevRawButtons[i];
            if (bt[i] && !was) { newButton = static_cast<int>(i); break; }
        }
        m_prevRawButtons = bt;

        switch (m_setupStep)
        {
        case 0:
            if (accept)
            {
                int best = -1;
                double range = 0.3;
                for (size_t i = 0; i < m_setupMin.size(); ++i)
                    if (m_setupMax[i] - m_setupMin[i] > range) { range = m_setupMax[i] - m_setupMin[i]; best = static_cast<int>(i); }
                if (best >= 0)
                {
                    m_setup.steerAxis = best;
                    m_setup.steerMin = static_cast<float>(m_setupMin[static_cast<size_t>(best)]);
                    m_setup.steerMax = static_cast<float>(m_setupMax[static_cast<size_t>(best)]);
                    next();
                }
            }
            break;
        case 1:
            if (accept)
            {
                int a = mostMoved({ m_setup.steerAxis }, m_setup.throttleRest, m_setup.throttleFull);
                if (a >= 0) { m_setup.throttleAxis = a; next(); }
            }
            break;
        case 2:
            if (accept)
            {
                int a = mostMoved({ m_setup.steerAxis, m_setup.throttleAxis }, m_setup.brakeRest, m_setup.brakeFull);
                if (a >= 0) { m_setup.brakeAxis = a; next(); }
            }
            break;
        case 3:
            if (back) { m_setup.clutchAxis = -1; next(); }
            else if (accept)
            {
                int a = mostMoved({ m_setup.steerAxis, m_setup.throttleAxis, m_setup.brakeAxis }, m_setup.clutchRest, m_setup.clutchFull);
                m_setup.clutchAxis = a;
                next();
            }
            break;
        case 4:
            if (back) { m_setup.upButton = -1; next(); }
            else if (newButton >= 0) { m_setup.upButton = newButton; next(); }
            break;
        case 5:
            if (back) m_setup.downButton = -1;
            else if (newButton >= 0 && newButton != m_setup.upButton) m_setup.downButton = newButton;
            else break;
            m_setup.valid = true;
            plain = m_setup;
            m_setupStep = -1;
            XiCrash::Event("Plain wheel set up: steer axis %d, throttle %d, brake %d, clutch %d.", plain.steerAxis, plain.throttleAxis, plain.brakeAxis, plain.clutchAxis);
            break;
        default:
            break;
        }
    }
}

// XiRo: Sentinel - keyboard and mouse input (see KeyboardMouse.h for the keys).
// Ported from XiWorld's KeyboardMouse, without the Desktop's typing and shortcuts.
#include "pch.h"
#include "KeyboardMouse.h"
#include <winrt/Windows.Devices.Input.h>
#include <winrt/Windows.UI.Input.h>

using namespace winrt;
using namespace winrt::Windows::UI::Core;
using namespace winrt::Windows::UI::ViewManagement;
using namespace winrt::Windows::Gaming::Input;
using namespace winrt::Windows::System;

namespace Sentinel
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

    void KeyboardMouse::Attach(CoreWindow const& window)
    {
        m_window = window;
        m_arrow = window.PointerCursor();
        window.PointerPressed([this](auto&&, PointerEventArgs const& a) { OnButtons(a.CurrentPoint()); });
        window.PointerReleased([this](auto&&, PointerEventArgs const& a) { OnButtons(a.CurrentPoint()); });
        window.PointerWheelChanged([this](auto&&, PointerEventArgs const& a)
        {
            int d = a.CurrentPoint().Properties().MouseWheelDelta();
            if (d > 0) m_weaponKey = 6; else if (d < 0) m_weaponKey = 5;
            m_used = true;
        });
        window.KeyDown([this](auto&&, KeyEventArgs const&) { m_used = true; });
        window.Activated([this](auto&&, WindowActivatedEventArgs const& args)
        {
            if (args.WindowActivationState() == CoreWindowActivationState::Deactivated) Release();
        });
        try
        {
            winrt::Windows::Devices::Input::MouseDevice::GetForCurrentView().MouseMoved(
                [this](auto&&, winrt::Windows::Devices::Input::MouseEventArgs const& args)
                {
                    if (!m_captured) return;
                    m_dx += static_cast<float>(args.MouseDelta().X);
                    m_dy += static_cast<float>(args.MouseDelta().Y);
                });
        }
        catch (...) {}
    }

    void KeyboardMouse::OnButtons(winrt::Windows::UI::Input::PointerPoint const& pt)
    {
        if (pt.PointerDevice().PointerDeviceType() != winrt::Windows::Devices::Input::PointerDeviceType::Mouse) return;
        auto p = pt.Properties();
        bool left = p.IsLeftButtonPressed();
        if (left && !m_left && !m_captured)
        {
            // The first click only captures the mouse; it isn't an A press.
            Capture();
            m_ignoreLeft = true;
        }
        if (!left) m_ignoreLeft = false;
        m_left = left;
        m_right = p.IsRightButtonPressed();
        m_middle = p.IsMiddleButtonPressed();
        m_used = true;
    }

    bool KeyboardMouse::Down(VirtualKey key) const
    {
        return (m_window.GetKeyState(key) & CoreVirtualKeyStates::Down) == CoreVirtualKeyStates::Down;
    }

    void KeyboardMouse::Capture()
    {
        if (!m_window) return;
        m_captured = true;
        m_dx = m_dy = 0.0f;
        m_window.PointerCursor(nullptr);   // hidden: the mouse now turns the view
    }

    void KeyboardMouse::Release()
    {
        m_captured = false;
        m_left = m_right = m_middle = false;
        m_dx = m_dy = 0.0f;
        if (m_window && m_arrow) m_window.PointerCursor(m_arrow);
    }

    bool KeyboardMouse::Merge(GamepadReading& r, float dt, float lookX, float lookY)
    {
        if (!m_window) return false;

        // Full screen: F11 or Alt+Enter (on a PC; the Xbox is always full screen).
        bool alt = Down(VirtualKey::Menu), f11 = Down(VirtualKey::F11), enter = Down(VirtualKey::Enter);
        if (!IsXboxConsole() && ((f11 && !m_prevF11) || (alt && enter && !m_prevEnter)))
        {
            auto view = ApplicationView::GetForCurrentView();
            if (view.IsFullScreenMode()) view.ExitFullScreenMode();
            else view.TryEnterFullScreenMode();
        }
        if (m_captured && ((alt && !m_prevAlt) || Down(VirtualKey::Escape))) Release();   // Alt or Esc lets the mouse go
        m_prevF11 = f11; m_prevEnter = enter; m_prevAlt = alt;

        // Holding Ctrl or Alt: the keys aren't the controller (the mouse still is).
        bool mods = Down(VirtualKey::Control) || alt;
        auto key = [&](VirtualKey k) { return !mods && Down(k); };

        // The PC headset (1.8): H on / off, Home recenters. Only on a PC, where a headset can be.
        bool h = key(VirtualKey::H), home = key(VirtualKey::Home);
        if (!IsXboxConsole())
        {
            if (h && !m_prevH) { m_headsetKey = true; m_used = true; }
            if (home && !m_prevHome) { m_recenterKey = true; m_used = true; }
        }
        m_prevH = h; m_prevHome = home;
        // Number keys pick a weapon.
        const VirtualKey numbers[4] = { VirtualKey::Number1, VirtualKey::Number2, VirtualKey::Number3, VirtualKey::Number4 };
        for (int i = 0; i < 4; ++i)
        {
            bool down = key(numbers[i]);
            if (down && !m_prevNumber[i]) { m_weaponKey = i + 1; m_used = true; }
            m_prevNumber[i] = down;
        }

        GamepadButtons b{};
        auto add = [&](bool on, GamepadButtons button) { if (on) b = b | button; };
        add(key(VirtualKey::Space), GamepadButtons::A);
        add(key(VirtualKey::Q), GamepadButtons::B);
        add(key(VirtualKey::E), GamepadButtons::X);
        add(key(VirtualKey::F), GamepadButtons::Y);
        add(key(VirtualKey::Z), GamepadButtons::LeftShoulder);
        add(key(VirtualKey::C), GamepadButtons::RightShoulder);
        add(key(VirtualKey::Up) || key(VirtualKey::B), GamepadButtons::DPadUp);
        add(key(VirtualKey::Down) || key(VirtualKey::G), GamepadButtons::DPadDown);
        add(key(VirtualKey::Left), GamepadButtons::DPadLeft);
        add(key(VirtualKey::Right) || key(VirtualKey::R), GamepadButtons::DPadRight);
        add(key(VirtualKey::Tab), GamepadButtons::View);
        add(key(VirtualKey::Enter) || key(VirtualKey::P), GamepadButtons::Menu);   // Esc only frees the mouse
        add(key(VirtualKey::Shift), GamepadButtons::LeftThumbstick);
        add(key(VirtualKey::T) || (m_middle && m_captured), GamepadButtons::RightThumbstick);

        float lx = (key(VirtualKey::D) ? 1.0f : 0.0f) - (key(VirtualKey::A) ? 1.0f : 0.0f);
        float ly = (key(VirtualKey::W) ? 1.0f : 0.0f) - (key(VirtualKey::S) ? 1.0f : 0.0f);
        float rt = (m_left && !m_ignoreLeft && m_captured) ? 1.0f : 0.0f;
        float lt = (key(VirtualKey::V) || (m_right && m_captured)) ? 1.0f : 0.0f;

        // Mouse: about 0.0025 radians per count, sent as the stick value that gives the same turn.
        // Stretched past the game's stick dead zone (0.15) so small mouse moves still count.
        float mx = 0.0f, my = 0.0f;
        if (m_captured && dt > 0.0f)
        {
            const float radPerCount = 0.0025f;
            auto stick = [&](float counts, float rate)
            {
                float v = counts * radPerCount / (dt * std::max(rate, 0.1f));
                if (v == 0.0f) return 0.0f;
                v = std::clamp(v, -6.0f, 6.0f);
                return (v < 0.0f ? -1.0f : 1.0f) * (std::fabs(v) * 0.85f + 0.15f);
            };
            mx = stick(m_dx, lookX);
            my = stick(-m_dy, lookY);
        }
        m_dx = m_dy = 0.0f;

        bool any = static_cast<uint32_t>(b) != 0 || lx != 0.0f || ly != 0.0f || rt > 0.0f || lt > 0.0f || mx != 0.0f || my != 0.0f;
        if (any) m_used = true;
        if (!m_used) return false;

        r.Buttons = r.Buttons | b;
        if (lx != 0.0f) r.LeftThumbstickX = lx;
        if (ly != 0.0f) r.LeftThumbstickY = ly;
        if (mx != 0.0f) r.RightThumbstickX = mx;
        if (my != 0.0f) r.RightThumbstickY = my;
        r.RightTrigger = std::max(r.RightTrigger, static_cast<double>(rt));
        r.LeftTrigger = std::max(r.LeftTrigger, static_cast<double>(lt));
        return true;
    }
}

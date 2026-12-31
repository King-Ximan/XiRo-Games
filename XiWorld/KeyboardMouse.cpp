// XiWorld - keyboard and mouse input (see KeyboardMouse.h for the keys).
#include "pch.h"
#include "KeyboardMouse.h"
#include <winrt/Windows.Devices.Input.h>
#include <winrt/Windows.UI.Input.h>
#include <winrt/Windows.System.Profile.h>

using namespace winrt;
#ifndef XI_DESKTOP
using namespace winrt::Windows::UI::Core;
using namespace winrt::Windows::UI::ViewManagement;
#endif
using namespace winrt::Windows::Gaming::Input;
using namespace winrt::Windows::System;

namespace XiWorld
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

#ifdef XI_DESKTOP
    // ---- Windows PC desktop build: plain window messages instead of CoreWindow events.

    void KeyboardMouse::Attach(HWND window)
    {
        m_window = window;
        // Raw mouse movement, so the view turns however far the mouse goes (the cursor is held in the window).
        RAWINPUTDEVICE dev{};
        dev.usUsagePage = 0x01;   // generic desktop
        dev.usUsage = 0x02;       // mouse
        dev.dwFlags = 0;
        dev.hwndTarget = window;
        RegisterRawInputDevices(&dev, 1, sizeof(dev));
    }

    void KeyboardMouse::OnKey(VirtualKey k)
    {
        if (m_typing)
        {
            if (k == VirtualKey::Escape && m_chars.size() < 64) m_chars.push_back(27);
            return;
        }
        if (m_shortcuts.size() >= 32) return;
        bool ctrl = Down(VirtualKey::Control);
        auto add = [this](int s) { m_shortcuts.push_back(s); };
        if (ctrl)
        {
            if (k == VirtualKey::Z) add(KeyUndo);
            return;
        }
        if (Down(VirtualKey::Menu)) return;
        switch (k)
        {
        case VirtualKey::Number1: case VirtualKey::NumberPad1: add(Key1); break;
        case VirtualKey::Number2: case VirtualKey::NumberPad2: add(Key2); break;
        case VirtualKey::Number3: case VirtualKey::NumberPad3: add(Key3); break;
        case VirtualKey::Delete: add(KeyDelete); break;
        case VirtualKey::F2: add(KeyProfile); break;   // 1.39: profile
        case VirtualKey::J: add(KeyQuests); break;     // 1.41: quests
        case VirtualKey::F4: add(KeyMultiplayer); break;   // 1.42: multiplayer (F3 is voice on / off)
        default: break;
        }
    }

    bool KeyboardMouse::OnMessage(UINT msg, WPARAM wp, LPARAM lp)
    {
        switch (msg)
        {
        case WM_INPUT:
        {
            if (!m_captured) return false;
            RAWINPUT raw{};
            UINT size = sizeof(raw);
            if (GetRawInputData(reinterpret_cast<HRAWINPUT>(lp), RID_INPUT, &raw, &size, sizeof(RAWINPUTHEADER)) != static_cast<UINT>(-1) &&
                raw.header.dwType == RIM_TYPEMOUSE && !(raw.data.mouse.usFlags & MOUSE_MOVE_ABSOLUTE))
            {
                m_dx += static_cast<float>(raw.data.mouse.lLastX);
                m_dy += static_cast<float>(raw.data.mouse.lLastY);
            }
            return false;   // DefWindowProc still has to see WM_INPUT
        }
        case WM_LBUTTONDOWN: case WM_LBUTTONUP: case WM_RBUTTONDOWN: case WM_RBUTTONUP:
        case WM_MBUTTONDOWN: case WM_MBUTTONUP:
            OnButtons((wp & MK_LBUTTON) != 0, (wp & MK_RBUTTON) != 0, (wp & MK_MBUTTON) != 0);
            return true;
        case WM_MOUSEWHEEL:
            OnWheel(GET_WHEEL_DELTA_WPARAM(wp));
            return true;
        case WM_CHAR:
        {
            if (!m_typing || m_chars.size() >= 64) return true;
            uint32_t c = static_cast<uint32_t>(wp);
            if (c == 8 || c == 13 || (c >= 32 && c < 0xD800)) m_chars.push_back(static_cast<wchar_t>(c));
            m_used = true;
            return true;
        }
        case WM_KEYDOWN: case WM_SYSKEYDOWN:
            m_used = true;
            if (!(lp & (1 << 30))) OnKey(static_cast<VirtualKey>(wp));   // held keys repeat; shortcuts fire once
            return true;
        case WM_ACTIVATE:
            if (LOWORD(wp) == WA_INACTIVE) Release();
            return false;
        case WM_SIZE: case WM_MOVE:
            if (m_captured) Clip();
            return false;
        case WM_SETCURSOR:
            if (m_captured && LOWORD(lp) == HTCLIENT) { SetCursor(nullptr); return true; }
            return false;
        default:
            return false;
        }
    }

    void KeyboardMouse::OnButtons(bool left, bool right, bool middle)
    {
        if (m_pointerFree) return;
        if (left && !m_left && !m_captured)
        {
            // The first click only captures the mouse; it isn't an A press.
            Capture();
            m_ignoreLeft = true;
        }
        if (!left) m_ignoreLeft = false;
        m_left = left;
        m_right = right;
        m_middle = middle;
        m_used = true;
    }

    bool KeyboardMouse::Down(VirtualKey key) const
    {
        return (GetKeyState(static_cast<int>(key)) & 0x8000) != 0;
    }

    void KeyboardMouse::Clip()
    {
        RECT rc{};
        if (!m_window || !GetClientRect(m_window, &rc)) return;
        POINT tl{ rc.left, rc.top }, br{ rc.right, rc.bottom };
        ClientToScreen(m_window, &tl);
        ClientToScreen(m_window, &br);
        RECT screen{ tl.x, tl.y, br.x, br.y };
        ClipCursor(&screen);
    }

    void KeyboardMouse::Capture()
    {
        if (!m_window) return;
        m_captured = true;
        m_dx = m_dy = 0.0f;
        SetCursor(nullptr);   // hidden: the mouse now turns the view
        Clip();
    }

    void KeyboardMouse::Release()
    {
        bool was = m_captured;
        m_captured = false;
        m_left = m_right = m_middle = false;
        m_dx = m_dy = 0.0f;
        if (was)
        {
            ClipCursor(nullptr);
            SetCursor(LoadCursorW(nullptr, IDC_ARROW));
        }
    }
#else
    void KeyboardMouse::Attach(CoreWindow const& window)
    {
        m_window = window;
        m_arrow = window.PointerCursor();
        window.PointerPressed([this](auto&&, PointerEventArgs const& a) { OnButtons(a.CurrentPoint()); });
        window.PointerReleased([this](auto&&, PointerEventArgs const& a) { OnButtons(a.CurrentPoint()); });
        window.PointerWheelChanged([this](auto&&, PointerEventArgs const& a) { OnWheel(a.CurrentPoint().Properties().MouseWheelDelta()); });
        window.CharacterReceived([this](auto&&, CharacterReceivedEventArgs const& args)
        {
            // Only while typing: letters, digits, space, Enter (13) and Backspace (8).
            if (!m_typing || m_chars.size() >= 64) return;
            uint32_t c = args.KeyCode();
            if (c == 8 || c == 13 || (c >= 32 && c < 0xD800)) { m_chars.push_back(static_cast<wchar_t>(c)); args.Handled(true); }
            m_used = true;
        });
        window.KeyDown([this](auto&&, KeyEventArgs const& args)
        {
            m_used = true;
            if (args.KeyStatus().WasKeyDown) return;   // held keys repeat; shortcuts fire once
            VirtualKey k = args.VirtualKey();
            if (m_typing)
            {
                if (k == VirtualKey::Escape && m_chars.size() < 64) m_chars.push_back(27);
                return;
            }
            if (m_shortcuts.size() >= 32) return;
            bool ctrl = Down(VirtualKey::Control);
            auto add = [this](int s) { m_shortcuts.push_back(s); };
            if (ctrl)
            {
                if (k == VirtualKey::Z) add(KeyUndo);
                return;
            }
            if (Down(VirtualKey::Menu)) return;
            switch (k)
            {
            case VirtualKey::Number1: case VirtualKey::NumberPad1: add(Key1); break;
            case VirtualKey::Number2: case VirtualKey::NumberPad2: add(Key2); break;
            case VirtualKey::Number3: case VirtualKey::NumberPad3: add(Key3); break;
            case VirtualKey::Delete: add(KeyDelete); break;   // deletes what XiRo holds or has selected
        case VirtualKey::F2: add(KeyProfile); break;   // 1.39: profile
        case VirtualKey::J: add(KeyQuests); break;     // 1.41: quests
        case VirtualKey::F4: add(KeyMultiplayer); break;   // 1.42: multiplayer (F3 is voice on / off)
            default: break;
            }
        });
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

    void KeyboardMouse::AttachPanel(winrt::Windows::UI::Xaml::UIElement const& panel)
    {
        if (!panel) return;
        using winrt::Windows::UI::Xaml::Input::PointerRoutedEventArgs;
        panel.PointerPressed([this, panel](auto&&, PointerRoutedEventArgs const& a) { OnButtons(a.GetCurrentPoint(panel)); });
        panel.PointerReleased([this, panel](auto&&, PointerRoutedEventArgs const& a) { OnButtons(a.GetCurrentPoint(panel)); });
        panel.PointerWheelChanged([this, panel](auto&&, PointerRoutedEventArgs const& a) { OnWheel(a.GetCurrentPoint(panel).Properties().MouseWheelDelta()); });
    }

    void KeyboardMouse::OnButtons(winrt::Windows::UI::Input::PointerPoint const& pt)
    {
        if (pt.PointerDevice().PointerDeviceType() != winrt::Windows::Devices::Input::PointerDeviceType::Mouse) return;
        if (m_pointerFree) return;   // the browser has the mouse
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

#endif

    void KeyboardMouse::OnWheel(int d)
    {
        if (d > 0) m_wheelUp = 0.12f; else if (d < 0) m_wheelDown = 0.12f;
        m_used = true;
    }

    bool KeyboardMouse::Merge(GamepadReading& r, float dt)
    {
        if (!m_window) return false;

        // Full screen: F11 or Alt+Enter (on a PC; the Xbox is always full screen).
        bool alt = Down(VirtualKey::Menu), f11 = Down(VirtualKey::F11), enter = Down(VirtualKey::Enter);
        if (!IsXboxConsole() && ((f11 && !m_prevF11) || (alt && enter && !m_prevEnter)))
        {
#ifdef XI_DESKTOP
            ToggleFullScreen();   // Platform.cpp: borderless full screen
#else
            auto view = ApplicationView::GetForCurrentView();
            if (view.IsFullScreenMode()) view.ExitFullScreenMode();
            else view.TryEnterFullScreenMode();
#endif
        }
        bool esc = Down(VirtualKey::Escape) && !m_typing;   // while typing, Esc clears the text instead
        if (m_captured && ((alt && !m_prevAlt) || esc)) Release();   // Alt or Esc lets the mouse go
        bool home = Down(VirtualKey::Home);
        if (home && !m_prevHome) m_recenter = true;
        m_prevF11 = f11; m_prevEnter = enter; m_prevAlt = alt; m_prevHome = home;

        // Typing or holding Ctrl: the keys aren't the controller (the mouse still is).
        auto key = [this](VirtualKey k) { return !m_typing && !Down(VirtualKey::Control) && Down(k); };
        enter = enter && !m_typing;
        GamepadButtons b{};
        auto add = [&](bool on, GamepadButtons button) { if (on) b = b | button; };
        add(key(VirtualKey::Space) || (m_left && !m_ignoreLeft && m_captured), GamepadButtons::A);
        add(key(VirtualKey::Q), GamepadButtons::B);
        add(key(VirtualKey::E), GamepadButtons::X);
        add(key(VirtualKey::F), GamepadButtons::Y);
        add(key(VirtualKey::Z) || (m_right && m_captured), GamepadButtons::LeftShoulder);
        add(key(VirtualKey::C), GamepadButtons::RightShoulder);
        add(key(VirtualKey::Up), GamepadButtons::DPadUp);
        add(key(VirtualKey::Down), GamepadButtons::DPadDown);
        add(key(VirtualKey::Left), GamepadButtons::DPadLeft);
        add(key(VirtualKey::Right), GamepadButtons::DPadRight);
        add(key(VirtualKey::Tab), GamepadButtons::View);
        add(enter && !alt, GamepadButtons::Menu);   // Enter is the Menu button (Esc only frees the mouse)
        add(key(VirtualKey::Shift), GamepadButtons::LeftThumbstick);
#ifdef XI_DESKTOP
        add(key(VirtualKey::T) || key(VirtualKey::H) || (m_middle && m_captured), GamepadButtons::RightThumbstick);   // 1.41.3: H opens the controls card
#else
        add(key(VirtualKey::T) || (m_middle && m_captured), GamepadButtons::RightThumbstick);
#endif

        float lx = (key(VirtualKey::D) ? 1.0f : 0.0f) - (key(VirtualKey::A) ? 1.0f : 0.0f);
        float ly = (key(VirtualKey::W) ? 1.0f : 0.0f) - (key(VirtualKey::S) ? 1.0f : 0.0f);
        m_wheelUp = std::max(0.0f, m_wheelUp - dt);
        m_wheelDown = std::max(0.0f, m_wheelDown - dt);
        float rt = (key(VirtualKey::R) || m_wheelUp > 0.0f) ? 1.0f : 0.0f;
        float lt = (key(VirtualKey::V) || m_wheelDown > 0.0f) ? 1.0f : 0.0f;

        // Mouse: about 0.0025 radians per count, sent as a stick value that the game turns into the
        // same turn (sticks turn about 2 radians a second). Stretched past the stick dead zone so
        // small mouse moves still count.
        float mx = 0.0f, my = 0.0f;
        if (m_captured && dt > 0.0f)
        {
            const float radPerCount = 0.0025f, stickRate = 2.0f;
            auto stick = [&](float counts)
            {
                float v = counts * radPerCount / (dt * stickRate);
                if (v == 0.0f) return 0.0f;
                v = std::clamp(v, -6.0f, 6.0f);
                return (v < 0.0f ? -1.0f : 1.0f) * (std::fabs(v) * 0.85f + 0.15f);
            };
            mx = stick(m_dx);
            my = stick(-m_dy);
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

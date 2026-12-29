// XiRo: Lantern Over Victoria - keyboard and mouse, for playing on a Windows PC (an Xbox controller works there too).
// The keys and mouse are turned into a controller reading and mixed with the real controller, so the
// whole game (menus, story, fights, voice jobs) works the same way. Same keys as XiWorld, plus a few
// direct keys for Lantern's moves:
//
//   W A S D      left stick (walk, fly)            Mouse        right stick (look)
//   Space / left click   A (jump; twice: super jump; in flight: climb)
//   Q            B (dodge; in flight: dive)        E            X (Kinetic Tanto)
//   F            Y (fly / land)                    C            RB (kick, Overclock)
//   Z / right button     LB (Foresight)            V / wheel down       LT (Mirror Veil)
//   R / wheel up         RT (Shadowline)           Shift        left stick click (sprint, boost)
//   Arrow keys   D-pad                             B            D-pad up (dirt bike)
//   G            D-pad down (scan)                 Tab          View (first / third person)
//   Enter or P   Menu (pause)                      T / middle button    right stick click
//   H            VR headset on / off (PC, 1.8)  Home         recenter the headset (or Left arrow / D-pad left)
//   Click the window to capture the mouse, Esc or Alt to let it go. F11 or Alt+Enter: full screen.
#pragma once

namespace Lantern
{
    bool IsXboxConsole();

    class KeyboardMouse
    {
    public:
        void Attach(winrt::Windows::UI::Core::CoreWindow const& window);
        // Adds the keys and mouse to a controller reading. True once the keyboard or mouse has been used.
        // lookX / lookY: how fast a full stick turns the view (radians a second), so the mouse turns 1:1.
        bool Merge(winrt::Windows::Gaming::Input::GamepadReading& r, float dt, float lookX, float lookY);
        bool Used() const { return m_used; }
        bool Captured() const { return m_captured; }
        void Release();
        // PC headset keys (1.8): true once per press.
        bool TakeHeadsetKey() { bool b = m_headsetKey; m_headsetKey = false; return b; }
        bool TakeRecenterKey() { bool b = m_recenterKey; m_recenterKey = false; return b; }

    private:
        bool Down(winrt::Windows::System::VirtualKey key) const;
        void OnButtons(winrt::Windows::UI::Input::PointerPoint const& pt);
        void Capture();

        winrt::Windows::UI::Core::CoreWindow m_window{ nullptr };
        winrt::Windows::UI::Core::CoreCursor m_arrow{ nullptr };
        bool m_used = false, m_captured = false, m_ignoreLeft = false;
        bool m_left = false, m_right = false, m_middle = false;
        float m_dx = 0.0f, m_dy = 0.0f;
        float m_wheelUp = 0.0f, m_wheelDown = 0.0f;
        bool m_prevF11 = false, m_prevEnter = false, m_prevAlt = false;
        bool m_prevH = false, m_prevHome = false, m_headsetKey = false, m_recenterKey = false;
    };
}

// XiRo: Sentinel - keyboard and mouse, for playing on a Windows PC (an Xbox controller works there too).
// The keys and mouse are turned into a controller reading and mixed with the real controller, so the
// whole game (menus, missions, fights, voice) works the same way. Shooter keys:
//
//   W A S D      left stick (walk, fly)            Mouse        right stick (look)
//   Left click   RT (fire)                         Right click / V      LT (aim down the sights)
//   Space        A (jump; twice: super jump)       Q            B (dodge; in flight: dive)
//   E            X (sword)                         F            Y (fly / land)
//   Z            LB (throw a ninja star)           C            RB (next weapon)
//   1 2 3 4      blaster, rifle, sword, stars      Wheel        next / previous weapon
//   R            D-pad right (reload)              G            D-pad down (visor pulse)
//   B / Up       D-pad up (dirt bike)              Shift        left stick click (sprint, boost)
//   Tab          View (first / third person)       Enter or P   Menu (pause)
//   H            VR headset on / off (PC)          Home         recenter the headset (or Left arrow)
//   Click the window to capture the mouse, Esc or Alt to let it go. F11 or Alt+Enter: full screen.
#pragma once

namespace Sentinel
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
        // Weapon keys: 1-4 pick a weapon, 5 the next one (wheel down), 6 the previous one (wheel up); 0 none.
        int TakeWeaponKey() { int k = m_weaponKey; m_weaponKey = 0; return k; }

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
        bool m_prevNumber[4]{};
        int m_weaponKey = 0;
    };
}

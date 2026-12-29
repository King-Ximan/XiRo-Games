// XiWorld - keyboard and mouse, for playing on a Windows PC (an Xbox controller works there too).
// The keys and mouse are turned into a controller reading and mixed with the real controller,
// so every mode (Xi World, the quests, the Gamebar) works the same way.
//
//   W A S D      left stick (walk)                               Mouse       right stick (look)
//   Space / left click   A        Q            B                E           X
//   F            Y                Z / right button  LB          C           RB
//   R            RT               V            LT               Wheel       RT / LT nudges
//   Arrow keys   D-pad            Tab          View             Enter       Menu
//   Shift        left stick click T / middle button  right stick click
//   Click the window to capture the mouse, Esc or Alt to let it go. F11 or Alt+Enter: full screen.
//   Home: re-centre the VR headset.  F2: your profile (Muse name and avatar, 1.39).  J: quests (1.41).  F4: multiplayer (1.42).
//   Delete removes what XiRo holds or has selected, Ctrl+Z brings it back, 1-3 answer the Lore Quiz.
#pragma once

#include <vector>

namespace XiWorld
{
    bool IsXboxConsole();

    enum KeyShortcut : int { KeyUndo, Key1, Key2, Key3, KeyDelete, KeyProfile, KeyQuests, KeyMultiplayer };

    class KeyboardMouse
    {
    public:
#ifdef XI_DESKTOP
        // Windows PC desktop build (XiWorld.exe): the window's messages come here (AppDesktop.cpp).
        void Attach(HWND window);
        bool OnMessage(UINT msg, WPARAM wp, LPARAM lp);   // true when the message was used
#else
        void Attach(winrt::Windows::UI::Core::CoreWindow const& window);
        // 1.32: on the XAML base the game's panel also reports the mouse buttons and wheel.
        void AttachPanel(winrt::Windows::UI::Xaml::UIElement const& panel);
#endif
        // Adds the keys and mouse to a controller reading. True once the keyboard or mouse has been used.
        bool Merge(winrt::Windows::Gaming::Input::GamepadReading& r, float dt);
        bool Used() const { return m_used; }
        bool Captured() const { return m_captured; }
        void Release();
        bool TakeRecenter() { bool v = m_recenter; m_recenter = false; return v; }   // Home: re-centre the VR headset
        // Typing (1.27): while on, keys type characters instead of acting as the controller.
        void SetTyping(bool on) { m_typing = on; }
        void SetPointerFree(bool on) { m_pointerFree = on; if (on && m_captured) Release(); }   // the browser's pointer
        std::vector<wchar_t> TakeChars() { std::vector<wchar_t> v; v.swap(m_chars); return v; }
        std::vector<int> TakeShortcuts() { std::vector<int> v; v.swap(m_shortcuts); return v; }

        bool KeyHeld(winrt::Windows::System::VirtualKey key) const { return !m_typing && Down(key); }   // 1.42: push-to-talk

    private:
        bool Down(winrt::Windows::System::VirtualKey key) const;
        void OnWheel(int delta);
        void Capture();
#ifdef XI_DESKTOP
        void OnButtons(bool left, bool right, bool middle);
        void OnKey(winrt::Windows::System::VirtualKey k);
        void Clip();
        HWND m_window = nullptr;
#else
        void OnButtons(winrt::Windows::UI::Input::PointerPoint const& pt);

        winrt::Windows::UI::Core::CoreWindow m_window{ nullptr };
        winrt::Windows::UI::Core::CoreCursor m_arrow{ nullptr };
#endif
        bool m_used = false, m_captured = false, m_ignoreLeft = false;
        bool m_left = false, m_right = false, m_middle = false;
        float m_dx = 0.0f, m_dy = 0.0f;
        float m_wheelUp = 0.0f, m_wheelDown = 0.0f;
        bool m_typing = false, m_pointerFree = false;
        std::vector<wchar_t> m_chars;
        std::vector<int> m_shortcuts;
        bool m_prevF11 = false, m_prevEnter = false, m_prevAlt = false, m_prevHome = false, m_recenter = false;
    };
}

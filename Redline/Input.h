// XiRo: Redline - driving controls from a racing wheel, pedals and shifter, a controller, or the
// keyboard, plus force feedback and menu navigation.
//
// Racing wheels (Windows.Gaming.Input.RacingWheel) work on Xbox and on a PC: wheel, throttle,
// brake, clutch, handbrake, paddles, an H-pattern shifter, and force feedback through the wheel's
// motor. On a PC, a wheel or pedal set that Windows only sees as a plain game controller can be
// set up once in Settings > Wheel setup (turn the wheel, press each pedal, pick the paddles).
//
// Controller:  left stick steer, RT throttle, LT brake, A handbrake, RB / LB shift up / down,
//              Y camera, B look back, X back on the track, Menu pause.
// Wheel:       paddles or shifter for gears; buttons 1 camera, 2 look back, 3 back on the track,
//              4 handbrake (when the wheel has no handbrake lever).
// Keyboard:    arrows or WASD drive, Space handbrake, E / Q (or Shift / Ctrl) shift up / down,
//              C camera, B look back, R back on the track, Esc or P pause, H headset, Home recenter.
#pragma once

namespace Redline
{
    bool IsXboxConsole();

    enum class InputSource { Keyboard = 0, Controller, Wheel, PlainWheel };

    struct DriveControls
    {
        float steer = 0.0f, throttle = 0.0f, brake = 0.0f, clutch = 0.0f, handbrake = 0.0f;
        bool shiftUp = false, shiftDown = false;
        int hGear = -100;               // H-pattern shifter position, or -100
        bool camera = false, lookBack = false, pause = false, reset = false;
        bool headset = false, recenter = false;
        InputSource source = InputSource::Keyboard;
    };

    struct MenuControls
    {
        bool up = false, down = false, left = false, right = false, accept = false, back = false, menu = false;
    };

    // A wheel or pedals that Windows sees only as a plain game controller, set up by the player.
    struct PlainWheelSetup
    {
        bool valid = false;
        int steerAxis = 0, throttleAxis = 1, brakeAxis = 2, clutchAxis = -1;
        float steerMin = 0.0f, steerMax = 1.0f;
        float throttleRest = 0.0f, throttleFull = 1.0f;
        float brakeRest = 0.0f, brakeFull = 1.0f;
        float clutchRest = 0.0f, clutchFull = 1.0f;
        int upButton = -1, downButton = -1;
    };

    class Input
    {
    public:
        void Attach(winrt::Windows::UI::Core::CoreWindow const& window);
        void Update(float dt);
        DriveControls const& Drive() const { return m_drive; }
        MenuControls const& Menu() const { return m_menu; }
        InputSource Source() const { return m_drive.source; }
        bool HasWheel() const { return m_wheel != nullptr; }
        bool HasPlainWheel() const { return m_raw != nullptr; }
        bool HasController() const { return m_pad != nullptr; }
        bool HasForceFeedback() const { return m_effectReady.load(); }
        std::wstring DeviceText() const;            // for the settings screen
        bool KeyboardUsed() const { return m_keyboardUsed; }

        // Force feedback: force -1..1 (wheel torque), rumble 0..1 (kerbs, impacts) for controllers too.
        void SetFeedback(float force, float rumble, float dt);
        void StopFeedback();

        // Settings
        float ffbStrength = 0.7f;
        bool ffbInvert = false;
        float padSensitivity = 1.0f;
        PlainWheelSetup plain;

        // The set-up steps for a plain wheel (Settings > Wheel setup).
        void StartSetup();
        void CancelSetup() { m_setupStep = -1; }
        bool SetupActive() const { return m_setupStep >= 0; }
        int SetupStep() const { return m_setupStep; }
        const wchar_t* SetupText() const;
        // Called each frame while set-up is active, with the menu's accept / back.
        void UpdateSetup(bool accept, bool back);

    private:
        void PollKeyboard(float dt);
        void PollController(float dt);
        void PollWheel(float dt);
        void PollPlainWheel(float dt);
        void PollMenu(float dt);
        bool Key(winrt::Windows::System::VirtualKey key) const;
        bool ReadPlain(std::vector<double>& axes, std::vector<bool>& buttons);
        void LoadEffect();

        winrt::Windows::UI::Core::CoreWindow m_window{ nullptr };
        winrt::Windows::Gaming::Input::Gamepad m_pad{ nullptr };
        winrt::Windows::Gaming::Input::RacingWheel m_wheel{ nullptr };
        winrt::Windows::Gaming::Input::RawGameController m_raw{ nullptr };
        winrt::Windows::Gaming::Input::ForceFeedback::ConstantForceEffect m_effect{ nullptr };
        std::atomic<bool> m_effectReady{ false };
        bool m_effectStarted = false;
        float m_lastForce = 0.0f;
        float m_forceTimer = 0.0f;
        float m_rumble = 0.0f;
        float m_listTimer = 0.0f;

        DriveControls m_drive;
        MenuControls m_menu;
        bool m_keyboardUsed = false;
        float m_keySteer = 0.0f;
        float m_activity[4]{};             // how recently each source was used

        // Edge detection.
        winrt::Windows::Gaming::Input::GamepadButtons m_prevPad{};
        winrt::Windows::Gaming::Input::RacingWheelButtons m_prevWheel{};
        std::vector<bool> m_prevRawButtons;
        bool m_prevKeys[16]{};
        winrt::Windows::Gaming::Input::RequiredUINavigationButtons m_prevNav{};
        float m_repeat = 0.0f;
        int m_repeatDir = 0;

        // Plain wheel set-up.
        int m_setupStep = -1;
        std::vector<double> m_setupStart, m_setupMin, m_setupMax;
        PlainWheelSetup m_setup;
    };
}

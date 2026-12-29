// XiWorld - Display settings. XiWorld always starts full screen (Mono). 3D split-screen output is
// turned on here only, with a short setup: pick 3D glasses or a 3D TV, then the frame layout
// that device takes (side-by-side or top/bottom). The highlighted layout shows live, so you can
// check it through the glasses or on the TV before you confirm it. Nothing is saved: the next
// launch is full screen again.
// Open it from the Gamebar (hold View), with X in the game, or say
// "settings" or "3D view".
#include "pch.h"
#include "Renderer.h"

using namespace winrt;
using namespace winrt::Windows::Gaming::Input;

namespace
{
    bool Has(GamepadButtons state, GamepadButtons button) { return (state & button) == button; }

    const wchar_t* DeviceNames[3] = { L"Full screen (no 3D)", L"3D glasses", L"3D TV" };
    const wchar_t* DeviceBlurbs[3] = {
        L"One picture, the whole screen. Best for playing on a normal TV and for streaming.",
        L"XR and 3D display glasses: each eye gets its own picture.",
        L"A 3D TV with its 3D mode turned on. Use the TV's own 3D glasses." };
}

namespace XiWorld
{
    const wchar_t* Renderer::DisplayName() const
    {
        if (m_mode == StereoMode::Mono) return L"Full screen";
        bool sbs = m_mode == StereoMode::SideBySide;
        if (m_display == 2) return sbs ? L"3D TV · side-by-side" : L"3D TV · top/bottom";
        return sbs ? L"3D glasses · side-by-side" : L"3D glasses · top/bottom";
    }

    void Renderer::OpenSettings()
    {
        if (m_gamebar) m_gamebar = false;
        m_settings = true;
        m_settingsStep = 0;
        m_settingsSel = m_mode == StereoMode::Mono ? 0 : (m_display == 2 ? 2 : 1);
        m_settingsPrevMode = m_mode;
        m_audio.Play(Sound::Pickup, 0.6f);
    }

    void Renderer::CloseSettings(bool keep)
    {
        if (!keep) m_mode = m_settingsPrevMode;   // backing out undoes the live preview
        m_settings = false;
        m_audio.Play(Sound::SwordOff, 0.4f);
    }

    void Renderer::UpdateSettings(GamepadReading const& r, GamepadButtons previous)
    {
        auto pressed = [&](GamepadButtons b) { return Has(r.Buttons, b) && !Has(previous, b); };
        bool up = pressed(GamepadButtons::DPadUp) || (r.LeftThumbstickY > 0.6 && m_prevStickY <= 0.6);
        bool down = pressed(GamepadButtons::DPadDown) || (r.LeftThumbstickY < -0.6 && m_prevStickY >= -0.6);
        m_prevStickY = r.LeftThumbstickY;
        int count = m_settingsStep == 0 ? 3 : 2;
        if (up) { m_settingsSel = (m_settingsSel + count - 1) % count; m_audio.Play(Sound::Land, 0.3f); }
        if (down) { m_settingsSel = (m_settingsSel + 1) % count; m_audio.Play(Sound::Land, 0.3f); }

        if (m_settingsStep == 1)
        {
            // Show the highlighted layout right away, so you can judge it on your screen.
            m_mode = m_settingsSel == 0 ? StereoMode::SideBySide : StereoMode::TopBottom;
        }

        if (pressed(GamepadButtons::A))
        {
            if (m_settingsStep == 0)
            {
                if (m_settingsSel == 0)
                {
                    m_mode = StereoMode::Mono;
                    CloseSettings(true);
                    Say(L"Full screen.");
                }
                else
                {
                    m_display = m_settingsSel;
                    m_settingsStep = 1;
                    m_settingsSel = m_settingsPrevMode == StereoMode::TopBottom ? 1 : 0;
                    m_audio.Play(Sound::Land, 0.4f);
                }
            }
            else
            {
                CloseSettings(true);
                Say(m_display == 2 ? L"3D on for your TV. Hold X and use the D-pad to tune the depth."
                                   : L"3D on for your glasses. Hold X and use the D-pad to tune the depth.");
            }
        }
        if (pressed(GamepadButtons::B))
        {
            if (m_settingsStep == 1) { m_settingsStep = 0; m_settingsSel = m_display; m_mode = m_settingsPrevMode; }
            else CloseSettings(false);
        }
        if (pressed(GamepadButtons::Menu)) CloseSettings(false);
    }

    void Renderer::DrawSettingsPanel()
    {
        float w = static_cast<float>(m_width);
        float h = static_cast<float>(m_height);
        float pw = 760.0f, ph = 560.0f;
        float x = (w - pw) * 0.5f, y = (h - ph) * 0.5f;

        D2D1_ROUNDED_RECT panel = D2D1::RoundedRect(D2D1::RectF(x, y, x + pw, y + ph), 16.0f, 16.0f);
        m_d2dContext->FillRoundedRectangle(panel, m_panelBrush.get());
        m_d2dContext->DrawRoundedRectangle(panel, m_accentBrush.get(), 2.0f);

        const wchar_t* title = m_settingsStep == 0 ? L"Display settings" : (m_display == 2 ? L"3D TV setup" : L"3D glasses setup");
        m_d2dContext->DrawText(title, static_cast<UINT32>(wcslen(title)), m_titleFormat.get(),
            D2D1::RectF(x + 28, y + 16, x + pw - 28, y + 62), m_accentBrush.get());
        const wchar_t* question = m_settingsStep == 0 ? L"What are you watching on?"
            : L"Which picture looks right? The highlighted one is showing now.";
        m_d2dContext->DrawText(question, static_cast<UINT32>(wcslen(question)), m_textFormat.get(),
            D2D1::RectF(x + 28, y + 66, x + pw - 28, y + 100), m_textBrush.get());

        auto row = [&](int i, const wchar_t* name, const wchar_t* blurb)
        {
            float ry = y + 112.0f + i * 118.0f;
            if (HudHover(D2D1::RectF(x + 20, ry, x + pw - 20, ry + 106))) m_settingsSel = i;   // a VR hand's pointer picks the row (1.37)
            bool sel = i == m_settingsSel;
            D2D1_ROUNDED_RECT box = D2D1::RoundedRect(D2D1::RectF(x + 20, ry, x + pw - 20, ry + 106), 10.0f, 10.0f);
            if (sel) m_d2dContext->DrawRoundedRectangle(box, m_accentBrush.get(), 3.0f);
            m_d2dContext->DrawText(name, static_cast<UINT32>(wcslen(name)), m_textFormat.get(),
                D2D1::RectF(x + 40, ry + 12, x + pw - 40, ry + 44), sel ? m_accentBrush.get() : m_textBrush.get());
            m_d2dContext->DrawText(blurb, static_cast<UINT32>(wcslen(blurb)), m_textFormat.get(),
                D2D1::RectF(x + 40, ry + 44, x + pw - 40, ry + 102), m_textBrush.get());
        };

        if (m_settingsStep == 0)
        {
            for (int i = 0; i < 3; ++i) row(i, DeviceNames[i], DeviceBlurbs[i]);
        }
        else if (m_display == 2)
        {
            row(0, L"Side-by-side", L"Set the TV's 3D mode to Side-by-Side (SBS). Most 3D TVs use this.");
            row(1, L"Top / bottom", L"Set the TV's 3D mode to Top-and-Bottom (TAB, Over/Under).");
        }
        else
        {
            row(0, L"Side-by-side", L"Most XR and 3D display glasses. Pick this if you aren't sure.");
            row(1, L"Top / bottom", L"For glasses set to over/under 3D.");
        }

        const wchar_t* footer = m_settingsStep == 0 ? L"A choose   B close   ↑↓ move   XiWorld always starts full screen"
                                                    : L"A use this   B back   ↑↓ try the other";
        m_d2dContext->DrawText(footer, static_cast<UINT32>(wcslen(footer)), m_textFormat.get(),
            D2D1::RectF(x + 28, y + ph - 56, x + pw - 28, y + ph - 10), m_textBrush.get());
    }
}

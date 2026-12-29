// XiWorld - Gamebar: an in-app panel that lists the XiRo games and launches them.
// Hold View to open it (a tap still hides the readout). Each game is its own package
// with its own tile; the Gamebar opens it through its protocol (xiro-lantern:).
// The Xbox Game Bar from Windows does not run on the console, so this one lives in XiWorld.
#include "pch.h"
#include "Renderer.h"

using namespace winrt;
using namespace winrt::Windows::Foundation;
using namespace winrt::Windows::Gaming::Input;
using namespace winrt::Windows::System;

namespace
{
    struct GameEntry
    {
        const wchar_t* name;
        const wchar_t* blurb;
        const wchar_t* uri;      // null: this app
        bool settings = false;   // opens Display settings
        bool browser = false;    // opens the web browser (1.32)
        bool reset = false;      // asks to reset Xi World (1.34)
        bool quests = false;     // opens the quest list (1.41)
        bool theatre = false;    // opens the theatre (1.41.4)
        bool multiplayer = false;   // opens Multiplayer (1.42)
    };

    // Lantern, Redline and Sentinel are games of their own: each installs with its own tile and opens
    // here through its own link.
    const GameEntry Games[] =
    {
        { L"Xi World", L"The holographic street, XiRo and the city.", nullptr },
        { L"Quests", L"Nine quests as yourself: emblems, riddles, courier, guardian, treasure, quiz, fishing, relics, gauntlet.", nullptr, false, false, false, true },
        { L"Theatre", L"Your videos on an extra-large screen wall, or all around you (180 and 360). Say \"theater\".", nullptr, false, false, false, false, true },
        { L"Multiplayer", L"Play with everyone in the main world or friends in a private room: see each other move, wave, talk and watch the Theatre in sync.", nullptr, false, false, false, false, false, true },
        { L"XiRo: Lantern Over Victoria", L"First-person story. Hong Kong, 2187, inside the holographic Command Table.", L"xiro-lantern:" },
        { L"XiRo: Redline", L"Racing: bike, street car or hover racer on three tracks.", L"xiro-redline:" },
        { L"XiRo: Sentinel", L"First-person shooter: XiRo guards Xi World at night.", L"xiro-sentinel:" },
        { L"Web browser", L"YouTube and the web, floating over the game. Say \"browser\" or \"YouTube\".", nullptr, false, true },
        { L"Reset XiWorld", L"A fresh start for Xi World. Asks first; your files stay.", nullptr, false, false, true },
        { L"Display settings", L"Full screen, or set up 3D for 3D glasses or a 3D TV.", nullptr, true },
    };
    constexpr int GameCount = static_cast<int>(sizeof(Games) / sizeof(Games[0]));

    bool Has(GamepadButtons state, GamepadButtons button) { return (state & button) == button; }
}

namespace XiWorld
{
    void Renderer::OpenGamebar()
    {
        XiCrash::Event("Gamebar opened.");
        m_gamebar = true;
        m_gamebarSel = GameCount > 1 ? 1 : 0;
        m_gamebarStatus = L"";
        m_audio.Play(Sound::Pickup, 0.6f);
        CheckGamebarInstalled();
    }

    void Renderer::CloseGamebar()
    {
        m_gamebar = false;
        m_audio.Play(Sound::SwordOff, 0.4f);
    }

    winrt::fire_and_forget Renderer::CheckGamebarInstalled()
    {
        for (int i = 0; i < GameCount && i < 12; ++i)
        {
            m_gamebarInstalled[i] = Games[i].uri == nullptr ? 1 : 0;
            if (!Games[i].uri) continue;
            try
            {
                auto status = co_await Launcher::QueryUriSupportAsync(Uri(Games[i].uri), LaunchQuerySupportType::Uri);
                m_gamebarInstalled[i] = status == LaunchQuerySupportStatus::Available ? 1 : 2;
            }
            catch (...)
            {
                m_gamebarInstalled[i] = 0;   // unknown: try launching anyway
            }
        }
    }

    winrt::fire_and_forget Renderer::LaunchGamebarEntry(int index)
    {
        if (index < 0 || index >= GameCount) co_return;
        XiCrash::Event("Gamebar: entry %d chosen.", index);
        if (Games[index].settings) { OpenSettings(); co_return; }
        if (Games[index].quests) { CloseGamebar(); OpenQuestPanel(); co_return; }
        if (Games[index].theatre) { CloseGamebar(); OpenTheater(); co_return; }
        if (Games[index].multiplayer) { CloseGamebar(); OpenMpPanel(); co_return; }
        if (Games[index].browser) { CloseGamebar(); OpenBrowser(L""); co_return; }
        if (Games[index].reset) { AskResetWorld(); co_return; }
        if (!Games[index].uri) { CloseGamebar(); co_return; }
        m_gamebarStatus = L"Opening…";
        try
        {
            bool ok = co_await Launcher::LaunchUriAsync(Uri(Games[index].uri));
#ifdef XI_STORE
            // Microsoft Store build: the other XiRo games aren't on this PC yet, and Device Portal is Xbox-only.
            m_gamebarStatus = ok ? L"Opening…" : L"Not installed on this PC yet.";
#else
            m_gamebarStatus = ok ? L"Opening…" : L"Not installed yet: add its .msix in Device Portal, then try again.";
#endif
            if (ok) m_gamebar = false;
        }
        catch (...)
        {
            m_gamebarStatus = L"This console would not open it. Start it from its own tile.";
        }
    }

    void Renderer::UpdateGamebar(GamepadReading const& r, GamepadButtons previous)
    {
        auto pressed = [&](GamepadButtons b) { return Has(r.Buttons, b) && !Has(previous, b); };
        if (m_viewBlock && !Has(r.Buttons, GamepadButtons::View)) m_viewBlock = false;
        bool up = pressed(GamepadButtons::DPadUp) || (r.LeftThumbstickY > 0.6 && m_prevStickY <= 0.6);
        bool down = pressed(GamepadButtons::DPadDown) || (r.LeftThumbstickY < -0.6 && m_prevStickY >= -0.6);
        m_prevStickY = r.LeftThumbstickY;
        if (up) { m_gamebarSel = (m_gamebarSel + GameCount - 1) % GameCount; m_audio.Play(Sound::Land, 0.3f); }
        if (down) { m_gamebarSel = (m_gamebarSel + 1) % GameCount; m_audio.Play(Sound::Land, 0.3f); }
        if (pressed(GamepadButtons::A)) LaunchGamebarEntry(m_gamebarSel);
        if (pressed(GamepadButtons::B) || (pressed(GamepadButtons::View) && !m_viewBlock)) CloseGamebar();
    }

    void Renderer::DrawGamebarPanel()
    {
        float w = static_cast<float>(m_width);
        float h = static_cast<float>(m_height);
        // Rows shrink on a short screen (a 720p window) so all eight entries fit; the blurbs go when there's no room.
#ifdef XI_DESKTOP
        // 1.41.3 (King Ximan): no "Gamebar" heading or footer; each entry shows its name, and its description
        // only while it is selected (hover).
        const bool clean = true;
        float rowH = std::clamp((h * 0.9f - 40.0f) / static_cast<float>(GameCount + 1), 44.0f, 64.0f);
        float pw = 620.0f, ph = 28.0f + GameCount * rowH + rowH;   // one row's room for the selected entry's description
        const float top = 14.0f;
#else
        const bool clean = false;
        float rowH = std::clamp((h * 0.9f - 150.0f) / static_cast<float>(GameCount), 44.0f, 100.0f);
        float pw = 620.0f, ph = 150.0f + GameCount * rowH;
        const float top = 74.0f;
#endif
        float x = w - pw - w * 0.05f, y = std::max(8.0f, std::min(h * 0.06f, h - ph - 8.0f));

        D2D1_ROUNDED_RECT panel = D2D1::RoundedRect(D2D1::RectF(x, y, x + pw, y + ph), 16.0f, 16.0f);
        m_d2dContext->FillRoundedRectangle(panel, m_panelBrush.get());
        if (!clean)
        {
            m_d2dContext->DrawRoundedRectangle(panel, m_accentBrush.get(), 2.0f);
            const wchar_t* title = L"Gamebar";
            m_d2dContext->DrawText(title, static_cast<UINT32>(wcslen(title)), m_titleFormat.get(),
                D2D1::RectF(x + 24, y + 14, x + pw - 24, y + 60), m_accentBrush.get());
        }

        for (int i = 0; i < GameCount; ++i)
        {
            float ey = y + top + i * rowH;
            if (HudHover(D2D1::RectF(x + 16, ey, x + pw - 16, ey + rowH - 8.0f))) m_gamebarSel = i;   // a VR hand's pointer picks the row (1.37)
            bool sel = i == m_gamebarSel;
            D2D1_ROUNDED_RECT row = D2D1::RoundedRect(D2D1::RectF(x + 16, ey, x + pw - 16, ey + rowH - 8.0f), 10.0f, 10.0f);
            if (sel) m_d2dContext->DrawRoundedRectangle(row, m_accentBrush.get(), 3.0f);
            m_d2dContext->DrawText(Games[i].name, static_cast<UINT32>(wcslen(Games[i].name)), m_textFormat.get(),
                D2D1::RectF(x + 34, ey + 8, x + pw - 34, ey + 40), sel ? m_accentBrush.get() : m_textBrush.get());
            if (!clean && rowH >= 84.0f)
                m_d2dContext->DrawText(Games[i].blurb, static_cast<UINT32>(wcslen(Games[i].blurb)), m_textFormat.get(),
                    D2D1::RectF(x + 34, ey + 40, x + pw - 34, ey + 90), m_textBrush.get());
            if (Games[i].uri && i < 12 && m_gamebarInstalled[i] == 2)
            {
                const wchar_t* tag = L"not installed";
                m_d2dContext->DrawText(tag, static_cast<UINT32>(wcslen(tag)), m_textFormat.get(),
                    D2D1::RectF(x + pw - 190, ey + 12, x + pw - 30, ey + 44), m_accentBrush.get());
            }
        }

        if (clean)
        {
            // The selected entry's description (or a launch message) in the last row.
            std::wstring note = !m_gamebarStatus.empty() ? m_gamebarStatus
                : (m_gamebarSel >= 0 && m_gamebarSel < GameCount ? std::wstring(Games[m_gamebarSel].blurb) : std::wstring());
            m_d2dContext->DrawText(note.c_str(), static_cast<UINT32>(note.size()), m_textFormat.get(),
                D2D1::RectF(x + 34, y + top + GameCount * rowH, x + pw - 34, y + ph - 6), m_textBrush.get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
            return;
        }
        std::wstring footer = m_xr.Running() ? L"Point and pull the trigger   B close" : L"A open   B close   ↑↓ choose";
        if (!m_gamebarStatus.empty()) footer = m_gamebarStatus;
        m_d2dContext->DrawText(footer.c_str(), static_cast<UINT32>(footer.size()), m_textFormat.get(),
            D2D1::RectF(x + 24, y + ph - 64, x + pw - 24, y + ph - 8), m_textBrush.get());
    }
}

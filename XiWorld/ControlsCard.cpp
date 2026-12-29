// © 2026 King Ximan. All rights reserved.
// XiWorld 1.41.3 - the controls card: one simple menu with fewer, clearer buttons (King Ximan, Dec 29).
//
// On the PC build the screen starts clean: no titles or headers, only the aiming circle. H (or T) on the
// keyboard, or a click of the right stick on a gamepad, opens this card. Each row is one thing to do, with
// its keyboard key and its gamepad button. D-pad / arrow keys choose a row, A / Space uses it, B / Q closes.
// The Voice row is the gamepad's way to turn voice commands on or off (F3 on the keyboard). "All controls"
// shows the full list of keys and buttons. Nothing here is saved.
#include "pch.h"
#include "Renderer.h"

using namespace winrt;
using namespace winrt::Windows::Gaming::Input;

namespace
{
    bool Has(GamepadButtons state, GamepadButtons button) { return (state & button) == button; }

    enum CardRow { RowMove, RowJump, RowCrouch, RowUse, RowThrow, RowQuests, RowGamebar, RowMultiplayer, RowVoice, RowFullScreen, RowAll, RowCount };

    struct CardEntry { const wchar_t* label; const wchar_t* key; const wchar_t* pad; };
    const CardEntry Entries[RowCount] =
    {
        { L"Move and look",        L"W A S D + mouse", L"Left / right stick" },
        { L"Jump",                 L"Space",           L"A" },
        { L"Crouch",               L"Q",               L"B" },
        { L"Use, pick up, drop",   L"\u2191",          L"D-pad \u2191" },
        { L"Throw",                L"\u2193",          L"D-pad \u2193" },
        { L"Quests",               L"J",               L"A on this row" },
        { L"Gamebar",              L"Hold Tab",        L"Hold View" },
        { L"Multiplayer",          L"F4",              L"A on this row" },
        { L"Voice commands",       L"F3",              L"A on this row" },
        { L"Full screen",          L"F11",             L"A on this row" },
        { L"All controls",         L"",                L"" },
    };
}

namespace XiWorld
{
    void Renderer::OpenControlsCard()
    {
        if (m_controlsCard) return;
        m_controlsCard = true;
        m_controlsAll = false;
        m_controlsSel = 0;
        XiCrash::Event("Controls card opened.");
        m_audio.Play(Sound::Pickup, 0.5f);
    }

    void Renderer::CloseControlsCard()
    {
        if (!m_controlsCard) return;
        m_controlsCard = false;
        m_controlsAll = false;
        m_audio.Play(Sound::SwordOff, 0.4f);
    }

    void Renderer::UpdateControlsCard(GamepadReading const& r, GamepadButtons previous)
    {
        auto pressed = [&](GamepadButtons b) { return Has(r.Buttons, b) && !Has(previous, b); };
        if (pressed(GamepadButtons::B) || pressed(GamepadButtons::RightThumbstick)) { if (m_controlsAll) m_controlsAll = false; else CloseControlsCard(); return; }
        if (m_controlsAll) { if (pressed(GamepadButtons::A)) m_controlsAll = false; return; }
        bool up = pressed(GamepadButtons::DPadUp) || (r.LeftThumbstickY > 0.6 && m_prevStickY <= 0.6);
        bool down = pressed(GamepadButtons::DPadDown) || (r.LeftThumbstickY < -0.6 && m_prevStickY >= -0.6);
        m_prevStickY = r.LeftThumbstickY;
        if (up) { m_controlsSel = (m_controlsSel + RowCount - 1) % RowCount; m_audio.Play(Sound::Land, 0.3f); }
        if (down) { m_controlsSel = (m_controlsSel + 1) % RowCount; m_audio.Play(Sound::Land, 0.3f); }
        if (!pressed(GamepadButtons::A)) return;
        switch (m_controlsSel)
        {
        case RowQuests:  CloseControlsCard(); OpenQuestPanel(); break;
        case RowGamebar: CloseControlsCard(); OpenGamebar(); break;
        case RowMultiplayer: CloseControlsCard(); OpenMpPanel(); break;   // 1.42
        case RowVoice:   SetVoiceControl(!m_voice.Wanted()); break;   // the player's own choice; never turned on by itself
#ifdef XI_DESKTOP
        case RowFullScreen: ToggleFullScreen(); break;
#endif
        case RowAll:     m_controlsAll = true; break;
        default: break;
        }
    }

    // A small "H: controls" note for the first seconds after a start, so a clean screen still says where the controls are.
    void Renderer::DrawStartHint()
    {
        if (m_controlsCard || m_startHintUntil == 0 || GetTickCount64() > m_startHintUntil) return;
        float w = static_cast<float>(m_width), h = static_cast<float>(m_height);
        const wchar_t* text = m_hasController && !m_keysOnly ? L"Right stick click: controls" : L"H: controls";
        float bw = 30.0f + 11.0f * static_cast<float>(wcslen(text)), bh = 40.0f;
        float bx = (w - bw) * 0.5f, by = h * 0.90f;
        m_d2dContext->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(bx, by, bx + bw, by + bh), 10.0f, 10.0f), m_panelBrush.get());
        m_textFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        m_d2dContext->DrawText(text, static_cast<UINT32>(wcslen(text)), m_textFormat.get(),
            D2D1::RectF(bx, by + 8, bx + bw, by + bh), m_textBrush.get());
        m_textFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
    }

    void Renderer::DrawControlsCard()
    {
        float w = static_cast<float>(m_width), h = static_cast<float>(m_height);
        if (m_controlsAll)
        {
            // The full list, for players who want every key (the old readout's controls).
            const wchar_t* all =
                L"Keyboard and mouse\n"
                L"W A S D walk   Mouse look   Space jump   Q crouch   Shift sprint\n"
                L"Z / C swing arms   R / V kick   F fly (hold: sword)   E display\n"
                L"\u2192 ninja star   \u2191 pick up / drop / use   \u2193 throw   Del delete held   Ctrl+Z undo\n"
                L"Tab 1st / 3rd person   Hold Tab Gamebar   Enter reset Xi World\n"
                L"J quests   F2 profile   F3 voice on / off   F4 multiplayer   F11 full screen   Esc free the mouse\n\n"
                L"Gamepad\n"
                L"A jump   B crouch   LB / RB swing arms   LT / RT kick   Y sword   X display\n"
                L"D-pad \u2192 ninja star   \u2191 pick up / drop / use   \u2193 throw   \u2190\u2192 turn held\n"
                L"View 1st / 3rd person   Hold View Gamebar   Menu reset Xi World\n"
                L"Click L sprint   Click R this card (or delete held)   Hold X + D-pad depth / focus";
            float pw = std::min(980.0f, w - 40.0f), ph = std::min(h - 40.0f, 420.0f);
            float x = (w - pw) * 0.5f, y = (h - ph) * 0.5f;
            D2D1_ROUNDED_RECT panel = D2D1::RoundedRect(D2D1::RectF(x, y, x + pw, y + ph), 16.0f, 16.0f);
            m_d2dContext->FillRoundedRectangle(panel, m_panelBrush.get());
            m_d2dContext->DrawText(all, static_cast<UINT32>(wcslen(all)), m_textFormat.get(),
                D2D1::RectF(x + 28, y + 22, x + pw - 28, y + ph - 16), m_textBrush.get());
            return;
        }

        float rowH = std::clamp((h - 80.0f) / static_cast<float>(RowCount), 40.0f, 58.0f);
        float pw = std::min(760.0f, w - 40.0f), ph = 28.0f + RowCount * rowH;
        float x = (w - pw) * 0.5f, y = std::max(10.0f, (h - ph) * 0.5f);
        D2D1_ROUNDED_RECT panel = D2D1::RoundedRect(D2D1::RectF(x, y, x + pw, y + ph), 16.0f, 16.0f);
        m_d2dContext->FillRoundedRectangle(panel, m_panelBrush.get());
        for (int i = 0; i < RowCount; ++i)
        {
            float ry = y + 14.0f + i * rowH;
            D2D1_RECT_F rowRect = D2D1::RectF(x + 12, ry, x + pw - 12, ry + rowH - 6);
            if (HudHover(rowRect)) m_controlsSel = i;   // a VR hand's pointer picks the row
            bool sel = i == m_controlsSel;
            if (sel) m_d2dContext->DrawRoundedRectangle(D2D1::RoundedRect(rowRect, 10.0f, 10.0f), m_accentBrush.get(), 2.5f);
            std::wstring label = Entries[i].label;
            if (i == RowVoice) label += m_voice.Wanted() ? L": on" : L": off";
            m_d2dContext->DrawText(label.c_str(), static_cast<UINT32>(label.size()), m_textFormat.get(),
                D2D1::RectF(x + 30, ry + 9, x + pw * 0.46f, ry + rowH), sel ? m_accentBrush.get() : m_textBrush.get());
            m_d2dContext->DrawText(Entries[i].key, static_cast<UINT32>(wcslen(Entries[i].key)), m_textFormat.get(),
                D2D1::RectF(x + pw * 0.46f, ry + 9, x + pw * 0.72f, ry + rowH), m_textBrush.get());
            m_d2dContext->DrawText(Entries[i].pad, static_cast<UINT32>(wcslen(Entries[i].pad)), m_textFormat.get(),
                D2D1::RectF(x + pw * 0.72f, ry + 9, x + pw - 24, ry + rowH), m_textBrush.get());
        }
    }
}

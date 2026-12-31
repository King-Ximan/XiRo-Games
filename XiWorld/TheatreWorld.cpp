// © 2026 King Ximan. All rights reserved.
// XiWorld 1.41.4 - the theatre: a dark cinema hall with an extra-large screen wall (32 m across) in front
// of your seat. It plays the videos in the Videos folder (%LOCALAPPDATA%\XiWorld\Videos on a PC): flat,
// 3D side-by-side or top/bottom (one half to each eye in the 3D glasses and 3D TV modes), and 180 / 360
// videos all around you. Open it from the Gamebar (Theatre) or say "theater"; B, Menu or "close theater"
// leaves and puts you back in Xi World where you were.
//
// 1.43 (PC): View (Tab on a keyboard) turns the wall into a web browser and back. The small search and
// control bar under the wall (back, forward, reload, the search or address box, play / pause, back to the
// video) shows when the pointer moves or a button is pressed. Click the wall to click the page.
//
// Controls while it is open: A play / pause, LB / RB previous / next video, D-pad left / right 10 s back
// or on, up / down volume, Y next video format, X screen or all around, right stick looks around,
// click the right stick for Display settings.
#include "pch.h"
#include "Renderer.h"

using namespace DirectX;
using namespace winrt;
using namespace winrt::Windows::Gaming::Input;

namespace
{
    constexpr float ModeSolid = 0.0f;
    constexpr float ModeVideo = 5.0f;      // PixelShader.hlsl: video, one eye's part of a 3D frame
    constexpr float WallWidth = 32.0f;     // the extra-large screen wall
    constexpr float WallDistance = 22.0f;  // from your seat to the wall
    constexpr float SeatEye = 1.2f;        // eye height in the seat
    constexpr float WallBottom = 1.0f;     // the screen's lower edge above the floor

    bool Has(GamepadButtons state, GamepadButtons button) { return (state & button) == button; }
    float DeadZone(double v) { return std::fabs(v) < 0.2 ? 0.0f : static_cast<float>(v); }
}

namespace XiWorld
{
    void Renderer::OpenTheater()
    {
        XiCrash::Event("Theatre opened.");
        CancelTask();
        DismountBike();
        SetFlying(false);
        if (m_gamebar) CloseGamebar();
        if (m_cityMenu) CloseCityMenu();
        if (m_controlsCard) CloseControlsCard();
        if (m_questPanel) CloseQuestPanel();
        m_theaterYaw = 0.0f;
        m_theaterPitch = 0.06f;   // a little up, at the middle of the wall
        m_theater.Open();
        m_audio.Play(Sound::Pickup);
    }

    void Renderer::CloseTheater()
    {
        XiCrash::Event("Theatre closed.");
#ifdef XI_DESKTOP
        if (m_wallWebOn) m_wallWeb.PauseVideo();   // 1.43: nothing keeps playing behind Xi World
        m_wallBarFocus = false;
        m_wallPad = false;
        m_wallWeb.StopPageTyping();
#endif
        m_theater.Close();
        m_audio.Play(Sound::SwordOff, 0.4f);
    }

    void Renderer::HandleTheaterVoice(VoiceCommand command)
    {
        bool open = m_theater.IsOpen();
        switch (command)
        {
        case VoiceCommand::OpenTheater:   if (!open) OpenTheater(); break;
        case VoiceCommand::PauseVideo:    if (open && m_theater.Playing()) m_theater.PlayPause(); break;
        case VoiceCommand::PlayVideo:     if (!open) OpenTheater(); else if (!m_theater.Playing()) m_theater.PlayPause(); break;
        case VoiceCommand::NextVideo:     if (open) m_theater.Next(1); break;
        case VoiceCommand::PreviousVideo: if (open) m_theater.Next(-1); break;
        case VoiceCommand::ImmersiveView: if (open) { m_theater.SetImmersive(true); m_theaterPitch = 0.0f; } break;
        case VoiceCommand::ScreenView:    if (open) { m_theater.SetImmersive(false); m_theaterYaw = 0.0f; m_theaterPitch = 0.06f; } break;
        case VoiceCommand::NextFormat:    if (open) m_theater.NextFormat(); break;
        case VoiceCommand::CloseTheater:  if (open) CloseTheater(); break;
        default: break;
        }
        bool opens = command == VoiceCommand::OpenTheater || command == VoiceCommand::PlayVideo;
        if (!open && !opens) m_pendingReply = L"The theater isn't open. Say theater first.";
        else if (opens && m_theater.VideoCount() == 0) m_pendingReply = L"I don't have any videos yet. Put some in the Videos folder.";
    }

    // 1.41.4: "gamebar" and "controls" by voice (voice is still off until the player turns it on).
    void Renderer::HandleMenuVoice(VoiceCommand command)
    {
        switch (command)
        {
        case VoiceCommand::OpenGamebar:
            if (m_theater.IsOpen()) CloseTheater();   // the Gamebar is where the theatre and the games start
            if (m_controlsCard) CloseControlsCard();
            if (m_questPanel) CloseQuestPanel();
            if (m_cityMenu) CloseCityMenu();
            if (!m_gamebar) OpenGamebar();
            break;
        case VoiceCommand::CloseGamebar:
            if (m_gamebar) CloseGamebar(); else m_pendingReply = L"The Gamebar isn't open.";
            break;
        case VoiceCommand::OpenControls:
            if (m_theater.IsOpen()) { m_pendingReply = L"The theater's controls are at the bottom of the screen."; break; }
            if (m_gamebar) CloseGamebar();
            if (m_questPanel) CloseQuestPanel();
            if (m_cityMenu) CloseCityMenu();
            OpenControlsCard();
            break;
        case VoiceCommand::CloseControls:
            if (m_controlsCard) CloseControlsCard(); else m_pendingReply = L"The controls aren't open.";
            break;
        default: break;
        }
    }

    void Renderer::UpdateTheaterInput(GamepadReading const& r, GamepadButtons previous, float dt)
    {
        auto pressed = [&](GamepadButtons b) { return Has(r.Buttons, b) && !Has(previous, b); };
#ifdef XI_DESKTOP
        if (WallWebInput(r, previous, dt)) return;   // 1.43: the browser on the wall has the controller
        if (pressed(GamepadButtons::View)) { ToggleWallWeb(); return; }
#endif
        if (m_theater.HandleInput(r, previous)) { CloseTheater(); return; }
        // The right stick looks around the hall (all the way round in a 360 video).
        m_theaterYaw += DeadZone(r.RightThumbstickX) * 1.8f * dt;
        m_theaterPitch = std::clamp(m_theaterPitch + DeadZone(r.RightThumbstickY) * 1.2f * dt, -1.2f, 1.2f);
        if (!m_theater.Immersive()) m_theaterYaw = std::clamp(m_theaterYaw, -1.3f, 1.3f);
        if (pressed(GamepadButtons::RightThumbstick)) OpenSettings();   // 3D for glasses or a 3D TV is set up there
    }

    void Renderer::UpdateTheater(float dt)
    {
        (void)dt;
        if (m_theater.IsOpen()) m_theater.Update();
#ifdef XI_DESKTOP
        UpdateWallWeb(dt);
#endif
    }

    // Your seat in the hall: the hall has its own space (the wall at -z), drawn in place of Xi World.
    void Renderer::TheaterCamera()
    {
        m_camPos = XMFLOAT3(0.0f, SeatEye, 0.0f);
        float cp = std::cos(m_theaterPitch);
        m_camForward = XMFLOAT3(std::sin(m_theaterYaw) * cp, std::sin(m_theaterPitch), -std::cos(m_theaterYaw) * cp);
    }

    void Renderer::CreateScreenQuad()
    {
        if (m_screenVB) return;
        struct QuadVertex { XMFLOAT3 position; XMFLOAT3 normal; XMFLOAT2 uv; };   // the renderer's vertex layout
        const QuadVertex v[4] = {
            { { -0.5f, -0.5f, 0 }, { 0, 0, 1 }, { 0, 1 } }, { { 0.5f, -0.5f, 0 }, { 0, 0, 1 }, { 1, 1 } },
            { { 0.5f, 0.5f, 0 }, { 0, 0, 1 }, { 1, 0 } },   { { -0.5f, 0.5f, 0 }, { 0, 0, 1 }, { 0, 0 } } };
        const uint16_t idx[6] = { 0, 1, 2, 0, 2, 3 };
        D3D11_BUFFER_DESC bd{};
        bd.Usage = D3D11_USAGE_IMMUTABLE;
        bd.ByteWidth = sizeof(v);
        bd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
        D3D11_SUBRESOURCE_DATA init{ v, 0, 0 };
        if (FAILED(m_device->CreateBuffer(&bd, &init, m_screenVB.put()))) return;
        bd.ByteWidth = sizeof(idx);
        bd.BindFlags = D3D11_BIND_INDEX_BUFFER;
        init.pSysMem = idx;
        if (FAILED(m_device->CreateBuffer(&bd, &init, m_screenIB.put()))) m_screenVB = nullptr;
    }

    void Renderer::DrawTheatre(float eye)
    {
        ID3D11ShaderResourceView* white = m_whiteTexture.get();

        // All around you: a 360 or 180 video on a big sphere centred on this eye.
        if (m_theater.Immersive() && m_theater.HasFrame() && !WebWall())
        {
            XMMATRIX world = XMMatrixScaling(20.0f, 20.0f, 20.0f) * XMMatrixTranslation(m_eyePos.x, m_eyePos.y, m_eyePos.z);
            m_context->OMSetDepthStencilState(m_theater.NoDepth(), 0);
            m_context->RSSetState(m_theater.NoCull());
            m_drawHalf = m_theater.EyeHalf(eye);
            DrawMesh(m_theater.SphereVB(m_theater.IsHalfSphere()), m_theater.SphereIB(), DXGI_FORMAT_R16_UINT, 0, m_theater.SphereIndexCount(),
                     world, XMFLOAT3(1, 1, 1), 0.0f, ModeVideo, m_theater.Texture());
            m_drawHalf = 0.0f;
            m_context->RSSetState(m_rasterizer.get());
            m_context->OMSetDepthStencilState(nullptr, 0);
            return;
        }

        // The hall: a dark floor, walls and ceiling, rows of seats, dim lamps along the side walls.
        const float hallW = WallWidth + 8.0f, hallD = WallDistance + 14.0f, hallH = 22.0f;
        const float back = 10.0f;   // how far the hall goes behind your seat
        auto box = [&](XMFLOAT3 c, XMFLOAT3 s, XMFLOAT3 col, float glow)
        {
            DrawMesh(m_cubeVB.get(), m_cubeIB.get(), DXGI_FORMAT_R16_UINT, 0, m_cubeIndexCount,
                     XMMatrixScaling(s.x, s.y, s.z) * XMMatrixTranslation(c.x, c.y, c.z), col, glow, ModeSolid, white);
        };
        float midZ = back - hallD * 0.5f;
        box(XMFLOAT3(0, -0.05f, midZ), XMFLOAT3(hallW, 0.1f, hallD), XMFLOAT3(0.05f, 0.012f, 0.015f), 0.0f);          // carpet
        box(XMFLOAT3(0, hallH, midZ), XMFLOAT3(hallW, 0.1f, hallD), XMFLOAT3(0.01f, 0.01f, 0.012f), 0.0f);             // ceiling
        box(XMFLOAT3(-hallW * 0.5f, hallH * 0.5f, midZ), XMFLOAT3(0.2f, hallH, hallD), XMFLOAT3(0.03f, 0.012f, 0.014f), 0.0f);   // side walls
        box(XMFLOAT3(hallW * 0.5f, hallH * 0.5f, midZ), XMFLOAT3(0.2f, hallH, hallD), XMFLOAT3(0.03f, 0.012f, 0.014f), 0.0f);
        box(XMFLOAT3(0, hallH * 0.5f, back), XMFLOAT3(hallW, hallH, 0.2f), XMFLOAT3(0.02f, 0.01f, 0.012f), 0.0f);      // back wall
        box(XMFLOAT3(0, hallH * 0.5f, -WallDistance - 0.6f), XMFLOAT3(hallW, hallH, 0.2f), XMFLOAT3(0.01f, 0.008f, 0.01f), 0.0f);   // behind the screen
        for (int side = -1; side <= 1; side += 2)
            for (int k = 0; k < 6; ++k)
            {
                float z = back - 3.0f - k * (hallD - 6.0f) / 5.0f;
                box(XMFLOAT3(side * (hallW * 0.5f - 0.2f), 3.2f, z), XMFLOAT3(0.15f, 0.5f, 0.3f), XMFLOAT3(1.0f, 0.62f, 0.3f), 1.6f);   // wall lamps
            }
        // Rows of seats in front of you and behind you (you sit in the middle of your row).
        for (int row = -2; row <= 4; ++row)
        {
            float z = -row * 1.6f;
            float y = std::max(0.0f, -row * 0.3f);   // the rows behind you step up
            for (int seat = -8; seat <= 8; ++seat)
            {
                if (row == 0 && seat == 0) continue;   // your own seat
                float x = seat * 1.0f;
                box(XMFLOAT3(x, y + 0.25f, z), XMFLOAT3(0.8f, 0.5f, 0.7f), XMFLOAT3(0.35f, 0.04f, 0.05f), 0.0f);          // seat
                box(XMFLOAT3(x, y + 0.7f, z + 0.33f), XMFLOAT3(0.8f, 0.9f, 0.12f), XMFLOAT3(0.32f, 0.035f, 0.045f), 0.0f);   // back rest
            }
        }

        // The extra-large screen wall, sized to the video (16:9 when nothing plays).
        float aspect = m_theater.HasFrame() && !WebWall() ? std::clamp(m_theater.ScreenAspect(), 0.5f, 4.0f) : 16.0f / 9.0f;
        float w = WallWidth, h = w / aspect;
        if (h > hallH - WallBottom - 2.0f) { h = hallH - WallBottom - 2.0f; w = h * aspect; }
        XMMATRIX screen = XMMatrixScaling(w, h, 1.0f) * XMMatrixTranslation(0.0f, WallBottom + h * 0.5f, -WallDistance);
        box(XMFLOAT3(0.0f, WallBottom + h * 0.5f, -WallDistance - 0.15f), XMFLOAT3(w + 0.8f, h + 0.8f, 0.2f), XMFLOAT3(0.02f, 0.02f, 0.025f), 0.0f);   // frame
        CreateScreenQuad();
        if (!m_screenVB) return;
#ifdef XI_DESKTOP
        if (WebWall())
        {
            // 1.43: the web page on the wall (a dark screen until the first picture of it arrives).
            if (m_wallSrv) DrawMesh(m_screenVB.get(), m_screenIB.get(), DXGI_FORMAT_R16_UINT, 0, 6, screen, XMFLOAT3(1, 1, 1), 0.0f, ModeVideo, m_wallSrv.get());
            else DrawMesh(m_screenVB.get(), m_screenIB.get(), DXGI_FORMAT_R16_UINT, 0, 6, screen, XMFLOAT3(0.05f, 0.06f, 0.08f), 0.2f, ModeSolid, white);
            return;
        }
#endif
        if (m_theater.HasFrame())
        {
            m_drawHalf = m_theater.EyeHalf(eye);
            DrawMesh(m_screenVB.get(), m_screenIB.get(), DXGI_FORMAT_R16_UINT, 0, 6, screen, XMFLOAT3(1, 1, 1), 0.0f, ModeVideo, m_theater.Texture());
            m_drawHalf = 0.0f;
        }
        else
        {
            DrawMesh(m_screenVB.get(), m_screenIB.get(), DXGI_FORMAT_R16_UINT, 0, 6, screen, XMFLOAT3(0.05f, 0.06f, 0.08f), 0.2f, ModeSolid, white);
        }
    }

    // What plays and the controls, small at the bottom of the screen.
    void Renderer::DrawTheaterHud()
    {
#ifdef XI_DESKTOP
        if (WebWall()) { DrawWallWebBar(); return; }   // 1.43: the browser's small bar instead
#endif
        float w = static_cast<float>(m_width), h = static_cast<float>(m_height);
        std::wstring top = m_theater.Name().empty() ? std::wstring(L"Theatre") : m_theater.Name();
        if (!m_theater.Name().empty()) top += std::wstring(L"   ") + m_theater.FormatName() + (m_theater.Playing() ? L"   playing" : L"   paused");
        if (!m_theater.Message().empty()) top += L"\n" + m_theater.Message();
        std::wstring keys = m_keys.Captured() || !m_hasController
            ? L"Space play / pause   Z / C previous / next   \u2190\u2192 10 s   \u2191\u2193 volume   F format   E screen / all around   Q or Enter leave"
            : L"A play / pause   LB / RB previous / next   D-pad \u2190\u2192 10 s, \u2191\u2193 volume   Y format   X screen / all around   B leave";
        std::wstring text = top + L"\n" + keys;
        float bw = std::min(w - 40.0f, 1100.0f), bh = 96.0f;
        float bx = (w - bw) * 0.5f, by = h - bh - 18.0f;
        D2D1_ROUNDED_RECT box = D2D1::RoundedRect(D2D1::RectF(bx, by, bx + bw, by + bh), 12.0f, 12.0f);
        m_d2dContext->FillRoundedRectangle(box, m_panelBrush.get());
        m_d2dContext->DrawText(text.c_str(), static_cast<UINT32>(text.size()), m_textFormat.get(),
            D2D1::RectF(bx + 18, by + 10, bx + bw - 18, by + bh - 6), m_textBrush.get());
    }

#ifdef XI_DESKTOP
    // ------------------------------------------------------------------ 1.43: the browser on the wall (PC)

    namespace
    {
        enum WallItem { WallBack = 0, WallForward, WallReload, WallBox, WallPlay, WallVideo, WallItemCount };
        bool InRect(D2D1_RECT_F const& r, float x, float y) { return x >= r.left && x <= r.right && y >= r.top && y <= r.bottom; }
    }

    void Renderer::ToggleWallWeb()
    {
        m_wallWebOn = !m_wallWebOn;
        m_wallBarFocus = false;
        m_wallWeb.StopPageTyping();
        if (m_wallWebOn)
        {
            XiCrash::Event("Theatre: the wall shows the web browser.");
            if (m_theater.Playing()) m_theater.PlayPause();
            m_theater.SetImmersive(false);
            m_theaterYaw = 0.0f;
            m_theaterPitch = 0.06f;
            m_wallWeb.Start(m_hwnd);
            if (m_wallWeb.Address().empty() && !m_wallWeb.Loading()) m_wallWeb.Navigate(L"");   // the start page
            m_wallBarShow = 5.0f;
        }
        else
        {
            XiCrash::Event("Theatre: the wall shows the video.");
            m_wallWeb.PauseVideo();
        }
        m_audio.Play(Sound::Pickup, 0.4f);
    }

    // The controller while the browser is on the wall. True when the browser used it.
    bool Renderer::WallWebInput(GamepadReading const& r, GamepadButtons previous, float dt)
    {
        if (!m_wallWebOn) return false;
        auto pressed = [&](GamepadButtons b) { return Has(r.Buttons, b) && !Has(previous, b); };
        if (r.Buttons != previous) m_wallBarShow = 3.0f;
        if (m_wallBarFocus && m_wallPad)
        {
            // The keyboard on the screen: D-pad or left stick picks a key, A presses it, X a space,
            // B deletes a letter (or closes the keyboard when the box is empty), Menu searches.
            int dr = 0, dc = 0;
            if (pressed(GamepadButtons::DPadUp)) dr = -1;
            if (pressed(GamepadButtons::DPadDown)) dr = 1;
            if (pressed(GamepadButtons::DPadLeft)) dc = -1;
            if (pressed(GamepadButtons::DPadRight)) dc = 1;
            float sx = DeadZone(r.LeftThumbstickX), sy = DeadZone(r.LeftThumbstickY);
            m_wallPadRepeat = std::max(0.0f, m_wallPadRepeat - dt);
            if ((sx != 0.0f || sy != 0.0f) && m_wallPadRepeat <= 0.0f)
            {
                if (std::fabs(sx) > std::fabs(sy)) dc = sx > 0.0f ? 1 : -1; else dr = sy > 0.0f ? -1 : 1;
                m_wallPadRepeat = 0.18f;
            }
            if (sx == 0.0f && sy == 0.0f) m_wallPadRepeat = 0.0f;
            if (dr || dc) WallPadMove(dr, dc);
            if (pressed(GamepadButtons::A)) WallPadPress();
            if (pressed(GamepadButtons::X)) WallWebChar(L' ');
            if (pressed(GamepadButtons::B))
            {
                if (m_wallBarText.empty()) { m_wallBarFocus = false; m_wallPad = false; }
                else WallWebChar(8);
            }
            if (pressed(GamepadButtons::Menu)) WallWebChar(13);
            m_wallBarShow = 3.0f;
            return true;
        }
        if (m_wallBarFocus || m_wallWeb.PageTyping())
        {
            // Typing on the keyboard: B (or Esc) stops typing.
            if (pressed(GamepadButtons::B)) { m_wallBarFocus = false; m_wallWeb.StopPageTyping(); }
            return true;
        }
        if (pressed(GamepadButtons::B) || pressed(GamepadButtons::Menu)) { CloseTheater(); return true; }
        if (pressed(GamepadButtons::View)) { ToggleWallWeb(); return true; }
        if (pressed(GamepadButtons::A)) m_wallWeb.PlayPause();
        if (pressed(GamepadButtons::LeftShoulder)) m_wallWeb.Back();
        if (pressed(GamepadButtons::RightShoulder)) m_wallWeb.Forward();
        if (pressed(GamepadButtons::Y)) m_wallWeb.Reload();
        if (pressed(GamepadButtons::X)) { m_wallBarFocus = true; m_wallBarText.clear(); m_wallBarShow = 3.0f; m_wallPad = true; m_wallPadRow = 1; m_wallPadCol = 0; }
        if (pressed(GamepadButtons::DPadUp)) m_wallWeb.ScrollBy(-400.0);
        if (pressed(GamepadButtons::DPadDown)) m_wallWeb.ScrollBy(400.0);
        float sy = DeadZone(r.LeftThumbstickY);
        if (sy != 0.0f) m_wallWeb.ScrollBy(-sy * 1400.0 * dt);
        m_theaterYaw = std::clamp(m_theaterYaw + DeadZone(r.RightThumbstickX) * 1.8f * dt, -1.3f, 1.3f);
        m_theaterPitch = std::clamp(m_theaterPitch + DeadZone(r.RightThumbstickY) * 1.2f * dt, -1.2f, 1.2f);
        if (pressed(GamepadButtons::RightThumbstick)) OpenSettings();
        return true;
    }

    namespace
    {
        // The keyboard on the screen: four rows of keys, then Space, Delete and Search.
        const wchar_t* const PadRows[4] = { L"1234567890", L"qwertyuiop", L"asdfghjkl-", L"zxcvbnm./:" };
        constexpr int PadCols = 10, PadRowsAll = 5, PadWide = 3;
        const wchar_t* const PadWideKeys[PadWide] = { L"Space", L"Delete", L"Search" };
    }

    void Renderer::WallPadMove(int dRow, int dCol)
    {
        int row = std::clamp(m_wallPadRow + dRow, 0, PadRowsAll - 1);
        if (row == PadRowsAll - 1 && m_wallPadRow != PadRowsAll - 1) m_wallPadCol = std::min(PadWide - 1, m_wallPadCol * PadWide / PadCols);
        else if (row != PadRowsAll - 1 && m_wallPadRow == PadRowsAll - 1) m_wallPadCol = std::min(PadCols - 1, m_wallPadCol * PadCols / PadWide + 1);
        m_wallPadRow = row;
        int cols = row == PadRowsAll - 1 ? PadWide : PadCols;
        m_wallPadCol = (m_wallPadCol + dCol + cols) % cols;
        m_audio.Play(Sound::Thunk, 0.12f);
    }

    void Renderer::WallPadPress()
    {
        if (m_wallPadRow < PadRowsAll - 1) { WallWebChar(PadRows[m_wallPadRow][m_wallPadCol]); return; }
        WallWebChar(m_wallPadCol == 0 ? L' ' : m_wallPadCol == 1 ? static_cast<wchar_t>(8) : static_cast<wchar_t>(13));
    }

    bool Renderer::WallPadType(wchar_t c)
    {
        for (int row = 0; row < PadRowsAll - 1; ++row)
            if (const wchar_t* at = wcschr(PadRows[row], c))
            {
                m_wallPadRow = row;
                m_wallPadCol = static_cast<int>(at - PadRows[row]);
                WallPadPress();
                return true;
            }
        return false;
    }

    void Renderer::WallWebChar(wchar_t c)
    {
        m_wallBarShow = 3.0f;
        if (c == 27) { m_wallBarFocus = false; m_wallPad = false; m_wallWeb.StopPageTyping(); return; }
        if (m_wallBarFocus)
        {
            if (c == 8) { if (!m_wallBarText.empty()) m_wallBarText.pop_back(); }
            else if (c == 13) WallWebSubmit();
            else if (c >= 32 && m_wallBarText.size() < 400) m_wallBarText += c;
            return;
        }
        if (c == 8) m_wallWeb.TypeBackspace();
        else if (c == 13) m_wallWeb.TypeEnter();
        else if (c >= 32) m_wallWeb.TypeText(std::wstring(1, c));
    }

    void Renderer::WallWebSubmit()
    {
        std::wstring text = m_wallBarText;
        m_wallBarFocus = false;
        m_wallPad = false;
        m_wallBarText.clear();
        if (m_wallWeb.Failed()) { m_web.Open(text); return; }   // no browser engine: the PC's own browser, as before
        XiCrash::Event("Wall browser: search or address sent from the bar.");
        m_wallWeb.Navigate(text);
    }

    void Renderer::WallBarPress(int item)
    {
        m_wallBarShow = 3.0f;
        switch (item)
        {
        case WallBack:    m_wallWeb.Back(); break;
        case WallForward: m_wallWeb.Forward(); break;
        case WallReload:  m_wallWeb.Reload(); break;
        case WallBox:     m_wallBarFocus = true; m_wallPad = false; m_wallBarText.clear(); m_wallWeb.StopPageTyping(); break;
        case WallPlay:    m_wallWeb.PlayPause(); break;
        case WallVideo:   ToggleWallWeb(); break;
        default: break;
        }
    }

    // Where the pointer (window pixels) meets the wall, in the page's pixels. False when it misses.
    bool Renderer::WallPagePoint(float mx, float my, double& px, double& py) const
    {
        if (m_width <= 0 || m_height <= 0) return false;
        XMMATRIX inv = XMMatrixInverse(nullptr, XMLoadFloat4x4(&m_promptViewProj));
        float nx = 2.0f * mx / static_cast<float>(m_width) - 1.0f, ny = 1.0f - 2.0f * my / static_cast<float>(m_height);
        XMVECTOR a = XMVector3TransformCoord(XMVectorSet(nx, ny, 0.0f, 1.0f), inv);
        XMVECTOR b = XMVector3TransformCoord(XMVectorSet(nx, ny, 1.0f, 1.0f), inv);
        XMFLOAT3 p0, p1;
        XMStoreFloat3(&p0, a);
        XMStoreFloat3(&p1, b);
        float dz = p1.z - p0.z;
        if (std::fabs(dz) < 1e-5f) return false;
        float t = (-WallDistance - p0.z) / dz;
        if (t <= 0.0f) return false;
        float x = p0.x + (p1.x - p0.x) * t, y = p0.y + (p1.y - p0.y) * t;
        const float w = WallWidth, h = WallWidth * 9.0f / 16.0f;
        float u = (x + w * 0.5f) / w, v = 1.0f - (y - WallBottom) / h;
        if (u < 0.0f || u > 1.0f || v < 0.0f || v > 1.0f) return false;
        px = u * WallBrowser::PageW;
        py = v * WallBrowser::PageH;
        return true;
    }

    // The mouse on the wall and the bar (the pointer is free while the browser is on the wall).
    bool Renderer::WallWebMessage(UINT msg, WPARAM wp, LPARAM lp)
    {
        if (!m_theater.IsOpen() || !m_wallWebOn) return false;
        switch (msg)
        {
        case WM_MOUSEMOVE:
            m_wallMouseX = static_cast<float>(static_cast<short>(LOWORD(lp)));
            m_wallMouseY = static_cast<float>(static_cast<short>(HIWORD(lp)));
            m_wallBarShow = 3.0f;
            return false;   // the game still sees it
        case WM_LBUTTONDOWN:
        {
            float x = static_cast<float>(static_cast<short>(LOWORD(lp))), y = static_cast<float>(static_cast<short>(HIWORD(lp)));
            m_wallMouseX = x;
            m_wallMouseY = y;
            m_wallBarShow = 3.0f;
            if (m_wallBarDrawn)
                for (int i = 0; i < WallItemCount; ++i)
                    if (InRect(m_wallBarRects[i], x, y)) { WallBarPress(i); return true; }
            double px = 0, py = 0;
            if (WallPagePoint(x, y, px, py)) { m_wallBarFocus = false; m_wallWeb.ClickAt(px, py); }
            return true;
        }
        case WM_MOUSEWHEEL:
            m_wallWeb.ScrollBy(-static_cast<double>(GET_WHEEL_DELTA_WPARAM(wp)) * 1.2);
            m_wallBarShow = 3.0f;
            return true;
        default:
            return false;
        }
    }

    void Renderer::UpdateWallWeb(float dt)
    {
        if (!m_theater.IsOpen() || !m_wallWebOn) return;
        m_wallBarShow = std::max(0.0f, m_wallBarShow - dt);
        m_wallWeb.Pump();
        if (m_wallWeb.ShotSerial() != m_wallSerial && m_wallWeb.ShotPixels())
        {
            m_wallSerial = m_wallWeb.ShotSerial();
            uint32_t w = m_wallWeb.ShotWidth(), h = m_wallWeb.ShotHeight();
            if (!m_wallTex || w != m_wallTexW || h != m_wallTexH)
            {
                m_wallTex = nullptr;
                m_wallSrv = nullptr;
                D3D11_TEXTURE2D_DESC td{};
                td.Width = w;
                td.Height = h;
                td.MipLevels = 1;
                td.ArraySize = 1;
                td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
                td.SampleDesc.Count = 1;
                td.Usage = D3D11_USAGE_DYNAMIC;
                td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
                td.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
                if (SUCCEEDED(m_device->CreateTexture2D(&td, nullptr, m_wallTex.put())) &&
                    SUCCEEDED(m_device->CreateShaderResourceView(m_wallTex.get(), nullptr, m_wallSrv.put())))
                {
                    m_wallTexW = w;
                    m_wallTexH = h;
                }
                else { m_wallTex = nullptr; m_wallSrv = nullptr; }
            }
            D3D11_MAPPED_SUBRESOURCE map{};
            if (m_wallTex && SUCCEEDED(m_context->Map(m_wallTex.get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &map)))
            {
                uint8_t const* src = m_wallWeb.ShotPixels();
                for (uint32_t row = 0; row < h; ++row)
                    memcpy(static_cast<uint8_t*>(map.pData) + static_cast<size_t>(row) * map.RowPitch, src + static_cast<size_t>(row) * w * 4, static_cast<size_t>(w) * 4);
                m_context->Unmap(m_wallTex.get(), 0);
            }
        }

        // --wall-web-test: the page's picture reaches the wall, then a search goes out from the bar.
        if (m_wallTest >= 0)
        {
            m_wallTestTime += dt;
            m_wallBarShow = 5.0f;
            if (m_wallTest == 0)
            {
                if (m_wallWeb.Failed())
                {
                    XiCrash::Event("Wall browser test: SKIPPED (no WebView2 runtime on this PC).");
                    m_wallTest = -1;
                }
                else if (m_wallWeb.ShotPixels() && m_wallSerial >= 3 && m_wallSrv)
                {
                    uint8_t const* p = m_wallWeb.ShotPixels() + (static_cast<size_t>(m_wallWeb.ShotHeight() * 4 / 5) * m_wallWeb.ShotWidth() + m_wallWeb.ShotWidth() / 2) * 4;
                    bool red = p[2] > 180 && p[1] < 90 && p[0] < 90;   // BGRA
                    XiCrash::Event("Wall browser test: %s (page pictured %ux%u on the wall, pixel %u,%u,%u).",
                                   red ? "PASS" : "FAIL", m_wallWeb.ShotWidth(), m_wallWeb.ShotHeight(), p[2], p[1], p[0]);
                    if (!red) { m_wallTest = -1; return; }
                    // Then the bar: type a search into the box and send it.
                    WallBarPress(3);
                    for (wchar_t c : std::wstring(L"XiWorld")) WallWebChar(c);
                    WallWebChar(13);
                    m_wallTest = 1;
                    m_wallTestTime = 0.0f;
                }
                else if (m_wallTestTime > 45.0f)
                {
                    XiCrash::Event("Wall browser test: FAIL (no picture of the page after 45 s; %s).", m_wallWeb.Ready() ? "engine ready" : "engine not ready");
                    m_wallTest = -1;
                }
            }
            else if (m_wallTest == 1 && m_wallTestTime > 10.0f)
            {
                XiCrash::EventW(L"Wall browser test: after the search the wall shows %ls (%ls).",
                                m_wallWeb.Address().find(L"XiWorld") != std::wstring::npos ? L"the search page" : L"another page",
                                m_wallWeb.Loading() ? L"still loading" : L"loaded");
                // Then the controller's keyboard on the screen: X opens it, keys type "xi theatre", Search sends it.
                m_wallBarFocus = true; m_wallBarText.clear(); m_wallPad = true;
                bool typed = true;
                for (wchar_t c : std::wstring(L"xi")) typed = WallPadType(c) && typed;
                m_wallPadRow = PadRowsAll - 1; m_wallPadCol = 0; WallPadPress();          // Space
                for (wchar_t c : std::wstring(L"theatrx")) typed = WallPadType(c) && typed;
                m_wallPadRow = PadRowsAll - 1; m_wallPadCol = 1; WallPadPress();          // Delete the x
                typed = WallPadType(L'e') && typed;
                std::wstring box = m_wallBarText;
                m_wallPadRow = PadRowsAll - 1; m_wallPadCol = 2; WallPadPress();          // Search
                XiCrash::EventW(L"Wall browser test: controller keyboard %ls (typed \"%ls\", keyboard %ls).",
                                typed && box == L"xi theatre" ? L"PASS" : L"FAIL", box.c_str(), m_wallPad ? L"still open" : L"closed");
                m_wallTest = 2;
                m_wallTestTime = 0.0f;
            }
            else if (m_wallTest == 2 && m_wallTestTime > 6.0f)
            {
                XiCrash::EventW(L"Wall browser test: after the keyboard search the wall shows %ls.",
                                m_wallWeb.Address().find(L"theatre") != std::wstring::npos ? L"the search page" : L"another page");
                m_wallTest = -1;
            }
        }
    }

    void Renderer::StartWallWebTest()
    {
        XiCrash::Event("Wall browser test: starting.");
        if (!m_theater.IsOpen()) OpenTheater();
        if (!m_wallWebOn) ToggleWallWeb();
        m_wallWeb.NavigateHtml(L"<!doctype html><html><body style=\"margin:0;background:#ff0000;color:#fff;font:64px 'Segoe UI'\">"
                               L"<p style=\"margin:60px\">XiWorld wall browser test</p></body></html>");
        m_wallTest = 0;
        m_wallTestTime = 0.0f;
    }

    // The small search and control bar under the wall: shows while the pointer or a button was used lately.
    void Renderer::DrawWallWebBar()
    {
        m_wallBarDrawn = false;
        bool show = m_wallBarShow > 0.0f || m_wallBarFocus || m_wallWeb.PageTyping() || m_wallWeb.Loading() || !m_wallWeb.Status().empty();
        if (!show) return;
        float w = static_cast<float>(m_width), h = static_cast<float>(m_height);
        float bw = std::min(w - 40.0f, 980.0f), bh = 52.0f;
        float bx = (w - bw) * 0.5f, by = h - bh - 22.0f;
        m_d2dContext->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(bx, by, bx + bw, by + bh), 14.0f, 14.0f), m_panelBrush.get());

        const float pad = 8.0f, btn = 44.0f, videoW = 84.0f;
        float x = bx + pad, top = by + 4.0f, bottom = by + bh - 4.0f;
        m_wallBarRects[WallBack]    = D2D1::RectF(x, top, x + btn, bottom); x += btn + 4.0f;
        m_wallBarRects[WallForward] = D2D1::RectF(x, top, x + btn, bottom); x += btn + 4.0f;
        m_wallBarRects[WallReload]  = D2D1::RectF(x, top, x + btn, bottom); x += btn + 8.0f;
        float right = bx + bw - pad;
        m_wallBarRects[WallVideo]   = D2D1::RectF(right - videoW, top, right, bottom); right -= videoW + 4.0f;
        m_wallBarRects[WallPlay]    = D2D1::RectF(right - btn, top, right, bottom); right -= btn + 8.0f;
        m_wallBarRects[WallBox]     = D2D1::RectF(x, top, right, bottom);
        m_wallBarDrawn = true;

        const wchar_t* labels[WallItemCount] = { L"\u2190", L"\u2192", m_wallWeb.Loading() ? L"\u00D7" : L"\u21BB", L"", L"\u23EF", L"Video" };
        for (int i = 0; i < WallItemCount; ++i)
        {
            D2D1_RECT_F r = m_wallBarRects[i];
            bool hover = InRect(r, m_wallMouseX, m_wallMouseY);
            bool dim = (i == WallBack && !m_wallWeb.CanGoBack()) || (i == WallForward && !m_wallWeb.CanGoForward());
            if (i == WallBox)
            {
                m_d2dContext->FillRoundedRectangle(D2D1::RoundedRect(r, 10.0f, 10.0f), m_lockBrush ? m_lockBrush.get() : m_panelBrush.get());
                if (hover || m_wallBarFocus) m_d2dContext->DrawRoundedRectangle(D2D1::RoundedRect(r, 10.0f, 10.0f), m_accentBrush.get(), 1.5f);
                std::wstring t;
                if (m_wallBarFocus) t = m_wallBarText + L"|";
                else if (!m_wallWeb.Status().empty()) t = m_wallWeb.Status();
                else if (m_wallWeb.PageTyping()) t = L"Typing into the page   (Esc to stop)";
                else if (!m_wallWeb.Address().empty()) t = m_wallWeb.Address();
                else t = L"Search or type a web address";
                m_d2dContext->DrawText(t.c_str(), static_cast<UINT32>(t.size()), m_textFormat.get(),
                    D2D1::RectF(r.left + 12.0f, r.top + 8.0f, r.right - 10.0f, r.bottom), m_textBrush.get(),
                    D2D1_DRAW_TEXT_OPTIONS_CLIP);
                continue;
            }
            if (hover && !dim) m_d2dContext->FillRoundedRectangle(D2D1::RoundedRect(r, 10.0f, 10.0f), m_accentBrush.get());
            std::wstring l = labels[i];
            m_d2dContext->DrawText(l.c_str(), static_cast<UINT32>(l.size()), m_textFormat.get(),
                D2D1::RectF(r.left + (i == WallVideo ? 14.0f : 12.0f), r.top + 8.0f, r.right, r.bottom),
                dim ? m_panelBrush.get() : m_textBrush.get());
        }

        // The controller's keyboard, above the bar.
        if (m_wallBarFocus && m_wallPad)
        {
            const float key = std::min(52.0f, (bw - 2.0f * pad) / PadCols - 6.0f), gap = 6.0f;
            float pw = PadCols * (key + gap) - gap + 2.0f * pad, ph = PadRowsAll * (key + gap) - gap + 2.0f * pad + 26.0f;
            float px = (w - pw) * 0.5f, py = by - ph - 10.0f;
            m_d2dContext->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(px, py, px + pw, py + ph), 14.0f, 14.0f), m_panelBrush.get());
            for (int row = 0; row < PadRowsAll; ++row)
            {
                bool wide = row == PadRowsAll - 1;
                int cols = wide ? PadWide : PadCols;
                float kw = wide ? (pw - 2.0f * pad - (PadWide - 1) * gap) / PadWide : key;
                for (int col = 0; col < cols; ++col)
                {
                    float kx = px + pad + col * (kw + gap), ky = py + pad + row * (key + gap);
                    D2D1_RECT_F r = D2D1::RectF(kx, ky, kx + kw, ky + key);
                    bool sel = row == m_wallPadRow && col == m_wallPadCol;
                    m_d2dContext->FillRoundedRectangle(D2D1::RoundedRect(r, 8.0f, 8.0f), sel ? m_accentBrush.get() : (m_lockBrush ? m_lockBrush.get() : m_panelBrush.get()));
                    std::wstring l = wide ? std::wstring(PadWideKeys[col]) : std::wstring(1, PadRows[row][col]);
                    float tx = wide ? kx + kw * 0.5f - 6.0f * static_cast<float>(l.size()) * 0.5f - 4.0f : kx + key * 0.5f - 6.0f;
                    m_d2dContext->DrawText(l.c_str(), static_cast<UINT32>(l.size()), m_textFormat.get(),
                        D2D1::RectF(tx, ky + key * 0.5f - 12.0f, kx + kw, ky + key), m_textBrush.get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
                }
            }
            const std::wstring help = L"A type   X space   B delete   Menu search";
            m_d2dContext->DrawText(help.c_str(), static_cast<UINT32>(help.size()), m_textFormat.get(),
                D2D1::RectF(px + pad, py + ph - 30.0f, px + pw - pad, py + ph), m_textBrush.get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
        }
    }
#endif
}

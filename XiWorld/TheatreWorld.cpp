// © 2026 King Ximan. All rights reserved.
// XiWorld 1.41.4 - the theatre: a dark cinema hall with an extra-large screen wall (32 m across) in front
// of your seat. It plays the videos in the Videos folder (%LOCALAPPDATA%\XiWorld\Videos on a PC): flat,
// 3D side-by-side or top/bottom (one half to each eye in the 3D glasses and 3D TV modes), and 180 / 360
// videos all around you. Open it from the Gamebar (Theatre) or say "theater"; B, Menu or "close theater"
// leaves and puts you back in Xi World where you were.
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
        if (m_theater.Immersive() && m_theater.HasFrame())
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
        float aspect = m_theater.HasFrame() ? std::clamp(m_theater.ScreenAspect(), 0.5f, 4.0f) : 16.0f / 9.0f;
        float w = WallWidth, h = w / aspect;
        if (h > hallH - WallBottom - 2.0f) { h = hallH - WallBottom - 2.0f; w = h * aspect; }
        XMMATRIX screen = XMMatrixScaling(w, h, 1.0f) * XMMatrixTranslation(0.0f, WallBottom + h * 0.5f, -WallDistance);
        box(XMFLOAT3(0.0f, WallBottom + h * 0.5f, -WallDistance - 0.15f), XMFLOAT3(w + 0.8f, h + 0.8f, 0.2f), XMFLOAT3(0.02f, 0.02f, 0.025f), 0.0f);   // frame
        CreateScreenQuad();
        if (!m_screenVB) return;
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
}

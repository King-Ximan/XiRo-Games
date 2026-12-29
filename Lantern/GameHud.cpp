// XiRo: Lantern Over Victoria - HUD, subtitles, title screen, pause menu, scene cards, endings.
// Drawn with Direct2D on the final image; in 3D modes once per eye, squeezed like the picture.
#include "pch.h"
#include "Game.h"

using namespace DirectX;
using namespace winrt;

namespace
{
    const wchar_t* ChapterName(int c)
    {
        switch (c)
        {
        case 0: return L"Chapter 1 · The Sky Opens";
        case 1: return L"Chapter 2 · The Choir";
        default: return L"Chapter 3 · Lantern on the Peak";
        }
    }

    const wchar_t* StereoName(Lantern::StereoMode m)
    {
        switch (m)
        {
        case Lantern::StereoMode::Mono: return L"Mono (stream view)";
        case Lantern::StereoMode::SideBySide: return L"3D side-by-side";
        default: return L"3D top/bottom";
        }
    }

    const wchar_t* QualityName(Lantern::Quality q)
    {
        switch (q)
        {
        case Lantern::Quality::Auto: return L"Auto (best for this console)";
        case Lantern::Quality::Fidelity: return L"Fidelity";
        default: return L"Performance";
        }
    }

    DirectX::XMFLOAT3 Add3(DirectX::XMFLOAT3 a, DirectX::XMFLOAT3 b) { return DirectX::XMFLOAT3(a.x + b.x, a.y + b.y, a.z + b.z); }
    DirectX::XMFLOAT3 Scale3(DirectX::XMFLOAT3 a, float s) { return DirectX::XMFLOAT3(a.x * s, a.y * s, a.z * s); }

    const wchar_t* EndingTitles[3] = { L"The Shuttered Sky", L"The Harbour Accord", L"The Lantern Mind" };
    const wchar_t* EndingChoices[3] = {
        L"Destroy the Lattice, and the Vesh fleet with it.",
        L"Offer the Vesh the deep water beyond the harbour mouth.",
        L"Merge with the city's network and stay on as its guardian.",
    };
    const wchar_t* EndingTexts[3] = {
        L"XiRo destroys the Lattice and the Vesh fleet with it. The collapse rains ichor on the city for an hour. Hong Kong survives, but the council orders XiRo shut down as a threat. He goes dark on a rooftop, and his last transmission is a single note from his Lantern Core.",
        L"XiRo offers Omen the deep water beyond the harbour mouth, a place to rest and rebuild. The Vesh slide off the bridges and into the bay like spilled oil. The sky clears, and their song becomes a lullaby over the water.",
        L"XiRo merges with the city's network and stays on as its guardian, his chest core glowing over the harbour every night. Mei Ling finally gets to talk to her creation as a friend, though her hands still shake when she opens the basement tank.",
    };
}

namespace Lantern
{
    const wchar_t* EndingText(int ending) { return EndingTexts[std::clamp(ending, 0, 2)]; }

    void Game::Text(const wchar_t* s, IDWriteTextFormat* fmt, float x, float y, float w, float h, ID2D1Brush* brush)
    {
        if (!s) return;
        m_d2d->DrawText(s, static_cast<UINT32>(wcslen(s)), fmt, D2D1::RectF(x, y, x + w, y + h), brush);
    }

    void Game::DrawBar(float x, float y, float w, float h, float value, ID2D1Brush* fill)
    {
        m_d2d->FillRectangle(D2D1::RectF(x, y, x + w, y + h), m_brushBlack.get());
        m_d2d->FillRectangle(D2D1::RectF(x + 2, y + 2, x + 2 + (w - 4) * std::clamp(value, 0.0f, 1.0f), y + h - 2), fill);
    }

    bool Game::ProjectToScreen(XMFLOAT3 p, float& sx, float& sy) const
    {
        XMVECTOR v = XMVector4Transform(XMVectorSet(p.x, p.y, p.z, 1.0f), XMLoadFloat4x4(&m_centreViewProj));
        float w = XMVectorGetW(v);
        if (w <= 0.05f) return false;
        float lw = static_cast<float>(m_width) / m_hudScale, lh = static_cast<float>(m_height) / m_hudScale;
        sx = (XMVectorGetX(v) / w * 0.5f + 0.5f) * lw;
        sy = (-XMVectorGetY(v) / w * 0.5f + 0.5f) * lh;
        return sx > 0 && sy > 0 && sx < lw && sy < lh;
    }

    void Game::DrawHud()
    {
        if (!m_d2dTarget) return;
        // The HUD is laid out for 1080 lines and scaled to the output (1440p, 4K).
        float k = m_hudScale;
        float pw = static_cast<float>(m_width), ph = static_cast<float>(m_height);
        float w = pw / k, h = ph / k;
        D2D1::Matrix3x2F base = D2D1::Matrix3x2F::Scale(D2D1::SizeF(k, k));
        m_d2d->BeginDraw();
        // With the headset on, the monitor shows one eye, so the HUD is drawn once (no 3D split).
        switch (m_xrFrame ? StereoMode::Mono : m_mode)
        {
        case StereoMode::Mono:
            m_d2d->SetTransform(base);
            DrawHudPanel(w, h, 0.0f);
            break;
        case StereoMode::SideBySide:
            m_d2d->SetTransform(base * D2D1::Matrix3x2F::Scale(D2D1::SizeF(0.5f, 1.0f)));
            DrawHudPanel(w, h, -1.0f);
            m_d2d->SetTransform(base * D2D1::Matrix3x2F::Scale(D2D1::SizeF(0.5f, 1.0f)) * D2D1::Matrix3x2F::Translation(pw * 0.5f, 0.0f));
            DrawHudPanel(w, h, 1.0f);
            break;
        case StereoMode::TopBottom:
            m_d2d->SetTransform(base * D2D1::Matrix3x2F::Scale(D2D1::SizeF(1.0f, 0.5f)));
            DrawHudPanel(w, h, -1.0f);
            m_d2d->SetTransform(base * D2D1::Matrix3x2F::Scale(D2D1::SizeF(1.0f, 0.5f)) * D2D1::Matrix3x2F::Translation(0.0f, ph * 0.5f));
            DrawHudPanel(w, h, 1.0f);
            break;
        }
        m_d2d->SetTransform(D2D1::Matrix3x2F::Identity());
        HRESULT hr = m_d2d->EndDraw();
        if (hr != D2DERR_RECREATE_TARGET) check_hresult(hr);
    }

    void Game::DrawHudPanel(float w, float h, float eyeShift)
    {
        switch (m_state)
        {
        case State::Title: DrawTitle(w, h); break;
        case State::Paused: DrawPlayingHud(w, h, eyeShift); DrawPause(w, h); break;
        case State::Interlude: DrawInterludeCard(w, h); break;
        case State::Choice: DrawChoice(w, h); break;
        case State::Ending:
        case State::Credits: DrawEndingCard(w, h); break;
        case State::Settings:
            if (m_settingsFrom == State::Paused) DrawPlayingHud(w, h, eyeShift);
            DrawSettings(w, h);
            return;
        default: DrawPlayingHud(w, h, eyeShift); break;
        }
        // What you said and what XiRo answered, top right (also with the stream HUD off).
        DrawVoicePanel(w, h);
        // After a crash or freeze, the first seconds show where the crash log is.
        XiCrash::DrawNotice(m_d2d.get(), m_fontText.get(), m_brushPanel.get(), m_brushText.get(), m_brushCyan.get(), w, h);
    }

    void Game::DrawPlayingHud(float w, float h, float)
    {
        // Subtitles are off by default (the lines are voiced); Settings turns them on.
        if (!m_lines.empty() && m_subtitles > 0)
        {
            auto const& l = m_lines.front();
            float bw = std::min(w * 0.7f, 1100.0f), bh = m_subtitleLarge ? 150.0f : 118.0f;
            float bx = (w - bw) * 0.5f, by = h * 0.83f - bh;
            m_d2d->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(bx, by, bx + bw, by + bh), 10.0f, 10.0f), m_brushPanel.get());
            if (l.speaker && l.speaker[0])
            {
                m_fontSmall->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
                bool isXiRo = wcscmp(l.speaker, L"XiRo") == 0;
                Text(l.speaker, m_fontSmall.get(), bx, by + 8, bw, 26, isXiRo ? m_brushCyan.get() : m_brushGold.get());
                m_fontSmall->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
            }
            Text(l.text, m_subtitleLarge ? m_fontSubtitleLarge.get() : m_fontCentre.get(), bx + 20, by + 34, bw - 40, bh - 36, m_brushText.get());
        }

        if (m_grabbed)
            Text(L"MASH  X", m_fontHuge.get(), 0, h * 0.4f, w, 100, m_brushGold.get());
        if (m_respawnTimer > 0.0f && m_health <= 0.0f)
            Text(L"SIGNAL LOST", m_fontHuge.get(), 0, h * 0.42f, w, 100, m_brushRed.get());

        if (!m_showHud) return;

        // Objective, top left.
        // Everything stays inside the title-safe area (the middle 90% of the screen).
        float x = w * 0.06f, y = h * 0.06f;
        m_d2d->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(x, y, x + 680, y + 112), 10.0f, 10.0f), m_brushPanel.get());
        Text(ChapterName(m_chapter), m_fontSmall.get(), x + 18, y + 10, 640, 26, m_objectiveFlash > 0.0f && std::fmod(m_time, 0.4f) < 0.2f ? m_brushText.get() : m_brushGold.get());
        Text(m_objective, m_fontText.get(), x + 18, y + 38, 650, 72, m_brushText.get());

        // Crosshair. On the headset's HUD panel it marks where XiRo aims (where your head looks).
        float cx = w * 0.5f, cy = h * 0.5f;
        if (m_hudForHeadset)
        {
            float ax, ay;
            if (ProjectToScreen(Add3(m_camPos, Scale3(m_camFwd, 25.0f)), ax, ay)) { cx = ax; cy = ay; }
        }
        m_d2d->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), 3.0f, 3.0f), m_brushText.get());

        // Shadowline target.
        if (m_anchorTarget >= 0 && !m_grappling)
        {
            float sx, sy;
            if (ProjectToScreen(m_anchors[m_anchorTarget].pos, sx, sy))
            {
                D2D1_POINT_2F pts[4] = { {sx, sy - 18}, {sx + 18, sy}, {sx, sy + 18}, {sx - 18, sy} };
                for (int i = 0; i < 4; ++i) m_d2d->DrawLine(pts[i], pts[(i + 1) % 4], m_brushCyan.get(), 2.5f);
                Text(L"RT", m_fontSmall.get(), sx + 22, sy - 12, 60, 24, m_brushCyan.get());
            }
        }

        // Clue under analysis.
        if (m_clueTarget >= 0)
        {
            auto const& c = m_clues[m_clueTarget];
            m_fontSmall->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
            Text(c.name, m_fontSmall.get(), cx - 200, cy + 30, 400, 24, m_brushCyan.get());
            m_fontSmall->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
            DrawBar(cx - 120, cy + 58, 240, 12, c.progress, m_brushCyan.get());
        }
        else if (m_scan > 0.5f)
        {
            m_fontSmall->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
            Text(m_scanUnlocked ? L"RESONANCE SCAN" : L"VISOR SCAN", m_fontSmall.get(), cx - 200, cy + 30, 400, 24, m_brushCyan.get());
            m_fontSmall->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
        }

        // Reconstruction timeline.
        if (m_reconstructing)
        {
            float bw = 700.0f, bx = (w - bw) * 0.5f, by = h * 0.6f;
            m_d2d->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(bx - 20, by - 46, bx + bw + 20, by + 40), 10.0f, 10.0f), m_brushPanel.get());
            Text(L"RECONSTRUCTION  ·  LT / RT scrub  ·  A mark the moment", m_fontSmall.get(), bx, by - 38, bw, 26, m_brushCyan.get());
            DrawBar(bx, by, bw, 16, m_reconT, m_brushGold.get());
        }

        // Health and abilities, bottom left.
        float bx = w * 0.06f, by = h * 0.94f - 104.0f;
        m_d2d->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(bx, by - 8, bx + 470, by + 104), 10.0f, 10.0f), m_brushPanel.get());
        Text(L"XiRo · Unit 01", m_fontSmall.get(), bx + 14, by - 2, 300, 24, m_brushCyan.get());
        DrawBar(bx + 14, by + 24, 440, 14, m_health / 100.0f, m_health > 35.0f ? m_brushCyan.get() : m_brushRed.get());
        wchar_t abil[200];
        swprintf_s(abil, L"LB Foresight %s    LT Veil %s    RT Shadowline %s",
            m_foresight > 0.0f ? L"●" : (m_foresightCooldown > 0.0f ? L"○" : L"●"),
            m_veil > 0.5f ? L"on" : L"–",
            m_anchorTarget >= 0 ? L"●" : L"○");
        Text(abil, m_fontSmall.get(), bx + 14, by + 46, 450, 24, m_brushText.get());
        DrawBar(bx + 14, by + 76, 140, 8, m_foresight > 0.0f ? m_foresight / 3.0f : 1.0f - m_foresightCooldown / 10.0f, m_brushCyan.get());

        // Boss, top centre.
        const wchar_t* boss = nullptr;
        float bossValue = 0.0f;
        const wchar_t* phase = L"";
        if (m_cantor.alive && m_cantor.y < 30.0f) { boss = L"CANTOR"; bossValue = m_cantor.hp / 14.0f; }
        if (m_chapter == 2 && m_omen.phase >= 1 && m_omen.phase <= 3)
        {
            boss = L"SOVEREIGN OMEN · THE CONDUCTOR";
            if (m_omen.phase == 1) { phase = L"Phase 1 · The Lances"; bossValue = 1.0f - m_omen.handHits / 9.0f; }
            if (m_omen.phase == 2) { phase = L"Phase 2 · The Mirror Chorus"; bossValue = 0.67f - m_omen.trueHits / 9.0f; }
            if (m_omen.phase == 3) { phase = L"Phase 3 · Overclock"; bossValue = 0.34f - m_omen.heartHits / 18.0f; }
        }
        if (boss)
        {
            float ww = 760.0f, wx = (w - ww) * 0.5f, wy = h * 0.06f;
            m_fontSmall->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
            Text(boss, m_fontSmall.get(), wx, wy, ww, 24, m_brushGold.get());
            DrawBar(wx, wy + 28, ww, 14, bossValue, m_brushGold.get());
            Text(phase, m_fontSmall.get(), wx, wy + 46, ww, 24, m_brushText.get());
            m_fontSmall->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
        }
        if (m_chapter == 2 && m_omen.phase == 3)
        {
            float ww = 420.0f, wx = (w - ww) * 0.5f, wy = h * 0.62f;
            m_fontSmall->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
            Text(m_omen.overclocked ? L"OVERCLOCK · strike the heart" : (m_omen.meter >= 1.0f ? L"LANTERN CORE FULL · press RB" : L"The city is singing back..."),
                 m_fontSmall.get(), wx, wy - 28, ww, 24, m_brushGold.get());
            m_fontSmall->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
            DrawBar(wx, wy, ww, 12, m_omen.overclocked ? 1.0f : m_omen.meter, m_brushGold.get());
        }
    }

    void Game::DrawTitle(float w, float h)
    {
        Text(L"XiRo", m_fontHuge.get(), 0, h * 0.16f, w, 100, m_brushCyan.get());
        m_fontTitle->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        Text(L"LANTERN OVER VICTORIA", m_fontTitle.get(), 0, h * 0.16f + 96, w, 44, m_brushGold.get());
        m_fontTitle->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
        m_fontSmall->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        Text(L"A first-person story in the holographic desk world · Hong Kong, 2187", m_fontSmall.get(), 0, h * 0.16f + 146, w, 26, m_brushText.get());

        wchar_t items[3][160];
        swprintf_s(items[0], L"New game");
        swprintf_s(items[1], L"Continue: %s", ChapterName(m_unlocked));
        swprintf_s(items[2], L"Settings and accessibility");
        float y = h * 0.52f;
        m_fontCentre->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        for (int i = 0; i < 3; ++i)
        {
            bool sel = i == m_menu;
            if (sel) m_d2d->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(w * 0.5f - 330, y + i * 56 - 6, w * 0.5f + 330, y + i * 56 + 40), 8.0f, 8.0f), m_brushPanel.get());
            Text(items[i], m_fontCentre.get(), 0, y + i * 56, w, 40, sel ? m_brushGold.get() : m_brushText.get());
        }
        m_fontCentre->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP);
        wchar_t foot[300];
        swprintf_s(foot, L"A select      %s \u00B7 output %ux%u \u00B7 render %ux%u (%.0f%%) \u00B7 %.0f fps",
            m_deviceName, m_width, m_height, m_renderW, m_renderH, m_renderScale * 100.0f, m_fps);
        Text(foot, m_fontSmall.get(), 0, h * 0.86f, w, 26, m_brushDim.get());
        Text(L"Story from Xi's script \u00B7 contains graphic violence and gore", m_fontSmall.get(), 0, h * 0.86f + 30, w, 26, m_brushDim.get());
        m_fontSmall->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
    }

    void Game::DrawPause(float w, float h)
    {
        m_d2d->FillRectangle(D2D1::RectF(0, 0, w, h), m_brushPanel.get());
        m_fontTitle->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        Text(L"PAUSED", m_fontTitle.get(), 0, h * 0.2f, w, 44, m_brushGold.get());
        m_fontTitle->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
        wchar_t items[5][160];
        swprintf_s(items[0], L"Resume");
        swprintf_s(items[1], L"Restart chapter");
        swprintf_s(items[2], L"Chapter: %s", ChapterName(m_chapter));
        swprintf_s(items[3], L"Settings and accessibility");
        swprintf_s(items[4], L"Quit to title");
        float y = h * 0.32f;
        if (m_controllerLost)
        {
            m_fontCentre->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
            Text(m_hasController ? L"Controller connected. Press B to continue." : L"Controller disconnected. Reconnect it to continue.",
                 m_fontCentre.get(), 0, h * 0.26f, w, 40, m_brushRed.get());
        }
        m_fontCentre->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        for (int i = 0; i < 5; ++i)
        {
            bool sel = i == m_menu;
            if (sel) m_d2d->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(w * 0.5f - 330, y + i * 54 - 6, w * 0.5f + 330, y + i * 54 + 38), 8.0f, 8.0f), m_brushBlack.get());
            Text(items[i], m_fontCentre.get(), 0, y + i * 54, w, 40, sel ? m_brushGold.get() : m_brushText.get());
        }
        m_fontCentre->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP);

        wchar_t help[800];
        swprintf_s(help,
            L"LS move · click LS sprint · RS look · A jump · B dodge · X Kinetic Tanto\n"
            L"RT Shadowline to the marked anchor · LB Foresight · hold LT still: Mirror Veil · D-pad down: scan on/off\n"
            L"Y fly (A up, B down) · A twice: super jump · D-pad up: dirt bike\n"
            L"RB kick (Overclock when the Lantern Core is full) · View first/third person · Menu pause\n"
            L"%s · %ux%u render (%.0f%%, %.0f to %.0f%%) · GPU %.1f ms · %.0f fps",
            m_deviceName, m_renderW, m_renderH, m_renderScale * 100.0f, m_minScale * 100.0f, m_maxScale * 100.0f, m_gpuMs, m_fps);
        (void)0;
        m_fontSmall->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        Text(help, m_fontSmall.get(), 0, h * 0.70f, w, 160, m_brushDim.get());
        m_fontSmall->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
    }

    void Game::DrawInterludeCard(float w, float h)
    {
        int count = 0;
        const Line* line = InterludeLine(m_interlude, m_interludeLine, &count);
        if (!line) return;
        m_fontTitle->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        m_fontSmall->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        if (line->speaker == nullptr)
        {
            Text(line->text, m_fontTitle.get(), 0, h * 0.44f, w, 50, m_brushGold.get());
        }
        else if (m_subtitles > 0)
        {
            float bw = std::min(w * 0.72f, 1150.0f), bx = (w - bw) * 0.5f, by = h * 0.68f;
            m_d2d->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(bx, by, bx + bw, by + 150), 12.0f, 12.0f), m_brushBlack.get());
            if (line->speaker[0]) Text(line->speaker, m_fontSmall.get(), bx, by + 12, bw, 26, wcscmp(line->speaker, L"XiRo") == 0 ? m_brushCyan.get() : m_brushGold.get());
            Text(line->text, m_fontCentre.get(), bx + 24, by + 44, bw - 48, 104, m_brushText.get());
        }
        Text(L"A next  ·  Menu skip", m_fontSmall.get(), 0, h * 0.93f, w, 26, m_brushDim.get());
        m_fontTitle->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
        m_fontSmall->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
    }

    void Game::DrawChoice(float w, float h)
    {
        m_fontTitle->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        Text(L"What does protecting humanity really mean?", m_fontTitle.get(), 0, h * 0.22f, w, 50, m_brushGold.get());
        m_fontTitle->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
        float y = h * 0.38f;
        for (int i = 0; i < 3; ++i)
        {
            bool sel = i == m_choice;
            float bx = w * 0.5f - 520, by = y + i * 120;
            m_d2d->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(bx, by, bx + 1040, by + 100), 10.0f, 10.0f), sel ? m_brushBlack.get() : m_brushPanel.get());
            if (sel) m_d2d->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(bx, by, bx + 1040, by + 100), 10.0f, 10.0f), m_brushGold.get(), 2.0f);
            Text(EndingTitles[i], m_fontTitle.get(), bx + 28, by + 10, 1000, 44, sel ? m_brushGold.get() : m_brushText.get());
            Text(EndingChoices[i], m_fontText.get(), bx + 28, by + 56, 1000, 36, m_brushText.get());
        }
        m_fontSmall->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        Text(L"D-pad choose  ·  A decide", m_fontSmall.get(), 0, h * 0.9f, w, 26, m_brushDim.get());
        m_fontSmall->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
    }

    void Game::DrawEndingCard(float w, float h)
    {
        m_fontTitle->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        m_fontSmall->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        float bw = std::min(w * 0.72f, 1150.0f), bx = (w - bw) * 0.5f;
        if (m_state == State::Ending)
        {
            int e = std::clamp(m_ending, 0, 2);
            Text(EndingTitles[e], m_fontTitle.get(), 0, h * 0.62f, w, 50, m_brushGold.get());
            if (m_endingTime > 2.0f && m_subtitles > 0)
            {
                m_d2d->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(bx, h * 0.7f, bx + bw, h * 0.7f + 170), 12.0f, 12.0f), m_brushBlack.get());
                Text(EndingTexts[e], m_fontCentre.get(), bx + 24, h * 0.7f + 16, bw - 48, 150, m_brushText.get());
            }
        }
        else
        {
            if (m_endingTime < 11.0f)
            {
                Text(L"XiRo: Lantern Over Victoria", m_fontTitle.get(), 0, h * 0.3f, w, 50, m_brushCyan.get());
                Text(L"Story, script and XiRo by Xi", m_fontCentre.get(), 0, h * 0.3f + 70, w, 40, m_brushText.get());
                Text(L"Set inside the holographic Command Table", m_fontCentre.get(), 0, h * 0.3f + 116, w, 40, m_brushText.get());
                Text(L"Built for Xbox Developer Mode in C++ and DirectX 11", m_fontCentre.get(), 0, h * 0.3f + 162, w, 40, m_brushDim.get());
            }
            else if (m_subtitles > 0)
            {
                m_d2d->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(bx, h * 0.6f, bx + bw, h * 0.6f + 210), 12.0f, 12.0f), m_brushBlack.get());
                Text(L"A rooftop antenna in Kowloon. Ah Kit adjusts the dial. The static clears, and a single gold tone rings out from deep space. Then something wet clicks on the line.",
                     m_fontCentre.get(), bx + 24, h * 0.6f + 16, bw - 48, 110, m_brushText.get());
                Text(L"Ah Kit", m_fontSmall.get(), bx, h * 0.6f + 130, bw, 26, m_brushGold.get());
                Text(L"Lantern FM signing off... for now. Keep your lights on.", m_fontCentre.get(), bx + 24, h * 0.6f + 158, bw - 48, 44, m_brushText.get());
            }
        }
        Text(L"A skip", m_fontSmall.get(), 0, h * 0.94f, w, 26, m_brushDim.get());
        m_fontTitle->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
        m_fontSmall->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
    }

    void Game::DrawSettings(float w, float h)
    {
        m_d2d->FillRectangle(D2D1::RectF(0, 0, w, h), m_brushPanel.get());
        m_fontTitle->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        Text(L"SETTINGS AND ACCESSIBILITY", m_fontTitle.get(), 0, h * 0.1f, w, 44, m_brushGold.get());
        m_fontTitle->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
        int n = SettingsCount();
        float y = h * 0.2f;
        m_fontCentre->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        for (int i = 0; i < n; ++i)
        {
            wchar_t label[200];
            SettingLabel(i, label, 200);
            bool sel = i == m_settingsItem;
            if (sel) m_d2d->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(w * 0.5f - 470, y + i * 52 - 6, w * 0.5f + 470, y + i * 52 + 38), 8.0f, 8.0f), m_brushBlack.get());
            Text(label, m_fontCentre.get(), 0, y + i * 52, w, 40, sel ? m_brushGold.get() : m_brushText.get());
        }
        m_fontCentre->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP);
        m_fontSmall->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        Text(L"\u2191\u2193 choose  \u00B7  \u2190 \u2192 or A change  \u00B7  B back", m_fontSmall.get(), 0, h * 0.88f, w, 26, m_brushDim.get());
        m_fontSmall->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
    }
}

// XiRo: Sentinel - HUD, title screen, briefings, pause menu, results and credits.
// Drawn with Direct2D on the final image; in 3D modes once per eye, squeezed like the picture.
#include "pch.h"
#include "Game.h"

using namespace DirectX;
using namespace winrt;

namespace
{
    DirectX::XMFLOAT3 Add3(DirectX::XMFLOAT3 a, DirectX::XMFLOAT3 b) { return DirectX::XMFLOAT3(a.x + b.x, a.y + b.y, a.z + b.z); }
    DirectX::XMFLOAT3 Scale3(DirectX::XMFLOAT3 a, float s) { return DirectX::XMFLOAT3(a.x * s, a.y * s, a.z * s); }

    const wchar_t* WeaponNames[4] = { L"ARM BLASTER", L"ENERGY RIFLE", L"SWORD", L"NINJA STARS" };
}

namespace Sentinel
{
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
        float k = m_hudScale;
        float pw = static_cast<float>(m_width), ph = static_cast<float>(m_height);
        float w = pw / k, h = ph / k;
        D2D1::Matrix3x2F base = D2D1::Matrix3x2F::Scale(D2D1::SizeF(k, k));
        m_d2d->BeginDraw();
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
        case State::Briefing: DrawBriefing(w, h); break;
        case State::Paused: DrawPlayingHud(w, h, eyeShift); DrawPause(w, h); break;
        case State::Result: DrawResult(w, h); break;
        case State::Credits: DrawCredits(w, h); break;
        case State::Settings:
            if (m_settingsFrom == State::Paused) DrawPlayingHud(w, h, eyeShift);
            DrawSettings(w, h);
            return;
        default: DrawPlayingHud(w, h, eyeShift); break;
        }
        DrawVoicePanel(w, h);
        XiCrash::DrawNotice(m_d2d.get(), m_fontText.get(), m_brushPanel.get(), m_brushText.get(), m_brushCyan.get(), w, h);
    }

    void Game::DrawPlayingHud(float w, float h, float)
    {
        // Subtitles are off by default (the lines are voiced); Settings turns them on.
        if (!m_lines.empty() && m_subtitles > 0)
        {
            auto const& l = m_lines.front();
            float bw = std::min(w * 0.7f, 1100.0f), bh = m_subtitleLarge ? 150.0f : 118.0f;
            float bx = (w - bw) * 0.5f, by = h * 0.8f - bh;
            m_d2d->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(bx, by, bx + bw, by + bh), 10.0f, 10.0f), m_brushPanel.get());
            if (l.speaker && l.speaker[0])
            {
                m_fontSmall->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
                bool isXiRo = wcscmp(l.speaker, L"XiRo") == 0;
                bool isWarden = wcscmp(l.speaker, L"Warden") == 0;
                Text(l.speaker, m_fontSmall.get(), bx, by + 8, bw, 26, isXiRo ? m_brushCyan.get() : (isWarden ? m_brushRed.get() : m_brushGold.get()));
                m_fontSmall->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
            }
            Text(l.text, m_subtitleLarge ? m_fontSubtitleLarge.get() : m_fontCentre.get(), bx + 20, by + 34, bw - 40, bh - 36, m_brushText.get());
        }

        if (m_respawnTimer > 0.0f && m_health <= 0.0f)
            Text(L"SHELL BREACHED", m_fontHuge.get(), 0, h * 0.42f, w, 100, m_brushRed.get());

        // Crosshair: four ticks that open with spread, a hit marker, red over a machine.
        float cx = w * 0.5f, cy = h * 0.5f;
        if (m_hudForHeadset || m_camBlend > 0.3f)
        {
            float ax, ay;
            if (ProjectToScreen(Add3(m_camPos, Scale3(AimDirection(), 30.0f)), ax, ay)) { cx = ax; cy = ay; }
        }
        float dist = 0.0f; bool weak = false;
        bool onEnemy = RayEnemies(m_camPos, m_camFwd, 120.0f, dist, weak) >= 0;
        ID2D1SolidColorBrush* cross = onEnemy ? m_brushRed.get() : m_brushText.get();
        if (m_weapon == Weapon::Sword)
        {
            m_d2d->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), 14.0f, 14.0f), cross, 2.0f);
        }
        else
        {
            float gap = 6.0f + 500.0f * (m_spread + (m_weapon == Weapon::Rifle ? 0.01f : 0.004f)) * (1.0f - 0.7f * m_aim) + 10.0f * m_recoil;
            float len = 9.0f;
            m_d2d->DrawLine(D2D1::Point2F(cx - gap - len, cy), D2D1::Point2F(cx - gap, cy), cross, 2.0f);
            m_d2d->DrawLine(D2D1::Point2F(cx + gap, cy), D2D1::Point2F(cx + gap + len, cy), cross, 2.0f);
            m_d2d->DrawLine(D2D1::Point2F(cx, cy - gap - len), D2D1::Point2F(cx, cy - gap), cross, 2.0f);
            m_d2d->DrawLine(D2D1::Point2F(cx, cy + gap), D2D1::Point2F(cx, cy + gap + len), cross, 2.0f);
            m_d2d->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), 1.6f, 1.6f), cross);
        }
        if (m_hitMarker > 0.0f)
        {
            float s = 8.0f + 6.0f * m_hitMarker;
            ID2D1SolidColorBrush* b = m_hitWeak ? m_brushGold.get() : m_brushText.get();
            m_d2d->DrawLine(D2D1::Point2F(cx - s, cy - s), D2D1::Point2F(cx - s * 0.4f, cy - s * 0.4f), b, 2.5f);
            m_d2d->DrawLine(D2D1::Point2F(cx + s, cy - s), D2D1::Point2F(cx + s * 0.4f, cy - s * 0.4f), b, 2.5f);
            m_d2d->DrawLine(D2D1::Point2F(cx - s, cy + s), D2D1::Point2F(cx - s * 0.4f, cy + s * 0.4f), b, 2.5f);
            m_d2d->DrawLine(D2D1::Point2F(cx + s, cy + s), D2D1::Point2F(cx + s * 0.4f, cy + s * 0.4f), b, 2.5f);
        }

        // Where a hit came from: a red arc around the crosshair.
        if (m_hurtShow > 0.0f)
        {
            float a = m_hurtYaw;
            float r = 120.0f;
            D2D1_POINT_2F p0 = D2D1::Point2F(cx + std::sin(a - 0.25f) * r, cy - std::cos(a - 0.25f) * r);
            D2D1_POINT_2F p1 = D2D1::Point2F(cx + std::sin(a) * (r + 18.0f), cy - std::cos(a) * (r + 18.0f));
            D2D1_POINT_2F p2 = D2D1::Point2F(cx + std::sin(a + 0.25f) * r, cy - std::cos(a + 0.25f) * r);
            m_d2d->DrawLine(p0, p1, m_brushRed.get(), 4.0f);
            m_d2d->DrawLine(p1, p2, m_brushRed.get(), 4.0f);
        }

        if (!m_showHud) return;

        // Marked machines (visor pulse or recently hit): red diamonds, and the objective marker.
        for (auto const& e : m_enemies)
        {
            if (!e.alive || e.marked <= 0.0f) continue;
            float sx, sy;
            XMFLOAT3 top = EnemyCentre(e);
            top.y += EnemyRadius(e) + 0.4f;
            if (!ProjectToScreen(top, sx, sy)) continue;
            float s = e.kind == EnemyKind::Warden ? 14.0f : 8.0f;
            D2D1_POINT_2F pts[4] = { { sx, sy - s }, { sx + s, sy }, { sx, sy + s }, { sx - s, sy } };
            for (int i = 0; i < 4; ++i) m_d2d->DrawLine(pts[i], pts[(i + 1) % 4], m_brushRed.get(), 2.0f);
            if (e.kind != EnemyKind::Warden)
            {
                float bw = 40.0f;
                DrawBar(sx - bw * 0.5f, sy - s - 12.0f, bw, 6.0f, e.hp / e.maxHp, m_brushRed.get());
            }
        }
        if (m_hasMarker)
        {
            float sx, sy;
            if (ProjectToScreen(m_marker, sx, sy))
            {
                D2D1_POINT_2F pts[4] = { { sx, sy - 16 }, { sx + 16, sy }, { sx, sy + 16 }, { sx - 16, sy } };
                for (int i = 0; i < 4; ++i) m_d2d->DrawLine(pts[i], pts[(i + 1) % 4], m_brushGold.get(), 2.5f);
                wchar_t d[32];
                float metres = std::sqrt((m_marker.x - m_pos.x) * (m_marker.x - m_pos.x) + (m_marker.z - m_pos.z) * (m_marker.z - m_pos.z));
                swprintf_s(d, L"%.0f m", metres);
                Text(d, m_fontSmall.get(), sx + 20, sy - 12, 100, 24, m_brushGold.get());
            }
        }

        // Objective, top left (inside the title-safe area).
        float x = w * 0.06f, y = h * 0.06f;
        m_d2d->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(x, y, x + 640, y + 104), 10.0f, 10.0f), m_brushPanel.get());
        Text(ModeName(), m_fontSmall.get(), x + 18, y + 10, 600, 26, m_objectiveFlash > 0.0f && std::fmod(m_time, 0.4f) < 0.2f ? m_brushText.get() : m_brushGold.get());
        Text(m_objective, m_fontText.get(), x + 18, y + 38, 610, 64, m_brushText.get());

        // Score, wave, timer: top centre.
        {
            wchar_t top[160];
            if (m_playMode == Mode::Waves) swprintf_s(top, L"WAVE %d   ·   SCORE %d", std::max(1, m_wave), m_score);
            else if (m_playMode == Mode::Range) swprintf_s(top, L"%.1f s   ·   SCORE %d%s", m_rangeTime, m_score, m_combo > 1 ? L"" : L"");
            else swprintf_s(top, L"SCORE %d   ·   %d DOWN", m_score, m_kills);
            m_fontText->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
            Text(top, m_fontText.get(), 0, h * 0.06f, w, 30, m_brushText.get());
            if (m_combo > 1)
            {
                wchar_t combo[40];
                swprintf_s(combo, L"COMBO x%d", m_combo);
                Text(combo, m_fontText.get(), 0, h * 0.06f + 30, w, 30, m_brushGold.get());
            }
            m_fontText->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
        }

        // The Warden's armour, under that.
        for (auto const& e : m_enemies)
        {
            if (!e.alive || e.kind != EnemyKind::Warden) continue;
            float ww = 760.0f, wx = (w - ww) * 0.5f, wy = h * 0.06f + 70.0f;
            m_fontSmall->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
            Text(e.coreOpen > 0.3f ? L"THE WARDEN · CORE OPEN" : L"THE WARDEN", m_fontSmall.get(), wx, wy, ww, 24, e.coreOpen > 0.3f ? m_brushGold.get() : m_brushRed.get());
            DrawBar(wx, wy + 28, ww, 14, e.hp / e.maxHp, m_brushRed.get());
            m_fontSmall->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
            break;
        }

        // Shell, bottom left.
        float bx = w * 0.06f, by = h * 0.94f - 84.0f;
        m_d2d->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(bx, by - 8, bx + 420, by + 84), 10.0f, 10.0f), m_brushPanel.get());
        Text(L"XiRo · SENTINEL", m_fontSmall.get(), bx + 14, by - 2, 300, 24, m_brushCyan.get());
        DrawBar(bx + 14, by + 24, 390, 16, m_health / 100.0f, m_health > 35.0f ? m_brushCyan.get() : m_brushRed.get());
        wchar_t extra[160];
        swprintf_s(extra, L"D-pad ↓ visor %s    Y fly    ↑ bike", m_visorCooldown > 0.0f ? L"○" : L"●");
        Text(extra, m_fontSmall.get(), bx + 14, by + 48, 400, 24, m_brushDim.get());

        // Weapon, bottom right.
        float rx = w * 0.94f - 420.0f, ry = h * 0.94f - 84.0f;
        m_d2d->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(rx, ry - 8, rx + 420, ry + 84), 10.0f, 10.0f), m_brushPanel.get());
        Text(WeaponNames[static_cast<int>(m_weapon)], m_fontSmall.get(), rx + 14, ry - 2, 260, 24, m_brushGold.get());
        wchar_t ammo[120];
        switch (m_weapon)
        {
        case Weapon::Blaster:
            Text(m_overheated ? L"OVERHEATED" : L"HEAT", m_fontSmall.get(), rx + 280, ry - 2, 130, 24, m_overheated ? m_brushRed.get() : m_brushDim.get());
            DrawBar(rx + 14, ry + 24, 390, 16, m_heat, m_overheated || m_heat > 0.8f ? m_brushRed.get() : m_brushCyan.get());
            break;
        case Weapon::Rifle:
            if (m_reload >= 0.0f) { swprintf_s(ammo, L"RELOADING"); DrawBar(rx + 14, ry + 24, 390, 16, m_reload, m_brushGold.get()); }
            else { swprintf_s(ammo, L"%d / %d", m_clip, m_cells); DrawBar(rx + 14, ry + 24, 390, 16, static_cast<float>(m_clip) / ClipSize, m_clip < 8 ? m_brushRed.get() : m_brushGreen.get()); }
            Text(ammo, m_fontSmall.get(), rx + 260, ry - 2, 150, 24, m_brushText.get());
            break;
        case Weapon::Sword:
            Text(L"X / RT cut · knocks bolts back", m_fontSmall.get(), rx + 14, ry + 22, 400, 24, m_brushText.get());
            break;
        default:
            break;
        }
        wchar_t stars[80];
        swprintf_s(stars, L"✦ %d   LB star   RB next weapon", m_starCount);
        Text(stars, m_fontSmall.get(), rx + 14, ry + 48, 400, 24, m_weapon == Weapon::Stars ? m_brushGold.get() : m_brushDim.get());
    }

    void Game::DrawTitle(float w, float h)
    {
        Text(L"XiRo", m_fontHuge.get(), 0, h * 0.14f, w, 100, m_brushCyan.get());
        m_fontTitle->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        Text(L"SENTINEL", m_fontTitle.get(), 0, h * 0.14f + 96, w, 44, m_brushGold.get());
        m_fontTitle->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
        m_fontSmall->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        Text(L"A XiRo-VR first-person shooter · Xi World at night", m_fontSmall.get(), 0, h * 0.14f + 146, w, 26, m_brushText.get());

        wchar_t items[4][160];
        int pick = std::min(m_titleMode, std::min(2, m_unlocked));
        swprintf_s(items[0], L"Campaign: ← %s →", MissionName(pick));
        if (m_bestWave > 0) swprintf_s(items[1], L"Wave defense · best wave %d", m_bestWave);
        else swprintf_s(items[1], L"Wave defense");
        if (m_bestRange > 0) swprintf_s(items[2], L"Target range · best %d", m_bestRange);
        else swprintf_s(items[2], L"Target range");
        swprintf_s(items[3], L"Settings and accessibility");
        float y = h * 0.5f;
        m_fontCentre->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        for (int i = 0; i < 4; ++i)
        {
            bool sel = i == m_menu;
            if (sel) m_d2d->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(w * 0.5f - 360, y + i * 56 - 6, w * 0.5f + 360, y + i * 56 + 40), 8.0f, 8.0f), m_brushPanel.get());
            Text(items[i], m_fontCentre.get(), 0, y + i * 56, w, 40, sel ? m_brushGold.get() : m_brushText.get());
        }
        m_fontCentre->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP);
        wchar_t foot[300];
        swprintf_s(foot, L"A select      %s · output %ux%u · render %ux%u (%.0f%%) · %.0f fps · Tripo models: %d of 9",
            m_deviceName, m_width, m_height, m_renderW, m_renderH, m_renderScale * 100.0f, m_fps, m_modelCount);
        Text(foot, m_fontSmall.get(), 0, h * 0.88f, w, 26, m_brushDim.get());
        Text(L"XiRo and Xi World by Xi · machines only, no people are harmed", m_fontSmall.get(), 0, h * 0.88f + 30, w, 26, m_brushDim.get());
        m_fontSmall->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
    }

    void Game::DrawBriefing(float w, float h)
    {
        m_fontTitle->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        m_fontSmall->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        Text(ModeName(), m_fontTitle.get(), 0, h * 0.2f, w, 50, m_brushGold.get());
        float bw = std::min(w * 0.7f, 1100.0f), bx = (w - bw) * 0.5f, by = h * 0.32f;
        m_d2d->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(bx, by, bx + bw, by + 300), 12.0f, 12.0f), m_brushPanel.get());
        int count = 0;
        Line const* lines = BriefingLines(count);
        float y = by + 20.0f;
        for (int i = 0; i < count; ++i)
        {
            Text(lines[i].speaker, m_fontSmall.get(), bx, y, bw, 24, wcscmp(lines[i].speaker, L"XiRo") == 0 ? m_brushCyan.get() : m_brushGold.get());
            m_fontText->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
            Text(lines[i].text, m_fontText.get(), bx + 24, y + 26, bw - 48, 60, m_brushText.get());
            m_fontText->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
            y += 92.0f;
        }
        Text(L"A start  ·  B back", m_fontSmall.get(), 0, h * 0.86f, w, 26, m_brushText.get());
        Text(L"RT fire · LT aim · RB next weapon · LB ninja star · X sword · D-pad → reload · D-pad ↓ visor pulse · A jump (twice: super jump) · B dodge · Y fly · D-pad ↑ bike",
             m_fontSmall.get(), w * 0.1f, h * 0.9f, w * 0.8f, 52, m_brushDim.get());
        m_fontTitle->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
        m_fontSmall->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
    }

    void Game::DrawPause(float w, float h)
    {
        m_d2d->FillRectangle(D2D1::RectF(0, 0, w, h), m_brushPanel.get());
        m_fontTitle->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        Text(L"PAUSED", m_fontTitle.get(), 0, h * 0.2f, w, 44, m_brushGold.get());
        m_fontTitle->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
        const wchar_t* items[4] = { L"Resume", L"Restart", L"Settings and accessibility", L"Quit to title" };
        float y = h * 0.32f;
        m_fontCentre->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        if (m_controllerLost)
            Text(m_hasController ? L"Controller connected. Press B to continue." : L"Controller disconnected. Reconnect it to continue.",
                 m_fontCentre.get(), 0, h * 0.26f, w, 40, m_brushRed.get());
        for (int i = 0; i < 4; ++i)
        {
            bool sel = i == m_menu;
            if (sel) m_d2d->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(w * 0.5f - 330, y + i * 54 - 6, w * 0.5f + 330, y + i * 54 + 38), 8.0f, 8.0f), m_brushBlack.get());
            Text(items[i], m_fontCentre.get(), 0, y + i * 54, w, 40, sel ? m_brushGold.get() : m_brushText.get());
        }
        m_fontCentre->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP);
        wchar_t help[900];
        swprintf_s(help,
            L"Controller: LS move · click LS sprint · RS look · RT fire · LT aim down the sights · RB next weapon · LB throw a ninja star\n"
            L"X sword (knocks bolts back) · D-pad → reload · D-pad ↓ visor pulse · A jump, twice for a super jump · B dodge · Y fly · D-pad ↑ bike · View first/third person\n"
            L"Keyboard and mouse: WASD move · mouse look · left click fire · right click aim · 1-4 weapons · wheel / C next weapon · Z star · E sword\n"
            L"R reload · G visor · Space jump · Q dodge · F fly · B bike · Shift sprint · Tab camera · H headset · Home recenter · Enter pause\n"
            L"%s · %ux%u render (%.0f%%) · GPU %.1f ms · %.0f fps",
            m_deviceName, m_renderW, m_renderH, m_renderScale * 100.0f, m_gpuMs, m_fps);
        m_fontSmall->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        Text(help, m_fontSmall.get(), w * 0.05f, h * 0.62f, w * 0.9f, 200, m_brushDim.get());
        m_fontSmall->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
    }

    void Game::DrawResult(float w, float h)
    {
        m_d2d->FillRectangle(D2D1::RectF(0, 0, w, h), m_brushPanel.get());
        Text(m_resultTitle, m_fontHuge.get(), 0, h * 0.26f, w, 100, m_resultSuccess ? m_brushGold.get() : m_brushRed.get());
        Text(m_resultDetail.c_str(), m_fontCentre.get(), w * 0.15f, h * 0.42f, w * 0.7f, 80, m_brushText.get());
        wchar_t stats[200];
        int acc = m_shotsFired > 0 ? m_shotsHit * 100 / m_shotsFired : 0;
        swprintf_s(stats, L"Machines down %d · accuracy %d%% · score %d%s", m_kills, acc, m_score, m_newBest ? L" · new best!" : L"");
        Text(stats, m_fontCentre.get(), 0, h * 0.54f, w, 40, m_newBest ? m_brushGold.get() : m_brushDim.get());
        const wchar_t* next = L"A play again  ·  B title";
        if (m_playMode == Mode::Campaign && m_resultSuccess) next = m_mission >= 2 ? L"A credits  ·  B title" : L"A next mission  ·  B title";
        else if (m_playMode == Mode::Campaign) next = L"A try again  ·  B title";
        if (m_resultTime > 1.0f) Text(next, m_fontCentre.get(), 0, h * 0.7f, w, 40, m_brushText.get());
    }

    void Game::DrawCredits(float w, float h)
    {
        m_fontTitle->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        Text(L"XiRo: Sentinel", m_fontTitle.get(), 0, h * 0.3f, w, 50, m_brushCyan.get());
        Text(L"XiRo, Xi World and the game by Xi · King Ximan", m_fontCentre.get(), 0, h * 0.3f + 70, w, 40, m_brushText.get());
        Text(L"Built in C++ and DirectX 11 for Xbox Developer Mode and Windows PCs", m_fontCentre.get(), 0, h * 0.3f + 116, w, 40, m_brushDim.get());
        Text(L"Xi World sleeps safe tonight.", m_fontCentre.get(), 0, h * 0.3f + 180, w, 40, m_brushGold.get());
        Text(L"A skip", m_fontCentre.get(), 0, h * 0.9f, w, 40, m_brushDim.get());
        m_fontTitle->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
    }

    void Game::DrawSettings(float w, float h)
    {
        m_d2d->FillRectangle(D2D1::RectF(0, 0, w, h), m_brushPanel.get());
        m_fontTitle->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        Text(L"SETTINGS AND ACCESSIBILITY", m_fontTitle.get(), 0, h * 0.08f, w, 44, m_brushGold.get());
        m_fontTitle->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
        int n = SettingsCount();
        float y = h * 0.17f;
        m_fontCentre->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        for (int i = 0; i < n; ++i)
        {
            wchar_t label[200];
            SettingLabel(i, label, 200);
            bool sel = i == m_settingsItem;
            if (sel) m_d2d->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(w * 0.5f - 480, y + i * 50 - 6, w * 0.5f + 480, y + i * 50 + 38), 8.0f, 8.0f), m_brushBlack.get());
            Text(label, m_fontCentre.get(), 0, y + i * 50, w, 40, sel ? m_brushGold.get() : m_brushText.get());
        }
        m_fontCentre->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP);
        m_fontSmall->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        Text(L"↑↓ choose  ·  ← → or A change  ·  B back", m_fontSmall.get(), 0, h * 0.92f, w, 26, m_brushDim.get());
        m_fontSmall->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
    }
}

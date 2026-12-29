// XiRo: Redline - the HUD and menus, drawn with Direct2D over the finished picture. Laid out for
// 1080 lines and scaled to the output (1440p on a Series S, 4K on a Series X).
#include "pch.h"
#include "Game.h"

using namespace DirectX;
using namespace winrt;

namespace
{
    const wchar_t* GearText(int gear)
    {
        static const wchar_t* names[] = { L"R", L"N", L"1", L"2", L"3", L"4", L"5", L"6" };
        int i = std::clamp(gear + 1, 0, 7);
        return names[i];
    }
}

namespace Redline
{
    void Game::Text(const wchar_t* s, IDWriteTextFormat* fmt, float x, float y, float w, float h, ID2D1Brush* brush)
    {
        if (!s || !fmt || !brush) return;
        m_d2d->DrawText(s, static_cast<UINT32>(wcslen(s)), fmt, D2D1::RectF(x, y, x + w, y + h), brush);
    }

    void Game::Panel(float x, float y, float w, float h, ID2D1Brush* brush)
    {
        m_d2d->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(x, y, x + w, y + h), 10.0f, 10.0f), brush ? brush : m_brushPanel.get());
    }

    void Game::DrawHud()
    {
        if (!m_d2dTarget || !m_d2d) return;
        float k = m_hudScale;
        float pw = static_cast<float>(m_width), ph = static_cast<float>(m_height);
        float w = pw / k, h = ph / k;
        D2D1::Matrix3x2F base = D2D1::Matrix3x2F::Scale(D2D1::SizeF(k, k));
        m_d2d->BeginDraw();
        // With the headset on, the monitor shows one eye, so the HUD is drawn once (no 3D split).
        StereoMode mode = m_xrFrame ? StereoMode::Mono : m_stereo;
        switch (mode)
        {
        case StereoMode::SideBySide:
            m_d2d->SetTransform(base * D2D1::Matrix3x2F::Scale(D2D1::SizeF(0.5f, 1.0f)));
            DrawHudPanel(w, h);
            m_d2d->SetTransform(base * D2D1::Matrix3x2F::Scale(D2D1::SizeF(0.5f, 1.0f)) * D2D1::Matrix3x2F::Translation(pw * 0.5f, 0.0f));
            DrawHudPanel(w, h);
            break;
        case StereoMode::TopBottom:
            m_d2d->SetTransform(base * D2D1::Matrix3x2F::Scale(D2D1::SizeF(1.0f, 0.5f)));
            DrawHudPanel(w, h);
            m_d2d->SetTransform(base * D2D1::Matrix3x2F::Scale(D2D1::SizeF(1.0f, 0.5f)) * D2D1::Matrix3x2F::Translation(0.0f, ph * 0.5f));
            DrawHudPanel(w, h);
            break;
        default:
            m_d2d->SetTransform(base);
            DrawHudPanel(w, h);
            break;
        }
        m_d2d->SetTransform(base);
        XiCrash::DrawNotice(m_d2d.get(), m_fontSmall.get(), m_brushPanel.get(), m_brushText.get(), m_brushAccent.get(), w, h);
        m_d2d->SetTransform(D2D1::Matrix3x2F::Identity());
        HRESULT hr = m_d2d->EndDraw();
        if (hr != D2DERR_RECREATE_TARGET) check_hresult(hr);
    }

    void Game::DrawHudPanel(float w, float h)
    {
        wchar_t buf[256];
        switch (m_screen)
        {
        case Screen::Title:
        {
            float y = h * 0.24f;
            Text(L"XiRo", m_fontBig.get(), 0, y, w, 70, m_brushText.get());
            Text(L"REDLINE", m_fontHuge.get(), 0, y + 56, w, 120, m_brushAccent.get());
            Text(L"Bike, street car or hover racer. Victoria Harbour, Xi World, the Ridge.", m_fontCentre.get(), w * 0.15f, y + 190, w * 0.7f, 40, m_brushDim.get());
            float pulse = 0.55f + 0.45f * std::sin(m_titleTime * 3.0f);
            m_brushText->SetOpacity(pulse);
            Text(L"Press A, Enter or a wheel button", m_fontCentre.get(), 0, h * 0.72f, w, 40, m_brushText.get());
            m_brushText->SetOpacity(1.0f);
            std::wstring dev = m_input.DeviceText();
            Text(dev.c_str(), m_fontCentre.get(), w * 0.1f, h * 0.86f, w * 0.8f, 40, m_brushDim.get());
            break;
        }
        case Screen::Main:
        {
            std::vector<std::wstring> items = { L"Quick race", L"Time trial", L"Championship", L"Settings", L"Tripo models" };
            static const wchar_t* about[5] = {
                L"Race computer drivers on any track, as many laps as you like.",
                L"Set your best lap on your own. Your best lap comes back as a ghost to beat.",
                L"Three races, one on each track, against seven drivers. Points decide it.",
                L"Camera, gearbox, wheel, force feedback, 3D screens and the PC headset.",
                L"See which of your Tripo 3D models are in the game, and load new ones." };
            DrawMenu(w, h, L"XiRo: Redline", items, m_menu, about[std::clamp(m_menu, 0, 4)]);
            break;
        }
        case Screen::Vehicle:
        case Screen::Track:
        {
            bool veh = m_screen == Screen::Vehicle;
            Text(veh ? L"Choose your vehicle" : L"Choose the track", m_fontBig.get(), 0, h * 0.12f, w, 70, m_brushText.get());
            float cw = 470.0f, ch = 300.0f, gap = 40.0f;
            float x0 = (w - cw * 3 - gap * 2) * 0.5f, y0 = h * 0.58f;
            for (int i = 0; i < 3; ++i)
            {
                float x = x0 + i * (cw + gap);
                bool on = i == m_menu;
                Panel(x, y0, cw, ch, on ? m_brushBlack.get() : m_brushPanel.get());
                if (on) m_d2d->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(x, y0, x + cw, y0 + ch), 10.0f, 10.0f), m_brushAccent.get(), 4.0f);
                if (veh)
                {
                    VehicleSpec const& s = Spec(static_cast<VehicleType>(i));
                    Text(s.name, m_fontTitle.get(), x + 24, y0 + 20, cw - 48, 44, on ? m_brushAccent.get() : m_brushText.get());
                    Text(s.blurb, m_fontSmall.get(), x + 24, y0 + 70, cw - 48, 70, m_brushDim.get());
                    float power = s.hover ? s.thrust / 18000.0f : s.peakTorque * s.gears[0] * s.finalDrive / s.wheelRadius / (s.mass * 9.81f) / 1.1f;
                    float grip = s.grip / 1.4f;
                    float light = 1.0f - std::min(1.0f, s.mass / 1600.0f);
                    const wchar_t* labels[3] = { L"Pull", L"Grip", L"Agility" };
                    float values[3] = { std::clamp(power, 0.15f, 1.0f), std::clamp(grip, 0.15f, 1.0f), std::clamp(light + 0.15f, 0.15f, 1.0f) };
                    for (int b = 0; b < 3; ++b)
                    {
                        float by = y0 + 160 + b * 40;
                        Text(labels[b], m_fontSmall.get(), x + 24, by, 120, 30, m_brushText.get());
                        m_d2d->FillRectangle(D2D1::RectF(x + 140, by + 6, x + cw - 30, by + 22), m_brushBlack.get());
                        m_d2d->FillRectangle(D2D1::RectF(x + 142, by + 8, x + 142 + (cw - 174) * values[b], by + 20), on ? m_brushAccent.get() : m_brushDim.get());
                    }
                }
                else
                {
                    TrackId id = static_cast<TrackId>(i);
                    Text(Track::Name(id), m_fontTitle.get(), x + 24, y0 + 20, cw - 48, 44, on ? m_brushAccent.get() : m_brushText.get());
                    Text(Track::Blurb(id), m_fontSmall.get(), x + 24, y0 + 70, cw - 48, 90, m_brushDim.get());
                    static const wchar_t* tk[3] = { L"harbour", L"city", L"ridge" };
                    static const wchar_t* vk[3] = { L"bike", L"car", L"hover" };
                    std::wstring key = std::wstring(tk[i]) + L"_" + vk[static_cast<int>(m_vehicle)];
                    auto rec = m_records.find(key);
                    std::wstring best = rec != m_records.end() && rec->second > 0.0f ? L"Your best lap: " + FormatTime(rec->second) : L"No lap set yet";
                    Text(best.c_str(), m_fontText.get(), x + 24, y0 + 200, cw - 48, 40, m_brushGold.get());
                    if (on && m_loadedTrack == id)
                    {
                        swprintf_s(buf, L"%.1f km a lap", m_track.Length() / 1000.0f);
                        Text(buf, m_fontSmall.get(), x + 24, y0 + 245, cw - 48, 30, m_brushDim.get());
                    }
                }
            }
            Text(L"Left / right to choose, A or Enter to go on, B or Esc to go back", m_fontCentre.get(), 0, h - 80, w, 40, m_brushDim.get());
            break;
        }
        case Screen::Setup:
        {
            std::vector<std::wstring> items;
            for (int i = 0; i < SetupCount(); ++i) { SetupLabel(i, buf, 256); items.push_back(buf); }
            static const wchar_t* modes[3] = { L"Quick race", L"Time trial", L"Championship" };
            std::wstring title = std::wstring(modes[static_cast<int>(m_mode)]) + L":  " + Spec(m_vehicle).name;
            std::wstring footer = m_mode == Mode::Championship
                ? std::wstring(L"Three races: Victoria Harbour, Xi World Streets, Ridge Run. 3 laps each.")
                : std::wstring(Track::Name(m_trackChoice)) + L".  Left / right change a setting.";
            DrawMenu(w, h, title.c_str(), items, m_menu, footer.c_str());
            break;
        }
        case Screen::Countdown:
        case Screen::Racing:
            DrawRaceHud(w, h);
            break;
        case Screen::Paused:
        {
            DrawRaceHud(w, h);
            std::vector<std::wstring> items = { L"Resume", L"Restart", L"Settings", L"Quit to the menu" };
            DrawMenu(w, h, L"Paused", items, m_menu, nullptr);
            break;
        }
        case Screen::Results: DrawResults(w, h); break;
        case Screen::Standings: DrawStandings(w, h); break;
        case Screen::Settings:
        {
            std::vector<std::wstring> items;
            for (int i = 0; i < SettingsCount(); ++i) { SettingLabel(i, buf, 256); items.push_back(buf); }
            std::wstring dev = m_input.DeviceText();
            DrawMenu(w, h, L"Settings", items, m_menu, dev.c_str());
            break;
        }
        case Screen::WheelSetup: DrawWheelSetup(w, h); break;
        case Screen::Models: DrawModels(w, h); break;
        default: break;
        }

        if (m_headsetNoteTime > 0.0f && !m_headsetNote.empty())
        {
            Panel(w * 0.2f, h - 170, w * 0.6f, 70);
            Text(m_headsetNote.c_str(), m_fontCentre.get(), w * 0.2f + 20, h - 158, w * 0.6f - 40, 60, m_brushText.get());
        }
        if (m_message > 0.0f && !m_messageText.empty() && m_screen != Screen::Racing && m_screen != Screen::Countdown)
        {
            Panel(w * 0.3f, 40, w * 0.4f, 60);
            Text(m_messageText.c_str(), m_fontCentre.get(), w * 0.3f, 52, w * 0.4f, 50, m_brushText.get());
        }
    }

    void Game::DrawMenu(float w, float h, const wchar_t* title, std::vector<std::wstring> const& items, int selected, const wchar_t* footer)
    {
        float rowH = 50.0f;
        float pw = 860.0f, ph = 120.0f + rowH * items.size() + (footer ? 90.0f : 20.0f);
        float x = (w - pw) * 0.5f, y = std::max(40.0f, (h - ph) * 0.5f);
        Panel(x, y, pw, ph);
        m_d2d->FillRectangle(D2D1::RectF(x, y, x + pw, y + 6), m_brushAccent.get());
        Text(title, m_fontTitle.get(), x + 36, y + 30, pw - 72, 50, m_brushText.get());
        for (size_t i = 0; i < items.size(); ++i)
        {
            float ry = y + 100 + rowH * i;
            bool on = static_cast<int>(i) == selected;
            if (on)
            {
                m_d2d->FillRectangle(D2D1::RectF(x + 20, ry - 4, x + pw - 20, ry + rowH - 8), m_brushBlack.get());
                m_d2d->FillRectangle(D2D1::RectF(x + 20, ry - 4, x + 28, ry + rowH - 8), m_brushAccent.get());
            }
            Text(items[i].c_str(), m_fontText.get(), x + 48, ry + 4, pw - 96, rowH, on ? m_brushText.get() : m_brushDim.get());
        }
        if (footer) Text(footer, m_fontSmall.get(), x + 36, y + ph - 80, pw - 72, 70, m_brushDim.get());
    }

    void Game::DrawRaceHud(float w, float h)
    {
        if (m_cars.empty()) return;
        Vehicle const& v = m_cars[0];
        VehicleSpec const& s = v.S();
        wchar_t buf[128];
        bool trial = m_mode == Mode::TimeTrial;

        // Top left: position, lap and times.
        Panel(30, 30, 380, trial ? 190.0f : 210.0f);
        if (!trial)
        {
            swprintf_s(buf, L"P%d", v.place);
            Text(buf, m_fontBig.get(), 30, 30, 170, 70, m_brushAccent.get());
            swprintf_s(buf, L"/ %d", static_cast<int>(m_cars.size()));
            Text(buf, m_fontTitle.get(), 170, 48, 120, 50, m_brushDim.get());
            int lap = std::clamp(v.lap, 1, m_laps);
            swprintf_s(buf, L"Lap %d / %d", lap, m_laps);
            Text(buf, m_fontText.get(), 50, 105, 330, 34, m_brushText.get());
        }
        else
        {
            swprintf_s(buf, L"Lap %d", std::max(1, v.lap));
            Text(buf, m_fontTitle.get(), 50, 42, 330, 44, m_brushText.get());
        }
        float ty = trial ? 95.0f : 140.0f;
        std::wstring now = L"Time  " + FormatTime(v.lap >= 1 ? v.lapTime : 0.0f);
        Text(now.c_str(), m_fontText.get(), 50, ty, 340, 32, m_brushText.get());
        float best = v.bestLap;
        auto rec = m_records.find(RecordKey());
        if (trial && rec != m_records.end() && rec->second > 0.0f) best = rec->second;
        std::wstring bestText = L"Best  " + (best > 0.0f ? FormatTime(best) : std::wstring(L"--"));
        Text(bestText.c_str(), m_fontText.get(), 50, ty + 34, 340, 32, m_bestFlash > 0.0f ? m_brushGold.get() : m_brushDim.get());
        if (trial && m_ghostBest.size() > 2 && v.lap >= 1)
        {
            std::wstring d = FormatTime(m_delta, true);
            Text(d.c_str(), m_fontTitle.get(), 260, 42, 150, 44, m_delta <= 0.0f ? m_brushGreen.get() : m_brushRed.get());
        }

        // Left: the order of the field (when racing others).
        if (!trial && m_order.size() > 1)
        {
            float y = 260.0f;
            size_t show = std::min<size_t>(m_order.size(), 8);
            Panel(30, y, 300, 14.0f + 30.0f * show);
            for (size_t i = 0; i < show; ++i)
            {
                int car = m_order[i];
                swprintf_s(buf, L"%zu  %s", i + 1, DriverName(car));
                Text(buf, m_fontSmall.get(), 50, y + 8 + 30.0f * i, 260, 28, car == 0 ? m_brushAccent.get() : m_brushText.get());
            }
        }

        // Bottom right: speed, gear, revs.
        float speed = v.Speed() * (m_units ? 2.23694f : 3.6f);
        float bx = w - 420, by = h - 220;
        Panel(bx, by, 390, 190);
        swprintf_s(buf, L"%d", static_cast<int>(speed + 0.5f));
        Text(buf, m_fontSpeed.get(), bx, by + 10, 250, 90, m_brushText.get());
        Text(m_units ? L"mph" : L"km/h", m_fontSmall.get(), bx + 260, by + 60, 100, 30, m_brushDim.get());
        if (!s.hover)
        {
            Text(GearText(v.gear), m_fontBig.get(), bx + 270, by - 6, 110, 70, v.rpm > s.redline * 0.92f ? m_brushRed.get() : m_brushAccent.get());
            float frac = std::clamp(v.rpm / s.redline, 0.0f, 1.0f);
            float rx = bx + 24, ry = by + 120, rw = 342, rh = 22;
            m_d2d->FillRectangle(D2D1::RectF(rx, ry, rx + rw, ry + rh), m_brushBlack.get());
            int segs = 24;
            for (int i = 0; i < segs; ++i)
            {
                float t0 = static_cast<float>(i) / segs;
                if (t0 > frac) break;
                ID2D1Brush* b = t0 > 0.85f ? m_brushRed.get() : (t0 > 0.7f ? m_brushGold.get() : m_brushGreen.get());
                float sx = rx + 3 + t0 * (rw - 6);
                m_d2d->FillRectangle(D2D1::RectF(sx, ry + 3, sx + (rw - 6) / segs - 2, ry + rh - 3), b);
            }
            swprintf_s(buf, L"%d rpm", static_cast<int>(v.rpm / 100.0f) * 100);
            Text(buf, m_fontSmall.get(), rx, ry + 26, 200, 28, m_brushDim.get());
            Text(m_manual ? L"manual" : L"auto", m_fontSmall.get(), rx + 220, ry + 26, 120, 28, m_brushDim.get());
        }
        else
        {
            float frac = std::clamp(v.throttle, 0.0f, 1.0f);
            float rx = bx + 24, ry = by + 120, rw = 342, rh = 22;
            m_d2d->FillRectangle(D2D1::RectF(rx, ry, rx + rw, ry + rh), m_brushBlack.get());
            m_d2d->FillRectangle(D2D1::RectF(rx + 3, ry + 3, rx + 3 + (rw - 6) * frac, ry + rh - 3), m_brushAccent.get());
            Text(L"thrust", m_fontSmall.get(), rx, ry + 26, 200, 28, m_brushDim.get());
        }

        if (m_showMap) DrawMap(w - 300, 30, 270);

        // Centre: the countdown, messages, wrong way.
        if (m_screen == Screen::Countdown)
        {
            int n = static_cast<int>(std::ceil(m_countdown));
            if (n >= 1 && n <= 3)
            {
                swprintf_s(buf, L"%d", n);
                Text(buf, m_fontHuge.get(), 0, h * 0.3f, w, 130, m_brushAccent.get());
            }
            static const wchar_t* modes[3] = { L"Quick race", L"Time trial", L"Championship" };
            std::wstring line = std::wstring(modes[static_cast<int>(m_mode)]) + L"  -  " + Track::Name(RaceTrack());
            if (m_mode == Mode::Championship) { swprintf_s(buf, L"  -  race %d of 3", m_round + 1); line += buf; }
            Text(line.c_str(), m_fontCentre.get(), 0, h * 0.3f + 140, w, 40, m_brushText.get());
        }
        else if (m_message > 0.0f && !m_messageText.empty())
        {
            Text(m_messageText.c_str(), m_fontBig.get(), 0, h * 0.26f, w, 80, m_brushText.get());
        }
        if (m_lapFlash > 0.0f && v.lastLap > 0.0f && m_message <= 0.0f)
        {
            std::wstring line = (m_bestFlash > 0.0f ? L"Best lap  " : L"Lap  ") + FormatTime(v.lastLap);
            Text(line.c_str(), m_fontBig.get(), 0, h * 0.26f, w, 80, m_bestFlash > 0.0f ? m_brushGold.get() : m_brushText.get());
        }
        if (m_wrongWay > 1.5f && std::fmod(m_time, 0.8f) < 0.5f)
            Text(L"WRONG WAY", m_fontBig.get(), 0, h * 0.4f, w, 80, m_brushRed.get());
        if (m_playerFinished && m_screen == Screen::Racing)
            Text(L"Waiting for the others to finish...", m_fontCentre.get(), 0, h * 0.5f, w, 40, m_brushDim.get());
    }

    void Game::DrawMap(float x, float y, float size)
    {
        auto const& o = m_track.outline;
        if (o.size() < 3) return;
        Panel(x, y, size, size);
        float spanX = m_track.mapMaxX - m_track.mapMinX, spanZ = m_track.mapMaxZ - m_track.mapMinZ;
        float span = std::max(std::max(spanX, spanZ), 1.0f);
        float pad = 18.0f, inner = size - pad * 2;
        float ox = x + pad + (inner - inner * spanX / span) * 0.5f;
        float oy = y + pad + (inner - inner * spanZ / span) * 0.5f;
        auto map = [&](float wx, float wz)
        {
            return D2D1::Point2F(ox + (wx - m_track.mapMinX) / span * inner, oy + (m_track.mapMaxZ - wz) / span * inner);
        };
        com_ptr<ID2D1Factory> factory;
        m_d2d->GetFactory(factory.put());
        com_ptr<ID2D1PathGeometry> path;
        if (SUCCEEDED(factory->CreatePathGeometry(path.put())))
        {
            com_ptr<ID2D1GeometrySink> sink;
            if (SUCCEEDED(path->Open(sink.put())))
            {
                sink->BeginFigure(map(o[0].x, o[0].y), D2D1_FIGURE_BEGIN_HOLLOW);
                for (size_t i = 1; i < o.size(); ++i) sink->AddLine(map(o[i].x, o[i].y));
                sink->EndFigure(D2D1_FIGURE_END_CLOSED);
                sink->Close();
                m_d2d->DrawGeometry(path.get(), m_brushBlack.get(), 9.0f);
                m_d2d->DrawGeometry(path.get(), m_brushDim.get(), 4.0f);
            }
        }
        // The start line.
        GridSlot g = m_track.Grid(0);
        (void)g;
        XMFLOAT3 s0 = m_track.PointAt(0.0f, 0.0f);
        D2D1_POINT_2F sp = map(s0.x, s0.z);
        m_d2d->FillRectangle(D2D1::RectF(sp.x - 4, sp.y - 4, sp.x + 4, sp.y + 4), m_brushWhite.get());
        for (size_t i = m_cars.size(); i-- > 0;)
        {
            Vehicle const& v = m_cars[i];
            D2D1_POINT_2F p = map(v.pos.x, v.pos.z);
            float r = i == 0 ? 8.0f : 5.5f;
            m_d2d->FillEllipse(D2D1::Ellipse(p, r + 2, r + 2), m_brushBlack.get());
            m_d2d->FillEllipse(D2D1::Ellipse(p, r, r), i == 0 ? m_brushAccent.get() : m_brushText.get());
        }
    }

    void Game::DrawResults(float w, float h)
    {
        wchar_t buf[160];
        bool trial = m_mode == Mode::TimeTrial;
        float pw = 1100.0f, rows = static_cast<float>(m_order.size());
        float ph = 220.0f + 44.0f * rows;
        float x = (w - pw) * 0.5f, y = std::max(30.0f, (h - ph) * 0.5f);
        Panel(x, y, pw, ph);
        m_d2d->FillRectangle(D2D1::RectF(x, y, x + pw, y + 6), m_brushAccent.get());
        std::wstring title = std::wstring(Track::Name(RaceTrack())) + (m_mode == Mode::Championship ? L"  -  championship race" : L"  -  results");
        Text(title.c_str(), m_fontTitle.get(), x + 36, y + 26, pw - 72, 50, m_brushText.get());
        float hy = y + 90;
        Text(L"Pos", m_fontSmall.get(), x + 40, hy, 80, 30, m_brushDim.get());
        Text(L"Driver", m_fontSmall.get(), x + 120, hy, 300, 30, m_brushDim.get());
        Text(L"Time", m_fontSmall.get(), x + 460, hy, 220, 30, m_brushDim.get());
        Text(L"Best lap", m_fontSmall.get(), x + 700, hy, 200, 30, m_brushDim.get());
        if (!trial) Text(L"Points", m_fontSmall.get(), x + 930, hy, 140, 30, m_brushDim.get());
        float winner = 0.0f;
        for (size_t i = 0; i < m_order.size(); ++i)
        {
            int car = m_order[i];
            Vehicle const& v = m_cars[static_cast<size_t>(car)];
            float ry = hy + 40 + 44.0f * i;
            ID2D1Brush* b = car == 0 ? m_brushAccent.get() : m_brushText.get();
            swprintf_s(buf, L"%zu", i + 1);
            Text(buf, m_fontText.get(), x + 40, ry, 80, 40, b);
            Text(DriverName(car), m_fontText.get(), x + 120, ry, 320, 40, b);
            std::wstring t;
            if (v.finished)
            {
                if (i == 0) { winner = v.finishTime; t = FormatTime(v.finishTime); }
                else t = FormatTime(v.finishTime - winner, true);
            }
            else t = L"still racing";
            Text(t.c_str(), m_fontText.get(), x + 460, ry, 220, 40, b);
            std::wstring bl = v.bestLap > 0.0f ? FormatTime(v.bestLap) : L"--";
            Text(bl.c_str(), m_fontText.get(), x + 700, ry, 200, 40, b);
            if (!trial && car < static_cast<int>(m_lastPoints.size()))
            {
                swprintf_s(buf, L"+%d", m_lastPoints[static_cast<size_t>(car)]);
                Text(buf, m_fontText.get(), x + 930, ry, 140, 40, b);
            }
        }
        const wchar_t* footer;
        if (m_mode == Mode::Championship) footer = L"A or Enter: the standings";
        else footer = m_menu == 0 ? L"> Race again      Main menu" : L"  Race again    > Main menu";
        Text(footer, m_fontCentre.get(), x, y + ph - 60, pw, 40, m_brushText.get());
    }

    void Game::DrawStandings(float w, float h)
    {
        wchar_t buf[160];
        std::vector<int> order;
        for (size_t i = 0; i < m_points.size(); ++i) order.push_back(static_cast<int>(i));
        std::stable_sort(order.begin(), order.end(), [&](int a, int b) { return m_points[static_cast<size_t>(a)] > m_points[static_cast<size_t>(b)]; });
        float pw = 760.0f, ph = 230.0f + 44.0f * order.size();
        float x = (w - pw) * 0.5f, y = std::max(30.0f, (h - ph) * 0.5f);
        Panel(x, y, pw, ph);
        m_d2d->FillRectangle(D2D1::RectF(x, y, x + pw, y + 6), m_brushGold.get());
        bool done = m_round >= 2;
        swprintf_s(buf, done ? L"Championship final standings" : L"Championship after race %d of 3", m_round + 1);
        Text(buf, m_fontTitle.get(), x + 36, y + 26, pw - 72, 50, m_brushText.get());
        for (size_t i = 0; i < order.size(); ++i)
        {
            int car = order[i];
            float ry = y + 100 + 44.0f * i;
            ID2D1Brush* b = car == 0 ? m_brushAccent.get() : (i == 0 && done ? m_brushGold.get() : m_brushText.get());
            swprintf_s(buf, L"%zu", i + 1);
            Text(buf, m_fontText.get(), x + 40, ry, 60, 40, b);
            Text(DriverName(car), m_fontText.get(), x + 110, ry, 360, 40, b);
            swprintf_s(buf, L"%d pts", m_points[static_cast<size_t>(car)]);
            Text(buf, m_fontText.get(), x + 520, ry, 200, 40, b);
        }
        if (done && !order.empty())
        {
            const wchar_t* line = order[0] == 0 ? L"You are the Redline champion." : L"Next time. Try a lower difficulty, or the time trial to learn the tracks.";
            Text(line, m_fontCentre.get(), x + 20, y + ph - 110, pw - 40, 40, order[0] == 0 ? m_brushGold.get() : m_brushDim.get());
        }
        Text(done ? L"A or Enter: main menu" : L"A or Enter: next race", m_fontCentre.get(), x, y + ph - 60, pw, 40, m_brushText.get());
    }

    void Game::DrawModels(float w, float h)
    {
        float pw = 1300.0f, ph = 640.0f;
        float x = (w - pw) * 0.5f, y = (h - ph) * 0.5f;
        Panel(x, y, pw, ph);
        m_d2d->FillRectangle(D2D1::RectF(x, y, x + pw, y + 6), m_brushAccent.get());
        Text(L"Tripo 3D models", m_fontTitle.get(), x + 36, y + 26, pw - 72, 50, m_brushText.get());
        Text(L"Put .glb files (glTF binary, without Draco compression) in the game's Models folder, then choose Reload. "
             L"The game sizes and places each model; the front should face +Z, or set a turn in models.txt.",
             m_fontSmall.get(), x + 36, y + 86, pw - 72, 70, m_brushDim.get());
        static const wchar_t* names[4] = { L"car.glb  (Redline GT)", L"bike.glb  (dirt bike)", L"hover.glb  (hover racer)", L"rider.glb  (XiRo seated, optional)" };
        ModelGpu const* slots[4] = { &m_tripo[1], &m_tripo[0], &m_tripo[2], &m_tripoRider };
        for (int i = 0; i < 4; ++i)
        {
            float ry = y + 175 + i * 80.0f;
            Text(names[i], m_fontText.get(), x + 36, ry, 460, 36, slots[i]->loaded ? m_brushGreen.get() : m_brushText.get());
            std::wstring st = slots[i]->status.empty() ? std::wstring(L"not found: the built-in model is used") : slots[i]->status;
            Text(st.c_str(), m_fontSmall.get(), x + 500, ry + 4, pw - 540, 70, m_brushDim.get());
        }
        std::wstring folder = LocalFolder();
        std::wstring where = L"Models folder: " + (folder.empty() ? std::wstring(L"LocalState") : folder) + L"\\Models";
        Text(where.c_str(), m_fontSmall.get(), x + 36, y + ph - 130, pw - 72, 60, m_brushText.get());
        Text(L"A or Enter: reload models      B or Esc: back", m_fontCentre.get(), x, y + ph - 60, pw, 40, m_brushText.get());
    }

    void Game::DrawWheelSetup(float w, float h)
    {
        float pw = 1000.0f, ph = 420.0f;
        float x = (w - pw) * 0.5f, y = (h - ph) * 0.5f;
        Panel(x, y, pw, ph);
        m_d2d->FillRectangle(D2D1::RectF(x, y, x + pw, y + 6), m_brushAccent.get());
        Text(L"Wheel setup", m_fontTitle.get(), x + 36, y + 26, pw - 72, 50, m_brushText.get());
        Text(L"For a wheel or pedals that Windows shows only as a plain game controller. Wheels that Windows "
             L"knows as racing wheels (and every wheel on Xbox) work without this.",
             m_fontSmall.get(), x + 36, y + 86, pw - 72, 70, m_brushDim.get());
        const wchar_t* step = m_input.SetupText();
        if (!m_input.SetupActive())
            step = m_input.HasPlainWheel() ? (m_input.plain.valid ? L"Your wheel and pedals are set up and saved." : L"Setup stopped. Nothing was changed.")
                                           : L"No wheel or pedals that need setting up were found. Plug one in and choose Wheel setup again.";
        Text(step, m_fontCentre.get(), x + 36, y + 180, pw - 72, 140, m_brushText.get());
        Text(m_input.SetupActive() ? L"A or Enter: next      B or Esc: back" : L"A or Enter: done", m_fontCentre.get(), x, y + ph - 60, pw, 40, m_brushDim.get());
    }
}

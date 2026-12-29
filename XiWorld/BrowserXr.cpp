// XiWorld 1.38 - the web browser inside a PC VR headset (finishes step 4 of the XiWorld game plan).
//
// On the TV and the monitor the browser is a real web view floating over the game (WebBrowser.cpp).
// A headset can't show that view, so while the headset is on and the browser is open, the page is
// pictured several times a second and drawn on the panel that floats in front of you (the same
// panel the menus use), with its own bar and keyboard:
//  - point a hand at the panel; the trigger clicks what the pointer is on (links, buttons, videos,
//    text boxes); hold the trigger and move to drag the page up and down; the stick scrolls too
//  - the bar: Back, Forward, Reload, the address (point at it and type an address or a search),
//    Keyboard, Close
//  - the keyboard on the panel types into the box you clicked, or into the address bar
//  - B goes a page back, X shows or hides the keyboard, the menu button closes the browser
// It opens the same ways as on the TV: "browser" or "YouTube", or the Gamebar's Web browser row.
// A real keyboard on the PC types into the page as well.
//
// Nothing here runs on the Xbox: Developer Mode has no headset runtime, so there the browser stays
// as it was (over the game, and in both halves of the picture in the 3D modes).
#include "pch.h"
#include "Renderer.h"

using namespace DirectX;
using namespace winrt;

namespace
{
    // What is on the browser panel, in screen pixels (the HUD panel is the screen picture, scaled).
    enum Item
    {
        ItemNone = -1, ItemBack, ItemForward, ItemReload, ItemAddress, ItemKeys, ItemClose, ItemPage,
        ItemKeyFirst = 100   // keys: ItemKeyFirst + their index in Keys
    };

    enum KeyKind { KeyChar, KeyBackspace, KeyEnter, KeyShift, KeySpace, KeyHide, KeyTab };

    struct KeyDef
    {
        const wchar_t* label;
        const wchar_t* text;        // typed (letters are upper case with Shift)
        const wchar_t* shifted;     // typed with Shift, when not just the upper case
        KeyKind kind;
        float weight;
        int row;
    };

    const KeyDef Keys[] =
    {
        { L"1", L"1", L"!", KeyChar, 1, 0 }, { L"2", L"2", L"@", KeyChar, 1, 0 }, { L"3", L"3", L"#", KeyChar, 1, 0 },
        { L"4", L"4", L"$", KeyChar, 1, 0 }, { L"5", L"5", L"%", KeyChar, 1, 0 }, { L"6", L"6", L"^", KeyChar, 1, 0 },
        { L"7", L"7", L"&", KeyChar, 1, 0 }, { L"8", L"8", L"*", KeyChar, 1, 0 }, { L"9", L"9", L"(", KeyChar, 1, 0 },
        { L"0", L"0", L")", KeyChar, 1, 0 }, { L"-", L"-", L"_", KeyChar, 1, 0 }, { L"Delete", nullptr, nullptr, KeyBackspace, 2, 0 },

        { L"Tab", nullptr, nullptr, KeyTab, 1.5f, 1 },
        { L"q", L"q", nullptr, KeyChar, 1, 1 }, { L"w", L"w", nullptr, KeyChar, 1, 1 }, { L"e", L"e", nullptr, KeyChar, 1, 1 },
        { L"r", L"r", nullptr, KeyChar, 1, 1 }, { L"t", L"t", nullptr, KeyChar, 1, 1 }, { L"y", L"y", nullptr, KeyChar, 1, 1 },
        { L"u", L"u", nullptr, KeyChar, 1, 1 }, { L"i", L"i", nullptr, KeyChar, 1, 1 }, { L"o", L"o", nullptr, KeyChar, 1, 1 },
        { L"p", L"p", nullptr, KeyChar, 1, 1 }, { L"/", L"/", L"?", KeyChar, 1, 1 }, { L"=", L"=", L"+", KeyChar, 1.5f, 1 },

        { L"a", L"a", nullptr, KeyChar, 1, 2 }, { L"s", L"s", nullptr, KeyChar, 1, 2 }, { L"d", L"d", nullptr, KeyChar, 1, 2 },
        { L"f", L"f", nullptr, KeyChar, 1, 2 }, { L"g", L"g", nullptr, KeyChar, 1, 2 }, { L"h", L"h", nullptr, KeyChar, 1, 2 },
        { L"j", L"j", nullptr, KeyChar, 1, 2 }, { L"k", L"k", nullptr, KeyChar, 1, 2 }, { L"l", L"l", nullptr, KeyChar, 1, 2 },
        { L":", L":", L";", KeyChar, 1, 2 }, { L"'", L"'", L"\"", KeyChar, 1, 2 }, { L"Enter", nullptr, nullptr, KeyEnter, 2, 2 },

        { L"Shift", nullptr, nullptr, KeyShift, 2, 3 },
        { L"z", L"z", nullptr, KeyChar, 1, 3 }, { L"x", L"x", nullptr, KeyChar, 1, 3 }, { L"c", L"c", nullptr, KeyChar, 1, 3 },
        { L"v", L"v", nullptr, KeyChar, 1, 3 }, { L"b", L"b", nullptr, KeyChar, 1, 3 }, { L"n", L"n", nullptr, KeyChar, 1, 3 },
        { L"m", L"m", nullptr, KeyChar, 1, 3 }, { L",", L",", L"<", KeyChar, 1, 3 }, { L".", L".", L">", KeyChar, 1, 3 },
        { L"@", L"@", nullptr, KeyChar, 1, 3 }, { L"?", L"?", nullptr, KeyChar, 1, 3 },

        { L".com", L".com", nullptr, KeyChar, 2, 4 }, { L"www.", L"www.", nullptr, KeyChar, 2, 4 },
        { L"Space", L" ", nullptr, KeySpace, 7, 4 }, { L"Hide keyboard", nullptr, nullptr, KeyHide, 3, 4 },
    };
    constexpr int KeyCount = static_cast<int>(sizeof(Keys) / sizeof(Keys[0]));
    constexpr int KeyRows = 5;

    struct Box { D2D1_RECT_F r; int item; };

    // The panel's layout for a screen of W x H pixels.
    void Layout(float W, float H, bool keys, std::vector<Box>& out)
    {
        out.clear();
        // The bar.
        float top = H * 0.05f, bh = H * 0.075f;
        struct { int item; float a, b; } bar[] =
        {
            { ItemBack, 0.04f, 0.11f }, { ItemForward, 0.115f, 0.185f }, { ItemReload, 0.19f, 0.26f },
            { ItemAddress, 0.27f, 0.70f }, { ItemKeys, 0.71f, 0.83f }, { ItemClose, 0.84f, 0.96f },
        };
        for (auto const& b : bar) out.push_back({ D2D1::RectF(W * b.a, top, W * b.b, top + bh), b.item });
        // The page.
        float pageBottom = keys ? H * 0.585f : H * 0.905f;
        out.push_back({ D2D1::RectF(W * 0.04f, H * 0.14f, W * 0.96f, pageBottom), ItemPage });
        // The keyboard.
        if (!keys) return;
        float ky = H * 0.605f, kh = (H * 0.955f - ky) / KeyRows, gap = H * 0.006f;
        for (int row = 0; row < KeyRows; ++row)
        {
            float total = 0.0f;
            for (int i = 0; i < KeyCount; ++i) if (Keys[i].row == row) total += Keys[i].weight;
            float x = W * 0.04f, unit = (W * 0.92f) / total;
            for (int i = 0; i < KeyCount; ++i)
            {
                if (Keys[i].row != row) continue;
                float w = unit * Keys[i].weight;
                out.push_back({ D2D1::RectF(x + gap * 0.5f, ky + row * kh + gap * 0.5f, x + w - gap * 0.5f, ky + (row + 1) * kh - gap * 0.5f),
                                ItemKeyFirst + i });
                x += w;
            }
        }
    }

    int ItemAt(std::vector<Box> const& boxes, float x, float y)
    {
        for (auto const& b : boxes)
            if (x >= b.r.left && x <= b.r.right && y >= b.r.top && y <= b.r.bottom) return b.item;
        return ItemNone;
    }

    bool Inside(D2D1_RECT_F const& r, float x, float y) { return x >= r.left && x <= r.right && y >= r.top && y <= r.bottom; }

    constexpr float DragStart = 14.0f;        // screen pixels the pointer moves before a press becomes a drag
    constexpr float StickScroll = 1100.0f;    // page pixels a second with the stick all the way
}

namespace XiWorld
{
    // Where a hand's pointer meets the HUD panel, in screen pixels (and how far along the pointer).
    bool Renderer::HudPoint(int h, float& px, float& py, float& dist) const
    {
        if (h < 0 || h > 1 || !m_vr[h].on) return false;
        XiXr::HandState const& s = m_xr.Input().Hand(h);
        if (!s.aimValid) return false;
        XrVector3f o = s.aim.position, d = XiXr::Forward(s.aim);
        if (d.z > -1e-3f) return false;   // the panel is in front (-Z of the play space)
        float t = (XrHeadset::HudZ - o.z) / d.z;
        if (t <= 0.0f || t > 6.0f) return false;
        float x = o.x + d.x * t, y = o.y + d.y * t;
        float u = (x - XrHeadset::HudX) / XrHeadset::HudWidth + 0.5f;
        float w = 0.5f - (y - XrHeadset::HudY) / m_xr.HudHeight();
        // A little past the edge still counts, so a drag that slides off the page keeps going.
        if (u < -0.05f || u > 1.05f || w < -0.05f || w > 1.05f) return false;
        px = u * static_cast<float>(m_width);
        py = w * static_cast<float>(m_height);
        dist = t;
        return true;
    }

    D2D1_RECT_F Renderer::VrBrowserPageRect() const
    {
        std::vector<Box> boxes;
        float W = static_cast<float>(m_width), H = static_cast<float>(m_height);
        Layout(W, H, m_vrWebKeys, boxes);
        D2D1_RECT_F area{};
        for (auto const& b : boxes) if (b.item == ItemPage) area = b.r;
        // The page keeps its own shape inside the area (the web view's shape on the monitor).
        double pw = m_web.PageWidth(), ph = m_web.PageHeight();
        if (m_vrWebW > 0 && m_vrWebH > 0) { pw = m_vrWebW; ph = m_vrWebH; }
        if (pw <= 1.0 || ph <= 1.0) return area;
        float aw = area.right - area.left, ah = area.bottom - area.top;
        // The panel is drawn stretched onto a 16:9 picture: shape the page for what you see in the headset.
        float sx = static_cast<float>(XrHudW) / std::max(1.0f, W), sy = static_cast<float>(XrHudH) / std::max(1.0f, H);
        float pageAspect = static_cast<float>(pw / ph);
        float areaAspect = (aw * sx) / std::max(1.0f, ah * sy);
        if (pageAspect > areaAspect)
        {
            float h = (aw * sx / pageAspect) / sy;
            float y = area.top + (ah - h) * 0.5f;
            return D2D1::RectF(area.left, y, area.right, y + h);
        }
        float w = (ah * sy * pageAspect) / sx;
        float x = area.left + (aw - w) * 0.5f;
        return D2D1::RectF(x, area.top, x + w, area.bottom);
    }

    // ------------------------------------------------------------------ input, each frame
    void Renderer::UpdateVrBrowser(float dt)
    {
        auto& input = m_xr.Input();
        m_web.SetCapture(true);
        m_web.PumpCapture();
        if (m_web.TakeTextFocus()) { m_vrWebKeys = true; m_vrWebAddr = false; }

        // The pointer on the panel: the hand pressing on the page keeps it, else the right hand, else the left.
        m_hudPointer = false;
        int hand = -1;
        float px = 0.0f, py = 0.0f, dist = 0.0f;
        int order[2] = { 1, 0 };
        if (m_vrWebHand >= 0) { order[0] = m_vrWebHand; order[1] = 1 - m_vrWebHand; }
        for (int h : order)
        {
            if (HudPoint(h, px, py, dist)) { hand = h; break; }
        }
        if (hand >= 0)
        {
            m_hudPointer = true;
            m_hudPx = px;
            m_hudPy = py;
            m_vr[hand].laser = dist;
            m_vr[hand].laserHot = true;
        }

        std::vector<Box> boxes;
        Layout(static_cast<float>(m_width), static_cast<float>(m_height), m_vrWebKeys, boxes);
        D2D1_RECT_F page = VrBrowserPageRect();
        double pageW = m_web.PageWidth(), pageH = m_web.PageHeight();
        float pw = std::max(1.0f, page.right - page.left), ph = std::max(1.0f, page.bottom - page.top);
        auto toPage = [&](float x, float y, double& ox, double& oy)
        {
            ox = (x - page.left) / pw * pageW;
            oy = (y - page.top) / ph * pageH;
        };

        // A press on the page: a click when let go where it started, a drag (scroll) when it moves.
        for (int h = 0; h < 2; ++h)
        {
            if (!m_vr[h].on) continue;
            XiXr::HandState const& s = input.Hand(h);
            float hx = 0.0f, hy = 0.0f, hd = 0.0f;
            if (s.triggerPressed && m_vrWebHand < 0 && HudPoint(h, hx, hy, hd))
            {
                int item = ItemAt(boxes, hx, hy);
                if (item == ItemPage && Inside(page, hx, hy))
                {
                    m_vrWebHand = h;
                    m_vrWebDrag = false;
                    m_vrWebPressX = m_vrWebLastX = hx;
                    m_vrWebPressY = m_vrWebLastY = hy;
                }
                else if (item != ItemNone && item != ItemPage)
                {
                    VrBrowserPress(item, hx, hy);
                    input.Buzz(h, 0.4f, 0.03f);
                }
            }
        }
        if (m_vrWebHand >= 0)
        {
            XiXr::HandState const& s = input.Hand(m_vrWebHand);
            bool onPanel = hand == m_vrWebHand;
            if (onPanel)
            {
                float mx = px - m_vrWebPressX, my = py - m_vrWebPressY;
                if (!m_vrWebDrag && mx * mx + my * my > DragStart * DragStart) m_vrWebDrag = true;
                if (m_vrWebDrag)
                {
                    // The page follows the pointer, like a finger on a phone.
                    m_vrWebScrollX -= (px - m_vrWebLastX) / pw * static_cast<float>(pageW);
                    m_vrWebScrollY -= (py - m_vrWebLastY) / ph * static_cast<float>(pageH);
                    double ax, ay;
                    toPage(m_vrWebPressX, m_vrWebPressY, ax, ay);
                    m_vrWebScrollAtX = static_cast<float>(ax);
                    m_vrWebScrollAtY = static_cast<float>(ay);
                }
                m_vrWebLastX = px;
                m_vrWebLastY = py;
            }
            if (!m_vr[m_vrWebHand].on || !s.triggerOn)
            {
                if (!m_vrWebDrag)
                {
                    double x, y;
                    toPage(m_vrWebPressX, m_vrWebPressY, x, y);
                    if (m_vrWebAddr) m_vrWebAddr = false;   // back to typing into the page
                    m_web.ClickAt(x, y);
                    input.Buzz(m_vrWebHand, 0.35f, 0.03f);
                    m_audio.Play(Sound::Pickup, 0.25f);
                }
                m_vrWebHand = -1;
                m_vrWebDrag = false;
            }
        }

        // Either stick scrolls the page under the pointer (or the middle of the page).
        XrVector2f st{};
        for (int h = 0; h < 2; ++h)
        {
            XrVector2f v = input.Hand(h).stick;
            if (std::fabs(v.x) + std::fabs(v.y) > std::fabs(st.x) + std::fabs(st.y)) st = v;
        }
        if (std::fabs(st.y) > 0.2f || std::fabs(st.x) > 0.35f)
        {
            float sy = std::fabs(st.y) > 0.2f ? st.y : 0.0f, sx = std::fabs(st.x) > 0.35f ? st.x : 0.0f;
            m_vrWebScrollY -= sy * std::fabs(sy) * StickScroll * dt;   // stick up: toward the top of the page
            m_vrWebScrollX += sx * std::fabs(sx) * StickScroll * dt;
            double ax = pageW * 0.5, ay = pageH * 0.5;
            if (hand >= 0 && Inside(page, px, py)) toPage(px, py, ax, ay);
            m_vrWebScrollAtX = static_cast<float>(ax);
            m_vrWebScrollAtY = static_cast<float>(ay);
        }
        // Scrolls go to the page about twenty times a second.
        m_vrWebScrollWait -= dt;
        if (m_vrWebScrollWait <= 0.0f && (std::fabs(m_vrWebScrollX) >= 1.0f || std::fabs(m_vrWebScrollY) >= 1.0f))
        {
            m_web.ScrollAt(m_vrWebScrollAtX, m_vrWebScrollAtY, std::round(m_vrWebScrollX), std::round(m_vrWebScrollY));
            m_vrWebScrollX = m_vrWebScrollY = 0.0f;
            m_vrWebScrollWait = 0.05f;
        }

        // Buttons: B a page back (or close), X the keyboard. The menu button closes (MergeVrPad: View).
        XiXr::HandState const& R = input.Hand(XiXr::Right);
        XiXr::HandState const& L = input.Hand(XiXr::Left);
        if (R.secondaryPressed) { BrowserBack(); input.Buzz(XiXr::Right, 0.3f, 0.03f); }
        if (L.primaryPressed) { m_vrWebKeys = !m_vrWebKeys; if (!m_vrWebKeys) m_vrWebAddr = false; }
    }

    void Renderer::VrBrowserPress(int item, float, float)
    {
        switch (item)
        {
        case ItemBack:    if (!m_web.Back()) { m_actionLabel = L"No page to go back to"; m_actionLabelTime = 1.2f; } break;
        case ItemForward: m_web.Forward(); break;
        case ItemReload:  m_web.Reload(); break;
        case ItemAddress:
            // Type a new address or a search: the keyboard opens, and Enter goes there.
            m_vrWebAddr = true;
            m_vrWebKeys = true;
            m_vrWebAddrText.clear();
            break;
        case ItemKeys:
            m_vrWebKeys = !m_vrWebKeys;
            if (!m_vrWebKeys) m_vrWebAddr = false;
            break;
        case ItemClose:
            CloseBrowser();
            m_actionLabel = L"Browser closed";
            m_actionLabelTime = 1.5f;
            break;
        default:
            if (item >= ItemKeyFirst && item < ItemKeyFirst + KeyCount) VrBrowserKey(item - ItemKeyFirst);
            break;
        }
        m_audio.Play(Sound::Pickup, 0.25f);
    }

    void Renderer::VrBrowserKey(int i)
    {
        KeyDef const& k = Keys[i];
        std::wstring text;
        switch (k.kind)
        {
        case KeyShift: m_vrWebShift = !m_vrWebShift; return;
        case KeyHide:  m_vrWebKeys = false; m_vrWebAddr = false; return;
        case KeySpace: text = L" "; break;
        case KeyChar:
            if (m_vrWebShift && k.shifted) text = k.shifted;
            else
            {
                text = k.text;
                if (m_vrWebShift) for (auto& c : text) c = static_cast<wchar_t>(towupper(c));
            }
            m_vrWebShift = false;
            break;
        case KeyBackspace:
            if (m_vrWebAddr) { if (!m_vrWebAddrText.empty()) m_vrWebAddrText.pop_back(); }
            else m_web.TypeKey(WebBrowser::Key::Backspace);
            return;
        case KeyTab:
            if (!m_vrWebAddr) m_web.TypeKey(WebBrowser::Key::Tab);
            return;
        case KeyEnter:
            if (m_vrWebAddr)
            {
                std::wstring address = m_vrWebAddrText;
                m_vrWebAddr = false;
                m_vrWebKeys = false;
                m_vrWebAddrText.clear();
                m_web.Open(address);   // an address, or a search
            }
            else m_web.TypeKey(WebBrowser::Key::Enter);
            return;
        }
        if (m_vrWebAddr) m_vrWebAddrText += text;
        else m_web.TypeText(text);
    }

    // ------------------------------------------------------------------ drawing the panel
    void Renderer::DrawHeadsetBrowser()
    {
        float W = static_cast<float>(m_width), H = static_cast<float>(m_height);

        // Text sized for the screen (the panel is the screen picture, scaled to the headset).
        float scale = H / 1080.0f;
        if (!m_vrWebFormat || std::fabs(scale - m_vrWebFormatScale) > 0.01f)
        {
            m_vrWebFormat = nullptr;
            m_vrWebSmall = nullptr;
            if (FAILED(m_dwFactory->CreateTextFormat(L"Segoe UI", nullptr, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_FONT_STYLE_NORMAL,
                    DWRITE_FONT_STRETCH_NORMAL, 30.0f * scale, L"en-us", m_vrWebFormat.put())) ||
                FAILED(m_dwFactory->CreateTextFormat(L"Segoe UI", nullptr, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL,
                    DWRITE_FONT_STRETCH_NORMAL, 24.0f * scale, L"en-us", m_vrWebSmall.put())))
            {
                m_vrWebFormat = nullptr;
                m_vrWebSmall = nullptr;
                return;
            }
            for (auto* f : { m_vrWebFormat.get(), m_vrWebSmall.get() })
            {
                f->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
                f->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
                f->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
            }
            m_vrWebFormatScale = scale;
        }

        // The newest picture of the page into a bitmap.
        if (m_web.ShotSerial() != m_vrWebSerial)
        {
            m_vrWebSerial = m_web.ShotSerial();
            uint8_t const* pixels = m_web.ShotPixels();
            uint32_t w = m_web.ShotWidth(), h = m_web.ShotHeight();
            if (!pixels || w == 0 || h == 0) { m_vrWebBitmap = nullptr; m_vrWebW = m_vrWebH = 0; }
            else
            {
                if (!m_vrWebBitmap || w != m_vrWebW || h != m_vrWebH)
                {
                    m_vrWebBitmap = nullptr;
                    D2D1_BITMAP_PROPERTIES1 props = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_NONE,
                        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96.0f, 96.0f);
                    if (SUCCEEDED(m_d2dContext->CreateBitmap(D2D1::SizeU(w, h), pixels, w * 4, &props, m_vrWebBitmap.put())))
                    { m_vrWebW = w; m_vrWebH = h; }
                    else { m_vrWebBitmap = nullptr; m_vrWebW = m_vrWebH = 0; }
                }
                else m_vrWebBitmap->CopyFromMemory(nullptr, pixels, w * 4);
            }
        }

        // The panel.
        D2D1_ROUNDED_RECT panel = D2D1::RoundedRect(D2D1::RectF(W * 0.02f, H * 0.03f, W * 0.98f, H * 0.97f), 18.0f, 18.0f);
        m_d2dContext->FillRoundedRectangle(panel, m_panelBrush.get());
        m_d2dContext->DrawRoundedRectangle(panel, m_accentBrush.get(), 3.0f);

        std::vector<Box> boxes;
        Layout(W, H, m_vrWebKeys, boxes);
        auto hover = [&](D2D1_RECT_F const& r) { return HudHover(r); };
        auto button = [&](D2D1_RECT_F const& r, std::wstring const& label, bool lit, IDWriteTextFormat* format)
        {
            D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(r, 10.0f, 10.0f);
            bool on = hover(r);
            if (on || lit) m_d2dContext->FillRoundedRectangle(rr, m_accentBrush.get());
            m_d2dContext->DrawRoundedRectangle(rr, on ? m_textBrush.get() : m_accentBrush.get(), on ? 3.0f : 1.5f);
            m_d2dContext->DrawText(label.c_str(), static_cast<UINT32>(label.size()), format, r, (on || lit) ? m_panelBrush.get() : m_textBrush.get());
        };

        for (auto const& b : boxes)
        {
            switch (b.item)
            {
            case ItemBack:    button(b.r, L"Back", false, m_vrWebFormat.get()); break;
            case ItemForward: button(b.r, L"Forward", false, m_vrWebSmall.get()); break;
            case ItemReload:  button(b.r, m_web.Loading() ? L"Loading" : L"Reload", false, m_vrWebSmall.get()); break;
            case ItemKeys:    button(b.r, L"Keyboard", m_vrWebKeys, m_vrWebFormat.get()); break;
            case ItemClose:   button(b.r, L"Close", false, m_vrWebFormat.get()); break;
            case ItemAddress:
            {
                // The address, or what you are typing into it.
                D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(b.r, 10.0f, 10.0f);
                m_d2dContext->DrawRoundedRectangle(rr, hover(b.r) || m_vrWebAddr ? m_textBrush.get() : m_accentBrush.get(), m_vrWebAddr ? 3.0f : 1.5f);
                std::wstring s;
                if (m_vrWebAddr) s = m_vrWebAddrText + (std::fmod(m_time, 1.0f) < 0.5f ? L"|" : L" ");
                else
                {
                    s = m_web.Address();
                    if (s.empty()) s = L"Point here to type an address or a search";
                }
                if (s.size() > 70) s = s.substr(0, 67) + L"...";
                D2D1_RECT_F tr = D2D1::RectF(b.r.left + 14.0f, b.r.top, b.r.right - 14.0f, b.r.bottom);
                m_vrWebSmall->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
                m_d2dContext->DrawText(s.c_str(), static_cast<UINT32>(s.size()), m_vrWebSmall.get(), tr, m_textBrush.get());
                m_vrWebSmall->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
                break;
            }
            case ItemPage:
            {
                D2D1_RECT_F pr = VrBrowserPageRect();
                if (m_vrWebBitmap) m_d2dContext->DrawBitmap(m_vrWebBitmap.get(), &pr, 1.0f, D2D1_INTERPOLATION_MODE_LINEAR, nullptr, nullptr);
                else
                {
                    std::wstring s = L"Loading the page...";
                    m_d2dContext->DrawText(s.c_str(), static_cast<UINT32>(s.size()), m_vrWebFormat.get(), pr, m_textBrush.get());
                }
                m_d2dContext->DrawRectangle(pr, m_accentBrush.get(), 1.5f);
                if (!m_vrWebKeys)
                {
                    std::wstring hint = L"Trigger: click   Hold trigger and move, or stick: scroll   B: back   X: keyboard   Menu: close";
                    D2D1_RECT_F hr = D2D1::RectF(W * 0.04f, H * 0.91f, W * 0.96f, H * 0.955f);
                    m_d2dContext->DrawText(hint.c_str(), static_cast<UINT32>(hint.size()), m_vrWebSmall.get(), hr, m_textBrush.get());
                }
                break;
            }
            default:
                if (b.item >= ItemKeyFirst && b.item < ItemKeyFirst + KeyCount)
                {
                    KeyDef const& k = Keys[b.item - ItemKeyFirst];
                    std::wstring label = k.label;
                    if (k.kind == KeyChar && m_vrWebShift)
                    {
                        if (k.shifted) label = k.shifted;
                        else for (auto& c : label) c = static_cast<wchar_t>(towupper(c));
                    }
                    if (k.kind == KeyEnter && m_vrWebAddr) label = L"Go";
                    button(b.r, label, k.kind == KeyShift && m_vrWebShift, k.kind == KeyChar ? m_vrWebFormat.get() : m_vrWebSmall.get());
                }
                break;
            }
        }
    }
}

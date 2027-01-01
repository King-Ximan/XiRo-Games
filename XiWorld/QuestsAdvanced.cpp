// © 2026 King Ximan. All rights reserved.
// XiWorld 1.41 - the two advanced quests, built on Destiny's two favourites.
//
//   8 Relic Hunt: The Sealed Vault (after Emblem Hunt)
//     Read the clue at the Sealed Vault (north-west, past the store). Seven relics follow one after another: each
//     appears only once the one before is unlocked, and each is locked behind a riddle (pick one of three) or a rune
//     puzzle (watch the runes, then repeat them on the D-pad). Decoy emblems with red centres are scattered around
//     while the hunt is on: grabbing one costs points. After the seventh relic, open the vault: Relic Master badge.
//     Score: +150 a relic, +50 for a lock opened at the first try, -25 a wrong try, -75 a decoy, +200 the vault.
//
//   9 Guardian Gauntlet (after Guardian Trial)
//     In the arena south-east of the guardian bay: three waves of guardians (one, two, then three, each faster with
//     new attacks: sweeping beams, shockwave rings, double beams), then Guardian Prime (a giant guardian with a long
//     double beam, rings and a targeted strike). Strike a guardian's gold zone with a swing or a kick. Points for
//     precision hits (close to the zone's centre) and clean dodges (jumping a red beam or a ring, crouching under a
//     violet beam, stepping out of the strike circle); the combo meter multiplies hits made without taking damage.
//     Five shields; lose them all and the run ends. Beat Guardian Prime: Gauntlet Champion badge.
//
// Every player plays as themselves: their own avatar, name, progress, badges and scores (XiRo only with no Muse name).
#include "pch.h"
#include "Renderer.h"

using namespace DirectX;
using namespace winrt;
using namespace winrt::Windows::Gaming::Input;

namespace
{
    constexpr float AModeSolid = 0.0f;
    constexpr float AModeHologram = 2.0f;
    constexpr int   RelicCount = 7;
    constexpr int   DecoyCount = 10;
    constexpr float ArenaRadius = 9.0f;
    constexpr int   ShieldMax = 5;

    bool AHas(GamepadButtons state, GamepadButtons button) { return (state & button) == button; }

    XiWorld::Piece AP(XMFLOAT3 pos, XMFLOAT3 scale, XMFLOAT3 color, XiWorld::MeshKind mesh = XiWorld::MeshKind::Cube,
                   XMFLOAT3 rot = XMFLOAT3(0, 0, 0), float emissive = 0.0f)
    {
        XiWorld::Piece p;
        p.localPos = pos; p.scale = scale; p.color = color; p.mesh = mesh; p.localRot = rot; p.emissive = emissive;
        return p;
    }

    XMMATRIX SegMat(XMFLOAT3 a, XMFLOAT3 b, float thick)
    {
        XMVECTOR va = XMLoadFloat3(&a), vb = XMLoadFloat3(&b);
        XMVECTOR d = XMVectorSubtract(vb, va);
        float len = std::max(1e-4f, XMVectorGetX(XMVector3Length(d)));
        XMVECTOR dir = XMVectorScale(d, 1.0f / len);
        XMVECTOR up = XMVectorSet(0, 1, 0, 0);
        XMVECTOR axis = XMVector3Cross(up, dir);
        float s = XMVectorGetX(XMVector3Length(axis));
        float c = XMVectorGetX(XMVector3Dot(up, dir));
        XMMATRIX rot = s < 1e-5f ? (c > 0.0f ? XMMatrixIdentity() : XMMatrixRotationX(XM_PI)) : XMMatrixRotationAxis(axis, std::atan2(s, c));
        return XMMatrixScaling(thick, len, thick) * rot * XMMatrixTranslationFromVector(XMVectorScale(XMVectorAdd(va, vb), 0.5f));
    }

    const XMFLOAT3 AGold(1.0f, 0.78f, 0.25f);
    const XMFLOAT3 AGoldDark(0.75f, 0.52f, 0.12f);
    const XMFLOAT3 ARed(1.0f, 0.22f, 0.18f);
    const XMFLOAT3 AViolet(0.62f, 0.38f, 1.0f);
    const XMFLOAT3 ACyan(0.1f, 0.9f, 1.0f);
    const XMFLOAT3 AStone(0.42f, 0.44f, 0.52f);
    const XMFLOAT3 ASteel(0.35f, 0.38f, 0.45f);

    // ------------------------------------------------------------------ Relic Hunt

    const XMFLOAT3 VaultPos(-24.0f, 0.0f, -42.0f);       // the Sealed Vault, doors facing the start (+Z)
    const XMFLOAT3 VaultFront(-24.0f, 0.0f, -40.0f);
    constexpr float VaultRange = 3.4f;

    // Relic centres, in the order they appear.
    const XMFLOAT3 RelicSpots[RelicCount] = {
        { 0.0f, 3.95f, -23.6f },    // 1 on the fruit store's roof (fly or super jump)
        { 19.6f, 0.8f, -27.6f },    // 2 behind the cyan car east of the store
        { -36.0f, 0.8f, 36.0f },    // 3 the middle of the lake
        { 38.0f, 7.6f, 12.0f },     // 4 on top of the Resonance Pylon (fly)
        { 40.6f, 0.8f, 28.0f },     // 5 in the guardian bay, the side away from its console
        { 2.6f, 2.1f, -46.0f },     // 6 on the Peak beside the lantern
        { -50.0f, 0.8f, 52.0f },    // 7 the far south-west corner
    };
    const wchar_t* RelicClues[RelicCount] = {
        L"Relic 1 of 7: where fruit is sold under the striped awning, look up. The first relic rests on the roof.",
        L"Relic 2 of 7: a cyan car is parked far to the east of the store. The relic waits behind it.",
        L"Relic 3 of 7: walk out to the middle of the lake. The relic floats where no fish will bite.",
        L"Relic 4 of 7: fly to the very top of the Resonance Pylon, above its four rings.",
        L"Relic 5 of 7: step into the guardian bay and go round the guardian, to the side away from its console.",
        L"Relic 6 of 7: climb the Peak. The relic rests beside the lantern.",
        L"Relic 7 of 7: the last relic hides in the far south-west corner of Xi World, past the lake.",
    };
    const XMFLOAT3 RelicColours[RelicCount] = {
        { 0.62f, 0.38f, 1.0f }, { 0.1f, 0.9f, 1.0f }, { 0.3f, 1.0f, 0.45f }, { 1.0f, 0.3f, 0.9f },
        { 1.0f, 0.55f, 0.1f }, { 1.0f, 0.95f, 0.3f }, { 1.0f, 0.25f, 0.2f } };
    // The locks: relics 1, 3, 5 and 7 have a riddle (the right answer first; shuffled on screen); 2, 4 and 6 runes.
    struct LockRiddle { const wchar_t* q; const wchar_t* a[3]; };
    const LockRiddle LockRiddles[4] = {
        { L"I have keys but open no locks, and space but no room. What am I?", { L"A keyboard", L"A treasure chest", L"A door" } },
        { L"The more of me you take, the more you leave behind. What am I?", { L"Footsteps", L"Coins", L"Relics" } },
        { L"Four of us hold one chord, and each of us hums one note. What are we?", { L"Resonance Pylons", L"Star Ferries", L"Lanterns" } },
        { L"Mei Ling built XiRo's core around me. What am I?", { L"The fragment", L"A lantern", L"A ninja star" } },
    };
    bool RelicHasRiddle(int relic) { return (relic % 2) == 0; }
    const wchar_t* RuneGlyph(int dir) { static const wchar_t* g[4] = { L"\u2191", L"\u2192", L"\u2193", L"\u2190" }; return g[dir & 3]; }

    // Decoy emblems: gold with a red centre. Grabbing one costs points.
    const XMFLOAT3 DecoySpots[DecoyCount] = {
        { 3.0f, 0.9f, -19.0f }, { -15.0f, 0.9f, -10.0f }, { 12.0f, 0.9f, -34.0f }, { 30.0f, 0.9f, -18.0f }, { 26.0f, 0.9f, 6.0f },
        { -28.0f, 0.9f, 24.0f }, { -30.0f, 0.9f, 48.0f }, { -46.0f, 0.9f, 40.0f }, { 44.0f, 0.9f, 20.0f }, { 6.0f, 0.9f, -40.0f },
    };

    // ------------------------------------------------------------------ Guardian Gauntlet

    const XMFLOAT3 ArenaCentre(36.0f, 0.0f, 47.0f);
    const XMFLOAT3 ArenaConsole(25.0f, 0.0f, 47.0f);
    constexpr float ConsoleRange = 2.4f;
}

namespace XiWorld
{
    void Renderer::BuildAdvancedModels()
    {
        if (!m_questVault.empty()) return;
        // The Sealed Vault: a stone block with an arch, two doors (drawn on their own) and a round seal with seven sockets.
        m_questVault = {
            AP({ 0, 1.8f, -1.2f }, { 7.0f, 3.6f, 2.4f }, AStone),
            AP({ -2.9f, 2.0f, 0.2f }, { 1.2f, 4.0f, 0.8f }, AStone),
            AP({ 2.9f, 2.0f, 0.2f }, { 1.2f, 4.0f, 0.8f }, AStone),
            AP({ 0, 4.2f, 0.2f }, { 7.0f, 0.8f, 0.9f }, AStone),
            AP({ 0, 4.75f, 0.2f }, { 1.6f, 0.3f, 0.95f }, AGold, MeshKind::Cube, { 0, 0, 0 }, 0.6f),
        };
        // A relic: a glowing crystal on a gold stand (the crystal's colour is set per relic).
        m_questRelic = {
            AP({ 0, -0.45f, 0 }, { 0.5f, 0.12f, 0.5f }, AGold, MeshKind::Cylinder, { 0, 0, 0 }, 0.5f),
            AP({ 0, -0.3f, 0 }, { 0.16f, 0.3f, 0.16f }, AGold, MeshKind::Cylinder, { 0, 0, 0 }, 0.5f),
            AP({ 0, 0.05f, 0 }, { 0.32f, 0.6f, 0.32f }, AViolet, MeshKind::Sphere, { 0, 0, 0 }, 1.3f),
            AP({ 0, 0.05f, 0 }, { 0.62f, 0.04f, 0.62f }, AGold, MeshKind::Cylinder, { 0.5f, 0, 0 }, 0.9f),
        };
        // A decoy emblem: like a golden emblem, but with a red centre.
        const float flat = XM_PIDIV2;
        m_questDecoy = {
            AP({ 0, 0, 0 }, { 0.7f, 0.08f, 0.7f }, AGold, MeshKind::Cylinder, { flat, 0, 0 }, 0.6f),
            AP({ 0, 0, 0 }, { 0.3f, 0.12f, 0.3f }, ARed, MeshKind::Cylinder, { flat, 0, 0 }, 0.9f),
            AP({ 0, 0, 0.05f }, { 0.08f, 0.5f, 0.05f }, AGold, MeshKind::Cube, { 0, 0, 0.785f }, 0.9f),
            AP({ 0, 0, 0.05f }, { 0.08f, 0.5f, 0.05f }, AGold, MeshKind::Cube, { 0, 0, -0.785f }, 0.9f),
        };
        // The gauntlet arena: a floor ring, posts and a console.
        m_questArena = { AP({ 0, 0.03f, 0 }, { ArenaRadius * 2.0f, 0.04f, ArenaRadius * 2.0f }, AViolet, MeshKind::Cylinder, { 0, 0, 0 }, 0.12f) };
        for (int i = 0; i < 16; ++i)
        {
            float a = XM_2PI * i / 16.0f;
            m_questArena.push_back(AP({ std::sin(a) * ArenaRadius, 0.8f, std::cos(a) * ArenaRadius }, { 0.16f, 1.6f, 0.16f }, AViolet, MeshKind::Cylinder, { 0, 0, 0 }, 0.7f));
        }
    }

    // ------------------------------------------------------------------ using things

    int Renderer::AdvancedNear() const
    {
        XMFLOAT3 body(m_playerPos.x, m_playerPos.y + 0.9f, m_playerPos.z);
        if (m_quest.relicStarted && !m_quest.relicDone && m_quest.relicStep < RelicCount)
        {
            XMFLOAT3 r = RelicSpots[m_quest.relicStep];
            float dx = body.x - r.x, dy = body.y - r.y, dz = body.z - r.z;
            if (dx * dx + dz * dz < 2.4f * 2.4f && std::fabs(dy) < 2.2f) return 2;
        }
        auto flat = [&](XMFLOAT3 p, float range) { float dx = m_playerPos.x - p.x, dz = m_playerPos.z - p.z; return dx * dx + dz * dz < range * range && m_playerPos.y < 6.0f; };
        if (flat(VaultFront, VaultRange)) return 1;
        if (flat(ArenaConsole, ConsoleRange)) return 3;
        return 0;
    }

    bool Renderer::AdvancedInteract()
    {
        int spotNear = AdvancedNear();
        if (!spotNear) return false;
        XiCrash::Event("Quests: advanced interact %d.", spotNear);
        if (spotNear == 1)
        {
            if (m_quest.relicDone) { QuestToast(L"The Sealed Vault stands open. " + PlayerTitleName() + L" is a Relic Master."); return true; }
            if (!m_quest.relicStarted) { StartRelicHunt(); return true; }
            m_quest.tracked = QuestRelic;
            if (m_quest.relicStep >= RelicCount)
            {
                // All seven relics: the vault opens.
                m_quest.relicDone = true;
                m_quest.relicScore += 200;
                m_quest.relicBest = std::max(m_quest.relicBest, m_quest.relicScore);
                m_vaultOpen = 0.0f;
                m_audio.Play(Sound::Ding);
                m_audio.Play(Sound::Crash, 0.5f);
                QuestToast(L"The Sealed Vault opens! " + PlayerTitleName() + L" earned the Relic Master badge. Score " + std::to_wstring(m_quest.relicScore), 4.5f);
                Say(PlayerTitleName() + L", the seven relics fit the seal and the vault opens. You earned the Relic Master badge.");
                XiCrash::Event("Quests: Relic Hunt complete, score %d.", m_quest.relicScore);
                SaveQuests();
                PlaceQueue();
                return true;
            }
            QuestToast(L"Relic " + std::to_wstring(m_quest.relicStep + 1) + L" of 7. The clue is on the tracker.");
            Say(RelicClues[m_quest.relicStep]);
            return true;
        }
        if (spotNear == 2) { OpenRelicPuzzle(m_quest.relicStep); return true; }
        if (spotNear == 3)
        {
            if (m_gauntlet.active) QuestToast(L"The gauntlet is on!");
            else StartGauntlet();
            return true;
        }
        return false;
    }

    void Renderer::StartRelicHunt()
    {
        m_quest.relicStarted = true;
        m_quest.relicDone = false;
        m_quest.relicStep = 0;
        m_quest.relicScore = 0;
        m_quest.decoyTaken = 0;
        ++m_quest.relicTries;
        m_quest.tracked = QuestRelic;
        m_audio.Play(Sound::Ding, 0.7f);
        QuestToast(L"Relic Hunt: seven relics, one after another. Decoys cost points!", 4.0f);
        Say(L"The Sealed Vault needs seven relics. Each one appears only after the one before. Watch out for decoy emblems with red centres. " +
            std::wstring(RelicClues[0]));
        SaveQuests();
    }

    // ------------------------------------------------------------------ the relic locks

    void Renderer::OpenRelicPuzzle(int relic)
    {
        m_relicPuzzle = RelicPuzzle{};
        m_relicPuzzle.open = true;
        m_relicPuzzle.relic = relic;
        m_relicPuzzle.kind = RelicHasRiddle(relic) ? 0 : 1;
        if (m_relicPuzzle.kind == 0)
        {
            for (int i = 2; i > 0; --i) std::swap(m_relicPuzzle.shuffle[i], m_relicPuzzle.shuffle[std::min(i, static_cast<int>(Random01() * (i + 1)))]);
            Say(LockRiddles[relic / 2].q);
        }
        else
        {
            int length = 3 + (relic + 1) / 2;   // 4, 5 and 6 runes
            for (int i = 0; i < length; ++i) m_relicPuzzle.seq.push_back(static_cast<int>(Random01() * 3.99f));
            m_relicPuzzle.playing = true;
            m_relicPuzzle.shown = 0;
            m_relicPuzzle.timer = 0.9f;
            Say(L"Watch the runes, then repeat them.");
        }
        if (m_riding) DismountBike();
    }

    void Renderer::RelicSolved()
    {
        bool first = m_relicPuzzle.firstTry;
        m_relicPuzzle.open = false;
        m_quest.relicScore += 150 + (first ? 50 : 0);
        ++m_quest.relicStep;
        m_audio.Play(Sound::Ding);
        QuestBurst(XMFLOAT3(m_playerPos.x, 1.2f, m_playerPos.z), RelicColours[std::min(m_quest.relicStep - 1, RelicCount - 1)], 36, 3.5f);   // 1.43
        if (m_quest.relicStep >= RelicCount)
        {
            QuestToast(L"All seven relics! Take them back to the Sealed Vault.", 4.0f);
            Say(L"That's the seventh relic. Take them back to the Sealed Vault and open it.");
        }
        else
        {
            QuestToast(L"Relic unlocked" + std::wstring(first ? L" first try (+200)" : L" (+150)") + L". Relic " + std::to_wstring(m_quest.relicStep + 1) + L" appears...", 3.5f);
            Say(std::wstring(L"Relic unlocked. ") + RelicClues[m_quest.relicStep]);
        }
        XiCrash::Event("Quests: relic %d unlocked.", m_quest.relicStep);
        SaveQuests();
    }

    void Renderer::RelicAnswer(int shown)
    {
        auto& p = m_relicPuzzle;
        if (!p.open || p.kind != 0 || p.feedback > 0.0f) return;
        shown = std::clamp(shown, 0, 2);
        p.choice = shown;
        if (p.shuffle[shown] == 0) { RelicSolved(); return; }
        p.firstTry = false;
        p.feedback = 1.2f;
        m_quest.relicScore = std::max(0, m_quest.relicScore - 25);
        m_audio.Play(Sound::Thunk, 0.6f);
        QuestToast(L"The lock holds (-25). Try another answer.", 2.0f);
    }

    void Renderer::RelicRune(int dir)
    {
        auto& p = m_relicPuzzle;
        if (!p.open || p.kind != 1 || p.playing || p.feedback > 0.0f) return;
        if (p.entered < static_cast<int>(p.seq.size()) && p.seq[static_cast<size_t>(p.entered)] == (dir & 3))
        {
            ++p.entered;
            m_audio.Play(Sound::Land, 0.4f);
            if (p.entered >= static_cast<int>(p.seq.size())) RelicSolved();
            return;
        }
        // Wrong rune: the runes play again (a new order).
        p.firstTry = false;
        m_quest.relicScore = std::max(0, m_quest.relicScore - 25);
        m_audio.Play(Sound::Thunk, 0.6f);
        QuestToast(L"Wrong rune (-25). Watch again.", 2.0f);
        for (auto& r : p.seq) r = static_cast<int>(Random01() * 3.99f);
        p.entered = 0;
        p.feedback = 0.8f;
        p.playing = true;
        p.shown = 0;
        p.timer = 1.4f;
    }

    void Renderer::UpdateRelicPuzzleInput(GamepadReading const& r, GamepadButtons previous)
    {
        auto pressed = [&](GamepadButtons b) { return AHas(r.Buttons, b) && !AHas(previous, b); };
        auto& p = m_relicPuzzle;
        if (pressed(GamepadButtons::B) || pressed(GamepadButtons::View)) { p.open = false; QuestToast(L"The relic waits. Press up beside it to try again."); return; }
        if (p.kind == 0)
        {
            if (p.feedback > 0.0f) return;
            bool up = pressed(GamepadButtons::DPadUp) || (r.LeftThumbstickY > 0.6 && m_prevStickY <= 0.6);
            bool down = pressed(GamepadButtons::DPadDown) || (r.LeftThumbstickY < -0.6 && m_prevStickY >= -0.6);
            m_prevStickY = r.LeftThumbstickY;
            if (up) p.choice = (p.choice + 2) % 3;
            if (down) p.choice = (p.choice + 1) % 3;
            if (pressed(GamepadButtons::A)) RelicAnswer(p.choice);
            return;
        }
        if (pressed(GamepadButtons::DPadUp)) RelicRune(0);
        else if (pressed(GamepadButtons::DPadRight)) RelicRune(1);
        else if (pressed(GamepadButtons::DPadDown)) RelicRune(2);
        else if (pressed(GamepadButtons::DPadLeft)) RelicRune(3);
    }

    void Renderer::DrawRelicPuzzle()
    {
        auto& p = m_relicPuzzle;
        float w = static_cast<float>(m_width), h = static_cast<float>(m_height);
        float pw = std::min(820.0f, w - 40.0f), ph = 380.0f;
        float x = (w - pw) * 0.5f, y = std::max(10.0f, (h - ph) * 0.5f);
        D2D1_ROUNDED_RECT panel = D2D1::RoundedRect(D2D1::RectF(x, y, x + pw, y + ph), 16.0f, 16.0f);
        m_d2dContext->FillRoundedRectangle(panel, m_panelBrush.get());
        m_d2dContext->DrawRoundedRectangle(panel, m_goldBrush.get(), 2.0f);
        auto text = [&](std::wstring const& s, float ty, float th, IDWriteTextFormat* f, ID2D1Brush* b)
        {
            m_d2dContext->DrawText(s.c_str(), static_cast<UINT32>(s.size()), f, D2D1::RectF(x + 28, ty, x + pw - 28, ty + th), b);
        };
        text(L"Relic " + std::to_wstring(p.relic + 1) + L" of 7 is locked   \u00B7   " + PlayerTitleName() + L"'s score " + std::to_wstring(m_quest.relicScore),
             y + 14, 34, m_textFormat.get(), m_goldBrush.get());
        if (p.kind == 0)
        {
            LockRiddle const& lr = LockRiddles[p.relic / 2];
            text(lr.q, y + 50, 90, m_titleFormat.get(), m_textBrush.get());
            for (int i = 0; i < 3; ++i)
            {
                float ry = y + 150 + i * 58.0f;
                if (HudHover(D2D1::RectF(x + 20, ry, x + pw - 20, ry + 50)) && p.feedback <= 0.0f) p.choice = i;
                bool sel = i == p.choice;
                ID2D1Brush* border = sel ? (p.feedback > 0.0f ? m_lockBrush.get() : m_accentBrush.get()) : m_panelBrush.get();
                m_d2dContext->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(x + 20, ry, x + pw - 20, ry + 50), 10.0f, 10.0f), border, sel ? 3.0f : 2.0f);
                std::wstring a = std::to_wstring(i + 1) + L".  " + lr.a[p.shuffle[i]];
                m_d2dContext->DrawText(a.c_str(), static_cast<UINT32>(a.size()), m_textFormat.get(), D2D1::RectF(x + 40, ry + 12, x + pw - 40, ry + 50), m_textBrush.get());
            }
            text(m_keysOnly ? L"\u2191\u2193 choose   Space or 1-3: answer   Q: later" : L"D-pad: choose   A: answer   B: later", y + ph - 46, 36, m_textFormat.get(), m_accentBrush.get());
            return;
        }
        text(p.playing ? L"Watch the runes..." : L"Now repeat them on the D-pad (the arrow keys on a keyboard).", y + 50, 50, m_titleFormat.get(), m_textBrush.get());
        float cell = std::min(96.0f, (pw - 60.0f) / static_cast<float>(p.seq.size()));
        float count = static_cast<float>(p.seq.size());
        float rx = x + (pw - cell * count) * 0.5f;
        for (size_t i = 0; i < p.seq.size(); ++i)
        {
            float fi = static_cast<float>(i);
            D2D1_RECT_F box = D2D1::RectF(rx + fi * cell + 6, y + 140, rx + (fi + 1.0f) * cell - 6, y + 140 + cell - 12);
            bool lit = p.playing ? static_cast<int>(i) == p.shown - 1 : static_cast<int>(i) < p.entered;
            m_d2dContext->DrawRoundedRectangle(D2D1::RoundedRect(box, 10.0f, 10.0f), lit ? m_goldBrush.get() : m_accentBrush.get(), lit ? 4.0f : 2.0f);
            if ((p.playing && static_cast<int>(i) == p.shown - 1) || (!p.playing && static_cast<int>(i) < p.entered))
            {
                const wchar_t* g = RuneGlyph(p.seq[i]);
                m_titleFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
                m_d2dContext->DrawText(g, 1, m_titleFormat.get(), D2D1::RectF(box.left, box.top + (box.bottom - box.top) * 0.2f, box.right, box.bottom), m_goldBrush.get());
                m_titleFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
            }
        }
        text(L"Runes entered: " + std::to_wstring(p.entered) + L" of " + std::to_wstring(p.seq.size()), y + 260, 36, m_textFormat.get(), m_textBrush.get());
        text(m_keysOnly ? L"Arrow keys: runes   Q: later" : L"D-pad: runes   B: later", y + ph - 46, 36, m_textFormat.get(), m_accentBrush.get());
    }

    // ------------------------------------------------------------------ Guardian Gauntlet

    void Renderer::StartGauntlet()
    {
        if (m_guardian.active) { QuestToast(L"Finish the Guardian Trial first."); return; }
        if (m_riding) DismountBike();
        if (m_flying) SetFlying(false);
        m_gauntlet = GauntletState{};
        m_gauntlet.active = true;
        m_gauntlet.shield = ShieldMax;
        for (int a = 0; a < ActCount; ++a) m_gauntlet.prevAction[a] = m_action[a];
        m_playerPos = XMFLOAT3(ArenaCentre.x - 6.5f, 0.0f, ArenaCentre.z);
        m_velY = 0.0f; m_grounded = true;
        m_yaw = m_bodyYaw = XM_PIDIV2;
        m_quest.tracked = QuestGauntlet;
        ++m_quest.gauntletTries;
        StartGauntletWave(1);
        m_audio.Play(Sound::SwordOn);
        Say(PlayerTitleName() + L", welcome to the Guardian Gauntlet. Three waves, then Guardian Prime. Hit the gold zones, jump the red beams and the rings, crouch under the violet beams.");
        SaveQuests();
    }

    void Renderer::StartGauntletWave(int wave)
    {
        auto& g = m_gauntlet;
        g.wave = wave;
        g.bots.clear();
        g.rings.clear();
        g.intermission = 0.0f;
        g.ringTimer = 5.0f;
        g.strikeTimer = 4.0f;
        g.strikeWarn = 0.0f;
        auto add = [&](XMFLOAT3 pos, int hp, float speed, float warn, float length, bool dbl, float scale, bool prime)
        {
            GauntletBot b;
            b.pos = pos; b.hp = b.maxHp = hp; b.speed = speed; b.warnTime = warn; b.length = length; b.doubleBeam = dbl;
            b.scale = scale; b.prime = prime;
            b.beamAngle = Random01() * XM_2PI;
            b.beamWarn = warn + 0.8f;
            b.high = Random01() < 0.5f;
            b.zone = static_cast<int>(Random01() * 3.99f);
            g.bots.push_back(b);
        };
        const XMFLOAT3 c = ArenaCentre;
        switch (wave)
        {
        case 1: add(c, 3, 2.2f, 1.1f, 7.5f, false, 1.0f, false); break;
        case 2:
            add(XMFLOAT3(c.x - 3.5f, 0, c.z), 3, 2.6f, 0.95f, 5.0f, false, 1.0f, false);
            add(XMFLOAT3(c.x + 3.5f, 0, c.z), 3, 2.6f, 0.95f, 5.0f, false, 1.0f, false);
            break;
        case 3:
            for (int i = 0; i < 3; ++i)
            {
                float a = XM_2PI * i / 3.0f;
                add(XMFLOAT3(c.x + std::sin(a) * 4.0f, 0, c.z + std::cos(a) * 4.0f), 3, 3.0f, 0.8f, 4.2f, true, 1.0f, false);
            }
            break;
        default: add(c, 8, 2.5f, 0.85f, 9.5f, false, 1.8f, true); break;
        }
        QuestToast(wave <= 3 ? L"Wave " + std::to_wstring(wave) + L" of 3!" : std::wstring(L"Guardian Prime awakens!"), 2.5f);
        if (wave > 3) Say(L"Guardian Prime. Watch for the strike circle and step out of it.");
        m_audio.Play(Sound::SwordOn, 0.7f);
    }

    void Renderer::EndGauntlet(bool won, const wchar_t* why)
    {
        auto& g = m_gauntlet;
        if (!g.active) return;
        g.active = false;
        g.bots.clear();
        g.rings.clear();
        if (won)
        {
            int timeBonus = std::max(0, static_cast<int>((240.0f - g.time) * 5.0f));
            g.score += 1000 + timeBonus + g.shield * 100;
            bool first = !m_quest.gauntletDone;
            bool best = g.score > m_quest.gauntletBest;
            m_quest.gauntletDone = true;
            if (best) m_quest.gauntletBest = g.score;
            m_audio.Play(Sound::Ding);
            QuestToast((first ? PlayerTitleName() + L" is the Gauntlet Champion! " : std::wstring(L"Gauntlet cleared! ")) + L"Score " + std::to_wstring(g.score) +
                       (best ? L" (new best)" : L""), 5.0f);
            Say(first ? PlayerTitleName() + L", Guardian Prime falls. You earned the Gauntlet Champion badge."
                      : L"Guardian Prime falls again. Score " + std::to_wstring(g.score) + L".");
            XiCrash::Event("Quests: Guardian Gauntlet won, score %d, best combo %d.", g.score, g.bestCombo);
            PlaceQueue();
        }
        else
        {
            m_audio.Play(Sound::Thunk);
            QuestToast(std::wstring(L"Gauntlet over: ") + why + L". Score " + std::to_wstring(g.score) + L". Use the console to go again.", 4.5f);
            Say(std::wstring(L"The gauntlet is over. ") + why + L".");
        }
        SaveQuests();
    }

    XMFLOAT3 Renderer::GauntletZonePos(GauntletBot const& b) const
    {
        float a = XM_PIDIV2 * static_cast<float>(b.zone & 3);
        return XMFLOAT3(b.pos.x + std::sin(a) * 0.95f * b.scale, 1.0f * b.scale, b.pos.z + std::cos(a) * 0.95f * b.scale);
    }

    void Renderer::GauntletHit(XMFLOAT3 from)
    {
        auto& g = m_gauntlet;
        if (g.hurt > 0.0f) return;
        --g.shield;
        g.combo = 0;
        g.hurt = 1.0f;
        m_audio.Play(Sound::Crash, 0.8f);
        float dx = m_playerPos.x - from.x, dz = m_playerPos.z - from.z;
        float d = std::max(0.3f, std::sqrt(dx * dx + dz * dz));
        m_playerPos.x += dx / d * 1.2f;
        m_playerPos.z += dz / d * 1.2f;
        if (g.shield <= 0) { EndGauntlet(false, L"the shields ran out"); return; }
        QuestToast(L"Hit! Shield " + std::to_wstring(g.shield) + L" of 5. Combo lost.", 1.5f);
    }

    void Renderer::GauntletDodge()
    {
        m_gauntlet.score += 50;
        ++m_gauntlet.dodges;
        QuestToast(L"Clean dodge! +50", 1.0f);
    }

    void Renderer::UpdateGauntlet(float dt)
    {
        auto& g = m_gauntlet;
        if (!g.active) return;
        g.time += dt;
        g.hurt = std::max(0.0f, g.hurt - dt);
        if (m_flying) { SetFlying(false); QuestToast(L"No thrusters in the arena.", 1.5f); }
        float adx = m_playerPos.x - ArenaCentre.x, adz = m_playerPos.z - ArenaCentre.z;
        if (std::sqrt(adx * adx + adz * adz) > ArenaRadius + 3.0f) { EndGauntlet(false, L"you left the arena"); return; }

        // Between waves.
        if (g.intermission > 0.0f)
        {
            if ((g.intermission -= dt) <= 0.0f) StartGauntletWave(g.wave + 1);
            return;
        }

        // Each guardian's beam: shown for a moment, then one turn round the guardian.
        for (auto& b : g.bots)
        {
            b.flash = std::max(0.0f, b.flash - dt * 3.0f);
            if (b.beamWarn > 0.0f) { if ((b.beamWarn -= dt) <= 0.0f) b.beamLeft = XM_2PI; continue; }
            float step = std::min(b.beamLeft, b.speed * dt);
            float from = b.beamAngle;
            b.beamAngle += step;
            b.beamLeft -= step;
            float dx = m_playerPos.x - b.pos.x, dz = m_playerPos.z - b.pos.z;
            float dist = std::sqrt(dx * dx + dz * dz);
            if (dist > 0.6f * b.scale && dist < b.length + 0.4f)
            {
                float pa = std::atan2(dx, dz);
                bool crossed = false;
                for (int k = 0; k < (b.doubleBeam ? 2 : 1); ++k)
                {
                    float rel = std::fmod(pa - from - XM_PI * k + XM_2PI * 4.0f, XM_2PI);
                    if (rel <= step + 0.12f) crossed = true;
                }
                if (crossed)
                {
                    bool dodged = b.high ? m_crouch > 0.5f : HeightAboveGround() > 0.4f;
                    if (dodged) GauntletDodge(); else GauntletHit(b.pos);
                    if (!g.active) return;
                }
            }
            if (b.beamLeft <= 0.0f)
            {
                b.high = Random01() < 0.5f;
                b.beamWarn = b.warnTime;
                if (b.prime && b.hp <= b.maxHp / 2) b.doubleBeam = true;   // Prime's second phase
            }
        }

        // Shockwave rings (waves 2 and 3, and Prime): jump them.
        if (g.wave >= 2 && !g.bots.empty())
        {
            if ((g.ringTimer -= dt) <= 0.0f)
            {
                g.ringTimer = g.wave == 2 ? 6.0f : g.wave == 3 ? 4.5f : 5.0f;
                GauntletRing ring;
                ring.centre = g.bots[static_cast<size_t>(Random01() * 0.999f * static_cast<float>(g.bots.size()))].pos;
                g.rings.push_back(ring);
                m_audio.Play(Sound::Thunk, 0.5f);
            }
        }
        for (auto& ring : g.rings)
        {
            ring.radius += 5.0f * dt;
            if (ring.resolved) continue;
            float dx = m_playerPos.x - ring.centre.x, dz = m_playerPos.z - ring.centre.z;
            if (std::fabs(std::sqrt(dx * dx + dz * dz) - ring.radius) < 0.4f)
            {
                ring.resolved = true;
                if (HeightAboveGround() > 0.4f) GauntletDodge(); else GauntletHit(ring.centre);
                if (!g.active) return;
            }
        }
        g.rings.erase(std::remove_if(g.rings.begin(), g.rings.end(), [](GauntletRing const& r) { return r.radius > ArenaRadius + 4.0f; }), g.rings.end());

        // Guardian Prime's targeted strike: a circle on the player, then the strike.
        if (g.wave >= 4)
        {
            if (g.strikeWarn > 0.0f)
            {
                if ((g.strikeWarn -= dt) <= 0.0f)
                {
                    float dx = m_playerPos.x - g.strikeAt.x, dz = m_playerPos.z - g.strikeAt.z;
                    m_audio.Play(Sound::Crash, 0.7f);
                    if (dx * dx + dz * dz < 1.7f * 1.7f) GauntletHit(g.strikeAt); else GauntletDodge();
                    if (!g.active) return;
                    g.strikeTimer = 4.0f;
                }
            }
            else if ((g.strikeTimer -= dt) <= 0.0f)
            {
                g.strikeAt = XMFLOAT3(m_playerPos.x, 0.0f, m_playerPos.z);
                g.strikeWarn = 1.2f;
            }
        }

        // A swing or kick landing near a lit zone strikes it; close to the centre is a precision hit.
        for (int a = 0; a < ActCount; ++a)
        {
            float prev = g.prevAction[a], now = m_action[a];
            g.prevAction[a] = now;
            if (!(prev < 0.35f && now >= 0.35f)) continue;
            int bestBot = -1;
            float bestD = 1e9f;
            for (int i = 0; i < static_cast<int>(g.bots.size()); ++i)
            {
                XMFLOAT3 zp = GauntletZonePos(g.bots[static_cast<size_t>(i)]);
                float zx = m_playerPos.x - zp.x, zz = m_playerPos.z - zp.z;
                float d = std::sqrt(zx * zx + zz * zz);
                if (d < 1.9f * g.bots[static_cast<size_t>(i)].scale && d < bestD) { bestD = d; bestBot = i; }
            }
            if (bestBot < 0) continue;
            auto& b = g.bots[static_cast<size_t>(bestBot)];
            bool precise = bestD < (b.prime ? 1.6f : 1.0f);
            float mult = 1.0f + 0.25f * static_cast<float>(std::min(g.combo, 8));
            int points = static_cast<int>((precise ? 150.0f : 100.0f) * mult);
            g.score += points;
            ++g.combo;
            g.bestCombo = std::max(g.bestCombo, g.combo);
            if (precise) ++g.precise;
            --b.hp;
            b.flash = 1.0f;
            QuestBurst(XMFLOAT3(b.pos.x, 1.6f * b.scale, b.pos.z), AGold, 16, 3.0f);   // 1.43
            int z = b.zone;
            while (z == b.zone) z = static_cast<int>(Random01() * 3.99f);
            b.zone = z;
            m_audio.Play(Sound::Hit);
            wchar_t msg[96];
            swprintf_s(msg, L"%s +%d   Combo x%d", precise ? L"Precision!" : L"Hit!", points, g.combo);
            QuestToast(msg, 1.2f);
            if (b.hp <= 0)
            {
                bool prime = b.prime;
                g.score += 200;
                g.bots.erase(g.bots.begin() + bestBot);
                m_audio.Play(Sound::Crash);
                if (prime) { EndGauntlet(true, L""); return; }
                if (g.bots.empty())
                {
                    g.score += 300 * g.wave;
                    g.intermission = 2.5f;
                    g.rings.clear();
                    QuestToast(L"Wave " + std::to_wstring(g.wave) + L" cleared! +" + std::to_wstring(300 * g.wave), 2.5f);
                }
            }
            break;
        }
    }

    void Renderer::DrawGauntletMeter(float x, float y, float w)
    {
        auto& g = m_gauntlet;
        float fill = std::min(1.0f, static_cast<float>(g.combo) / 8.0f);
        D2D1_RECT_F bar = D2D1::RectF(x, y, x + w * 0.6f, y + 16);
        m_d2dContext->DrawRectangle(bar, m_accentBrush.get(), 1.5f);
        m_d2dContext->FillRectangle(D2D1::RectF(bar.left + 2, bar.top + 2, bar.left + 2 + (bar.right - bar.left - 4) * fill, bar.bottom - 2), m_goldBrush.get());
        std::wstring shields;
        for (int i = 0; i < ShieldMax; ++i) shields += i < g.shield ? L"\u25C6" : L"\u25C7";
        m_d2dContext->DrawText(shields.c_str(), static_cast<UINT32>(shields.size()), m_textFormat.get(),
            D2D1::RectF(x + w * 0.64f, y - 6, x + w, y + 22), g.shield <= 2 ? m_lockBrush.get() : m_accentBrush.get());
    }

    // ------------------------------------------------------------------ each frame

    void Renderer::UpdateAdvanced(float dt, bool free)
    {
        if (m_quest.relicDone && m_vaultOpen < 1.0f) m_vaultOpen = std::min(1.0f, m_vaultOpen + dt * 0.6f);
        // The rune lock plays its runes one at a time.
        auto& p = m_relicPuzzle;
        if (p.open)
        {
            p.feedback = std::max(0.0f, p.feedback - dt);
            if (p.kind == 1 && p.playing && (p.timer -= dt) <= 0.0f)
            {
                if (p.shown < static_cast<int>(p.seq.size())) { ++p.shown; p.timer = 0.7f; m_audio.Play(Sound::Land, 0.35f); }
                else p.playing = false;
            }
        }
        UpdateGauntlet(dt);
        if (!free) return;

        // Decoy emblems, while the hunt is on.
        if (m_quest.relicStarted && !m_quest.relicDone)
        {
            XMFLOAT3 body(m_playerPos.x, m_playerPos.y + 0.9f, m_playerPos.z);
            for (int i = 0; i < DecoyCount; ++i)
            {
                if (m_quest.decoyTaken & (1 << i)) continue;
                float dx = body.x - DecoySpots[i].x, dy = body.y - DecoySpots[i].y, dz = body.z - DecoySpots[i].z;
                if (dx * dx + dy * dy + dz * dz > 1.5f * 1.5f) continue;
                m_quest.decoyTaken |= 1 << i;
                m_quest.relicScore = std::max(0, m_quest.relicScore - 75);
                m_audio.Play(Sound::Thunk);
                QuestToast(L"A decoy! -75. Real relics are crystals, not emblems.", 2.5f);
                SaveQuests();
            }
        }
    }

    // ------------------------------------------------------------------ drawing

    void Renderer::DrawAdvancedWorld(bool holograms)
    {
        BuildAdvancedModels();
        auto at = [](XMFLOAT3 p, float yaw = 0.0f) { return XMMatrixRotationY(yaw) * XMMatrixTranslation(p.x, p.y, p.z); };
        ID3D11ShaderResourceView* white = m_whiteTexture.get();
        float pulse = 0.5f + 0.5f * std::sin(m_time * 4.0f);
        auto ringOf = [&](XMFLOAT3 c, float radius, XMFLOAT3 colour, float glow, float y)
        {
            const int segs = 28;
            for (int i = 0; i < segs; ++i)
            {
                float a0 = XM_2PI * i / segs, a1 = XM_2PI * (i + 1) / segs;
                XMFLOAT3 p0(c.x + std::sin(a0) * radius, y, c.z + std::cos(a0) * radius);
                XMFLOAT3 p1(c.x + std::sin(a1) * radius, y, c.z + std::cos(a1) * radius);
                DrawMesh(m_cubeVB.get(), m_cubeIB.get(), DXGI_FORMAT_R16_UINT, 0, m_cubeIndexCount, SegMat(p0, p1, 0.12f), colour, glow, AModeSolid, white);
            }
        };

        if (holograms)
        {
            DrawQuestPieces(m_questArena, at(ArenaCentre), m_gauntlet.active ? 0.3f * pulse : 0.0f, true);
            return;
        }

        // The Sealed Vault, its seal's sockets lighting up as relics are found, and its doors.
        DrawQuestPieces(m_questVault, at(VaultPos), m_advNear == 1 ? 0.3f * pulse : 0.0f, false);
        for (int i = 0; i < RelicCount; ++i)
        {
            float a = XM_2PI * i / RelicCount;
            bool lit = m_quest.relicDone || (m_quest.relicStarted && i < m_quest.relicStep);
            XMFLOAT3 s(VaultPos.x + std::sin(a) * 0.75f, 2.4f + std::cos(a) * 0.75f, VaultPos.z + 0.75f);
            DrawMesh(m_sphereVB.get(), m_sphereIB.get(), DXGI_FORMAT_R16_UINT, 0, m_sphereIndexCount,
                     XMMatrixScaling(0.26f, 0.26f, 0.26f) * XMMatrixTranslation(s.x, s.y, s.z), lit ? RelicColours[i] : ASteel, lit ? 1.4f : 0.0f, AModeSolid, white);
        }
        float slide = 1.15f * m_vaultOpen;
        for (int side = -1; side <= 1; side += 2)
            DrawMesh(m_cubeVB.get(), m_cubeIB.get(), DXGI_FORMAT_R16_UINT, 0, m_cubeIndexCount,
                     XMMatrixScaling(2.3f, 3.6f, 0.3f) * XMMatrixTranslation(VaultPos.x + side * (1.15f + slide), 1.8f, VaultPos.z + 0.4f),
                     AGoldDark, 0.15f, AModeSolid, white);
        if (m_vaultOpen > 0.0f)   // the treasure inside the open vault
            DrawMesh(m_sphereVB.get(), m_sphereIB.get(), DXGI_FORMAT_R16_UINT, 0, m_sphereIndexCount,
                     XMMatrixScaling(1.2f, 0.9f, 1.2f) * XMMatrixTranslation(VaultPos.x, 0.6f, VaultPos.z - 0.4f), AGold, 1.5f * m_vaultOpen, AModeSolid, white);

        // The relic that is out now, and the decoys.
        if (m_quest.relicStarted && !m_quest.relicDone)
        {
            if (m_quest.relicStep < RelicCount)
            {
                XMFLOAT3 r = RelicSpots[m_quest.relicStep];
                r.y += 0.15f * std::sin(m_time * 2.0f);
                std::vector<Piece> relic = m_questRelic;
                relic[2].color = RelicColours[m_quest.relicStep];
                DrawQuestPieces(relic, XMMatrixRotationY(m_time * 1.2f) * at(r), (m_advNear == 2 ? 0.6f : 0.2f) * pulse, false);
            }
            for (int i = 0; i < DecoyCount; ++i)
            {
                if (m_quest.decoyTaken & (1 << i)) continue;
                XMFLOAT3 d = DecoySpots[i];
                d.y += 0.12f * std::sin(m_time * 2.0f + i * 1.3f);
                DrawQuestPieces(m_questDecoy, XMMatrixRotationY(m_time * 1.6f + i) * at(d), 0.15f * pulse, false);
            }
        }

        // The gauntlet console, and the guardians while the gauntlet runs.
        {
            std::vector<Piece> console = {
                AP({ 0, 0.55f, 0 }, { 0.7f, 1.1f, 0.7f }, ASteel, MeshKind::Cylinder),
                AP({ 0, 1.15f, 0 }, { 0.9f, 0.1f, 0.9f }, AViolet, MeshKind::Cylinder, { 0, 0, 0 }, 0.9f),
                AP({ 0, 1.55f, 0 }, { 0.5f, 0.5f, 0.5f }, ARed, MeshKind::Sphere, { 0, 0, 0 }, 1.0f),
            };
            DrawQuestPieces(console, at(ArenaConsole), m_advNear == 3 ? 0.4f * pulse : 0.0f, false);
        }
        auto& g = m_gauntlet;
        if (!g.active) return;
        for (auto const& b : g.bots)
        {
            std::vector<Piece> body = {
                AP({ 0, 0.2f, 0 }, { 1.6f, 0.4f, 1.6f }, ASteel, MeshKind::Cylinder),
                AP({ 0, 1.2f, 0 }, { 1.0f, 1.8f, 1.0f }, ASteel, MeshKind::Cylinder),
                AP({ 0, 2.35f, 0 }, { 0.8f, 0.7f, 0.8f }, ASteel, MeshKind::Sphere),
                AP({ 0, 2.4f, 0.32f }, { 0.6f, 0.14f, 0.2f }, b.prime ? AViolet : ARed, MeshKind::Cube, { 0, 0, 0 }, 1.5f),
                AP({ 0.75f, 1.9f, 0 }, { 0.5f, 0.35f, 0.5f }, ASteel, MeshKind::Sphere),
                AP({ -0.75f, 1.9f, 0 }, { 0.5f, 0.35f, 0.5f }, ASteel, MeshKind::Sphere),
            };
            if (b.prime)
            {
                body.push_back(AP({ 0.3f, 2.85f, 0 }, { 0.12f, 0.5f, 0.12f }, AGold, MeshKind::Cylinder, { 0, 0, -0.4f }, 0.8f));   // crown horns
                body.push_back(AP({ -0.3f, 2.85f, 0 }, { 0.12f, 0.5f, 0.12f }, AGold, MeshKind::Cylinder, { 0, 0, 0.4f }, 0.8f));
            }
            DrawQuestPieces(body, XMMatrixScaling(b.scale, b.scale, b.scale) * at(b.pos, b.beamAngle), 1.5f * b.flash, false);
            XMFLOAT3 zp = GauntletZonePos(b);
            DrawMesh(m_sphereVB.get(), m_sphereIB.get(), DXGI_FORMAT_R16_UINT, 0, m_sphereIndexCount,
                     XMMatrixScaling(0.45f * b.scale, 0.45f * b.scale, 0.45f * b.scale) * XMMatrixTranslation(zp.x, zp.y, zp.z), AGold, 1.2f + 0.8f * pulse, AModeSolid, white);
            // Health pips over its head.
            for (int i = 0; i < b.maxHp; ++i)
            {
                float off = (i - (b.maxHp - 1) * 0.5f) * 0.3f;
                DrawMesh(m_cubeVB.get(), m_cubeIB.get(), DXGI_FORMAT_R16_UINT, 0, m_cubeIndexCount,
                         XMMatrixScaling(0.2f, 0.12f, 0.06f) * XMMatrixTranslation(b.pos.x + off, 3.2f * b.scale, b.pos.z),
                         i < b.hp ? ARed : ASteel, i < b.hp ? 1.0f : 0.0f, AModeSolid, white);
            }
            // The beam (thin and flashing while it's being shown).
            float h = b.high ? 1.5f : 0.3f;
            bool warn = b.beamWarn > 0.0f;
            float glow = warn ? 0.4f + 1.2f * (0.5f + 0.5f * std::sin(m_time * 18.0f)) : 1.6f;
            for (int k = 0; k < (b.doubleBeam ? 2 : 1); ++k)
            {
                float a = b.beamAngle + XM_PI * k;
                XMFLOAT3 from(b.pos.x, h, b.pos.z);
                XMFLOAT3 to(b.pos.x + std::sin(a) * b.length, h, b.pos.z + std::cos(a) * b.length);
                DrawMesh(m_cubeVB.get(), m_cubeIB.get(), DXGI_FORMAT_R16_UINT, 0, m_cubeIndexCount, SegMat(from, to, warn ? 0.1f : 0.2f),
                         b.high ? AViolet : ARed, glow, AModeSolid, white);
            }
        }
        for (auto const& ring : g.rings) ringOf(ring.centre, ring.radius, AGold, 1.4f, 0.12f);
        if (g.strikeWarn > 0.0f) ringOf(g.strikeAt, 1.7f, ARed, 0.6f + 1.4f * (0.5f + 0.5f * std::sin(m_time * 20.0f)), 0.06f);
    }

    // ------------------------------------------------------------------ text for the tracker and the quest list

    std::wstring Renderer::AdvancedTrackerText(int quest) const
    {
        wchar_t b[320];
        if (quest == QuestRelic)
        {
            if (m_quest.relicDone)
                swprintf_s(b, L"Complete: the vault is open, Relic Master badge earned.\nBest score: %d", m_quest.relicBest);
            else if (!m_quest.relicStarted)
                swprintf_s(b, L"Read the clue at the Sealed Vault, north-west past the store. Seven relics, one after another; decoys cost points.");
            else if (m_quest.relicStep >= RelicCount)
                swprintf_s(b, L"Relic 7/7   Score %d\nTake the relics back to the Sealed Vault and open it.", m_quest.relicScore);
            else
                swprintf_s(b, L"Relic %d/7   Score %d\n%s", m_quest.relicStep, m_quest.relicScore, RelicClues[m_quest.relicStep] + 14);   // the clue after "Relic n of 7: "
            return b;
        }
        auto const& g = m_gauntlet;
        if (g.active)
        {
            int mins = static_cast<int>(g.time) / 60, secs = static_cast<int>(g.time) % 60;
            std::wstring stage = g.wave <= 3 ? L"Wave " + std::to_wstring(g.wave) + L" of 3" : std::wstring(L"Guardian Prime");
            if (g.intermission > 0.0f) stage += L" cleared";
            float mult = 1.0f + 0.25f * static_cast<float>(std::min(g.combo, 8));
            swprintf_s(b, L"%s   Score %d   %d:%02d\nCombo x%d (%.2fx points)   Precision %d   Dodges %d",
                       stage.c_str(), g.score, mins, secs, g.combo, mult, g.precise, g.dodges);
            return b;
        }
        if (m_quest.gauntletDone)
            swprintf_s(b, L"Complete: Gauntlet Champion badge earned.\nBest score: %d. The arena is south-east, past the guardian bay.", m_quest.gauntletBest);
        else
            swprintf_s(b, L"Go to the arena south-east of the guardian bay and use its console. Three waves, then Guardian Prime.");
        return b;
    }

    void Renderer::AdvancedPanelStatus(int quest, wchar_t* status, size_t size, bool& complete) const
    {
        if (quest == QuestRelic)
        {
            complete = m_quest.relicDone;
            if (complete) swprintf_s(status, size, L"Vault open \u00B7 Relic Master \u00B7 best %d", m_quest.relicBest);
            else if (m_quest.relicStarted) swprintf_s(status, size, L"Relic %d/7 \u00B7 score %d", m_quest.relicStep, m_quest.relicScore);
            else swprintf_s(status, size, L"Not started");
            return;
        }
        complete = m_quest.gauntletDone;
        if (m_gauntlet.active) swprintf_s(status, size, L"Running \u00B7 score %d", m_gauntlet.score);
        else if (complete) swprintf_s(status, size, L"Champion \u00B7 best %d", m_quest.gauntletBest);
        else swprintf_s(status, size, L"Not won yet (%d tries)", m_quest.gauntletTries);
    }

    void Renderer::RestartAdvanced(int quest)
    {
        if (quest == QuestRelic)   // the Relic Master badge and best score stay
        {
            m_quest.relicStarted = false;
            m_quest.relicStep = 0;
            m_quest.relicScore = 0;
            m_quest.decoyTaken = 0;
            m_relicPuzzle.open = false;
            if (!m_quest.relicDone) m_vaultOpen = 0.0f;
        }
        else if (m_gauntlet.active) { m_gauntlet.active = false; m_gauntlet.bots.clear(); m_gauntlet.rings.clear(); }
    }

    // ------------------------------------------------------------------ build check (part of --quest-selftest)

    bool Renderer::AdvancedSelfTestStep()
    {
        auto check = [&](bool ok, const wchar_t* what) { if (!ok) { m_questSelfTestFail += what; m_questSelfTestFail += L"; "; } };
        auto go = [&](XMFLOAT3 feet) { m_playerPos = feet; m_velY = 0.0f; };
        int& s = m_advSelfStep;
        if (m_gauntlet.active) m_gauntlet.hurt = 99.0f;   // the self-test doesn't dodge
        switch (s)
        {
        case 0:
            m_flying = false; m_grounded = true;
            go(VaultFront); QuestInteract();
            check(m_quest.relicStarted && m_quest.relicStep == 0, L"relic hunt start");
            m_flying = true; m_grounded = false;   // relics can be high up
            ++s; return false;
        default: break;
        }
        // Steps 1..21: for each relic, go to it, open its lock, solve it. After relic 1, grab a decoy.
        if (s >= 1 && s <= 3 * RelicCount)
        {
            int relic = (s - 1) / 3, phase = (s - 1) % 3;
            if (phase == 0)
            {
                go(XMFLOAT3(RelicSpots[relic].x, RelicSpots[relic].y - 0.9f, RelicSpots[relic].z));
                QuestInteract();
                check(m_relicPuzzle.open && m_relicPuzzle.relic == relic, L"relic lock open");
            }
            else if (phase == 1)
            {
                if (m_relicPuzzle.kind == 0)
                {
                    int wrong = m_relicPuzzle.shuffle[0] == 0 ? 1 : 0;   // one wrong answer first (costs 25), then the right one
                    if (relic == 0) RelicAnswer(wrong);
                    m_relicPuzzle.feedback = 0.0f;
                    for (int i = 0; i < 3; ++i) if (m_relicPuzzle.shuffle[i] == 0) { RelicAnswer(i); break; }
                }
                else
                {
                    m_relicPuzzle.playing = false;
                    std::vector<int> seq = m_relicPuzzle.seq;
                    for (int d : seq) RelicRune(d);
                }
                check(m_quest.relicStep == relic + 1 && !m_relicPuzzle.open, L"relic lock solved");
            }
            else if (relic == 0)
            {
                int before = m_quest.relicScore;   // 150 (one wrong try)
                go(XMFLOAT3(DecoySpots[0].x, DecoySpots[0].y - 0.9f, DecoySpots[0].z));
                UpdateAdvanced(0.0f, true);
                check(m_quest.relicScore == std::max(0, before - 75) && (m_quest.decoyTaken & 1), L"decoy costs points");
            }
            ++s;
            return false;
        }
        if (s == 3 * RelicCount + 1)
        {
            m_flying = false; m_grounded = true;
            go(VaultFront); QuestInteract();
            check(m_quest.relicDone && m_quest.relicBest > 0, L"vault opens");
            go(ArenaConsole); QuestInteract();
            check(m_gauntlet.active && m_gauntlet.wave == 1, L"gauntlet start");
            ++s;
            return false;
        }
        if (s >= 3 * RelicCount + 2 && s < 3 * RelicCount + 2 + 400)
        {
            if (m_gauntlet.active)
            {
                if (m_gauntlet.intermission > 0.0f) m_gauntlet.intermission = 0.01f;
                if (m_action[ActRightArm] < 0.0f && !m_gauntlet.bots.empty())
                {
                    auto const& b = m_gauntlet.bots.front();
                    XMFLOAT3 zp = GauntletZonePos(b);
                    float ox = zp.x - b.pos.x, oz = zp.z - b.pos.z;
                    float ol = std::max(0.01f, std::sqrt(ox * ox + oz * oz));
                    go(XMFLOAT3(zp.x + ox / ol * 0.6f, 0.0f, zp.z + oz / ol * 0.6f));   // close to the zone: precision hits
                    StartAction(ActRightArm, L"Strike");
                }
                ++s;
                return false;
            }
            s = 3 * RelicCount + 2 + 400;
        }
        check(m_quest.gauntletDone && m_quest.gauntletBest > 0, L"guardian gauntlet");
        go(XMFLOAT3(0.0f, 0.0f, 8.0f));
        return true;
    }
}

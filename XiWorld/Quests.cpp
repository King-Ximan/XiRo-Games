// © 2026 King Ximan. All rights reserved.
// XiWorld 1.41 - quests for Muse players, each playing as their own avatar.
//
//   1 Emblem Hunt     five golden XiRo emblems hidden around Xi World. All five: the Seeker badge.
//   2 Lantern Riddle  the riddle post by the start gives three riddles from Lantern Over Victoria
//                     (Hong Kong, 2187, Victoria Harbour); answer each by going to the right place.
//   3 Courier Run     pick up the package at the south end, deliver it to the north end in 30 seconds.
//   4 Guardian Trial  in the guardian bay: jump the low beam, crouch under the high one, strike the
//                     lit target zones. Five strikes before three hits: the Guardian badge.
//   5 Treasure Trail  four clues, each pointing to the next, ending at a buried chest.
//   6 Lore Quiz       XiRo asks five questions about Xi World, XiRo and Lantern. Four right: Scholar.
//   7 Fishing         cast from the dock at the lake, wait for a bite, reel in. Three fish.
//   8 Relic Hunt      (QuestsAdvanced.cpp) The Sealed Vault: seven relics, each locked behind a riddle or a rune
//                     puzzle and each appearing only after the one before; decoy emblems cost points. Relic Master.
//   9 Gauntlet        (QuestsAdvanced.cpp) three waves of guardians, then Guardian Prime; precision hits, clean
//                     dodges and a combo meter score points. Gauntlet Champion.
//
// Every player plays as themselves (Xi, Dec 28): their own Muse name, avatar and identity, with their own progress,
// badges and scores. XiRo is only the fallback when no Muse name is set.
//
// Progress is kept per player in the game's folder, beside profile.txt and queue.txt:
//   Quests\<muse name>.txt   (LocalState on the Xbox, %LOCALAPPDATA%\XiWorld on XiWorld.exe)
// Only the Muse name and game progress are written. With no profile set, the player is XiRo and the
// progress goes to Quests\xiro.txt.
//
// Controls: walk up to a quest spot and press D-pad up (the up arrow on a keyboard), or say "check this".
// J, the Gamebar's Quests entry or "quests" opens the quest list. Emblems are picked up by touching them.
#include "pch.h"
#include "Renderer.h"

using namespace DirectX;
using namespace winrt;
using namespace winrt::Windows::Gaming::Input;

namespace
{
    constexpr float QModeSolid = 0.0f;
    constexpr float QModeHologram = 2.0f;
    constexpr float CourierLimit = 30.0f;     // seconds to get the package from the south end to the north end
    constexpr float GuardianLimit = 45.0f;    // seconds in the Guardian Trial
    constexpr int   GuardianStrikesToWin = 5;
    constexpr int   GuardianHitsToLose = 3;
    constexpr float GuardianRing = 7.0f;      // the bay's radius in metres
    constexpr int   QuizLength = 5;
    constexpr int   QuizPass = 4;

    bool Has(GamepadButtons state, GamepadButtons button) { return (state & button) == button; }

    std::wstring QTrim(std::wstring s)
    {
        while (!s.empty() && iswspace(s.front())) s.erase(s.begin());
        while (!s.empty() && iswspace(s.back())) s.pop_back();
        return s;
    }

    std::wstring QRead(std::wstring const& path)
    {
        FILE* f = nullptr;
        if (_wfopen_s(&f, path.c_str(), L"rb") != 0 || !f) return {};
        std::string bytes;
        char buf[4096];
        size_t n;
        while ((n = fread(buf, 1, sizeof(buf), f)) > 0 && bytes.size() < 65536) bytes.append(buf, n);
        fclose(f);
        if (bytes.size() >= 3 && static_cast<unsigned char>(bytes[0]) == 0xEF) bytes.erase(0, 3);
        if (bytes.empty()) return {};
        int len = MultiByteToWideChar(CP_UTF8, 0, bytes.data(), static_cast<int>(bytes.size()), nullptr, 0);
        std::wstring text(static_cast<size_t>(std::max(0, len)), L'\0');
        if (len > 0) MultiByteToWideChar(CP_UTF8, 0, bytes.data(), static_cast<int>(bytes.size()), text.data(), len);
        return text;
    }

    bool QWrite(std::wstring const& path, std::wstring const& text)
    {
        int len = WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
        std::string bytes(static_cast<size_t>(std::max(0, len)), '\0');
        if (len > 0) WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), bytes.data(), len, nullptr, nullptr);
        std::wstring temp = path + L".part";
        FILE* f = nullptr;
        if (_wfopen_s(&f, temp.c_str(), L"wb") != 0 || !f) return false;
        bool ok = fwrite(bytes.data(), 1, bytes.size(), f) == bytes.size();
        fclose(f);
        if (!ok) { DeleteFileW(temp.c_str()); return false; }
        return MoveFileExW(temp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING) != FALSE;
    }

    // key=value lines of a quest file.
    std::map<std::wstring, std::wstring> QParse(std::wstring const& text)
    {
        std::map<std::wstring, std::wstring> out;
        size_t pos = 0;
        while (pos < text.size())
        {
            size_t end = text.find(L'\n', pos);
            if (end == std::wstring::npos) end = text.size();
            std::wstring line = QTrim(text.substr(pos, end - pos));
            pos = end + 1;
            if (line.empty() || line[0] == L'#') continue;
            size_t eq = line.find(L'=');
            if (eq == std::wstring::npos) continue;
            out[QTrim(line.substr(0, eq))] = QTrim(line.substr(eq + 1));
        }
        return out;
    }

    int   QInt(std::map<std::wstring, std::wstring> const& m, const wchar_t* key) { auto it = m.find(key); return it == m.end() ? 0 : _wtoi(it->second.c_str()); }
    float QFloat(std::map<std::wstring, std::wstring> const& m, const wchar_t* key) { auto it = m.find(key); return it == m.end() ? 0.0f : static_cast<float>(_wtof(it->second.c_str())); }

    XiWorld::Piece QP(XMFLOAT3 pos, XMFLOAT3 scale, XMFLOAT3 color, XiWorld::MeshKind mesh = XiWorld::MeshKind::Cube,
                   XMFLOAT3 rot = XMFLOAT3(0, 0, 0), float emissive = 0.0f)
    {
        XiWorld::Piece p;
        p.localPos = pos; p.scale = scale; p.color = color; p.mesh = mesh; p.localRot = rot; p.emissive = emissive;
        return p;
    }

    XMMATRIX QPieceMatrix(XiWorld::Piece const& p)
    {
        return XMMatrixScaling(p.scale.x, p.scale.y, p.scale.z) *
               XMMatrixRotationRollPitchYaw(p.localRot.x, p.localRot.y, p.localRot.z) *
               XMMatrixTranslation(p.localPos.x, p.localPos.y, p.localPos.z);
    }

    // A unit cylinder or cube stretched from a to b.
    XMMATRIX SegmentMatrix(XMFLOAT3 a, XMFLOAT3 b, float thick)
    {
        XMVECTOR va = XMLoadFloat3(&a), vb = XMLoadFloat3(&b);
        XMVECTOR d = XMVectorSubtract(vb, va);
        float len = std::max(1e-4f, XMVectorGetX(XMVector3Length(d)));
        XMVECTOR dir = XMVectorScale(d, 1.0f / len);
        XMVECTOR up = XMVectorSet(0, 1, 0, 0);
        XMVECTOR axis = XMVector3Cross(up, dir);
        float s = XMVectorGetX(XMVector3Length(axis));
        float c = XMVectorGetX(XMVector3Dot(up, dir));
        XMMATRIX rot = s < 1e-5f ? (c > 0.0f ? XMMatrixIdentity() : XMMatrixRotationX(XM_PI))
                                 : XMMatrixRotationAxis(axis, std::atan2(s, c));
        XMVECTOR mid = XMVectorScale(XMVectorAdd(va, vb), 0.5f);
        return XMMatrixScaling(thick, len, thick) * rot * XMMatrixTranslationFromVector(mid);
    }

    const XMFLOAT3 Gold(1.0f, 0.78f, 0.25f);
    const XMFLOAT3 GoldDark(0.75f, 0.52f, 0.12f);
    const XMFLOAT3 HCyan(0.1f, 0.9f, 1.0f);
    const XMFLOAT3 HViolet(0.62f, 0.38f, 1.0f);
    const XMFLOAT3 HRed(1.0f, 0.25f, 0.2f);
    const XMFLOAT3 HGreen(0.3f, 1.0f, 0.45f);
    const XMFLOAT3 Water(0.12f, 0.45f, 1.0f);
    const XMFLOAT3 Steel(0.6f, 0.68f, 0.8f);
    const XMFLOAT3 LanternRed(0.95f, 0.18f, 0.12f);
    const XMFLOAT3 Wood(0.55f, 0.36f, 0.2f);

    // ------------------------------------------------------------------ where things are in Xi World

    // Golden XiRo emblems (centre of each emblem).
    const XMFLOAT3 EmblemSpots[XiWorld::EmblemCount] = {
        { 2.5f, 0.9f, -28.6f },    // behind the fruit store
        { 7.0f, 6.9f, 12.12f },    // on top of a steel pillar (fly or super jump)
        { -13.5f, 0.9f, 31.0f },   // at the edge of the ninja star range
        { 23.4f, 0.9f, -21.6f },   // under the far tree right of the store
        { -44.0f, 0.9f, -30.0f },  // the far west corner
    };

    enum Spot { SpotPost, SpotFerry, SpotPylon, SpotPeak, SpotWreck, SpotPackage, SpotPad, SpotGuardian,
                SpotClue1, SpotClue2, SpotClue3, SpotClue4, SpotTreasure, SpotKiosk, SpotDock, SpotCount };
    struct SpotDef { XMFLOAT3 pos; float range; };
    const SpotDef Spots[SpotCount] = {
        { { -3.5f, 0.0f, 5.0f }, 2.4f },     // the riddle post, by the start
        { { -40.0f, 0.0f, 6.0f }, 8.5f },    // the Star Ferry on its patch of harbour water (west)
        { { 38.0f, 0.0f, 12.0f }, 3.4f },    // a Resonance Pylon (east)
        { { 0.0f, 0.0f, -46.0f }, 6.5f },    // the lantern on the Peak (north, past the store)
        { { 33.0f, 0.0f, -40.0f }, 5.5f },   // a piece of the Kai Tak wreck (north-east)
        { { 0.0f, 0.0f, 54.0f }, 2.4f },     // the courier package (south end, past the range)
        { { 0.0f, 0.0f, -56.0f }, 3.5f },    // the courier drop pad (north end)
        { { 28.0f, 0.0f, 28.0f }, 2.4f },    // the guardian bay's console (bay centre 36, 28)
        { { -3.5f, 0.0f, 11.5f }, 2.2f },    // Treasure Trail sign: clue 1, by the start
        { { -5.0f, 0.0f, -27.6f }, 2.2f },   // clue 2, behind the fruit store
        { { 13.0f, 0.0f, 41.0f }, 2.2f },    // clue 3, past the target boards
        { { 41.0f, 0.0f, 16.5f }, 2.2f },    // clue 4, at the pylon's feet
        { { 25.5f, 0.0f, -37.0f }, 2.4f },   // the X where the chest is buried, at the wreck's nose
        { { 3.5f, 0.0f, 11.5f }, 2.2f },     // the Lore Quiz kiosk, by the start
        { { -27.5f, 0.0f, 36.0f }, 2.6f },   // the fishing dock at the lake (west of the range)
    };
    const XMFLOAT3 GuardianCentre(36.0f, 0.0f, 28.0f);
    const XMFLOAT3 LakeCentre(-36.0f, 0.0f, 36.0f);
    constexpr float LakeRadius = 9.0f;

    // Lantern Riddle: in the world of XiRo: Lantern Over Victoria (Hong Kong, 2187).
    const wchar_t* Riddles[XiWorld::RiddleCount] = {
        L"Green below and white above, I have carried people across Victoria Harbour since long before 2187. "
        L"When the gold strands fell, my steel blistered and wept. Find me where the water waits.",
        L"Four of us hold one chord. Strike us from the lowest note to the highest and the sleepers of the city wake. "
        L"Stand beside the one that still hums.",
        L"Mei Ling found the fragment in a wreck by the old runway, but the wreck is not your answer. "
        L"I am the light XiRo carries to the top of the hill in the last act. Find me on the Peak.",
    };
    const int RiddleAnswer[XiWorld::RiddleCount] = { SpotFerry, SpotPylon, SpotPeak };

    const wchar_t* LoreLine(int spot)
    {
        switch (spot)
        {
        case SpotFerry: return L"The Star Ferry. In Lantern Over Victoria, the Vesh strands fell on its hull.";
        case SpotPylon: return L"A Resonance Pylon. Each one holds a note of the Vesh chord.";
        case SpotPeak:  return L"The lantern on the Peak, where XiRo makes the last stand.";
        case SpotWreck: return L"A piece of the Kai Tak wreck, where Mei Ling found the fragment.";
        default:        return L"";
        }
    }

    // Treasure Trail: each clue points to the next spot; the last points to the buried chest.
    const wchar_t* Clues[XiWorld::ClueCount] = {
        L"Clue 1 of 4: fruit is sold under a striped awning. Walk around to the back of the store, behind the shelves.",
        L"Clue 2 of 4: head to the ninja star range. The next clue waits past the target boards, at the far corner.",
        L"Clue 3 of 4: go east to the Resonance Pylon, the tall tower with four rings. The next clue hums at its feet.",
        L"Clue 4 of 4: the treasure is buried where the old jet wreck points its nose. Find the X in the ground and dig.",
    };

    // Lore Quiz: the right answer is listed first (shuffled on screen).
    struct QuizQ { const wchar_t* q; const wchar_t* a[3]; };
    const QuizQ QuizBank[] = {
        { L"In XiRo: Lantern Over Victoria, what year is it in Hong Kong?", { L"2187", L"2087", L"2287" } },
        { L"Which harbour does the Lantern story light up?", { L"Victoria Harbour", L"Aberdeen Harbour", L"Tolo Harbour" } },
        { L"Who built XiRo's core around the fragment?", { L"Mei Ling", L"Sovereign Omen", L"A Cantor" } },
        { L"Where did Mei Ling find the fragment?", { L"The Kai Tak wreck", L"The Star Ferry", L"The Peak" } },
        { L"What is the Vesh Conductor called?", { L"Sovereign Omen", L"Lantern FM", L"Kwun Tong" } },
        { L"Which radio station is live on the rooftops in Lantern?", { L"Lantern FM", L"Harbour 88", L"Kowloon Radio" } },
        { L"What is Xi World to XiRo?", { L"Its training ground", L"A racetrack", L"A space station" } },
        { L"In Xi World, what does pressing jump twice do?", { L"A super jump", L"Turns on the thrusters", L"Throws a ninja star" } },
        { L"What does XiRo throw at the target range?", { L"Ninja stars", L"Fruit", L"Lanterns" } },
        { L"How do you open the Gamebar?", { L"Hold View (hold Tab on a keyboard)", L"Tap Menu", L"Press Y twice" } },
    };
    constexpr int QuizBankSize = static_cast<int>(sizeof(QuizBank) / sizeof(QuizBank[0]));

    struct FishKind { const wchar_t* name; float minKg, maxKg; };
    const FishKind Fish[] = {
        { L"harbour bass", 0.8f, 3.5f }, { L"golden carp", 1.0f, 4.0f }, { L"neon koi", 0.5f, 2.5f },
        { L"silver eel", 0.6f, 2.2f }, { L"lantern fish", 0.3f, 1.4f },
    };

    const wchar_t* QuestNames[XiWorld::QuestCount] = {
        L"Emblem Hunt", L"Lantern Riddle", L"Courier Run", L"Guardian Trial", L"Treasure Trail", L"Lore Quiz", L"Fishing at the Lake",
        L"Relic Hunt: The Sealed Vault", L"Guardian Gauntlet" };

    std::wstring Seconds(float s)
    {
        wchar_t b[32];
        swprintf_s(b, L"%.1f s", s);
        return b;
    }
}

namespace XiWorld
{
    // ------------------------------------------------------------------ saves, one file per player

    std::wstring Renderer::QuestPlayerKey() const
    {
        return m_profileName.empty() ? std::wstring(L"XiRo") : m_profileName;   // no Muse name: the player is XiRo
    }

    std::wstring Renderer::QuestFilePath(std::wstring const& player) const
    {
        std::wstring safe;
        for (wchar_t c : player) safe += iswalnum(c) ? static_cast<wchar_t>(towlower(c)) : L'_';
        if (safe.empty()) safe = L"xiro";
        std::wstring folder = LocalFolder() + L"\\Quests";
        CreateDirectoryW(folder.c_str(), nullptr);
        return folder + L"\\" + safe + L".txt";
    }

    void Renderer::LoadQuests()
    {
        m_quest = QuestProgress{};
        m_questPlayer = QuestPlayerKey();
        try
        {
            auto m = QParse(QRead(QuestFilePath(m_questPlayer)));
            auto it = m.find(L"emblems");
            if (it != m.end())
                for (int i = 0; i < EmblemCount && i < static_cast<int>(it->second.size()); ++i) m_quest.emblem[i] = it->second[static_cast<size_t>(i)] == L'1';
            m_quest.emblemsDone = QInt(m, L"seeker") != 0;
            m_quest.riddleStep = std::clamp(QInt(m, L"riddle"), 0, RiddleCount);
            m_quest.riddleStarted = QInt(m, L"riddle_started") != 0;
            m_quest.riddleDone = QInt(m, L"riddle_done") != 0;
            m_quest.courierBest = QFloat(m, L"courier_best");
            m_quest.courierRuns = QInt(m, L"courier_runs");
            m_quest.courierWins = QInt(m, L"courier_wins");
            m_quest.guardianDone = QInt(m, L"guardian") != 0;
            m_quest.guardianBest = QFloat(m, L"guardian_best");
            m_quest.guardianTries = QInt(m, L"guardian_tries");
            m_quest.clueStep = std::clamp(QInt(m, L"clues"), 0, ClueCount);
            m_quest.treasureDone = QInt(m, L"treasure") != 0;
            m_quest.quizBest = QInt(m, L"quiz_best");
            m_quest.quizDone = QInt(m, L"scholar") != 0;
            m_quest.fishCaught = QInt(m, L"fish");
            m_quest.fishDone = QInt(m, L"fish_done") != 0;
            m_quest.fishBiggest = QFloat(m, L"fish_biggest");
            m_quest.relicStarted = QInt(m, L"relic_started") != 0;
            m_quest.relicStep = std::clamp(QInt(m, L"relics"), 0, 7);
            m_quest.relicDone = QInt(m, L"relic_done") != 0;
            m_quest.relicScore = QInt(m, L"relic_score");
            m_quest.relicBest = QInt(m, L"relic_best");
            m_quest.relicTries = QInt(m, L"relic_tries");
            m_quest.decoyTaken = QInt(m, L"decoys");
            m_quest.gauntletDone = QInt(m, L"gauntlet") != 0;
            m_quest.gauntletBest = QInt(m, L"gauntlet_best");
            m_quest.gauntletTries = QInt(m, L"gauntlet_tries");
            m_quest.tracked = m.count(L"tracked") ? std::clamp(QInt(m, L"tracked"), -1, QuestCount - 1) : -1;
        }
        catch (...) {}
        m_chestRise = m_quest.treasureDone ? 1.0f : 0.0f;
        XiCrash::Event("Quests: progress loaded (%s player).", m_profileName.empty() ? "XiRo fallback" : "Muse");   // never the name
    }

    void Renderer::SaveQuests()
    {
        if (m_questPlayer.empty()) m_questPlayer = QuestPlayerKey();
        std::wstring emblems;
        for (int i = 0; i < EmblemCount; ++i) emblems += m_quest.emblem[i] ? L'1' : L'0';
        wchar_t nums[1024];
        swprintf_s(nums,
            L"emblems=%s\nseeker=%d\nriddle=%d\nriddle_started=%d\nriddle_done=%d\n"
            L"courier_best=%.2f\ncourier_runs=%d\ncourier_wins=%d\n"
            L"guardian=%d\nguardian_best=%.2f\nguardian_tries=%d\n"
            L"clues=%d\ntreasure=%d\nquiz_best=%d\nscholar=%d\n"
            L"fish=%d\nfish_done=%d\nfish_biggest=%.2f\n"
            L"relic_started=%d\nrelics=%d\nrelic_done=%d\nrelic_score=%d\nrelic_best=%d\nrelic_tries=%d\ndecoys=%d\n"
            L"gauntlet=%d\ngauntlet_best=%d\ngauntlet_tries=%d\ntracked=%d\n",
            emblems.c_str(), m_quest.emblemsDone ? 1 : 0, m_quest.riddleStep, m_quest.riddleStarted ? 1 : 0, m_quest.riddleDone ? 1 : 0,
            m_quest.courierBest, m_quest.courierRuns, m_quest.courierWins,
            m_quest.guardianDone ? 1 : 0, m_quest.guardianBest, m_quest.guardianTries,
            m_quest.clueStep, m_quest.treasureDone ? 1 : 0, m_quest.quizBest, m_quest.quizDone ? 1 : 0,
            m_quest.fishCaught, m_quest.fishDone ? 1 : 0, m_quest.fishBiggest,
            m_quest.relicStarted ? 1 : 0, m_quest.relicStep, m_quest.relicDone ? 1 : 0, m_quest.relicScore, m_quest.relicBest, m_quest.relicTries, m_quest.decoyTaken,
            m_quest.gauntletDone ? 1 : 0, m_quest.gauntletBest, m_quest.gauntletTries, m_quest.tracked);
        try
        {
            QWrite(QuestFilePath(m_questPlayer),
                L"# XiWorld quest progress for one player. Only the Muse name and game progress are kept.\nplayer=" + m_questPlayer + L"\n" + nums);
        }
        catch (...) {}
    }

    int Renderer::PlayerBadges(std::wstring const& player) const
    {
        int badges = 0;
        try
        {
            auto m = QParse(QRead(QuestFilePath(player)));
            if (QInt(m, L"seeker")) badges |= BadgeSeeker;
            if (QInt(m, L"guardian")) badges |= BadgeGuardian;
            if (QInt(m, L"scholar")) badges |= BadgeScholar;
            if (QInt(m, L"relic_done")) badges |= BadgeRelicMaster;
            if (QInt(m, L"gauntlet")) badges |= BadgeChampion;
        }
        catch (...) {}
        return badges;
    }

    int Renderer::MyBadges() const
    {
        return (m_quest.emblemsDone ? BadgeSeeker : 0) | (m_quest.guardianDone ? BadgeGuardian : 0) | (m_quest.quizDone ? BadgeScholar : 0) |
               (m_quest.relicDone ? BadgeRelicMaster : 0) | (m_quest.gauntletDone ? BadgeChampion : 0);
    }

    // The badges as text, a few to a line.
    std::wstring Renderer::BadgeText(int badges, int perLine) const
    {
        std::wstring t;
        int onLine = 0;
        auto add = [&](const wchar_t* b)
        {
            if (onLine >= perLine) { t += L"\n"; onLine = 0; }
            else if (!t.empty()) t += L"  ";
            t += L"\u2605 "; t += b; ++onLine;
        };
        if (badges & BadgeSeeker) add(L"Seeker");
        if (badges & BadgeGuardian) add(L"Guardian");
        if (badges & BadgeScholar) add(L"Scholar");
        if (badges & BadgeRelicMaster) add(L"Relic Master");
        if (badges & BadgeChampion) add(L"Gauntlet Champion");
        return t;
    }

    void Renderer::QuestToast(std::wstring const& text, float seconds)
    {
        m_questToast = text;
        m_questToastTime = seconds;
    }

    // ------------------------------------------------------------------ the quest props

    void Renderer::BuildQuestModels()
    {
        if (!m_questEmblem.empty()) return;
        const float flat = XM_PIDIV2;
        // Golden XiRo emblem: a gold disc with a raised X, about 0.7 m across.
        m_questEmblem = {
            QP({ 0, 0, 0 }, { 0.72f, 0.08f, 0.72f }, Gold, MeshKind::Cylinder, { flat, 0, 0 }, 0.7f),
            QP({ 0, 0, 0 }, { 0.56f, 0.1f, 0.56f }, GoldDark, MeshKind::Cylinder, { flat, 0, 0 }, 0.4f),
            QP({ 0, 0, 0.05f }, { 0.08f, 0.5f, 0.05f }, Gold, MeshKind::Cube, { 0, 0, 0.785f }, 1.0f),
            QP({ 0, 0, 0.05f }, { 0.08f, 0.5f, 0.05f }, Gold, MeshKind::Cube, { 0, 0, -0.785f }, 1.0f),
            QP({ 0, 0, -0.05f }, { 0.08f, 0.5f, 0.05f }, Gold, MeshKind::Cube, { 0, 0, 0.785f }, 1.0f),
            QP({ 0, 0, -0.05f }, { 0.08f, 0.5f, 0.05f }, Gold, MeshKind::Cube, { 0, 0, -0.785f }, 1.0f),
        };
        // Riddle post: a post with a red paper lantern and a sign board.
        m_questPost = {
            QP({ 0, 1.2f, 0 }, { 0.14f, 2.4f, 0.14f }, Wood, MeshKind::Cylinder),
            QP({ 0.3f, 2.3f, 0 }, { 0.7f, 0.08f, 0.08f }, Wood),
            QP({ 0.55f, 1.95f, 0 }, { 0.42f, 0.52f, 0.42f }, LanternRed, MeshKind::Sphere, { 0, 0, 0 }, 1.1f),
            QP({ 0.55f, 2.22f, 0 }, { 0.26f, 0.06f, 0.26f }, Gold, MeshKind::Cylinder, { 0, 0, 0 }, 0.5f),
            QP({ 0.55f, 1.68f, 0 }, { 0.26f, 0.06f, 0.26f }, Gold, MeshKind::Cylinder, { 0, 0, 0 }, 0.5f),
            QP({ 0, 1.25f, 0.09f }, { 0.9f, 0.55f, 0.05f }, LanternRed, MeshKind::Cube, { 0, 0, 0 }, 0.3f),
            QP({ 0, 1.25f, 0.12f }, { 0.12f, 0.3f, 0.02f }, Gold, MeshKind::Cube, { 0, 0, 0 }, 1.2f),   // the "?"
            QP({ 0, 1.06f, 0.12f }, { 0.07f, 0.07f, 0.02f }, Gold, MeshKind::Cube, { 0, 0, 0 }, 1.2f),
        };
        // The Star Ferry on a patch of harbour water (green below, white above).
        m_questFerry = { QP({ 0, 0.03f, 0 }, { 16.0f, 0.04f, 10.0f }, Water, MeshKind::Cube, { 0, 0, 0 }, 0.25f) };
        {
            auto& f = m_questFerry;
            f.push_back(QP({ 0, 0.6f, 0 }, { 3.2f, 0.9f, 9.0f }, { 0.12f, 0.7f, 0.35f }));
            f.push_back(QP({ 0, 1.5f, 0 }, { 3.0f, 0.95f, 8.0f }, { 0.92f, 0.96f, 1.0f }));
            f.push_back(QP({ 0, 2.05f, 0 }, { 3.3f, 0.12f, 8.4f }, { 0.12f, 0.7f, 0.35f }));
            f.push_back(QP({ 0, 2.7f, 0 }, { 0.12f, 1.3f, 0.12f }, { 0.92f, 0.96f, 1.0f }, MeshKind::Cylinder));
            for (int i = 0; i < 6; ++i)
                for (int side = -1; side <= 1; side += 2)
                    f.push_back(QP({ 1.52f * side, 1.55f, -3.0f + i * 1.2f }, { 0.04f, 0.42f, 0.7f }, HCyan, MeshKind::Cube, { 0, 0, 0 }, 0.8f));
        }
        // A Resonance Pylon: a column with four glowing rings, one for each note of the chord.
        m_questPylon = {
            QP({ 0, 0.15f, 0 }, { 1.4f, 0.3f, 1.4f }, Steel, MeshKind::Cylinder),
            QP({ 0, 3.2f, 0 }, { 0.4f, 6.4f, 0.4f }, Steel, MeshKind::Cylinder),
            QP({ 0, 6.6f, 0 }, { 0.6f, 0.6f, 0.6f }, HViolet, MeshKind::Sphere, { 0, 0, 0 }, 1.2f),
        };
        for (int i = 0; i < 4; ++i)
            m_questPylon.push_back(QP({ 0, 1.4f + i * 1.25f, 0 }, { 1.7f - 0.3f * i, 0.09f, 1.7f - 0.3f * i }, HViolet, MeshKind::Cylinder, { 0, 0, 0 }, 0.6f + 0.2f * i));
        // The Peak: a low hill with a lantern on top.
        m_questPeak = {
            QP({ 0, 0, 0 }, { 10.0f, 3.4f, 10.0f }, HGreen, MeshKind::Sphere, { 0, 0, 0 }, 0.05f),
            QP({ 0, 2.2f, 0 }, { 0.1f, 1.2f, 0.1f }, Wood, MeshKind::Cylinder),
            QP({ 0, 3.1f, 0 }, { 0.75f, 0.9f, 0.75f }, { 1.0f, 0.62f, 0.18f }, MeshKind::Sphere, { 0, 0, 0 }, 1.6f),
            QP({ 0, 3.58f, 0 }, { 0.42f, 0.08f, 0.42f }, Gold, MeshKind::Cylinder, { 0, 0, 0 }, 0.5f),
            QP({ 0, 2.64f, 0 }, { 0.42f, 0.08f, 0.42f }, Gold, MeshKind::Cylinder, { 0, 0, 0 }, 0.5f),
        };
        // A piece of the Kai Tak wreck: a broken fuselage (nose along +Z), a wing and a tail fin.
        m_questWreck = {
            QP({ 0, 1.1f, 0 }, { 2.2f, 9.0f, 2.2f }, Steel, MeshKind::Cylinder, { XM_PIDIV2, 0, 0.12f }),
            QP({ 0, 1.1f, 4.6f }, { 2.1f, 1.6f, 2.0f }, Steel, MeshKind::Sphere),
            QP({ 2.6f, 0.7f, -0.5f }, { 5.0f, 0.2f, 1.8f }, Steel, MeshKind::Cube, { 0, 0.15f, 0.25f }),
            QP({ -1.6f, 0.25f, -1.2f }, { 2.0f, 0.2f, 1.6f }, Steel, MeshKind::Cube, { 0, -0.4f, -0.3f }),
            QP({ 0, 2.4f, -4.2f }, { 0.2f, 2.0f, 1.6f }, Steel, MeshKind::Cube, { 0.3f, 0, 0 }),
        };
        // Courier package and its drop pad.
        m_questPackage = {
            QP({ 0, 0.3f, 0 }, { 0.75f, 0.6f, 0.75f }, { 0.78f, 0.55f, 0.28f }),
            QP({ 0, 0.3f, 0 }, { 0.78f, 0.12f, 0.78f }, Gold, MeshKind::Cube, { 0, 0, 0 }, 0.6f),
            QP({ 0, 0.3f, 0 }, { 0.12f, 0.63f, 0.78f }, Gold, MeshKind::Cube, { 0, 0, 0 }, 0.6f),
        };
        m_questPad = {
            QP({ 0, 0.04f, 0 }, { 6.4f, 0.06f, 6.4f }, HCyan, MeshKind::Cylinder, { 0, 0, 0 }, 0.6f),
            QP({ 0, 0.06f, 0 }, { 4.4f, 0.07f, 4.4f }, Gold, MeshKind::Cylinder, { 0, 0, 0 }, 0.5f),
        };
        // The guardian: a tall robot that sweeps a beam round its bay. Its target zones are drawn on their own.
        m_questGuardian = {
            QP({ 0, 0.2f, 0 }, { 1.6f, 0.4f, 1.6f }, Steel, MeshKind::Cylinder),
            QP({ 0, 1.2f, 0 }, { 1.0f, 1.8f, 1.0f }, { 0.35f, 0.38f, 0.45f }, MeshKind::Cylinder),
            QP({ 0, 2.35f, 0 }, { 0.8f, 0.7f, 0.8f }, { 0.35f, 0.38f, 0.45f }, MeshKind::Sphere),
            QP({ 0, 2.4f, 0.32f }, { 0.6f, 0.14f, 0.2f }, HRed, MeshKind::Cube, { 0, 0, 0 }, 1.4f),   // visor
            QP({ 0.75f, 1.9f, 0 }, { 0.5f, 0.35f, 0.5f }, Steel, MeshKind::Sphere),
            QP({ -0.75f, 1.9f, 0 }, { 0.5f, 0.35f, 0.5f }, Steel, MeshKind::Sphere),
        };
        m_questBay = { QP({ 0, 0.03f, 0 }, { GuardianRing * 2.0f, 0.04f, GuardianRing * 2.0f }, HCyan, MeshKind::Cylinder, { 0, 0, 0 }, 0.15f) };
        for (int i = 0; i < 12; ++i)
        {
            float a = XM_2PI * i / 12.0f;
            m_questBay.push_back(QP({ std::sin(a) * GuardianRing, 0.6f, std::cos(a) * GuardianRing }, { 0.14f, 1.2f, 0.14f }, HCyan, MeshKind::Cylinder, { 0, 0, 0 }, 0.6f));
        }
        // Treasure Trail: a clue stone, the trail sign, and the chest.
        m_questClue = {
            QP({ 0, 0.5f, 0 }, { 0.55f, 1.0f, 0.3f }, Steel),
            QP({ 0, 0.62f, 0.16f }, { 0.36f, 0.36f, 0.03f }, Gold, MeshKind::Cube, { 0, 0, 0.785f }, 1.0f),
        };
        m_questSign = {
            QP({ -0.45f, 0.8f, 0 }, { 0.1f, 1.6f, 0.1f }, Wood, MeshKind::Cylinder),
            QP({ 0.45f, 0.8f, 0 }, { 0.1f, 1.6f, 0.1f }, Wood, MeshKind::Cylinder),
            QP({ 0, 1.35f, 0 }, { 1.2f, 0.6f, 0.06f }, Wood),
            QP({ 0, 1.35f, 0.04f }, { 0.36f, 0.36f, 0.02f }, Gold, MeshKind::Cube, { 0, 0, 0.785f }, 1.0f),
        };
        m_questChest = {
            QP({ 0, 0.3f, 0 }, { 1.1f, 0.6f, 0.7f }, Wood),
            QP({ 0, 0.68f, 0 }, { 1.1f, 0.18f, 0.7f }, Wood, MeshKind::Cylinder, { 0, 0, XM_PIDIV2 }),
            QP({ 0, 0.3f, 0.36f }, { 0.16f, 0.22f, 0.04f }, Gold, MeshKind::Cube, { 0, 0, 0 }, 0.8f),
            QP({ -0.45f, 0.4f, 0 }, { 0.08f, 0.62f, 0.72f }, Gold, MeshKind::Cube, { 0, 0, 0 }, 0.4f),
            QP({ 0.45f, 0.4f, 0 }, { 0.08f, 0.62f, 0.72f }, Gold, MeshKind::Cube, { 0, 0, 0 }, 0.4f),
            QP({ 0, 0.95f, 0 }, { 0.5f, 0.3f, 0.3f }, Gold, MeshKind::Sphere, { 0, 0, 0 }, 1.4f),   // the treasure's glow
        };
        // Lore Quiz kiosk: a pedestal with a small XiRo hologram head.
        m_questKiosk = {
            QP({ 0, 0.55f, 0 }, { 0.7f, 1.1f, 0.7f }, Steel, MeshKind::Cylinder),
            QP({ 0, 1.15f, 0 }, { 0.9f, 0.1f, 0.9f }, HCyan, MeshKind::Cylinder, { 0, 0, 0 }, 0.8f),
            QP({ 0, 1.6f, 0 }, { 0.5f, 0.55f, 0.5f }, HCyan, MeshKind::Sphere, { 0, 0, 0 }, 0.9f),
            QP({ 0, 1.64f, 0.2f }, { 0.36f, 0.1f, 0.14f }, { 0.9f, 1.0f, 1.0f }, MeshKind::Cube, { 0, 0, 0 }, 1.3f),
        };
        // The lake and its dock (the dock runs west from the shore, along -X).
        m_questLake = { QP({ 0, 0.03f, 0 }, { LakeRadius * 2.0f, 0.04f, LakeRadius * 2.0f }, Water, MeshKind::Cylinder, { 0, 0, 0 }, 0.3f) };
        for (int i = 0; i < 7; ++i)
            m_questLake.push_back(QP({ LakeRadius + 0.6f - i * 0.8f, 0.14f, 0 }, { 0.72f, 0.08f, 1.8f }, Wood));
        for (int i = 0; i < 3; ++i)
            for (int side = -1; side <= 1; side += 2)
                m_questLake.push_back(QP({ LakeRadius + 0.6f - i * 2.2f, 0.1f, 0.85f * side }, { 0.14f, 0.6f, 0.14f }, Wood, MeshKind::Cylinder));
    }

    void Renderer::DrawQuestPieces(std::vector<Piece> const& pieces, FXMMATRIX base, float glow, bool hologram)
    {
        ID3D11ShaderResourceView* white = m_whiteTexture.get();
        for (auto const& p : pieces)
        {
            ID3D11Buffer* vb = m_cubeVB.get();
            ID3D11Buffer* ib = m_cubeIB.get();
            UINT count = m_cubeIndexCount;
            if (p.mesh == MeshKind::Sphere)   { vb = m_sphereVB.get(); ib = m_sphereIB.get(); count = m_sphereIndexCount; }
            if (p.mesh == MeshKind::Cylinder) { vb = m_cylVB.get();    ib = m_cylIB.get();    count = m_cylIndexCount; }
            DrawMesh(vb, ib, DXGI_FORMAT_R16_UINT, 0, count, QPieceMatrix(p) * base, p.color, p.emissive + glow,
                     hologram ? QModeHologram : QModeSolid, white);
        }
    }

    XMFLOAT3 Renderer::GuardianZonePos(int zone) const
    {
        float a = XM_PIDIV2 * static_cast<float>(zone & 3);
        return XMFLOAT3(GuardianCentre.x + std::sin(a) * 1.05f, 1.0f, GuardianCentre.z + std::cos(a) * 1.05f);
    }

    // Solid props first (holograms = false), then the see-through ones while the hologram blend is on.
    void Renderer::DrawQuestWorld(bool holograms)
    {
        BuildQuestModels();
        auto at = [](XMFLOAT3 p, float yaw = 0.0f) { return XMMatrixRotationY(yaw) * XMMatrixTranslation(p.x, p.y, p.z); };
        ID3D11ShaderResourceView* white = m_whiteTexture.get();
        auto cube = [&](FXMMATRIX world, XMFLOAT3 color, float emissive, float mode)
        {
            DrawMesh(m_cubeVB.get(), m_cubeIB.get(), DXGI_FORMAT_R16_UINT, 0, m_cubeIndexCount, world, color, emissive, mode, white);
        };
        auto cyl = [&](FXMMATRIX world, XMFLOAT3 color, float emissive, float mode)
        {
            DrawMesh(m_cylVB.get(), m_cylIB.get(), DXGI_FORMAT_R16_UINT, 0, m_cylIndexCount, world, color, emissive, mode, white);
        };
        float pulse = 0.5f + 0.5f * std::sin(m_time * 4.0f);

        if (!holograms)
        {
            // Emblems still to find, spinning and bobbing.
            for (int i = 0; i < EmblemCount; ++i)
            {
                if (m_quest.emblem[i]) continue;
                XMFLOAT3 p = EmblemSpots[i];
                p.y += 0.12f * std::sin(m_time * 2.0f + static_cast<float>(i));
                DrawQuestPieces(m_questEmblem, XMMatrixRotationY(m_time * 1.6f + static_cast<float>(i)) * at(p), 0.2f * pulse, false);
            }
            DrawQuestPieces(m_questPost, at(Spots[SpotPost].pos, 0.4f), m_questNearSpot == SpotPost ? 0.4f * pulse : 0.0f, false);
            if (!m_courierCarrying) DrawQuestPieces(m_questPackage, at(Spots[SpotPackage].pos), 0.3f * pulse, false);
            else if (m_thirdPerson)
                DrawQuestPieces(m_questPackage, XMMatrixScaling(0.7f, 0.7f, 0.7f) *
                    at(XMFLOAT3(m_playerPos.x, m_playerPos.y + (AnimalBody() ? 1.25f : 2.05f), m_playerPos.z), -m_bodyYaw), 0.2f, false);

            // The guardian and its target zones; the beam while the trial runs.
            DrawQuestPieces(m_questGuardian, at(GuardianCentre, m_guardian.active ? m_guardian.sweepAngle : 0.0f), m_guardian.active ? 0.2f * pulse : 0.0f, false);
            for (int z = 0; z < 4; ++z)
            {
                XMFLOAT3 zp = GuardianZonePos(z);
                bool lit = m_guardian.active && z == m_guardian.zone;
                DrawMesh(m_sphereVB.get(), m_sphereIB.get(), DXGI_FORMAT_R16_UINT, 0, m_sphereIndexCount,
                         XMMatrixScaling(0.42f, 0.42f, 0.42f) * XMMatrixTranslation(zp.x, zp.y, zp.z),
                         lit ? Gold : Steel, lit ? 1.2f + 0.8f * pulse : 0.0f, QModeSolid, white);
            }
            if (m_guardian.active)
            {
                float h = m_guardian.sweepHigh ? 1.5f : 0.3f;
                XMFLOAT3 from(GuardianCentre.x, h, GuardianCentre.z);
                XMFLOAT3 to(GuardianCentre.x + std::sin(m_guardian.sweepAngle) * (GuardianRing + 0.3f), h,
                            GuardianCentre.z + std::cos(m_guardian.sweepAngle) * (GuardianRing + 0.3f));
                bool warn = m_guardian.sweepWarn > 0.0f;
                float glow = warn ? 0.4f + 1.2f * (0.5f + 0.5f * std::sin(m_time * 18.0f)) : 1.6f;
                cube(SegmentMatrix(from, to, warn ? 0.1f : 0.2f), m_guardian.sweepHigh ? HViolet : HRed, glow, QModeSolid);
            }
            // Console by the bay.
            DrawQuestPieces(m_questKiosk, at(Spots[SpotGuardian].pos, XM_PIDIV2), m_questNearSpot == SpotGuardian ? 0.4f * pulse : 0.0f, false);

            // Treasure Trail: the sign, the clues read so far and the next one; the chest once dug.
            DrawQuestPieces(m_questSign, at(Spots[SpotClue1].pos, 0.3f), m_quest.clueStep == 0 ? 0.3f * pulse : 0.0f, false);
            for (int c = 1; c < ClueCount; ++c)
                if (c <= m_quest.clueStep)
                    DrawQuestPieces(m_questClue, at(Spots[SpotClue1 + c].pos), c == m_quest.clueStep && !m_quest.treasureDone ? 0.5f * pulse : 0.0f, false);
            if (m_quest.treasureDone || m_chestRise > 0.0f)
                DrawQuestPieces(m_questChest, at(XMFLOAT3(Spots[SpotTreasure].pos.x, -0.9f + 0.9f * m_chestRise, Spots[SpotTreasure].pos.z), 0.5f), 0.2f * pulse, false);

            DrawQuestPieces(m_questKiosk, at(Spots[SpotKiosk].pos, XM_PI), m_questNearSpot == SpotKiosk ? 0.4f * pulse : 0.0f, false);
            if (m_fishing.open) DrawFishingWorld();
            DrawAdvancedWorld(false);
            return;
        }

        // See-through: harbour water and the Star Ferry, the pylon, the Peak, the wreck, the lake, the bay floor.
        DrawQuestPieces(m_questFerry, at(Spots[SpotFerry].pos), 0.0f, true);
        DrawQuestPieces(m_questPylon, at(Spots[SpotPylon].pos), 0.0f, true);
        DrawQuestPieces(m_questPeak, at(Spots[SpotPeak].pos), 0.0f, true);
        DrawQuestPieces(m_questWreck, at(Spots[SpotWreck].pos, -XM_PIDIV2), 0.0f, true);
        DrawQuestPieces(m_questLake, at(LakeCentre), 0.0f, true);
        DrawQuestPieces(m_questBay, at(GuardianCentre), m_guardian.active ? 0.3f * pulse : 0.0f, true);
        DrawQuestPieces(m_questPad, at(Spots[SpotPad].pos), m_courierCarrying ? 0.6f * pulse : 0.0f, true);
        // A tall beacon over where the courier goes next.
        XMFLOAT3 beacon = m_courierCarrying ? Spots[SpotPad].pos : Spots[SpotPackage].pos;
        if (m_courierCarrying || m_quest.tracked == QuestCourier)
            cyl(XMMatrixScaling(0.5f, 24.0f, 0.5f) * XMMatrixTranslation(beacon.x, 12.0f, beacon.z), Gold, 0.8f, QModeHologram);
        // The X over the buried chest, once the fourth clue is read.
        if (m_quest.clueStep >= ClueCount && !m_quest.treasureDone)
        {
            XMFLOAT3 t = Spots[SpotTreasure].pos;
            for (float r : { 0.785f, -0.785f })
                cube(XMMatrixScaling(0.25f, 0.05f, 1.8f) * XMMatrixRotationY(r) * XMMatrixTranslation(t.x, 0.05f, t.z), HRed, 1.0f + pulse, QModeHologram);
        }
        DrawAdvancedWorld(true);
    }

    // ------------------------------------------------------------------ playing

    int Renderer::NearQuestSpot(float scale) const
    {
        int best = -1;
        float bestD = 1e9f;
        for (int s = 0; s < SpotCount; ++s)
        {
            // The trail's later clues and the X stay hidden until the trail gets there.
            if (s >= SpotClue2 && s <= SpotClue4 && s - SpotClue1 > m_quest.clueStep) continue;
            if (s == SpotTreasure && m_quest.clueStep < ClueCount && !m_quest.treasureDone) continue;
            float dx = m_playerPos.x - Spots[s].pos.x, dz = m_playerPos.z - Spots[s].pos.z;
            float d = std::sqrt(dx * dx + dz * dz);
            if (d <= Spots[s].range * scale && d < bestD && m_playerPos.y < 6.0f) { best = s; bestD = d; }
        }
        return best;
    }

    bool Renderer::QuestInteract()
    {
        if (AdvancedInteract()) return true;   // a relic, the Sealed Vault or the gauntlet console (QuestsAdvanced.cpp)
        int spot = NearQuestSpot(1.0f);
        if (spot < 0) return false;
        XiCrash::Event("Quests: interact at spot %d.", spot);
        switch (spot)
        {
        case SpotPost:
            if (m_quest.riddleDone)
            {
                QuestToast(L"Lantern Riddle complete");
                Say(L"You solved all three riddles. To play again, pick Lantern Riddle in the quest list and press X twice.");
                break;
            }
            m_quest.riddleStarted = true;
            m_quest.tracked = QuestRiddle;
            QuestToast(L"Lantern Riddle: riddle " + std::to_wstring(m_quest.riddleStep + 1) + L" of 3");
            Say(Riddles[m_quest.riddleStep]);
            m_audio.Play(Sound::Ding, 0.6f);
            SaveQuests();
            break;
        case SpotFerry: case SpotPylon: case SpotPeak: case SpotWreck:
            if (m_quest.riddleStarted && !m_quest.riddleDone)
            {
                if (spot == RiddleAnswer[m_quest.riddleStep])
                {
                    ++m_quest.riddleStep;
                    m_audio.Play(Sound::Ding);
                    if (m_quest.riddleStep >= RiddleCount)
                    {
                        m_quest.riddleDone = true;
                        QuestToast(L"Lantern Riddle complete!", 3.5f);
                        Say(L"That's all three. Victoria Harbour would be proud. Lantern Riddle complete.");
                        XiCrash::Event("Quests: Lantern Riddle complete.");
                    }
                    else
                    {
                        QuestToast(L"Right! Riddle " + std::to_wstring(m_quest.riddleStep + 1) + L" of 3 unlocked", 3.0f);
                        Say(std::wstring(L"That's right. Next riddle. ") + Riddles[m_quest.riddleStep]);
                    }
                    SaveQuests();
                }
                else
                {
                    m_audio.Play(Sound::Thunk, 0.6f);
                    QuestToast(L"Not this one. The riddle is on the tracker.");
                    Say(std::wstring(L"Not this one. ") + LoreLine(spot));
                }
            }
            else
            {
                QuestToast(m_quest.riddleDone ? std::wstring(L"Lantern Riddle complete") : std::wstring(L"Read the riddle post by the start to begin"));
                Say(LoreLine(spot));
            }
            break;
        case SpotPackage:
            if (m_courierCarrying) QuestToast(L"You have it. Get it to the drop pad at the north end!");
            else StartCourier();
            break;
        case SpotPad:
            if (m_courierCarrying) EndCourier(true);
            else QuestToast(L"Courier Run: pick up the package at the south end first.");
            break;
        case SpotGuardian:
            if (m_guardian.active) QuestToast(L"The trial is on!");
            else StartGuardian();
            break;
        case SpotClue1: case SpotClue2: case SpotClue3: case SpotClue4:
            ReadClue(spot - SpotClue1);
            break;
        case SpotTreasure:
            if (m_quest.treasureDone) { QuestToast(L"Treasure Trail complete"); Say(L"Already dug up. Nice find."); break; }
            m_quest.treasureDone = true;
            m_chestRise = 0.0f;
            QuestBurst(Spots[SpotTreasure].pos, Gold, 50, 4.0f);   // 1.43
            m_audio.Play(Sound::Chop);
            m_audio.Play(Sound::Ding);
            QuestToast(L"Treasure found! Treasure Trail complete", 3.5f);
            Say(L"You dug it up. A chest full of golden XiRo coins. Treasure Trail complete.");
            XiCrash::Event("Quests: Treasure Trail complete.");
            SaveQuests();
            break;
        case SpotKiosk:
            OpenQuiz();
            break;
        case SpotDock:
            StartFishing();
            break;
        default:
            return false;
        }
        return true;
    }

    void Renderer::StartCourier()
    {
        if (m_riding) DismountBike();
        m_courierCarrying = true;
        m_courierTime = 0.0f;
        m_quest.tracked = QuestCourier;
        ++m_quest.courierRuns;
        m_audio.Play(Sound::Pickup);
        QuestToast(L"Courier Run: 30 seconds to the drop pad at the north end. Go!", 3.0f);
        Say(L"Package picked up. Get it to the north end in thirty seconds. Sprint, ride or fly.");
        SaveQuests();
    }

    void Renderer::EndCourier(bool delivered)
    {
        if (!m_courierCarrying) return;
        m_courierCarrying = false;
        if (delivered)
        {
            ++m_quest.courierWins;
            QuestBurst(XMFLOAT3(m_playerPos.x, 1.2f, m_playerPos.z), Gold, 40, 4.0f);   // 1.43
            bool best = m_quest.courierBest <= 0.0f || m_courierTime < m_quest.courierBest;
            if (best) m_quest.courierBest = m_courierTime;
            m_audio.Play(Sound::Ding);
            QuestToast(L"Delivered in " + Seconds(m_courierTime) + (best ? L" - a new best!" : L""), 3.5f);
            Say(best ? L"Delivered. That's your best time yet." : L"Delivered in time. Nice run.");
            XiCrash::Event("Quests: Courier Run delivered in %.1f s.", m_courierTime);
        }
        else
        {
            m_audio.Play(Sound::Thunk);
            QuestToast(L"Out of time. The package is back at the south end.", 3.0f);
            Say(L"Out of time. The package went back to the south end. Try again.");
        }
        SaveQuests();
    }

    void Renderer::CancelCourier()
    {
        if (!m_courierCarrying) return;
        m_courierCarrying = false;
        QuestToast(L"Courier Run stopped: the package is back at the south end.");
    }

    // ------------------------------------------------------------------ Guardian Trial

    void Renderer::StartGuardian()
    {
        if (m_gauntlet.active) { QuestToast(L"Finish the Guardian Gauntlet first."); return; }
        if (m_riding) DismountBike();
        if (m_flying) SetFlying(false);
        m_guardian = GuardianTrial{};
        m_guardian.active = true;
        m_guardian.sweepAngle = XM_PI;
        m_guardian.sweepWarn = 2.0f;
        m_guardian.sweepHigh = false;
        m_guardian.zone = 0;
        for (int a = 0; a < ActCount; ++a) m_guardian.prevAction[a] = m_action[a];
        // Step into the bay, facing the guardian.
        m_playerPos = XMFLOAT3(GuardianCentre.x - 4.0f, 0.0f, GuardianCentre.z);
        m_velY = 0.0f; m_grounded = true;
        m_yaw = m_bodyYaw = XM_PIDIV2;
        m_quest.tracked = QuestGuardian;
        ++m_quest.guardianTries;
        m_audio.Play(Sound::SwordOn);
        QuestToast(L"Guardian Trial: jump the red beam, crouch under the violet one, strike the gold zone.", 4.0f);
        Say(L"Guardian Trial. Jump over the low red beam, crouch under the high violet one, and strike the gold zone five times.");
        SaveQuests();
    }

    void Renderer::EndGuardian(bool won, const wchar_t* why)
    {
        if (!m_guardian.active) return;
        m_guardian.active = false;
        if (won)
        {
            bool first = !m_quest.guardianDone;
            m_quest.guardianDone = true;
            if (m_quest.guardianBest <= 0.0f || m_guardian.time < m_quest.guardianBest) m_quest.guardianBest = m_guardian.time;
            m_audio.Play(Sound::Ding);
            QuestToast(first ? L"Guardian Trial won! " + PlayerTitleName() + L" earned the Guardian badge" : L"Guardian Trial won in " + Seconds(m_guardian.time), 4.0f);
            Say(first ? L"The guardian yields to " + PlayerTitleName() + L". You earned the Guardian badge." : std::wstring(L"The guardian yields again."));
            XiCrash::Event("Quests: Guardian Trial won in %.1f s.", m_guardian.time);
        }
        else
        {
            m_audio.Play(Sound::Thunk);
            QuestToast(std::wstring(L"Guardian Trial lost: ") + why + L". Use the console to try again.", 4.0f);
            Say(std::wstring(L"The trial is over. ") + why + L". Try again at the console.");
        }
        SaveQuests();
    }

    void Renderer::GuardianStrike()
    {
        ++m_guardian.strikes;
        m_audio.Play(Sound::Hit);
        QuestBurst(GuardianZonePos(m_guardian.zone), Gold, 18, 3.0f);   // 1.43
        int next = m_guardian.zone;
        while (next == m_guardian.zone) next = static_cast<int>(Random01() * 4.0f) & 3;
        m_guardian.zone = next;
        if (m_guardian.strikes >= GuardianStrikesToWin) { EndGuardian(true, L""); return; }
        QuestToast(L"Strike " + std::to_wstring(m_guardian.strikes) + L" of 5!", 1.2f);
    }

    void Renderer::UpdateGuardian(float dt)
    {
        if (!m_guardian.active) return;
        m_guardian.time += dt;
        m_guardian.hurt = std::max(0.0f, m_guardian.hurt - dt);
        if (m_flying) { SetFlying(false); QuestToast(L"No thrusters in the guardian bay.", 1.5f); }
        float dx = m_playerPos.x - GuardianCentre.x, dz = m_playerPos.z - GuardianCentre.z;
        float dist = std::sqrt(dx * dx + dz * dz);
        if (dist > GuardianRing + 2.5f) { EndGuardian(false, L"you left the bay"); return; }
        if (m_guardian.time >= GuardianLimit) { EndGuardian(false, L"time ran out"); return; }

        // The beam: shown for a moment, then one turn round the bay.
        if (m_guardian.sweepWarn > 0.0f)
        {
            m_guardian.sweepWarn -= dt;
            if (m_guardian.sweepWarn <= 0.0f) m_guardian.sweepLeft = XM_2PI;
        }
        else
        {
            float speed = 2.4f + 0.02f * m_guardian.time;
            float step = std::min(m_guardian.sweepLeft, speed * dt);
            float from = m_guardian.sweepAngle;
            m_guardian.sweepAngle += step;
            m_guardian.sweepLeft -= step;
            // Did the beam pass the player this frame?
            float pa = std::atan2(dx, dz);
            float rel = std::fmod(pa - from + XM_2PI * 4.0f, XM_2PI);
            bool crossed = rel <= step + 0.12f;
            if (crossed && dist > 0.6f && dist < GuardianRing + 0.4f && m_guardian.hurt <= 0.0f)
            {
                bool dodged = m_guardian.sweepHigh ? m_crouch > 0.5f : HeightAboveGround() > 0.4f;
                if (!dodged)
                {
                    ++m_guardian.hitsTaken;
                    m_guardian.hurt = 1.2f;
                    m_audio.Play(Sound::Crash, 0.8f);
                    float push = 1.5f / std::max(0.5f, dist);
                    m_playerPos.x += dx * push * 0.5f;
                    m_playerPos.z += dz * push * 0.5f;
                    if (m_guardian.hitsTaken >= GuardianHitsToLose) { EndGuardian(false, L"the guardian hit you three times"); return; }
                    QuestToast(m_guardian.sweepHigh ? L"Hit! Crouch under the violet beam (B or Q)." : L"Hit! Jump over the red beam (A or Space).", 1.6f);
                }
            }
            if (m_guardian.sweepLeft <= 0.0f)
            {
                m_guardian.sweepHigh = Random01() < 0.5f;
                m_guardian.sweepWarn = std::max(0.6f, 1.1f - 0.01f * m_guardian.time);
            }
        }

        // A swing or kick that lands near the lit zone strikes it.
        for (int a = 0; a < ActCount; ++a)
        {
            float prev = m_guardian.prevAction[a], now = m_action[a];
            m_guardian.prevAction[a] = now;
            if (!(prev < 0.35f && now >= 0.35f)) continue;
            XMFLOAT3 zp = GuardianZonePos(m_guardian.zone);
            float zx = m_playerPos.x - zp.x, zz = m_playerPos.z - zp.z;
            if (std::sqrt(zx * zx + zz * zz) < 1.9f) { GuardianStrike(); if (!m_guardian.active) return; }
        }
    }

    // ------------------------------------------------------------------ Treasure Trail

    void Renderer::ReadClue(int clue)
    {
        m_quest.tracked = QuestTreasure;
        if (clue < m_quest.clueStep || m_quest.treasureDone)
        {
            QuestToast(std::wstring(L"Clue ") + std::to_wstring(clue + 1) + L" of 4 (read)");
            Say(Clues[clue]);
            return;
        }
        if (clue > m_quest.clueStep) { QuestToast(L"Follow the trail in order."); return; }
        m_quest.clueStep = clue + 1;
        m_audio.Play(Sound::Ding, 0.7f);
        QuestToast(L"Treasure Trail: clue " + std::to_wstring(m_quest.clueStep) + L" of 4", 3.0f);
        Say(Clues[clue]);
        SaveQuests();
    }

    // ------------------------------------------------------------------ Lore Quiz

    void Renderer::OpenQuiz()
    {
        m_quiz = QuizState{};
        m_quiz.open = true;
        int pool[QuizBankSize];
        for (int i = 0; i < QuizBankSize; ++i) pool[i] = i;
        for (int i = QuizBankSize - 1; i > 0; --i) std::swap(pool[i], pool[std::min(i, static_cast<int>(Random01() * (i + 1)))]);
        for (int i = 0; i < QuizLength; ++i) m_quiz.order[i] = pool[i];
        m_quest.tracked = QuestQuiz;
        m_quiz.index = -1;
        NextQuizQuestion();
        if (m_riding) DismountBike();
    }

    void Renderer::CloseQuiz()
    {
        if (!m_quiz.open) return;
        m_quiz.open = false;
        SaveQuests();
    }

    void Renderer::NextQuizQuestion()
    {
        ++m_quiz.index;
        m_quiz.feedback = 0.0f;
        m_quiz.choice = 0;
        if (m_quiz.index >= QuizLength)
        {
            bool first = m_quiz.right >= QuizPass && !m_quest.quizDone;
            m_quest.quizBest = std::max(m_quest.quizBest, m_quiz.right);
            if (m_quiz.right >= QuizPass) m_quest.quizDone = true;
            SaveQuests();
            if (m_quiz.right >= QuizPass)
            {
                m_audio.Play(Sound::Ding);
                Say(first ? PlayerTitleName() + L", you know your lore. You earned the Scholar badge." : std::wstring(L"Well done. You passed the Lore Quiz again."));
                XiCrash::Event("Quests: Lore Quiz passed, %d of %d.", m_quiz.right, QuizLength);
            }
            else Say(L"Not quite. Four right earns the Scholar badge. Try again any time.");
            return;
        }
        // Shuffle where the right answer shows.
        for (int i = 0; i < 3; ++i) m_quiz.shuffle[i] = i;
        for (int i = 2; i > 0; --i) std::swap(m_quiz.shuffle[i], m_quiz.shuffle[std::min(i, static_cast<int>(Random01() * (i + 1)))]);
        Say(QuizBank[m_quiz.order[m_quiz.index]].q);
    }

    void Renderer::QuizAnswer(int shown)
    {
        if (!m_quiz.open || m_quiz.index >= QuizLength || m_quiz.feedback > 0.0f) return;
        shown = std::clamp(shown, 0, 2);
        m_quiz.choice = shown;
        m_quiz.lastRight = m_quiz.shuffle[shown] == 0;
        if (m_quiz.lastRight) { ++m_quiz.right; m_audio.Play(Sound::Ding, 0.7f); }
        else m_audio.Play(Sound::Thunk, 0.6f);
        m_quiz.feedback = 1.6f;
    }

    void Renderer::UpdateQuizInput(GamepadReading const& r, GamepadButtons previous)
    {
        auto pressed = [&](GamepadButtons b) { return Has(r.Buttons, b) && !Has(previous, b); };
        if (pressed(GamepadButtons::B) || pressed(GamepadButtons::View)) { CloseQuiz(); return; }
        if (m_quiz.index >= QuizLength)
        {
            if (pressed(GamepadButtons::A) || pressed(GamepadButtons::Menu)) CloseQuiz();
            return;
        }
        if (m_quiz.feedback > 0.0f) return;
        bool up = pressed(GamepadButtons::DPadUp) || (r.LeftThumbstickY > 0.6 && m_prevStickY <= 0.6);
        bool down = pressed(GamepadButtons::DPadDown) || (r.LeftThumbstickY < -0.6 && m_prevStickY >= -0.6);
        m_prevStickY = r.LeftThumbstickY;
        if (up) m_quiz.choice = (m_quiz.choice + 2) % 3;
        if (down) m_quiz.choice = (m_quiz.choice + 1) % 3;
        if (pressed(GamepadButtons::A)) QuizAnswer(m_quiz.choice);
    }

    // ------------------------------------------------------------------ Fishing at the Lake

    void Renderer::StartFishing()
    {
        if (m_riding) DismountBike();
        if (m_flying) SetFlying(false);
        m_fishing = FishingState{};
        m_fishing.open = true;
        m_quest.tracked = QuestFishing;
        // Stand at the end of the dock, facing the middle of the lake.
        m_playerPos = XMFLOAT3(LakeCentre.x + LakeRadius - 4.2f, 0.0f, LakeCentre.z);
        m_velY = 0.0f; m_grounded = true;
        m_yaw = m_bodyYaw = -XM_PIDIV2;
        m_pitch = -0.3f;
        QuestToast(L"Fishing: press A to cast. Catch three fish.", 3.0f);
        Say(L"A quiet spot. Press A to cast, wait for a bite, then reel in.");
        SaveQuests();
    }

    void Renderer::StopFishing()
    {
        if (!m_fishing.open) return;
        m_fishing.open = false;
        SaveQuests();
    }

    void Renderer::FishingPress()
    {
        auto& f = m_fishing;
        switch (f.stage)
        {
        case 0:   // cast
        {
            float a = -XM_PIDIV2 + (Random01() - 0.5f) * 1.2f;
            float d = 2.5f + Random01() * 4.0f;
            f.bobber = XMFLOAT3(m_playerPos.x + std::sin(a) * d, 0.08f, m_playerPos.z - std::cos(a) * d);
            f.stage = 1;
            f.timer = 2.5f + Random01() * 4.0f;
            m_audio.Play(Sound::Throw, 0.6f);
            break;
        }
        case 1:   // too soon
            f.stage = 0;
            QuestToast(L"Too soon: wait for the bobber to dip. Cast again.", 2.0f);
            break;
        case 2:   // hooked
            f.stage = 3;
            f.reel = 0.2f;
            f.timer = 6.0f;
            m_audio.Play(Sound::Pickup, 0.6f);
            QuestToast(L"Hooked! Tap A to reel in.", 1.5f);
            break;
        case 3:   // reeling
            f.reel += 0.13f;
            m_audio.Play(Sound::Land, 0.25f);
            if (f.reel >= 1.0f)
            {
                FishKind const& k = Fish[static_cast<int>(Random01() * 4.99f)];
                f.lastFish = k.name;
                f.lastWeight = k.minKg + (k.maxKg - k.minKg) * Random01();
                ++m_quest.fishCaught;
                QuestBurst(XMFLOAT3(m_playerPos.x, 0.3f, m_playerPos.z), XMFLOAT3(0.6f, 0.85f, 1.0f), 24, 2.5f);   // 1.43: the splash
                m_quest.fishBiggest = std::max(m_quest.fishBiggest, f.lastWeight);
                bool done = !m_quest.fishDone && m_quest.fishCaught >= FishGoal;
                if (m_quest.fishCaught >= FishGoal) m_quest.fishDone = true;
                f.stage = 4;
                f.timer = 2.5f;
                m_audio.Play(Sound::Ding);
                wchar_t kg[32];
                swprintf_s(kg, L"%.1f kg", f.lastWeight);
                Say(done ? std::wstring(L"A ") + k.name + L". That's three fish. Fishing quest complete."
                         : std::wstring(L"You caught a ") + k.name + L", " + kg + L".");
                XiCrash::Event("Quests: fish caught (%d).", m_quest.fishCaught);
                SaveQuests();
            }
            break;
        default:  // showing the catch: cast again
            f.stage = 0;
            FishingPress();
            break;
        }
    }

    void Renderer::UpdateFishing(float dt)
    {
        auto& f = m_fishing;
        if (!f.open) return;
        if (f.stage == 1 && (f.timer -= dt) <= 0.0f) { f.stage = 2; f.timer = 1.4f; m_audio.Play(Sound::Splat, 0.6f); }
        else if (f.stage == 2 && (f.timer -= dt) <= 0.0f) { f.stage = 0; QuestToast(L"It got away. Press A to cast again.", 2.0f); }
        else if (f.stage == 3)
        {
            f.reel = std::max(0.0f, f.reel - 0.12f * dt);
            if ((f.timer -= dt) <= 0.0f) { f.stage = 0; QuestToast(L"It slipped off the hook. Cast again.", 2.0f); }
        }
        else if (f.stage == 4 && (f.timer -= dt) <= 0.0f) f.stage = 0;
    }

    void Renderer::UpdateFishingInput(GamepadReading const& r, GamepadButtons previous)
    {
        auto pressed = [&](GamepadButtons b) { return Has(r.Buttons, b) && !Has(previous, b); };
        if (pressed(GamepadButtons::B) || pressed(GamepadButtons::View)) { StopFishing(); QuestToast(L"Done fishing for now."); return; }
        if (pressed(GamepadButtons::A)) FishingPress();
        // The right stick still looks around.
    }

    void Renderer::DrawFishingWorld()
    {
        auto& f = m_fishing;
        ID3D11ShaderResourceView* white = m_whiteTexture.get();
        float fx = std::sin(m_bodyYaw), fz = -std::cos(m_bodyYaw);
        XMFLOAT3 grip(m_playerPos.x + fx * 0.35f, m_playerPos.y + 1.0f, m_playerPos.z + fz * 0.35f);
        XMFLOAT3 tip(m_playerPos.x + fx * 1.9f, m_playerPos.y + 2.2f, m_playerPos.z + fz * 1.9f);
        if (f.stage == 3) tip.y += 0.15f * std::sin(m_time * 25.0f);   // the rod bends while reeling
        DrawMesh(m_cylVB.get(), m_cylIB.get(), DXGI_FORMAT_R16_UINT, 0, m_cylIndexCount, SegmentMatrix(grip, tip, 0.05f),
                 XMFLOAT3(0.3f, 0.22f, 0.15f), 0.0f, QModeSolid, white);
        if (f.stage == 0 || f.stage == 4) return;
        XMFLOAT3 bob = f.bobber;
        if (f.stage == 3)   // reeled toward the dock
        {
            bob.x = tip.x + (f.bobber.x - tip.x) * (1.0f - f.reel);
            bob.z = tip.z + (f.bobber.z - tip.z) * (1.0f - f.reel);
        }
        bob.y = 0.1f + 0.04f * std::sin(m_time * 3.0f) - (f.stage == 2 ? 0.12f + 0.06f * std::sin(m_time * 30.0f) : 0.0f);
        DrawMesh(m_cylVB.get(), m_cylIB.get(), DXGI_FORMAT_R16_UINT, 0, m_cylIndexCount, SegmentMatrix(tip, bob, 0.015f),
                 XMFLOAT3(0.9f, 0.95f, 1.0f), 0.6f, QModeSolid, white);
        DrawMesh(m_sphereVB.get(), m_sphereIB.get(), DXGI_FORMAT_R16_UINT, 0, m_sphereIndexCount,
                 XMMatrixScaling(0.16f, 0.16f, 0.16f) * XMMatrixTranslation(bob.x, bob.y + 0.06f, bob.z), HRed, 0.6f, QModeSolid, white);
        DrawMesh(m_sphereVB.get(), m_sphereIB.get(), DXGI_FORMAT_R16_UINT, 0, m_sphereIndexCount,
                 XMMatrixScaling(0.16f, 0.1f, 0.16f) * XMMatrixTranslation(bob.x, bob.y - 0.02f, bob.z), XMFLOAT3(1, 1, 1), 0.3f, QModeSolid, white);
    }

    // ------------------------------------------------------------------ each frame

    void Renderer::UpdateQuests(float dt)
    {
        if (m_questSelfTest) QuestSelfTestStep(dt);
        m_questToastTime = std::max(0.0f, m_questToastTime - dt);
        if (m_quest.treasureDone && m_chestRise < 1.0f) m_chestRise = std::min(1.0f, m_chestRise + dt * 0.8f);
        if (m_quiz.open && m_quiz.feedback > 0.0f && (m_quiz.feedback -= dt) <= 0.0f) NextQuizQuestion();
        UpdateFishing(dt);
        UpdateGuardian(dt);

        bool free = !m_web.IsOpen() && !m_settings && !m_gamebar && !m_profileSetup && !QuestTakesController();
        m_questNearSpot = free ? NearQuestSpot(1.0f) : -1;
        UpdateAdvanced(dt, free || m_questSelfTest);   // Relic Hunt and the Guardian Gauntlet
        m_advNear = free ? AdvancedNear() : 0;
        if (!free && !m_questSelfTest) return;

        // Emblems are found by touching them.
        XMFLOAT3 body(m_playerPos.x, m_playerPos.y + 0.9f, m_playerPos.z);
        for (int i = 0; i < EmblemCount; ++i)
        {
            if (m_quest.emblem[i]) continue;
            float dx = body.x - EmblemSpots[i].x, dy = body.y - EmblemSpots[i].y, dz = body.z - EmblemSpots[i].z;
            if (dx * dx + dy * dy + dz * dz > 1.7f * 1.7f) continue;
            m_quest.emblem[i] = true;
            QuestBurst(EmblemSpots[i], Gold, 30, 3.0f);   // 1.43
            int found = 0;
            for (bool e : m_quest.emblem) found += e ? 1 : 0;
            m_quest.tracked = QuestEmblems;
            m_audio.Play(Sound::Ding);
            if (found >= EmblemCount && !m_quest.emblemsDone)
            {
                m_quest.emblemsDone = true;
                QuestToast(L"All 5 emblems! " + PlayerTitleName() + L" earned the Seeker badge", 4.0f);
                Say(PlayerTitleName() + L", that's all five golden emblems. You earned the Seeker badge.");
                XiCrash::Event("Quests: Emblem Hunt complete.");
                PlaceQueue();
            }
            else QuestToast(L"Golden XiRo emblem " + std::to_wstring(found) + L"/5", 2.5f);
            SaveQuests();
        }

        // Courier Run: the clock, and delivery by reaching the pad.
        if (m_courierCarrying)
        {
            m_courierTime += dt;
            float dx = m_playerPos.x - Spots[SpotPad].pos.x, dz = m_playerPos.z - Spots[SpotPad].pos.z;
            if (std::sqrt(dx * dx + dz * dz) <= Spots[SpotPad].range) EndCourier(true);
            else if (m_courierTime >= CourierLimit) EndCourier(false);
        }
    }

    // ------------------------------------------------------------------ the quest list

    void Renderer::OpenQuestPanel()
    {
        if (m_questPanel) return;
        m_questPanel = true;
        m_questRestartAsk = -1;
        m_questSel = m_quest.tracked >= 0 ? m_quest.tracked : 0;
        m_audio.Play(Sound::Pickup, 0.5f);
    }

    void Renderer::CloseQuestPanel()
    {
        if (!m_questPanel) return;
        m_questPanel = false;
        m_audio.Play(Sound::SwordOff, 0.4f);
    }

    void Renderer::RestartQuest(int quest)
    {
        switch (quest)
        {
        case QuestEmblems: for (bool& e : m_quest.emblem) e = false; break;          // the Seeker badge stays
        case QuestRiddle:  m_quest.riddleStep = 0; m_quest.riddleStarted = false; m_quest.riddleDone = false; break;
        case QuestCourier: CancelCourier(); break;                                   // the best time stays
        case QuestGuardian: if (m_guardian.active) m_guardian.active = false; break; // the Guardian badge stays
        case QuestTreasure: m_quest.clueStep = 0; m_quest.treasureDone = false; m_chestRise = 0.0f; break;
        case QuestQuiz:    break;                                                    // each quiz starts fresh anyway
        case QuestFishing: m_quest.fishCaught = 0; m_quest.fishDone = false; break;
        case QuestRelic: case QuestGauntlet: RestartAdvanced(quest); break;
        default: break;
        }
        QuestToast(std::wstring(QuestNames[quest]) + L": starting over", 2.0f);
        SaveQuests();
    }

    void Renderer::UpdateQuestPanel(GamepadReading const& r, GamepadButtons previous)
    {
        auto pressed = [&](GamepadButtons b) { return Has(r.Buttons, b) && !Has(previous, b); };
        bool up = pressed(GamepadButtons::DPadUp) || (r.LeftThumbstickY > 0.6 && m_prevStickY <= 0.6);
        bool down = pressed(GamepadButtons::DPadDown) || (r.LeftThumbstickY < -0.6 && m_prevStickY >= -0.6);
        m_prevStickY = r.LeftThumbstickY;
        if (up) { m_questSel = (m_questSel + QuestCount - 1) % QuestCount; m_questRestartAsk = -1; m_audio.Play(Sound::Land, 0.3f); }
        if (down) { m_questSel = (m_questSel + 1) % QuestCount; m_questRestartAsk = -1; m_audio.Play(Sound::Land, 0.3f); }
        if (pressed(GamepadButtons::B) || pressed(GamepadButtons::View) || pressed(GamepadButtons::Menu)) { CloseQuestPanel(); return; }
        if (pressed(GamepadButtons::X))
        {
            if (m_questRestartAsk == m_questSel) { RestartQuest(m_questSel); m_questRestartAsk = -1; }
            else m_questRestartAsk = m_questSel;
        }
        if (pressed(GamepadButtons::Y)) { CycleGraphicsSetting(); return; }   // 1.43: Auto, High, Low, Classic
        if (pressed(GamepadButtons::A) && m_questSel == m_quest.tracked && m_place != 0)
        {
            // 1.43: A on the quest you're in leaves its place (the progress is kept).
            CloseQuestPanel();
            LeaveQuestPlace();
            return;
        }
        if (pressed(GamepadButtons::A))
        {
            m_quest.tracked = m_questSel;
            SaveQuests();
            CloseQuestPanel();
            if (m_questSel == QuestQuiz) { OpenQuiz(); return; }
            static const wchar_t* where[QuestCount] = {
                L"Tracking Emblem Hunt: look high and low around Xi World.",
                L"Tracking Lantern Riddle: the riddle post is just left of the start.",
                L"Tracking Courier Run: the package is at the south end, past the range.",
                L"Tracking Guardian Trial: the bay is east of the ninja star range.",
                L"Tracking Treasure Trail: the trail sign is just behind the start.",
                L"",
                L"Tracking Fishing: the lake is west of the ninja star range.",
                L"Tracking Relic Hunt: the Sealed Vault is north-west, past the store.",
                L"Tracking Guardian Gauntlet: the arena is south-east, past the guardian bay.",
            };
            QuestToast(where[m_questSel], 3.5f);
        }
    }

    void Renderer::HandleQuestVoice(VoiceCommand command)
    {
        switch (command)
        {
        case VoiceCommand::QuestsOpen:  if (m_gamebar) CloseGamebar(); OpenQuestPanel(); m_pendingReply = L"Here are your quests."; break;
        case VoiceCommand::QuestsClose: CloseQuestPanel(); CloseQuiz(); StopFishing(); m_relicPuzzle.open = false; m_pendingReply.clear(); break;
        case VoiceCommand::QuestCheck:
            if (m_fishing.open) { FishingPress(); m_pendingReply.clear(); break; }
            if (!QuestInteract()) m_pendingReply = L"There's nothing to check here.";
            else m_pendingReply.clear();
            break;
        default: break;
        }
    }

    // ------------------------------------------------------------------ on screen

    void Renderer::DrawNameTag(std::wstring const& name, XMFLOAT3 head, int badges, bool always)
    {
        float w = static_cast<float>(m_width), h = static_cast<float>(m_height);
        XMMATRIX vp = XMLoadFloat4x4(&m_promptViewProj);
        XMVECTOR clip = XMVector4Transform(XMVectorSet(head.x, head.y, head.z, 1.0f), vp);
        float cw = XMVectorGetW(clip);
        if (cw < 0.3f || cw > 40.0f) return;
        float nx = XMVectorGetX(clip) / cw, ny = XMVectorGetY(clip) / cw;
        if (std::fabs(nx) > 1.0f || std::fabs(ny) > 1.0f) return;
        float sx = (nx * 0.5f + 0.5f) * w, sy = (0.5f - ny * 0.5f) * h;
#ifdef XI_DESKTOP
        if (!always && !AimedAtScreenPoint(sx, sy)) return;   // 1.41.3: a name shows only while the player aims at them
#endif
        std::wstring text = BadgeText(badges, 2);
        size_t longest = name.size(), lines = text.empty() ? 0 : 1, run = 0;
        for (wchar_t c : text) { if (c == L'\n') { ++lines; run = 0; } else longest = std::max(longest, ++run * 8 / 10); }
        float bw = 30.0f + 13.0f * static_cast<float>(longest);
        float bh = 34.0f + 26.0f * static_cast<float>(lines);
        D2D1_ROUNDED_RECT box = D2D1::RoundedRect(D2D1::RectF(sx - bw * 0.5f, sy - bh, sx + bw * 0.5f, sy), 9.0f, 9.0f);
        m_d2dContext->FillRoundedRectangle(box, m_panelBrush.get());
        m_d2dContext->DrawRoundedRectangle(box, text.empty() ? m_accentBrush.get() : m_goldBrush.get(), 1.5f);
        m_d2dContext->DrawText(name.c_str(), static_cast<UINT32>(name.size()), m_textFormat.get(),
            D2D1::RectF(sx - bw * 0.5f + 12.0f, sy - bh + 4.0f, sx + bw * 0.5f, sy), m_textBrush.get());
        if (!text.empty())
            m_d2dContext->DrawText(text.c_str(), static_cast<UINT32>(text.size()), m_textFormat.get(),
                D2D1::RectF(sx - bw * 0.5f + 12.0f, sy - bh + 30.0f, sx + bw * 0.5f, sy), m_goldBrush.get());
    }

    // The player's own floating name and badges (third person, once a badge is earned).
    void Renderer::DrawPlayerTag()
    {
        if (!m_thirdPerson) return;
        if (!MyBadges()) return;
        float above = (AnimalBody() ? 1.5f : PictureBody() ? 2.45f : 2.15f) + (m_courierCarrying ? 0.6f : 0.0f);
        DrawNameTag(PlayerTitleName(), XMFLOAT3(m_playerPos.x, m_playerPos.y + above, m_playerPos.z), MyBadges());
    }

    void Renderer::DrawQuestPrompt()
    {
        float w = static_cast<float>(m_width), h = static_cast<float>(m_height);
        if (m_questToastTime > 0.0f && !m_questToast.empty())
        {
            float bw = std::min(w - 40.0f, 760.0f), bh = 54.0f;
            float bx = (w - bw) * 0.5f, by = h * 0.70f;
            D2D1_ROUNDED_RECT box = D2D1::RoundedRect(D2D1::RectF(bx, by, bx + bw, by + bh), 12.0f, 12.0f);
            m_d2dContext->FillRoundedRectangle(box, m_panelBrush.get());
            m_d2dContext->DrawRoundedRectangle(box, m_goldBrush.get(), 1.5f);
            m_textFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
            m_d2dContext->DrawText(m_questToast.c_str(), static_cast<UINT32>(m_questToast.size()), m_textFormat.get(),
                D2D1::RectF(bx + 10, by + 13, bx + bw - 10, by + bh), m_goldBrush.get());
            m_textFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
        }
        const wchar_t* what = nullptr;
        if (m_advNear == 1) what = m_quest.relicDone ? L"look at the open vault" : m_quest.relicStep >= 7 ? L"open the Sealed Vault" : L"read the vault's clue";
        else if (m_advNear == 2) what = L"unlock the relic";
        else if (m_advNear == 3) what = m_gauntlet.active ? nullptr : L"start the Guardian Gauntlet";
        bool advanced = m_advNear && what;
        int spot = advanced ? -1 : m_questNearSpot;
        if (!advanced && spot < 0) return;
        switch (spot)
        {
        case SpotPost: what = L"read the riddle"; break;
        case SpotFerry: case SpotPylon: case SpotPeak: case SpotWreck:
            what = (m_quest.riddleStarted && !m_quest.riddleDone) ? L"answer the riddle here" : L"look"; break;
        case SpotPackage: what = m_courierCarrying ? nullptr : L"pick up the package"; break;
        case SpotPad: what = nullptr; break;
        case SpotGuardian: what = m_guardian.active ? nullptr : L"start the Guardian Trial"; break;
        case SpotClue1: case SpotClue2: case SpotClue3: case SpotClue4: what = L"read the clue"; break;
        case SpotTreasure: what = m_quest.treasureDone ? L"look" : L"dig for the treasure"; break;
        case SpotKiosk: what = L"start the Lore Quiz"; break;
        case SpotDock: what = L"go fishing"; break;
        default: break;
        }
        if (!what) return;
        std::wstring text = std::wstring(m_keysOnly ? L"\u2191 key: " : L"D-pad \u2191: ") + what;
        float bw = 30.0f + 11.5f * static_cast<float>(text.size()), bh = 44.0f;
        float bx = (w - bw) * 0.5f, by = h * 0.62f;
        D2D1_ROUNDED_RECT box = D2D1::RoundedRect(D2D1::RectF(bx, by, bx + bw, by + bh), 10.0f, 10.0f);
        m_d2dContext->FillRoundedRectangle(box, m_panelBrush.get());
        m_d2dContext->DrawRoundedRectangle(box, m_accentBrush.get(), 1.5f);
        m_textFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        m_d2dContext->DrawText(text.c_str(), static_cast<UINT32>(text.size()), m_textFormat.get(),
            D2D1::RectF(bx, by + 9, bx + bw, by + bh), m_textBrush.get());
        m_textFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
    }

    // The tracker: the quest being followed and its progress, top right.
    void Renderer::DrawQuestTracker()
    {
        int q = m_quest.tracked;
        if (m_courierCarrying) q = QuestCourier;
        if (m_guardian.active) q = QuestGuardian;
        if (m_gauntlet.active) q = QuestGauntlet;
        if (q < 0 || q >= QuestCount || m_cityMenu) return;
        float w = static_cast<float>(m_width), h = static_cast<float>(m_height);
#ifdef XI_DESKTOP
        // 1.41.3 (King Ximan): no quest title or header on the clean screen. While a timed quest runs, one small
        // line shows what the player needs right now; the quest's name and steps show when it is selected in J.
        {
            wchar_t t[160] = L"";
            if (m_courierCarrying) swprintf_s(t, L"%.1f s", std::max(0.0f, CourierLimit - m_courierTime));
            else if (m_guardian.active)
                swprintf_s(t, L"%.0f s   Strikes %d/5   Hits %d/3", std::max(0.0f, GuardianLimit - m_guardian.time), m_guardian.strikes, m_guardian.hitsTaken);
            bool gauntlet = m_gauntlet.active;
            if (!t[0] && !gauntlet) return;
            float cw = std::min(360.0f, w * 0.35f), ch = gauntlet ? 40.0f : 40.0f;
            float x = w - cw - w * 0.03f, y = h * 0.05f;
            m_d2dContext->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(x, y, x + cw, y + ch), 10.0f, 10.0f), m_panelBrush.get());
            if (gauntlet) DrawGauntletMeter(x + 14, y + 12, cw - 28);
            else m_d2dContext->DrawText(t, static_cast<UINT32>(wcslen(t)), m_textFormat.get(),
                D2D1::RectF(x + 16, y + 8, x + cw - 16, y + ch), m_goldBrush.get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
            return;
        }
#endif
        float cw = std::min(440.0f, w * 0.4f), ch = 186.0f;
        float x = w - cw - w * 0.03f, y = h * 0.06f;
        if (m_showHud && x < w * 0.05f + 780.0f + 10.0f) y = h * 0.06f + 340.0f;   // below the readout on narrow screens
        D2D1_ROUNDED_RECT box = D2D1::RoundedRect(D2D1::RectF(x, y, x + cw, y + ch), 14.0f, 14.0f);
        m_d2dContext->FillRoundedRectangle(box, m_panelBrush.get());
        m_d2dContext->DrawRoundedRectangle(box, m_goldBrush.get(), 2.0f);
        std::wstring title = PlayerTitleName() + L" \u00B7 " + QuestNames[q];   // the player's own quest
        m_d2dContext->DrawText(title.c_str(), static_cast<UINT32>(title.size()), m_textFormat.get(),
            D2D1::RectF(x + 18, y + 10, x + cw - 18, y + 40), m_goldBrush.get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);

        std::wstring line;
        wchar_t b[256];
        int found = 0;
        for (bool e : m_quest.emblem) found += e ? 1 : 0;
        switch (q)
        {
        case QuestEmblems:
            swprintf_s(b, L"Golden XiRo emblems: %d/5\n%s", found,
                m_quest.emblemsDone && found >= EmblemCount ? L"Complete: Seeker badge earned." : L"Look high and low around Xi World. Touch one to take it.");
            line = b; break;
        case QuestRiddle:
            if (m_quest.riddleDone) line = L"Complete: all three riddles solved.";
            else if (!m_quest.riddleStarted) line = L"Read the riddle post just left of the start.";
            else line = L"Riddle " + std::to_wstring(m_quest.riddleStep + 1) + L" of 3: " + Riddles[m_quest.riddleStep];
            break;
        case QuestCourier:
            if (m_courierCarrying)
                swprintf_s(b, L"Time left: %.1f s\nTo the drop pad at the north end, past the Peak.", std::max(0.0f, CourierLimit - m_courierTime));
            else if (m_quest.courierBest > 0.0f)
                swprintf_s(b, L"Best time: %.1f s (%d delivered)\nThe package waits at the south end, past the range.", m_quest.courierBest, m_quest.courierWins);
            else
                swprintf_s(b, L"Pick up the package at the south end, past the range, and get it north in 30 s.");
            line = b; break;
        case QuestGuardian:
            if (m_guardian.active)
                swprintf_s(b, L"Time left: %.0f s   Strikes: %d/5   Hits: %d/3\nRed beam: jump.  Violet beam: crouch.  Strike the gold zone.",
                    std::max(0.0f, GuardianLimit - m_guardian.time), m_guardian.strikes, m_guardian.hitsTaken);
            else if (m_quest.guardianDone)
                swprintf_s(b, L"Complete: Guardian badge earned. Best: %.1f s\nThe console is at the bay, east of the range.", m_quest.guardianBest);
            else
                swprintf_s(b, L"Go to the guardian bay east of the ninja star range and use its console.");
            line = b; break;
        case QuestTreasure:
            if (m_quest.treasureDone) line = L"Complete: the chest is dug up.";
            else if (m_quest.clueStep == 0) line = L"Clue 0/4. Read the trail sign just behind the start.";
            else line = L"Clue " + std::to_wstring(m_quest.clueStep) + L"/4. " + Clues[m_quest.clueStep - 1];
            break;
        case QuestQuiz:
            swprintf_s(b, L"%s\nBest: %d of 5 right. The quiz kiosk is just behind the start.",
                m_quest.quizDone ? L"Complete: Scholar badge earned." : L"Get 4 of 5 right to earn the Scholar badge.", m_quest.quizBest);
            line = b; break;
        case QuestFishing:
            swprintf_s(b, L"Fish caught: %d/3%s\nThe dock is at the lake, west of the ninja star range.",
                std::min(m_quest.fishCaught, 3), m_quest.fishDone ? L"  (complete)" : L"");
            line = b; break;
        case QuestRelic: case QuestGauntlet: line = AdvancedTrackerText(q); break;
        default: break;
        }
        float textBottom = y + ch - 30;
        if (q == QuestGauntlet && m_gauntlet.active) { DrawGauntletMeter(x + 18, y + ch - 50, cw - 36); textBottom = y + ch - 54; }
        m_d2dContext->DrawText(line.c_str(), static_cast<UINT32>(line.size()), m_textFormat.get(),
            D2D1::RectF(x + 18, y + 42, x + cw - 18, textBottom), m_textBrush.get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
        int done = (m_quest.emblemsDone ? 1 : 0) + (m_quest.riddleDone ? 1 : 0) + (m_quest.courierWins > 0 ? 1 : 0) +
                   (m_quest.guardianDone ? 1 : 0) + (m_quest.treasureDone ? 1 : 0) + (m_quest.quizDone ? 1 : 0) + (m_quest.fishDone ? 1 : 0) +
                   (m_quest.relicDone ? 1 : 0) + (m_quest.gauntletDone ? 1 : 0);
        swprintf_s(b, L"Completed %d of 9   %s", done, m_keysOnly ? L"J: all quests" : L"Gamebar: Quests");
        m_d2dContext->DrawText(b, static_cast<UINT32>(wcslen(b)), m_textFormat.get(),
            D2D1::RectF(x + 18, y + ch - 30, x + cw - 18, y + ch - 4), m_accentBrush.get());
    }

    void Renderer::DrawQuestPanel()
    {
        float w = static_cast<float>(m_width), h = static_cast<float>(m_height);
        float rowH = std::clamp((h - 176.0f) / static_cast<float>(QuestCount), 48.0f, 64.0f);   // nine rows fit a 720p window
#ifdef XI_DESKTOP
        float pw = std::min(860.0f, w - 40.0f), ph = 32.0f + QuestCount * rowH;
#else
        float pw = std::min(860.0f, w - 40.0f), ph = 150.0f + QuestCount * rowH;
#endif
        float x = (w - pw) * 0.5f, y = std::max(10.0f, (h - ph) * 0.5f);
        D2D1_ROUNDED_RECT panel = D2D1::RoundedRect(D2D1::RectF(x, y, x + pw, y + ph), 16.0f, 16.0f);
        m_d2dContext->FillRoundedRectangle(panel, m_panelBrush.get());
#ifdef XI_DESKTOP
        // 1.41.3: no heading or badges line; each quest's progress and keys show only on the selected row.
        const bool clean = true;
        const float top = 16.0f;
#else
        const bool clean = false;
        const float top = 92.0f;
        m_d2dContext->DrawRoundedRectangle(panel, m_goldBrush.get(), 2.0f);
        std::wstring title = L"Quests \u00B7 " + PlayerTitleName();
        m_d2dContext->DrawText(title.c_str(), static_cast<UINT32>(title.size()), m_titleFormat.get(),
            D2D1::RectF(x + 24, y + 10, x + pw - 24, y + 56), m_goldBrush.get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
        std::wstring badges = BadgeText(MyBadges());
        if (badges.empty()) badges = L"Badges: none yet";
        m_d2dContext->DrawText(badges.c_str(), static_cast<UINT32>(badges.size()), m_textFormat.get(),
            D2D1::RectF(x + 24, y + 58, x + pw - 24, y + 84), m_goldBrush.get());
#endif

        int found = 0;
        for (bool e : m_quest.emblem) found += e ? 1 : 0;
        for (int i = 0; i < QuestCount; ++i)
        {
            float ry = y + top + i * rowH;
            if (HudHover(D2D1::RectF(x + 14, ry, x + pw - 14, ry + rowH - 6))) m_questSel = i;
            bool sel = i == m_questSel;
            if (sel) m_d2dContext->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(x + 14, ry, x + pw - 14, ry + rowH - 6), 10.0f, 10.0f), m_accentBrush.get(), 2.5f);
            wchar_t status[160] = L"";
            bool complete = false;
            switch (i)
            {
            case QuestEmblems:  complete = m_quest.emblemsDone; swprintf_s(status, L"%d/5 emblems%s", found, complete ? L" \u00B7 Seeker" : L""); break;
            case QuestRiddle:   complete = m_quest.riddleDone;
                if (complete) swprintf_s(status, L"All 3 solved");
                else if (m_quest.riddleStarted) swprintf_s(status, L"Riddle %d of 3", m_quest.riddleStep + 1);
                else swprintf_s(status, L"Not started");
                break;
            case QuestCourier:  complete = m_quest.courierWins > 0;
                if (m_courierCarrying) swprintf_s(status, L"Running: %.0f s left", std::max(0.0f, CourierLimit - m_courierTime));
                else if (complete) swprintf_s(status, L"Best %.1f s", m_quest.courierBest);
                else swprintf_s(status, L"Not delivered yet");
                break;
            case QuestGuardian: complete = m_quest.guardianDone;
                if (complete) swprintf_s(status, L"Won \u00B7 Guardian \u00B7 best %.1f s", m_quest.guardianBest);
                else swprintf_s(status, L"Not won yet (%d tries)", m_quest.guardianTries);
                break;
            case QuestTreasure: complete = m_quest.treasureDone;
                if (complete) swprintf_s(status, L"Chest dug up"); else swprintf_s(status, L"Clue %d/4", m_quest.clueStep);
                break;
            case QuestQuiz:     complete = m_quest.quizDone;
                if (complete) swprintf_s(status, L"Passed \u00B7 Scholar \u00B7 best %d/5", m_quest.quizBest); else swprintf_s(status, L"Best %d/5", m_quest.quizBest);
                break;
            case QuestFishing:  complete = m_quest.fishDone; swprintf_s(status, L"%d/3 fish%s", std::min(m_quest.fishCaught, 3), complete ? L" \u00B7 complete" : L""); break;
            case QuestRelic: case QuestGauntlet: AdvancedPanelStatus(i, status, 160, complete); break;
            default: break;
            }
            std::wstring name = std::wstring(complete ? L"\u2713 " : L"   ") + QuestNames[i] + (m_quest.tracked == i ? L"   (tracking)" : L"");
            m_d2dContext->DrawText(name.c_str(), static_cast<UINT32>(name.size()), m_textFormat.get(),
                D2D1::RectF(x + 30, ry + 6, x + pw * 0.55f, ry + rowH), sel ? m_accentBrush.get() : (complete ? m_goldBrush.get() : m_textBrush.get()));
            if (!clean || sel)
                m_d2dContext->DrawText(status, static_cast<UINT32>(wcslen(status)), m_textFormat.get(),
                    D2D1::RectF(x + pw * 0.55f, ry + 6, x + pw - 30, ry + rowH), m_textBrush.get());
            if (m_questRestartAsk == i)
            {
                const wchar_t* ask = L"Press X again to start this quest over (badges and best times stay).";
                m_d2dContext->DrawText(ask, static_cast<UINT32>(wcslen(ask)), m_textFormat.get(),
                    D2D1::RectF(x + 30, ry + 32, x + pw - 30, ry + rowH), m_lockBrush.get());
            }
        }
        // 1.43: A on the quest you're in leaves its place; Y (F on a keyboard) changes the graphics.
        std::wstring helpText = m_keysOnly ? L"\u2191\u2193 choose   Space: track or leave   E twice: start over   F: graphics "
                                           : L"D-pad: choose   A: track or leave   X twice: start over   Y: graphics ";
        helpText += L"(" + GraphicsSettingText() + L")   " + (m_keysOnly ? L"Q or J: close" : L"B: close");
        const wchar_t* help = helpText.c_str();
        if (clean)
        {
            // The keys show beside the selected quest only (hover), not as a footer.
            help = m_keysOnly ? L"Space: track   E twice: start over   Q: close" : L"A: track   X twice: start over   B: close";
            float ry = y + top + m_questSel * rowH;
            if (m_questRestartAsk != m_questSel)
                m_d2dContext->DrawText(help, static_cast<UINT32>(wcslen(help)), m_textFormat.get(),
                    D2D1::RectF(x + pw * 0.55f, ry + 30, x + pw - 30, ry + rowH), m_accentBrush.get());
        }
        else
            m_d2dContext->DrawText(help, static_cast<UINT32>(wcslen(help)), m_textFormat.get(),
                D2D1::RectF(x + 24, y + ph - 46, x + pw - 24, y + ph - 10), m_accentBrush.get());
    }

    void Renderer::DrawQuiz()
    {
        float w = static_cast<float>(m_width), h = static_cast<float>(m_height);
        float pw = std::min(860.0f, w - 40.0f), ph = 420.0f;
        float x = (w - pw) * 0.5f, y = std::max(10.0f, (h - ph) * 0.5f);
        D2D1_ROUNDED_RECT panel = D2D1::RoundedRect(D2D1::RectF(x, y, x + pw, y + ph), 16.0f, 16.0f);
        m_d2dContext->FillRoundedRectangle(panel, m_panelBrush.get());
        m_d2dContext->DrawRoundedRectangle(panel, m_goldBrush.get(), 2.0f);
        auto text = [&](std::wstring const& s, float ty, float th, IDWriteTextFormat* f, ID2D1Brush* b)
        {
            m_d2dContext->DrawText(s.c_str(), static_cast<UINT32>(s.size()), f, D2D1::RectF(x + 28, ty, x + pw - 28, ty + th), b);
        };
        if (m_quiz.index >= QuizLength)
        {
            bool passed = m_quiz.right >= QuizPass;
            text(L"Lore Quiz", y + 16, 50, m_titleFormat.get(), m_goldBrush.get());
            text(std::to_wstring(m_quiz.right) + L" of 5 right.", y + 90, 50, m_titleFormat.get(), m_textBrush.get());
            text(passed ? L"\u2605 Scholar badge earned!" : L"Four right earns the Scholar badge. Try again any time.", y + 160, 60, m_textFormat.get(), m_goldBrush.get());
            text(m_keysOnly ? L"Space or Q: close" : L"A or B: close", y + ph - 50, 40, m_textFormat.get(), m_accentBrush.get());
            return;
        }
        QuizQ const& qq = QuizBank[m_quiz.order[m_quiz.index]];
        text(L"Lore Quiz \u00B7 question " + std::to_wstring(m_quiz.index + 1) + L" of 5   (" + std::to_wstring(m_quiz.right) + L" right)",
             y + 14, 40, m_textFormat.get(), m_goldBrush.get());
        text(qq.q, y + 52, 90, m_titleFormat.get(), m_textBrush.get());
        for (int i = 0; i < 3; ++i)
        {
            float ry = y + 160 + i * 62.0f;
            if (HudHover(D2D1::RectF(x + 20, ry, x + pw - 20, ry + 54)) && m_quiz.feedback <= 0.0f) m_quiz.choice = i;
            bool sel = i == m_quiz.choice;
            ID2D1Brush* border = sel ? m_accentBrush.get() : m_panelBrush.get();
            if (m_quiz.feedback > 0.0f)
            {
                if (m_quiz.shuffle[i] == 0) border = m_goldBrush.get();
                else if (sel) border = m_lockBrush.get();
            }
            m_d2dContext->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(x + 20, ry, x + pw - 20, ry + 54), 10.0f, 10.0f), border, sel ? 3.0f : 2.0f);
            std::wstring a = std::to_wstring(i + 1) + L".  " + qq.a[m_quiz.shuffle[i]];
            m_d2dContext->DrawText(a.c_str(), static_cast<UINT32>(a.size()), m_textFormat.get(),
                D2D1::RectF(x + 40, ry + 14, x + pw - 40, ry + 54), m_textBrush.get());
        }
        std::wstring foot = m_quiz.feedback > 0.0f ? std::wstring(m_quiz.lastRight ? L"Right!" : L"Not quite: the right answer is marked in gold.")
                          : std::wstring(m_keysOnly ? L"\u2191\u2193 choose   Space or 1-3: answer   Q: stop" : L"D-pad: choose   A: answer   B: stop");
        text(foot, y + ph - 50, 40, m_textFormat.get(), m_quiz.feedback > 0.0f ? (m_quiz.lastRight ? m_goldBrush.get() : m_lockBrush.get()) : m_accentBrush.get());
    }

    void Renderer::DrawFishingHud()
    {
        float w = static_cast<float>(m_width), h = static_cast<float>(m_height);
        float pw = std::min(640.0f, w - 40.0f), ph = 132.0f;
        float x = (w - pw) * 0.5f, y = h * 0.78f - ph * 0.5f;
        D2D1_ROUNDED_RECT panel = D2D1::RoundedRect(D2D1::RectF(x, y, x + pw, y + ph), 14.0f, 14.0f);
        m_d2dContext->FillRoundedRectangle(panel, m_panelBrush.get());
        m_d2dContext->DrawRoundedRectangle(panel, m_goldBrush.get(), 2.0f);
        auto& f = m_fishing;
        const wchar_t* a = m_keysOnly ? L"Space" : L"A";
        std::wstring top;
        switch (f.stage)
        {
        case 0: top = std::wstring(a) + L": cast your line"; break;
        case 1: top = L"Waiting for a bite..."; break;
        case 2: top = std::wstring(L"Bite! Press ") + a + L" now!"; break;
        case 3: top = std::wstring(L"Reel in! Tap ") + a; break;
        default:
        {
            wchar_t b[96];
            swprintf_s(b, L"Caught a %s, %.1f kg!", f.lastFish.c_str(), f.lastWeight);
            top = b;
            break;
        }
        }
        m_d2dContext->DrawText(top.c_str(), static_cast<UINT32>(top.size()), m_titleFormat.get(),
            D2D1::RectF(x + 24, y + 10, x + pw - 24, y + 56), f.stage == 2 || f.stage == 4 ? m_goldBrush.get() : m_textBrush.get());
        if (f.stage == 3)
        {
            D2D1_RECT_F bar = D2D1::RectF(x + 24, y + 62, x + pw - 24, y + 82);
            m_d2dContext->DrawRectangle(bar, m_accentBrush.get(), 1.5f);
            m_d2dContext->FillRectangle(D2D1::RectF(bar.left + 2, bar.top + 2, bar.left + 2 + (bar.right - bar.left - 4) * std::clamp(f.reel, 0.0f, 1.0f), bar.bottom - 2), m_goldBrush.get());
        }
        wchar_t b[160];
        swprintf_s(b, L"Fish caught: %d/3%s   %s: stop fishing", std::min(m_quest.fishCaught, 3), m_quest.fishDone ? L" (complete)" : L"", m_keysOnly ? L"Q" : L"B");
        m_d2dContext->DrawText(b, static_cast<UINT32>(wcslen(b)), m_textFormat.get(), D2D1::RectF(x + 24, y + ph - 40, x + pw - 24, y + ph - 8), m_accentBrush.get());
    }

    // ------------------------------------------------------------------ build check: --quest-selftest

    void Renderer::StartQuestSelfTest()
    {
        m_questSelfTest = true;
        m_questSelfTestStep = 0;
        m_questSelfTestTimer = 1.0f;
        m_questSelfTestFail.clear();
        m_advSelfStep = 0;
        XiCrash::Event("Quest self-test: starting.");
    }

    // Plays every quest by itself, a step every quarter second, and logs PASS or what failed.
    void Renderer::QuestSelfTestStep(float dt)
    {
        if ((m_questSelfTestTimer -= dt) > 0.0f) return;
        m_questSelfTestTimer = 0.2f;
        auto check = [&](bool ok, const wchar_t* what) { if (!ok) { m_questSelfTestFail += what; m_questSelfTestFail += L"; "; } };
        auto go = [&](XMFLOAT3 p) { m_playerPos = p; m_velY = 0.0f; };
        int& s = m_questSelfTestStep;
        if (m_guardian.active) m_guardian.hurt = 99.0f;   // the self-test doesn't dodge
        switch (s)
        {
        case 0:
            if (m_profileSetup) CloseProfileSetup();
            if (m_gamebar) CloseGamebar();
            // Guests play as XiRo (Xi, Dec 27): no Muse name means XiRo, and the jaguar is Destiny's alone.
            if (!IsDestiny(m_profileName))
                check(!JaguarBody() && EffectiveAvatar() != L"jaguar", L"a guest or other player loaded as Destiny's jaguar");
            if (m_profileName.empty()) check(QuestPlayerKey() == L"XiRo" && EffectiveAvatar() == L"xiro", L"a guest isn't XiRo");
            {
                // A new name typed on this machine never inherits the last player's avatar; Destiny still gets hers.
                OpenProfileSetup();
                m_profileTyped = L"Guest Tester";
                ProfileNameDone();
                bool guestJaguar = !m_profileChoices.empty() && m_profileChoices[static_cast<size_t>(m_profileChoice)] == L"jaguar";
                check(!guestJaguar, L"a new name was offered Destiny's jaguar");
                bool destinyQueued = false;
                for (auto const& q : m_queue) if (IsDestiny(q.name) && q.avatar == L"jaguar") destinyQueued = true;
                OpenProfileSetup();
                m_profileTyped = L"Destiny";
                ProfileNameDone();
                if (destinyQueued)
                    check(!m_profileChoices.empty() && m_profileChoices[static_cast<size_t>(m_profileChoice)] == L"jaguar", L"Destiny wasn't offered her jaguar");
                CloseProfileSetup();
            }
            m_quest = QuestProgress{};
            m_courierCarrying = false;
            m_flying = true; m_grounded = false;
            ++s; break;
        case 1: case 2: case 3: case 4: case 5:
            go(XMFLOAT3(EmblemSpots[s - 1].x, EmblemSpots[s - 1].y - 0.9f, EmblemSpots[s - 1].z));
            ++s; break;
        case 6:
            check(m_quest.emblemsDone, L"emblem hunt");
            m_flying = false; m_grounded = true;
            go(Spots[SpotPost].pos); QuestInteract();
            check(m_quest.riddleStarted, L"riddle post");
            ++s; break;
        case 7: go(Spots[SpotWreck].pos); QuestInteract(); check(m_quest.riddleStep == 0, L"riddle wrong answer"); ++s; break;
        case 8: go(Spots[SpotFerry].pos); QuestInteract(); check(m_quest.riddleStep == 1, L"riddle 1"); ++s; break;
        case 9: go(Spots[SpotPylon].pos); QuestInteract(); check(m_quest.riddleStep == 2, L"riddle 2"); ++s; break;
        case 10: go(Spots[SpotPeak].pos); QuestInteract(); check(m_quest.riddleDone, L"riddle 3"); ++s; break;
        case 11: go(Spots[SpotPackage].pos); QuestInteract(); check(m_courierCarrying, L"courier pickup"); ++s; break;
        case 12: go(Spots[SpotPad].pos); ++s; break;
        case 13:
            check(!m_courierCarrying && m_quest.courierWins == 1 && m_quest.courierBest > 0.0f, L"courier delivery");
            go(Spots[SpotGuardian].pos); QuestInteract();
            check(m_guardian.active, L"guardian start");
            ++s; break;
        case 14:
            // Strike the lit zone until the trial is won (or give up after a while).
            if (m_guardian.active && m_guardian.time < 30.0f)
            {
                if (m_action[ActRightArm] < 0.0f)
                {
                    XMFLOAT3 zp = GuardianZonePos(m_guardian.zone);
                    float ox = zp.x - GuardianCentre.x, oz = zp.z - GuardianCentre.z;
                    go(XMFLOAT3(zp.x + ox * 0.8f, 0.0f, zp.z + oz * 0.8f));
                    StartAction(ActRightArm, L"Strike");
                }
                break;
            }
            check(m_quest.guardianDone, L"guardian trial");
            ++s; break;
        case 15: case 16: case 17: case 18:
            go(Spots[SpotClue1 + (s - 15)].pos); QuestInteract();
            check(m_quest.clueStep == s - 14, L"treasure clue");
            ++s; break;
        case 19: go(Spots[SpotTreasure].pos); QuestInteract(); check(m_quest.treasureDone, L"treasure dig"); ++s; break;
        case 20: go(Spots[SpotKiosk].pos); QuestInteract(); check(m_quiz.open, L"quiz open"); ++s; break;
        case 21:
            if (m_quiz.open && m_quiz.index < QuizLength)
            {
                if (m_quiz.feedback <= 0.0f)
                {
                    int right = 0;
                    for (int i = 0; i < 3; ++i) if (m_quiz.shuffle[i] == 0) right = i;
                    QuizAnswer(right);
                    m_quiz.feedback = 0.01f;
                }
                break;
            }
            check(m_quest.quizDone && m_quest.quizBest == QuizLength, L"lore quiz");
            CloseQuiz();
            ++s; break;
        case 22: go(Spots[SpotDock].pos); QuestInteract(); check(m_fishing.open, L"fishing start"); ++s; break;
        case 23:
            if (m_fishing.open && m_quest.fishCaught < FishGoal)
            {
                if (m_fishing.stage == 1) m_fishing.timer = 0.01f;   // a quick bite
                else FishingPress();
                break;
            }
            check(m_quest.fishDone, L"fishing");
            StopFishing();
            ++s; break;
        case 24:
            if (!AdvancedSelfTestStep()) break;   // Relic Hunt and the Guardian Gauntlet
            ++s; break;
        case 25:
        {
            QuestProgress before = m_quest;
            SaveQuests();
            LoadQuests();
            check(m_quest.emblemsDone == before.emblemsDone && m_quest.riddleDone && m_quest.courierWins == before.courierWins &&
                  m_quest.guardianDone && m_quest.treasureDone && m_quest.quizDone && m_quest.fishDone &&
                  m_quest.relicDone && m_quest.relicBest == before.relicBest && m_quest.gauntletDone && m_quest.gauntletBest == before.gauntletBest &&
                  MyBadges() == (BadgeSeeker | BadgeGuardian | BadgeScholar | BadgeRelicMaster | BadgeChampion), L"save and reload");
            check(GetFileAttributesW(QuestFilePath(QuestPlayerKey()).c_str()) != INVALID_FILE_ATTRIBUTES, L"quest file on disk");
            XiCrash::Event("Quest self-test: relic score %d, gauntlet score %d.", m_quest.relicBest, m_quest.gauntletBest);
            if (m_questSelfTestFail.empty())
                XiCrash::Event("Quest self-test: PASS (9 quests played, saved and reloaded; %s player, plays as %s).",
                    m_profileName.empty() ? "XiRo fallback" : "Muse", JaguarBody() ? "Destiny's jaguar" : EffectiveAvatar() == L"xiro" ? "XiRo" : "their own picture avatar");
            else
                XiCrash::EventW(L"Quest self-test: FAIL (%s).", m_questSelfTestFail.c_str());
            go(XMFLOAT3(0.0f, 0.0f, 8.0f));
            m_yaw = m_bodyYaw = 0.0f;
            m_quest.tracked = QuestEmblems;
            OpenQuestPanel();
            m_questSelfTest = false;
            ++s; break;
        }
        default: m_questSelfTest = false; break;
        }
    }
}

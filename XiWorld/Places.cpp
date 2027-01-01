// © 2026 King Ximan. All rights reserved.
// XiWorld 1.43 - places (Xi, Dec 29): quests open into their own updated-graphics
// environments, separate from the landing world, which stays the hologram matrix digital world.
//
//   Lantern Riddle  Victoria Harbour at dusk: the sea, a city skyline of lit towers across the water, a stone pier
//   Fishing         a lake in the forest at sunset: pines, hills, real rippling water
//   Guardian Trial,
//   Gauntlet        a stone colosseum in bright afternoon: sand floor, arched walls, banners
//   Relic Hunt      temple ruins in late light: broken columns, mossy walls, torches
//   Emblem Hunt,
//   Treasure Trail  a park island at midday: grass, trees, the sea all round
//   Courier Run     city streets in the morning: asphalt, buildings with windows, street lights
//   Lore Quiz       a library hall: bookshelves, warm lamps, a wooden floor
//   (The PC game has no builder; its theatre is its own place, TheatreWorld.cpp. The lab is kept for the Quest/VR
//    versions in the private repo.)
//
// A place keeps the quest's own layout (the same spots, so every clue still makes sense) but draws it with real
// materials (wood, gold, stone, water, grass...) and its own sky and light. Starting a quest fades into its place;
// finishing it, or leaving it (Y in the quest list on the tracked quest), fades back to where you were.
//
// Graphics quality (Y in the quest list, saved in graphics.txt): Auto, High, Low or Classic. Auto picks Low on
// weak graphics (Intel UHD 600 class, the software renderer, or under 6 GB of memory: Xi's Celeron laptop) and High
// elsewhere and on the Xbox. Low keeps every place and material but uses fewer noise layers and lighter scenery.
// Classic turns places off (everything stays in the landing world, as in 1.41).
//
// Build check: --places-gallery visits every place and logs "Places gallery: <name>" so the PC workflow can take
// a picture of each, then the animals (Perro, the jaguar, the range animals) walking, trotting and galloping.
#include "pch.h"
#include "Renderer.h"
#include <dxgi.h>

using namespace DirectX;

namespace
{
    enum PlaceId { PWorld = 0, PHarbour, PLake, PColosseum, PRuins, PIsland, PStreets, PLibrary, PLab, PTheatre, PCount };
    const wchar_t* PlaceNames[PCount] = { L"the landing world", L"Victoria Harbour", L"the forest lake", L"the colosseum", L"the temple ruins",
                                          L"the island", L"the city streets", L"the library", L"the lab", L"the theatre" };
    const char* PlaceKeys[PCount] = { "world", "harbour", "lake", "colosseum", "ruins", "island", "streets", "library", "lab", "theatre" };

    // Materials (PixelShader.hlsl MaterialSurface).
    enum Mat { MNone = 0, MWood, MGold, MSteel, MStone, MWater, MLantern, MPaint, MGrass, MCloth, MGlow, MArmour, MParchment, MSand, MLabFloor, MCarpet, MBrass };

    constexpr float PModeSolid = 0.0f;

    // A fixed pseudo-random number in [0, 1) for item k, so scenery is the same every frame.
    float H(int k, int salt)
    {
        uint32_t x = static_cast<uint32_t>(k) * 747796405u + static_cast<uint32_t>(salt) * 2891336453u + 777u;
        x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; x ^= x >> 16;
        return static_cast<float>(x & 0xFFFFFF) / 16777216.0f;
    }

    const XMFLOAT3 Lake(-36.0f, 0.0f, 36.0f);
    const XMFLOAT3 Bay(36.0f, 0.0f, 28.0f);
    const XMFLOAT3 Arena(36.0f, 0.0f, 47.0f);
    const XMFLOAT3 Vault(-24.0f, 0.0f, -42.0f);
    const XMFLOAT3 Kiosk(3.5f, 0.0f, 11.5f);
}

namespace XiWorld
{
    // ------------------------------------------------------------------ graphics quality

    void Renderer::DetectGraphics()
    {
        bool weak = false;
        std::wstring why = L"Xbox";
#ifdef XI_DESKTOP
        why.clear();
        if (m_softwareGpu) { weak = true; why = L"software renderer"; }
        if (m_featureLevel < D3D_FEATURE_LEVEL_11_0) { weak = true; why = L"older graphics"; }
        try
        {
            auto dxgiDevice = m_device.as<IDXGIDevice>();
            winrt::com_ptr<IDXGIAdapter> adapter;
            DXGI_ADAPTER_DESC desc{};
            if (SUCCEEDED(dxgiDevice->GetAdapter(adapter.put())) && SUCCEEDED(adapter->GetDesc(&desc)))
            {
                std::wstring name = desc.Description;
                // Intel UHD 600/605/610 and older HD Graphics (Celeron and Pentium laptops), and the Basic Render Driver.
                if (name.find(L"UHD Graphics 6") != std::wstring::npos || name.find(L"HD Graphics") == 0 ||
                    name.find(L"Intel(R) HD Graphics") != std::wstring::npos || name.find(L"Basic Render") != std::wstring::npos)
                { weak = true; why = L"integrated graphics"; }
            }
        }
        catch (...) {}
        MEMORYSTATUSEX mem{ sizeof(mem) };
        if (GlobalMemoryStatusEx(&mem) && mem.ullTotalPhys < 6ull * 1024 * 1024 * 1024) { weak = true; if (why.empty()) why = L"under 6 GB of memory"; }
#endif
        m_gfxAutoLow = weak;
        m_gfxWhy = why.empty() ? std::wstring(L"graphics card") : why;
        m_gfxHigh = m_gfxSetting == 1 || (m_gfxSetting == 0 && !weak);
        XiCrash::EventW(L"Graphics: %s (auto picks %s: %s).", GraphicsSettingText().c_str(), weak ? L"Low" : L"High", m_gfxWhy.c_str());
    }

    void Renderer::LoadGraphicsSetting()
    {
        m_gfxSetting = 0;
        FILE* f = nullptr;
        if (_wfopen_s(&f, (std::wstring(LocalFolder().c_str()) + L"\\graphics.txt").c_str(), L"rb") == 0 && f)
        {
            char line[128]{};
            while (fgets(line, sizeof(line), f))
            {
                if (strncmp(line, "quality=", 8) != 0) continue;
                const char* v = line + 8;
                if (strncmp(v, "high", 4) == 0) m_gfxSetting = 1;
                else if (strncmp(v, "low", 3) == 0) m_gfxSetting = 2;
                else if (strncmp(v, "classic", 7) == 0) m_gfxSetting = 3;
            }
            fclose(f);
        }
        DetectGraphics();
    }

    void Renderer::SaveGraphicsSetting()
    {
        static const char* names[4] = { "auto", "high", "low", "classic" };
        FILE* f = nullptr;
        if (_wfopen_s(&f, (std::wstring(LocalFolder().c_str()) + L"\\graphics.txt").c_str(), L"wb") == 0 && f)
        {
            fprintf(f, "# XiWorld graphics: auto, high, low or classic (classic = no quest places)\nquality=%s\n", names[m_gfxSetting & 3]);
            fclose(f);
        }
    }

    void Renderer::CycleGraphicsSetting()
    {
        m_gfxSetting = (m_gfxSetting + 1) % 4;
        m_gfxHigh = m_gfxSetting == 1 || (m_gfxSetting == 0 && !m_gfxAutoLow);
        SaveGraphicsSetting();
        XiCrash::EventW(L"Graphics: %s.", GraphicsSettingText().c_str());
        QuestToast(L"Graphics: " + GraphicsSettingText(), 2.5f);
    }

    std::wstring Renderer::GraphicsSettingText() const
    {
        switch (m_gfxSetting)
        {
        case 1: return L"High";
        case 2: return L"Low";
        case 3: return L"Classic (no places)";
        default: return m_gfxAutoLow ? L"Auto (Low)" : L"Auto (High)";
        }
    }

    // ------------------------------------------------------------------ which place

    int Renderer::QuestPlace(int quest)
    {
        switch (quest)
        {
        case QuestEmblems: case QuestTreasure: return PIsland;
        case QuestRiddle:   return PHarbour;
        case QuestCourier:  return PStreets;
        case QuestGuardian: case QuestGauntlet: return PColosseum;
        case QuestQuiz:     return PLibrary;
        case QuestFishing:  return PLake;
        case QuestRelic:    return PRuins;
        default: return PWorld;
        }
    }

    // The quest being played right now, if any (-1 none).
    int Renderer::PlayingQuest() const
    {
        if (m_quiz.open) return QuestQuiz;
        if (m_fishing.open) return QuestFishing;
        if (m_guardian.active) return QuestGuardian;
        if (m_gauntlet.active) return QuestGauntlet;
        if (m_relicPuzzle.open) return QuestRelic;
        if (m_courierCarrying) return QuestCourier;
        int t = m_quest.tracked;
        if (t == QuestRelic && m_quest.relicStarted && (!m_quest.relicDone || m_vaultOpen < 1.0f)) return QuestRelic;
        if (t == QuestRiddle && m_quest.riddleStarted && !m_quest.riddleDone) return QuestRiddle;
        if (t == QuestTreasure && (m_quest.clueStep > 0 || m_quest.treasureDone) && (!m_quest.treasureDone || m_chestRise < 1.0f)) return QuestTreasure;
        if (t == QuestEmblems && !m_quest.emblemsDone) return QuestEmblems;
        return -1;
    }

    int Renderer::WantedPlace() const
    {
        if (m_galleryPlace >= 0) return m_galleryPlace;
        if (m_gfxSetting == 3 || m_theater.IsOpen()) return PWorld;   // the theatre is its own place (TheatreWorld.cpp)
        int q = PlayingQuest();
        return q >= 0 ? QuestPlace(q) : PWorld;
    }

    void Renderer::UpdatePlaces(float dt)
    {
        int want = WantedPlace();
        if (want != m_place)
        {
            // Fade out, switch, fade back in.
            m_placeFade = std::min(1.0f, m_placeFade + dt * 3.5f);
            if (m_placeFade >= 1.0f || m_galleryPlace >= 0)
            {
                if (want != PWorld) XiCrash::Event("Places: into %s.", PlaceKeys[want]);
                else XiCrash::Event("Places: back to the landing world.");
                m_place = want;
                if (want != PWorld && m_galleryPlace < 0) QuestToast(std::wstring(L"Welcome to ") + PlaceNames[want], 2.5f);
            }
        }
        else m_placeFade = std::max(0.0f, m_placeFade - dt * 2.5f);
        if (m_galleryPlace >= 0 || m_galleryStep >= 0) PlacesGalleryStep(dt);
    }

    // Leave the quest's place now (Y on the tracked quest in the quest list): the quest is kept, just not tracked.
    void Renderer::LeaveQuestPlace()
    {
        if (m_courierCarrying) CancelCourier();
        m_quest.tracked = -1;
        SaveQuests();
        QuestToast(L"Back to the landing world. Your quest progress is kept.", 3.0f);
    }

    // ------------------------------------------------------------------ materials

    float Renderer::MatForColour(XMFLOAT3 c, float emissive)
    {
        if (emissive >= 0.75f) return static_cast<float>(MGlow);
        float mx = std::max(c.x, std::max(c.y, c.z)), mn = std::min(c.x, std::min(c.y, c.z));
        float sat = mx > 1e-3f ? (mx - mn) / mx : 0.0f;
        if (c.x > 0.8f && c.y > 0.45f && c.y < 0.9f && c.z < 0.45f) return static_cast<float>(MGold);
        if (c.x > c.y && c.y > c.z && c.x < 0.8f && sat > 0.35f && mx > 0.2f) return static_cast<float>(MWood);
        if (sat < 0.3f) return static_cast<float>(mx > 0.45f ? MSteel : MArmour);
        if (c.z > 0.9f && c.x < 0.25f && c.y > 0.3f && c.y < 0.6f) return static_cast<float>(MWater);
        if (c.y > 0.8f && c.x < 0.45f && c.z < 0.6f) return static_cast<float>(MGrass);
        return static_cast<float>(MPaint);
    }

    // ------------------------------------------------------------------ drawing a quest's place

    void Renderer::DrawPlace(float eye)
    {
        (void)eye;
        m_drawPlace = m_place;
        m_richDraw = true;
        bool collect = m_colCapture;   // 1.43.3: the place's scenery is solid too (Collision.cpp)
        m_colCapture = false;
        DrawSky();
        m_colCapture = collect;
        DrawPlaceScenery(m_place);

        // The quest's own layout: everything that stands in the landing world, drawn solid with real materials
        // (the hologram look stays in the landing world).
        for (int i = 0; i < static_cast<int>(m_objects.size()); ++i)
        {
            m_colCapture = collect && !m_objects[i].held && m_objects[i].kind != ObjectKind::Fruit;
            DrawObject(i);
        }
        m_colCapture = collect;
        DrawQuestWorld(false);
        DrawQuestWorld(true);
        m_colCapture = false;
        DrawStars();
        m_richDraw = false;
        if (m_thirdPerson) { DrawRobot(); DrawThrusters(); }
        else if (!AnimalBody() && !PictureBody()) DrawFirstPersonLimbs();
        DrawQuestSparks();
        m_colCapture = collect;
        m_drawPlace = 0;
        m_drawMat = 0.0f;
    }

    void Renderer::DrawPlaceScenery(int place)
    {
        ID3D11ShaderResourceView* white = m_whiteTexture.get();
        bool high = m_gfxHigh;
        auto mesh = [&](MeshKind k, XMMATRIX w, XMFLOAT3 c, float mat, float glow = 0.0f)
        {
            m_drawMat = mat;
            ID3D11Buffer* vb = m_cubeVB.get(); ID3D11Buffer* ib = m_cubeIB.get(); UINT n = m_cubeIndexCount;
            if (k == MeshKind::Sphere)   { vb = m_sphereVB.get(); ib = m_sphereIB.get(); n = m_sphereIndexCount; }
            if (k == MeshKind::Cylinder) { vb = m_cylVB.get();    ib = m_cylIB.get();    n = m_cylIndexCount; }
            DrawMesh(vb, ib, DXGI_FORMAT_R16_UINT, 0, n, w, c, glow, PModeSolid, white);
            m_drawMat = 0.0f;
        };
        auto box = [&](XMFLOAT3 p, XMFLOAT3 s, XMFLOAT3 c, float mat, float yaw = 0.0f, float glow = 0.0f)
        { mesh(MeshKind::Cube, XMMatrixScaling(s.x, s.y, s.z) * XMMatrixRotationY(yaw) * XMMatrixTranslation(p.x, p.y, p.z), c, mat, glow); };
        auto ball = [&](XMFLOAT3 p, XMFLOAT3 s, XMFLOAT3 c, float mat, float glow = 0.0f)
        { mesh(MeshKind::Sphere, XMMatrixScaling(s.x, s.y, s.z) * XMMatrixTranslation(p.x, p.y, p.z), c, mat, glow); };
        auto cyl = [&](XMFLOAT3 p, XMFLOAT3 s, XMFLOAT3 c, float mat, float glow = 0.0f)
        { mesh(MeshKind::Cylinder, XMMatrixScaling(s.x, s.y, s.z) * XMMatrixTranslation(p.x, p.y, p.z), c, mat, glow); };
        auto ground = [&](XMFLOAT3 c, float mat, float size = 260.0f) { box(XMFLOAT3(0, -0.5f, 0), XMFLOAT3(size, 1.0f, size), c, static_cast<float>(mat)); };
        auto tree = [&](XMFLOAT3 p, float s, bool pine)
        {
            cyl(XMFLOAT3(p.x, p.y + 1.2f * s, p.z), XMFLOAT3(0.35f * s, 2.4f * s, 0.35f * s), XMFLOAT3(0.35f, 0.24f, 0.14f), MWood);
            if (pine)
                for (int k = 0; k < 3; ++k)
                    mesh(MeshKind::Sphere, XMMatrixScaling((2.4f - 0.6f * k) * s, (1.6f) * s, (2.4f - 0.6f * k) * s) * XMMatrixTranslation(p.x, p.y + (2.6f + 1.2f * k) * s, p.z),
                         XMFLOAT3(0.06f, 0.20f - 0.02f * k, 0.08f), MCloth);
            else
            {
                ball(XMFLOAT3(p.x, p.y + 3.2f * s, p.z), XMFLOAT3(3.0f * s, 2.6f * s, 3.0f * s), XMFLOAT3(0.12f, 0.30f, 0.08f), MCloth);
                if (high) ball(XMFLOAT3(p.x + 0.9f * s, p.y + 3.9f * s, p.z - 0.4f * s), XMFLOAT3(2.0f * s, 1.8f * s, 2.0f * s), XMFLOAT3(0.16f, 0.36f, 0.10f), MCloth);
            }
        };
        auto ring = [&](int count, float rMin, float rMax, int salt, auto&& fn)
        {
            for (int k = 0; k < count; ++k)
            {
                float a = H(k, salt) * XM_2PI, r = rMin + (rMax - rMin) * H(k, salt + 1);
                fn(k, XMFLOAT3(std::sin(a) * r, 0.0f, std::cos(a) * r), a);
            }
        };
        int lots = high ? 1 : 0;

        switch (place)
        {
        case PHarbour:
        {
            // A stone waterfront where you walk; the harbour to the west and all round beyond it; towers across the water.
            box(XMFLOAT3(0, -0.5f, 0), XMFLOAT3(124.0f, 1.0f, 124.0f), XMFLOAT3(0.42f, 0.40f, 0.38f), MStone);
            box(XMFLOAT3(0, -0.6f, 0), XMFLOAT3(400.0f, 1.0f, 400.0f), XMFLOAT3(0.1f, 0.4f, 0.6f), MWater);
            box(XMFLOAT3(-40.0f, 0.02f, 6.0f), XMFLOAT3(20.0f, 0.04f, 14.0f), XMFLOAT3(0.1f, 0.4f, 0.6f), MWater);   // the ferry's berth
            for (int k = 0; k < 40 + 30 * lots; ++k)
            {
                float a = -XM_PIDIV2 - 1.2f + 2.4f * H(k, 3);
                float r = 120.0f + 40.0f * H(k, 4);
                float h = 18.0f + 70.0f * H(k, 5) * H(k, 6);
                float w = 8.0f + 10.0f * H(k, 7);
                XMFLOAT3 p(std::sin(a) * r, h * 0.5f, std::cos(a) * r);
                box(p, XMFLOAT3(w, h, w), XMFLOAT3(0.12f, 0.14f, 0.18f), MSteel, a);
                // Lit windows: a few warm bands on the side facing the harbour.
                for (int b = 0; b < (high ? 6 : 3); ++b)
                {
                    float y = 4.0f + (h - 6.0f) * H(k * 7 + b, 8);
                    box(XMFLOAT3(p.x * 0.985f, y, p.z * 0.985f), XMFLOAT3(w * 0.8f, 0.5f, w * 0.8f), XMFLOAT3(1.0f, 0.78f, 0.45f), MGlow, a, 1.2f);
                }
            }
            // Railings and lamp posts along the waterfront edge.
            for (int k = 0; k < 16; ++k)
            {
                XMFLOAT3 p(-62.0f, 0.0f, -60.0f + k * 8.0f);
                cyl(XMFLOAT3(p.x, 2.0f, p.z), XMFLOAT3(0.15f, 4.0f, 0.15f), XMFLOAT3(0.1f, 0.1f, 0.12f), MSteel);
                ball(XMFLOAT3(p.x, 4.2f, p.z), XMFLOAT3(0.5f, 0.5f, 0.5f), XMFLOAT3(1.0f, 0.8f, 0.5f), MLantern, 1.5f);
            }
            break;
        }
        case PLake:
        {
            ground(XMFLOAT3(0.2f, 0.3f, 0.1f), MGrass);
            cyl(XMFLOAT3(Lake.x, 0.02f, Lake.z), XMFLOAT3(19.0f, 0.04f, 19.0f), XMFLOAT3(0.1f, 0.4f, 0.6f), MWater);   // the lake itself
            ring(36 + 30 * lots, 26.0f, 95.0f, 11, [&](int k, XMFLOAT3 p, float) {
                p.x += Lake.x * 0.3f; p.z += Lake.z * 0.3f;
                if (std::fabs(p.x - Lake.x) < 11.0f && std::fabs(p.z - Lake.z) < 11.0f) return;
                tree(p, 0.9f + 0.8f * H(k, 12), H(k, 13) < 0.7f); });
            for (int k = 0; k < 7; ++k)   // hills on the horizon
            {
                float a = XM_2PI * k / 7.0f + 0.3f;
                ball(XMFLOAT3(std::sin(a) * 150.0f, -8.0f, std::cos(a) * 150.0f), XMFLOAT3(90.0f, 50.0f + 20.0f * H(k, 14), 70.0f), XMFLOAT3(0.12f, 0.2f, 0.12f), MGrass);
            }
            ring(14, 10.0f, 13.0f, 15, [&](int k, XMFLOAT3 p, float) {   // stones round the shore
                ball(XMFLOAT3(Lake.x + p.x, 0.1f, Lake.z + p.z), XMFLOAT3(0.6f + H(k, 16), 0.4f, 0.7f), XMFLOAT3(0.45f, 0.44f, 0.42f), MStone); });
            break;
        }
        case PColosseum:
        {
            ground(XMFLOAT3(0.6f, 0.5f, 0.3f), MSand);
            // The colosseum's wall: two tiers of arches all round, banners on the top tier.
            const float R = 85.0f;
            int arches = high ? 56 : 36;
            for (int k = 0; k < arches; ++k)
            {
                float a = XM_2PI * k / arches;
                XMFLOAT3 p(std::sin(a) * R, 0.0f, std::cos(a) * R);
                for (int tier = 0; tier < 2; ++tier)
                {
                    float y = tier * 9.0f;
                    cyl(XMFLOAT3(p.x, y + 4.0f, p.z), XMFLOAT3(1.6f, 8.0f, 1.6f), XMFLOAT3(0.72f, 0.64f, 0.52f), MStone);
                    box(XMFLOAT3(p.x, y + 8.5f, p.z), XMFLOAT3(2.0f * XM_PI * R / arches, 1.2f, 2.2f), XMFLOAT3(0.7f, 0.62f, 0.5f), MStone, -a);
                }
                if (k % 4 == 0)
                    box(XMFLOAT3(p.x * 0.99f, 14.0f, p.z * 0.99f), XMFLOAT3(2.2f, 5.0f, 0.1f), k % 8 ? XMFLOAT3(0.6f, 0.08f, 0.06f) : XMFLOAT3(0.75f, 0.55f, 0.1f), MCloth, -a);
            }
            // Stone floors under the guardian bay and the arena; torches round their edges.
            cyl(XMFLOAT3(Bay.x, 0.03f, Bay.z), XMFLOAT3(15.0f, 0.06f, 15.0f), XMFLOAT3(0.55f, 0.52f, 0.48f), MStone);
            cyl(XMFLOAT3(Arena.x, 0.03f, Arena.z), XMFLOAT3(19.0f, 0.06f, 19.0f), XMFLOAT3(0.5f, 0.47f, 0.44f), MStone);
            for (int k = 0; k < 8; ++k)
            {
                float a = XM_2PI * k / 8.0f;
                for (XMFLOAT3 c : { Bay, Arena })
                {
                    float r = c.z == Bay.z ? 8.2f : 10.2f;
                    XMFLOAT3 p(c.x + std::sin(a) * r, 0.0f, c.z + std::cos(a) * r);
                    cyl(XMFLOAT3(p.x, 1.0f, p.z), XMFLOAT3(0.18f, 2.0f, 0.18f), XMFLOAT3(0.3f, 0.25f, 0.2f), MBrass);
                    ball(XMFLOAT3(p.x, 2.2f + 0.05f * std::sin(m_time * 13.0f + k), p.z), XMFLOAT3(0.35f, 0.5f, 0.35f), XMFLOAT3(1.0f, 0.55f, 0.15f), MGlow, 2.0f);
                }
            }
            break;
        }
        case PRuins:
        {
            ground(XMFLOAT3(0.3f, 0.32f, 0.2f), MGrass);
            // A paved temple court around the vault, broken columns, fallen blocks and torches.
            box(XMFLOAT3(Vault.x, 0.02f, Vault.z + 6.0f), XMFLOAT3(22.0f, 0.06f, 24.0f), XMFLOAT3(0.55f, 0.52f, 0.46f), MStone);
            ring(26 + 20 * lots, 12.0f, 70.0f, 21, [&](int k, XMFLOAT3 p, float a) {
                float h = 2.0f + 7.0f * H(k, 22);
                cyl(XMFLOAT3(p.x, h * 0.5f, p.z), XMFLOAT3(1.3f, h, 1.3f), XMFLOAT3(0.62f, 0.58f, 0.5f), MStone);
                if (H(k, 23) < 0.4f) box(XMFLOAT3(p.x + 2.0f, 0.6f, p.z + 1.0f), XMFLOAT3(2.4f, 1.2f, 1.4f), XMFLOAT3(0.55f, 0.52f, 0.45f), MStone, a);
                if (H(k, 24) < 0.25f) tree(XMFLOAT3(p.x + 4.0f, 0.0f, p.z - 3.0f), 1.0f, false); });
            for (int side = -1; side <= 1; side += 2)
                for (int k = 0; k < 3; ++k)
                {
                    XMFLOAT3 p(Vault.x + side * (4.0f + 2.5f * k), 0.0f, Vault.z + 4.0f + 3.0f * k);
                    cyl(XMFLOAT3(p.x, 1.1f, p.z), XMFLOAT3(0.3f, 2.2f, 0.3f), XMFLOAT3(0.4f, 0.35f, 0.3f), MStone);
                    ball(XMFLOAT3(p.x, 2.5f + 0.06f * std::sin(m_time * 11.0f + k * 2.0f + side), p.z), XMFLOAT3(0.4f, 0.6f, 0.4f), XMFLOAT3(1.0f, 0.5f, 0.12f), MGlow, 2.2f);
                }
            break;
        }
        case PIsland:
        {
            // Grass in the middle, a sandy shore, the sea all round, trees and rocks.
            box(XMFLOAT3(0, -0.6f, 0), XMFLOAT3(400.0f, 1.0f, 400.0f), XMFLOAT3(0.1f, 0.4f, 0.6f), MWater);
            cyl(XMFLOAT3(0, -0.51f, 0), XMFLOAT3(180.0f, 1.0f, 180.0f), XMFLOAT3(0.6f, 0.5f, 0.3f), MSand);
            cyl(XMFLOAT3(0, -0.495f, 0), XMFLOAT3(150.0f, 1.0f, 150.0f), XMFLOAT3(0.2f, 0.3f, 0.1f), MGrass);
            ring(30 + 30 * lots, 30.0f, 72.0f, 31, [&](int k, XMFLOAT3 p, float) { tree(p, 0.9f + 0.7f * H(k, 32), H(k, 33) < 0.3f); });
            ring(12, 76.0f, 86.0f, 35, [&](int k, XMFLOAT3 p, float) {
                ball(XMFLOAT3(p.x, 0.3f, p.z), XMFLOAT3(2.0f + 2.0f * H(k, 36), 1.5f, 2.5f), XMFLOAT3(0.42f, 0.4f, 0.38f), MStone); });
            break;
        }
        case PStreets:
        {
            ground(XMFLOAT3(0.12f, 0.12f, 0.13f), MStone);
            // Pavements, a road down the middle with lane marks, blocks of buildings with windows, street lights.
            box(XMFLOAT3(0, 0.01f, 0), XMFLOAT3(10.0f, 0.02f, 130.0f), XMFLOAT3(0.06f, 0.06f, 0.07f), MStone);
            for (int k = 0; k < 26; ++k) box(XMFLOAT3(0, 0.03f, -62.0f + k * 5.0f), XMFLOAT3(0.18f, 0.01f, 2.4f), XMFLOAT3(0.9f, 0.85f, 0.6f), MPaint);
            for (int side = -1; side <= 1; side += 2)
                for (int k = 0; k < 10 + 4 * lots; ++k)
                {
                    float h = 10.0f + 24.0f * H(k + side * 50, 41);
                    float w = 9.0f + 4.0f * H(k + side * 50, 42);
                    XMFLOAT3 p(side * 70.0f, h * 0.5f, -66.0f + k * (132.0f / (10 + 4 * lots)));
                    XMFLOAT3 col = H(k + side * 50, 43) < 0.5f ? XMFLOAT3(0.55f, 0.38f, 0.3f) : XMFLOAT3(0.6f, 0.6f, 0.62f);
                    box(p, XMFLOAT3(w, h, w), col, H(k + side * 50, 44) < 0.5f ? MStone : MPaint);
                    for (int f = 1; f < static_cast<int>(h / 3.2f); ++f)
                        box(XMFLOAT3(p.x - side * (w * 0.5f + 0.02f), f * 3.2f, p.z), XMFLOAT3(0.04f, 1.2f, w * 0.8f), XMFLOAT3(0.6f, 0.75f, 0.9f), MGlow, 0.0f, 0.2f);
                }
            for (int k = 0; k < 12; ++k)
                for (int side = -1; side <= 1; side += 2)
                {
                    XMFLOAT3 p(side * 7.0f, 0.0f, -60.0f + k * 11.0f);
                    cyl(XMFLOAT3(p.x, 2.5f, p.z), XMFLOAT3(0.14f, 5.0f, 0.14f), XMFLOAT3(0.15f, 0.16f, 0.18f), MSteel);
                    box(XMFLOAT3(p.x - side * 0.6f, 5.0f, p.z), XMFLOAT3(1.2f, 0.12f, 0.35f), XMFLOAT3(0.9f, 0.9f, 0.8f), MGlow, 0.0f, 0.5f);
                }
            break;
        }
        case PLibrary:
        {
            // A library hall round the quiz kiosk: a wooden floor, shelves of books on every wall, warm lamps.
            XMFLOAT3 c = Kiosk;
            box(XMFLOAT3(c.x, -0.5f, c.z), XMFLOAT3(40.0f, 1.0f, 40.0f), XMFLOAT3(0.45f, 0.28f, 0.16f), MWood);
            box(XMFLOAT3(c.x, 9.5f, c.z), XMFLOAT3(40.0f, 1.0f, 40.0f), XMFLOAT3(0.3f, 0.2f, 0.12f), MWood);
            cyl(XMFLOAT3(c.x, 0.01f, c.z), XMFLOAT3(9.0f, 0.02f, 9.0f), XMFLOAT3(0.45f, 0.08f, 0.08f), MCarpet);
            for (int wall = 0; wall < 4; ++wall)
            {
                float yaw = XM_PIDIV2 * wall;
                float sx = std::sin(yaw), cz = std::cos(yaw);
                XMFLOAT3 wc(c.x + sx * 19.5f, 4.5f, c.z + cz * 19.5f);
                box(wc, XMFLOAT3(40.0f, 9.0f, 1.0f), XMFLOAT3(0.35f, 0.24f, 0.15f), MWood, yaw);
                // Shelves: rows of books in mixed colours.
                for (int row = 0; row < 5; ++row)
                    for (int b = 0; b < (high ? 24 : 12); ++b)
                    {
                        float u = -17.0f + 34.0f * (b + 0.5f) / (high ? 24 : 12);
                        float y = 0.8f + row * 1.6f;
                        XMFLOAT3 bp(wc.x - sx * 0.6f + cz * u, y, wc.z - cz * 0.6f - sx * u);
                        float k = H(wall * 1000 + row * 50 + b, 51);
                        XMFLOAT3 col = k < 0.25f ? XMFLOAT3(0.5f, 0.1f, 0.08f) : k < 0.5f ? XMFLOAT3(0.1f, 0.2f, 0.4f) : k < 0.75f ? XMFLOAT3(0.12f, 0.3f, 0.15f) : XMFLOAT3(0.6f, 0.5f, 0.3f);
                        box(bp, XMFLOAT3(34.0f / (high ? 24 : 12) * 0.92f, 1.1f, 0.5f), col, MCloth, yaw);
                    }
            }
            for (int k = 0; k < 4; ++k)
            {
                float a = XM_PIDIV2 * k + XM_PIDIV4;
                XMFLOAT3 p(c.x + std::sin(a) * 9.0f, 0.0f, c.z + std::cos(a) * 9.0f);
                cyl(XMFLOAT3(p.x, 0.8f, p.z), XMFLOAT3(0.12f, 1.6f, 0.12f), XMFLOAT3(0.7f, 0.55f, 0.3f), MBrass);
                ball(XMFLOAT3(p.x, 1.75f, p.z), XMFLOAT3(0.5f, 0.4f, 0.5f), XMFLOAT3(1.0f, 0.8f, 0.5f), MLantern, 1.6f);
            }
            break;
        }
        default:
            break;
        }
    }

    // ------------------------------------------------------------------ fade between places

    void Renderer::DrawPlaceFade()
    {
        if (m_placeFade <= 0.001f || !m_d2dContext) return;
        winrt::com_ptr<ID2D1SolidColorBrush> brush;
        if (FAILED(m_d2dContext->CreateSolidColorBrush(D2D1::ColorF(0.0f, 0.0f, 0.0f, std::min(1.0f, m_placeFade)), brush.put()))) return;
        m_d2dContext->SetTransform(D2D1::Matrix3x2F::Identity());
        m_d2dContext->FillRectangle(D2D1::RectF(0.0f, 0.0f, static_cast<float>(m_width), static_cast<float>(m_height)), brush.get());
    }

    // ------------------------------------------------------------------ sparkles

    void Renderer::QuestBurst(XMFLOAT3 at, XMFLOAT3 colour, int count, float speed)
    {
        int cap = m_gfxHigh ? 120 : 40;
        if (!m_gfxHigh) count = std::max(4, count / 2);
        for (int k = 0; k < count && static_cast<int>(m_sparks.size()) < cap; ++k)
        {
            float a = Random01() * XM_2PI, up = 0.3f + Random01();
            float s = speed * (0.4f + 0.6f * Random01());
            QuestSpark sp;
            sp.pos = at;
            sp.vel = XMFLOAT3(std::sin(a) * s, up * s, std::cos(a) * s);
            sp.colour = colour;
            sp.life = sp.max = 0.6f + 0.6f * Random01();
            m_sparks.push_back(sp);
        }
    }

    void Renderer::UpdateQuestSparks(float dt)
    {
        for (auto& s : m_sparks)
        {
            s.vel.y -= 6.0f * dt;
            s.pos.x += s.vel.x * dt; s.pos.y += s.vel.y * dt; s.pos.z += s.vel.z * dt;
            if (s.pos.y < 0.02f) { s.pos.y = 0.02f; s.vel.y *= -0.3f; s.vel.x *= 0.6f; s.vel.z *= 0.6f; }
            s.life -= dt;
        }
        m_sparks.erase(std::remove_if(m_sparks.begin(), m_sparks.end(), [](QuestSpark const& s) { return s.life <= 0.0f; }), m_sparks.end());
    }

    void Renderer::DrawQuestSparks()
    {
        ID3D11ShaderResourceView* white = m_whiteTexture.get();
        for (auto const& s : m_sparks)
        {
            float k = s.life / s.max;
            float size = 0.03f + 0.05f * k;
            DrawMesh(m_sphereVB.get(), m_sphereIB.get(), DXGI_FORMAT_R16_UINT, 0, m_sphereIndexCount,
                     XMMatrixScaling(size, size, size) * XMMatrixTranslation(s.pos.x, s.pos.y, s.pos.z), s.colour, 2.5f * k, PModeSolid, white);
        }
    }

    // ------------------------------------------------------------------ build check: --places-gallery

    namespace
    {
        struct GalleryShot { const char* name; int place; XMFLOAT3 stand; XMFLOAT3 look; const wchar_t* avatar; int special; };
        // special: 0 a place, 1 the lab, 2 the theatre, 3 animals walking (landing world), 4 running
        const GalleryShot Shots[] = {
            { "harbour-lantern-riddle", PHarbour,   { -30.0f, 0.0f, 12.0f },  { -40.0f, 1.5f, 6.0f },  nullptr, 0 },
            { "lake-fishing",           PLake,      { -22.0f, 0.0f, 38.0f },  { -36.0f, 0.5f, 36.0f }, nullptr, 0 },
            { "colosseum-guardian",     PColosseum, { 27.0f, 0.0f, 22.0f },   { 36.0f, 1.5f, 28.0f },  nullptr, 0 },
            { "colosseum-gauntlet",     PColosseum, { 26.0f, 0.0f, 47.0f },   { 36.0f, 1.0f, 47.0f },  nullptr, 0 },
            { "ruins-relic-hunt",       PRuins,     { -21.0f, 0.0f, -32.0f }, { -24.0f, 2.0f, -42.0f }, nullptr, 0 },
            { "island-treasure",        PIsland,    { 18.0f, 0.0f, -30.0f },  { 30.0f, 1.0f, -40.0f }, nullptr, 0 },
            { "island-emblems",         PIsland,    { 4.0f, 0.0f, -14.0f },   { 0.0f, 2.0f, -26.0f },  nullptr, 0 },
            { "streets-courier",        PStreets,   { 0.0f, 0.0f, 44.0f },    { 0.0f, 0.5f, 54.0f },   nullptr, 0 },
            { "library-lore-quiz",      PLibrary,   { 3.5f, 0.0f, 17.0f },    { 3.5f, 1.4f, 11.5f },   nullptr, 0 },
            { "perro-walk",             PWorld,     { -4.0f, 0.0f, 24.0f },   { 0.0f, 0.0f, 0.0f },    L"perro", 3 },
            { "perro-run",              PWorld,     { -4.0f, 0.0f, 24.0f },   { 0.0f, 0.0f, 0.0f },    L"perro", 4 },
            { "jaguar-walk",            PWorld,     { -4.0f, 0.0f, 24.0f },   { 0.0f, 0.0f, 0.0f },    L"jaguar", 3 },
            { "jaguar-run",             PWorld,     { -4.0f, 0.0f, 24.0f },   { 0.0f, 0.0f, 0.0f },    L"jaguar", 4 },
            { "island-jaguar",          PIsland,    { 0.0f, 0.0f, 24.0f },    { 0.0f, 0.0f, 0.0f },    L"jaguar", 4 },
        };
        constexpr int ShotCount = static_cast<int>(sizeof(Shots) / sizeof(Shots[0]));
        constexpr float ShotTime = 5.0f;
    }

    void Renderer::StartPlacesGallery()
    {
        XiCrash::Event("Places gallery: starting (%d views).", ShotCount);
        m_galleryStep = 0;
        m_galleryTimer = 0.0f;
        m_gallerySaved = m_quest;
        m_quest.clueStep = 4;            // the X on the island shows
        m_quest.relicStarted = true;     // the relic and the decoys show in the ruins
        m_quest.relicStep = 1;
    }

    void Renderer::PlacesGalleryStep(float dt)
    {
        if (m_galleryStep < 0) return;
        if (m_galleryStep >= ShotCount)
        {
            m_galleryPlace = -1;
            m_galleryStep = -1;
            m_avatarOverride.clear();
            m_quest = m_gallerySaved;    // nothing the gallery did is kept
            XiCrash::Event("Places gallery: PASS (%d views).", ShotCount);
            return;
        }
        GalleryShot const& s = Shots[m_galleryStep];
        if (m_galleryTimer == 0.0f)
        {
            m_avatarOverride = s.avatar ? s.avatar : L"";
            m_galleryPlace = s.place;
            m_thirdPerson = true;
            m_playerPos = s.stand;
            if (s.special == 0)
            {
                float dx = s.look.x - s.stand.x, dz = s.look.z - s.stand.z;
                m_yaw = m_bodyYaw = std::atan2(dx, -dz);
                m_pitch = -0.12f;
                m_camDistance = 5.0f;
            }
            else if (s.special >= 3) { m_camDistance = 3.2f; m_pitch = -0.18f; }
        }
        // Animals: walk or run in a circle; the camera watches from the side.
        if (s.special >= 3)
        {
            float speed = s.special == 4 ? 7.0f : 1.2f;
            float r = 6.0f;
            float a = m_galleryTimer * speed / r;
            m_playerPos = XMFLOAT3(s.stand.x + std::sin(a) * r, 0.0f, s.stand.z - std::cos(a) * r);
            m_bodyYaw = a + XM_PIDIV2;   // moving along the circle
            m_yaw = m_bodyYaw + XM_PIDIV2 * 0.9f;   // looking at its side
        }
        float before = m_galleryTimer;
        m_galleryTimer += dt;
        if (before < 3.0f && m_galleryTimer >= 3.0f) XiCrash::Event("Places gallery: %s", s.name);   // the workflow takes the picture now
        if (m_galleryTimer >= ShotTime) { ++m_galleryStep; m_galleryTimer = 0.0f; }
    }
}

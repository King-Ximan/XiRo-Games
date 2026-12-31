// XiWorld - City builder for the holographic street. Open the city menu with the D-pad left (or say
// "city menu"), walk XiRo where you want something, pick it from the list and press A: buildings
// (skyscrapers, offices, apartments, houses, shops) and everything else on a city street (signs,
// traffic lights, streetlights, benches, bus stops, hydrants, trash cans, mailboxes, parked cars,
// trees, planters, roads, crosswalks, billboards, fountains, parking meters). Each one lands a few
// metres in front of you, facing you. X selects what you placed (nearest first; it glows), LB and
// RB turn it, Y deletes it, D-pad left undoes. Voice works too: "place a house", "select next",
// "delete that", "undo". Menu tap (reset) clears the street back to how it started.
#include "pch.h"
#include "Renderer.h"
#include <cwctype>

using namespace DirectX;
using namespace winrt;
using namespace winrt::Windows::Gaming::Input;

namespace
{
    bool Has(GamepadButtons state, GamepadButtons button) { return (state & button) == button; }

    const XMFLOAT3 Cyan(0.1f, 0.9f, 1.0f);
    const XMFLOAT3 Blue(0.3f, 0.6f, 1.0f);
    const XMFLOAT3 Magenta(1.0f, 0.3f, 0.9f);
    const XMFLOAT3 Green(0.3f, 1.0f, 0.45f);
    const XMFLOAT3 Amber(1.0f, 0.7f, 0.2f);
    const XMFLOAT3 Red(1.0f, 0.25f, 0.2f);
    const XMFLOAT3 Yellow(1.0f, 0.95f, 0.3f);
    const XMFLOAT3 White(0.9f, 0.95f, 1.0f);
    const XMFLOAT3 Steel(0.55f, 0.65f, 0.8f);
    const XMFLOAT3 Asphalt(0.12f, 0.16f, 0.22f);

    struct CityItemDef
    {
        const wchar_t* name;
        const wchar_t* group;
        float footprint;                  // metres from its centre to its outer edge
        std::vector<const wchar_t*> keys; // words that pick it by voice
    };

    std::vector<CityItemDef> const& Catalog()
    {
        static const std::vector<CityItemDef> items =
        {
            { L"Skyscraper",        L"Buildings", 5.0f, { L"skyscraper", L"tower" } },
            { L"Office building",   L"Buildings", 8.0f, { L"office" } },
            { L"Apartment building",L"Buildings", 6.0f, { L"apartment" } },
            { L"House",             L"Buildings", 4.0f, { L"house", L"home" } },
            { L"Shop",              L"Buildings", 4.0f, { L"shop" } },
            { L"Street sign",       L"Street",    0.6f, { L"street sign" } },
            { L"Stop sign",         L"Street",    0.6f, { L"stop sign" } },
            { L"Traffic light",     L"Street",    1.4f, { L"traffic light" } },
            { L"Streetlight",       L"Street",    0.8f, { L"streetlight", L"street light", L"lamp" } },
            { L"Bench",             L"Street",    1.0f, { L"bench" } },
            { L"Bus stop",          L"Street",    1.6f, { L"bus stop" } },
            { L"Fire hydrant",      L"Street",    0.4f, { L"hydrant" } },
            { L"Trash can",         L"Street",    0.4f, { L"trash", L"garbage" } },
            { L"Mailbox",           L"Street",    0.4f, { L"mailbox", L"mail box" } },
            { L"Parking meter",     L"Street",    0.3f, { L"parking meter", L"meter" } },
            { L"Parked car",        L"Street",    2.2f, { L"car" } },
            { L"Tree",              L"Nature",    1.6f, { L"tree" } },
            { L"Planter",           L"Nature",    0.8f, { L"planter", L"bush", L"flower" } },
            { L"Fountain",          L"Nature",    1.8f, { L"fountain" } },
            { L"Road section",      L"Ground",    4.0f, { L"road", L"street" } },
            { L"Crosswalk",         L"Ground",    3.0f, { L"crosswalk", L"cross walk" } },
            { L"Billboard",         L"Signs",     3.2f, { L"billboard", L"sign board" } },
        };
        return items;
    }

    // Shapes making up each item, base on the ground, front facing +z.
    void BuildItem(int type, std::vector<XiWorld::Piece>& out)
    {
        using XiWorld::MeshKind;
        auto add = [&](XMFLOAT3 pos, XMFLOAT3 scale, XMFLOAT3 color, float emissive = 0.0f,
                       MeshKind mesh = MeshKind::Cube, XMFLOAT3 rot = XMFLOAT3(0, 0, 0))
        {
            XiWorld::Piece p;
            p.localPos = pos; p.scale = scale; p.color = color; p.emissive = emissive; p.mesh = mesh; p.localRot = rot;
            out.push_back(p);
        };
        auto pole = [&](float x, float z, float h, float r, XMFLOAT3 c) { add(XMFLOAT3(x, h * 0.5f, z), XMFLOAT3(r, h, r), c, 0.0f, MeshKind::Cylinder); };
        const XMFLOAT3 sideways(0.0f, 0.0f, XM_PIDIV2);   // a cylinder lying along x
        const XMFLOAT3 facing(XM_PIDIV2, 0.0f, 0.0f);     // a cylinder facing +z, like a disc sign

        switch (type)
        {
        case 0:   // skyscraper: glass tower with glowing floor bands and a spire
            add(XMFLOAT3(0, 20.0f, 0), XMFLOAT3(8.0f, 40.0f, 8.0f), Cyan);
            for (int f = 1; f <= 12; ++f) add(XMFLOAT3(0, f * 3.2f, 0), XMFLOAT3(8.1f, 0.15f, 8.1f), White, 0.9f);
            add(XMFLOAT3(0, 40.4f, 0), XMFLOAT3(6.0f, 0.8f, 6.0f), Cyan, 0.3f);
            pole(0, 0, 47.0f, 0.4f, Steel);
            add(XMFLOAT3(0, 47.2f, 0), XMFLOAT3(0.6f, 0.6f, 0.6f), Red, 1.5f, MeshKind::Sphere);
            add(XMFLOAT3(0, 1.6f, 4.05f), XMFLOAT3(3.0f, 3.0f, 0.1f), Yellow, 0.8f);                       // lobby doors
            break;
        case 1:   // office building: wide block, glass entrance, roof sign
            add(XMFLOAT3(0, 9.0f, 0), XMFLOAT3(14.0f, 18.0f, 10.0f), Blue);
            for (int f = 1; f <= 5; ++f) add(XMFLOAT3(0, f * 3.0f, 0), XMFLOAT3(14.1f, 0.12f, 10.1f), White, 0.8f);
            add(XMFLOAT3(0, 1.6f, 5.2f), XMFLOAT3(4.0f, 3.2f, 0.4f), Cyan, 0.8f);
            add(XMFLOAT3(0, 3.6f, 5.6f), XMFLOAT3(5.0f, 0.2f, 1.2f), Steel);                               // canopy
            add(XMFLOAT3(0, 19.0f, 4.6f), XMFLOAT3(8.0f, 1.6f, 0.2f), Magenta, 1.0f);                      // roof sign
            break;
        case 2:   // apartment building: balconies across the front
            add(XMFLOAT3(0, 7.5f, 0), XMFLOAT3(10.0f, 15.0f, 8.0f), Magenta);
            for (int f = 1; f <= 4; ++f)
            {
                add(XMFLOAT3(0, f * 3.0f, 4.6f), XMFLOAT3(9.6f, 0.15f, 1.2f), Steel);
                add(XMFLOAT3(0, f * 3.0f + 0.5f, 5.15f), XMFLOAT3(9.6f, 0.8f, 0.05f), Cyan, 0.3f);
            }
            add(XMFLOAT3(0, 1.2f, 4.05f), XMFLOAT3(1.6f, 2.4f, 0.1f), Yellow, 0.8f);
            add(XMFLOAT3(0, 15.3f, 0), XMFLOAT3(10.4f, 0.6f, 8.4f), Steel);
            break;
        case 3:   // house: walls, pitched roof, door, lit windows, chimney
            add(XMFLOAT3(0, 1.5f, 0), XMFLOAT3(6.0f, 3.0f, 5.0f), Amber);
            add(XMFLOAT3(0, 3.75f, 1.35f), XMFLOAT3(6.6f, 0.15f, 3.3f), Red, 0.1f, MeshKind::Cube, XMFLOAT3(0.62f, 0, 0));
            add(XMFLOAT3(0, 3.75f, -1.35f), XMFLOAT3(6.6f, 0.15f, 3.3f), Red, 0.1f, MeshKind::Cube, XMFLOAT3(-0.62f, 0, 0));
            add(XMFLOAT3(0, 1.0f, 2.55f), XMFLOAT3(1.0f, 2.0f, 0.1f), Steel);
            add(XMFLOAT3(-1.8f, 1.7f, 2.55f), XMFLOAT3(1.2f, 1.0f, 0.1f), Yellow, 0.9f);
            add(XMFLOAT3(1.8f, 1.7f, 2.55f), XMFLOAT3(1.2f, 1.0f, 0.1f), Yellow, 0.9f);
            add(XMFLOAT3(1.8f, 4.6f, -0.8f), XMFLOAT3(0.6f, 1.4f, 0.6f), Steel);
            break;
        case 4:   // shop: striped awning, big window, sign
            add(XMFLOAT3(0, 1.75f, 0), XMFLOAT3(6.0f, 3.5f, 5.0f), Green);
            add(XMFLOAT3(0, 1.3f, 2.55f), XMFLOAT3(4.2f, 1.8f, 0.1f), Cyan, 0.7f);
            for (int s = 0; s < 4; ++s)
                add(XMFLOAT3(-2.25f + s * 1.5f, 2.75f, 3.1f), XMFLOAT3(1.5f, 0.08f, 1.2f), (s % 2) ? Magenta : White, 0.2f,
                    MeshKind::Cube, XMFLOAT3(-0.35f, 0, 0));
            add(XMFLOAT3(0, 3.95f, 2.55f), XMFLOAT3(4.0f, 0.7f, 0.12f), Yellow, 1.0f);
            break;
        case 5:   // street sign: pole with two crossed name blades
            pole(0, 0, 3.0f, 0.08f, Steel);
            add(XMFLOAT3(0, 2.85f, 0), XMFLOAT3(1.0f, 0.22f, 0.03f), Green, 0.7f);
            add(XMFLOAT3(0, 2.6f, 0), XMFLOAT3(0.03f, 0.22f, 1.0f), Green, 0.7f);
            break;
        case 6:   // stop sign
            pole(0, 0, 2.4f, 0.07f, Steel);
            add(XMFLOAT3(0, 2.45f, 0.05f), XMFLOAT3(0.8f, 0.05f, 0.8f), Red, 1.0f, MeshKind::Cylinder, facing);
            add(XMFLOAT3(0, 2.45f, 0.09f), XMFLOAT3(0.5f, 0.1f, 0.03f), White, 1.0f);
            break;
        case 7:   // traffic light: pole, arm over the road, red / amber / green
            pole(0, 0, 4.6f, 0.16f, Steel);
            add(XMFLOAT3(1.3f, 4.5f, 0), XMFLOAT3(2.6f, 0.1f, 0.1f), Steel);
            add(XMFLOAT3(2.4f, 3.85f, 0), XMFLOAT3(0.4f, 1.15f, 0.35f), Asphalt);
            add(XMFLOAT3(2.4f, 4.2f, 0.18f), XMFLOAT3(0.24f, 0.24f, 0.1f), Red, 1.5f, MeshKind::Sphere);
            add(XMFLOAT3(2.4f, 3.85f, 0.18f), XMFLOAT3(0.24f, 0.24f, 0.1f), Amber, 0.4f, MeshKind::Sphere);
            add(XMFLOAT3(2.4f, 3.5f, 0.18f), XMFLOAT3(0.24f, 0.24f, 0.1f), Green, 0.4f, MeshKind::Sphere);
            break;
        case 8:   // streetlight
            pole(0, 0, 6.0f, 0.15f, Steel);
            add(XMFLOAT3(0, 5.95f, 0.6f), XMFLOAT3(0.1f, 0.1f, 1.3f), Steel);
            add(XMFLOAT3(0, 5.85f, 1.2f), XMFLOAT3(0.5f, 0.15f, 0.7f), Yellow, 1.6f);
            add(XMFLOAT3(0, 5.6f, 1.2f), XMFLOAT3(0.5f, 0.35f, 0.5f), Yellow, 0.8f, MeshKind::Sphere);
            break;
        case 9:   // bench
            add(XMFLOAT3(0, 0.45f, 0), XMFLOAT3(1.8f, 0.08f, 0.5f), Amber);
            add(XMFLOAT3(0, 0.75f, -0.24f), XMFLOAT3(1.8f, 0.45f, 0.06f), Amber, 0.0f, MeshKind::Cube, XMFLOAT3(-0.2f, 0, 0));
            add(XMFLOAT3(-0.8f, 0.22f, 0), XMFLOAT3(0.08f, 0.44f, 0.45f), Steel);
            add(XMFLOAT3(0.8f, 0.22f, 0), XMFLOAT3(0.08f, 0.44f, 0.45f), Steel);
            break;
        case 10:  // bus stop: glass shelter, bench, sign
            add(XMFLOAT3(0, 2.4f, 0), XMFLOAT3(3.2f, 0.1f, 1.5f), Steel);
            add(XMFLOAT3(0, 1.2f, -0.7f), XMFLOAT3(3.2f, 2.3f, 0.05f), Cyan, 0.2f);
            add(XMFLOAT3(-1.55f, 1.2f, 0), XMFLOAT3(0.05f, 2.3f, 1.4f), Cyan, 0.2f);
            add(XMFLOAT3(0, 0.45f, -0.45f), XMFLOAT3(2.4f, 0.08f, 0.4f), Amber);
            pole(1.9f, 0.6f, 2.8f, 0.07f, Steel);
            add(XMFLOAT3(1.9f, 2.7f, 0.6f), XMFLOAT3(0.5f, 0.5f, 0.05f), Yellow, 1.0f);
            break;
        case 11:  // fire hydrant
            add(XMFLOAT3(0, 0.35f, 0), XMFLOAT3(0.32f, 0.7f, 0.32f), Red, 0.2f, MeshKind::Cylinder);
            add(XMFLOAT3(0, 0.72f, 0), XMFLOAT3(0.3f, 0.2f, 0.3f), Red, 0.2f, MeshKind::Sphere);
            add(XMFLOAT3(0, 0.45f, 0), XMFLOAT3(0.18f, 0.5f, 0.18f), Yellow, 0.3f, MeshKind::Cylinder, sideways);
            break;
        case 12:  // trash can
            add(XMFLOAT3(0, 0.45f, 0), XMFLOAT3(0.6f, 0.9f, 0.6f), Green, 0.1f, MeshKind::Cylinder);
            add(XMFLOAT3(0, 0.93f, 0), XMFLOAT3(0.66f, 0.06f, 0.66f), Steel, 0.0f, MeshKind::Cylinder);
            break;
        case 13:  // mailbox
            pole(0, 0, 1.0f, 0.08f, Steel);
            add(XMFLOAT3(0, 1.15f, 0), XMFLOAT3(0.35f, 0.6f, 0.35f), Blue, 0.3f, MeshKind::Cylinder, facing);
            add(XMFLOAT3(0.2f, 1.25f, -0.15f), XMFLOAT3(0.03f, 0.25f, 0.06f), Red, 0.8f);
            break;
        case 14:  // parking meter
            pole(0, 0, 1.1f, 0.07f, Steel);
            add(XMFLOAT3(0, 1.25f, 0), XMFLOAT3(0.22f, 0.32f, 0.16f), Steel);
            add(XMFLOAT3(0, 1.3f, 0.085f), XMFLOAT3(0.14f, 0.1f, 0.02f), Green, 1.0f);
            break;
        case 15:  // parked car
        {
            const XMFLOAT3 paint = Magenta;
            add(XMFLOAT3(0, 0.6f, 0), XMFLOAT3(1.8f, 0.6f, 4.0f), paint);
            add(XMFLOAT3(0, 1.15f, 0.2f), XMFLOAT3(1.6f, 0.55f, 2.0f), paint);
            for (int w = 0; w < 4; ++w)
                add(XMFLOAT3((w % 2) ? 0.95f : -0.95f, 0.35f, (w / 2) ? 1.3f : -1.3f), XMFLOAT3(0.7f, 0.25f, 0.7f), Cyan, 0.0f, MeshKind::Cylinder, sideways);
            add(XMFLOAT3(-0.6f, 0.65f, 2.02f), XMFLOAT3(0.35f, 0.15f, 0.05f), Yellow, 1.0f);
            add(XMFLOAT3(0.6f, 0.65f, 2.02f), XMFLOAT3(0.35f, 0.15f, 0.05f), Yellow, 1.0f);
            add(XMFLOAT3(-0.6f, 0.65f, -2.02f), XMFLOAT3(0.35f, 0.15f, 0.05f), Red, 1.0f);
            add(XMFLOAT3(0.6f, 0.65f, -2.02f), XMFLOAT3(0.35f, 0.15f, 0.05f), Red, 1.0f);
            break;
        }
        case 16:  // tree
            add(XMFLOAT3(0, 1.3f, 0), XMFLOAT3(0.4f, 2.6f, 0.4f), Amber, 0.0f, MeshKind::Cylinder);
            add(XMFLOAT3(0, 3.2f, 0), XMFLOAT3(2.4f, 2.0f, 2.4f), Green, 0.1f, MeshKind::Sphere);
            add(XMFLOAT3(0.7f, 3.8f, 0.3f), XMFLOAT3(1.6f, 1.4f, 1.6f), Green, 0.1f, MeshKind::Sphere);
            add(XMFLOAT3(-0.6f, 3.7f, -0.4f), XMFLOAT3(1.7f, 1.5f, 1.7f), Green, 0.1f, MeshKind::Sphere);
            break;
        case 17:  // planter with a flowering bush
            add(XMFLOAT3(0, 0.25f, 0), XMFLOAT3(1.2f, 0.5f, 1.2f), Steel);
            add(XMFLOAT3(0, 0.75f, 0), XMFLOAT3(1.0f, 0.7f, 1.0f), Green, 0.1f, MeshKind::Sphere);
            add(XMFLOAT3(0.25f, 1.0f, 0.2f), XMFLOAT3(0.25f, 0.25f, 0.25f), Magenta, 0.8f, MeshKind::Sphere);
            add(XMFLOAT3(-0.25f, 0.95f, -0.15f), XMFLOAT3(0.22f, 0.22f, 0.22f), Yellow, 0.8f, MeshKind::Sphere);
            break;
        case 18:  // fountain
            add(XMFLOAT3(0, 0.3f, 0), XMFLOAT3(3.4f, 0.6f, 3.4f), Steel, 0.0f, MeshKind::Cylinder);
            add(XMFLOAT3(0, 0.52f, 0), XMFLOAT3(3.0f, 0.1f, 3.0f), Cyan, 0.8f, MeshKind::Cylinder);
            pole(0, 0, 1.8f, 0.3f, Steel);
            add(XMFLOAT3(0, 1.9f, 0), XMFLOAT3(1.2f, 0.15f, 1.2f), Steel, 0.0f, MeshKind::Cylinder);
            add(XMFLOAT3(0, 2.3f, 0), XMFLOAT3(0.5f, 0.8f, 0.5f), Cyan, 1.0f, MeshKind::Sphere);
            break;
        case 19:  // road section: asphalt, glowing dashed centre line and kerbs
            add(XMFLOAT3(0, 0.02f, 0), XMFLOAT3(8.0f, 0.03f, 8.0f), Asphalt);
            for (int d = 0; d < 4; ++d) add(XMFLOAT3(0, 0.045f, -3.0f + d * 2.0f), XMFLOAT3(0.18f, 0.01f, 1.0f), Yellow, 1.0f);
            add(XMFLOAT3(-4.0f, 0.08f, 0), XMFLOAT3(0.25f, 0.15f, 8.0f), White, 0.4f);
            add(XMFLOAT3(4.0f, 0.08f, 0), XMFLOAT3(0.25f, 0.15f, 8.0f), White, 0.4f);
            break;
        case 20:  // crosswalk stripes
            for (int s = 0; s < 6; ++s) add(XMFLOAT3(-2.5f + s * 1.0f, 0.045f, 0), XMFLOAT3(0.55f, 0.02f, 4.0f), White, 0.9f);
            break;
        default:  // billboard on two legs
            pole(-2.2f, 0, 4.0f, 0.2f, Steel);
            pole(2.2f, 0, 4.0f, 0.2f, Steel);
            add(XMFLOAT3(0, 5.5f, 0), XMFLOAT3(6.4f, 3.2f, 0.2f), Magenta, 0.4f);
            add(XMFLOAT3(0, 5.5f, 0.11f), XMFLOAT3(5.8f, 2.6f, 0.05f), Cyan, 1.0f);
            break;
        }
    }

    std::wstring Lower(std::wstring s)
    {
        for (auto& c : s) c = static_cast<wchar_t>(towlower(c));
        return s;
    }

    // What to call an item out loud: its label, or what kind of thing it is.
    std::wstring ItemName(XiWorld::SceneObject const& o)
    {
        if (o.label && *o.label) return Lower(o.label);
        switch (o.kind)
        {
        case XiWorld::ObjectKind::Fruit: return L"fruit";
        default:                return L"item";
        }
    }
}

namespace XiWorld
{
    int Renderer::CityItemCount() { return static_cast<int>(Catalog().size()); }

    void Renderer::OpenCityMenu()
    {
        // 1.42 (Xi, Dec 29): no building on the main map in multiplayer; building happens in the Builder.
        if (MpInRoom() && !m_mpBuilding) { QuestToast(L"No building in multiplayer", 3.0f); return; }
        if (m_gamebar) CloseGamebar();
        m_cityMenu = true;
        m_audio.Play(Sound::Pickup, 0.6f);
    }

    void Renderer::CloseCityMenu()
    {
        m_cityMenu = false;
        m_audio.Play(Sound::SwordOff, 0.4f);
    }

    int Renderer::FindCityItem(uint32_t id) const
    {
        if (id == 0) return -1;
        for (int i = 0; i < static_cast<int>(m_objects.size()); ++i)
            if (m_objects[i].kind == ObjectKind::City && m_objects[i].id == id) return i;
        return -1;
    }

    // 1.42: a piece of a multiplayer room's street, built from its item name (as PlaceCityItem builds it).
    bool Renderer::MakeCityObject(std::wstring const& item, XMFLOAT3 position, float yaw, SceneObject& out) const
    {
        auto const& items = Catalog();
        for (int type = 0; type < static_cast<int>(items.size()); ++type)
        {
            if (item != items[static_cast<size_t>(type)].name) continue;
            SceneObject o;
            o.kind = ObjectKind::City;
            o.hologram = true;
            o.isStatic = true;
            o.gravity = false;
            o.label = items[static_cast<size_t>(type)].name;
            o.points = type;
            o.position = position;
            o.yaw = yaw;
            BuildItem(type, o.pieces);
            ComputeBounds(o);
            out = o;
            return true;
        }
        return false;
    }

    void Renderer::PlaceCityItem(int type)
    {
        if (MpInRoom() && !m_mpBuilding) { QuestToast(L"No building in multiplayer", 3.0f); return; }
        auto const& def = Catalog()[std::clamp(type, 0, CityItemCount() - 1)];
        float sinY = std::sin(m_yaw), cosY = std::cos(m_yaw);
        float dist = 2.5f + def.footprint;
        SceneObject o;
        o.kind = ObjectKind::City;
        o.hologram = true;
        o.isStatic = true;
        o.gravity = false;
        o.label = def.name;
        o.points = type;
        // Lands in front of you on a half-metre grid, turned (in 15 degree steps) to face you.
        o.position = XMFLOAT3(std::round((m_playerPos.x + sinY * dist) * 2.0f) / 2.0f, 0.0f,
                              std::round((m_playerPos.z - cosY * dist) * 2.0f) / 2.0f);
        const float step = XM_PI / 12.0f;
        o.yaw = std::round(-m_yaw / step) * step;
        BuildItem(type, o.pieces);
        ComputeBounds(o);
        o.id = m_nextId++;
        o.flash = 1.0f;
        m_objects.push_back(o);
        m_citySelected = o.id;
        m_cityUndo.push_back({ true, o });
        if (m_cityUndo.size() > 60) m_cityUndo.erase(m_cityUndo.begin());
        m_actionLabel = def.name;
        m_actionLabelTime = 1.2f;
        m_audio.Play(Sound::Land, 0.5f);
    }

    void Renderer::SelectCityItem(int dir)
    {
        // Everything you placed, nearest first.
        std::vector<std::pair<float, uint32_t>> items;
        for (auto const& o : m_objects)
            if (o.kind == ObjectKind::City)
            {
                float dx = o.position.x - m_playerPos.x, dz = o.position.z - m_playerPos.z;
                items.push_back({ dx * dx + dz * dz, o.id });
            }
        if (items.empty()) { m_pendingReply = L"Nothing placed yet. Open the city menu and press A."; return; }
        std::sort(items.begin(), items.end());
        int at = -1;
        for (int n = 0; n < static_cast<int>(items.size()); ++n) if (items[n].second == m_citySelected) at = n;
        int count = static_cast<int>(items.size());
        int next = at < 0 ? 0 : (at + dir + count) % count;
        m_citySelected = items[next].second;
        int i = FindCityItem(m_citySelected);
        if (i >= 0)
        {
            m_actionLabel = m_objects[i].label;
            m_actionLabelTime = 1.2f;
            m_pendingReply = std::wstring(L"Selected the ") + Lower(m_objects[i].label) + L".";
        }
        m_audio.Play(Sound::Land, 0.3f);
    }

    void Renderer::TurnCityItem(float radians)
    {
        int i = FindCityItem(m_citySelected);
        if (i < 0) return;
        m_objects[i].yaw += radians;
        m_objects[i].flash = 0.6f;
    }

    void Renderer::DeleteCityItem()
    {
        int i = FindCityItem(m_citySelected);
        if (i < 0) { m_pendingReply = L"Pick something up, or select something you placed. Say select next."; return; }
        std::wstring name = Lower(m_objects[i].label);
        m_cityUndo.push_back({ false, m_objects[i] });
        if (m_cityUndo.size() > 60) m_cityUndo.erase(m_cityUndo.begin());
        RemoveObject(i);
        m_citySelected = 0;
        m_actionLabel = L"Deleted";
        m_actionLabelTime = 1.0f;
        m_pendingReply = L"Deleted the " + name + L". Say undo to bring it back.";
        m_audio.Play(Sound::SwordOff, 0.5f);
        if (!m_cityMenu) { m_actionLabel = m_keysOnly ? L"Deleted \u00B7 \u2190 or Ctrl+Z: undo" : L"Deleted \u00B7 D-pad left: undo"; m_actionLabelTime = 4.0f; m_undoHintTime = 4.0f; }
    }

    void Renderer::UndoCity()
    {
        if (m_cityUndo.empty()) { m_pendingReply = L"Nothing to undo."; return; }
        CityUndo u = m_cityUndo.back();
        m_cityUndo.pop_back();
        if (u.placed)
        {
            int i = FindCityItem(u.object.id);
            if (i >= 0) RemoveObject(i);
            if (m_citySelected == u.object.id) m_citySelected = 0;
            m_pendingReply = std::wstring(L"Took away the ") + ItemName(u.object) + L".";
        }
        else
        {
            m_objects.push_back(u.object);
            m_objects.back().flash = 1.0f;
            if (u.object.kind == ObjectKind::City) m_citySelected = u.object.id;   // a held item comes back where it was
            m_pendingReply = std::wstring(L"The ") + ItemName(u.object) + L" is back.";
        }
        m_actionLabel = L"Undo";
        m_actionLabelTime = 1.0f;
    }

    // ------------------------------------------------------------------ delete what XiRo holds or selected
    // XiWorld 1.33 (Xi: "when xiro picks up an item or selects it give him the option to delete it").
    // The held item comes first, then the placed item selected from the city menu. Every delete goes on
    // the same undo list as the city menu: say "undo", press D-pad left soon after, or Ctrl+Z.
    int Renderer::DeleteTarget() const
    {
        if (m_held >= 0) return m_held;
        int i = FindCityItem(m_citySelected);
        if (i < 0) return -1;
        if (m_cityMenu) return i;
        // Outside the city menu, only while it is close by, so the right stick still hides the readout.
        float dx = m_objects[i].position.x - m_playerPos.x, dz = m_objects[i].position.z - m_playerPos.z;
        return dx * dx + dz * dz < 10.0f * 10.0f ? i : -1;
    }

    void Renderer::DeleteItem()
    {
        if (m_held >= 0) DeleteHeld();
        else DeleteCityItem();
    }

    void Renderer::DeleteHeld()
    {
        if (m_held < 0) return;
        SceneObject o = m_objects[m_held];
        o.held = false;
        o.velocity = XMFLOAT3(0, 0, 0);
        o.offset = XMFLOAT3(0, 0, 0);
        std::wstring name = ItemName(o);
        m_cityUndo.push_back({ false, o });
        if (m_cityUndo.size() > 60) m_cityUndo.erase(m_cityUndo.begin());
        RemoveObject(m_held);   // also lets go of it
        m_held = -1;
        m_actionLabel = m_keysOnly ? L"Deleted \u00B7 \u2190 or Ctrl+Z: undo" : L"Deleted \u00B7 D-pad left: undo";
        m_actionLabelTime = 4.0f;
        m_undoHintTime = 4.0f;
        m_pendingReply = L"Deleted the " + name + L". Say undo to bring it back.";
        m_audio.Play(Sound::SwordOff, 0.5f);
    }

    // The Delete prompt floats just under the item XiRo holds or has selected.
    void Renderer::DrawDeletePrompt()
    {
        if (m_settings || m_gamebar) return;
        int i = DeleteTarget();
        if (i < 0) return;
        float w = static_cast<float>(m_width);
        float h = static_cast<float>(m_height);
        float sx = w * 0.5f, sy = h * 0.64f;   // under the reticle when the item is out of view
        XMVECTOR clip = XMVector4Transform(XMVectorSetW(ObjectCenter(m_objects[i]), 1.0f), XMLoadFloat4x4(&m_promptViewProj));
        float cw = XMVectorGetW(clip);
        if (cw > 0.05f)
        {
            float nx = XMVectorGetX(clip) / cw, ny = XMVectorGetY(clip) / cw;
            if (std::fabs(nx) < 0.9f && std::fabs(ny) < 0.9f)
            {
                sx = (nx * 0.5f + 0.5f) * w;
                sy = (0.5f - ny * 0.5f) * h + 70.0f;
            }
        }
        const wchar_t* how = (m_cityMenu && m_held < 0) ? L"Y" : m_keysOnly ? L"Del" : L"R-stick click";
        wchar_t text[160];
        swprintf_s(text, L"\u2715 Delete   %s or say \u201Cdelete\u201D", how);
        float bw = 400.0f, bh = 42.0f;
        float bx = std::clamp(sx - bw * 0.5f, 10.0f, w - bw - 10.0f);
        float by = std::clamp(sy - bh * 0.5f, 10.0f, h * 0.78f - bh);
        D2D1_ROUNDED_RECT box = D2D1::RoundedRect(D2D1::RectF(bx, by, bx + bw, by + bh), 10.0f, 10.0f);
        m_d2dContext->FillRoundedRectangle(box, m_panelBrush.get());
        m_d2dContext->DrawRoundedRectangle(box, m_lockBrush.get(), 2.0f);
        m_textFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        m_d2dContext->DrawText(text, static_cast<UINT32>(wcslen(text)), m_textFormat.get(),
            D2D1::RectF(bx, by + 8, bx + bw, by + bh), m_textBrush.get());
        m_textFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
    }

    // ------------------------------------------------------------------ reset Xi World (1.34)
    // Xi: "Reset the XiWorld". Menu tap, the Gamebar's Reset XiWorld or "reset XiWorld" asks first.
    // A yes rebuilds the street as it began: everything placed from the city menu, fruit, thrown
    // stars, the dirt bike's spot and the ninja star score go, and XiRo walks back to the start.
    // Files are never touched: saves, profiles and display settings all stay.
    void Renderer::AskResetWorld()
    {
        if (m_gamebar) CloseGamebar();
        if (m_cityMenu) CloseCityMenu();
        m_resetConfirm = true;
        m_resetConfirmTime = 15.0f;
        m_pendingReply = L"Reset XiWorld? Everything placed in Xi World goes and I go back to the start. "
                         L"Your saved files stay. Say yes or no.";
        m_audio.Play(Sound::Pickup, 0.6f);
    }

    void Renderer::ResetWorld()
    {
        m_resetConfirm = false;
        if (TaskActive()) CancelTask();
        // 1.41: a run, trial or fishing trip in progress stops; quest progress is the player's and stays.
        CancelCourier();
        m_guardian.active = false;
        StopFishing();
        CloseQuiz();
        m_relicPuzzle.open = false;
        if (m_gauntlet.active) { m_gauntlet.active = false; m_gauntlet.bots.clear(); m_gauntlet.rings.clear(); }
        // 1.42: in a multiplayer room the shared street stays (the host resets it from the Multiplayer panel).
        std::vector<SceneObject> roomPieces;
        if (MpInRoom())
            for (auto const& o : m_objects) if (o.kind == ObjectKind::City && m_mpObjToPiece.count(o.id)) roomPieces.push_back(o);
        m_mpStash.clear();
        BuildStreet();
        for (auto& o : roomPieces) m_objects.push_back(o);
        m_playerPos = XMFLOAT3(0.0f, 0.0f, 8.0f);
        m_velY = 0.0f; m_grounded = true;
        m_yaw = 0.0f; m_pitch = -0.22f; m_bodyYaw = 0.0f;
        m_autoWalk = false; m_fetchTarget = -1; m_danceTime = -1.0f;
        m_swordEquipped = false;
        m_voiceCrouch = false;
        m_undoHintTime = 0.0f;
        m_actionLabel = L"XiWorld reset: a fresh start";
        m_actionLabelTime = 2.5f;
        m_pendingReply = L"Fresh start. Xi World is back to how it began.";
        m_audio.Play(Sound::Land, 0.6f);
    }

    void Renderer::CancelResetWorld()
    {
        if (!m_resetConfirm) return;
        m_resetConfirm = false;
        m_actionLabel = L"Reset cancelled: nothing changed";
        m_actionLabelTime = 1.5f;
        m_pendingReply = L"Okay, I kept everything.";
    }

    void Renderer::DrawResetConfirm()
    {
        if (!m_resetConfirm) return;
        float w = static_cast<float>(m_width);
        float h = static_cast<float>(m_height);
        float pw = 860.0f, ph = 270.0f;
        float x = (w - pw) * 0.5f, y = (h - ph) * 0.4f;
        D2D1_ROUNDED_RECT panel = D2D1::RoundedRect(D2D1::RectF(x, y, x + pw, y + ph), 16.0f, 16.0f);
        m_d2dContext->FillRoundedRectangle(panel, m_panelBrush.get());
        m_d2dContext->DrawRoundedRectangle(panel, m_lockBrush.get(), 3.0f);
        const wchar_t* title = L"Reset XiWorld?";
        m_d2dContext->DrawText(title, static_cast<UINT32>(wcslen(title)), m_titleFormat.get(),
            D2D1::RectF(x + 28, y + 16, x + pw - 28, y + 64), m_accentBrush.get());
        const wchar_t* body =
            L"Clears everything placed in Xi World (city items, fruit, ninja stars and the score) "
            L"and puts XiRo back at the start.\n"
            L"Keeps your saves, profile and settings.";
        m_d2dContext->DrawText(body, static_cast<UINT32>(wcslen(body)), m_textFormat.get(),
            D2D1::RectF(x + 28, y + 76, x + pw - 28, y + 196), m_textBrush.get());
        const wchar_t* keys = m_keysOnly ? L"Space or Enter: reset      Q: keep everything      or say \u201Cyes\u201D / \u201Cno\u201D"
                                         : L"A: reset      B: keep everything      or say \u201Cyes\u201D / \u201Cno\u201D";
        m_d2dContext->DrawText(keys, static_cast<UINT32>(wcslen(keys)), m_textFormat.get(),
            D2D1::RectF(x + 28, y + 212, x + pw - 28, y + 256), m_accentBrush.get());
    }

    void Renderer::UpdateCityMenu(GamepadReading const& r, GamepadButtons previous)
    {
        auto pressed = [&](GamepadButtons b) { return Has(r.Buttons, b) && !Has(previous, b); };
        int count = CityItemCount();
        if (pressed(GamepadButtons::DPadUp)) { m_citySel = (m_citySel + count - 1) % count; m_audio.Play(Sound::Land, 0.25f); }
        if (pressed(GamepadButtons::DPadDown)) { m_citySel = (m_citySel + 1) % count; m_audio.Play(Sound::Land, 0.25f); }
        if (pressed(GamepadButtons::A)) PlaceCityItem(m_citySel);
        if (pressed(GamepadButtons::X)) { SelectCityItem(1); m_pendingReply.clear(); }
        if (pressed(GamepadButtons::Y)) { DeleteCityItem(); m_pendingReply.clear(); }
        if (pressed(GamepadButtons::LeftShoulder)) TurnCityItem(XM_PIDIV4);
        if (pressed(GamepadButtons::RightShoulder)) TurnCityItem(-XM_PIDIV4);
        if (pressed(GamepadButtons::DPadLeft)) { UndoCity(); m_pendingReply.clear(); }
        if (pressed(GamepadButtons::B)) CloseCityMenu();
    }

    void Renderer::HandleCityVoice(VoiceCommand command, std::wstring const& heard)
    {
        switch (command)
        {
        case VoiceCommand::CityMenu:
            if (!m_cityMenu) OpenCityMenu();
            m_pendingReply = L"City menu open. Pick something and press A, or say place a house.";
            break;
        case VoiceCommand::CloseCityMenu:
            if (m_cityMenu) CloseCityMenu();
            m_pendingReply = L"City menu closed.";
            break;
        case VoiceCommand::CityPlace:
        {
            // Which item: the longest key the words contain ("stop sign" before "sign").
            std::wstring words = Lower(heard);
            int best = -1;
            size_t bestLen = 0;
            for (int t = 0; t < CityItemCount(); ++t)
                for (auto key : Catalog()[t].keys)
                {
                    size_t len = wcslen(key);
                    if (len > bestLen && words.find(key) != std::wstring::npos) { best = t; bestLen = len; }
                }
            if (best < 0) { m_pendingReply = L"I'm not sure which one. Open the city menu to pick it."; break; }
            m_citySel = best;
            PlaceCityItem(best);
            m_pendingReply = std::wstring(L"Placing a ") + Lower(Catalog()[best].name) + L".";
            break;
        }
        case VoiceCommand::SelectThat:
        case VoiceCommand::SelectNext:     SelectCityItem(1); break;
        case VoiceCommand::SelectPrevious: SelectCityItem(-1); break;
        case VoiceCommand::SelectNone:     m_citySelected = 0; m_pendingReply = L"Nothing selected."; break;
        case VoiceCommand::DeletePart:     DeleteItem(); break;   // what XiRo holds first, else what is selected
        case VoiceCommand::Undo:           UndoCity(); break;
        default: break;
        }
    }

    void Renderer::DrawCityMenuPanel()
    {
        float w = static_cast<float>(m_width);
        float h = static_cast<float>(m_height);
        const int visible = 9;
        float pw = 560.0f, rowH = 46.0f, ph = 120.0f + visible * rowH + 150.0f;
        float x = w - pw - w * 0.04f, y = std::max(20.0f, (h - ph) * 0.5f);

        D2D1_ROUNDED_RECT panel = D2D1::RoundedRect(D2D1::RectF(x, y, x + pw, y + ph), 16.0f, 16.0f);
        m_d2dContext->FillRoundedRectangle(panel, m_panelBrush.get());
        m_d2dContext->DrawRoundedRectangle(panel, m_accentBrush.get(), 2.0f);
        const wchar_t* title = L"Xi World · build the city";
        m_d2dContext->DrawText(title, static_cast<UINT32>(wcslen(title)), m_titleFormat.get(),
            D2D1::RectF(x + 24, y + 14, x + pw - 24, y + 60), m_accentBrush.get());

        auto const& items = Catalog();
        int count = static_cast<int>(items.size());
        int first = std::clamp(m_citySel - visible / 2, 0, std::max(0, count - visible));
        for (int k = 0; k < visible && first + k < count; ++k)
        {
            int i = first + k;
            float ry = y + 70.0f + k * rowH;
            bool sel = i == m_citySel;
            if (sel)
                m_d2dContext->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(x + 16, ry, x + pw - 16, ry + rowH - 6), 8.0f, 8.0f),
                                                   m_accentBrush.get(), 3.0f);
            m_d2dContext->DrawText(items[i].name, static_cast<UINT32>(wcslen(items[i].name)), m_textFormat.get(),
                D2D1::RectF(x + 32, ry + 8, x + pw - 170, ry + rowH - 6), sel ? m_accentBrush.get() : m_textBrush.get());
            m_d2dContext->DrawText(items[i].group, static_cast<UINT32>(wcslen(items[i].group)), m_textFormat.get(),
                D2D1::RectF(x + pw - 170, ry + 8, x + pw - 32, ry + rowH - 6), m_textBrush.get());
        }

        float fy = y + 80.0f + visible * rowH;
        int placed = 0;
        for (auto const& o : m_objects) if (o.kind == ObjectKind::City) ++placed;
        int s = FindCityItem(m_citySelected);
        std::wstring info = L"Placed: " + std::to_wstring(placed) + L"   Selected: " +
                            (s >= 0 ? std::wstring(m_objects[s].label) : std::wstring(L"nothing"));
        m_d2dContext->DrawText(info.c_str(), static_cast<UINT32>(info.size()), m_textFormat.get(),
            D2D1::RectF(x + 24, fy, x + pw - 24, fy + 34), m_accentBrush.get());
        const wchar_t* help1 = L"↑↓ choose   A place   X select   Y delete";
        const wchar_t* help2 = L"LB RB turn   D-pad ← undo   B close";
        const wchar_t* help3 = L"Walk with the left stick. Say “place a house”.";
        m_d2dContext->DrawText(help1, static_cast<UINT32>(wcslen(help1)), m_textFormat.get(), D2D1::RectF(x + 24, fy + 38, x + pw - 24, fy + 70), m_textBrush.get());
        m_d2dContext->DrawText(help2, static_cast<UINT32>(wcslen(help2)), m_textFormat.get(), D2D1::RectF(x + 24, fy + 72, x + pw - 24, fy + 104), m_textBrush.get());
        m_d2dContext->DrawText(help3, static_cast<UINT32>(wcslen(help3)), m_textFormat.get(), D2D1::RectF(x + 24, fy + 106, x + pw - 24, fy + 138), m_textBrush.get());
    }
}

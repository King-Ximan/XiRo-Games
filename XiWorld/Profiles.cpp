// © 2026 King Ximan. All rights reserved.
// XiWorld 1.39 - player profiles and the queue.
//
// A player shows up as their Muse name and their avatar, and nothing else about the person behind it is
// kept (no real name, account or contact). The profile is two lines in profile.txt in the game's folder
// (LocalState on the Xbox / package build, %LOCALAPPDATA%\XiWorld for XiWorld.exe):
//     name=Destiny
//     avatar=jaguar
// The first start asks for the Muse name, then the avatar; F2 changes them later. A player joins the queue
// (queue.txt, one "Muse name | avatar" per line) only once both are set. Everyone in the queue stands in
// Xi World as their 3D avatar with their name above them, and the header reads "Xi World · <Muse name>"
// (XiRo until a profile is set).
//
// Avatars: "xiro" (the XiRo robot, the stock avatar), "jaguar" (Destiny's jaguar: her picture is the profile
// icon and a jaguar modelled to match it is her body), or "custom:<file>" for a picture the player puts in
// the game folder's Avatars folder (the picture is the icon; the 3D body is a hologram figure until a model
// is made for it).
#include "pch.h"
#include "Renderer.h"
#include <wincodec.h>
#pragma comment(lib, "windowscodecs.lib")

using namespace DirectX;
using namespace winrt;
using namespace winrt::Windows::Gaming::Input;

namespace
{
    std::wstring TrimText(std::wstring s)
    {
        while (!s.empty() && iswspace(s.front())) s.erase(s.begin());
        while (!s.empty() && iswspace(s.back())) s.pop_back();
        return s;
    }

    std::wstring ReadTextFile(std::wstring const& path)
    {
        FILE* f = nullptr;
        if (_wfopen_s(&f, path.c_str(), L"rb") != 0 || !f) return {};
        std::string bytes;
        char buf[4096];
        size_t n;
        while ((n = fread(buf, 1, sizeof(buf), f)) > 0 && bytes.size() < 65536) bytes.append(buf, n);
        fclose(f);
        if (bytes.size() >= 3 && static_cast<unsigned char>(bytes[0]) == 0xEF) bytes.erase(0, 3);   // UTF-8 mark
        if (bytes.empty()) return {};
        int len = MultiByteToWideChar(CP_UTF8, 0, bytes.data(), static_cast<int>(bytes.size()), nullptr, 0);
        std::wstring text(static_cast<size_t>(std::max(0, len)), L'\0');
        if (len > 0) MultiByteToWideChar(CP_UTF8, 0, bytes.data(), static_cast<int>(bytes.size()), text.data(), len);
        return text;
    }

    bool WriteTextFile(std::wstring const& path, std::wstring const& text)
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

    std::wstring Lower(std::wstring s) { for (auto& c : s) c = static_cast<wchar_t>(towlower(c)); return s; }

    XiWorld::Piece P(XMFLOAT3 pos, XMFLOAT3 scale, XMFLOAT3 color, XiWorld::MeshKind mesh = XiWorld::MeshKind::Sphere,
                  XMFLOAT3 rot = XMFLOAT3(0, 0, 0), float emissive = 0.0f)
    {
        XiWorld::Piece p;
        p.localPos = pos; p.scale = scale; p.color = color; p.mesh = mesh; p.localRot = rot; p.emissive = emissive;
        return p;
    }

    // Destiny's jaguar, from her picture: a gold coat with dark rosettes, cream chest and muzzle, round ears,
    // amber eyes, a rosy nose and a friendly face. Faces its local +Z. Seated (as in her picture) or standing.
    const XMFLOAT3 Gold(0.96f, 0.72f, 0.33f);
    const XMFLOAT3 GoldLight(1.0f, 0.82f, 0.48f);
    const XMFLOAT3 Cream(0.97f, 0.91f, 0.78f);
    const XMFLOAT3 Rosette(0.16f, 0.10f, 0.06f);
    const XMFLOAT3 Nose(0.62f, 0.36f, 0.30f);
    const XMFLOAT3 Eye(0.80f, 0.60f, 0.18f);
    const XMFLOAT3 Pupil(0.08f, 0.06f, 0.05f);

    // Rosettes on an ellipsoid (centre c, half sizes r): a dark ring with gold inside, seen as spots on the coat.
    void AddRosettes(std::vector<XiWorld::Piece>& out, XMFLOAT3 c, XMFLOAT3 r, int rings, int perRing,
                     float latFrom, float latTo, bool frontOnlyCream, uint32_t seed)
    {
        for (int i = 0; i < rings; ++i)
        {
            float lat = latFrom + (latTo - latFrom) * (rings == 1 ? 0.5f : static_cast<float>(i) / (rings - 1));
            for (int j = 0; j < perRing; ++j)
            {
                seed = seed * 1664525u + 1013904223u;
                float jitter = ((seed >> 8) & 0xFF) / 255.0f - 0.5f;
                float lon = XM_2PI * (j + 0.5f * (i & 1) + 0.3f * jitter) / perRing;
                float cl = std::cos(lat);
                XMFLOAT3 n(cl * std::sin(lon), std::sin(lat), cl * std::cos(lon));
                if (frontOnlyCream && n.z > 0.55f && n.y < 0.4f) continue;   // the cream chest has fewer spots
                float size = 0.055f + 0.025f * (((seed >> 16) & 0xFF) / 255.0f);
                XMFLOAT3 at(c.x + n.x * r.x * 0.985f, c.y + n.y * r.y * 0.985f, c.z + n.z * r.z * 0.985f);
                out.push_back(P(at, XMFLOAT3(size, size, size), Rosette));
                XMFLOAT3 in(c.x + n.x * r.x * 1.0f, c.y + n.y * r.y * 1.0f, c.z + n.z * r.z * 1.0f);
                out.push_back(P(in, XMFLOAT3(size * 0.5f, size * 0.5f, size * 0.5f), GoldLight));
            }
        }
    }

    void AddJaguarHead(std::vector<XiWorld::Piece>& out, XMFLOAT3 h, float s)
    {
        using XiWorld::MeshKind;
        auto at = [&](float x, float y, float z) { return XMFLOAT3(h.x + x * s, h.y + y * s, h.z + z * s); };
        auto sz = [&](float x, float y, float z) { return XMFLOAT3(x * s, y * s, z * s); };
        out.push_back(P(h, sz(0.56f, 0.50f, 0.50f), Gold));                              // head
        out.push_back(P(at(0, -0.10f, 0.20f), sz(0.30f, 0.20f, 0.22f), Cream));          // muzzle
        out.push_back(P(at(0, -0.19f, 0.17f), sz(0.22f, 0.10f, 0.16f), Cream));          // chin
        out.push_back(P(at(0, -0.04f, 0.31f), sz(0.10f, 0.07f, 0.06f), Nose));           // nose
        out.push_back(P(at(0, -0.15f, 0.30f), sz(0.10f, 0.025f, 0.03f), Rosette, MeshKind::Cube));   // smile
        for (int side = -1; side <= 1; side += 2)
        {
            float x = 0.12f * side;
            out.push_back(P(at(x, 0.05f, 0.22f), sz(0.11f, 0.08f, 0.06f), Cream));        // eye patch
            out.push_back(P(at(x, 0.055f, 0.245f), sz(0.075f, 0.06f, 0.04f), Eye));       // eye
            out.push_back(P(at(x, 0.055f, 0.262f), sz(0.03f, 0.045f, 0.02f), Pupil));     // pupil
            out.push_back(P(at(0.21f * side, 0.24f, -0.02f), sz(0.15f, 0.15f, 0.07f), Gold));    // ear
            out.push_back(P(at(0.21f * side, 0.235f, 0.015f), sz(0.09f, 0.09f, 0.03f), Cream));  // inner ear
            out.push_back(P(at(0.21f * side, 0.30f, -0.03f), sz(0.07f, 0.05f, 0.05f), Rosette)); // ear tip
            out.push_back(P(at(0.16f * side, -0.07f, 0.24f), sz(0.12f, 0.1f, 0.08f), Cream));    // cheek
        }
        // Small spots on the forehead and cheeks.
        const float spots[][3] = { {0, 0.2f, 0.17f}, {-0.07f, 0.17f, 0.19f}, {0.07f, 0.17f, 0.19f}, {-0.15f, 0.13f, 0.17f},
                                   {0.15f, 0.13f, 0.17f}, {-0.22f, 0.02f, 0.12f}, {0.22f, 0.02f, 0.12f}, {0, 0.24f, 0.1f} };
        for (auto const& sp : spots) out.push_back(P(at(sp[0], sp[1], sp[2]), sz(0.04f, 0.04f, 0.04f), Rosette));
    }
}

namespace XiWorld
{
    std::vector<Piece> JaguarPieces(bool seated)
    {
        std::vector<Piece> out;
        if (seated)
        {
            // Sitting up, as in her picture: about 1.3 m to the ears.
            out.push_back(P(XMFLOAT3(0, 0.36f, -0.10f), XMFLOAT3(0.74f, 0.62f, 0.80f), Gold));        // haunches
            out.push_back(P(XMFLOAT3(0, 0.72f, 0.04f), XMFLOAT3(0.56f, 0.80f, 0.50f), Gold));         // chest
            out.push_back(P(XMFLOAT3(0, 0.70f, 0.20f), XMFLOAT3(0.32f, 0.62f, 0.22f), Cream));        // cream chest
            AddRosettes(out, XMFLOAT3(0, 0.36f, -0.10f), XMFLOAT3(0.37f, 0.31f, 0.40f), 3, 9, -0.1f, 0.9f, false, 11u);
            AddRosettes(out, XMFLOAT3(0, 0.72f, 0.04f), XMFLOAT3(0.28f, 0.40f, 0.25f), 3, 8, -0.5f, 0.7f, true, 23u);
            for (int side = -1; side <= 1; side += 2)
            {
                float x = 0.13f * side;
                out.push_back(P(XMFLOAT3(x, 0.28f, 0.20f), XMFLOAT3(0.11f, 0.52f, 0.11f), Gold, MeshKind::Cylinder));   // front leg
                out.push_back(P(XMFLOAT3(x, 0.05f, 0.25f), XMFLOAT3(0.16f, 0.09f, 0.2f), Cream));                       // front paw
                out.push_back(P(XMFLOAT3(0.27f * side, 0.12f, 0.02f), XMFLOAT3(0.22f, 0.16f, 0.36f), Gold));            // back paw
                out.push_back(P(XMFLOAT3(x, 0.30f, 0.255f), XMFLOAT3(0.05f, 0.05f, 0.05f), Rosette));                   // leg spots
                out.push_back(P(XMFLOAT3(x, 0.42f, 0.25f), XMFLOAT3(0.045f, 0.045f, 0.045f), Rosette));
            }
            // Tail curled round the front.
            out.push_back(P(XMFLOAT3(0.30f, 0.08f, -0.34f), XMFLOAT3(0.09f, 0.5f, 0.09f), Gold, MeshKind::Cylinder, XMFLOAT3(1.45f, 0.0f, 0.0f)));
            out.push_back(P(XMFLOAT3(0.36f, 0.07f, 0.02f), XMFLOAT3(0.09f, 0.40f, 0.09f), Gold, MeshKind::Cylinder, XMFLOAT3(1.5f, 0.7f, 0.0f)));
            out.push_back(P(XMFLOAT3(0.30f, 0.08f, 0.20f), XMFLOAT3(0.1f, 0.1f, 0.12f), Rosette));
            AddJaguarHead(out, XMFLOAT3(0, 1.20f, 0.10f), 1.0f);
        }
        else
        {
            // Standing on four legs, the same coat and head: the player's own body when the avatar is the jaguar.
            out.push_back(P(XMFLOAT3(0, 0.62f, -0.05f), XMFLOAT3(0.52f, 0.50f, 1.25f), Gold));         // body
            out.push_back(P(XMFLOAT3(0, 0.56f, 0.30f), XMFLOAT3(0.34f, 0.36f, 0.40f), Cream));         // chest
            AddRosettes(out, XMFLOAT3(0, 0.62f, -0.05f), XMFLOAT3(0.26f, 0.25f, 0.625f), 3, 10, -0.2f, 1.0f, true, 37u);
            for (int side = -1; side <= 1; side += 2)
                for (int end = -1; end <= 1; end += 2)
                {
                    float x = 0.15f * side, z = 0.36f * end - 0.05f;
                    out.push_back(P(XMFLOAT3(x, 0.24f, z), XMFLOAT3(0.12f, 0.48f, 0.12f), Gold, MeshKind::Cylinder));
                    out.push_back(P(XMFLOAT3(x, 0.03f, z + 0.03f), XMFLOAT3(0.15f, 0.07f, 0.18f), Cream));
                    out.push_back(P(XMFLOAT3(x * 1.05f, 0.30f, z + 0.05f), XMFLOAT3(0.05f, 0.05f, 0.05f), Rosette));
                }
            out.push_back(P(XMFLOAT3(0, 0.60f, -0.85f), XMFLOAT3(0.08f, 0.7f, 0.08f), Gold, MeshKind::Cylinder, XMFLOAT3(1.0f, 0, 0)));   // tail
            out.push_back(P(XMFLOAT3(0, 0.40f, -1.15f), XMFLOAT3(0.11f, 0.11f, 0.13f), Rosette));
            AddJaguarHead(out, XMFLOAT3(0, 0.98f, 0.62f), 0.9f);
        }
        return out;
    }

    // 1.43: the jaguar's face and coat spots, hung on the moving head and body of the four-legged rig.
    std::vector<Piece> JaguarFacePieces()
    {
        std::vector<Piece> out;
        AddJaguarHead(out, XMFLOAT3(0, 0, 0), 0.82f);
        return out;
    }
    std::vector<Piece> JaguarSpotPieces(XMFLOAT3 halfSize)
    {
        std::vector<Piece> out;
        AddRosettes(out, XMFLOAT3(0, 0, 0), halfSize, 3, 10, -0.2f, 1.0f, true, 37u);
        return out;
    }

    // A hologram figure for a custom picture avatar that has no 3D model yet.
    std::vector<Piece> HoloFigurePieces()
    {
        std::vector<Piece> out;
        const XMFLOAT3 c(0.1f, 0.9f, 1.0f);
        out.push_back(P(XMFLOAT3(0, 0.75f, 0), XMFLOAT3(0.42f, 0.9f, 0.3f), c, MeshKind::Cylinder, XMFLOAT3(0, 0, 0), 0.4f));
        out.push_back(P(XMFLOAT3(0, 1.45f, 0), XMFLOAT3(0.34f, 0.36f, 0.34f), c, MeshKind::Sphere, XMFLOAT3(0, 0, 0), 0.5f));
        out.push_back(P(XMFLOAT3(0, 0.03f, 0), XMFLOAT3(0.8f, 0.05f, 0.8f), c, MeshKind::Cylinder, XMFLOAT3(0, 0, 0), 0.8f));
        return out;
    }

    // ------------------------------------------------------------------ profile and queue files

    bool Renderer::IsDestiny(std::wstring const& name)
    {
        return Lower(TrimText(name)) == L"destiny";
    }

    std::wstring Renderer::EffectiveAvatar() const
    {
        if (!m_avatarOverride.empty()) return m_avatarOverride;   // 1.43: the places gallery's pictures only
        if (m_profileName.empty() || m_profileAvatar.empty()) return L"xiro";              // a guest plays as XiRo
        if (m_profileAvatar == L"jaguar" && !IsDestiny(m_profileName)) return L"xiro";   // the jaguar is Destiny's alone
        return m_profileAvatar;
    }

    std::wstring Renderer::AvatarLabel(std::wstring const& avatar)
    {
        if (avatar == L"jaguar") return L"Jaguar";
        if (avatar == L"xiro") return L"XiRo robot";
        if (avatar == L"perro") return L"XiRo Perro (four-legged robot)";
        if (avatar.rfind(L"custom:", 0) == 0) return L"Your picture (" + avatar.substr(7) + L")";
        return avatar;
    }

    void Renderer::LoadProfile()
    {
        m_profileName.clear();
        m_profileAvatar.clear();
        try
        {
            std::wstring text = ReadTextFile(LocalFolder() + L"\\profile.txt");
            size_t pos = 0;
            while (pos < text.size())
            {
                size_t end = text.find(L'\n', pos);
                if (end == std::wstring::npos) end = text.size();
                std::wstring line = TrimText(text.substr(pos, end - pos));
                pos = end + 1;
                if (line.rfind(L"name=", 0) == 0) m_profileName = TrimText(line.substr(5)).substr(0, 24);
                else if (line.rfind(L"avatar=", 0) == 0) m_profileAvatar = TrimText(line.substr(7));
            }
        }
        catch (...) {}
        // 1.41: a profile with no Muse name is a guest, who plays as XiRo, and only Destiny keeps the jaguar.
        if (m_profileAvatar == L"jaguar" && !IsDestiny(m_profileName))
        {
            m_profileAvatar = m_profileName.empty() ? std::wstring() : std::wstring(L"xiro");
            XiCrash::Event("Profile: the jaguar is Destiny's; this player plays as XiRo.");
        }
        LoadQueue();
        // The first start (or a profile missing its name or avatar) asks for both.
        if (m_profileName.empty() || m_profileAvatar.empty()) OpenProfileSetup();
        XiCrash::Event("Profile: %s.", ProfileComplete() ? "set" : "not set yet");   // never the name itself
        LoadQuests();   // 1.41: this player's quest progress (XiRo's when no Muse name is set)
    }

    void Renderer::LoadQueue()
    {
        m_queue.clear();
        std::wstring path;
        try { path = LocalFolder() + L"\\queue.txt"; } catch (...) { return; }
        std::wstring text = ReadTextFile(path);
        if (text.empty())
        {
            // The first player in the queue (Xi, Dec 25): Destiny, with her jaguar.
            text = L"# XiWorld queue: one player per line, \"Muse name | avatar\". Only the Muse name and avatar are kept.\n"
                   L"Destiny | jaguar\n";
            WriteTextFile(path, text);
        }
        size_t pos = 0;
        while (pos < text.size())
        {
            size_t end = text.find(L'\n', pos);
            if (end == std::wstring::npos) end = text.size();
            std::wstring line = TrimText(text.substr(pos, end - pos));
            pos = end + 1;
            if (line.empty() || line[0] == L'#') continue;
            size_t bar = line.find(L'|');
            if (bar == std::wstring::npos) continue;                       // a name with no avatar isn't in the queue yet
            QueuedPlayer q{ TrimText(line.substr(0, bar)).substr(0, 24), TrimText(line.substr(bar + 1)) };
            if (q.name.empty() || q.avatar.empty()) continue;
            m_queue.push_back(q);
            if (m_queue.size() >= 16) break;
        }
    }

    void Renderer::SaveProfile()
    {
        try
        {
            std::wstring folder = LocalFolder();
            WriteTextFile(folder + L"\\profile.txt",
                L"# XiWorld player profile: only the Muse name and avatar.\nname=" + m_profileName + L"\navatar=" + m_profileAvatar + L"\n");
            // Join the queue (or update this player's avatar there).
            bool found = false;
            for (auto& q : m_queue)
                if (Lower(q.name) == Lower(m_profileName)) { q.avatar = m_profileAvatar; found = true; }
            if (!found) m_queue.push_back(QueuedPlayer{ m_profileName, m_profileAvatar });
            std::wstring text = L"# XiWorld queue: one player per line, \"Muse name | avatar\". Only the Muse name and avatar are kept.\n";
            for (auto const& q : m_queue) text += q.name + L" | " + q.avatar + L"\n";
            WriteTextFile(folder + L"\\queue.txt", text);
        }
        catch (...) {}
        XiCrash::Event("Profile saved and joined the queue.");
        m_avatarIcon = nullptr;   // the header picture follows the new avatar
        // 1.41: a new or changed player has their own quest progress.
        if (m_questPlayer != QuestPlayerKey())
        {
            CancelCourier();
            LoadQuests();
        }
        PlaceQueue();
    }

    std::wstring Renderer::PlayerTitleName() const
    {
        return m_profileName.empty() ? std::wstring(L"XiRo") : m_profileName;
    }

    // ------------------------------------------------------------------ the queue in Xi World

    void Renderer::PlaceQueue()
    {
        // Everyone in the queue stands in a row to the right of the start, facing it. The player's own entry is
        // their body, so it isn't stood there twice. Figures from last time are reused (never erased, so the
        // positions of other things in the list don't move); spare ones are hidden.
        std::vector<int> slots;
        for (int i = 0; i < static_cast<int>(m_objects.size()); ++i) if (m_objects[i].kind == ObjectKind::Avatar) slots.push_back(i);
        m_queueTags.clear();
        int slot = 0;
        for (auto const& q : m_queue)
        {
            if (!m_profileName.empty() && Lower(q.name) == Lower(m_profileName)) continue;
            if (slot >= 6) break;
            SceneObject o;
            o.kind = ObjectKind::Avatar;
            o.isStatic = true;
            o.gravity = false;
            o.position = XMFLOAT3(2.6f + 1.6f * slot, 0.0f, 3.6f - 0.4f * slot);
            o.yaw = -0.35f;   // turned toward where the player starts
            bool jaguar = q.avatar == L"jaguar" && IsDestiny(q.name);   // 1.41: the jaguar is Destiny's alone
            if (jaguar) o.pieces = JaguarPieces(true);
            else { o.pieces = HoloFigurePieces(); o.hologram = true; }
            ComputeBounds(o);
            if (slot < static_cast<int>(slots.size())) m_objects[static_cast<size_t>(slots[static_cast<size_t>(slot)])] = o;
            else m_objects.push_back(o);
            QueueTag tag{ q.name, XMFLOAT3(o.position.x, o.position.y + (jaguar ? 1.6f : 1.8f), o.position.z) };
            tag.badges = PlayerBadges(q.name);   // 1.41: badges they earned on this console or PC
            m_queueTags.push_back(tag);
            ++slot;
        }
        for (size_t k = static_cast<size_t>(slot); k < slots.size(); ++k)
        {
            auto& o = m_objects[static_cast<size_t>(slots[k])];
            o.pieces.clear();
            o.position = XMFLOAT3(0.0f, -100.0f, 0.0f);
            ComputeBounds(o);
        }
    }

    // Names above the queued players' heads, with any badges they earned (1.41).
    void Renderer::DrawQueueTags()
    {
        if (m_settings || m_gamebar || m_queueTags.empty()) return;
        for (auto const& t : m_queueTags) DrawNameTag(t.name, t.head, t.badges);
    }

    // ------------------------------------------------------------------ the profile picture in the header

    ID2D1Bitmap1* Renderer::AvatarIcon()
    {
        std::wstring avatar = EffectiveAvatar();   // 1.41: a guest shows no picture (XiRo); Destiny's picture is hers alone
        if (avatar == L"xiro" || avatar == L"perro") return nullptr;
        if (m_avatarIcon && m_avatarIconContext == m_d2dContext.get()) return m_avatarIcon.get();
        if (m_avatarIconFailed == avatar) return nullptr;
        m_avatarIcon = nullptr;
        try
        {
            com_ptr<IWICImagingFactory> wic;
            check_hresult(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(wic.put())));
            com_ptr<IWICBitmapDecoder> decoder;
            std::vector<uint8_t> bytes;
            com_ptr<IWICStream> stream;
            if (avatar == L"jaguar")
            {
                if (!ReadInstalledAsset(L"Assets\\destiny_avatar.png", bytes)) throw hresult_error(E_FAIL);
                check_hresult(wic->CreateStream(stream.put()));
                check_hresult(stream->InitializeFromMemory(bytes.data(), static_cast<DWORD>(bytes.size())));
                check_hresult(wic->CreateDecoderFromStream(stream.get(), nullptr, WICDecodeMetadataCacheOnLoad, decoder.put()));
            }
            else
            {
                std::wstring file = avatar.substr(7);
                if (file.find(L'\\') != std::wstring::npos || file.find(L'/') != std::wstring::npos || file.find(L"..") != std::wstring::npos)
                    throw hresult_error(E_INVALIDARG);
                check_hresult(wic->CreateDecoderFromFilename((LocalFolder() + L"\\Avatars\\" + file).c_str(), nullptr, GENERIC_READ,
                    WICDecodeMetadataCacheOnLoad, decoder.put()));
            }
            com_ptr<IWICBitmapFrameDecode> frame;
            check_hresult(decoder->GetFrame(0, frame.put()));
            com_ptr<IWICBitmapScaler> scaler;
            check_hresult(wic->CreateBitmapScaler(scaler.put()));
            check_hresult(scaler->Initialize(frame.get(), 128, 128, WICBitmapInterpolationModeFant));
            com_ptr<IWICFormatConverter> converter;
            check_hresult(wic->CreateFormatConverter(converter.put()));
            check_hresult(converter->Initialize(scaler.get(), GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom));
            D2D1_BITMAP_PROPERTIES1 props = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_NONE,
                D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
            check_hresult(m_d2dContext->CreateBitmapFromWicBitmap(converter.get(), &props, m_avatarIcon.put()));
            m_avatarIconContext = m_d2dContext.get();
            return m_avatarIcon.get();
        }
        catch (...)
        {
            m_avatarIconFailed = avatar;
            m_avatarIcon = nullptr;
            return nullptr;
        }
    }

    // ------------------------------------------------------------------ a picture avatar's own body (1.41)

    // The player's own picture as a texture, for the picture panel their body carries.
    ID3D11ShaderResourceView* Renderer::AvatarTexture()
    {
        std::wstring avatar = EffectiveAvatar();
        if (avatar.rfind(L"custom:", 0) != 0) return nullptr;
        if (m_avatarTex && m_avatarTexFor == avatar && m_avatarTexDevice == m_device.get()) return m_avatarTex.get();
        if (m_avatarTexFor == avatar && m_avatarTexDevice == m_device.get()) return nullptr;   // already failed
        m_avatarTex = nullptr;
        m_avatarTexFor = avatar;
        m_avatarTexDevice = m_device.get();
        try
        {
            std::wstring file = avatar.substr(7);
            if (file.find(L'\\') != std::wstring::npos || file.find(L'/') != std::wstring::npos || file.find(L"..") != std::wstring::npos)
                return nullptr;
            com_ptr<IWICImagingFactory> wic;
            check_hresult(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(wic.put())));
            com_ptr<IWICBitmapDecoder> decoder;
            check_hresult(wic->CreateDecoderFromFilename((LocalFolder() + L"\\Avatars\\" + file).c_str(), nullptr, GENERIC_READ,
                WICDecodeMetadataCacheOnLoad, decoder.put()));
            com_ptr<IWICBitmapFrameDecode> frame;
            check_hresult(decoder->GetFrame(0, frame.put()));
            com_ptr<IWICBitmapScaler> scaler;
            check_hresult(wic->CreateBitmapScaler(scaler.put()));
            check_hresult(scaler->Initialize(frame.get(), 256, 256, WICBitmapInterpolationModeFant));
            com_ptr<IWICFormatConverter> converter;
            check_hresult(wic->CreateFormatConverter(converter.put()));
            check_hresult(converter->Initialize(scaler.get(), GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom));
            std::vector<uint8_t> pixels(256 * 256 * 4);
            check_hresult(converter->CopyPixels(nullptr, 256 * 4, static_cast<UINT>(pixels.size()), pixels.data()));
            D3D11_TEXTURE2D_DESC td{};
            td.Width = 256; td.Height = 256; td.MipLevels = 1; td.ArraySize = 1;
            td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
            td.SampleDesc.Count = 1;
            td.Usage = D3D11_USAGE_IMMUTABLE;
            td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
            D3D11_SUBRESOURCE_DATA init{ pixels.data(), 256 * 4, 0 };
            com_ptr<ID3D11Texture2D> tex;
            check_hresult(m_device->CreateTexture2D(&td, &init, tex.put()));
            check_hresult(m_device->CreateShaderResourceView(tex.get(), nullptr, m_avatarTex.put()));
            return m_avatarTex.get();
        }
        catch (...)
        {
            m_avatarTex = nullptr;
            return nullptr;
        }
    }

    // A player whose avatar is their own picture walks Xi World as a hologram figure carrying that picture, turned
    // to the camera, so they always see themselves, not XiRo.
    void Renderer::DrawPictureBody()
    {
        struct QuadVertex { XMFLOAT3 position; XMFLOAT3 normal; XMFLOAT2 uv; };   // same layout as the renderer's vertices
        if (!m_avatarQuadVB)
        {
            const QuadVertex v[8] = {
                { { -0.5f, -0.5f, 0 }, { 0, 0, 1 }, { 0, 1 } }, { { 0.5f, -0.5f, 0 }, { 0, 0, 1 }, { 1, 1 } },
                { { 0.5f, 0.5f, 0 }, { 0, 0, 1 }, { 1, 0 } },   { { -0.5f, 0.5f, 0 }, { 0, 0, 1 }, { 0, 0 } },
                { { -0.5f, -0.5f, 0 }, { 0, 0, -1 }, { 1, 1 } }, { { 0.5f, -0.5f, 0 }, { 0, 0, -1 }, { 0, 1 } },
                { { 0.5f, 0.5f, 0 }, { 0, 0, -1 }, { 0, 0 } },   { { -0.5f, 0.5f, 0 }, { 0, 0, -1 }, { 1, 0 } },
            };
            const uint16_t idx[12] = { 0, 2, 1, 0, 3, 2, 4, 5, 6, 4, 6, 7 };
            D3D11_BUFFER_DESC bd{};
            bd.ByteWidth = sizeof(v); bd.Usage = D3D11_USAGE_IMMUTABLE; bd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
            D3D11_SUBRESOURCE_DATA init{ v, 0, 0 };
            if (FAILED(m_device->CreateBuffer(&bd, &init, m_avatarQuadVB.put()))) return;
            bd.ByteWidth = sizeof(idx); bd.BindFlags = D3D11_BIND_INDEX_BUFFER;
            init.pSysMem = idx;
            if (FAILED(m_device->CreateBuffer(&bd, &init, m_avatarQuadIB.put()))) { m_avatarQuadVB = nullptr; return; }
        }
        ID3D11ShaderResourceView* white = m_whiteTexture.get();
        float step = std::fabs(std::sin(m_time * 9.0f)) * 0.04f * std::min(1.0f, m_moveAmount);
        XMMATRIX base = XMMatrixTranslation(0.0f, step, 0.0f) * RobotBase();
        for (auto const& p : HoloFigurePieces())
        {
            if (p.mesh == MeshKind::Sphere) continue;   // the picture is the head
            ID3D11Buffer* vb = p.mesh == MeshKind::Cylinder ? m_cylVB.get() : m_cubeVB.get();
            ID3D11Buffer* ib = p.mesh == MeshKind::Cylinder ? m_cylIB.get() : m_cubeIB.get();
            UINT count = p.mesh == MeshKind::Cylinder ? m_cylIndexCount : m_cubeIndexCount;
            XMMATRIX world = XMMatrixScaling(p.scale.x, p.scale.y, p.scale.z) * XMMatrixTranslation(p.localPos.x, p.localPos.y, p.localPos.z) * base;
            DrawMesh(vb, ib, DXGI_FORMAT_R16_UINT, 0, count, world, p.color, p.emissive + 0.3f, 0.0f, white);
        }
        float crouch = 1.0f - 0.3f * m_crouch;
        XMFLOAT3 head(m_playerPos.x, m_playerPos.y + 1.68f * crouch + step, m_playerPos.z);
        float yaw = std::atan2(m_eyePos.x - head.x, m_eyePos.z - head.z);
        XMMATRIX face = XMMatrixRotationY(yaw) * XMMatrixTranslation(head.x, head.y, head.z);
        DrawMesh(m_cubeVB.get(), m_cubeIB.get(), DXGI_FORMAT_R16_UINT, 0, m_cubeIndexCount,
                 XMMatrixScaling(0.78f, 0.78f, 0.03f) * XMMatrixTranslation(0, 0, -0.02f) * face, XMFLOAT3(1.0f, 0.78f, 0.3f), 0.8f, 0.0f, white);   // gold frame
        if (ID3D11ShaderResourceView* pic = AvatarTexture())
            DrawMesh(m_avatarQuadVB.get(), m_avatarQuadIB.get(), DXGI_FORMAT_R16_UINT, 0, 12,
                     XMMatrixScaling(0.7f, 0.7f, 1.0f) * face, XMFLOAT3(1, 1, 1), 0.0f, 5.0f, pic);   // 5: the picture as it is, unlit
    }

    // ------------------------------------------------------------------ setting up the profile

    void Renderer::OpenProfileSetup()
    {
        m_profileSetup = true;
        m_profileStep = 0;
        m_profileTyped = m_profileName;
        m_profileMessage.clear();
        // The avatars to choose from: the stock XiRo robot, then any pictures in the Avatars folder.
        m_profileChoices = { L"xiro", L"perro" };   // 1.43: XiRo Perro, the four-legged robot, for anyone
        try
        {
            std::wstring folder = LocalFolder() + L"\\Avatars";
            CreateDirectoryW(folder.c_str(), nullptr);
            WIN32_FIND_DATAW fd{};
            HANDLE h = FindFirstFileW((folder + L"\\*").c_str(), &fd);
            if (h != INVALID_HANDLE_VALUE)
            {
                do
                {
                    if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
                    std::wstring n = Lower(fd.cFileName);
                    auto ends = [&](const wchar_t* e) { size_t l = wcslen(e); return n.size() > l && n.compare(n.size() - l, l, e) == 0; };
                    if (ends(L".png") || ends(L".jpg") || ends(L".jpeg") || ends(L".bmp"))
                        m_profileChoices.push_back(std::wstring(L"custom:") + fd.cFileName);
                } while (FindNextFileW(h, &fd) && m_profileChoices.size() < 9);
                FindClose(h);
            }
        }
        catch (...) {}
        m_profileChoice = 0;
    }

    void Renderer::CloseProfileSetup()
    {
        m_profileSetup = false;
        m_keys.SetTyping(false);
    }

    void Renderer::ProfileTypeChar(wchar_t c)
    {
        if (!m_profileSetup || m_profileStep != 0) return;
        if (c == 8) { if (!m_profileTyped.empty()) m_profileTyped.pop_back(); }
        else if (c == 13) ProfileNameDone();
        else if (c == 27) { CloseProfileSetup(); }
        else if (c >= 32 && c != L'|' && c != L'=' && m_profileTyped.size() < 24) m_profileTyped += c;
    }

    void Renderer::ProfileNameDone()
    {
        std::wstring name = TrimText(m_profileTyped);
        if (name.empty()) { m_profileMessage = L"Type your Muse name first."; return; }
        m_profileTyped = name;
        m_profileStep = 1;
        m_profileMessage.clear();
        // 1.41: the jaguar is only ever offered to Destiny; every other name starts on the XiRo robot.
        m_profileChoices.erase(std::remove(m_profileChoices.begin(), m_profileChoices.end(), std::wstring(L"jaguar")), m_profileChoices.end());
        m_profileChoice = 0;
        // A player already in the queue under this Muse name keeps their avatar (Destiny gets her jaguar).
        for (auto const& q : m_queue)
            if (Lower(q.name) == Lower(name) && (q.avatar != L"jaguar" || IsDestiny(name)))
            {
                if (std::find(m_profileChoices.begin(), m_profileChoices.end(), q.avatar) == m_profileChoices.end())
                    m_profileChoices.insert(m_profileChoices.begin(), q.avatar);
                m_profileChoice = static_cast<int>(std::find(m_profileChoices.begin(), m_profileChoices.end(), q.avatar) - m_profileChoices.begin());
            }
        // The last avatar is kept only when the same player types their own name again (a new name doesn't inherit it).
        if (!m_profileAvatar.empty() && Lower(name) == Lower(m_profileName) && (m_profileAvatar != L"jaguar" || IsDestiny(name)))
        {
            auto it = std::find(m_profileChoices.begin(), m_profileChoices.end(), m_profileAvatar);
            if (it == m_profileChoices.end()) { m_profileChoices.insert(m_profileChoices.begin(), m_profileAvatar); m_profileChoice = 0; }
            else m_profileChoice = static_cast<int>(it - m_profileChoices.begin());
        }
    }

    void Renderer::UpdateProfileSetup(GamepadReading const& r, GamepadButtons previous)
    {
        auto pressed = [&](GamepadButtons b) { return (r.Buttons & b) == b && (previous & b) != b; };
        if (m_profileStep == 0)
        {
            if (pressed(GamepadButtons::A)) ProfileNameDone();
            else if (pressed(GamepadButtons::B)) CloseProfileSetup();
            return;
        }
        int count = static_cast<int>(m_profileChoices.size());
        if (pressed(GamepadButtons::DPadLeft) || pressed(GamepadButtons::DPadUp)) m_profileChoice = (m_profileChoice + count - 1) % count;
        if (pressed(GamepadButtons::DPadRight) || pressed(GamepadButtons::DPadDown)) m_profileChoice = (m_profileChoice + 1) % count;
        if (pressed(GamepadButtons::B)) { m_profileStep = 0; return; }
        if (pressed(GamepadButtons::A) || pressed(GamepadButtons::Menu))
        {
            m_profileName = m_profileTyped;
            m_profileAvatar = m_profileChoices[static_cast<size_t>(std::clamp(m_profileChoice, 0, count - 1))];
            SaveProfile();
            CloseProfileSetup();
            m_actionLabel = L"Profile saved: you're in the queue";
            m_actionLabelTime = 2.5f;
            Say(m_profileName + L" is in Xi World.");
        }
    }

    void Renderer::DrawProfileSetup()
    {
        float w = static_cast<float>(m_width), h = static_cast<float>(m_height);
        float bw = std::min(760.0f, w - 40.0f), bh = 330.0f;
        float x = (w - bw) * 0.5f, y = std::max(20.0f, h * 0.22f);
        D2D1_ROUNDED_RECT box = D2D1::RoundedRect(D2D1::RectF(x, y, x + bw, y + bh), 16.0f, 16.0f);
        m_d2dContext->FillRoundedRectangle(box, m_panelBrush.get());
        m_d2dContext->DrawRoundedRectangle(box, m_accentBrush.get(), 2.0f);
        auto text = [&](std::wstring const& s, float ty, IDWriteTextFormat* f, ID2D1Brush* b, float th = 40.0f)
        {
            m_d2dContext->DrawText(s.c_str(), static_cast<UINT32>(s.size()), f, D2D1::RectF(x + 28, ty, x + bw - 28, ty + th), b);
        };
        text(L"Your XiWorld profile", y + 18, m_titleFormat.get(), m_accentBrush.get(), 50.0f);
        text(L"Only your Muse name and avatar are kept. Both are needed to join the queue.", y + 72, m_textFormat.get(), m_textBrush.get(), 56.0f);
        if (m_profileStep == 0)
        {
            text(L"1. Type your Muse name, then press Enter.", y + 132, m_textFormat.get(), m_textBrush.get());
            D2D1_RECT_F field = D2D1::RectF(x + 28, y + 172, x + bw - 28, y + 222);
            m_d2dContext->DrawRectangle(field, m_accentBrush.get(), 2.0f);
            bool caret = std::fmod(m_time, 1.0f) < 0.55f;
            std::wstring shown = m_profileTyped + (caret ? L"|" : L"");
            m_d2dContext->DrawText(shown.c_str(), static_cast<UINT32>(shown.size()), m_titleFormat.get(),
                D2D1::RectF(field.left + 12, field.top + 2, field.right - 12, field.bottom), m_textBrush.get());
            text(m_profileMessage.empty() ? std::wstring(L"Esc or B: later (the header shows XiRo until then).   F2 changes it any time.") : m_profileMessage,
                 y + 240, m_textFormat.get(), m_profileMessage.empty() ? m_textBrush.get() : m_lockBrush.get(), 60.0f);
        }
        else
        {
            text(L"2. Pick your avatar for " + m_profileTyped + L", then press A or Enter.", y + 132, m_textFormat.get(), m_textBrush.get());
            std::wstring choice = m_profileChoices.empty() ? std::wstring() : AvatarLabel(m_profileChoices[static_cast<size_t>(m_profileChoice)]);
            std::wstring line = L"\u25C0  " + choice + L"  \u25B6";
            text(line, y + 178, m_titleFormat.get(), m_accentBrush.get(), 50.0f);
            text(L"Left and right choose. B goes back. For your own picture, put it in the Avatars folder of the game's folder first.",
                 y + 240, m_textFormat.get(), m_textBrush.get(), 60.0f);
        }
    }
}

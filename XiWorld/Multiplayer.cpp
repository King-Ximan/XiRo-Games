// © 2026 King Ximan. All rights reserved.
// XiWorld 1.42 - multiplayer: players in one private room see each other walk around Xi World live, wave and
// talk with quick phrases, build the street together, and watch the plaza theatre in sync.
//
// Everyone is always themselves: their own Muse name and avatar from their profile (XiRo when no Muse name is set).
// Only the Muse name, the avatar (a picture avatar as a 128 x 128 picture) and where the player is go to the room.
//
//   Open:   Gamebar > Multiplayer, or F4 on a keyboard.
//   Main world: everyone in Xi World together, in groups of up to 24 who see each other. A Muse name belongs to the
//           first device that uses it there (a private key in multiplayer.txt); a one-time code moves it. Picture
//           avatars show to others once Xi approves them. Xi's owner key (world_admin_key) opens the owner tools.
//   Rooms:  Make a private room (you're its host) or join one with its 6-letter code. Up to 12 players.
//   No building in multiplayer (Xi, Dec 29): the city menu is off and your own street is put away until you leave.
//           Building happens in the Builder. (The shared-street code below stays for a shared Builder lab later.)
//   Theatre: the XiWorld Theatre on the plaza (east side). One shared clock: everyone sees the same moment.
//           The host (or whoever the host gives it to) picks the video and plays or pauses it.
//
// The room server is server/xiworld-rooms (a Cloudflare Worker); its address is in multiplayer.txt in the game's
// folder. docs/MULTIPLAYER.md has the messages.
#include "pch.h"
#include "Renderer.h"
#include "NetRoom.h"
#include <objbase.h>
#include <wincodec.h>
#include <set>
#include <random>
#include <winrt/Windows.Data.Json.h>
#include <winrt/Windows.Security.Cryptography.h>

using namespace DirectX;
using namespace winrt;
using namespace winrt::Windows::Gaming::Input;
using namespace winrt::Windows::Data::Json;

namespace
{
    constexpr float ModeSolid = 0.0f;
    constexpr float ModeVideo = 5.0f;     // PixelShader.hlsl: theater video
    constexpr float ModePicture = 5.0f;   // a picture as it is, unlit (as DrawPictureBody)

    bool Has(GamepadButtons state, GamepadButtons button) { return (state & button) == button; }

    // The room server's address (live since Dec 31, 2026); multiplayer.txt can change it.
    // 1.43.1: the workers.dev address, because Bot Fight Mode on jdhbt.com turns away clients that aren't browsers.
    const wchar_t* DefaultServer = L"https://xiworld-rooms.nikolasolutionsllc.workers.dev";
    // 1.43.0 saved this address into multiplayer.txt on first start; 1.43.1 moves it to DefaultServer.
    const wchar_t* OldDefaultServer = L"https://xiworld-rooms.jdhbt.com";

    // The XiWorld Theatre on the plaza, east side of Xi World (clear of the quests).
    const XMFLOAT3 TheatreCentre(46.0f, 0.0f, -12.0f);
    constexpr float ScreenX = 54.0f;           // the screen stands here, facing west (toward the start)
    constexpr float ScreenW = 12.0f;
    constexpr float ScreenH = 6.75f;
    constexpr float ScreenBottom = 1.6f;

    const XMFLOAT3 Cyan(0.1f, 0.9f, 1.0f);
    const XMFLOAT3 Gold(1.0f, 0.78f, 0.25f);
    const XMFLOAT3 Plum(0.32f, 0.08f, 0.22f);
    const XMFLOAT3 Seat(0.62f, 0.08f, 0.12f);
    const XMFLOAT3 Dark(0.05f, 0.06f, 0.09f);

    XMMATRIX PieceMatrixMp(XiWorld::Piece const& p)
    {
        return XMMatrixScaling(p.scale.x, p.scale.y, p.scale.z) *
               XMMatrixRotationRollPitchYaw(p.localRot.x, p.localRot.y, p.localRot.z) *
               XMMatrixTranslation(p.localPos.x, p.localPos.y, p.localPos.z);
    }

    std::wstring Str(JsonObject const& o, const wchar_t* key)
    {
        try { auto v = o.TryLookup(key); if (v && v.ValueType() == JsonValueType::String) return std::wstring(v.GetString().c_str()); } catch (...) {}
        return {};
    }
    double Num(JsonObject const& o, const wchar_t* key, double fallback = 0.0)
    {
        try { auto v = o.TryLookup(key); if (v && v.ValueType() == JsonValueType::Number) return v.GetNumber(); } catch (...) {}
        return fallback;
    }
    bool Bool(JsonObject const& o, const wchar_t* key)
    {
        try { auto v = o.TryLookup(key); if (v && v.ValueType() == JsonValueType::Boolean) return v.GetBoolean(); } catch (...) {}
        return false;
    }
    JsonObject Obj(JsonObject const& o, const wchar_t* key)
    {
        try { auto v = o.TryLookup(key); if (v && v.ValueType() == JsonValueType::Object) return v.GetObject(); } catch (...) {}
        return nullptr;
    }
    JsonArray Arr(JsonObject const& o, const wchar_t* key)
    {
        try { auto v = o.TryLookup(key); if (v && v.ValueType() == JsonValueType::Array) return v.GetArray(); } catch (...) {}
        return nullptr;
    }
    bool Vec(JsonObject const& o, const wchar_t* key, XMFLOAT3& out)
    {
        JsonArray a = Arr(o, key);
        if (!a || a.Size() != 3) return false;
        try { out = XMFLOAT3(static_cast<float>(a.GetNumberAt(0)), static_cast<float>(a.GetNumberAt(1)), static_cast<float>(a.GetNumberAt(2))); return true; }
        catch (...) { return false; }
    }

    std::string Num3(XMFLOAT3 p)
    {
        char buf[96];
        sprintf_s(buf, "[%.3f,%.3f,%.3f]", p.x, p.y, p.z);
        return buf;
    }

    std::wstring MpTrim(std::wstring s)
    {
        while (!s.empty() && iswspace(s.front())) s.erase(s.begin());
        while (!s.empty() && iswspace(s.back())) s.pop_back();
        return s;
    }

    const wchar_t* CodeLetters = L"ABCDEFGHJKMNPQRSTUVWXYZ23456789";

    const wchar_t* EmoteNames[] = { L"wave", L"cheer", L"dance", L"point", L"bow" };
    const wchar_t* EmoteWords[] = { L"Wave", L"Cheer", L"Dance", L"Point", L"Bow" };
    const wchar_t* EmoteDoing[] = { L"waves", L"cheers", L"dances", L"points", L"bows" };
    const wchar_t* DefaultPhrases[] = { L"Hi!", L"Follow me", L"Nice one!", L"Come watch", L"Over here",
                                        L"Thank you", L"Good game", L"Be right back", L"Let's go!", L"Bye!" };
    const wchar_t* ReportWhy[] = { L"name", L"picture", L"griefing", L"bothering", L"other" };
    const wchar_t* ReportWords[] = { L"Their name", L"Their picture", L"Wrecking builds", L"Bothering people", L"Something else" };

    // Panel rows.
    enum MpAction
    {
        ActMake, ActJoin, ActServer, ActClose, ActEmote, ActPhrase, ActPlayers, ActPlayer, ActTheatre, ActGoTheatre,
        ActPlayPause, ActBack10, ActFwd10, ActStop, ActPickVideo, ActAsk, ActLock, ActResetStreet, ActLeave,
        ActBackPage, ActHi5, ActGoTo, ActMute, ActReport, ActReportWhy, ActKick, ActGive, ActVideo, ActAskVideo, ActPlayAsked,
        ActWorld, ActWorldFriend, ActNameCode, ActUseNameCode, ActAdmin, ActApprove, ActDecline, ActBlock, ActMod,
        ActVoice, ActVoiceMode, ActVoiceMute
    };
}

namespace XiWorld
{
    // ------------------------------------------------------------------ settings file

    void Renderer::LoadMpSettings()
    {
        if (m_mpSettingsLoaded) return;
        m_mpSettingsLoaded = true;
        m_mpServer = DefaultServer;
        struct KeyMaker
        {
            static std::wstring Make()
            {
                std::random_device rd;
                std::mt19937_64 gen((static_cast<uint64_t>(rd()) << 32) ^ rd() ^ static_cast<uint64_t>(GetTickCount64()));
                const wchar_t* letters = L"abcdefghijkmnpqrstuvwxyz23456789";
                std::wstring k;
                for (int i = 0; i < 32; ++i) k += letters[gen() % 32];
                return k;
            }
        };
        try
        {
            std::wstring path = LocalFolder() + L"\\multiplayer.txt";
            FILE* f = nullptr;
            if (_wfopen_s(&f, path.c_str(), L"rb") != 0 || !f)
            {
                m_mpDeviceKey = KeyMaker::Make();   // a first start: this copy's own key for its Muse name
                SaveMpSettings();
                return;
            }
            std::string bytes;
            char buf[4096];
            size_t n;
            while ((n = fread(buf, 1, sizeof(buf), f)) > 0 && bytes.size() < 65536) bytes.append(buf, n);
            fclose(f);
            std::wstring text = Wide(bytes);
            size_t start = 0;
            while (start <= text.size())
            {
                size_t end = text.find(L'\n', start);
                std::wstring line = MpTrim(text.substr(start, end == std::wstring::npos ? std::wstring::npos : end - start));
                start = end == std::wstring::npos ? text.size() + 1 : end + 1;
                if (line.empty() || line[0] == L'#') continue;
                size_t eq = line.find(L'=');
                if (eq == std::wstring::npos) continue;
                std::wstring key = MpTrim(line.substr(0, eq)), value = MpTrim(line.substr(eq + 1));
                if (key == L"server" && (value.rfind(L"https://", 0) == 0 || value.rfind(L"http://127.0.0.1", 0) == 0 || value.rfind(L"http://localhost", 0) == 0))
                    m_mpServer = value;
                else if (key == L"last" && value.size() == 6) m_mpLastCode = value;
                else if (key == L"device" && value.size() >= 16) m_mpDeviceKey = value;
                else if (key == L"world_admin_key") m_mpAdminKey = value;
                else if (key.rfind(L"host.", 0) == 0 && key.size() == 11) m_mpHostKeys[key.substr(5)] = value;
            }
            if (m_mpServer == OldDefaultServer) { m_mpServer = DefaultServer; SaveMpSettings(); }
            if (m_mpDeviceKey.empty()) { m_mpDeviceKey = KeyMaker::Make(); SaveMpSettings(); }
        }
        catch (...) {}
        if (m_mpDeviceKey.empty()) { m_mpDeviceKey = KeyMaker::Make(); SaveMpSettings(); }
    }

    void Renderer::SaveMpSettings()
    {
        try
        {
            std::wstring text =
                L"# XiWorld multiplayer (1.42). server = the XiWorld room server; last = the last room you joined;\n"
                L"# host.<CODE> = the key that makes you the host of a room you made (keep it to yourself).\n";
            text += L"server=" + m_mpServer + L"\n";
            if (!m_mpLastCode.empty()) text += L"last=" + m_mpLastCode + L"\n";
            text += L"# device = this device's private key: it keeps your Muse name yours on the main world. Don't share it.\n";
            text += L"device=" + m_mpDeviceKey + L"\n";
            if (!m_mpAdminKey.empty()) text += L"world_admin_key=" + m_mpAdminKey + L"\n";
            for (auto const& [code, key] : m_mpHostKeys) text += L"host." + code + L"=" + key + L"\n";
            std::string bytes = Utf8(text);
            std::wstring path = LocalFolder() + L"\\multiplayer.txt";
            FILE* f = nullptr;
            if (_wfopen_s(&f, path.c_str(), L"wb") != 0 || !f) return;
            fwrite(bytes.data(), 1, bytes.size(), f);
            fclose(f);
        }
        catch (...) {}
    }

    // ------------------------------------------------------------------ joining and leaving

    bool Renderer::MpInRoom() const { return m_mpLink && m_mpJoined; }

    void Renderer::MpCreateRoom()
    {
        LoadMpSettings();
        if (m_mpCreating.valid()) return;
        m_mpStatus = L"Making a room\u2026";
        XiCrash::Event("Multiplayer: making a room.");
        m_mpCreating = CreateRoom(m_mpServer);
    }

    void Renderer::MpJoin(std::wstring const& code, std::wstring const& hostKey)
    {
        LoadMpSettings();
        MpLeave(nullptr);
        m_mpJoiningWorld = false;
        m_mpCode = code;
        m_mpHostKey = hostKey;
        if (m_mpHostKey.empty())
        {
            auto it = m_mpHostKeys.find(code);
            if (it != m_mpHostKeys.end()) m_mpHostKey = it->second;
        }
        m_mpLink = std::make_unique<RoomLink>();
        m_mpLink->Connect(RoomSocketUrl(m_mpServer, code));
        m_mpJoined = false;
        m_mpHelloSent = false;
        m_mpStatus = L"Joining room " + code + L"\u2026";
        m_mpClock.Reset();
        m_mpPings = 0;
        m_mpPingTimer = 0.0f;
        XiCrash::EventW(L"Multiplayer: joining room %ls.", code.c_str());
    }

    void Renderer::MpJoinWorld(std::wstring const& friendName)
    {
        LoadMpSettings();
        MpLeave(nullptr);
        m_mpCode.clear();
        m_mpHostKey.clear();
        m_mpJoiningWorld = true;
        std::wstring b = m_mpServer;
        while (!b.empty() && b.back() == L'/') b.pop_back();
        if (b.rfind(L"https://", 0) == 0) b = L"wss://" + b.substr(8);
        else if (b.rfind(L"http://", 0) == 0) b = L"ws://" + b.substr(7);
        std::wstring url = b + L"/world/ws";
        if (!friendName.empty()) url += L"?near=" + std::wstring(winrt::Windows::Foundation::Uri::EscapeComponent(friendName).c_str());
        m_mpLink = std::make_unique<RoomLink>();
        m_mpLink->Connect(url);
        m_mpJoined = false;
        m_mpHelloSent = false;
        m_mpStatus = L"Joining the main world\u2026";
        m_mpClock.Reset();
        m_mpPings = 0;
        m_mpPingTimer = 0.0f;
        XiCrash::Event("Multiplayer: joining the main world.");
    }

    void Renderer::MpVoiceGoTo(std::wstring const& heard)
    {
        if (!MpInRoom()) { m_pendingReply = L"Join the main world or a room first, then I can take you to a player."; return; }
        std::wstring words = heard;
        for (auto& c : words) c = static_cast<wchar_t>(towlower(c));
        RemotePlayer const* best = nullptr;
        size_t bestLen = 0;
        for (auto const& [id, p] : m_mpPlayers)
        {
            std::wstring n = p.name;
            for (auto& c : n) c = static_cast<wchar_t>(towlower(c));
            if (!n.empty() && n.size() > bestLen && words.find(n) != std::wstring::npos) { best = &p; bestLen = n.size(); }
        }
        if (!best) { m_pendingReply = L"I don't see that player here."; return; }
        BeginGameTask(TaskKind::GoTo, best->name.c_str());
        SetTaskGoal(XMFLOAT3(best->pos.x, 0.0f, best->pos.z), 1.8f);
        m_pendingReply = L"Going to " + best->name + L".";
        XiCrash::EventW(L"Multiplayer: voice, going to %ls.", best->name.c_str());
    }

    void Renderer::MpLeave(const wchar_t* why)
    {
        if (!m_mpLink) return;
        bool wasJoined = m_mpJoined;
        m_mpLink->Close();
        m_mpLink.reset();
        m_mpJoined = false;
        m_mpHost = false;
        m_mpWorld = false;
        m_mpAdmin = false;
        m_mpPlayers.clear();
        // The room's street goes; your own street comes back.
        for (int i = static_cast<int>(m_objects.size()) - 1; i >= 0; --i)
        {
            auto const& o = m_objects[static_cast<size_t>(i)];
            if (o.kind != ObjectKind::City) continue;
            if (m_mpObjToPiece.count(o.id) || m_mpPending.count(o.id)) RemoveObject(i);
        }
        for (auto& o : m_mpStash) m_objects.push_back(o);
        m_mpStash.clear();
        m_mpPieces.clear();
        m_mpPieceToObj.clear();
        m_mpObjToPiece.clear();
        m_mpPending.clear();
        m_mpAwait.clear();
        m_cityUndo.clear();
        m_citySelected = 0;
        m_mpTheatre = MpTheatreState{};
        m_plazaLoaded.clear();
        try { m_plazaTheater.Close(); } catch (...) {}
        if (wasJoined)
        {
            XiCrash::Event("Multiplayer: left the room.");
            if (why) QuestToast(why, 3.0f);
        }
    }

    // ------------------------------------------------------------------ the player's own picture

    // A picture avatar goes to the room as a 128 x 128 PNG (base64), so the others see the player as themselves.
    std::string Renderer::MpOwnPicture()
    {
        std::wstring avatar = EffectiveAvatar();
        if (avatar.rfind(L"custom:", 0) != 0) return {};
        try
        {
            std::wstring file = avatar.substr(7);
            if (file.find(L'\\') != std::wstring::npos || file.find(L'/') != std::wstring::npos || file.find(L"..") != std::wstring::npos) return {};
            com_ptr<IWICImagingFactory> wic;
            check_hresult(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(wic.put())));
            com_ptr<IWICBitmapDecoder> decoder;
            check_hresult(wic->CreateDecoderFromFilename((LocalFolder() + L"\\Avatars\\" + file).c_str(), nullptr, GENERIC_READ,
                WICDecodeMetadataCacheOnLoad, decoder.put()));
            com_ptr<IWICBitmapFrameDecode> frame;
            check_hresult(decoder->GetFrame(0, frame.put()));
            com_ptr<IWICBitmapScaler> scaler;
            check_hresult(wic->CreateBitmapScaler(scaler.put()));
            check_hresult(scaler->Initialize(frame.get(), 128, 128, WICBitmapInterpolationModeFant));
            com_ptr<IWICFormatConverter> converter;
            check_hresult(wic->CreateFormatConverter(converter.put()));
            check_hresult(converter->Initialize(scaler.get(), GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom));
            com_ptr<IStream> stream;
            check_hresult(CreateStreamOnHGlobal(nullptr, TRUE, stream.put()));
            com_ptr<IWICBitmapEncoder> encoder;
            check_hresult(wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, encoder.put()));
            check_hresult(encoder->Initialize(stream.get(), WICBitmapEncoderNoCache));
            com_ptr<IWICBitmapFrameEncode> out;
            check_hresult(encoder->CreateNewFrame(out.put(), nullptr));
            check_hresult(out->Initialize(nullptr));
            check_hresult(out->SetSize(128, 128));
            WICPixelFormatGUID format = GUID_WICPixelFormat32bppBGRA;
            check_hresult(out->SetPixelFormat(&format));
            check_hresult(out->WriteSource(converter.get(), nullptr));
            check_hresult(out->Commit());
            check_hresult(encoder->Commit());
            HGLOBAL global = nullptr;
            check_hresult(GetHGlobalFromStream(stream.get(), &global));
            STATSTG stat{};
            check_hresult(stream->Stat(&stat, STATFLAG_NONAME));
            size_t size = static_cast<size_t>(stat.cbSize.QuadPart);
            if (size == 0 || size > 48000) return {};   // the room takes up to 64 KB of base64
            std::vector<uint8_t> bytes(size);
            void* data = GlobalLock(global);
            if (!data) return {};
            memcpy(bytes.data(), data, size);
            GlobalUnlock(global);
            auto buffer = winrt::Windows::Security::Cryptography::CryptographicBuffer::CreateFromByteArray(bytes);
            return to_string(winrt::Windows::Security::Cryptography::CryptographicBuffer::EncodeToBase64String(buffer));
        }
        catch (...) { return {}; }
    }

    ID3D11ShaderResourceView* Renderer::MpPictureTexture(RemotePlayer& p)
    {
        if (p.picTex) return p.picTex.get();
        if (p.picTried || p.pic.empty()) return nullptr;
        p.picTried = true;
        try
        {
            auto buffer = winrt::Windows::Security::Cryptography::CryptographicBuffer::DecodeFromBase64String(to_hstring(p.pic));
            com_array<uint8_t> bytes;
            winrt::Windows::Security::Cryptography::CryptographicBuffer::CopyToByteArray(buffer, bytes);
            if (bytes.size() == 0 || bytes.size() > 60000) return nullptr;
            com_ptr<IWICImagingFactory> wic;
            check_hresult(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(wic.put())));
            com_ptr<IWICStream> stream;
            check_hresult(wic->CreateStream(stream.put()));
            check_hresult(stream->InitializeFromMemory(bytes.data(), static_cast<DWORD>(bytes.size())));
            com_ptr<IWICBitmapDecoder> decoder;
            check_hresult(wic->CreateDecoderFromStream(stream.get(), nullptr, WICDecodeMetadataCacheOnLoad, decoder.put()));
            com_ptr<IWICBitmapFrameDecode> frame;
            check_hresult(decoder->GetFrame(0, frame.put()));
            com_ptr<IWICBitmapScaler> scaler;
            check_hresult(wic->CreateBitmapScaler(scaler.put()));
            check_hresult(scaler->Initialize(frame.get(), 128, 128, WICBitmapInterpolationModeFant));
            com_ptr<IWICFormatConverter> converter;
            check_hresult(wic->CreateFormatConverter(converter.put()));
            check_hresult(converter->Initialize(scaler.get(), GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom));
            std::vector<uint8_t> pixels(128 * 128 * 4);
            check_hresult(converter->CopyPixels(nullptr, 128 * 4, static_cast<UINT>(pixels.size()), pixels.data()));
            D3D11_TEXTURE2D_DESC td{};
            td.Width = 128; td.Height = 128; td.MipLevels = 1; td.ArraySize = 1;
            td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
            td.SampleDesc.Count = 1;
            td.Usage = D3D11_USAGE_IMMUTABLE;
            td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
            D3D11_SUBRESOURCE_DATA init{ pixels.data(), 128 * 4, 0 };
            com_ptr<ID3D11Texture2D> tex;
            check_hresult(m_device->CreateTexture2D(&td, &init, tex.put()));
            check_hresult(m_device->CreateShaderResourceView(tex.get(), nullptr, p.picTex.put()));
            return p.picTex.get();
        }
        catch (...) { return nullptr; }
    }

    // ------------------------------------------------------------------ every frame

    void Renderer::MpUpdate(float dt)
    {
        if (m_mpSelfTest) MpSelfTestStep(dt);

        // A room being made: join it as its host once the server answers.
        if (m_mpCreating.valid() && m_mpCreating.wait_for(std::chrono::seconds(0)) == std::future_status::ready)
        {
            CreatedRoom made = m_mpCreating.get();
            if (made.ok)
            {
                m_mpHostKeys[made.code] = made.hostKey;
                m_mpLastCode = made.code;
                SaveMpSettings();
                MpJoin(made.code, made.hostKey);
            }
            else m_mpStatus = made.error;
        }

        MpTickTimers(dt);
        MpTickRejoin(dt);
        UpdatePlazaTheatre(dt);
        if (!m_mpLink) return;

        auto state = m_mpLink->GetState();
        if (state == RoomLink::State::Open && !m_mpHelloSent)
        {
            m_mpHelloSent = true;
            std::string hello = "{\"t\":\"hello\",\"v\":1,\"name\":" + JsonText(m_profileName) +
                ",\"avatar\":" + JsonText(EffectiveAvatar());
            if (!m_mpHostKey.empty()) hello += ",\"hostKey\":" + JsonText(m_mpHostKey);
            if (m_mpJoiningWorld)
            {
                hello += ",\"key\":" + JsonText(m_mpDeviceKey);
                if (!m_mpAdminKey.empty()) hello += ",\"adminKey\":" + JsonText(m_mpAdminKey);
                if (!m_mpTransfer.empty()) hello += ",\"transfer\":" + JsonText(m_mpTransfer);
            }
            std::string pic = MpOwnPicture();
            if (!pic.empty()) hello += ",\"pic\":\"" + pic + "\"";
            hello += "}";
            m_mpLink->Send(hello);
        }

        std::string message;
        int handled = 0;
        while (handled < 400 && m_mpLink && m_mpLink->Poll(message, &m_mpArrivedMs)) { MpHandle(message); ++handled; }
        if (!m_mpLink) return;

        if (m_mpLink->GetState() == RoomLink::State::Closed)
        {
            uint16_t code = m_mpLink->CloseCode();
            std::wstring error = m_mpLink->Error();
            if (m_mpRefusalCode == L"name-taken") m_mpNeedNameCode = true;
            bool wasJoined = m_mpJoined;
            std::wstring room = m_mpCode, key = m_mpHostKey;
            bool world = m_mpJoiningWorld;
            if (!m_mpRefusal.empty()) error = m_mpRefusal;
            MpLeave(nullptr);
            m_mpRefusal.clear();
            // A dropped connection tries again by itself (the server keeps the room); a refusal doesn't.
            if (wasJoined && (code == 0 || code == 1001 || code == 1006 || code == 1011) && m_mpRetries < 5)
            {
                ++m_mpRetries;
                m_mpRejoinTimer = 1.5f * m_mpRetries;
                m_mpRejoinCode = world ? std::wstring(L"*world*") : room;
                m_mpRejoinKey = key;
                m_mpStatus = L"Connection lost. Trying again\u2026";
                QuestToast(m_mpStatus, 2.5f);
            }
            else
            {
                m_mpStatus = error.empty() ? std::wstring(L"Left the room.") : error;
                if (!m_mpPanel) QuestToast(m_mpStatus, 3.5f);
            }
            XiCrash::EventW(L"Multiplayer: connection closed (%u) %ls", static_cast<unsigned>(code), error.c_str());
            return;
        }
        if (!m_mpJoined) return;

        // Clock: five quick pings after joining, then one every 20 s. A heartbeat keeps the link open.
        m_mpPingTimer -= dt;
        if (m_mpPingTimer <= 0.0f)
        {
            char buf[64];
            sprintf_s(buf, "{\"t\":\"ping\",\"c\":%.3f}", LocalMs());
            m_mpLink->Send(buf);
            ++m_mpPings;
            m_mpPingTimer = m_mpPings < 5 ? 0.3f : 20.0f;
        }
        m_mpHeartbeat -= dt;
        if (m_mpHeartbeat <= 0.0f) { m_mpHeartbeat = 25.0f; m_mpLink->Send("{\"t\":\"hb\"}"); }

        MpSendPose(dt);
        MpUpdateVoice();
        if (m_mpBuilding) MpSyncCity(dt);
        MpUpdateRemotes(dt);
        for (auto& [id, p] : m_mpPlayers) p.talkTime = std::max(0.0f, p.talkTime - dt);
    }

    // 1.42 player voice. Only in private rooms; only while the player has turned it on. The microphone opens for it
    // (as it does for voice commands), and what is said goes only to nearby players who also have voice on.
    void Renderer::MpSetVoiceChat(bool on)
    {
        if (on == m_mpVoiceChat) return;
        m_mpVoiceChat = on;
        m_audio.EnableMicrophone(on || m_voice.Wanted());
        if (!on) { m_audio.SetVoiceCapture(false); m_audio.StopAllPlayerVoices(); m_mpTalking = false; }
        if (m_mpLink && m_mpJoined) m_mpLink->Send(std::string("{\"t\":\"voice-on\",\"on\":") + (on ? "true" : "false") + "}");
        QuestToast(on ? (m_mpVoiceOpenMic ? L"Voice on: nearby players hear you" : L"Voice on: hold B to talk") : L"Voice off: your microphone is closed", 3.0f);
        XiCrash::Event(on ? "Multiplayer: voice turned on by the player." : "Multiplayer: voice turned off by the player.");
    }

    void Renderer::MpUpdateVoice()
    {
        bool talking = m_mpVoiceChat && !m_mpMeVoiceMuted && (m_mpVoiceOpenMic || m_keys.KeyHeld(winrt::Windows::System::VirtualKey::B));
        if (talking != m_mpTalking) { m_mpTalking = talking; m_audio.SetVoiceCapture(talking); }
        if (!talking) return;
        std::vector<int16_t> chunk;
        int sent = 0;
        while (sent < 4 && m_audio.TakeVoiceChunk(chunk, 961))   // 961 samples: about 60 ms at 16 kHz
        {
            m_mpLink->Send("{\"t\":\"voice\",\"s\":" + std::to_string(m_mpVoiceSeq++) + ",\"d\":\"" + EncodeVoiceChunk(chunk) + "\"}");
            ++sent;
        }
    }

    void Renderer::MpHearVoice(std::wstring const& id, std::string const& data)
    {
        if (!m_mpVoiceChat) return;
        auto it = m_mpPlayers.find(id);
        if (it == m_mpPlayers.end() || it->second.muted) return;
        auto& p = it->second;
        float dx = p.pos.x - m_playerPos.x, dz = p.pos.z - m_playerPos.z;
        float d = std::sqrt(dx * dx + dz * dz);
        float volume = std::clamp(1.0f - (d - 3.0f) / 12.0f, 0.0f, 1.0f);   // full within 3 m, silent at 15 m
        if (volume <= 0.0f) return;
        float right = std::cos(m_bodyYaw) * dx - std::sin(m_bodyYaw) * dz;   // + is to your right
        float pan = d > 0.5f ? std::clamp(right / d, -1.0f, 1.0f) * 0.8f : 0.0f;
        m_audio.PlayPlayerVoice(static_cast<uint32_t>(std::hash<std::wstring>{}(id)), DecodeVoiceChunk(data), volume, pan);
        p.talkTime = 0.3f;
    }

    void Renderer::MpTickRejoin(float dt)
    {
        if (m_mpRejoinCode.empty() || m_mpLink) return;
        if ((m_mpRejoinTimer -= dt) > 0.0f) return;
        std::wstring code = m_mpRejoinCode, key = m_mpRejoinKey;
        m_mpRejoinCode.clear();
        if (code == L"*world*") MpJoinWorld(L"");
        else MpJoin(code, key);
    }

    void Renderer::MpSendPose(float dt)
    {
        if (m_place != 0) return;   // 1.43: inside a quest place the others keep seeing you where you left the landing world
        m_mpPoseTimer -= dt;
        if (m_mpPoseTimer > 0.0f) return;
        const char* anim = "idle";
        if (m_riding) anim = "ride";
        else if (m_flying) anim = "fly";
        else if (m_crouch > 0.5f) anim = "crouch";
        else if (!m_grounded && HeightAboveGround() > 0.35f) anim = "jump";
        else if (m_moveAmount > 0.75f) anim = "run";
        else if (m_moveAmount > 0.08f) anim = "walk";
        float moved = std::fabs(m_playerPos.x - m_mpSentPos.x) + std::fabs(m_playerPos.y - m_mpSentPos.y) + std::fabs(m_playerPos.z - m_mpSentPos.z);
        bool changed = moved > 0.02f || std::fabs(m_bodyYaw - m_mpSentYaw) > 0.02f || m_mpSentAnim != anim;
        if (!changed) return;
        m_mpPoseTimer = 0.1f;   // up to ten a second while moving, nothing while standing still
        ++m_mpPosesSent;
        m_mpSentPos = m_playerPos;
        m_mpSentYaw = m_bodyYaw;
        m_mpSentAnim = anim;
        float yaw = std::remainder(m_bodyYaw, XM_2PI);
        std::string msg = "{\"t\":\"pose\",\"p\":" + Num3(m_playerPos) + ",\"y\":";
        char buf[32];
        sprintf_s(buf, "%.3f", yaw);
        msg += buf;
        msg += ",\"a\":\"";
        msg += anim;
        msg += "\"";
        if (m_held >= 0 && m_held < static_cast<int>(m_objects.size()) && m_objects[static_cast<size_t>(m_held)].label)
            msg += ",\"h\":" + JsonText(std::wstring(m_objects[static_cast<size_t>(m_held)].label).substr(0, 30));
        msg += "}";
        m_mpLink->Send(msg);
    }

    void Renderer::MpUpdateRemotes(float dt)
    {
        {
            // Voice commands learn the other players' names for "go to <name>" (only listening when voice is on).
            std::vector<std::wstring> names;
            std::wstring joined;
            for (auto const& [id, p] : m_mpPlayers) if (!p.name.empty()) { names.push_back(p.name); joined += p.name + L"\n"; }
            if (joined != m_mpVoiceNames) { m_mpVoiceNames = joined; m_voice.SetPlayerNames(std::move(names)); }
        }
        double renderAt = LocalMs() - 120.0;   // a tenth of a second behind, so movement stays smooth on Wi-Fi
        for (auto& [id, p] : m_mpPlayers)
        {
            p.fade = std::min(1.0f, p.fade + dt * 2.5f);
            p.bubbleTime = std::max(0.0f, p.bubbleTime - dt);
            p.emoteTime = std::max(0.0f, p.emoteTime - dt);
            p.hi5Flash = std::max(0.0f, p.hi5Flash - dt);
            if (p.snaps.empty()) continue;
            XMFLOAT3 before = p.pos;
            while (p.snaps.size() >= 2 && p.snaps[1].t <= renderAt) p.snaps.pop_front();
            auto const& a = p.snaps.front();
            if (p.snaps.size() >= 2 && a.t < renderAt)
            {
                auto const& b = p.snaps[1];
                float k = static_cast<float>(std::clamp((renderAt - a.t) / std::max(1.0, b.t - a.t), 0.0, 1.0));
                p.pos = XMFLOAT3(a.p.x + (b.p.x - a.p.x) * k, a.p.y + (b.p.y - a.p.y) * k, a.p.z + (b.p.z - a.p.z) * k);
                float d = std::remainder(b.yaw - a.yaw, XM_2PI);
                p.yaw = a.yaw + d * k;
            }
            else { p.pos = a.p; p.yaw = a.yaw; }
            float speed = dt > 0.0f ? std::hypot(p.pos.x - before.x, p.pos.z - before.z) / dt : 0.0f;
            if (speed > 20.0f) speed = 0.0f;   // a jump across the map, not a walk
            p.move = std::clamp(p.move + (std::min(1.0f, speed / 3.0f) - p.move) * std::min(1.0f, dt * 8.0f), 0.0f, 1.0f);
            p.walkPhase += dt * (4.0f + 6.0f * p.move) * (p.move > 0.05f ? 1.0f : 0.0f);
        }
    }

    // ------------------------------------------------------------------ messages from the room

    void Renderer::MpAddRemote(JsonObject const& o)
    {
        if (!o) return;
        RemotePlayer p;
        p.id = Str(o, L"id");
        if (p.id.empty() || p.id == m_mpYou) return;
        p.name = Str(o, L"name");
        p.avatar = Str(o, L"avatar");
        p.host = Bool(o, L"host");
        p.pic = to_string(hstring(Str(o, L"pic")));
        p.voiceOn = Bool(o, L"voice");
        p.voiceMuted = Bool(o, L"voiceMuted");
        if (p.avatar == L"jaguar" && !IsDestiny(p.name)) p.avatar = L"xiro";   // the jaguar is Destiny's alone (1.41)
        if (JsonObject pose = Obj(o, L"pose"))
        {
            XMFLOAT3 pos;
            if (Vec(pose, L"p", pos)) { p.pos = pos; p.yaw = static_cast<float>(Num(pose, L"y")); p.snaps.push_back({ LocalMs(), pos, p.yaw }); }
        }
        else
        {
            // Not moved yet: they're at the start.
            p.pos = XMFLOAT3(0.0f, 0.0f, 8.0f);
        }
        m_mpPlayers[p.id] = std::move(p);
    }

    void Renderer::MpReadTheatre(JsonObject const& st)
    {
        if (!st) return;
        MpTheatreState t;
        t.mode = Str(st, L"mode");
        t.src = Str(st, L"src");
        t.title = Str(st, L"title");
        t.playing = Bool(st, L"playing");
        t.pos = Num(st, L"pos");
        t.at = Num(st, L"at");
        t.rev = static_cast<int>(Num(st, L"rev", 0));
        t.controller = Str(st, L"controller");
        if (JsonArray list = Arr(st, L"list"))
        {
            for (uint32_t i = 0; i < list.Size(); ++i)
            {
                try
                {
                    JsonObject e = list.GetObjectAt(i);
                    t.list.push_back({ Str(e, L"mode"), Str(e, L"src"), Str(e, L"title") });
                }
                catch (...) {}
            }
        }
        bool changedSource = t.src != m_mpTheatre.src || t.mode != m_mpTheatre.mode;
        m_mpTheatre = t;
        if (changedSource && !t.src.empty()) QuestToast(L"Now showing at the XiWorld Theatre: " + (t.title.empty() ? t.src : t.title), 3.0f);
        if (m_mpSelfTest)
        {
            double serverNow = m_mpClock.ServerNow(LocalMs());
            XiCrash::Event("MP theatre: rev %d, %s, target %.3f s at local %.1f ms (clock offset %.1f ms, round trip %.1f ms)",
                t.rev, t.playing ? "playing" : "paused", MpTheatreTarget(serverNow), LocalMs(), m_mpClock.Offset(), m_mpClock.RoundTrip());
        }
    }

    double Renderer::MpTheatreTarget(double serverNow) const
    {
        if (!m_mpTheatre.playing) return m_mpTheatre.pos;
        return m_mpTheatre.pos + (serverNow - m_mpTheatre.at) / 1000.0;   // below 0: not started yet
    }

    std::wstring Renderer::MpName(std::wstring const& id) const
    {
        if (id == m_mpYou) return m_mpName;
        auto it = m_mpPlayers.find(id);
        return it == m_mpPlayers.end() ? std::wstring(L"Someone") : it->second.name;
    }

    void Renderer::MpHandle(std::string const& text)
    {
        JsonObject o{ nullptr };
        if (!JsonObject::TryParse(to_hstring(text), o)) return;
        std::wstring t = Str(o, L"t");
        double now = LocalMs();

        if (t == L"welcome")
        {
            m_mpJoined = true;
            m_mpRetries = 0;
            m_mpYou = Str(o, L"you");
            m_mpName = Str(o, L"name");
            m_mpHost = Bool(o, L"host");
            m_mpLocked = Bool(o, L"locked");
            m_mpWorld = Bool(o, L"world");
            m_mpAdmin = Bool(o, L"admin");
            m_mpBuilding = Bool(o, L"building");
            m_mpTransfer.clear();
            m_mpNeedNameCode = false;
            if (m_mpWorld) m_mpCode = Str(o, L"room");   // the group, g1, g2...
            else m_mpLastCode = m_mpCode;
            if (m_cityMenu) CloseCityMenu();
            SaveMpSettings();
            m_mpClock.SampleRough(Num(o, L"now"), m_mpArrivedMs);   // rough until the pings come back
            m_mpPhrases.clear();
            if (JsonArray ph = Arr(o, L"phrases"))
                for (uint32_t i = 0; i < ph.Size(); ++i) try { m_mpPhrases.push_back(std::wstring(ph.GetStringAt(i).c_str())); } catch (...) {}
            if (m_mpPhrases.empty()) for (auto p : DefaultPhrases) m_mpPhrases.push_back(p);
            m_mpPlayers.clear();
            if (JsonArray players = Arr(o, L"players"))
                for (uint32_t i = 0; i < players.Size(); ++i) try { MpAddRemote(players.GetObjectAt(i)); } catch (...) {}
            // The room's street replaces your own while you're in it (yours comes back when you leave).
            m_mpStash.clear();
            for (int i = static_cast<int>(m_objects.size()) - 1; i >= 0; --i)
                if (m_objects[static_cast<size_t>(i)].kind == ObjectKind::City) { m_mpStash.push_back(m_objects[static_cast<size_t>(i)]); RemoveObject(i); }
            m_cityUndo.clear();
            m_citySelected = 0;
            m_mpPieces.clear(); m_mpPieceToObj.clear(); m_mpObjToPiece.clear(); m_mpPending.clear(); m_mpAwait.clear();
            if (JsonArray pieces = Arr(o, L"pieces"); pieces && m_mpBuilding)
                for (uint32_t i = 0; i < pieces.Size(); ++i) try { MpApplyPiece(pieces.GetObjectAt(i), L"", -1); } catch (...) {}
            MpReadTheatre(Obj(o, L"theatre"));
            m_mpStatus = m_mpWorld ? L"In the main world" : L"In room " + m_mpCode;
            wchar_t buf[200];
            if (m_mpWorld) swprintf_s(buf, L"In the main world as %ls%ls", m_mpName.c_str(), m_mpAdmin ? L" (owner)" : m_mpHost ? L" (moderator)" : L"");
            else swprintf_s(buf, L"Joined room %ls as %ls%ls", m_mpCode.c_str(), m_mpName.c_str(), m_mpHost ? L" (host)" : L"");
            QuestToast(buf, 3.0f);
            if (m_mpWorld && PictureBody() && !Bool(o, L"picOk"))
                QuestToast(L"Others see your picture once Xi approves it; until then you show as your hologram figure", 4.0f);
            m_mpMeVoiceMuted = false;
            if (m_mpVoiceChat) m_mpLink->Send("{\"t\":\"voice-on\",\"on\":true}");
            m_audio.Play(Sound::Ding, 0.6f);
            XiCrash::EventW(L"Multiplayer: joined room %ls as %ls (%d others, %d pieces)%ls.", m_mpCode.c_str(), m_mpName.c_str(),
                static_cast<int>(m_mpPlayers.size()), static_cast<int>(m_mpPieces.size()), m_mpHost ? L", host" : L"");
            return;
        }
        if (t == L"error")
        {
            std::wstring code = Str(o, L"code"), msg = Str(o, L"text");
            if (!m_mpJoined) { m_mpRefusal = msg; m_mpRefusalCode = code; }   // a refusal at the door: shown when the link closes
            else QuestToast(msg, 3.0f);
            XiCrash::EventW(L"Multiplayer: the room said %ls (%ls).", code.c_str(), msg.c_str());
            if (code == L"removed") m_mpRetries = 99;
            if (m_mpSelfTest) m_mpTestErrors.push_back(code);
            return;
        }
        if (!m_mpJoined) return;

        if (t == L"pong")
        {
            m_mpClock.Sample(Num(o, L"c"), Num(o, L"s"), m_mpArrivedMs);   // when it arrived, not when this frame got to it
            return;
        }
        if (t == L"join")
        {
            JsonObject p = Obj(o, L"player");
            MpAddRemote(p);
            std::wstring name = Str(p, L"name");
            if (!name.empty()) { QuestToast(name + L" joined", 2.5f); m_audio.Play(Sound::Pickup, 0.4f); }
            return;
        }
        if (t == L"leave")
        {
            auto it = m_mpPlayers.find(Str(o, L"id"));
            if (it != m_mpPlayers.end())
            {
                QuestToast(it->second.name + L" left", 2.0f);
                m_audio.StopPlayerVoice(static_cast<uint32_t>(std::hash<std::wstring>{}(it->first)));
                m_mpPlayers.erase(it);
            }
            return;
        }
        if (t == L"voice") { MpHearVoice(Str(o, L"id"), to_string(hstring(Str(o, L"d")))); return; }
        if (t == L"voice-on")
        {
            auto it = m_mpPlayers.find(Str(o, L"id"));
            if (it != m_mpPlayers.end()) it->second.voiceOn = Bool(o, L"on");
            return;
        }
        if (t == L"voice-muted")
        {
            std::wstring id = Str(o, L"id");
            bool on = Bool(o, L"on");
            if (id == m_mpYou) { m_mpMeVoiceMuted = on; QuestToast(on ? L"Your voice was turned off here by the host" : L"Your voice is back on", 3.0f); }
            else { auto it = m_mpPlayers.find(id); if (it != m_mpPlayers.end()) it->second.voiceMuted = on; }
            return;
        }
        if (t == L"pose")
        {
            auto it = m_mpPlayers.find(Str(o, L"id"));
            if (it == m_mpPlayers.end()) return;
            XMFLOAT3 pos;
            if (!Vec(o, L"p", pos)) return;
            auto& p = it->second;
            p.snaps.push_back({ now, pos, static_cast<float>(Num(o, L"y")) });
            if (p.snaps.size() > 30) p.snaps.pop_front();
            p.anim = Str(o, L"a");
            p.held = Str(o, L"h");
            ++p.poses;
            return;
        }
        if (t == L"emote")
        {
            std::wstring id = Str(o, L"id"), e = Str(o, L"e");
            for (int i = 0; i < 5; ++i)
                if (e == EmoteNames[i])
                {
                    if (id == m_mpYou) { m_mpMyEmote = i; m_mpMyEmoteTime = 2.5f; }
                    auto it = m_mpPlayers.find(id);
                    if (it != m_mpPlayers.end() && !it->second.muted) { it->second.emote = i; it->second.emoteTime = 2.5f; }
                }
            return;
        }
        if (t == L"say")
        {
            int k = static_cast<int>(Num(o, L"k", -1));
            if (k < 0 || k >= static_cast<int>(m_mpPhrases.size())) return;
            std::wstring id = Str(o, L"id");
            if (id == m_mpYou) { m_mpMyBubble = m_mpPhrases[static_cast<size_t>(k)]; m_mpMyBubbleTime = 4.0f; return; }
            auto it = m_mpPlayers.find(id);
            if (it == m_mpPlayers.end() || it->second.muted) return;
            if (m_mpSelfTest) m_mpTestHeardSay = true;
            it->second.bubble = m_mpPhrases[static_cast<size_t>(k)];
            it->second.bubbleTime = 4.0f;
            m_audio.Play(Sound::Ding, 0.25f);
            return;
        }
        if (t == L"hi5-ask")
        {
            auto it = m_mpPlayers.find(Str(o, L"from"));
            if (it != m_mpPlayers.end() && !it->second.muted) { m_mpHi5From = it->first; m_mpHi5Time = 2.5f; QuestToast(it->second.name + L" wants a high five: press A on them in Multiplayer", 2.5f); }
            return;
        }
        if (t == L"hi5")
        {
            std::wstring a = Str(o, L"a"), b = Str(o, L"b");
            for (auto const& id : { a, b }) { auto it = m_mpPlayers.find(id); if (it != m_mpPlayers.end()) it->second.hi5Flash = 1.0f; }
            if (a == m_mpYou || b == m_mpYou)
            {
                QuestToast(L"High five with " + MpName(a == m_mpYou ? b : a) + L"!", 2.5f);
                m_audio.Play(Sound::Hit, 0.7f);
                m_mpMyEmote = 1; m_mpMyEmoteTime = 1.0f;
                ++m_mpHi5Count;
            }
            return;
        }
        if (t == L"piece")
        {
            JsonObject piece = Obj(o, L"piece");
            MpApplyPiece(piece, Str(o, L"by"), static_cast<int64_t>(Num(o, L"c", -1)));
            return;
        }
        if (t == L"gone")
        {
            int pid = static_cast<int>(Num(o, L"id", -1));
            MpRemovePiece(pid);
            return;
        }
        if (t == L"held") return;
        if (t == L"reset")
        {
            for (auto it = m_mpPieces.begin(); it != m_mpPieces.end();) { int pid = it->first; ++it; MpRemovePiece(pid); }
            m_mpPieces.clear();
            QuestToast(MpName(Str(o, L"by")) + L" reset the room's street", 2.5f);
            return;
        }
        if (t == L"theatre")
        {
            MpReadTheatre(Obj(o, L"state"));
            return;
        }
        if (t == L"theatre-ask")
        {
            int i = static_cast<int>(Num(o, L"i", -1));
            if (i < 0 || i >= static_cast<int>(m_mpTheatre.list.size())) return;
            m_mpAsked = i;
            QuestToast(MpName(Str(o, L"from")) + L" asks for " + m_mpTheatre.list[static_cast<size_t>(i)][2] + L" (Multiplayer > Theatre)", 3.5f);
            return;
        }
        if (t == L"pic")
        {
            auto it = m_mpPlayers.find(Str(o, L"id"));
            if (it != m_mpPlayers.end()) { it->second.pic = to_string(hstring(Str(o, L"pic"))); it->second.picTex = nullptr; it->second.picTried = false; }
            if (m_mpSelfTest) ++m_mpTestPicsShown;
            return;
        }
        if (t == L"pic-ok") { QuestToast(L"Xi approved your picture: everyone sees it now", 3.0f); m_mpPicApproved = true; return; }
        if (t == L"role")
        {
            std::wstring id = Str(o, L"id");
            if (id == m_mpYou) m_mpHost = Bool(o, L"host");
            auto it = m_mpPlayers.find(id);
            if (it != m_mpPlayers.end()) it->second.host = Bool(o, L"host");
            return;
        }
        if (t == L"admin-pics")
        {
            m_mpPendingPics.clear();
            if (JsonArray pics = Arr(o, L"pics"))
                for (uint32_t i = 0; i < pics.Size(); ++i)
                    try { JsonObject e = pics.GetObjectAt(i); m_mpPendingPics.push_back({ Str(e, L"name"), to_string(hstring(Str(e, L"pic"))) }); } catch (...) {}
            m_mpPicBitmaps.clear();
            return;
        }
        if (t == L"admin-done")
        {
            QuestToast(Bool(o, L"ok") ? L"Done" : L"That didn't work", 2.0f);
            return;
        }
        if (t == L"name-code")
        {
            m_mpNameCode = Str(o, L"code");
            if (!m_mpNameCode.empty()) QuestToast(L"Your name code: " + m_mpNameCode + L" (works once, for 24 hours)", 8.0f);
            return;
        }
        if (t == L"locked")
        {
            m_mpLocked = Bool(o, L"on");
            QuestToast(m_mpLocked ? L"The room is locked: nobody new can join" : L"The room is open again", 2.5f);
            return;
        }
        if (t == L"reported")
        {
            QuestToast(L"Thanks. The report went to the XiWorld team.", 3.0f);
            return;
        }
    }

    // ------------------------------------------------------------------ the shared street

    void Renderer::MpApplyPiece(JsonObject const& piece, std::wstring const& by, int64_t clientRef)
    {
        if (!piece) return;
        int pid = static_cast<int>(Num(piece, L"id", -1));
        XMFLOAT3 pos;
        if (pid < 0 || !Vec(piece, L"p", pos)) return;
        MpPiece truth;
        truth.item = Str(piece, L"item");
        truth.p = pos;
        truth.r = static_cast<float>(Num(piece, L"r"));
        truth.owner = Str(piece, L"owner");
        m_mpPieces[pid] = truth;
        m_mpAwait.erase(pid);

        // My own place coming back: link the server's number to the piece I already see.
        if (by == m_mpYou && clientRef >= 0 && m_mpPending.count(static_cast<uint32_t>(clientRef)))
        {
            uint32_t obj = static_cast<uint32_t>(clientRef);
            m_mpPending.erase(obj);
            m_mpPieceToObj[pid] = obj;
            m_mpObjToPiece[obj] = pid;
            if (m_mpSelfTest) ++m_mpTestMyPieces;
            return;
        }
        auto it = m_mpPieceToObj.find(pid);
        int index = it == m_mpPieceToObj.end() ? -1 : FindCityItem(it->second);
        if (index >= 0)
        {
            auto& o = m_objects[static_cast<size_t>(index)];
            o.position = truth.p;
            o.yaw = truth.r;
            if (by != m_mpYou) o.flash = 0.6f;
            return;
        }
        SceneObject o;
        if (!MakeCityObject(truth.item, truth.p, truth.r, o)) return;
        o.id = m_nextId++;
        if (!by.empty() && by != m_mpYou) o.flash = 1.0f;
        m_objects.push_back(o);
        m_mpPieceToObj[pid] = o.id;
        m_mpObjToPiece[o.id] = pid;
        if (m_mpSelfTest && !by.empty() && by != m_mpYou) ++m_mpTestTheirPieces;
    }

    void Renderer::MpRemovePiece(int pid)
    {
        m_mpPieces.erase(pid);
        m_mpAwait.erase(pid);
        auto it = m_mpPieceToObj.find(pid);
        if (it == m_mpPieceToObj.end()) return;
        uint32_t obj = it->second;
        m_mpPieceToObj.erase(it);
        m_mpObjToPiece.erase(obj);
        int index = FindCityItem(obj);
        if (index >= 0) RemoveObject(index);
        if (m_citySelected == obj) m_citySelected = 0;
    }

    // Ten times a second: whatever changed on the street here (placed, turned, deleted, undone) goes to the room.
    // The server decides; anything it refuses (someone else's piece) goes back to how the room has it.
    void Renderer::MpSyncCity(float dt)
    {
        m_mpCityTimer -= dt;
        if (m_mpCityTimer > 0.0f) return;
        m_mpCityTimer = 0.1f;
        double now = LocalMs();
        std::set<uint32_t> seen;
        for (auto const& o : m_objects)
        {
            if (o.kind != ObjectKind::City) continue;
            seen.insert(o.id);
            auto mapped = m_mpObjToPiece.find(o.id);
            if (mapped == m_mpObjToPiece.end())
            {
                if (m_mpPending.count(o.id)) continue;
                std::string msg = "{\"t\":\"place\",\"item\":" + JsonText(o.label ? o.label : L"") + ",\"p\":" + Num3(o.position) + ",\"r\":";
                char buf[64];
                sprintf_s(buf, "%.4f,\"c\":%u}", std::remainder(o.yaw, XM_2PI), o.id);
                msg += buf;
                m_mpLink->Send(msg);
                m_mpPending[o.id] = now;
                continue;
            }
            int pid = mapped->second;
            auto truth = m_mpPieces.find(pid);
            if (truth == m_mpPieces.end()) continue;
            auto const& tp = truth->second;
            bool differs = std::fabs(o.position.x - tp.p.x) + std::fabs(o.position.z - tp.p.z) > 0.01f ||
                           std::fabs(std::remainder(o.yaw - tp.r, XM_2PI)) > 0.002f;
            if (!differs || m_mpAwait.count(pid)) continue;
            std::string msg = "{\"t\":\"move\",\"id\":" + std::to_string(pid) + ",\"p\":" + Num3(o.position) + ",\"r\":";
            char buf[32];
            sprintf_s(buf, "%.4f}", std::remainder(o.yaw, XM_2PI));
            msg += buf;
            m_mpLink->Send(msg);
            m_mpAwait[pid] = now;
        }
        // Deleted here: ask the room to delete it.
        for (auto const& [pid, obj] : m_mpPieceToObj)
        {
            if (seen.count(obj) || m_mpAwait.count(pid)) continue;
            m_mpLink->Send("{\"t\":\"del\",\"id\":" + std::to_string(pid) + "}");
            m_mpAwait[pid] = now;
        }
        // No answer within 1.5 s means the room said no: put the piece back as the room has it.
        for (auto it = m_mpAwait.begin(); it != m_mpAwait.end();)
        {
            if (now - it->second < 1500.0) { ++it; continue; }
            int pid = it->first;
            it = m_mpAwait.erase(it);
            auto truth = m_mpPieces.find(pid);
            if (truth == m_mpPieces.end()) continue;
            auto obj = m_mpPieceToObj.find(pid);
            int index = obj == m_mpPieceToObj.end() ? -1 : FindCityItem(obj->second);
            if (index >= 0)
            {
                m_objects[static_cast<size_t>(index)].position = truth->second.p;
                m_objects[static_cast<size_t>(index)].yaw = truth->second.r;
            }
            else
            {
                SceneObject o;
                if (!MakeCityObject(truth->second.item, truth->second.p, truth->second.r, o)) continue;
                o.id = m_nextId++;
                o.flash = 1.0f;
                m_objects.push_back(o);
                if (obj != m_mpPieceToObj.end()) m_mpObjToPiece.erase(obj->second);
                m_mpPieceToObj[pid] = o.id;
                m_mpObjToPiece[o.id] = pid;
            }
            if (m_mpSelfTest) ++m_mpTestReverted;
        }
        // A place the room never took (its street is full): take it away here too.
        for (auto it = m_mpPending.begin(); it != m_mpPending.end();)
        {
            if (now - it->second < 3000.0) { ++it; continue; }
            int index = FindCityItem(it->first);
            if (index >= 0) RemoveObject(index);
            it = m_mpPending.erase(it);
        }
    }

    // ------------------------------------------------------------------ the plaza theatre

    void Renderer::UpdatePlazaTheatre(float dt)
    {
        if (!m_plazaCreated && m_device)
        {
            try { m_plazaTheater.CreateDeviceResources(m_device.get()); m_plazaCreated = true; } catch (...) {}
        }
        if (!MpInRoom() || m_mpTheatre.src.empty())
        {
            if (!m_plazaLoaded.empty()) { try { m_plazaTheater.Close(); } catch (...) {} m_plazaLoaded.clear(); }
            return;
        }
        // A new video: open it (paused) and let the shared clock start it.
        std::wstring key = m_mpTheatre.mode + L"|" + m_mpTheatre.src;
        if (key != m_plazaLoaded)
        {
            m_plazaLoaded = key;
            if (m_mpTheatre.mode == L"file")
            {
#ifdef XI_DESKTOP
                std::wstring uri = L"file:///" + LocalFolder() + L"\\Videos\\" + m_mpTheatre.src;
                for (auto& c : uri) if (c == L'\\') c = L'/';
#else
                std::wstring uri = L"ms-appdata:///local/Videos/" + std::wstring(winrt::Windows::Foundation::Uri::EscapeComponent(m_mpTheatre.src).c_str());
#endif
                DWORD attrs = GetFileAttributesW((LocalFolder() + L"\\Videos\\" + m_mpTheatre.src).c_str());
                if (attrs == INVALID_FILE_ATTRIBUTES) QuestToast(L"To watch, put " + m_mpTheatre.src + L" in your Videos folder too", 4.0f);
                else m_plazaTheater.OpenShared(uri);
            }
            else m_plazaTheater.OpenShared(m_mpTheatre.src);
            m_plazaCheck = 0.0f;
        }
        m_plazaTheater.Update();

        // Sound fades with distance from the screen.
        float d = std::hypot(m_playerPos.x - ScreenX, m_playerPos.z - TheatreCentre.z);
        m_plazaTheater.SetVolume(std::clamp(1.0 - (d - 8.0) / 32.0, 0.0, 1.0) * 0.9);

        m_plazaCheck -= dt;
        if (m_plazaCheck > 0.0f || !m_plazaTheater.Loaded()) return;
        m_plazaCheck = 0.25f;
        double target = MpTheatreTarget(m_mpClock.ServerNow(LocalMs()));
        double actual = m_plazaTheater.Position();
        if (!m_mpTheatre.playing || target < 0.0)
        {
            // Paused, or waiting for the shared start: hold at the right frame.
            if (m_plazaTheater.Playing()) m_plazaTheater.SetPlaying(false);
            double hold = std::max(0.0, target);
            if (std::fabs(actual - hold) > 0.25) m_plazaTheater.SetPosition(hold);
            m_plazaTheater.SetRate(1.0);
            return;
        }
        double duration = m_plazaTheater.Duration();
        if (duration > 1.0 && target > duration) target = std::fmod(target, duration);   // a short clip loops for everyone alike
        double drift = actual - target;
        if (!m_plazaTheater.Playing())
        {
            m_plazaTheater.SetPosition(target + 0.1);
            m_plazaTheater.SetPlaying(true);
            m_plazaTheater.SetRate(1.0);
        }
        else if (std::fabs(drift) > 1.0) { m_plazaTheater.SetPosition(target + 0.15); m_plazaTheater.SetRate(1.0); }
        else if (std::fabs(drift) > 0.06) m_plazaTheater.SetRate(1.0 - std::clamp(drift * 0.5, -0.05, 0.05));   // catches up unnoticed
        else m_plazaTheater.SetRate(1.0);
        m_plazaDrift = drift;
    }

    void Renderer::MpTheatre(const char* op, std::string const& extra)
    {
        if (!MpInRoom()) return;
        m_mpLink->Send(std::string("{\"t\":\"theatre\",\"op\":\"") + op + "\"" + extra + "}");
    }

    bool Renderer::MpTheatreControl() const { return MpInRoom() && !m_mpTheatre.controller.empty() && m_mpTheatre.controller == m_mpYou; }

    void Renderer::MpLoadHostList()
    {
        // The host's theatre.txt (one "Title | https://..." per line) fills the room's theatre list.
        if (!m_mpHost) return;
        try
        {
            std::wstring path = LocalFolder() + L"\\theatre.txt";
            FILE* f = nullptr;
            if (_wfopen_s(&f, path.c_str(), L"rb") != 0 || !f)
            {
                std::string sample = "# XiWorld Theatre list (1.42): one video per line, \"Title | https://address-of-the-video.mp4\".\n"
                                     "# Only videos you own or have the rights to show to a group. YouTube and streaming services don't work here.\n";
                if (_wfopen_s(&f, path.c_str(), L"wb") == 0 && f) { fwrite(sample.data(), 1, sample.size(), f); fclose(f); }
                return;
            }
            std::string bytes;
            char buf[4096];
            size_t n;
            while ((n = fread(buf, 1, sizeof(buf), f)) > 0 && bytes.size() < 65536) bytes.append(buf, n);
            fclose(f);
            std::wstring text = Wide(bytes);
            size_t start = 0;
            int added = 0;
            while (start <= text.size() && added < 20)
            {
                size_t end = text.find(L'\n', start);
                std::wstring line = MpTrim(text.substr(start, end == std::wstring::npos ? std::wstring::npos : end - start));
                start = end == std::wstring::npos ? text.size() + 1 : end + 1;
                if (line.empty() || line[0] == L'#') continue;
                size_t bar = line.find(L'|');
                std::wstring title = bar == std::wstring::npos ? L"" : MpTrim(line.substr(0, bar));
                std::wstring url = MpTrim(bar == std::wstring::npos ? line : line.substr(bar + 1));
                if (url.rfind(L"https://", 0) != 0) continue;
                bool have = false;
                for (auto const& e : m_mpTheatre.list) if (e[1] == url) have = true;
                if (have) continue;
                MpTheatre("list-add", ",\"mode\":\"url\",\"src\":" + JsonText(url) + ",\"title\":" + JsonText(title.empty() ? url : title));
                ++added;
            }
        }
        catch (...) {}
    }

    // ------------------------------------------------------------------ drawing in the world

    void Renderer::DrawMpRemote(RemotePlayer& p)
    {
        if (p.fade <= 0.0f) return;
        ID3D11ShaderResourceView* white = m_whiteTexture.get();
        float bob = std::fabs(std::sin(p.walkPhase)) * 0.04f * p.move;
        float bodyPitch = 0.0f, bodyYawWiggle = 0.0f;
        float emote = p.emoteTime > 0.0f ? 1.0f : 0.0f;
        if (emote > 0.0f && p.emote == 2) { bob += std::fabs(std::sin(m_time * 8.0f)) * 0.12f; bodyYawWiggle = std::sin(m_time * 6.0f) * 0.4f; }
        if (emote > 0.0f && p.emote == 4) bodyPitch = 0.5f * std::sin(XM_PI * std::clamp(1.0f - p.emoteTime / 2.5f, 0.0f, 1.0f));
        float crouch = p.anim == L"crouch" ? 0.7f : 1.0f;
        XMMATRIX base = XMMatrixScaling(1.0f, crouch, 1.0f) * XMMatrixRotationX(bodyPitch) *
                        XMMatrixRotationY(XM_PI - p.yaw + bodyYawWiggle) * XMMatrixTranslation(p.pos.x, p.pos.y + bob, p.pos.z);
        float glow = p.hi5Flash * 1.2f;

        if (p.avatar == L"jaguar")
        {
            if (m_jaguarBody.empty()) m_jaguarBody = JaguarPieces(false);
            for (auto const& pc : m_jaguarBody)
            {
                ID3D11Buffer* vb = m_cubeVB.get(); ID3D11Buffer* ib = m_cubeIB.get(); UINT count = m_cubeIndexCount;
                if (pc.mesh == MeshKind::Sphere)   { vb = m_sphereVB.get(); ib = m_sphereIB.get(); count = m_sphereIndexCount; }
                if (pc.mesh == MeshKind::Cylinder) { vb = m_cylVB.get();    ib = m_cylIB.get();    count = m_cylIndexCount; }
                DrawMesh(vb, ib, DXGI_FORMAT_R16_UINT, 0, count, PieceMatrixMp(pc) * base, pc.color, pc.emissive + glow, ModeSolid, white);
            }
            return;
        }
        if (p.avatar == L"custom")
        {
            for (auto const& pc : HoloFigurePieces())
            {
                if (pc.mesh == MeshKind::Sphere) continue;   // the picture is the head
                ID3D11Buffer* vb = pc.mesh == MeshKind::Cylinder ? m_cylVB.get() : m_cubeVB.get();
                ID3D11Buffer* ib = pc.mesh == MeshKind::Cylinder ? m_cylIB.get() : m_cubeIB.get();
                UINT count = pc.mesh == MeshKind::Cylinder ? m_cylIndexCount : m_cubeIndexCount;
                XMMATRIX world = XMMatrixScaling(pc.scale.x, pc.scale.y, pc.scale.z) * XMMatrixTranslation(pc.localPos.x, pc.localPos.y, pc.localPos.z) * base;
                DrawMesh(vb, ib, DXGI_FORMAT_R16_UINT, 0, count, world, pc.color, pc.emissive + 0.3f + glow, ModeSolid, white);
            }
            XMFLOAT3 head(p.pos.x, p.pos.y + 1.68f * crouch + bob, p.pos.z);
            float faceYaw = std::atan2(m_eyePos.x - head.x, m_eyePos.z - head.z);
            XMMATRIX face = XMMatrixRotationY(faceYaw) * XMMatrixTranslation(head.x, head.y, head.z);
            DrawMesh(m_cubeVB.get(), m_cubeIB.get(), DXGI_FORMAT_R16_UINT, 0, m_cubeIndexCount,
                     XMMatrixScaling(0.78f, 0.78f, 0.03f) * XMMatrixTranslation(0, 0, -0.02f) * face, Gold, 0.8f + glow, ModeSolid, white);
            if (m_avatarQuadVB)
            {
                if (ID3D11ShaderResourceView* pic = MpPictureTexture(p))
                    DrawMesh(m_avatarQuadVB.get(), m_avatarQuadIB.get(), DXGI_FORMAT_R16_UINT, 0, 12,
                             XMMatrixScaling(0.7f, 0.7f, 1.0f) * face, XMFLOAT3(1, 1, 1), 0.0f, ModePicture, pic);
            }
            return;
        }

        // XiRo: the robot's body and limbs, swinging as they walk; arms show waves, cheers and points.
        float walk = std::sin(p.walkPhase) * 0.5f * p.move;
        float t = p.emoteTime > 0.0f ? (2.5f - p.emoteTime) : 0.0f;
        auto limb = [&](int part) -> float
        {
            bool arm = part == PartLeftArm || part == PartRightArm;
            float swing = (part == PartLeftArm || part == PartRightLeg) ? walk : -walk;
            if (arm) swing *= 0.8f;
            if (emote > 0.0f)
            {
                if (p.emote == 0 && part == PartRightArm) return -2.7f + 0.25f * std::sin(t * 10.0f);   // wave
                if (p.emote == 1 && arm) return -2.9f + 0.15f * std::sin(t * 12.0f);                    // cheer
                if (p.emote == 3 && part == PartRightArm) return -1.55f;                                // point
            }
            if (!p.held.empty() && arm) return -XMConvertToRadians(70.0f);
            return swing;
        };
        XMFLOAT3 tint(0.85f + 0.15f * (1.0f - p.hi5Flash), 1.0f, 1.0f);
        if (m_robotLoaded)
        {
            for (int part = 0; part < PartCount; ++part)
            {
                if (m_robotParts[part].count == 0) continue;
                XMMATRIX world = base;
                if (part != PartBody)
                {
                    XMFLOAT3 const& pv = m_pivots[part];
                    world = XMMatrixTranslation(-pv.x, -pv.y, -pv.z) * XMMatrixRotationX(limb(part)) * XMMatrixTranslation(pv.x, pv.y, pv.z) * base;
                }
                DrawMesh(m_robotVB.get(), m_robotIB.get(), DXGI_FORMAT_R32_UINT, m_robotParts[part].start, m_robotParts[part].count,
                         world, tint, 0.15f + glow, ModeSolid, m_robotTexture.get());
            }
        }
        else
        {
            XMFLOAT3 shell(0.85f, 0.88f, 0.92f);
            DrawMesh(m_cubeVB.get(), m_cubeIB.get(), DXGI_FORMAT_R16_UINT, 0, m_cubeIndexCount,
                     XMMatrixScaling(0.36f, 0.55f, 0.22f) * XMMatrixTranslation(0, 1.2f, 0) * base, shell, glow, ModeSolid, white);
            DrawMesh(m_cubeVB.get(), m_cubeIB.get(), DXGI_FORMAT_R16_UINT, 0, m_cubeIndexCount,
                     XMMatrixScaling(0.22f, 0.24f, 0.24f) * XMMatrixTranslation(0, 1.66f, 0) * base, shell, glow + 0.2f, ModeSolid, white);
            const XMFLOAT3 pivots[4] = { { 0.22f, 1.40f, 0 }, { -0.22f, 1.40f, 0 }, { 0.10f, 0.90f, 0 }, { -0.10f, 0.90f, 0 } };
            for (int part = PartLeftArm; part <= PartRightLeg; ++part)
            {
                bool arm = part <= PartRightArm;
                float len = arm ? 0.65f : 0.9f;
                XMFLOAT3 pv = pivots[part - 1];
                XMMATRIX l = XMMatrixScaling(arm ? 0.1f : 0.14f, len, arm ? 0.1f : 0.14f) * XMMatrixTranslation(0, -len * 0.5f, 0) *
                             XMMatrixRotationX(limb(part)) * XMMatrixTranslation(pv.x, pv.y, pv.z) * base;
                DrawMesh(m_cubeVB.get(), m_cubeIB.get(), DXGI_FORMAT_R16_UINT, 0, m_cubeIndexCount, l, shell, glow, ModeSolid, white);
            }
        }
    }

    void Renderer::DrawPlazaTheatre(bool holograms)
    {
        ID3D11ShaderResourceView* white = m_whiteTexture.get();
        auto box = [&](XMFLOAT3 c, XMFLOAT3 s, XMFLOAT3 color, float emissive)
        {
            DrawMesh(m_cubeVB.get(), m_cubeIB.get(), DXGI_FORMAT_R16_UINT, 0, m_cubeIndexCount,
                     XMMatrixScaling(s.x, s.y, s.z) * XMMatrixTranslation(c.x, c.y, c.z), color, emissive, ModeSolid, white);
        };
        if (holograms)
        {
            // The marquee over the screen glows like the street's holograms.
            float pulse = 0.5f + 0.5f * std::sin(m_time * 2.0f);
            box(XMFLOAT3(ScreenX - 0.3f, ScreenBottom + ScreenH + 1.3f, TheatreCentre.z), XMFLOAT3(0.15f, 0.9f, 9.0f), Gold, 0.9f + 0.4f * pulse);
            return;
        }
        float z = TheatreCentre.z;
        // Back wall and frame.
        box(XMFLOAT3(ScreenX + 0.5f, 5.0f, z), XMFLOAT3(0.6f, 10.0f, ScreenW + 4.0f), Plum, 0.05f);
        box(XMFLOAT3(ScreenX - 0.05f, ScreenBottom + ScreenH * 0.5f, z), XMFLOAT3(0.2f, ScreenH + 0.5f, ScreenW + 0.5f), Dark, 0.0f);
        // Stage and side pillars.
        box(XMFLOAT3(ScreenX - 1.5f, 0.3f, z), XMFLOAT3(3.0f, 0.6f, ScreenW + 2.0f), Plum, 0.02f);
        box(XMFLOAT3(ScreenX - 0.6f, 5.0f, z - ScreenW * 0.5f - 1.4f), XMFLOAT3(0.9f, 10.0f, 0.9f), Gold, 0.15f);
        box(XMFLOAT3(ScreenX - 0.6f, 5.0f, z + ScreenW * 0.5f + 1.4f), XMFLOAT3(0.9f, 10.0f, 0.9f), Gold, 0.15f);
        // Five rows of seats facing the screen.
        for (int row = 0; row < 5; ++row)
        {
            float x = ScreenX - 9.0f - row * 2.2f;
            for (int s = -4; s <= 4; ++s)
            {
                float sz = z + s * 1.3f;
                box(XMFLOAT3(x, 0.25f, sz), XMFLOAT3(0.9f, 0.5f, 1.0f), Seat, 0.02f);
                box(XMFLOAT3(x - 0.45f, 0.75f, sz), XMFLOAT3(0.15f, 1.0f, 1.0f), Seat, 0.02f);
            }
        }
        // The screen: the shared video when one is playing, a dark glow otherwise.
        XMMATRIX screen = XMMatrixScaling(ScreenW, ScreenH, 1.0f) * XMMatrixRotationY(-XM_PIDIV2) *
                          XMMatrixTranslation(ScreenX - 0.2f, ScreenBottom + ScreenH * 0.5f, z);
        CreateScreenQuad();   // the theatre hall's 1 x 1 quad
        if (!m_screenVB) return;
        if (!m_plazaLoaded.empty() && m_plazaTheater.HasFrame())
        {
            m_drawHalf = 0.0f;
            DrawMesh(m_screenVB.get(), m_screenIB.get(), DXGI_FORMAT_R16_UINT, 0, 6,
                     screen, XMFLOAT3(1, 1, 1), 0.0f, ModeVideo, m_plazaTheater.Texture());
        }
        else
        {
            float glow = 0.08f + 0.04f * std::sin(m_time * 1.5f);
            DrawMesh(m_screenVB.get(), m_screenIB.get(), DXGI_FORMAT_R16_UINT, 0, 6,
                     screen, XMFLOAT3(0.05f, 0.12f, 0.2f), glow, ModeSolid, white);
        }
    }

    void Renderer::MpDrawWorld(bool holograms)
    {
        DrawPlazaTheatre(holograms);
        if (holograms || !MpInRoom()) return;
        // 1.43.3: other players are solid: one body-sized column each, not their moving limbs (Collision.cpp).
        bool collect = m_colCapture;
        m_colCapture = false;
        for (auto& [id, p] : m_mpPlayers) DrawMpRemote(p);
        m_colCapture = collect;
        if (collect)
            for (auto& [id, p] : m_mpPlayers)
                if (p.fade > 0.5f) AddBodyCollider(p.pos, p.avatar == L"jaguar" ? 0.45f : 0.32f, p.avatar == L"jaguar" ? 1.1f : 1.7f);
    }

    // ------------------------------------------------------------------ on screen

    void Renderer::MpDrawTags()
    {
        if (m_settings || m_gamebar) return;
        // The theatre's sign, when you're near it.
        float dTheatre = std::hypot(m_playerPos.x - TheatreCentre.x, m_playerPos.z - TheatreCentre.z);
        if (dTheatre < 30.0f)
        {
            std::wstring sign = L"XiWorld Theatre";
            if (MpInRoom() && !m_mpTheatre.title.empty()) sign += L" \u00B7 " + m_mpTheatre.title;
            else if (!MpInRoom()) sign += L" \u00B7 join a room to watch together";
            DrawNameTag(sign, XMFLOAT3(ScreenX - 0.3f, ScreenBottom + ScreenH + 2.2f, TheatreCentre.z), 0);
        }
        if (!MpInRoom()) return;
        for (auto& [id, p] : m_mpPlayers)
        {
            float above = p.avatar == L"jaguar" ? 1.6f : p.avatar == L"custom" ? 2.45f : 2.15f;
            std::wstring tag = p.name + (p.host ? L" \u2605" : L"");
            XMFLOAT3 head(p.pos.x, p.pos.y + above, p.pos.z);
            DrawNameTag(tag, head, 0);
            std::wstring bubble;
            if (p.bubbleTime > 0.0f) bubble = p.bubble;
            else if (p.emoteTime > 0.0f && p.emote >= 0 && p.emote < 5) bubble = p.name + L" " + EmoteDoing[p.emote];
            else if (p.talkTime > 0.0f) bubble = p.name + L" is talking";
            if (!bubble.empty()) DrawNameTag(bubble, XMFLOAT3(head.x, head.y + 0.55f, head.z), 0, true);   // phrases always show
        }
        // Your own phrase and emote, over your own head.
        std::wstring mine = m_mpMyBubbleTime > 0.0f ? m_mpMyBubble : (m_mpMyEmoteTime > 0.0f && m_mpMyEmote >= 0 && m_mpMyEmote < 5 ? std::wstring(L"You ") + EmoteDoing[m_mpMyEmote] : L"");
        if (!mine.empty() && m_thirdPerson) DrawNameTag(mine, XMFLOAT3(m_playerPos.x, m_playerPos.y + 2.7f, m_playerPos.z), 0, true);
    }

    void Renderer::MpTickTimers(float dt)
    {
        m_mpMyBubbleTime = std::max(0.0f, m_mpMyBubbleTime - dt);
        m_mpMyEmoteTime = std::max(0.0f, m_mpMyEmoteTime - dt);
        m_mpHi5Time = std::max(0.0f, m_mpHi5Time - dt);
    }

    // ------------------------------------------------------------------ the Multiplayer panel

    void Renderer::OpenMpPanel()
    {
        LoadMpSettings();
        m_mpPanel = true;
        m_mpPage = 0;
        m_mpSel = 0;
        m_mpTyping = false;
        if (m_mpStatus.empty()) m_mpStatus = MpInRoom() ? L"In room " + m_mpCode : L"Play with friends in a private room.";
        m_audio.Play(Sound::Pickup, 0.5f);
    }

    void Renderer::CloseMpPanel()
    {
        m_mpPanel = false;
        m_mpTyping = false;
        m_audio.Play(Sound::SwordOff, 0.4f);
    }

    std::vector<Renderer::MpRow> Renderer::MpRows() const
    {
        std::vector<MpRow> rows;
        auto add = [&](std::wstring label, int action, int arg = 0, std::wstring id = L"") { rows.push_back({ std::move(label), action, arg, std::move(id) }); };
        if (!MpInRoom())
        {
            add(L"Join the main world (everyone)", ActWorld);
            add(L"Join a friend's group in the main world", ActWorldFriend);
            if (m_mpNeedNameCode) add(L"Enter the name code from your other device", ActUseNameCode);
            add(L"Make a private room (you'll be its host)", ActMake);
            add(m_mpLastCode.empty() ? L"Join a room with its code" : L"Join a room with its code (last: " + m_mpLastCode + L")", ActJoin);
            add(L"Close", ActClose);
            return rows;
        }
        switch (m_mpPage)
        {
        case 0:
            add(L"Emotes: wave, cheer, dance, point, bow", ActEmote);
            add(L"Quick phrases", ActPhrase);
            add(L"Players (" + std::to_wstring(m_mpPlayers.size() + 1) + L")", ActPlayers);
            add(L"Theatre" + (m_mpTheatre.title.empty() ? std::wstring() : L": " + m_mpTheatre.title), ActTheatre);
            add(L"Go to the XiWorld Theatre", ActGoTheatre);
            {
                add(m_mpVoiceChat ? L"Voice: on (turn off)" : L"Voice: off (turn on to hear and talk to players nearby)", ActVoice);
                if (m_mpVoiceChat) add(m_mpVoiceOpenMic ? L"Talking: open mic (switch to hold B to talk)" : L"Talking: hold B to talk (switch to open mic)", ActVoiceMode);
            }
            if (m_mpHost && !m_mpWorld) add(m_mpLocked ? L"Open the room again" : L"Lock the room (nobody new joins)", ActLock);
            if (m_mpHost && m_mpBuilding) add(L"Reset the room's street", ActResetStreet);
            if (m_mpAdmin) add(L"World admin: review pictures", ActAdmin);
            if (m_mpWorld && !m_profileName.empty()) add(m_mpNameCode.empty() ? L"Move my Muse name to another device (get a code)" : L"Name code: " + m_mpNameCode, ActNameCode);
            add(m_mpWorld ? L"Leave the main world" : L"Leave the room", ActLeave);
            add(L"Close", ActClose);
            break;
        case 1:   // emotes
            for (int i = 0; i < 5; ++i) add(EmoteWords[i], ActEmote, i);
            add(L"Back", ActBackPage);
            break;
        case 2:   // phrases
            for (int i = 0; i < static_cast<int>(m_mpPhrases.size()); ++i) add(m_mpPhrases[static_cast<size_t>(i)], ActPhrase, i);
            add(L"Back", ActBackPage);
            break;
        case 3:   // players
            add(L"You: " + m_mpName + (m_mpHost ? L" \u2605 host" : L""), ActBackPage);
            for (auto const& [id, p] : m_mpPlayers)
                add(p.name + (p.host ? L" \u2605 host" : L"") + (p.muted ? L" (hidden)" : L""), ActPlayer, 0, id);
            add(L"Back", ActBackPage);
            break;
        case 4:   // one player
        {
            auto it = m_mpPlayers.find(m_mpTarget);
            if (it == m_mpPlayers.end()) { add(L"Back", ActBackPage); break; }
            auto const& p = it->second;
            add(L"High five " + p.name + L" (stand close, both press)", ActHi5, 0, p.id);
            add(L"Go to " + p.name, ActGoTo, 0, p.id);
            add(p.muted ? L"Show and hear " + p.name + L" again" : L"Hide " + p.name + L"'s phrases, emotes and voice", ActMute, 0, p.id);
            if (m_mpHost || m_mpAdmin) add(p.voiceMuted ? L"Turn " + p.name + L"'s voice back on" : L"Turn " + p.name + L"'s voice off here", ActVoiceMute, p.voiceMuted ? 0 : 1, p.id);
            add(L"Report " + p.name, ActReport, 0, p.id);
            if (m_mpHost) add(L"Give " + p.name + L" the theatre controls", ActGive, 0, p.id);
            if (m_mpHost && !p.host && !m_mpWorld) add(L"Remove " + p.name + L" from the room", ActKick, 0, p.id);
            if (m_mpHost && !p.host && m_mpWorld) add(L"Block " + p.name + L" from the main world", ActBlock, 0, p.id);
            if (m_mpAdmin && m_mpWorld) add(L"Block " + p.name + L"'s device too", ActBlock, 1, p.id);
            if (m_mpAdmin && m_mpWorld) add(p.host ? L"Stop " + p.name + L" being a moderator" : L"Make " + p.name + L" a moderator", ActMod, p.host ? 0 : 1, p.id);
            add(L"Back", ActBackPage);
            break;
        }
        case 5:   // report reasons
            for (int i = 0; i < 5; ++i) add(ReportWords[i], ActReportWhy, i, m_mpTarget);
            add(L"Back", ActBackPage);
            break;
        case 6:   // theatre
            if (MpTheatreControl())
            {
                if (m_mpAsked >= 0 && m_mpAsked < static_cast<int>(m_mpTheatre.list.size()))
                    add(L"Play the request: " + m_mpTheatre.list[static_cast<size_t>(m_mpAsked)][2], ActPlayAsked, m_mpAsked);
                add(L"Pick a video", ActPickVideo);
                if (!m_mpTheatre.src.empty())
                {
                    add(m_mpTheatre.playing ? L"Pause for everyone" : L"Play for everyone", ActPlayPause);
                    add(L"Back 10 seconds", ActBack10);
                    add(L"Forward 10 seconds", ActFwd10);
                    add(L"Stop the show", ActStop);
                }
            }
            else
            {
                add(L"Ask for a video", ActAsk);
                add(L"The host runs the theatre", ActBackPage);
            }
            add(L"Back", ActBackPage);
            break;
        case 7:   // pick a video (controller): the room's list, then same-file videos from the Videos folder
            for (int i = 0; i < static_cast<int>(m_mpTheatre.list.size()); ++i)
                add(m_mpTheatre.list[static_cast<size_t>(i)][2], ActVideo, i);
            for (int i = 0; i < static_cast<int>(m_mpFiles.size()) && i < 12; ++i)
                add(L"Same file for everyone: " + m_mpFiles[static_cast<size_t>(i)], ActVideo, 1000 + i);
            if (m_mpTheatre.list.empty() && m_mpFiles.empty()) add(L"No videos yet: add links to theatre.txt, or videos to your Videos folder", ActBackPage);
            add(L"Back", ActBackPage);
            break;
        case 9:   // owner: pictures waiting for approval
            for (int i = 0; i < static_cast<int>(m_mpPendingPics.size()); ++i)
            {
                add(L"Approve " + m_mpPendingPics[static_cast<size_t>(i)].first + L"'s picture", ActApprove, i);
                add(L"Decline " + m_mpPendingPics[static_cast<size_t>(i)].first + L"'s picture", ActDecline, i);
            }
            if (m_mpPendingPics.empty()) add(L"No pictures waiting", ActBackPage);
            add(L"Back", ActBackPage);
            break;
        case 8:   // ask for a video (everyone else)
            for (int i = 0; i < static_cast<int>(m_mpTheatre.list.size()); ++i)
                add(m_mpTheatre.list[static_cast<size_t>(i)][2], ActAskVideo, i);
            if (m_mpTheatre.list.empty()) add(L"The room's theatre list is empty", ActBackPage);
            add(L"Back", ActBackPage);
            break;
        }
        return rows;
    }

    void Renderer::MpScanVideos()
    {
        m_mpFiles.clear();
        try
        {
            std::wstring folder = LocalFolder() + L"\\Videos";
            WIN32_FIND_DATAW fd{};
            HANDLE h = FindFirstFileExW((folder + L"\\*").c_str(), FindExInfoBasic, &fd, FindExSearchNameMatch, nullptr, 0);
            if (h == INVALID_HANDLE_VALUE) return;
            do
            {
                if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
                std::wstring name(fd.cFileName), lower(name);
                for (auto& c : lower) c = static_cast<wchar_t>(towlower(c));
                for (auto ext : { L".mp4", L".m4v", L".mov", L".mkv", L".webm", L".wmv" })
                {
                    size_t n = wcslen(ext);
                    if (lower.size() > n && lower.compare(lower.size() - n, n, ext) == 0 && name.size() <= 120) { m_mpFiles.push_back(name); break; }
                }
            } while (FindNextFileW(h, &fd) && m_mpFiles.size() < 40);
            FindClose(h);
            std::sort(m_mpFiles.begin(), m_mpFiles.end());
        }
        catch (...) {}
    }

    void Renderer::MpDo(MpRow const& row)
    {
        auto page = [&](int p) { m_mpPage = p; m_mpSel = 0; };
        switch (row.action)
        {
        case ActMake: MpCreateRoom(); break;
        case ActWorld: MpJoinWorld(L""); break;
        case ActWorldFriend: m_mpTyping = true; m_mpTypeKind = 2; m_mpCodeTyped = L"A"; m_mpCodeCursor = 0; m_mpKeyTyping = false; break;
        case ActUseNameCode: m_mpTyping = true; m_mpTypeKind = 1; m_mpCodeTyped = L"AAAAAAAA"; m_mpCodeCursor = 0; break;
        case ActNameCode: m_mpLink->Send("{\"t\":\"name-code\",\"key\":" + JsonText(m_mpDeviceKey) + "}"); break;
        case ActAdmin: m_mpPendingPics.clear(); m_mpLink->Send("{\"t\":\"admin\",\"op\":\"pics\"}"); page(9); break;
        case ActApprove: case ActDecline:
            if (row.arg >= 0 && row.arg < static_cast<int>(m_mpPendingPics.size()))
            {
                std::wstring who = m_mpPendingPics[static_cast<size_t>(row.arg)].first;
                m_mpLink->Send("{\"t\":\"admin\",\"op\":\"approve\",\"name\":" + JsonText(who) + ",\"ok\":" + (row.action == ActApprove ? "true" : "false") + "}");
                m_mpPendingPics.erase(m_mpPendingPics.begin() + row.arg);
                m_mpPicBitmaps.clear();
            }
            break;
        case ActBlock:
            m_mpLink->Send("{\"t\":\"admin\",\"op\":\"block\",\"id\":" + JsonText(row.id) + (row.arg ? ",\"device\":true}" : "}"));
            page(3);
            break;
        case ActMod:
            m_mpLink->Send("{\"t\":\"admin\",\"op\":\"mod\",\"id\":" + JsonText(row.id) + ",\"on\":" + (row.arg ? "true" : "false") + "}");
            break;
        case ActJoin:
            m_mpTyping = true;
            m_mpTypeKind = 0;
            m_mpCodeTyped = m_mpLastCode.size() == 6 ? m_mpLastCode : L"AAAAAA";
            m_mpCodeCursor = 0;
            break;
        case ActClose: CloseMpPanel(); break;
        case ActEmote:
            if (m_mpPage == 0) { page(1); break; }
            m_mpLink->Send(std::string("{\"t\":\"emote\",\"e\":\"") + Utf8(EmoteNames[row.arg]) + "\"}");
            CloseMpPanel();
            break;
        case ActPhrase:
            if (m_mpPage == 0) { page(2); break; }
            m_mpLink->Send("{\"t\":\"say\",\"k\":" + std::to_string(row.arg) + "}");
            CloseMpPanel();
            break;
        case ActPlayers: page(3); break;
        case ActPlayer: m_mpTarget = row.id; page(4); break;
        case ActTheatre: page(6); break;
        case ActGoTheatre:
            m_playerPos = XMFLOAT3(TheatreCentre.x - 6.0f, 0.0f, TheatreCentre.z);
            m_yaw = XM_PIDIV2;   // facing the screen
            m_bodyYaw = m_yaw;
            CloseMpPanel();
            break;
        case ActLock: m_mpLink->Send(std::string("{\"t\":\"lock\",\"on\":") + (m_mpLocked ? "false" : "true") + "}"); break;
        case ActResetStreet: m_mpLink->Send("{\"t\":\"reset\"}"); break;
        case ActLeave: MpLeave(L"You left the room"); m_mpStatus = L"Left the room."; m_mpPage = 0; m_mpSel = 0; break;
        case ActBackPage:
            if (m_mpPage == 4) page(3);
            else if (m_mpPage == 5) page(4);
            else if (m_mpPage == 7 || m_mpPage == 8) page(6);
            else if (m_mpPage == 9) page(0);
            else page(0);
            break;
        case ActHi5:
        {
            m_mpLink->Send("{\"t\":\"hi5\",\"to\":" + JsonText(row.id) + "}");
            auto it = m_mpPlayers.find(row.id);
            if (it != m_mpPlayers.end()) QuestToast(L"High five! " + it->second.name + L" presses high five too", 2.0f);
            CloseMpPanel();
            break;
        }
        case ActGoTo:
        {
            auto it = m_mpPlayers.find(row.id);
            if (it == m_mpPlayers.end()) break;
            XMFLOAT3 p = it->second.pos;
            m_playerPos = XMFLOAT3(p.x + 1.5f * std::sin(it->second.yaw), std::max(0.0f, p.y), p.z - 1.5f * std::cos(it->second.yaw));
            CloseMpPanel();
            break;
        }
        case ActMute:
        {
            auto it = m_mpPlayers.find(row.id);
            if (it != m_mpPlayers.end())
            {
                it->second.muted = !it->second.muted; it->second.bubbleTime = 0.0f; it->second.emoteTime = 0.0f;
                if (it->second.muted) m_audio.StopPlayerVoice(static_cast<uint32_t>(std::hash<std::wstring>{}(it->first)));
            }
            break;
        }
        case ActReport: page(5); break;
        case ActVoice: MpSetVoiceChat(!m_mpVoiceChat); break;
        case ActVoiceMode: m_mpVoiceOpenMic = !m_mpVoiceOpenMic; QuestToast(m_mpVoiceOpenMic ? L"Open mic: nearby players hear you" : L"Hold B to talk", 2.5f); break;
        case ActVoiceMute: m_mpLink->Send("{\"t\":\"voice-mute\",\"id\":" + JsonText(row.id) + ",\"on\":" + (row.arg ? "true" : "false") + "}"); break;
        case ActReportWhy:
            m_mpLink->Send("{\"t\":\"report\",\"id\":" + JsonText(row.id) + ",\"why\":\"" + Utf8(ReportWhy[row.arg]) + "\"}");
            page(3);
            break;
        case ActKick: m_mpLink->Send("{\"t\":\"kick\",\"id\":" + JsonText(row.id) + "}"); page(3); break;
        case ActGive: MpTheatre("give", ",\"id\":" + JsonText(row.id)); QuestToast(L"They run the theatre now", 2.0f); break;
        case ActPlayPause: MpTheatre(m_mpTheatre.playing ? "pause" : "play"); break;
        case ActBack10: case ActFwd10:
        {
            double here = std::max(0.0, MpTheatreTarget(m_mpClock.ServerNow(LocalMs())));
            char buf[48];
            sprintf_s(buf, ",\"pos\":%.2f", std::max(0.0, here + (row.action == ActFwd10 ? 10.0 : -10.0)));
            MpTheatre("seek", buf);
            break;
        }
        case ActStop: MpTheatre("stop"); break;
        case ActPickVideo: MpScanVideos(); page(7); break;
        case ActAsk: page(8); break;
        case ActVideo:
        case ActPlayAsked:
            if (row.arg >= 1000)
            {
                std::wstring file = m_mpFiles[static_cast<size_t>(row.arg - 1000)];
                MpTheatre("load", ",\"mode\":\"file\",\"src\":" + JsonText(file) + ",\"title\":" + JsonText(file));
            }
            else if (row.arg >= 0 && row.arg < static_cast<int>(m_mpTheatre.list.size()))
            {
                auto const& e = m_mpTheatre.list[static_cast<size_t>(row.arg)];
                MpTheatre("load", ",\"mode\":" + JsonText(e[0]) + ",\"src\":" + JsonText(e[1]) + ",\"title\":" + JsonText(e[2]));
            }
            if (row.action == ActPlayAsked) m_mpAsked = -1;
            page(6);
            break;
        case ActAskVideo:
            m_mpLink->Send("{\"t\":\"theatre-ask\",\"i\":" + std::to_string(row.arg) + "}");
            QuestToast(L"Asked for it", 1.5f);
            page(6);
            break;
        default: break;
        }
    }

    void Renderer::UpdateMpPanel(GamepadReading const& r, GamepadButtons previous)
    {
        auto pressed = [&](GamepadButtons b) { return Has(r.Buttons, b) && !Has(previous, b); };
        bool up = pressed(GamepadButtons::DPadUp) || (r.LeftThumbstickY > 0.6 && m_prevStickY <= 0.6);
        bool down = pressed(GamepadButtons::DPadDown) || (r.LeftThumbstickY < -0.6 && m_prevStickY >= -0.6);
        m_prevStickY = r.LeftThumbstickY;

        if (m_mpTyping)
        {
            // A code or a name, a letter at a time: D-pad up/down change the letter, left/right move (right past the
            // end adds a letter to a name), Y removes one. A keyboard just types it.
            std::wstring letters = m_mpTypeKind == 2 ? std::wstring(L"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789 _-") : std::wstring(CodeLetters);
            int length = MpTypeLength();
            if (m_mpTypeKind != 2 && static_cast<int>(m_mpCodeTyped.size()) != length) m_mpCodeTyped.assign(static_cast<size_t>(length), L'A');
            if (m_mpTypeKind == 2 && m_mpCodeTyped.empty()) m_mpCodeTyped = L"A";
            m_mpCodeCursor = std::clamp(m_mpCodeCursor, 0, static_cast<int>(m_mpCodeTyped.size()) - 1);
            size_t at = letters.find(m_mpCodeTyped[static_cast<size_t>(m_mpCodeCursor)]);
            if (at == std::wstring::npos) at = 0;
            if (up) m_mpCodeTyped[static_cast<size_t>(m_mpCodeCursor)] = letters[(at + 1) % letters.size()];
            if (down) m_mpCodeTyped[static_cast<size_t>(m_mpCodeCursor)] = letters[(at + letters.size() - 1) % letters.size()];
            if (pressed(GamepadButtons::DPadRight))
            {
                if (m_mpTypeKind == 2 && m_mpCodeCursor == static_cast<int>(m_mpCodeTyped.size()) - 1 && m_mpCodeTyped.size() < 24) m_mpCodeTyped += L'A';
                m_mpCodeCursor = std::min(static_cast<int>(m_mpCodeTyped.size()) - 1, m_mpCodeCursor + 1);
            }
            if (pressed(GamepadButtons::DPadLeft)) m_mpCodeCursor = std::max(0, m_mpCodeCursor - 1);
            if (pressed(GamepadButtons::Y) && m_mpTypeKind == 2 && m_mpCodeTyped.size() > 1)
            {
                m_mpCodeTyped.erase(static_cast<size_t>(m_mpCodeCursor), 1);
                m_mpCodeCursor = std::max(0, m_mpCodeCursor - 1);
            }
            if (pressed(GamepadButtons::B)) { m_mpTyping = false; return; }
            if (pressed(GamepadButtons::A) || pressed(GamepadButtons::Menu)) MpTypeDone();
            return;
        }

        auto rows = MpRows();
        int count = static_cast<int>(rows.size());
        if (count == 0) return;
        m_mpSel = std::clamp(m_mpSel, 0, count - 1);
        if (up) { m_mpSel = (m_mpSel + count - 1) % count; m_audio.Play(Sound::Land, 0.3f); }
        if (down) { m_mpSel = (m_mpSel + 1) % count; m_audio.Play(Sound::Land, 0.3f); }
        if (pressed(GamepadButtons::View) || pressed(GamepadButtons::Menu)) { CloseMpPanel(); return; }
        if (pressed(GamepadButtons::B))
        {
            if (m_mpPage == 0) CloseMpPanel();
            else MpDo(MpRow{ L"", ActBackPage, 0, L"" });
            return;
        }
        if (pressed(GamepadButtons::A)) MpDo(rows[static_cast<size_t>(m_mpSel)]);
    }

    int Renderer::MpTypeLength() const { return m_mpTypeKind == 0 ? 6 : m_mpTypeKind == 1 ? 8 : 24; }

    void Renderer::MpTypeDone()
    {
        m_mpTyping = false;
        std::wstring text = MpTrim(m_mpCodeTyped);
        if (m_mpTypeKind == 0) MpJoin(text, L"");
        else if (m_mpTypeKind == 1) { m_mpTransfer = text; MpJoinWorld(L""); }
        else MpJoinWorld(text);
    }

    void Renderer::MpTypeChar(wchar_t c)
    {
        if (!m_mpTyping) return;
        if (c == L'\b')
        {
            if (m_mpTypeKind == 2 && !m_mpCodeTyped.empty()) { m_mpCodeTyped.pop_back(); m_mpCodeCursor = std::max(0, static_cast<int>(m_mpCodeTyped.size()) - 1); }
            else m_mpCodeCursor = std::max(0, m_mpCodeCursor - 1);
            return;
        }
        if (c == L'\r' || c == L'\n') { MpTypeDone(); return; }
        if (m_mpTypeKind == 2)
        {
            // A friend's Muse name, typed as it is.
            if (c < 32) return;
            if (m_mpKeyTyping == false) { m_mpCodeTyped.clear(); m_mpKeyTyping = true; }
            if (m_mpCodeTyped.size() < 24) m_mpCodeTyped += c;
            m_mpCodeCursor = static_cast<int>(m_mpCodeTyped.size()) - 1;
            return;
        }
        c = static_cast<wchar_t>(towupper(c));
        if (!wcschr(CodeLetters, c) || c == 0) return;
        int length = MpTypeLength();
        if (static_cast<int>(m_mpCodeTyped.size()) != length) m_mpCodeTyped.assign(static_cast<size_t>(length), L'A');
        m_mpCodeTyped[static_cast<size_t>(m_mpCodeCursor)] = c;
        m_mpCodeCursor = std::min(length - 1, m_mpCodeCursor + 1);
    }

    // A picture waiting for Xi's approval, drawn next to its row on the owner's review page.
    ID2D1Bitmap1* Renderer::MpPendingBitmap(int index)
    {
        if (index < 0 || index >= static_cast<int>(m_mpPendingPics.size())) return nullptr;
        auto const& name = m_mpPendingPics[static_cast<size_t>(index)].first;
        auto found = m_mpPicBitmaps.find(name);
        if (found != m_mpPicBitmaps.end()) return found->second.get();
        com_ptr<ID2D1Bitmap1> bitmap;
        try
        {
            auto buffer = winrt::Windows::Security::Cryptography::CryptographicBuffer::DecodeFromBase64String(to_hstring(m_mpPendingPics[static_cast<size_t>(index)].second));
            com_array<uint8_t> bytes;
            winrt::Windows::Security::Cryptography::CryptographicBuffer::CopyToByteArray(buffer, bytes);
            com_ptr<IWICImagingFactory> wic;
            check_hresult(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(wic.put())));
            com_ptr<IWICStream> stream;
            check_hresult(wic->CreateStream(stream.put()));
            check_hresult(stream->InitializeFromMemory(bytes.data(), static_cast<DWORD>(bytes.size())));
            com_ptr<IWICBitmapDecoder> decoder;
            check_hresult(wic->CreateDecoderFromStream(stream.get(), nullptr, WICDecodeMetadataCacheOnLoad, decoder.put()));
            com_ptr<IWICBitmapFrameDecode> frame;
            check_hresult(decoder->GetFrame(0, frame.put()));
            com_ptr<IWICFormatConverter> converter;
            check_hresult(wic->CreateFormatConverter(converter.put()));
            check_hresult(converter->Initialize(frame.get(), GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom));
            D2D1_BITMAP_PROPERTIES1 props = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_NONE,
                D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
            check_hresult(m_d2dContext->CreateBitmapFromWicBitmap(converter.get(), &props, bitmap.put()));
        }
        catch (...) { bitmap = nullptr; }
        m_mpPicBitmaps[name] = bitmap;
        return bitmap.get();
    }

    void Renderer::DrawMpPanel()
    {
        float w = static_cast<float>(m_width), h = static_cast<float>(m_height);
        auto rows = MpRows();
        float rowH = 46.0f;
        float pw = std::min(820.0f, w - 40.0f), ph = 170.0f + (m_mpTyping ? 120.0f : rowH * static_cast<float>(rows.size()));
        ph = std::min(ph, h - 20.0f);
        float x = (w - pw) * 0.5f, y = std::max(10.0f, (h - ph) * 0.5f);
        D2D1_ROUNDED_RECT panel = D2D1::RoundedRect(D2D1::RectF(x, y, x + pw, y + ph), 16.0f, 16.0f);
        m_d2dContext->FillRoundedRectangle(panel, m_panelBrush.get());
        m_d2dContext->DrawRoundedRectangle(panel, m_accentBrush.get(), 2.0f);
        std::wstring title = MpInRoom() ? L"Multiplayer \u00B7 room " + m_mpCode : L"Multiplayer";
        m_d2dContext->DrawText(title.c_str(), static_cast<UINT32>(title.size()), m_titleFormat.get(),
            D2D1::RectF(x + 24, y + 10, x + pw - 24, y + 56), m_accentBrush.get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
        std::wstring sub = L"You play as " + (m_profileName.empty() ? std::wstring(L"XiRo (set your Muse name with F2)") : m_profileName) + L". ";
        sub += m_mpStatus;
        m_d2dContext->DrawText(sub.c_str(), static_cast<UINT32>(sub.size()), m_textFormat.get(),
            D2D1::RectF(x + 24, y + 58, x + pw - 24, y + 110), m_textBrush.get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);

        if (m_mpTyping)
        {
            const wchar_t* what = m_mpTypeKind == 0 ? L"the 6-letter room code" : m_mpTypeKind == 1 ? L"the 8-letter name code from your other device" : L"your friend's Muse name";
            std::wstring hint = m_keysOnly ? std::wstring(L"Type ") + what + L", then Enter."
                : std::wstring(L"Enter ") + what + L". D-pad up/down: letter \u00B7 left/right: move" + (m_mpTypeKind == 2 ? L" \u00B7 Y: delete" : L"") + L" \u00B7 A: done \u00B7 B: back";
            m_d2dContext->DrawText(hint.c_str(), static_cast<UINT32>(hint.size()), m_textFormat.get(),
                D2D1::RectF(x + 24, y + 116, x + pw - 24, y + 146), m_textBrush.get());
            int n = static_cast<int>(m_mpCodeTyped.size());
            float cell = std::min(56.0f, (pw - 60.0f) / std::max(1, n));
            for (int i = 0; i < n; ++i)
            {
                float cx = x + pw * 0.5f - cell * n * 0.5f + i * cell;
                D2D1_ROUNDED_RECT box = D2D1::RoundedRect(D2D1::RectF(cx, y + 156, cx + cell - 8, y + 216), 8.0f, 8.0f);
                m_d2dContext->DrawRoundedRectangle(box, i == m_mpCodeCursor ? m_goldBrush.get() : m_accentBrush.get(), i == m_mpCodeCursor ? 3.0f : 1.5f);
                wchar_t letter[2] = { m_mpCodeTyped[static_cast<size_t>(i)], 0 };
                m_d2dContext->DrawText(letter, 1, m_titleFormat.get(), D2D1::RectF(cx + 8, y + 162, cx + cell, y + 216), m_textBrush.get());
            }
            return;
        }
        int first = 0;
        int visible = std::max(1, static_cast<int>((ph - 130.0f) / rowH));
        if (m_mpSel >= visible) first = m_mpSel - visible + 1;
        for (int i = first; i < static_cast<int>(rows.size()) && i < first + visible; ++i)
        {
            float ry = y + 118.0f + (i - first) * rowH;
            D2D1_RECT_F rect = D2D1::RectF(x + 14, ry, x + pw - 14, ry + rowH - 6);
            if (HudHover(rect)) m_mpSel = i;
            if (i == m_mpSel) m_d2dContext->DrawRoundedRectangle(D2D1::RoundedRect(rect, 10.0f, 10.0f), m_accentBrush.get(), 2.5f);
            auto const& label = rows[static_cast<size_t>(i)].label;
            m_d2dContext->DrawText(label.c_str(), static_cast<UINT32>(label.size()), m_textFormat.get(),
                D2D1::RectF(x + 30, ry + 8, x + pw - 30, ry + rowH), m_textBrush.get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
            if (m_mpPage == 9 && rows[static_cast<size_t>(i)].action == ActApprove)
                if (ID2D1Bitmap1* pic = MpPendingBitmap(rows[static_cast<size_t>(i)].arg))
                    m_d2dContext->DrawBitmap(pic, D2D1::RectF(x + pw - 14 - 2 * rowH + 6, ry, x + pw - 20, ry + 2 * rowH - 12));
        }
    }

    // ------------------------------------------------------------------ self-test (XiWorld.exe --mp-selftest)

    // Two copies of XiWorld.exe on a local copy of the room server (server/xiworld-rooms/test/local-server.mjs) check
    // each other: first in a private room (they see each other move, building is off, the theatre clocks agree), then
    // in the main world (the guest's picture waits for the owner's approval, then shows).
    void Renderer::StartMpSelfTest(std::wstring const& role, std::wstring const& server, std::wstring const& room, std::wstring const& hostKey, std::wstring const& adminKey)
    {
        m_mpSelfTest = true;
        m_mpTestRole = role;
        m_mpTestStep = 0;
        m_mpTestTimer = 1.0f;
        m_mpTestTime = 0.0f;
        m_mpTestStartMs = LocalMs();
        LoadMpSettings();
        m_mpServer = server;
        m_mpTestRoom = room;
        m_mpTestKey = hostKey;
        m_mpAdminKey = adminKey;
        XiCrash::EventW(L"MP self-test: starting as %ls on %ls, room %ls.", role.c_str(), server.c_str(), room.c_str());
    }

    void Renderer::MpSelfTestStep(float dt)
    {
        m_mpTestTime = static_cast<float>((LocalMs() - m_mpTestStartMs) / 1000.0);
        if (m_mpTestStep >= 100) return;
        if (m_mpTestTime > 280.0f && m_mpTestStep < 99)
        {
            m_mpTestFail += L"timed out at step " + std::to_wstring(m_mpTestStep) + L"; ";
            m_mpTestStep = 99;
        }
        if ((m_mpTestTimer -= dt) > 0.0f) return;
        m_mpTestTimer = 0.2f;
        bool host = m_mpTestRole == L"host";
        auto other = [&]() -> RemotePlayer* { for (auto& [id, p] : m_mpPlayers) return &p; return nullptr; };
        auto fail = [&](std::wstring const& what) { m_mpTestFail += what + L"; "; };
        auto hasError = [&](const wchar_t* code) { return std::find(m_mpTestErrors.begin(), m_mpTestErrors.end(), code) != m_mpTestErrors.end(); };
        int& s = m_mpTestStep;
        if (s >= 3 && s <= 11)   // keep walking in a circle while in the room, so the other copy keeps getting moves
        {
            float a = m_mpTestTime * (host ? 1.2f : -1.2f);
            m_playerPos = XMFLOAT3((host ? 4.0f : -4.0f) + 2.0f * std::cos(a), 0.0f, 2.0f * std::sin(a));
            m_bodyYaw = a;
            m_moveAmount = 0.5f;
        }
        switch (s)
        {
        case 0:
            if (m_profileSetup) CloseProfileSetup();
            if (m_gamebar) CloseGamebar();
            if (m_controlsCard) CloseControlsCard();
            MpJoin(m_mpTestRoom, m_mpTestKey);
            s = 1;
            break;
        case 1:   // in the room
            if (MpInRoom() && m_mpClock.Samples() >= 3) { s = 2; m_mpTestMark = m_mpTestTime; }
            break;
        case 2:   // the other player arrives
            if (other()) { s = 3; m_mpTestMark = m_mpTestTime; XiCrash::EventW(L"MP self-test: sees %ls as %ls, picture %ls.", other()->name.c_str(), other()->avatar.c_str(), other()->pic.empty() ? L"no" : L"yes"); }
            else if (m_mpTestTime - m_mpTestMark > 60.0f) { fail(L"never saw the other player"); s = 99; }
            break;
        case 3:   // walking in a circle; the other's moves must arrive
        {
            RemotePlayer* o = other();
            if (o && o->poses >= (host ? 15 : 6))   // a copy behind the other window gets few frames, so it sends fewer moves
            {
                XiCrash::Event("MP self-test: %d poses from the other player; last at %.2f, %.2f; %d sent.", o->poses, o->pos.x, o->pos.z, m_mpPosesSent);
                s = 4;
                m_mpTestMark = m_mpTestTime;
            }
            else if (m_mpTestTime - m_mpTestMark > 60.0f)
            {
                fail(L"the other player's moves didn't arrive (" + std::to_wstring(o ? o->poses : -1) + L" poses, " + std::to_wstring(m_mpPosesSent) + L" sent)");
                s = 99;
            }
            break;
        }
        case 4:   // no building in multiplayer: the city menu stays shut, and the room refuses a piece
            OpenCityMenu();
            if (m_cityMenu) { fail(L"the city menu opened in multiplayer"); CloseCityMenu(); }
            m_mpLink->Send("{\"t\":\"place\",\"item\":\"Bench\",\"p\":[1,0,1],\"r\":0}");
            s = 5;
            m_mpTestMark = m_mpTestTime;
            break;
        case 5:
            if (hasError(L"no-building")) { XiCrash::Event("MP self-test: building is off in multiplayer."); s = 8; }
            else if (m_mpTestTime - m_mpTestMark > 5.0f) { fail(L"the room took a piece"); s = 8; }
            break;
        case 8:   // the host starts a show; both write down the theatre target (the build checks they agree)
            if (host) MpTheatre("load", ",\"mode\":\"url\",\"src\":\"https://example.com/xiworld-selftest.mp4\",\"title\":\"Self-test\"");
            s = 9;
            m_mpTestMark = m_mpTestTime;
            break;
        case 9:
            if (m_mpTheatre.src == L"https://example.com/xiworld-selftest.mp4" && m_mpTheatre.playing)
            {
                if (m_mpTestTime - m_mpTestMark > 3.0f)
                {
                    for (int i = 0; i < 3; ++i)
                    {
                        double local = LocalMs();
                        XiCrash::Event("MP theatre check: target %.4f s at local %.3f ms (round trip %.1f ms).",
                            MpTheatreTarget(m_mpClock.ServerNow(local)), local, m_mpClock.RoundTrip());
                    }
                    s = 10;
                    m_mpTestMark = m_mpTestTime;
                }
            }
            else if (m_mpTestTime - m_mpTestMark > 30.0f) { fail(L"the theatre show never arrived"); s = 99; }
            break;
        case 10:  // an emote and a phrase go out, then on to the main world
            m_mpLink->Send("{\"t\":\"emote\",\"e\":\"wave\"}");
            m_mpLink->Send("{\"t\":\"say\",\"k\":0}");
            s = 11;
            m_mpTestMark = m_mpTestTime;
            break;
        case 11:  // the host waits for the guest's phrase (the guest is done in the room), then goes first
            if (host ? ((m_mpTestHeardSay && m_mpTestTime - m_mpTestMark > 1.0f) || m_mpTestTime - m_mpTestMark > 90.0f)
                     : m_mpTestTime - m_mpTestMark > 10.0f)
            {
                MpLeave(nullptr);
                MpJoinWorld(host ? L"" : L"Destiny");
                s = 20;
                m_mpTestMark = m_mpTestTime;
            }
            break;
        case 20:  // in the main world, in the same group
            if (MpInRoom() && m_mpWorld && other())
            {
                XiCrash::EventW(L"MP world: in group %ls%ls; sees %ls as %ls, picture %ls.", m_mpCode.c_str(), m_mpAdmin ? L" as the owner" : L"",
                    other()->name.c_str(), other()->avatar.c_str(), other()->pic.empty() ? L"no" : L"yes");
                if (host && !m_mpAdmin) fail(L"the owner key didn't make the host the owner");
                if (host && !other()->pic.empty()) fail(L"the guest's picture showed before approval");
                if (host) m_mpLink->Send("{\"t\":\"admin\",\"op\":\"pics\"}");
                s = 21;
                m_mpTestMark = m_mpTestTime;
            }
            else if (m_mpTestTime - m_mpTestMark > 60.0f) { fail(L"didn't meet in the main world"); s = 99; }
            break;
        case 21:  // the owner approves the guest's picture; it reaches both
            if (host)
            {
                bool listed = false;
                for (auto const& pic : m_mpPendingPics) if (pic.first == L"Tester") listed = true;
                if (listed)
                {
                    m_mpLink->Send("{\"t\":\"admin\",\"op\":\"approve\",\"name\":\"Tester\",\"ok\":true}");
                    m_mpPendingPics.clear();
                    s = 22;
                    m_mpTestMark = m_mpTestTime;
                }
                else if (m_mpTestTime - m_mpTestMark > 30.0f) { fail(L"the guest's picture wasn't waiting for approval"); s = 99; }
            }
            else
            {
                if (m_mpPicApproved) { XiCrash::Event("MP world: my picture was approved."); s = 23; }
                else if (m_mpTestTime - m_mpTestMark > 60.0f) { fail(L"my picture was never approved"); s = 99; }
            }
            break;
        case 22:
            if (other() && !other()->pic.empty()) { XiCrash::Event("MP world: the guest's picture shows after approval."); s = 23; }
            else if (m_mpTestTime - m_mpTestMark > 30.0f) { fail(L"the approved picture didn't arrive"); s = 99; }
            break;
        case 23:
            if (m_mpTestTime - m_mpTestMark > 3.0f) s = 99;
            break;
        case 99:
        default:
            if (m_mpTestFail.empty())
                XiCrash::EventW(L"Multiplayer self-test: PASS (%ls, room and main world).", m_mpTestRole.c_str());
            else
                XiCrash::EventW(L"Multiplayer self-test: FAIL (%ls): %ls", m_mpTestRole.c_str(), m_mpTestFail.c_str());
            s = 100;
            break;
        }
    }
}

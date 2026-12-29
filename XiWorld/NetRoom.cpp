// © 2026 King Ximan. All rights reserved.
// XiWorld 1.42 multiplayer - the link to one room (see NetRoom.h).
#include "pch.h"
#include "NetRoom.h"

#include <chrono>
#include <cstring>
#include <winrt/Windows.Networking.Sockets.h>
#include <winrt/Windows.Web.h>
#include <winrt/Windows.Web.Http.h>
#include <winrt/Windows.Data.Json.h>

using namespace winrt;
using namespace winrt::Windows::Foundation;
using namespace winrt::Windows::Networking::Sockets;
using namespace winrt::Windows::Storage::Streams;
using winrt::Windows::Web::WebErrorStatus;

namespace XiWorld
{
    double LocalMs()
    {
        using namespace std::chrono;
        return duration<double, std::milli>(steady_clock::now().time_since_epoch()).count();
    }

    std::string Utf8(std::wstring const& text)
    {
        if (text.empty()) return {};
        int len = WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
        std::string out(static_cast<size_t>(std::max(0, len)), '\0');
        if (len > 0) WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), out.data(), len, nullptr, nullptr);
        return out;
    }

    std::wstring Wide(std::string const& text)
    {
        if (text.empty()) return {};
        int len = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
        std::wstring out(static_cast<size_t>(std::max(0, len)), L'\0');
        if (len > 0) MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), out.data(), len);
        return out;
    }

    std::string JsonText(std::wstring const& text)
    {
        std::string s = Utf8(text), out = "\"";
        for (unsigned char c : s)
        {
            switch (c)
            {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20) { char buf[8]; sprintf_s(buf, "\\u%04x", c); out += buf; }
                else out += static_cast<char>(c);
            }
        }
        return out + "\"";
    }

    std::wstring RoomSocketUrl(std::wstring const& base, std::wstring const& code)
    {
        std::wstring b = base;
        while (!b.empty() && b.back() == L'/') b.pop_back();
        if (b.rfind(L"https://", 0) == 0) b = L"wss://" + b.substr(8);
        else if (b.rfind(L"http://", 0) == 0) b = L"ws://" + b.substr(7);
        return b + L"/rooms/" + code + L"/ws";
    }

    // ------------------------------------------------------------------ the socket

    RoomLink::~RoomLink() { Close(); }

    void RoomLink::Connect(std::wstring const& url)
    {
        Close();
        m_stop = false;
        m_closeCode = 0;
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_out.clear();
            m_in.clear();
            m_error.clear();
        }
        m_state = State::Connecting;
        m_lastHeard = LocalMs();
        m_thread = std::thread([this, url] { Run(url); });
    }

    void RoomLink::Send(std::string const& json)
    {
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            if (m_out.size() > 400) m_out.pop_front();   // never let a stalled link grow without end
            m_out.push_back(json);
        }
        m_wake.notify_one();
    }

    bool RoomLink::Poll(std::string& message, double* arrivedMs)
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (m_in.empty()) return false;
        message = std::move(m_in.front().first);
        if (arrivedMs) *arrivedMs = m_in.front().second;
        m_in.pop_front();
        return true;
    }

    std::wstring RoomLink::Error() const
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        return m_error;
    }

    void RoomLink::Close()
    {
        m_stop = true;
        m_wake.notify_all();
        if (m_thread.joinable()) m_thread.join();
        if (m_state != State::Idle) m_state = State::Closed;
    }

    void RoomLink::Run(std::wstring url)
    {
        try { winrt::init_apartment(winrt::apartment_type::multi_threaded); } catch (...) {}
        try
        {
            MessageWebSocket socket;
            socket.Control().MessageType(SocketMessageType::Utf8);
            socket.Control().ReceiveMode(MessageWebSocketReceiveMode::FullMessage);
            socket.MessageReceived([this](MessageWebSocket const&, MessageWebSocketMessageReceivedEventArgs const& args)
            {
                try
                {
                    DataReader reader = args.GetDataReader();
                    uint32_t n = reader.UnconsumedBufferLength();
                    std::string text(n, '\0');
                    if (n) reader.ReadBytes(array_view<uint8_t>(reinterpret_cast<uint8_t*>(text.data()), reinterpret_cast<uint8_t*>(text.data()) + n));
                    double arrived = LocalMs();
                    m_lastHeard = arrived;
                    std::lock_guard<std::mutex> lock(m_mutex);
                    if (m_in.size() < 2000) m_in.emplace_back(std::move(text), arrived);
                }
                catch (...) {}
            });
            socket.Closed([this](IWebSocket const&, WebSocketClosedEventArgs const& args)
            {
                m_closeCode = args.Code();
                {
                    std::lock_guard<std::mutex> lock(m_mutex);
                    if (m_error.empty()) m_error = std::wstring(args.Reason().c_str());
                }
                m_state = State::Closed;
                m_wake.notify_all();
            });
            socket.ConnectAsync(Uri(hstring(url))).get();
            DataWriter writer(socket.OutputStream());
            m_state = State::Open;
            m_lastHeard = LocalMs();
            while (!m_stop && m_state == State::Open)
            {
                std::deque<std::string> batch;
                {
                    std::unique_lock<std::mutex> lock(m_mutex);
                    m_wake.wait_for(lock, std::chrono::milliseconds(250), [this] { return m_stop || !m_out.empty() || m_state != State::Open; });
                    batch.swap(m_out);
                }
                for (auto const& msg : batch)
                {
                    if (m_stop || m_state != State::Open) break;
                    writer.WriteBytes(array_view<uint8_t const>(reinterpret_cast<uint8_t const*>(msg.data()), reinterpret_cast<uint8_t const*>(msg.data()) + msg.size()));
                    writer.StoreAsync().get();
                }
            }
            try { writer.DetachStream(); } catch (...) {}
            try { socket.Close(1000, L"bye"); } catch (...) {}
        }
        catch (hresult_error const& e)
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            WebErrorStatus status = WebSocketError::GetStatus(e.code());
            if (status == WebErrorStatus::CannotConnect || status == WebErrorStatus::ServerUnreachable || status == WebErrorStatus::HostNameNotResolved)
                m_error = L"Can't reach the XiWorld room server. Check the internet connection.";
            else m_error = std::wstring(e.message().c_str());
        }
        catch (...)
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_error = L"The room connection stopped.";
        }
        m_state = State::Closed;
    }

    // ------------------------------------------------------------------ the server's clock

    void ServerClock::Sample(double sentMs, double serverMs, double receivedMs)
    {
        double rtt = receivedMs - sentMs;
        if (rtt < 0.0 || rtt > 10000.0) return;
        m_offset[m_next] = serverMs - (sentMs + receivedMs) * 0.5;
        m_rtt[m_next] = rtt;
        m_next = (m_next + 1) % Keep;
        m_count = std::min(m_count + 1, Keep);
    }

    void ServerClock::SampleRough(double serverMs, double localMs)
    {
        // A round trip no real ping has, so the first pong replaces it.
        m_offset[m_next] = serverMs - localMs;
        m_rtt[m_next] = 1.0e9;
        m_next = (m_next + 1) % Keep;
        m_count = std::min(m_count + 1, Keep);
    }

    double ServerClock::Offset() const
    {
        if (!m_count) return 0.0;
        int best = 0;
        for (int i = 1; i < m_count; ++i) if (m_rtt[i] < m_rtt[best]) best = i;
        return m_offset[best];
    }

    double ServerClock::RoundTrip() const
    {
        if (!m_count) return 0.0;
        double best = m_rtt[0];
        for (int i = 1; i < m_count; ++i) best = std::min(best, m_rtt[i]);
        return best >= 1.0e9 ? 0.0 : best;
    }

    // ------------------------------------------------------------------ making a room

    std::future<CreatedRoom> CreateRoom(std::wstring const& base)
    {
        return std::async(std::launch::async, [base]() -> CreatedRoom
        {
            CreatedRoom result;
            try { winrt::init_apartment(winrt::apartment_type::multi_threaded); } catch (...) {}
            try
            {
                std::wstring b = base;
                while (!b.empty() && b.back() == L'/') b.pop_back();
                winrt::Windows::Web::Http::HttpClient client;
                auto response = client.PostAsync(Uri(hstring(b + L"/rooms")), winrt::Windows::Web::Http::HttpStringContent(L"{}")).get();
                hstring body = response.Content().ReadAsStringAsync().get();
                winrt::Windows::Data::Json::JsonObject json{ nullptr };
                if (!response.IsSuccessStatusCode() || !winrt::Windows::Data::Json::JsonObject::TryParse(body, json))
                {
                    result.error = L"The room server couldn't make a room just now.";
                    return result;
                }
                result.code = std::wstring(json.GetNamedString(L"code", L"").c_str());
                result.hostKey = std::wstring(json.GetNamedString(L"hostKey", L"").c_str());
                result.ok = result.code.size() == 6 && !result.hostKey.empty();
                if (!result.ok) result.error = L"The room server sent back something unexpected.";
            }
            catch (...)
            {
                result.error = L"Can't reach the XiWorld room server. Check the internet connection.";
            }
            return result;
        });
    }

    namespace
    {
        const int StepTable[89] = {
            7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97,
            107, 118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796,
            876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428,
            4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350,
            22385, 24623, 27086, 29794, 32767 };
        const int IndexTable[16] = { -1, -1, -1, -1, 2, 4, 6, 8, -1, -1, -1, -1, 2, 4, 6, 8 };
        const char B64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

        int DecodeNibble(int nibble, int& predicted, int& index)
        {
            int step = StepTable[index];
            int diff = step >> 3;
            if (nibble & 4) diff += step;
            if (nibble & 2) diff += step >> 1;
            if (nibble & 1) diff += step >> 2;
            predicted += (nibble & 8) ? -diff : diff;
            predicted = std::clamp(predicted, -32768, 32767);
            index = std::clamp(index + IndexTable[nibble], 0, 88);
            return predicted;
        }
    }

    std::string EncodeVoiceChunk(std::vector<int16_t> const& pcm)
    {
        if (pcm.empty()) return {};
        std::vector<uint8_t> bytes;
        int predicted = pcm[0], index = 0;
        bytes.push_back(static_cast<uint8_t>(predicted & 0xFF));
        bytes.push_back(static_cast<uint8_t>((predicted >> 8) & 0xFF));
        bytes.push_back(static_cast<uint8_t>(index));
        uint8_t pending = 0;
        bool half = false;
        for (size_t i = 1; i < pcm.size(); ++i)
        {
            int step = StepTable[index];
            int diff = pcm[i] - predicted;
            int nibble = 0;
            if (diff < 0) { nibble = 8; diff = -diff; }
            if (diff >= step) { nibble |= 4; diff -= step; }
            if (diff >= step >> 1) { nibble |= 2; diff -= step >> 1; }
            if (diff >= step >> 2) nibble |= 1;
            DecodeNibble(nibble, predicted, index);   // keep the encoder in step with the decoder
            if (!half) { pending = static_cast<uint8_t>(nibble); half = true; }
            else { bytes.push_back(static_cast<uint8_t>(pending | (nibble << 4))); half = false; }
        }
        if (half) bytes.push_back(pending);
        std::string out;
        out.reserve((bytes.size() + 2) / 3 * 4);
        for (size_t i = 0; i < bytes.size(); i += 3)
        {
            uint32_t v = bytes[i] << 16;
            if (i + 1 < bytes.size()) v |= bytes[i + 1] << 8;
            if (i + 2 < bytes.size()) v |= bytes[i + 2];
            out += B64[(v >> 18) & 63];
            out += B64[(v >> 12) & 63];
            out += i + 1 < bytes.size() ? B64[(v >> 6) & 63] : '=';
            out += i + 2 < bytes.size() ? B64[v & 63] : '=';
        }
        return out;
    }

    std::vector<int16_t> DecodeVoiceChunk(std::string const& base64)
    {
        std::vector<uint8_t> bytes;
        uint32_t v = 0;
        int bits = 0;
        for (char c : base64)
        {
            const char* at = std::strchr(B64, c);
            if (c == '=' || !at || c == '\0') continue;
            v = (v << 6) | static_cast<uint32_t>(at - B64);
            bits += 6;
            if (bits >= 8) { bits -= 8; bytes.push_back(static_cast<uint8_t>((v >> bits) & 0xFF)); }
        }
        std::vector<int16_t> pcm;
        if (bytes.size() < 3) return pcm;
        int predicted = static_cast<int16_t>(bytes[0] | (bytes[1] << 8)), index = std::clamp<int>(bytes[2], 0, 88);
        pcm.reserve((bytes.size() - 3) * 2 + 1);
        pcm.push_back(static_cast<int16_t>(predicted));
        for (size_t i = 3; i < bytes.size(); ++i)
        {
            pcm.push_back(static_cast<int16_t>(DecodeNibble(bytes[i] & 15, predicted, index)));
            pcm.push_back(static_cast<int16_t>(DecodeNibble(bytes[i] >> 4, predicted, index)));
        }
        return pcm;
    }
}

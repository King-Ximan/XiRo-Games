// © 2026 King Ximan. All rights reserved.
// XiWorld 1.42 multiplayer - the link to one room on the XiWorld room server (server/xiworld-rooms).
//
// One secure WebSocket per room, run on its own thread so the game never waits on the network: messages the game
// sends are queued, and what arrives is kept in a queue the game reads once a frame. ServerClock works out the
// server's clock from ping and pong (the shared theatre plays to it), and CreateRoom asks the server for a new
// room code. Only the Muse name and avatar of the player ever go to the server.
#pragma once

#include <atomic>
#include <condition_variable>
#include <deque>
#include <future>
#include <mutex>
#include <string>
#include <thread>

namespace XiWorld
{
    double LocalMs();   // a steady clock in milliseconds (the same on every process on this machine)

    class RoomLink
    {
    public:
        enum class State { Idle, Connecting, Open, Closed };
        RoomLink() = default;
        RoomLink(RoomLink const&) = delete;
        RoomLink& operator=(RoomLink const&) = delete;
        ~RoomLink();

        void Connect(std::wstring const& url);     // ws:// or wss:// address of the room's socket
        void Send(std::string const& json);         // UTF-8 JSON, sent in order
        bool Poll(std::string& message, double* arrivedMs = nullptr);   // the next message that arrived, if any, and LocalMs() when it did
        void Close();                               // closes and waits for the thread
        State GetState() const { return m_state.load(); }
        uint16_t CloseCode() const { return m_closeCode.load(); }
        std::wstring Error() const;
        double LastHeard() const { return m_lastHeard.load(); }   // LocalMs() when something last arrived

    private:
        void Run(std::wstring url);
        std::thread m_thread;
        std::atomic<State> m_state{ State::Idle };
        std::atomic<bool> m_stop{ false };
        std::atomic<uint16_t> m_closeCode{ 0 };
        std::atomic<double> m_lastHeard{ 0.0 };
        mutable std::mutex m_mutex;
        std::condition_variable m_wake;
        std::deque<std::string> m_out;
        std::deque<std::pair<std::string, double>> m_in;   // with LocalMs() on arrival, so a slow frame doesn't skew the clock
        std::wstring m_error;
    };

    // The server's clock, from ping/pong pairs: the offset of the pair with the shortest round trip wins.
    class ServerClock
    {
    public:
        void Reset() { m_count = 0; m_next = 0; }
        void Sample(double sentMs, double serverMs, double receivedMs);
        void SampleRough(double serverMs, double localMs);   // the welcome's time: used only until a ping comes back
        bool Ready() const { return m_count > 0; }
        double ServerNow(double localMs) const { return localMs + Offset(); }
        double Offset() const;
        double RoundTrip() const;   // of the best sample
        int Samples() const { return m_count; }
    private:
        static constexpr int Keep = 8;
        double m_offset[Keep]{}, m_rtt[Keep]{};
        int m_count = 0, m_next = 0;
    };

    struct CreatedRoom { bool ok = false; std::wstring code, hostKey, error; };
    // POST <base>/rooms on a worker thread. base: http(s)://host[:port]
    std::future<CreatedRoom> CreateRoom(std::wstring const& base);

    // http(s)://host -> ws(s)://host/rooms/<code>/ws
    std::wstring RoomSocketUrl(std::wstring const& base, std::wstring const& code);

    // JSON helpers for the small messages the game writes.
    std::string JsonText(std::wstring const& text);   // a quoted, escaped JSON string (UTF-8)
    std::string Utf8(std::wstring const& text);
    std::wstring Wide(std::string const& text);

    // 1.42 player voice: 16 kHz mono speech as IMA ADPCM (4 bits a sample) in base64, the same in any engine.
    // A chunk: 2 bytes first sample, 1 byte step index, then two samples a byte (low nibble first).
    std::string EncodeVoiceChunk(std::vector<int16_t> const& pcm);
    std::vector<int16_t> DecodeVoiceChunk(std::string const& base64);
}

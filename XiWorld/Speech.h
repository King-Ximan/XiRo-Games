// XiWorld - XiRo's voice: short spoken replies with the console's own (offline) Windows speech
// synthesis, played through a MediaPlayer. The line is also kept for the screen read-out.
#pragma once

namespace XiWorld
{
    class XiRoVoice
    {
    public:
        void Initialize();
        void Say(std::wstring const& text);     // replaces whatever XiRo was saying
        void Tick(float dt) { m_lineTime = std::max(0.0f, m_lineTime - dt); }

        // True while XiRo talks and for a moment after, so the microphone doesn't take
        // XiRo's own voice as a command.
        bool Busy() const;
        bool Talking() const;
        // 0..1 glow that moves like speech while XiRo talks.
        float Pulse(float time) const;

        std::wstring const& Line() const { return m_line; }
        float LineTime() const { return m_lineTime; }
        bool Available() const { return m_available.load(); }

    private:
        winrt::fire_and_forget Speak(std::wstring text, uint32_t serial);

        winrt::Windows::Media::SpeechSynthesis::SpeechSynthesizer m_synth{ nullptr };
        winrt::Windows::Media::Playback::MediaPlayer m_player{ nullptr };
        std::mutex m_lock;                       // m_synth and m_player
        std::atomic<bool> m_playing{ false };
        std::atomic<bool> m_available{ true };
        std::atomic<uint32_t> m_serial{ 0 };
        std::atomic<uint64_t> m_quietSince{ 0 };  // GetTickCount64 when XiRo stopped talking
        std::atomic<uint64_t> m_deadline{ 0 };    // talking can't last past this, even if the player never reports the end
        std::wstring m_line;
        float m_lineTime = 0.0f;
    };
}

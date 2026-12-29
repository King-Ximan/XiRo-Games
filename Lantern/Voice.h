// XiRo: Lantern Over Victoria - talking to XiRo.
// Windows speech recognition listens for a fixed list of phrases (offline once the speech
// language is on the console), and Windows speech synthesis gives XiRo a voice to answer with.
#pragma once

#include <atomic>
#include <deque>
#include <mutex>

namespace Lantern
{
    enum class VoiceCmd
    {
        Hello, Objective, Hint, Status, Guide, Fight, ScanArea,
        Grapple, Jump, Dodge, Strike, Foresight, Veil, Overclock,
        Stop, Pause, Resume, Next, Skip,
        FirstPerson, ThirdPerson, StreamView,
        VoiceOff, VoiceOn, Thanks,
        SuperJump, Fly, Land, Bike, BikeOff, Kick,
        HeadsetOn, HeadsetOff, Recenter,          // the PC headset (1.8)
        Count
    };

    enum class VoiceStatus { Starting, Listening, Denied, Unavailable };

    // Who is talking: each gets its own voice, pitch and pace, so the story plays without subtitles.
    enum class VoiceStyle { XiRo, Narrator, AhKit, MeiLing, Omen };

    class Voice
    {
    public:
        void Initialize();
        bool Poll(VoiceCmd& command, std::wstring& heard);   // next recognised command, if any
        // The newest line wins. With 'guard', voice commands are ignored while it plays (XiRo's own
        // answers through the TV speakers must not count as commands); story lines don't block commands.
        void Speak(std::wstring const& text, VoiceStyle style = VoiceStyle::XiRo, bool guard = true);
        bool Speaking() const;
        VoiceStatus Status() const { return m_status.load(); }

    private:
        winrt::fire_and_forget StartListening();
        winrt::fire_and_forget SpeakNext(std::wstring text, VoiceStyle style, bool guard);
        void ApplyStyle(VoiceStyle style);

        winrt::Windows::Media::SpeechRecognition::SpeechRecognizer m_recognizer{ nullptr };
        winrt::Windows::Media::SpeechSynthesis::SpeechSynthesizer m_synth{ nullptr };
        winrt::Windows::Media::Playback::MediaPlayer m_player{ nullptr };
        std::mutex m_lock;
        std::deque<std::pair<VoiceCmd, std::wstring>> m_queue;
        std::wstring m_pending;
        VoiceStyle m_pendingStyle = VoiceStyle::XiRo;
        bool m_pendingGuard = true;
        std::atomic<bool> m_guard{ false };
        bool m_synthBusy = false;
        std::atomic<bool> m_speaking{ false };
        std::atomic<uint64_t> m_speakStart{ 0 };
        std::atomic<VoiceStatus> m_status{ VoiceStatus::Starting };
    };
}

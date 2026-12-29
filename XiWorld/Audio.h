// XiWorld - audio: game sound effects through XAudio2 (TV or headset, whatever the
// Xbox routes game audio to) and a microphone level meter through AudioGraph.
#pragma once

#include <atomic>

struct IXAudio2;
struct IXAudio2MasteringVoice;
struct IXAudio2SourceVoice;

namespace XiWorld
{
    enum class Sound { Jump, Land, Swing, Kick, Hit, Pickup, Throw, SwordOn, SwordOff, Chop, Splat, Honk, Crash, StarThrow, Thunk, Ding, Count };

    enum class MicStatus { Off, Starting, Listening, Denied, Unavailable };   // Off: microphone closed (PC 1.41.2: opt-in)

    class AudioSystem
    {
    public:
        AudioSystem() = default;
        ~AudioSystem();
        AudioSystem(AudioSystem const&) = delete;
        AudioSystem& operator=(AudioSystem const&) = delete;

        void Initialize();
        void Play(Sound sound, float volume = 1.0f);
        void Suspend();
        void Resume();

        float MicLevel() const { return m_micLevel.load(); }   // 0..1, smoothed
        MicStatus GetMicStatus() const { return m_micStatus.load(); }
        // 1.41.2: opens or closes the microphone (the level meter that moves XiRo's mouth). On the PC build it
        // stays closed until the player turns voice on; the Xbox package opens it at start as before.
        void EnableMicrophone(bool on);

    private:
        void BuildSounds();
        winrt::fire_and_forget StartMicrophone();
        void OnQuantum(winrt::Windows::Media::Audio::AudioGraph const& graph,
                       winrt::Windows::Foundation::IInspectable const& args);

        IXAudio2* m_xaudio = nullptr;
        IXAudio2MasteringVoice* m_master = nullptr;
        static constexpr int VoiceCount = 12;
        IXAudio2SourceVoice* m_voices[VoiceCount]{};
        int m_nextVoice = 0;
        std::vector<int16_t> m_sounds[static_cast<int>(Sound::Count)];

        winrt::Windows::Media::Audio::AudioGraph m_graph{ nullptr };
        winrt::Windows::Media::Audio::AudioFrameOutputNode m_frameOut{ nullptr };
        std::atomic<float> m_micLevel{ 0.0f };
        std::atomic<MicStatus> m_micStatus{ MicStatus::Off };
        std::atomic<bool> m_micWanted{ false };
        std::atomic<unsigned> m_micGeneration{ 0 };
        void CloseMicrophone();
    };
}

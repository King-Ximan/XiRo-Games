// XiWorld - audio: game sound effects through XAudio2 (TV or headset, whatever the
// Xbox routes game audio to) and a microphone level meter through AudioGraph.
#pragma once

#include <atomic>
#include <deque>
#include <map>
#include <mutex>
#include <vector>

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

        // 1.42 player voice (private rooms, opt-in): the open microphone also fills a 16 kHz mono buffer while
        // capture is on, and other players' voices play through their own 16 kHz voices, placed by volume and pan.
        static constexpr int VoiceRate = 16000;
        void SetVoiceCapture(bool on);
        bool TakeVoiceChunk(std::vector<int16_t>& out, size_t samples);   // false until that many are waiting
        void PlayPlayerVoice(uint32_t key, std::vector<int16_t> pcm, float volume, float pan);
        void StopPlayerVoice(uint32_t key);
        void StopAllPlayerVoices();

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

        std::atomic<bool> m_voiceCapture{ false };
        std::mutex m_captureLock;
        std::deque<int16_t> m_capture;
        double m_resamplePos = 0.0;
        uint32_t m_graphRate = 48000, m_graphChannels = 1;
        struct PlayerVoice { IXAudio2SourceVoice* voice = nullptr; std::deque<std::vector<int16_t>> buffers; };
        std::map<uint32_t, PlayerVoice> m_playerVoices;
        uint32_t m_masterChannels = 2;
    };
}

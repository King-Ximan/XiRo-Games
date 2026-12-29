// XiRo: Redline - sound. Everything is made in code at start-up (no audio files): the engine of
// each vehicle (a V8 for the GT, a single cylinder for the dirt bike, a turbine for the hover
// racer), the computer drivers' engines, tyre squeal, gravel, wind, shifts, impacts, the start
// beeps and menu clicks.
#pragma once

struct IXAudio2;
struct IXAudio2MasteringVoice;
struct IXAudio2SourceVoice;

namespace Redline
{
    enum class Sfx { Shift, Hit, Land, Beep, Go, Lap, Menu, Confirm, Count };
    enum class Loop { Engine, Pack, Tyres, Gravel, Wind, Count };

    class Audio
    {
    public:
        Audio() = default;
        ~Audio();
        Audio(Audio const&) = delete;
        Audio& operator=(Audio const&) = delete;

        void Initialize();
        void SetEngine(int vehicleType);                       // 0 bike, 1 car, 2 hover
        void Engine(float rpm, float load, float volume);      // the player's engine
        void Pack(float rpm, float volume);                    // the nearest computer driver
        void SetLoop(Loop loop, float volume, float pitch = 1.0f);
        void Play(Sfx sound, float volume = 1.0f, float pitch = 1.0f);
        void Silence();                                        // all loops off (menus)
        void Suspend();
        void Resume();
        float master = 0.9f;

    private:
        void Build();
        void SubmitLoop(Loop loop);

        IXAudio2* m_xaudio = nullptr;
        IXAudio2MasteringVoice* m_master = nullptr;
        static constexpr int VoiceCount = 12;
        IXAudio2SourceVoice* m_voices[VoiceCount]{};
        int m_next = 0;
        IXAudio2SourceVoice* m_loops[static_cast<int>(Loop::Count)]{};
        std::vector<int16_t> m_sfx[static_cast<int>(Sfx::Count)];
        std::vector<int16_t> m_loopData[static_cast<int>(Loop::Count)];
        std::vector<int16_t> m_engines[3];
        float m_engineBase[3]{ 6000.0f, 3000.0f, 8000.0f };    // rpm each engine loop was made at
        int m_engineType = 1;
    };
}

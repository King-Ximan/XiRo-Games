// XiRo: Sentinel - sound. Every effect is synthesised at start-up (no audio files):
// blaster and rifle shots, the sword, explosions, machine bolts, the city's hum, rain, thunder.
#pragma once

struct IXAudio2;
struct IXAudio2MasteringVoice;
struct IXAudio2SourceVoice;

namespace Sentinel
{
    enum class Sfx
    {
        Slash, Hit, Clank, Crit, Blaster, Rifle, Reload, Swap, Empty, Overheat, StarThrow, TargetHit, Deflect,
        EnemyShot, Missile, Explosion, Charge, Slam, Roar, Hurt, Jump, Land, Dodge, Thrusters, Burst, Scan,
        Pickup, Thunder, MenuMove, Confirm, Objective, Count
    };

    enum class Loop { Rain, Hum, Alarm, Count };

    class GameAudio
    {
    public:
        GameAudio() = default;
        ~GameAudio();
        GameAudio(GameAudio const&) = delete;
        GameAudio& operator=(GameAudio const&) = delete;

        void Initialize();
        void Play(Sfx sound, float volume = 1.0f, float pitch = 1.0f);
        void SetLoop(Loop loop, float volume, float pitch = 1.0f);
        void Suspend();
        void Resume();

    private:
        void Build();

        IXAudio2* m_xaudio = nullptr;
        IXAudio2MasteringVoice* m_master = nullptr;
        static constexpr int VoiceCount = 20;
        IXAudio2SourceVoice* m_voices[VoiceCount]{};
        int m_next = 0;
        IXAudio2SourceVoice* m_loops[static_cast<int>(Loop::Count)]{};
        std::vector<int16_t> m_sfx[static_cast<int>(Sfx::Count)];
        std::vector<int16_t> m_loopData[static_cast<int>(Loop::Count)];
    };
}

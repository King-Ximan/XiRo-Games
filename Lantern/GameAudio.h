// XiRo: Lantern Over Victoria - sound. Every effect is synthesised at start-up
// (no audio files): blade swings, wet hits, grapple zips, the Vesh choir, rain, thunder.
#pragma once

struct IXAudio2;
struct IXAudio2MasteringVoice;
struct IXAudio2SourceVoice;

namespace Lantern
{
    enum class Sfx
    {
        Slash, Hit, Takedown, Grapple, Land, Jump, Dodge, VeilOn, ForesightOn, ForesightOff,
        Scan, Clue, Spit, LungeCharge, Hurt, Acid, Thunder, LanceCharge, LanceImpact, Shatter,
        Tone0, Tone1, Tone2, Tone3, PylonWrong, ChordBreak, Overclock, Burst, MenuMove, Confirm,
        Objective, Roar, Gel, Deflect, Count
    };

    enum class Loop { Rain, Choir, Heart, Count };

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

// XiRo: Lantern Over Victoria - synthesised sound effects and loops through XAudio2.
#include "pch.h"
#include "GameAudio.h"

#include <xaudio2.h>

namespace
{
    constexpr int Rate = 44100;
    constexpr float Pi = 3.14159265f;

    struct Noise
    {
        uint32_t s;
        explicit Noise(uint32_t seed = 0x12345678u) : s(seed) {}
        float Next() { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return (s & 0xFFFF) / 32767.5f - 1.0f; }
    };

    using Wave = std::vector<float>;

    Wave Silence(float seconds) { return Wave(static_cast<size_t>(seconds * Rate), 0.0f); }

    Wave Tone(float seconds, float f0, float f1, float decay, float gain, float attack = 60.0f)
    {
        size_t n = static_cast<size_t>(seconds * Rate);
        Wave w(n);
        float phase = 0.0f;
        for (size_t i = 0; i < n; ++i)
        {
            float t = static_cast<float>(i) / n;
            phase += 2.0f * Pi * (f0 + (f1 - f0) * t) / Rate;
            float env = std::exp(-decay * t) * std::min(1.0f, t * attack);
            w[i] = std::sin(phase) * env * gain;
        }
        return w;
    }

    // Filtered noise with a hump-shaped envelope; cutoff 0..1.
    Wave Hiss(float seconds, float gain, float cutoff0, float cutoff1, float decay, uint32_t seed = 1)
    {
        size_t n = static_cast<size_t>(seconds * Rate);
        Wave w(n);
        Noise noise(seed * 2654435761u + 1u);
        float low = 0.0f, low2 = 0.0f;
        for (size_t i = 0; i < n; ++i)
        {
            float t = static_cast<float>(i) / n;
            float c = cutoff0 + (cutoff1 - cutoff0) * t;
            low += (noise.Next() - low) * c;
            low2 += (low - low2) * c;
            float env = std::exp(-decay * t) * std::min(1.0f, t * 40.0f);
            w[i] = low2 * env * gain * 3.0f;
        }
        return w;
    }

    void Mix(Wave& a, Wave const& b, float gain = 1.0f, float delay = 0.0f)
    {
        size_t off = static_cast<size_t>(delay * Rate);
        if (b.size() + off > a.size()) a.resize(b.size() + off, 0.0f);
        for (size_t i = 0; i < b.size(); ++i) a[i + off] += b[i] * gain;
    }

    std::vector<int16_t> Pcm(Wave const& w)
    {
        std::vector<int16_t> out(w.size());
        for (size_t i = 0; i < w.size(); ++i)
            out[i] = static_cast<int16_t>(std::clamp(w[i], -1.0f, 1.0f) * 30000.0f);
        return out;
    }

    // A chord of slightly detuned voices with slow vibrato: the Vesh choir.
    Wave Choir(float seconds)
    {
        size_t n = static_cast<size_t>(seconds * Rate);
        Wave w(n, 0.0f);
        const float notes[] = { 110.0f, 164.81f, 196.0f, 233.08f, 277.18f };
        for (int k = 0; k < 5; ++k)
        {
            for (int d = 0; d < 3; ++d)
            {
                float f = notes[k] * (1.0f + (d - 1) * 0.004f);
                float phase = static_cast<float>(k * 1.3 + d);
                for (size_t i = 0; i < n; ++i)
                {
                    float t = static_cast<float>(i) / Rate;
                    // Whole cycles of vibrato and swell so the loop joins without a click.
                    float vib = 1.0f + 0.006f * std::sin(2.0f * Pi * t * (5.0f / seconds) * 4.0f + k);
                    phase += 2.0f * Pi * f * vib / Rate;
                    float swell = 0.6f + 0.4f * std::sin(2.0f * Pi * t / seconds * (k + 1) + d);
                    float s = std::sin(phase) + 0.3f * std::sin(phase * 2.0f) + 0.12f * std::sin(phase * 3.0f);
                    w[i] += s * swell * 0.022f;
                }
            }
        }
        // Fade the ends together.
        size_t fade = static_cast<size_t>(0.05f * Rate);
        for (size_t i = 0; i < fade; ++i)
        {
            float g = static_cast<float>(i) / fade;
            w[i] *= g;
            w[n - 1 - i] *= g;
        }
        return w;
    }

    Wave RainLoop(float seconds)
    {
        size_t n = static_cast<size_t>(seconds * Rate);
        Wave w(n);
        Noise noise(99);
        Noise drops(7);
        float low = 0.0f, high = 0.0f;
        for (size_t i = 0; i < n; ++i)
        {
            float x = noise.Next();
            low += (x - low) * 0.08f;
            high = x - low;
            float s = low * 0.5f + high * 0.12f;
            if (drops.Next() > 0.9993f) s += 0.35f * drops.Next();
            w[i] = s * 0.5f;
        }
        size_t fade = static_cast<size_t>(0.1f * Rate);
        for (size_t i = 0; i < fade; ++i)
        {
            float g = static_cast<float>(i) / fade;
            w[i] = w[i] * g + w[n - fade + i] * (1.0f - g);
        }
        w.resize(n - fade);
        return w;
    }

    Wave HeartLoop()
    {
        Wave w = Silence(1.0f);
        Mix(w, Tone(0.18f, 60.0f, 38.0f, 6.0f, 0.9f));
        Mix(w, Tone(0.16f, 55.0f, 35.0f, 7.0f, 0.6f), 1.0f, 0.24f);
        return w;
    }
}

namespace Lantern
{
    GameAudio::~GameAudio()
    {
        for (auto& v : m_voices) if (v) { v->DestroyVoice(); v = nullptr; }
        for (auto& v : m_loops) if (v) { v->DestroyVoice(); v = nullptr; }
        if (m_master) { m_master->DestroyVoice(); m_master = nullptr; }
        if (m_xaudio) { m_xaudio->Release(); m_xaudio = nullptr; }
    }

    void GameAudio::Initialize()
    {
        Build();
        if (FAILED(XAudio2Create(&m_xaudio, 0, XAUDIO2_DEFAULT_PROCESSOR))) { m_xaudio = nullptr; return; }
        if (FAILED(m_xaudio->CreateMasteringVoice(&m_master))) { m_master = nullptr; return; }

        WAVEFORMATEX fmt{};
        fmt.wFormatTag = WAVE_FORMAT_PCM;
        fmt.nChannels = 1;
        fmt.nSamplesPerSec = Rate;
        fmt.wBitsPerSample = 16;
        fmt.nBlockAlign = 2;
        fmt.nAvgBytesPerSec = Rate * 2;
        for (auto& v : m_voices)
            if (FAILED(m_xaudio->CreateSourceVoice(&v, &fmt, 0, 4.0f))) v = nullptr;

        for (int i = 0; i < static_cast<int>(Loop::Count); ++i)
        {
            IXAudio2SourceVoice* v = nullptr;
            if (FAILED(m_xaudio->CreateSourceVoice(&v, &fmt, 0, 4.0f))) continue;
            auto const& pcm = m_loopData[i];
            XAUDIO2_BUFFER buf{};
            buf.AudioBytes = static_cast<UINT32>(pcm.size() * sizeof(int16_t));
            buf.pAudioData = reinterpret_cast<const BYTE*>(pcm.data());
            buf.LoopCount = XAUDIO2_LOOP_INFINITE;
            v->SetVolume(0.0f);
            if (SUCCEEDED(v->SubmitSourceBuffer(&buf))) v->Start();
            m_loops[i] = v;
        }
    }

    void GameAudio::Build()
    {
        auto set = [&](Sfx s, Wave const& w) { m_sfx[static_cast<int>(s)] = Pcm(w); };

        { Wave w = Hiss(0.22f, 0.7f, 0.05f, 0.6f, 3.0f, 2); Mix(w, Tone(0.18f, 2600.0f, 1500.0f, 8.0f, 0.12f)); set(Sfx::Slash, w); }
        { Wave w = Hiss(0.25f, 0.9f, 0.3f, 0.05f, 6.0f, 3); Mix(w, Tone(0.2f, 180.0f, 70.0f, 8.0f, 0.6f)); Mix(w, Hiss(0.15f, 0.5f, 0.6f, 0.2f, 5.0f, 4), 1.0f, 0.04f); set(Sfx::Hit, w); }
        { Wave w = Hiss(0.4f, 1.0f, 0.4f, 0.03f, 4.0f, 5); Mix(w, Tone(0.35f, 120.0f, 40.0f, 5.0f, 0.8f)); set(Sfx::Takedown, w); }
        { Wave w = Tone(0.35f, 300.0f, 2200.0f, 2.0f, 0.25f); Mix(w, Hiss(0.35f, 0.4f, 0.1f, 0.7f, 1.0f, 6)); Mix(w, Tone(0.08f, 1800.0f, 900.0f, 10.0f, 0.4f), 1.0f, 0.3f); set(Sfx::Grapple, w); }
        set(Sfx::Land, Tone(0.18f, 120.0f, 55.0f, 6.0f, 0.6f));
        set(Sfx::Jump, Hiss(0.2f, 0.3f, 0.1f, 0.4f, 3.0f, 7));
        set(Sfx::Dodge, Hiss(0.3f, 0.6f, 0.05f, 0.3f, 2.0f, 8));
        { Wave w = Tone(0.6f, 900.0f, 1800.0f, 3.0f, 0.15f); Mix(w, Tone(0.6f, 1350.0f, 2700.0f, 3.0f, 0.1f)); Mix(w, Hiss(0.6f, 0.2f, 0.4f, 0.8f, 2.0f, 9)); set(Sfx::VeilOn, w); }
        { Wave w = Tone(0.9f, 400.0f, 90.0f, 2.0f, 0.5f); Mix(w, Hiss(0.9f, 0.4f, 0.4f, 0.02f, 2.0f, 10)); set(Sfx::ForesightOn, w); }
        { Wave w = Tone(0.5f, 90.0f, 400.0f, 3.0f, 0.4f); set(Sfx::ForesightOff, w); }
        { Wave w = Tone(0.7f, 600.0f, 1200.0f, 4.0f, 0.2f); Mix(w, Tone(0.7f, 1200.0f, 2400.0f, 5.0f, 0.1f), 1.0f, 0.05f); set(Sfx::Scan, w); }
        { Wave w = Tone(0.15f, 880.0f, 880.0f, 6.0f, 0.3f); Mix(w, Tone(0.3f, 1320.0f, 1320.0f, 5.0f, 0.3f), 1.0f, 0.12f); set(Sfx::Clue, w); }
        { Wave w = Hiss(0.35f, 0.8f, 0.6f, 0.2f, 3.0f, 11); Mix(w, Tone(0.3f, 500.0f, 200.0f, 5.0f, 0.3f)); set(Sfx::Spit, w); }
        { Wave w = Tone(0.6f, 150.0f, 600.0f, 1.0f, 0.35f); Mix(w, Tone(0.6f, 155.0f, 615.0f, 1.0f, 0.3f)); set(Sfx::LungeCharge, w); }
        { Wave w = Tone(0.3f, 220.0f, 90.0f, 6.0f, 0.6f); Mix(w, Hiss(0.2f, 0.5f, 0.5f, 0.1f, 6.0f, 12)); set(Sfx::Hurt, w); }
        set(Sfx::Acid, Hiss(0.8f, 0.5f, 0.8f, 0.6f, 2.5f, 13));
        { Wave w = Hiss(2.5f, 1.0f, 0.5f, 0.01f, 2.0f, 14); Mix(w, Tone(2.0f, 50.0f, 30.0f, 2.0f, 0.6f)); set(Sfx::Thunder, w); }
        { Wave w = Tone(1.0f, 200.0f, 1200.0f, 0.5f, 0.25f, 4.0f); Mix(w, Tone(1.0f, 300.0f, 1800.0f, 0.5f, 0.15f, 4.0f)); set(Sfx::LanceCharge, w); }
        { Wave w = Hiss(1.2f, 1.0f, 0.6f, 0.02f, 3.0f, 15); Mix(w, Tone(1.0f, 80.0f, 30.0f, 3.0f, 0.9f)); set(Sfx::LanceImpact, w); }
        { Wave w = Hiss(0.7f, 0.8f, 0.9f, 0.4f, 4.0f, 16); for (int i = 0; i < 6; ++i) Mix(w, Tone(0.4f, 2000.0f + i * 430.0f, 1800.0f + i * 400.0f, 8.0f, 0.08f), 1.0f, i * 0.03f); set(Sfx::Shatter, w); }
        const float tones[4] = { 220.0f, 277.18f, 329.63f, 440.0f };
        for (int i = 0; i < 4; ++i)
        {
            Wave w = Tone(1.4f, tones[i], tones[i], 2.5f, 0.4f);
            Mix(w, Tone(1.4f, tones[i] * 2.0f, tones[i] * 2.0f, 3.0f, 0.15f));
            Mix(w, Tone(1.4f, tones[i] * 1.01f, tones[i] * 1.01f, 2.5f, 0.2f));
            set(static_cast<Sfx>(static_cast<int>(Sfx::Tone0) + i), w);
        }
        { Wave w = Tone(0.6f, 233.0f, 180.0f, 3.0f, 0.4f); Mix(w, Tone(0.6f, 247.0f, 190.0f, 3.0f, 0.4f)); Mix(w, Hiss(0.5f, 0.5f, 0.7f, 0.3f, 3.0f, 17)); set(Sfx::PylonWrong, w); }
        { Wave w = Choir(1.6f); for (auto& s : w) s *= 4.0f; Mix(w, Hiss(1.6f, 0.6f, 0.3f, 0.02f, 2.0f, 18)); Mix(w, Tone(1.5f, 110.0f, 40.0f, 2.0f, 0.6f)); set(Sfx::ChordBreak, w); }
        { Wave w = Tone(1.5f, 110.0f, 880.0f, 1.0f, 0.3f, 3.0f); Mix(w, Tone(1.5f, 165.0f, 1320.0f, 1.0f, 0.2f, 3.0f)); Mix(w, Tone(1.5f, 220.0f, 1760.0f, 1.0f, 0.15f, 3.0f)); Mix(w, Hiss(1.5f, 0.4f, 0.05f, 0.6f, 1.0f, 19)); set(Sfx::Overclock, w); }
        { Wave w = Hiss(1.0f, 1.0f, 0.5f, 0.02f, 3.0f, 20); Mix(w, Tone(0.8f, 70.0f, 25.0f, 3.0f, 0.9f)); Mix(w, Hiss(0.5f, 0.6f, 0.9f, 0.3f, 4.0f, 21), 1.0f, 0.05f); set(Sfx::Burst, w); }
        set(Sfx::MenuMove, Tone(0.06f, 1200.0f, 1200.0f, 8.0f, 0.2f));
        { Wave w = Tone(0.1f, 880.0f, 880.0f, 6.0f, 0.25f); Mix(w, Tone(0.2f, 1320.0f, 1320.0f, 6.0f, 0.25f), 1.0f, 0.08f); set(Sfx::Confirm, w); }
        { Wave w = Tone(0.25f, 523.25f, 523.25f, 4.0f, 0.25f); Mix(w, Tone(0.25f, 659.25f, 659.25f, 4.0f, 0.25f), 1.0f, 0.12f); Mix(w, Tone(0.5f, 783.99f, 783.99f, 3.0f, 0.25f), 1.0f, 0.24f); set(Sfx::Objective, w); }
        { Wave w = Hiss(1.4f, 0.9f, 0.15f, 0.05f, 1.5f, 22); Mix(w, Tone(1.3f, 90.0f, 60.0f, 1.5f, 0.6f)); Mix(w, Tone(1.3f, 93.0f, 58.0f, 1.5f, 0.5f)); set(Sfx::Roar, w); }
        set(Sfx::Gel, Hiss(1.5f, 0.7f, 0.7f, 0.5f, 0.8f, 23));
        { Wave w = Tone(0.2f, 3000.0f, 2500.0f, 9.0f, 0.3f); Mix(w, Tone(0.2f, 4100.0f, 3600.0f, 9.0f, 0.2f)); set(Sfx::Deflect, w); }

        m_loopData[static_cast<int>(Loop::Rain)] = Pcm(RainLoop(4.0f));
        m_loopData[static_cast<int>(Loop::Choir)] = Pcm(Choir(5.0f));
        m_loopData[static_cast<int>(Loop::Heart)] = Pcm(HeartLoop());
    }

    void GameAudio::Play(Sfx sound, float volume, float pitch)
    {
        if (!m_xaudio) return;
        auto const& pcm = m_sfx[static_cast<int>(sound)];
        if (pcm.empty()) return;
        IXAudio2SourceVoice* v = m_voices[m_next];
        m_next = (m_next + 1) % VoiceCount;
        if (!v) return;
        v->Stop();
        v->FlushSourceBuffers();
        XAUDIO2_BUFFER buf{};
        buf.AudioBytes = static_cast<UINT32>(pcm.size() * sizeof(int16_t));
        buf.pAudioData = reinterpret_cast<const BYTE*>(pcm.data());
        buf.Flags = XAUDIO2_END_OF_STREAM;
        v->SetVolume(std::clamp(volume, 0.0f, 2.0f));
        v->SetFrequencyRatio(std::clamp(pitch, 0.25f, 4.0f));
        if (SUCCEEDED(v->SubmitSourceBuffer(&buf))) v->Start();
    }

    void GameAudio::SetLoop(Loop loop, float volume, float pitch)
    {
        IXAudio2SourceVoice* v = m_loops[static_cast<int>(loop)];
        if (!v) return;
        v->SetVolume(std::clamp(volume, 0.0f, 2.0f));
        v->SetFrequencyRatio(std::clamp(pitch, 0.25f, 4.0f));
    }

    void GameAudio::Suspend() { if (m_xaudio) m_xaudio->StopEngine(); }
    void GameAudio::Resume() { if (m_xaudio) m_xaudio->StartEngine(); }
}

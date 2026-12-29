// XiRo: Redline - synthesised engines, tyres, wind and effects through XAudio2 (see Audio.h).
#include "pch.h"
#include "Audio.h"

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

    std::vector<int16_t> Pcm(Wave const& w, float gain = 1.0f)
    {
        std::vector<int16_t> out(w.size());
        for (size_t i = 0; i < w.size(); ++i)
            out[i] = static_cast<int16_t>(std::clamp(w[i] * gain, -1.0f, 1.0f) * 30000.0f);
        return out;
    }

    // Joins the end of a loop smoothly onto its start.
    void CloseLoop(Wave& w, float seconds)
    {
        size_t fade = std::min(w.size() / 4, static_cast<size_t>(seconds * Rate));
        size_t n = w.size();
        for (size_t i = 0; i < fade; ++i)
        {
            float g = static_cast<float>(i) / fade;
            w[i] = w[i] * g + w[n - fade + i] * (1.0f - g);
        }
        w.resize(n - fade);
    }

    void Normalise(Wave& w, float peak)
    {
        float m = 1e-4f;
        for (float s : w) m = std::max(m, std::fabs(s));
        for (float& s : w) s *= peak / m;
    }

    // Combustion pulses: each firing is a short burst ringing at two body resonances, plus a breath of noise.
    Wave EngineLoop(float seconds, float cycleHz, int firings, float const* spacing, float const* strength,
                    float res1, float res2, float decay, float noiseMix, float drive, uint32_t seed)
    {
        size_t n = static_cast<size_t>(seconds * Rate);
        Wave w(n, 0.0f);
        Noise noise(seed);
        float cycle = 1.0f / cycleHz;
        int cycles = static_cast<int>(std::lround(seconds * cycleHz));
        for (int c = 0; c < cycles + 1; ++c)
            for (int k = 0; k < firings; ++k)
            {
                float t0 = (c + spacing[k]) * cycle;
                size_t start = static_cast<size_t>(t0 * Rate);
                float amp = strength[k] * (0.9f + 0.2f * noise.Next() * 0.5f);
                size_t len = static_cast<size_t>(Rate * std::min(0.05f, 6.0f / decay));
                for (size_t i = 0; i < len; ++i)
                {
                    size_t j = (start + i) % n;
                    float t = static_cast<float>(i) / Rate;
                    float env = std::exp(-t * decay);
                    float s = std::sin(2.0f * Pi * res1 * t) * 0.7f + std::sin(2.0f * Pi * res2 * t) * 0.35f;
                    s += noise.Next() * noiseMix;
                    w[j] += s * env * amp;
                }
            }
        // Exhaust tone: low pass, then a soft clip for grit.
        float low = 0.0f;
        for (float& s : w)
        {
            low += (s - low) * 0.35f;
            s = std::tanh(low * drive);
        }
        Normalise(w, 0.8f);
        return w;
    }

    Wave TurbineLoop(float seconds)
    {
        size_t n = static_cast<size_t>(seconds * Rate);
        Wave w(n, 0.0f);
        // Every tone fits a whole number of cycles in the loop.
        const float tones[] = { 110.0f, 440.0f, 882.0f, 1318.0f, 2640.0f };
        const float gains[] = { 0.35f, 0.3f, 0.18f, 0.12f, 0.06f };
        for (int k = 0; k < 5; ++k)
            for (size_t i = 0; i < n; ++i)
                w[i] += std::sin(2.0f * Pi * tones[k] * static_cast<float>(i) / Rate) * gains[k];
        Noise noise(77);
        float low = 0.0f, low2 = 0.0f;
        for (size_t i = 0; i < n; ++i)
        {
            low += (noise.Next() - low) * 0.12f;
            low2 += (low - low2) * 0.12f;
            w[i] += low2 * 1.4f;
        }
        CloseLoop(w, 0.03f);
        Normalise(w, 0.75f);
        return w;
    }

    Wave SquealLoop(float seconds)
    {
        size_t n = static_cast<size_t>(seconds * Rate);
        Wave w(n);
        Noise noise(31);
        float bp = 0.0f, low = 0.0f, phase = 0.0f;
        for (size_t i = 0; i < n; ++i)
        {
            float t = static_cast<float>(i) / Rate;
            float f = 930.0f + 60.0f * std::sin(2.0f * Pi * t * 3.0f) + 25.0f * std::sin(2.0f * Pi * t * 11.0f);
            phase += 2.0f * Pi * f / Rate;
            low += (noise.Next() - low) * 0.25f;
            bp += (low - bp) * 0.5f;
            w[i] = std::sin(phase) * 0.45f + std::sin(phase * 2.03f) * 0.12f + (low - bp) * 0.9f;
        }
        CloseLoop(w, 0.08f);
        Normalise(w, 0.7f);
        return w;
    }

    Wave GravelLoop(float seconds)
    {
        size_t n = static_cast<size_t>(seconds * Rate);
        Wave w(n);
        Noise noise(53), pops(54);
        float low = 0.0f;
        for (size_t i = 0; i < n; ++i)
        {
            low += (noise.Next() - low) * 0.18f;
            float s = low * 1.4f;
            if (pops.Next() > 0.985f) s += pops.Next() * 0.8f;
            w[i] = s;
        }
        CloseLoop(w, 0.08f);
        Normalise(w, 0.7f);
        return w;
    }

    Wave WindLoop(float seconds)
    {
        size_t n = static_cast<size_t>(seconds * Rate);
        Wave w(n);
        Noise noise(91);
        float low = 0.0f, low2 = 0.0f;
        for (size_t i = 0; i < n; ++i)
        {
            float t = static_cast<float>(i) / n;
            low += (noise.Next() - low) * 0.06f;
            low2 += (low - low2) * 0.06f;
            w[i] = low2 * (0.8f + 0.2f * std::sin(2.0f * Pi * t * 3.0f));
        }
        CloseLoop(w, 0.2f);
        Normalise(w, 0.7f);
        return w;
    }
}

namespace Redline
{
    Audio::~Audio()
    {
        for (auto& v : m_voices) if (v) { v->DestroyVoice(); v = nullptr; }
        for (auto& v : m_loops) if (v) { v->DestroyVoice(); v = nullptr; }
        if (m_master) { m_master->DestroyVoice(); m_master = nullptr; }
        if (m_xaudio) { m_xaudio->Release(); m_xaudio = nullptr; }
    }

    void Audio::Initialize()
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
            if (FAILED(m_xaudio->CreateSourceVoice(&v, &fmt, 0, 8.0f))) continue;
            v->SetVolume(0.0f);
            m_loops[i] = v;
            SubmitLoop(static_cast<Loop>(i));
        }
    }

    void Audio::SubmitLoop(Loop loop)
    {
        IXAudio2SourceVoice* v = m_loops[static_cast<int>(loop)];
        if (!v) return;
        std::vector<int16_t> const* pcm = &m_loopData[static_cast<int>(loop)];
        if (loop == Loop::Engine || loop == Loop::Pack) pcm = &m_engines[std::clamp(m_engineType, 0, 2)];
        if (pcm->empty()) return;
        v->Stop();
        v->FlushSourceBuffers();
        XAUDIO2_BUFFER buf{};
        buf.AudioBytes = static_cast<UINT32>(pcm->size() * sizeof(int16_t));
        buf.pAudioData = reinterpret_cast<const BYTE*>(pcm->data());
        buf.LoopCount = XAUDIO2_LOOP_INFINITE;
        if (SUCCEEDED(v->SubmitSourceBuffer(&buf))) v->Start();
    }

    void Audio::Build()
    {
        // V8 (the GT), made at 3000 rpm: 8 firings every two turns of the crank, slightly uneven.
        {
            const float spacing[8] = { 0.0f, 0.118f, 0.25f, 0.372f, 0.5f, 0.621f, 0.75f, 0.868f };
            const float strength[8] = { 1.0f, 0.82f, 0.95f, 0.78f, 1.0f, 0.86f, 0.9f, 0.8f };
            Wave w = EngineLoop(0.4f, 25.0f, 8, spacing, strength, 140.0f, 410.0f, 90.0f, 0.35f, 2.2f, 11);
            m_engines[1] = Pcm(w);
            m_engineBase[1] = 3000.0f;
        }
        // Single cylinder (the dirt bike), made at 6000 rpm: one sharp bark every two turns.
        {
            const float spacing[1] = { 0.0f };
            const float strength[1] = { 1.0f };
            Wave w = EngineLoop(0.4f, 50.0f, 1, spacing, strength, 310.0f, 820.0f, 140.0f, 0.6f, 3.0f, 12);
            m_engines[0] = Pcm(w);
            m_engineBase[0] = 6000.0f;
        }
        // Turbine (the hover racer), made at 8000.
        m_engines[2] = Pcm(TurbineLoop(1.0f));
        m_engineBase[2] = 8000.0f;

        m_loopData[static_cast<int>(Loop::Tyres)] = Pcm(SquealLoop(1.2f));
        m_loopData[static_cast<int>(Loop::Gravel)] = Pcm(GravelLoop(1.2f));
        m_loopData[static_cast<int>(Loop::Wind)] = Pcm(WindLoop(2.4f));

        auto set = [&](Sfx s, Wave const& w) { m_sfx[static_cast<int>(s)] = Pcm(w); };
        { Wave w = Hiss(0.12f, 0.5f, 0.5f, 0.1f, 6.0f, 2); Mix(w, Tone(0.09f, 160.0f, 90.0f, 8.0f, 0.5f)); set(Sfx::Shift, w); }
        { Wave w = Hiss(0.5f, 1.0f, 0.5f, 0.03f, 5.0f, 3); Mix(w, Tone(0.35f, 95.0f, 45.0f, 6.0f, 0.9f)); Mix(w, Hiss(0.3f, 0.5f, 0.9f, 0.5f, 6.0f, 4), 1.0f, 0.02f); set(Sfx::Hit, w); }
        { Wave w = Tone(0.25f, 90.0f, 45.0f, 6.0f, 0.8f); Mix(w, Hiss(0.2f, 0.5f, 0.3f, 0.05f, 5.0f, 5)); set(Sfx::Land, w); }
        set(Sfx::Beep, Tone(0.3f, 660.0f, 660.0f, 4.0f, 0.4f));
        { Wave w = Tone(0.8f, 1320.0f, 1320.0f, 2.5f, 0.4f); Mix(w, Tone(0.8f, 1980.0f, 1980.0f, 3.0f, 0.15f)); set(Sfx::Go, w); }
        { Wave w = Tone(0.2f, 784.0f, 784.0f, 4.0f, 0.3f); Mix(w, Tone(0.2f, 988.0f, 988.0f, 4.0f, 0.3f), 1.0f, 0.1f); Mix(w, Tone(0.5f, 1175.0f, 1175.0f, 3.0f, 0.3f), 1.0f, 0.2f); set(Sfx::Lap, w); }
        set(Sfx::Menu, Tone(0.05f, 1400.0f, 1400.0f, 9.0f, 0.18f));
        { Wave w = Tone(0.1f, 880.0f, 880.0f, 6.0f, 0.25f); Mix(w, Tone(0.2f, 1320.0f, 1320.0f, 6.0f, 0.25f), 1.0f, 0.08f); set(Sfx::Confirm, w); }
    }

    void Audio::SetEngine(int vehicleType)
    {
        vehicleType = std::clamp(vehicleType, 0, 2);
        if (vehicleType == m_engineType && m_loops[0]) return;
        m_engineType = vehicleType;
        SubmitLoop(Loop::Engine);
        SubmitLoop(Loop::Pack);
    }

    void Audio::Engine(float rpm, float load, float volume)
    {
        float ratio = rpm / m_engineBase[m_engineType];
        SetLoop(Loop::Engine, volume * (0.5f + 0.5f * std::clamp(load, 0.0f, 1.0f)), ratio);
    }

    void Audio::Pack(float rpm, float volume)
    {
        SetLoop(Loop::Pack, volume * 0.5f, rpm / m_engineBase[m_engineType] * 0.98f);
    }

    void Audio::Play(Sfx sound, float volume, float pitch)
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
        v->SetVolume(std::clamp(volume * master, 0.0f, 2.0f));
        v->SetFrequencyRatio(std::clamp(pitch, 0.25f, 4.0f));
        if (SUCCEEDED(v->SubmitSourceBuffer(&buf))) v->Start();
    }

    void Audio::SetLoop(Loop loop, float volume, float pitch)
    {
        IXAudio2SourceVoice* v = m_loops[static_cast<int>(loop)];
        if (!v) return;
        v->SetVolume(std::clamp(volume * master, 0.0f, 2.0f));
        v->SetFrequencyRatio(std::clamp(pitch, 0.13f, 8.0f));
    }

    void Audio::Silence()
    {
        for (int i = 0; i < static_cast<int>(Loop::Count); ++i)
            if (m_loops[i]) m_loops[i]->SetVolume(0.0f);
    }

    void Audio::Suspend() { if (m_xaudio) m_xaudio->StopEngine(); }
    void Audio::Resume() { if (m_xaudio) m_xaudio->StartEngine(); }
}

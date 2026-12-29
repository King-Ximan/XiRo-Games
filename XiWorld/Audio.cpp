// XiWorld - audio implementation.
#include "pch.h"
#include "Audio.h"

#include <xaudio2.h>

using namespace winrt;
using namespace winrt::Windows::Media;
using namespace winrt::Windows::Media::Audio;

namespace
{
    // Gives raw access to an AudioBuffer's bytes.
    struct __declspec(uuid("5b0d3235-4dba-4d44-865e-8f1d0e4fd04d")) __declspec(novtable)
    IMemoryBufferByteAccess : ::IUnknown
    {
        virtual HRESULT __stdcall GetBuffer(uint8_t** value, uint32_t* capacity) = 0;
    };

    constexpr int SampleRate = 44100;
    constexpr float Pi = 3.14159265f;

    // Small deterministic noise source so sounds are the same every run.
    struct Noise
    {
        uint32_t state = 0x12345678u;
        float Next()
        {
            state ^= state << 13; state ^= state >> 17; state ^= state << 5;
            return (state & 0xFFFF) / 32767.5f - 1.0f;
        }
    };

    std::vector<int16_t> ToPcm(std::vector<float> const& f)
    {
        std::vector<int16_t> out(f.size());
        for (size_t i = 0; i < f.size(); ++i)
        {
            float v = std::clamp(f[i], -1.0f, 1.0f);
            out[i] = static_cast<int16_t>(v * 32000.0f);
        }
        return out;
    }

    std::vector<float> Tone(float seconds, float f0, float f1, float decay, float gain)
    {
        size_t n = static_cast<size_t>(seconds * SampleRate);
        std::vector<float> s(n);
        float phase = 0.0f;
        for (size_t i = 0; i < n; ++i)
        {
            float t = static_cast<float>(i) / n;
            float f = f0 + (f1 - f0) * t;
            phase += 2.0f * Pi * f / SampleRate;
            float env = std::exp(-decay * t) * std::min(1.0f, t * 60.0f);
            s[i] = std::sin(phase) * env * gain;
        }
        return s;
    }

    std::vector<float> Whoosh(float seconds, float gain)
    {
        size_t n = static_cast<size_t>(seconds * SampleRate);
        std::vector<float> s(n);
        Noise noise;
        float low = 0.0f;
        for (size_t i = 0; i < n; ++i)
        {
            float t = static_cast<float>(i) / n;
            float cutoff = 0.02f + 0.25f * std::sin(Pi * t);   // sweeps up then down
            low += (noise.Next() - low) * cutoff;
            float env = std::sin(Pi * t);
            s[i] = low * env * gain * 2.5f;
        }
        return s;
    }

    void Mix(std::vector<float>& a, std::vector<float> const& b)
    {
        if (b.size() > a.size()) a.resize(b.size(), 0.0f);
        for (size_t i = 0; i < b.size(); ++i) a[i] += b[i];
    }
}

namespace XiWorld
{
    AudioSystem::~AudioSystem()
    {
        if (m_graph) { m_graph.Stop(); m_graph.Close(); }
        for (auto& v : m_voices) if (v) { v->DestroyVoice(); v = nullptr; }
        StopAllPlayerVoices();
        if (m_master) { m_master->DestroyVoice(); m_master = nullptr; }
        if (m_xaudio) { m_xaudio->Release(); m_xaudio = nullptr; }
    }

    void AudioSystem::Initialize()
    {
        BuildSounds();

        // Sound effects. If audio is unavailable the game simply runs silent.
        if (SUCCEEDED(XAudio2Create(&m_xaudio, 0, XAUDIO2_DEFAULT_PROCESSOR)) &&
            SUCCEEDED(m_xaudio->CreateMasteringVoice(&m_master)))
        {
            WAVEFORMATEX fmt{};
            fmt.wFormatTag = WAVE_FORMAT_PCM;
            fmt.nChannels = 1;
            fmt.nSamplesPerSec = SampleRate;
            fmt.wBitsPerSample = 16;
            fmt.nBlockAlign = 2;
            fmt.nAvgBytesPerSec = SampleRate * 2;
            for (auto& v : m_voices)
            {
                if (FAILED(m_xaudio->CreateSourceVoice(&v, &fmt))) v = nullptr;
            }
            XAUDIO2_VOICE_DETAILS details{};
            m_master->GetVoiceDetails(&details);
            m_masterChannels = details.InputChannels;
        }

#ifndef XI_DESKTOP
        EnableMicrophone(true);
#endif
    }

    void AudioSystem::EnableMicrophone(bool on)
    {
        if (on)
        {
            if (m_micWanted.exchange(true)) return;
            m_micStatus = MicStatus::Starting;
            StartMicrophone();
        }
        else
        {
            m_micWanted = false;
            ++m_micGeneration;
            CloseMicrophone();
            m_micLevel = 0.0f;
            m_micStatus = MicStatus::Off;
        }
    }

    void AudioSystem::CloseMicrophone()
    {
        auto graph = m_graph;
        m_graph = nullptr;
        m_frameOut = nullptr;
        if (!graph) return;
        try { graph.Stop(); } catch (...) {}
        try { graph.Close(); } catch (...) {}
    }

    void AudioSystem::BuildSounds()
    {
        auto set = [&](Sound s, std::vector<float> const& f) { m_sounds[static_cast<int>(s)] = ToPcm(f); };

        set(Sound::Jump, Tone(0.18f, 300.0f, 720.0f, 4.0f, 0.5f));
        set(Sound::Land, Tone(0.16f, 110.0f, 60.0f, 6.0f, 0.6f));
        set(Sound::Swing, Whoosh(0.28f, 0.6f));
        {
            auto kick = Whoosh(0.22f, 0.4f);
            Mix(kick, Tone(0.18f, 140.0f, 70.0f, 7.0f, 0.5f));
            set(Sound::Kick, kick);
        }
        {
            auto hit = Tone(0.25f, 90.0f, 45.0f, 8.0f, 0.8f);
            Mix(hit, Tone(0.12f, 900.0f, 400.0f, 10.0f, 0.25f));
            set(Sound::Hit, hit);
        }
        {
            auto chime = Tone(0.12f, 660.0f, 660.0f, 5.0f, 0.35f);
            auto second = Tone(0.25f, 990.0f, 990.0f, 5.0f, 0.35f);
            std::vector<float> pick(static_cast<size_t>(0.08f * SampleRate), 0.0f);
            pick.insert(pick.end(), second.begin(), second.end());
            Mix(pick, chime);
            set(Sound::Pickup, pick);
        }
        set(Sound::Throw, Whoosh(0.4f, 0.8f));
        {
            auto ring = Tone(0.6f, 1320.0f, 1300.0f, 4.0f, 0.25f);
            Mix(ring, Tone(0.6f, 1980.0f, 1960.0f, 5.0f, 0.15f));
            Mix(ring, Whoosh(0.15f, 0.3f));
            set(Sound::SwordOn, ring);
        }
        set(Sound::SwordOff, Tone(0.2f, 900.0f, 500.0f, 6.0f, 0.25f));
        {
            auto chop = Whoosh(0.12f, 0.9f);
            Mix(chop, Tone(0.2f, 2400.0f, 1800.0f, 9.0f, 0.2f));
            Mix(chop, Tone(0.15f, 180.0f, 90.0f, 9.0f, 0.5f));
            set(Sound::Chop, chop);
        }
        {
            auto splat = Whoosh(0.18f, 1.0f);
            Mix(splat, Tone(0.12f, 260.0f, 120.0f, 10.0f, 0.35f));
            set(Sound::Splat, splat);
        }
        {
            auto honk = Tone(0.45f, 392.0f, 392.0f, 1.5f, 0.3f);
            Mix(honk, Tone(0.45f, 494.0f, 494.0f, 1.5f, 0.3f));
            set(Sound::Honk, honk);
        }
        {
            auto crash = Whoosh(0.5f, 1.0f);
            Mix(crash, Tone(0.4f, 70.0f, 35.0f, 5.0f, 0.8f));
            Mix(crash, Tone(0.3f, 1500.0f, 700.0f, 8.0f, 0.15f));
            set(Sound::Crash, crash);
        }
        {
            auto zing = Whoosh(0.16f, 0.5f);
            Mix(zing, Tone(0.14f, 1800.0f, 2600.0f, 6.0f, 0.12f));
            set(Sound::StarThrow, zing);
        }
        {
            auto thunk = Tone(0.1f, 220.0f, 90.0f, 12.0f, 0.6f);
            Mix(thunk, Whoosh(0.05f, 0.4f));
            set(Sound::Thunk, thunk);
        }
        {
            auto ding = Tone(0.5f, 1320.0f, 1320.0f, 5.0f, 0.3f);
            Mix(ding, Tone(0.5f, 1980.0f, 1980.0f, 6.0f, 0.15f));
            set(Sound::Ding, ding);
        }
    }

    void AudioSystem::Play(Sound sound, float volume)
    {
        if (!m_xaudio) return;
        auto const& pcm = m_sounds[static_cast<int>(sound)];
        if (pcm.empty()) return;

        IXAudio2SourceVoice* v = m_voices[m_nextVoice];
        m_nextVoice = (m_nextVoice + 1) % VoiceCount;
        if (!v) return;

        v->Stop();
        v->FlushSourceBuffers();
        XAUDIO2_BUFFER buf{};
        buf.AudioBytes = static_cast<UINT32>(pcm.size() * sizeof(int16_t));
        buf.pAudioData = reinterpret_cast<const BYTE*>(pcm.data());
        buf.Flags = XAUDIO2_END_OF_STREAM;
        v->SetVolume(std::clamp(volume, 0.0f, 1.0f));
        if (SUCCEEDED(v->SubmitSourceBuffer(&buf))) v->Start();
    }

    void AudioSystem::Suspend()
    {
        if (m_xaudio) m_xaudio->StopEngine();
        if (m_graph) m_graph.Stop();
    }

    void AudioSystem::Resume()
    {
        if (m_xaudio) m_xaudio->StartEngine();
        if (m_graph) m_graph.Start();
    }

    // Opens the default microphone (headset or Kinect-style mic) for game chat.
    // The first time, the Xbox asks the player to allow microphone access.
    winrt::fire_and_forget AudioSystem::StartMicrophone()
    {
        const unsigned generation = ++m_micGeneration;
        auto stillWanted = [this, generation] { return m_micWanted.load() && m_micGeneration.load() == generation; };
        try
        {
            AudioGraphSettings settings(winrt::Windows::Media::Render::AudioRenderCategory::GameChat);
            auto graphResult = co_await AudioGraph::CreateAsync(settings);
            if (!stillWanted()) { try { if (graphResult.Graph()) graphResult.Graph().Close(); } catch (...) {} co_return; }
            if (graphResult.Status() != AudioGraphCreationStatus::Success)
            {
                m_micStatus = MicStatus::Unavailable;
                co_return;
            }
            m_graph = graphResult.Graph();

            auto inputResult = co_await m_graph.CreateDeviceInputNodeAsync(
                winrt::Windows::Media::Capture::MediaCategory::GameChat);
            if (!stillWanted()) co_return;   // turned off while opening (the graph was closed then)
            if (inputResult.Status() != AudioDeviceNodeCreationStatus::Success)
            {
                m_micStatus = inputResult.Status() == AudioDeviceNodeCreationStatus::AccessDenied
                    ? MicStatus::Denied : MicStatus::Unavailable;
                co_return;
            }

            m_graphRate = m_graph.EncodingProperties().SampleRate();
            m_graphChannels = std::max<uint32_t>(1, m_graph.EncodingProperties().ChannelCount());
            m_frameOut = m_graph.CreateFrameOutputNode();
            inputResult.DeviceInputNode().AddOutgoingConnection(m_frameOut);
            m_graph.QuantumStarted({ this, &AudioSystem::OnQuantum });
            m_graph.Start();
            m_micStatus = MicStatus::Listening;
        }
        catch (...)
        {
            if (stillWanted()) m_micStatus = MicStatus::Unavailable;
        }
    }

    void AudioSystem::OnQuantum(AudioGraph const&, winrt::Windows::Foundation::IInspectable const&)
    {
        if (!m_frameOut) return;
        auto frame = m_frameOut.GetFrame();
        auto buffer = frame.LockBuffer(AudioBufferAccessMode::Read);
        auto reference = buffer.CreateReference();

        uint8_t* data = nullptr;
        uint32_t capacity = 0;
        if (FAILED(reference.as<IMemoryBufferByteAccess>()->GetBuffer(&data, &capacity)) || !data) return;

        // AudioGraph delivers 32-bit float samples.
        uint32_t count = buffer.Length() / sizeof(float);
        if (count == 0) return;
        const float* samples = reinterpret_cast<const float*>(data);
        double sum = 0.0;
        for (uint32_t i = 0; i < count; ++i) sum += static_cast<double>(samples[i]) * samples[i];
        float rms = static_cast<float>(std::sqrt(sum / count));

        // Map to 0..1 (speech is roughly 0.01..0.2 RMS) and smooth.
        float level = std::clamp((rms - 0.004f) * 8.0f, 0.0f, 1.0f);
        float prev = m_micLevel.load();
        float smoothed = level > prev ? prev * 0.5f + level * 0.5f : prev * 0.9f + level * 0.1f;
        m_micLevel.store(smoothed);

        // 1.42 player voice: mono, 16 kHz (nearest-sample resampling is fine for speech at these rates).
        if (!m_voiceCapture.load()) return;
        uint32_t channels = m_graphChannels, frames = count / channels;
        double step = static_cast<double>(m_graphRate) / VoiceRate;
        std::lock_guard<std::mutex> guard(m_captureLock);
        for (; m_resamplePos < frames; m_resamplePos += step)
        {
            uint32_t f = static_cast<uint32_t>(m_resamplePos);
            float mono = 0.0f;
            for (uint32_t c = 0; c < channels; ++c) mono += samples[f * channels + c];
            mono /= static_cast<float>(channels);
            m_capture.push_back(static_cast<int16_t>(std::clamp(mono, -1.0f, 1.0f) * 32767.0f));
        }
        m_resamplePos -= frames;
        while (m_capture.size() > static_cast<size_t>(VoiceRate)) m_capture.pop_front();   // keep at most a second
    }

    void AudioSystem::SetVoiceCapture(bool on)
    {
        m_voiceCapture = on;
        if (!on)
        {
            std::lock_guard<std::mutex> guard(m_captureLock);
            m_capture.clear();
            m_resamplePos = 0.0;
        }
    }

    bool AudioSystem::TakeVoiceChunk(std::vector<int16_t>& out, size_t samples)
    {
        std::lock_guard<std::mutex> guard(m_captureLock);
        if (m_capture.size() < samples) return false;
        out.assign(m_capture.begin(), m_capture.begin() + samples);
        m_capture.erase(m_capture.begin(), m_capture.begin() + samples);
        return true;
    }

    void AudioSystem::PlayPlayerVoice(uint32_t key, std::vector<int16_t> pcm, float volume, float pan)
    {
        if (!m_xaudio || pcm.empty()) return;
        auto& pv = m_playerVoices[key];
        if (!pv.voice)
        {
            WAVEFORMATEX fmt{};
            fmt.wFormatTag = WAVE_FORMAT_PCM;
            fmt.nChannels = 1;
            fmt.nSamplesPerSec = VoiceRate;
            fmt.wBitsPerSample = 16;
            fmt.nBlockAlign = 2;
            fmt.nAvgBytesPerSec = VoiceRate * 2;
            if (FAILED(m_xaudio->CreateSourceVoice(&pv.voice, &fmt))) { pv.voice = nullptr; return; }
            pv.voice->Start();
        }
        // Drop buffers XAudio2 has finished with; if a player is far behind (more than half a second), skip ahead.
        XAUDIO2_VOICE_STATE state{};
        pv.voice->GetState(&state, XAUDIO2_VOICE_NOSAMPLESPLAYED);
        while (pv.buffers.size() > state.BuffersQueued) pv.buffers.pop_front();
        if (state.BuffersQueued >= 8) return;
        pv.voice->SetVolume(std::clamp(volume, 0.0f, 1.0f));
        if (m_masterChannels >= 2)
        {
            float l = std::sqrt(std::clamp(0.5f - pan * 0.5f, 0.0f, 1.0f)), r = std::sqrt(std::clamp(0.5f + pan * 0.5f, 0.0f, 1.0f));
            std::vector<float> matrix(m_masterChannels, 0.0f);
            matrix[0] = l; matrix[1] = r;
            pv.voice->SetOutputMatrix(nullptr, 1, m_masterChannels, matrix.data());
        }
        pv.buffers.push_back(std::move(pcm));
        auto const& b = pv.buffers.back();
        XAUDIO2_BUFFER buf{};
        buf.AudioBytes = static_cast<UINT32>(b.size() * sizeof(int16_t));
        buf.pAudioData = reinterpret_cast<const BYTE*>(b.data());
        if (FAILED(pv.voice->SubmitSourceBuffer(&buf))) pv.buffers.pop_back();
    }

    void AudioSystem::StopPlayerVoice(uint32_t key)
    {
        auto it = m_playerVoices.find(key);
        if (it == m_playerVoices.end()) return;
        if (it->second.voice) it->second.voice->DestroyVoice();   // waits until XAudio2 is done with the buffers
        m_playerVoices.erase(it);
    }

    void AudioSystem::StopAllPlayerVoices()
    {
        for (auto& [key, pv] : m_playerVoices) if (pv.voice) pv.voice->DestroyVoice();
        m_playerVoices.clear();
    }
}

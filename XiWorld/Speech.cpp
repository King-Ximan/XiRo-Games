// XiWorld - XiRo's voice (see Speech.h).
#include "pch.h"
#include "Speech.h"

using namespace winrt;
using namespace winrt::Windows::Media::SpeechSynthesis;
using namespace winrt::Windows::Media::Playback;
using namespace winrt::Windows::Media::Core;

namespace XiWorld
{
    void XiRoVoice::Initialize()
    {
        try
        {
            std::lock_guard<std::mutex> guard(m_lock);
            m_synth = SpeechSynthesizer();
            // A slightly lower, quicker voice suits a robot. (Options need Windows 10 1709 or later.)
            try
            {
                m_synth.Options().SpeakingRate(1.08);
                m_synth.Options().AudioPitch(0.85);
            }
            catch (...) {}
            m_player = MediaPlayer();
            m_player.AutoPlay(false);
            m_player.Volume(1.0);
            m_player.MediaEnded([this](MediaPlayer const&, winrt::Windows::Foundation::IInspectable const&)
            {
                m_playing = false;
                m_quietSince = GetTickCount64();
            });
            m_player.MediaFailed([this](MediaPlayer const&, MediaPlayerFailedEventArgs const&)
            {
                m_playing = false;
                m_quietSince = GetTickCount64();
            });
        }
        catch (...)
        {
            m_available = false;
        }
    }

    void XiRoVoice::Say(std::wstring const& text)
    {
        if (text.empty()) return;
        m_line = text;
        m_lineTime = 2.0f + 0.06f * static_cast<float>(text.size());
        if (!m_available) return;
        m_deadline = GetTickCount64() + 2500 + 90 * static_cast<uint64_t>(text.size());
        m_playing = true;   // counts as talking from now, so the mic ignores the gap before the sound starts
        Speak(text, ++m_serial);
    }

    winrt::fire_and_forget XiRoVoice::Speak(std::wstring text, uint32_t serial)
    {
        try
        {
            co_await winrt::resume_background();
            SpeechSynthesizer synth{ nullptr };
            {
                std::lock_guard<std::mutex> guard(m_lock);
                synth = m_synth;
            }
            if (!synth) { m_playing = false; co_return; }
            SpeechSynthesisStream stream = co_await synth.SynthesizeTextToStreamAsync(hstring(text));
            if (serial != m_serial.load()) co_return;   // a newer line replaced this one
            std::lock_guard<std::mutex> guard(m_lock);
            if (!m_player) { m_playing = false; co_return; }
            m_player.Source(MediaSource::CreateFromStream(stream, stream.ContentType()));
            m_player.Play();
        }
        catch (...)
        {
            // No voice installed or audio unavailable: the line still shows on screen.
            if (serial == m_serial.load())
            {
                m_playing = false;
                m_quietSince = GetTickCount64();
            }
        }
    }

    bool XiRoVoice::Talking() const
    {
        return m_playing.load() && GetTickCount64() < m_deadline.load();
    }

    bool XiRoVoice::Busy() const
    {
        if (Talking()) return true;
        uint64_t now = GetTickCount64(), quiet = m_quietSince.load();
        return quiet != 0 && now - quiet < 600;
    }

    float XiRoVoice::Pulse(float time) const
    {
        if (!Talking()) return 0.0f;
        // Uneven "syllables": two waves beating against each other.
        float a = std::fabs(std::sin(time * 11.0f)) * (0.6f + 0.4f * std::sin(time * 3.7f + 1.0f));
        return std::clamp(0.25f + 0.75f * a, 0.0f, 1.0f);
    }
}

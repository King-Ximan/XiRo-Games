// XiRo: Lantern Over Victoria - voice commands and XiRo's spoken replies.
#include "pch.h"
#include "Voice.h"

using namespace winrt;
using namespace winrt::Windows::Media::Core;
using namespace winrt::Windows::Media::Playback;
using namespace winrt::Windows::Media::SpeechRecognition;
using namespace winrt::Windows::Media::SpeechSynthesis;

namespace
{
    struct PhraseSet
    {
        Lantern::VoiceCmd command;
        std::vector<const wchar_t*> phrases;
    };

    std::vector<PhraseSet> const& Phrases()
    {
        using C = Lantern::VoiceCmd;
        static const std::vector<PhraseSet> sets =
        {
            { C::Hello,       { L"hello", L"hey", L"hi", L"who are you", L"are you there", L"introduce yourself" } },
            { C::Objective,   { L"what now", L"what's next", L"what is next", L"objective", L"what's the objective", L"what is the objective",
                                L"where do I go", L"what do I do", L"mission", L"what's the mission" } },
            { C::Hint,        { L"hint", L"give me a hint", L"help", L"help me", L"I'm stuck", L"how do I do this" } },
            { C::Status,      { L"status", L"status report", L"how are you", L"how are you doing", L"health", L"report" } },
            { C::Guide,       { L"guide me", L"take me there", L"lead the way", L"show me the way", L"go to the objective",
                                L"take me to the objective", L"go there", L"find the way", L"autopilot", L"auto pilot" } },
            { C::Fight,       { L"take them out", L"take it out", L"clear the area", L"fight", L"attack", L"engage", L"fight for me",
                                L"cut the threads", L"strike the pylons", L"solve the puzzle", L"handle it" } },
            { C::ScanArea,    { L"scan", L"scan the area", L"search the area", L"search", L"analyze", L"look around",
                                L"find clues", L"find the clues" } },
            { C::Grapple,     { L"grapple", L"shadowline", L"shadow line", L"zip line", L"zip" } },
            { C::Jump,        { L"jump" } },
            { C::Kick,        { L"kick", L"kick it", L"high kick", L"front kick" } },
            { C::SuperJump,   { L"super jump", L"high jump", L"jump high", L"big jump", L"rocket jump" } },
            { C::Fly,         { L"fly", L"take off", L"fly mode", L"thrusters", L"thrusters on", L"fly around", L"lift off" } },
            { C::Land,        { L"land", L"stop flying", L"touch down", L"thrusters off", L"come down" } },
            { C::Bike,        { L"bike", L"dirt bike", L"ride", L"ride the bike", L"get on the bike", L"get the bike", L"bring the bike" } },
            { C::BikeOff,     { L"get off the bike", L"off the bike", L"park the bike", L"lose the bike", L"on foot" } },
            { C::Dodge,       { L"dodge", L"evade", L"roll" } },
            { C::Strike,      { L"strike", L"slash", L"cut", L"swing", L"hit it" } },
            { C::Foresight,   { L"foresight", L"slow time", L"slow down time" } },
            { C::Veil,        { L"veil", L"mirror veil", L"hide", L"go invisible", L"stealth" } },
            { C::Overclock,   { L"overclock", L"open the core", L"lantern core" } },
            { C::Stop,        { L"stop", L"cancel", L"I've got it", L"I got it", L"my turn", L"hold position", L"hold on", L"wait" } },
            { C::Pause,       { L"pause", L"pause game", L"pause the game" } },
            { C::Resume,      { L"resume", L"unpause", L"resume game", L"keep playing", L"let's go" } },
            { C::Next,        { L"next", L"continue", L"next line", L"go on" } },
            { C::Skip,        { L"skip", L"skip scene", L"skip this" } },
            { C::FirstPerson, { L"first person", L"first person view" } },
            { C::ThirdPerson, { L"third person", L"third person view" } },
            { C::StreamView,  { L"full screen", L"fullscreen", L"stream view", L"normal view", L"mono" } },
            { C::VoiceOff,    { L"be quiet", L"quiet", L"stop talking", L"mute", L"mute voice", L"silence" } },
            { C::VoiceOn,     { L"talk to me", L"voice on", L"speak", L"you can talk" } },
            // The PC headset (1.8): the same words as XiWorld, plus recenter.
            { C::HeadsetOn,   { L"headset on", L"VR headset", L"VR mode", L"headset mode", L"start VR", L"turn on the headset" } },
            { C::HeadsetOff,  { L"headset off", L"stop VR", L"VR off", L"exit VR", L"turn off the headset" } },
            { C::Recenter,    { L"recenter", L"re-center", L"center the view", L"center view", L"reset view", L"face forward" } },
            { C::Thanks,      { L"thanks", L"thank you", L"good job", L"nice", L"well done", L"good work" } },
        };
        return sets;
    }

    uint64_t Now() { return GetTickCount64(); }
}

namespace Lantern
{
    void Voice::Initialize()
    {
        StartListening();
    }

    winrt::fire_and_forget Voice::StartListening()
    {
        try
        {
            m_recognizer = SpeechRecognizer();

            // One list constraint per command; "XiRo <phrase>" works as well as the bare phrase.
            for (auto const& set : Phrases())
            {
                std::vector<hstring> list;
                for (auto p : set.phrases)
                {
                    list.emplace_back(p);
                    list.emplace_back(hstring(L"XiRo ") + p);
                    list.emplace_back(hstring(L"zero ") + p);   // a common mishearing of "XiRo"
                }
                SpeechRecognitionListConstraint constraint(single_threaded_vector<hstring>(std::move(list)),
                    to_hstring(static_cast<int>(set.command)));
                m_recognizer.Constraints().Append(constraint);
            }

            auto compiled = co_await m_recognizer.CompileConstraintsAsync();
            if (compiled.Status() != SpeechRecognitionResultStatus::Success)
            {
                m_status = VoiceStatus::Unavailable;
                co_return;
            }

            m_recognizer.ContinuousRecognitionSession().ResultGenerated(
                [this](SpeechContinuousRecognitionSession const&, SpeechContinuousRecognitionResultGeneratedEventArgs const& args)
                {
                    // XiRo's own voice through the TV speakers must not count as a command.
                    if (m_guard.load() && Speaking()) return;
                    auto result = args.Result();
                    if (result.Status() != SpeechRecognitionResultStatus::Success) return;
                    if (result.Confidence() == SpeechRecognitionConfidence::Rejected ||
                        result.Confidence() == SpeechRecognitionConfidence::Low) return;
                    auto constraint = result.Constraint();
                    if (!constraint) return;
                    int id = _wtoi(constraint.Tag().c_str());
                    if (id < 0 || id >= static_cast<int>(VoiceCmd::Count)) return;
                    std::lock_guard<std::mutex> guard(m_lock);
                    if (m_queue.size() < 8) m_queue.emplace_back(static_cast<VoiceCmd>(id), std::wstring(result.Text().c_str()));
                });

            // Keep listening when a session ends on silence or a timeout.
            m_recognizer.ContinuousRecognitionSession().Completed(
                [this](SpeechContinuousRecognitionSession const& session, SpeechContinuousRecognitionCompletedEventArgs const& args)
                {
                    if (args.Status() == SpeechRecognitionResultStatus::Success ||
                        args.Status() == SpeechRecognitionResultStatus::TimeoutExceeded ||
                        args.Status() == SpeechRecognitionResultStatus::PauseLimitExceeded)
                    {
                        try { session.StartAsync(); } catch (...) { m_status = VoiceStatus::Unavailable; }
                    }
                    else if (args.Status() == SpeechRecognitionResultStatus::MicrophoneUnavailable)
                    {
                        m_status = VoiceStatus::Unavailable;
                    }
                });

            co_await m_recognizer.ContinuousRecognitionSession().StartAsync();
            m_status = VoiceStatus::Listening;
        }
        catch (hresult_error const& e)
        {
            // 0x80045509: speech recognition is turned off in the console's privacy settings.
            m_status = (e.code() == hresult(static_cast<int32_t>(0x80045509)) || e.code() == hresult(E_ACCESSDENIED))
                ? VoiceStatus::Denied : VoiceStatus::Unavailable;
        }
        catch (...)
        {
            m_status = VoiceStatus::Unavailable;
        }
    }

    bool Voice::Poll(VoiceCmd& command, std::wstring& heard)
    {
        std::lock_guard<std::mutex> guard(m_lock);
        if (m_queue.empty()) return false;
        command = m_queue.front().first;
        heard = m_queue.front().second;
        m_queue.pop_front();
        return true;
    }

    bool Voice::Speaking() const
    {
        // Half a second of grace after XiRo stops, and never longer than 20 seconds in case an end event is lost.
        uint64_t start = m_speakStart.load();
        if (!m_speaking.load()) return start != 0 && Now() - start < 500;
        return Now() - start < 20000;
    }

    void Voice::Speak(std::wstring const& text, VoiceStyle style, bool guard)
    {
        if (text.empty()) return;
        {
            std::lock_guard<std::mutex> lock(m_lock);
            if (m_synthBusy) { m_pending = text; m_pendingStyle = style; m_pendingGuard = guard; return; }   // the newest line wins
            m_synthBusy = true;
        }
        SpeakNext(text, style, guard);
    }

    void Voice::ApplyStyle(VoiceStyle style)
    {
        // Pick from the voices installed on the console in its own language; with only one
        // voice installed, pitch and pace still tell the characters apart.
        auto fallback = SpeechSynthesizer::DefaultVoice();
        VoiceInformation male{ nullptr }, female{ nullptr }, other{ nullptr };
        for (auto const& v : SpeechSynthesizer::AllVoices())
        {
            if (v.Language() != fallback.Language()) continue;
            if (!male && v.Gender() == VoiceGender::Male) male = v;
            else if (!female && v.Gender() == VoiceGender::Female) female = v;
            else if (!other) other = v;
        }
        VoiceInformation pick = fallback;
        double pitch = 1.0, rate = 1.0;
        switch (style)
        {
        case VoiceStyle::XiRo:     pick = male ? male : fallback; pitch = 0.82; rate = 1.05; break;
        case VoiceStyle::Omen:     pick = male ? male : fallback; pitch = 0.55; rate = 0.82; break;
        case VoiceStyle::MeiLing:  pick = female ? female : (other ? other : fallback); pitch = 1.05; rate = 1.0; break;
        case VoiceStyle::AhKit:    pick = other ? other : (female ? female : fallback); pitch = 1.15; rate = 1.12; break;
        case VoiceStyle::Narrator: pick = fallback; pitch = 0.95; rate = 0.95; break;
        }
        if (pick && m_synth.Voice().Id() != pick.Id()) m_synth.Voice(pick);
        try
        {
            m_synth.Options().AudioPitch(pitch);
            m_synth.Options().SpeakingRate(rate);
        }
        catch (...)
        {
        }
    }

    winrt::fire_and_forget Voice::SpeakNext(std::wstring text, VoiceStyle style, bool guard)
    {
        for (;;)
        {
            try
            {
                if (!m_synth) m_synth = SpeechSynthesizer();
                ApplyStyle(style);
                if (!m_player)
                {
                    m_player = MediaPlayer();
                    m_player.AutoPlay(false);
                    m_player.CommandManager().IsEnabled(false);
                    m_player.AudioCategory(MediaPlayerAudioCategory::GameEffects);
                    m_player.MediaEnded([this](MediaPlayer const&, winrt::Windows::Foundation::IInspectable const&) { m_speaking = false; m_speakStart = Now(); });
                    m_player.MediaFailed([this](MediaPlayer const&, MediaPlayerFailedEventArgs const&) { m_speaking = false; m_speakStart = Now(); });
                }

                auto stream = co_await m_synth.SynthesizeTextToStreamAsync(hstring(text));
                m_player.Source(MediaSource::CreateFromStream(stream, stream.ContentType()));
                m_speakStart = Now();
                m_guard = guard;
                m_speaking = true;
                m_player.Play();
            }
            catch (...)
            {
                m_speaking = false;
            }

            std::lock_guard<std::mutex> lock(m_lock);
            if (m_pending.empty()) { m_synthBusy = false; co_return; }
            text = std::move(m_pending);
            m_pending.clear();
            style = m_pendingStyle;
            guard = m_pendingGuard;
        }
    }
}

// XiWorld - voice commands implementation.
#include "pch.h"
#include "VoiceCommands.h"

using namespace winrt;
using namespace winrt::Windows::Media::SpeechRecognition;

namespace
{
    struct PhraseSet
    {
        XiWorld::VoiceCommand command;
        std::vector<const wchar_t*> phrases;
    };

    std::vector<PhraseSet> const& Phrases()
    {
        using C = XiWorld::VoiceCommand;
        static const std::vector<PhraseSet> sets =
        {
            { C::Jump,        { L"jump", L"hop" } },
            { C::Crouch,      { L"crouch", L"get down", L"duck" } },
            { C::Stand,       { L"stand up", L"stand" } },
            { C::SwingLeft,   { L"swing left", L"left punch", L"punch left" } },
            { C::SwingRight,  { L"swing right", L"right punch", L"punch right", L"swing", L"punch", L"attack" } },
            { C::KickLeft,    { L"kick left", L"left kick" } },
            { C::KickRight,   { L"kick right", L"right kick", L"kick" } },
            { C::SwordOn,     { L"draw sword", L"sword on", L"equip sword", L"take out your sword" } },
            { C::SwordOff,    { L"put away sword", L"sword off", L"sheathe sword", L"put your sword away" } },
            { C::PickUp,      { L"pick it up", L"pick up", L"grab it", L"grab" } },
            { C::Drop,        { L"drop it", L"drop", L"let go" } },
            { C::Throw,       { L"throw it", L"throw" } },
            { C::Fetch,       { L"fetch", L"go get it", L"bring it", L"go get that" } },
            { C::WalkForward, { L"walk forward", L"go forward", L"walk", L"move forward" } },
            { C::Stop,        { L"stop", L"halt", L"freeze" } },
            { C::TurnLeft,    { L"turn left" } },
            { C::TurnRight,   { L"turn right" } },
            { C::FirstPerson, { L"first person", L"first person view" } },
            { C::ThirdPerson, { L"third person", L"third person view" } },
            { C::Mono,        { L"stream view", L"normal view", L"mono" } },
            { C::Stereo,      { L"three d view", L"3D view", L"3D mode" } },
            { C::HidePanel,   { L"hide panel", L"hide menu", L"hide this panel", L"hide that panel", L"hide it away" } },
            { C::ShowPanel,   { L"show panel", L"show menu", L"show panels", L"show all panels", L"show the panels" } },
            { C::Dance,       { L"dance", L"show off" } },
            { C::Reset,       { L"reset", L"start over" } },
            { C::ResetWorld,  { L"reset XiWorld", L"reset Xi World", L"reset the world", L"reset world", L"reset the XiWorld", L"fresh start", L"new world" } },
            { C::ConfirmYes,  { L"yes", L"yes reset", L"yes reset it", L"confirm", L"confirm reset", L"do it" } },
            { C::ConfirmNo,   { L"no", L"don't reset", L"do not reset", L"keep it", L"no thanks" } },
            { C::OpenBrowser, { L"browser", L"open browser", L"open the browser", L"web browser", L"internet", L"open the internet" } },
            { C::OpenYouTube, { L"YouTube", L"open YouTube", L"watch YouTube", L"go to YouTube" } },
            { C::CloseBrowser,{ L"close browser", L"close the browser", L"exit browser", L"close YouTube", L"leave the browser" } },
            { C::HeadsetOn,   { L"headset on", L"VR headset", L"VR mode", L"headset mode", L"start VR", L"turn on the headset" } },
            { C::HeadsetOff,  { L"headset off", L"stop VR", L"VR off", L"exit VR", L"turn off the headset" } },
            { C::Recenter,    { L"recenter", L"re-center", L"recentre", L"center view", L"center the view", L"calibrate head", L"reset view" } },
            { C::GunStockOn,  { L"gun stock on", L"gun stock", L"gun mode", L"gun controller", L"gun controller on", L"rifle stock" } },
            { C::GunStockOff, { L"gun stock off", L"gun mode off", L"gun controller off", L"no gun stock" } },
            { C::CalibrateGun,{ L"calibrate gun", L"calibrate the gun", L"calibrate aim", L"zero the sights", L"zero the gun" } },
            { C::SwapGunHand, { L"switch gun hand", L"swap gun hands", L"switch hands", L"swap hands" } },
            { C::QuestsOpen,  { L"quests", L"open quests", L"show quests", L"quest log", L"quest list", L"my quests", L"quest board", L"go to the quest board", L"open the quest board" } },
            { C::QuestsClose, { L"close quests", L"close the quests", L"stop fishing", L"stop the quiz", L"close the quiz" } },
            { C::QuestCheck,  { L"check this", L"check it", L"this one", L"read the riddle", L"read the clue", L"pick up the package",
                                L"start the trial", L"dig here", L"dig", L"go fishing", L"cast", L"reel in", L"start the quiz" } },
            { C::ThrowStar,   { L"ninja star", L"throw star", L"throw a star", L"throw ninja star", L"throw a ninja star", L"shuriken" } },
            // Editing what you placed in Xi World
            { C::Undo,        { L"undo" } },
            { C::DeletePart,  { L"delete", L"delete it", L"delete that", L"delete this", L"remove", L"remove it", L"remove that", L"get rid of that", L"get rid of it", L"trash it", L"trash that" } },
            { C::SelectThat,  { L"select", L"select that", L"select this", L"select it", L"pick that", L"choose that", L"that one" } },
            { C::SelectNext,  { L"select next", L"next object", L"next part", L"select the next one" } },
            { C::SelectPrevious, { L"select previous", L"previous object", L"previous part", L"select the last one" } },
            { C::SelectNone,  { L"deselect", L"unselect", L"select nothing", L"clear selection" } },
            // The theatre
            { C::OpenTheater,   { L"theater", L"theatre", L"open theater", L"open the theater", L"go to the theater", L"videos", L"watch video", L"watch a video", L"video mode", L"watch something", L"play something" } },
            { C::PauseVideo,    { L"pause", L"pause video" } },
            { C::PlayVideo,     { L"play", L"play video", L"resume", L"resume video" } },
            { C::NextVideo,     { L"next video", L"next" } },
            { C::PreviousVideo, { L"previous video", L"last video", L"go back" } },
            { C::ImmersiveView, { L"immersive", L"surround", L"all around", L"go immersive", L"full view" } },
            { C::ScreenView,    { L"screen", L"big screen", L"screen view", L"put it on the screen" } },
            { C::NextFormat,    { L"next format", L"change format", L"video format" } },
            { C::CloseTheater,  { L"close theater", L"close theatre", L"close video", L"stop video", L"exit theater" } },
            // The Gamebar and the controls menu (1.41.4)
            { C::OpenGamebar,   { L"gamebar", L"game bar", L"open gamebar", L"open game bar", L"open the game bar", L"show game bar", L"games", L"my games" } },
            { C::CloseGamebar,  { L"close gamebar", L"close game bar", L"close the game bar", L"close games" } },
            { C::OpenControls,  { L"controls", L"control menu", L"controls menu", L"open controls", L"show controls", L"show the controls" } },
            { C::CloseControls, { L"close controls", L"close the controls", L"close control menu", L"hide controls" } },
            // Talking with XiRo
            { C::CancelTask,  { L"cancel", L"cancel that", L"never mind", L"forget it", L"abort" } },
            { C::Help,        { L"what can you do", L"help", L"what can I say", L"list commands" } },
            { C::Hello,       { L"hello", L"hey there", L"how are you", L"good morning", L"good evening" } },
            { C::ThankYou,    { L"thank you", L"thanks", L"good job", L"nice work" } },
            // Tasks
            { C::GoStore,     { L"go to the store", L"go to the fruit store", L"walk to the store", L"go shopping" } },
            { C::GoRange,     { L"go to the range", L"go to the targets", L"go to the target range", L"go to the animals" } },
            { C::GoTrees,     { L"go to the trees", L"go to a tree", L"go to the tree" } },
            { C::GoCars,      { L"go to the cars", L"go to the car", L"go to the truck" } },
            { C::GoHome,      { L"come back", L"go home", L"go back to the start", L"come here", L"return" } },
            // 1.41.4: walk to a place or an object in Xi World. Tasks.cpp picks the place from the words heard.
            { C::GoPlace,     { L"go to the riddle post", L"go to the post", L"go to the star ferry", L"go to the ferry",
                                L"go to the pylon", L"go to the resonance pylon", L"go to the peak", L"go to the lantern",
                                L"go to the wreck", L"go to the jet wreck", L"go to the package", L"go to the courier package",
                                L"go to the drop pad", L"go to the pad", L"go to the guardian bay", L"go to the guardian trial",
                                L"go to the quiz", L"go to the quiz kiosk", L"go to the kiosk", L"go to the lake", L"go to the dock",
                                L"go fishing at the lake", L"go to the vault", L"go to the sealed vault", L"go to the arena",
                                L"go to the gauntlet", L"go to the guardian gauntlet", L"go to the first clue", L"go to the treasure trail",
                                L"go to the crates", L"go to a crate", L"go to the boxes",
                                L"go to the avatars", L"go to the queue", L"go to the players", L"go to the bike", L"go to the dirt bike",
                                L"go to the city", L"go to the buildings" } },
            { C::GetFruit,    { L"get me a fruit", L"get a fruit", L"bring me a fruit", L"get some fruit", L"buy a fruit" } },
            { C::HitTargets,  { L"hit the targets", L"hit all the targets", L"clear the range", L"shoot the targets" } },
            { C::TagDeer,     { L"tag the deer", L"get the deer", L"hunt the deer", L"hit the deer" } },
            { C::TagBear,     { L"tag the bear", L"get the bear", L"hunt the bear", L"hit the bear" } },
            { C::TagLion,     { L"tag the lion", L"get the lion", L"hunt the lion", L"hit the lion", L"tag the lions" } },
            { C::TagTiger,    { L"tag the tiger", L"get the tiger", L"hunt the tiger", L"hit the tiger", L"tag the tigers" } },
            { C::TagMonkey,   { L"tag the monkey", L"get the monkey", L"tag the finger monkey", L"hit the monkey", L"tag the monkeys" } },
            { C::ChopTree,    { L"chop a tree", L"chop down a tree", L"cut down a tree", L"chop the tree", L"timber" } },
            // Xi World
            { C::XiWorld,     { L"Xi World", L"go to Xi World", L"zee world", L"she world", L"training ground" } },
            { C::CityMenu,    { L"city menu", L"open city menu", L"build the city", L"build a city" } },
            { C::CloseCityMenu, { L"close city menu", L"close the city menu", L"done building" } },
            { C::Fly,         { L"fly", L"take off", L"fly mode", L"thrusters on", L"let's fly" } },
            { C::Land,        { L"land", L"stop flying", L"thrusters off", L"touch down" } },
            { C::SuperJump,   { L"super jump", L"high jump", L"jump high" } },
            { C::RideBike,    { L"ride the bike", L"get on the bike", L"dirt bike", L"ride the dirt bike", L"bring the bike", L"bike" } },
            { C::GetOffBike,  { L"get off the bike", L"get off", L"park the bike" } },
        };
        return sets;
    }
}

namespace XiWorld
{
    void VoiceCommands::Initialize()
    {
#ifdef XI_DESKTOP
        // XiWorld for PC (1.41.2, King Ximan): voice commands are opt-in. Nothing listens and the microphone
        // stays closed until the player turns voice on (F3). The choice is not saved, so every start is off.
        m_status = VoiceStatus::Off;
#else
        Enable();
#endif
    }

    void VoiceCommands::Enable()
    {
        if (m_wanted.exchange(true)) return;
        m_status = VoiceStatus::Starting;
        Start();
    }

    void VoiceCommands::Disable()
    {
        m_wanted = false;
        ++m_generation;
        CloseRecognizer();
        {
            std::lock_guard<std::mutex> guard(m_lock);
            m_queue.clear();
        }
        m_status = VoiceStatus::Off;
    }

    void VoiceCommands::SetPlayerNames(std::vector<std::wstring> names)
    {
        std::sort(names.begin(), names.end());
        names.erase(std::unique(names.begin(), names.end()), names.end());
        {
            std::lock_guard<std::mutex> guard(m_lock);
            if (names == m_playerNames) return;
            m_playerNames = std::move(names);
        }
        if (!m_wanted.load()) return;   // voice is off: nothing listens, and the names wait for the next start
        ++m_generation;
        CloseRecognizer();
        m_status = VoiceStatus::Starting;
        Start();
    }

    void VoiceCommands::CloseRecognizer()
    {
        auto recognizer = m_recognizer;
        m_recognizer = nullptr;
        if (!recognizer) return;
        try { recognizer.ContinuousRecognitionSession().CancelAsync(); } catch (...) {}
        try { recognizer.Close(); } catch (...) {}
    }

    winrt::fire_and_forget VoiceCommands::Start()
    {
        const unsigned generation = ++m_generation;
        auto stillWanted = [this, generation] { return m_wanted.load() && m_generation.load() == generation; };
        try
        {
            m_recognizer = SpeechRecognizer();

            // Each command is one list constraint; "XiRo <phrase>" works as well as the bare phrase.
            for (auto const& set : Phrases())
            {
                std::vector<hstring> list;
                for (auto p : set.phrases)
                {
                    list.emplace_back(p);
                    list.emplace_back(hstring(L"XiRo ") + p);
                    list.emplace_back(hstring(L"zero ") + p);   // common mishearing of "XiRo"
                }
                SpeechRecognitionListConstraint constraint(single_threaded_vector<hstring>(std::move(list)),
                    to_hstring(static_cast<int>(set.command)));
                m_recognizer.Constraints().Append(constraint);
            }
            {
                // Xi World city items: "place a house", "add a bench", "build a skyscraper", "put a tree", ...
                const wchar_t* nouns[] = { L"skyscraper", L"tower", L"office", L"office building", L"apartment", L"apartment building",
                    L"house", L"home", L"shop", L"street sign", L"stop sign", L"traffic light", L"streetlight", L"street light", L"lamp",
                    L"bench", L"bus stop", L"fire hydrant", L"hydrant", L"trash can", L"garbage can", L"mailbox", L"parking meter",
                    L"car", L"parked car", L"tree", L"planter", L"bush", L"fountain", L"road", L"street", L"crosswalk", L"billboard" };
                const wchar_t* verbs[] = { L"place a ", L"add a ", L"build a ", L"put a ", L"place an ", L"add an ", L"build an " };
                std::vector<hstring> list;
                for (auto n : nouns)
                    for (auto v : verbs)
                    {
                        bool vowel = wcschr(L"aeiou", n[0]) != nullptr;
                        bool an = wcsstr(v, L" an ") != nullptr;
                        if (vowel != an) continue;
                        list.emplace_back(hstring(v) + n);
                        list.emplace_back(hstring(L"XiRo ") + v + n);
                    }
                m_recognizer.Constraints().Append(SpeechRecognitionListConstraint(single_threaded_vector<hstring>(std::move(list)),
                    to_hstring(static_cast<int>(XiWorld::VoiceCommand::CityPlace))));
            }

            {
                // 1.42: "go to Destiny", "walk to Destiny", "XiRo go to Destiny": the other players in your group or room.
                std::vector<hstring> list;
                std::vector<std::wstring> names;
                { std::lock_guard<std::mutex> guard(m_lock); names = m_playerNames; }
                for (auto const& n : names)
                    for (const wchar_t* v : { L"go to ", L"walk to ", L"run to ", L"find ", L"go find " })
                    {
                        list.emplace_back(hstring(v) + n);
                        list.emplace_back(hstring(L"XiRo ") + v + n);
                    }
                if (!list.empty())
                    m_recognizer.Constraints().Append(SpeechRecognitionListConstraint(single_threaded_vector<hstring>(std::move(list)),
                        to_hstring(static_cast<int>(XiWorld::VoiceCommand::GoToPlayer))));
            }


            auto compiled = co_await m_recognizer.CompileConstraintsAsync();
            if (!stillWanted()) co_return;   // turned off while starting
            if (compiled.Status() != SpeechRecognitionResultStatus::Success)
            {
                m_status = VoiceStatus::Unavailable;
                co_return;
            }

            m_recognizer.ContinuousRecognitionSession().ResultGenerated(
                [this, stillWanted](SpeechContinuousRecognitionSession const&, SpeechContinuousRecognitionResultGeneratedEventArgs const& args)
                {
                    if (!stillWanted()) return;
                    auto result = args.Result();
                    if (result.Status() != SpeechRecognitionResultStatus::Success) return;
                    if (result.Confidence() == SpeechRecognitionConfidence::Rejected ||
                        result.Confidence() == SpeechRecognitionConfidence::Low)
                    {
                        // Speech that matched no command: XiRo can say it didn't understand.
                        std::wstring text(result.Text().c_str());
                        if (text.size() >= 3)
                        {
                            std::lock_guard<std::mutex> guard(m_lock);
                            if (m_queue.size() < 8) m_queue.emplace_back(VoiceCommand::Unrecognized, text);
                        }
                        return;
                    }
                    auto constraint = result.Constraint();
                    if (!constraint) return;
                    int id = _wtoi(constraint.Tag().c_str());
                    if (id < 0 || id >= static_cast<int>(VoiceCommand::Count)) return;
                    std::lock_guard<std::mutex> guard(m_lock);
                    if (m_queue.size() < 8) m_queue.emplace_back(static_cast<VoiceCommand>(id), std::wstring(result.Text().c_str()));
                });

            // Keep listening if the session ends (timeout, silence).
            m_recognizer.ContinuousRecognitionSession().Completed(
                [this, stillWanted](SpeechContinuousRecognitionSession const& session, SpeechContinuousRecognitionCompletedEventArgs const& args)
                {
                    if (!stillWanted()) return;   // the player turned voice off: don't start listening again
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
            if (!stillWanted()) { CloseRecognizer(); co_return; }
            m_status = VoiceStatus::Listening;
        }
        catch (hresult_error const& e)
        {
            if (!stillWanted()) co_return;
            // 0x80045509: the player has not allowed speech recognition (online speech privacy setting).
            m_status = (e.code() == hresult(static_cast<int32_t>(0x80045509)) || e.code() == hresult(E_ACCESSDENIED))
                ? VoiceStatus::Denied : VoiceStatus::Unavailable;
        }
        catch (...)
        {
            if (stillWanted()) m_status = VoiceStatus::Unavailable;
        }
    }

    bool VoiceCommands::Poll(VoiceCommand& command, std::wstring& heard)
    {
        std::lock_guard<std::mutex> guard(m_lock);
        if (m_queue.empty()) return false;
        command = m_queue.front().first;
        heard = m_queue.front().second;
        m_queue.pop_front();
        return true;
    }
}

// XiWorld - voice commands for XiRo through Windows speech recognition.
// Recognises a fixed list of phrases (works offline once the speech language is installed).
#pragma once

#include <mutex>
#include <deque>
#include <atomic>

namespace XiWorld
{
    enum class VoiceCommand
    {
        Jump, Crouch, Stand, SwingLeft, SwingRight, KickLeft, KickRight,
        SwordOn, SwordOff, PickUp, Drop, Throw, Fetch, WalkForward, Stop,
        TurnLeft, TurnRight, FirstPerson, ThirdPerson, Mono, Stereo,
        HidePanel, ShowPanel, Dance, Reset, ThrowStar,
        Recenter, HeadsetOn, HeadsetOff, OpenBrowser, OpenYouTube, CloseBrowser,
        ResetWorld, ConfirmYes, ConfirmNo,   // XiWorld 1.34: reset Xi World (asks first)
        // Editing what you placed in Xi World
        Undo, DeletePart, SelectThat, SelectNext, SelectPrevious, SelectNone,
        // The theatre (videos on an extra-large screen wall, or all around you)
        OpenTheater, PauseVideo, PlayVideo, NextVideo, PreviousVideo, ImmersiveView, ScreenView, NextFormat, CloseTheater,
        // 1.41.4: bring up the Gamebar and the controls menu by voice (and close them)
        OpenGamebar, CloseGamebar, OpenControls, CloseControls,
        // Talking with XiRo
        CancelTask, Help, Hello, ThankYou,
        // Tasks XiRo carries out by itself
        GoStore, GoRange, GoTrees, GoCars, GoHome, GetFruit, HitTargets,
        GoPlace,   // 1.41.4: the quest places and objects, by name (Tasks.cpp GoToPlace)
        TagDeer, TagBear, TagLion, TagTiger, TagMonkey, ChopTree,
        // Xi World: XiRo's home ground (the street) and its city menu
        XiWorld, CityMenu, CloseCityMenu, CityPlace,
        Fly, Land, SuperJump, RideBike, GetOffBike,
        GunStockOn, GunStockOff, CalibrateGun, SwapGunHand,   // 1.37: gun stock for two VR controllers
        QuestsOpen, QuestsClose, QuestCheck,                  // 1.41: the quest list, and using a quest spot
        GoToPlayer,                                           // 1.42: "go to Destiny" (a player in your group or room)
        Unrecognized,   // heard something, but not a command (no phrases)
        Count
    };

    // Off: not listening and the microphone is not open (XiWorld for PC 1.41.2: voice is opt-in, off at every start).
    enum class VoiceStatus { Off, Starting, Listening, Denied, Unavailable };

    class VoiceCommands
    {
    public:
        void Initialize();
        bool Poll(VoiceCommand& command, std::wstring& heard);   // next recognised command, if any
        VoiceStatus Status() const { return m_status.load(); }
        // 1.41.2: the player turns voice commands on and off (PC: F3). Off stops listening and closes the mic.
        void Enable();
        void Disable();
        bool Wanted() const { return m_wanted.load(); }
        // 1.42: the other players' Muse names, for "go to <name>". A change restarts listening (only while voice is on).
        void SetPlayerNames(std::vector<std::wstring> names);

    private:
        winrt::fire_and_forget Start();
        void CloseRecognizer();

        winrt::Windows::Media::SpeechRecognition::SpeechRecognizer m_recognizer{ nullptr };
        std::mutex m_lock;
        std::deque<std::pair<VoiceCommand, std::wstring>> m_queue;
        std::atomic<VoiceStatus> m_status{ VoiceStatus::Off };
        std::atomic<bool> m_wanted{ false };
        std::atomic<unsigned> m_generation{ 0 };
        std::vector<std::wstring> m_playerNames;   // read when listening starts
    };
}

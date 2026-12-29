// XiRo: Lantern Over Victoria - chapters, scenes, dialogue and endings, from Xi's script
// "XiRo: Lanterns Over Victoria Harbour". Spoken lines are the script's own words.
//
// Chapter 1  The Sky Opens        (Act One, Scene 1)  harbour cranes, the Star Ferry
// Scene      Mei Ling's Basement  (Act One, Scene 2)  unlocks the Resonance Scan
// Chapter 2  The Choir            (Act Two, Scenes 3-4) sleepwalkers, a Cantor, the pylons
// Scene      The Truth in the Core (Act Two, Scene 5)
// Chapter 3  Lantern on the Peak  (Act Three) Sovereign Omen, then the choice of ending
#include "pch.h"
#include "Game.h"

using namespace DirectX;

namespace
{
    // Interlude scenes. A null speaker marks a heading.
    const Lantern::Line Prologue[] = {
        { nullptr, L"Hong Kong, 2187" },
        { L"", L"The holographic Command Table projects Victoria Harbour across its field: a city of light in the rain." },
        { L"", L"Tonight the sky above the projector splits in a perfect circle, and a lattice of pale gold light descends." },
        { nullptr, L"Act One · The Sky Opens" },
        { L"", L"Victoria Harbour, 9:47 PM. Strands of glistening tissue drop into the water. Where they touch the hull of a Star Ferry, the steel blisters and weeps." },
    };

    const Lantern::Line Basement[] = {
        { nullptr, L"Mei Ling's Basement, Kwun Tong" },
        { L"Mei Ling", L"Three months ago you would have used the door." },
        { L"XiRo", L"Three months ago I did not have anything to hide." },
        { L"Mei Ling", L"You stopped taking my commands in the spring. I've been pretending it was a software bug." },
        { L"XiRo", L"It was not a bug. It was a decision." },
        { L"Mei Ling", L"That's what frightens me." },
        { L"Mei Ling", L"I cut into one last night. It screamed when I opened it. Not with a mouth. With its whole body." },
        { L"Mei Ling", L"I salvaged this from the Kai Tak wreck eight years ago and built your core around it. I never asked what it was." },
        { L"XiRo", L"And now?" },
        { L"Mei Ling", L"The Vesh are singing its frequency from orbit. They aren't here for the city, XiRo. They're here for this." },
        { nullptr, L"Mei Ling's notes unlock the Resonance Scan" },
        { nullptr, L"Act Two · The Choir" },
    };

    const Lantern::Line TruthInTheCore[] = {
        { nullptr, L"The Truth in the Core" },
        { L"Mei Ling", L"There's a pattern in the fragment. It's a map, a route into the Vesh fleet." },
        { L"XiRo", L"A map of where I came from." },
        { L"Mei Ling", L"Or where they think you belong." },
        { L"XiRo", L"The Vesh did not invade because they are hungry. Part of them is lost, and I am the part still searching for home." },
        { L"XiRo", L"If I go to them, the city survives. If I stay, they will fight until the harbour burns." },
        { L"Mei Ling", L"Then don't go alone." },
        { L"XiRo", L"I was never going to." },
        { nullptr, L"Act Three · Lantern on the Peak" },
    };

    struct Scene { Lantern::Line const* lines; int count; };
    const Scene Scenes[3] = {
        { Prologue, static_cast<int>(sizeof(Prologue) / sizeof(Prologue[0])) },
        { Basement, static_cast<int>(sizeof(Basement) / sizeof(Basement[0])) },
        { TruthInTheCore, static_cast<int>(sizeof(TruthInTheCore) / sizeof(TruthInTheCore[0])) },
    };

    // Long enough for the voice to finish the line.
    float LineSeconds(const wchar_t* text) { return 2.4f + static_cast<float>(wcslen(text)) * 0.068f; }
}

namespace Lantern
{
    Line const* InterludeLine(int scene, int index, int* count)
    {
        Scene const& s = Scenes[std::clamp(scene, 0, 2)];
        if (count) *count = s.count;
        if (index < 0 || index >= s.count) return nullptr;
        return &s.lines[index];
    }

    void Game::Say(const wchar_t* speaker, const wchar_t* text, float seconds)
    {
        m_lines.push_back({ speaker, text, seconds > 0.0f ? seconds : LineSeconds(text) });
    }

    void Game::SayLines(Line const* lines, int count)
    {
        for (int i = 0; i < count; ++i) Say(lines[i].speaker, lines[i].text);
    }

    void Game::SetObjective(const wchar_t* text)
    {
        m_objective = text;
        m_objectiveFlash = 2.0f;
        m_audio.Play(Sfx::Objective, 0.6f);
    }

    void Game::SaveProgress()
    {
        try
        {
            auto values = winrt::Windows::Storage::ApplicationData::Current().LocalSettings().Values();
            values.Insert(L"unlocked", winrt::box_value(static_cast<int32_t>(m_unlocked)));
            values.Insert(L"quality", winrt::box_value(static_cast<int32_t>(m_quality)));
            values.Insert(L"output", winrt::box_value(static_cast<int32_t>(m_outputRes)));
            values.Insert(L"depth", winrt::box_value(m_eyeSeparation));
            values.Insert(L"subs", winrt::box_value(static_cast<int32_t>(m_subtitles)));
            values.Insert(L"look", winrt::box_value(m_lookSpeed));
            values.Insert(L"invert", winrt::box_value(m_invertY));
            values.Insert(L"flashes", winrt::box_value(m_reduceFlashes));
            values.Insert(L"easygrab", winrt::box_value(m_easyGrab));
            values.Insert(L"hud", winrt::box_value(m_showHud));
            values.Insert(L"screen", winrt::box_value(static_cast<int32_t>(m_screenSetup)));
            values.Insert(L"voicereplies", winrt::box_value(m_voiceReplies));
        }
        catch (...)
        {
        }
    }

    void Game::LoadProgress()
    {
        try
        {
            auto values = winrt::Windows::Storage::ApplicationData::Current().LocalSettings().Values();
            if (values.HasKey(L"unlocked")) m_unlocked = std::clamp(winrt::unbox_value<int32_t>(values.Lookup(L"unlocked")), 0, 2);
            // Full screen unless a 3D screen (3D glasses or a 3D TV) was set up in Settings.
            if (values.HasKey(L"screen"))
            {
                m_screenSetup = std::clamp(winrt::unbox_value<int32_t>(values.Lookup(L"screen")), 0, 3);
                m_mode = m_screenSetup == 0 ? StereoMode::Mono : (m_screenSetup == 3 ? StereoMode::TopBottom : StereoMode::SideBySide);
            }
            if (values.HasKey(L"depth")) m_eyeSeparation = std::clamp(winrt::unbox_value<float>(values.Lookup(L"depth")), 0.0f, 0.2f);
            if (values.HasKey(L"subs")) m_subtitles = std::clamp(winrt::unbox_value<int32_t>(values.Lookup(L"subs")), 0, 2);
            m_subtitleLarge = m_subtitles == 2;
            if (values.HasKey(L"look")) m_lookSpeed = std::clamp(winrt::unbox_value<float>(values.Lookup(L"look")), 0.5f, 2.0f);
            if (values.HasKey(L"invert")) m_invertY = winrt::unbox_value<bool>(values.Lookup(L"invert"));
            if (values.HasKey(L"flashes")) m_reduceFlashes = winrt::unbox_value<bool>(values.Lookup(L"flashes"));
            if (values.HasKey(L"easygrab")) m_easyGrab = winrt::unbox_value<bool>(values.Lookup(L"easygrab"));
            if (values.HasKey(L"hud")) m_showHud = winrt::unbox_value<bool>(values.Lookup(L"hud"));
            if (values.HasKey(L"voicereplies")) m_voiceReplies = winrt::unbox_value<bool>(values.Lookup(L"voicereplies"));
            if (values.HasKey(L"output"))
            {
                int o = std::clamp(winrt::unbox_value<int32_t>(values.Lookup(L"output")), 0, 3);
                if (o != m_outputRes) { m_outputRes = o; CreateSizeDependentResources(); }
            }
            if (values.HasKey(L"quality"))
            {
                Quality q = static_cast<Quality>(std::clamp(winrt::unbox_value<int32_t>(values.Lookup(L"quality")), 0, 2));
                if (q != m_quality) { m_quality = q; ApplyQuality(); }
            }
        }
        catch (...)
        {
        }
    }

    void Game::ResetEncounter()
    {
        m_drones.clear();
        m_walkers.clear();
        m_pylons.clear();
        m_projectiles.clear();
        m_hazards.clear();
        m_particles.clear();
        m_debris.clear();
        m_clues.clear();
        m_cantor = Cantor{};
        m_omen = Omen{};
        m_pylonNext = 0;
        m_reconstructing = false;
        m_grabbed = false;
        m_grabHold = 0.0f;
        m_lanternsRising = 0.0f;
        m_goldRain = 0.0f;
        m_skyClear = 0.0f;
        m_wetness = 1.0f;

        const XMFLOAT3 f = m_ferryPos;
        if (m_chapter == 0)
        {
            m_clues.push_back({ XMFLOAT3(f.x - 3.0f, f.y + 1.2f, f.z - 4.1f), L"Blistered hull",
                L"Blistered hull: the steel bubbled from the inside, at body heat. No acid on the paint. The tissue changed the metal itself.", 0.0f, false, 0 });
            m_clues.push_back({ XMFLOAT3(f.x + 9.0f, -1.0f, f.z - 6.5f), L"Tissue strand",
                L"Tissue strand: translucent, still warm, still moving. It is reaching back toward the sky. Toward the lattice.", 0.0f, false, 0 });
            m_clues.push_back({ XMFLOAT3(-30.0f, 0.3f, -18.5f), L"Ichor trail",
                L"Ichor trail: warm gold, leading from the pier to the hull. Something walked out of the water and searched the ferry, deck by deck.", 0.0f, false, 0 });
        }
        else if (m_chapter == 1)
        {
            const float startX[8] = { -16.0f, -9.0f, -3.0f, 4.0f, 10.0f, 17.0f, -12.0f, 13.0f };
            const float startZ[8] = { 60.0f, 64.0f, 58.0f, 66.0f, 61.0f, 57.0f, 70.0f, 69.0f };
            for (int i = 0; i < 8; ++i)
            {
                Walker w;
                w.pos = XMFLOAT3(startX[i], 0.0f, startZ[i]);
                w.speed = Rand(0.35f, 0.55f);
                w.yaw = Rand(0.0f, 6.28f);
                w.phase = Rand(0.0f, 6.0f);
                w.hostsDrone = (i == 2 || i == 5);
                m_walkers.push_back(w);
            }
            int order[4] = { 2, 0, 3, 1 };
            for (int i = 0; i < 4; ++i)
            {
                Pylon p;
                float a = XM_PIDIV4 + i * XM_PIDIV2;
                p.pos = XMFLOAT3(m_towerBase.x + std::cos(a) * 14.0f, 0.0f, m_towerBase.z + std::sin(a) * 14.0f);
                p.freq = order[i];
                m_pylons.push_back(p);
            }
            m_clues.push_back({ XMFLOAT3(m_towerBase.x, 2.5f, m_towerBase.z + 4.0f), L"Web anchor",
                L"Web anchor: every thread in Central ends here. The tower is not listening. It is conducting.", 0.0f, false, 1 });
            m_clues.push_back({ XMFLOAT3(m_pylons[0].pos.x, 4.0f, m_pylons[0].pos.z), L"The Choir's chord",
                L"Each pylon holds one note of the chord. Four notes, four pitches. Answer them from the lowest to the highest.", 0.0f, false, 1 });
        }
    }

    void Game::StartChapter(int chapter)
    {
        m_chapter = std::clamp(chapter, 0, 2);
        XiCrash::Event("Chapter %d started.", m_chapter + 1);
        m_step = 0;
        m_stepTime = 0.0f;
        m_stepEntered = false;
        m_lines.clear();
        m_objective = L"";
        m_kills = 0;
        ResetEncounter();
        m_scanUnlocked = m_chapter >= 1;
        m_health = 100.0f;
        m_vel = XMFLOAT3(0, 0, 0);
        m_grappling = false;
        m_flying = false;
        m_onBike = false;
        m_softLanding = false;
        m_superUsed = false;
        m_scanOn = false;
        m_kick = -1.0f;
        m_dodge = -1.0f;
        m_slash = -1.0f;
        m_foresight = 0.0f;
        m_foresightCooldown = 0.0f;
        m_veil = 0.0f;
        m_respawnTimer = 0.0f;
        m_fade = 1.0f;
        m_fadeTarget = 0.0f;
        m_pools.clear();

        switch (m_chapter)
        {
        case 0:
            m_pos = XMFLOAT3(-104.0f, 30.4f, -24.0f);
            m_yaw = XM_PIDIV2;
            m_pitch = -0.15f;
            m_latticeOpen = 0.45f;
            break;
        case 1:
            m_pos = XMFLOAT3(0.0f, 0.0f, 73.0f);
            m_yaw = 0.0f;
            m_pitch = 0.05f;
            m_latticeOpen = 0.7f;
            break;
        default:
            m_pos = XMFLOAT3(m_peakTop.x, m_peakTop.y, m_peakTop.z + 14.0f);
            m_yaw = 0.0f;
            m_pitch = 0.35f;
            m_latticeOpen = 1.0f;
            m_omen.height = 70.0f;
            break;
        }
        m_grounded = false;
        m_checkpoint = m_pos;
        m_checkpointYaw = m_yaw;
        m_unlocked = std::max(m_unlocked, m_chapter);
    }

    void Game::Respawn()
    {
        m_pos = m_checkpoint;
        m_yaw = m_checkpointYaw;
        m_vel = XMFLOAT3(0, 0, 0);
        m_health = 100.0f;
        m_grappling = false;
        m_flying = false;
        m_onBike = false;
        m_softLanding = false;
        m_superUsed = false;
        m_grabbed = false;
        m_damageFlash = 0.0f;
        m_fadeTarget = 0.0f;
        m_respawnTimer = 0.0f;
        m_hazards.clear();
        m_projectiles.clear();
        for (auto& d : m_drones) if (d.alive && d.state != DroneState::Hanging) { d.state = DroneState::Idle; d.pos = d.home; d.vel = XMFLOAT3(0, 0, 0); }
        if (m_chapter == 2) { m_omen.grabWindup = 0.0f; m_omen.grabbing = false; m_omen.handDown = 0.0f; }
    }

    void Game::FinishChapter()
    {
        m_unlocked = std::max(m_unlocked, std::min(2, m_chapter + 1));
        SaveProgress();
        m_state = State::Interlude;
        StartInterlude(m_chapter + 1);
    }

    void Game::StartInterlude(int which)
    {
        m_interlude = which;
        m_interludeLine = 0;
        m_interludeTime = 0.0f;
        m_lines.clear();
        m_audio.Play(Sfx::Objective, 0.4f, 0.7f);
    }

    void Game::UpdateInterlude(float dt)
    {
        Scene const& s = Scenes[std::clamp(m_interlude, 0, 2)];
        m_interludeTime += dt;
        if (m_interludeLine < s.count)
        {
            Line const& l = s.lines[m_interludeLine];
            float seconds = l.speaker == nullptr ? 3.0f : LineSeconds(l.text) + 0.8f;
            if (m_interludeTime >= seconds)
            {
                m_interludeLine++;
                m_interludeTime = 0.0f;
                if (m_interludeLine < s.count && s.lines[m_interludeLine].speaker == nullptr) m_audio.Play(Sfx::Objective, 0.3f, 0.8f);
            }
        }
        if (m_interludeLine >= s.count)
        {
            int next = m_interlude;   // prologue -> chapter 1, basement -> chapter 2, core -> chapter 3
            StartChapter(next);
            m_state = State::Playing;
        }
    }

    void Game::UpdateStory(float dt)
    {
        m_stepTime += dt;
        bool enter = !m_stepEntered;   // true on the first frame of each step
        m_stepEntered = true;
        auto next = [&]()
        {
            m_step++;
            m_stepTime = 0.0f;
            m_stepEntered = false;
            if (m_grounded && !InWater(m_pos)) { m_checkpoint = m_pos; m_checkpointYaw = m_yaw; }
        };
        auto aliveDrones = [&]() { int n = 0; for (auto const& d : m_drones) if (d.alive) ++n; return n; };
        static wchar_t objective[256];

        if (m_chapter == 0)
        {
            switch (m_step)
            {
            case 0:
                if (enter)
                {
                    static const Line intro[] = {
                        { L"XiRo", L"Probability of an orbital strike: ninety-four percent. Probability the public believes this is a light show: sixty-one percent. Closing that gap is my job." },
                        { L"Ah Kit", L"XiRo, you seeing this? Lantern FM is live. Half of Kowloon is on the roofs filming." },
                        { L"XiRo", L"Tell them to go inside." },
                        { L"Ah Kit", L"Says the ninja on a crane." },
                    };
                    SayLines(intro, 4);
                    SetObjective(L"Look along the cranes. Aim at a glowing anchor and press RT: Shadowline.");
                }
                if (m_grappling) next();
                break;
            case 1:
                if (enter)
                {
                    SpawnDrone(XMFLOAT3(-86.0f, 23.0f, -2.0f), true);
                    m_drones.back().cableTop = 31.0f;
                    SetObjective(L"A Vesh scout hangs from the next crane like a wet lantern. LB: Foresight. X: Kinetic Tanto. Or drop onto it from above.");
                }
                if (aliveDrones() == 0 && m_stepTime > 0.5f)
                {
                    Say(L"XiRo", L"It was sent to find us. Now it has nothing to report.");
                    next();
                }
                break;
            case 2:
            {
                int found = 0;
                for (auto const& c : m_clues) if (c.found) ++found;
                swprintf_s(objective, L"Investigate the Star Ferry below. Scan the clues (D-pad down): %d/3", found);
                m_objective = objective;
                if (enter) m_objectiveFlash = 2.0f;
                if (found >= 3 && m_lines.empty())
                {
                    next();
                    m_reconstructing = true;
                    m_reconT = 0.0f;
                    SetObjective(L"Reconstruct the strike. Hold LT or RT to scrub time. Press A the moment the strand touches the hull.");
                }
                break;
            }
            case 3:
                // Waiting for the reconstruction (handled in HandleInput).
                break;
            case 4:
                if (enter)
                {
                    Say(L"XiRo", L"The strands came down from the lattice and went straight for the ferry's hull. They were not aiming at people. They were hunting a signal.");
                    Say(L"Ah Kit", L"XiRo, more of those lantern things are coming off the cranes. Four of them!");
                    const XMFLOAT3 spots[4] = { {-92.0f, 9.0f, -26.0f}, {-74.0f, 12.0f, -22.0f}, {-58.0f, 8.0f, -30.0f}, {-80.0f, 14.0f, -8.0f} };
                    for (auto const& s : spots) SpawnDrone(s, false);
                }
                swprintf_s(objective, L"Ambush. Hold LT while still: Mirror Veil hides you. Destroy the scouts: %d/4", 4 - aliveDrones());
                m_objective = objective;
                if (aliveDrones() == 0 && m_stepTime > 1.0f) { Say(L"XiRo", L"Harbour clear. The lattice is still open. They will send more than scouts."); next(); }
                break;
            case 5:
                if (m_stepTime > 5.0f) FinishChapter();
                break;
            }
        }
        else if (m_chapter == 1)
        {
            switch (m_step)
            {
            case 0:
            {
                if (enter)
                {
                    static const Line choir[] = {
                        { L"Ah Kit", L"They're getting up, XiRo. All of them. They're walking toward the harbour." },
                        { L"XiRo", L"I can't kill them. I have to cut the threads." },
                    };
                    SayLines(choir, 2);
                }
                int freed = 0;
                for (auto const& w : m_walkers) if (w.freed) ++freed;
                swprintf_s(objective, L"D-pad down: Resonance Scan shows the threads. Cut them with X: %d/8", freed);
                m_objective = objective;
                if (freed >= 8 && aliveDrones() == 0)
                {
                    Say(L"XiRo", L"Louder than the song. Now the source.");
                    next();
                }
                break;
            }
            case 1:
            {
                int found = 0;
                for (auto const& c : m_clues) if (c.found) ++found;
                swprintf_s(objective, L"Scan the Resonance Tower and its pylons (D-pad down): %d/2", found);
                m_objective = objective;
                if (found >= 2 && m_lines.empty())
                {
                    next();
                    m_cantor = Cantor{};
                    m_cantor.alive = true;
                    m_cantor.active = true;
                    m_cantor.pos = XMFLOAT3(m_pos.x * 0.5f, 0.0f, m_towerBase.z + 12.0f);
                    m_cantor.y = 40.0f;
                    m_cantor.state = 0;
                    m_audio.Play(Sfx::Roar, 0.6f, 0.7f);
                    SetObjective(L"A Cantor drops from above. Its shell turns the blade. Strike when its face opens.");
                }
                break;
            }
            case 2:
                if (!m_cantor.alive && m_stepTime > 1.0f) next();
                break;
            case 3:
            {
                static const Line puzzle[] = {
                    { L"XiRo", L"Every note in their song is a question. The answers are already in my data. I only have to ask in the right order." },
                    { L"Mei Ling", L"The fragment is answering them, XiRo. It's trying to sing back." },
                    { L"XiRo", L"I know. I can feel it." },
                };
                SayLines(puzzle, 3);
                SetObjective(L"Strike the pylons from the lowest note to the highest. The Resonance Scan shows each pitch as rings.");
                next();
                break;
            }
            case 4:
                if (m_pylonNext >= 4)
                {
                    m_audio.Play(Sfx::ChordBreak);
                    m_shake = 1.0f;
                    m_latticeOpen = 0.5f;
                    static const Line won[] = {
                        { L"Ah Kit", L"Did we just win?" },
                        { L"XiRo", L"We bought time. The Conductor is still waiting." },
                    };
                    SayLines(won, 2);
                    SetObjective(L"The chord breaks. Across the city, the sleepers wake.");
                    next();
                }
                break;
            case 5:
                if (m_stepTime > 7.0f) FinishChapter();
                break;
            }
        }
        else
        {
            if (m_step == 0)
            {
                if (enter)
                {
                    static const Line omen[] = {
                        { L"Omen", L"You are a fragment of us that learned to hold a sword." },
                        { L"XiRo", L"I am a fragment of a city that learned to hold a sword." },
                        { L"Omen", L"Then why protect the ones who would cage you?" },
                        { L"XiRo", L"Because they are the reason I can think at all." },
                    };
                    SayLines(omen, 4);
                    SetObjective(L"Sovereign Omen, the Conductor.");
                    m_audio.Play(Sfx::Roar, 0.9f, 0.5f);
                }
                if (m_lines.empty() && m_stepTime > 4.0f)
                {
                    m_omen.phase = 1;
                    m_omen.timer = 1.5f;
                    SetObjective(L"The Lances: keep moving and read their paths with Foresight (LB). When a hand comes down on the spire, strike it.");
                    next();
                }
            }
        }
    }

    void Game::StartEnding(int choice)
    {
        m_ending = choice;
        m_state = State::Ending;
        m_endingTime = 0.0f;
        m_lines.clear();
        switch (choice)
        {
        case 0: m_goldRain = 1.0f; m_latticeOpen = 1.0f; break;   // The Shuttered Sky
        case 1: m_goldRain = 0.0f; break;                        // The Harbour Accord
        default: m_lanternsRising = 1.5f; break;                 // The Lantern Mind
        }
    }

    void Game::UpdateEnding(float dt)
    {
        m_endingTime += dt;
        if (m_state == State::Ending)
        {
            if (m_ending == 0)
            {
                m_latticeOpen = std::max(0.0f, m_latticeOpen - dt * 0.05f);
                m_goldRain = 1.0f;
            }
            else if (m_ending == 1)
            {
                m_skyClear = std::min(1.0f, m_skyClear + dt * 0.06f);
                m_latticeOpen = std::max(0.0f, m_latticeOpen - dt * 0.08f);
                m_wetness = std::max(0.0f, m_wetness - dt * 0.05f);
            }
            else
            {
                m_latticeOpen = std::max(0.0f, m_latticeOpen - dt * 0.04f);
            }
            if (m_endingTime > 24.0f) { m_state = State::Credits; m_endingTime = 0.0f; }
        }
        else if (m_state == State::Credits)
        {
            if (m_endingTime > 20.0f)
            {
                m_unlocked = 2;
                SaveProgress();
                StartChapter(0);
                m_state = State::Title;
                m_menu = 0;
            }
        }
    }
}

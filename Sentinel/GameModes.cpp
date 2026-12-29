// XiRo: Sentinel - the three ways to play.
//
// Campaign   three short missions in Xi World at night
//            1 Night Watch     clear the drones over the plaza, hold the spire, a crusher arrives
//            2 Static Relays   destroy the three jammer relays in the streets, then an ambush
//            3 The Warden      hold the plaza, then bring down the Warden
// Waves      endless wave defense in the plaza; every tenth wave brings the Warden
// Range      sixty seconds of holographic targets in the plaza, for score
#include "pch.h"
#include "Game.h"

using namespace DirectX;

namespace
{
    XMFLOAT3 Add(XMFLOAT3 a, XMFLOAT3 b) { return XMFLOAT3(a.x + b.x, a.y + b.y, a.z + b.z); }
    XMFLOAT3 Sub(XMFLOAT3 a, XMFLOAT3 b) { return XMFLOAT3(a.x - b.x, a.y - b.y, a.z - b.z); }
    float LenXZ(XMFLOAT3 a) { return std::sqrt(a.x * a.x + a.z * a.z); }

    // Long enough for the voice to finish the line.
    float LineSeconds(const wchar_t* text) { return 2.2f + static_cast<float>(wcslen(text)) * 0.066f; }

    const Sentinel::Line Mission1[] = {
        { L"Control", L"Sentinel, this is Xi World Control. Something has hijacked the city's maintenance machines. We're calling it the Static." },
        { L"Control", L"Drones are swarming the central plaza. Clear them out before they reach the spire." },
        { L"XiRo", L"Understood. Sentinel on watch." },
    };
    const Sentinel::Line Mission2[] = {
        { L"Control", L"The Static is broadcasting from three jammer relays bolted onto street corners. While they stand, every machine in the district answers to it." },
        { L"Control", L"Find them and take them down. Expect company." },
        { L"XiRo", L"Three relays. I'll be quick." },
    };
    const Sentinel::Line Mission3[] = {
        { L"Control", L"Sentinel, the Static is pulling itself together into one body. A siege walker, four legs, heavy armour. It's heading for the plaza." },
        { L"Control", L"Its core has to vent between attacks. That's your opening." },
        { L"XiRo", L"Then I'll be waiting at the spire." },
    };
    const Sentinel::Line WavesBrief[] = {
        { L"Control", L"Wave defense. The machines keep coming, and each wave hits harder. Hold the plaza as long as you can." },
    };
    const Sentinel::Line RangeBrief[] = {
        { L"Control", L"Target range. Sixty seconds. Hit the holograms before they fade; quick hits in a row build a combo." },
    };
}

namespace Sentinel
{
    const wchar_t* Game::MissionName(int mission) const
    {
        switch (mission)
        {
        case 0: return L"Mission 1 · Night Watch";
        case 1: return L"Mission 2 · Static Relays";
        default: return L"Mission 3 · The Warden";
        }
    }

    const wchar_t* Game::ModeName() const
    {
        switch (m_playMode)
        {
        case Mode::Campaign: return MissionName(m_mission);
        case Mode::Waves: return L"Wave Defense";
        default: return L"Target Range";
        }
    }

    Line const* Game::BriefingLines(int& count) const
    {
        switch (m_playMode)
        {
        case Mode::Campaign:
            if (m_mission == 0) { count = static_cast<int>(std::size(Mission1)); return Mission1; }
            if (m_mission == 1) { count = static_cast<int>(std::size(Mission2)); return Mission2; }
            count = static_cast<int>(std::size(Mission3)); return Mission3;
        case Mode::Waves: count = static_cast<int>(std::size(WavesBrief)); return WavesBrief;
        default: count = static_cast<int>(std::size(RangeBrief)); return RangeBrief;
        }
    }

    void Game::Say(const wchar_t* speaker, const wchar_t* text, float seconds)
    {
        m_lines.push_back({ speaker, text, seconds > 0.0f ? seconds : LineSeconds(text) });
    }

    void Game::SetObjective(const wchar_t* text)
    {
        m_objective = text;
        m_objectiveFlash = 2.0f;
        m_audio.Play(Sfx::Objective, 0.6f);
    }

    // ------------------------------------------------------------------ save

    void Game::SaveProgress()
    {
        try
        {
            auto values = winrt::Windows::Storage::ApplicationData::Current().LocalSettings().Values();
            values.Insert(L"unlocked", winrt::box_value(static_cast<int32_t>(m_unlocked)));
            values.Insert(L"bestwave", winrt::box_value(static_cast<int32_t>(m_bestWave)));
            values.Insert(L"bestrange", winrt::box_value(static_cast<int32_t>(m_bestRange)));
            values.Insert(L"quality", winrt::box_value(static_cast<int32_t>(m_quality)));
            values.Insert(L"output", winrt::box_value(static_cast<int32_t>(m_outputRes)));
            values.Insert(L"depth", winrt::box_value(m_eyeSeparation));
            values.Insert(L"subs", winrt::box_value(static_cast<int32_t>(m_subtitles)));
            values.Insert(L"look", winrt::box_value(m_lookSpeed));
            values.Insert(L"invert", winrt::box_value(m_invertY));
            values.Insert(L"assist", winrt::box_value(m_aimAssist));
            values.Insert(L"flashes", winrt::box_value(m_reduceFlashes));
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
            auto getInt = [&](const wchar_t* key, int lo, int hi, int& out)
            {
                if (values.HasKey(key)) out = std::clamp(winrt::unbox_value<int32_t>(values.Lookup(key)), lo, hi);
            };
            auto getBool = [&](const wchar_t* key, bool& out)
            {
                if (values.HasKey(key)) out = winrt::unbox_value<bool>(values.Lookup(key));
            };
            getInt(L"unlocked", 0, 3, m_unlocked);
            getInt(L"bestwave", 0, 9999, m_bestWave);
            getInt(L"bestrange", 0, 99999999, m_bestRange);
            // Full screen unless a 3D screen (3D glasses or a 3D TV) was set up in Settings.
            getInt(L"screen", 0, 3, m_screenSetup);
            m_mode = m_screenSetup == 0 ? StereoMode::Mono : (m_screenSetup == 3 ? StereoMode::TopBottom : StereoMode::SideBySide);
            if (values.HasKey(L"depth")) m_eyeSeparation = std::clamp(winrt::unbox_value<float>(values.Lookup(L"depth")), 0.0f, 0.2f);
            getInt(L"subs", 0, 2, m_subtitles);
            m_subtitleLarge = m_subtitles == 2;
            if (values.HasKey(L"look")) m_lookSpeed = std::clamp(winrt::unbox_value<float>(values.Lookup(L"look")), 0.5f, 2.0f);
            getBool(L"invert", m_invertY);
            getBool(L"assist", m_aimAssist);
            getBool(L"flashes", m_reduceFlashes);
            getBool(L"hud", m_showHud);
            getBool(L"voicereplies", m_voiceReplies);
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

    // ------------------------------------------------------------------ starting and ending

    void Game::ResetEncounter()
    {
        m_enemies.clear();
        m_bolts.clear();
        m_tracers.clear();
        m_stars.clear();
        m_pickups.clear();
        m_relays.clear();
        m_targets.clear();
        m_particles.clear();
        m_debris.clear();
        m_hasMarker = false;
    }

    void Game::StartMode(Mode mode, int mission)
    {
        m_playMode = mode;
        m_mission = std::clamp(mission, 0, 2);
        XiCrash::EventW(L"Started %s.", ModeName());
        ResetEncounter();
        m_lines.clear();
        m_step = 0;
        m_stepTime = 0.0f;
        m_stepEntered = false;
        m_objective = L"";
        m_kills = 0;
        m_score = 0;
        m_wave = 0;
        m_waveBreak = 0.0f;
        m_waveToSpawn = 0;
        m_spawnTimer = 0.0f;
        m_rangeTime = 60.0f;
        m_targetTimer = 1.5f;
        m_combo = 0;
        m_comboTime = 0.0f;
        m_shotsFired = m_shotsHit = 0;
        m_newBest = false;

        // XiRo, fully armed, at the south side of the plaza looking at the spire.
        m_pos = XMFLOAT3(0.0f, 0.0f, 22.0f);
        m_vel = XMFLOAT3(0, 0, 0);
        m_yaw = 0.0f;
        m_pitch = 0.05f;
        m_health = 100.0f;
        m_hurtTime = 10.0f;
        m_damageFlash = 0.0f;
        m_flying = m_onBike = m_softLanding = m_superUsed = false;
        m_dodge = -1.0f;
        m_slash = -1.0f;
        m_respawnTimer = 0.0f;
        m_weapon = mode == Mode::Range ? Weapon::Blaster : Weapon::Rifle;
        m_clip = ClipSize;
        m_cells = 144;
        m_heat = 0.0f;
        m_overheated = false;
        m_reload = -1.0f;
        m_starCount = MaxStars;
        m_visor = 0.0f;
        m_visorCooldown = 0.0f;
        m_grounded = false;
        m_checkpoint = m_pos;
        m_checkpointYaw = m_yaw;
        m_wetness = mode == Mode::Range ? 0.35f : 0.75f;

        // The briefing: spoken, with the card on screen; A starts.
        int count = 0;
        Line const* lines = BriefingLines(count);
        for (int i = 0; i < count; ++i) Say(lines[i].speaker, lines[i].text);
        m_state = State::Briefing;
        m_fade = 0.6f;
        m_fadeTarget = 0.0f;
    }

    void Game::BeginPlay()
    {
        m_lines.clear();
        m_state = State::Playing;
        m_fade = 1.0f;
        m_fadeTarget = 0.0f;
        m_step = 0;
        m_stepTime = 0.0f;
        m_stepEntered = false;
        if (m_playMode == Mode::Campaign && m_mission == 1)
        {
            for (auto const& p : m_relaySpots) { Relay r; r.pos = p; m_relays.push_back(r); }
        }
        if (m_playMode == Mode::Waves) { m_waveBreak = 2.5f; SetObjective(L"Hold the plaza. The first wave is coming."); }
        if (m_playMode == Mode::Range) SetObjective(L"Hit the holographic targets before they fade.");
    }

    void Game::FinishMode(bool success, const wchar_t* title, const wchar_t* detail)
    {
        m_resultSuccess = success;
        m_resultTitle = title;
        m_resultDetail = detail ? detail : L"";
        m_resultTime = 0.0f;
        m_state = State::Result;
        m_voiceFire = false;
        LeaveMoves();
        if (m_playMode == Mode::Campaign && success) m_unlocked = std::max(m_unlocked, std::min(3, m_mission + 1));
        if (m_playMode == Mode::Waves && m_wave - 1 > m_bestWave) { m_bestWave = m_wave - 1; m_newBest = true; }
        if (m_playMode == Mode::Range && m_score > m_bestRange) { m_bestRange = m_score; m_newBest = true; }
        SaveProgress();
        m_audio.Play(success ? Sfx::Objective : Sfx::Hurt, 0.8f, success ? 1.0f : 0.6f);
        XiCrash::EventW(L"%s: %s.", ModeName(), title);
    }

    void Game::Respawn()
    {
        if (m_playMode == Mode::Waves)
        {
            wchar_t detail[160];
            swprintf_s(detail, L"You held the plaza through %d %s. Score %d.", std::max(0, m_wave - 1), m_wave - 1 == 1 ? L"wave" : L"waves", m_score);
            FinishMode(false, L"Signal lost", detail);
            return;
        }
        m_pos = m_checkpoint;
        m_yaw = m_checkpointYaw;
        m_vel = XMFLOAT3(0, 0, 0);
        m_health = 100.0f;
        m_flying = m_onBike = m_softLanding = m_superUsed = false;
        m_damageFlash = 0.0f;
        m_fadeTarget = 0.0f;
        m_respawnTimer = 0.0f;
        m_bolts.clear();
        m_clip = ClipSize;
        m_cells = std::max(m_cells, 72);
        // The machines fall back a little so XiRo isn't shot on arrival.
        for (auto& e : m_enemies)
        {
            if (!e.alive || e.kind == EnemyKind::Warden) continue;
            XMFLOAT3 d = Sub(e.pos, m_pos);
            if (LenXZ(d) < 18.0f && LenXZ(d) > 0.1f)
            {
                float k = 18.0f / LenXZ(d);
                XMFLOAT3 to(m_pos.x + d.x * k, e.pos.y, m_pos.z + d.z * k);
                e.pos = to;
            }
            e.state = EnemyState::Move;
            e.timer = Rand(2.0f, 3.5f);
            e.charge = 0.0f;
        }
    }

    // ------------------------------------------------------------------ spawning

    void Game::SpawnFromEdge(EnemyKind kind)
    {
        if (m_spawns.empty()) return;
        // The street mouth farthest from where XiRo is looking, among a few picks.
        XMFLOAT3 best = m_spawns[0];
        float bestScore = -1e9f;
        for (int k = 0; k < 3; ++k)
        {
            XMFLOAT3 s = m_spawns[static_cast<size_t>(Rand() * (m_spawns.size() - 0.001f))];
            XMFLOAT3 d = Sub(s, m_camPos);
            float l = LenXZ(d);
            float facing = (d.x * m_camFwd.x + d.z * m_camFwd.z) / std::max(1.0f, l);
            float score = -facing + Rand(0.0f, 0.5f);
            if (score > bestScore) { bestScore = score; best = s; }
        }
        XMFLOAT3 at = Add(best, XMFLOAT3(Rand(-2.5f, 2.5f), 0.0f, Rand(-2.5f, 2.5f)));
        if (kind == EnemyKind::Drone) at.y += Rand(12.0f, 20.0f);
        SpawnEnemy(kind, at);
    }

    void Game::SpawnTarget()
    {
        Target t;
        // In front of XiRo, 10 to 34 m out, in the plaza.
        float yaw = m_yaw + Rand(-0.9f, 0.9f);
        float dist = Rand(10.0f, 34.0f);
        XMFLOAT3 at(m_pos.x + std::sin(yaw) * dist, 0.0f, m_pos.z - std::cos(yaw) * dist);
        at.x = std::clamp(at.x, -32.0f, 32.0f);
        at.z = std::clamp(at.z, -32.0f, 32.0f);
        if (LenXZ(at) < 4.0f) at.x += 6.0f;   // not inside the spire
        at.y = SupportHeight(Add(at, XMFLOAT3(0, 5.0f, 0)), 0.3f);
        t.pos = at;
        t.from = at;
        t.life = Rand(2.4f, 3.4f) - std::min(1.0f, (60.0f - m_rangeTime) / 60.0f) * 0.8f;
        t.points = dist > 24.0f ? 150 : 100;
        if (Rand() < 0.35f)
        {
            float side = Rand() < 0.5f ? -1.0f : 1.0f;
            t.to = Add(at, XMFLOAT3(std::cos(yaw) * 6.0f * side, 0.0f, std::sin(yaw) * 6.0f * side));
            t.speed = Rand(1.8f, 3.0f);
            t.points += 50;
        }
        // Some float up high.
        if (Rand() < 0.2f) { t.pos.y += 4.0f; t.from.y += 4.0f; t.to.y += 4.0f; t.points += 50; }
        m_targets.push_back(t);
    }

    // ------------------------------------------------------------------ per frame

    void Game::UpdateMode(float dt)
    {
        switch (m_playMode)
        {
        case Mode::Campaign: UpdateCampaign(dt); break;
        case Mode::Waves: UpdateWaves(dt); break;
        default: UpdateRange(dt); break;
        }
    }

    void Game::StartWave(int wave)
    {
        m_wave = wave;
        m_waveToSpawn = 4 + 2 * wave;
        if (wave % 10 == 0) m_waveToSpawn = 4 + wave / 2;
        m_spawnTimer = 0.5f;
        static wchar_t banner[64];
        swprintf_s(banner, L"Wave %d. Hold the plaza.", wave);
        SetObjective(banner);
        if (wave % 10 == 0)
        {
            SpawnEnemy(EnemyKind::Warden, XMFLOAT3(0.0f, 0.0f, -62.0f));
            Say(L"Control", L"The Warden is coming in from the north. Wait for its core to vent.", 0.0f);
        }
        else if (wave == 1) Say(L"Control", L"Here they come.", 0.0f);
        m_audio.Play(Sfx::Charge, 0.6f, 1.0f);
    }

    void Game::UpdateWaves(float dt)
    {
        if (m_waveBreak > 0.0f)
        {
            m_waveBreak -= dt;
            if (m_waveBreak <= 0.0f) StartWave(m_wave + 1);
            return;
        }
        // Trickle the wave in, a few at a time.
        int cap = std::min(14, 6 + m_wave / 2);
        m_spawnTimer -= dt;
        if (m_waveToSpawn > 0 && m_spawnTimer <= 0.0f && AliveEnemies() < cap)
        {
            int left = m_waveToSpawn--;
            EnemyKind kind = EnemyKind::Drone;
            float r = Rand();
            if (m_wave >= 4 && (left % 7 == 0)) kind = EnemyKind::Crusher;
            else if (m_wave >= 2 && r < 0.3f + 0.02f * m_wave) kind = EnemyKind::Sentry;
            SpawnFromEdge(kind);
            m_spawnTimer = std::max(0.5f, 1.4f - 0.05f * m_wave);
        }
        if (m_waveToSpawn <= 0 && AliveEnemies() == 0)
        {
            // Wave cleared: a breather, some repair and cells.
            m_score += 500 * m_wave;
            m_waveBreak = 7.0f;
            m_health = std::min(100.0f, m_health + 40.0f);
            m_cells = std::min(MaxCells, m_cells + 72);
            m_starCount = MaxStars;
            wchar_t msg[80];
            swprintf_s(msg, L"Wave %d clear.", m_wave);
            Reply(msg);
            static wchar_t objective[80];
            swprintf_s(objective, L"Wave %d clear. Repairs and cells topped up. Next wave soon.", m_wave);
            SetObjective(objective);
        }
    }

    void Game::UpdateRange(float dt)
    {
        m_rangeTime -= dt;
        m_targetTimer -= dt;
        if (m_rangeTime > 0.0f && m_targetTimer <= 0.0f)
        {
            SpawnTarget();
            if (Rand() < 0.25f) SpawnTarget();
            m_targetTimer = Rand(0.65f, 1.1f);
        }
        if (m_rangeTime <= 0.0f)
        {
            m_rangeTime = 0.0f;
            wchar_t detail[200];
            int acc = m_shotsFired > 0 ? m_shotsHit * 100 / m_shotsFired : 0;
            swprintf_s(detail, L"Score %d · accuracy %d%% · best %d", m_score, acc, std::max(m_bestRange, m_score));
            FinishMode(true, L"Time", detail);
        }
    }

    void Game::UpdateCampaign(float dt)
    {
        m_stepTime += dt;
        bool enter = !m_stepEntered;
        m_stepEntered = true;
        auto next = [&]() { ++m_step; m_stepTime = 0.0f; m_stepEntered = false; };
        auto spawnSome = [&](int drones, int sentries, int crushers)
        {
            for (int i = 0; i < drones; ++i) SpawnFromEdge(EnemyKind::Drone);
            for (int i = 0; i < sentries; ++i) SpawnFromEdge(EnemyKind::Sentry);
            for (int i = 0; i < crushers; ++i) SpawnFromEdge(EnemyKind::Crusher);
        };

        if (m_mission == 0)
        {
            switch (m_step)
            {
            case 0:
                if (enter) { SetObjective(L"Clear the drones over the plaza."); spawnSome(4, 0, 0); }
                if (AliveEnemies() == 0 && m_stepTime > 2.0f) next();
                break;
            case 1:
                if (enter) { Say(L"Control", L"More incoming, and they've brought sentries."); SetObjective(L"Take down the second group: drones and sentry walkers."); spawnSome(4, 2, 0); }
                if (AliveEnemies() == 0 && m_stepTime > 2.0f) next();
                break;
            case 2:
                if (enter)
                {
                    Say(L"Control", L"The spire's beacon is dark. Get to it and switch it back on.");
                    SetObjective(L"Reach the beacon at the foot of the Sentinel spire.");
                    m_marker = XMFLOAT3(m_spire.x, 1.0f, m_spire.z + 4.5f);
                    m_hasMarker = true;
                }
                if (LenXZ(Sub(m_pos, m_marker)) < 3.0f) { m_hasMarker = false; next(); }
                break;
            case 3:
                if (enter)
                {
                    m_checkpoint = m_pos; m_checkpointYaw = m_yaw;
                    Say(L"XiRo", L"Beacon's on. Everything with the Static in it will come for the light now.");
                    SetObjective(L"Hold the plaza until the beacon is fully charged.");
                    m_spawnTimer = 2.0f;
                }
                m_spawnTimer -= dt;
                if (m_spawnTimer <= 0.0f && AliveEnemies() < 6 && m_stepTime < 40.0f)
                {
                    SpawnFromEdge(Rand() < 0.65f ? EnemyKind::Drone : EnemyKind::Sentry);
                    m_spawnTimer = Rand(2.0f, 3.5f);
                }
                if (m_stepTime >= 45.0f) next();
                break;
            case 4:
                if (enter)
                {
                    Say(L"Control", L"Something heavy is coming up the east street. A crusher.");
                    SetObjective(L"Bring down the crusher. Aim for its head.");
                    SpawnEnemy(EnemyKind::Crusher, XMFLOAT3(56.0f, 0.0f, 7.0f));
                }
                if (AliveEnemies() == 0 && m_stepTime > 2.0f) next();
                break;
            default:
                if (enter) Say(L"Control", L"Plaza's clear. Nice work, Sentinel.");
                if (m_stepTime > 3.0f) FinishMode(true, L"Mission complete", L"Night Watch · the plaza is safe, and the beacon is lit.");
                break;
            }
            return;
        }

        if (m_mission == 1)
        {
            int alive = 0;
            int nearest = -1;
            float nearestDist = 1e9f;
            for (int i = 0; i < static_cast<int>(m_relays.size()); ++i)
            {
                if (!m_relays[i].alive) continue;
                ++alive;
                float d = LenXZ(Sub(m_relays[i].pos, m_pos));
                if (d < nearestDist) { nearestDist = d; nearest = i; }
            }
            switch (m_step)
            {
            case 0:
                if (enter) { SetObjective(L"Destroy the three jammer relays. Follow the marker."); m_spawnTimer = 0.0f; }
                if (nearest >= 0)
                {
                    m_marker = Add(m_relays[nearest].pos, XMFLOAT3(0, 5.5f, 0));
                    m_hasMarker = true;
                    // Each relay calls its guards when XiRo comes within 45 m.
                    m_spawnTimer -= dt;
                    if (nearestDist < 45.0f && m_spawnTimer <= 0.0f && AliveEnemies() < 5)
                    {
                        XMFLOAT3 at = m_relays[nearest].pos;
                        SpawnEnemy(EnemyKind::Sentry, Add(at, XMFLOAT3(Rand(-6, 6), 0.0f, Rand(-6, 6))));
                        SpawnEnemy(EnemyKind::Drone, Add(at, XMFLOAT3(Rand(-6, 6), 12.0f, Rand(-6, 6))));
                        m_spawnTimer = 9.0f;
                    }
                }
                // Lines as each relay falls (m_waveToSpawn holds the count from the last frame here).
                if (enter) m_waveToSpawn = alive;
                if (alive < m_waveToSpawn)
                {
                    m_waveToSpawn = alive;
                    if (alive == 2) Say(L"Control", L"One relay down. Two to go.");
                    if (alive == 1) Say(L"Control", L"Last relay. The Static is getting loud.");
                    m_checkpoint = m_pos; m_checkpointYaw = m_yaw;
                }
                if (alive == 0) { m_hasMarker = false; next(); }
                break;
            case 1:
                if (enter)
                {
                    Say(L"XiRo", L"All three relays are down.");
                    Say(L"Control", L"Get back to the plaza. We're seeing heavy movement.");
                    SetObjective(L"Return to the plaza.");
                    m_marker = XMFLOAT3(m_spire.x, 3.0f, m_spire.z + 6.0f);
                    m_hasMarker = true;
                }
                if (LenXZ(Sub(m_pos, m_spire)) < 26.0f) { m_hasMarker = false; next(); }
                break;
            case 2:
                if (enter)
                {
                    m_checkpoint = m_pos; m_checkpointYaw = m_yaw;
                    Say(L"Control", L"Ambush! Two crushers, east and west.");
                    SetObjective(L"Survive the ambush.");
                    SpawnEnemy(EnemyKind::Crusher, XMFLOAT3(56.0f, 0.0f, -7.0f));
                    SpawnEnemy(EnemyKind::Crusher, XMFLOAT3(-56.0f, 0.0f, 7.0f));
                    spawnSome(3, 0, 0);
                }
                if (AliveEnemies() == 0 && m_stepTime > 2.0f) next();
                break;
            default:
                if (enter) Say(L"Control", L"District's quiet. For now.");
                if (m_stepTime > 3.0f) FinishMode(true, L"Mission complete", L"Static Relays · the jammers are down and the district is ours again.");
                break;
            }
            return;
        }

        // Mission 3: the Warden.
        switch (m_step)
        {
        case 0:
            if (enter) { SetObjective(L"Hold the plaza."); spawnSome(3, 2, 0); }
            if (AliveEnemies() == 0 && m_stepTime > 2.0f) next();
            break;
        case 1:
            if (enter)
            {
                m_checkpoint = m_pos; m_checkpointYaw = m_yaw;
                Say(L"Control", L"It's here. North street.");
                Say(L"Warden", L"Sentinel. The city belongs to the Static now. Stand aside.");
                Say(L"XiRo", L"No.");
                SetObjective(L"Destroy the Warden. Shoot its core while it vents.");
                SpawnEnemy(EnemyKind::Warden, XMFLOAT3(0.0f, 0.0f, -62.0f));
            }
            if (m_stepTime > 3.0f)
            {
                bool boss = false;
                for (auto const& e : m_enemies) if (e.alive && e.kind == EnemyKind::Warden) boss = true;
                if (!boss) next();
            }
            break;
        case 2:
            if (enter)
            {
                for (auto& e : m_enemies) if (e.alive) { e.hp = 0.0f; }
                for (int i = static_cast<int>(m_enemies.size()) - 1; i >= 0; --i) if (m_enemies[i].alive) KillEnemy(i);
                Say(L"Warden", L"Signal... lost.");
                Say(L"Control", L"The Static's gone quiet across the whole grid. Xi World is yours again, Sentinel.");
                Say(L"XiRo", L"It always was. I just keep watch.");
            }
            if (m_stepTime > 9.0f) FinishMode(true, L"City secure", L"The Warden · the Static is silenced. Xi World sleeps safe tonight.");
            break;
        default:
            break;
        }
    }
}

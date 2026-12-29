// XiWorld - XiRo talks back and carries out tasks by voice.
//  * Every command gets a short spoken answer (Windows speech synthesis, on the console),
//    shown on screen too, and XiRo glows while it talks.
//  * Task commands make XiRo do several steps by itself: walk somewhere, fetch a fruit from the
//    store, hit every target, tag an animal or chop a tree.
//    "Stop" or "cancel" ends a task; moving the left stick takes control back.
#include "pch.h"
#include "Renderer.h"

using namespace DirectX;
using namespace winrt;

namespace
{
    float Wrap(float a)
    {
        while (a > XM_PI) a -= XM_2PI;
        while (a < -XM_PI) a += XM_2PI;
        return a;
    }

    const XMFLOAT3 StartPoint(0.0f, 0.0f, 8.0f);
    const XMFLOAT3 RangePoint(0.0f, 0.0f, 24.0f);      // in throwing distance of the boards and animals

}

namespace XiWorld
{
    void Renderer::Say(std::wstring const& text)
    {
        if (m_voiceMuted) return;   // XiRo's spoken replies are off
        m_xiroVoice.Say(text);
    }

    // XiRo's answer to each command. Handlers may replace it (for example when there is nothing to pick up).
    const wchar_t* Renderer::ReplyFor(VoiceCommand command) const
    {
        switch (command)
        {
        case VoiceCommand::Jump:          return L"Up we go!";
        case VoiceCommand::Crouch:        return L"Getting low.";
        case VoiceCommand::Stand:         return L"Standing tall.";
        case VoiceCommand::SwingLeft:     return L"Left swing!";
        case VoiceCommand::SwingRight:    return m_swordEquipped ? L"Hyah!" : L"Right swing!";
        case VoiceCommand::KickLeft:      return L"Left kick!";
        case VoiceCommand::KickRight:     return L"Kick!";
        case VoiceCommand::SwordOn:       return L"Sword ready.";
        case VoiceCommand::SwordOff:      return L"Sword away.";
        case VoiceCommand::PickUp:        return L"Got it.";
        case VoiceCommand::Drop:          return L"Letting go.";
        case VoiceCommand::Throw:         return L"Here it goes!";
        case VoiceCommand::Fetch:         return L"I'll get it.";
        case VoiceCommand::WalkForward:   return L"Heading out.";
        case VoiceCommand::Stop:          return L"Holding still.";
        case VoiceCommand::TurnLeft:      return L"Turning left.";
        case VoiceCommand::TurnRight:     return L"Turning right.";
        case VoiceCommand::FirstPerson:   return L"Seeing through my eyes.";
        case VoiceCommand::ThirdPerson:   return L"Camera behind me.";
        case VoiceCommand::Mono:          return L"Flat view for the stream.";
        case VoiceCommand::Stereo:        return L"Three D on.";
        case VoiceCommand::HidePanel:     return L"Panel hidden.";
        case VoiceCommand::ShowPanel:     return L"Panel's back.";
        case VoiceCommand::Dance:         return L"Watch these moves!";
        case VoiceCommand::Reset:         return L"Back to the beginning.";
        case VoiceCommand::ThrowStar:     return L"Ninja star!";
        case VoiceCommand::Undo:          return L"Undone.";
        case VoiceCommand::DeletePart:    return L"Removed.";
        case VoiceCommand::OpenTheater:   return L"Lights down. Enjoy the show.";
        case VoiceCommand::PauseVideo:    return L"Paused.";
        case VoiceCommand::PlayVideo:     return L"Rolling.";
        case VoiceCommand::NextVideo:     return L"Next one.";
        case VoiceCommand::PreviousVideo: return L"The one before.";
        case VoiceCommand::ImmersiveView: return L"All around us.";
        case VoiceCommand::ScreenView:    return L"On the big screen.";
        case VoiceCommand::NextFormat:    return L"Trying another format.";
        case VoiceCommand::CloseTheater:  return L"Theater closed.";
        case VoiceCommand::OpenGamebar:   return L"Here's the Gamebar.";
        case VoiceCommand::CloseGamebar:  return L"Gamebar closed.";
        case VoiceCommand::OpenControls:  return L"Here are the controls.";
        case VoiceCommand::CloseControls: return L"Controls closed.";
        case VoiceCommand::CancelTask:    return L"Okay, cancelled.";
        case VoiceCommand::Help:          return L"I can go to the store, get you a fruit, hit the targets, tag the deer, "
                                                 L"chop a tree, build the city in Xi World, go to the ferry, the vault or any quest spot, or open the theater or the Gamebar. Say stop to cancel.";
        case VoiceCommand::Hello:         return L"Hi! XiRo here, ready when you are.";
        case VoiceCommand::ThankYou:      return L"Any time.";
        default:                          return L"";
        }
    }

    // ------------------------------------------------------------------ starting tasks
    void Renderer::CancelTask()
    {
        m_task = XiRoTask{};
    }

    void Renderer::BeginGameTask(TaskKind kind, const wchar_t* what)
    {
        DismountBike();
        SetFlying(false);
        if (m_gamebar) CloseGamebar();
        m_autoWalk = false;
        m_fetchTarget = -1;
        m_danceTime = -1.0f;
        m_task = XiRoTask{};
        m_task.kind = kind;
        m_task.what = what;
        m_task.home = m_playerPos;
    }

    void Renderer::SetTaskGoal(XMFLOAT3 goal, float stopDist)
    {
        m_task.goal = goal;
        m_task.stopDist = stopDist;
        m_task.lastDist = 1e9f;
        m_task.stuck = 0.0f;
    }

    int Renderer::FindNearest(ObjectKind kind, const wchar_t* labelPrefix) const
    {
        int best = -1;
        float bestD = 1e9f;
        size_t n = labelPrefix ? wcslen(labelPrefix) : 0;
        for (int i = 0; i < static_cast<int>(m_objects.size()); ++i)
        {
            auto const& o = m_objects[i];
            if (o.kind != kind || o.held || o.respawn > 0.0f) continue;
            if (kind == ObjectKind::Tree && o.tipAngle != 0.0f) continue;
            if (n && wcsncmp(o.label, labelPrefix, n) != 0) continue;
            float dx = o.position.x + o.offset.x - m_playerPos.x, dz = o.position.z + o.offset.z - m_playerPos.z;
            float d = dx * dx + dz * dz;
            if (d < bestD) { bestD = d; best = i; }
        }
        return best;
    }

    // 1.41.4: "go to the ferry", "go to the vault" and the rest. The places are the quest spots in Quests.cpp
    // and QuestsAdvanced.cpp (kept in step with them here); the hidden ones (emblems, later clues, the X)
    // are left out so the hunts stay hunts. Objects go to the nearest one.
    void Renderer::GoToPlace(std::wstring const& heard)
    {
        std::wstring h = heard;
        for (auto& c : h) c = static_cast<wchar_t>(towlower(c));
        auto has = [&](const wchar_t* w) { return h.find(w) != std::wstring::npos; };
        struct Place { const wchar_t* key; XMFLOAT3 pos; float stop; const wchar_t* what; const wchar_t* saying; };
        static const Place Places[] = {
            { L"riddle",   { -3.5f, 0.0f, 5.0f },   1.2f, L"the riddle post",   L"Walking to the riddle post." },
            { L"post",     { -3.5f, 0.0f, 5.0f },   1.2f, L"the riddle post",   L"Walking to the riddle post." },
            { L"ferry",    { -40.0f, 0.0f, 6.0f },  5.0f, L"the Star Ferry",    L"Heading to the Star Ferry." },
            { L"pylon",    { 38.0f, 0.0f, 12.0f },  2.0f, L"the pylon",         L"Going to the Resonance Pylon." },
            { L"peak",     { 0.0f, 0.0f, -46.0f },  4.0f, L"the Peak",          L"Climbing up to the Peak." },
            { L"lantern",  { 0.0f, 0.0f, -46.0f },  4.0f, L"the Peak",          L"Going to the lantern on the Peak." },
            { L"wreck",    { 33.0f, 0.0f, -40.0f }, 3.5f, L"the wreck",         L"Heading to the Kai Tak wreck." },
            { L"package",  { 0.0f, 0.0f, 54.0f },   1.2f, L"the package",       L"Going to the courier package." },
            { L"pad",      { 0.0f, 0.0f, -56.0f },  2.0f, L"the drop pad",      L"Going to the drop pad." },
            { L"gauntlet", { 25.0f, 0.0f, 47.0f },  1.5f, L"the arena",         L"Going to the Guardian Gauntlet." },
            { L"arena",    { 25.0f, 0.0f, 47.0f },  1.5f, L"the arena",         L"Going to the Guardian Gauntlet." },
            { L"guardian", { 28.0f, 0.0f, 28.0f },  1.2f, L"the guardian bay",  L"Going to the guardian bay." },
            { L"quiz",     { 3.5f, 0.0f, 11.5f },   1.2f, L"the quiz kiosk",    L"Walking to the quiz kiosk." },
            { L"kiosk",    { 3.5f, 0.0f, 11.5f },   1.2f, L"the quiz kiosk",    L"Walking to the quiz kiosk." },
            { L"lake",     { -27.5f, 0.0f, 36.0f }, 1.4f, L"the lake",          L"Going down to the fishing dock." },
            { L"dock",     { -27.5f, 0.0f, 36.0f }, 1.4f, L"the lake",          L"Going down to the fishing dock." },
            { L"vault",    { -24.0f, 0.0f, -40.0f }, 1.5f, L"the vault",        L"Heading to the Sealed Vault." },
            { L"clue",     { -3.5f, 0.0f, 11.5f },  1.2f, L"the first clue",    L"Going to the first Treasure Trail clue." },
            { L"treasure", { -3.5f, 0.0f, 11.5f },  1.2f, L"the first clue",    L"Going to the first Treasure Trail clue." },
        };
        for (auto const& p : Places)
            if (has(p.key))
            {
                BeginGameTask(TaskKind::GoTo, p.what);
                SetTaskGoal(p.pos, p.stop);
                m_pendingReply = p.saying;
                return;
            }
        auto nearest = [&](ObjectKind kind, const wchar_t* what, const wchar_t* saying, const wchar_t* missing)
        {
            int i = FindNearest(kind, nullptr);
            if (i < 0) { m_pendingReply = missing; return; }
            auto const& o = m_objects[i];
            BeginGameTask(TaskKind::GoTo, what);
            SetTaskGoal(XMFLOAT3(o.position.x + o.offset.x, 0.0f, o.position.z + o.offset.z), std::min(o.radius, 4.0f) + 1.0f);
            m_pendingReply = saying;
        };
        if (has(L"crate") || has(L"box"))
            nearest(ObjectKind::Crate, L"the crates", L"Going over to the crates.", L"I don't see any crates.");
        else if (has(L"avatar") || has(L"queue") || has(L"player"))
            nearest(ObjectKind::Avatar, L"the queue", L"Walking over to the avatars in the queue.", L"Nobody is in the queue right now.");
        else if (has(L"city") || has(L"building"))
            nearest(ObjectKind::City, L"the city", L"Going to the city.", L"You haven't built anything in the city yet.");
        else if (has(L"bike"))
        {
            BeginGameTask(TaskKind::GoTo, L"the bike");
            SetTaskGoal(XMFLOAT3(m_bike.pos.x, 0.0f, m_bike.pos.z), 1.2f);
            m_pendingReply = L"Walking over to the bike.";
        }
        else m_pendingReply = L"I'm not sure where that is.";
    }

    void Renderer::HandleTaskVoice(VoiceCommand command)
    {
        auto place = [&](XMFLOAT3 goal, float stop, const wchar_t* what, const wchar_t* saying)
        {
            BeginGameTask(TaskKind::GoTo, what);
            SetTaskGoal(goal, stop);
            m_pendingReply = saying;
        };
        auto objectPlace = [&](ObjectKind kind, float stopExtra, const wchar_t* what, const wchar_t* saying, const wchar_t* missing)
        {
            int i = FindNearest(kind, nullptr);
            if (i < 0) { m_pendingReply = missing; return; }
            auto const& o = m_objects[i];
            place(XMFLOAT3(o.position.x + o.offset.x, 0.0f, o.position.z + o.offset.z), std::min(o.radius, 4.0f) + stopExtra, what, saying);
        };
        auto animal = [&](const wchar_t* prefix, const wchar_t* name, const wchar_t* saying)
        {
            if (FindNearest(ObjectKind::Animal, prefix) < 0) { m_pendingReply = std::wstring(L"I don't see a ") + name + L" right now."; return; }
            BeginGameTask(TaskKind::TagAnimal, name);
            m_task.animal = prefix;
            m_pendingReply = saying;
        };

        switch (command)
        {
        case VoiceCommand::CancelTask:
            if (TaskActive()) { CancelTask(); m_pendingReply = L"Okay, I stopped."; }
            else m_pendingReply = L"I wasn't doing anything.";
            break;

        case VoiceCommand::GoStore:
            objectPlace(ObjectKind::Store, 1.0f, L"the store", L"Walking to the fruit store.", L"I can't find the store.");
            break;
        case VoiceCommand::GoRange:
            place(RangePoint, 1.0f, L"the range", L"Heading to the target range.");
            break;
        case VoiceCommand::GoTrees:
            objectPlace(ObjectKind::Tree, 1.2f, L"the trees", L"Going over to the trees.", L"Every tree is already down.");
            break;
        case VoiceCommand::GoCars:
            objectPlace(ObjectKind::Vehicle, 0.8f, L"the cars", L"Going over to the cars.", L"I don't see any cars.");
            break;
        case VoiceCommand::GoHome:
            place(StartPoint, 0.6f, L"the start", L"Coming back.");
            break;

        case VoiceCommand::GetFruit:
        {
            int i = FindNearest(ObjectKind::Store, nullptr);
            if (i < 0) { m_pendingReply = L"I can't find the store."; break; }
            BeginGameTask(TaskKind::GetFruit, L"a fruit");
            auto const& o = m_objects[i];
            SetTaskGoal(XMFLOAT3(o.position.x, 0.0f, o.position.z), std::min(o.radius, 4.0f) + 1.0f);
            m_pendingReply = L"Off to the store for a fruit.";
            break;
        }
        case VoiceCommand::HitTargets:
            BeginGameTask(TaskKind::HitTargets, L"the targets");
            SetTaskGoal(RangePoint, 1.0f);
            m_pendingReply = L"Going to hit every target.";
            break;
        case VoiceCommand::TagDeer:    animal(L"Deer", L"deer", L"Tracking the deer."); break;
        case VoiceCommand::TagBear:    animal(L"Bear", L"bear", L"Going after the bear."); break;
        case VoiceCommand::TagLion:    animal(L"Lion", L"lion", L"Tracking the lion."); break;
        case VoiceCommand::TagTiger:   animal(L"Tiger", L"tiger", L"Tracking the tiger."); break;
        case VoiceCommand::TagMonkey:  animal(L"Finger monkey", L"finger monkey", L"Looking for the little monkey."); break;
        case VoiceCommand::ChopTree:
        {
            int i = FindNearest(ObjectKind::Tree, nullptr);
            if (i < 0) { m_pendingReply = L"Every tree is already down."; break; }
            BeginGameTask(TaskKind::ChopTree, L"a tree");
            m_task.targetId = m_objects[i].id;
            SetTaskGoal(XMFLOAT3(m_objects[i].position.x, 0.0f, m_objects[i].position.z), 1.0f);
            m_pendingReply = L"Going to chop a tree.";
            break;
        }

        default:
            break;   // Help, Hello, ThankYou: the reply is all
        }
    }

    // ------------------------------------------------------------------ running tasks
    int Renderer::TaskWalk(float dt, float& moveFwd, float& moveStrafe)
    {
        float dx = m_task.goal.x - m_playerPos.x, dz = m_task.goal.z - m_playerPos.z;
        float dist = std::sqrt(dx * dx + dz * dz);
        if (dist < m_task.stopDist) return 1;
        if (dist < m_task.lastDist - 0.02f) { m_task.lastDist = dist; m_task.stuck = 0.0f; }
        else m_task.stuck += dt;
        if (m_task.stuck > 1.2f && dist < m_task.stopDist + 3.0f) return 1;   // as close as it gets
        if (m_task.stuck > 4.0f) return -1;
        float want = std::atan2(dx, -dz);
        if (!m_thirdPerson) m_yaw += Wrap(want - m_yaw) * std::min(1.0f, 4.0f * dt);   // look where XiRo goes
        float rel = Wrap(want - m_yaw);
        moveFwd = std::cos(rel);
        moveStrafe = std::sin(rel);
        return 0;
    }

    void Renderer::TakeFruit()
    {
        if (m_held >= 0) DoPickUpOrDrop();   // put down whatever XiRo carried
        int f = SpawnFruit(XMFLOAT3(m_playerPos.x, m_playerPos.y + 1.3f, m_playerPos.z), static_cast<int>(Random01() * 4.99f));
        m_held = f;
        m_objects[f].held = true;
        m_audio.Play(Sound::Pickup);
    }

    bool Renderer::TaskThrowAt(int index)
    {
        if (index < 0 || m_starCooldown > 0.0f) return false;
        if (m_held >= 0) DoPickUpOrDrop();
        auto const& o = m_objects[index];
        XMVECTOR c = XMVector3TransformCoord(XMLoadFloat3(&o.aimCenter), ObjectMatrix(o));
        XMStoreFloat3(&m_aimPoint, c);
        m_aimLock = index;
        float dx = m_aimPoint.x - m_playerPos.x, dz = m_aimPoint.z - m_playerPos.z;
        float face = std::atan2(dx, -dz);
        m_bodyYaw = face;
        if (!m_thirdPerson) m_yaw = face;
        ThrowStar();
        return true;
    }

    void Renderer::UpdateTask(float dt, float& moveFwd, float& moveStrafe)
    {
        XiRoTask& t = m_task;
        t.timer += dt;
        auto stuck = [&]() { Say(L"Something's in my way, so I stopped."); CancelTask(); };

        switch (t.kind)
        {
        case TaskKind::GoTo:
        {
            int r = TaskWalk(dt, moveFwd, moveStrafe);
            if (r < 0) { stuck(); break; }
            if (r > 0)
            {
                std::wstring done = wcscmp(t.what, L"the start") == 0 ? std::wstring(L"I'm back.") : std::wstring(L"Here at ") + t.what + L".";
                Say(done);
                CancelTask();
            }
            break;
        }

        case TaskKind::GetFruit:
        {
            int r = TaskWalk(dt, moveFwd, moveStrafe);
            if (r < 0) { stuck(); break; }
            if (r == 0) break;
            if (t.step == 0)
            {
                TakeFruit();
                Say(L"Got a fresh one. Bringing it back.");
                t.step = 1;
                SetTaskGoal(t.home, 0.8f);
            }
            else
            {
                Say(L"Here's your fruit.");
                CancelTask();
            }
            break;
        }

        case TaskKind::HitTargets:
            if (t.step == 0)
            {
                int r = TaskWalk(dt, moveFwd, moveStrafe);
                if (r < 0) { stuck(); break; }
                if (r == 0) break;
                // At the range: line up every target board, left to right.
                std::vector<std::pair<float, uint32_t>> boards;
                for (auto const& o : m_objects)
                    if (o.kind == ObjectKind::Target) boards.emplace_back(o.position.x, o.id);
                std::sort(boards.begin(), boards.end());
                for (auto const& b : boards) t.queue.push_back(b.second);
                if (t.queue.empty()) { Say(L"There are no targets out."); CancelTask(); break; }
                t.step = 1;
                t.index = 0;
            }
            else if (t.step == 1)
            {
                if (t.index >= static_cast<int>(t.queue.size()))
                {
                    wchar_t buf[96];
                    swprintf_s(buf, L"Done. I hit %d of %d targets.", t.hits, static_cast<int>(t.queue.size()));
                    Say(buf);
                    CancelTask();
                    break;
                }
                if (TaskThrowAt(FindObjectById(t.queue[t.index]))) { t.step = 2; t.timer = 0.0f; }
                else if (FindObjectById(t.queue[t.index]) < 0) ++t.index;
            }
            else
            {
                int i = FindObjectById(t.queue[t.index]);
                bool hit = i >= 0 && m_objects[i].flash > 0.3f;
                if (hit || t.timer > 1.6f)
                {
                    if (hit) ++t.hits;
                    ++t.index;
                    t.step = 1;
                }
            }
            break;

        case TaskKind::TagAnimal:
        {
            int i = t.targetId ? FindObjectById(t.targetId) : -1;
            if (t.step == 2)
            {
                // Waiting to see whether the star tagged it.
                if (i >= 0 && m_objects[i].respawn > 0.0f)
                {
                    Say(std::wstring(L"Got the ") + t.what + L"!");
                    CancelTask();
                    break;
                }
                if (t.timer < 1.5f) break;
                if (t.throws >= 4) { Say(std::wstring(L"The ") + t.what + L" got away."); CancelTask(); break; }
                t.step = 0;
            }
            if (i < 0 || m_objects[i].respawn > 0.0f)
            {
                i = FindNearest(ObjectKind::Animal, t.animal);
                if (i < 0) { Say(std::wstring(L"I lost sight of the ") + t.what + L"."); CancelTask(); break; }
                t.targetId = m_objects[i].id;
            }
            auto const& o = m_objects[i];   // it moves, so head for where it is now
            float dx = o.position.x - m_playerPos.x, dz = o.position.z - m_playerPos.z;
            if (dx * dx + dz * dz > 11.0f * 11.0f)
            {
                float want = std::atan2(dx, -dz);
                if (!m_thirdPerson) m_yaw += Wrap(want - m_yaw) * std::min(1.0f, 4.0f * dt);
                float rel = Wrap(want - m_yaw);
                moveFwd = std::cos(rel);
                moveStrafe = std::sin(rel);
                t.stuck += dt;
                if (t.stuck > 25.0f) { stuck(); }
                break;
            }
            if (TaskThrowAt(i)) { ++t.throws; t.step = 2; t.timer = 0.0f; }
            break;
        }

        case TaskKind::ChopTree:
        {
            int i = FindObjectById(t.targetId);
            if (i < 0) { Say(L"That tree is gone."); CancelTask(); break; }
            if (t.step == 0)
            {
                int r = TaskWalk(dt, moveFwd, moveStrafe);
                if (r < 0) { stuck(); break; }
                if (r == 0) break;
                if (!m_swordEquipped) SetSword(true);
                auto const& o = m_objects[i];
                float face = std::atan2(o.position.x - m_playerPos.x, -(o.position.z - m_playerPos.z));
                m_bodyYaw = face;
                if (!m_thirdPerson) m_yaw = face;
                StartAction(ActRightArm, L"Sword swing");
                t.step = 1;
                t.timer = 0.0f;
                ++t.throws;
            }
            else if (t.timer > 0.9f)
            {
                if (m_objects[i].tipAngle != 0.0f) { Say(L"Timber! Down it goes."); CancelTask(); break; }
                if (t.throws >= 3) { Say(L"I can't quite reach that tree."); CancelTask(); break; }
                // Step a little closer and swing again.
                SetTaskGoal(XMFLOAT3(m_objects[i].position.x, 0.0f, m_objects[i].position.z), std::max(0.5f, t.stopDist - 0.25f));
                t.step = 0;
            }
            break;
        }

        default:
            break;
        }
    }

    // What XiRo is saying, under the middle of the view.
    void Renderer::DrawSpeechBubble()
    {
        if (m_xiroVoice.LineTime() <= 0.0f || m_xiroVoice.Line().empty()) return;
        float w = static_cast<float>(m_width), h = static_cast<float>(m_height);
        std::wstring text = PlayerTitleName() + L": " + m_xiroVoice.Line();
        float bw = std::min(w * 0.8f, 980.0f), bh = text.size() > 70 ? 88.0f : 52.0f;
        float bx = (w - bw) * 0.5f, by = h * 0.70f;
        D2D1_ROUNDED_RECT box = D2D1::RoundedRect(D2D1::RectF(bx, by, bx + bw, by + bh), 14.0f, 14.0f);
        m_d2dContext->FillRoundedRectangle(box, m_panelBrush.get());
        float pulse = m_xiroVoice.Pulse(m_time);
        m_d2dContext->DrawRoundedRectangle(box, m_accentBrush.get(), 1.5f + 2.5f * pulse);
        m_textFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        m_d2dContext->DrawText(text.c_str(), static_cast<UINT32>(text.size()), m_textFormat.get(),
            D2D1::RectF(bx + 16, by + 12, bx + bw - 16, by + bh), m_textBrush.get());
        m_textFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
    }
}

// XiWorld - the real keyboard on a PC: typing for the profile name and the browser, and the game's
// shortcut keys (F2 profile, J quests, 1-3 quiz answers, Delete and Ctrl+Z in Xi World, Home recenter).
#include "pch.h"
#include "Renderer.h"

namespace XiWorld
{
    void Renderer::UpdateKeyboard()
    {
#ifdef XI_DESKTOP
        bool wallTyping = WallWebTyping();   // 1.43: the theatre wall's browser bar, or a text box on its page
#else
        bool wallTyping = false;
#endif
        m_keys.SetTyping(m_web.IsOpen() || ProfileTyping() || wallTyping || (m_mpPanel && m_mpTyping));
        auto typed = m_keys.TakeChars();
        if (ProfileTyping()) for (wchar_t c : typed) ProfileTypeChar(c);   // 1.39: the Muse name
        else if (m_mpPanel && m_mpTyping) for (wchar_t c : typed) MpTypeChar(c);   // 1.42: a room code or a name
#ifdef XI_DESKTOP
        else if (wallTyping) for (wchar_t c : typed) WallWebChar(c);
#endif
        auto keys = m_keys.TakeShortcuts();
        // 1.42: F4 opens and closes Multiplayer.
        for (int k : keys)
            if (k == KeyMultiplayer && !m_web.IsOpen() && !m_profileSetup && !m_settings && !m_gamebar && !QuestTakesController())
            {
                if (m_mpPanel) CloseMpPanel(); else OpenMpPanel();
            }
        for (int k : keys) if (k == KeyProfile && !m_web.IsOpen() && !m_profileSetup && !QuestTakesController()) OpenProfileSetup();   // F2
        // 1.41: J opens and closes the quest list; 1-3 answer the Lore Quiz.
        for (int k : keys)
        {
            if (k == KeyQuests && !m_web.IsOpen() && !m_profileSetup && !m_settings && !m_gamebar && !m_quiz.open && !m_fishing.open && !m_relicPuzzle.open)
            {
                if (m_questPanel) CloseQuestPanel(); else OpenQuestPanel();
            }
            if (m_quiz.open && (k == Key1 || k == Key2 || k == Key3)) QuizAnswer(k - Key1);
            if (m_relicPuzzle.open && m_relicPuzzle.kind == 0 && (k == Key1 || k == Key2 || k == Key3)) RelicAnswer(k - Key1);
        }
        // Xi World on a real keyboard: Delete removes what XiRo holds or has selected, Ctrl+Z brings it back.
        if (!m_web.IsOpen() && !m_settings && !m_gamebar)
            for (int k : keys)
            {
                if (k == KeyDelete) DeleteItem();
                else if (k == KeyUndo) UndoCity();
            }
        // Home: the VR headset's forward becomes where you face now.
        if (m_keys.TakeRecenter() && m_xr.Active())
        {
            m_xr.Recenter();
            m_actionLabel = L"View re-centred";
            m_actionLabelTime = 1.5f;
        }
    }
}

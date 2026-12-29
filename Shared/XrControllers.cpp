// XiXr - hand controllers through OpenXR. See XrControllers.h.
#include <windows.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

#include "XrControllers.h"
#include "CrashLog.h"

namespace
{
    // Extension names as strings: the headers in the package predate some of them.
    const char* const ExtHpController = "XR_EXT_hp_mixed_reality_controller";
    const char* const ExtMsftHands = "XR_MSFT_hand_interaction";
    const char* const ExtHandInteraction = "XR_EXT_hand_interaction";

    bool Has(std::vector<std::string> const& list, const char* name)
    {
        for (auto const& s : list) if (s == name) return true;
        return false;
    }

    XrVector3f V(float x, float y, float z) { XrVector3f v; v.x = x; v.y = y; v.z = z; return v; }
    XrVector3f Sub(XrVector3f a, XrVector3f b) { return V(a.x - b.x, a.y - b.y, a.z - b.z); }
    float Len(XrVector3f a) { return std::sqrt(a.x * a.x + a.y * a.y + a.z * a.z); }
    XrVector3f Norm(XrVector3f a) { float l = Len(a); return l > 1e-6f ? V(a.x / l, a.y / l, a.z / l) : V(0.0f, 0.0f, -1.0f); }
    float Dot(XrVector3f a, XrVector3f b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

    // Pressed / released with hysteresis, so a trigger resting half way doesn't chatter.
    void Threshold(float value, bool& on, bool& pressed, bool& released)
    {
        bool was = on;
        on = was ? value > 0.45f : value > 0.75f;
        pressed = on && !was;
        released = !on && was;
    }
}

namespace XiXr
{
    // ------------------------------------------------------------------ maths
    XrVector3f Rotate(XrQuaternionf q, XrVector3f v)
    {
        // v + 2w(u x v) + 2 u x (u x v), u = q.xyz
        XrVector3f u = V(q.x, q.y, q.z);
        XrVector3f t = V(2.0f * (u.y * v.z - u.z * v.y), 2.0f * (u.z * v.x - u.x * v.z), 2.0f * (u.x * v.y - u.y * v.x));
        return V(v.x + q.w * t.x + (u.y * t.z - u.z * t.y),
                 v.y + q.w * t.y + (u.z * t.x - u.x * t.z),
                 v.z + q.w * t.z + (u.x * t.y - u.y * t.x));
    }

    XrVector3f RotateInverse(XrQuaternionf q, XrVector3f v)
    {
        XrQuaternionf c = q;
        c.x = -q.x; c.y = -q.y; c.z = -q.z;
        return Rotate(c, v);
    }

    XrVector3f Forward(XrPosef const& p) { return Rotate(p.orientation, V(0.0f, 0.0f, -1.0f)); }

    // ------------------------------------------------------------------ set up
    std::vector<const char*> Controllers::OptionalExtensions()
    {
        return { ExtHpController, ExtMsftHands, ExtHandInteraction };
    }

    XrPath Controllers::Path(const char* s) const
    {
        XrPath p = XR_NULL_PATH;
        if (xrStringToPath_ && XR_FAILED(xrStringToPath_(m_instance, s, &p))) p = XR_NULL_PATH;
        return p;
    }

    bool Controllers::MakeAction(XrAction& out, XrActionType type, const char* name, const char* label)
    {
        XrActionCreateInfo ai{ XR_TYPE_ACTION_CREATE_INFO };
        ai.actionType = type;
        strcpy_s(ai.actionName, name);
        strcpy_s(ai.localizedActionName, label);
        ai.countSubactionPaths = 2;
        ai.subactionPaths = m_handPath;
        out = XR_NULL_HANDLE;
        if (XR_FAILED(xrCreateAction_(m_set, &ai, &out))) { out = XR_NULL_HANDLE; return false; }
        return true;
    }

    void Controllers::Suggest(const char* profile, std::vector<std::pair<XrAction, std::string>> const& bindings)
    {
        std::vector<XrActionSuggestedBinding> list;
        for (auto const& b : bindings)
        {
            if (b.first == XR_NULL_HANDLE) continue;
            XrPath p = Path(b.second.c_str());
            if (p == XR_NULL_PATH) continue;
            list.push_back({ b.first, p });
        }
        XrPath prof = Path(profile);
        if (list.empty() || prof == XR_NULL_PATH) return;
        XrInteractionProfileSuggestedBinding sb{ XR_TYPE_INTERACTION_PROFILE_SUGGESTED_BINDING };
        sb.interactionProfile = prof;
        sb.countSuggestedBindings = static_cast<uint32_t>(list.size());
        sb.suggestedBindings = list.data();
        XrResult r = xrSuggestInteractionProfileBindings_(m_instance, &sb);
        if (XR_FAILED(r)) XiCrash::Event("PC headset: controller bindings for %s refused (%d).", profile, static_cast<int>(r));
    }

    bool Controllers::Create(XrInstance instance, XrSession session, PFN_xrGetInstanceProcAddr getProc, std::vector<std::string> const& enabled)
    {
        Destroy();
        m_instance = instance;
        m_session = session;
        m_getProc = getProc;
        bool ok = Proc("xrStringToPath", xrStringToPath_) && Proc("xrPathToString", xrPathToString_) &&
                  Proc("xrCreateActionSet", xrCreateActionSet_) && Proc("xrDestroyActionSet", xrDestroyActionSet_) &&
                  Proc("xrCreateAction", xrCreateAction_) && Proc("xrSuggestInteractionProfileBindings", xrSuggestInteractionProfileBindings_) &&
                  Proc("xrAttachSessionActionSets", xrAttachSessionActionSets_) && Proc("xrCreateActionSpace", xrCreateActionSpace_) &&
                  Proc("xrDestroySpace", xrDestroySpace_) && Proc("xrLocateSpace", xrLocateSpace_) &&
                  Proc("xrSyncActions", xrSyncActions_) && Proc("xrGetActionStateFloat", xrGetActionStateFloat_) &&
                  Proc("xrGetActionStateBoolean", xrGetActionStateBoolean_) && Proc("xrGetActionStateVector2f", xrGetActionStateVector2f_) &&
                  Proc("xrGetActionStatePose", xrGetActionStatePose_) && Proc("xrApplyHapticFeedback", xrApplyHapticFeedback_) &&
                  Proc("xrGetCurrentInteractionProfile", xrGetCurrentInteractionProfile_);
        if (!ok) { XiCrash::Event("PC headset: the runtime has no controller functions."); Destroy(); return false; }

        m_handPath[0] = Path("/user/hand/left");
        m_handPath[1] = Path("/user/hand/right");
        if (m_handPath[0] == XR_NULL_PATH || m_handPath[1] == XR_NULL_PATH) { Destroy(); return false; }

        XrActionSetCreateInfo si{ XR_TYPE_ACTION_SET_CREATE_INFO };
        strcpy_s(si.actionSetName, "xiro");
        strcpy_s(si.localizedActionSetName, "XiRo");
        si.priority = 0;
        if (XR_FAILED(xrCreateActionSet_(m_instance, &si, &m_set))) { m_set = XR_NULL_HANDLE; Destroy(); return false; }

        ok = MakeAction(m_gripPose, XR_ACTION_TYPE_POSE_INPUT, "hand", "Hand") &&
             MakeAction(m_aimPose, XR_ACTION_TYPE_POSE_INPUT, "pointer", "Pointer") &&
             MakeAction(m_trigger, XR_ACTION_TYPE_FLOAT_INPUT, "trigger", "Trigger (select, fire)") &&
             MakeAction(m_squeeze, XR_ACTION_TYPE_FLOAT_INPUT, "grab", "Grab") &&
             MakeAction(m_stick, XR_ACTION_TYPE_VECTOR2F_INPUT, "move", "Move and turn") &&
             MakeAction(m_primary, XR_ACTION_TYPE_BOOLEAN_INPUT, "button_a", "A or X") &&
             MakeAction(m_secondary, XR_ACTION_TYPE_BOOLEAN_INPUT, "button_b", "B or Y") &&
             MakeAction(m_menu, XR_ACTION_TYPE_BOOLEAN_INPUT, "menu", "Menu") &&
             MakeAction(m_stickClick, XR_ACTION_TYPE_BOOLEAN_INPUT, "stick_click", "Thumbstick click") &&
             MakeAction(m_pad, XR_ACTION_TYPE_VECTOR2F_INPUT, "pad", "Touchpad") &&
             MakeAction(m_padClick, XR_ACTION_TYPE_BOOLEAN_INPUT, "pad_click", "Touchpad click") &&
             MakeAction(m_haptic, XR_ACTION_TYPE_VIBRATION_OUTPUT, "rumble", "Rumble");
        if (!ok) { XiCrash::Event("PC headset: controller actions could not be made."); Destroy(); return false; }

        // Bindings: the same names on both hands unless a hand has its own buttons.
        auto both = [](std::vector<std::pair<XrAction, std::string>>& v, XrAction a, const char* input)
        {
            v.push_back({ a, std::string("/user/hand/left/input/") + input });
            v.push_back({ a, std::string("/user/hand/right/input/") + input });
        };
        auto poses = [&](std::vector<std::pair<XrAction, std::string>>& v)
        {
            both(v, m_gripPose, "grip/pose");
            both(v, m_aimPose, "aim/pose");
        };
        auto rumble = [&](std::vector<std::pair<XrAction, std::string>>& v)
        {
            v.push_back({ m_haptic, "/user/hand/left/output/haptic" });
            v.push_back({ m_haptic, "/user/hand/right/output/haptic" });
        };
        {
            std::vector<std::pair<XrAction, std::string>> v;
            poses(v); rumble(v);
            both(v, m_trigger, "select/click");
            both(v, m_menu, "menu/click");
            Suggest("/interaction_profiles/khr/simple_controller", v);
        }
        {
            // Windows Mixed Reality: no A/B, so the touchpad's top half is B and its bottom half A.
            std::vector<std::pair<XrAction, std::string>> v;
            poses(v); rumble(v);
            both(v, m_trigger, "trigger/value");
            both(v, m_squeeze, "squeeze/click");
            both(v, m_stick, "thumbstick");
            both(v, m_stickClick, "thumbstick/click");
            both(v, m_pad, "trackpad");
            both(v, m_padClick, "trackpad/click");
            both(v, m_menu, "menu/click");
            Suggest("/interaction_profiles/microsoft/motion_controller", v);
        }
        {
            std::vector<std::pair<XrAction, std::string>> v;
            poses(v); rumble(v);
            both(v, m_trigger, "trigger/value");
            both(v, m_squeeze, "squeeze/value");
            both(v, m_stick, "thumbstick");
            both(v, m_stickClick, "thumbstick/click");
            v.push_back({ m_primary, "/user/hand/left/input/x/click" });
            v.push_back({ m_secondary, "/user/hand/left/input/y/click" });
            v.push_back({ m_menu, "/user/hand/left/input/menu/click" });
            v.push_back({ m_primary, "/user/hand/right/input/a/click" });
            v.push_back({ m_secondary, "/user/hand/right/input/b/click" });
            Suggest("/interaction_profiles/oculus/touch_controller", v);
        }
        {
            std::vector<std::pair<XrAction, std::string>> v;
            poses(v); rumble(v);
            both(v, m_trigger, "trigger/value");
            both(v, m_squeeze, "squeeze/value");
            both(v, m_stick, "thumbstick");
            both(v, m_stickClick, "thumbstick/click");
            both(v, m_primary, "a/click");
            both(v, m_secondary, "b/click");
            Suggest("/interaction_profiles/valve/index_controller", v);
        }
        {
            std::vector<std::pair<XrAction, std::string>> v;
            poses(v); rumble(v);
            both(v, m_trigger, "trigger/value");
            both(v, m_squeeze, "squeeze/click");
            both(v, m_stick, "trackpad");
            both(v, m_pad, "trackpad");
            both(v, m_padClick, "trackpad/click");
            both(v, m_menu, "menu/click");
            Suggest("/interaction_profiles/htc/vive_controller", v);
        }
        if (Has(enabled, ExtHpController))
        {
            std::vector<std::pair<XrAction, std::string>> v;
            poses(v); rumble(v);
            both(v, m_trigger, "trigger/value");
            both(v, m_squeeze, "squeeze/value");
            both(v, m_stick, "thumbstick");
            both(v, m_stickClick, "thumbstick/click");
            both(v, m_menu, "menu/click");
            v.push_back({ m_primary, "/user/hand/left/input/x/click" });
            v.push_back({ m_secondary, "/user/hand/left/input/y/click" });
            v.push_back({ m_primary, "/user/hand/right/input/a/click" });
            v.push_back({ m_secondary, "/user/hand/right/input/b/click" });
            Suggest("/interaction_profiles/hp/mixed_reality_controller", v);
        }
        if (Has(enabled, ExtMsftHands))
        {
            std::vector<std::pair<XrAction, std::string>> v;
            poses(v);
            both(v, m_trigger, "select/value");
            both(v, m_squeeze, "squeeze/value");
            Suggest("/interaction_profiles/microsoft/hand_interaction", v);
        }
        if (Has(enabled, ExtHandInteraction))
        {
            std::vector<std::pair<XrAction, std::string>> v;
            poses(v);
            both(v, m_trigger, "pinch_ext/value");
            both(v, m_squeeze, "grasp_ext/value");
            Suggest("/interaction_profiles/ext/hand_interaction_ext", v);
        }

        XrSessionActionSetsAttachInfo ai{ XR_TYPE_SESSION_ACTION_SETS_ATTACH_INFO };
        ai.countActionSets = 1;
        ai.actionSets = &m_set;
        if (XR_FAILED(xrAttachSessionActionSets_(m_session, &ai))) { XiCrash::Event("PC headset: controller actions could not attach."); Destroy(); return false; }

        for (int h = 0; h < 2; ++h)
        {
            XrActionSpaceCreateInfo sp{ XR_TYPE_ACTION_SPACE_CREATE_INFO };
            sp.subactionPath = m_handPath[h];
            sp.poseInActionSpace.orientation.w = 1.0f;
            sp.action = m_gripPose;
            if (XR_FAILED(xrCreateActionSpace_(m_session, &sp, &m_gripSpace[h]))) m_gripSpace[h] = XR_NULL_HANDLE;
            sp.action = m_aimPose;
            if (XR_FAILED(xrCreateActionSpace_(m_session, &sp, &m_aimSpace[h]))) m_aimSpace[h] = XR_NULL_HANDLE;
        }
        XiCrash::Event("PC headset: hand controllers ready.");
        return true;
    }

    void Controllers::Destroy()
    {
        for (int h = 0; h < 2; ++h)
        {
            for (XrSpace* s : { &m_gripSpace[h], &m_aimSpace[h] })
            {
                if (*s != XR_NULL_HANDLE && xrDestroySpace_) xrDestroySpace_(*s);
                *s = XR_NULL_HANDLE;
            }
            m_hands[h] = HandState{};
            m_lastGripOk[h] = false;
            m_profile[h].clear();
        }
        // Destroying the set destroys its actions.
        if (m_set != XR_NULL_HANDLE && xrDestroyActionSet_) xrDestroyActionSet_(m_set);
        m_set = XR_NULL_HANDLE;
        m_gripPose = m_aimPose = m_trigger = m_squeeze = m_stick = XR_NULL_HANDLE;
        m_primary = m_secondary = m_menu = m_stickClick = m_pad = m_padClick = m_haptic = XR_NULL_HANDLE;
        m_instance = XR_NULL_HANDLE;
        m_session = XR_NULL_HANDLE;
    }

    void Controllers::RefreshProfiles()
    {
        if (!Ready()) return;
        for (int h = 0; h < 2; ++h)
        {
            m_profile[h].clear();
            XrInteractionProfileState st{ XR_TYPE_INTERACTION_PROFILE_STATE };
            if (XR_FAILED(xrGetCurrentInteractionProfile_(m_session, m_handPath[h], &st)) || st.interactionProfile == XR_NULL_PATH) continue;
            char buf[XR_MAX_PATH_LENGTH] = {};
            uint32_t n = 0;
            if (XR_FAILED(xrPathToString_(m_instance, st.interactionProfile, XR_MAX_PATH_LENGTH, &n, buf))) continue;
            std::string p(buf);
            const wchar_t* name = L"controller";
            if (p.find("motion_controller") != std::string::npos) name = L"Windows Mixed Reality";
            else if (p.find("hp/") != std::string::npos) name = L"HP Reverb G2";
            else if (p.find("oculus") != std::string::npos) name = L"Oculus Touch";
            else if (p.find("index") != std::string::npos) name = L"Valve Index";
            else if (p.find("vive") != std::string::npos) name = L"HTC Vive";
            else if (p.find("hand_interaction") != std::string::npos) name = L"hand tracking";
            else if (p.find("simple") != std::string::npos) name = L"basic controller";
            m_profile[h] = name;
            XiCrash::Event("PC headset: %s hand uses %s.", h == 0 ? "left" : "right", buf);
        }
    }

    // ------------------------------------------------------------------ each frame
    void Controllers::Sync(XrSpace space, XrTime time, bool focused, float dt)
    {
        if (!Ready()) return;
        if (!focused)
        {
            for (int h = 0; h < 2; ++h) { m_hands[h] = HandState{}; m_lastGripOk[h] = false; }
            return;
        }
        XrActiveActionSet active{ m_set, XR_NULL_PATH };
        XrActionsSyncInfo si{ XR_TYPE_ACTIONS_SYNC_INFO };
        si.countActiveActionSets = 1;
        si.activeActionSets = &active;
        if (XR_FAILED(xrSyncActions_(m_session, &si))) return;

        for (int h = 0; h < 2; ++h)
        {
            HandState prev = m_hands[h];
            HandState s{};
            s.triggerOn = prev.triggerOn;
            s.squeezeOn = prev.squeezeOn;
            XrActionStateGetInfo gi{ XR_TYPE_ACTION_STATE_GET_INFO };
            gi.subactionPath = m_handPath[h];
            bool any = false;

            auto getFloat = [&](XrAction a, float& out)
            {
                XrActionStateFloat st{ XR_TYPE_ACTION_STATE_FLOAT };
                gi.action = a;
                if (XR_SUCCEEDED(xrGetActionStateFloat_(m_session, &gi, &st)) && st.isActive) { out = st.currentState; any = true; }
            };
            auto getBool = [&](XrAction a, bool& out)
            {
                XrActionStateBoolean st{ XR_TYPE_ACTION_STATE_BOOLEAN };
                gi.action = a;
                if (XR_SUCCEEDED(xrGetActionStateBoolean_(m_session, &gi, &st)) && st.isActive) { out = st.currentState == XR_TRUE; any = true; }
            };
            auto getVec = [&](XrAction a, XrVector2f& out)
            {
                XrActionStateVector2f st{ XR_TYPE_ACTION_STATE_VECTOR2F };
                gi.action = a;
                if (XR_SUCCEEDED(xrGetActionStateVector2f_(m_session, &gi, &st)) && st.isActive) { out = st.currentState; any = true; }
            };
            getFloat(m_trigger, s.trigger);
            getFloat(m_squeeze, s.squeeze);
            getVec(m_stick, s.stick);
            getBool(m_primary, s.primary);
            getBool(m_secondary, s.secondary);
            getBool(m_menu, s.menu);
            getBool(m_stickClick, s.stickClick);
            XrVector2f pad{};
            bool padClick = false;
            getVec(m_pad, pad);
            getBool(m_padClick, padClick);
            if (padClick) { if (pad.y > 0.25f) s.secondary = true; else s.primary = true; }

            auto locate = [&](XrSpace sp, XrPosef& pose, XrVector3f* vel)
            {
                if (sp == XR_NULL_HANDLE) return false;
                XrSpaceVelocity v{ XR_TYPE_SPACE_VELOCITY };
                XrSpaceLocation loc{ XR_TYPE_SPACE_LOCATION };
                if (vel) loc.next = &v;
                if (XR_FAILED(xrLocateSpace_(sp, space, time, &loc))) return false;
                const XrSpaceLocationFlags need = XR_SPACE_LOCATION_ORIENTATION_VALID_BIT | XR_SPACE_LOCATION_POSITION_VALID_BIT;
                if ((loc.locationFlags & need) != need) return false;
                pose = loc.pose;
                if (vel && (v.velocityFlags & XR_SPACE_VELOCITY_LINEAR_VALID_BIT)) *vel = v.linearVelocity;
                else if (vel) vel->x = NAN;
                return true;
            };
            XrVector3f vel{};
            s.gripValid = locate(m_gripSpace[h], s.grip, &vel);
            s.aimValid = locate(m_aimSpace[h], s.aim, nullptr);
            if (s.gripValid)
            {
                if (!std::isnan(vel.x)) s.gripVelocity = vel;
                else if (m_lastGripOk[h] && dt > 1e-4f)
                {
                    XrVector3f d = Sub(s.grip.position, m_lastGrip[h]);
                    s.gripVelocity = V(d.x / dt, d.y / dt, d.z / dt);
                }
                m_lastGrip[h] = s.grip.position;
            }
            m_lastGripOk[h] = s.gripValid;
            // No pointer pose (some hand tracking): point along the hand.
            if (!s.aimValid && s.gripValid) { s.aim = s.grip; s.aimValid = true; }
            s.active = any || s.gripValid || s.aimValid;

            Threshold(s.trigger, s.triggerOn, s.triggerPressed, s.triggerReleased);
            Threshold(s.squeeze, s.squeezeOn, s.squeezePressed, s.squeezeReleased);
            s.primaryPressed = s.primary && !prev.primary;
            s.secondaryPressed = s.secondary && !prev.secondary;
            s.menuPressed = s.menu && !prev.menu;
            s.stickClickPressed = s.stickClick && !prev.stickClick;
            if (!s.active) { s = HandState{}; }
            if (s.active && !prev.active && m_profile[h].empty()) RefreshProfiles();
            m_hands[h] = s;
        }
    }

    void Controllers::Buzz(int hand, float amplitude, float seconds)
    {
        if (!Ready() || !m_hands[hand == Left ? 0 : 1].active) return;
        XrHapticActionInfo hi{ XR_TYPE_HAPTIC_ACTION_INFO };
        hi.action = m_haptic;
        hi.subactionPath = m_handPath[hand == Left ? 0 : 1];
        XrHapticVibration vib{ XR_TYPE_HAPTIC_VIBRATION };
        vib.amplitude = std::clamp(amplitude, 0.0f, 1.0f);
        vib.duration = static_cast<XrDuration>(std::clamp(seconds, 0.005f, 1.0f) * 1.0e9);
        vib.frequency = XR_FREQUENCY_UNSPECIFIED;
        xrApplyHapticFeedback_(m_session, &hi, reinterpret_cast<XrHapticBaseHeader*>(&vib));
    }

    // ------------------------------------------------------------------ gun stock
    GunRay GunAim(Controllers const& c, GunSetup const& setup)
    {
        GunRay r;
        HandState const& rear = c.Hand(setup.trigger);
        HandState const& front = c.Hand(setup.trigger == Right ? Left : Right);
        if (!rear.aimValid) return r;
        r.origin = rear.aim.position;
        if (setup.twoHanded && front.squeezeOn && front.gripValid && rear.gripValid)
        {
            // Both hands on the stock: the barrel runs from the rear hand through the front hand.
            XrVector3f d = Sub(front.grip.position, rear.grip.position);
            float l = Len(d);
            if (l > 0.12f && l < 1.0f)
            {
                r.dir = Norm(d);
                r.origin = rear.grip.position;
                r.twoHanded = true;
                r.valid = true;
                return r;
            }
        }
        r.dir = Norm(Rotate(rear.aim.orientation, Norm(setup.localAim)));
        r.valid = true;
        return r;
    }

    XrVector3f CalibrateGun(Controllers const& c, GunSetup const& setup, XrVector3f headForward)
    {
        HandState const& rear = c.Hand(setup.trigger);
        if (!rear.aimValid) return setup.localAim;
        XrVector3f local = Norm(RotateInverse(rear.aim.orientation, Norm(headForward)));
        // More than 60 degrees off the controller's own pointer is a mistake, not a stock.
        if (Dot(local, V(0.0f, 0.0f, -1.0f)) < 0.5f) return setup.localAim;
        return local;
    }

    bool SaveGun(GunSetup const& setup, bool on, std::wstring const& path)
    {
        FILE* f = nullptr;
        if (_wfopen_s(&f, path.c_str(), L"w") != 0 || !f) return false;
        fprintf(f, "xiro-gun 1\non %d\ntrigger %s\ntwohanded %d\naim %.5f %.5f %.5f\n", on ? 1 : 0,
                setup.trigger == Left ? "left" : "right", setup.twoHanded ? 1 : 0, setup.localAim.x, setup.localAim.y, setup.localAim.z);
        fclose(f);
        return true;
    }

    bool LoadGun(GunSetup& setup, bool& on, std::wstring const& path)
    {
        FILE* f = nullptr;
        if (_wfopen_s(&f, path.c_str(), L"r") != 0 || !f) return false;
        char line[160];
        bool any = false;
        while (fgets(line, sizeof(line), f))
        {
            int v = 0;
            char hand[16] = {};
            float x, y, z;
            if (sscanf_s(line, "on %d", &v) == 1) { on = v != 0; any = true; }
            else if (sscanf_s(line, "trigger %15s", hand, static_cast<unsigned>(sizeof(hand))) == 1) { setup.trigger = strcmp(hand, "left") == 0 ? Left : Right; any = true; }
            else if (sscanf_s(line, "twohanded %d", &v) == 1) { setup.twoHanded = v != 0; any = true; }
            else if (sscanf_s(line, "aim %f %f %f", &x, &y, &z) == 3)
            {
                XrVector3f a = Norm(V(x, y, z));
                if (Dot(a, V(0.0f, 0.0f, -1.0f)) >= 0.5f) setup.localAim = a;
                any = true;
            }
        }
        fclose(f);
        return any;
    }
}

// XiXr - hand controllers in a PC VR headset through OpenXR, shared by XiWorld and XiRo: Sentinel.
//
// One action set ("xiro") reads both hands: where each controller (or tracked hand) is (grip pose:
// the palm; aim pose: the pointing ray), the trigger, the grip button (squeeze), the thumbstick,
// the face buttons and the menu button, and plays rumble on it. Bindings are suggested for the
// controllers OpenXR knows: Windows Mixed Reality (and HP Reverb G2), Oculus Touch, Valve Index,
// HTC Vive, the plain Khronos controller, and hand tracking (pinch = trigger, grasp = squeeze)
// where the runtime offers it. The runtime picks whichever matches what you hold.
//
// Gun controllers (1.37 / Sentinel 0.2): a "gun stock" (PSVR Aim style attachment for VR
// controllers) is two controllers held as one rifle. GunAim() turns them into one aim line:
// from the rear (trigger) hand toward the front hand while the front hand holds its grip button,
// otherwise along the rear controller with a calibrated offset for how the stock holds it.
//
// Nothing here runs on the Xbox: its Developer Mode has no headset runtime.
#pragma once

#ifndef XR_NO_PROTOTYPES
#define XR_NO_PROTOTYPES
#endif
#pragma warning(push, 0)
#include <openxr/openxr.h>
#pragma warning(pop)

#include <string>
#include <vector>

namespace XiXr
{
    constexpr int Left = 0, Right = 1;

    struct HandState
    {
        bool active = false;                 // the runtime reports this hand this frame
        bool gripValid = false, aimValid = false;
        XrPosef grip{}, aim{};               // in the play space the game passed to Sync (metres; -Z forward)
        XrVector3f gripVelocity{};           // metres per second, for throws and sword swings
        float trigger = 0.0f, squeeze = 0.0f;
        XrVector2f stick{};
        bool triggerOn = false, squeezeOn = false;   // pressed, with a little hysteresis
        bool primary = false, secondary = false, menu = false, stickClick = false;   // A / X, B / Y
        // Changes since the previous Sync.
        bool triggerPressed = false, triggerReleased = false, squeezePressed = false, squeezeReleased = false;
        bool primaryPressed = false, secondaryPressed = false, menuPressed = false, stickClickPressed = false;
    };

    class Controllers
    {
    public:
        ~Controllers() { Destroy(); }

        // Extensions that add more controllers; enable the ones the runtime lists before making the instance.
        static std::vector<const char*> OptionalExtensions();

        // After xrCreateSession and before the first frame. enabled: the optional extensions that were enabled.
        bool Create(XrInstance instance, XrSession session, PFN_xrGetInstanceProcAddr getProc, std::vector<std::string> const& enabled);
        void Destroy();
        bool Ready() const { return m_set != XR_NULL_HANDLE; }

        // Once a frame, after xrWaitFrame: reads both hands at the frame's display time.
        // focused: the session state is FOCUSED (otherwise the hands read as not there).
        void Sync(XrSpace space, XrTime time, bool focused, float dt);
        // Call on XR_TYPE_EVENT_DATA_INTERACTION_PROFILE_CHANGED.
        void RefreshProfiles();

        HandState const& Hand(int h) const { return m_hands[h == Left ? 0 : 1]; }
        bool Any() const { return m_hands[0].active || m_hands[1].active; }
        // "Windows Mixed Reality", "Oculus Touch", "hand tracking" ... or empty.
        std::wstring const& ProfileName(int h) const { return m_profile[h == Left ? 0 : 1]; }

        // Rumble: amplitude 0..1 for 'seconds'.
        void Buzz(int hand, float amplitude, float seconds);

    private:
        template <typename T> bool Proc(const char* name, T& fn)
        {
            fn = nullptr;
            return m_getProc && XR_SUCCEEDED(m_getProc(m_instance, name, reinterpret_cast<PFN_xrVoidFunction*>(&fn))) && fn;
        }
        XrPath Path(const char* s) const;
        bool MakeAction(XrAction& out, XrActionType type, const char* name, const char* label);
        void Suggest(const char* profile, std::vector<std::pair<XrAction, std::string>> const& bindings);

        XrInstance m_instance = XR_NULL_HANDLE;
        XrSession m_session = XR_NULL_HANDLE;
        PFN_xrGetInstanceProcAddr m_getProc = nullptr;
        XrActionSet m_set = XR_NULL_HANDLE;
        XrPath m_handPath[2]{};
        XrAction m_gripPose = XR_NULL_HANDLE, m_aimPose = XR_NULL_HANDLE;
        XrAction m_trigger = XR_NULL_HANDLE, m_squeeze = XR_NULL_HANDLE, m_stick = XR_NULL_HANDLE;
        XrAction m_primary = XR_NULL_HANDLE, m_secondary = XR_NULL_HANDLE, m_menu = XR_NULL_HANDLE, m_stickClick = XR_NULL_HANDLE;
        XrAction m_pad = XR_NULL_HANDLE, m_padClick = XR_NULL_HANDLE;   // round trackpads (WMR, Vive): top half = B, bottom = A
        XrAction m_haptic = XR_NULL_HANDLE;
        XrSpace m_gripSpace[2]{}, m_aimSpace[2]{};
        HandState m_hands[2];
        XrVector3f m_lastGrip[2]{};
        bool m_lastGripOk[2]{};
        std::wstring m_profile[2];

        PFN_xrStringToPath xrStringToPath_ = nullptr;
        PFN_xrPathToString xrPathToString_ = nullptr;
        PFN_xrCreateActionSet xrCreateActionSet_ = nullptr;
        PFN_xrDestroyActionSet xrDestroyActionSet_ = nullptr;
        PFN_xrCreateAction xrCreateAction_ = nullptr;
        PFN_xrSuggestInteractionProfileBindings xrSuggestInteractionProfileBindings_ = nullptr;
        PFN_xrAttachSessionActionSets xrAttachSessionActionSets_ = nullptr;
        PFN_xrCreateActionSpace xrCreateActionSpace_ = nullptr;
        PFN_xrDestroySpace xrDestroySpace_ = nullptr;
        PFN_xrLocateSpace xrLocateSpace_ = nullptr;
        PFN_xrSyncActions xrSyncActions_ = nullptr;
        PFN_xrGetActionStateFloat xrGetActionStateFloat_ = nullptr;
        PFN_xrGetActionStateBoolean xrGetActionStateBoolean_ = nullptr;
        PFN_xrGetActionStateVector2f xrGetActionStateVector2f_ = nullptr;
        PFN_xrGetActionStatePose xrGetActionStatePose_ = nullptr;
        PFN_xrApplyHapticFeedback xrApplyHapticFeedback_ = nullptr;
        PFN_xrGetCurrentInteractionProfile xrGetCurrentInteractionProfile_ = nullptr;
    };

    // ---- small maths on OpenXR poses (play space)
    XrVector3f Forward(XrPosef const& p);                       // the pose's -Z
    XrVector3f Rotate(XrQuaternionf q, XrVector3f v);
    XrVector3f RotateInverse(XrQuaternionf q, XrVector3f v);

    // ---- gun stock (PSVR Aim style) aiming
    struct GunSetup
    {
        int trigger = Right;                         // the hand on the trigger (rear of the stock)
        XrVector3f localAim{ 0.0f, 0.0f, -1.0f };    // the barrel's direction in the rear controller's aim frame (calibration)
        bool twoHanded = true;                       // front hand's grip button steadies the aim along both controllers
    };
    struct GunRay
    {
        bool valid = false, twoHanded = false;
        XrVector3f origin{}, dir{ 0.0f, 0.0f, -1.0f };   // play space
    };
    GunRay GunAim(Controllers const& c, GunSetup const& setup);
    // Calibration: point the gun where you look (headForward, play space); returns the new localAim
    // (or the old one when the trigger hand isn't tracked or the angle is beyond 60 degrees).
    XrVector3f CalibrateGun(Controllers const& c, GunSetup const& setup, XrVector3f headForward);
    // Kept in a small text file (LocalState\gun.txt) so calibration lasts between runs.
    bool SaveGun(GunSetup const& setup, bool on, std::wstring const& path);
    bool LoadGun(GunSetup& setup, bool& on, std::wstring const& path);
}

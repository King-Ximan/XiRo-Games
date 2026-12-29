// XiWorld - VR headset on a Windows PC through OpenXR (1.31, rebuilt on Lantern 1.8's headset in 1.37).
//
// The Xbox in Developer Mode has no headset runtime, so there the game keeps its 3D TV and glasses
// modes (side-by-side, top/bottom). On a PC, "headset on" (voice, H or
// Display settings) starts an OpenXR session: each eye is drawn straight into the headset with your
// head's real position and turn, while the TV or monitor keeps showing the normal view.
// 1.37 adds, from Lantern 1.8: recenter (where you face now becomes forward), a HUD panel floating in
// front of you (Gamebar, Display settings, the city menu and the readout, so menus work in the
// headset) and the hand controllers (Shared/XrControllers): point, grab and press with your hands.
//
// The OpenXR loader (openxr_loader.dll, Khronos, Apache 2.0, from the OpenXR.Loader NuGet package)
// is loaded only when the headset is turned on, so the app starts the same on a machine (or console)
// without it. It needs a runtime that serves store apps, such as Windows Mixed Reality; runtimes that
// only serve desktop programs report "no headset".
#pragma once

#include <string>
#include <vector>

#define XR_USE_PLATFORM_WIN32
#define XR_USE_GRAPHICS_API_D3D11
#define XR_NO_PROTOTYPES
#pragma warning(push, 0)
#include <openxr/openxr.h>
#include <openxr/openxr_platform.h>
#pragma warning(pop)

#include "XrControllers.h"

namespace XiWorld
{
    class XrHeadset
    {
    public:
        struct Eye
        {
            ID3D11RenderTargetView* rtv = nullptr;
            ID3D11DepthStencilView* dsv = nullptr;   // eyes only: XiWorld draws straight into the headset's picture
            D3D11_VIEWPORT viewport{};
            XrPosef pose{};
            XrFovf fov{};
        };

        // The HUD panel: where it floats in the recentered play space (metres; -Z is forward).
        static constexpr float HudX = 0.0f, HudY = -0.12f, HudZ = -1.7f;
        static constexpr float HudWidth = 1.9f;

        ~XrHeadset() { Stop(); }
        // hudW / hudH: the size of the HUD picture in pixels. False: Status() says why.
        bool Start(ID3D11Device* device, uint32_t hudW, uint32_t hudH);
        void Stop();
        bool Active() const { return m_instance != XR_NULL_HANDLE; }
        bool Running() const { return m_running; }
        // The session has the input (not paused behind the runtime's own menu).
        bool Focused() const { return m_running && m_state == XR_SESSION_STATE_FOCUSED; }
        // Hand controllers (1.37 / Sentinel 0.2): read each frame in BeginFrame, in the recentered play space.
        XiXr::Controllers& Input() { return m_input; }
        XiXr::Controllers const& Input() const { return m_input; }
        std::wstring const& Status() const { return m_status; }
        // True when the headset's pictures take sRGB colour: draw linear colour into them.
        bool SrgbTargets() const { return m_srgb; }
        // The largest eye picture, for sizing the game's own targets.
        uint32_t EyeWidth() const { return m_eyeW; }
        uint32_t EyeHeight() const { return m_eyeH; }
        float HudHeight() const { return HudWidth * static_cast<float>(m_hudH) / static_cast<float>(m_hudW ? m_hudW : 1); }

        // Where you face now becomes forward (applied at the start of the next frame).
        void Recenter() { if (Active()) m_recenter = true; }
        // The head (between the eyes) in the play space, from the newest frame. False before one.
        bool HeadPose(XrPosef& pose) const { pose = m_head; return m_headValid && m_running; }
        // An eye's field of view from the newest frame.
        bool ViewFov(int i, XrFovf& fov) const
        {
            if (!m_headValid || i < 0 || i >= static_cast<int>(m_views.size())) return false;
            fov = m_views[static_cast<size_t>(i)].fov;
            return true;
        }

        // Each frame while Active(): true when the headset wants a picture now. Then draw each eye
        // between AcquireEye and ReleaseEye, optionally the HUD between AcquireHud and ReleaseHud,
        // and call EndFrame.
        bool BeginFrame();
        int  EyeCount() const { return static_cast<int>(m_views.size()); }
        bool AcquireEye(int i, Eye& eye);
        void ReleaseEye(int i);
        bool AcquireHud(Eye& hud);
        void ReleaseHud(bool show);
        void EndFrame();

    private:
        bool Fail(std::wstring const& why);
        void PollEvents();
        void DestroySwapchains();
        bool MakeSpace(XrPosef const& pose, XrSpace& out);
        void ApplyRecenter();

        XiXr::Controllers m_input;
        std::vector<std::string> m_enabledExts;

        HMODULE m_loader = nullptr;
        PFN_xrGetInstanceProcAddr m_getProc = nullptr;
        template <typename T> bool Proc(const char* name, T& fn)
        {
            fn = nullptr;
            return m_getProc && XR_SUCCEEDED(m_getProc(m_instance, name, reinterpret_cast<PFN_xrVoidFunction*>(&fn))) && fn;
        }

        ID3D11Device* m_device = nullptr;
        XrInstance m_instance = XR_NULL_HANDLE;
        XrSystemId m_system = XR_NULL_SYSTEM_ID;
        XrSession m_session = XR_NULL_HANDLE;
        XrSpace m_baseSpace = XR_NULL_HANDLE;   // LOCAL: where the head was when the session started
        XrSpace m_space = XR_NULL_HANDLE;       // the base space moved by Recenter
        XrSpace m_viewSpace = XR_NULL_HANDLE;   // VIEW: follows the head
        XrSessionState m_state = XR_SESSION_STATE_UNKNOWN;
        XrEnvironmentBlendMode m_blend = XR_ENVIRONMENT_BLEND_MODE_OPAQUE;
        bool m_running = false, m_frameBegun = false, m_shouldRender = false, m_recenter = false;
        bool m_srgb = false, m_headValid = false, m_hudShown = false;
        XrTime m_displayTime = 0;
        XrPosef m_head{};
        uint32_t m_eyeW = 0, m_eyeH = 0, m_hudW = 0, m_hudH = 0;
        std::wstring m_status = L"off";

        struct Chain
        {
            XrSwapchain swapchain = XR_NULL_HANDLE;
            int32_t width = 0, height = 0;
            std::vector<winrt::com_ptr<ID3D11RenderTargetView>> rtvs;
            winrt::com_ptr<ID3D11DepthStencilView> dsv;
            uint32_t acquired = 0;
            bool holding = false;
        };
        bool MakeChain(Chain& c, int64_t format, int32_t width, int32_t height, bool depth);
        void FreeChain(Chain& c);
        std::vector<Chain> m_chains;
        Chain m_hud;
        std::vector<XrView> m_views;
        std::vector<XrCompositionLayerProjectionView> m_layerViews;

        PFN_xrDestroyInstance xrDestroyInstance_ = nullptr;
        PFN_xrGetSystem xrGetSystem_ = nullptr;
        PFN_xrCreateSession xrCreateSession_ = nullptr;
        PFN_xrDestroySession xrDestroySession_ = nullptr;
        PFN_xrBeginSession xrBeginSession_ = nullptr;
        PFN_xrEndSession xrEndSession_ = nullptr;
        PFN_xrPollEvent xrPollEvent_ = nullptr;
        PFN_xrWaitFrame xrWaitFrame_ = nullptr;
        PFN_xrBeginFrame xrBeginFrame_ = nullptr;
        PFN_xrEndFrame xrEndFrame_ = nullptr;
        PFN_xrLocateViews xrLocateViews_ = nullptr;
        PFN_xrLocateSpace xrLocateSpace_ = nullptr;
        PFN_xrCreateReferenceSpace xrCreateReferenceSpace_ = nullptr;
        PFN_xrDestroySpace xrDestroySpace_ = nullptr;
        PFN_xrEnumerateViewConfigurationViews xrEnumerateViewConfigurationViews_ = nullptr;
        PFN_xrEnumerateEnvironmentBlendModes xrEnumerateEnvironmentBlendModes_ = nullptr;
        PFN_xrEnumerateSwapchainFormats xrEnumerateSwapchainFormats_ = nullptr;
        PFN_xrCreateSwapchain xrCreateSwapchain_ = nullptr;
        PFN_xrDestroySwapchain xrDestroySwapchain_ = nullptr;
        PFN_xrEnumerateSwapchainImages xrEnumerateSwapchainImages_ = nullptr;
        PFN_xrAcquireSwapchainImage xrAcquireSwapchainImage_ = nullptr;
        PFN_xrWaitSwapchainImage xrWaitSwapchainImage_ = nullptr;
        PFN_xrReleaseSwapchainImage xrReleaseSwapchainImage_ = nullptr;
    };
}

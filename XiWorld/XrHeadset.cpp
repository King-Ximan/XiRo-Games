// XiWorld - VR headset through OpenXR (see XrHeadset.h).
#include "pch.h"
#include "XrHeadset.h"
#include <cstring>

namespace
{
    // Turn only (no tilt or roll): the part of a head pose that becomes "forward" when recentering.
    XrQuaternionf YawOnly(XrQuaternionf q)
    {
        // The head's forward (-Z) direction, flattened onto the floor.
        float fx = -2.0f * (q.x * q.z + q.w * q.y);
        float fz = -(1.0f - 2.0f * (q.x * q.x + q.y * q.y));
        float yaw = std::atan2(-fx, -fz);   // turn about +Y that takes -Z to (fx, fz)
        XrQuaternionf r{};
        r.x = 0.0f;
        r.y = std::sin(yaw * 0.5f);
        r.z = 0.0f;
        r.w = std::cos(yaw * 0.5f);
        return r;
    }
}

namespace XiWorld
{
    bool XrHeadset::Fail(std::wstring const& why)
    {
        Stop();
        m_status = why;
        XiCrash::EventW(L"PC headset did not start: %s", why.c_str());
        return false;
    }

    bool XrHeadset::MakeSpace(XrPosef const& pose, XrSpace& out)
    {
        XrReferenceSpaceCreateInfo rs{ XR_TYPE_REFERENCE_SPACE_CREATE_INFO };
        rs.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_LOCAL;
        rs.poseInReferenceSpace = pose;
        out = XR_NULL_HANDLE;
        if (XR_FAILED(xrCreateReferenceSpace_(m_session, &rs, &out))) { out = XR_NULL_HANDLE; return false; }
        return true;
    }

    bool XrHeadset::MakeChain(Chain& c, int64_t format, int32_t width, int32_t height, bool depth)
    {
        c.width = width;
        c.height = height;
        XrSwapchainCreateInfo sc{ XR_TYPE_SWAPCHAIN_CREATE_INFO };
        sc.usageFlags = XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT;
        sc.format = format;
        sc.sampleCount = 1;
        sc.width = static_cast<uint32_t>(width);
        sc.height = static_cast<uint32_t>(height);
        sc.faceCount = 1;
        sc.arraySize = 1;
        sc.mipCount = 1;
        if (XR_FAILED(xrCreateSwapchain_(m_session, &sc, &c.swapchain))) { c.swapchain = XR_NULL_HANDLE; return false; }
        uint32_t imageCount = 0;
        xrEnumerateSwapchainImages_(c.swapchain, 0, &imageCount, nullptr);
        if (imageCount == 0) return false;
        std::vector<XrSwapchainImageD3D11KHR> images(imageCount, { XR_TYPE_SWAPCHAIN_IMAGE_D3D11_KHR });
        if (XR_FAILED(xrEnumerateSwapchainImages_(c.swapchain, imageCount, &imageCount, reinterpret_cast<XrSwapchainImageBaseHeader*>(images.data()))))
            return false;
        for (auto const& img : images)
        {
            // The view uses the swapchain's own format: with an sRGB format the GPU encodes linear colour.
            D3D11_RENDER_TARGET_VIEW_DESC rd{};
            rd.Format = static_cast<DXGI_FORMAT>(format);
            rd.ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2D;
            winrt::com_ptr<ID3D11RenderTargetView> rtv;
            if (FAILED(m_device->CreateRenderTargetView(img.texture, &rd, rtv.put()))) return false;
            c.rtvs.push_back(rtv);
        }
        if (depth)
        {
            D3D11_TEXTURE2D_DESC dd{};
            dd.Width = static_cast<UINT>(width);
            dd.Height = static_cast<UINT>(height);
            dd.MipLevels = 1;
            dd.ArraySize = 1;
            dd.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
            dd.SampleDesc.Count = 1;
            dd.BindFlags = D3D11_BIND_DEPTH_STENCIL;
            winrt::com_ptr<ID3D11Texture2D> tex;
            if (FAILED(m_device->CreateTexture2D(&dd, nullptr, tex.put())) ||
                FAILED(m_device->CreateDepthStencilView(tex.get(), nullptr, c.dsv.put())))
                return false;
        }
        return true;
    }

    void XrHeadset::FreeChain(Chain& c)
    {
        c.rtvs.clear();
        c.dsv = nullptr;
        if (c.swapchain != XR_NULL_HANDLE && xrDestroySwapchain_) xrDestroySwapchain_(c.swapchain);
        c = Chain{};
    }

    bool XrHeadset::Start(ID3D11Device* device, uint32_t hudW, uint32_t hudH)
    {
        if (Active()) return true;
        XiCrash::Event("PC headset: starting OpenXR.");
        if (!device) return Fail(L"no graphics device");
        m_device = device;
        m_hudW = std::max<uint32_t>(16, hudW);
        m_hudH = std::max<uint32_t>(16, hudH);

        // The loader ships inside the package (or inside XiWorld.exe on the PC build); load it only now.
        if (!m_loader) m_loader = LoadBundledLibrary(L"openxr_loader.dll");
        if (!m_loader) return Fail(L"OpenXR loader missing");
        m_getProc = reinterpret_cast<PFN_xrGetInstanceProcAddr>(GetProcAddress(m_loader, "xrGetInstanceProcAddr"));
        if (!m_getProc) return Fail(L"OpenXR loader missing");

        PFN_xrEnumerateInstanceExtensionProperties enumExt = nullptr;
        PFN_xrCreateInstance createInstance = nullptr;
        if (!Proc("xrEnumerateInstanceExtensionProperties", enumExt) || !Proc("xrCreateInstance", createInstance))
            return Fail(L"OpenXR loader too old");

        uint32_t count = 0;
        if (XR_FAILED(enumExt(nullptr, 0, &count, nullptr)) || count == 0) return Fail(L"no OpenXR runtime (try Windows Mixed Reality)");
        std::vector<XrExtensionProperties> exts(count, { XR_TYPE_EXTENSION_PROPERTIES });
        enumExt(nullptr, count, &count, exts.data());
        bool d3d11 = false;
        for (auto const& e : exts) if (strcmp(e.extensionName, XR_KHR_D3D11_ENABLE_EXTENSION_NAME) == 0) d3d11 = true;
        if (!d3d11) return Fail(L"the OpenXR runtime has no Direct3D 11 support");

        // Direct3D 11, plus the extensions for more controllers (and hand tracking) that this runtime has.
        std::vector<const char*> enabled{ XR_KHR_D3D11_ENABLE_EXTENSION_NAME };
        m_enabledExts.clear();
        for (const char* want : XiXr::Controllers::OptionalExtensions())
            for (auto const& e : exts)
                if (strcmp(e.extensionName, want) == 0) { enabled.push_back(want); m_enabledExts.push_back(want); break; }
        XrInstanceCreateInfo ci{ XR_TYPE_INSTANCE_CREATE_INFO };
        strcpy_s(ci.applicationInfo.applicationName, "XiWorld");
        ci.applicationInfo.applicationVersion = 1;
        strcpy_s(ci.applicationInfo.engineName, "XiWorld");
        ci.applicationInfo.apiVersion = XR_MAKE_VERSION(1, 0, 0);
        ci.enabledExtensionCount = static_cast<uint32_t>(enabled.size());
        ci.enabledExtensionNames = enabled.data();
        if (XR_FAILED(createInstance(&ci, &m_instance))) { m_instance = XR_NULL_HANDLE; return Fail(L"no OpenXR runtime for store apps (try Windows Mixed Reality)"); }

        bool ok = Proc("xrDestroyInstance", xrDestroyInstance_) && Proc("xrGetSystem", xrGetSystem_) &&
                  Proc("xrCreateSession", xrCreateSession_) && Proc("xrDestroySession", xrDestroySession_) &&
                  Proc("xrBeginSession", xrBeginSession_) && Proc("xrEndSession", xrEndSession_) &&
                  Proc("xrPollEvent", xrPollEvent_) && Proc("xrWaitFrame", xrWaitFrame_) &&
                  Proc("xrBeginFrame", xrBeginFrame_) && Proc("xrEndFrame", xrEndFrame_) &&
                  Proc("xrLocateViews", xrLocateViews_) && Proc("xrLocateSpace", xrLocateSpace_) &&
                  Proc("xrCreateReferenceSpace", xrCreateReferenceSpace_) &&
                  Proc("xrDestroySpace", xrDestroySpace_) && Proc("xrEnumerateViewConfigurationViews", xrEnumerateViewConfigurationViews_) &&
                  Proc("xrEnumerateEnvironmentBlendModes", xrEnumerateEnvironmentBlendModes_) &&
                  Proc("xrEnumerateSwapchainFormats", xrEnumerateSwapchainFormats_) && Proc("xrCreateSwapchain", xrCreateSwapchain_) &&
                  Proc("xrDestroySwapchain", xrDestroySwapchain_) && Proc("xrEnumerateSwapchainImages", xrEnumerateSwapchainImages_) &&
                  Proc("xrAcquireSwapchainImage", xrAcquireSwapchainImage_) && Proc("xrWaitSwapchainImage", xrWaitSwapchainImage_) &&
                  Proc("xrReleaseSwapchainImage", xrReleaseSwapchainImage_);
        if (!ok) return Fail(L"the OpenXR runtime is missing functions");

        XrSystemGetInfo si{ XR_TYPE_SYSTEM_GET_INFO };
        si.formFactor = XR_FORM_FACTOR_HEAD_MOUNTED_DISPLAY;
        if (XR_FAILED(xrGetSystem_(m_instance, &si, &m_system))) return Fail(L"no headset found: plug it in and start its software");

        // The headset must be on the graphics card the game draws with.
        PFN_xrGetD3D11GraphicsRequirementsKHR reqFn = nullptr;
        if (!Proc("xrGetD3D11GraphicsRequirementsKHR", reqFn)) return Fail(L"the OpenXR runtime is missing functions");
        XrGraphicsRequirementsD3D11KHR req{ XR_TYPE_GRAPHICS_REQUIREMENTS_D3D11_KHR };
        if (XR_FAILED(reqFn(m_instance, m_system, &req))) return Fail(L"the headset's graphics check failed");
        if (device->GetFeatureLevel() < req.minFeatureLevel) return Fail(L"the graphics card is too old for the headset");
        {
            winrt::com_ptr<IDXGIDevice> dxgi;
            winrt::com_ptr<IDXGIAdapter> adapter;
            DXGI_ADAPTER_DESC desc{};
            if (SUCCEEDED(device->QueryInterface(IID_PPV_ARGS(dxgi.put()))) && SUCCEEDED(dxgi->GetAdapter(adapter.put())) &&
                SUCCEEDED(adapter->GetDesc(&desc)) &&
                (desc.AdapterLuid.LowPart != req.adapterLuid.LowPart || desc.AdapterLuid.HighPart != req.adapterLuid.HighPart))
                return Fail(L"the headset is on another graphics card than the game");
        }

        XrGraphicsBindingD3D11KHR binding{ XR_TYPE_GRAPHICS_BINDING_D3D11_KHR };
        binding.device = device;
        XrSessionCreateInfo sci{ XR_TYPE_SESSION_CREATE_INFO };
        sci.next = &binding;
        sci.systemId = m_system;
        if (XR_FAILED(xrCreateSession_(m_instance, &sci, &m_session))) { m_session = XR_NULL_HANDLE; return Fail(L"the headset session could not start"); }

        // LOCAL space: the origin is where your head was when the session started. Recenter moves it.
        XrPosef identity{};
        identity.orientation.w = 1.0f;
        if (!MakeSpace(identity, m_baseSpace) || !MakeSpace(identity, m_space)) return Fail(L"the headset space could not start");
        XrReferenceSpaceCreateInfo vs{ XR_TYPE_REFERENCE_SPACE_CREATE_INFO };
        vs.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_VIEW;
        vs.poseInReferenceSpace = identity;
        if (XR_FAILED(xrCreateReferenceSpace_(m_session, &vs, &m_viewSpace))) { m_viewSpace = XR_NULL_HANDLE; return Fail(L"the headset space could not start"); }

        // Hand controllers: optional, the headset still works without them (the gamepad and keyboard stay).
        if (!m_input.Create(m_instance, m_session, m_getProc, m_enabledExts))
            XiCrash::Event("PC headset: no hand controllers (the runtime refused the controller actions).");

        uint32_t blendCount = 0;
        xrEnumerateEnvironmentBlendModes_(m_instance, m_system, XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO, 0, &blendCount, nullptr);
        if (blendCount > 0)
        {
            std::vector<XrEnvironmentBlendMode> modes(blendCount);
            xrEnumerateEnvironmentBlendModes_(m_instance, m_system, XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO, blendCount, &blendCount, modes.data());
            m_blend = modes[0];
        }

        uint32_t viewCount = 0;
        xrEnumerateViewConfigurationViews_(m_instance, m_system, XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO, 0, &viewCount, nullptr);
        if (viewCount == 0) return Fail(L"the headset reported no eyes");
        std::vector<XrViewConfigurationView> configs(viewCount, { XR_TYPE_VIEW_CONFIGURATION_VIEW });
        xrEnumerateViewConfigurationViews_(m_instance, m_system, XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO, viewCount, &viewCount, configs.data());

        // XiWorld writes display-ready colour, so plain 8-bit first (sRGB only if that's all there is;
        // then the game's colours look a little washed out in the headset).
        uint32_t formatCount = 0;
        xrEnumerateSwapchainFormats_(m_session, 0, &formatCount, nullptr);
        std::vector<int64_t> formats(formatCount);
        if (formatCount) xrEnumerateSwapchainFormats_(m_session, formatCount, &formatCount, formats.data());
        int64_t format = 0;
        for (int64_t want : { static_cast<int64_t>(DXGI_FORMAT_R8G8B8A8_UNORM), static_cast<int64_t>(DXGI_FORMAT_B8G8R8A8_UNORM),
                              static_cast<int64_t>(DXGI_FORMAT_R8G8B8A8_UNORM_SRGB), static_cast<int64_t>(DXGI_FORMAT_B8G8R8A8_UNORM_SRGB) })
        {
            for (int64_t f : formats) if (f == want) { format = f; break; }
            if (format) break;
        }
        if (!format) return Fail(L"the headset offers no usable picture format");
        m_srgb = format == DXGI_FORMAT_R8G8B8A8_UNORM_SRGB || format == DXGI_FORMAT_B8G8R8A8_UNORM_SRGB;

        m_chains.resize(viewCount);
        m_eyeW = m_eyeH = 0;
        for (uint32_t i = 0; i < viewCount; ++i)
        {
            int32_t w = static_cast<int32_t>(std::min<uint32_t>(configs[i].recommendedImageRectWidth, 2048));
            int32_t h = static_cast<int32_t>(std::min<uint32_t>(configs[i].recommendedImageRectHeight, 2048));
            if (w <= 0 || h <= 0) return Fail(L"the headset reported no picture size");
            if (!MakeChain(m_chains[i], format, w, h, true)) return Fail(L"the headset picture could not be made");
            m_eyeW = std::max(m_eyeW, static_cast<uint32_t>(w));
            m_eyeH = std::max(m_eyeH, static_cast<uint32_t>(h));
        }
        // The HUD panel is optional: without it the game still plays, the HUD stays on the monitor.
        if (!MakeChain(m_hud, format, static_cast<int32_t>(m_hudW), static_cast<int32_t>(m_hudH), false))
        {
            FreeChain(m_hud);
            XiCrash::Event("PC headset: no HUD panel (the runtime refused a second picture).");
        }

        m_views.assign(viewCount, { XR_TYPE_VIEW });
        m_layerViews.assign(viewCount, { XR_TYPE_COMPOSITION_LAYER_PROJECTION_VIEW });
        m_headValid = false;
        m_recenter = false;
        m_status = L"waiting for the headset";
        XiCrash::Event("PC headset: session made, %u x %u per eye, %s colour.", m_eyeW, m_eyeH, m_srgb ? "sRGB" : "8-bit");
        return true;
    }

    void XrHeadset::DestroySwapchains()
    {
        for (auto& c : m_chains) FreeChain(c);
        m_chains.clear();
        FreeChain(m_hud);
    }

    void XrHeadset::Stop()
    {
        if (m_frameBegun) EndFrame();
        m_input.Destroy();
        DestroySwapchains();
        for (XrSpace* s : { &m_space, &m_baseSpace, &m_viewSpace })
        {
            if (*s != XR_NULL_HANDLE && xrDestroySpace_) xrDestroySpace_(*s);
            *s = XR_NULL_HANDLE;
        }
        if (m_session != XR_NULL_HANDLE && xrDestroySession_) xrDestroySession_(m_session);
        m_session = XR_NULL_HANDLE;
        if (m_instance != XR_NULL_HANDLE && xrDestroyInstance_) xrDestroyInstance_(m_instance);
        m_instance = XR_NULL_HANDLE;
        m_system = XR_NULL_SYSTEM_ID;
        m_running = false;
        m_headValid = false;
        m_recenter = false;
        m_hudShown = false;
        m_state = XR_SESSION_STATE_UNKNOWN;
        m_views.clear();
        m_layerViews.clear();
        m_device = nullptr;
        m_status = L"off";
    }

    void XrHeadset::PollEvents()
    {
        XrEventDataBuffer e{ XR_TYPE_EVENT_DATA_BUFFER };
        while (Active() && xrPollEvent_(m_instance, &e) == XR_SUCCESS)
        {
            if (e.type == XR_TYPE_EVENT_DATA_INSTANCE_LOSS_PENDING) { Fail(L"the headset runtime closed"); return; }
            if (e.type == XR_TYPE_EVENT_DATA_INTERACTION_PROFILE_CHANGED) m_input.RefreshProfiles();
            if (e.type == XR_TYPE_EVENT_DATA_SESSION_STATE_CHANGED)
            {
                auto const& s = *reinterpret_cast<XrEventDataSessionStateChanged*>(&e);
                m_state = s.state;
                switch (s.state)
                {
                case XR_SESSION_STATE_READY:
                {
                    XrSessionBeginInfo bi{ XR_TYPE_SESSION_BEGIN_INFO };
                    bi.primaryViewConfigurationType = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
                    if (XR_SUCCEEDED(xrBeginSession_(m_session, &bi))) { m_running = true; m_status = L"on"; XiCrash::Event("PC headset: running."); }
                    break;
                }
                case XR_SESSION_STATE_STOPPING:
                    xrEndSession_(m_session);
                    m_running = false;
                    m_status = L"paused (headset off your head?)";
                    XiCrash::Event("PC headset: paused by the runtime.");
                    break;
                case XR_SESSION_STATE_EXITING:
                case XR_SESSION_STATE_LOSS_PENDING:
                    Fail(L"the headset session ended");
                    return;
                default: break;
                }
            }
            e = { XR_TYPE_EVENT_DATA_BUFFER };
        }
    }

    void XrHeadset::ApplyRecenter()
    {
        m_recenter = false;
        // Where the head is now, in the space the session started with.
        XrSpaceLocation loc{ XR_TYPE_SPACE_LOCATION };
        if (XR_FAILED(xrLocateSpace_(m_viewSpace, m_baseSpace, m_displayTime, &loc))) return;
        const XrSpaceLocationFlags need = XR_SPACE_LOCATION_ORIENTATION_VALID_BIT | XR_SPACE_LOCATION_POSITION_VALID_BIT;
        if ((loc.locationFlags & need) != need) return;
        XrPosef pose{};
        pose.orientation = YawOnly(loc.pose.orientation);
        pose.position = loc.pose.position;
        XrSpace fresh = XR_NULL_HANDLE;
        if (!MakeSpace(pose, fresh)) return;
        if (m_space != XR_NULL_HANDLE) xrDestroySpace_(m_space);
        m_space = fresh;
        XiCrash::Event("PC headset: recentered.");
    }

    bool XrHeadset::BeginFrame()
    {
        if (!Active()) return false;
        PollEvents();
        if (!m_running) return false;
        XrFrameWaitInfo wi{ XR_TYPE_FRAME_WAIT_INFO };
        XrFrameState fs{ XR_TYPE_FRAME_STATE };
        if (XR_FAILED(xrWaitFrame_(m_session, &wi, &fs))) return false;
        XrFrameBeginInfo bi{ XR_TYPE_FRAME_BEGIN_INFO };
        if (XR_FAILED(xrBeginFrame_(m_session, &bi))) return false;
        m_frameBegun = true;
        m_hudShown = false;
        for (auto& lv : m_layerViews) lv.subImage.swapchain = XR_NULL_HANDLE;   // filled as each eye is drawn
        m_displayTime = fs.predictedDisplayTime;
        m_shouldRender = fs.shouldRender == XR_TRUE;
        if (m_recenter) ApplyRecenter();
        // Both hands, at the time this frame will be seen, in the (recentered) play space.
        m_input.Sync(m_space, m_displayTime, m_state == XR_SESSION_STATE_FOCUSED,
                     fs.predictedDisplayPeriod > 0 ? static_cast<float>(fs.predictedDisplayPeriod) * 1.0e-9f : 1.0f / 90.0f);
        if (m_shouldRender)
        {
            XrViewLocateInfo li{ XR_TYPE_VIEW_LOCATE_INFO };
            li.viewConfigurationType = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
            li.displayTime = m_displayTime;
            li.space = m_space;
            XrViewState vs{ XR_TYPE_VIEW_STATE };
            uint32_t n = 0;
            if (XR_FAILED(xrLocateViews_(m_session, &li, &vs, static_cast<uint32_t>(m_views.size()), &n, m_views.data())) ||
                (vs.viewStateFlags & XR_VIEW_STATE_ORIENTATION_VALID_BIT) == 0 || n == 0)
                m_shouldRender = false;
            else
            {
                // The head: between the eyes, looking where the first eye looks.
                XrVector3f p{};
                for (uint32_t i = 0; i < n; ++i) { p.x += m_views[i].pose.position.x; p.y += m_views[i].pose.position.y; p.z += m_views[i].pose.position.z; }
                float inv = 1.0f / static_cast<float>(n);
                m_head.position = { p.x * inv, p.y * inv, p.z * inv };
                m_head.orientation = m_views[0].pose.orientation;
                m_headValid = true;
            }
        }
        if (!m_shouldRender) { EndFrame(); return false; }
        return true;
    }

    bool XrHeadset::AcquireEye(int i, Eye& eye)
    {
        if (i < 0 || i >= static_cast<int>(m_chains.size())) return false;
        Chain& c = m_chains[i];
        XrSwapchainImageAcquireInfo ai{ XR_TYPE_SWAPCHAIN_IMAGE_ACQUIRE_INFO };
        if (XR_FAILED(xrAcquireSwapchainImage_(c.swapchain, &ai, &c.acquired))) return false;
        c.holding = true;
        XrSwapchainImageWaitInfo wi{ XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO };
        wi.timeout = XR_INFINITE_DURATION;
        if (XR_FAILED(xrWaitSwapchainImage_(c.swapchain, &wi)) || c.acquired >= c.rtvs.size()) { ReleaseEye(i); return false; }
        eye.rtv = c.rtvs[c.acquired].get();
        eye.dsv = c.dsv.get();
        eye.viewport = { 0.0f, 0.0f, static_cast<float>(c.width), static_cast<float>(c.height), 0.0f, 1.0f };
        eye.pose = m_views[i].pose;
        eye.fov = m_views[i].fov;

        XrCompositionLayerProjectionView& lv = m_layerViews[i];
        lv = { XR_TYPE_COMPOSITION_LAYER_PROJECTION_VIEW };
        lv.pose = m_views[i].pose;
        lv.fov = m_views[i].fov;
        lv.subImage.swapchain = c.swapchain;
        lv.subImage.imageRect.extent = { c.width, c.height };
        return true;
    }

    void XrHeadset::ReleaseEye(int i)
    {
        if (i < 0 || i >= static_cast<int>(m_chains.size()) || !m_chains[i].holding) return;
        XrSwapchainImageReleaseInfo ri{ XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO };
        xrReleaseSwapchainImage_(m_chains[i].swapchain, &ri);
        m_chains[i].holding = false;
    }

    bool XrHeadset::AcquireHud(Eye& hud)
    {
        if (m_hud.swapchain == XR_NULL_HANDLE || !m_frameBegun) return false;
        XrSwapchainImageAcquireInfo ai{ XR_TYPE_SWAPCHAIN_IMAGE_ACQUIRE_INFO };
        if (XR_FAILED(xrAcquireSwapchainImage_(m_hud.swapchain, &ai, &m_hud.acquired))) return false;
        m_hud.holding = true;
        XrSwapchainImageWaitInfo wi{ XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO };
        wi.timeout = XR_INFINITE_DURATION;
        if (XR_FAILED(xrWaitSwapchainImage_(m_hud.swapchain, &wi)) || m_hud.acquired >= m_hud.rtvs.size()) { ReleaseHud(false); return false; }
        hud.rtv = m_hud.rtvs[m_hud.acquired].get();
        hud.viewport = { 0.0f, 0.0f, static_cast<float>(m_hud.width), static_cast<float>(m_hud.height), 0.0f, 1.0f };
        return true;
    }

    void XrHeadset::ReleaseHud(bool show)
    {
        if (!m_hud.holding) return;
        XrSwapchainImageReleaseInfo ri{ XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO };
        xrReleaseSwapchainImage_(m_hud.swapchain, &ri);
        m_hud.holding = false;
        m_hudShown = show;
    }

    void XrHeadset::EndFrame()
    {
        if (!m_frameBegun || m_session == XR_NULL_HANDLE) { m_frameBegun = false; return; }
        m_frameBegun = false;
        for (int i = 0; i < static_cast<int>(m_chains.size()); ++i) ReleaseEye(i);
        ReleaseHud(m_hudShown);

        XrCompositionLayerProjection layer{ XR_TYPE_COMPOSITION_LAYER_PROJECTION };
        layer.space = m_space;
        layer.viewCount = static_cast<uint32_t>(m_layerViews.size());
        layer.views = m_layerViews.data();

        // The HUD panel floats in front of where you faced at the last recenter.
        XrCompositionLayerQuad quad{ XR_TYPE_COMPOSITION_LAYER_QUAD };
        quad.layerFlags = XR_COMPOSITION_LAYER_BLEND_TEXTURE_SOURCE_ALPHA_BIT;   // see-through, premultiplied
        quad.space = m_space;
        quad.eyeVisibility = XR_EYE_VISIBILITY_BOTH;
        quad.subImage.swapchain = m_hud.swapchain;
        quad.subImage.imageRect.extent = { m_hud.width, m_hud.height };
        quad.pose.orientation.w = 1.0f;
        quad.pose.position = { HudX, HudY, HudZ };
        quad.size = { HudWidth, HudHeight() };

        // Only whole pictures go to the headset: the world if every eye was drawn, the HUD if it was.
        bool allEyes = !m_layerViews.empty();
        for (auto const& lv : m_layerViews) if (lv.subImage.swapchain == XR_NULL_HANDLE) allEyes = false;
        const XrCompositionLayerBaseHeader* layers[2] = {};
        uint32_t layerCount = 0;
        if (m_shouldRender && allEyes) layers[layerCount++] = reinterpret_cast<XrCompositionLayerBaseHeader*>(&layer);
        if (m_shouldRender && m_hudShown && m_hud.swapchain != XR_NULL_HANDLE) layers[layerCount++] = reinterpret_cast<XrCompositionLayerBaseHeader*>(&quad);
        XrFrameEndInfo ei{ XR_TYPE_FRAME_END_INFO };
        ei.displayTime = m_displayTime;
        ei.environmentBlendMode = m_blend;
        ei.layerCount = layerCount;
        ei.layers = layerCount ? layers : nullptr;
        xrEndFrame_(m_session, &ei);
        m_shouldRender = false;
        m_hudShown = false;
    }
}

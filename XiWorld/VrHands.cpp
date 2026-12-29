// XiWorld 1.37 - hand controllers in the PC VR headset (OpenXR, Shared/XrControllers).
//
// Your hands are XiRo's hands:
//  - Xi World: the grip button picks up what is at your hand (or what your pointer points at, up to
//    8 m), it follows your hand, and letting go drops it, or throws it as fast as your hand moved.
//    The trigger throws a ninja star along that hand's pointer (it still curves to a target or animal
//    the pointer is on). The buttons and sticks work like the controller's (see MergeVrPad).
//  - Menus (Gamebar, Display settings, Reset XiWorld?, the city menu) float on a panel in front of
//    you: point at a row and pull the trigger, or use the stick and A / B.
// The gun stock (two controllers held as one rifle, PSVR Aim style) aims the ninja stars from the
// rear hand toward the front hand while the front hand holds its grip button.
//
// Nothing here runs on the Xbox: Developer Mode has no headset runtime. There the controller,
// keyboard and mouse and voice work as before.
#include "pch.h"
#include "Renderer.h"
#include "XrCopyPS.h"

using namespace DirectX;
using namespace winrt;
using namespace winrt::Windows::Gaming::Input;

namespace
{
    struct CopyConstants   // same size as Graphics.cpp's PostConstants (the shared post constant buffer)
    {
        XMFLOAT4 params;   // x = 1: turn display colour into linear (sRGB headset), y = 1: keep alpha (HUD)
        XMFLOAT4 unused;
    };

    XMMATRIX PoseMatrix(XrPosef const& p)
    {
        XMVECTOR q = XMVectorSet(p.orientation.x, p.orientation.y, p.orientation.z, p.orientation.w);
        return XMMatrixRotationQuaternion(q) * XMMatrixTranslation(p.position.x, p.position.y, p.position.z);
    }

    constexpr float SnapTurn = 0.5236f;   // 30 degrees
    constexpr float HoldReach = 8.0f;     // the pointer picks things up this far away
}

namespace XiWorld
{
    // ------------------------------------------------------------------ headset on, recenter, HUD panel
    std::wstring Renderer::RecenterHeadset()
    {
        if (!m_xr.Active()) return L"";
        m_xr.Recenter();
        return L"Recentered. Forward is where you face now.";
    }

    bool Renderer::HeadsetHudWanted() const
    {
        return m_gamebar || m_settings || m_cityMenu || m_resetConfirm || DeleteTarget() >= 0 ||
               m_actionLabelTime > 0.0f || XiCrash::Notice() != nullptr || HeadsetBrowser();
    }

    void Renderer::ReleaseHeadsetHud()
    {
        m_xrHudBitmap = nullptr;
        m_xrHudSrv = nullptr;
        m_vrWebBitmap = nullptr;   // 1.38: the browser's page picture is made again from the next one
        m_vrWebW = m_vrWebH = 0;
        m_vrWebSerial = 0xFFFFFFFFu;
    }

    void Renderer::CreateHeadsetHud()
    {
        ReleaseHeadsetHud();
        if (!m_xrCopyPS) check_hresult(m_device->CreatePixelShader(g_XrCopyPS, sizeof(g_XrCopyPS), nullptr, m_xrCopyPS.put()));
        D3D11_TEXTURE2D_DESC td{};
        td.Width = XrHudW;
        td.Height = XrHudH;
        td.MipLevels = td.ArraySize = 1;
        td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        td.SampleDesc.Count = 1;
        td.Usage = D3D11_USAGE_DEFAULT;
        td.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
        com_ptr<ID3D11Texture2D> tex;
        check_hresult(m_device->CreateTexture2D(&td, nullptr, tex.put()));
        check_hresult(m_device->CreateShaderResourceView(tex.get(), nullptr, m_xrHudSrv.put()));
        com_ptr<IDXGISurface> surface = tex.as<IDXGISurface>();
        D2D1_BITMAP_PROPERTIES1 props = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_TARGET,
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96.0f, 96.0f);
        check_hresult(m_d2dContext->CreateBitmapFromDxgiSurface(surface.get(), &props, m_xrHudBitmap.put()));
    }

    void Renderer::DrawHeadsetHud()
    {
        if (!m_xrHudBitmap || !m_xrHudSrv || !m_xrCopyPS || !m_d2dContext || !HeadsetHudWanted()) return;
        XrHeadset::Eye hud;
        if (!m_xr.AcquireHud(hud)) return;

        // The same readout and menus as the screen, scaled onto a see-through panel.
        m_d2dContext->SetTarget(m_xrHudBitmap.get());
        m_d2dContext->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);   // ClearType needs a solid background
        m_d2dContext->BeginDraw();
        m_d2dContext->Clear(D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f));
        m_d2dContext->SetTransform(D2D1::Matrix3x2F::Scale(D2D1::SizeF(static_cast<float>(XrHudW) / static_cast<float>(std::max<UINT>(1, m_width)),
                                                                      static_cast<float>(XrHudH) / static_cast<float>(std::max<UINT>(1, m_height)))));
        if (HeadsetBrowser()) DrawHeadsetBrowser();   // 1.38: the web page on the panel (BrowserXr.cpp)
        else DrawHudPanel();
        if (m_hudPointer)
        {
            // Where the pointer is on the panel.
            D2D1_ELLIPSE dot = D2D1::Ellipse(D2D1::Point2F(m_hudPx, m_hudPy), 9.0f, 9.0f);
            m_d2dContext->FillEllipse(dot, m_accentBrush.get());
        }
        m_d2dContext->SetTransform(D2D1::Matrix3x2F::Identity());
        HRESULT hr = m_d2dContext->EndDraw();
        m_d2dContext->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_DEFAULT);
        m_d2dContext->SetTarget(m_d2dTarget.get());
        if (FAILED(hr)) { m_xr.ReleaseHud(false); return; }

        // Into the headset's picture.
        m_context->IASetInputLayout(nullptr);
        m_context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        m_context->VSSetShader(m_postVS.get(), nullptr, 0);
        m_context->RSSetState(m_rasterizer.get());
        float blendFactor[4] = { 0, 0, 0, 0 };
        m_context->OMSetBlendState(nullptr, blendFactor, 0xFFFFFFFF);
        m_context->OMSetDepthStencilState(nullptr, 0);
        ID3D11SamplerState* clamp = m_linearClamp.get();
        m_context->PSSetSamplers(0, 1, &clamp);
        ID3D11Buffer* cb = m_postCB.get();
        m_context->PSSetConstantBuffers(0, 1, &cb);
        CopyConstants c{ XMFLOAT4(m_xr.SrgbTargets() ? 1.0f : 0.0f, 1.0f, 0.0f, 0.0f), XMFLOAT4(0, 0, 0, 0) };
        m_context->UpdateSubresource(m_postCB.get(), 0, nullptr, &c, 0, 0);
        m_context->OMSetRenderTargets(1, &hud.rtv, nullptr);
        m_context->RSSetViewports(1, &hud.viewport);
        m_context->PSSetShader(m_xrCopyPS.get(), nullptr, 0);
        ID3D11ShaderResourceView* src = m_xrHudSrv.get();
        m_context->PSSetShaderResources(0, 1, &src);
        m_context->Draw(3, 0);
        ID3D11ShaderResourceView* none[2] = { nullptr, nullptr };
        m_context->PSSetShaderResources(0, 2, none);
        m_context->IASetInputLayout(m_inputLayout.get());
        m_context->VSSetShader(m_vertexShader.get(), nullptr, 0);
        m_context->PSSetShader(m_pixelShader.get(), nullptr, 0);
        ID3D11Buffer* scene = m_constantBuffer.get();
        m_context->VSSetConstantBuffers(0, 1, &scene);
        m_context->PSSetConstantBuffers(0, 1, &scene);
        ID3D11SamplerState* sampler = m_sampler.get();
        m_context->PSSetSamplers(0, 1, &sampler);
        m_xr.ReleaseHud(true);
    }

    bool Renderer::HudHover(D2D1_RECT_F const& r) const
    {
        return m_hudPointer && m_hudPx >= r.left && m_hudPx <= r.right && m_hudPy >= r.top && m_hudPy <= r.bottom;
    }

    // ------------------------------------------------------------------ hands each frame
    void Renderer::ReleaseVrHold(bool throwIt)
    {
        int h = m_vrHoldHand;
        m_vrHoldHand = -1;
        if (m_held < 0 || m_held >= static_cast<int>(m_objects.size())) return;
        auto& o = m_objects[m_held];
        o.held = false;
        XMFLOAT3 v = (h >= 0 && throwIt) ? m_vr[h].velocity : XMFLOAT3(0, 0, 0);
        float speed = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
        if (speed > 2.0f)
        {
            // Thrown: a little stronger than the hand, like XiRo's arm, and lighter things fly further.
            float k = std::min(1.6f, 25.0f / speed) / std::sqrt(std::max(1.0f, o.mass * 0.5f));
            o.velocity = XMFLOAT3(v.x * k, v.y * k, v.z * k);
            o.gravity = o.gravity || o.hologram;
            o.extraSpin += 2.0f / std::max(1.0f, o.mass);
            m_actionLabel = L"Thrown";
            m_audio.Play(Sound::Throw);
        }
        else
        {
            o.velocity = XMFLOAT3(0, 0, 0);
            m_actionLabel = L"Dropped";
        }
        m_actionLabelTime = 1.0f;
        m_held = -1;
    }

    void Renderer::UpdateVrHands(float dt)
    {
        (void)dt;
        bool live = m_xr.Running() && m_xr.Input().Ready() && m_xrBaseOk;
        if (!live)
        {
            if (m_vrHoldHand >= 0) ReleaseVrHold(false);
            m_vr[0].on = m_vr[1].on = false;
            m_vrAim = false;
            m_hudPointer = false;
            m_web.SetCapture(false);
            m_vrWebHand = -1;
            return;
        }
        auto& input = m_xr.Input();
        XMMATRIX base = XMLoadFloat4x4(&m_xrBase);
        for (int h = 0; h < 2; ++h)
        {
            XiXr::HandState const& s = input.Hand(h);
            VrHand& v = m_vr[h];
            v.on = s.active && s.gripValid;
            if (!v.on) continue;
            XMMATRIX grip = PoseMatrix(s.grip) * base;
            XMStoreFloat4x4(&v.gripWorld, grip);
            XMStoreFloat3(&v.grip, grip.r[3]);
            XMMATRIX aim = PoseMatrix(s.aim) * base;
            XMStoreFloat3(&v.aimFrom, aim.r[3]);
            XMStoreFloat3(&v.aimDir, XMVector3Normalize(XMVector3TransformNormal(XMVectorSet(0, 0, -1, 0), aim)));
            XMStoreFloat3(&v.velocity, XMVector3TransformNormal(XMVectorSet(s.gripVelocity.x, s.gripVelocity.y, s.gripVelocity.z, 0), base));
            v.laser = 0.35f;
            v.laserHot = false;
        }
        int pointer = m_vr[1].on ? 1 : (m_vr[0].on ? 0 : -1);

        // Gun stock: the rear hand's pointer, or from the rear hand toward the front hand.
        m_vrGun = XiXr::GunRay{};
        if (m_vrGunStock)
        {
            m_vrGun = XiXr::GunAim(input, m_vrGunSetup);
            if (m_vrGun.valid)
            {
                XMVECTOR o = XMVector3TransformCoord(XMVectorSet(m_vrGun.origin.x, m_vrGun.origin.y, m_vrGun.origin.z, 1), base);
                XMVECTOR d = XMVector3Normalize(XMVector3TransformNormal(XMVectorSet(m_vrGun.dir.x, m_vrGun.dir.y, m_vrGun.dir.z, 0), base));
                int h = m_vrGunSetup.trigger;
                if (m_vr[h].on) { XMStoreFloat3(&m_vr[h].aimFrom, o); XMStoreFloat3(&m_vr[h].aimDir, d); }
            }
        }

        // ---- 1.38: the web browser on the panel (over Xi World)
        if (m_web.IsOpen())
        {
            m_vrAim = false;
            if (m_vrHoldHand >= 0) ReleaseVrHold(false);
            UpdateVrBrowser(dt);
            return;
        }
        m_web.SetCapture(false);
        m_vrWebHand = -1;


        // ---- menus on the HUD panel: the pointer that touches the panel picks rows
        bool menu = m_gamebar || m_settings || m_cityMenu || m_resetConfirm;
        m_hudPointer = false;
        if (menu)
        {
            m_vrAim = false;
            for (int h : { 1, 0 })
            {
                XiXr::HandState const& s = input.Hand(h);
                float px = 0.0f, py = 0.0f, t = 0.0f;
                if (!HudPoint(h, px, py, t)) continue;
                if (px < 0.0f || px > static_cast<float>(m_width) || py < 0.0f || py > static_cast<float>(m_height)) continue;
                m_hudPointer = true;
                m_hudPx = px;
                m_hudPy = py;
                m_vr[h].laser = t;
                m_vr[h].laserHot = true;
                if (s.triggerPressed) input.Buzz(h, 0.4f, 0.03f);
                break;
            }
            return;
        }

        // ---- Xi World
        // Snap turn with the right stick (smooth turning in a headset makes many people feel sick).
        float rx = input.Hand(XiXr::Right).stick.x;
        if (std::fabs(rx) < 0.35f) m_vrSnapReady = true;
        else if (m_vrSnapReady && std::fabs(rx) > 0.7f) { m_yaw += rx > 0.0f ? SnapTurn : -SnapTurn; m_vrSnapReady = false; }

        // What each pointer is on (a carryable thing, a target or an animal).
        auto pointedAt = [&](int h, float& dist)
        {
            int best = -1;
            dist = 25.0f;
            XMVECTOR o = XMLoadFloat3(&m_vr[h].aimFrom), d = XMLoadFloat3(&m_vr[h].aimDir);
            for (int i = 0; i < static_cast<int>(m_objects.size()); ++i)
            {
                auto const& obj = m_objects[i];
                if (obj.isStatic && obj.kind != ObjectKind::Store) continue;
                if (obj.respawn > 0.0f || static_cast<int>(i) == m_held) continue;
                XMVECTOR c = ObjectCenter(obj);
                float r = std::min(obj.radius, 3.0f);
                XMVECTOR oc = XMVectorSubtract(o, c);
                float b = XMVectorGetX(XMVector3Dot(oc, d));
                float cc = XMVectorGetX(XMVector3Dot(oc, oc)) - r * r;
                float disc = b * b - cc;
                if (disc < 0.0f) continue;
                float t = -b - std::sqrt(disc);
                if (t < 0.0f) t = 0.0f;
                if (t < dist && -b > 0.0f) { dist = t; best = i; }
            }
            return best;
        };

        for (int h = 0; h < 2; ++h)
        {
            if (!m_vr[h].on) continue;
            XiXr::HandState const& s = input.Hand(h);
            float dist = 0.0f;
            int at = pointedAt(h, dist);
            if (at >= 0)
            {
                auto const& obj = m_objects[at];
                bool usable = Carryable(obj) || obj.kind == ObjectKind::Store || obj.kind == ObjectKind::Target || obj.kind == ObjectKind::Animal;
                m_vr[h].laser = dist;
                m_vr[h].laserHot = usable;
            }
            else m_vr[h].laser = 3.0f;

            // Grip button: pick up what is at the hand, else what the pointer is on (close enough).
            // With the gun stock, the front hand's grip button steadies the stock instead.
            bool frontHand = m_vrGunStock && h != m_vrGunSetup.trigger;
            if (s.squeezePressed && m_vrHoldHand < 0 && !frontHand)
            {
                int pick = -1;
                float bestD = 1e9f;
                XMVECTOR hand = XMLoadFloat3(&m_vr[h].grip);
                for (int i = 0; i < static_cast<int>(m_objects.size()); ++i)
                {
                    auto const& obj = m_objects[i];
                    if (!Carryable(obj) && obj.kind != ObjectKind::Store) continue;
                    float d = XMVectorGetX(XMVector3Length(XMVectorSubtract(ObjectCenter(obj), hand))) - std::min(obj.radius, 3.0f);
                    if (d < 0.3f && d < bestD) { bestD = d; pick = i; }
                }
                if (pick < 0 && at >= 0 && dist < HoldReach) pick = at;
                if (pick >= 0 && m_held >= 0 && pick != m_held) pick = -1;   // the controller already holds something
                if (pick >= 0 && m_objects[pick].kind == ObjectKind::Store)
                {
                    // The store hands XiRo a fresh fruit.
                    pick = SpawnFruit(m_vr[h].grip, static_cast<int>(Random01() * 4.99f));
                    m_actionLabel = L"Took a fruit from the store";
                }
                else if (pick >= 0 && !Carryable(m_objects[pick])) pick = -1;
                else if (pick >= 0) m_actionLabel = L"Picked up";
                if (pick >= 0)
                {
                    auto& o = m_objects[pick];
                    m_held = pick;
                    o.held = true;
                    o.velocity = XMFLOAT3(0, 0, 0);
                    o.tipAngle = 0.0f;
                    o.tipVel = 0.0f;
                    m_vrHoldHand = h;
                    m_actionLabelTime = 1.0f;
                    m_audio.Play(Sound::Pickup);
                    input.Buzz(h, 0.6f, 0.05f);
                }
            }
            else if (s.squeezeReleased && m_vrHoldHand == h)
            {
                ReleaseVrHold(true);
                input.Buzz(h, 0.3f, 0.03f);
            }

            // Trigger: a ninja star along this hand's pointer (not while riding or holding something).
            if (s.triggerPressed && m_vrHoldHand < 0 && m_held < 0 && !m_riding)
            {
                m_vrAim = true;
                m_vrAimFrom = m_vr[h].aimFrom;
                m_vrAimDir = m_vr[h].aimDir;
                UpdateAim();
                ThrowStar();
                input.Buzz(h, 0.35f, 0.03f);
            }
        }
        if (m_vrHoldHand >= 0 && (!m_vr[m_vrHoldHand].on || m_held < 0)) ReleaseVrHold(false);

        // The aim (homing lock, the aim point) follows the pointer of the hand that isn't holding.
        int aimHand = pointer;
        if (m_vrHoldHand >= 0 && m_vr[1 - m_vrHoldHand].on) aimHand = 1 - m_vrHoldHand;
        if (m_vrGunStock && m_vr[m_vrGunSetup.trigger].on) aimHand = m_vrGunSetup.trigger;
        m_vrAim = aimHand >= 0;
        if (m_vrAim) { m_vrAimFrom = m_vr[aimHand].aimFrom; m_vrAimDir = m_vr[aimHand].aimDir; }
    }

    // Where a held object floats in a VR hand: just in front of the palm.
    bool Renderer::VrHoldPoint(SceneObject const& o, XMVECTOR& point) const
    {
        if (m_vrHoldHand < 0 || !m_vr[m_vrHoldHand].on || !o.held) return false;
        VrHand const& v = m_vr[m_vrHoldHand];
        float out = std::min(o.radius, 1.5f) * 0.8f + 0.04f;
        point = XMVectorAdd(XMLoadFloat3(&v.grip), XMVectorScale(XMLoadFloat3(&v.aimDir), out));
        return true;
    }

    // ------------------------------------------------------------------ buttons and sticks
    // The VR controllers become a game controller for everything that uses one, mapped by what is open:
    //  Xi World  right A jump, B crouch; left X fly (hold: sword), Y first / third person (hold: Gamebar);
    //            menu reset; left stick walks where you look; stick clicks sprint / delete.
    //  Menus     trigger or A chooses, B or grip button goes back, either stick moves.
    void Renderer::MergeVrPad(GamepadReading& r, bool& pad)
    {
        if (!m_xr.Running() || !m_xr.Input().Ready() || !m_xr.Input().Any()) return;
        auto const& L = m_xr.Input().Hand(XiXr::Left);
        auto const& R = m_xr.Input().Hand(XiXr::Right);
        pad = true;
        auto add = [&](bool on, GamepadButtons b) { if (on) r.Buttons = r.Buttons | b; };
        auto stick = [&](double& x, double& y, XrVector2f s)
        {
            if (s.x * s.x + s.y * s.y > x * x + y * y) { x = s.x; y = s.y; }
        };

        if (m_web.IsOpen())
        {
            // 1.38: the browser on the headset's panel (BrowserXr.cpp) reads the hands itself;
            // the menu button closes it (View, as on the controller).
            add(L.menu || R.menu, GamepadButtons::View);
            return;
        }
        if (m_gamebar || m_settings || m_cityMenu || m_resetConfirm)
        {
            add(L.triggerOn || R.triggerOn || R.primary, GamepadButtons::A);
            add(R.secondary || L.squeezeOn || R.squeezeOn, GamepadButtons::B);
            add(L.primary, GamepadButtons::X);
            add(L.secondary, GamepadButtons::View);
            add(L.menu || R.menu, GamepadButtons::Menu);
            XrVector2f s = std::fabs(L.stick.y) + std::fabs(L.stick.x) > std::fabs(R.stick.y) + std::fabs(R.stick.x) ? L.stick : R.stick;
            stick(r.LeftThumbstickX, r.LeftThumbstickY, s);
            // Flicks of the stick are the D-pad too (left / right change settings).
            bool up = s.y > 0.6f, down = s.y < -0.6f, left = s.x < -0.6f, right = s.x > 0.6f;
            add(left && m_vrStickPrev[0] > -0.6f, GamepadButtons::DPadLeft);
            add(right && m_vrStickPrev[0] < 0.6f, GamepadButtons::DPadRight);
            add(up && m_cityMenu && m_vrStickPrev[1] < 0.6f, GamepadButtons::DPadUp);
            add(down && m_cityMenu && m_vrStickPrev[1] > -0.6f, GamepadButtons::DPadDown);
            m_vrStickPrev[0] = s.x;
            m_vrStickPrev[1] = s.y;
            return;
        }
        // Xi World.
        add(R.primary, GamepadButtons::A);
        add(R.secondary, GamepadButtons::B);
        add(L.primary, GamepadButtons::Y);
        add(L.secondary || R.menu, GamepadButtons::View);
        add(L.menu, GamepadButtons::Menu);
        add(L.stickClick, GamepadButtons::LeftThumbstick);
        add(R.stickClick, GamepadButtons::RightThumbstick);
        if (m_riding)
        {
            // On the dirt bike the triggers are throttle and brake, as on the controller.
            r.RightTrigger = std::max<double>(r.RightTrigger, R.trigger);
            r.LeftTrigger = std::max<double>(r.LeftTrigger, L.trigger);
        }
        // The left stick walks toward where your head faces, not where the game faced at the last turn.
        float x = L.stick.x, y = L.stick.y;
        XrPosef head{};
        if (m_xr.HeadPose(head) && (x != 0.0f || y != 0.0f))
        {
            XrVector3f f = XiXr::Forward(head);
            if (f.x * f.x + f.z * f.z > 1e-4f)
            {
                float yawHead = std::atan2(f.x, -f.z);
                float c = std::cos(yawHead), s = std::sin(yawHead);
                float fwd = y * c - x * s, strafe = x * c + y * s;
                x = strafe;
                y = fwd;
            }
        }
        XrVector2f moved{ x, y };
        stick(r.LeftThumbstickX, r.LeftThumbstickY, moved);
    }

    // ------------------------------------------------------------------ drawing the hands
    void Renderer::DrawVrHands()
    {
        if (!m_xr.Running()) return;
        ID3D11ShaderResourceView* white = m_whiteTexture.get();
        XMFLOAT3 laserFrom[2], laserTo[2];
        bool laserOn[2] = { false, false }, hot[2] = { false, false };
        for (int h = 0; h < 2; ++h)
        {
            VrHand const& v = m_vr[h];
            if (!v.on) continue;
            // The controller: a dark grip with a glowing ring, where your hand is.
            XMMATRIX grip = XMLoadFloat4x4(&v.gripWorld);
            DrawMesh(m_cubeVB.get(), m_cubeIB.get(), DXGI_FORMAT_R16_UINT, 0, m_cubeIndexCount,
                     XMMatrixScaling(0.045f, 0.05f, 0.13f) * grip, XMFLOAT3(0.12f, 0.13f, 0.16f), 0.0f, 0.0f, white);
            DrawMesh(m_cylVB.get(), m_cylIB.get(), DXGI_FORMAT_R16_UINT, 0, m_cylIndexCount,
                     XMMatrixScaling(0.07f, 0.012f, 0.07f) * XMMatrixRotationX(XM_PIDIV2) * XMMatrixTranslation(0.0f, 0.0f, -0.08f) * grip,
                     h == m_vrHoldHand ? XMFLOAT3(1.0f, 0.7f, 0.2f) : XMFLOAT3(0.2f, 0.85f, 1.0f), 2.0f, 0.0f, white);

            if (h != m_vrHoldHand)
            {
                laserFrom[h] = v.aimFrom;
                XMStoreFloat3(&laserTo[h], XMVectorAdd(XMLoadFloat3(&v.aimFrom), XMVectorScale(XMLoadFloat3(&v.aimDir), v.laser)));
                laserOn[h] = true;
                hot[h] = v.laserHot;
            }
        }
        // The pointers: thin light beams (brighter on something they can use), drawn see-through last.
        float blendFactor[4] = { 0, 0, 0, 0 };
        m_context->OMSetBlendState(m_alphaBlend.get(), blendFactor, 0xFFFFFFFF);
        m_context->OMSetDepthStencilState(m_depthReadOnly.get(), 0);
        for (int h = 0; h < 2; ++h)
        {
            if (!laserOn[h]) continue;
            XMVECTOR a = XMLoadFloat3(&laserFrom[h]), b = XMLoadFloat3(&laserTo[h]);
            XMVECTOR d = XMVectorSubtract(b, a);
            float len = XMVectorGetX(XMVector3Length(d));
            if (len < 0.01f) continue;
            XMVECTOR dir = XMVectorScale(d, 1.0f / len);
            XMVECTOR up = std::fabs(XMVectorGetY(dir)) > 0.95f ? XMVectorSet(1, 0, 0, 0) : XMVectorSet(0, 1, 0, 0);
            XMMATRIX frame = XMMatrixInverse(nullptr, XMMatrixLookToRH(a, dir, up));   // -Z along the beam
            float thick = hot[h] ? 0.006f : 0.003f;
            XMFLOAT3 color = hot[h] ? XMFLOAT3(0.3f, 1.0f, 0.9f) : XMFLOAT3(0.35f, 0.6f, 1.0f);
            DrawMesh(m_cubeVB.get(), m_cubeIB.get(), DXGI_FORMAT_R16_UINT, 0, m_cubeIndexCount,
                     XMMatrixScaling(thick, thick, len) * XMMatrixTranslation(0.0f, 0.0f, -len * 0.5f) * frame,
                     color, hot[h] ? 3.0f : 1.2f, 2.0f, white);
            if (hot[h])
                DrawMesh(m_sphereVB.get(), m_sphereIB.get(), DXGI_FORMAT_R16_UINT, 0, m_sphereIndexCount,
                         XMMatrixScaling(0.025f, 0.025f, 0.025f) * XMMatrixTranslationFromVector(b), color, 4.0f, 2.0f, white);
        }
        m_context->OMSetBlendState(nullptr, blendFactor, 0xFFFFFFFF);
        m_context->OMSetDepthStencilState(nullptr, 0);
    }

    // ------------------------------------------------------------------ gun stock
    void Renderer::LoadGunStock()
    {
        if (m_vrGunLoaded) return;
        m_vrGunLoaded = true;
        try
        {
            std::wstring folder(XiWorld::LocalFolder().c_str());
            XiXr::LoadGun(m_vrGunSetup, m_vrGunStock, folder + L"\\gun.txt");
        }
        catch (...) {}
    }

    void Renderer::SaveGunStock()
    {
        LoadGunStock();
        try
        {
            std::wstring folder(XiWorld::LocalFolder().c_str());
            XiXr::SaveGun(m_vrGunSetup, m_vrGunStock, folder + L"\\gun.txt");
        }
        catch (...) {}
    }

    std::wstring Renderer::SetGunStock(bool on)
    {
        LoadGunStock();
        if (IsXboxConsole()) return L"The gun stock needs VR controllers in a headset on a PC. The Xbox has no headset support in Developer Mode.";
        m_vrGunStock = on;
        SaveGunStock();
        if (!on) return L"Gun stock off. Each hand throws its own stars.";
        const wchar_t* hand = m_vrGunSetup.trigger == XiXr::Right ? L"right" : L"left";
        std::wstring s = std::wstring(L"Gun stock on. Trigger in your ") + hand + L" hand; hold the front grip to steady it. Say calibrate gun while aiming where you look.";
        if (!m_xr.Running()) s += L" Put the headset on first.";
        return s;
    }

    std::wstring Renderer::CalibrateGunStock()
    {
        LoadGunStock();
        if (!m_xr.Running()) return L"Put the headset on first, then aim the gun where you look and say calibrate gun.";
        XrPosef head{};
        if (!m_xr.HeadPose(head)) return L"I can't see the headset yet. Try again in a moment.";
        XrVector3f before = m_vrGunSetup.localAim;
        m_vrGunSetup.localAim = XiXr::CalibrateGun(m_xr.Input(), m_vrGunSetup, XiXr::Forward(head));
        bool same = before.x == m_vrGunSetup.localAim.x && before.y == m_vrGunSetup.localAim.y && before.z == m_vrGunSetup.localAim.z;
        if (same) return L"I couldn't calibrate: hold the gun up and aim it where you are looking, then say calibrate gun again.";
        m_vrGunStock = true;
        SaveGunStock();
        return L"Gun calibrated. It now shoots where it points.";
    }

    std::wstring Renderer::SwapGunHand()
    {
        LoadGunStock();
        m_vrGunSetup.trigger = m_vrGunSetup.trigger == XiXr::Right ? XiXr::Left : XiXr::Right;
        m_vrGunSetup.localAim = XrVector3f{ 0.0f, 0.0f, -1.0f };   // the other controller needs its own calibration
        SaveGunStock();
        return m_vrGunSetup.trigger == XiXr::Right ? L"Trigger in your right hand. Say calibrate gun to aim it." : L"Trigger in your left hand. Say calibrate gun to aim it.";
    }
}

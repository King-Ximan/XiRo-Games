// XiRo: Lantern Over Victoria - app entry point.
// A CoreApplication (no XAML) UWP game. It also opens when the XiWorld Gamebar launches it
// through its protocol (xiro-lantern:), so every kind of activation just shows the window.
#include "pch.h"
#include "Game.h"

using namespace winrt;
using namespace winrt::Windows::ApplicationModel;
using namespace winrt::Windows::ApplicationModel::Core;
using namespace winrt::Windows::ApplicationModel::Activation;
using namespace winrt::Windows::UI::Core;
using namespace winrt::Windows::UI::ViewManagement;
using namespace winrt::Windows::Foundation;

struct App : implements<App, IFrameworkViewSource, IFrameworkView>
{
    IFrameworkView CreateView() { return *this; }

    void Initialize(CoreApplicationView const& view)
    {
        // Crash log first, so everything after it is covered (LocalState\Logs, see docs/CRASH_LOG.md).
        XiCrash::Start(L"Lantern Over Victoria", L"Lantern.exe",
            L"On this PC: double-click Open-Crash-Logs.cmd from the Lantern zip, or open %LOCALAPPDATA%\\Packages\\XiRo.LanternOverVictoria_919nkqycvqytm\\LocalState\\Logs.",
            L"On the Xbox: Device Portal > File explorer > LocalAppData > XiRo.LanternOverVictoria_919nkqycvqytm > LocalState > Logs.");
        CoreApplication::UnhandledErrorDetected([](auto&&, UnhandledErrorDetectedEventArgs const& args)
        {
            XiCrash::KeepLastThrow();   // Propagate() throws again; keep the stack of the real error
            try { args.UnhandledError().Propagate(); }
            catch (winrt::hresult_error const& e) { XiCrash::ReportError("app (unhandled error event)", e.code().value, e.message().c_str()); }
            catch (...) { XiCrash::ReportError("app (unhandled error event)", E_FAIL, L"unknown error"); }
        });
        view.Activated({ this, &App::OnActivated });
        CoreApplication::Suspending({ this, &App::OnSuspending });
        CoreApplication::Resuming({ this, &App::OnResuming });
    }

    void Load(hstring const&) {}
    void Uninitialize() {}

    void SetWindow(CoreWindow const& window)
    {
        window.Closed([this](auto&&, auto&&) { m_windowClosed = true; });
        window.VisibilityChanged([this](auto&&, VisibilityChangedEventArgs const& args)
        {
            m_visible = args.Visible();
            XiCrash::SetPaused(!m_visible);
            XiCrash::Event("Window %s.", m_visible ? "shown" : "hidden");
            if (m_game) m_game->OnVisibilityChanged(m_visible);
        });
        window.SizeChanged([this](auto&&, auto&&) { if (m_game) m_game->OnResize(); });

        // Xbox: B raises BackRequested. Mark it handled so B stays game input.
        SystemNavigationManager::GetForCurrentView().BackRequested(
            [](auto&&, BackRequestedEventArgs const& args) { args.Handled(true); });

        // Xbox: draw edge to edge.
        ApplicationView::GetForCurrentView().SetDesiredBoundsMode(ApplicationViewBoundsMode::UseCoreWindow);

        XiCrash::Step("startup");
        m_game = std::make_unique<Lantern::Game>();
        try
        {
            m_game->Initialize(window);
        }
        catch (winrt::hresult_error const& e)
        {
            XiCrash::ReportError("startup", e.code().value, e.message().c_str());
            throw;
        }
        catch (std::exception const& e)
        {
            XiCrash::ReportError("startup", E_FAIL, winrt::to_hstring(e.what()).c_str());
            throw;
        }
        XiCrash::Event("Startup finished.");

        // On a Windows PC the game opens full screen (F11 or Alt+Enter switches to a window).
        if (!Lantern::IsXboxConsole())
        {
            auto view = ApplicationView::GetForCurrentView();
            view.SetPreferredMinSize(Size(640, 360));
            view.TryEnterFullScreenMode();
        }
    }

    void Run()
    {
        CoreWindow window = CoreWindow::GetForCurrentThread();
        CoreDispatcher dispatcher = window.Dispatcher();
        try
        {
            while (!m_windowClosed)
            {
                if (m_visible)
                {
                    XiCrash::Step("window events");
                    dispatcher.ProcessEvents(CoreProcessEventsOption::ProcessAllIfPresent);
                    XiCrash::Step("update");
                    m_game->Update();
                    XiCrash::Step("render");
                    m_game->Render();
                    XiCrash::Step("present");
                    m_game->Present();
                    XiCrash::Frame();
                }
                else
                {
                    XiCrash::Step("waiting while hidden");
                    dispatcher.ProcessEvents(CoreProcessEventsOption::ProcessOneAndAllPending);
                }
            }
        }
        catch (winrt::hresult_error const& e)
        {
            XiCrash::ReportError("game loop", e.code().value, e.message().c_str());
            throw;
        }
        catch (std::exception const& e)
        {
            XiCrash::ReportError("game loop", E_FAIL, winrt::to_hstring(e.what()).c_str());
            throw;
        }
        XiCrash::Closed();
    }

    void OnActivated(CoreApplicationView const&, IActivatedEventArgs const&)
    {
        CoreWindow::GetForCurrentThread().Activate();
    }

    void OnSuspending(IInspectable const&, SuspendingEventArgs const&)
    {
        XiCrash::Step("suspending");
        if (m_game) m_game->Suspend();
        XiCrash::Suspended();
    }

    void OnResuming(IInspectable const&, IInspectable const&)
    {
        if (m_game) m_game->Resume();
        XiCrash::Resumed();
    }

private:
    std::unique_ptr<Lantern::Game> m_game;
    bool m_windowClosed = false;
    bool m_visible = true;
};

int __stdcall wWinMain(HINSTANCE, HINSTANCE, PWSTR, int)
{
    CoreApplication::Run(make<App>());
    return 0;
}

// XiWorld - the theatre: plays 360°, 180°, 3D and flat videos on an extra-large screen wall in the
// theatre hall, or all around you. 3D videos (side-by-side or top/bottom) go to each eye separately in
// the 3D glasses and 3D TV modes. Videos come from the Videos folder (%LOCALAPPDATA%\XiWorld\Videos
// on a PC) or from a video link.
#pragma once

namespace XiWorld
{
    enum class VideoFormat { Flat = 0, SideBySide3D, TopBottom3D, Half180, Half180SBS, Full360, Full360TB, Count };

    class Theater
    {
    public:
        void CreateDeviceResources(ID3D11Device* device);
        void Open();
        void Close();
        // Plays a web address instead of a file (a live stream: HLS .m3u8, DASH .mpd or a plain
        // video link). Shown as a flat picture.
        void PlayUrl(std::wstring const& url);
        bool IsOpen() const { return m_open; }

        // 1.42 shared theatre (Multiplayer.cpp): opens a video paused, and the room's shared clock plays, pauses,
        // seeks and nudges the speed so every player sees the same moment.
        void OpenShared(std::wstring const& uri);
        bool Loaded() const;                 // opened and ready to seek
        void SetPlaying(bool on);
        void SetPosition(double seconds);
        void SetRate(double rate);
        void SetVolume(double volume);

        // Controller while the theater is open. Returns true when it wants to close.
        bool HandleInput(winrt::Windows::Gaming::Input::GamepadReading const& r,
                         winrt::Windows::Gaming::Input::GamepadButtons previous);
        void PlayPause();
        void Next(int step);
        void Seek(double seconds);
        void NextFormat();
        void SetImmersive(bool on) { m_immersive = on; }
        bool Immersive() const { return m_immersive; }

        // Copies the newest video frame into the texture (call once a frame on the render thread).
        void Update();

        // Drawing.
        bool HasFrame() const { return m_hasFrame; }
        ID3D11ShaderResourceView* Texture() const { return m_srv.get(); }
        ID3D11Buffer* SphereVB(bool half) const { return half ? m_halfVB.get() : m_fullVB.get(); }
        ID3D11Buffer* SphereIB() const { return m_sphereIB.get(); }
        UINT SphereIndexCount() const { return m_sphereIndexCount; }
        ID3D11DepthStencilState* NoDepth() const { return m_noDepth.get(); }
        ID3D11RasterizerState* NoCull() const { return m_noCull.get(); }   // the inside of the sphere
        VideoFormat Format() const { return m_format; }
        bool IsHalfSphere() const { return m_format == VideoFormat::Half180 || m_format == VideoFormat::Half180SBS; }
        bool IsSphere() const { return m_format >= VideoFormat::Half180; }
        // Which part of the frame one eye sees: 0 all, 1 left, 2 right, 3 top, 4 bottom (eye: -1, 0, +1).
        float EyeHalf(float eye) const;
        float ScreenAspect() const;     // width / height of one eye's picture

        // Read-out.
        const wchar_t* FormatName() const;
        std::wstring const& Name() const { return m_name; }
        std::wstring const& Message() const { return m_message; }
        int VideoCount() const { return static_cast<int>(m_files.size()); }
        int VideoIndex() const { return m_index; }
        bool Playing() const;
        double Position() const;
        double Duration() const;
        double Volume() const { return m_volume; }

    private:
        void Scan();
        void Load(int index);
        static VideoFormat Guess(std::wstring const& name, UINT width, UINT height);

        bool m_open = false;
        bool m_immersive = false;
        std::vector<std::wstring> m_files;
        int m_index = -1;
        std::wstring m_name;
        std::wstring m_message;
        VideoFormat m_format = VideoFormat::Flat;
        bool m_formatChosen = false;     // picked by the player, so don't guess again
        double m_volume = 0.8;
        double m_rate = 1.0;

        winrt::Windows::Media::Playback::MediaPlayer m_player{ nullptr };
        winrt::event_token m_frameToken{};
        std::atomic<bool> m_frameReady{ false };
        bool m_hasFrame = false;
        UINT m_videoW = 0, m_videoH = 0;

        winrt::com_ptr<ID3D11Device> m_device;
        winrt::com_ptr<ID3D11Texture2D> m_texture;
        winrt::com_ptr<ID3D11ShaderResourceView> m_srv;
        winrt::Windows::Graphics::DirectX::Direct3D11::IDirect3DSurface m_surface{ nullptr };
        UINT m_texW = 0, m_texH = 0;
        winrt::com_ptr<ID3D11Buffer> m_fullVB, m_halfVB, m_sphereIB;
        UINT m_sphereIndexCount = 0;
        winrt::com_ptr<ID3D11DepthStencilState> m_noDepth;
        winrt::com_ptr<ID3D11RasterizerState> m_noCull;
    };
}

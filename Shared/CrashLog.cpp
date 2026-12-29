// XiCrash - crash log shared by XiWorld and Lantern. See CrashLog.h.
//
// Rules this file keeps so that the log can never be the thing that breaks the game:
// - nothing throws out of here (WinRT calls are wrapped);
// - crash writers use only static buffers, the open file handle and plain Win32 calls, and
//   guard every read of memory they do not own with __try;
// - the file is opened for appending only, so lines from different threads never overwrite each
//   other and need no lock;
// - per-frame calls (Step, Frame) only store numbers; the log stops taking ordinary lines at 2 MB.
#include <windows.h>
#include <unknwn.h>
#include <restrictederrorinfo.h>
#include <hstring.h>
#include <d3d11.h>
#include <dxgi.h>
#include <d2d1_1.h>
#include <d2d1_1helper.h>
#include <dwrite.h>

#include <atomic>
#include <csignal>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <exception>
#include <intrin.h>
#include <string>
#include <thread>
#ifdef XI_DESKTOP
namespace XiPlatform { std::wstring LocalFolder(); std::wstring DesktopVersion(); }   // XiWorld PC Platform.cpp
#endif

#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.ApplicationModel.h>
#include <winrt/Windows.Storage.h>
#include <winrt/Windows.System.h>
#include <winrt/Windows.System.Profile.h>

#include "CrashLog.h"

extern "C" IMAGE_DOS_HEADER __ImageBase;

namespace
{
    // ------------------------------------------------------------------ state

    HANDLE g_file = INVALID_HANDLE_VALUE;
    std::atomic<long long> g_bytes{ 0 };
    constexpr long long MaxBytes = 2 * 1024 * 1024;

    ULONGLONG g_startTick = 0;
    DWORD g_mainThread = 0;
    char g_exe[64] = "app";
    wchar_t g_app[48] = L"The game";

    std::atomic<const char*> g_step{ "starting" };
    std::atomic<ULONGLONG> g_firstFrame{ 0 };
    std::atomic<ULONGLONG> g_lastFrame{ 0 };
    std::atomic<unsigned long long> g_frames{ 0 };
    std::atomic<bool> g_paused{ false };
    std::atomic<bool> g_frozen{ false };
    std::atomic<ULONGLONG> g_frozenAt{ 0 };
    ULONGLONG g_lastMinuteTick = 0;
    unsigned long long g_lastMinuteFrames = 0;
    std::atomic<unsigned long long> g_memUsed{ 0 };
    std::atomic<unsigned long long> g_memLimit{ 0 };

    volatile LONG g_crashWritten = 0;
    volatile LONG g_seriousNotes = 0;
    volatile LONG g_writerBusy = 0;
    char g_crashBuf[12288];

    enum class Verdict { None, Normal, NoClosingNote, Crashed, Froze };
    Verdict g_previous = Verdict::None;
    wchar_t g_notice[700] = L"";

    // The most recent C++ exception thrown anywhere in the game (thrown, not necessarily uncaught).
    struct ThrowRecord
    {
        ULONGLONG tick;
        DWORD thread;
        USHORT count;
        void* frames[40];
        char type[96];
        char what[160];
        HRESULT code;
        bool hasCode;
    };
    ThrowRecord g_throw{};
    volatile LONG g_throwBusy = 0;
    std::atomic<bool> g_keepThrow{ false };
    std::atomic<unsigned> g_throwCount{ 0 };

    using VehFn = LONG(NTAPI*)(EXCEPTION_POINTERS*);
    using AddVehFn = PVOID(NTAPI*)(ULONG, VehFn);
    LPTOP_LEVEL_EXCEPTION_FILTER g_prevFilter = nullptr;

    // ------------------------------------------------------------------ small helpers (no heap)

    struct Out
    {
        char* b;
        size_t cap;
        size_t n = 0;
        void f(const char* fmt, ...)
        {
            if (n + 2 >= cap) return;
            va_list ap;
            va_start(ap, fmt);
            int w = _vsnprintf_s(b + n, cap - n, _TRUNCATE, fmt, ap);
            va_end(ap);
            if (w < 0) n = strlen(b);
            else n += static_cast<size_t>(w);
        }
    };

    void RawWrite(const char* s, size_t n)
    {
        HANDLE h = g_file;
        if (h == INVALID_HANDLE_VALUE || n == 0) return;
        DWORD written = 0;
        if (WriteFile(h, s, static_cast<DWORD>(n), &written, nullptr)) g_bytes += written;
    }

    double Seconds() { return (GetTickCount64() - g_startTick) / 1000.0; }

    void Prefix(Out& o)
    {
        SYSTEMTIME t;
        GetLocalTime(&t);
        o.f("[%02u:%02u:%02u.%03u +%.1fs] ", t.wHour, t.wMinute, t.wSecond, t.wMilliseconds, Seconds());
    }

    // Copies the export name of a loaded DLL ("ntdll.dll") without touching the loader lock.
    bool ExportName(void* base, char* out, size_t cap)
    {
        __try
        {
            auto dos = static_cast<IMAGE_DOS_HEADER*>(base);
            if (dos->e_magic != IMAGE_DOS_SIGNATURE) return false;
            auto nt = reinterpret_cast<IMAGE_NT_HEADERS*>(static_cast<BYTE*>(base) + dos->e_lfanew);
            if (nt->Signature != IMAGE_NT_SIGNATURE) return false;
            auto& dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT];
            if (!dir.VirtualAddress) return false;
            auto exp = reinterpret_cast<IMAGE_EXPORT_DIRECTORY*>(static_cast<BYTE*>(base) + dir.VirtualAddress);
            const char* name = reinterpret_cast<const char*>(static_cast<BYTE*>(base) + exp->Name);
            size_t i = 0;
            for (; i + 1 < cap && name[i]; ++i) out[i] = name[i];
            out[i] = 0;
            return i > 0;
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
            return false;
        }
    }

    // "XiWorld.exe+0x1a2b3c" for an address in code.
    void Where(Out& o, const void* pc)
    {
        void* base = nullptr;
        RtlPcToFileHeader(const_cast<void*>(pc), &base);
        if (!base) { o.f("0x%p", pc); return; }
        char name[64];
        if (base == &__ImageBase) strcpy_s(name, g_exe);
        else if (!ExportName(base, name, sizeof(name))) strcpy_s(name, "module");
        o.f("%s+0x%llx", name, static_cast<unsigned long long>(static_cast<const BYTE*>(pc) - static_cast<const BYTE*>(base)));
    }

    const char* CodeText(DWORD code)
    {
        switch (code)
        {
        case 0xC0000005: return "access violation (the code used memory it should not)";
        case 0xC00000FD: return "stack overflow (calls nested too deep)";
        case 0xC000001D: return "illegal instruction";
        case 0xC0000096: return "privileged instruction";
        case 0xC0000094: return "integer divide by zero";
        case 0xC0000095: return "integer overflow";
        case 0xC000008C: return "array bounds exceeded";
        case 0xC0000374: return "heap corruption (memory was damaged earlier)";
        case 0xC0000409: return "security check / fail fast";
        case 0xC000041D: return "error inside a system callback";
        case 0xC0000420: return "assertion failure";
        case 0x80000003: return "breakpoint";
        case 0xE06D7363: return "C++ exception that nothing caught";
        case 0xC0000017: return "out of memory";
        default: return "error";
        }
    }

    bool IsFatalCode(DWORD code)
    {
        switch (code)
        {
        case 0xC0000005: case 0xC00000FD: case 0xC000001D: case 0xC0000096: case 0xC0000094:
        case 0xC0000095: case 0xC000008C: case 0xC0000374: case 0xC000041D: case 0xC0000420:
            return true;
        default:
            return false;
        }
    }

    // Reads the C++ type name, and the HRESULT of a winrt::hresult_error or the text of a
    // std::exception, from an MSVC C++ exception record. Never faults: every read is guarded.
    void ReadCppException(const EXCEPTION_RECORD* rec, ThrowRecord& t)
    {
        t.type[0] = 0; t.what[0] = 0; t.hasCode = false; t.code = 0;
        __try
        {
            if (rec->NumberParameters < 4) return;
            const BYTE* object = reinterpret_cast<const BYTE*>(rec->ExceptionInformation[1]);
            const BYTE* throwInfo = reinterpret_cast<const BYTE*>(rec->ExceptionInformation[2]);
            const BYTE* image = reinterpret_cast<const BYTE*>(rec->ExceptionInformation[3]);
            if (!throwInfo || !image) return;
            int arrayRva = *reinterpret_cast<const int*>(throwInfo + 12);
            const BYTE* array = image + arrayRva;
            int count = *reinterpret_cast<const int*>(array);
            bool isStd = false, isWinrt = false;
            for (int i = 0; i < count && i < 12; ++i)
            {
                int typeRva = *reinterpret_cast<const int*>(array + 4 + i * 4);
                const BYTE* catchable = image + typeRva;
                int descRva = *reinterpret_cast<const int*>(catchable + 4);
                const char* name = reinterpret_cast<const char*>(image + descRva + 16);
                if (i == 0)
                {
                    size_t k = 0;
                    for (; k + 1 < sizeof(t.type) && name[k]; ++k) t.type[k] = name[k];
                    t.type[k] = 0;
                }
                if (strcmp(name, ".?AVexception@std@@") == 0) isStd = true;
                if (strstr(name, "hresult_error@winrt@@")) isWinrt = true;
            }
            if (isWinrt && object)
            {
                // hresult_error keeps a debug marker 0xAABBCCDD right before its HRESULT.
                for (int off = 0; off <= 24; off += 4)
                {
                    if (*reinterpret_cast<const unsigned*>(object + off) == 0xAABBCCDDu)
                    {
                        t.code = *reinterpret_cast<const HRESULT*>(object + off + 4);
                        t.hasCode = true;
                        break;
                    }
                }
            }
            if (isStd && object)
            {
                const char* what = *reinterpret_cast<const char* const*>(object + sizeof(void*));
                if (what)
                {
                    size_t k = 0;
                    for (; k + 1 < sizeof(t.what) && what[k]; ++k) t.what[k] = (what[k] == '\r' || what[k] == '\n') ? ' ' : what[k];
                    t.what[k] = 0;
                }
            }
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
        }
    }

    void Stack(Out& o, void* const* frames, USHORT count, const void* mark)
    {
        for (USHORT i = 0; i < count; ++i)
        {
            o.f("     ");
            Where(o, frames[i]);
            if (mark && frames[i] == mark) o.f("   <- here");
            o.f("\r\n");
        }
    }

    void LastThrow(Out& o)
    {
        if (g_throwCount.load() == 0) { o.f("   No C++ error was thrown before this.\r\n"); return; }
        ThrowRecord t;
        memcpy(&t, &g_throw, sizeof(t));
        double ago = (GetTickCount64() - t.tick) / 1000.0;
        o.f("   Last C++ error thrown %.1f s before this, on thread %lu%s: %s",
            ago, t.thread, t.thread == g_mainThread ? " (main)" : "", t.type[0] ? t.type : "(type unknown)");
        if (t.hasCode) o.f("  code 0x%08lX", static_cast<unsigned long>(t.code));
        if (t.what[0]) o.f("  \"%s\"", t.what);
        o.f("\r\n   Where it was thrown (newest first):\r\n");
        Stack(o, t.frames, t.count, nullptr);
    }

    void Facts(Out& o)
    {
        const char* step = g_step.load();
        o.f("   Game step: %s   Frames drawn: %llu   Run time: %.1f s   Thread: %lu%s\r\n",
            step ? step : "?", g_frames.load(), Seconds(), GetCurrentThreadId(),
            GetCurrentThreadId() == g_mainThread ? " (main)" : "");
        if (g_memLimit.load())
            o.f("   App memory at the last check: %llu MB of %llu MB allowed\r\n",
                g_memUsed.load() / (1024 * 1024), g_memLimit.load() / (1024 * 1024));
    }

    bool EnterWriter() { return InterlockedCompareExchange(&g_writerBusy, 1, 0) == 0; }
    void LeaveWriter() { InterlockedExchange(&g_writerBusy, 0); }

    // The crash block. marker is "!! CRASH" or "!! SERIOUS ERROR"; ep may be null.
    void WriteBlock(const char* marker, const char* title, EXCEPTION_POINTERS* ep, const char* extra)
    {
        if (!EnterWriter()) return;
        Out o{ g_crashBuf, sizeof(g_crashBuf) };
        o.f("\r\n");
        Prefix(o);
        o.f("%s: %s\r\n", marker, title);
        if (extra && extra[0]) o.f("   %s\r\n", extra);
        Facts(o);
        const void* at = nullptr;
        if (ep && ep->ExceptionRecord)
        {
            const EXCEPTION_RECORD* rec = ep->ExceptionRecord;
            at = rec->ExceptionAddress;
            o.f("   Error code: 0x%08lX, %s", static_cast<unsigned long>(rec->ExceptionCode), CodeText(rec->ExceptionCode));
            if (rec->ExceptionCode == 0xC0000005 && rec->NumberParameters >= 2)
                o.f(" (%s address 0x%llx)", rec->ExceptionInformation[0] == 0 ? "reading" : rec->ExceptionInformation[0] == 1 ? "writing" : "running",
                    static_cast<unsigned long long>(rec->ExceptionInformation[1]));
            o.f("\r\n   At: ");
            Where(o, at);
            o.f("\r\n");
            if (rec->ExceptionCode == 0xE06D7363)
            {
                ThrowRecord t{};
                ReadCppException(rec, t);
                o.f("   C++ type: %s", t.type[0] ? t.type : "(unknown)");
                if (t.hasCode) o.f("  code 0x%08lX", static_cast<unsigned long>(t.code));
                if (t.what[0]) o.f("  \"%s\"", t.what);
                o.f("\r\n");
            }
        }
        void* frames[48];
        USHORT n = RtlCaptureStackBackTrace(0, 48, frames, nullptr);
        o.f("   Stack (newest first; the first lines are this log itself):\r\n");
        Stack(o, frames, n, at);
        LastThrow(o);
        o.f("   Send this file (last-crash.txt) to Claude.\r\n");
        RawWrite(o.b, o.n);
        LeaveWriter();
    }

    void CrashOnce(const char* title, EXCEPTION_POINTERS* ep, const char* extra)
    {
        if (InterlockedExchange(&g_crashWritten, 1) != 0) return;
        WriteBlock("!! CRASH", title, ep, extra);
    }

    // ------------------------------------------------------------------ handlers

    LONG NTAPI Vectored(EXCEPTION_POINTERS* ep)
    {
        const EXCEPTION_RECORD* rec = ep->ExceptionRecord;
        if (!rec) return EXCEPTION_CONTINUE_SEARCH;
        DWORD code = rec->ExceptionCode;
        if (code == 0xE06D7363)
        {
            // Remember where the latest C++ error came from. Caught ones too: cheap, and the
            // one that later closes the game is usually the latest.
            if (!g_keepThrow.load() && InterlockedCompareExchange(&g_throwBusy, 1, 0) == 0)
            {
                g_throw.tick = GetTickCount64();
                g_throw.thread = GetCurrentThreadId();
                g_throw.count = RtlCaptureStackBackTrace(0, 40, g_throw.frames, nullptr);
                ReadCppException(rec, g_throw);
                g_throwCount++;
                InterlockedExchange(&g_throwBusy, 0);
            }
            return EXCEPTION_CONTINUE_SEARCH;
        }
        if (IsFatalCode(code) && InterlockedIncrement(&g_seriousNotes) <= 3)
        {
            WriteBlock("!! SERIOUS ERROR",
                "a serious error just happened (if the game kept going, something caught it and it was harmless)", ep, nullptr);
        }
        return EXCEPTION_CONTINUE_SEARCH;
    }

#ifdef XI_DESKTOP
    // The PC exe (XiWorld.exe): say why the game closed and where the log is, instead of the window just
    // vanishing. Static buffers only; MessageBoxW is the one call that may not come back if the crash left
    // the process badly broken, and the log is already written by then.
    wchar_t g_crashLogPath[MAX_PATH] = L"%LOCALAPPDATA%\\XiWorld\\Logs";
    volatile LONG g_crashBoxShown = 0;

    void ShowCrashBox(DWORD code, const void* at)
    {
        if (InterlockedExchange(&g_crashBoxShown, 1) != 0) return;
        static wchar_t text[1200];
        static wchar_t reason[160];
        MultiByteToWideChar(CP_UTF8, 0, CodeText(code), -1, reason, 160);
        void* base = nullptr;
        RtlPcToFileHeader(const_cast<void*>(at), &base);
        unsigned long long offset = base ? static_cast<unsigned long long>(static_cast<const BYTE*>(at) - static_cast<const BYTE*>(base)) : 0;
        const wchar_t* cpuHint = code == 0xC000001D
            ? L"\n\nThis PC's processor could not run one of the game's instructions. Please send the log so it can be fixed."
            : L"";
        swprintf_s(text,
            L"%ls closed because of an error: %ls (0x%08lX at +0x%llx).%ls\n\n"
            L"The log is in:\n%ls\n\nPlease send last-crash.txt (or this-run.txt) from that folder.",
            g_app, reason, static_cast<unsigned long>(code), offset, cpuHint, g_crashLogPath);
        MessageBoxW(nullptr, text, g_app, MB_OK | MB_ICONERROR | MB_SETFOREGROUND | MB_TOPMOST);
    }
#endif

    LONG WINAPI Unhandled(EXCEPTION_POINTERS* ep)
    {
        CrashOnce("the game hit an error it could not handle and closed", ep, nullptr);
#ifdef XI_DESKTOP
        if (ep && ep->ExceptionRecord)
            ShowCrashBox(ep->ExceptionRecord->ExceptionCode, ep->ExceptionRecord->ExceptionAddress);
#endif
        if (g_prevFilter) return g_prevFilter(ep);
        return EXCEPTION_CONTINUE_SEARCH;
    }

    void OnTerminate()
    {
        CrashOnce("std::terminate: a C++ error was not caught (or was thrown where it is not allowed)", nullptr, nullptr);
        std::abort();
    }

    void __cdecl OnPurecall()
    {
        CrashOnce("pure virtual function call (an object was used after it was destroyed)", nullptr, nullptr);
        std::abort();
    }

    void __cdecl OnInvalidParameter(const wchar_t*, const wchar_t*, const wchar_t*, unsigned int, uintptr_t)
    {
        CrashOnce("a C runtime function was given an invalid parameter", nullptr, nullptr);
        __fastfail(5);   // FAST_FAIL_INVALID_ARG, what the default handler does
    }

    void __cdecl OnAbort(int)
    {
        CrashOnce("abort() was called", nullptr, nullptr);
    }

    void InstallHandlers()
    {
        // The vectored handler isn't in the app API set; it is looked up in ntdll at run time and
        // simply skipped if it can't be found.
        void* bases[2] = {};
        RtlPcToFileHeader(reinterpret_cast<void*>(&RtlCaptureStackBackTrace), &bases[0]);
        RtlPcToFileHeader(reinterpret_cast<void*>(&SetUnhandledExceptionFilter), &bases[1]);
        AddVehFn add = nullptr;
        for (void* base : bases)
        {
            if (!base || add) continue;
            auto mod = static_cast<HMODULE>(base);
            add = reinterpret_cast<AddVehFn>(GetProcAddress(mod, "RtlAddVectoredExceptionHandler"));
            if (!add) add = reinterpret_cast<AddVehFn>(GetProcAddress(mod, "AddVectoredExceptionHandler"));
        }
        if (add) add(1, &Vectored);

        g_prevFilter = SetUnhandledExceptionFilter(&Unhandled);
        std::set_terminate(&OnTerminate);
        _set_purecall_handler(&OnPurecall);
        _set_invalid_parameter_handler(&OnInvalidParameter);
        signal(SIGABRT, &OnAbort);
        XiCrash::Event("Crash handlers on (vectored handler %s).", add ? "found" : "not available, using the last-chance filter only");
    }

    // ------------------------------------------------------------------ files

    bool ReadTail(const wchar_t* path, char* buf, DWORD cap, DWORD& got)
    {
        got = 0;
        HANDLE h = CreateFile2(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, OPEN_EXISTING, nullptr);
        if (h == INVALID_HANDLE_VALUE) return false;
        LARGE_INTEGER size{};
        GetFileSizeEx(h, &size);
        LARGE_INTEGER pos{};
        pos.QuadPart = size.QuadPart > cap ? size.QuadPart - cap : 0;
        SetFilePointerEx(h, pos, nullptr, FILE_BEGIN);
        ReadFile(h, buf, cap, &got, nullptr);
        CloseHandle(h);
        return true;
    }

    const char* LastOf(const char* text, const char* what)
    {
        const char* last = nullptr;
        for (const char* p = strstr(text, what); p; p = strstr(p + 1, what)) last = p;
        return last;
    }

    Verdict Classify(const char* text)
    {
        struct Mark { const char* token; Verdict verdict; };
        const Mark marks[] =
        {
            { "!! CRASH", Verdict::Crashed }, { "!! SERIOUS ERROR", Verdict::Crashed }, { "!! FROZEN", Verdict::Froze },
            { "-- frames resumed", Verdict::Normal }, { "-- suspended", Verdict::Normal }, { "-- closed", Verdict::Normal },
            { "-- resumed from suspend", Verdict::Normal }, { "-- still running", Verdict::Normal },
        };
        const char* best = nullptr;
        Verdict v = Verdict::NoClosingNote;
        for (auto& m : marks)
        {
            const char* p = LastOf(text, m.token);
            if (p && (!best || p > best)) { best = p; v = m.verdict; }
        }
        return v;   // the latest marker decides: a crash followed by nothing, or a normal line after a harmless error
    }

    void WriteBuildId(Out& o)
    {
        __try
        {
            auto base = reinterpret_cast<BYTE*>(&__ImageBase);
            auto nt = reinterpret_cast<IMAGE_NT_HEADERS*>(base + __ImageBase.e_lfanew);
            auto& dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_DEBUG];
            auto entries = reinterpret_cast<IMAGE_DEBUG_DIRECTORY*>(base + dir.VirtualAddress);
            for (DWORD i = 0; dir.VirtualAddress && i < dir.Size / sizeof(IMAGE_DEBUG_DIRECTORY); ++i)
            {
                if (entries[i].Type != IMAGE_DEBUG_TYPE_CODEVIEW) continue;
                const BYTE* cv = base + entries[i].AddressOfRawData;
                if (*reinterpret_cast<const DWORD*>(cv) != 0x53445352) continue;   // "RSDS"
                const GUID* g = reinterpret_cast<const GUID*>(cv + 4);
                DWORD age = *reinterpret_cast<const DWORD*>(cv + 20);
                o.f("Build id: %08lX%04X%04X%02X%02X%02X%02X%02X%02X%02X%02X%lX (matches the symbols zip of this release)\r\n",
                    g->Data1, g->Data2, g->Data3, g->Data4[0], g->Data4[1], g->Data4[2], g->Data4[3],
                    g->Data4[4], g->Data4[5], g->Data4[6], g->Data4[7], age);
                return;
            }
            o.f("Build id: none\r\n");
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
            o.f("Build id: unreadable\r\n");
        }
    }

    void Utf8(const wchar_t* in, char* out, size_t cap)
    {
        out[0] = 0;
        if (!in) return;
        int n = WideCharToMultiByte(CP_UTF8, 0, in, -1, out, static_cast<int>(cap), nullptr, nullptr);
        if (n <= 0) out[cap - 1] = 0;
    }

    // ------------------------------------------------------------------ freeze watch

    void Watch()
    {
        for (;;)
        {
            Sleep(1000);
            ULONGLONG last = g_lastFrame.load();
            if (!last || g_paused.load() || g_frozen.load()) continue;
            ULONGLONG now = GetTickCount64();
            if (now - last < 15000) continue;
            g_frozen = true;
            g_frozenAt = last;
            char buf[512];
            Out o{ buf, sizeof(buf) };
            o.f("\r\n");
            Prefix(o);
            const char* step = g_step.load();
            o.f("!! FROZEN: no new frame for 15 s while the game was showing. Game step: %s. Frames drawn: %llu.\r\n",
                step ? step : "?", g_frames.load());
            o.f("   (If it starts moving again a \"frames resumed\" line follows; if not, the game froze here.)\r\n");
            RawWrite(o.b, o.n);
        }
    }
}

namespace XiCrash
{
    void Event(const char* format, ...)
    {
        if (g_file == INVALID_HANDLE_VALUE || g_bytes.load() > MaxBytes) return;
        char buf[1100];
        Out o{ buf, sizeof(buf) - 2 };
        Prefix(o);
        va_list ap;
        va_start(ap, format);
        int w = _vsnprintf_s(buf + o.n, o.cap - o.n, _TRUNCATE, format, ap);
        va_end(ap);
        o.n = w < 0 ? strlen(buf) : o.n + static_cast<size_t>(w);
        buf[o.n++] = '\r';
        buf[o.n++] = '\n';
        RawWrite(buf, o.n);
    }

    void EventW(const wchar_t* format, ...)
    {
        if (g_file == INVALID_HANDLE_VALUE || g_bytes.load() > MaxBytes) return;
        wchar_t wide[700];
        va_list ap;
        va_start(ap, format);
        int w = _vsnwprintf_s(wide, _countof(wide), _TRUNCATE, format, ap);
        va_end(ap);
        if (w < 0) wide[_countof(wide) - 1] = 0;
        char utf8[1000];
        Utf8(wide, utf8, sizeof(utf8));
        Event("%s", utf8);
    }

    void Step(const char* literal) { g_step.store(literal, std::memory_order_relaxed); }

    void Frame()
    {
        ULONGLONG now = GetTickCount64();
        g_lastFrame.store(now, std::memory_order_relaxed);
        unsigned long long frames = ++g_frames;
        if (!g_firstFrame.load(std::memory_order_relaxed))
        {
            g_firstFrame = now;
            g_lastMinuteTick = now;
            g_lastMinuteFrames = frames;
            Event("First frame drawn, %.1f s after start.", Seconds());
        }
        if (g_frozen.load(std::memory_order_relaxed))
        {
            g_frozen = false;
            Event("-- frames resumed after %.1f s without a new frame.", (now - g_frozenAt.load()) / 1000.0);
        }
        if (now - g_lastMinuteTick >= 60000)
        {
            double fps = (frames - g_lastMinuteFrames) * 1000.0 / static_cast<double>(now - g_lastMinuteTick);
            g_lastMinuteTick = now;
            g_lastMinuteFrames = frames;
            try
            {
                g_memUsed = winrt::Windows::System::MemoryManager::AppMemoryUsage();
                g_memLimit = winrt::Windows::System::MemoryManager::AppMemoryUsageLimit();
            }
            catch (...) {}
            const char* step = g_step.load();
            Event("-- still running: %llu frames, %.0f fps over the last minute, memory %llu MB of %llu MB, step %s.",
                frames, fps, g_memUsed.load() / (1024 * 1024), g_memLimit.load() / (1024 * 1024), step ? step : "?");
        }
    }

    void SetPaused(bool paused)
    {
        if (!paused) g_lastFrame.store(g_lastFrame.load() ? GetTickCount64() : 0);
        g_paused = paused;
    }

    void Suspended()
    {
        SetPaused(true);
        Event("-- suspended (the console or Windows may close the game from here; that is normal).");
    }

    void Resumed()
    {
        SetPaused(false);
        Event("-- resumed from suspend.");
    }

    void Closed()
    {
        Event("-- closed (the window was closed).");
    }

    void Gpu(ID3D11Device* device, int featureLevel)
    {
        if (!device) return;
        IDXGIDevice* dxgi = nullptr;
        if (FAILED(device->QueryInterface(__uuidof(IDXGIDevice), reinterpret_cast<void**>(&dxgi))) || !dxgi) return;
        IDXGIAdapter* adapter = nullptr;
        if (SUCCEEDED(dxgi->GetAdapter(&adapter)) && adapter)
        {
            DXGI_ADAPTER_DESC d{};
            if (SUCCEEDED(adapter->GetDesc(&d)))
            {
                EventW(L"Graphics: %s (vendor 0x%04X, device 0x%04X), video memory %llu MB, shared %llu MB, feature level %d.%d.",
                    d.Description, d.VendorId, d.DeviceId,
                    static_cast<unsigned long long>(d.DedicatedVideoMemory) / (1024 * 1024),
                    static_cast<unsigned long long>(d.SharedSystemMemory) / (1024 * 1024),
                    (featureLevel >> 12) & 0xF, (featureLevel >> 8) & 0xF);
            }
            adapter->Release();
        }
        dxgi->Release();
    }

    void DeviceLost(const char* where, HRESULT hr, ID3D11Device* device)
    {
        HRESULT reason = device ? device->GetDeviceRemovedReason() : S_OK;
        const char* text = "unknown";
        switch (static_cast<unsigned long>(reason))
        {
        case 0x887A0006: text = "the graphics chip hung (a draw took too long or got stuck)"; break;
        case 0x887A0005: text = "the graphics device was removed"; break;
        case 0x887A0007: text = "the graphics device was reset (a bad command)"; break;
        case 0x887A0020: text = "graphics driver internal error"; break;
        case 0x887A0001: text = "invalid graphics call"; break;
        case 0x8007000E: text = "out of memory"; break;
        case 0: text = "no reason given"; break;
        default: break;
        }
        Event("!! GRAPHICS DEVICE LOST at %s: result 0x%08lX, reason 0x%08lX (%s). The game rebuilds its graphics and goes on.",
            where ? where : "?", static_cast<unsigned long>(hr), static_cast<unsigned long>(reason), text);
    }

    void ReportError(const char* source, HRESULT hr, const wchar_t* message)
    {
        char msg[600];
        Utf8(message, msg, sizeof(msg));
        for (char* p = msg; *p; ++p) if (*p == '\r' || *p == '\n') *p = ' ';
        char extra[800];
        _snprintf_s(extra, _TRUNCATE, "From: %s   Result: 0x%08lX   Message: %s", source ? source : "?",
            static_cast<unsigned long>(hr), msg[0] ? msg : "(none)");
        if (g_crashWritten)
        {
            Event("   Also reported: %s", extra);
            return;
        }
        g_keepThrow = true;   // the error that closes the game is the last one thrown; keep its stack
        CrashOnce("an error reached the top of the game and it is closing", nullptr, extra);
    }

    void KeepLastThrow() { g_keepThrow = true; }

    void Start(const wchar_t* appName, const wchar_t* exeName, const wchar_t* pcLogHint, const wchar_t* xboxLogHint)
    {
        if (g_startTick) return;
        g_startTick = GetTickCount64();
        g_mainThread = GetCurrentThreadId();
        if (appName) wcsncpy_s(g_app, appName, _TRUNCATE);
        if (exeName) Utf8(exeName, g_exe, sizeof(g_exe));

        std::wstring logs;
        std::wstring family, os, form, version, pfn;
        bool xbox = false;
#ifdef XI_DESKTOP
        // The Windows PC desktop build (XiWorld.exe) has no package: %LOCALAPPDATA%\XiWorld\Logs (Platform.cpp).
        try { logs = XiPlatform::LocalFolder() + L"\\Logs"; version = XiPlatform::DesktopVersion(); pfn = L"none (Windows PC desktop build, XiWorld.exe)"; } catch (...) {}
        if (!logs.empty()) wcsncpy_s(g_crashLogPath, logs.c_str(), _TRUNCATE);
#else
        try
        {
            logs = std::wstring(winrt::Windows::Storage::ApplicationData::Current().LocalFolder().Path().c_str()) + L"\\Logs";
        }
        catch (...) {}
#endif
        try
        {
            auto info = winrt::Windows::System::Profile::AnalyticsInfo::VersionInfo();
            family = info.DeviceFamily().c_str();
            unsigned long long v = std::wcstoull(info.DeviceFamilyVersion().c_str(), nullptr, 10);
            wchar_t buf[64];
            swprintf_s(buf, L"%llu.%llu.%llu.%llu", (v >> 48) & 0xFFFF, (v >> 32) & 0xFFFF, (v >> 16) & 0xFFFF, v & 0xFFFF);
            os = buf;
            form = winrt::Windows::System::Profile::AnalyticsInfo::DeviceForm().c_str();
            xbox = family == L"Windows.Xbox";
        }
        catch (...) {}
#ifndef XI_DESKTOP
        try
        {
            auto id = winrt::Windows::ApplicationModel::Package::Current().Id();
            auto pv = id.Version();
            wchar_t buf[64];
            swprintf_s(buf, L"%u.%u.%u.%u", pv.Major, pv.Minor, pv.Build, pv.Revision);
            version = buf;
            pfn = id.FamilyName().c_str();
        }
        catch (...) {}
#endif

        if (!logs.empty())
        {
            CreateDirectoryW(logs.c_str(), nullptr);
            std::wstring current = logs + L"\\this-run.txt";
            std::wstring previous = logs + L"\\previous-run.txt";
            std::wstring lastCrash = logs + L"\\last-crash.txt";

            static char tail[65537];
            DWORD got = 0;
            if (ReadTail(current.c_str(), tail, static_cast<DWORD>(sizeof(tail) - 1), got))
            {
                tail[got] = 0;
                for (DWORD i = 0; i < got; ++i) if (!tail[i]) tail[i] = ' ';
                g_previous = Classify(tail);
                if (!MoveFileExW(current.c_str(), previous.c_str(), MOVEFILE_REPLACE_EXISTING))
                {
                    CopyFile2(current.c_str(), previous.c_str(), nullptr);
                    DeleteFileW(current.c_str());
                }
                if (g_previous == Verdict::Crashed || g_previous == Verdict::Froze)
                    CopyFile2(previous.c_str(), lastCrash.c_str(), nullptr);
            }

            CREATEFILE2_EXTENDED_PARAMETERS ext{};
            ext.dwSize = sizeof(ext);
            ext.dwFileAttributes = FILE_ATTRIBUTE_NORMAL;
            HANDLE h = CreateFile2(current.c_str(), FILE_APPEND_DATA | FILE_READ_ATTRIBUTES | SYNCHRONIZE,
                FILE_SHARE_READ | FILE_SHARE_DELETE, CREATE_ALWAYS, &ext);
            if (h != INVALID_HANDLE_VALUE)
            {
                g_file = h;
                const char bom[] = "\xEF\xBB\xBF";
                RawWrite(bom, 3);
            }
        }

        const wchar_t* hint = xbox ? xboxLogHint : pcLogHint;
        if (g_previous == Verdict::Crashed)
            swprintf_s(g_notice, L"%s closed with an error last time. Its crash log is saved as last-crash.txt. %s Please send that file to Claude.",
                g_app, hint ? hint : L"");
        else if (g_previous == Verdict::Froze)
            swprintf_s(g_notice, L"%s stopped responding last time. Its log is saved as last-crash.txt. %s Please send that file to Claude.",
                g_app, hint ? hint : L"");

        // Header.
        {
            char buf[2048];
            Out o{ buf, sizeof(buf) };
            SYSTEMTIME t;
            GetLocalTime(&t);
            char app[96], ver[64], fam[256], osv[64], frm[128], pf[256];
            Utf8(g_app, app, sizeof(app));
            Utf8(version.c_str(), ver, sizeof(ver));
            Utf8(family.c_str(), fam, sizeof(fam));
            Utf8(os.c_str(), osv, sizeof(osv));
            Utf8(form.c_str(), frm, sizeof(frm));
            Utf8(pfn.c_str(), pf, sizeof(pf));
            o.f("%s log for one run. If the game crashes, the reason and where it happened are written at the end.\r\n", app);
            o.f("Version: %s   Package: %s\r\n", ver[0] ? ver : "?", pf[0] ? pf : "?");
            o.f("Started: %04u-%02u-%02u %02u:%02u:%02u (local time)\r\n", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
            o.f("Device: %s, OS %s, %s\r\n", fam[0] ? fam : "?", osv[0] ? osv : "?", frm[0] ? frm : "form unknown");
            WriteBuildId(o);
            const char* prev = "none (first run with a log)";
            switch (g_previous)
            {
            case Verdict::Normal: prev = "ended normally"; break;
            case Verdict::NoClosingNote: prev = "ended without a closing note (closed from the Home screen or Task Manager, power off, or killed)"; break;
            case Verdict::Crashed: prev = "CRASHED (kept as last-crash.txt)"; break;
            case Verdict::Froze: prev = "FROZE (kept as last-crash.txt)"; break;
            default: break;
            }
            o.f("Previous run: %s\r\n\r\n", prev);
            RawWrite(o.b, o.n);
        }

        InstallHandlers();
        try { std::thread(&Watch).detach(); }
        catch (...) {}
    }

    const wchar_t* Notice()
    {
        if (!g_notice[0]) return nullptr;
        ULONGLONG first = g_firstFrame.load(std::memory_order_relaxed);
        if (first && GetTickCount64() - first > 25000) return nullptr;
        return g_notice;
    }

    void DrawNotice(ID2D1DeviceContext* d2d, IDWriteTextFormat* format, ID2D1Brush* panel,
                    ID2D1Brush* text, ID2D1Brush* accent, float width, float height)
    {
        const wchar_t* note = Notice();
        if (!note || !d2d || !format || !text) return;
        float bw = width * 0.8f;
        if (bw > 1200.0f) bw = 1200.0f;
        float bh = 170.0f;
        float bx = (width - bw) * 0.5f, by = height * 0.03f;
        D2D1_ROUNDED_RECT box = D2D1::RoundedRect(D2D1::RectF(bx, by, bx + bw, by + bh), 12.0f, 12.0f);
        if (panel) d2d->FillRoundedRectangle(box, panel);
        if (accent) d2d->DrawRoundedRectangle(box, accent, 2.0f);
        DWRITE_TEXT_ALIGNMENT align = format->GetTextAlignment();
        DWRITE_WORD_WRAPPING wrap = format->GetWordWrapping();
        format->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
        format->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP);
        d2d->DrawText(note, static_cast<UINT32>(wcslen(note)), format, D2D1::RectF(bx + 20, by + 14, bx + bw - 20, by + bh - 10), text);
        format->SetTextAlignment(align);
        format->SetWordWrapping(wrap);
    }
}

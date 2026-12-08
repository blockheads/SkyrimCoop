#pragma once

#include <NoCopyMove.h>

class CrashHandler
{
    PVOID m_handler;
    static LPTOP_LEVEL_EXCEPTION_FILTER m_pUnhandled; // For remembering "original" UnhandledExceptionFilter

  public:
    CrashHandler();
    ~CrashHandler();
    NO_COPY_MOVE(CrashHandler);

    static void RemovePreviousDump(const std::filesystem::path& path);
    // Call once per frame from the main loop; the first call starts the hang watchdog.
    static void OnMainLoopTick() noexcept;
    // Extra state to log when the main loop stalls (runs on the watchdog thread: read-only peeks).
    static void SetHangDiagnostic(void (*apDiagnostic)()) noexcept;
    // A function that waits for a spin lock {owner thread id, count}, and where the lock is in a frame of it: the hang
    // dump then names each stuck thread's lock and its owner.
    using TSpinLockOfFrame = DWORD64 (*)(const CONTEXT& acFrame);
    static void SetSpinLockWait(DWORD64 aFunction, TSpinLockOfFrame apLockOfFrame) noexcept;
    // A suspended thread's return addresses from its context (unwind tables only: no allocation, no loader lock).
    static int Backtrace(const CONTEXT& acContext, DWORD64* apFrames, int aMaxFrames) noexcept;
    // This thread's return addresses past aSkip callers, in place of RtlCaptureStackBackTrace: ends at the first frame
    // with no unwind data (docs/re/systems/stack-walk.md).
    static int CaptureStack(void** apFrames, int aMaxFrames, int aSkip = 0) noexcept;
    static LPTOP_LEVEL_EXCEPTION_FILTER GetOriginalUnhandledExceptionFilter()
    {
        return m_pUnhandled;
    }
};

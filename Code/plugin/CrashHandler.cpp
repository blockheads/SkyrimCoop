#include "CrashHandler.h"
#include <ProcAddress.h>
#include "Breadcrumbs.h"
#include "HeapHistory.h"
#include <Diagnostics/Folders.h>
#include <dbghelp.h>
#include <Hooks/FunctionHook.h>
#include <windows.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <strsafe.h>
#include <tlhelp32.h>
#include <vector>
#include <ScopedSet.h>

using time_point = std::chrono::system_clock::time_point;

namespace
{
std::string SerializeTimePoint(const time_point& time, const std::string& format)
{
    const std::time_t cTime = std::chrono::system_clock::to_time_t(time);
    std::tm tm{};
    gmtime_s(&tm, &cTime); // UTC
    std::stringstream ss;
    ss << std::put_time(&tm, format.c_str());
    return ss.str();
}

// Unwinds with each module's own unwind tables (ntdll only, no loader lock), so it is
// safe on a suspended thread. Returns the number of return addresses written.
std::atomic<DWORD64> s_spinLockWait{0};
std::atomic<CrashHandler::TSpinLockOfFrame> s_spinLockOfFrame{nullptr};

// A suspended thread can unwind through a bad address under Wine (docs/design/testing.md, the stack sampler): a fault
// here ends the backtrace. The vectored handler lets it through to these __except blocks.
thread_local bool t_unwinding = false;

// The faulting steps alone: __try takes no objects with destructors in its function.
bool TryUnwindFrame(DWORD64 aImageBase, PRUNTIME_FUNCTION apFunction, CONTEXT& aContext) noexcept
{
    void* pHandlerData = nullptr;
    DWORD64 establisherFrame = 0;
    __try
    {
        RtlVirtualUnwind(UNW_FLAG_NHANDLER, aImageBase, aContext.Rip, apFunction, &aContext, &pHandlerData, &establisherFrame, nullptr);
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        return false;
    }
    return true;
}

bool TryUnwindLeaf(CONTEXT& aContext) noexcept
{
    __try
    {
        aContext.Rip = *reinterpret_cast<DWORD64*>(aContext.Rsp);
        aContext.Rsp += sizeof(DWORD64);
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        return false;
    }
    return true;
}

bool UnwindFrame(DWORD64 aImageBase, PRUNTIME_FUNCTION apFunction, CONTEXT& aContext) noexcept
{
    const ScopedSet cScope(t_unwinding, true);
    return TryUnwindFrame(aImageBase, apFunction, aContext);
}

bool UnwindLeaf(CONTEXT& aContext) noexcept
{
    const ScopedSet cScope(t_unwinding, true);
    return TryUnwindLeaf(aContext);
}

// apSpinLock: the spin lock a frame of the registered wait function waits for (SetSpinLockWait), else untouched.
int CaptureBacktrace(const CONTEXT& acContext, DWORD64* apFrames, int aMaxFrames, DWORD64* apSpinLock = nullptr)
{
    CONTEXT context = acContext;
    int count = 0;
    // Rip 0 on frame 0 is a call through a null pointer: unwind it like a leaf below.
    while (count < aMaxFrames && (context.Rip || count == 0))
    {
        apFrames[count++] = context.Rip;

        DWORD64 imageBase = 0;
        auto* pFunction = context.Rip ? RtlLookupFunctionEntry(context.Rip, &imageBase, nullptr) : nullptr;
        if (pFunction)
        {
            // The unwound context holds this frame's nonvolatile registers.
            const auto pLockOfFrame = s_spinLockOfFrame.load();
            if (apSpinLock && pLockOfFrame && imageBase + pFunction->BeginAddress == s_spinLockWait.load())
                *apSpinLock = pLockOfFrame(context);
            if (!UnwindFrame(imageBase, pFunction, context))
                break;
        }
        else if (count == 1)
        {
            // Leaf function: the return address is on top of the stack.
            if (!UnwindLeaf(context))
                break;
        }
        else
            break; // No unwind data mid-stack: JIT code or garbage, stop rather than guess.
    }
    return count;
}

// Logs module+offset per frame.
// Symbolize afterwards with scripts/re/symbolize_crash.py (engine IDs + our source lines).
void LogFrames(const DWORD64* apFrames, int aCount)
{
    for (int frame = 0; frame < aCount; ++frame)
    {
        HMODULE module = nullptr;
        GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           reinterpret_cast<LPCWSTR>(apFrames[frame]), &module);
        char path[MAX_PATH] = "?";
        if (module)
            GetModuleFileNameA(module, path, MAX_PATH);
        spdlog::error("  backtrace #{:02} {}+{:#x}", frame, std::filesystem::path(path).filename().string(),
                      apFrames[frame] - reinterpret_cast<uintptr_t>(module));
    }
}

void LogBacktrace(const CONTEXT& acContext)
{
    DWORD64 frames[48];
    LogFrames(frames, CaptureBacktrace(acContext, frames, 48));
}

void LogRegisters(const CONTEXT& acContext)
{
    const auto& c = acContext;
    spdlog::error("  rax {:x} rbx {:x} rcx {:x} rdx {:x} rsi {:x} rdi {:x} rbp {:x} rsp {:x}", c.Rax, c.Rbx, c.Rcx, c.Rdx,
                  c.Rsi, c.Rdi, c.Rbp, c.Rsp);
    spdlog::error("  r8 {:x} r9 {:x} r10 {:x} r11 {:x} r12 {:x} r13 {:x} r14 {:x} r15 {:x}", c.R8, c.R9, c.R10, c.R11, c.R12,
                  c.R13, c.R14, c.R15);
}

// Wine reports a garbage address in rbp or rsp as a stack overflow with no parameters. A real overflow has two.
bool IsBadAccess(const EXCEPTION_RECORD& acRecord)
{
    return acRecord.ExceptionCode == EXCEPTION_ACCESS_VIOLATION ||
           (acRecord.ExceptionCode == EXCEPTION_STACK_OVERFLOW && acRecord.NumberParameters == 0);
}

LONG WINAPI VectoredExceptionHandler(PEXCEPTION_POINTERS pExceptionInfo)
{
    if (t_unwinding)
        return EXCEPTION_CONTINUE_SEARCH;
    static int alreadyCrashed = 0;
    auto retval = EXCEPTION_CONTINUE_SEARCH;

    // Serialize 
    static std::mutex singleThreaded;
    std::lock_guard lock{singleThreaded};

    // Check for severe, not continuable and not software-originated exception
    if (IsBadAccess(*pExceptionInfo->ExceptionRecord) && alreadyCrashed++ == 0)
    {
        spdlog::critical ("{}: : crash occurred!", __FUNCTION__); 
        
        spdlog::error("{}: : exception code is {:x}, at address {}, flags {:x} ", __FUNCTION__,
                      pExceptionInfo->ExceptionRecord->ExceptionCode,
                      pExceptionInfo->ExceptionRecord->ExceptionAddress,
                      pExceptionInfo->ExceptionRecord->ExceptionFlags);
        LogRegisters(*pExceptionInfo->ContextRecord);
        LogBacktrace(*pExceptionInfo->ContextRecord);
        Breadcrumbs::Dump();
        HeapHistory::Dump(*pExceptionInfo->ContextRecord, pExceptionInfo->ExceptionRecord->ExceptionInformation[1]);
        spdlog::default_logger()->flush();

        static volatile bool bMiniDump = true; // NOLINT(misc-const-correctness): set from a debugger
        // CrashLoggerSSE (deployed by the test harness) writes the full report, and a dump when asked:
        // ours would only race it, and MiniDumpWriteDump can deadlock under Wine (it suspends every
        // thread, one of which may hold a lock it needs), which then keeps CrashLogger from running.
        if (bMiniDump && !GetModuleHandleW(L"CrashLogger.dll"))
        {
            HANDLE hDumpFile = nullptr;
            MINIDUMP_EXCEPTION_INFORMATION M;
            char dumpPath[MAX_PATH];

            M.ThreadId = GetCurrentThreadId();
            M.ExceptionPointers = pExceptionInfo;
            M.ClientPointers = 0;

            std::ostringstream oss;
            oss << "crash_" << SerializeTimePoint(std::chrono::system_clock::now(), "UTC_%Y-%m-%d_%H-%M-%S")
                << ".dmp";

            GetModuleFileNameA(nullptr, dumpPath, sizeof(dumpPath));
            const std::filesystem::path modulePath(dumpPath);
            auto subPath = modulePath.parent_path();

            CrashHandler::RemovePreviousDump(subPath);

            subPath /= oss.str();

            hDumpFile = CreateFileA(subPath.string().c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                                    FILE_ATTRIBUTE_NORMAL, nullptr);

            // baseline settings from https://stackoverflow.com/a/63123214/5273909
            const auto dumpSettings = MiniDumpWithDataSegs | MiniDumpWithProcessThreadData | MiniDumpWithHandleData |
                                MiniDumpWithThreadInfo |
                                /*
                                //MiniDumpWithPrivateReadWriteMemory | // this one gens bad dump
                                MiniDumpWithUnloadedModules |
                                MiniDumpWithFullMemoryInfo |
                                MiniDumpWithTokenInformation |
                                MiniDumpWithPrivateWriteCopyMemory |
                                */
                                0;

            MiniDumpWriteDump(GetCurrentProcess(), GetCurrentProcessId(), hDumpFile, static_cast<MINIDUMP_TYPE>(dumpSettings),
                              pExceptionInfo ? &M : nullptr, nullptr, nullptr);

            if (!hDumpFile)
                spdlog::critical("{}: : coredump may have failed.", __FUNCTION__);
            else
            {
                CloseHandle(hDumpFile);
                spdlog::critical("{}: : coredump created -> flush logs.", __FUNCTION__);
            }
        }

        spdlog::default_logger()->flush();

        // Something in STR breaks top-level unhandled exception filters.
        // The Win API for them is pretty clunky (non-atomic, not chainable), 
        // but they can do some important things. If someone actually set one
        // they probably meant it; make sure it actually runs.
        // This will make more CrashLogger mods work with STR.

        // Get the current unhandled exception filter. If it has changed
        // from when STR started up, invoke it here.
        LPTOP_LEVEL_EXCEPTION_FILTER pCurrentUnhandledExceptionFilter = SetUnhandledExceptionFilter(CrashHandler::GetOriginalUnhandledExceptionFilter());
        SetUnhandledExceptionFilter(pCurrentUnhandledExceptionFilter);
        if (pCurrentUnhandledExceptionFilter != CrashHandler::GetOriginalUnhandledExceptionFilter())
        {
            spdlog::critical("{}: : UnhandledExceptionFilter() workaround triggered.", __FUNCTION__);

            singleThreaded.unlock();        // Might reenter, but is safe at this point.
            if ((*pCurrentUnhandledExceptionFilter)(pExceptionInfo) == EXCEPTION_CONTINUE_EXECUTION)
                retval = EXCEPTION_CONTINUE_EXECUTION;
            singleThreaded.lock();
        }
    }
    return retval;
}
} // namespace

// Logs who ends the process: a clean exit (code 0) otherwise leaves no trace in our log.
using TExitProcess = void(WINAPI*)(UINT);
namespace
{
TExitProcess RealExitProcess = nullptr;

void WINAPI HookExitProcess(UINT aExitCode)
{
    spdlog::error("ExitProcess({}) called", aExitCode);
    if (aExitCode == 0)
        Diagnostics::CrashReports::MarkCleanExit(Diagnostics::Folders::RunMarks());
    CONTEXT context{};
    RtlCaptureContext(&context);
    LogBacktrace(context);
    spdlog::default_logger()->flush();
    RealExitProcess(aExitCode);
}
} // namespace

LPTOP_LEVEL_EXCEPTION_FILTER CrashHandler::m_pUnhandled;
CrashHandler::CrashHandler()
{
    // Record the original (or as close as we can get) top-level unhandled exception handler.
    // We grab this so we can see if it is changed, presumably by a mod or even graphics drivers.
    // Something in STR breaks unhandled exception handling, so we'll fake it if necessary.
    // This is the only way to get the current setting, but the race is small.
    m_pUnhandled = SetUnhandledExceptionFilter(nullptr);
    SetUnhandledExceptionFilter(m_pUnhandled);

    m_handler = AddVectoredExceptionHandler(1, &VectoredExceptionHandler);

    RealExitProcess = ProcAddress<TExitProcess>(GetModuleHandleW(L"kernel32.dll"), "ExitProcess");
    if (RealExitProcess)
        HOOK_IMMEDIATE(&RealExitProcess, &HookExitProcess);
}

namespace
{
// Set when the plugin unloads (hot reload): wakes the watchdog so it exits at once.
HANDLE s_watchdogStop = CreateEventW(nullptr, TRUE, FALSE, nullptr);
HANDLE s_watchdogThread = nullptr;
} // namespace

// The plugin unloads (hot reload): nothing of ours may run afterwards.
CrashHandler::~CrashHandler()
{
    if (m_handler)
        RemoveVectoredExceptionHandler(m_handler);
    if (s_watchdogThread)
    {
        SetEvent(s_watchdogStop);
        WaitForSingleObject(s_watchdogThread, 3000);
        CloseHandle(s_watchdogThread);
        s_watchdogThread = nullptr;
    }
}

void CrashHandler::RemovePreviousDump(const std::filesystem::path& path)
{
    for (auto& entry : std::filesystem::directory_iterator(path))
    {
        if (entry.path().string().find("crash") != std::string::npos)
        {
            DeleteFileA(entry.path().string().c_str());
        }
    }
}

namespace
{
std::atomic<uint64_t> s_mainLoopTicks{0};
std::atomic<void (*)()> s_hangDiagnostic{nullptr};
} // namespace

void CrashHandler::SetHangDiagnostic(void (*apDiagnostic)()) noexcept
{
    s_hangDiagnostic = apDiagnostic;
}

void CrashHandler::SetSpinLockWait(DWORD64 aFunction, TSpinLockOfFrame apLockOfFrame) noexcept
{
    s_spinLockOfFrame = apLockOfFrame;
    s_spinLockWait = aFunction;
}

int CrashHandler::Backtrace(const CONTEXT& acContext, DWORD64* apFrames, int aMaxFrames) noexcept
{
    return CaptureBacktrace(acContext, apFrames, aMaxFrames);
}

__declspec(noinline) int CrashHandler::CaptureStack(void** apFrames, int aMaxFrames, int aSkip) noexcept
{
    constexpr int cMost = 64;
    CONTEXT context;
    RtlCaptureContext(&context);
    DWORD64 frames[cMost];
    // Frame 0 is this function.
    const int cFirst = aSkip + 1;
    const int cCount = CaptureBacktrace(context, frames, std::min(cMost, aMaxFrames + cFirst));
    int kept = 0;
    for (int i = cFirst; i < cCount; ++i)
        apFrames[kept++] = reinterpret_cast<void*>(frames[i]); // NOLINT(clang-analyzer-security.ArrayBound): cCount <= cMost
    return kept;
}

namespace
{
// The spin lock a stuck thread waits for, read after the threads run again (a copy: it may be freed memory).
void LogSpinLock(DWORD64 aLock)
{
    uint32_t lock[2]{};
    SIZE_T read = 0;
    if (!ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<LPCVOID>(aLock), lock, sizeof(lock), &read) || read != sizeof(lock))
    {
        spdlog::error("  waits for spin lock {:#x}: unreadable", aLock);
        return;
    }
    bool live = false;
    if (const HANDLE cSnapshot = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0); cSnapshot != INVALID_HANDLE_VALUE)
    {
        THREADENTRY32 entry{sizeof(entry)};
        for (BOOL more = Thread32First(cSnapshot, &entry); more && !live; more = Thread32Next(cSnapshot, &entry))
            live = entry.th32OwnerProcessID == GetCurrentProcessId() && entry.th32ThreadID == lock[0];
        CloseHandle(cSnapshot);
    }
    spdlog::error("  waits for spin lock {:#x}: owner thread {} ({}), count {}", aLock, lock[0],
                  lock[0] == 0 ? "none" : live ? "alive" : "no such thread", lock[1]);
}

// After a stall: the stack of every other thread (a stuck worker the main thread waits for is
// otherwise invisible). Each thread is suspended only while capturing.
void LogOtherThreadsInOurCode(DWORD aMainThreadId)
{
    HMODULE ourModule = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       reinterpret_cast<LPCWSTR>(&LogOtherThreadsInOurCode), &ourModule);
    const auto cOurBase = reinterpret_cast<DWORD64>(ourModule);
    DWORD64 ourEnd = cOurBase;
    {
        const auto* pDos = reinterpret_cast<const IMAGE_DOS_HEADER*>(ourModule);
        const auto* pNt = reinterpret_cast<const IMAGE_NT_HEADERS*>(reinterpret_cast<const uint8_t*>(ourModule) + pDos->e_lfanew);
        ourEnd = cOurBase + pNt->OptionalHeader.SizeOfImage;
    }

    struct Captured
    {
        DWORD Id;
        CONTEXT Context;
        DWORD64 Frames[32];
        int Count;
        DWORD64 SpinLock;
    };
    std::vector<DWORD> threadIds;
    const HANDLE cSnapshot = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    if (cSnapshot == INVALID_HANDLE_VALUE)
        return;
    THREADENTRY32 entry{sizeof(entry)};
    for (BOOL more = Thread32First(cSnapshot, &entry); more; more = Thread32Next(cSnapshot, &entry))
        if (entry.th32OwnerProcessID == GetCurrentProcessId() && entry.th32ThreadID != aMainThreadId &&
            entry.th32ThreadID != GetCurrentThreadId())
            threadIds.push_back(entry.th32ThreadID);
    CloseHandle(cSnapshot);

    std::vector<Captured> captured(threadIds.size());
    size_t used = 0;
    for (const DWORD cId : threadIds)
    {
        const HANDLE cThread = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT, FALSE, cId);
        if (!cThread)
            continue;
        if (SuspendThread(cThread) != static_cast<DWORD>(-1))
        {
            Captured& slot = captured[used];
            slot.Context.ContextFlags = CONTEXT_FULL;
            slot.Id = cId;
            slot.SpinLock = 0;
            slot.Count = GetThreadContext(cThread, &slot.Context) ? CaptureBacktrace(slot.Context, slot.Frames, 32, &slot.SpinLock) : 0;
            ResumeThread(cThread);
            ++used;
        }
        CloseHandle(cThread);
    }

    for (size_t i = 0; i < used; ++i)
    {
        const Captured& cThread = captured[i];
        const bool cInOurCode = std::any_of(cThread.Frames, cThread.Frames + cThread.Count,
                                            [&](DWORD64 aFrame) { return aFrame >= cOurBase && aFrame < ourEnd; });
        spdlog::error("HangWatchdog: thread {}{}:", cThread.Id, cInOurCode ? " (our code on its stack)" : "");
        LogFrames(cThread.Frames, cThread.Count);
        LogRegisters(cThread.Context); // what a loop that never ends is working on
        if (cThread.SpinLock)
            LogSpinLock(cThread.SpinLock);
    }
}

// Logs the main thread's stack when the main loop stops ticking for 10s, once per stall.
DWORD WINAPI HangWatchdog(LPVOID apMainThread)
{
    const HANDLE cMainThread = apMainThread;
    uint64_t lastTicks = 0;
    int stalledSeconds = 0;
    while (WaitForSingleObject(s_watchdogStop, 1000) == WAIT_TIMEOUT)
    {
        const uint64_t cTicks = s_mainLoopTicks.load(std::memory_order_relaxed);
        stalledSeconds = cTicks == lastTicks ? stalledSeconds + 1 : 0;
        lastTicks = cTicks;
        if (stalledSeconds != 10)
            continue;

        if (SuspendThread(cMainThread) == static_cast<DWORD>(-1))
            continue;
        // Nothing that can take a lock (logging, allocation, loader) while it is suspended.
        CONTEXT context{};
        context.ContextFlags = CONTEXT_FULL;
        DWORD64 frames[48];
        int frameCount = 0;
        DWORD64 spinLock = 0;
        if (GetThreadContext(cMainThread, &context))
            frameCount = CaptureBacktrace(context, frames, 48, &spinLock);
        ResumeThread(cMainThread);

        spdlog::error("HangWatchdog: main loop stalled for 10s after {} ticks", cTicks);
        LogFrames(frames, frameCount);
        LogRegisters(context);
        if (spinLock)
            LogSpinLock(spinLock);
        LogOtherThreadsInOurCode(GetThreadId(cMainThread));
        if (auto* pDiagnostic = s_hangDiagnostic.load())
            pDiagnostic();
        // Flush on this thread even when frames stop. Plugin uses thread-safe file and console sinks.
        // The diagnostic ring locks its own writes and has nothing to flush.
        spdlog::default_logger()->flush();
    }
    CloseHandle(cMainThread);
    return 0;
}
} // namespace

void CrashHandler::OnMainLoopTick() noexcept
{
    if (s_mainLoopTicks.fetch_add(1, std::memory_order_relaxed) != 0)
        return;

    HANDLE mainThread = nullptr;
    DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &mainThread,
                    THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION, FALSE, 0);
    s_watchdogThread = CreateThread(nullptr, 0, &HangWatchdog, mainThread, 0, nullptr);
}

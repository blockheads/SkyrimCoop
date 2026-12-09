
#include <BSSystem/BSThread.h>
#include <HookSwitch.h>
#include <base/threading/ThreadUtils.h>
#include <Hooks/FunctionHook.h>
#include <Hooks/Initializer.h>
#include <Hooks/Sides.h>
#include <VersionDb.h>
#include <Functions/Core.h>

namespace
{
struct BSThread_Initialize : Hooks::Detour<68261>
{
    static void Hook(BSThread* apThis, int aStackSize, const char* apName)
    {
        Real(apThis, aStackSize, apName);

        if (!apName && apThis->m_ThreadHandle)
            spdlog::warn("Unnamed thread started: {}", apThis->m_ThreadID);

        // this means the thread was successfully created
        if (apThis->m_ThreadHandle)
        {
            const bool result = Base::SetThreadName(apThis->m_ThreadHandle, apName);
            if (!result)
            {
                spdlog::warn("Failed to set thread name for tid {} to {}", apThis->m_ThreadID, apName);
            }
        }
    }
};

// bsthreadutils
// hook this in order to redirect the game to use the new naming apis (windows 10+)
void Hook_SetThreadName(uint32_t aThreadId, const char* apThreadName)
{
    // query thread handle
    if (auto hThread = ::OpenThread(THREAD_QUERY_INFORMATION, FALSE, aThreadId))
    {
        Base::SetThreadName(hThread, apThreadName);

        ::CloseHandle(hThread);
    }
    else
        spdlog::warn("Hook_SetThreadName(): Unable to query thread handle :(");
}

Hooks::Initializer s_BSThreadInit(
    []
    {
        const HookGate cGate(__FILE__);
        // need to detour this for now :/
        Hooks::InstallImmediate<BSThread_Initialize>();

        const VersionDbPtr<uint8_t> setThreadName(69066);
        Hooks::Jump(setThreadName.Get(), &Hook_SetThreadName);

    });
} // namespace

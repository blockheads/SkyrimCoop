#include <Functions/SaveLoad.h>
#include <Hooks/Initializer.h>
#include <Hooks/Detour.h>
#include <Intercepts/SaveRequests.h>
#include <RuntimeVersion.h>
#include <SaveLoadManager.h>
#include <VersionDb.h>
#include <intrin.h>
#include <spdlog/spdlog.h>

namespace Hooks
{
namespace
{
SaveRequestCallbacks s_callbacks{};
const void* s_consoleReturn{};
constexpr int32_t kSynchronous = 2;

SaveCall Source(int32_t aDevice, const void* apCaller)
{
    if (aDevice == 3 || aDevice == 5)
        return SaveCall::Autosave;
    if (aDevice == 4)
        return SaveCall::Quicksave;

    // Journal overwrite (35533) tests the result. Only the known 22940 return site ignores it.
    if (aDevice == kSynchronous && s_consoleReturn && apCaller == s_consoleReturn)
        return SaveCall::Console;
    return SaveCall::Manual;
}

bool Forward(SaveCall aCall, const char* apName = nullptr)
{
    return !s_callbacks.forward || s_callbacks.forward(aCall, apName);
}

struct SaveImpl : Hooks::Detour<35727>
{
    static bool Write(const SaveInvocation& aSave)
    {
        return Real(aSave.manager, aSave.device, aSave.outputStats, aSave.name);
    }

    static bool Hook(BGSSaveLoadManager* apManager, int32_t aDevice, uint32_t aOutputStats, const char* apName)
    {
        if (!s_callbacks.save)
            return Real(apManager, aDevice, aOutputStats, apName);
        return s_callbacks.save(Source(aDevice, _ReturnAddress()), {apManager, aDevice, aOutputStats, apName}, {});
    }
};

struct LoadImpl : Hooks::Detour<35728>
{
    static bool Hook(BGSSaveLoadManager* apManager, const char* apName, int32_t aDevice, uint32_t aOutputStats,
                     bool aCheckForMods)
    {
        return Forward(SaveCall::Load, apName) && Real(apManager, apName, aDevice, aOutputStats, aCheckForMods);
    }
};

struct QueueSaveLoad : Hooks::Detour<35769>
{
    static void Hook(BGSSaveLoadManager* apManager, uint32_t aEvent)
    {
        // 35772 can requeue internally. 35727 checks again at the actual save.
        switch (aEvent)
        {
        case 0xF0000040:
        case 0xF0000080:
        case 0xF0000800:
            if (!Forward(SaveCall::QueueAutosave))
                return;
            break;
        case 0xF0000200:
            if (!Forward(SaveCall::QueueQuicksave))
                return;
            break;
        case 0xD0000400: // Quickload
        case 0xD0000100: // Continue and death reload bypass 35728.
            if (!Forward(SaveCall::QueuedLoad))
                return;
            break;
        default:
            break;
        }
        Real(apManager, aEvent);
    }
};

Initializer s_requests([] {
    if constexpr (SkyrimRuntime::ConsoleSaveReturn != 0)
    {
        const VersionDbPtr<uint8_t> console(22940);
        if (const auto* start = console.Get())
            s_consoleReturn = start + SkyrimRuntime::ConsoleSaveReturn;
    }
    if (!s_consoleReturn)
        spdlog::warn("No verified console save site for Skyrim {}. Device 2 saves will run synchronously.",
                     SkyrimRuntime::Name);

    Install<SaveImpl>();
    Install<LoadImpl>();
    Install<QueueSaveLoad>();
});
} // namespace

void SetSaveRequestCallbacks(SaveRequestCallbacks aCallbacks)
{
    s_callbacks = aCallbacks;
}

const char* SaveInvocation::FileName() const
{
    return device == kSynchronous ? name : nullptr;
}

bool SaveInvocation::Run() const
{
    return manager && SaveImpl::Write(*this);
}

void RunDeferredSave(const DeferredSave& aSave)
{
    if (s_callbacks.save)
        s_callbacks.save(SaveCall::Console,
                         {BGSSaveLoadManager::Get(), kSynchronous, aSave.outputStats, aSave.name.c_str()}, aSave.world);
}
} // namespace Hooks

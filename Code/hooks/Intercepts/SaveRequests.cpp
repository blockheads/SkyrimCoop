#include <CallSites.h>
#include <Functions/Core.h>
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
const void* s_journalReturn{};
constexpr int32_t kSynchronous = 2;

SaveCall Source(int32_t aDevice, const void* apCaller)
{
    switch (aDevice)
    {
    case 3:
    case 5:
        return SaveCall::Autosave;
    case 4:
        return SaveCall::Quicksave;
    case kSynchronous:
        break;
    default:
        return SaveCall::Manual;
    }
    // 52923 tail-jumps. Inside 35533 the return address is different and the result is synchronous.
    if (!apCaller)
        return SaveCall::Manual;
    if (apCaller == s_journalReturn)
        return SaveCall::Journal;
    return apCaller == s_consoleReturn ? SaveCall::Console : SaveCall::Manual;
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

// Defer the whole overwrite, before 35533 can decide to delete the selected save.
struct JournalOverwrite : Detour<35533>
{
    static bool Hook(GameplaySaveEntry* apEntry)
    {
        if (!s_callbacks.save || !s_journalReturn || _ReturnAddress() != s_journalReturn)
            return Real(apEntry);
        if (!apEntry || !apEntry->fileName.data)
            return false;
        return s_callbacks.save(SaveCall::Journal,
                                {BGSSaveLoadManager::Get(), kSynchronous, 0, apEntry->fileName.data, apEntry->fileTime},
                                {});
    }
};

// 35727 has generated the name here, including for a queued quicksave or autosave.
struct CreateSaveFile : Detour<35724>
{
    static BGSSaveLoadFile** Hook(BGSSaveLoadManager* apManager, BGSSaveLoadFile** appFile, const char* apName,
                                  bool aTemporary, int32_t aDevice)
    {
        auto** result = Real(apManager, appFile, apName, aTemporary, aDevice);
        if (s_callbacks.created && appFile && *appFile)
            s_callbacks.created(reinterpret_cast<uintptr_t>(*appFile), apName, aTemporary, aDevice);
        return result;
    }
};

struct WriteSaveFile : Detour<109353>
{
    static void* Hook(void* apUtility, BGSSaveLoadFile** appFile, void* apRequest)
    {
        // The original dispatches 35773 (rename) and can release the file.
        const auto file = appFile ? reinterpret_cast<uintptr_t>(*appFile) : 0;
        auto* result = Real(apUtility, appFile, apRequest);
        if (s_callbacks.written && file)
            s_callbacks.written(file);
        return result;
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

// 35772 can requeue internally. 35727 checks again at the actual save.
bool ForwardEvent(uint32_t aEvent)
{
    switch (aEvent)
    {
    case 0xF0000040:
    case 0xF0000080:
    case 0xF0000800:
        return Forward(SaveCall::QueueAutosave);
    case 0xF0000200:
        return Forward(SaveCall::QueueQuicksave);
    case 0xD0000400: // Quickload
    case 0xD0000100: // Continue and death reload bypass 35728.
        return Forward(SaveCall::QueuedLoad);
    default:
        return true;
    }
}

struct QueueSaveLoad : Hooks::Detour<35769>
{
    static void Hook(BGSSaveLoadManager* apManager, uint32_t aEvent)
    {
        if (ForwardEvent(aEvent))
            Real(apManager, aEvent);
    }
};

Initializer s_requests([] {
    s_consoleReturn = Engine::CallReturn(22940, SkyrimRuntime::ConsoleSaveReturn, 35727);
    if (!s_consoleReturn)
        spdlog::warn("No verified console save site for Skyrim {}. Console saves will run synchronously.",
                     SkyrimRuntime::Name);

    if constexpr (SkyrimRuntime::JournalSaveReturn != 0)
    {
        s_journalReturn = Engine::VirtualReturn(82641, SkyrimRuntime::JournalSaveReturn, SkyrimRuntime::JournalSaveCall);
        Install<JournalOverwrite>();
    }
    Install<CreateSaveFile>();
    Install<WriteSaveFile>();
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
        s_callbacks.save(aSave.call, aSave.Replay(BGSSaveLoadManager::Get()), aSave.world);
}
} // namespace Hooks

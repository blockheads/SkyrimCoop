#include <Functions/SaveLoad.h>
#include <Hooks/Initializer.h>
#include <Hooks/Sides.h>
#include <Intercepts/SaveRequests.h>
#include <NoCopyMove.h>
#include <RuntimeVersion.h>
#include <SaveLoadManager.h>
#include <ScopedSet.h>
#include <VersionDb.h>
#include <atomic>
#include <intrin.h>

namespace Hooks
{
namespace
{
SaveRequestCallbacks s_callbacks{};
thread_local const SaveRecords* s_records{};
constexpr int32_t kSynchronous = 2;

SaveCall Source(int32_t aDevice, const void* apCaller)
{
    if (aDevice == 3 || aDevice == 5)
        return SaveCall::Autosave;
    if (aDevice == 4)
        return SaveCall::Quicksave;

    // Steam 1.7.104. 22940 ignores the result at +0xC9. The Journal's overwrite (35533) deletes on success.
    if (aDevice != kSynchronous || SkyrimRuntime::Name != "1.7.104.0")
        return SaveCall::Manual;
    const VersionDbPtr<uint8_t> console(22940);
    const auto* start = console.Get();
    return start && apCaller == start + 0xC9 ? SaveCall::Console : SaveCall::Manual;
}

void Refused(SaveCall aCall, uint64_t aWorld)
{
    if (s_callbacks.refused)
        s_callbacks.refused(aCall, aWorld);
}

bool Forward(SaveCall aCall, const char* apName = nullptr)
{
    if (!s_callbacks.permission)
        return true;
    const auto answer = s_callbacks.permission(aCall, apName, {});
    if (answer.step == SavePermission::Refuse)
        Refused(aCall, answer.world);
    return answer.step == SavePermission::Forward;
}

// SKSE has one output stream. Never wait on another saving thread or recurse into that stream.
struct SaveClaim
{
    SaveClaim() = default;
    NO_COPY_MOVE(SaveClaim);

    static inline std::atomic_flag s_writing{};
    const bool acquired{!s_writing.test_and_set()};

    ~SaveClaim()
    {
        if (acquired)
            s_writing.clear();
    }
};

struct SaveImpl : Hooks::Detour<35727>
{
    static bool Write(BGSSaveLoadManager* apManager, int32_t aDevice, uint32_t aOutputStats, const char* apName,
                      const SaveRecords& aRecords)
    {
        const SaveClaim claim{};
        if (!claim.acquired || !aRecords || aRecords->empty())
            return false;
        // SKSE calls the serialization handler inside 35727, including for devices with asynchronous disk writes.
        const ScopedSet scope(s_records, &aRecords);
        return Real(apManager, aDevice, aOutputStats, apName);
    }

    static bool Hook(BGSSaveLoadManager* apManager, int32_t aDevice, uint32_t aOutputStats, const char* apName)
    {
        if (!s_callbacks.permission)
            return Real(apManager, aDevice, aOutputStats, apName);
        if (s_records)
            return false;

        const auto call = Source(aDevice, _ReturnAddress());
        const auto answer = s_callbacks.permission(call, aDevice == kSynchronous ? apName : nullptr, {});
        switch (answer.step)
        {
        case SavePermission::Forward:
            return Real(apManager, aDevice, aOutputStats, apName);
        case SavePermission::Write:
            return Write(apManager, aDevice, aOutputStats, apName, answer.records);
        case SavePermission::Defer:
            if (call == SaveCall::Console && apName && s_callbacks.defer &&
                s_callbacks.defer({answer.world, aOutputStats, apName}))
                return true;
            [[fallthrough]];
        case SavePermission::Refuse:
            Refused(call, answer.world);
            return false;
        case SavePermission::Cancel:
            return false;
        }
        return false;
    }

    static DeferredSaveResult Run(const DeferredSave& aSave)
    {
        if (!s_callbacks.permission || s_records)
            return DeferredSaveResult::Cancelled;
        const auto answer = s_callbacks.permission(SaveCall::Console, nullptr, aSave.world);
        if (answer.world != aSave.world || answer.step == SavePermission::Cancel)
            return DeferredSaveResult::Cancelled;
        if (answer.step != SavePermission::Write)
            return DeferredSaveResult::Refused;
        auto* manager = BGSSaveLoadManager::Get();
        if (!manager || !Write(manager, kSynchronous, aSave.outputStats, aSave.name.c_str(), answer.records))
            return DeferredSaveResult::Failed;
        return DeferredSaveResult::Saved;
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
    Install<SaveImpl>();
    Install<LoadImpl>();
    Install<QueueSaveLoad>();
});
} // namespace

void SetSaveRequestCallbacks(SaveRequestCallbacks aCallbacks)
{
    s_callbacks = aCallbacks;
}

DeferredSaveResult RunDeferredSave(const DeferredSave& aSave)
{
    return SaveImpl::Run(aSave);
}

SaveRecords SavingRecords()
{
    return s_records ? *s_records : nullptr;
}
} // namespace Hooks

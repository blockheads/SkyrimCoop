#include <Forms/FormChanges.h>

#include <Forms/TESForm.h>
#include <SaveLoad.h>

#include <array>
#include <atomic>
#include <Hooks/FunctionHook.h>
#include <Hooks/Initializer.h>
#include <Hooks/Sides.h>
#include <VersionDb.h>
#include <HookSwitch.h>
#include <Functions/Forms.h>
#include <Functions/SaveLoad.h>

namespace FormChanges
{
namespace
{
std::array<std::atomic<Watcher>, 6> s_watchers{};

void Notify(const TESForm* apForm, uint32_t aFlags, bool aForced, bool aRecorded) noexcept
{
    if (!apForm)
        return;
    for (const auto& cSlot : s_watchers)
        if (const Watcher cWatcher = cSlot.load(std::memory_order_acquire))
            cWatcher(*apForm, aFlags, aForced, aRecorded);
}

// Both return whether the funnel recorded the change (the forced one in its low byte).
struct AddChange : Hooks::Detour<14607>
{
    static bool Hook(TESForm* apThis, uint32_t aFlags)
    {
        const bool cRecorded = Real(apThis, aFlags);
        Notify(apThis, aFlags, false, cRecorded);
        return cRecorded;
    }
};

struct AddChangeForced : Hooks::Detour<14608>
{
    static uint64_t Hook(TESForm* apThis, uint32_t aFlags)
    {
        const uint64_t cResult = Real(apThis, aFlags);
        Notify(apThis, aFlags, true, (cResult & 0xFF) != 0);
        return cResult;
    }
};

// The change records' own remove (35511, (map, form id, flags)): TESForm::RemoveChange (14609) calls it, and so does
// StoreChangesOnUnload (35570) for the flags a reference it stores or demotes does not keep. Recorded: the record held
// a flag before and not after.
struct RemoveFlags : Hooks::Detour<35511>
{
    static bool Hook(void* apThis, uint32_t aFormId, uint32_t aFlags)
    {
        const BGSSaveLoadGame* pSaveLoad = BGSSaveLoadGame::Get();
        const TESForm* pForm = TESForm::GetById(aFormId);
        const bool cHeld = pForm && pSaveLoad && pSaveLoad->HasChange(*pForm, aFlags);
        const bool cResult = Real(apThis, aFormId, aFlags);
        if (cHeld)
            Notify(pForm, aFlags, false, !pSaveLoad->HasChange(*pForm, aFlags));
        return cResult;
    }
};

Hooks::Initializer s_formChangesHooks(
    []
    {
        const HookGate cGate(__FILE__);
        Hooks::Install<AddChange>();
        Hooks::Install<AddChangeForced>();
        Hooks::Install<RemoveFlags>();
    });
} // namespace

bool Watch(Watcher aWatcher) noexcept
{
    for (auto& slot : s_watchers)
    {
        Watcher expected = nullptr;
        if (slot.compare_exchange_strong(expected, aWatcher, std::memory_order_acq_rel))
            return true;
    }
    return false;
}

void Unwatch(Watcher aWatcher) noexcept
{
    for (auto& slot : s_watchers)
    {
        Watcher expected = aWatcher;
        slot.compare_exchange_strong(expected, nullptr, std::memory_order_acq_rel);
    }
}
} // namespace FormChanges

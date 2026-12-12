#include <Functions/SaveLoad.h>
#include <Hooks/Initializer.h>
#include <Hooks/Sides.h>
#include <Intercepts/SaveRequests.h>
#include <SaveLoadManager.h>
#include <utility>

namespace Hooks
{
namespace
{
SaveRequestCallbacks s_callbacks{};
constexpr int32_t kSynchronous = 2;

bool ScratchCall()
{
    return s_callbacks.scratch && s_callbacks.scratch();
}

struct SaveImpl : Hooks::Detour<35727>
{
    static bool Hook(BGSSaveLoadManager* apManager, int32_t aDevice, uint32_t aOutputStats, const char* apName)
    {
        if (!s_callbacks.allowSave || (aDevice == kSynchronous && ScratchCall()))
            return Real(apManager, aDevice, aOutputStats, apName);

        const auto world = s_callbacks.allowSave(aDevice == 3 || aDevice == 5);
        if (!world)
            return false;
        if (aDevice != kSynchronous)
            return Real(apManager, aDevice, aOutputStats, apName);

        // A console save can arrive while VM jobs run. Never keep the manager or the caller's name pointer.
        DeferredSave request{*world, aOutputStats, std::nullopt};
        if (apName)
            request.name.emplace(apName);
        return s_callbacks.defer && s_callbacks.defer(std::move(request));
    }

    static bool Run(const DeferredSave& aSave)
    {
        if (!s_callbacks.allowSave || s_callbacks.allowSave(false) != aSave.world)
            return false;
        auto* manager = BGSSaveLoadManager::Get();
        return manager && Real(manager, kSynchronous, aSave.outputStats, aSave.name ? aSave.name->c_str() : nullptr);
    }
};

struct LoadImpl : Hooks::Detour<35728>
{
    static bool Hook(BGSSaveLoadManager* apManager, const char* apName, int32_t aDevice, uint32_t aOutputStats,
                     bool aCheckForMods)
    {
        if (s_callbacks.allowLoad && !ScratchCall() && !s_callbacks.allowLoad(true))
            return false;
        return Real(apManager, apName, aDevice, aOutputStats, aCheckForMods);
    }
};

struct QueueSaveLoad : Hooks::Detour<35769>
{
    static void Hook(BGSSaveLoadManager* apManager, uint32_t aEvent)
    {
        // 35772 displays "Quicksaving..." two passes before calling Save_Impl.
        constexpr uint32_t kQuicksave = 0xF0000200;
        if (aEvent == kQuicksave && s_callbacks.allowSave && !s_callbacks.allowSave(false))
            return;

        // Quickload and Continue (also used after death) bypass Load_Impl. Leave in-flight file events alone.
        constexpr uint32_t kQuickload = 0xD0000400;
        constexpr uint32_t kContinue = 0xD0000100;
        if ((aEvent == kQuickload || aEvent == kContinue) && s_callbacks.allowLoad && !s_callbacks.allowLoad(false))
            return;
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

bool RunDeferredSave(const DeferredSave& aSave)
{
    return SaveImpl::Run(aSave);
}
} // namespace Hooks

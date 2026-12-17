#include <BSCore/LockOrder.h>
#include <Functions/SaveLoad.h>
#include <Hooks/Initializer.h>
#include <Hooks/Detour.h>
#include <Intercepts/Loading.h>

namespace Hooks
{
namespace
{
LoadCallbacks s_observe;

// This is the caller of SKSE's patched load. The original may release *appFile.
struct RunLoad : Detour<442580>
{
    static bool Hook(BGSSaveLoadManager* apManager, BGSSaveLoadFile** appFile, int32_t aDevice, uint8_t aFlag,
                     uint8_t aCheck, uint32_t aRequest)
    {
        if (s_observe.started)
            s_observe.started(appFile ? *appFile : nullptr);
        const auto loaded = Real(apManager, appFile, aDevice, aFlag, aCheck, aRequest);
        if (s_observe.finished)
            s_observe.finished(loaded);
        return loaded;
    }
};

struct Prepare : Detour<35779>
{
    static uint64_t Hook(BGSSaveLoadManager* apManager, uint32_t aRequest)
    {
        if (s_observe.preparing)
            s_observe.preparing();
        return Real(apManager, aRequest);
    }
};

Initializer s_loading([] {
    LockOrder::IgnoreFrames(EntryOf<RunLoad>());
    Install<RunLoad>();
    Install<Prepare>();
});
} // namespace

void WatchLoads(LoadCallbacks aCallbacks)
{
    s_observe = aCallbacks;
}
} // namespace Hooks

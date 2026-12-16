#include <DirectCall.h>
#include <Functions/Actor.h>
#include <Functions/Interface.h>
#include <HookSwitch.h>
#include <Hooks/Initializer.h>
#include <Hooks/Memory.h>
#include <Hooks/Detour.h>
#include <Intercepts/Maps.h>
#include <RuntimeVersion.h>
#include <spdlog/spdlog.h>

namespace Hooks
{
namespace
{
MapCallbacks s_maps{};
Engine::SignatureOf<40535>* s_pick{};
Engine::SignatureOf<40536>* s_remove{};
Engine::SignatureOf<82256>* s_compass{};

void Pick(PlayerCharacter* apPlayer, NiPoint3* apPoint, TESForm* apWorld)
{
    if (apPoint && apWorld && (!s_maps.pick || s_maps.pick(*apPoint, *apWorld)))
        s_pick(apPlayer, apPoint, apWorld);
}

void Remove(PlayerCharacter* apPlayer)
{
    if (!s_maps.remove || s_maps.remove())
        s_remove(apPlayer);
}

bool Compass(void* apInterface, void* apData, GFxValue* apResult, const char* apMethod, const GFxValue* apArgs,
             uint32_t aCount, bool aDisplayObject)
{
    if (s_maps.beforeCompass)
        s_maps.beforeCompass();
    const bool drew = s_compass(apInterface, apData, apResult, apMethod, apArgs, aCount, aDisplayObject);
    if (s_maps.afterCompass)
        s_maps.afterCompass(drew);
    return drew;
}

struct Refresh : Detour<53111>
{
    static constexpr bool kRecorded = false;
    static uint64_t Hook(MapMenu* apMenu)
    {
        const auto result = Real(apMenu);
        if (s_maps.draw && apMenu)
            s_maps.draw(*apMenu);
        return result;
    }
};

template <uint32_t Id>
void InstallCall(uint32_t aCaller, ptrdiff_t aOffset, Engine::SignatureOf<Id>*& aOriginal, Engine::SignatureOf<Id>* aHook)
{
    if (!aOffset)
        return;
    ENGINE_FUNCTION(target, Id);
    const VersionDbPtr<uint8_t> caller(aCaller);
    if (const auto* site = DirectCall::Match(caller.Get(), aOffset, reinterpret_cast<uintptr_t>(target.Get())))
        SwapCall(site, aOriginal, aHook);
    else
        spdlog::warn("Map call {} in {} changed, keeping its native call", Id, aCaller);
}

Initializer s_mapHooks([] {
    const HookGate gate(__FILE__);
    if (PatchesSuppressed())
        return;
    InstallCall<40535>(53114, SkyrimRuntime::MapPickCall, s_pick, &Pick);
    InstallCall<40536>(53128, SkyrimRuntime::MapClearCall, s_remove, &Remove);
    InstallCall<82256>(51668, SkyrimRuntime::CompassCall, s_compass, &Compass);
    Install<Refresh>();
});
} // namespace

void SetMapCallbacks(MapCallbacks aCallbacks)
{
    s_maps = aCallbacks;
}
} // namespace Hooks

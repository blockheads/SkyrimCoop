#include <BSCore/LockOrder.h>
#include <Functions/Core.h>
#include <Functions/Interface.h>
#include <HookSwitch.h>
#include <DirectCall.h>
#include <Hooks/Initializer.h>
#include <Hooks/Memory.h>
#include <Hooks/Detour.h>
#include <Intercepts/LiveMenus.h>
#include <PlayerCharacter.h>
#include <RuntimeVersion.h>
#include <VersionDb.h>
#include <cstring>

namespace Hooks
{
namespace
{
LiveMenuCallbacks s_callbacks{};

bool (*s_find)(UI*, IMenu*, IMenu***);
bool OnStack(UI* apUi, IMenu* apMenu, IMenu*** apFound)
{
    const bool present = s_find(apUi, apMenu, apFound);
    if (!present && apMenu && s_callbacks.opening)
        s_callbacks.opening(*apUi, *apMenu);
    return present;
}

using Mode = bool (*)(uint32_t);
template <uint32_t Id> Mode s_mode{};
template <uint32_t Id> bool MenuMode(uint32_t aMode)
{
    if (s_callbacks.playing && s_callbacks.playing())
        return false;
    return s_mode<Id>(aMode);
}

template <uint32_t Id> void ModeCall(ptrdiff_t aOffset)
{
    const VersionDbPtr<uint8_t> function(Id);
    const VersionDbPtr<uint8_t> mode(35406);
    auto* site = function.Get();
    if (site && DirectCall::Target(site + aOffset) == reinterpret_cast<uintptr_t>(mode.Get()))
        SwapCall(site + aOffset, s_mode<Id>, &MenuMode<Id>);
}

// 52345 fills the race menu's sliders only outside job mode 1. Our own update between frames may.
Mode s_sliderMode{};
bool SliderMode(uint32_t aMode)
{
    if (s_callbacks.sliders && s_callbacks.sliders())
        return false;
    return s_sliderMode(aMode);
}

void InstallSliders()
{
    const VersionDbPtr<uint8_t> race(52345);
    const VersionDbPtr<uint8_t> mode(35406);
    auto* site = race.Get();
    if (site && DirectCall::Target(site + SkyrimRuntime::RaceModeCall) == reinterpret_cast<uintptr_t>(mode.Get()))
        SwapCall(site + SkyrimRuntime::RaceModeCall, s_sliderMode, &SliderMode);
}

uintptr_t PlayerModel(PlayerCharacter* apPlayer)
{
    return apPlayer->GetNiNode() || (s_callbacks.mapOpen && s_callbacks.mapOpen());
}

struct UpdatePlayer : Detour<36581>
{
    static constexpr bool kRecorded = false;
    static uint64_t Hook(void* apMain)
    {
        if (s_callbacks.model)
            s_callbacks.model(false);
        const auto result = Real(apMain);
        if (s_callbacks.model)
            s_callbacks.model(true);
        return result;
    }
};

void (*s_freeze)(void*);
void Freeze(void* apState)
{
    if (!s_callbacks.mapOpen || !s_callbacks.mapOpen())
        s_freeze(apState);
}

struct LocalMap : Detour<53112>
{
    static uint64_t Hook(MapMenu* apMenu, bool aShown)
    {
        const auto result = Real(apMenu, aShown);
        if (s_callbacks.localMap)
            s_callbacks.localMap(*apMenu);
        return result;
    }
};

struct MapMessages : Detour<53102>
{
    static UI_MESSAGE_RESULTS Hook(MapMenu* apMenu, UIMessage& aMessage)
    {
        if (s_callbacks.consume && s_callbacks.consume(*apMenu, aMessage))
            return UI_MESSAGE_RESULTS::kHandled;
        return Real(apMenu, aMessage);
    }
};

void InstallPlayerModel()
{
    const VersionDbPtr<uint8_t> player(36581);
    constexpr uint8_t model[]{0xff, 0x90, 0x80, 0x03, 0, 0}; // call [rax+380h]
    constexpr auto modelCall = SkyrimRuntime::PlayerModelCall;
    if (auto* site = player.Get(); site && !std::memcmp(site + modelCall, model, sizeof(model)))
    {
        Nop(site + modelCall, sizeof(model));
        PutCall(site + modelCall, &PlayerModel);
    }
}

void InstallMap(uintptr_t aImage)
{
    const VersionDbPtr<uint8_t> map(53112);
    if (auto* site = map.Get();
        site && DirectCall::Target(site + SkyrimRuntime::LocalMapFreezeCall) == aImage + SkyrimRuntime::LocalMapFreezeTarget)
        SwapCall(site + SkyrimRuntime::LocalMapFreezeCall, s_freeze, &Freeze);
    Install<LocalMap>();
    Install<MapMessages>();
}

Initializer s_menus([] {
    if constexpr (!SkyrimRuntime::LiveMenusVerified)
        return;
    const HookGate gate(__FILE__);
    if (PatchesSuppressed())
        return;
    const auto image = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    const VersionDbPtr<uint8_t> process(82082);
    if (auto* site = process.Get();
        site && DirectCall::Target(site + SkyrimRuntime::MenuStackCall) == image + SkyrimRuntime::MenuStackTarget)
        SwapCall(site + SkyrimRuntime::MenuStackCall, s_find, &OnStack);
    else
        return; // No live menu support without the stack check.
    ModeCall<51049>(SkyrimRuntime::BookModeCall);
    ModeCall<51538>(SkyrimRuntime::FavoritesModeCall);
    ModeCall<52518>(SkyrimRuntime::StatsModeCall);
    InstallSliders();

    InstallPlayerModel();
    InstallMap(image);
    Install<UpdatePlayer>();
    LockOrder::IgnoreFrames(EntryOf<UpdatePlayer>());
});
} // namespace

bool LiveMenusInstalled()
{
    return s_find != nullptr;
}

void SetLiveMenuCallbacks(LiveMenuCallbacks aCallbacks)
{
    s_callbacks = aCallbacks;
}
} // namespace Hooks

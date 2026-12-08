#include <LoadGameEvents.h>

#include <Events/EventDispatcher.h>
#include <join/GameLoadedEvent.h>
#include <join/NewGameEvent.h>
#include <Events.h>
#include <Hooks/FunctionHook.h>
#include <Hooks/Initializer.h>
#include <Hooks/Sides.h>
#include <VersionDb.h>
#include <core/World.h>
#include <HookSwitch.h>
#include <Functions/Core.h>

namespace LoadGameEvents
{
namespace
{
struct LoadSink final : BSTEventSink<TESLoadGameEvent>
{
    BSTEventResult OnEvent(const TESLoadGameEvent*, const EventDispatcher<TESLoadGameEvent>*) override
    {
        World::Post(GameLoadedEvent{});
        Hooks::FunctionHookManager::GetInstance().ReportPatchedOver(); // plugins that hook at kPostLoadGame
        return BSTEventResult::kOk;
    }
};

LoadSink s_load;
bool s_registered = false;

// NewGame_Enter (52118, SKSE's NewGame hook): the main menu's New, as its handler (MainMenu::Setup) calls it. It
// starts the intro quest; the arguments pass through untouched.
struct NewGameEnter : Hooks::Detour<52118>
{
    static uint64_t Hook(void* apA, void* apB, void* apC, void* apD)
    {
        const uint64_t cResult = Real(apA, apB, apC, apD);
        World::Post(NewGameEvent{});
        Hooks::FunctionHookManager::GetInstance().ReportPatchedOver(); // plugins that hooked by kDataLoaded
        return cResult;
    }
};

Hooks::Initializer s_newGameHook(
    []
    {
        const HookGate cGate(__FILE__);
        Hooks::Install<NewGameEnter>();
    });
} // namespace

void Start() noexcept
{
    auto* pEvents = EventDispatcherManager::Get();
    if (!pEvents || s_registered)
        return;
    pEvents->loadGameEvent.RegisterSink(&s_load);
    s_registered = true;
}

// Before a hot reload unloads this code.
void Stop() noexcept
{
    auto* pEvents = EventDispatcherManager::Get();
    if (!pEvents || !s_registered)
        return;
    pEvents->loadGameEvent.UnRegisterSink(&s_load);
    s_registered = false;
}
} // namespace LoadGameEvents

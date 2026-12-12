#include <LoadGameEvents.h>

#include <Events/EventDispatcher.h>
#include <Events.h>
#include <Hooks/FunctionHook.h>
#include <Hooks/Initializer.h>
#include <Hooks/Detour.h>
#include <VersionDb.h>
#include <HookSwitch.h>
#include <Functions/Core.h>

namespace LoadGameEvents
{
namespace
{
WorldChanged s_worldChanged;
Appeared s_appeared;

struct ReferenceSink final : BSTEventSink<TESObjectLoadedEvent>
{
    BSTEventResult OnEvent(const TESObjectLoadedEvent* apEvent, const EventDispatcher<TESObjectLoadedEvent>*) override
    {
        if (apEvent && apEvent->loaded)
            s_appeared(apEvent->formID);
        return BSTEventResult::kOk;
    }
};

ReferenceSink s_reference;

struct LoadSink final : BSTEventSink<TESLoadGameEvent>
{
    BSTEventResult OnEvent(const TESLoadGameEvent*, const EventDispatcher<TESLoadGameEvent>*) override
    {
        s_worldChanged();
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
        if (s_worldChanged)
            s_worldChanged();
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

void Configure(WorldChanged aWorldChanged, Appeared aAppeared) noexcept
{
    s_worldChanged = aWorldChanged;
    s_appeared = aAppeared;
}

void Start() noexcept
{
    auto* pEvents = EventDispatcherManager::Get();
    if (!pEvents || s_registered)
        return;
    pEvents->loadGameEvent.RegisterSink(&s_load);
    pEvents->objectLoadedEvent.RegisterSink(&s_reference);
    s_registered = true;
}

// Before a hot reload unloads this code.
void Stop() noexcept
{
    auto* pEvents = EventDispatcherManager::Get();
    if (!pEvents || !s_registered)
        return;
    pEvents->loadGameEvent.UnRegisterSink(&s_load);
    pEvents->objectLoadedEvent.UnRegisterSink(&s_reference);
    s_registered = false;
}
} // namespace LoadGameEvents

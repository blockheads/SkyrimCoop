#include <Hooks/FunctionHook.h>
#include <Hooks/Initializer.h>
#include <core/SessionService.h>
#include <VersionDb.h>
#include <core/World.h>
#include <HookSwitch.h>
#include <Functions/Core.h>

namespace
{
void LeaveSession() noexcept
{
    if (entt::locator<World>::has_value())
        World::Get().GetSessionService().QuitToMainMenu();
}

// FadeThenMainMenuCallback::Run (53290 / 55646): sets Main's return-to-menu flag before world teardown.
Hooks::TrampolineOf<53290> RealMenuQuit;

void HookMenuQuit(void* apCallback)
{
    LeaveSession();
    RealMenuQuit(apCallback);
}

Hooks::TrampolineOf<55646> RealScriptQuit;

void HookScriptQuit(void* apCallback)
{
    LeaveSession();
    RealScriptQuit(apCallback);
}

Hooks::Initializer s_hooks([] {
    const HookGate cGate(__FILE__);
    HOOK_ID(53290, RealMenuQuit, HookMenuQuit);
    HOOK_ID(55646, RealScriptQuit, HookScriptQuit);
});
} // namespace

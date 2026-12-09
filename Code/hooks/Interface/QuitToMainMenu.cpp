#include <Hooks/FunctionHook.h>
#include <Hooks/Initializer.h>
#include <Hooks/Sides.h>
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
struct MenuQuit : Hooks::Detour<53290>
{
    static void Hook(void* apCallback)
    {
        LeaveSession();
        Real(apCallback);
    }
};

struct ScriptQuit : Hooks::Detour<55646>
{
    static void Hook(void* apCallback)
    {
        LeaveSession();
        Real(apCallback);
    }
};

Hooks::Initializer s_hooks([] {
    const HookGate cGate(__FILE__);
    Hooks::Install<MenuQuit>();
    Hooks::Install<ScriptQuit>();
});
} // namespace

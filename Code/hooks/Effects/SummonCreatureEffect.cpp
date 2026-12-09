#include <Effects/ActiveEffect.h>
#include <GuestNpcs.h>
#include <Hooks/FunctionHook.h>
#include <Hooks/Initializer.h>
#include <Hooks/Sides.h>
#include <VersionDb.h>
#include <HookSwitch.h>
#include <Functions/Magic.h>

// SummonCreatureEffect::CreateSummon (34993), where a summon is made: none on a guest, the host makes it (summons.md).
namespace
{
struct CreateSummon : Hooks::Detour<34993>
{
    static void Hook(ActiveEffect* apThis)
    {
        if (GuestNpcs::Session())
            return;
        Real(apThis);
    }
};

Hooks::Initializer s_summonHooks([] {
    const HookGate cGate(__FILE__);
    Hooks::Install<CreateSummon>();
});
} // namespace

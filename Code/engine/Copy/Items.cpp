// A copy's inventory: its owner's, never changed by its own engine (copy-contract.md).
#include <Actor.h>
#include <Functions/Actor.h>
#include <HookSwitch.h>
#include <Hooks/Initializer.h>
#include <Hooks/Sides.h>

namespace
{
// Actor::ResetInventory (37322): back to its base's template. A copy's is never reset.
struct ResetInventory : Hooks::OnCopy<37322>
{
    static void Hook(CopyRef, bool)
    {
    }
};

// Actor::AddDeathItems (37198): its base's death items. A copy's death drops come from its owner.
struct AddDeathItems : Hooks::OnCopy<37198>
{
    static void Hook(CopyRef)
    {
    }
};

Hooks::Initializer s_copyItemHooks([] {
    const HookGate cGate(__FILE__);
    Hooks::Install<ResetInventory>();
    Hooks::Install<AddDeathItems>();
});
} // namespace

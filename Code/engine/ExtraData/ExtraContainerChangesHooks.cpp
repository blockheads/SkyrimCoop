#include <ExtraData/ExtraContainerChanges.h>

#include <TESObjectREFR.h>

#include <atomic>
#include <Hooks/FunctionHook.h>
#include <Hooks/Initializer.h>
#include <Hooks/Sides.h>
#include <VersionDb.h>
#include <HookSwitch.h>
#include <Functions/Core.h>
#include <ItemCalls.h>

namespace
{
std::atomic<bool> s_rollsWorldContainers{true};

// InventoryChanges::InitLeveledItems (16129): rolls each leveled entry of the owner's base container not rolled yet.
struct InitLeveledItems : Hooks::Detour<16129>
{
    static void* Hook(ExtraContainerChanges::Data* apThis)
    {
        if (!s_rollsWorldContainers.load(std::memory_order_relaxed) && apThis && apThis->parent &&
            apThis->parent->formType == FormType::Reference)
            return nullptr;
        return Real(apThis);
    }
};

Hooks::Initializer s_leveledItemsHooks(
    []
    {
        const HookGate cGate(__FILE__);
        Hooks::Install<InitLeveledItems>();
    });
} // namespace

void ItemCalls::SetRollsWorldContainers(bool aRolls) noexcept
{
    s_rollsWorldContainers.store(aRolls, std::memory_order_relaxed);
}

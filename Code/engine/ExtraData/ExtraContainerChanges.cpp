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

TESObjectARMO* ExtraContainerChanges::Data::GetArmor(uint32_t aSlotId) noexcept
{
    ENGINE_FUNCTION(s_getArmor, 16113);

    return s_getArmor(this, aSlotId);
}

ExtraDataList* ExtraContainerChanges::Entry::GetFavoriteList() noexcept
{
    ENGINE_FUNCTION(s_favoriteList, 15998);
    return s_favoriteList(this);
}

void ExtraContainerChanges::Data::SetFavorite(Entry* apEntry, ExtraDataList* apList) noexcept
{
    ENGINE_FUNCTION(s_setFavorite, 16098);
    s_setFavorite(this, apEntry, apList);
}

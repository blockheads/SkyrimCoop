#include <Papyrus/ItemEvents.h>

#include <ExtraData/ExtraAliasInstanceArray.h>
#include <ExtraData/ExtraDataList.h>
#include <Forms/TESForm.h>
#include <Misc/BSScript.h>
#include <Misc/GameVM.h>
#include <Papyrus/GuestScripts.h>
#include <PlayerCharacter.h>
#include <Primitives.h>
#include <VersionDb.h>

#include <cstddef>
#include <vector>

namespace
{
// SkyrimVM::InventoryEventFilter as MatchesFilter (54076) reads it: it never reads the vtable.
struct ItemFilter
{
    const void* vtable;
    TESForm* item;
    void* reference;
    SkyrimVM* vm;
};
static_assert(offsetof(ItemFilter, item) == 0x8 && offsetof(ItemFilter, vm) == 0x18);

// The engine's ContainerEventArguments (vtable 217189, its operator() 54238 packs the four).
struct ContainerEventArguments
{
    const void* vtable;
    TESForm* item;             // akBaseItem
    int32_t count;             // aiItemCount
    void* reference;           // akItemReference
    void* container;           // akSourceContainer / akDestContainer
    BSScript::IVirtualMachine* vm;
};
static_assert(offsetof(ContainerEventArguments, count) == 0x10 && offsetof(ContainerEventArguments, vm) == 0x28);

constexpr uint32_t cRefAliasType = 140; // BGSRefAlias's VM type, as EventRelayFunctor::Visit (54030) asks

// The player's alias objects (12720's walk, under the array's lock).
std::vector<void*> PlayerAliases(PlayerCharacter& aPlayer) noexcept
{
    std::vector<void*> aliases;
    ExtraDataList* pList = aPlayer.GetExtraDataList();
    auto* pArray = pList ? static_cast<ExtraAliasInstanceArray*>(pList->GetByType(ExtraDataType::AliasInstanceArray)) : nullptr;
    if (!pArray)
        return aliases;
    BSReadLockGuard _(pArray->lock);
    for (void* pEntry : pArray->aliases)
        if (const auto* pInstance = static_cast<const AliasInstance*>(pEntry); pInstance && pInstance->alias)
            aliases.push_back(pInstance->alias);
    return aliases;
}
} // namespace

namespace ItemEvents
{
void RaiseOnPlayerAliases(TESForm* apItem, int32_t aCount, uint32_t aCause) noexcept
{
    using TMatches = bool(const ItemFilter*, uint64_t);
    POINTER_SKYRIMSE(TMatches, s_matches, 54076);
    POINTER_SKYRIMSE(void, s_argumentsVtable, 217189);
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    SkyrimVM* pSkyrimVm = SkyrimVM::Get();
    BSScript::IVirtualMachine* pVm = pSkyrimVm ? pSkyrimVm->virtualMachine : nullptr;
    if (!pPlayer || !pVm || !apItem || !aCount || aCount == INT32_MIN)
        return;
    BSScript::IObjectHandlePolicy* pPolicy = pVm->GetObjectHandlePolicy();
    const BSFixedString cEvent(aCount > 0 ? "OnItemAdded" : "OnItemRemoved");
    const GuestScripts::ScopedCause cCause(aCause); // the scripts run for that player (rule 2)
    for (void* pAlias : PlayerAliases(*pPlayer))
    {
        const uint64_t cHandle = pPolicy->GetHandleForObject(cRefAliasType, pAlias);
        // No item and no reference match no filter: true only for an alias with none, which hears every item.
        const ItemFilter cNone{nullptr, nullptr, nullptr, pSkyrimVm};
        const ItemFilter cThis{nullptr, apItem, nullptr, pSkyrimVm};
        if (s_matches(&cNone, cHandle) || !s_matches(&cThis, cHandle))
            continue;
        ContainerEventArguments arguments{s_argumentsVtable.Get(), apItem, aCount > 0 ? aCount : -aCount, nullptr, nullptr, pVm};
        pVm->SendEvent(cHandle, cEvent, reinterpret_cast<BSScript::IFunctionArguments*>(&arguments));
        spdlog::info("ItemEvents: {} {:X} x{} to alias handle {:X}, for {:X}", cEvent.AsAscii(), apItem->formID, arguments.count, cHandle, aCause);
    }
}
} // namespace ItemEvents

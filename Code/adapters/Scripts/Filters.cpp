#include <ExtraData/ExtraAliasInstanceArray.h>
#include <ExtraData/ExtraDataList.h>
#include <Forms/TESQuest.h>
#include <Functions/Papyrus.h>
#include <Misc/GameVM.h>
#include <Misc/ScriptJobs.h>
#include <PlayerCharacter.h>
#include <adapters/Inventory/PlacedItems.h>
#include <adapters/Scripts/Filters.h>
#include <scripts/DispatchTypes.h>
#include <vector>

namespace Coop::Native
{
namespace
{
// Alias definitions belong to plugin quests. Release both list locks before taking any VM lock.
std::vector<const BGSBaseAlias*> PlayerAliases(uint32_t aQuest)
{
    std::vector<const BGSBaseAlias*> aliases;
    auto* player = PlayerCharacter::Get();
    const auto* list = player ? player->GetExtraDataList() : nullptr;
    if (!list)
        return aliases;
    const BSReadLockGuard listLock(list->lock);
    const auto* array =
        static_cast<const ExtraAliasInstanceArray*>(list->GetByTypeUnlocked(ExtraDataType::AliasInstanceArray));
    if (!array)
        return aliases;
    const BSReadLockGuard aliasesLock(array->lock);
    for (const void* entry : array->aliases)
    {
        const auto* instance = static_cast<const AliasInstance*>(entry);
        const auto* alias = instance ? static_cast<const BGSBaseAlias*>(instance->alias) : nullptr;
        const auto* quest = alias ? alias->owningQuest : nullptr;
        if (quest && ScriptWatch::Alias(aQuest, quest->formID, quest->IsTemporary(), quest->IsStopped()))
            aliases.push_back(alias);
    }
    return aliases;
}

void EachFilter(uint32_t aQuest, TESForm* apItem, const auto& aRead)
{
    auto* game = SkyrimVM::Get();
    auto* vm = game ? game->virtualMachine : nullptr;
    auto* handles = vm ? vm->GetObjectHandlePolicy() : nullptr;
    if (!handles || !ItemBase(apItem))
        return;
    ENGINE_FUNCTION(matches, 54076);
    const ::ItemFilter none{nullptr, nullptr, nullptr, game};
    const ::ItemFilter item{nullptr, apItem, nullptr, game};
    for (const auto* alias : PlayerAliases(aQuest))
    {
        constexpr uint32_t refAlias = 140;
        const auto handle = handles->GetHandleForObject(refAlias, alias);
        const bool empty = matches(&none, handle);
        aRead(*alias, handle, *vm, empty, ScriptWatch::Match(empty) == FilterProbe::Item && matches(&item, handle));
    }
}
} // namespace

WatchedItem PlayerFilter(uint32_t aQuest, TESForm* apItem)
{
    WatchedItem watch;
    if (apItem && ScriptWatch::Inspect(aQuest, ItemId{apItem->formID}))
        EachFilter(aQuest, apItem, [&](const BGSBaseAlias& aAlias, uint64_t, BSScript::IVirtualMachine&,
                                      bool aEmpty, bool aItem) {
            watch = ScriptWatch::Select(watch, aQuest, aAlias.aliasId, aEmpty, aItem);
        });
    return watch;
}

void NotifyPlayerAliases(ItemId aItem, int32_t aChange)
{
    if (aItem == ItemId{} || aItem >= ItemId{0xff000000} || !aChange || aChange == INT32_MIN)
        return;
    auto* item = TESForm::GetById(static_cast<uint32_t>(aItem));
    EachFilter(0, item, [&](const BGSBaseAlias&, uint64_t aHandle, BSScript::IVirtualMachine& aVm,
                            bool aEmpty, bool aMatches) {
        if (ScriptWatch::Match(aEmpty, aMatches) != FilterProbe::Match)
            return;
        POINTER_SKYRIMSE(void, arguments, 217189);
        if (!arguments.Get())
            return;
        const BSFixedString event(aChange > 0 ? "OnItemAdded" : "OnItemRemoved");
        ContainerEventArguments args{arguments.Get(), item, aChange > 0 ? aChange : -aChange, nullptr, nullptr, &aVm};
        aVm.SendEvent(aHandle, event, reinterpret_cast<BSScript::IFunctionArguments*>(&args));
    });
}
} // namespace Coop::Native

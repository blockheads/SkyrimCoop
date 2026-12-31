#include <ExtraData/ExtraDataList.h>
#include <Forms/TESQuest.h>
#include <Functions/Papyrus.h>
#include <Misc/GameVM.h>
#include <Misc/ScriptJobs.h>
#include <PlayerCharacter.h>
#include <adapters/Inventory/PlacedItems.h>
#include <adapters/Scripts/Filters.h>
#include <vector>

namespace Coop::Native
{
namespace
{
// Alias definitions belong to plugin quests. Release both list locks before taking any VM lock.
std::vector<const BGSBaseAlias*> PlayerAliases(uint32_t aQuest)
{
    auto* player = PlayerCharacter::Get();
    const auto* list = player ? player->GetExtraDataList() : nullptr;
    auto aliases = list ? list->Aliases() : std::vector<const BGSBaseAlias*>{};
    std::erase_if(aliases, [&](const BGSBaseAlias* apAlias) {
        const auto* quest = apAlias ? apAlias->owningQuest : nullptr;
        return !quest || quest->IsTemporary() || quest->IsStopped() || (aQuest && quest->formID != aQuest);
    });
    return aliases;
}

void EachMatch(uint32_t aQuest, TESForm* apItem, const auto& aMatched)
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
        // With no filter every item matches, even an empty query. A registered form list is tested by Skyrim.
        if (!matches(&none, handle) && matches(&item, handle))
            aMatched(*alias, handle, *vm);
    }
}
} // namespace

WatchedItem PlayerFilter(uint32_t aQuest, TESForm* apItem)
{
    WatchedItem watch;
    if (IsFileForm(aQuest) && apItem && apItem->formID != static_cast<uint32_t>(kGold))
        EachMatch(aQuest, apItem, [&](const BGSBaseAlias& aAlias, uint64_t, BSScript::IVirtualMachine&) {
            watch = {aQuest, aAlias.aliasId};
        });
    return watch;
}

void NotifyPlayerAliases(ItemId aItem, int32_t aChange)
{
    if (!IsFileForm(aItem) || !aChange || aChange == INT32_MIN)
        return;
    auto* item = TESForm::GetById(static_cast<uint32_t>(aItem));
    EachMatch(0, item, [&](const BGSBaseAlias&, uint64_t aHandle, BSScript::IVirtualMachine& aVm) {
        POINTER_SKYRIMSE(void, arguments, 217189);
        if (!arguments.Get())
            return;
        const BSFixedString event(aChange > 0 ? "OnItemAdded" : "OnItemRemoved");
        ContainerEventArguments args{arguments.Get(), item, aChange > 0 ? aChange : -aChange, nullptr, nullptr, &aVm};
        aVm.SendEvent(aHandle, event, reinterpret_cast<BSScript::IFunctionArguments*>(&args));
    });
}
} // namespace Coop::Native

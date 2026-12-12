#include <Actor.h>
#include <Bridges/HostEngine.h>
#include <Forms/TESObjectCELL.h>
#include <ExtraData/ExtraContainerChanges.h>
#include <ExtraData/ExtraDataList.h>
#include <core/FormIds.h>
#include <core/ItemIds.h>
#include <items/Overrides.h>
#include <PlayerCharacter.h>
#include <RTTI.h>
#include <core/SessionIds.h>
#include <core/CreatedIds.h>
#include <TESObjectREFR.h>
#include <Papyrus/ItemEvents.h>
#include <ItemCalls.h>

namespace
{
ExtraDataList* FindStack(const TESObjectREFR& aSource, TESBoundObject& aItem, const Inventory::Entry& acWanted,
                         int32_t& aCount)
{
    const auto* pChanges = aSource.FindContainerChanges();
    if (!pChanges || !pChanges->entries)
        return nullptr;
    for (const auto* pEntry : *pChanges->entries)
        if (pEntry && pEntry->form == &aItem && pEntry->dataList)
            for (auto* pExtra : *pEntry->dataList)
            {
                if (!pExtra)
                    continue;
                Inventory::Entry item;
                item.BaseId = acWanted.BaseId;
                item.Count = 1;
                ItemCalls::GetItemFromExtraData(item, pExtra);
                item.ExtraWorn = item.ExtraWornLeft = item.IsQuestItem = false;
                if (item.CanBeMerged(acWanted) && item.Count > 0)
                {
                    aCount = std::min(aCount, item.Count);
                    return pExtra;
                }
            }
    return nullptr;
}
} // namespace

void HostEngine::HearItemChange(const CopyActor& acCopy, const GameId& acItem, int32_t aChange) noexcept
{
    if (TESForm* pItem = TESForm::GetById(ItemForm(acItem)))
        ItemEvents::RaiseOnPlayerAliases(pItem, aChange, acCopy.FormId());
}

std::optional<GameId> HostEngine::DropPartyItem(const Inventory::Entry& acItem, uint32_t aPlayer) noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    auto* pCopy = Cast<Actor>(TESForm::GetById(Utils::GetFormIdBySessionId(aPlayer)));
    auto* pItem = Cast<TESBoundObject>(TESForm::GetById(ItemForm(acItem.BaseId)));
    if (!pPlayer || !pCopy || !pItem)
        return std::nullopt;
    Inventory::Entry wanted = acItem;
    wanted.ExtraWorn = wanted.ExtraWornLeft = wanted.IsQuestItem = false;
    int32_t count = std::abs(acItem.Count);
    ExtraDataList* pList = FindStack(*pPlayer, *pItem, wanted, count);
    if (!pList)
    {
        // A quest object's real stack an alias names (untagged): refused, as Skyrim refuses its drop.
        wanted.ExtraName.clear();
        count = std::abs(acItem.Count);
        ExtraDataList* pQuest = FindStack(*pPlayer, *pItem, wanted, count);
        return pQuest && pQuest->HasQuestObjectAlias() ? std::optional(GameId{}) : std::nullopt;
    }
    // PlaceDropped (16062) puts a drop in the dropper's own cell: elsewhere an alias's stack is refused, not lost.
    const TESObjectCELL* pCell = pPlayer->GetParentCell();
    const TESObjectCELL* pCopyCell = pCopy->GetParentCell();
    const bool cAliasHeld = pList->Contains(ExtraDataType::AliasInstanceArray);
    if (pList->HasQuestObjectAlias())
        return GameId{};
    if (!pCell || !pCopyCell || (pCell != pCopyCell && (!pCell->worldspace || pCell->worldspace != pCopyCell->worldspace)))
        return cAliasHeld ? std::optional(GameId{}) : std::nullopt;
    const NiPoint3 cPosition = pCopy->position;
    const NiPoint3 cRotation = pCopy->rotation;
    const ScopedInventoryOverride _;
    const auto cHandle = pPlayer->RemoveItem(pItem, count, ITEM_REMOVE_REASON::kDropping, pList, nullptr, &cPosition, &cRotation);
    const TESObjectREFR* pDropped = TESObjectREFR::GetByHandle(cHandle.handle.iBits);
    if (!pDropped || !pDropped->IsTemporary())
    {
        spdlog::warn("HostEngine: the party's {:X} dropped for {:X} made no created reference", pItem->formID, pCopy->formID);
        return std::nullopt;
    }
    // The engine's drop passes our watch of its creations (measured): it goes out with them.
    spdlog::info("HostEngine: the party's {:X} dropped where {:X} stands: {:X}", pItem->formID, pCopy->formID, pDropped->formID);
    return CreatedId(pDropped->formID);
}

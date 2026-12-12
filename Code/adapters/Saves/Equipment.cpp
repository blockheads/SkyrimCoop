#include <EquipManager.h>
#include <ExtraData/ExtraContainerChanges.h>
#include <Forms/TESObjectWEAP.h>
#include <Functions/Core.h>
#include <Functions/Forms.h>
#include <PlayerCharacter.h>
#include <SaveLoad.h>
#include <adapters/Inventory/PlacedItems.h>
#include <adapters/Inventory/Stacks.h>
#include <adapters/Saves/Equipment.h>
#include <optional>

namespace Coop::Native
{
namespace
{
PlayerCharacter* ReadyPlayer()
{
    const auto* game = BGSSaveLoadGame::Get();
    if (!game || game->IsSavingOrLoading() || ReadingItems() || !InWorld())
        return nullptr;
    auto* player = PlayerCharacter::Get();
    return player && !player->IsDeleted() && player->currentProcess ? player : nullptr;
}

TESForm* Wearable(const StackKey& aItem)
{
    if (!aItem.WellFormed() || aItem.base >= ItemId{0xff000000})
        return nullptr;
    auto* form = TESForm::GetById(static_cast<uint32_t>(aItem.base));
    if (!form || form->IsDeleted())
        return nullptr;
    switch (form->formType)
    {
    case FormType::Weapon:
    case FormType::Armor:
    case FormType::Light:
    case FormType::Scroll:
    case FormType::Ammo:
        return form;
    default:
        return nullptr;
    }
}

bool StillCarried(const Quantity& aCarried, const StackKey* apTarget = nullptr)
{
    const auto bag = ReadBag(aCarried.item.base);
    const auto it = bag.find(aCarried.item);
    return (it == bag.end() ? 0 : it->second) == aCarried.count && (!apTarget || !bag.contains(*apTarget));
}

struct Match
{
    ExtraDataList* list{};
    int32_t entryCount{};
};

// The caller has just verified the observed count. A plain key may include both listed and loose
// copies. A null list is safe only for the part that really is loose.
std::optional<Match> FindStack(const PlayerCharacter& aPlayer, const TESForm& aBase, const Quantity& aSeen,
                               int32_t aRequired)
{
    int64_t loose = aSeen.count;
    const auto* changes = aPlayer.FindContainerChanges();
    if (changes && changes->entries)
        for (const auto* row : *changes->entries)
        {
            if (!row || row->form != &aBase || !row->dataList)
                continue;
            for (auto* list : *row->dataList)
            {
                if (!list)
                    continue;
                const auto stack = Stack(aBase, list);
                if (!stack || stack->item != aSeen.item)
                    continue;
                if (stack->count >= aRequired)
                    return Match{list, row->count};
                loose -= stack->count;
            }
        }
    if (aSeen.item == StackKey{aSeen.item.base} && loose >= aRequired)
        return Match{};
    return {};
}

TESForm* EquipBase(const Quantity& aCarried, const Quantity& aWorn)
{
    if (aCarried.count < 0 || aCarried.item.worn || aCarried.item.wornLeft || aCarried.item.cannotWear ||
        aWorn.item.worn == aWorn.item.wornLeft || aWorn.count <= 0 || aWorn.count > INT16_MAX)
        return nullptr;
    auto expected = aCarried.item;
    expected.worn = aWorn.item.worn;
    expected.wornLeft = aWorn.item.wornLeft;
    expected.cannotWear = aWorn.item.cannotWear;
    if (expected != aWorn.item)
        return nullptr;
    auto* base = Wearable(aCarried.item);
    return base && (aWorn.count == 1 || base->formType == FormType::Ammo) ? base : nullptr;
}
} // namespace

EquipmentRead ReadEquipment()
{
    const auto* player = ReadyPlayer();
    if (!player)
        return {EquipmentAccess::Busy};
    EquipmentRead result{EquipmentAccess::Observed};
    // ReadBag deliberately omits unsupported lists. Do not declare a hidden worn or bound list restored.
    const auto* changes = player->FindContainerChanges();
    if (changes && changes->entries)
        for (const auto* row : *changes->entries)
        {
            if (!row || !row->dataList)
                continue;
            for (auto* list : *row->dataList)
            {
                if (!list)
                    continue;
                const bool alias = list->Contains(ExtraDataType::AliasInstanceArray);
                if (!alias && !list->Contains(ExtraDataType::Worn) && !list->Contains(ExtraDataType::WornLeft) &&
                    !list->Contains(ExtraDataType::CannotWear))
                    continue;
                const auto stack = row->form ? Stack(*row->form, list) : std::nullopt;
                if (!stack)
                    return {EquipmentAccess::Unavailable};
                if (stack->item.alias != SubjectId{} && !stack->item.quest)
                {
                    auto& count = result.aliases[stack->item];
                    if (count > INT32_MAX - stack->count)
                        return {EquipmentAccess::Unavailable};
                    count += stack->count;
                }
            }
        }
    result.bag = ReadBag();
    return result;
}

EquipmentAccess UnequipStack(const Quantity& aWorn)
{
    auto* player = ReadyPlayer();
    auto* manager = EquipManager::Get();
    if (!player)
        return EquipmentAccess::Busy;
    auto* base = Wearable(aWorn.item);
    if (!manager || !base || aWorn.item.worn == aWorn.item.wornLeft || aWorn.count <= 0)
        return EquipmentAccess::Unavailable;
    ENGINE_FUNCTION(left, 23607);
    ENGINE_FUNCTION(right, 23608);
    ENGINE_FUNCTION(unequip, 38901);
    auto* slot = aWorn.item.wornLeft ? left() : right();
    if (!slot)
        return EquipmentAccess::Unavailable;
    if (!StillCarried(aWorn))
        return EquipmentAccess::Busy;
    const auto match = FindStack(*player, *base, aWorn, aWorn.count);
    if (!match || !match->list)
        return EquipmentAccess::Unavailable;
    // 38942 uses the entry delta for ammo. 16067 can free both the list and its entry in this call.
    const int32_t count = base->formType == FormType::Ammo ? match->entryCount : 1;
    unequip(manager, player, base, match->list, count, slot, false, false, false, true, nullptr);
    return EquipmentAccess::Issued;
}

EquipmentAccess SupplyStack(const Quantity& aCarried, const Quantity& aWorn)
{
    if (!ReadyPlayer())
        return EquipmentAccess::Busy;
    if (!EquipBase(aCarried, aWorn) || aCarried.item.RequiresActorState() || aWorn.count <= aCarried.count)
        return EquipmentAccess::Unavailable;
    if (!StillCarried(aCarried, &aWorn.item))
        return EquipmentAccess::Busy;
    ChangeStack(aCarried.item, aWorn.count - aCarried.count);
    return EquipmentAccess::Issued;
}

EquipmentAccess EquipStack(const Quantity& aCarried, const Quantity& aWorn)
{
    auto* player = ReadyPlayer();
    auto* manager = EquipManager::Get();
    if (!player)
        return EquipmentAccess::Busy;
    auto* base = EquipBase(aCarried, aWorn);
    if (!manager || !base || aCarried.count < aWorn.count)
        return EquipmentAccess::Unavailable;

    ENGINE_FUNCTION(left, 23607);
    ENGINE_FUNCTION(right, 23608);
    ENGINE_FUNCTION(covers, 23605);
    ENGINE_FUNCTION(equip, 38894);
    auto* slot = aWorn.item.wornLeft ? left() : nullptr;
    if (aWorn.item.wornLeft && !slot)
        return EquipmentAccess::Unavailable;
    if (!aWorn.item.wornLeft && base->formType == FormType::Weapon)
    {
        // 38911 defaults to RightHand. Preserve an explicit BothHands slot (hand-slots.md).
        auto* own = static_cast<TESObjectWEAP*>(base)->equipSlot;
        auto* leftSlot = left();
        auto* rightSlot = right();
        if (!leftSlot || !rightSlot)
            return EquipmentAccess::Unavailable;
        slot = own && covers(own, leftSlot) && covers(own, rightSlot) ? own : rightSlot;
    }

    if (!StillCarried(aCarried, &aWorn.item))
        return EquipmentAccess::Busy;
    const auto match = FindStack(*player, *base, aCarried, aWorn.count);
    if (!match)
        return EquipmentAccess::Unavailable;
    // No queue, no sound. Force only a lock actually present in the selected stack.
    equip(manager, player, base, match->list, aWorn.count, slot, false, aWorn.item.cannotWear, false, true);
    return EquipmentAccess::Issued;
}
} // namespace Coop::Native

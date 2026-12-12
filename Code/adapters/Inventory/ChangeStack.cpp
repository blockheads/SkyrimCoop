#include <BGSCreatedObjectManager.h>
#include <Forms/AlchemyItem.h>
#include <Forms/EnchantmentItem.h>
#include <Functions/SaveLoad.h>
#include <Memory.h>
#include <PlayerCharacter.h>
#include <RTTI.h>
#include <adapters/Inventory/Stacks.h>

namespace Coop::Native
{
namespace
{
TESForm* Resolve(ItemId aId)
{
    return aId != ItemId{} && aId < ItemId{0xff000000} ? TESForm::GetById(static_cast<uint32_t>(aId)) : nullptr;
}

EnchantmentItem* Enchantment(const StackKey& aItem)
{
    if (aItem.effects.empty())
        return Cast<EnchantmentItem>(Resolve(aItem.enchantment));
    auto* manager = BGSCreatedObjectManager::Get();
    if (!manager || aItem.enchantment != ItemId{})
        return nullptr;
    GameArray<EffectItem> effects;
    effects.Resize(aItem.effects.size());
    for (uint32_t i = 0; i < effects.length; ++i)
    {
        const auto& data = aItem.effects[i];
        auto* setting = Cast<EffectSetting>(Resolve(data.effect));
        if (!setting)
        {
            Memory::Free(effects.data);
            return nullptr;
        }
        effects[i] = EffectItem{};
        effects[i].data = {data.magnitude, data.area, data.duration};
        effects[i].fRawCost = data.cost;
        effects[i].pEffectSetting = setting;
    }
    ENGINE_FUNCTION(forHand, 36165);
    ENGINE_FUNCTION(forArmor, 36166);
    auto* created = (aItem.weapon ? forHand.Get() : forArmor.Get())(manager, &effects);
    Memory::Free(effects.data);
    return created;
}

// Only allocate after all referenced forms resolve. The engine takes ownership of the new list.
ExtraDataList* MakeList(const StackKey& aItem, int32_t aCount)
{
    auto* owner = Resolve(aItem.owner);
    if (aItem.owner != ItemId{} && !owner)
        return nullptr;
    auto* poison = aItem.poison == ItemId{} ? nullptr : Cast<AlchemyItem>(Resolve(aItem.poison));
    if (aItem.poison != ItemId{} && !poison)
        return nullptr;
    const bool enchanted = aItem.enchantment != ItemId{} || !aItem.effects.empty();
    auto* enchantment = enchanted ? Enchantment(aItem) : nullptr;
    if (enchanted && !enchantment)
        return nullptr;

    auto* list = ExtraDataList::New();
    if (owner)
        list->SetOwner(owner);
    if (enchantment)
        list->SetEnchantmentData(enchantment, aItem.enchantCharge, aItem.removeOnUnequip);
    if (aItem.charge)
        list->SetChargeData(*aItem.charge);
    if (poison)
        list->SetPoison(poison, aItem.poisonCount);
    if (aItem.health > 0)
        list->SetHealth(aItem.health);
    if (aItem.soul)
        list->SetSoulData(static_cast<SOUL_LEVEL>(aItem.soul));
    if (!aItem.name.empty())
        list->SetCustomName(aItem.name.c_str());
    if (aCount > 1)
        list->SetCount(static_cast<uint16_t>(aCount));
    return list;
}

// 16059 removes from the named list only. A short list needs another observation after this call.
ExtraDataList* CarriedList(const PlayerCharacter& aPlayer, const StackKey& aItem, int32_t& aCount)
{
    const auto* changes = aPlayer.FindContainerChanges();
    if (!changes || !changes->entries)
        return nullptr;
    int64_t bound = 0;
    for (const auto* row : *changes->entries)
    {
        if (!row || !row->form || ItemId{row->form->formID} != aItem.base || !row->dataList)
            continue;
        for (auto* list : *row->dataList)
            if (const auto stack = Stack(*row->form, list); list && stack && stack->item == aItem)
            {
                // Even a non-quest-object alias can read as a plain copy (Arvel's journal).
                if (list->Contains(ExtraDataType::AliasInstanceArray))
                {
                    bound += stack->count;
                    continue;
                }
                aCount = std::min(aCount, stack->count);
                return list;
            }
    }
    // A null-list removal (16059) spills into listed stacks when the loose copies run out.
    if (bound)
    {
        const auto bag = ReadBag(aItem.base);
        const auto it = bag.find(aItem);
        if (it == bag.end() || it->second < bound + aCount)
            aCount = 0;
    }
    return nullptr;
}
} // namespace

void ChangeStack(const StackKey& aItem, int32_t aDelta)
{
    // Synthesizing a worn bit cannot install equipment or move a quest alias.
    if (!aItem.WellFormed() || aItem.RequiresActorState() || !aDelta || aDelta == INT32_MIN)
        return;
    auto* player = PlayerCharacter::Get();
    auto* base = Cast<TESBoundObject>(Resolve(aItem.base));
    if (!player || !base)
        return;
    const bool plain = aItem == StackKey{aItem.base};
    if (aDelta > 0)
    {
        const int32_t count = plain ? aDelta : std::min<int32_t>(aDelta, INT16_MAX);
        auto* list = plain ? nullptr : MakeList(aItem, count);
        if (!plain && !list)
            return;
        player->AddObjectToContainer(base, list, count, nullptr);
    }
    else
    {
        int32_t count = -aDelta;
        auto* list = CarriedList(*player, aItem, count);
        if (!count || (!plain && !list))
            return;
        player->RemoveItem(base, count, ITEM_REMOVE_REASON::kRemove, list, nullptr);
    }
    if (auto* current = PlayerCharacter::Get())
        current->UpdateItemList(nullptr);
}
} // namespace Coop::Native

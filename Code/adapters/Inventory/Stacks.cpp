#include <Components/TESContainer.h>
#include <ExtraData/ExtraCharge.h>
#include <ExtraData/ExtraCount.h>
#include <ExtraData/ExtraEnchantment.h>
#include <ExtraData/ExtraHealth.h>
#include <ExtraData/ExtraOwnership.h>
#include <ExtraData/ExtraPoison.h>
#include <ExtraData/ExtraTextDisplayData.h>
#include <Forms/AlchemyItem.h>
#include <Forms/EnchantmentItem.h>
#include <Interface/UI.h>
#include <PlayerCharacter.h>
#include <RTTI.h>
#include <adapters/Inventory/Aliases.h>
#include <adapters/Inventory/Stacks.h>
#include <algorithm>
#include <cmath>

namespace Coop::Native
{
namespace
{
template <typename T> const T* Extra(const ExtraDataList& aList)
{
    return static_cast<const T*>(aList.GetByType(T::eExtraData));
}

} // namespace

bool ReadEffects(const MagicItem& aMagic, std::vector<StackEffect>& aEffects)
{
    if (aMagic.listOfEffects.length > 256)
        return false;
    for (const auto* effect : aMagic.listOfEffects)
    {
        if (!effect || !effect->pEffectSetting || !effect->pEffectSetting->formID ||
            effect->pEffectSetting->IsTemporary() ||
            (aMagic.formType == FormType::Alchemy && effect->Condition.pHead) ||
            !std::isfinite(effect->data.fMagnitude) || !std::isfinite(effect->fRawCost))
            return false;
        aEffects.push_back({ItemId{effect->pEffectSetting->formID}, effect->data.fMagnitude, effect->data.iArea,
                            effect->data.iDuration, effect->fRawCost});
    }
    return !aEffects.empty();
}

namespace
{
bool ReadMixture(const TESForm& aBase, StackKey& aStack)
{
    if (aBase.formType != FormType::Alchemy || aStack.mixture)
        return false;
    const auto& potion = static_cast<const AlchemyItem&>(aBase);
    if (potion.IsFood())
        return false;
    auto& mixture = aStack.mixture.emplace();
    mixture.poison = potion.IsPoison();
    return ReadEffects(potion, mixture.effects);
}

bool ReadEnchant(StackKey& aStack, const ExtraEnchantment& aExtra, const TESForm& aBase)
{
    const auto* enchantment = aExtra.pEnchantment;
    if (!enchantment)
        return false;
    aStack.enchantCharge = aExtra.usCharge;
    aStack.removeOnUnequip = aExtra.bRemoveOnUnequip;
    if (!enchantment->IsTemporary())
    {
        aStack.enchantment = ItemId{enchantment->formID};
        return true;
    }
    aStack.weapon = aBase.formType == FormType::Weapon;
    return ReadEffects(*enchantment, aStack.effects);
}
} // namespace

std::optional<Quantity> Stack(const TESForm& aBase, ExtraDataList* apList)
{
    if (!aBase.formID)
        return {};
    Quantity result{StackKey{ItemId{aBase.formID}}, 1};
    auto& item = result.item;
    if (aBase.IsTemporary())
    {
        if (!ReadMixture(aBase, item))
            return {};
        item.base = kBrewed;
    }
    if (!apList)
        return result;
    if (const auto* count = Extra<ExtraCount>(*apList))
        result.count = count->count;
    if (const auto* data = Extra<ExtraHealth>(*apList))
        item.health = data->fHealth;
    if (const auto* data = Extra<ExtraCharge>(*apList))
        item.charge = data->fCharge;
    if (result.count <= 0 || !std::isfinite(item.health) || (item.charge && !std::isfinite(*item.charge)))
        return {};
    if (const auto* data = Extra<ExtraOwnership>(*apList); data && data->owner)
    {
        if (data->owner->IsTemporary())
            return {};
        item.owner = ItemId{data->owner->formID};
    }
    if (const auto* data = Extra<ExtraEnchantment>(*apList); data && !ReadEnchant(item, *data, aBase))
        return {};
    if (const auto* data = Extra<ExtraPoison>(*apList))
    {
        if (!data->pPoison)
            return {};
        if (data->pPoison->IsTemporary())
        {
            if (!ReadMixture(*data->pPoison, item))
                return {};
            item.poison = kBrewed;
        }
        else
            item.poison = ItemId{data->pPoison->formID};
        item.poisonCount = data->uiCount;
    }
    if (const auto* data = Extra<ExtraSoul>(*apList))
        item.soul = static_cast<int32_t>(data->cSoul);
    if (const auto* data = Extra<ExtraTextDisplayData>(*apList);
        data && data->iOwnerInstance == ExtraTextDisplayData::kCustomName && data->DisplayName.data)
    {
        const std::string_view name(data->DisplayName.data);
        item.name = name.substr(0, data->usCustomNameLength ? data->usCustomNameLength : name.size());
    }
    item.worn = apList->Contains(ExtraDataType::Worn);
    item.wornLeft = apList->Contains(ExtraDataType::WornLeft);
    item.cannotWear = apList->Contains(ExtraDataType::CannotWear);
    const auto alias = ReadAlias(*apList);
    if (!alias)
        return {};
    item.alias = *alias;
    item.quest = apList->HasQuestObjectAlias();
    // The mark is presentation on a proven binding. A personal custom name is always literal.
    if (item.HasBinding() && !item.name.empty())
    {
        if (item.name.starts_with(kPartyMark))
            item.name.erase(0, kPartyMark.size());
        if (const auto* name = aBase.GetName(); name && item.name == name)
            item.name.clear();
    }
    if (!item.WellFormed())
        return {};
    return result;
}

bool PlainStack(const StackKey& aItem)
{
    StackKey plain{aItem.base};
    if (aItem.base == kBrewed)
        plain.mixture = aItem.mixture;
    return aItem == plain;
}

bool ReadingItems()
{
    const auto* ui = UI::Get();
    return ui && ui->numItemMenus != 0;
}

// Changes store a delta from the base. Each numbered list consumes part of the resulting
// total, including equipped items that came from the base. Rolled entries replace the base.
Bag ReadBag(ItemId aBase)
{
    const auto include = [aBase](const TESForm* apForm) {
        return apForm && (aBase == ItemId{} || aBase == (apForm->IsTemporary() ? kBrewed : ItemId{apForm->formID}));
    };
    std::map<StackKey, int64_t> totals;
    const auto* player = PlayerCharacter::Get();
    if (!player)
        return {};
    const auto* base = player->GetContainer();
    if (base)
        for (uint32_t i = 0; i < base->count; ++i)
            if (const auto* row = base->entries[i]; row && include(row->form))
                if (const auto plain = Stack(*row->form, nullptr))
                    totals[plain->item] += row->count;

    if (const auto* changes = player->FindContainerChanges(); changes && changes->entries)
        for (const auto* row : *changes->entries)
        {
            if (!row || !include(row->form))
                continue;
            const auto plain = Stack(*row->form, nullptr);
            if (!plain)
                continue;
            bool rolled = false;
            int64_t remaining = row->count;
            if (row->dataList)
                for (auto* list : *row->dataList)
                {
                    if (!list)
                        continue;
                    rolled |= list->Contains(ExtraDataType::LeveledItem);
                    if (const auto stack = Stack(*row->form, list))
                    {
                        remaining -= stack->count;
                        totals[stack->item] += stack->count;
                    }
                    else
                    {
                        // An unsupported list still consumes its share. Never count it again as a plain item.
                        const auto* count = Extra<ExtraCount>(*list);
                        remaining -= count ? std::max<int32_t>(0, count->count) : 1;
                    }
                }
            totals[plain->item] += remaining - (rolled && base ? base->GetItemCount(row->form) : 0);
        }
    Bag bag;
    for (const auto& [key, count] : totals)
        if (count > 0 && count <= INT32_MAX)
            bag.emplace(key, static_cast<int32_t>(count));
    return bag;
}
} // namespace Coop::Native

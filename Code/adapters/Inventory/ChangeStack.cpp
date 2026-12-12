#include <BGSCreatedObjectManager.h>
#include <Forms/AlchemyItem.h>
#include <Forms/EnchantmentItem.h>
#include <Functions/SaveLoad.h>
#include <Memory.h>
#include <NoCopyMove.h>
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

class Effects
{
  public:
    Effects() = default;
    NO_COPY_MOVE(Effects);
    ~Effects()
    {
        if (values.data)
            Memory::Free(values.data);
    }
    bool Read(const std::vector<StackEffect>& aEffects)
    {
        if (aEffects.empty() || aEffects.size() > 256)
            return false;
        values.Resize(aEffects.size());
        for (uint32_t i = 0; i < values.length; ++i)
        {
            const auto& data = aEffects[i];
            auto* setting = Cast<EffectSetting>(Resolve(data.effect));
            if (!setting)
                return false;
            values[i] = EffectItem{};
            values[i].data = {data.magnitude, data.area, data.duration};
            values[i].fRawCost = data.cost;
            values[i].pEffectSetting = setting;
        }
        return true;
    }
    GameArray<EffectItem> values;
};

} // namespace

EnchantmentItem* Enchantment(const StackKey& aItem)
{
    if (aItem.effects.empty())
        return Cast<EnchantmentItem>(Resolve(aItem.enchantment));
    auto* manager = BGSCreatedObjectManager::Get();
    Effects effects;
    if (!manager || aItem.enchantment != ItemId{} || !effects.Read(aItem.effects))
        return nullptr;
    ENGINE_FUNCTION(forHand, 36165);
    ENGINE_FUNCTION(forArmor, 36166);
    return (aItem.weapon ? forHand.Get() : forArmor.Get())(manager, &effects.values);
}

namespace
{
AlchemyItem* Brew(const Mixture& aMixture)
{
    auto* manager = BGSCreatedObjectManager::Get();
    Effects effects;
    if (!manager || !effects.Read(aMixture.effects))
        return nullptr;
    ENGINE_FUNCTION(potion, 36167);
    ENGINE_FUNCTION(poison, 36168);
    AlchemyItem* made{};
    (aMixture.poison ? poison.Get() : potion.Get())(manager, &made, &effects.values);
    return made;
}
} // namespace

StackBase::StackBase(const StackKey& aItem, const TESObjectREFR* apSource)
{
    if (aItem.base != kBrewed)
    {
        if (auto* form = Resolve(aItem.base); form && !form->IsDeleted() && !form->IsStillLoading())
            m_base = Cast<TESBoundObject>(form);
        return;
    }
    if (!aItem.mixture)
        return;
    if (!apSource)
    {
        m_base = Brew(*aItem.mixture);
        m_created = m_base != nullptr;
        return;
    }
    const auto* changes = apSource->FindContainerChanges();
    if (!changes || !changes->entries)
        return;
    for (const auto* row : *changes->entries)
    {
        if (!row || !row->form || !row->form->IsTemporary())
            continue;
        if (const auto stack = Stack(*row->form, nullptr); stack && stack->item.mixture == aItem.mixture)
        {
            m_base = static_cast<AlchemyItem*>(row->form);
            return;
        }
    }
}

StackBase::~StackBase()
{
    if (m_created)
    {
        ENGINE_FUNCTION(release, 36171);
        release(BGSCreatedObjectManager::Get(), m_base);
    }
}

ExtraDataList* MakeStackList(const StackKey& aItem, int32_t aCount, ExtraDataList* apExisting)
{
    if (!aItem.WellFormed() || aCount <= 0 || aCount > INT16_MAX)
        return nullptr;
    auto* owner = Resolve(aItem.owner);
    if (aItem.owner != ItemId{} && !owner)
        return nullptr;
    StackKey coating{aItem.poison};
    if (aItem.poison == kBrewed)
        coating.mixture = aItem.mixture;
    const StackBase applied(coating);
    auto* poison = applied.Get() ? Cast<AlchemyItem>(applied.Get()) : nullptr;
    if (aItem.poison != ItemId{} && !poison)
        return nullptr;
    const bool enchanted = aItem.enchantment != ItemId{} || !aItem.effects.empty();
    auto* enchantment = enchanted ? Enchantment(aItem) : nullptr;
    if (enchanted && !enchantment)
        return nullptr;

    auto* list = apExisting ? apExisting : ExtraDataList::New();
    if (!list)
        return nullptr;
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

namespace
{
// 16059 removes from the named list only. A short list needs another observation after this call.
ExtraDataList* CarriedList(const PlayerCharacter& aPlayer, const TESBoundObject& aBase, const StackKey& aItem,
                           int32_t& aCount)
{
    const auto* changes = aPlayer.FindContainerChanges();
    if (!changes || !changes->entries)
        return nullptr;
    for (const auto* row : *changes->entries)
    {
        if (!row || row->form != &aBase || !row->dataList)
            continue;
        for (auto* list : *row->dataList)
            if (const auto stack = Stack(*row->form, list); list && stack && stack->item == aItem)
            {
                // Party bindings have a different key. An event-only returned drop is the player's own.
                aCount = std::min(aCount, stack->count);
                return list;
            }
    }
    return nullptr;
}
} // namespace

int32_t ChangeStack(const StackKey& aItem, int32_t aDelta)
{
    // Synthesizing a worn bit cannot install equipment or move a quest alias.
    if (!aItem.WellFormed() || aItem.HasBinding() || (aDelta > 0 && aItem.RequiresActorState()) || !aDelta ||
        aDelta == INT32_MIN)
        return 0;
    auto* player = PlayerCharacter::Get();
    if (!player)
        return 0;
    const StackBase resolved(aItem, aDelta < 0 ? player : nullptr);
    auto* base = resolved.Get();
    if (!base)
        return 0;
    const bool plain = PlainStack(aItem);
    int32_t sent{};
    if (aDelta > 0)
    {
        const int32_t count = plain ? aDelta : std::min<int32_t>(aDelta, INT16_MAX);
        auto* list = plain ? nullptr : MakeStackList(aItem, count);
        if (!plain && !list)
            return 0;
        sent = count;
        player->AddObjectToContainer(base, list, count, nullptr);
    }
    else
    {
        int32_t count = -aDelta;
        auto* list = CarriedList(*player, *base, aItem, count);
        if (!count || (!plain && !list))
            return 0;
        sent = -count;
        player->RemoveItem(base, count, ITEM_REMOVE_REASON::kRemove, list, nullptr);
    }
    if (auto* current = PlayerCharacter::Get())
        current->UpdateItemList(nullptr);
    return sent;
}
} // namespace Coop::Native

#include <ExtraData/ExtraAliasInstanceArray.h>
#include <ExtraData/ExtraContainerChanges.h>
#include <ExtraData/ExtraTextDisplayData.h>
#include <Forms/TESBoundObject.h>
#include <Forms/TESObjectCELL.h>
#include <Forms/TESQuest.h>
#include <Forms/TESWorldSpace.h>
#include <PlayerCharacter.h>
#include <RTTI.h>
#include <adapters/Inventory/Aliases.h>
#include <adapters/Inventory/PlacedItems.h>
#include <adapters/Inventory/Stacks.h>
#include <adapters/World/Loaded.h>
#include <Functions/References.h>
#include <Values/Holdings.h>
#include <map>
#include <mutex>

namespace Coop::Native
{
namespace
{
AliasSelector s_select{};

// A press can come from a worker. No engine call under this lock.
std::mutex s_boundLock;
std::map<SubjectId, uint32_t> s_bound; // alias -> reference handle

bool HasAlias(const ExtraDataList& aList, const BGSBaseAlias& aAlias)
{
    const BSReadLockGuard listLock(aList.lock);
    const auto* array =
        static_cast<const ExtraAliasInstanceArray*>(aList.GetByTypeUnlocked(ExtraDataType::AliasInstanceArray));
    if (!array)
        return false;
    const BSReadLockGuard aliasesLock(array->lock);
    for (const void* entry : array->aliases)
        if (entry && static_cast<const AliasInstance*>(entry)->alias == &aAlias)
            return true;
    return false;
}
} // namespace

void SetAliasSelector(AliasSelector aSelect)
{
    s_select = aSelect;
}

std::optional<SubjectId> ReadAlias(const ExtraDataList& aList)
{
    if (!aList.Contains(ExtraDataType::AliasInstanceArray))
        return SubjectId{};
    std::vector<AliasFact> facts;
    {
        const BSReadLockGuard listLock(aList.lock);
        const auto* array =
            static_cast<const ExtraAliasInstanceArray*>(aList.GetByTypeUnlocked(ExtraDataType::AliasInstanceArray));
        if (!array)
            return SubjectId{};
        const BSReadLockGuard aliasesLock(array->lock);
        for (const void* entry : array->aliases)
        {
            const auto* instance = static_cast<const AliasInstance*>(entry);
            const auto* alias = instance ? static_cast<const BGSBaseAlias*>(instance->alias) : nullptr;
            const auto* quest = alias ? alias->owningQuest : nullptr;
            if (!quest || !quest->formID || quest->IsTemporary())
                return {};
            constexpr uint32_t kQuestObject = 1 << 2;
            facts.push_back({quest->formID, alias->aliasId, alias->fillType, quest->startEvent,
                             (alias->flags & kQuestObject) != 0});
        }
    }
    if (!s_select)
        return {};
    return s_select(facts);
}

HeldItem::HeldItem(uint32_t aHandle)
{
    ENGINE_FUNCTION(resolve, 17201);
    if (aHandle)
        resolve(aHandle, m_ref);
}

HeldItem::~HeldItem()
{
    if (m_ref)
        m_ref->handleRefObject.DecRefHandle();
}

TESObjectREFR* HeldItem::Get() const&
{
    return m_ref && m_ref->formType == FormType::Reference && !m_ref->IsDeleted() && ItemBase(m_ref->baseForm)
               ? m_ref
               : nullptr;
}

void BindItem(const HeldItem& aItem, BGSBaseAlias& aAlias)
{
    auto* item = aItem.Get();
    if (!item || !aAlias.owningQuest)
        return;
    // 24011 also fills packages, factions, inventory and names. The item needs only its first step.
    if (!HasAlias(item->extraData, aAlias))
    {
        ENGINE_FUNCTION(add, 19652);
        add(item, aAlias.owningQuest, &aAlias, nullptr);
    }
    const auto id = ReadAlias(item->extraData);
    if (!id || *id == SubjectId{})
        return;
    const auto handle = item->GetHandle().handle.iBits;
    const std::lock_guard lock(s_boundLock);
    s_bound[*id] = handle;
}

TESObjectREFR* BoundItem(SubjectId aAlias)
{
    uint32_t handle{};
    {
        const std::lock_guard lock(s_boundLock);
        const auto it = s_bound.find(aAlias);
        if (it == s_bound.end())
            return nullptr;
        handle = it->second;
    }
    return TESObjectREFR::GetByHandle(handle);
}

namespace
{
struct Match
{
    ExtraDataList* list{};
    Quantity stack;
};

// Distinguish absence from a holder we could not read. Never substitute an equal base or display name.
std::optional<Match> Locate(const TESObjectREFR* apHolder, const AliasStack& aWanted)
{
    if (!apHolder)
        return {};
    Match match;
    const auto* changes = apHolder->FindContainerChanges();
    if (changes && changes->entries)
        for (const auto* row : *changes->entries)
        {
            if (!row || !row->form || ItemId{row->form->formID} != aWanted.item || !row->dataList)
                continue;
            for (auto* list : *row->dataList)
            {
                if (!list || !list->Contains(ExtraDataType::AliasInstanceArray))
                    continue;
                const auto stack = Stack(*row->form, list);
                if (!stack)
                    return {};
                if (stack->item.alias != aWanted.stack)
                    continue;
                if (match.list)
                    return {};
                match = {list, *stack};
            }
        }
    return match;
}

std::optional<bool> HasList(const TESObjectREFR* apHolder, const AliasStack& aWanted)
{
    const auto match = Locate(apHolder, aWanted);
    if (!match)
        return {};
    return match->list != nullptr;
}
} // namespace

uint32_t DropAlias(const Quantity& aStack, const DropSite& aSite)
{
    auto* player = PlayerCharacter::Get();
    if (!player || !player->currentProcess || !aStack.item.HasBinding() || !aStack.ValidDrop())
        return 0;
    const auto* cell = player->GetParentCellEx();
    if (!cell || !aSite.MatchesSpace(cell->formID, cell->worldspace ? cell->worldspace->formID : 0))
        return 0;
    auto* base = Cast<TESBoundObject>(TESForm::GetById(static_cast<uint32_t>(aStack.item.base)));
    const auto match = Locate(player, {aStack.item.alias, {}, aStack.item.base});
    if (!base || base->IsDeleted() || !match || !match->list || match->stack != aStack ||
        match->list->HasQuestObjectAlias())
        return 0;

    // 16062 uses the dropper's cell. Keep the actual alias list and supply the reported transform.
    const NiPoint3 position(glm::vec3(aSite.position[0], aSite.position[1], aSite.position[2]));
    const NiPoint3 rotation(glm::vec3(aSite.rotation[0], aSite.rotation[1], aSite.rotation[2]));
    return player->RemoveItem(base, aStack.count, ITEM_REMOVE_REASON::kDropping, match->list, nullptr, &position,
                              &rotation).handle.iBits;
}

bool PlacedItems::AliasGone(const StackKey& aItem)
{
    return InWorld() && HasList(PlayerCharacter::Get(), {aItem.alias, {}, aItem.base}) == false;
}

AliasAccess PlacedItems::EditAlias(const AliasEdit& aEdit)
{
    if (ReadingItems())
        return AliasAccess::ReadersBusy;
    const auto& old = aEdit.before;
    auto* player = PlayerCharacter::Get();
    if (!InWorld() || !player || !player->currentProcess || old.base >= ItemId{0xff000000} || !old.WellFormed())
        return AliasAccess::Cancelled;
    auto* base = Cast<TESBoundObject>(TESForm::GetById(static_cast<uint32_t>(old.base)));
    if (!base || base->IsDeleted() || base->IsStillLoading())
        return AliasAccess::Cancelled;
    const auto match = Locate(player, {old.alias, {}, old.base});
    if (!match || !match->list || match->stack.item != old || match->stack.count != 1)
        return AliasAccess::Cancelled;
    if (const auto& next = aEdit.after)
    {
        const bool weapon = base->formType == FormType::Weapon;
        if ((!weapon && base->formType != FormType::Armor) || (!next->effects.empty() && next->weapon != weapon))
            return AliasAccess::Cancelled;
        // Keep the existing list, including its alias, worn flags, ownership and display name.
        if (next->enchantment != old.enchantment || next->effects != old.effects)
        {
            auto* enchantment = Enchantment(*next);
            if (!enchantment)
                return AliasAccess::Cancelled;
            match->list->SetEnchantmentData(enchantment, next->enchantCharge, next->removeOnUnequip);
            if (next->charge)
                match->list->SetChargeData(*next->charge);
            if (next->name != old.name && !next->name.empty())
            {
                const auto marked = std::string(kPartyMark) + next->name;
                match->list->SetCustomName(marked.c_str());
            }
        }
        if (next->health != old.health)
            match->list->SetHealth(next->health);
    }
    else
    {
        // Never call 16059 on an equipped list while the unequip worker can free it (items E10/E11).
        if (old.worn || old.wornLeft || old.cannotWear)
            return AliasAccess::Cancelled;
        player->RemoveItem(base, 1, ITEM_REMOVE_REASON::kRemove, match->list, nullptr);
    }
    if (auto* current = PlayerCharacter::Get())
        current->UpdateItemList(nullptr);
    return AliasAccess::Observed;
}

bool PlacedItems::Mark(const StackKey& aItem)
{
    if (ReadingItems())
        return false;
    auto* player = PlayerCharacter::Get();
    if (!player || !aItem.HasBinding())
        return true;
    const auto* changes = player->FindContainerChanges();
    if (!changes || !changes->entries)
        return true;
    for (const auto* row : *changes->entries)
    {
        if (!row || !row->form || ItemId{row->form->formID} != aItem.base || !row->dataList)
            continue;
        for (auto* list : *row->dataList)
        {
            const auto stack = list ? Stack(*row->form, list) : std::nullopt;
            if (!stack || stack->item != aItem)
                continue;
            const auto* text =
                static_cast<const ExtraTextDisplayData*>(list->GetByType(ExtraDataType::TextDisplayData));
            if (text && text->DisplayName.data && std::string_view(text->DisplayName.data).starts_with(kPartyMark))
                continue;
            const auto* name = aItem.name.empty() ? row->form->GetName() : aItem.name.c_str();
            if (name && *name)
            {
                const auto marked = std::string(kPartyMark) + name;
                if (marked.size() <= UINT16_MAX)
                    list->SetCustomName(marked.c_str());
            }
        }
    }
    return true;
}
} // namespace Coop::Native

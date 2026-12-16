#include <Components/TESContainer.h>
#include <ExtraData/ExtraContainerChanges.h>
#include <ExtraData/ExtraCount.h>
#include <Forms/TESBoundObject.h>
#include <PlayerCharacter.h>
#include <RTTI.h>
#include <adapters/Inventory/PlacedItems.h>
#include <adapters/Inventory/Stacks.h>
#include <algorithm>
#include <holders/HolderTypes.h>
#include <inventory/StackTypes.h>
#include <map>

namespace Coop::Native
{
namespace
{
struct Row
{
    uint64_t base{};
    const ExtraContainerChanges::Entry* change{};
    bool duplicate{};
};

bool Matches(const TESForm& aForm, ItemId aBase)
{
    return aBase == ItemId{} || aBase == (aForm.IsTemporary() ? kBrewed : ItemId{aForm.formID});
}

int32_t ListCount(const ExtraDataList& aList)
{
    const auto* extra = static_cast<const ExtraCount*>(aList.GetByType(ExtraCount::eExtraData));
    return extra ? extra->count : 1;
}

// Even the last or an unsupported list can mark the entire entry as a roll.
bool Rolled(GameList<ExtraDataList>* apLists)
{
    if (apLists)
        for (const auto* list : *apLists)
            if (list && list->Contains(ExtraDataType::LeveledItem))
                return true;
    return false;
}

// Passive throughout. Keep equal recipes on different native forms separate until after counting.
void WalkStacks(const TESObjectREFR& aRef, auto aInclude, auto aVisit)
{
    std::map<TESForm*, Row> rows;
    if (const auto* base = aRef.GetContainer())
        for (uint32_t i = 0; i < base->count; ++i)
            if (const auto* entry = base->entries[i]; entry && entry->form && aInclude(*entry->form))
                rows[entry->form].base += entry->count;

    if (const auto* changes = aRef.FindContainerChanges(); changes && changes->entries)
        for (const auto* entry : *changes->entries)
        {
            if (!entry || !entry->form || !aInclude(*entry->form))
                continue;
            auto& row = rows[entry->form];
            row.duplicate = row.change != nullptr;
            row.change = entry;
        }

    for (const auto& [form, row] : rows)
    {
        if (row.duplicate) // No unambiguous entry delta.
            continue;
        auto* lists = row.change ? row.change->dataList : nullptr;
        const StackCounts counts{row.base, row.change ? row.change->count : 0, Rolled(lists)};
        int32_t remaining = counts.Total();
        if (lists)
            for (auto* list : *lists)
            {
                if (!remaining)
                    break;
                if (!list)
                    continue;
                const auto stack = Stack(*form, list);
                const auto share =
                    CountList(remaining, stack ? stack->count : ListCount(*list), stack ? &stack->item : nullptr);
                remaining = share.remaining;
                if (stack && share.count)
                    aVisit(*form, list, stack->item, share.count);
            }
        if (!remaining)
            continue;
        if (const auto plain = Stack(*form, nullptr))
            aVisit(*form, nullptr, plain->item, remaining);
    }
}

void Add(Bag& aBag, const StackKey& aItem, int32_t aCount)
{
    auto& total = aBag[aItem];
    total += std::min(aCount, INT32_MAX - total);
}
} // namespace

Bag ReadBag(ItemId aBase)
{
    Bag bag;
    if (const auto* player = PlayerCharacter::Get())
        WalkStacks(
            *player, [aBase](const TESForm& aForm) { return Matches(aForm, aBase); },
            [&bag](TESForm&, ExtraDataList*, const StackKey& aItem, int32_t aCount) { Add(bag, aItem, aCount); });
    return bag;
}

bool HeldBase(const TESForm& aForm)
{
    // A carried torch is also a held item, even though a placed light is not a loose pickup.
    return ItemBase(&aForm) || (!aForm.IsTemporary() && aForm.formType == FormType::Light);
}

void ReadHolderStacks(const TESObjectREFR& aRef, Bag& aItems, std::vector<Quantity>& aBindings,
                      HolderStack (*aClassify)(const StackKey&))
{
    WalkStacks(aRef, HeldBase, [&](TESForm&, ExtraDataList*, const StackKey& aItem, int32_t aCount) {
        switch (aClassify(aItem))
        {
        case HolderStack::Ignore:
            return;
        case HolderStack::Binding:
            aBindings.push_back({aItem, aCount});
            return;
        case HolderStack::Ordinary:
            Add(aItems, aItem, aCount);
            return;
        }
    });
}

StackRemoval FindRemoval(const TESObjectREFR& aSource, const StackKey& aItem)
{
    StackRemoval result;
    const auto include = [&](const TESForm& aForm) { return Matches(aForm, aItem.base); };
    WalkStacks(aSource, include, [&](TESForm& aForm, ExtraDataList* apList, const StackKey& aKey, int32_t aCount) {
        // Prefer an actual list. A null list may only take this form's loose remainder.
        if (aKey != aItem || result.list || (result.base && !apList) || aForm.IsDeleted() || aForm.IsStillLoading())
            return;
        if (auto* base = Cast<TESBoundObject>(&aForm))
            result = {base, apList, aCount};
    });
    return result;
}
} // namespace Coop::Native

#include <AI/AIProcess.h>
#include <Actor.h>
#include <EquipManager.h>
#include <ExtraData/ExtraContainerChanges.h>
#include <ExtraData/ExtraDataList.h>
#include <Forms/TESBoundObject.h>
#include <Functions/Core.h>
#include <adapters/Inventory/Unequip.h>
#include <common/WornStacks.h>
#include <spdlog/spdlog.h>

namespace Coop::Native
{
namespace
{
using Worn = WornStacks::Stack<TESForm, ExtraDataList>;

std::vector<Worn> ReadWorn(const Actor& aActor)
{
    std::vector<Worn> result;
    const auto* changes = aActor.GetContainerChanges();
    if (!changes || !changes->entries)
        return result;

    for (const auto* entry : *changes->entries)
    {
        if (!entry || !entry->form || !entry->dataList)
            continue;
        // Match UnequipAllVisitor (38942), including its use of the ammo entry delta.
        const int32_t count = entry->form->formType == FormType::Ammo ? entry->count : 1;
        for (auto* list : *entry->dataList)
        {
            if (list && list->Contains(ExtraDataType::Worn))
                result.push_back({entry->form, list, false, count});
            if (list && list->Contains(ExtraDataType::WornLeft))
                result.push_back({entry->form, list, true, count});
        }
    }
    return result;
}

void RemoveWorn(EquipManager& aManager, Actor& aActor, const Worn& aWorn)
{
    ENGINE_FUNCTION(unequip, 38901);
    ENGINE_FUNCTION(left, 23607);
    ENGINE_FUNCTION(right, 23608);
    unequip(&aManager, &aActor, aWorn.pItem, aWorn.pList, aWorn.Count, aWorn.Left ? left() : right(), false, false, true,
            false, nullptr);
}
} // namespace

bool HoldsList(const TESObjectREFR& aOwner, const TESBoundObject* apBase, const ExtraDataList* apList)
{
    const auto* changes = aOwner.FindContainerChanges();
    return changes && changes->entries && WornStacks::Holds(*changes->entries, apBase, apList);
}

void UnequipAll(EquipManager& aManager, Actor& aActor, void (*apFinish)(EquipManager*, Actor*))
{
    // 16096 saves its next node before 16067 can free it. Let it walk only an empty worn set.
    if (WornStacks::UnequipAllThenEngine([&] { return ReadWorn(aActor); },
                                         [&](const Worn& worn) { RemoveWorn(aManager, aActor, worn); },
                                         [&] { apFinish(&aManager, &aActor); }))
        return;
    // A protected stack stayed on. Run only the remaining hand-spell portion of 38899.
    spdlog::warn("UnequipAll {:X} left worn items", aActor.formID);
    ENGINE_FUNCTION(clear, 38903);
    for (uint32_t hand = 0; hand < 2 && aActor.currentProcess; ++hand)
    {
        auto* held = aActor.currentProcess->equippedObject[hand];
        if (held && held->formType == FormType::Spell)
            clear(&aManager, &aActor, held, hand);
    }
}
} // namespace Coop::Native

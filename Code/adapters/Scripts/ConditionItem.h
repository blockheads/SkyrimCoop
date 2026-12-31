#pragma once
#include <Actor.h>
#include <Components/TESCondition.h>
#include <Forms/TESQuest.h>
#include <PlayerCharacter.h>
#include <scripts/DirectTypes.h>

namespace Coop::Native
{
// Whom a condition runs on, or null for the kinds no redirect reads.
inline TESObjectREFR* Subject(const TESConditionItem& aItem, const ConditionCheckParams& aParams)
{
    using RunOn = TESConditionItem::RunOn;
    switch (aItem.runOn)
    {
    case RunOn::kSubject:
        return aItem.flags.swapTarget ? aParams.targetRef : aParams.actionRef;
    case RunOn::kTarget:
        return aItem.flags.swapTarget ? aParams.actionRef : aParams.targetRef;
    case RunOn::kReference:
        return TESObjectREFR::GetByHandle(aItem.runOnRefHandle);
    case RunOn::kQuestAlias:
        return aParams.quest ? aParams.quest->GetAliasedRef(aItem.dataId) : nullptr;
    default:
        return nullptr;
    }
}

// GetIsID(Player) compares bases, and only Skyrim's player has the player's.
inline bool AsksForPlayer(const TESConditionItem& aItem)
{
    return aItem.function == kGetIsID && aItem.params[0] && aItem.params[0] == TESForm::GetById(kPlayerBase);
}

// The same condition, asked of another character in place of Skyrim's player.
inline TESConditionItem AskOf(const TESConditionItem& aItem, const Judgement& aAs, const PlayerCharacter& aPlayer,
                              Actor& aCharacter)
{
    auto item = aItem;
    item.function = aAs.function;
    if (aAs.runOnCharacter)
    {
        item.runOn = TESConditionItem::RunOn::kReference;
        item.runOnRefHandle = aCharacter.GetHandle().handle.iBits;
    }
    if (item.PlainParams())
        for (auto& param : item.params)
            if (param == &aPlayer)
                param = &aCharacter;
    return item;
}
} // namespace Coop::Native

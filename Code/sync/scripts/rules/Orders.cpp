#include <party/rules/Ownership.h>
#include <party/rules/Payment.h>
#include <scripts/rules/Orders.h>

namespace Coop
{
ScriptPayment::ScriptPayment(ItemId aItem, WatchedItem aWatch)
    : m_forms{aItem}, m_filters{ItemFilter{SubjectId{aWatch.quest}, AliasId(aWatch.quest, aWatch.slot), m_forms}}
{
}

QuantityContext ScriptPayment::For(Operation aOperation) const&
{
    const auto& match = m_filters.front();
    return {aOperation, {}, match.quest, match.alias, match.alias != SubjectId{}, m_filters};
}

bool PartyCost(ItemId aItem, WatchedItem aWatch)
{
    const ScriptPayment payment(aItem, aWatch);
    return QuantitySource(payment.For(Operation::WorldScript), aItem) == Source::Party;
}

bool ValidStat(const PlayerStat& aCall)
{
    // Game.psc and the installed Skyrim + DLC scripts use every achievement from 1 through 75.
    if (aCall.kind == StatKind::Achievement)
        return aCall.name.empty() && aCall.amount >= 1 && aCall.amount <= 75;
    return (aCall.kind == StatKind::Increment || (aCall.kind == StatKind::Query && !aCall.amount)) &&
           !aCall.name.empty() && aCall.name.size() <= kMaxStatName && !aCall.name.contains('\0');
}

bool StatExpired(uint64_t aNow, uint64_t aStart)
{
    return aNow < aStart || aNow - aStart >= 5000;
}

bool AcceptStat(const PlayerStat& aCall, const StatResult& aReply, PlayerId aOwner, PlayerId aSender,
                const ActorFacts& aCurrent)
{
    return aOwner == aSender && aCurrent.player && aCurrent.owner == aSender && aCurrent.body == aCall.body &&
           aReply.body == aCall.body && aReply.ticket == aCall.ticket &&
           (aCall.kind == StatKind::Query || !aReply.value) &&
           (aCall.kind == StatKind::Increment || aReply.stats.empty());
}

bool IsScriptMenu(ScriptOp aOperation)
{
    return aOperation == ScriptOp::Barter || aOperation == ScriptOp::Inventory || aOperation == ScriptOp::Training;
}

ScriptOrder DecideScriptOrder(PlayerId aHost, PlayerId aSender, const ScriptAction& aRequest, const ActorFacts& aPlayer,
                              const ActorFacts& aTarget, bool aSharedQuest)
{
    if (aRequest.operation == ScriptOp::Stage)
    {
        const auto& stage = aRequest.stage;
        ScriptAction expected{ScriptOp::Stage, aSender, aPlayer.body};
        expected.stage = stage;
        return {.stage = aSharedQuest && aSender != aHost && aPlayer.player && aPlayer.alive &&
                         aSender == aPlayer.owner &&
                         aRequest == expected && stage.source && stage.source < 0xff000000 && stage.quest &&
                         stage.quest < 0xff000000 && stage.source != stage.quest && stage.stage != UINT16_MAX};
    }
    if (aSender != aHost)
        return {};
    // A party price is owed even if the doer returned or left after the native ran.
    if (aRequest.operation == ScriptOp::Price && aRequest.count && aRequest.item != ItemId{} &&
        aRequest.item < ItemId{0xff000000} && PartyCost(aRequest.item, aRequest.watch))
        return {Operation::WorldScript};
    // These are authenticated host fragments. Only the original queue operation addresses a copy.
    if (aRequest.operation == ScriptOp::Gift || aRequest.operation == ScriptOp::Dress)
        return {.items = aRequest.player != PlayerId{} && aRequest.character != ActorLife{} &&
                         aRequest.target == ActorLife{} && aRequest.watch == WatchedItem{} &&
                         aRequest.item != ItemId{} && aRequest.item < ItemId{0xff000000} && aRequest.count &&
                         aRequest.count <= INT32_MAX &&
                         (aRequest.operation != ScriptOp::Dress || (aRequest.item != kGold && aRequest.count == 1))};
    if (!aPlayer.player || aPlayer.owner != aRequest.player)
        return {};
    if (IsScriptMenu(aRequest.operation))
    {
        if (!aPlayer.alive || aTarget.player || !aTarget.alive || aTarget.body != aRequest.target ||
            aTarget.owner != aHost)
            return {};
        return {{}, ScriptMenu{aRequest.operation, aPlayer.body, aTarget.body}};
    }
    if (aPlayer.body != aRequest.character || !aRequest.count || aRequest.item == ItemId{} ||
        aRequest.item >= ItemId{0xff000000})
        return {};
    switch (aRequest.operation)
    {
    case ScriptOp::Price: // An unwatched item belongs to this player alone.
    case ScriptOp::Personal:
        return {Operation::Personal};
    case ScriptOp::Add:
    case ScriptOp::Store:
    case ScriptOp::Take: {
        if (aRequest.player == aHost || aRequest.count > INT32_MAX || aRequest.watch != WatchedItem{})
            return {};
        const auto target = aRequest.target;
        if (aRequest.operation == ScriptOp::Add)
            return {.items = target == ActorLife{}};
        if (target.life == LifeId{})
            return {.items = target.actor != SubjectId{} && target.actor != SubjectId{0x14} &&
                             target.actor < SubjectId{0xff000000} && aTarget.body == ActorLife{}};
        return {.items =
                    target == aTarget.body && target != aPlayer.body && (aTarget.player || aTarget.owner == aHost)};
    }
    default:
        break;
    }
    return {};
}
} // namespace Coop

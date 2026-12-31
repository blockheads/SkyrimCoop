#include <core/rules/Text.h>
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
           !aCall.name.empty() && ValidText(aCall.name, kMaxStatName);
}

bool StatExpired(uint64_t aNow, uint64_t aStart)
{
    return aNow < aStart || aNow - aStart >= 5000;
}

bool AcceptStat(const PlayerStat& aCall, const StatResult& aReply, PlayerId aOwner, PlayerId aSender,
                const ActorFacts& aCurrent)
{
    return aOwner == aSender && aCurrent.player && aCurrent.OwnedBy(aSender, aCall.body) && aReply.body == aCall.body &&
           aReply.ticket == aCall.ticket && (aCall.kind == StatKind::Query || !aReply.value) &&
           (aCall.kind == StatKind::Increment || aReply.stats.empty());
}

bool IsScriptMenu(ScriptOp aOperation)
{
    return aOperation == ScriptOp::Barter || aOperation == ScriptOp::Inventory || aOperation == ScriptOp::Training;
}

namespace
{
// A guest reports a stage its own line or script set.
bool AllowsStage(PlayerId aHost, PlayerId aSender, const ScriptAction& aRequest, const ActorFacts& aPlayer)
{
    const auto& stage = aRequest.stage;
    ScriptAction expected{ScriptOp::Stage, aSender, aPlayer.body};
    expected.stage = stage;
    return aSender != aHost && aPlayer.player && aPlayer.alive && aSender == aPlayer.owner && aRequest == expected &&
           IsFileForm(stage.source) && IsFileForm(stage.quest) && stage.source != stage.quest &&
           stage.stage != UINT16_MAX;
}

// These are authenticated host fragments. Only the original queue operation addresses a copy.
bool AllowsGift(const ScriptAction& aRequest)
{
    return aRequest.player != PlayerId{} && aRequest.character != ActorLife{} && aRequest.target == ActorLife{} &&
           aRequest.watch == WatchedItem{} && IsFileForm(aRequest.item) && aRequest.count &&
           aRequest.count <= INT32_MAX &&
           (aRequest.operation != ScriptOp::Dress || (aRequest.item != kGold && aRequest.count == 1));
}

// The host's script moves a guest's items: from nowhere, or to and from an NPC, a player or a placed container.
bool AllowsItems(PlayerId aHost, const ScriptAction& aRequest, const ActorFacts& aTarget)
{
    const auto target = aRequest.target;
    if (aRequest.player == aHost || aRequest.count > INT32_MAX || aRequest.watch != WatchedItem{})
        return false;
    if (aRequest.operation == ScriptOp::Add)
        return target == ActorLife{};
    if (target.life == LifeId{})
        return IsFileForm(target.actor) && target.actor != SubjectId{kPlayerRef} && aTarget.body == ActorLife{};
    return target == aTarget.body && target != aRequest.character && (aTarget.player || aTarget.owner == aHost);
}
} // namespace

ScriptOrder DecideScriptOrder(PlayerId aHost, PlayerId aSender, const ScriptAction& aRequest, const ActorFacts& aPlayer,
                              const ActorFacts& aTarget)
{
    using enum ScriptOp;
    const auto operation = aRequest.operation;
    if (operation == Stage)
        return {.stage = AllowsStage(aHost, aSender, aRequest, aPlayer)};
    if (aSender != aHost)
        return {};
    // A party price is owed even if the doer returned or left after the native ran.
    if (operation == Price && aRequest.count && IsFileForm(aRequest.item) && PartyCost(aRequest.item, aRequest.watch))
        return {Operation::WorldScript};
    if (operation == Gift || operation == Dress)
        return {.items = AllowsGift(aRequest)};
    if (!aPlayer.player || aPlayer.owner != aRequest.player)
        return {};
    if (IsScriptMenu(operation))
    {
        if (!aPlayer.alive || aTarget.player || !aTarget.alive || aTarget.body != aRequest.target ||
            aTarget.owner != aHost)
            return {};
        return {{}, ScriptMenu{operation, aPlayer.body, aTarget.body}};
    }
    if (aPlayer.body != aRequest.character || !aRequest.count || !IsFileForm(aRequest.item))
        return {};
    if (operation == Price || operation == Personal) // An unwatched item belongs to this player alone.
        return {Operation::Personal};
    return {.items =
                (operation == Add || operation == Store || operation == Take) && AllowsItems(aHost, aRequest, aTarget)};
}
} // namespace Coop

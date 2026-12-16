#include <algorithm>
#include <magic/rules/Channels.h>

namespace Coop
{
CastRoute RouteCast(const HandCast* apCurrent, const HandCast& aCast)
{
    if (!aCast.spell)
        return apCurrent ? CastRoute::Stop : CastRoute::Ignore;
    if (aCast.channel)
        return apCurrent && *apCurrent == aCast ? CastRoute::Ignore : CastRoute::Hold;
    return apCurrent ? CastRoute::ReplaceOnce : CastRoute::Once;
}

bool EndsChannel(const HandCast& aCast, ActorLife aDead)
{
    return aCast.caster == aDead || aCast.target == aDead;
}

std::optional<AuraState> EndRaised(const AuraState* apState, ActorLife aDead)
{
    if (!apState || apState->body != aDead || !apState->raised)
        return {};
    auto state = *apState;
    state.raised = false;
    return state;
}

std::optional<HealCredit> OpenHealCredit(const SpellLanding& aEffect, const ActorFacts& aTarget, uint64_t aNow)
{
    if (aEffect.object || !aTarget.player || aEffect.kind != LandingKind::Ordinary || !aEffect.spell)
        return {};
    return HealCredit{aEffect.caster, aEffect.target, aEffect.spell, aEffect.effect, aEffect.entry, aNow + 5000};
}

bool DropsOldest(const std::deque<HealCredit>& aCredits, uint64_t aNow)
{
    return !aCredits.empty() && (aCredits.size() >= 256 || aCredits.front().until <= aNow);
}

std::optional<size_t> MatchHealCredit(const std::deque<HealCredit>& aCredits, const HealUse& aUse, uint64_t aNow)
{
    for (size_t i = 0; i < aCredits.size(); ++i)
    {
        const auto& hit = aCredits[i];
        if (aNow < hit.until && hit.caster == aUse.caster && hit.target == aUse.target && hit.spell == aUse.spell &&
            hit.effect == aUse.effect && hit.entry == aUse.entry)
            return i;
    }
    return {};
}

bool LosesCredit(const HealCredit& aCredit, ActorLife aDead)
{
    return aCredit.caster == aDead || aCredit.target == aDead;
}

PlayerId LandingRecipient(PlayerId aHost, const SpellLanding& aEffect, const ActorFacts& aTarget)
{
    // A guest's own summon lands on itself, and the host creates the actor.
    return aEffect.caster == aEffect.target ? aHost : aTarget.owner;
}

bool ShownElsewhere(const CopyView& aView, ActorLife aBody)
{
    const auto row = aView.actors.find(aBody.actor);
    return row != aView.actors.end() && row->second.record.actor.body == aBody &&
           row->second.record.owner != aView.here;
}

CastRoute ReceiveCast(const CopyView& aView, const HandCast& aCast, const HandCast* apChannel)
{
    if (!ShownElsewhere(aView, aCast.caster) || (apChannel && *apChannel == aCast))
        return CastRoute::Ignore;
    if (!aCast.spell)
        return CastRoute::Stop;
    if (aCast.channel)
        return CastRoute::Hold;
    return apChannel ? CastRoute::ReplaceOnce : CastRoute::Once;
}

bool ChannelDue(const Representation* apCaster, const std::optional<ActorKey>& aShown, uint64_t aCheck, uint64_t aNow)
{
    if (!apCaster || !apCaster->ready || !apCaster->binding || apCaster->record.actor.state.dead)
        return false;
    return aShown != apCaster->binding || aNow >= aCheck;
}

uint64_t NextChannelCheck(SpellResult aResult, uint64_t aNow)
{
    // Skyrim will keep refusing this spell on this copy. A new registration asks again.
    return aResult == SpellResult::Refused ? UINT64_MAX : aNow + 250;
}
} // namespace Coop

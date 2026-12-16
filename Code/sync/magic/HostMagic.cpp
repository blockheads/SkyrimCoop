#include <Messages/SorceryMessages.h>
#include <core/Lookup.h>
#include <magic/HostMagic.h>
#include <magic/rules/Casting.h>

namespace Coop
{
void HostMagic::Cast(PlayerId aFrom, const HandCast& aCast, const ActorFacts& aCaster, const ActorFacts& aTarget)
{
    if (!AcceptCast(aFrom, aCast, aCaster, aTarget))
        return;
    const SpellHand key{aCast.caster.actor, aCast.hand};
    switch (RouteCast(Find(m_channels, key), aCast))
    {
    case CastRoute::Ignore:
        return;
    case CastRoute::Stop:
        m_channels.erase(key);
        m_out.Publish(MessageFrom<NotifyHandCast>(aCast));
        return;
    case CastRoute::Hold:
        m_channels[key] = aCast;
        m_out.Publish(MessageFrom<NotifyHandCast>(aCast));
        return;
    case CastRoute::ReplaceOnce:
        m_channels.erase(key);
        m_out.Publish(MessageFrom<NotifyHandCast>({aCast.caster, 0, aCast.hand}));
        [[fallthrough]];
    case CastRoute::Once:
        // Only the games already in the session see a single cast.
        m_out.Broadcast(MessageFrom<NotifyHandCast>(aCast), aFrom);
        return;
    }
}
void HostMagic::Stop(ActorLife aCaster)
{
    m_lastHeal.erase(aCaster.actor);
    std::erase_if(m_heals, [&](const HealCredit& aCredit) { return LosesCredit(aCredit, aCaster); });
    if (const auto state = EndRaised(Find(m_effects, aCaster.actor), aCaster))
    {
        m_out.Publish(MessageFrom<NotifyAuraState>(*state));
        if (EmptyEffects(*state))
            m_effects.erase(aCaster.actor);
        else
            m_effects[aCaster.actor] = *state;
    }
    std::erase_if(m_channels, [&](const auto& aRow) {
        const auto& cast = aRow.second;
        if (!EndsChannel(cast, aCaster))
            return false;
        m_out.Publish(MessageFrom<NotifyHandCast>({cast.caster, 0, cast.hand}));
        return true;
    });
}
void HostMagic::Gone(ActorLife aBody)
{
    m_effects.erase(aBody.actor);
    Stop(aBody);
    for (auto& [id, state] : m_effects)
        if (state.commander == aBody)
        {
            state.commander = {};
            m_out.Publish(MessageFrom<NotifyAuraState>(state));
        }
}
void HostMagic::Launch(PlayerId aFrom, const SpellFlight& aShot, const ActorFacts& aSource)
{
    if (AcceptSpellFlight(aFrom, m_host, aShot, aSource))
        m_out.Broadcast(MessageFrom<NotifySpellFlight>(aShot), aFrom);
}
void HostMagic::Land(PlayerId aFrom, const SpellLanding& aEffect, const ActorFacts& aSource, const ActorFacts& aTarget,
                     ActionId aRide, ActionId aOther, uint64_t aNow)
{
    if (!AcceptLanding(aFrom, m_host, aEffect, aSource, aTarget, aRide, aOther, Find(m_effects, aEffect.caster.actor)))
    {
        ++m_rejected;
        return;
    }
    if (const auto credit = OpenHealCredit(aEffect, aTarget, aNow))
    {
        while (DropsOldest(m_heals, aNow))
            m_heals.pop_front();
        m_heals.push_back(*credit);
    }
    m_out.SendTo(LandingRecipient(m_host, aEffect, aTarget), MessageFrom<NotifySpellLanding>(aEffect));
}

void HostMagic::Heal(PlayerId aFrom, const HealUse& aUse, const ActorFacts& aCaster, const ActorFacts& aTarget,
                     uint64_t aNow)
{
    const auto* last = Find(m_lastHeal, aUse.target.actor);
    if (!AcceptHeal(aFrom, aUse, aCaster, aTarget, last ? *last : 0))
        return;
    m_lastHeal[aUse.target.actor] = aUse.number;
    const auto hit = MatchHealCredit(m_heals, aUse, aNow);
    if (!hit)
        return;
    m_heals.erase(m_heals.begin() + static_cast<std::ptrdiff_t>(*hit));
    m_out.SendTo(aCaster.owner, MessageFrom<NotifyHealUse>(aUse));
}
void HostMagic::Effects(PlayerId aFrom, AuraState aState, const ActorFacts& aBody, const ActorFacts& aLeader)
{
    if (!AcceptEffects(aFrom, aState, aBody, aLeader))
        return;
    if (aState.training)
        m_skippedPerks += DiscardInvalidPerks(*aState.training);
    if (const auto* old = Find(m_effects, aState.body.actor); old && *old == aState)
        return;
    if (EmptyEffects(aState))
    {
        if (!m_effects.erase(aState.body.actor))
            return;
    }
    else
        m_effects[aState.body.actor] = aState;
    m_out.Publish(MessageFrom<NotifyAuraState>(aState));
}
void HostMagic::Flash(PlayerId aFrom, const EffectBurst& aFlash, const ActorFacts& aBody)
{
    if (AcceptEffectBurst(aFrom, aFlash, aBody))
        m_out.Broadcast(MessageFrom<NotifyEffectBurst>(aFlash), aFrom);
}
void HostMagic::WriteSnapshot(PlayerId aTo)
{
    for (const auto& [key, cast] : m_channels)
        m_out.SendTo(aTo, MessageFrom<NotifyHandCast>(cast));
    for (const auto& [id, state] : m_effects)
        m_out.SendTo(aTo, MessageFrom<NotifyAuraState>(state));
}
} // namespace Coop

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
    if (!aCast.spell)
    {
        if (!m_channels.erase(key))
            return;
    }
    else if (aCast.channel)
    {
        if (const auto* current = Find(m_channels, key); current && *current == aCast)
            return;
        m_channels[key] = aCast;
    }
    else
    {
        if (m_channels.erase(key))
            m_out.Publish(MessageFrom<NotifyHandCast>({aCast.caster, 0, aCast.hand}));
        m_out.Broadcast(MessageFrom<NotifyHandCast>(aCast), aFrom);
        return;
    }
    m_out.Publish(MessageFrom<NotifyHandCast>(aCast));
}
void HostMagic::Stop(ActorLife aCaster)
{
    // A raised actor can die again before the next active effect scan.
    const auto state = m_effects.find(aCaster.actor);
    if (state != m_effects.end() && state->second.body == aCaster && state->second.raised)
    {
        state->second.raised = false;
        m_out.Publish(MessageFrom<NotifyAuraState>(state->second));
        if (EmptyEffects(state->second))
            m_effects.erase(state);
    }
    std::erase_if(m_channels, [&](const auto& aRow) {
        const auto& cast = aRow.second;
        if (cast.caster != aCaster && cast.target != aCaster)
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
                     ActionId aRide, ActionId aOther)
{
    if (AcceptLanding(aFrom, m_host, aEffect, aSource, aTarget, aRide, aOther, Find(m_effects, aEffect.caster.actor)))
        m_out.SendTo(aEffect.caster == aEffect.target ? m_host : aTarget.owner, MessageFrom<NotifySpellLanding>(aEffect));
    else
        ++m_rejected;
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

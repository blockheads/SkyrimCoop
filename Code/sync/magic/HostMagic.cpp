#include <Messages/SorceryMessages.h>
#include <algorithm>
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
    m_lastHeal.erase(aCaster.actor);
    std::erase_if(m_landings, [&](const Landing& aHit) { return aHit.caster == aCaster || aHit.target == aCaster; });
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
                     ActionId aRide, ActionId aOther, uint64_t aNow)
{
    if (!AcceptLanding(aFrom, m_host, aEffect, aSource, aTarget, aRide, aOther, Find(m_effects, aEffect.caster.actor)))
    {
        ++m_rejected;
        return;
    }
    if (!aEffect.object && aTarget.player && aEffect.kind == LandingKind::Ordinary && aEffect.spell &&
        aSource.player && aEffect.caster != aEffect.target)
    {
        // Remember one possible use per approved effect, without retaining the spell recipe.
        while (!m_landings.empty() && (m_landings.size() >= 256 || m_landings.front().until <= aNow))
            m_landings.pop_front();
        m_landings.push_back({aEffect.caster, aEffect.target, aEffect.spell, aEffect.effect, aEffect.entry, aNow + 5000});
    }
    m_out.SendTo(aEffect.kind == LandingKind::Summon ? m_host : aTarget.owner, MessageFrom<NotifySpellLanding>(aEffect));
}

void HostMagic::Heal(PlayerId aFrom, const HealUse& aUse, const ActorFacts& aCaster, const ActorFacts& aTarget,
                     uint64_t aNow)
{
    const auto* last = Find(m_lastHeal, aUse.target.actor);
    if (!AcceptHeal(aFrom, aUse, aCaster, aTarget, last ? *last : 0))
        return;
    m_lastHeal[aUse.target.actor] = aUse.number;
    const auto hit = std::ranges::find_if(m_landings, [&](const Landing& aHit) {
        return aNow < aHit.until && aHit.caster == aUse.caster && aHit.target == aUse.target &&
               aHit.spell == aUse.spell && aHit.effect == aUse.effect && aHit.entry == aUse.entry;
    });
    if (hit == m_landings.end())
        return;
    m_landings.erase(hit);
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

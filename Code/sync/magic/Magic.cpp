#include <Messages/CopyMessages.h>
#include <Messages/SorceryMessages.h>
#include <algorithm>
#include <core/Lookup.h>
#include <magic/Magic.h>
#include <magic/rules/Casting.h>
#include <utility>

namespace Coop
{
bool MagicCallbacks::CanInfluence(SpellSide aFrom, SpellSide aTo, ControlEffect aControl)
{
    return Coop::CanInfluence(aFrom, aTo, aControl);
}
SpellLandingStep MagicCallbacks::Landing(const LandingFacts& aFacts)
{
    return JudgeLanding(aFacts);
}
bool MagicCallbacks::MayLand(const LandingFacts& aFacts, bool aCrafted)
{
    return Coop::MayLand(aFacts, aCrafted);
}
CastingStep MagicCallbacks::Casting(const CastFacts& aCast)
{
    return ShowCast(aCast);
}
ShotStep MagicCallbacks::Shot(SpellSide aSide, bool aChannel, bool aGuest, bool aRemote, bool aScripted)
{
    return JudgeShot(aSide, aChannel, aGuest, aRemote, aScripted);
}
bool MagicCallbacks::CanLaunch(const SpellFlight& aShot, bool aChannel, bool aExplodes)
{
    return CanReplayShot(aShot, aChannel, aExplodes);
}
bool MagicCallbacks::SpellTarget(const AuraState& aState, uint32_t aSpell)
{
    return IsSpellTarget(aState, aSpell);
}
bool MagicCallbacks::Flash(bool aHasArt, bool aNoHit, bool aPersist, float aDuration, bool aFireAndForget)
{
    return FlashVisual(aHasArt, aNoHit, aPersist, aDuration, aFireAndForget);
}

void Magic::Report(const CopyView& aView, uint64_t aNow)
{
    // Capture once per caster between frames, ahead of every batch of reliable hits.
    const auto events = m_input->events.Drain();
    Observe(aView, aNow, events);
    for (const auto& event : events)
    {
        if (!m_session.AcceptingInput())
            continue;
        if (const auto* cast = std::get_if<HandCast>(&event))
            m_session.Send(MessageFrom<RequestHandCast>(*cast));
        else if (const auto* shot = std::get_if<SpellFlight>(&event))
            m_session.Send(MessageFrom<RequestSpellFlight>(*shot));
        else if (const auto* landing = std::get_if<SpellLanding>(&event))
        {
            m_session.Send(MessageFrom<RequestSpellLanding>(*landing));
            if (landing->caster == aView.local)
                m_reached.push_back(landing->target);
        }
        else if (const auto* use = std::get_if<HealUse>(&event))
        {
            auto report = *use;
            report.number = ++m_heals;
            m_session.Send(MessageFrom<RequestHealUse>(report));
        }
        else if (const auto* flash = std::get_if<EffectBurst>(&event))
            m_session.Send(MessageFrom<RequestEffectBurst>(*flash));
    }
}

void Magic::Stop(SpellHand aHand)
{
    if (const auto current = m_channels.extract(aHand); current && current.mapped().binding)
        m_stop.push_back(current.mapped().cast);
}

void Magic::OnNotice(GameLoop, const NotifyMessage& aNotice, const CopyView& aView)
{
    if (!m_port)
        return;
    if (const auto* body = MessageAs<NotifyRetireActor>(aNotice))
    {
        for (uint8_t hand = 0; hand < 4; ++hand)
            Stop({body->actor, hand});
        m_seen.erase(body->actor);
        if (m_copies.erase(body->actor))
            m_published.reset();
        if (const auto shown = m_shown.extract(body->actor); shown && shown.mapped().installed)
            m_remove.push_back(std::move(shown.mapped()));
    }
    if (const auto* cast = MessageAs<NotifyHandCast>(aNotice))
    {
        const auto* row = Find(aView.actors, cast->caster.actor);
        if (!row || row->record.actor.body != cast->caster || row->record.owner == aView.here)
            return;
        const SpellHand key{cast->caster.actor, cast->hand};
        if (const auto* old = Find(m_channels, key); old && old->cast == *cast)
            return;
        Stop(key);
        if (cast->spell && cast->channel)
            m_channels[key] = {*cast};
        else if (cast->spell)
            m_pending.push_back({*cast});
    }
    if (const auto* shot = MessageAs<NotifySpellFlight>(aNotice))
        m_pending.push_back({*shot});
    if (const auto* effect = MessageAs<NotifySpellLanding>(aNotice))
        m_pending.push_back({*effect});
    if (const auto* use = MessageAs<NotifyHealUse>(aNotice); use && use->caster == aView.local)
        m_pending.push_back({*use});
    if (const auto* flash = MessageAs<NotifyEffectBurst>(aNotice))
        m_pending.push_back({*flash});
    if (const auto* state = MessageAs<NotifyAuraState>(aNotice))
    {
        const auto* row = Find(aView.actors, state->body.actor);
        if (!row || row->record.actor.body != state->body || row->record.owner == aView.here)
            return;
        auto& shown = m_shown[state->body.actor];
        auto& old = m_copies[state->body.actor];
        if (old.body != state->body || !old.training || !state->training)
            shown.needed = TrainingChanges::All();
        else
        {
            // Several notices can arrive before the next frame or while the actor is unavailable.
            shown.needed.skills |= old.training->skills != state->training->skills;
            shown.needed.perks |= old.training->perks != state->training->perks;
            shown.needed.spells |= old.training->spells != state->training->spells;
            shown.needed.shouts |= old.training->shouts != state->training->shouts;
        }
        old = *state;
        m_published.reset();
        shown.check = 0;
    }
}

void Magic::BeforeRetirement(GameLoop)
{
    if (!m_port)
        return;
    // Resolve against the previous frame while the retiring actor is still registered.
    for (const auto& cast : std::exchange(m_stop, {}))
        m_port->Stop(cast);
    for (const auto& shown : std::exchange(m_remove, {}))
        m_port->Present({shown.binding.body}, shown.drawn);
}

void Magic::Shutdown(GameLoop aLoop, bool aReplaced)
{
    if (!m_port)
        return;
    if (!aReplaced)
    {
        BeforeRetirement(aLoop);
        for (const auto& [key, channel] : m_channels)
            if (channel.binding)
                m_port->Stop(channel.cast);
        for (const auto& [id, shown] : m_shown)
            if (shown.installed)
                m_port->Present({shown.binding.body}, shown.drawn);
    }
    m_port->Clear(*m_input, aReplaced);
    m_port = nullptr;
}
} // namespace Coop

#include <Messages/CopyMessages.h>
#include <Messages/SorceryMessages.h>
#include <algorithm>
#include <core/Lookup.h>
#include <magic/Magic.h>
#include <magic/rules/Casting.h>
#include <utility>

namespace Coop
{
LandingStep MagicCallbacks::Landing(const LandingFacts& aFacts)
{
    return JudgeLanding(aFacts);
}
CastingStep MagicCallbacks::Casting(const CastFacts& aCast)
{
    return ShowCast(aCast);
}
ShotStep MagicCallbacks::Shot(SpellSide aSide, bool aChannel, bool aGuest, uint32_t aSpell)
{
    return JudgeShot(aSide, aChannel, aGuest, aSpell);
}
bool MagicCallbacks::Flash(bool aHasArt, bool aNoHit, bool aPersist, float aDuration, bool aFireAndForget)
{
    return FlashVisual(aHasArt, aNoHit, aPersist, aDuration, aFireAndForget);
}

void Magic::Update(GameLoop)
{
    if (!m_port)
        return;
    for (const auto& event : m_input->events.Drain())
    {
        if (!m_session.AcceptingInput())
            continue;
        if (const auto* cast = std::get_if<HandCast>(&event))
            m_session.Send(MessageFrom<RequestHandCast>(*cast));
        else if (const auto* shot = std::get_if<SpellFlight>(&event))
            m_session.Send(MessageFrom<RequestSpellFlight>(*shot));
        else if (const auto* landing = std::get_if<SpellLanding>(&event))
            m_session.Send(MessageFrom<RequestSpellLanding>(*landing));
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
        if (auto shown = m_shown.extract(body->actor); shown && shown.mapped().installed)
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
    if (const auto* flash = MessageAs<NotifyEffectBurst>(aNotice))
        m_pending.push_back({*flash});
    if (const auto* state = MessageAs<NotifyAuraState>(aNotice))
    {
        const auto* row = Find(aView.actors, state->body.actor);
        if (!row || row->record.actor.body != state->body || row->record.owner == aView.here)
            return;
        m_copies[state->body.actor] = *state;
        m_published.reset();
        m_shown[state->body.actor].check = 0;
    }
}

void Magic::Leaving(GameLoop, ActorLife aCaster)
{
    if (m_port)
        m_departed.push_back(aCaster);
}

void Magic::BeforeRetirement(GameLoop)
{
    if (!m_port)
        return;
    // Resolve against the previous frame while the retiring actor is still registered.
    for (const auto caster : std::exchange(m_departed, {}))
        m_port->Dismiss(caster);
    for (const auto& cast : std::exchange(m_stop, {}))
        m_port->Stop(cast);
    for (const auto& shown : std::exchange(m_remove, {}))
        m_port->Present({shown.binding.body}, shown.drawn);
}

void Magic::Shutdown(GameLoop aLoop, const CopyView& aView, bool aReplaced)
{
    if (!m_port)
        return;
    if (!aReplaced)
    {
        BeforeRetirement(aLoop);
        // End the guests' timers locally and their commanding effects on the host.
        if (aView.here != aView.host)
            m_port->Dismiss(aView.local);
        else
            for (const auto& [id, row] : aView.actors)
                if (row.record.player && row.record.owner != aView.here)
                    m_port->Dismiss(row.record.actor.body);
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

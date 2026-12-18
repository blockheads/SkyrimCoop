#include <Messages/SorceryMessages.h>
#include <algorithm>
#include <core/Lookup.h>
#include <magic/Magic.h>
#include <magic/rules/Casting.h>

namespace Coop
{
namespace
{
const Representation* Current(const CopyView& aView, ActorLife aBody)
{
    const auto* row = Find(aView.actors, aBody.actor);
    return row && row->record.actor.body == aBody ? row : nullptr;
}
} // namespace

void Magic::Observe(const CopyView& aView, uint64_t aNow, std::span<const MagicEvent> aEvents)
{
    std::set<SubjectId> dirty;
    for (const auto& event : aEvents)
        if (const auto* hit = std::get_if<SpellLanding>(&event); hit && Current(aView, hit->caster))
            dirty.insert(hit->caster.actor);
    for (const auto body : m_input->changed.Drain())
        if (Current(aView, body))
            dirty.insert(body.actor);
    // Changes normally wake their holder. Also cover saves, command changes,
    // and effects already running when the port first attached.
    if (aNow >= m_scan)
    {
        auto it = aView.actors.upper_bound(m_cursor);
        for (unsigned count = 0; it != aView.actors.end() && count < 12; ++it)
        {
            m_cursor = it->first;
            if (it->second.record.owner == aView.here)
            {
                dirty.insert(it->first);
                ++count;
            }
        }
        if (it == aView.actors.end())
        {
            m_cursor = {};
            m_scan = aNow + 300;
        }
    }
    for (const auto id : dirty)
    {
        const auto& record = aView.actors.at(id).record;
        if (record.owner != aView.here)
            continue;
        auto observed = m_port->Observe(record.actor.body);
        if (!observed)
            continue;
        if (observed->training)
            observed->training->spells = KnownSpells(observed->training->spells, m_port->BaseSpells());
        const auto* previous = Find(m_seen, id);
        if (previous ? *previous == *observed : EmptyEffects(*observed))
            continue;
        m_session.Send(MessageFrom<RequestAuraState>(*observed));
        if (EmptyEffects(*observed))
            m_seen.erase(id);
        else
            m_seen[id] = std::move(*observed);
    }
}

void Magic::Present(const CopyView& aView, uint64_t aNow)
{
    for (auto& [id, shown] : m_shown)
    {
        const auto& state = m_copies.at(id);
        const auto* row = Current(aView, state.body);
        if (!row || !row->ready || !row->binding || (state.raised && row->record.actor.state.dead))
            continue;
        const bool skillsChanged = state.training && shown.skillRevision != row->skillRevision;
        if (shown.binding == *row->binding && !skillsChanged && aNow < shown.check)
            continue;
        if (shown.binding != *row->binding)
        {
            if (shown.binding.registration != row->binding->registration)
                shown = {};
            shown.binding = *row->binding;
        }
        shown.check = aNow + 500;
        shown.needed.skills |= skillsChanged;
        shown.skillRevision = row->skillRevision;
        if (state.training && !m_port->Trained(state.body))
            shown.needed = TrainingChanges::All();
        if (state.training && shown.needed.Any())
        {
            const auto skipped = m_port->Train(state.body, *state.training, shown.needed);
            if (!skipped)
                continue;
            shown.needed = {};
            ++m_counts.trained;
            m_counts.skippedPerks += *skipped;
            shown.installed = true;
        }
        if (m_port->Present(state, shown.drawn))
        {
            shown.drawn = state.drawn;
            shown.installed = !state.drawn.empty() || state.commander != ActorLife{} || state.invisibility > 0.f ||
                              state.training.has_value();
            if (!shown.installed && !state.raised)
                shown.check = UINT64_MAX;
        }
    }
    for (auto& [hand, channel] : m_channels)
    {
        const auto* row = Current(aView, channel.cast.caster);
        if (!row || !row->ready || !row->binding || row->record.actor.state.dead)
            continue;
        if (channel.binding == row->binding && aNow < channel.check)
            continue;
        channel.check = aNow + 250;
        channel.binding = row->binding;
        if (!m_port->Casting(channel.cast) && m_port->Cast(channel.cast) == SpellResult::Refused)
            channel.check = UINT64_MAX;
    }
}

std::vector<SpellLanding> Magic::BetweenFrames(GameLoop, const CopyView& aView, uint64_t aNow)
{
    std::vector<SpellLanding> attacks;
    if (!m_port || !m_session.AcceptingInput())
    {
        static_cast<void>(m_input->events.Drain());
        return attacks;
    }
    if (!m_published)
        m_published = std::make_shared<const SpellBook>(m_copies);
    m_port->Publish(m_input, aView.world, aView.here != aView.host, m_published);
    Report(aView, aNow);
    Present(aView, aNow);
    std::erase_if(m_pending, [&](Delivery& aWork) {
        if (!aWork.until)
            aWork.until = aNow + 1000;
        if (aNow >= aWork.until)
        {
            if (std::holds_alternative<SpellLanding>(aWork.event))
                ++m_counts.expired;
            return true;
        }
        SpellResult result = SpellResult::Refused;
        if (const auto* effect = std::get_if<SpellLanding>(&aWork.event))
        {
            const auto* source = Current(aView, effect->caster);
            const auto* target = Current(aView, effect->target);
            if ((!effect->object && (!source || source->record.actor.state.dead)) || !target ||
                target->record.actor.state.dead != (effect->kind == LandingKind::Raise))
            {
                ++m_counts.stale;
                return true;
            }
            if (const auto* state = Find(m_copies, effect->caster.actor); state && state->training)
            {
                const auto* shown = Find(m_shown, effect->caster.actor);
                if (!shown || shown->needed.Any() || shown->binding.body != effect->caster)
                    return false;
            }
            result = m_port->Apply(*effect);
            if (result == SpellResult::Refused)
                ++m_counts.refused;
            else if (result != SpellResult::Missing)
                ++m_counts.applied;
            if (result == SpellResult::Attacked && !target->record.player)
                attacks.push_back(*effect);
        }
        else if (const auto* use = std::get_if<HealUse>(&aWork.event))
        {
            if (use->caster == aView.local && Current(aView, use->target))
                m_port->Practice(*use);
        }
        else if (const auto* cast = std::get_if<HandCast>(&aWork.event))
        {
            if (const auto* row = Current(aView, cast->caster); row && !row->record.actor.state.dead)
                result = m_port->Cast(*cast);
        }
        else if (const auto* shot = std::get_if<SpellFlight>(&aWork.event))
        {
            if (shot->shooter == ActorLife{} || Current(aView, shot->shooter))
                result = m_port->Launch(*shot);
        }
        else if (const auto* flash = std::get_if<EffectBurst>(&aWork.event); flash && Current(aView, flash->body))
            result = m_port->Flash(*flash);
        return result != SpellResult::Missing;
    });
    return attacks;
}
} // namespace Coop

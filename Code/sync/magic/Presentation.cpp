#include <Messages/SorceryMessages.h>
#include <algorithm>
#include <core/Lookup.h>
#include <magic/Magic.h>
#include <magic/rules/Casting.h>
#include <magic/rules/Channels.h>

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
    const auto scan = ScanAuras(aView, m_cursor, m_scan, aNow);
    dirty.insert(scan.bodies.begin(), scan.bodies.end());
    m_cursor = scan.cursor;
    m_scan = scan.next;
    for (const auto id : dirty)
    {
        const auto& record = aView.actors.at(id).record;
        if (record.owner != aView.here)
            continue;
        auto observed = m_port->Observe(record.actor.body);
        if (!observed || !ReportsAura(Find(m_seen, id), *observed))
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
        auto next = RefreshAura(shown, state, Current(aView, state.body), aNow);
        if (!next)
            continue;
        shown = std::move(*next);
        if (const auto due = TrainingDue(shown, state, state.training && m_port->Trained(state.body));
            due.Any() && state.training)
        {
            shown.needed = due;
            const auto skipped = m_port->Train(state.body, *state.training, due);
            if (!skipped)
                continue;
            shown.needed = {};
            ++m_counts.trained;
            m_counts.skippedPerks += *skipped;
            shown.installed = true;
        }
        if (m_port->Present(state, shown.drawn))
            shown = FinishAura(shown, state);
    }
    for (auto& [hand, channel] : m_channels)
    {
        const auto* row = Current(aView, channel.cast.caster);
        if (!ChannelDue(row, channel.binding, channel.check, aNow))
            continue;
        channel.binding = row->binding;
        const auto result = m_port->Casting(channel.cast) ? SpellResult::Applied : m_port->Cast(channel.cast);
        channel.check = NextChannelCheck(result, aNow);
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
        const auto* effect = std::get_if<SpellLanding>(&aWork.event);
        const auto plan = PlanMagic(aView, aWork.event, aWork.until,
                                    effect ? Find(m_copies, effect->caster.actor) : nullptr,
                                    effect ? Find(m_shown, effect->caster.actor) : nullptr, aNow);
        aWork.until = plan.until;
        switch (plan.step)
        {
        case MagicStep::Run:
            break;
        case MagicStep::Wait:
            return false;
        case MagicStep::Drop:
            m_counts.stale += effect != nullptr;
            return true;
        case MagicStep::Expire:
            m_counts.expired += effect != nullptr;
            return true;
        }
        SpellResult result = SpellResult::Refused;
        if (effect)
        {
            const auto* target = Current(aView, effect->target);
            result = m_port->Apply(*effect);
            if (result == SpellResult::Refused)
                ++m_counts.refused;
            else if (result != SpellResult::Missing)
                ++m_counts.applied;
            if (ProvokesFight(result, target))
                attacks.push_back(*effect);
        }
        else if (const auto* use = std::get_if<HealUse>(&aWork.event))
            m_port->Practice(*use);
        else if (const auto* cast = std::get_if<HandCast>(&aWork.event))
            result = m_port->Cast(*cast);
        else if (const auto* shot = std::get_if<SpellFlight>(&aWork.event))
            result = m_port->Launch(*shot);
        else if (const auto* flash = std::get_if<EffectBurst>(&aWork.event))
            result = m_port->Flash(*flash);
        return !RetriesMagic(result);
    });
    return attacks;
}
} // namespace Coop

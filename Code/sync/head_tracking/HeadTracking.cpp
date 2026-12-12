#include <head_tracking/HeadTracking.h>
#include <head_tracking/rules/Looks.h>

namespace Coop
{
ActorLife TrackingCallbacks::Glance(std::span<const GlanceCandidate> aPlayers, ActorLife aHeld)
{
    return ChooseGlance(aPlayers, aHeld);
}

bool TrackingCallbacks::DropDefault(bool aPlayer, bool aDetected, bool aTalking, bool aGreeting, bool aPackage)
{
    return LoseDefault(aPlayer, aDetected, aTalking, aGreeting, aPackage);
}

bool TrackingCallbacks::AskDetection(bool aCopy)
{
    return AskLookDetection(aCopy);
}

const Looks& HeadTracking::Capture(GameLoop, std::span<const ActorSource> aSources, uint64_t aNow, bool aPlaying)
{
    if (!m_port || !aPlaying || aNow < m_next)
        return m_observed;
    // Fold target changes into the existing actor census. Never send an aim angle every frame.
    m_next = aNow + 100;
    m_observed.clear();
    for (const auto& source : aSources)
    {
        const auto last = m_projected.find(source.body.actor);
        const auto held = last != m_projected.end() && last->second.body == source.body
                              ? last->second.gaze.target.value_or(ActorLife{})
                              : ActorLife{};
        const auto seen = m_port->Observe(source, held);
        if (!seen)
            continue;
        const auto body = source.body;
        if (seen->hidden && seen->slots[0] && seen->slots[0]->target)
            m_port->Drop(source, *seen->slots[0]->target);
        Gaze projected;
        if (ProjectGlance(*seen))
        {
            auto& previous = m_projected[body.actor];
            if (previous.body != body)
                previous = {body};
            if (seen->lostTarget || aNow >= previous.next)
            {
                previous.gaze = m_port->Pick(source, seen->firstPerson, held);
                previous.next = aNow + 1250;
            }
            projected = previous.gaze;
        }
        else
            m_projected.erase(body.actor);
        m_observed.emplace(body.actor, ActorLook{body, SelectLook(*seen, projected)});
    }
    std::erase_if(m_projected, [&](const auto& aRow) { return !m_observed.contains(aRow.first); });
    return m_observed;
}

void HeadTracking::Present(GameLoop, const std::shared_ptr<const CopyView>& aActors)
{
    if (!m_port || !aActors)
        return;
    if (m_previous != aActors)
    {
        m_previous = aActors;
        m_shown.clear();
        for (const auto& [id, row] : aActors->actors)
            if (ShowLook(row.record, *aActors))
                m_shown.emplace(id, ActorLook{row.record.actor.body, row.record.actor.state.gaze});
    }
    m_port->Publish(m_input, aActors->world, m_shown);
}

void HeadTracking::Shutdown(GameLoop)
{
    if (m_port)
        m_port->Clear(m_input);
    m_port = nullptr;
    m_previous.reset();
}
} // namespace Coop

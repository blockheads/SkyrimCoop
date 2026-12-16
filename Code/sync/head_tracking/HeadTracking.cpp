#include <head_tracking/HeadTracking.h>
#include <head_tracking/rules/Looks.h>

namespace Coop
{
ActorLife TrackingCallbacks::Glance(std::span<const GlanceCandidate> aPlayers, ActorLife aHeld)
{
    return ChooseGlance(aPlayers, aHeld);
}

bool TrackingCallbacks::AskDetection(bool aCopy)
{
    return AskLookDetection(aCopy);
}

bool TrackingCallbacks::CanLook(const HeadObservation& aSeen)
{
    return Coop::CanLook(aSeen);
}

AmbientStep TrackingCallbacks::Ambient(bool aCopy, bool aNpc)
{
    return DecideAmbient(aCopy, aNpc);
}

bool TrackingCallbacks::KeepAmbient(bool aPlayer)
{
    return Coop::KeepAmbient(aPlayer);
}

Gaze TrackingCallbacks::Shown(const ActorLook* apLook, ActorLife aBody)
{
    return ShownGaze(apLook, aBody);
}

const Looks& HeadTracking::Capture(GameLoop, std::span<const ActorSource> aSources, uint64_t aNow, bool aPlaying)
{
    if (!m_port || !CanSampleLooks(aPlaying, aNow, m_next))
        return m_observed;
    m_next = NextLookSample(aNow);
    m_observed.clear();
    for (const auto& source : aSources)
    {
        const auto body = source.body;
        const auto it = m_projected.find(body.actor);
        const auto* last = it != m_projected.end() ? &it->second : nullptr;
        const auto held = HeldGlance(last, body);
        const auto seen = m_port->Observe(source, held);
        if (!seen || !CanLook(*seen))
            continue;
        Gaze projected;
        switch (const auto step = DecideProjection(*seen, last, body, aNow))
        {
        case GlanceStep::Drop:
            m_projected.erase(body.actor);
            break;
        case GlanceStep::Hold:
            projected = last->gaze;
            break;
        case GlanceStep::AskNative:
        case GlanceStep::AskParty:
            projected = m_port->Pick(source, step, held);
            m_projected.insert_or_assign(body.actor, ProjectedLook{body, projected, NextGlance(aNow)});
            break;
        }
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

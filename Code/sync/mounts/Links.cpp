#include <algorithm>
#include <mounts/Mounts.h>
#include <mounts/rules/Dismount.h>
#include <mounts/rules/Passenger.h>

namespace Coop
{
void Mounts::Track(const SeatView& aView, ActionId aAction, const std::optional<Saddle>& aAttempt)
{
    // Detach can run inside quick seating. Either binding may survive the native interaction.
    for (const auto& binding : {aView.controller, aView.graph})
        if (binding && binding->link.action == aAction && binding->link != aView.link)
        {
            RideLink orphan{binding->link, aAction, binding};
            Release(orphan);
            if (aView.controller == aView.graph)
                break;
        }
    if (!aView.link)
        return;
    const auto& link = *aView.link;
    if (link.action != ActionId{} && link.action != aAction)
        return;
    auto& record = m_links[link.rider.actor];
    if (record.link != link)
    {
        Release(record);
        record = RideLink{link, aAction};
    }
    record.action = aAction;
    if (aView.controller && aView.controller->link == link)
        record.installed = aView.controller;
    else if (aView.graph && aView.graph->link == link)
        record.installed = aView.graph;

    if (aAttempt && aAttempt->link == link)
        record.lastAttempt = aAttempt;
    if (!record.lastAttempt || aView.pending)
        return;
    if (Installed(aView))
        record.lastAttempt.reset();
    else if (record.installed == record.lastAttempt)
        Release(record);
}

void Mounts::Release(RideLink& aRecord)
{
    if (!aRecord.installed)
        return;
    const auto seat = *aRecord.installed;
    aRecord.installed.reset();
    m_pPort->UnbindGraph(seat);
    m_pPort->ReleaseController(seat);
    if (m_pPort->Readers(seat))
        m_readers.push_back(seat);
}

bool Mounts::Blocked(ActorLife aBody) const
{
    return std::ranges::any_of(
        m_readers, [aBody](const Saddle& aSeat) { return aSeat.link.rider == aBody || aSeat.link.horse == aBody; });
}

void Mounts::CheckLanding()
{
    if (!m_landing)
        return;
    const auto rider = m_landing->rider;
    const auto seen = m_pPort->ObserveLanding(rider);
    m_landing = FollowLanding(*m_landing, seen.height, m_now);
    const auto step = DecideLanding(*m_landing, seen, m_now);
    if (step == LandingStep::Stand)
        m_pPort->ResetPassengerPose(rider);
    if (step != LandingStep::Wait)
        m_landing.reset();
}

void Mounts::Clean(std::span<const GraphTime> aPlayed)
{
    CheckLanding();
    std::erase_if(m_readers, [this](const Saddle& aSeat) { return !m_pPort->Readers(aSeat); });
    m_retained.clear();
    for (auto it = m_links.begin(); it != m_links.end();)
    {
        auto& record = it->second;
        const auto& link = record.link;
        const auto seen = m_pPort->Observe(link.world, link.rider, link.horse);
        // A queued 40358 may finish after our last observation, even on the frame of revocation.
        if (!record.installed && seen.controller && seen.controller->link == link)
            record.installed = seen.controller;
        if (!record.installed && seen.graph && seen.graph->link == link)
            record.installed = seen.graph;
        std::optional<ExitProgress> replay;
        if (seen.Exiting() && link.rider != m_local)
        {
            replay = ExitProgress{m_now};
            if (seen.nodes)
            {
                const auto graph = std::ranges::find(aPlayed, seen.nodes->rider, &GraphTime::actor);
                if (graph != aPlayed.end())
                    replay->tick = graph->tick;
            }
        }
        const auto plan = DecideCleanup(record, seen, Current(link.horse.actor), m_start, m_attempt, replay);
        record.exit = plan.exit;
        if (plan.releaseBindings)
            Release(record);
        const bool endPair = m_hosting && plan.endHorsePair;
        const bool ready = !Blocked(link.rider) && !Blocked(link.horse);
        const bool onFoot = record.phase == LinkPhase::OnFoot;
        if (endPair && ready)
            m_pPort->EndHorsePair(link);
        if (plan.step == LinkStep::LeaveSaddle && ready)
        {
            if (seen.link)
                m_pPort->LeaveSaddle(link);
            if (!seen.link || m_pPort->Observe(link.world, link.rider, link.horse).link != link)
            {
                if (StartsLanding(record, m_local) && seen.nodes)
                    m_landing = PassengerLanding{seen.nodes->rider, m_now};
                record.phase = LinkPhase::OnFoot;
            }
        }
        if (plan.step == LinkStep::Stop && record.phase != LinkPhase::Ending && ready)
        {
            record.phase = LinkPhase::Ending;
            m_pPort->StopRiding(link);
        }
        const bool forget = (plan.step == LinkStep::Forget && (!endPair || ready)) ||
                            (record.phase == LinkPhase::Ending &&
                             m_pPort->Observe(link.world, link.rider, link.horse).link != link);
        // A rider can leave during the exit clip, on a forced stop, or in Skyrim before this frame.
        if (!onFoot && (record.phase == LinkPhase::OnFoot || forget) && DropsThroughHorse(record, m_local))
            m_pPort->LandRider(link);
        if (forget)
        {
            it = m_links.erase(it);
            continue;
        }
        if (plan.step != LinkStep::Keep)
        {
            m_retained.push_back(link.rider);
            m_retained.push_back(link.horse);
        }
        ++it;
    }
}

void Mounts::Shutdown(GameLoop, bool aReplaced)
{
    m_inputs->Close();
    if (!m_pPort)
        return;
    for (auto& [id, record] : m_links)
        Release(record);
    m_pPort->DrainReaders();
    if (!aReplaced)
    {
        // A passenger detach can clear the driver's slot. Check it before stopping any rider.
        if (m_hosting)
            for (const auto& [id, record] : m_links)
            {
                if (!record.driverCopy)
                    continue;
                const auto& link = record.link;
                const auto seen = m_pPort->Observe(link.world, link.rider, link.horse);
                if (CanEndHorsePair(record, seen, Current(link.horse.actor), m_start, true))
                    m_pPort->EndHorsePair(link);
            }
        for (const auto& link : m_pPort->Links(m_session.World()))
            m_pPort->StopRiding(link);
    }
    m_pPort->Retire(m_session.World());
    m_pPort = nullptr;
    m_links.clear();
    m_landing.reset();
    m_readers.clear();
}
} // namespace Coop

#include <core/Lookup.h>
#include <mounts/RideInputs.h>
#include <mounts/rules/Boarding.h>
#include <mounts/rules/LocalRide.h>

namespace Coop
{
std::optional<RidePress> RideInputs::Begin(WorldId aWorld, ActorLife aRider, ActorLife aHorse)
{
    const std::lock_guard guard(m_lock);
    if (!m_horses || m_world != aWorld)
        return {};
    const auto* horse = Find(*m_horses, aHorse.actor);
    if (!CanPressRide(m_desk, horse, aHorse, m_local, aRider))
        return {};
    m_desk.call = RidePress{aHorse, aRider, horse->ride, ++m_number};
    return m_desk.call;
}

void RideInputs::Started(WorldId aWorld, const RidePress& aPress, bool aStarted, std::optional<Interaction> aLink)
{
    const std::lock_guard guard(m_lock);
    if (m_world != aWorld || m_desk.call != aPress)
        return;
    m_desk.call.reset();
    if (!RideStarted(aWorld, aPress, aStarted, aLink))
        return;
    if (aLink && (aLink->world != aWorld || !MatchesStart(aPress, *aLink)))
        aLink.reset();
    ++m_posted;
    m_desk.starting = true;
    m_driving = aPress.horse;
    m_events.Post(RideStart{aPress, aLink});
}

bool RideInputs::Board(WorldId aWorld, ActorLife aHorse, ActorLife aDriver, bool aActivate)
{
    const std::lock_guard guard(m_lock);
    if (!m_horses || m_world != aWorld)
        return false;
    const auto* horse = Find(*m_horses, aHorse.actor);
    if (!CanPressSeat(m_desk, horse, aHorse, aDriver, m_player, m_local))
        return false;
    if (aActivate)
    {
        m_desk.waiting = true;
        ++m_posted;
        m_events.Post(RidePress{aHorse, m_local, horse->ride, ++m_number});
    }
    return true;
}

void RideInputs::Detached(const Detach& aEnd)
{
    const std::lock_guard guard(m_lock);
    if (m_world != aEnd.link.world || m_local != aEnd.link.rider)
        return;
    if (m_desk.occupied == aEnd.link)
    {
        m_desk.occupied.reset();
        m_driving.reset();
    }
    ++m_posted;
    m_events.Post(aEnd);
}

std::optional<ActorLife> RideInputs::Driving(WorldId aWorld) const
{
    const std::lock_guard guard(m_lock);
    if (m_world != aWorld)
        return {};
    return m_desk.call ? m_desk.call->horse : m_driving;
}

bool RideInputs::ReserveSeat()
{
    const std::lock_guard guard(m_lock);
    if (!CanReserveSeat(m_desk))
        return false;
    m_desk.reserved = true;
    return true;
}

void RideInputs::Close()
{
    const std::lock_guard guard(m_lock);
    m_horses.reset();
    m_world = {};
    m_desk.call.reset();
    m_driving.reset();
}
} // namespace Coop

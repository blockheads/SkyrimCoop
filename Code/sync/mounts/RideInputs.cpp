#include <core/Lookup.h>
#include <mounts/RideInputs.h>
#include <mounts/rules/Boarding.h>

namespace Coop
{
std::optional<RidePress> RideInputs::Begin(WorldId aWorld, ActorLife aRider, ActorLife aHorse)
{
    const std::lock_guard guard(m_lock);
    if (!m_horses || m_world != aWorld || m_call || m_blocked || m_occupied)
        return {};
    const auto* horse = Find(*m_horses, aHorse.actor);
    if (!horse || !CanBeginRide(horse, aHorse, m_local, aRider))
        return {};
    m_call = RidePress{aHorse, aRider, horse->ride, ++m_number};
    return m_call;
}

void RideInputs::Started(WorldId aWorld, const RidePress& aPress, bool aStarted, std::optional<Interaction> aLink)
{
    const std::lock_guard guard(m_lock);
    if (m_world != aWorld || m_call != aPress)
        return;
    m_call.reset();
    if (!RideStarted(aWorld, aPress, aStarted, aLink))
        return;
    if (aLink && (aLink->world != aWorld || !MatchesStart(aPress, *aLink)))
        aLink.reset();
    ++m_posted;
    m_blocked = true;
    m_driving = aPress.horse;
    m_events.Post(RideStart{aPress, aLink});
}

bool RideInputs::Board(WorldId aWorld, ActorLife aHorse, ActorLife aDriver, bool aActivate)
{
    const std::lock_guard guard(m_lock);
    if (!m_horses || m_world != aWorld || m_call || m_blocked || m_occupied || m_waiting)
        return false;
    const auto* horse = Find(*m_horses, aHorse.actor);
    if (!horse || !CanBoardRide(horse, aHorse, aDriver, m_player, m_local))
        return false;
    if (aActivate)
    {
        m_waiting = true;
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
    if (m_occupied == aEnd.link)
    {
        m_occupied.reset();
        m_driving.reset();
    }
    ++m_posted;
    m_events.Post(aEnd);
}

std::optional<ActorLife> RideInputs::Driving() const
{
    const std::lock_guard guard(m_lock);
    return m_call ? m_call->horse : m_driving;
}

bool RideInputs::Driving(WorldId aWorld, ActorLife aHorse) const
{
    const std::lock_guard guard(m_lock);
    return m_world == aWorld && (m_call ? m_call->horse == aHorse : m_driving == aHorse);
}

bool RideInputs::ReserveSeat()
{
    const std::lock_guard guard(m_lock);
    if (m_call || m_blocked)
        return false;
    m_blocked = true;
    return true;
}

void RideInputs::Close()
{
    const std::lock_guard guard(m_lock);
    m_horses.reset();
    m_world = {};
    m_call.reset();
    m_driving.reset();
}
} // namespace Coop

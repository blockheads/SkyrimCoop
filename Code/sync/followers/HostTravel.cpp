#include <algorithm>
#include <core/Lookup.h>
#include <followers/Followers.h>
#include <followers/rules/Orders.h>
#include <utility>

namespace Coop
{
void HostFollowers::Ride(ActorLife aDriver, ActorLife aHorse, bool aBegin)
{
    if (!m_port)
        return;
    if (aBegin)
    {
        m_rides.emplace_back(aDriver, aHorse);
        m_ridden[aHorse.actor] = aHorse;
    }
    else if (const auto* current = Find(m_ridden, aHorse.actor); current && *current == aHorse)
        m_ridden.erase(aHorse.actor);
}

void HostFollowers::Horses(const CompanionScene& aScene, std::span<const Leader> aParty)
{
    auto history = RememberHorses(std::move(m_horses), aScene, aParty, m_host, m_rides);
    m_horses = std::move(history.horses);
    m_changed |= history.changed;
    m_rides.clear();
    if (!m_departure)
        return;
    m_trip = {m_departure->trip};
    for (const auto& [form, ref] : CompanionsOnTrip(*m_departure, aScene, aParty, m_horses, m_members))
        m_trip.members[form].ref = ref;
    if (m_departure->alreadyThere)
        Landed(m_departure->trip, m_departure->target);
    m_departure.reset();
}

void HostFollowers::Departing(const TravelSignal& aSignal)
{
    if (m_port && PartyDeparture(aSignal))
        m_departure = aSignal;
}

void HostFollowers::Landed(ActionId aTrip, const Destination& aPlace)
{
    if (aTrip == ActionId{} || m_trip.id != aTrip)
        return;
    m_trip.landed = aPlace;
    uint32_t slot{};
    for (auto& [form, member] : m_trip.members)
        member.spot = CompanionSpot(aPlace, slot++);
}

void HostFollowers::Travel(const CompanionScene& aScene, uint64_t aNow)
{
    if (!m_trip.landed)
        return;
    m_trip.until = BringUntil(m_trip.until, aNow);
    std::erase_if(m_trip.members, [&](const auto& aRow) {
        const auto* actor = Find(aScene.actors, aRow.first);
        const auto* ridden = actor ? Find(m_ridden, actor->body.actor) : nullptr;
        const auto& member = aRow.second;
        switch (DecideBring(member.ref, actor, ridden, *m_trip.landed))
        {
        case BringStep::Wait: return false;
        case BringStep::Replaced:
            m_port->Missed(m_trip.id, member.ref, true);
            return true;
        case BringStep::Skip: return true;
        case BringStep::Move: return m_port->Bring(member.ref, member.spot);
        }
        return false;
    });
    if (!FinishBringing(!m_trip.members.empty(), m_trip.until, aNow))
        return;
    for (const auto& [form, member] : m_trip.members)
        m_port->Missed(m_trip.id, member.ref, false);
    m_trip = {};
}
} // namespace Coop

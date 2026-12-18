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

void HostFollowers::HoldHorses()
{
    std::map<uint32_t, CompanionRef> wanted;
    for (const auto& [player, horse] : m_horses)
        if (horse.handle)
            wanted[horse.form] = horse;
    for (const auto& [form, horse] : m_held)
        if (const auto* next = Find(wanted, form); !next || *next != horse)
            m_port->Hold(horse, false);
    for (const auto& [form, horse] : wanted)
        if (const auto* last = Find(m_held, form); !last || *last != horse)
            m_port->Hold(horse, true);
    m_held = std::move(wanted);
}

void HostFollowers::Horses(const CompanionScene& aScene, std::span<const Leader> aParty)
{
    const auto remember = [&](CharacterId aPlayer, const Companion& aHorse) {
        if (!aHorse.mount || !aHorse.owned || aHorse.dead || aHorse.commanded)
            return;
        auto& old = m_horses[aPlayer];
        m_changed |= old.form != aHorse.ref.form || old.base != aHorse.ref.base;
        old = aHorse.ref;
    };
    // The native slot also covers a horse the host rode before opening the session.
    if (const auto* horse = Find(aScene.actors, aScene.lastHorse))
        for (const auto& player : aParty)
            if (player.player == m_host)
                remember(player.character, *horse);
    for (const auto& [driver, horse] : std::exchange(m_rides, {}))
    {
        const auto rider = std::ranges::find(aParty, driver, &Leader::body);
        if (rider != aParty.end() && rider->player != m_host)
            for (const auto& [form, actor] : aScene.actors)
                if (actor.body == horse)
                    remember(rider->character, actor);
    }
    for (auto it = m_horses.begin(); it != m_horses.end();)
    {
        auto& ref = it->second;
        if (const auto* actor = Find(aScene.actors, ref.form))
        {
            if (actor->dead || !actor->mount || !actor->owned || ref.base != actor->ref.base ||
                (ref.handle && ref.handle != actor->ref.handle))
            {
                it = m_horses.erase(it);
                m_changed = true;
                continue;
            }
            ref = actor->ref;
        }
        ++it;
    }
    HoldHorses();
    if (!m_departure)
        return;
    m_trip = {m_departure->trip};
    if (m_departure->fast)
        for (const auto& player : aParty)
            if (const auto* horse = Find(m_horses, player.character); horse && horse->handle)
                m_trip.members[horse->form].ref = *horse;
    for (const auto& [form, member] : m_members)
        if (const auto* actor = Find(aScene.actors, form); actor && !actor->waiting && !actor->disabled)
            m_trip.members[form].ref = member.ref;
    if (m_departure->alreadyThere)
        Landed(m_departure->trip, m_departure->target);
    m_departure.reset();
}

void HostFollowers::Departing(const TravelSignal& aSignal)
{
    if (!aSignal.personal && m_port)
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
    if (!m_trip.until)
        m_trip.until = aNow + 5000;
    std::erase_if(m_trip.members, [&](const auto& aRow) {
        const auto* actor = Find(aScene.actors, aRow.first);
        if (!actor)
            return false;
        // The driver's existing travel path owns a ridden mount, even between native link updates.
        const auto& member = aRow.second;
        if (actor->ref != member.ref)
        {
            m_port->Missed(m_trip.id, member.ref, true);
            return true;
        }
        const auto* ridden = Find(m_ridden, actor->body.actor);
        if ((ridden && *ridden == actor->body) || !BringAlong(*actor, actor->mount, *m_trip.landed))
            return true;
        return m_port->Bring(actor->ref, member.spot);
    });
    if (!m_trip.members.empty() && aNow < m_trip.until)
        return;
    for (const auto& [form, member] : m_trip.members)
        m_port->Missed(m_trip.id, member.ref, false);
    m_trip = {};
}
} // namespace Coop

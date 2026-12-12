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
    else
        m_ridden.erase(aHorse.actor);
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
    if (!m_departure)
        return;
    m_trip = {m_departure->trip};
    if (m_departure->alreadyThere)
        m_trip.landed = m_departure->target;
    if (m_departure->fast)
        for (const auto& player : aParty)
            if (const auto* horse = Find(m_horses, player.character); horse && horse->handle)
                m_trip.members[horse->form] = *horse;
    for (const auto& [form, member] : m_members)
        if (const auto* actor = Find(aScene.actors, form); actor && !actor->waiting && !actor->disabled)
            m_trip.members[form] = member.ref;
    m_departure.reset();
}

void HostFollowers::Departing(const TravelSignal& aSignal)
{
    if (!aSignal.personal && m_port)
        m_departure = aSignal;
}

void HostFollowers::Landed(ActionId aTrip, const Destination& aPlace)
{
    if (aTrip != ActionId{} && m_trip.id == aTrip)
        m_trip.landed = aPlace;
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
        if (actor->ref != aRow.second || m_ridden.contains(actor->body.actor) ||
            !BringAlong(*actor, actor->mount, *m_trip.landed))
            return true;
        return m_port->Bring(actor->ref, *m_trip.landed);
    });
    if (m_trip.members.empty() || aNow >= m_trip.until)
        m_trip = {};
}
} // namespace Coop

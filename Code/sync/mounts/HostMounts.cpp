#include <Messages/RideMessages.h>
#include <core/Lookup.h>
#include <mounts/HostMounts.h>
#include <mounts/rules/Boarding.h>
#include <mounts/rules/Dismount.h>

namespace Coop
{
const Horse* HostMounts::FindHorse(SubjectId aId) const
{
    return Find(m_horses, aId);
}

ActionId HostMounts::RideFor(ActorLife aRider) const
{
    const auto claim = m_uses.Use(aRider);
    if (!claim)
        return {};
    if (claim->role == Role::Driving)
        return claim->action;
    // The passenger holds a boarding action distinct from the shared ride.
    if (claim->role == Role::Passenger)
        for (const auto& [id, horse] : m_horses)
            if (const auto* ride = std::get_if<Driven>(&horse.state))
                for (const auto& [player, seat] : ride->passengers)
                    if (seat.body == aRider && seat.boarding == claim->action)
                        return horse.ride;
    return {};
}

void HostMounts::WriteSnapshot(PlayerId aPlayer)
{
    for (const auto& [id, horse] : m_horses)
        m_out.SendTo(aPlayer, MessageFrom<NotifyHorse>(horse));
}

void HostMounts::Publish(const Horse& aHorse)
{
    m_out.Broadcast(MessageFrom<NotifyHorse>(aHorse));
}

void HostMounts::Refuse(PlayerId aPlayer, const RidePress& aPress, RideReason aReason)
{
    m_out.SendTo(aPlayer, MessageFrom<NotifyRideRefused>({aPress, aReason}));
}

bool HostMounts::Report(PlayerId aSender, const HorseReport& aReport, const ActorFacts& aMount, const ActorFacts& aNpc,
                        bool aNpcRetired)
{
    auto npc = aNpc;
    if (aReport.npc)
        npc.use = m_uses.Use(*aReport.npc);
    const auto update =
        DecideHorseReport(m_host, aSender, FindHorse(aMount.body.actor), aReport, aMount, npc, aNpcRetired);
    if (update.step != HorseStep::Replace)
        return update.step == HorseStep::Keep;

    auto& horse = m_horses[aMount.body.actor];
    if (const auto* old = std::get_if<NpcRide>(&horse.state))
    {
        m_uses.Release(old->rider, horse.ride);
        m_uses.Release(horse.body, horse.ride);
    }
    horse = {aMount.body, m_out.NewAction()};
    if (update.rider)
    {
        auto mount = aMount;
        mount.use = m_uses.Use(mount.body);
        if (!m_uses.Start(mount, Role::Ridden, *update.rider, Role::Driving, horse.ride))
            return false;
        horse.state = NpcRide{update.rider->body};
    }
    Publish(horse);
    return true;
}

void HostMounts::Cancel(PlayerId aPlayer)
{
    const auto offer = m_offers.extract(aPlayer);
    if (offer.empty())
        return;
    const auto& seat = offer.mapped();
    m_uses.Release(seat.rider, seat.id);
    Refuse(aPlayer, {seat.horse, seat.rider, seat.ride, seat.press}, RideReason::Cancelled);
}

void HostMounts::Press(PlayerId aSender, const RidePress& aPress, const ActorFacts& aMount, ActorFacts aRider)
{
    auto& last = m_last[aSender];
    if (aPress.number <= last)
        return;
    last = aPress.number;
    auto* horse = Find(m_horses, aPress.horse.actor);
    const auto decision = DecideBoard(horse, aMount, aRider, aSender, aPress, Find(m_offers, aSender));
    if (!horse || decision == Board::Refuse)
        return Refuse(aSender, aPress,
                      horse && horse->ride != aPress.rideSeen ? RideReason::Changed : RideReason::Unavailable);

    const auto id = m_out.NewAction();
    if (decision == Board::Join)
    {
        if (!m_uses.Hold(aRider.body, {Role::Boarding, id}))
            return Refuse(aSender, aPress, RideReason::Unavailable);
        const Boarding offer{id, horse->ride, horse->body, aRider.body, aSender, aPress.number};
        m_offers.emplace(aSender, offer);
        return m_out.SendTo(aSender, MessageFrom<NotifySeatOffer>(offer));
    }
    if (decision == Board::ReplaceOfferAndDrive)
    {
        Cancel(aSender);
        aRider.use.reset();
    }
    if (!m_uses.Start(aMount, Role::Ridden, aRider, Role::Driving, id))
        return Refuse(aSender, aPress, RideReason::Unavailable);
    horse->ride = id;
    horse->state = Starting{{aSender, aRider.body, aPress.number}};
    Publish(*horse);
}

std::optional<DriveChange> HostMounts::Result(PlayerId aSender, const BoardingResult& aResult, const ActorFacts& aRider)
{
    auto* horse = Find(m_horses, aResult.horse.actor);
    if (!horse)
        return {};
    if (const auto* offer = Find(m_offers, aSender))
    {
        const auto decision = ResolveBoarding(aSender, *offer, *horse, aRider, aResult);
        if (decision == Resolution::Cancel)
            Cancel(aSender);
        if (decision == Resolution::Confirm)
        {
            m_uses.Release(aRider.body, aResult.id);
            if (!m_uses.Hold(aRider.body, {Role::Passenger, aResult.id}))
                return {};
            auto& ride = std::get<Driven>(horse->state);
            ride.passengers.emplace(aSender, Passenger{aRider.body, aResult.id, aResult.seatTick});
            m_offers.erase(aSender);
            Publish(*horse);
        }
        return {};
    }
    const auto decision = ResolveStart(aSender, *horse, aRider, aResult);
    if (decision == Resolution::Cancel)
        return Clear(*horse);
    if (decision != Resolution::Confirm)
        return {};
    horse->state = Driven{std::get<Starting>(horse->state).driver, aResult.seatTick};
    Publish(*horse);
    return DriveChange{horse->body, aRider.body, true};
}

std::optional<DriveChange> HostMounts::Clear(Horse& aHorse, bool aRemoved)
{
    std::optional<DriveChange> loss;
    if (const auto* start = std::get_if<Starting>(&aHorse.state))
        m_uses.Release(start->driver.body, aHorse.ride);
    if (const auto* ride = std::get_if<Driven>(&aHorse.state))
    {
        loss = DriveChange{aHorse.body, ride->driver.body, false};
        m_uses.Release(ride->driver.body, aHorse.ride);
        for (const auto& [player, seat] : ride->passengers)
            m_uses.Release(seat.body, seat.boarding);
    }
    if (const auto* npc = std::get_if<NpcRide>(&aHorse.state))
        m_uses.Release(npc->rider, aHorse.ride);
    m_uses.Release(aHorse.body, aHorse.ride);
    for (auto it = m_offers.begin(); it != m_offers.end();)
    {
        const auto& [player, offer] = *it++;
        if (offer.ride == aHorse.ride)
            Cancel(player);
    }
    aHorse = {aHorse.body, aRemoved ? ActionId{} : m_out.NewAction()};
    Publish(aHorse);
    return loss;
}

std::optional<DriveChange> HostMounts::End(PlayerId aSender, const RideEnd& aEnd)
{
    auto* horse = Find(m_horses, aEnd.horse.actor);
    if (!horse)
        return {};
    switch (DecideRideEnd(aSender, *horse, aEnd))
    {
    case RideExit::EndRide: {
        auto loss = Clear(*horse);
        if (loss && aEnd.last && aEnd.last->body == aEnd.horse)
            loss->last = aEnd.last;
        return loss;
    }
    case RideExit::RemovePassenger:
        m_uses.Release(aEnd.rider, aEnd.action);
        std::get<Driven>(horse->state).passengers.erase(aSender);
        Publish(*horse);
        break;
    case RideExit::Ignore:
        break;
    }
    return {};
}

std::optional<DriveChange> HostMounts::Gone(ActorLife aBody)
{
    for (const auto& [player, offer] : m_offers)
        if (offer.rider == aBody)
        {
            Cancel(player);
            return {};
        }
    for (auto& [id, horse] : m_horses)
    {
        if (horse.body == aBody)
        {
            auto change = Clear(horse, true);
            m_horses.erase(id);
            return change;
        }
        if (const auto* npc = std::get_if<NpcRide>(&horse.state); npc && npc->rider == aBody)
            return Clear(horse);
        if (const auto* start = std::get_if<Starting>(&horse.state); start && start->driver.body == aBody)
            return Clear(horse);
        if (const auto* ride = std::get_if<Driven>(&horse.state))
        {
            if (ride->driver.body == aBody)
                return Clear(horse);
            for (const auto& [player, seat] : ride->passengers)
                if (seat.body == aBody)
                    return End(player, {horse.body, aBody, seat.boarding});
        }
    }
    return {};
}
} // namespace Coop

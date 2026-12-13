#include <algorithm>
#include <core/Lookup.h>
#include <mounts/Mounts.h>
#include <mounts/rules/Boarding.h>
#include <mounts/rules/Dismount.h>
#include <mounts/rules/Passenger.h>

namespace Coop
{
void Mounts::FinishStart()
{
    if (!m_start)
        return;
    auto& start = *m_start;
    const auto& press = start.press;
    const auto seen = m_pPort->Observe(m_session.World(), press.rider, press.horse);
    if (seen.link && MatchesStart(press, *seen.link) && (!start.link || start.link == seen.link))
    {
        start.link = seen.link;
        Track(seen, start.grant);
    }
    if (start.phase == DriverPhase::Refused || start.phase == DriverPhase::EndingPair)
    {
        if (seen.steering && seen.link && start.link == seen.link)
            m_pPort->SetSteering(*seen.link, false);
        switch (DecideRefusedRide(press, start.link, seen, start.phase == DriverPhase::EndingPair))
        {
        case RefusedStep::EndPair:
            start.phase = DriverPhase::EndingPair;
            if (seen.link)
                m_pPort->EndPair(*seen.link);
            return;
        case RefusedStep::Wait:
            return;
        case RefusedStep::Stop:
        case RefusedStep::Done:
            // Clean owns the matching link and its readers.
            m_start.reset();
            return;
        }
    }
    if (const auto outcome = ResolveDriver(start, seen))
    {
        m_result = BoardingResult{press.horse, press.rider, start.grant, *outcome, seen.tick};
        start.phase = *outcome == SeatOutcome::Seated ? DriverPhase::Reported : DriverPhase::Refused;
    }
}

void Mounts::TryOffer()
{
    if (!m_attempt)
        return;
    auto& attempt = *m_attempt;
    const auto& offer = attempt.offer;
    auto seen = m_pPort->Observe(m_session.World(), offer.rider, offer.horse);
    if (attempt.phase == OfferPhase::Waiting && !attempt.cancelled)
    {
        const auto* horse = Current(offer.horse.actor);
        if (!horse || OfferExpired(attempt, m_now) ||
            !CanUseOffer(offer, m_waiting ? &*m_waiting : nullptr, horse, m_local, seen))
            attempt.cancelled = true;
        else
        {
            if (!seen.nodes || !ReadyToBoard(m_session.World(), offer.rider, *horse, seen) || Blocked(offer.rider) ||
                Blocked(offer.horse) || !m_inputs->ReserveSeat())
            {
                if (!attempt.waitingSince)
                    attempt.waitingSince = m_now;
                return;
            }
            attempt.phase = OfferPhase::Installing;
            m_pPort->PutOnMount(*seen.nodes, offer);
            seen = m_pPort->Observe(m_session.World(), offer.rider, offer.horse);
        }
    }
    if (attempt.phase != OfferPhase::Waiting)
    {
        Track(seen, offer.id);
        if (seen.link && seen.link->action == offer.id && seen.steering)
            m_pPort->SetSteering(*seen.link, false);
    }
    if (seen.pending && attempt.phase != OfferPhase::Waiting)
        return;
    if (attempt.phase != OfferPhase::Reported)
    {
        const auto outcome =
            attempt.cancelled ? SeatOutcome::Refused : ResolveSeat(offer, seen).value_or(SeatOutcome::Refused);
        m_result = BoardingResult{offer.horse, offer.rider, offer.id, outcome, seen.tick};
        attempt.phase = OfferPhase::Reported;
        attempt.cancelled = outcome == SeatOutcome::Refused;
    }
    if (attempt.cancelled)
    {
        m_attempt.reset();
        m_waiting.reset();
    }
}

void Mounts::Present(const Seat& aSeat, std::span<const GraphTime> aPlayed)
{
    if ((m_start && m_start->press.horse == aSeat.horse) || Blocked(aSeat.rider) || Blocked(aSeat.horse))
        return;
    const auto world = m_session.World();
    const auto seen = m_pPort->Observe(world, aSeat.rider, aSeat.horse);
    const auto reins = DecideReins(aSeat, m_local, seen);
    if (seen.link && reins.restore)
        m_pPort->RestoreSlot(*seen.link);
    if (seen.link && reins.steering)
        m_pPort->SetSteering(*seen.link, *reins.steering);
    if (!seen.nodes || !MatchesNodes(world, aSeat.rider, aSeat.horse, *seen.nodes))
        return;
    const bool local = aSeat.rider == m_local;
    if (!seen.link && local)
        return;
    std::optional<uint64_t> tick;
    if (local)
        tick = seen.tick;
    else if (const auto it = std::ranges::find(aPlayed, seen.nodes->rider, &GraphTime::actor); it != aPlayed.end())
        tick = it->tick;
    const auto* record = Find(m_links, aSeat.rider.actor);
    const auto* previous = record && record->lastAttempt ? &*record->lastAttempt : nullptr;
    std::optional<Saddle> attempt;
    switch (DecidePassengerSeat(aSeat, seen, tick, previous))
    {
    case SeatStep::Link:
        m_pPort->Link(*seen.nodes, aSeat.action);
        break;
    case SeatStep::Seat:
        if (!seen.link)
            return;
        attempt = Saddle{*seen.link, *seen.nodes};
        m_pPort->SeatOnMount(*attempt);
        break;
    case SeatStep::Wait:
    case SeatStep::Done:
        break;
    }
    const auto after = m_pPort->Observe(world, aSeat.rider, aSeat.horse);
    if (!after.link || after.link->action == aSeat.action ||
        (aSeat.driver == aSeat.rider && HoldsSlot(aSeat, *after.link)))
    {
        Track(after, aSeat.action, attempt);
        if (after.link && !local && aSeat.driverPress && aSeat.rider == aSeat.driver)
            if (auto* driver = Find(m_links, aSeat.rider.actor); driver && driver->link == after.link)
                driver->driverCopy = true;
    }
}

void Mounts::BetweenFrames(GameLoop, std::span<const GraphTime> aPlayed)
{
    if (!m_pPort)
        return;
    FinishStart();
    Clean(aPlayed);
    for (const auto& [id, horse] : m_horses)
        for (const auto& seat : Seats(horse))
            Present(seat, aPlayed);
    TryOffer();
    for (const auto& reader : m_readers)
    {
        m_retained.push_back(reader.link.rider);
        m_retained.push_back(reader.link.horse);
    }
    m_attached.clear();
    for (const auto& [id, record] : m_links)
        m_attached.push_back(record.link.rider);
    PublishInputs();
}
} // namespace Coop

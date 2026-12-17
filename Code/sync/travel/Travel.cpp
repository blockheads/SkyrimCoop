#include <Messages/CopyMessages.h>
#include <Messages/TravelMessages.h>
#include <travel/Travel.h>
#include <travel/rules/Leash.h>
#include <travel/rules/Travel.h>
#include <utility>

namespace Coop
{
void Travel::Gather()
{
    if (m_session.AcceptingInput())
        m_gather = true;
}

void Travel::Leash(std::optional<bool> aEnabled)
{
    if (m_session.AcceptingInput())
        m_leash = !aEnabled ? TravelEvent::ToggleLeash : (*aEnabled ? TravelEvent::LeashOn : TravelEvent::LeashOff);
}

int Travel::LeashSeconds() const
{
    return m_warned ? Countdown(*m_warned, m_now) : 0;
}

void Travel::Send(TravelEvent aEvent, uint64_t aNumber, ActionId aTrip, const Destination& aPlace)
{
    m_session.Send(MessageFrom<PartyTravelRequest>({m_player, aEvent, aNumber, aTrip, aPlace}));
}

std::optional<TravelSignal> Travel::TakeDeparture(GameLoop)
{
    if (!m_move && !m_departure && !m_number && !m_completed && !m_scripted.empty())
    {
        m_move = m_scripted.front();
        m_scripted.pop_front();
        if (m_move->story)
            Signal(m_move->journey, false);
    }
    return std::exchange(m_departure, {});
}

void Travel::OnNotice(GameLoop, const NotifyMessage& aNotice, uint64_t aNow)
{
    // Close the old life here, before any later party orders in this same reliable batch.
    if (const auto* player = MessageAs<NotifyPlayerLife>(aNotice))
        Life(*player);
    if (const auto* trip = MessageAs<NotifyPartyTravel>(aNotice))
        Order(*trip);
    if (const auto* warning = MessageAs<NotifyLeash>(aNotice))
    {
        if (warning->State == NotifyLeash::Kind::kOut)
            m_warned = aNow;
        else
            m_warned.reset();
    }
}

void Travel::CancelFollow()
{
    if (m_move && m_move->issued)
        m_gate->Release(m_move->issued, TravelGate::Step::Cancel);
    m_move.reset();
}

void Travel::Order(const Journey& aTrip)
{
    using Step = TravelGate::Step;
    auto* current = m_move ? &*m_move : nullptr;
    if (aTrip.order == TravelOrder::Settle)
        for (auto& pending : m_scripted)
            if (pending.journey.trip == aTrip.trip)
                current = &pending;
    const auto step = DecideOrder(aTrip, m_session.Local(), m_latest, current);
    const bool ours = aTrip.leader == m_session.Local() && m_number && aTrip.number == m_number;
    switch (step)
    {
    case OrderStep::Ignore:
        return;
    case OrderStep::Cancel:
        m_departure.reset();
        return CancelFollow();
    case OrderStep::Check:
        m_check = aTrip;
        return;
    case OrderStep::Refuse:
    case OrderStep::Release:
        if (ours)
            m_gate->Release(std::exchange(m_number, 0), step == OrderStep::Release ? Step::Run : Step::Cancel);
        if (m_check && m_check->trip == aTrip.trip)
            m_check.reset();
        return;
    case OrderStep::Settle:
        if (current)
        {
            current->journey = aTrip;
            current->retry = 0;
        }
        return;
    case OrderStep::Deed:
        // A deed queued during a map vote cannot supersede that vote's earlier action id.
        if (aTrip.trip > m_lastDeed)
        {
            m_lastDeed = aTrip.trip;
            m_scripted.push_back({aTrip});
        }
        return;
    case OrderStep::Lead:
    case OrderStep::Follow:
        break;
    }
    m_latest = aTrip.trip;
    // A settled vision and its return are two moves. Competing doors still supersede one another.
    const bool story = aTrip.order == TravelOrder::Story;
    if (story && step == OrderStep::Follow &&
        (!m_scripted.empty() || (m_move && !AwaitingLeader(m_move->journey.order))))
    {
        m_scripted.push_back({.journey = aTrip, .story = true});
        return;
    }
    if (!story && !m_scripted.empty())
        std::erase_if(m_scripted, [](const Landing& move) { return move.story; });
    CancelFollow();
    m_warned.reset();
    Signal(aTrip, step == OrderStep::Lead);
    if (step == OrderStep::Follow)
        m_move = Landing{.journey = aTrip, .story = story};
    else if (ours)
        m_gate->Release(std::exchange(m_number, 0), Step::Run, aTrip.trip);
}

void Travel::Signal(const Journey& aTrip, bool aLeader)
{
    m_departure = TravelSignal{aTrip.trip,
                               aTrip.target,
                               aTrip.fast,
                               aLeader,
                               GridCell(aTrip.target.place).value_or(TravelCell{}),
                               aTrip.order == TravelOrder::Recall,
                               aLeader && aTrip.order == TravelOrder::Settle};
}

void Travel::Depart(const TravelGate::Pending& aQueue)
{
    // Resolve a map marker only on the serial frame. 53102 can leave both destination pointers null.
    m_number = 0;
    if (m_move)
        m_move->issued = 0; // The engine slot has been replaced.
    const auto& move = aQueue.move;
    const auto target = move.marker ? m_port->Marker(move.marker) : std::optional{move.target};
    if (!target || !ValidDestination(*target))
    {
        // Do not swallow a script's native completion callback for an unsupported destination.
        m_gate->Release(aQueue.number, move.marker ? TravelGate::Step::Cancel : TravelGate::Step::Run);
        if (move.marker)
            m_session.Send(MessageFrom<PartyTravelRequest>(
                {m_player, TravelEvent::Denied, aQueue.number, {}, {}, TravelBlock::Busy}));
        return;
    }
    m_number = aQueue.number;
    const auto event = aQueue.story  ? TravelEvent::Story
                       : move.marker ? TravelEvent::Fast
                       : move.door   ? TravelEvent::Door
                                     : TravelEvent::Depart;
    Send(event, m_number, {}, *target);
}

void Travel::Complete(const TravelGate::Pass& aPass, const Destination& aHere)
{
    if (aPass.following)
    {
        if (!m_move || m_move->issued != aPass.number || m_move->journey.trip != aPass.trip)
            return;
        m_move->issued = 0;
        m_move->arrived = aHere;
        return;
    }
    if (aPass.forced)
    {
        CancelFollow();
        Send(TravelEvent::Forced, aPass.number, {}, aHere);
        return;
    }
    if (aPass.trip == ActionId{})
        return Send(TravelEvent::Here, aPass.number, {}, aHere);
    m_session.Send(MessageFrom<PartyTravelRequest>(
        {m_player, TravelEvent::Arrived, aPass.number, aPass.trip, aHere, TravelBlock::None, aPass.hours}));
}

void Travel::Follow(Landing& aMove, uint64_t aNow)
{
    const auto& trip = aMove.journey;
    // Wait for the completion signal. Never issue MoveTo twice while Skyrim owns this move.
    const bool waiting = aMove.issued || (aMove.arrived && AwaitingLeader(trip.order));
    auto here = waiting ? std::nullopt : m_port->Here();
    switch (DecideLanding(aMove, here, aNow, here && m_port->Riding()))
    {
    case LandingStep::Wait:
        return;
    case LandingStep::Follow:
        ++aMove.attempts;
        if (const auto attempt = m_port->Follow(trip.target, GridCell(trip.target.place).value_or(TravelCell{}));
            attempt.queued)
        {
            if (trip.order == TravelOrder::Deed)
            {
                // This player's own MoveTo enters 40438 like a local script. Its landing can lead a trip.
                static_cast<void>(m_gate->Before(*attempt.queued));
                m_move.reset();
                return;
            }
            aMove.retry = aMove.attempts > 1 ? aNow + 5000 : 0;
            aMove.issued = m_gate->Following(*attempt.queued, trip.trip);
        }
        else if (attempt.unavailable &&
                 (trip.order == TravelOrder::Deed || (aMove.story && trip.order == TravelOrder::Settle)))
        {
            m_port->MissingDestination(trip.target);
            Send(TravelEvent::Unreachable, trip.number, trip.trip, {});
            m_move.reset();
        }
        else
        {
            // A superseded move clears its native slot next frame. Repeated failures can mean a missing cell.
            aMove.retry = aNow + (aMove.attempts == 1 ? 100 : 5000);
        }
        return;
    case LandingStep::Align:
        if (!m_port->Align(trip.target))
        {
            aMove.retry = aNow + 100;
            aMove.attempts = 0;
            return;
        }
        here = m_port->Here();
        if (!here)
            return;
        m_port->Arriving(*here);
        if (AwaitingLeader(trip.order))
        {
            aMove.arrived = *here;
            return;
        }
        break;
    case LandingStep::Done:
        break;
    }
    if (!here)
        return;
    Send(TravelEvent::Arrived, trip.number, trip.trip, *here);
    m_landed = trip;
    m_move.reset();
}

void Travel::Life(ActorLife aPlayer)
{
    if (aPlayer == m_player)
        return;
    if (m_player != ActorLife{})
    {
        m_gate->Retire();
        m_number = 0;
        m_move.reset();
        m_scripted.clear();
        m_completed.reset();
        m_check.reset();
        m_departure.reset();
        m_leash.reset();
        m_gather = false;
    }
    m_player = aPlayer;
    m_here = false;
}

void Travel::BetweenFrames(GameLoop, ActorLife aPlayer, uint64_t aNow)
{
    if (!m_port || !m_session.AcceptingInput())
        return;
    m_now = aNow;
    Life(aPlayer);
    const auto events = m_gate->Drain();
    if (events.arrived)
        m_completed = events.arrived;
    if (m_completed || !m_here || m_gather)
    {
        if (const auto here = m_port->Here())
        {
            if (m_completed)
            {
                m_port->Arriving(*here);
                Complete(*m_completed, *here);
                m_completed.reset();
            }
            else if (!m_here)
                Send(TravelEvent::Here, 0, {}, *here);
            m_here = true;
            if (m_gather && !m_number && !events.queued)
            {
                m_gather = false;
                Send(TravelEvent::Gather, m_gate->Next(), {}, *here);
            }
        }
    }
    if (m_check)
    {
        TravelRequest reply{m_player, TravelEvent::Checked, 0, m_check->trip};
        reply.block = CheckTravel(m_port->Conditions());
        m_session.Send(MessageFrom<PartyTravelRequest>(reply));
        m_check.reset();
    }
    if (events.queued)
        Depart(*events.queued);
    if (events.refused)
    {
        TravelRequest denied{m_player, TravelEvent::Denied, m_gate->Next()};
        denied.block = CheckTravel(m_port->Conditions());
        if (denied.block == TravelBlock::None)
            denied.block = TravelBlock::Busy;
        m_session.Send(MessageFrom<PartyTravelRequest>(denied));
    }
    if (m_leash)
    {
        Send(*m_leash, m_gate->Next(), {}, {});
        m_leash.reset();
    }
    // A slow loading screen cannot release a held door before the reliable host order.
    if (m_move && !m_number && !m_completed)
        Follow(*m_move, aNow);
}
} // namespace Coop

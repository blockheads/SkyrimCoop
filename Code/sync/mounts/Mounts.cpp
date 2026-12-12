#include <Messages/CopyMessages.h>
#include <Messages/RideMessages.h>
#include <core/Lookup.h>
#include <mounts/Mounts.h>
#include <mounts/rules/Boarding.h>
#include <mounts/rules/Dismount.h>
#include <mounts/rules/Passenger.h>

namespace Coop
{
void Mounts::Report(const HorseReport& aHorse)
{
    m_session.Send(MessageFrom<RequestHorseReport>(aHorse));
}

const Horse* Mounts::Current(SubjectId aHorse) const
{
    return Find(m_horses, aHorse);
}

bool Mounts::Press(ActorLife aHorse)
{
    const auto* horse = Current(aHorse.actor);
    if (!m_session.AcceptingInput() || !horse || horse->body != aHorse || !m_pPort || m_pressing || m_start ||
        (m_attempt && m_attempt->phase != OfferPhase::Waiting))
        return false;
    const auto before = m_pPort->Observe(m_session.World(), m_local, aHorse);
    if (before.link || before.mounted || before.transition || before.pending)
        return false;
    // A detach and the next activation may share an input frame. Order the old end before the new press.
    for (const auto& end : m_ends.Drain())
        OnDetach(end);
    const RidePress press{aHorse, m_local, horse->ride, ++m_number};
    if (std::holds_alternative<Free>(horse->state))
    {
        m_pressing = true;
        const bool started = m_pPort->Start(press);
        const auto after = m_pPort->Observe(m_session.World(), m_local, aHorse);
        m_pressing = false;
        const bool linked = after.link && MatchesStart(press, *after.link);
        if (!started && !linked)
            return false;
        m_waiting.reset();
        if (m_attempt)
        {
            const auto& offer = m_attempt->offer;
            m_session.Send(MessageFrom<RequestBoardingResult>({offer.horse, offer.rider, offer.id}));
            m_attempt.reset();
        }
        m_start = RideStart{press};
        if (linked)
        {
            m_start->link = after.link;
            Track(after, {});
        }
    }
    else if (const auto* ride = std::get_if<Driven>(&horse->state);
             ride && ride->driver.player != m_session.Local() && !m_waiting)
        m_waiting = press;
    else
        return false;
    m_session.Send(MessageFrom<RequestRide>(press));
    return true;
}

void Mounts::Detached(const Detach& aEnd)
{
    m_ends.Post(aEnd);
}

void Mounts::OnDetach(const Detach& aEnd)
{
    const auto& link = aEnd.link;
    if (link.world != m_session.World() || link.rider != m_local)
        return;
    auto* row = Find(m_links, link.rider.actor);
    if (row && (row->link != link || row->ending))
        return;
    if (m_start && MatchesStart(m_start->press, link) && (!m_start->link || m_start->link == link))
    {
        m_start->phase = DetachDriver(m_start->phase);
        if (m_result && m_result->id == m_start->grant)
            m_result->outcome = SeatOutcome::Refused;
    }
    if (m_attempt && m_attempt->offer.id == link.action)
        m_attempt->cancelled = true;
    if (!row)
    {
        // The between-frames pass may already have released both native bindings.
        if (const auto action = DetachedRide(Current(link.horse.actor), link))
            m_session.Send(MessageFrom<RequestRideEnd>({link.horse, link.rider, *action, aEnd.last}));
        return;
    }
    row->ending = true;
    if (m_result && m_result->id == row->action)
        m_result->outcome = SeatOutcome::Refused;
    else if (row->action != ActionId{})
        m_session.Send(MessageFrom<RequestRideEnd>({link.horse, link.rider, row->action, aEnd.last}));
}

void Mounts::Update(GameLoop)
{
    for (const auto& end : m_ends.Drain())
        OnDetach(end);
    if (m_result)
    {
        if (m_attempt && m_attempt->cancelled && m_attempt->offer.id == m_result->id)
            m_result->outcome = SeatOutcome::Refused;
        m_session.Send(MessageFrom<RequestBoardingResult>(*m_result));
        m_result.reset();
    }
}

void Mounts::OnOffer(const Boarding& aOffer)
{
    if (aOffer.player != m_session.Local())
        return;
    if (!m_waiting || m_waiting->number != aOffer.press || m_start)
    {
        m_session.Send(MessageFrom<RequestBoardingResult>({aOffer.horse, aOffer.rider, aOffer.id}));
        return;
    }
    m_attempt = SeatAttempt{aOffer};
}

void Mounts::OnHorse(const Horse& aHorse)
{
    if (aHorse.ride == ActionId{})
    {
        if (const auto* current = Current(aHorse.body.actor); current && current->body == aHorse.body)
            m_horses.erase(aHorse.body.actor);
    }
    else
        m_horses[aHorse.body.actor] = aHorse;
    if (m_start && m_start->press.horse == aHorse.body)
    {
        const auto* start = std::get_if<Starting>(&aHorse.state);
        const auto* ride = std::get_if<Driven>(&aHorse.state);
        const Driver local{m_session.Local(), m_local, m_start->press.number};
        if (start && start->driver == local)
            m_start->grant = aHorse.ride;
        else if (ride && ride->driver == local && aHorse.ride == m_start->grant)
            m_start.reset();
        else if (m_start->grant != ActionId{} || aHorse.ride != m_start->press.rideSeen)
            m_start->phase = RefuseDriver(m_start->phase);
    }
    if (m_attempt && m_attempt->offer.horse == aHorse.body)
    {
        const auto* driven = std::get_if<Driven>(&aHorse.state);
        const auto* passenger = driven ? Find(driven->passengers, m_session.Local()) : nullptr;
        if (passenger && passenger->boarding == m_attempt->offer.id)
        {
            m_waiting.reset();
            m_attempt.reset();
        }
        else if (!driven || aHorse.ride != m_attempt->offer.ride)
            m_attempt->cancelled = true;
    }
}

void Mounts::OnNotice(GameLoop, const NotifyMessage& aNotice)
{
    if (const auto* horse = MessageAs<NotifyHorse>(aNotice))
        return OnHorse(*horse);
    if (const auto* offer = MessageAs<NotifySeatOffer>(aNotice))
        return OnOffer(*offer);
    if (const auto* refused = MessageAs<NotifyRideRefused>(aNotice))
    {
        if (m_start && m_start->press == refused->press)
            m_start->phase = RefuseDriver(m_start->phase);
        if (m_waiting == refused->press)
        {
            m_waiting.reset();
            if (m_attempt)
                m_attempt->cancelled = true;
        }
    }
    if (const auto* body = MessageAs<NotifyRetireActor>(aNotice))
    {
        if (const auto* horse = Current(body->actor); horse && horse->body == *body)
            m_horses.erase(body->actor);
        if (m_start && (m_start->press.horse == *body || m_start->press.rider == *body))
            m_start->phase = RefuseDriver(m_start->phase);
        if (m_waiting && (m_waiting->horse == *body || m_waiting->rider == *body))
        {
            m_waiting.reset();
            if (m_attempt)
                m_attempt->cancelled = true;
        }
    }
    if (const auto* life = MessageAs<NotifyPlayerLife>(aNotice))
        m_local = *life;
}
} // namespace Coop

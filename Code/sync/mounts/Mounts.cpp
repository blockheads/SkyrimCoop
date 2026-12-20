#include <Messages/CopyMessages.h>
#include <Messages/RideMessages.h>
#include <algorithm>
#include <core/Lookup.h>
#include <mounts/Mounts.h>
#include <mounts/rules/Boarding.h>
#include <mounts/rules/Dismount.h>
#include <mounts/rules/Passenger.h>

namespace Coop
{
std::span<const ActorSource> Mounts::Sources(GameLoop, std::span<const ActorSource> aLocal)
{
    if (!m_pPort || m_horses.empty())
        return aLocal;
    m_sources.clear();
    const auto here = m_session.Local();
    if (m_hosting)
    {
        for (const auto& [id, horse] : m_horses)
        {
            const auto writer = HorseWriter(&horse, horse.body, here);
            if (writer == here)
                continue;
            if (m_sources.empty())
                m_sources.assign(aLocal.begin(), aLocal.end());
            const auto it = std::ranges::find(m_sources, horse.body, &ActorSource::body);
            if (it != m_sources.end())
                it->playback = writer;
        }
    }
    else if (const auto driving = Driving(); driving && HorseWriter(Current(driving->actor), *driving, {}) == here)
    {
        if (const auto source = m_pPort->Source(m_session.World(), *driving))
        {
            m_sources.assign(aLocal.begin(), aLocal.end());
            m_sources.push_back(*source);
        }
    }
    if (m_sources.empty())
        return aLocal;
    return m_sources;
}

void Mounts::Publish(GameLoop, std::span<const ActorSource> aSources, uint64_t aNow, bool aHosting)
{
    if (!m_pPort)
        return;
    m_hosting = aHosting;
    m_now = aNow;
    m_pPort->Publish(m_session.World(), aSources, aNow);
    if (!aHosting || !m_session.AcceptingInput())
        return;
    const auto survey = m_pPort->Horses();
    for (const auto& report : survey.horses)
        if (HorseChanged(Current(report.horse.actor), report))
            Report(report);
    if (survey.solo)
        Adopt(*survey.solo);
}

void Mounts::Adopt(const HorseReport& aHorse)
{
    const auto world = m_session.World();
    const auto seen = m_pPort->Observe(world, m_local, aHorse.horse);
    if (!seen.nodes || !CanAdoptRide(world, m_local, aHorse.horse, seen))
        return;
    // Discover the horse first. Its empty period supplies the same authority check as a new ride.
    if (HorseChanged(Current(aHorse.horse.actor), aHorse))
        return Report(aHorse);
    if (const auto press = m_inputs->Begin(world, m_local, aHorse.horse))
        m_inputs->Started(world, *press, false, m_pPort->Adopt(*seen.nodes, *press));
}

void Mounts::Report(const HorseReport& aHorse)
{
    m_session.Send(MessageFrom<RequestHorseReport>(aHorse));
}

const Horse* Mounts::Current(SubjectId aHorse) const
{
    return Find(m_horses, aHorse);
}

void Mounts::DrainInputs()
{
    // Keep a detach and a new start in callback order even when both arrive before this update.
    for (const auto& event : m_inputs->m_events.Drain())
    {
        ++m_processed;
        if (const auto* end = std::get_if<Detach>(&event))
            OnDetach(*end);
        else if (const auto* start = std::get_if<RideStart>(&event))
            OnStarted(*start);
        else
        {
            const auto& press = std::get<RidePress>(event);
            if (press.rider != m_local)
                continue;
            m_waiting = press;
            m_session.Send(MessageFrom<RequestRide>(press));
        }
    }
}

void Mounts::OnStarted(const RideStart& aStart)
{
    m_last.reset();
    m_waiting.reset();
    if (m_attempt)
    {
        const auto& offer = m_attempt->offer;
        m_session.Send(MessageFrom<RequestBoardingResult>({offer.horse, offer.rider, offer.id}));
        m_attempt.reset();
    }
    m_start = aStart;
    // Detach can arrive in this same batch, before the first frame can inspect the bindings.
    if (aStart.link)
        m_links.try_emplace(aStart.press.rider.actor, RideLink{*aStart.link});
    if (aStart.press.rider != m_local)
        m_start->phase = DriverPhase::Refused;
    else
        m_session.Send(MessageFrom<RequestRide>(aStart.press));
}

std::optional<ActorLife> Mounts::Driving() const
{
    // Even a refused rider needs the native pair until FinishStart can release it safely.
    // Only HorseWriter grants the right to send the horse's movement and graph.
    if (m_start && m_start->phase != DriverPhase::Detached)
        return m_start->press.horse;
    const auto* row = Find(m_links, m_local.actor);
    if (!row || row->phase != LinkPhase::Linked || row->link.rider != m_local || !row->link.press ||
        row->link.action != ActionId{})
        return {};
    if (DetachedRide(Current(row->link.horse.actor), row->link))
        return row->link.horse;
    return {};
}

bool Mounts::RidingAlong() const
{
    const auto* row = Find(m_links, m_local.actor);
    // A local passenger's link carries the accepted boarding action. A driver has only a press.
    return row && row->phase == LinkPhase::Linked && row->link.rider == m_local && row->installed &&
           row->link.action != ActionId{};
}

void Mounts::FinalSample(GameLoop, const ActorSample& aSample)
{
    if (Driving() == aSample.body)
        m_last = aSample;
}

void Mounts::PublishInputs()
{
    const auto driving = Driving();
    auto& inputs = *m_inputs;
    const std::lock_guard guard(inputs.m_lock);
    inputs.m_world = m_session.World();
    inputs.m_player = m_session.Local();
    inputs.m_local = m_local;
    if (m_changed)
    {
        inputs.m_horses = std::make_shared<const RideInputs::Horses>(m_horses);
        m_changed = false;
    }
    // Never overwrite a new callback's reservation with last update's flags.
    if (inputs.m_posted == m_processed)
    {
        const auto* record = Find(m_links, m_local.actor);
        inputs.m_occupied.reset();
        if (record && record->phase == LinkPhase::Linked && record->link.rider == m_local)
            inputs.m_occupied = record->link;
        inputs.m_blocked = !m_session.AcceptingInput() || m_start ||
                           (m_attempt && m_attempt->phase != OfferPhase::Waiting);
        inputs.m_waiting = m_waiting.has_value();
        inputs.m_driving = driving;
    }
}

void Mounts::OnDetach(const Detach& aEnd)
{
    const auto& link = aEnd.link;
    if (link.world != m_session.World() || link.rider != m_local)
        return;
    const auto& last = aEnd.last ? aEnd.last : m_last;
    auto* row = Find(m_links, link.rider.actor);
    if (row && (row->link != link || row->phase != LinkPhase::Linked))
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
            m_session.Send(MessageFrom<RequestRideEnd>({link.horse, link.rider, *action, last}));
        return;
    }
    // The passenger's own key. Skyrim finishes its dismount at once, with no exit clip (39670).
    if (StartsLanding(*row, m_local))
        if (const auto seen = m_pPort->Observe(link.world, link.rider, link.horse); seen.nodes)
            m_landing = PassengerLanding{seen.nodes->rider, m_now};
    row->phase = LinkPhase::Ending;
    if (m_result && m_result->id == row->action)
        m_result->outcome = SeatOutcome::Refused;
    else if (row->action != ActionId{})
        m_session.Send(MessageFrom<RequestRideEnd>({link.horse, link.rider, row->action, last}));
}

void Mounts::Update(GameLoop)
{
    DrainInputs();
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
    m_changed = true;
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
        {
            m_horses.erase(body->actor);
            m_changed = true;
        }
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

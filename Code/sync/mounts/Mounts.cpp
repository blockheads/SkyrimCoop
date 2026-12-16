#include <Messages/CopyMessages.h>
#include <Messages/RideMessages.h>
#include <algorithm>
#include <core/Lookup.h>
#include <mounts/Mounts.h>
#include <mounts/rules/Boarding.h>
#include <mounts/rules/Dismount.h>
#include <mounts/rules/LocalRide.h>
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
    const auto step = DecideAdoption(world, m_local, aHorse, Current(aHorse.horse.actor), seen);
    if (step == AdoptStep::Ignore)
        return;
    if (step == AdoptStep::Report)
        return Report(aHorse);
    if (const auto press = m_inputs->Begin(world, m_local, aHorse.horse); press && seen.nodes)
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
            if (!CanSendPress(press, m_local))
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
    const auto plan = DecideStart(aStart, m_attempt ? &*m_attempt : nullptr, m_local);
    if (plan.withdrawOffer && m_attempt)
    {
        Decline(m_attempt->offer);
        m_attempt.reset();
    }
    m_start = aStart;
    m_start->phase = plan.phase;
    // Detach can arrive in this same batch, before the first frame can inspect the bindings.
    if (aStart.link)
        m_links.try_emplace(aStart.press.rider.actor, RideLink{*aStart.link});
    if (plan.request)
        m_session.Send(MessageFrom<RequestRide>(aStart.press));
}

void Mounts::Decline(const Boarding& aOffer)
{
    m_session.Send(MessageFrom<RequestBoardingResult>({aOffer.horse, aOffer.rider, aOffer.id}));
}

std::optional<ActorLife> Mounts::Driving() const
{
    const auto* row = Find(m_links, m_local.actor);
    const auto* horse = row ? Current(row->link.horse.actor) : nullptr;
    return AttachedHorse(m_start ? &*m_start : nullptr, row, horse, m_local);
}

bool Mounts::RidingAlong() const
{
    return RidesAlong(Find(m_links, m_local.actor), m_local);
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
        RideDesk desk{.call = inputs.m_desk.call,
                      .accepting = m_session.AcceptingInput(),
                      .starting = m_start.has_value(),
                      .waiting = m_waiting.has_value()};
        if (record && record->phase == LinkPhase::Linked && record->link.rider == m_local)
            desk.occupied = record->link;
        if (m_attempt)
            desk.offer = m_attempt->phase;
        inputs.m_desk = desk;
        inputs.m_driving = driving;
    }
}

void Mounts::OnDetach(const Detach& aEnd)
{
    const auto& link = aEnd.link;
    const auto& last = aEnd.last ? aEnd.last : m_last;
    auto* row = Find(m_links, link.rider.actor);
    const auto plan = DecideDetach(link, {m_session.World(), m_local, row, m_start ? &*m_start : nullptr,
                                          m_attempt ? &*m_attempt : nullptr, m_result ? &*m_result : nullptr,
                                          Current(link.horse.actor)});
    if (plan.detachDriver && m_start)
        m_start->phase = DetachDriver(m_start->phase);
    if (plan.cancelOffer && m_attempt)
        m_attempt->cancelled = true;
    if (plan.endLink && row)
        row->phase = LinkPhase::Ending;
    if (plan.refuseResult && m_result)
        m_result->outcome = SeatOutcome::Refused;
    if (plan.end)
        m_session.Send(MessageFrom<RequestRideEnd>({link.horse, link.rider, *plan.end, last}));
}

void Mounts::Update(GameLoop)
{
    DrainInputs();
    if (m_result)
    {
        m_result->outcome = FinalOutcome(*m_result, m_attempt ? &*m_attempt : nullptr);
        m_session.Send(MessageFrom<RequestBoardingResult>(*m_result));
        m_result.reset();
    }
}

void Mounts::OnOffer(const Boarding& aOffer)
{
    switch (DecideOffer(aOffer, m_session.Local(), m_waiting, m_start.has_value()))
    {
    case RideOfferStep::Ignore:
        return;
    case RideOfferStep::Decline:
        return Decline(aOffer);
    case RideOfferStep::Wait:
        m_attempt = SeatAttempt{aOffer};
        return;
    }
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
    if (m_start)
    {
        switch (DecideGrant(*m_start, aHorse, m_session.Local(), m_local))
        {
        case GrantStep::Keep:
            break;
        case GrantStep::Grant:
            m_start->grant = aHorse.ride;
            break;
        case GrantStep::Accept:
            m_start.reset();
            break;
        case GrantStep::Refuse:
            m_start->phase = RefuseDriver(m_start->phase);
            break;
        }
    }
    if (!m_attempt)
        return;
    const auto seat = DecideSeatGrant(*m_attempt, aHorse, m_session.Local());
    if (seat == GrantStep::Refuse)
        m_attempt->cancelled = true;
    if (seat == GrantStep::Accept)
    {
        m_waiting.reset();
        m_attempt.reset();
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
        if (m_start && LosesBody(m_start->press, *body))
            m_start->phase = RefuseDriver(m_start->phase);
        if (m_waiting && LosesBody(*m_waiting, *body))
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

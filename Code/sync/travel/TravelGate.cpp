#include <travel/TravelGate.h>
#include <travel/TravelPort.h>
#include <travel/rules/Moves.h>
#include <utility>

namespace Coop
{
TravelGate::Pass TravelGate::Before(const QueuedMove& aMove)
{
    const std::lock_guard lock(m_mutex);
    if (m_held != aMove)
    {
        m_held = aMove;
        m_pass = {Step::Wait, ++m_number};
        m_events.queued = Pending{m_number, aMove};
    }
    if (m_pass.step == Step::Cancel)
    {
        m_held.reset();
        m_events.queued.reset();
    }
    return m_pass;
}

void TravelGate::MapRefused()
{
    const std::lock_guard lock(m_mutex);
    m_events.refused = true;
}

void TravelGate::Story(const QueuedMove& aMove)
{
    // The same native slot and completion as a door. Only the scope of an in-room move differs.
    const std::lock_guard lock(m_mutex);
    m_held = aMove;
    m_pass = {Step::Wait, ++m_number};
    m_events.queued = Pending{m_number, aMove, true};
}

void TravelGate::Mirrored(const QueuedMove& aMove)
{
    // A story call already issued for each player must still run its own native completion callback.
    const std::lock_guard lock(m_mutex);
    m_held = aMove;
    m_events.queued.reset();
    m_pass = {Step::Run, ++m_number};
}

void TravelGate::Moved(Pass aPass)
{
    const std::lock_guard lock(m_mutex);
    switch (DecideMoved(aPass, m_held ? &m_pass : nullptr))
    {
    case MovedStep::Ignore:
        return;
    case MovedStep::Forced:
        aPass.number = ++m_number;
        aPass.forced = true;
        break;
    case MovedStep::Arrived:
        break;
    }
    m_held.reset();
    m_events.queued.reset();
    m_events.arrived = aPass;
}

void TravelGate::Retire()
{
    const std::lock_guard lock(m_mutex);
    m_events = {};
    if (m_held)
        m_pass.step = Step::Cancel;
}

void TravelGate::Close(TravelPort* apPort)
{
    std::optional<QueuedMove> held;
    {
        const std::lock_guard lock(m_mutex);
        held = std::exchange(m_held, {});
        m_events = {};
    }
    if (apPort && held)
        apPort->CancelIfQueued(*held);
}

TravelGate::Events TravelGate::Drain()
{
    const std::lock_guard lock(m_mutex);
    return std::exchange(m_events, {});
}

uint64_t TravelGate::Next()
{
    const std::lock_guard lock(m_mutex);
    return ++m_number;
}

void TravelGate::Release(uint64_t aNumber, Step aStep, ActionId aTrip)
{
    const std::lock_guard lock(m_mutex);
    if (m_held && m_pass.number == aNumber)
    {
        m_pass.step = aStep;
        m_pass.trip = aTrip;
    }
}

uint64_t TravelGate::Following(const QueuedMove& aMove, ActionId aTrip)
{
    const std::lock_guard lock(m_mutex);
    m_events.queued.reset();
    m_held = aMove;
    m_pass = {Step::Run, ++m_number, aTrip, true};
    return m_pass.number;
}
} // namespace Coop

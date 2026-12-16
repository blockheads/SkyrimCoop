#include <join/CreationRun.h>
#include <join/rules/Arrival.h>
#include <utility>

namespace Coop
{
CreationRun::State CreationRun::Status() const
{
    if (m_step == CreationStep::Complete)
        return State::Completed;
    return m_step == CreationStep::Failed ? State::Failed : State::Creating;
}

bool CreationRun::Start(uint64_t aNow)
{
    if (Status() == State::Creating)
        return false;
    m_step = CreationStep::Begin;
    m_since = aNow;
    m_cancelled = false;
    m_displaced = false;
    m_wasLoading = false;
    return true;
}

void CreationRun::Cancel()
{
    m_cancelled = true;
}

CreationFacts CreationRun::Observe(uint64_t aNow)
{
    CreationFacts facts{.menus = m_port.Menus(), .cancelled = m_cancelled};
    const auto reads = ObserveCreation(m_step, facts.menus, facts.cancelled, m_wasLoading, m_since, aNow);
    m_wasLoading = facts.menus.loading;
    m_since = reads.since;
    if (facts.menus.loading)
        return facts;
    facts.expired = Expired(m_since, aNow);
    if (reads.spells)
        facts.spellsGiven = m_port.SpellsGiven();
    if (reads.availability)
        facts.available = m_port.Available();
    if (reads.room)
        facts.inRoom = m_port.InRoom();
    if (reads.outfit && facts.inRoom)
        facts.dressed = m_port.Dressed();
    if (reads.name)
        facts.named = m_port.Named();
    if (reads.startup && facts.inRoom)
    {
        auto startup = m_port.Startup();
        if (startup != m_startup)
        {
            m_startup = std::move(startup);
            m_lastChange = aNow;
        }
        facts.settlingMs = aNow >= m_since ? aNow - m_since : 0;
        facts.quietMs = aNow >= m_lastChange ? aNow - m_lastChange : 0;
    }
    return facts;
}

bool CreationRun::Perform(CreationStep aStep)
{
    using enum CreationStep;
    switch (aStep)
    {
    case ReturnToMenu:
        return m_port.ReturnToMenu();
    case EnterRoom:
        return m_port.EnterRoom();
    case Dress:
        return m_port.Dress();
    case OpenMenu:
        return m_port.OpenMenu();
    case Customize:
        return m_port.WatchName();
    case AddRaceSpells:
        return m_port.AddRaceSpells();
    case Settle:
        m_startup = m_port.Startup();
        m_lastChange = m_since;
        return true;
    case Complete:
    case Failed:
        m_port.End();
        return true;
    case Finalize:
    case Closing:
        return true;
    case Begin:
        return false;
    }
    return false;
}

CreationRun::State CreationRun::Pump(uint64_t aNow)
{
    if (Status() != State::Creating)
        return Status();
    const auto next = DecideCreation(m_step, Observe(aNow));
    if (next == m_step)
        return State::Creating;

    m_step = next;
    m_since = aNow;
    const auto result = AfterCreationStep(next, Perform(next));
    m_step = result.next;
    if (result.displaced)
        m_displaced = true;
    return Status();
}
} // namespace Coop

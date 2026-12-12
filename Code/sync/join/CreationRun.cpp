#include <join/CreationRun.h>
#include <join/rules/Arrival.h>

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
    using enum CreationStep;
    CreationFacts facts{.menus = m_port.Menus(), .cancelled = m_cancelled};
    if (facts.menus.loading)
    {
        m_wasLoading = true;
        return facts;
    }
    // A native request gets a fresh wait on the first safe frame. Settling has its own script window.
    if (m_wasLoading && m_step != Settle)
        m_since = aNow;
    m_wasLoading = false;
    facts.expired = Expired(m_since, aNow);
    if (m_step == EnterRoom || m_step == Dress)
        facts.inRoom = m_port.InRoom();
    if (m_step == Dress && facts.inRoom)
        facts.dressed = m_port.Dressed();
    if (m_step == AddRaceSpells)
        facts.spellsGiven = m_port.SpellsGiven();
    if (facts.cancelled)
        return facts;

    if (m_step == Begin || m_step == ReturnToMenu)
        facts.available = m_port.Available();
    if (m_step == Finalize || m_step == AddRaceSpells || m_step == Settle)
        facts.inRoom = m_port.InRoom();
    if (m_step == Customize)
        facts.named = m_port.Named();
    if (m_step == Settle && facts.inRoom)
    {
        const auto revision = m_port.ProgressRevision();
        if (revision != m_revision)
        {
            m_revision = revision;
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
        m_revision = m_port.ProgressRevision();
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
    if (!Perform(next))
        m_step = CreationStep::Closing; // Reobserve the menus before releasing chargen.
    else if (next == CreationStep::ReturnToMenu || next == CreationStep::EnterRoom)
        m_displaced = true;
    return Status();
}
} // namespace Coop

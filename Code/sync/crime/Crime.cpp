#include <Messages/JusticeMessages.h>
#include <crime/Crime.h>
#include <utility>

namespace Coop
{
void CrimeCallbacks::Assign(uintptr_t aProcess, uintptr_t aCrime, uint32_t aWitness, bool aNpc, int32_t aLevel)
{
    std::lock_guard guard(m_mutex);
    const auto decision = Witness(aCrime != 0, aNpc, aLevel);
    if (decision == WitnessDecision::Native)
        m_pending.erase(aProcess);
    else
        m_pending.insert_or_assign(aProcess, Finding{aCrime, aWitness, decision});
}

WitnessDecision CrimeCallbacks::Pending(uintptr_t aProcess, uintptr_t aCrime, uint32_t aWitness) const
{
    std::lock_guard guard(m_mutex);
    const auto it = m_pending.find(aProcess);
    if (it == m_pending.end() || it->second.crime != aCrime)
        return WitnessDecision::Native;
    return it->second.witness == aWitness ? it->second.decision : WitnessDecision::Drop;
}

void CrimeCallbacks::Resolved(uintptr_t aProcess, uintptr_t aCrime)
{
    std::lock_guard guard(m_mutex);
    if (const auto it = m_pending.find(aProcess); it != m_pending.end() && it->second.crime == aCrime)
        m_pending.erase(it);
}

bool CrimeCallbacks::Grudge(bool aEnemy, bool aVictim, bool aAngry, bool aKnown)
{
    return HasGrudge(aEnemy, aVictim, aAngry, aKnown);
}
bool CrimeCallbacks::TheftAlarm(bool aCreated, bool aSameCell, bool aAllowed, bool aOwnerLoaded)
{
    return IllegalTake(aCreated, aSameCell, aAllowed, aOwnerLoaded);
}

void Crime::Update(GameLoop)
{
    for (auto alarm : m_input->alarms.Drain())
        if (m_session.AcceptingInput())
        {
            alarm.sequence = ++m_sequence;
            m_session.Send(MessageFrom<RequestOffence>(alarm));
        }
}

void Crime::OnNotice(GameLoop, const NotifyMessage& aNotice)
{
    if (!m_port)
        return;
    if (const auto* state = MessageAs<NotifyPartyCrime>(aNotice))
    {
        m_state = *state;
        m_nextRead = 0;
    }
    else if (const auto* line = MessageAs<NotifyBountyLine>(aNotice))
        m_lines.push_back(*line);
    else if (const auto* caught = MessageAs<NotifyLockCaught>(aNotice))
        m_caught = caught->opening;
    else if (const auto* served = MessageAs<NotifyServedTime>(aNotice))
        m_sentences.push_back(*served);
}

void Crime::BetweenFrames(GameLoop, const CopyView& aView, HostCrime* apHost, uint64_t aNow)
{
    if (!m_port || !m_session.AcceptingInput())
        return;
    m_port->Publish(m_input, aView);
    if (m_caught)
        m_port->Caught(std::exchange(m_caught, 0));
    for (const auto line : std::exchange(m_lines, {}))
        m_port->Show(line);
    for (const auto sentence : std::exchange(m_sentences, {}))
        m_port->LoseProgress(sentence.bounty);
    // Faction scripts can change hostility without an event. Also repair a guest's private overwrite.
    if (aNow < m_nextRead)
        return;
    m_nextRead = aNow + 200;
    if (apHost)
        apHost->Observe(m_port->Read(), *m_port);
    else if (m_state)
    {
        const auto before = m_port->Read();
        if (before != *m_state)
            m_port->Apply(before, *m_state);
        m_port->Maintain(before != *m_state);
    }
}

void Crime::Shutdown(GameLoop)
{
    if (m_port)
        m_port->Clear(*m_input);
}
} // namespace Coop

#include <Messages/JusticeMessages.h>
#include <crime/Crime.h>
#include <utility>

namespace Coop
{
void CrimeCallbacks::Assign(uintptr_t aProcess, uintptr_t aCrime, uint32_t aWitness, bool aNpc, int32_t aLevel,
                            ActorLife aDoer)
{
    std::lock_guard guard(m_mutex);
    const auto finding = JudgeWitness(aCrime != 0, aNpc, aLevel, aDoer);
    if (finding.decision == WitnessDecision::Native)
        m_pending.erase(aProcess);
    else
        m_pending.insert_or_assign(aProcess, Finding{aCrime, aWitness, finding});
}

PendingWitness CrimeCallbacks::Pending(uintptr_t aProcess, uintptr_t aCrime, uint32_t aWitness) const
{
    std::lock_guard guard(m_mutex);
    const auto it = m_pending.find(aProcess);
    if (it == m_pending.end() || it->second.crime != aCrime)
        return {};
    return it->second.witness == aWitness ? it->second.finding : PendingWitness{WitnessDecision::Drop};
}

void CrimeCallbacks::Resolved(uintptr_t aProcess, uintptr_t aCrime)
{
    std::lock_guard guard(m_mutex);
    if (const auto it = m_pending.find(aProcess); it != m_pending.end() && it->second.crime == aCrime)
        m_pending.erase(it);
}

Accusation CrimeCallbacks::Violence(bool aHost, bool aPlayerAttacker, bool aPlayerVictim)
{
    return DecideViolence(aHost, aPlayerAttacker, aPlayerVictim);
}

WarningTarget CrimeCallbacks::Warning(bool aPlayerSlot, bool aThief, bool aDeparted)
{
    return Warned(aPlayerSlot, aThief, aDeparted);
}

bool CrimeCallbacks::Grudge(bool aEnemy, bool aVictim, bool aAngry, bool aKnown)
{
    return HasGrudge(aEnemy, aVictim, aAngry, aKnown);
}
std::optional<TheftTarget> CrimeCallbacks::TheftAlarm(TheftTarget aItem, bool aCreated, bool aSameCell,
                                                      uint32_t aKeeper)
{
    return LooseAlarm(aItem, aCreated, aSameCell, aKeeper);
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
        m_input->Changed();
    }
    else if (const auto* line = MessageAs<NotifyBountyLine>(aNotice))
        m_lines.push_back(*line);
    else if (const auto* caught = MessageAs<NotifyLockCaught>(aNotice))
        m_caught = caught->opening;
    else if (const auto* served = MessageAs<NotifyServedTime>(aNotice); served && served->bounty > 0)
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
    while (!m_sentences.empty() && m_port->LoseProgress(m_sentences.front().bounty))
        m_sentences.pop_front();
    bool changed = false;
    if (m_input->dirty.exchange(false))
    {
        if (apHost)
            changed = apHost->Observe(m_port->Read());
        else if (m_state)
        {
            const auto before = m_port->Read();
            changed = before != *m_state;
            if (changed)
                m_port->Apply(before, *m_state);
        }
    }
    // The guest copy needs a fresh detection state before a deed. This does not read the bounty map.
    if (changed || aNow >= m_nextSight)
    {
        m_nextSight = aNow + 200;
        for (const auto& [id, actor] : aView.actors)
            if (actor.record.player && actor.record.owner != aView.here && actor.binding)
                m_port->Maintain(actor.record.actor.body, changed, apHost != nullptr);
    }
}

void Crime::Shutdown(GameLoop)
{
    if (m_port)
        m_port->Clear(*m_input);
}
} // namespace Coop

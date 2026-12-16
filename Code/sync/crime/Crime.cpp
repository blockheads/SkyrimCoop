#include <Messages/JusticeMessages.h>
#include <core/Lookup.h>
#include <crime/Crime.h>
#include <crime/rules/Punishment.h>
#include <crime/rules/Witness.h>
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
        m_pending.insert_or_assign(aProcess, WitnessFinding{aCrime, aWitness, finding});
}

PendingWitness CrimeCallbacks::Pending(uintptr_t aProcess, uintptr_t aCrime, uint32_t aWitness) const
{
    std::lock_guard guard(m_mutex);
    return MatchFinding(Find(m_pending, aProcess), aCrime, aWitness);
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

Accusation CrimeCallbacks::TheftRoute(const TheftCall& aCall)
{
    return DecideTheft(aCall);
}

Accusation CrimeCallbacks::CaughtRoute(bool aHost, bool aPlaying, Suspect aVictim)
{
    return DecideCaughtPicking(aHost, aPlaying, aVictim);
}

Accusation CrimeCallbacks::SightingRoute(bool aHost, bool aPlaying, Suspect aDoer)
{
    return DecideSighting(aHost, aPlaying, aDoer);
}

bool CrimeCallbacks::CanAlarm(const AlarmSite& aSite)
{
    return Coop::CanAlarm(aSite);
}

uint32_t CrimeCallbacks::Keeper(const KeeperFacts& aKeeper)
{
    return AlarmKeeper(aKeeper);
}

bool CrimeCallbacks::CountsOpening(bool aHost, bool aPlaying)
{
    return Coop::CountsOpening(aHost, aPlaying);
}

LockStep CrimeCallbacks::Lock(const LockAttempt& aAttempt)
{
    return DecideLock(aAttempt);
}

bool CrimeCallbacks::AcceptsCaught(uint32_t aOpening, uint32_t aReply)
{
    return Coop::AcceptsCaught(aOpening, aReply);
}

bool CrimeCallbacks::AsksForDoer(bool aReplaying, bool aPlayerTarget)
{
    return Coop::AsksForDoer(aReplaying, aPlayerTarget);
}

std::optional<int32_t> CrimeCallbacks::Detection(const DetectionQuery& aQuery)
{
    return WitnessDetection(aQuery);
}

WitnessStep CrimeCallbacks::Witness(const PendingWitness& aFinding, bool aPlaying, bool aDoerPresent, bool aDetected)
{
    return StepWitness(aFinding, aPlaying, aDoerPresent, aDetected);
}

WarningTarget CrimeCallbacks::Suspected(Suspect aWho)
{
    return SuspectOfWarning(aWho);
}

bool CrimeCallbacks::MayHoldGrudge(const GrudgeParties& aParties)
{
    return Coop::MayHoldGrudge(aParties);
}

bool CrimeCallbacks::ReactsToParty(int32_t aNative, bool aIgnoresCrime)
{
    return Coop::ReactsToParty(aNative, aIgnoresCrime);
}

CopyUpkeep CrimeCallbacks::Upkeep(bool aCopyAttacked, bool aPartyAttacked, bool aChanged, bool aDetect, bool aProcess)
{
    return PlanUpkeep(aCopyAttacked, aPartyAttacked, aChanged, aDetect, aProcess);
}

TrespassMark CrimeCallbacks::Trespass(bool aCell, bool aPartyTrespasses, bool aWarned)
{
    return MarkTrespass(aCell, aPartyTrespasses, aWarned);
}

bool CrimeCallbacks::UsesPartyRecord(Suspect aWho)
{
    return Coop::UsesPartyRecord(aWho);
}

bool CrimeCallbacks::AnnouncesBounty(const BountyEvent& aEvent)
{
    return Coop::AnnouncesBounty(aEvent);
}

bool CrimeCallbacks::RunsPunishment(bool aHost, bool aPlaying, uint32_t aFaction)
{
    return Coop::RunsPunishment(aHost, aPlaying, aFaction);
}

bool CrimeCallbacks::JailBegan(uint32_t aFaction, uint32_t aJailFaction, int32_t aSentence)
{
    return Coop::JailBegan(aFaction, aJailFaction, aSentence);
}

std::vector<ActorLife> CrimeCallbacks::Fighters(std::span<const GuardFacts> aGuards)
{
    return PaidFighters(aGuards);
}

SettleStep CrimeCallbacks::Settle(Suspect aWho)
{
    return SettleFighter(aWho);
}

SentencePlan CrimeCallbacks::Sentence(bool aSession, bool aHost, bool aPlaying, int32_t aBounty)
{
    return PlanSentence(aSession, aHost, aPlaying, aBounty);
}

SeizurePlan CrimeCallbacks::Seizure(const SeizureFacts& aFacts)
{
    return PlanSeizure(aFacts);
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
    else if (const auto* served = MessageAs<NotifyServedTime>(aNotice); served && LosesProgress(*served))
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
    // This does not read the bounty map.
    const auto detection = ScheduleDetection(changed, m_nextSight, aNow);
    m_nextSight = detection.next;
    if (detection.run)
        for (const auto& [id, actor] : aView.actors)
            if (MaintainsCopy(actor, aView.here))
                m_port->Maintain(actor.record.actor.body, changed, apHost != nullptr);
}

void Crime::Shutdown(GameLoop)
{
    if (m_port)
        m_port->Clear(*m_input);
}
} // namespace Coop

#include <crime/CrimeCallTypes.h>
#include <crime/rules/Witness.h>

namespace Coop
{
namespace
{
constexpr int32_t kUnread = -1000; // 37764 while its first reading is queued.
constexpr int32_t kEnemy = 1;      // FIGHT_REACTION
} // namespace

PendingWitness JudgeWitness(bool aPlayer, bool aNpc, int32_t aLevel, ActorLife aDoer)
{
    if (!aPlayer)
        return {};
    if (aNpc && aLevel > 0)
        return {WitnessDecision::Seen};
    // 37764 returns -1000 when it queues a first reading. Wait as 39631 does, but
    // a later detection result cannot establish sight at this earlier deed.
    return {WitnessDecision::Drop, aNpc && aLevel == kUnread ? aDoer : ActorLife{}};
}

PendingWitness MatchFinding(const WitnessFinding* apFinding, uintptr_t aCrime, uint32_t aWitness)
{
    // Skyrim replaced the record, so it was never judged here.
    if (!apFinding || apFinding->crime != aCrime)
        return {};
    // The same record moved to a process that did not witness it.
    return apFinding->witness == aWitness ? apFinding->result : PendingWitness{WitnessDecision::Drop};
}

WitnessStep StepWitness(const PendingWitness& aFinding, bool aPlaying, bool aDoerPresent, bool aDetected)
{
    if (aFinding.decision == WitnessDecision::Native)
        return WitnessStep::Native;
    if (!aPlaying)
        return WitnessStep::Wait;
    if (aFinding.decision == WitnessDecision::Seen)
        return WitnessStep::Seen;
    return aFinding.awaiting != ActorLife{} && aDoerPresent && !aDetected ? WitnessStep::Wait : WitnessStep::Drop;
}

bool AsksForDoer(bool aReplaying, bool aPlayerTarget)
{
    return aReplaying && aPlayerTarget;
}

std::optional<int32_t> WitnessDetection(const DetectionQuery& aQuery)
{
    if (!aQuery.playerTarget || (!aQuery.replaying && !aQuery.judging))
        return {};
    if (aQuery.recorded)
        return 1;
    // Neither the player nor another player can witness the party's crime.
    if (aQuery.witnessIsPlayer)
        return kUnread;
    return {};
}

bool MayHoldGrudge(const GrudgeParties& aParties)
{
    return aParties.host && aParties.playing && aParties.guestTarget && !aParties.playerWitness;
}

bool HasGrudge(bool aEnemy, bool aVictim, bool aAngry, bool aKnown)
{
    return aEnemy || aVictim || aAngry || aKnown;
}

bool ReactsToParty(int32_t aNative, bool aIgnoresCrime)
{
    return aNative != kEnemy && !aIgnoresCrime;
}

DetectionSchedule ScheduleDetection(bool aChanged, uint64_t aNext, uint64_t aNow)
{
    // The guest copy needs a fresh detection state before a deed.
    if (!aChanged && aNow < aNext)
        return {aNext};
    return {aNow + 200, true};
}

bool MaintainsCopy(const Representation& aRow, PlayerId aHere)
{
    return aRow.record.player && aRow.record.owner != aHere && aRow.binding;
}

CopyUpkeep PlanUpkeep(bool aCopyAttacked, bool aPartyAttacked, bool aChanged, bool aDetect, bool aProcess)
{
    const bool attack = aCopyAttacked != aPartyAttacked;
    // 37668 makes the NPCs around the copy read its attack flag and the party's crimes again.
    return {attack, attack || aChanged, aDetect && aProcess};
}

TrespassMark MarkTrespass(bool aCell, bool aPartyTrespasses, bool aWarned)
{
    // Property permissions belong to the party's player. A copy's created NPC base
    // is not base 7, so checking it directly mislabels the party's own home.
    if (!aCell || !aPartyTrespasses)
        return TrespassMark::Clear;
    return aWarned ? TrespassMark::Keep : TrespassMark::Warn;
}
} // namespace Coop

#pragma once
#include <crime/CrimeTypes.h>

namespace Coop
{
[[nodiscard]] PendingWitness JudgeWitness(bool aPlayer, bool aNpc, int32_t aLevel, ActorLife aDoer = {});
// The finding belongs to one native record. Another witness cannot use it.
[[nodiscard]] PendingWitness MatchFinding(const WitnessFinding* apFinding, uintptr_t aCrime, uint32_t aWitness);
[[nodiscard]] WitnessStep StepWitness(const PendingWitness& aFinding, bool aPlaying, bool aDoerPresent, bool aDetected);
[[nodiscard]] bool AsksForDoer(bool aReplaying, bool aPlayerTarget);
[[nodiscard]] std::optional<int32_t> WitnessDetection(const DetectionQuery& aQuery);

// An NPC treats a guest's copy as the party's player once it holds something against that player.
[[nodiscard]] bool MayHoldGrudge(const GrudgeParties& aParties);
[[nodiscard]] bool HasGrudge(bool aEnemy, bool aVictim, bool aAngry, bool aKnown);
[[nodiscard]] bool ReactsToParty(int32_t aNative, bool aIgnoresCrime);

struct DetectionSchedule
{
    uint64_t next{};
    bool run{};
};
[[nodiscard]] DetectionSchedule ScheduleDetection(bool aChanged, uint64_t aNext, uint64_t aNow);
[[nodiscard]] bool MaintainsCopy(const Representation& aRow, PlayerId aHere);
[[nodiscard]] CopyUpkeep PlanUpkeep(bool aCopyAttacked, bool aPartyAttacked, bool aChanged, bool aDetect,
                                    bool aProcess);
[[nodiscard]] TrespassMark MarkTrespass(bool aCell, bool aPartyTrespasses, bool aWarned);
} // namespace Coop

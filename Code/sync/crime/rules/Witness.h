#pragma once
#include <crime/CrimeTypes.h>

namespace Coop
{
[[nodiscard]] PendingWitness JudgeWitness(bool aPlayer, bool aNpc, int32_t aLevel, ActorLife aDoer = {});
// The finding belongs to one native record. Another witness cannot use it.
[[nodiscard]] PendingWitness MatchFinding(const WitnessFinding* apFinding, uintptr_t aCrime, uint32_t aWitness);

struct DetectionSchedule
{
    uint64_t next{};
    bool run{};
};
[[nodiscard]] DetectionSchedule ScheduleDetection(bool aChanged, uint64_t aNext, uint64_t aNow);
[[nodiscard]] bool MaintainsCopy(const Representation& aRow, PlayerId aHere);
} // namespace Coop

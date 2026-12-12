#pragma once
#include <copy/CopyTypes.h>
#include <span>

namespace Coop
{
// Placed subjects use the original form. Player subjects start at 1 << 32 (see PlayerSubject).
// The high bit distinguishes host-created actors, whose guest references have unrelated form numbers.
[[nodiscard]] SubjectId PlayerSubject(PlayerId aPlayer);
[[nodiscard]] SubjectId NpcSubject(uint32_t aForm);
[[nodiscard]] CopyKind KindOf(const ActorRecord& aRecord);
[[nodiscard]] ActorMode DecideActorMode(bool aGuest, bool aPlayer, bool aRegistered);

struct Resident
{
    ActorSource source;
    ActorReport report;
    bool teammate{};
};
struct Census
{
    std::map<SubjectId, Resident> present;
    std::vector<ActorLife> retired;
    std::vector<ActorReport> changed;
};
// A missing model within either loaded process list is a rebuild, not a departure.
[[nodiscard]] Census ComparePopulation(const CopyView& aView, const std::map<SubjectId, Resident>& aPrevious,
                                       std::span<const NpcObservation> aSeen);
} // namespace Coop

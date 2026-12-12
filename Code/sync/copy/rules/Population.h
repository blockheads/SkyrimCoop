#pragma once
#include <copy/CopyTypes.h>
#include <span>

namespace Coop
{
// No form from the host's temporary range is a local reference on another game.
[[nodiscard]] SubjectId NpcSubject(uint32_t aForm);
[[nodiscard]] CopyKind KindOf(const ActorRecord& aRecord);
[[nodiscard]] ActorMode DecideActorMode(bool aGuest, bool aPlayer, bool aRegistered);

struct Resident
{
    ActorSource source;
    ActorReport report;
};
struct Census
{
    std::map<SubjectId, Resident> present;
    std::vector<ActorLife> retired;
    std::vector<ActorReport> changed;
};
// Missing from the high process list means gone. A missing model within the list is a rebuild.
[[nodiscard]] Census ComparePopulation(const CopyView& aView, const std::map<SubjectId, Resident>& aPrevious,
                                       std::span<const NpcObservation> aSeen);
} // namespace Coop

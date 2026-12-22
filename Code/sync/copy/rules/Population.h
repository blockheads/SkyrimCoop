#pragma once
#include <copy/CopyTypes.h>
#include <core/rules/NpcSubject.h>
#include <span>

namespace Coop
{
// Placed subjects use the original form. Player subjects start at 1 << 32 (see PlayerSubject).
// The high bit distinguishes host-created actors, whose guest references have unrelated form numbers.
[[nodiscard]] SubjectId PlayerSubject(PlayerId aPlayer);
[[nodiscard]] CopyKind KindOf(const ActorRecord& aRecord);
[[nodiscard]] ActorMode DecideActorMode(bool aGuest, bool aPlayer, bool aRegistered);

enum class ActorJob : uint8_t
{
    Update,
    ChoosePackage
};
enum class ActorStep : uint8_t
{
    Native,
    Suppress,
    MaintainCopy,
    KeepIdle
};
[[nodiscard]] ActorStep DecideActorStep(ActorJob aJob, ActorMode aMode, bool aDriving, bool aFollowing);
// A package put in an actor's running slot (38959), past the package pick: a scene's package action (24244).
[[nodiscard]] bool TakesPackage(ActorStep aChoose, bool aEmptySlot, bool aIdle);

[[nodiscard]] bool ReadDeparture(const ActorSource& aSource, bool aReplaced);
[[nodiscard]] NpcDeparture LastKnownPlace(ActorLife aBody, const NpcDeparture& aDeparture);

struct Resident
{
    ActorSource source;
    ActorReport report;
    bool teammate{};
    bool pendingRevival{}; // The completion can precede a readable process.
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

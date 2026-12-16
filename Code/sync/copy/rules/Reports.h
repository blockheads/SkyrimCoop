#pragma once
#include <copy/rules/Population.h>
#include <copy/rules/Representation.h>

// What each game reports about the actors it owns, and what the host accepts and sends on.
namespace Coop
{
// Only the owner reports an actor, from its live reference or from this game's player.
[[nodiscard]] bool ReportsActor(const CopyView& aView, const ActorSource& aSource);
[[nodiscard]] uint32_t ReportedForm(const ActorSource& aSource);

struct ValueRead
{
    AttributeMask mask;
    bool skipDefaults{};
};
[[nodiscard]] std::optional<ValueRead> FirstValueRead(PlayerId aHere, const Representation& aHeld,
                                                      const ActorRecord& aNext);
[[nodiscard]] std::optional<ValueRead> NextValueRead(const ValueRead* apMissed, const AttributeMask* apWritten,
                                                     bool aPlayer);
[[nodiscard]] bool ReadsFactions(const ActorFactions* apSent, ActorLife aBody, bool aChanged);
[[nodiscard]] bool SendsFactions(const ActorFactions* apSent, const ActorFactions& aNow);

struct CaptureStep
{
    bool read{};
    bool census{};
    uint64_t due{};
};
[[nodiscard]] CaptureStep DecideCapture(const CopyView& aView, bool aAccepting, uint64_t aNow, uint64_t aDue);

enum class PopulationStage : uint8_t
{
    Waiting,
    Adopting,
    Active
};
[[nodiscard]] PopulationStage AfterPlayerLife(PopulationStage aStage, const CopyView& aView);
[[nodiscard]] bool HidesPopulation(PopulationStage aStage, bool aAccepting);
// A restored actor can be announced before the first native scan. Its life carries on.
[[nodiscard]] std::map<SubjectId, Resident> AnnouncedNpcs(PopulationStage aStage, const CopyView& aView);
[[nodiscard]] std::optional<Gaze> CensusGaze(const NpcObservation& aSeen, const ActorLook* apLook,
                                             const Resident* apKnown);
[[nodiscard]] bool LivingTeammate(const Resident& aNpc);

struct JoinPlan
{
    bool records{};
    bool ownLife{};
};
[[nodiscard]] JoinPlan DecideJoin(PlayerId aHost, PlayerId aPlayer, bool aHasImage);
// Values and ranks belong to an actor the host already has a report for.
[[nodiscard]] bool AcceptValues(PlayerId aSender, const ActorRole* apRole, const ActorRecord* apRecord,
                                const AttributeChanges& aChange);
[[nodiscard]] bool AcceptFactions(PlayerId aSender, const ActorRole* apRole, const ActorRecord* apRecord,
                                  const ActorFactions& aChange);
} // namespace Coop

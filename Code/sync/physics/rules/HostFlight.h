#pragma once
#include <copy/CopyTypes.h>
#include <physics/BodyTypes.h>
#include <physics/rules/Authority.h>

namespace Coop
{
enum class RestQuery : uint8_t
{
    Refuse,
    Echo,
    Inspect
};

enum class RestFate : uint8_t
{
    Keep,
    Trim, // The save places it now. Later requests order themselves after this rest.
    Drop
};

enum class FlightStep : uint8_t
{
    Keep,
    Discard,
    Close
};

enum class BodyRelay : uint8_t
{
    Direct,
    Nobody,
    Budgeted
};

enum class SettingStep : uint8_t
{
    Ignore,
    Apply,
    TakeOver // A script owns the transform from here.
};

struct EditAnswer
{
    std::optional<BodyTrack> install;
    bool echo{};
};

struct FlightFacts
{
    bool available{};
    ActorLife hand;
    bool eligible{};
    uint64_t heard{};
    uint64_t now{};
};

[[nodiscard]] bool IsAvailable(BodyId aId, const ActorRole* apActor, const LooseItem* apItem, const BodyTrack* apTrack);
[[nodiscard]] bool MovesSource(PlayerId aSender, const BodyEdit& aEdit, const LooseItem* apItem,
                               const BodyTrack* apSource, bool aAvailable);
[[nodiscard]] bool BonesOwnActor(bool aTracked, bool aPlaced, bool aReturning);
[[nodiscard]] bool KeepsPlacement(const BodyTrack& aTrack);
[[nodiscard]] bool EndsBody(const BodyTrack& aTrack);

[[nodiscard]] ActionId RestBarrier(BodyId aId, ActionId aRest, ActionId aTrimmed);
// A loose object's later hold or drop outdates its stream.
[[nodiscard]] const BodyTrack* CurrentFlight(const BodyTrack* apTrack, const LooseItem* apItem);
[[nodiscard]] bool UsesKnownParts(const BodyTrack* apTrack, BodyChange aChange);
[[nodiscard]] size_t LiveParts(const std::optional<BodyRead>& aSeen, SubjectId aCell);
[[nodiscard]] PlayerId BodyOwner(const ActorRole& aActor, PlayerId aFallWriter);
[[nodiscard]] EditAnswer AnswerEdit(ActorLife aHand, const BodyFacts& aFacts, const BodyTrack* apTrack, bool aAvailable,
                                    const BodyEdit& aEdit);

[[nodiscard]] RestQuery DecideRestQuery(BodyId aId, bool aAvailable, const BodyTrack* apTrack);
[[nodiscard]] std::optional<BodyTrack> GrantRest(const std::optional<BodyRead>& aSeen, PlayerId aHost, uint64_t aNow);

[[nodiscard]] BodyRelay DecideRelay(BodyPhase aPhase, PlayerId aWriter, PlayerId aHost, bool aGuests);
[[nodiscard]] bool BudgetsFor(PlayerId aViewer, PlayerId aWriter, PlayerId aHost);
[[nodiscard]] BodyTrack CloseFlight(BodySample aSample, PlayerId aWriter, PlayerId aHost);
[[nodiscard]] RestFate DecideRestFate(const BodyTrack* apCurrent, const BodyTrack& aAsked, const BodyRead* apSeen);
[[nodiscard]] std::optional<uint64_t> NextBodySweep(uint64_t aNow, uint64_t aDue);
[[nodiscard]] FlightStep DecideFlight(const BodyTrack* apTrack, const FlightFacts& aFacts);
[[nodiscard]] bool SweepsTrack(const BodyTrack& aTrack, bool aAvailable);
[[nodiscard]] bool ClosesOnLeave(const BodyTrack& aTrack, PlayerId aLeaving, bool aAvailable);
[[nodiscard]] bool MarksReturn(const ActorRole& aActor);

[[nodiscard]] bool SavesRest(const BodyTrack& aTrack, bool aAvailable);
[[nodiscard]] bool SavesBody(const BodyTrack& aTrack, bool aAvailable);
[[nodiscard]] bool SendsToArrival(const BodyTrack& aTrack, bool aFromSave, bool aAvailable);

[[nodiscard]] bool SettingStands(const ModelSetting& aSetting, uint64_t aModel);
[[nodiscard]] SettingStep DecideSetting(const ModelSetting& aNext, const ModelSetting* apKnown, uint64_t aModel);
[[nodiscard]] bool ScriptHolds(const BodySetting& aSetting);
} // namespace Coop

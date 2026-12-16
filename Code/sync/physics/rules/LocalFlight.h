#pragma once
#include <copy/CopyTypes.h>
#include <physics/rules/Watch.h>
#include <span>

namespace Coop
{
enum class ItemStep : uint8_t
{
    Remove,
    Hold,
    Release,
    Leave
};

enum class ItemUse : uint8_t
{
    Ignore,
    Held,
    Free
};

struct RootTakeover
{
    bool replaced{};
    bool landed{};
    bool refused{};
};

enum class RecordWork : uint8_t
{
    Ignore,
    Keep,
    Rest,
    Send
};
struct RecordPlan
{
    RecordWork work{};
    bool anchor{}; // The pose moved. Quiet time starts again here.
};

// One body this one touches, as this game last saw it.
struct ContactSeen
{
    BodyId id;
    std::optional<Grip> moving;
    bool gripped{};
    bool held{};
    bool touched{};
    BodyStage stage{};
};

enum class ReplayUse : uint8_t
{
    Wait,
    Settle,
    Play
};

struct FollowResult
{
    BodyGroup group{};
    std::optional<BodyStage> stage;
};

enum class WatchUse : uint8_t
{
    Skip,
    Read,
    Sleeping
};

enum class SweepStep : uint8_t
{
    Keep,
    Forget,
    Missing,
    AskRest
};

[[nodiscard]] ItemStep DecideItem(const LooseItem& aItem, const Grip* apPrior);
[[nodiscard]] BodyWatch WatchRelease(const Grip& aPrior, PlayerId aHere, uint64_t aNow);
[[nodiscard]] bool AcceptsTrack(const BodyTrack* apOld, const BodyTrack& aNext, bool aHeld);
[[nodiscard]] ActionId LatestRest(ActionId aLast, const BodyTrack& aTrack);
[[nodiscard]] bool LosesDrag(const BodyTrack* apPrevious, ActorLife aNext, PlayerId aHere);
[[nodiscard]] bool StaysKnocked(bool aKnocked, const BodyTrack& aNext);
[[nodiscard]] bool KeepsAnchor(BodyStage aStage);
[[nodiscard]] RootTakeover DecideTakeover(const BodyTrack* apCurrent, const MotionState& aRoot, PlayerId aHere);

[[nodiscard]] bool OwnsBody(const CopyView& aActors, const MotionState* apRoot, const BodySample& aSample);
[[nodiscard]] std::optional<Grip> MovingGrip(BodyId aId, const Grip* apItem, const BodyTrack* apTrack);
[[nodiscard]] RecordPlan DecideRecord(const BodyTrack& aTrack, const BodySample& aAnchor, const BodySample& aNow);
[[nodiscard]] bool JoinsPile(const BodyRead& aRead, BodyStage aStage, const BodyTrack* apTrack,
                             const BodySample& aAnchor, PlayerId aHere);
[[nodiscard]] BodyContact AttributeContact(const BodyWatch& aWatch, const ContactSeen& aAwaited,
                                           std::span<const ContactSeen> aContacts, PlayerId aHere);

[[nodiscard]] ItemUse DecideItemUse(const BodySample& aSample, const LooseItem* apItem);
void PresentHold(BodyCommand& aCommand, const BodyRead& aRead, const LooseItem& aItem, PlayerId aHere);
[[nodiscard]] bool FollowsNode(const BodyRead& aRead);
[[nodiscard]] ActionId CitedAction(BodyId aId, const BodyTrack* apTrack, const LooseItem* apItem, ActionId aLastRest,
                                   ActionId aHostRest);
[[nodiscard]] bool NeedsSource(BodyId aId, const BodyTrack* apTrack);

[[nodiscard]] bool ForgetsKnock(const BodyTrack& aTrack, bool aNewModel);
[[nodiscard]] bool RemembersKnock(KnockStep aStep, BodyPhase aSeen);
[[nodiscard]] ReplayUse DecideBodyReplay(BodyPhase aSeen, BodyPhase aGoal);
[[nodiscard]] bool IsPlaced(BodyStage aStage);
[[nodiscard]] FollowResult AfterFollow(const BodyTrack& aTrack, BodyStage aStage, BodyWrite aWrite);

[[nodiscard]] WatchUse DecideWatch(BodyStage aStage, const BodyTrack* apTrack, bool aPoll);
[[nodiscard]] bool NeedsMotion(uint64_t aModel, uint64_t aApplied);
[[nodiscard]] bool IsGone(BodyId aId, bool aLanded, bool aRetired, const ActorLife* apCurrent);
[[nodiscard]] SweepStep DecideSweep(BodyStage aStage, const BodyTrack* apTrack, bool aSeen, bool aPoll);
[[nodiscard]] bool GuestDropsRest(BodyId aId, bool aSeen);
[[nodiscard]] bool StaysWatched(BodyId aId, const BodyRead* apSeen);
} // namespace Coop

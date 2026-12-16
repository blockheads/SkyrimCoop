#pragma once
#include <party/ActivityTypes.h>
#include <world/ObjectTypes.h>

namespace Coop
{
enum class TrapStep : uint8_t
{
    Native,
    Drop,
    Send
};
[[nodiscard]] TrapStep ContactStep(bool aHost, bool aOwn, bool aRelayed);
[[nodiscard]] TrapStep HitStep(bool aHost, bool aOwn);
[[nodiscard]] bool HasTrapVectors(TrapTouch::Kind aKind);
[[nodiscard]] bool AcceptTouch(PlayerId aSender, const ActorFacts& aActor, const TrapTouch& aTouch);
[[nodiscard]] bool AcceptBlow(const TrapBlow& aHit);

struct ContactPlan
{
    TrapStep step{};
    std::optional<ActorLife> target;
};
[[nodiscard]] ContactPlan TrapContact(bool aHost, bool aRelayed, bool aFollowing, std::optional<ActorKey> aCopy,
                                      bool aDriving, bool aPlayer);
[[nodiscard]] bool ReportContact(bool aDead, uint32_t aType);
[[nodiscard]] TrapStep TrapHit(bool aHost, bool aRelayed, const std::optional<ActorKey>& aCopy);
[[nodiscard]] bool QueueTouch(PlayerId aHere, PlayerId aSender, const ActorFacts& aActor, const TrapTouch& aTouch);
[[nodiscard]] std::optional<TrapTouch> LocalTouch(TrapTouch aTouch, ActorLife aPlayer, ObjectId aId);
[[nodiscard]] bool TouchLiveTrap(const std::optional<ObjectFacts>& aHere);
[[nodiscard]] std::optional<PlayerId> BlowRecipient(const TrapBlow& aHit, const std::pair<ActorLife, PlayerId>* apOwner,
                                                   PlayerId aHere);
[[nodiscard]] bool LocalBlow(const TrapBlow& aHit, ActorLife aPlayer);
} // namespace Coop

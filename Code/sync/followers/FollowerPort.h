#pragma once
#include <followers/FollowerTypes.h>
#include <span>

namespace Coop
{
// Only the host touches originals. A guest just sees ordinary actor copies and the party's status.
class FollowerPort
{
  public:
    virtual ~FollowerPort() = default;
    virtual void Locate(Leader& aPlayer, bool aLocal) const = 0;
    [[nodiscard]] virtual CompanionScene Read(std::span<const ActorSource> aSources,
                                               std::span<const uint32_t> aWatch) const = 0;
    virtual void Activate(const CompanionRef& aTarget, uint32_t aPlayer) = 0;
    virtual void Publish(const FollowTargets& aTargets) = 0;
    // Register the exact life for player/follower arrival overlaps before the copy is placed.
    virtual void Track(ActorLife aBody, bool aMember) = 0;
    virtual void Restart(const CompanionRef& aFollower) = 0;
    // A held horse stays in memory when the party leaves its cell.
    virtual void Hold(const CompanionRef& aHorse, bool aHeld) = 0;
    virtual void Missed(ActionId aTrip, const CompanionRef& aActor, bool aReplaced) = 0;
    [[nodiscard]] virtual bool Bring(const CompanionRef& aActor, const Destination& aArrival) = 0;
};
} // namespace Coop

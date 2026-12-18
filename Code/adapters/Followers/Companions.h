#pragma once
#include <WorkerView.h>
#include <followers/FollowerPort.h>

struct Actor;
struct ActorValueOwner;
struct PackageTarget;
struct PackageContext;

namespace Coop::Native
{
class ActorCopies;
class Companions final : public FollowerPort
{
  public:
    explicit Companions(ActorCopies& aActors) : m_actors(aActors)
    {
    }
    void Locate(Leader& aPlayer, bool aLocal) const override;
    [[nodiscard]] CompanionScene Read(std::span<const ActorSource> aSources,
                                      std::span<const uint32_t> aWatch) const override;
    void Activate(const CompanionRef& aTarget, uint32_t aPlayer) override;
    void Publish(const FollowTargets& aTargets) override;
    void Track(ActorLife aBody, bool aMember) override;
    void Restart(const CompanionRef& aFollower) override;
    void Hold(const CompanionRef& aHorse, bool aHeld) override;
    void Missed(ActionId aTrip, const CompanionRef& aActor, bool aReplaced) override;
    [[nodiscard]] bool Bring(const CompanionRef& aActor, const Destination& aArrival) override;

    [[nodiscard]] uint64_t Restarts() const
    {
        return m_restarts;
    }
    void Attach();
    void Detach();
    [[nodiscard]] static Companion Interaction(Actor& aActor);
    [[nodiscard]] static uint32_t Base(const Actor& aActor);
    [[nodiscard]] static Actor* WaitingOwner(ActorValueOwner* apOwner, uint32_t aValue);
    [[nodiscard]] static FollowerEvent Write(Actor& aActor, FollowerWrite aWrite);
    [[nodiscard]] std::optional<FollowerEvent> Resolve(const PackageTarget* apTarget, uint32_t* apHandle,
                                                        const PackageContext* apContext) const;
    [[nodiscard]] bool Sneaking(Actor& aActor, bool aPlayer) const;

  private:
    ActorCopies& m_actors;
    WorkerView<FollowTargets> m_targets;
    uint64_t m_restarts{};
};
} // namespace Coop::Native

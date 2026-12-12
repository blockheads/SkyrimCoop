#pragma once
#include <combat/CombatCallbacks.h>
#include <copy/CopyTypes.h>
#include <memory>

namespace Coop
{
struct CombatPort
{
    virtual ~CombatPort() = default;
    virtual void Publish(std::shared_ptr<CombatCallbacks> aInput, const CopyView& aActors,
                         std::span<const ActorSource> aSources, const Opponents& aEnemies, uint64_t aNow) = 0;
    virtual void Clear(const CombatCallbacks& aInput) = 0;
    [[nodiscard]] virtual std::optional<Fight> Observe(ActorLife aActor) const = 0;
    virtual void Present(PlayerId aOwner, const Fight& aFight) = 0;
    [[nodiscard]] virtual int32_t Tolerance(const Strike& aHit) const = 0;
    // False means a reference is not available yet. Never retry a native write.
    [[nodiscard]] virtual bool Apply(const Strike& aHit, bool aRetaliate) = 0;
    [[nodiscard]] virtual bool Fall(const ActorKey& aCopy, std::optional<ActorLife> aKiller) = 0;
    [[nodiscard]] virtual bool Award(ActorLife aVictim) = 0;
    virtual void ShowHealth(ActorLife aActor) = 0;
};
} // namespace Coop

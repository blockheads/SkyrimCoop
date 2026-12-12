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
    virtual bool Present(PlayerId aOwner, const Fight& aFight) = 0;
    [[nodiscard]] virtual std::optional<int32_t> Tolerance(const Strike& aHit) const = 0;
    // Only Unavailable permits retry. Never retry a native write.
    [[nodiscard]] virtual HitResult Apply(const Strike& aHit, HitReaction aReaction) = 0;
    [[nodiscard]] virtual bool Fall(const ActorKey& aCopy, std::optional<ActorLife> aKiller) = 0;
    [[nodiscard]] virtual bool Award(ActorLife aVictim) = 0;
    virtual void ShowHealth(ActorLife aActor) = 0;
};
} // namespace Coop

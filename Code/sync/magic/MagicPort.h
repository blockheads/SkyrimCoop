#pragma once
#include <magic/MagicCallbacks.h>
#include <memory>
#include <optional>
#include <span>
#include <vector>

namespace Coop
{
struct MagicPort
{
    virtual ~MagicPort() = default;
    virtual void Publish(std::shared_ptr<MagicCallbacks> aInput, WorldId aWorld, bool aGuest,
                         std::shared_ptr<const SpellBook> aCopies) = 0;
    virtual void Clear(const MagicCallbacks& aInput, bool aReplaced) = 0;
    [[nodiscard]] virtual std::optional<AuraState> Observe(ActorLife aBody) const = 0;
    // The spells on this game's player's base (its spell list), apart from its added ones.
    [[nodiscard]] virtual std::vector<uint32_t> BaseSpells() const = 0;
    [[nodiscard]] virtual bool Trained(ActorLife aBody) const = 0;
    // No value means the copy is unavailable. Otherwise return the number of unsupported rows.
    [[nodiscard]] virtual std::optional<uint32_t> Train(ActorLife aBody, const PlayerTraining& aTraining,
                                                        TrainingChanges aChanges) = 0;
    virtual SpellResult Cast(const HandCast& aCast) = 0;
    [[nodiscard]] virtual bool Casting(const HandCast& aCast) const = 0;
    virtual void Stop(const HandCast& aCast) = 0;
    virtual SpellResult Launch(const SpellFlight& aShot) = 0;
    virtual SpellResult Apply(const SpellLanding& aEffect) = 0;
    virtual void Practice(const HealUse& aUse) = 0;
    virtual SpellResult Flash(const EffectBurst& aFlash) = 0;
    virtual bool Present(const AuraState& aState, std::span<const uint32_t> aPrevious) = 0;
};
} // namespace Coop

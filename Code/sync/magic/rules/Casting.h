#pragma once
#include <magic/MagicTypes.h>
#include <party/ActivityTypes.h>

namespace Coop
{
[[nodiscard]] bool CanInfluence(SpellSide aFrom, SpellSide aTo, ControlEffect aControl);
[[nodiscard]] SpellLandingStep JudgeLanding(const LandingFacts& aFacts);
[[nodiscard]] CastingStep ShowCast(const CastFacts& aCast);
// One effect that is missing or private keeps the whole spell to its caster.
[[nodiscard]] CastingStep ShowSpell(CastFacts aCast, std::span<const std::optional<PrivacyFacts>> aEffects);
[[nodiscard]] ShotStep JudgeShot(SpellSide aSide, bool aConcentration, bool aGuest, bool aRemote, bool aScripted = false);
[[nodiscard]] bool CanReplayShot(const SpellFlight& aShot, bool aChannel, bool aExplodes);
[[nodiscard]] bool FlashVisual(bool aHasArt, bool aNoHit, bool aPersist, float aDuration, bool aFireAndForget);
[[nodiscard]] bool AcceptCast(PlayerId aFrom, const HandCast& aCast, const ActorFacts& aCaster,
                              const ActorFacts& aTarget);
[[nodiscard]] bool AcceptSpellFlight(PlayerId aFrom, PlayerId aHost, const SpellFlight& aShot,
                                     const ActorFacts& aSource);
[[nodiscard]] bool AcceptHeal(PlayerId aFrom, const HealUse& aUse, const ActorFacts& aCaster,
                              const ActorFacts& aTarget, uint64_t aLast);
[[nodiscard]] bool AcceptLanding(PlayerId aFrom, PlayerId aHost, const SpellLanding& aEffect, const ActorFacts& aSource,
                                 const ActorFacts& aTarget, ActionId aRide, ActionId aOther,
                                 const AuraState* apCaster = nullptr);
[[nodiscard]] size_t DiscardInvalidPerks(PlayerTraining& aTraining);
[[nodiscard]] bool AcceptEffects(PlayerId aFrom, const AuraState& aState, const ActorFacts& aBody,
                                 const ActorFacts& aLeader);
[[nodiscard]] bool AcceptEffectBurst(PlayerId aFrom, const EffectBurst& aFlash, const ActorFacts& aBody);
[[nodiscard]] bool IsSpellTarget(const AuraState& aState, uint32_t aSpell);
[[nodiscard]] bool EmptyEffects(const AuraState& aState);
} // namespace Coop

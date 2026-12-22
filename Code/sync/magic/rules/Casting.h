#pragma once
#include <magic/MagicTypes.h>
#include <party/ActivityTypes.h>
#include <span>
#include <vector>

namespace Coop
{
[[nodiscard]] bool CanInfluence(SpellSide aFrom, SpellSide aTo, ControlEffect aControl);
[[nodiscard]] SpellLandingStep JudgeLanding(const LandingFacts& aFacts);
// Whether this game applies another game's landing.
[[nodiscard]] bool MayLand(const LandingFacts& aFacts, bool aCrafted);
[[nodiscard]] CastingStep ShowCast(const CastFacts& aCast);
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
// What a player knows beyond its race (Actor::HasSpell 38782): its added spells, then its base's. A copy's base has none.
[[nodiscard]] std::vector<uint32_t> KnownSpells(std::span<const uint32_t> aAdded, std::span<const uint32_t> aBase);
[[nodiscard]] bool AcceptEffects(PlayerId aFrom, const AuraState& aState, const ActorFacts& aBody,
                                 const ActorFacts& aLeader);
[[nodiscard]] bool AcceptEffectBurst(PlayerId aFrom, const EffectBurst& aFlash, const ActorFacts& aBody);
[[nodiscard]] bool IsSpellTarget(const AuraState& aState, uint32_t aSpell);
[[nodiscard]] bool EmptyEffects(const AuraState& aState);
} // namespace Coop

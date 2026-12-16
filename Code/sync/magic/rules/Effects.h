#pragma once
#include <combat/CombatTypes.h>
#include <magic/MagicTypes.h>

namespace Coop
{
// Skyrim's effect calls on an actor, before a landing or cast is judged.
[[nodiscard]] bool PersonalEffect(const PrivacyFacts& aEffect);
[[nodiscard]] bool PublishesFlash(bool aStarts, bool aFlash, bool aPersonal, CombatSide aBody);
[[nodiscard]] bool ReadsSpellBook(SpellSide aBody);
[[nodiscard]] HeldAnswer FindHeldEffect(const AuraState* apState, ActorLife aBody, const EffectQuery& aQuery);
[[nodiscard]] bool ClearsTraining(const AuraState& aState, SpellSide aBody);
[[nodiscard]] bool SkipsCastCheck(ActorMode aMode);
[[nodiscard]] bool MayStartCast(ActorMode aMode);
[[nodiscard]] bool ReportsInterrupt(SpellSide aCaster);
[[nodiscard]] bool BlocksSummon(std::optional<bool> aGuest);

// Adding an effect.
[[nodiscard]] SpellSide LandingAuthor(SpellSide aCaster, bool aHitSpell, bool aSelf);
[[nodiscard]] bool LandsHere(SpellLandingStep aStep);
[[nodiscard]] LandingCheck CheckLanding(const LandingTarget& aTarget);
[[nodiscard]] SpellResult LandedResult(bool aCaster, bool aSelf, int32_t aHostileEffects);

// Restoration practice. The healed player measures the share, the caster's game awards it.
[[nodiscard]] std::optional<float> HealShare(const HealFacts& aFacts);
[[nodiscard]] std::optional<float> PracticeAward(const PracticeFacts& aFacts);
} // namespace Coop

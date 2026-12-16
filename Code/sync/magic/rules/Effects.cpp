#include <algorithm>
#include <cmath>
#include <magic/rules/Casting.h>
#include <magic/rules/Effects.h>

namespace Coop
{
bool CasterArguments::SubstitutePlayer() const
{
    return !aliases && !package;
}

bool CasterArguments::ReadsBase() const
{
    return function == 72; // GetIsID
}

bool CasterArguments::UseSingleton(bool aPlayerBase) const
{
    return ReadsBase() && aPlayerBase;
}

bool ImmediateCast::ReadDelivery() const
{
    return !channel && current;
}

bool ImmediateCast::Finish(bool aLocation) const
{
    // An immediate location spell may remain current after the original call.
    return ReadDelivery() && aLocation;
}

bool PersonalEffect(const PrivacyFacts& aEffect)
{
    return aEffect.nightEye || aEffect.detectLife || aEffect.sightKeyword;
}

bool PublishesFlash(bool aStarts, bool aFlash, bool aPersonal, CombatSide aBody)
{
    return aStarts && aFlash && !aPersonal && (aBody == CombatSide::Here || aBody == CombatSide::Npc);
}

bool ReadsSpellBook(SpellSide aBody)
{
    // A copy carries only drawn effects. Its owner lists the real ones.
    return aBody == SpellSide::OtherPlayer || aBody == SpellSide::NpcCopy;
}

HeldAnswer FindHeldEffect(const AuraState* apState, ActorLife aBody, const EffectQuery& aQuery)
{
    if (!apState || apState->body != aBody)
        return {};
    if (aQuery.spell)
        return {IsSpellTarget(*apState, *aQuery.spell)};
    for (const auto& held : apState->held)
    {
        if (aQuery.effect && held.effect == aQuery.effect)
            return {true};
        if (std::ranges::find(aQuery.withKeyword, held.effect) != aQuery.withKeyword.end())
            return {true, held.spell};
    }
    return {};
}

bool ClearsTraining(const AuraState& aState, SpellSide aBody)
{
    return !aState.training && aBody == SpellSide::OtherPlayer;
}

bool SkipsCastCheck(ActorMode aMode)
{
    // The caster's own game already paid and checked.
    return aMode == ActorMode::Copy;
}

bool MayStartCast(ActorMode aMode)
{
    return aMode == ActorMode::Local;
}

bool ReportsInterrupt(SpellSide aCaster)
{
    return aCaster == SpellSide::Player || aCaster == SpellSide::Npc;
}

bool BlocksSummon(std::optional<bool> aGuest)
{
    // With no active party Skyrim owns the summon. A guest waits for the host's shared actor.
    return aGuest.value_or(false);
}

SpellSide LandingAuthor(SpellSide aCaster, bool aHitSpell, bool aSelf)
{
    // 38766 uses the victim's own caster for the selected perk spell.
    return aHitSpell && aSelf ? SpellSide::OtherPlayer : aCaster;
}

bool LandsHere(SpellLandingStep aStep)
{
    return aStep == SpellLandingStep::Native || aStep == SpellLandingStep::ShareSuccess;
}

bool LandingTarget::MatchesLife() const
{
    return present && dead == (kind == LandingKind::Raise);
}

bool LandingTarget::ReadSource() const
{
    return MatchesLife() && !protect;
}

bool LandingTarget::RemoteCaster() const
{
    return ReadSource() && !byObject && caster && !casterDead && from == SpellSide::OtherPlayer;
}

bool LandingTarget::ReadTraining() const
{
    return RemoteCaster() && !together;
}

LandingCheck CheckLanding(const LandingTarget& aTarget)
{
    if (!aTarget.present)
        return LandingCheck::Wait;
    if (!aTarget.ReadSource())
        return LandingCheck::Refuse;
    if (aTarget.byObject)
        return aTarget.object && aTarget.kind == LandingKind::Ordinary && !aTarget.caster && aTarget.here
                   ? LandingCheck::Ready
                   : LandingCheck::Refuse;
    if (!aTarget.caster)
        return LandingCheck::Wait;
    if (!aTarget.ReadTraining())
        return LandingCheck::Refuse;
    // The caster's perks change the strength. They arrive with its first published state.
    if (!aTarget.trained)
        return LandingCheck::Wait;
    return aTarget.kind == LandingKind::HitSpell && aTarget.mode != ActorMode::Local ? LandingCheck::Refuse
                                                                                     : LandingCheck::Ready;
}

SpellResult LandedResult(bool aCaster, bool aSelf, int32_t aHostileEffects)
{
    return aCaster && !aSelf && aHostileEffects > 0 ? SpellResult::Attacked : SpellResult::Applied;
}

std::optional<float> HealShare(const HealFacts& aFacts)
{
    if (!(aFacts.scale > 0) || !(aFacts.applied > 0) || !aFacts.health || !aFacts.here || !aFacts.shared ||
        aFacts.hostile || aFacts.caster != SpellSide::OtherPlayer)
        return {};
    return aFacts.concentration ? aFacts.scale * aFacts.seconds : aFacts.scale;
}

std::optional<float> PracticeAward(const PracticeFacts& aFacts)
{
    if (!aFacts.alive || aFacts.hostile || !aFacts.healing || !aFacts.byEffect || !aFacts.restoration)
        return {};
    const float amount = aFacts.amount * aFacts.share;
    return amount > 0 && std::isfinite(amount) ? std::optional{amount} : std::nullopt;
}
} // namespace Coop

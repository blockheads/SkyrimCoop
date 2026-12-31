#include <algorithm>
#include <cmath>
#include <core/rules/Number.h>
#include <magic/rules/Casting.h>
#include <set>

namespace Coop
{
namespace
{
bool ValidSpell(const SpellLanding& e)
{
    if (!e.crafted)
        return IsFileForm(e.spell) && !e.sourceIsSpell;
    const auto& recipe = *e.crafted;
    return !e.spell && !(e.sourceIsSpell && e.source) && recipe.kind <= RecipeKind::Poison &&
           e.entry < recipe.effects.size() && recipe.effects[e.entry].effect == ItemId{e.effect} &&
           std::ranges::all_of(recipe.effects, [](const StackEffect& slot) {
               return IsFileForm(slot.effect) && std::isfinite(slot.magnitude) && std::isfinite(slot.cost);
           });
}

bool ValidLanding(const SpellLanding& aEffect)
{
    return aEffect.target.actor != SubjectId{} && ValidSpell(aEffect) && std::isfinite(aEffect.magnitude) &&
           std::isfinite(aEffect.strength) && Finite(aEffect.point) && aEffect.hand <= 4 &&
           !IsCreated(aEffect.source) && (aEffect.kind == LandingKind::HitSpell || IsFileForm(aEffect.effect));
}

// A script or a placed object on the host, straight onto another game's player.
bool HostLanding(PlayerId aHost, const SpellLanding& aEffect, const ActorFacts& aSource, const ActorFacts& aTarget)
{
    if (!aTarget.player || !aTarget.alive || aTarget.owner == aHost || aTarget.IsVictim() ||
        aEffect.kind != LandingKind::Ordinary || aEffect.crafted)
        return false;
    if (aEffect.object)
        return IsFileForm(aEffect.object) && aEffect.caster == ActorLife{};
    return aSource.alive && aSource.body == aEffect.caster &&
           (aEffect.caster == aEffect.target || (!aSource.player && aSource.owner == aHost));
}

// One of the attacker's perks chose the spell. Skyrim works out the rest where it lands.
bool ValidHitSpell(const SpellLanding& aEffect, const AuraState* apCaster)
{
    return IsFileForm(aEffect.spell) && apCaster && apCaster->body == aEffect.caster && apCaster->training &&
           !apCaster->training->perks.empty() &&
           aEffect ==
               SpellLanding{
                   .caster = aEffect.caster, .target = aEffect.target, .spell = aEffect.spell, .kind = aEffect.kind};
}

bool ValidTraining(const PlayerTraining& aTraining)
{
    std::set<uint32_t> seen;
    for (const auto id : aTraining.shouts)
        if (!IsFileForm(id) || !seen.insert(id).second)
            return false;
    return std::ranges::all_of(aTraining.spells, IsFileForm<uint32_t>) &&
           std::ranges::all_of(aTraining.skills, &Attribute::Finite);
}
} // namespace

bool CanInfluence(SpellSide aFrom, SpellSide aTo, ControlEffect aControl)
{
    using enum SpellSide;
    if (aControl == ControlEffect::None || (aTo != Player && aTo != OtherPlayer))
        return true;
    // As in AcceptEffects, no game can assign a commander to a player or raise one as a thrall.
    if (aControl == ControlEffect::Command)
        return false;
    return aFrom != OtherPlayer && !(aFrom == Player && aTo == OtherPlayer);
}

SpellLandingStep JudgeLanding(const LandingFacts& aFacts)
{
    using enum SpellSide;
    if (aFacts.together || aFacts.to == Hidden || aFacts.from == Hidden)
        return SpellLandingStep::Ignore;
    if (aFacts.to == World)
        return SpellLandingStep::Native;
    if (aFacts.privateEffect)
        return aFacts.to == Player && aFacts.from != OtherPlayer ? SpellLandingStep::Native : SpellLandingStep::Ignore;
    if (aFacts.kind == LandingKind::Summon)
    {
        if (aFacts.same && aFacts.from == Player && aFacts.guest)
            return SpellLandingStep::ShareSuccess;
        return aFacts.from == Player || aFacts.from == Npc ? SpellLandingStep::Native : SpellLandingStep::Ignore;
    }
    // 55744 can cast directly onto a guest copy without launching any projectile on the guest.
    if (aFacts.to == OtherPlayer && !aFacts.guest && aFacts.direct && aFacts.kind == LandingKind::Ordinary &&
        (aFacts.from == World || aFacts.from == Npc || (aFacts.from == OtherPlayer && aFacts.same)))
        return SpellLandingStep::AskOwner;
    if (aFacts.from == OtherPlayer)
        return SpellLandingStep::Ignore;
    if (aFacts.to == NpcCopy || aFacts.to == OtherPlayer)
        return aFacts.from == Player ? SpellLandingStep::AskOwner : SpellLandingStep::Ignore;
    // The struck player judges NPC and environmental magic. Only the host runs NPC vs NPC.
    if (aFacts.from == NpcCopy && aFacts.to != Player)
        return SpellLandingStep::Ignore;
    return SpellLandingStep::Native;
}

bool MayLand(const LandingFacts& aFacts, bool aCrafted)
{
    using enum SpellSide;
    const bool ownPlayer = aFacts.to == Player && aFacts.kind == LandingKind::Ordinary;
    // A placed object's.
    if (aFacts.from == World)
        return ownPlayer;
    // The host's script casts directly from this guest's player on itself, or from an NPC.
    const bool script = aFacts.guest && ownPlayer && !aCrafted && (aFacts.same || aFacts.from == NpcCopy);
    return !aFacts.together && (aFacts.from == OtherPlayer || script);
}

CastingStep ShowCast(const CastFacts& aCast)
{
    if (aCast.personal)
        return CastingStep::None;
    if (aCast.concentration)
        return CastingStep::Hold;
    return aCast.ward || aCast.invisible ? CastingStep::Once : CastingStep::None;
}

ShotStep JudgeShot(SpellSide aSide, bool aConcentration, bool aGuest, bool aRemote, bool aScripted)
{
    if (aSide == SpellSide::Hidden)
        return ShotStep::Suppress;
    if (aSide == SpellSide::World)
    {
        if (aGuest && aScripted && !aRemote && !aConcentration)
            return ShotStep::Visual;
        return aGuest ? ShotStep::Native : ShotStep::Send;
    }
    if (aConcentration && !aRemote)
        return ShotStep::Native;
    return aSide == SpellSide::OtherPlayer || aSide == SpellSide::NpcCopy ? ShotStep::Suppress : ShotStep::Send;
}

bool CanReplayShot(const SpellFlight& aShot, bool aChannel, bool aExplodes)
{
    // 44169 needs a caster for the spell, but the projectile's own explosion (43849) does not.
    if (aShot.scripted)
        return !aChannel && !aExplodes;
    return !aChannel || aShot.shooter == ActorLife{} || aShot.remote;
}

bool FlashVisual(bool aHasArt, bool aNoHit, bool aPersist, float aDuration, bool aFireAndForget)
{
    return aHasArt && !aNoHit && (!aPersist || (aDuration <= 0 && aFireAndForget));
}

bool AcceptCast(PlayerId aFrom, const HandCast& aCast, const ActorFacts& aCaster, const ActorFacts& aTarget)
{
    return aCaster.OwnedBy(aFrom, aCast.caster) && aCast.hand < 4 &&
           (!aCast.spell || (aCaster.alive && IsFileForm(aCast.spell) &&
                             (aCast.target == ActorLife{} || aCast.target == aTarget.body)));
}

bool AcceptSpellFlight(PlayerId aFrom, PlayerId aHost, const SpellFlight& aShot, const ActorFacts& aSource)
{
    if (aShot.scripted)
    {
        if (aFrom == aHost || aShot.shooter != ActorLife{} || aShot.object || aShot.remote || aShot.weapon ||
            aShot.ammo || !IsFileForm(aShot.spell))
            return false;
    }
    else if (aShot.shooter == ActorLife{})
    {
        if (aFrom != aHost || aShot.remote)
            return false;
    }
    else if (!aSource.OwnedBy(aFrom, aShot.shooter) || !aSource.alive || aShot.object)
        return false;
    if (aShot.remote && (!IsFileForm(aShot.spell) || aShot.weapon || aShot.ammo))
        return false;
    return IsFileForm(aShot.projectile) && (IsFileForm(aShot.cell) || IsFileForm(aShot.world)) && aShot.hand <= 4 &&
           !IsCreated(aShot.spell) && !IsCreated(aShot.weapon) && !IsCreated(aShot.ammo) && !IsCreated(aShot.object) &&
           aShot.area >= 0 && std::isfinite(aShot.power) && std::isfinite(aShot.scale) && Finite(aShot.origin) &&
           Finite(aShot.angles);
}

bool AcceptHeal(PlayerId aFrom, const HealUse& aUse, const ActorFacts& aCaster, const ActorFacts& aTarget,
                uint64_t aLast)
{
    return aTarget.PlayedBy(aFrom, aUse.target) && aCaster.player && aCaster.alive && aCaster.body == aUse.caster &&
           aCaster.owner != aFrom && aUse.number > aLast && aUse.scale > 0.f && aUse.scale <= 1.f &&
           IsFileForm(aUse.spell) && IsFileForm(aUse.effect);
}

bool AcceptLanding(PlayerId aFrom, PlayerId aHost, const SpellLanding& aEffect, const ActorFacts& aSource,
                   const ActorFacts& aTarget, ActionId aRide, ActionId aOther, const AuraState* apCaster)
{
    if (aTarget.body != aEffect.target || !ValidLanding(aEffect))
        return false;
    if (aFrom == aHost && HostLanding(aHost, aEffect, aSource, aTarget))
        return true;
    if (aEffect.object || !aSource.PlayedBy(aFrom, aEffect.caster))
        return false;
    if (aEffect.kind == LandingKind::Summon)
        return aFrom != aHost && aEffect.caster == aEffect.target;
    if (aTarget.owner == aFrom || (aRide != ActionId{} && aRide == aOther) || aTarget.IsVictim())
        return false;
    switch (aEffect.kind)
    {
    case LandingKind::Ordinary:
        return aTarget.alive;
    case LandingKind::HitSpell:
        return aTarget.alive && ValidHitSpell(aEffect, apCaster);
    case LandingKind::Raise:
        return aTarget.owner == aHost && !aTarget.player && !aTarget.alive;
    default:
        return false;
    }
}

size_t DiscardInvalidPerks(PlayerTraining& aTraining)
{
    return std::erase_if(aTraining.perks, [](const auto& row) { return !IsFileForm(row.first) || !row.second; });
}

bool AcceptEffects(PlayerId aFrom, const AuraState& aState, const ActorFacts& aBody, const ActorFacts& aLeader)
{
    return Nonnegative(aState.invisibility) && aBody.OwnedBy(aFrom, aState.body) &&
           (!aState.raised || (!aBody.player && aBody.alive)) &&
           (aState.commander == ActorLife{} ||
            (!aBody.player && aState.commander != aState.body && aState.commander == aLeader.body)) &&
           (!aState.training || (aBody.player && ValidTraining(*aState.training))) &&
           std::ranges::all_of(aState.drawn, IsFileForm<uint32_t>) &&
           std::ranges::all_of(aState.held,
                               [](const HeldEffect& a) { return IsFileForm(a.effect) && !IsCreated(a.spell); });
}

bool AcceptEffectBurst(PlayerId aFrom, const EffectBurst& aFlash, const ActorFacts& aBody)
{
    return aBody.OwnedBy(aFrom, aFlash.body) && IsFileForm(aFlash.effect);
}

bool IsSpellTarget(const AuraState& aState, uint32_t aSpell)
{
    // 34578 filters only the spell query. Effect and keyword queries see the whole list in order.
    return aSpell && std::ranges::any_of(aState.held, [aSpell](const HeldEffect& aHeld) {
        return aHeld.spell == aSpell && !aHeld.dispelled && aHeld.effect != kUsageMonitor;
    });
}

bool EmptyEffects(const AuraState& aState)
{
    return aState.invisibility == 0.f && !aState.raised && aState.commander == ActorLife{} && aState.held.empty() &&
           aState.drawn.empty() && !aState.training;
}
std::vector<uint32_t> KnownSpells(std::span<const uint32_t> aAdded, std::span<const uint32_t> aBase)
{
    std::vector<uint32_t> known(aAdded.begin(), aAdded.end());
    for (const auto spell : aBase)
        if (!std::ranges::contains(known, spell))
            known.push_back(spell);
    return known;
}
} // namespace Coop

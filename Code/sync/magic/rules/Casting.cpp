#include <algorithm>
#include <cmath>
#include <magic/rules/Casting.h>
#include <set>

namespace Coop
{
namespace
{
bool Form(uint32_t aId)
{
    return aId && aId < 0xff000000;
}
bool Owns(PlayerId aFrom, ActorLife aBody, const ActorFacts& aActor)
{
    return aBody.actor != SubjectId{} && aBody.life != LifeId{} && aActor.owner == aFrom && aActor.body == aBody;
}
bool Finite(const std::array<float, 3>& aPoint)
{
    return std::ranges::all_of(aPoint, [](float aValue) { return std::isfinite(aValue); });
}
bool ValidSpell(const SpellLanding& e)
{
    if (!e.crafted)
        return Form(e.spell) && !e.sourceIsSpell;
    const auto& recipe = *e.crafted;
    return !e.spell && !(e.sourceIsSpell && e.source) && recipe.kind <= RecipeKind::Poison &&
           recipe.effects.size() <= 256 && e.entry < recipe.effects.size() &&
           recipe.effects[e.entry].effect == ItemId{e.effect} &&
           std::ranges::all_of(recipe.effects, [](const StackEffect& slot) {
               return slot.effect != ItemId{} && slot.effect < ItemId{0xff000000} &&
                      std::isfinite(slot.magnitude) && std::isfinite(slot.cost);
           });
}
bool ValidTraining(const PlayerTraining& aTraining)
{
    std::set<uint32_t> seen;
    if (aTraining.shouts.size() > UINT16_MAX)
        return false;
    for (const auto id : aTraining.shouts)
        if (!Form(id) || !seen.insert(id).second)
            return false;
    return aTraining.perks.size() <= UINT16_MAX && aTraining.spells.size() <= UINT16_MAX &&
           std::ranges::all_of(aTraining.spells, Form) &&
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
    return Owns(aFrom, aCast.caster, aCaster) && aCast.hand < 4 &&
           (!aCast.spell ||
            (aCaster.alive && Form(aCast.spell) && (aCast.target == ActorLife{} || aCast.target == aTarget.body)));
}

bool AcceptSpellFlight(PlayerId aFrom, PlayerId aHost, const SpellFlight& aShot, const ActorFacts& aSource)
{
    if (aShot.scripted)
    {
        if (aFrom == aHost || aShot.shooter != ActorLife{} || aShot.object || aShot.remote || aShot.weapon ||
            aShot.ammo || !Form(aShot.spell))
            return false;
    }
    else if (aShot.shooter == ActorLife{})
    {
        if (aFrom != aHost || aShot.remote)
            return false;
    }
    else if (!Owns(aFrom, aShot.shooter, aSource) || !aSource.alive || aShot.object)
        return false;
    if (aShot.remote && (!Form(aShot.spell) || aShot.weapon || aShot.ammo))
        return false;
    return Form(aShot.projectile) && (Form(aShot.cell) || Form(aShot.world)) && aShot.hand <= 4 &&
           aShot.spell < 0xff000000 && aShot.weapon < 0xff000000 && aShot.ammo < 0xff000000 &&
           aShot.object < 0xff000000 && aShot.area >= 0 && std::isfinite(aShot.power) && std::isfinite(aShot.scale) &&
           Finite(aShot.origin) && Finite(aShot.angles);
}

bool AcceptHeal(PlayerId aFrom, const HealUse& aUse, const ActorFacts& aCaster, const ActorFacts& aTarget,
                uint64_t aLast)
{
    return aTarget.player && aTarget.alive && Owns(aFrom, aUse.target, aTarget) &&
           aCaster.player && aCaster.alive && aCaster.body == aUse.caster && aCaster.owner != aFrom &&
           aUse.number > aLast && aUse.scale > 0.f && aUse.scale <= 1.f && Form(aUse.spell) && Form(aUse.effect);
}

bool AcceptLanding(PlayerId aFrom, PlayerId aHost, const SpellLanding& aEffect, const ActorFacts& aSource,
                   const ActorFacts& aTarget, ActionId aRide, ActionId aOther, const AuraState* apCaster)
{
    if (aTarget.body != aEffect.target || aEffect.target.actor == SubjectId{} ||
        !ValidSpell(aEffect) || !std::isfinite(aEffect.magnitude) ||
        !std::isfinite(aEffect.strength) || !Finite(aEffect.point) || aEffect.hand > 4 || aEffect.source >= 0xff000000)
        return false;
    if (aEffect.kind != LandingKind::HitSpell && !Form(aEffect.effect))
        return false;
    const bool hostDirect = aFrom == aHost && aTarget.owner != aHost && aTarget.player && aTarget.alive &&
                            (!aTarget.use || aTarget.use->role != Role::Victim) &&
                            aEffect.kind == LandingKind::Ordinary && !aEffect.crafted;
    if (aEffect.object)
        return hostDirect && Form(aEffect.object) && aEffect.caster == ActorLife{};
    if (hostDirect && aSource.alive && aSource.body == aEffect.caster &&
        (aEffect.caster == aEffect.target || (!aSource.player && aSource.owner == aHost)))
        return true;
    if (!aSource.player || !aSource.alive || !Owns(aFrom, aEffect.caster, aSource))
        return false;
    if (aEffect.kind == LandingKind::Summon)
        return aFrom != aHost && aEffect.caster == aEffect.target;
    if (aTarget.owner == aFrom || (aRide != ActionId{} && aRide == aOther) ||
        (aTarget.use && aTarget.use->role == Role::Victim))
        return false;
    if (aEffect.kind == LandingKind::HitSpell)
        return aTarget.alive && Form(aEffect.spell) && apCaster && apCaster->body == aEffect.caster && apCaster->training &&
               !apCaster->training->perks.empty() &&
               aEffect == SpellLanding{.caster = aEffect.caster, .target = aEffect.target, .spell = aEffect.spell, .kind = aEffect.kind};
    if (aEffect.kind == LandingKind::Raise)
        return aTarget.owner == aHost && !aTarget.player && !aTarget.alive;
    return aEffect.kind == LandingKind::Ordinary && aTarget.alive;
}

size_t DiscardInvalidPerks(PlayerTraining& aTraining)
{
    return std::erase_if(aTraining.perks, [](const auto& row) { return !Form(row.first) || !row.second; });
}

bool AcceptEffects(PlayerId aFrom, const AuraState& aState, const ActorFacts& aBody, const ActorFacts& aLeader)
{
    return std::isfinite(aState.invisibility) && aState.invisibility >= 0.f &&
           Owns(aFrom, aState.body, aBody) && (!aState.raised || (!aBody.player && aBody.alive)) &&
           (aState.commander == ActorLife{} || (!aBody.player && aState.commander != aState.body && aState.commander == aLeader.body)) &&
           (!aState.training || (aBody.player && ValidTraining(*aState.training))) &&
           aState.held.size() <= 256 && aState.drawn.size() <= 128 && std::ranges::all_of(aState.drawn, Form) &&
           std::ranges::all_of(aState.held, [](const HeldEffect& a) { return Form(a.effect) && a.spell < 0xff000000; });
}

bool AcceptEffectBurst(PlayerId aFrom, const EffectBurst& aFlash, const ActorFacts& aBody)
{
    return Owns(aFrom, aFlash.body, aBody) && Form(aFlash.effect);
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

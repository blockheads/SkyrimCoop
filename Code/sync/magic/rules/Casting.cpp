#include <algorithm>
#include <cmath>
#include <magic/rules/Casting.h>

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
bool Storm(uint32_t aSpell)
{
    // Storm Call's activator launches on the game running its script.
    return aSpell == 0xe4cb7 || aSpell == 0xe98a2 || aSpell == 0xe98a3;
}
} // namespace

SpellLandingStep JudgeLanding(const LandingFacts& f)
{
    using enum SpellSide;
    if (f.together || f.to == Hidden || f.from == Hidden)
        return SpellLandingStep::Ignore;
    if (f.to == World)
        return SpellLandingStep::Native;
    if (f.privateEffect)
        return f.to == Player && f.from != OtherPlayer ? SpellLandingStep::Native : SpellLandingStep::Ignore;
    if (f.kind == LandingKind::Summon || f.kind == LandingKind::ClearSkies)
    {
        if (f.same && f.from == Player && f.guest)
            return SpellLandingStep::ShareSuccess;
        return f.from == Player || f.from == Npc ? SpellLandingStep::Native : SpellLandingStep::Ignore;
    }
    if (f.from == OtherPlayer)
        return SpellLandingStep::Ignore;
    if (f.to == NpcCopy || f.to == OtherPlayer)
        return f.from == Player ? SpellLandingStep::AskOwner : SpellLandingStep::Ignore;
    // The struck player judges NPC and environmental magic. Only the host runs NPC vs NPC.
    if (f.from == NpcCopy && f.to != Player)
        return SpellLandingStep::Ignore;
    return SpellLandingStep::Native;
}

CastingStep ShowCast(const CastFacts& f)
{
    if (f.personal)
        return CastingStep::None;
    if (f.concentration)
        return CastingStep::Hold;
    return f.ward || f.invisible ? CastingStep::Once : CastingStep::None;
}

ShotStep JudgeShot(SpellSide aSide, bool aConcentration, bool aGuest, uint32_t aSpell)
{
    if (aSide == SpellSide::Hidden)
        return ShotStep::Suppress;
    if (aSide == SpellSide::World)
        return !aGuest || Storm(aSpell) ? ShotStep::Send : ShotStep::Native;
    if (aConcentration)
        return ShotStep::Native;
    return aSide == SpellSide::OtherPlayer || aSide == SpellSide::NpcCopy ? ShotStep::Suppress : ShotStep::Send;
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
    if (aShot.shooter == ActorLife{})
    {
        if (aFrom != aHost && (!Storm(aShot.spell) || aShot.projectile != 0xe4cb5 || aShot.weapon || aShot.ammo))
            return false;
    }
    else if (!Owns(aFrom, aShot.shooter, aSource) || !aSource.alive || aShot.object)
        return false;
    return Form(aShot.projectile) && (Form(aShot.cell) || Form(aShot.world)) && aShot.hand <= 4 &&
           aShot.spell < 0xff000000 && aShot.weapon < 0xff000000 && aShot.ammo < 0xff000000 &&
           aShot.object < 0xff000000 && aShot.area >= 0 && std::isfinite(aShot.power) && std::isfinite(aShot.scale) &&
           Finite(aShot.origin) && Finite(aShot.angles);
}

bool AcceptLanding(PlayerId aFrom, PlayerId aHost, const SpellLanding& e, const ActorFacts& aSource,
                   const ActorFacts& aTarget, ActionId aRide, ActionId aOther)
{
    if (!aSource.player || !aSource.alive || !Owns(aFrom, e.caster, aSource) || aTarget.body != e.target ||
        e.target.actor == SubjectId{} || !Form(e.spell) || !Form(e.effect) || !std::isfinite(e.magnitude) ||
        !std::isfinite(e.strength) || !Finite(e.point) || e.hand > 4 || e.source >= 0xff000000)
        return false;
    if (e.kind == LandingKind::Summon || e.kind == LandingKind::ClearSkies)
        return aFrom != aHost && e.caster == e.target;
    if (aTarget.owner == aFrom || (aRide != ActionId{} && aRide == aOther) ||
        (aTarget.use && aTarget.use->role == Role::Victim))
        return false;
    if (e.kind == LandingKind::Raise)
        return aTarget.owner == aHost && !aTarget.player && !aTarget.alive;
    return e.kind == LandingKind::Ordinary && aTarget.alive;
}

bool AcceptEffects(PlayerId aFrom, const AuraState& s, const ActorFacts& aBody, const ActorFacts& aLeader)
{
    return Owns(aFrom, s.body, aBody) && (!s.raised || (!aBody.player && aBody.alive)) &&
           (s.commander == ActorLife{} || (!aBody.player && s.commander != s.body && s.commander == aLeader.body)) &&
           s.held.size() <= 256 && s.drawn.size() <= 128 && std::ranges::all_of(s.drawn, Form) &&
           std::ranges::all_of(s.held, [](const HeldEffect& a) { return Form(a.effect) && a.spell < 0xff000000; });
}

bool AcceptEffectBurst(PlayerId aFrom, const EffectBurst& aFlash, const ActorFacts& aBody)
{
    return Owns(aFrom, aFlash.body, aBody) && Form(aFlash.effect);
}

bool EmptyEffects(const AuraState& aState)
{
    return !aState.invisible && !aState.raised && aState.commander == ActorLife{} && aState.held.empty() &&
           aState.drawn.empty();
}
} // namespace Coop

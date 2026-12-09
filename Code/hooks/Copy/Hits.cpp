// Hits on a copy, and a copy's hits on this game's actors (HitRules, docs/re/systems/combat-damage.md): the game that
// simulates the actor hit decides, so a copy's damage and stagger here are asked of or left to that game.
#include <Actor.h>
#include <ActorExtension.h>
#include <Combat/HitOwnership.h>
#include <Combat/WorldHits.h>
#include <GuestNpcs.h>
#include <Hooks/Initializer.h>
#include <Hooks/Sides.h>
#include <References.h>
#include <core/World.h>
#include <actorstate/HealthChangeEvent.h>
#include <combat/HitEvent.h>
#include <combat/MeleeStaggerEvent.h>
#include <copy/Hits.h>
#include <Forms/ActorValueInfo.h>
#include <HookSwitch.h>
#include <VersionDb.h>
#include <Functions/Actor.h>

namespace
{
HitRules::Party PartyOf(CopyRef aCopy) noexcept
{
    return ExtensionOf(*aCopy.Get())->IsPlayer() ? HitRules::Party::OtherPlayer : HitRules::Party::Copy;
}

// Another player's copy's hit on this game's actor (its replayed swing or arrow, its relaunched spell's explosion):
// that player's game asked us, so it does nothing here.
bool CopysHit(CopyRef aHitter) noexcept
{
    return HitRules::CopysHitDropped(PartyOf(aHitter), WorldHits::Current());
}

// Our player's hit on the copy, or the host's world hit on another player's copy: asked of its owner.
bool AsksOwner(CopyRef aCopy, Actor* apHitter, bool aGuest = GuestNpcs::Session() != 0) noexcept
{
    return HitRules::AsksOwner(PartyOf(aCopy), HitRules::PartyOf(apHitter), WorldHits::Current(), aGuest);
}

bool KillMoveBlow(CopyRef aCopy, const Actor* apHitter) noexcept
{
    const TESObjectREFR* pKiller = TESObjectREFR::GetByHandle(aCopy->killerHandle);
    return CopyHits::IsKillMoveBlow(aCopy->IsInKillMove(), pKiller ? pKiller->formID : 0, apHitter ? apHitter->formID : 0);
}

// Character 37710 called from ProcessHit's selected melee reaction (1.6.1170); spells and other callers keep theirs.
bool FromMeleeHit(const void* apCaller) noexcept
{
    POINTER_SKYRIMSE(uint8_t, s_processHit, 38586);
    return World::Connected() && apCaller == s_processHit.Get() + 0xA62;
}

// Actor::DoDamage (37335) on a copy: our player's hit, or the host's world hit on a guest's player, asks its owner;
// the rest its own game decides. The copy is never changed here.
struct DoDamage : Hooks::OnCopy<37335>
{
    static bool Hook(CopyRef aCopy, float aDamage, Actor* apHitter, bool aDontAdjustDifficulty)
    {
        if (apHitter)
            World::Post(HitEvent(apHitter->formID, aCopy->formID));
        const float cRealDamage = GameplayFormulas::CalculateRealDamage(aCopy.Get(), aDamage, aDontAdjustDifficulty);
        const bool cWouldKill = (aCopy->GetActorValue(ActorValueInfo::kHealth) - cRealDamage) <= 0.f;
        if (!KillMoveBlow(aCopy, apHitter) && AsksOwner(aCopy, apHitter))
            World::Post(HealthChangeEvent(aCopy->formID, -cRealDamage, apHitter ? apHitter->formID : 0));
        return cWouldKill;
    }
};

struct DoDamageBy : Hooks::CopyCause<37335>
{
    static bool Hook(OwnedRef, float, CopyRef aHitter, bool) { return CopysHit(aHitter); }
};

// The stagger on a copy: our player's hit asks its owner (the host's world hit has no hitter to ask for); the rest is
// left.
struct Stagger : Hooks::OnCopy<37710>
{
    static void Hook(CopyRef aCopy, float aMagnitude, Actor* apHitter)
    {
        if (!FromMeleeHit(Caller()))
            return Real(aCopy.Get(), aMagnitude, apHitter);
        if (apHitter && AsksOwner(aCopy, apHitter, false)) // false as before: differs only for a hitter with no extension
            World::Post(MeleeStaggerEvent{aCopy->formID, apHitter->formID, aMagnitude});
    }
};

struct StaggerBy : Hooks::CopyCause<37710>
{
    static bool Hook(OwnedRef, float, CopyRef aHitter) { return FromMeleeHit(Caller()) && CopysHit(aHitter); }
};

Hooks::Initializer s_copyHitHooks(
    []
    {
        const HookGate cGate(__FILE__);
        Hooks::Install<DoDamage>();
        Hooks::Install<DoDamageBy>();
        Hooks::Install<Stagger>();
        Hooks::Install<StaggerBy>();
    });
} // namespace
